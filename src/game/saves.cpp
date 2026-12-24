#include "game/saves.h"
#include "core/log.h"
#include "core/paths.h"
#include "formats/save.h"
#include "runtime/guest.h"
#include "win32/host.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <strings.h>
#include <thread>
#include <unistd.h>
#include <utility>

namespace fs = std::filesystem;
namespace ijh::game {
using log::Cat;
namespace saves {
namespace {
constexpr const char* kBackupSuffix = "-save-auto";          // the launcher takes "-auto" for backups that nobody asked for
constexpr const char* kSaveFile = "SAVE.SAV";

bool sync(const fs::path& path) {
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    const bool ok = ::fsync(fd) == 0;
    const int e = errno;
    ::close(fd);
    errno = e;
    return ok;
}
std::vector<uint8_t> read_file(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
std::vector<fs::path> entries(const fs::path& folder) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) out.push_back(it->path());
    return out;
}
bool is_level_file(const fs::path& file) { return strcasecmp(file.extension().c_str(), ".LVL") == 0; } // IJDATA also holds copies of archives
int slot_number(const fs::path& folder) {
    const std::string name = folder.filename();
    int n = -1;
    const auto [end, ec] = std::from_chars(name.data(), name.data() + name.size(), n);
    return name.size() == 5 && ec == std::errc{} && end == name.data() + name.size() ? n : -1;
}
void discard(const fs::path& path) {
    std::error_code ec;
    fs::remove_all(path, ec);
    if (ec) log::warn(Cat::Saves, "cannot remove {}: {}", path.string(), ec.message());
}
} // namespace

std::string slot_name(int number) { return std::format("{:05}", number); }

std::string automatic_name(int level) {
    // The titles on the loading pictures. Levels without one are named after their folder; 303 as in a saved game of the disc.
    static constexpr std::pair<int, const char*> names[] = {
        {101, "South Beach"}, {102, "Caves"}, {103, "Ship"}, {104, "Back Beach"}, {201, "The Cliff"}, {301, "The Desert"}, {302, "Underworld"},
        {303, "Scorpion Lair"}, {304, "Wrath Peak"}, {401, "The Jungle"}, {402, "Burial Maze"}, {403, "Swamp"}, {501, "Temple"}, {502, "Trap"},
        {601, "Nazi Fortress"}, {602, "Laboratory"}, {603, "Nazi Bridge"}, {604, "Archive"}, {701, "Mt. Diablo"}, {801, "The Keep"}, {802, "The Keep 2"},
        {803, "East Beach"}};
    const auto found = std::ranges::find(names, level, &std::pair<int, const char*>::first);
    return std::format("Auto {}", level) + (found == std::end(names) ? "" : std::string(" ") + found->second);
}

std::vector<int> automatic_slots(const fs::path& root) {
    std::vector<std::pair<fs::file_time_type, int>> found;
    for (const auto& folder : entries(root)) {
        const int n = slot_number(folder);
        std::error_code ec;
        if (n < first_automatic || n >= first_automatic + max_automatic) continue;
        if (const auto time = fs::last_write_time(folder / kSaveFile, ec); !ec) found.emplace_back(time, n);
    }
    std::ranges::sort(found, std::greater{});
    std::vector<int> out;
    for (const auto& f : found) out.push_back(f.second);
    return out;
}
int next_automatic(const std::vector<int>& newest_first, int count) {
    if (newest_first.size() >= size_t(count)) return newest_first[size_t(count) - 1];
    int n = first_automatic;
    while (std::ranges::contains(newest_first, n)) ++n;
    return n;
}

std::string find_damage(const fs::path& slot, const fs::path& level_files) {
    const auto data = read_file(slot / kSaveFile);
    std::string why;
    if (!formats::parse_saved_game(data, why)) return std::string(kSaveFile) + ": " + why;
    for (const auto& file : entries(level_files)) {
        if (!is_level_file(file)) continue;
        std::error_code a, b;
        const auto copy = resolve_nocase(slot, file.filename().string());
        if (!copy || fs::file_size(*copy, a) != fs::file_size(file, b) || a || b) return file.filename().string() + " is not complete";
    }
    return {};
}

bool replace_slot(const fs::path& finished, const fs::path& slot, std::string& error) {
    const auto fail = [&](const fs::path& path) { error = path.string() + ": " + std::strerror(errno); return false; };
    // The contents have to be on the disk before the name is.
    for (const auto& file : entries(finished)) if (!sync(file)) return fail(file);
    if (!sync(finished)) return fail(finished);
    std::error_code ec;
    if (!fs::exists(slot, ec)) {
        fs::create_directories(slot.parent_path(), ec);
        if (::rename(finished.c_str(), slot.c_str()) != 0) return fail(slot);
        sync(slot.parent_path().parent_path());
    } else if (::renameat2(AT_FDCWD, finished.c_str(), AT_FDCWD, slot.c_str(), RENAME_EXCHANGE) == 0) {
        sync(slot.parent_path());
        discard(finished);                                     // now the old one
    } else if (errno == EINVAL || errno == ENOSYS) {          // FAT and some network folders cannot exchange; recover() closes the gap
        const fs::path old = finished.parent_path() / "old" / slot.filename();
        fs::create_directories(old.parent_path(), ec);
        if (::rename(slot.c_str(), old.c_str()) != 0) return fail(slot);
        if (::rename(finished.c_str(), slot.c_str()) != 0) {
            fail(slot);
            fs::rename(old, slot, ec);
            return false;
        }
        sync(slot.parent_path());
        discard(old);
    } else return fail(slot);
    sync(slot.parent_path());
    return true;
}

bool back_up(const fs::path& root, const fs::path& backup_dir, std::string& error) {
    const fs::path staging = backup_dir / ".staging-game";
    std::error_code ec;
    fs::remove_all(staging, ec);
    bool any = false;
    for (const auto& folder : entries(root)) {
        const int n = slot_number(folder);
        if (n < 0 || n >= player_slots || !fs::exists(folder / kSaveFile, ec)) continue;
        const fs::path target = staging / "SAVE" / folder.filename();
        fs::create_directories(target, ec);
        for (const auto& file : entries(folder)) {
            if (ec) break;
            // Nobody writes into a finished slot, so both may share the file.
            if (fs::create_hard_link(file, target / file.filename(), ec); !ec) continue;
            if (!fs::copy_file(file, target / file.filename(), ec)) break;
            if (const auto time = fs::last_write_time(file, ec); !ec) fs::last_write_time(target / file.filename(), time, ec);
        }
        if (ec) break;
        any = true;
    }
    if (!ec && any) {
        timespec now{};
        clock_gettime(CLOCK_REALTIME, &now);
        std::tm t{};
        localtime_r(&now.tv_sec, &t);
        fs::rename(staging, backup_dir / std::format("{:04}{:02}{:02}-{:02}{:02}{:02}.{:06}{}", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec,
                                                     now.tv_nsec / 1000, kBackupSuffix), ec);
    }
    if (ec) {
        error = backup_dir.string() + ": " + ec.message();
        discard(staging);
        return false;
    }
    std::vector<fs::path> own;
    for (const auto& folder : entries(backup_dir)) if (folder.filename().string().ends_with(kBackupSuffix)) own.push_back(folder);
    std::ranges::sort(own, std::greater{});
    for (size_t i = kept_backups; i < own.size(); ++i) discard(own[i]);
    return true;
}

void recover(const fs::path& save_dir) {
    const fs::path staging = save_dir / staging_folder;
    std::error_code ec;
    if (!fs::exists(staging, ec)) return;
    const auto root = resolve_nocase(save_dir, "SAVE");
    for (const auto& old : entries(staging / "old"))
        if (root && !fs::exists(*root / old.filename(), ec)) {
            fs::rename(old, *root / old.filename(), ec);
            log::warn(Cat::Saves, "restored {} after an interrupted save", old.filename().string());
        }
    log::warn(Cat::Saves, "a save was interrupted; its files are removed");
    discard(staging);
}
} // namespace saves

