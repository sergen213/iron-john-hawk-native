// GOB archives. src/formats/gob.h describes the format; its reader is not used here, because the index of an open archive
// lies in the program's memory, with all its oddities, as long as the comparison needs it there.
#include "core/log.h"
#include "port/resources.h"
#include <cstring>

namespace ijh::port::resource {
using namespace guest;
namespace {
#pragma pack(push, 1)
struct Header { char tag[4]; uint32_t version; uint64_t unused, index; };
#pragma pack(pop)
static_assert(sizeof(Header) == 0x18);

int32_t& archive_count() { return ref<int32_t>(0x464c74); }
int32_t& last_found() { return ref<int32_t>(0x464c70); }     // number of a record; the next file is often the same again
std::span<Archive> archives() { return {ptr<Archive>(0x460770), size_t(std::max(archive_count(), 0))}; }

bool read_header(files::Stream s, Header& to) { files::seek(s, 0, files::FromStart); return files::read(&to, sizeof to, 1, s) != 0; }
addr read_index(files::Stream s, uint64_t position) {
    constexpr uint32_t kFirst = sizeof(ArchiveIndex);         // with one record; an index without any counts as damaged
    ArchiveIndex first;
    files::seek(s, int32_t(position), files::FromStart);
    if (!files::read(&first, kFirst, 1, s)) return 0;
    const uint32_t bytes = kFirst + uint32_t(first.count - 1) * uint32_t(sizeof(ArchiveRecord));
    addr index = allocate(bytes);
    if (!index) return 0;
    files::seek(s, int32_t(position), files::FromStart);
    if (!files::read(ptr(index), bytes, 1, s)) release(index);
    return index;
}
const ArchiveIndex* index_of(files::Stream s) {
    for (const Archive& a : archives()) if (a.stream == s) return a.index.get();
    return nullptr;
}
void forget(Archive& a) { a.users = 0; a.stream = 0; a.name[0] = 0; }
void forget_all() {
    archive_count() = 0;
    for (Archive& a : std::span(ptr<Archive>(0x460770), 64)) forget(a);
}
} // namespace
void archive::close_all() {
    for (Archive& a : archives()) {
        a.users = 0;
        addr index = a.index.value;
        if (a.owns_index && index) release(index);
        files::close(a.stream);
        forget(a);
    }
    archive_count() = 0;
}
namespace {
void report_open() { for (const Archive& a : archives()) log::debug(log::Cat::Simulation, "unclosed gob file {}", a.name); }
} // namespace

namespace archive {
files::Stream open(const char* path) {
    for (Archive& a : archives()) if (!a.users && !std::strcmp(a.name, path)) { ++a.users; return a.stream; }
    if (!files::exists(path)) return 0;
    // Still in use by someone else, so another stream is needed. As in the original there is no check for a 65th.
    Archive& a = ref<Archive>(0x460770 + addr(archive_count()) * addr(sizeof(Archive)));
    a.stream = files::open(path, "rb");
    if (!a.stream) give_up(std::string("Unable to open GOB file ") + path);
    std::strcpy(a.name, path);
    a.index.value = 0; a.owns_index = 0;
    a.users = 1;
    for (const Archive& other : archives()) if (!std::strcmp(other.name, path)) { a.index = other.index; break; }
    if (Header h; !a.index && read_header(a.stream, h)) {
        a.index.value = read_index(a.stream, h.index);
        a.owns_index = 1;
    }
    ++archive_count();
    return a.stream;
}
void close(files::Stream s) { for (Archive& a : archives()) if (a.stream == s) { --a.users; return; } }

const ArchiveRecord* find(files::Stream s, const char* name) {
    const ArchiveIndex* const index = index_of(s);
    if (!index || int64_t(index->count) <= 0) { log::debug(log::Cat::Simulation, "unable to find index"); return nullptr; }
    const int32_t count = int32_t(index->count);
    const auto found = [&](int32_t n) { last_found() = n; return &index->records[n]; };
    if (const int32_t n = last_found(); n >= 0 && n < count && !std::strcmp(name, index->records[n].name)) return found(n);
    for (int32_t from = 0, to = count; from < to;) {
        const int32_t middle = from + (to - from) / 2, order = std::strcmp(name, index->records[middle].name);
        if (!order) return found(middle);
        if (order < 0) to = middle; else from = middle + 1;
    }
    for (int32_t n = 0; n < count; ++n) if (!std::strcmp(name, index->records[n].name)) {
        // The original could look further in a folder's own index, but asks for that only where the name has no folder.
        if ((index->records[n].flags & ArchiveRecord::Folder) && !std::strchr(name, '\\')) { log::debug(log::Cat::Simulation, "GOB: Resource {} is a subdirectory", name); return nullptr; }
        log::debug(log::Cat::Simulation, "GOB file index may be unsorted (locating {})", name);
        return found(n);
    }
    log::debug(log::Cat::Simulation, "Gobbet not found: {}", name);
    return nullptr;
}
const ArchiveRecord* check_and_find(files::Stream s, const char* name) { Header h; return read_header(s, h) ? find(s, name) : nullptr; }
addr read(files::Stream s, const char* name, uint32_t& bytes) {
    const ArchiveRecord* const r = check_and_find(s, name);
    if (!r) { log::debug(log::Cat::Simulation, "Unable to open resource {}", name); return 0; }
    const uint32_t stored = uint32_t(r->stored), position = uint32_t(r->position);
    const bool packed = r->flags & ArchiveRecord::Packed;
    bytes = packed ? uint32_t(r->bytes) : stored;
    addr raw = allocate(stored);
    if (!raw) return 0;
    const addr unpacked = packed ? allocate(bytes) : raw;
    files::seek(s, int32_t(position), files::FromStart);
    files::read(ptr(raw), stored, 1, s);
    if (packed) release(raw);                                 // the original has no unpacker and gives an empty block
    return unpacked;
}
} // namespace archive

namespace {
void record(const Call& c, Outputs& out) { out.push_back({c.r.eax, sizeof(ArchiveRecord)}); }
void size(const Call& c, Outputs& out) { out.push_back({c.r.ebx, 4}); }
void header(const Call& c, Outputs& out) { out.push_back({c.r.edx, sizeof(Header)}); }
bool copy_record(addr to, const ArchiveRecord* r) {
    if (r) std::memcpy(ptr(to), r, sizeof *r);
    return r;
}
constexpr Function kFunctions[] = {
    {.where = 0x4078ec, .name = "forget all archives", .run = [](Call&) { forget_all(); }, .prologue = 10, .result = 0},
    {.where = 0x407918, .name = "report open archives", .run = [](Call&) { report_open(); }, .prologue = 5, .result = 0},
    {.where = 0x40795c, .name = "close all archives", .run = [](Call&) { archive::close_all(); }, .prologue = 5, .result = 0},
    {.where = 0x4079e4, .name = "open an archive", .run = [](Call& c) { c.r.eax = archive::open(ptr<char>(c.r.eax)); }, .prologue = 5},
    {.where = 0x407c1c, .name = "close an archive", .run = [](Call& c) { archive::close(c.r.eax); }, .prologue = 10, .result = 0},
    {.where = 0x407c5c, .name = "read an archive's header", .run = [](Call& c) { c.r.eax = read_header(c.r.eax, ref<Header>(c.r.edx)); }, .prologue = 5, .outputs = header},
    {.where = 0x407dd0, .name = "read an archive's index", .run = [](Call& c) { c.r.eax = read_index(c.r.eax, uint64_t(c.r.ecx) << 32 | c.r.ebx); }, .prologue = 10},
    {.where = 0x407eb4, .name = "index of an archive", .run = [](Call& c) { c.r.eax = to_guest(index_of(c.r.eax)); }, .prologue = 10},
    {.where = 0x407fdc, .name = "find in an archive", .run = [](Call& c) { c.r.eax = copy_record(c.r.eax, archive::find(c.r.edx, ptr<char>(c.r.ebx))); }, .prologue = 10, .stack_arguments = 2, .callee_pops = true, .outputs = record},
    // 0x408414 gives the position in two registers, of which only one can be compared. Its only caller 0x41833c shows it.
    {.where = 0x408474, .name = "record in an archive", .run = [](Call& c) { c.r.eax = copy_record(c.r.eax, archive::check_and_find(c.r.edx, ptr<char>(c.r.ebx))); }, .prologue = 6, .outputs = record},
    {.where = 0x4084b8, .name = "read a file of an archive", .run = [](Call& c) { c.r.eax = archive::read(c.r.eax, ptr<char>(c.r.edx), ref<uint32_t>(c.r.ebx)); }, .prologue = 10, .outputs = size},
};
} // namespace
std::span<const Function> archive_functions() { return kFunctions; }
} // namespace ijh::port::resource
