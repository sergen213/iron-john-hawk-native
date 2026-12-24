#include "launcher/saves.h"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <fcntl.h>
#include <format>
#include <fstream>
#include <iterator>
#include <strings.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include "core/paths.h"
#include "formats/save.h"

namespace fs = std::filesystem;
namespace ijh::launcher::saves {
namespace {
constexpr const char* kFolder = "SAVE";
constexpr const char* kAutomatic = "-auto";

std::string slot_name(int number) { return std::format("{:05}", number); }
int slot_number(const fs::path& folder) {
    const std::string name = folder.filename();
    int n = -1;
    const auto [end, ec] = std::from_chars(name.data(), name.data() + name.size(), n);
    const bool known = (n >= 0 && n < slot_count) || (n >= first_automatic && n < first_automatic + automatic_count);
    return name.size() == 5 && ec == std::errc{} && end == name.data() + name.size() && known ? n : -1;
}
std::time_t written(const fs::path& file) {
    struct stat st{};
    return ::stat(file.c_str(), &st) == 0 ? st.st_mtime : 0;
}
// "LEVELS\1BEACH\BEACH\LEVEL.TXT" -> "Beach"
std::string level_name(std::string_view path) {
    const auto first = path.find('\\'), second = first == path.npos ? path.npos : path.find('\\', first + 1);
    if (second == path.npos) return std::string(path);
    std::string name(path.substr(first + 1, second - first - 1));
    name.erase(0, std::min(name.find_first_not_of("0123456789"), name.size()));
    for (size_t i = 0; i < name.size(); ++i) name[i] = char(i ? std::tolower(static_cast<unsigned char>(name[i])) : std::toupper(static_cast<unsigned char>(name[i])));
    return name;
}

Slot read_slot(const fs::path& folder, int number) {
    Slot slot;
    slot.number = number;
    slot.folder = folder;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type;
        if (!it->is_regular_file(type)) continue;
        const auto size = it->file_size(type);
        slot.bytes += type ? 0 : size;
        const std::string extension = it->path().extension();
        slot.levels += strcasecmp(extension.c_str(), ".lvl") == 0;
    }
    const auto file = resolve_nocase(folder, "SAVE.SAV");
    if (!file) { slot.problem = "SAVE.SAV is missing"; return slot; }
    slot.time = written(*file);
    std::ifstream in(*file, std::ios::binary);
    const std::vector<char> data{std::istreambuf_iterator<char>(in), {}};
    const formats::Bytes bytes(reinterpret_cast<const uint8_t*>(data.data()), data.size());
    if (auto header = formats::parse_saved_game_header(bytes, slot.problem)) {
        slot.name = std::move(header->name);
        slot.level = level_name(header->level_path);
        slot.thumbnail = std::move(header->thumbnail);
    }
    if (std::string why; slot.problem.empty() && !formats::parse_saved_game(bytes, why)) slot.problem = why;
    return slot;
}
std::vector<Slot> read_slots(const fs::path& root) {
    std::vector<Slot> out;
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        if (std::error_code type; it->is_directory(type))
            if (const int n = slot_number(it->path()); n >= 0) out.push_back(read_slot(it->path(), n));
    std::ranges::sort(out, {}, &Slot::number);
    return out;
}
bool leftover(const Slot& s) { return s.time == 0; } // a folder without SAVE.SAV
std::vector<Slot> own_slots(const fs::path& save_dir) {
    auto out = read_slots(find_slots(save_dir));
    std::erase_if(out, [](const Slot& s) { return leftover(s) || s.automatic(); });
    return out;
}
std::vector<Slot> foreign_slots(const fs::path& root) {
    auto out = read_slots(root);
    std::erase_if(out, [](const Slot& s) { return s.automatic(); });
    return out;
}

// The game holds this lock while it runs (src/app/main.cpp).
class Lock {
public:
    explicit Lock(const fs::path& save_dir) {
        std::error_code ec;
        fs::create_directories(save_dir, ec);
        fd_ = ::open((save_dir / ".lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
        held_ = fd_ < 0 || ::flock(fd_, LOCK_EX | LOCK_NB) == 0; // a folder that cannot be written fails later with its own message
    }
    ~Lock() { if (fd_ >= 0) ::close(fd_); }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
    bool held() const { return held_; }
private:
    int fd_ = -1;
    bool held_ = false;
};
Outcome running() { return {.error = "The game is running. Close it first.", .game_running = true, .copied = 0, .damaged = {}, .backup = {}}; }

void copy_slot(const Slot& from, const fs::path& to, std::error_code& ec) {
    fs::create_directories(to, ec);
    if (ec) return;
    for (fs::directory_iterator it(from.folder, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string extension = it->path().extension();
        if (strcasecmp(extension.c_str(), ".lvl") != 0 && strcasecmp(extension.c_str(), ".sav") != 0) continue;
        const fs::path target = to / it->path().filename();
        fs::copy_file(it->path(), target, ec);
        if (ec) return;
        if (const auto time = fs::last_write_time(it->path(), ec); !ec) fs::last_write_time(target, time, ec); // the list shows it
        if (ec) return;
        fs::permissions(target, fs::perms::owner_write, fs::perm_options::add, ec); // copies from a disc are read-only
        if (ec) return;
    }
}

std::string stamp() {
    const std::time_t now = std::time(nullptr);
    std::tm t{};
    localtime_r(&now, &t);
    return std::format("{:04}{:02}{:02}-{:02}{:02}{:02}", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
}

// Copies into a hidden folder first, so that an interrupted copy never looks like a backup.
Outcome store(const std::vector<Slot>& slots, const fs::path& backups, const std::string& suffix) {
    Outcome out;
    std::error_code ec;
    const fs::path staging = backups / (".staging-" + std::to_string(::getpid()));
    fs::remove_all(staging, ec);
    for (const auto& slot : slots) {
        copy_slot(slot, staging / kFolder / slot_name(slot.number), ec);
        if (ec) break;
        ++out.copied;
    }
    const std::string base = stamp();
    for (int i = 0; !ec && out.backup.empty(); ++i) {
        const fs::path target = backups / (base + (i ? "." + std::to_string(i) : "") + suffix);
        if (fs::exists(target, ec)) continue;
        fs::rename(staging, target, ec);
        if (!ec) out.backup = target;
    }
    if (ec) {
        out.error = backups.string() + ": " + ec.message();
        fs::remove_all(staging, ec);
    }
    return out;
}

struct Placement { const Slot* from; int to; };
// Puts every placement beside the present slots first; only then are folders exchanged.
bool place(const std::vector<Placement>& placements, const fs::path& root, std::string& error) {
    std::error_code ec, ignored;
    fs::create_directories(root, ec);
    const fs::path staging = root / ".new", old = root / ".old";
    fs::remove_all(staging, ignored);
    fs::remove_all(old, ignored);
    if (!ec) fs::create_directories(old, ec);
    for (const auto& p : placements) if (!ec) copy_slot(*p.from, staging / slot_name(p.to), ec);
    for (const auto& p : placements) {
        const std::string name = slot_name(p.to);
        if (!ec && fs::exists(root / name, ec)) fs::rename(root / name, old / name, ec);
        if (ec) break;
        fs::rename(staging / name, root / name, ec);
        if (ec) { fs::rename(old / name, root / name, ignored); break; }
    }
    if (ec) error = root.string() + ": " + ec.message();
    fs::remove_all(staging, ignored);
    fs::remove_all(old, ignored);
    return !ec;
}
fs::path slots_root(const fs::path& save_dir) {
    const auto known = resolve_nocase(save_dir, kFolder);
    return known ? *known : save_dir / kFolder;
}
std::vector<int> free_slots(const fs::path& save_dir) {
    const auto own = own_slots(save_dir);
    std::vector<int> out;
    for (int i = 0; i < slot_count; ++i)
        if (!std::ranges::contains(own, i, &Slot::number)) out.push_back(i);
    return out;
}
} // namespace

fs::path find_slots(const fs::path& folder) {
    const auto has_slots = [](const fs::path& root) {
        std::error_code ec;
        for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
            if (std::error_code type; it->is_directory(type) && slot_number(it->path()) >= 0) return true;
        return false;
    };
    if (folder.empty()) return {};
    if (has_slots(folder)) return folder;
    const auto inside = resolve_nocase(folder, kFolder);
    return inside && has_slots(*inside) ? *inside : fs::path{};
}

std::vector<Slot> list(const fs::path& save_dir, const fs::path& game_dir) {
    auto out = read_slots(find_slots(save_dir));
    std::erase_if(out, leftover);
    for (auto& slot : foreign_slots(find_slots(game_dir)))
        if (!std::ranges::contains(out, slot.number, &Slot::number)) { slot.own = false; out.push_back(std::move(slot)); }
    std::ranges::sort(out, [](const Slot& a, const Slot& b) {
        if (a.automatic() != b.automatic()) return b.automatic();
        return a.automatic() && a.time != b.time ? a.time > b.time : a.number < b.number;
    });
    return out;
}
const Slot* newest(const std::vector<Slot>& slots) {
    const Slot* best = nullptr;
    for (const auto& s : slots) if (s.own && s.problem.empty() && (!best || s.time > best->time)) best = &s;
    return best;
}

bool fits(const fs::path& from, const fs::path& save_dir) {
    const auto source = foreign_slots(find_slots(from));
    return size_t(std::ranges::count_if(source, [](const Slot& s) { return s.problem.empty(); })) <= free_slots(save_dir).size();
}

Outcome import(const fs::path& from, const fs::path& save_dir, const fs::path& backups, bool replace) {
    const fs::path source = find_slots(from), root = slots_root(save_dir);
    Outcome out;
    std::error_code ec;
    if (source.empty()) { out.error = "There are no saved games of Iron John Hawk in this folder."; return out; }
    if (fs::equivalent(source, root, ec)) { out.error = "These are already your saves."; return out; }
    const Lock lock(save_dir);
    if (!lock.held()) return running();
    const auto slots = foreign_slots(source);
    auto free = free_slots(save_dir);
    std::vector<Placement> placements;
    std::vector<const Slot*> moved;
    for (const auto& s : slots) {
        if (!s.problem.empty()) out.damaged.push_back(s.number);
        else if (replace) placements.push_back({&s, s.number});
        else if (std::erase(free, s.number)) placements.push_back({&s, s.number});
        else moved.push_back(&s);
    }
    for (const Slot* s : moved) {
        if (free.empty()) { out.error = "There are not enough free slots."; return out; }
        placements.push_back({s, free.front()});
        free.erase(free.begin());
    }
    if (placements.empty()) { out.error = "None of the saved games can be read."; return out; }
    if (const auto present = own_slots(save_dir); !present.empty()) {
        const auto kept = store(present, backups, kAutomatic);
        if (!kept) { out.error = kept.error; return out; }
        out.backup = kept.backup;
    }
    if (place(placements, root, out.error)) out.copied = int(placements.size());
    return out;
}

Outcome backup(const fs::path& save_dir, const fs::path& backups) {
    const auto slots = own_slots(save_dir);
    if (slots.empty()) return {.error = "There are no saves to back up.", .game_running = false, .copied = 0, .damaged = {}, .backup = {}};
    const Lock lock(save_dir);
    return lock.held() ? store(slots, backups, {}) : running();
}

Outcome restore(const fs::path& from, const fs::path& save_dir, const fs::path& backups) {
    const auto slots = own_slots(from);
    Outcome out;
    if (slots.empty()) { out.error = "This backup holds no saves."; return out; }
    const Lock lock(save_dir);
    if (!lock.held()) return running();
    const auto present = own_slots(save_dir);
    if (!present.empty()) {
        const auto kept = store(present, backups, kAutomatic);
        if (!kept) return kept;
        out.backup = kept.backup;
    }
    std::vector<Placement> placements;
    for (const auto& s : slots) placements.push_back({&s, s.number});
    if (!place(placements, slots_root(save_dir), out.error)) return out;
    std::error_code ec;
    for (const auto& s : present) // saves that are newer than the backup; the automatic backup has them
        if (!std::ranges::contains(slots, s.number, &Slot::number)) fs::remove_all(s.folder, ec);
    if (ec) out.error = ec.message();
    out.copied = int(placements.size());
    return out;
}

std::vector<Backup> list_backups(const fs::path& backups) {
    std::vector<Backup> out;
    std::error_code ec;
    for (fs::directory_iterator it(backups, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename();
        const fs::path root = find_slots(it->path());
        if (name.starts_with('.') || root.empty()) continue;
        Backup b{.folder = it->path(), .time = 0, .automatic = name.ends_with(kAutomatic), .saves = 0};
        std::tm t{};
        if (::strptime(name.c_str(), "%Y%m%d-%H%M%S", &t)) { t.tm_isdst = -1; b.time = std::mktime(&t); }
        std::error_code inner;
        for (const auto& slot : fs::directory_iterator(root, inner)) { const int n = slot_number(slot.path()); b.saves += n >= 0 && n < slot_count; }
        out.push_back(std::move(b));
    }
    std::ranges::sort(out, std::ranges::greater{}, &Backup::folder);
    return out;
}
} // namespace ijh::launcher::saves