namespace {
using namespace guest;
using namespace saves;

constexpr addr kSavePath = 0x459c20, kLevelPath = 0x45a14c; // folders SAVE and IJDATA; 260 characters each
constexpr addr kLevel = 0x51246c;                           // number of the running level
constexpr addr kSaveWanted = 0x512374, kLoadWanted = 0x51236c, kNextLevel = 0x5123f0, kQuitWanted = 0x512464; // done at the end of a step
constexpr addr kPictures = 0x512404;                        // of the level so far, counted to 2
constexpr addr kHero = 0x47d6e8, kLocals = kHero + 0xd4, kGlobals = 0x50d9e0; // object 0, L0 and G0
constexpr addr kDialogs = 0x445ff0, kMarked = 0x445ffc, kPointers = 0x4467fc; // open menus, marked entry, screens with a pointer

// A dialog is an array of entries that ends with one of kind 5. The load dialog: panel, six slots, Load, Cancel, end.
// The pictures of an entry: at rest, marked, pressed, and the saved game's. The boxes at rest are part of the panel.
constexpr uint32_t kEntrySize = 0x19d, kEntryPlain = 1, kEntryMarked = 0x2d, kEntryPicture = 0x85, kEntryX = 0xb1, kEntryY = 0xb5, kEntryKey = 0xc9, kEntryText = 0xd1;
constexpr addr kLoadDialog = 0x465a20;
constexpr uint32_t kLoadButton = 7, kPageEntry = 9, kDialogEntries = 11, kRowHeight = 22;
constexpr addr kSlotList = 0x466a42;
constexpr addr kMainMenuAsks = 0x408b67, kLoadDialogAsks = 0x4089c8 + 5; // return addresses

constexpr uint32_t kSide = formats::thumbnail_side, kPictureBytes = kSide * kSide * 2;
#pragma pack(push, 1)
struct Surface { uint32_t type, w, h, origin_x, origin_y, flags, unused[2], bytes; addr data, palette; };
struct ListEntry { uint32_t used; uint16_t length; char name[81]; Surface picture; };
#pragma pack(pop)
static_assert(sizeof(Surface) == 0x2c && sizeof(ListEntry) == 0x83);

struct GuestMemory {
    char name[88];
    Surface picture;
    uint8_t pixels[kPictureBytes], list_pixels[player_slots][kPictureBytes];
    uint8_t row_pixels[160 * 32 * 2];
    uint8_t dialog[kDialogEntries * kEntrySize];
};

SaveOptions g_options;
win32::Host* g_host = nullptr;
GuestMemory* g_memory = nullptr;
addr g_save = 0, g_list = 0, g_load = 0, g_enter = 0, g_step = 0, g_load_dialog = 0, g_run_dialog = 0, g_draw_dialog = 0, g_film = 0;
int g_start_slot = -1;                                      // until the program has taken it
bool g_entered = false, g_told = false;                     // a level was entered and not saved yet; a failure was shown
int g_steps = 0;                                            // since then
int g_page = 0;                                             // of the load dialog; 0: the player's slots
std::array<int, player_slots> g_shown{};                    // slot numbers of its rows, -1: empty
std::thread g_writer;                                       // puts an automatic save in its place

int local(uint32_t n) { return ref<int16_t>(kLocals + n * 2); }
int global(uint32_t n) { return ref<int16_t>(kGlobals + n * 2); }
fs::path save_root() { return win32::host_path(ptr<char>(kSavePath), true); }
void finish_writing() { if (g_writer.joinable()) g_writer.join(); }
Surface picture_of(uint8_t* pixels) { return {1, kSide, kSide, 0, 0, 1, {}, kPictureBytes, to_guest(pixels), 0}; }

// The program ends itself when it cannot create the file and ignores failed writes, so the space is tested beforehand.
bool has_space(const fs::path& folder, const fs::path& level_files, std::string& why) {
    off_t bytes = 1 << 20;                                   // more than any SAVE.SAV
    std::error_code ec;
    for (const auto& file : entries(level_files)) if (is_level_file(file)) bytes += off_t(fs::file_size(file, ec)) + 4096;
    const fs::path test = folder / "space";
    const int fd = ::open(test.c_str(), O_CREAT | O_WRONLY | O_CLOEXEC, 0644);
    const int e = fd < 0 ? errno : ::posix_fallocate(fd, 0, bytes);
    if (fd >= 0) ::close(fd);
    ::unlink(test.c_str());
    if (e) why = std::strerror(e);
    return e == 0;
}

// Lets the program write the slot into a folder of its own and checks the result. arguments: those of 0x4298c0.
std::string write_slot(const Regs& arguments, const fs::path& staging) {
    std::string why;
    std::error_code ec;
    fs::remove_all(staging, ec);
    fs::create_directories(staging, ec);
    if (ec) return ec.message();
    const fs::path level_files = win32::host_path(ptr<char>(kLevelPath), false);
    if (!has_space(staging, level_files, why)) return why;
    std::array<char, 260> path;
    std::memcpy(path.data(), ptr(kSavePath), path.size());
    std::strcpy(ptr<char>(kSavePath), (std::string(".\\") + staging_folder).c_str());
    call_with(g_save, arguments);
    std::memcpy(ptr(kSavePath), path.data(), path.size());
    return find_damage(staging / slot_name(int(arguments.eax)), level_files);
}
void tell_failure(const std::string& why) {
    log::error(Cat::Saves, "not saved: {}", why);
    g_host->message_box("The game could not be saved: " + why + "\nThe previous version was kept.", "Iron John Hawk: The Shards of Power", 0x10);
}

void on_save(Call& c) { // 0x4298c0(slot, name, picture)
    finish_writing();
    const fs::path staging = g_options.save_dir / staging_folder, root = save_root();
    const std::string name = slot_name(int(c.r.eax));
    std::string why = write_slot(c.r, staging);
    if (why.empty()) {
        std::error_code ec;
        std::string problem;
        if (fs::exists(root / name / "SAVE.SAV", ec) && !back_up(root, g_options.backup_dir, problem)) log::warn(Cat::Saves, "no backup: {}", problem);
        if (replace_slot(staging / name, root / name, why)) log::info(Cat::Saves, "saved {}", (root / name).string());
    }
    std::error_code ec;
    fs::remove_all(staging, ec);
    if (!why.empty()) tell_failure(why);
}

// ---- automatic saves ------------------------------------------------------------------------------------------------
void on_enter(Call& c) { g_entered = true; g_steps = 0; c.r.eax = call_with(g_enter, c.r); }

// The player could save now as well: a living hero, no scene, help page, dialog or film, and nothing else to be done.
bool may_save() {
    return g_steps >= 5 && ref<uint32_t>(kPictures) >= 2 && !ref<uint32_t>(kSaveWanted) && !ref<uint32_t>(kLoadWanted) && !ref<uint32_t>(kNextLevel) && !ref<uint32_t>(kQuitWanted)
        && ref<uint32_t>(kHero) && local(9) > 0 && local(44) == -1            // health; counts down while he dies
        && global(300) == 0 && global(302) == 0 && global(310) != 0           // hero held by a scene, help, inventory allowed
        && ref<int32_t>(kDialogs) == 0 && ref<int32_t>(kPointers) == 0 && !win32::film_playing();
}
void save_automatically() {
    finish_writing();
    const fs::path staging = g_options.save_dir / staging_folder, root = save_root();
    const auto present = automatic_slots(root);
    const int slot = next_automatic(present, g_options.autosaves), level = ref<uint16_t>(kLevel);
    const std::string name = automatic_name(level);
    std::strcpy(g_memory->name, name.c_str());
    if (const win32::Frame f = win32::back_buffer(); f.pixels) // like 0x430054
        for (uint32_t y = 0; y < kSide; ++y)
            for (uint32_t x = 0; x < kSide; ++x)
                std::memcpy(&g_memory->pixels[(y * kSide + x) * 2], f.pixels + y * uint32_t(f.height) / kSide * uint32_t(f.pitch) + x * uint32_t(f.width) / kSide * 2, 2);
    g_memory->picture = picture_of(g_memory->pixels);
    Regs r{};
    r.eax = uint32_t(slot); r.edx = to_guest(g_memory->name); r.ebx = to_guest(&g_memory->picture);
    if (const std::string why = write_slot(r, staging); !why.empty()) {
        std::error_code ec;
        fs::remove_all(staging, ec);
        if (!std::exchange(g_told, true)) tell_failure(why);
        else log::error(Cat::Saves, "no automatic save: {}", why);
        return;
    }
    // Waiting for the disk would be visible, and nobody waits for this save.
    g_writer = std::thread([=, keep = size_t(g_options.autosaves)] {
        std::string why;
        if (replace_slot(staging / slot_name(slot), root / slot_name(slot), why)) log::info(Cat::Saves, "saved {} as {}", name, slot_name(slot));
        else log::error(Cat::Saves, "no automatic save: {}", why);
        for (size_t i = keep; i < present.size(); ++i) {     // the number was lowered
            std::error_code ec;
            fs::rename(root / slot_name(present[i]), staging / slot_name(present[i]), ec);
        }
        std::error_code ec;
        fs::remove_all(staging, ec);
    });
}
void on_step(Call& c) { // 0x42b11c, one step of the level
    ++g_steps;
    if (g_entered && may_save()) { g_entered = false; save_automatically(); }
    c.r.eax = call_with(g_step, c.r);
}

// ---- loading --------------------------------------------------------------------------------------------------------
void on_load(Call& c) { finish_writing(); g_entered = false; c.r.eax = call_with(g_load, c.r); }

std::vector<uint8_t> read_slot(int slot, std::string& why) { // of the player or the disc; empty when it cannot be loaded
    const fs::path file = win32::host_path(std::string(ptr<char>(kSavePath)) + "\\" + slot_name(slot) + "\\SAVE.SAV", false);
    if (file.empty()) { why = "it does not exist"; return {}; }
    auto data = read_file(file);
    if (!formats::parse_saved_game(data, why)) data.clear();
    return data;
}
// In place of 0x429558, which knows only the first slots and ends the program when one is damaged.
void fill_list(ListEntry* list) {
    const auto automatic = g_page ? automatic_slots(save_root()) : std::vector<int>{};
    for (int i = 0; i < player_slots; ++i) {
        ListEntry& e = list[i];
        e = {};
        const size_t index = size_t(g_page - 1) * player_slots + size_t(i);
        int& slot = g_shown[size_t(i)];
        slot = g_page == 0 ? i : index < automatic.size() ? automatic[index] : -1;
        if (slot < 0) continue;
        std::string why;
        const auto data = read_slot(slot, why);
        if (data.empty()) { log::debug(Cat::Saves, "slot {}: {}", slot, why); continue; }
        std::memcpy(&e.length, data.data(), 2);
        std::memcpy(e.name, &data[2], e.length);
        std::memcpy(g_memory->list_pixels[i], &data[2u + e.length], kPictureBytes);
        e.picture = picture_of(g_memory->list_pixels[i]);
        e.used = 1;
    }
}
void on_list(Call& c) { fill_list(ptr<ListEntry>(c.r.eax)); }

// A copy of the load dialog with a seventh row that turns the page.
void add_page_row(int pages) {
    uint8_t* const dialog = g_memory->dialog;
    uint8_t* const row = dialog + kPageEntry * kEntrySize;
    std::memcpy(dialog, ptr(kLoadDialog), kPageEntry * kEntrySize);
    std::memcpy(row, row - 3 * kEntrySize, kEntrySize);     // like the sixth
    row[kEntrySize] = 5;
    const auto number = [](const uint8_t* p) { int32_t v; std::memcpy(&v, p, 4); return v; };
    const auto put = [&](uint32_t offset, int32_t v) { std::memcpy(row + offset, &v, 4); };
    Surface panel, plain;
    std::memcpy(&panel, dialog + kEntryPlain, sizeof panel);
    std::memcpy(&plain, row + kEntryMarked, sizeof plain);
    const uint32_t x = uint32_t(number(row + kEntryX) - number(dialog + kEntryX)), y = uint32_t(number(row + kEntryY) - number(dialog + kEntryY));
    if (panel.type <= 2 && x + plain.w <= panel.w && y + plain.h <= panel.h && plain.w * plain.h * 2 <= sizeof g_memory->row_pixels) {
        for (uint32_t line = 0; line < plain.h; ++line)
            std::memcpy(g_memory->row_pixels + line * plain.w * 2, ptr<uint8_t>(panel.data) + ((y + line) * panel.w + x) * 2, plain.w * 2);
        plain = {1, plain.w, plain.h, 0, 0, 1, {}, plain.w * plain.h * 2, to_guest(g_memory->row_pixels), 0};
        std::memcpy(row + kEntryPlain, &plain, sizeof plain);
    }
    put(kEntryY, number(row + kEntryY) + kRowHeight);
    put(kEntryKey, 0);
    std::memset(row + kEntryPicture, 0, sizeof(Surface));
    std::strcpy(reinterpret_cast<char*>(row + kEntryText), g_page == 0 ? "Automatic saves" : g_page + 1 < pages ? "More automatic saves" : "Your own saves");
}
void on_load_dialog(Call& c) { // 0x408884(picture, slot): 1 when one was chosen
    const addr chosen = c.r.edx;
    if (g_start_slot >= 0) { ref<int32_t>(chosen) = std::exchange(g_start_slot, -1); c.r.eax = 1; return; }
    finish_writing();
    g_page = 0;
    c.r.eax = call_with(g_load_dialog, c.r);
    if (c.r.eax) ref<int32_t>(chosen) = g_shown[size_t(ref<int32_t>(chosen))];
}
void on_dialog(Call& c) { // 0x40940c(dialog): number of the entry that was chosen
    if (g_start_slot >= 0 && c.r.eip == kMainMenuAsks) { c.r.eax = 2; return; } // Load Game
    if (c.r.eip != kLoadDialogAsks) { c.r.eax = call_with(g_run_dialog, c.r); return; }
    const int automatic = g_options.autosaves ? int(automatic_slots(save_root()).size()) : 0, pages = 1 + (automatic + player_slots - 1) / player_slots;
    Regs r = c.r;
    if (pages > 1) r.eax = to_guest(g_memory->dialog);
    for (;;) {
        if (pages > 1) add_page_row(pages);
        const uint32_t chosen = call_with(g_run_dialog, r);
        if (chosen == kPageEntry || (chosen == kLoadButton && ref<uint32_t>(kMarked) == kPageEntry)) {
            g_page = (g_page + 1) % pages;
            auto* list = ptr<ListEntry>(kSlotList);
            fill_list(list);
            for (uint32_t i = 0; i < player_slots; ++i) {
                const addr entry = kLoadDialog + (i + 1) * kEntrySize;
                std::strcpy(ptr<char>(entry + kEntryText), list[i].name);
                ref<Surface>(entry + kEntryPicture) = list[i].picture;
            }
            continue;
        }
        c.r.eax = chosen;
        return;
    }
}
void on_draw_dialog(Call& c) { if (g_start_slot < 0) c.r.eax = call_with(g_draw_dialog, c.r); }
void on_film(Call& c) { if (g_start_slot < 0) c.r.eax = call_with(g_film, c.r); }
} // namespace

