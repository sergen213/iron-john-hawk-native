// Copies of archives: what the program reads from the disc it first copies to the hard disk, keeps a list of the copies with
// the most recently made last, and removes the oldest ones when there is not enough room.
#include "core/log.h"
#include "port/resources.h"
#include "port/resources_trial.h"
#include <algorithm>
#include <cstring>
#include <strings.h>

namespace ijh::port::resource {
using namespace guest;
namespace {
#pragma pack(push, 1)
struct Copy { uint32_t bytes; char path[0x104]; };
struct Catalogue { uint32_t room, count; Ptr<Copy> copies; };
#pragma pack(pop)
constexpr uint32_t kMostCopies = 20;              // that a list on the disk may name
constexpr const char* kLoadingPicture = "MISC\\LOAD2.TGA";

const char* list_path() { return ptr<char>(0x45f5f0); }
char* disk_folder() { return ptr<char>(0x45f6f4); }
char* disc_folder() { return ptr<char>(0x45f7f8); }
addr& catalogue_place() { return ref<addr>(0x45f8fc); }
Catalogue& catalogue() { return ref<Catalogue>(catalogue_place()); }
uint32_t least_free() { return ref<uint32_t>(0x45a35c); }  // settings MinDiskFree and MaxDiskUsed
uint32_t most_used() { return ref<uint32_t>(0x45a040); }

bool is_letter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
// 1 for A. Any path that begins with a letter counts as one with a drive.
uint8_t current_drive() {
    static const addr folder = alloc(0x104);
    const uint32_t length = call(ref<addr>(0x43f514), {0x104, folder});     // GetCurrentDirectoryA
    const char first = *ptr<char>(folder);
    return length && is_letter(first) ? uint8_t(first) % 32 : 3;
}
uint8_t drive_of(const char* path) { return path && is_letter(*path) ? uint8_t(*path) % 32 : current_drive(); }
uint32_t free_space(uint8_t drive) {
    static const addr root = alloc(4), numbers = alloc(16);
    std::memcpy(ptr(root), "?:\\", 4);
    *ptr<char>(root) = char(drive % 32 + '@');
    call(ref<addr>(0x43f528), {root, numbers, numbers + 4, numbers + 8, numbers + 12}); // GetDiskFreeSpaceA
    return ref<uint32_t>(numbers) * ref<uint32_t>(numbers + 4) * ref<uint32_t>(numbers + 8);
}
bool can_be_read(const char* path) {
    const files::Stream s = files::open(path, "rb");
    if (s) files::close(s);
    return s;
}
// From the last such character on; the whole text if there is none.
char* from_last(char* text, char c) { char* const at = std::strrchr(text, c); return at ? at : text; }

bool make_catalogue(addr& place) {
    place = allocate(sizeof(Catalogue));
    if (place) ref<Catalogue>(place) = {};
    return place;
}
void read_catalogue(Catalogue& c) {
    const files::Stream s = files::open(list_path(), "rb");
    const bool good = s && files::read(&c.count, 4, 1, s) && c.count >= 1 && c.count <= kMostCopies;
    if (!good) c.count = 0;
    c.room = c.count + 1;
    c.copies.value = allocate(c.room * uint32_t(sizeof(Copy)));
    if (good) files::read(c.copies.get(), sizeof(Copy), c.count, s);
    if (s) files::close(s);
}
void write_catalogue(Catalogue& c) {
    const files::Stream s = files::open(list_path(), "wb");
    if (!s) return;
    files::write(&c.count, 4, 1, s);
    if (c.count) files::write(c.copies.get(), sizeof(Copy), c.count, s);
    files::close(s);
}
void free_catalogue(addr& place) {
    if (!place) return;
    if (Catalogue& c = ref<Catalogue>(place); c.room) release(c.copies.value);
    release(place);
}
uint32_t total(const Catalogue& c) {
    uint32_t bytes = 0;
    for (uint32_t n = 0; n < c.count; ++n) bytes += c.copies.get()[n].bytes;
    log::debug(log::Cat::Simulation, "cache size: {}", bytes);
    return bytes;
}
void drop(Catalogue& c, uint32_t n) {
    if (n < c.count - 1) std::memmove(&c.copies.get()[n], &c.copies.get()[n + 1], (c.count - 1 - n) * sizeof(Copy));
    --c.count;
}

// Removes copies until this archive fits. Returns the size of those that are left.
uint32_t make_room(const char* path) {
    const uint8_t drive = drive_of(disk_folder());
    uint32_t used = total(catalogue());
    const uint32_t needed = files::size(path);
    uint32_t left = free_space(drive);
    if (!left) { log::debug(log::Cat::Simulation, "unable to get free space for drive {}", drive); return 0; }
    while (used && (left - needed < least_free() || used + needed > most_used())) {
        const char* const oldest = catalogue().copies->path;
        log::debug(log::Cat::Simulation, "Decaching {}", oldest);
        files::remove(oldest);
        drop(catalogue(), 0);
        write_catalogue(catalogue());
        used = total(catalogue());
        left = free_space(drive);
    }
    return used;
}
bool add_copy(const char* path, uint32_t bytes) {
    Catalogue& c = catalogue();
    if (c.count && !strcasecmp(path, c.copies.get()[c.count - 1].path)) return false; // already the last
    // As in the original, of two entries in a row for the same file the second stays.
    for (uint32_t n = 0; n < c.count; ++n) if (!strcasecmp(c.copies.get()[n].path, path)) drop(c, n);
    if (c.count >= c.room) {
        const bool had = c.room;
        c.room = c.count + 1;
        const addr larger = allocate(c.room * uint32_t(sizeof(Copy)));
        if (had) {
            std::memcpy(ptr(larger), c.copies.get(), c.count * sizeof(Copy));
            release(c.copies.value);
        }
        c.copies.value = larger;
    }
    Copy& last = c.copies.get()[c.count++];
    last.bytes = bytes;
    std::strcpy(last.path, path);
    write_catalogue(c);
    return true;
}

// Shows a picture meanwhile, in the middle of the screen. The drawing functions are called at their addresses.
bool copy_with_picture(const char* from, const char* to) {
    constexpr addr kPicture = 0x45f5c0;
    const auto original = [](addr f, uint32_t eax = 0, uint32_t edx = 0, uint32_t ebx = 0, uint32_t ecx = 0, std::initializer_list<uint32_t> stack = {}) {
        Regs r{};
        r.eax = eax; r.edx = edx; r.ebx = ebx; r.ecx = ecx;
        call_with(f, r, stack);
    };
    static const addr name = guest::strdup(kLoadingPicture);
    const auto width = ref<int32_t>(0x447050), height = ref<int32_t>(0x447054);
    Surface& picture = ref<Surface>(kPicture);
    original(0x42f5b0, name, kPicture);
    original(0x42d17c, 1);
    original(0x42fea0, 0, 0, uint32_t(width), uint32_t(height), {0});       // black
    original(0x42fe80, (uint32_t(width) - picture.w) >> 1, (uint32_t(height) - picture.h) >> 1, kPicture);
    original(0x42e77c);
    original(0x42ee94);
    const bool copied = files::copy(from, to);
    release_pixels(picture);
    return copied;
}
void start_copies() {
    std::strcpy(disk_folder(), ptr<char>(0x459f34));
    std::strcpy(disc_folder(), ptr<char>(0x459e30));
    std::string list = ptr<char>(0x459f34);
    if (!list.ends_with('\\')) list += '\\';
    std::strcpy(ptr<char>(0x45f5f0), (list + "LEVELS.LCT").c_str());
    make_catalogue(catalogue_place());
    read_catalogue(catalogue());
}
} // namespace

void use_copy_on_disk(char* path) {
    const size_t length = std::strlen(disc_folder());
    if (std::strncmp(path, disc_folder(), length)) return;
    std::string copy = disk_folder();
    if (!copy.ends_with('\\')) copy += '\\';
    const char* const name = from_last(path + length, '\\');
    copy += *name == '\\' ? name + 1 : name;
    if (drive_of(disk_folder()) == drive_of(disc_folder())) return;
    if (can_be_read(copy.c_str())) {
        if (files::size(path) == files::size(copy.c_str())) { std::strcpy(path, copy.c_str()); return; }
        log::debug(log::Cat::Simulation, "Cached file corrupt - recaching");
        files::remove(copy.c_str());
    }
    const uint32_t used = make_room(path), left = free_space(drive_of(disk_folder()));
    if (left - files::size(path) <= least_free() || files::size(path) + used >= most_used()) return;
    copy_with_picture(path, copy.c_str());
    if (!can_be_read(copy.c_str())) return;
    std::strcpy(path, copy.c_str());
    add_copy(copy.c_str(), files::size(path));
}

void use_copy_of_level(const char* archive) {
    char* const path = ptr<char>(0x45fa04);
    std::strcpy(path, archive);
    use_copy_on_disk(path);
}

namespace {
void add_catalogue(addr place, Outputs& out) {
    if (!place) return;
    const Catalogue& c = ref<Catalogue>(place);
    out.push_back({place, sizeof(Catalogue)});
    if (c.room) out.push_back({c.copies.value, c.room * uint32_t(sizeof(Copy))});
}
void given_catalogue(const Call& c, Outputs& out) { add_catalogue(c.r.eax, out); }
void the_catalogue(const Call&, Outputs& out) { add_catalogue(catalogue_place(), out); }
void path_and_catalogue(const Call& c, Outputs& out) { out.push_back({c.r.eax, 0x104}); add_catalogue(catalogue_place(), out); }
void place(const Call& c, Outputs& out) { out.push_back({c.r.eax, 4}); }

constexpr Function kFunctions[] = {
    {.where = 0x405990, .name = "start copies of archives", .run = [](Call&) { start_copies(); }, .prologue = 8, .result = 0},
    {.where = 0x405a84, .name = "end copies of archives", .run = [](Call& c) { free_catalogue(catalogue_place()); c.r.eax = 1; }, .prologue = 5, .outputs = the_catalogue},
    {.where = 0x405b48, .name = "current drive", .run = [](Call& c) { c.r.eax = current_drive(); }, .prologue = 8, .result = 0xff},
    {.where = 0x405be4, .name = "size of a file", .run = [](Call& c) { c.r.eax = files::size(ptr<char>(c.r.eax)); }, .prologue = 5},
    {.where = 0x405c20, .name = "can a file be read", .run = [](Call& c) { c.r.eax = can_be_read(ptr<char>(c.r.eax)); }, .prologue = 6},
    {.where = 0x405c4c, .name = "free space of a drive", .run = [](Call& c) { c.r.eax = free_space(uint8_t(c.r.eax)); }, .prologue = 8},
    {.where = 0x405dec, .name = "copy an archive", .run = [](Call& c) { c.r.eax = copy_with_picture(ptr<char>(c.r.eax), ptr<char>(c.r.edx)); }, .prologue = 6},
    {.where = 0x405eb0, .name = "from the last character", .run = [](Call& c) { c.r.eax = to_guest(from_last(ptr<char>(c.r.eax), char(c.r.edx))); }, .prologue = 6},
    {.where = 0x405ef8, .name = "make a list of copies", .run = [](Call& c) { c.r.eax = make_catalogue(ref<addr>(c.r.eax)); }, .prologue = 8, .outputs = place},
    {.where = 0x405f2c, .name = "read the list of copies", .run = [](Call& c) { read_catalogue(ref<Catalogue>(c.r.eax)); c.r.eax = 1; }, .prologue = 6, .outputs = [](const Call& c, Outputs& out) { out.push_back({c.r.eax, sizeof(Catalogue)}); }},
    {.where = 0x406008, .name = "write the list of copies", .run = [](Call& c) { write_catalogue(ref<Catalogue>(c.r.eax)); c.r.eax = 1; }, .prologue = 6},
    {.where = 0x406070, .name = "size of all copies", .run = [](Call& c) { c.r.eax = total(ref<Catalogue>(c.r.eax)); }, .prologue = 5},
    {.where = 0x4060b8, .name = "drop a copy from the list", .run = [](Call& c) { drop(ref<Catalogue>(c.r.eax), c.r.edx); }, .prologue = 5, .result = 0, .outputs = given_catalogue},
    {.where = 0x40612c, .name = "make room for an archive", .run = [](Call& c) { c.r.eax = make_room(ptr<char>(c.r.eax)); }, .prologue = 7, .outputs = the_catalogue},
    {.where = 0x406220, .name = "add a copy to the list", .run = [](Call& c) { c.r.eax = add_copy(ptr<char>(c.r.eax), c.r.edx); }, .prologue = 6, .outputs = the_catalogue},
    {.where = 0x4063b4, .name = "use the copy of an archive", .run = [](Call& c) { use_copy_on_disk(ptr<char>(c.r.eax)); }, .prologue = 5, .result = 0, .outputs = path_and_catalogue},
    {.where = 0x4065bc, .name = "use the copy of a level", .run = [](Call& c) { use_copy_of_level(ptr<char>(c.r.eax)); }, .prologue = 7, .result = 0, .outputs = the_catalogue,
     .vary = [](std::mt19937& random, Regs&) { rehearse_files(random); rehearse_pictures(random); rehearse_animations(random); }, .variations = 1},
};
} // namespace
std::span<const Function> disc_functions() { return kFunctions; }
} // namespace ijh::port::resource
