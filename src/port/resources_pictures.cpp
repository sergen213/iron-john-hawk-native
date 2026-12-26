// Reads pictures, and keeps those of the map's tiles in memory as far as there is room for them.
#include "core/log.h"
#include "port/data.h"
#include "port/resources.h"
#include "port/resources_trial.h"
#include <algorithm>
#include <cstring>
#include <strings.h>

namespace ijh::port::resource {
using namespace guest;
namespace {
constexpr uint16_t kKeyBit = 1;

// From the 5 bits per colour of all files to the format of the screen.
void to_screen_format(std::span<uint16_t> pixels) {
    const PixelFormat f = screen_format();
    for (uint16_t& c : pixels) c = uint16_t((c >> 10 & 31) << f.red | (c >> 5 & 31) << f.green | (c & 31) << f.blue);
}
std::span<uint16_t> pixels_of(const Surface& s) { return {ptr<uint16_t>(s.pixels), size_t(s.w) * s.h}; }

// A row of a packed TGA. A packet that is longer than the rest of its row writes over the row above.
uint32_t unpack_row(File& f, uint8_t* to, uint32_t pixels, uint32_t pixel_bytes) {
    uint32_t done = 0;
    while (int32_t(done) < int32_t(pixels)) {
        const int packet = get(f);
        const uint32_t n = (uint32_t(packet) & 0x7f) + 1, bytes = n * pixel_bytes;
        uint8_t* const at = to + done * pixel_bytes;
        if (packet & 0x80) {                                  // one colour for all
            read(f, at, 1, pixel_bytes);
            for (uint32_t k = pixel_bytes; k < bytes; ++k) at[k] = at[k - pixel_bytes];
        } else read(f, at, 1, bytes);
        done += n;
    }
    return done;
}
#pragma pack(push, 1)
struct TgaHeader { uint8_t comment, has_colours, type, unused[5]; uint16_t x, y, w, h; uint8_t depth, descriptor; };
#pragma pack(pop)
static_assert(sizeof(TgaHeader) == 18);

bool load_tga(File* f, Surface& s) {
    enum : uint8_t { Raw = 2, PackedRows = 10 };
    if (!f) { give_up("GFX: NULL file pointer passed to LoadTGAF."); return false; }
    const auto h = read<TgaHeader>(*f);
    // The original knows a type 0xca as well, but reads its pixels to the wrong place. No file has it.
    if (h.type != Raw && h.type != PackedRows) { give_up("GFX: Unsupported TGA file type detected."); return false; }
    if (h.depth != 16) { give_up("GFX: Invalid pixel depth detected: " + std::to_string(h.depth)); return false; }
    s.type = Surface::Plain;
    s.w = h.w; s.h = h.h;
    s.origin_x = h.x; s.origin_y = h.y;
    s.flags = 0;
    const uint32_t row = s.w * 2;
    s.bytes = row * s.h;
    s.pixels = allocate_quietly(s.bytes);
    if (!s.pixels) return false;
    for (uint32_t y = s.h; y-- > 0;) {                        // the bottom row comes first
        uint8_t* const to = ptr<uint8_t>(s.pixels + y * row);
        if (h.type == Raw) read(*f, to, row, 1);
        else unpack_row(*f, to, s.w, 2);
    }
    to_screen_format(pixels_of(s));
    // Any pixel with the lowest bit of blue makes the whole picture one with a transparent colour. If blue is not in the lowest
    // bits, the original's test has no bits at all.
    if (!screen_format().blue && std::ranges::any_of(pixels_of(s), [](uint16_t c) { return c & kKeyBit; })) s.type = Surface::Keyed;
    return true;
}
bool load_pixels(File& f, Surface& s) {
    s.pixels = allocate_quietly(s.bytes);
    if (!s.pixels) { seek(f, int32_t(s.bytes), files::FromHere); return false; }
    read(f, ptr(s.pixels), s.bytes, 1);
    return true;
}
// The file has the surface itself, up to the place of its pixels, and then these.
bool load_sprite(File& f, Surface& s) { read(f, &s, offsetof(Surface, pixels), 1); return load_pixels(f, s); }
bool load_old_sprite(File& f, Surface& s) {                   // GAV version 3
    read(f, &s, offsetof(Surface, unused), 1);
    read(f, ptr(to_guest(&s) + offsetof(Surface, bytes)), 4, 1);
    s.unused[0] = s.unused[1] = 0;
    return load_pixels(f, s);
}
bool load_named(File& f, const char* name, Surface& s) { PictureKind k; return picture_kind(name, k) && load(f, k, s); }
} // namespace
bool load_file(addr name, Surface& s) {
    static const char mode[] = "rb";
    File* const f = open_file(ptr<char>(name), mode);
    if (!f) { give_up(std::string("GFX: Unable to load ") + ptr<char>(name) + "."); return false; }
    const bool loaded = load_named(*f, ptr<char>(name), s);
    close_file(f);
    return loaded;
}
namespace {
void load_palette(addr to, File& f) {
    read(f, ptr(to), 1, 0x200);
    to_screen_format({ptr<uint16_t>(to), 0x100});
}
void make_surface(Surface& s, uint32_t w, uint32_t h) {
    s = {.type = Surface::Plain, .w = w, .h = h, .origin_x = 0, .origin_y = 0, .flags = 1, .unused = {}, .bytes = w * h * 2, .pixels = 0, .palette = 0};
    s.pixels = allocate(s.bytes);
}
void copy_surface(const Surface& from, Surface& to) {
    std::memcpy(&to, &from, offsetof(Surface, palette));      // not the palette
    to.pixels = allocate(from.bytes);
    std::memcpy(ptr(to.pixels), ptr(from.pixels), from.bytes);
}
Surface& surface(uint32_t a) { return ref<Surface>(a); }

struct Canvas { addr pixels; int32_t w, h, pitch; };          // the locked picture of the screen
Canvas canvas() { return {ref<addr>(0x44704c), ref<int32_t>(0x447050), ref<int32_t>(0x447054), ref<int32_t>(0x447048)}; }
addr pixel_at(int16_t x, int16_t y) {
    const Canvas c = canvas();
    if (x < 0 || x >= c.w || y < 0 || y >= c.h) return 0;
    return c.pixels + ((uint32_t(y * c.pitch) >> 1) + uint32_t(x)) * 2;
}
} // namespace

bool picture_kind(const char* name, PictureKind& kind) {
    const char* const dot = std::strchr(name, '.');           // the first one, also if it is part of a folder
    if (!dot) return false;
    if (!strcasecmp(dot + 1, "TGA")) kind = PictureKind::Tga;
    else if (!strcasecmp(dot + 1, "GAV")) kind = PictureKind::Sprite;
    else if (!strcasecmp(dot + 1, "RLE")) kind = PictureKind::Rle;
    else return false;
    return true;
}
bool load(File& f, PictureKind kind, Surface& s) {
    const bool loaded = kind == PictureKind::Tga ? load_tga(&f, s) : kind == PictureKind::OldSprite ? load_old_sprite(f, s) : load_sprite(f, s);
    if (loaded) s.flags |= 1;
    return loaded;
}
void release_pixels(Surface& s) {
    if (!(s.flags & 1)) return;
    s.flags = 0;
    release(ref<addr>(to_guest(&s) + offsetof(Surface, pixels)));
}

// ---- the cache of the tiles' pictures --------------------------------------------------------------------------------
// Entries lie in two lists between fixed ends: those in use, the longest unused first, and the free ones. The original marks
// and unmarks all entries of a list before and after it changes one (0x403f80), a test for broken lists that has lost its
// second half. The marks are always 0 again afterwards, so the functions here leave that out.
namespace {
constexpr uint32_t kNames = 512, kSupposedBytes = 0x7d000;
constexpr addr kUsed = 0x459b20, kUsedEnd = 0x459ad0, kFree = 0x459bc0, kFreeEnd = 0x459b70, kNoMemory = 0x44477c;
constexpr int kAttempts = 3;
uint32_t& picture_count() { return ref<uint32_t>(0x459c10); }
uint32_t& most_bytes() { return ref<uint32_t>(0x459c14); }
addr& pictures() { return ref<addr>(0x459c18); }
uint32_t& used_bytes() { return ref<uint32_t>(0x459c1c); }
Picture& end(addr a) { return ref<Picture>(a); }
Picture& picture(uint32_t n) { return ref<Picture>(pictures() + n * uint32_t(sizeof(Picture))); }
PictureName& picture_name(uint32_t n) { return ref<PictureName>(0x44f2d0 + n * uint32_t(sizeof(PictureName))); }

void unlink(Picture& p) { p.previous->next = p.next; p.next->previous = p.previous; }
void insert_after(Picture& where, Picture& p) {
    p.next = where.next;
    p.previous.value = to_guest(&where);
    p.next->previous.value = where.next.value = to_guest(&p);
}

void start_cache(uint32_t count, uint32_t bytes) {
    most_bytes() = bytes; picture_count() = count; used_bytes() = 0;
    pictures() = allocate(count * uint32_t(sizeof(Picture)));
    for (uint32_t n = 0; n < kNames; ++n) picture_name(n).users = 0;
    end(kUsed).previous.value = end(kUsedEnd).next.value = end(kFree).previous.value = end(kFreeEnd).next.value = 0;
    end(kUsed).next.value = kUsedEnd;
    end(kUsedEnd).previous.value = kUsed;
    end(kFree).next.value = kFreeEnd;
    end(kFreeEnd).previous.value = kFree;
    for (uint32_t n = 0; n < count; ++n) insert_after(*end(kFreeEnd).previous, picture(n));
}

// Until so many bytes are free. The last one in the list is never looked at.
uint32_t free_pictures(uint32_t wanted) {
    log::debug(log::Cat::Simulation, "Attempting to free {} bytes.", wanted);
    uint32_t bytes = 0;
    while (bytes < wanted) {
        Picture* p = end(kUsed).next.get();
        while (p->next.value != kUsedEnd && (!p->loaded || p->locked)) p = p->next.get();
        if (p->next.value == kUsedEnd) break;
        log::debug(log::Cat::Simulation, "Unloading {} ({} bytes).", picture_name(p->name).path, p->bytes);
        release_pixels(p->surface);
        p->loaded = 0;
        used_bytes() -= p->bytes;
        bytes += p->bytes;
    }
    log::debug(log::Cat::Simulation, "Unloaded {} bytes.", bytes);
    return bytes;
}
bool load_again(Picture& p) {
    char* const name = picture_name(p.name).path;
    File* const f = open_file(name, "rb");
    seek(*f, p.offset, files::FromStart);
    PictureKind kind{};
    picture_kind(name, kind);
    const bool loaded = load(*f, kind, p.surface);
    close_file(f);
    return loaded;
}
// For drawing. Ends with release_picture.
Surface& get_picture(uint32_t n) {
    Picture& p = picture(n);
    if (!p.locked) {
        if (!p.loaded) {
            log::debug(log::Cat::Simulation, "Reloading {}.", picture_name(p.name).path);
            bool loaded = load_again(p);
            for (int k = 0; k < kAttempts && !loaded; ++k) { free_pictures(p.bytes); loaded = load_again(p); }
            if (loaded) { used_bytes() += p.bytes; p.loaded = 1; }
        }
        unlink(p);
        insert_after(*end(kUsedEnd).previous, p);
    }
    ++p.locked;
    if (p.loaded) return p.surface;
    log::debug(log::Cat::Simulation, "Forced to use the no RAM bitmap.");
    return ref<Surface>(kNoMemory);
}
void release_picture(uint32_t n) { --picture(n).locked; }

uint32_t name_number(const char* path) {
    for (uint32_t n = 0; n < kNames; ++n) if (picture_name(n).users > 0 && !std::strcmp(picture_name(n).path, path)) return n;
    for (uint32_t n = 0; n < kNames; ++n) if (!picture_name(n).users) { std::strcpy(picture_name(n).path, path); return n; }
    give_up("BMP: Out of file name entries.");
    return kNames;
}
// Gives the picture at the present place of a file a number. If there is no room left it is only loaded when it is drawn.
bool add_picture(File& f, char* path, PictureKind kind, uint16_t& number) {
    for (char* c = path; *c; ++c) if (*c >= 'a' && *c <= 'z') *c = char(*c - 32);
    log::debug(log::Cat::Simulation, "Bitmap cache used for: {}", path);
    const uint32_t name = name_number(path);
    ++picture_name(name).users;
    const int32_t offset = tell(f);
    if (end(kFree).next.value == kFreeEnd) give_up("BMP: Out of cache entries.");
    Picture& p = *end(kFree).next;
    unlink(p);
    p = {};
    insert_after(end(kUsed), p);
    p.users = 1;
    p.bytes = kSupposedBytes;
    p.offset = offset;
    p.name = name;
    if (p.bytes + used_bytes() > most_bytes()) log::debug(log::Cat::Simulation, "BMP: Not loading {}.", path);
    else {
        if (!load(f, kind, p.surface)) give_up(std::string("Failed to load ") + path + ".");
        used_bytes() += p.bytes;
        p.loaded = 1;
    }
    number = uint16_t(&p - &picture(0));
    return true;
}
bool add_named_picture(File& f, char* path, uint16_t& number) { PictureKind k; return picture_kind(path, k) && add_picture(f, path, k, number); }
} // namespace
bool add_picture_file(char* path, uint16_t& number) {
    File* const f = open_file(path, "rb");
    if (!f) return false;
    const bool added = add_named_picture(*f, path, number);
    close_file(f);
    return added;
}
void remove_picture(uint32_t n) {
    Picture& p = picture(n);
    if (--p.users) return;
    --picture_name(p.name).users;
    if (p.loaded) { release_pixels(p.surface); used_bytes() -= p.bytes; }
    unlink(p);
    insert_after(end(kFree), p);
}
void end_cache() { release(pictures()); }
Function::Output cached_pictures() { return {pictures(), pictures() ? picture_count() * uint32_t(sizeof(Picture)) : 0}; }

namespace {
// ---- for the comparison ----
void cache(const Call&, Outputs& out) { out.push_back(cached_pictures()); }
void name_of(uint32_t name, Outputs& out) { out.push_back(whole(name)); }
template <uint32_t Regs::* R> void one_surface(const Call& c, Outputs& out) { out.push_back({c.r.*R, sizeof(Surface)}); }
template <uint32_t Regs::* F, uint32_t Regs::* S> void file_and_surface(const Call& c, Outputs& out) { out.push_back({c.r.*F, sizeof(File)}); out.push_back({c.r.*S, sizeof(Surface)}); }

constexpr Function kFunctions[] = {
    {.where = 0x403f80, .name = "unmark pictures", .run = [](Call&) { for (uint32_t n = 0; n < picture_count(); ++n) picture(n).marked = 0; }, .prologue = 5, .result = 0, .outputs = cache},
    {.where = 0x403fe0, .name = "start the picture cache", .run = [](Call& c) { start_cache(c.r.eax, c.r.edx); c.r.eax = 1; }, .prologue = 5},
    {.where = 0x4040c8, .name = "end the picture cache", .run = [](Call& c) { end_cache(); c.r.eax = 1; }, .prologue = 5},
    {.where = 0x4040dc, .name = "add a picture file", .run = [](Call& c) { c.r.eax = add_picture_file(ptr<char>(c.r.eax), ref<uint16_t>(c.r.edx)); }, .prologue = 5,
     .outputs = [](const Call& c, Outputs& out) { cache(c, out); name_of(c.r.eax, out); out.push_back({c.r.edx, 2}); }},
    {.where = 0x404110, .name = "add a picture by its name", .run = [](Call& c) { c.r.eax = add_named_picture(ref<File>(c.r.eax), ptr<char>(c.r.edx), ref<uint16_t>(c.r.ebx)); }, .prologue = 6,
     .outputs = [](const Call& c, Outputs& out) { cache(c, out); name_of(c.r.edx, out); out.push_back({c.r.ebx, 2}); out.push_back({c.r.eax, sizeof(File)}); }},
    {.where = 0x404154, .name = "add a picture", .run = [](Call& c) { c.r.eax = add_picture(ref<File>(c.r.eax), ptr<char>(c.r.edx), PictureKind(int8_t(c.r.ebx)), ref<uint16_t>(c.r.ecx)); }, .prologue = 6,
     .outputs = [](const Call& c, Outputs& out) { cache(c, out); name_of(c.r.edx, out); out.push_back({c.r.ecx, 2}); out.push_back({c.r.eax, sizeof(File)}); }},
    {.where = 0x404378, .name = "remove a picture", .run = [](Call& c) { remove_picture(uint16_t(c.r.eax)); }, .prologue = 6, .result = 0, .outputs = cache},
    {.where = 0x404450, .name = "free pictures", .run = [](Call& c) { c.r.eax = free_pictures(c.r.eax); }, .prologue = 5, .outputs = cache},
    {.where = 0x4044f0, .name = "get a picture", .run = [](Call& c) { c.r.eax = to_guest(&get_picture(uint16_t(c.args[0]))); }, .prologue = 6, .stack_arguments = 1, .outputs = cache,
     .vary = [](std::mt19937& random, Regs&) { rehearse_cache(random); }, .variations = 1},
    {.where = 0x4046e4, .name = "release a picture", .run = [](Call& c) { release_picture(uint16_t(c.args[0])); }, .prologue = 7, .stack_arguments = 1, .result = 0, .outputs = cache},
    {.where = 0x42ef50, .name = "to the screen's colours", .run = [](Call& c) { to_screen_format(pixels_of(surface(c.r.eax))); }, .prologue = 5, .result = 0,
     .outputs = [](const Call& c, Outputs& out) { out.push_back({surface(c.r.eax).pixels, surface(c.r.eax).w * surface(c.r.eax).h * 2}); }},
    {.where = 0x42efbc, .name = "unpack a row", .run = [](Call& c) { c.r.eax = unpack_row(ref<File>(c.r.eax), ptr<uint8_t>(c.r.edx), c.r.ebx, c.r.ecx); }, .prologue = 6,
     .outputs = [](const Call& c, Outputs& out) { out.push_back({c.r.eax, sizeof(File)}); out.push_back({c.r.edx, c.r.ebx * c.r.ecx}); }},
    {.where = 0x42f10c, .name = "load a TGA", .run = [](Call& c) { c.r.eax = load_tga(ptr<File>(c.r.eax), surface(c.r.edx)); }, .prologue = 5, .outputs = file_and_surface<&Regs::eax, &Regs::edx>},
    {.where = 0x42f3f8, .name = "load an RLE", .run = [](Call& c) { c.r.eax = load_sprite(ref<File>(c.r.eax), surface(c.r.edx)); }, .prologue = 6, .outputs = file_and_surface<&Regs::eax, &Regs::edx>},
    {.where = 0x42f454, .name = "load a sprite", .run = [](Call& c) { c.r.eax = load_sprite(ref<File>(c.r.eax), surface(c.r.edx)); }, .prologue = 6, .outputs = file_and_surface<&Regs::eax, &Regs::edx>},
    {.where = 0x42f4b0, .name = "load an old sprite", .run = [](Call& c) { c.r.eax = load_old_sprite(ref<File>(c.r.eax), surface(c.r.edx)); }, .prologue = 6, .outputs = file_and_surface<&Regs::eax, &Regs::edx>},
    {.where = 0x42f52c, .name = "kind of a picture", .run = [](Call& c) { PictureKind k; const bool known = picture_kind(ptr<char>(c.r.eax), k); if (known) ref<PictureKind>(c.r.edx) = k; c.r.eax = known; }, .prologue = 5,
     .outputs = [](const Call& c, Outputs& out) { out.push_back({c.r.edx, 1}); }},
    {.where = 0x42f5b0, .name = "load a picture file", .run = [](Call& c) { c.r.eax = load_file(c.r.eax, surface(c.r.edx)); }, .prologue = 5,
     .outputs = [](const Call& c, Outputs& out) { name_of(c.r.eax, out); out.push_back({c.r.edx, sizeof(Surface)}); }},
    {.where = 0x42f5f0, .name = "load a picture by its name", .run = [](Call& c) { c.r.eax = load_named(ref<File>(c.r.eax), ptr<char>(c.r.edx), surface(c.r.ebx)); }, .prologue = 6, .outputs = file_and_surface<&Regs::eax, &Regs::ebx>},
    {.where = 0x42f628, .name = "load a picture", .run = [](Call& c) { c.r.eax = load(ref<File>(c.r.eax), PictureKind(int8_t(c.r.edx)), surface(c.r.ebx)); }, .prologue = 6, .outputs = file_and_surface<&Regs::eax, &Regs::ebx>},
    {.where = 0x42f648, .name = "load a palette", .run = [](Call& c) { load_palette(c.r.eax, ref<File>(c.r.edx)); }, .prologue = 6, .result = 0,
     .outputs = [](const Call& c, Outputs& out) { out.push_back({c.r.eax, 0x200}); out.push_back({c.r.edx, sizeof(File)}); }},
    {.where = 0x42f6ac, .name = "make a surface", .run = [](Call& c) { make_surface(surface(c.r.eax), c.r.edx, c.r.ebx); }, .prologue = 6, .result = 0, .outputs = one_surface<&Regs::eax>},
    {.where = 0x42f748, .name = "copy a surface", .run = [](Call& c) { copy_surface(surface(c.r.eax), surface(c.r.edx)); }, .prologue = 6, .result = 0, .outputs = one_surface<&Regs::edx>},
    {.where = 0x42fcf8, .name = "set a pixel", .run = [](Call& c) { if (const addr a = pixel_at(int16_t(c.r.eax), int16_t(c.r.edx))) ref<uint16_t>(a) = uint16_t(c.r.ebx); }, .prologue = 10, .result = 0,
     .outputs = [](const Call& c, Outputs& out) { out.push_back({pixel_at(int16_t(c.r.eax), int16_t(c.r.edx)), 2}); }},
};
} // namespace
std::span<const Function> picture_functions() { return kFunctions; }
} // namespace ijh::port::resource