bool install_saves(const SaveOptions& options, win32::Host& host, std::string& error) {
    g_options = options;
    g_options.autosaves = std::clamp(options.autosaves, 0, max_automatic);
    g_host = &host;
    recover(options.save_dir);
    if (options.load_slot >= 0) {
        const fs::path file = win32::host_path("SAVE\\" + slot_name(options.load_slot) + "\\SAVE.SAV", false);
        std::string why = "it does not exist";
        if (file.empty() || !formats::parse_saved_game(read_file(file), why)) {
            error = std::format("Saved game {} cannot be loaded: {}", options.load_slot, why);
            return false;
        }
        g_start_slot = options.load_slot;
        g_draw_dialog = hook(0x4090a0, "draw dialog", &on_draw_dialog, 0, 7);
        g_film = hook(0x427bc4, "film", &on_film, 0, 6);
    }
    g_memory = ptr<GuestMemory>(alloc(sizeof(GuestMemory)));
    g_save = hook(0x4298c0, "save game", &on_save, 0, 10);
    g_load = hook(0x429ad8, "load game", &on_load, 0, 6);
    g_list = hook(0x429558, "list saved games", &on_list, 0, 5);
    g_load_dialog = hook(0x408884, "load dialog", &on_load_dialog, 0, 5);
    g_run_dialog = hook(0x40940c, "run dialog", &on_dialog, 0, 6);
    if (g_options.autosaves) {
        g_enter = hook(0x428ff4, "enter level", &on_enter, 0, 6);
        g_step = hook(0x42b11c, "step", &on_step, 0, 7);
    }
    return true;
}
} // namespace ijh::game
