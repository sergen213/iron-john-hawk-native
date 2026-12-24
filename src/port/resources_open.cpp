// Finds the files that the game names, loose or in an archive, and reads them.
#include "core/log.h"
#include "port/resources.h"
#include <cstring>
#include <utility>

namespace ijh::port::resource {
using namespace guest;
namespace {
constexpr uint32_t kMagic = 0xe00ee00e;
constexpr addr kFolders = 0x4ee220;               // to look in, one after the other; an empty text ends them
constexpr uint32_t kFolderLength = 0x104, kFolderCount = 4;
uint32_t& folder_count() { return ref<uint32_t>(0x4ee634); }
int32_t& bytes_read() { return ref<int32_t>(0x4468c4); }     // for the loading bar
int32_t& characters_read() { return ref<int32_t>(0x4468c8); }

void capitals(char* text) { for (; *text; ++text) if (*text >= 'a' && *text <= 'z') *text = char(*text - 32); }

void start_folders() {
    folder_count() = 1;
    std::strcpy(ptr<char>(kFolders), ".\\");
    for (uint32_t n = 1; n < kFolderCount; ++n) *ptr<char>(kFolders + n * kFolderLength) = 0;
    ref<uint32_t>(0x4468cc) = 1;
}
std::string in_folder(const char* folder, const std::string& name) {
    std::string path = folder;
    if (!path.ends_with('\\')) path += '\\';
    return path + name;
}
bool has_file(const char* folder, const std::string& archive_name, const char* name) {
    const std::string path = in_folder(folder, archive_name);
    const files::Stream a = archive::open(path.c_str());
    if (!a) return false;
    const bool found = archive::check_and_find(a, name);
    archive::close(a);
    return found;
}
// LEVELS\1BEACH\BEACH\X.TGA is X.TGA in LEVELS\1BEACH\BEACH.GOB, or BEACH\X.TGA in LEVELS\1BEACH.GOB, or 1BEACH\BEACH\X.TGA
// in LEVELS.GOB. `path` becomes that of the archive and `inside` the rest.
File::Kind find_file(const char* name, char* path, char* inside) {
    if (files::exists(name)) { std::strcpy(path, name); *inside = 0; return File::Loose; }
    const std::string whole_name = name;
    const size_t name_at = whole_name.find_last_of("\\:") + 1;  // 0 without a folder
    for (addr place = kFolders; *ptr<char>(place); place += kFolderLength) {
        std::string folder = whole_name.substr(0, name_at), rest = whole_name.substr(name_at);
        while (!folder.empty()) {
            if (folder.ends_with('\\')) folder.pop_back();
            if (folder.empty()) break;
            if (!folder.ends_with(':') && has_file(ptr<char>(place), folder + ".GOB", rest.c_str())) {
                std::strcpy(path, in_folder(ptr<char>(place), folder + ".GOB").c_str());
                use_copy_on_disk(path);
                std::strcpy(inside, rest.c_str());
                return File::InMemory;
            }
            const size_t cut = folder.rfind('\\');
            rest = folder.substr(cut + 1) + '\\' + rest;
            folder.resize(cut == folder.npos ? 0 : cut);
        }
    }
    return File::None;
}
} // namespace

File* open_file(char* name, const char* mode) {
    if (!*mode) give_up("fopen with no mode - check your strings");
    capitals(name);
    char path[0x104], inside[0x104];
    const File::Kind kind = *mode == 'w' ? File::Loose : find_file(name, path, inside);
    if (kind == File::None) return nullptr;
    if (*mode == 'w') std::strcpy(path, name);
    const files::Stream stream = kind == File::Loose ? files::open(path, mode) : archive::open(path);
    const addr block = stream ? allocate(sizeof(File)) : 0;
    if (!block) return nullptr;
    File& f = ref<File>(block);
    f.magic = kMagic;
    f.stream = stream;
    f.kind = kind;
    f.is_open = 1;
    std::strcpy(f.name, kind == File::Loose ? name : path);
    if (kind == File::Loose) return &f;
    f.data = archive::read(stream, inside, *ptr<uint32_t>(block + offsetof(File, bytes)));
    if (f.data) return &f;
    f.kind = File::InArchive;                                 // no memory for the whole file
    if (const ArchiveRecord* const r = archive::check_and_find(stream, inside)) f.record = *r;
    f.start = int32_t(f.record.position);
    files::seek(stream, f.start, files::FromStart);
    return &f;
}
int close_file(File* f) {
    if (!f) return 0;
    int result = 0;
    if (f->kind == File::Loose) result = files::close(f->stream);
    if (f->kind == File::InMemory && f->data) release(ref<addr>(to_guest(f) + offsetof(File, data)));
    if (f->kind == File::InMemory || f->kind == File::InArchive) archive::close(f->stream);
    addr block = to_guest(f);
    release(block);
    return result;
}
int seek(File& f, int32_t offset, uint32_t whence) {
    if (whence == files::FromStart) offset += f.start;
    if (f.kind != File::InMemory) return files::seek(f.stream, offset, whence);
    if (whence == files::FromStart) f.position = offset;
    else if (whence == files::FromHere) f.position += offset;
    else if (whence == files::FromEnd) f.position = int32_t(f.bytes) + offset - 1; // one less than fseek, as in the original
    return 1;                                                 // where fseek says 0
}
int32_t tell(const File& f) { return f.kind == File::InMemory ? f.position : files::tell(f.stream) - f.start; }
uint32_t read(File& f, void* to, uint32_t size, uint32_t count) {
    if (count) {
        if (f.kind != File::InMemory) count = files::read(to, size, count, f.stream);
        else std::memcpy(to, ptr<uint8_t>(f.data) + f.position, size * count); // the end is not looked at
    }
    bytes_read() += int32_t(size * count);
    f.position += int32_t(size * count);
    return count;
}
uint32_t write(File& f, const void* from, uint32_t size, uint32_t count) { return f.kind == File::InMemory ? 0 : files::write(from, size, count, f.stream); }
int get(File& f) {
    if (f.kind == File::InMemory) return uint32_t(f.position) < f.bytes ? ptr<uint8_t>(f.data)[f.position++] : -1;
    if (f.kind == File::InArchive) {
        f.unknown_240 = 1;
        ++f.position;
        if (f.has_pushed == 1) { f.has_pushed = 0; ++characters_read(); return std::exchange(f.pushed, uint8_t(0)); }
        if (f.position > 0 && uint64_t(f.position) >= f.record.stored) return -1;  // so the last character is never read
    }
    ++characters_read();
    return files::get(f.stream);
}

bool at_end(const File& f) {
    if (f.kind == File::InMemory) return uint32_t(f.position) >= f.bytes;
    if (f.kind == File::InArchive) return f.position > 0 && uint64_t(f.position) > f.record.stored;
    return files::at_end(f.stream);
}

namespace {
void unget(int c, File& f) {
    if (f.kind == File::InMemory && !f.position) return;
    --characters_read();
    if (f.kind == File::InMemory) --f.position;               // whatever the character is
    else if (f.kind == File::InArchive) { f.pushed = uint8_t(c); f.has_pushed = 1; --f.position; }
    else files::unget(c, f.stream);
}
int32_t read_so_far(uint32_t what) {              // 0: all, 1: read as bytes, 2: as characters
    const int32_t n = what == 0 ? bytes_read() + characters_read() : what == 1 ? bytes_read() : what == 2 ? characters_read() : int32_t(what);
    return what <= 2 && n < 0 ? 0 : n;
}

File& file(uint32_t a) { return ref<File>(a); }
template <uint32_t Regs::* R> void add_file(const Call& c, Outputs& out) { out.push_back({c.r.*R, sizeof(File)}); }
void found_names(const Call& c, Outputs& out) { out.push_back({c.r.edx, 0x104}); out.push_back({c.r.ebx, 0x104}); }
constexpr Function kFunctions[] = {
    {.where = 0x4180cc, .name = "nothing read yet", .run = [](Call&) { bytes_read() = characters_read() = 0; }, .prologue = 9, .result = 0},
    {.where = 0x4180e0, .name = "bytes read so far", .run = [](Call& c) { c.r.eax = uint32_t(read_so_far(c.r.eax)); }, .prologue = 8},
    {.where = 0x418248, .name = "start of the folders", .run = [](Call&) { start_folders(); }, .prologue = 9, .result = 0},
    {.where = 0x41833c, .name = "is a file in an archive", .run = [](Call& c) { c.r.eax = has_file(ptr<char>(c.r.eax), ptr<char>(c.r.edx), ptr<char>(c.r.ebx)) ? File::InMemory : File::None; }, .prologue = 10},
    {.where = 0x41841c, .name = "find a file", .run = [](Call& c) { c.r.eax = find_file(ptr<char>(c.r.eax), ptr<char>(c.r.edx), ptr<char>(c.r.ebx)); }, .prologue = 7, .outputs = found_names},
    {.where = 0x418750, .name = "open a file", .run = [](Call& c) { c.r.eax = to_guest(open_file(ptr<char>(c.r.eax), ptr<char>(c.r.edx))); }, .prologue = 5, .outputs = [](const Call& c, Outputs& out) { out.push_back(whole(c.r.eax)); }},
    {.where = 0x418b8c, .name = "close a file", .run = [](Call& c) { c.r.eax = uint32_t(close_file(ptr<File>(c.r.eax))); }, .prologue = 7, .outputs = add_file<&Regs::eax>},
    {.where = 0x418c00, .name = "seek", .run = [](Call& c) { c.r.eax = uint32_t(seek(file(c.r.eax), int32_t(c.r.edx), c.r.ebx)); }, .prologue = 5, .outputs = add_file<&Regs::eax>},
    {.where = 0x418c58, .name = "tell", .run = [](Call& c) { c.r.eax = uint32_t(tell(file(c.r.eax))); }, .prologue = 7},
    {.where = 0x418c78, .name = "read", .run = [](Call& c) { c.r.eax = read(file(c.r.ecx), ptr(c.r.eax), c.r.edx, c.r.ebx); }, .prologue = 6, .outputs = [](const Call& c, Outputs& out) { out.push_back({c.r.ecx, sizeof(File)}); out.push_back({c.r.eax, c.r.edx * c.r.ebx}); }},
    {.where = 0x418d08, .name = "write", .run = [](Call& c) { c.r.eax = write(file(c.r.ecx), ptr(c.r.eax), c.r.edx, c.r.ebx); }, .prologue = 5},
    {.where = 0x418d24, .name = "get a character", .run = [](Call& c) { c.r.eax = uint32_t(get(file(c.r.eax))); }, .prologue = 5, .outputs = add_file<&Regs::eax>},
    {.where = 0x418e48, .name = "end of a file", .run = [](Call& c) { const File& f = file(c.r.eax); c.r.eax = !at_end(f) ? 0 : f.kind == File::Loose ? 0x10 : 1; }, .prologue = 5},
    {.where = 0x418ed4, .name = "put a character back", .run = [](Call& c) { unget(int(c.r.eax), file(c.r.edx)); }, .prologue = 9, .result = 0, .outputs = add_file<&Regs::edx>},
};
} // namespace
std::span<const Function> file_functions() { return kFunctions; }
} // namespace ijh::port::resource
