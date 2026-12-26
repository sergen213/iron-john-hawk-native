// Loads GAV files, the animations of the types of objects. docs/resource-formats.md describes them.
#include "port/resources.h"
#include <algorithm>
#include <cstring>

namespace ijh::port::resource {
using namespace guest;
namespace {
constexpr uint32_t tag(const char (&t)[5]) { return uint32_t(uint8_t(t[0])) | uint32_t(uint8_t(t[1])) << 8 | uint32_t(uint8_t(t[2])) << 16 | uint32_t(uint8_t(t[3])) << 24; }
constexpr int16_t kMostFrames = 0x40;
constexpr uint32_t kColours = 0x200;
#pragma pack(push, 1)
struct ShadowPlace { int16_t unknown, x, y, number; };        // of a frame
#pragma pack(pop)

uint16_t& sound_count() { return ref<uint16_t>(0x4e3c16); }   // of the sounds that animations of this level use
addr sound_place(uint16_t n) { return 0x4693e0 + n * 2u; }
void load_sound(const std::string& name, uint16_t place) {     // [0x42668c]
    static const addr text = alloc(0x40);
    std::strcpy(ptr<char>(text), name.c_str());
    Regs r{};
    r.eax = text; r.edx = sound_place(place);
    call_with(0x42668c, r);
}
void read_part(File& f, AnimationPart& p) {
    constexpr uint32_t kPlace = 4, kName = 13, kBytes = 17;   // of a sound; the whole part in the file, which is one longer than here
    read(f, &p.kind, 1, 1);
    uint8_t* const rest = reinterpret_cast<uint8_t*>(&p) + 1;
    if (p.kind != AnimationPart::Sound) { read(f, rest, kBytes - 1, 1); seek(f, 1, files::FromHere); return; }
    read(f, rest, kPlace, 1);
    char name[kName + 1] = {};
    read(f, name, kName, 1);
    load_sound(std::string("sound\\") + name, sound_count());
    p.sound = sound_count()++;
}

// The original takes the length of the list of frames for the number of shadows and looks at what lies behind them as well.
int32_t shadows_there(const AnimationSet& a) { return std::min(a.shadow_count, int32_t(ref<uint32_t>(a.shadows.value - 4) / sizeof(Surface))); } // the size of the block
} // namespace

bool load_animation(char* name, ObjectType& type, int action) {
    const auto fail = [&](const char* what) { give_up(std::string(what) + ": " + name); return false; };
    File* const file = open_file(name, "rb");
    if (!file) return fail("Unable to open GAV file");
    File& f = *file;
    const auto chunk = [&](uint32_t wanted) { const bool found = read<uint32_t>(f) == wanted; if (found) read<uint32_t>(f); return found; }; // and its size

    if (const auto t = read<uint32_t>(f); t != tag("GAV\0") && t != tag("GAVF")) return fail("Not a GAV File");
    const auto file_bytes = read<uint32_t>(f), version = read<uint32_t>(f);
    if (version < 3 || version > 5) return fail("GAV File version unsupported");
    const PictureKind kind = version == 3 ? PictureKind::OldSprite : PictureKind::Sprite;
    auto directions = read<int16_t>(f), frames = read<int16_t>(f);
    if (directions == 16) { frames = int16_t(frames * 2); directions = 8; }
    if (frames >= kMostFrames) return fail("Too many frames in GAV file");
    AnimationSet& a = type.animations.get()[action];
    a.frame_count = uint32_t(int32_t(frames));
    a.used = 1;

    for (int d = 0; d != directions; ++d) {
        a.frames[d].value = allocate(uint32_t(frames) * uint32_t(sizeof(AnimationFrame)));
        for (int n = 0; n != frames; ++n) {
            AnimationFrame& frame = a.frames[d].get()[n];
            if (!chunk(tag("FRAM"))) return fail("Corrupted GAV file - FRAM tag expected");
            const auto parts = read<int16_t>(f);
            read(f, frame.move, sizeof frame.move, 1);
            for (int k = 0; k != parts; ++k) {
                if (!chunk(tag("FREL"))) return fail("Corrupted GAV file - FREL tag expected");
                read_part(f, frame.parts[k]);
            }
        }
    }

    auto next = read<uint32_t>(f);
    addr palette = 0;
    if (next == tag("PALT")) {
        read<uint32_t>(f);
        palette = allocate(kColours);
        read(f, ptr(palette), 1, kColours);                   // stays in the colours of the file until light is added
        type.palettes[type.palette_count++] = palette;
        next = read<uint32_t>(f);
    }
    a.palette = palette;
    if (next != tag("GRPH")) return fail("Corrupted GAV file - GRPH tag expected");
    read<uint32_t>(f);
    a.picture_count = read<int16_t>(f);
    a.pictures.value = allocate(uint32_t(a.picture_count) * uint32_t(sizeof(Surface)));
    for (int n = 0; n != a.picture_count; ++n) {
        Surface& s = a.pictures.get()[n];
        if (!chunk(tag("GRHD"))) return fail("Corrupted GAV file - GRHD tag expected");
        if (!load(f, kind, s)) return fail("Error loading graphic data");
        if (!palette) continue;
        if (s.type == Surface::Shadow) s.type = Surface::Regions; // the number has two meanings, and a shadow has no colours
        s.palette = palette;
    }

    const auto make_places = [&](int d) {
        a.shadow_numbers[d].value = allocate(uint32_t(frames) * 4);
        a.shadow_places[d].value = allocate(uint32_t(frames) * 6);
    };
    if (version >= 5 && uint32_t(tell(f)) < file_bytes) {
        next = read<uint32_t>(f);
        read<uint32_t>(f);
        if (next == tag("SHDW")) {                            // a picture for every frame
            a.shadow_count = read<int16_t>(f);
            a.shadows.value = allocate(uint32_t(a.shadow_count) * uint32_t(sizeof(Surface)));
            for (int d = 0; d < directions; ++d) {
                make_places(d);
                for (int n = 0; n < frames; ++n) {
                    if (!chunk(tag("SBMP"))) return fail("Corrupted GAV file - SBMP tag expected");
                    if (!load(f, PictureKind::Rle, *a.shadows)) return fail("Error loading graphic data"); // each over the one before, as in the original
                    a.shadow_numbers[d].get()[n] = 0;
                    int16_t (&place)[3] = a.shadow_places[d].get()[n];
                    read(f, place, sizeof place, 1);
                    place[0] = int16_t(-place[0]); place[1] = int16_t(-place[1]);
                }
            }
        } else if (next == tag("SADW")) {                     // a list of pictures, and for every frame a number in it
            a.shadow_count = read<int16_t>(f);
            addr table = allocate(uint32_t(a.shadow_count) * uint32_t(sizeof(ShadowPlace)));
            read(f, ptr(table), sizeof(ShadowPlace), uint32_t(a.shadow_count));
            if (!chunk(tag("GRPH"))) return fail("Corrupted GAV file - GRPH tag expected");
            const auto pictures = read<int16_t>(f);
            a.shadows.value = allocate(uint32_t(pictures) * uint32_t(sizeof(Surface)));
            for (int n = 0; n < pictures; ++n) {
                if (!chunk(tag("GRHD"))) return fail("Corrupted GAV file - GRHD tag expected");
                if (!load(f, PictureKind::Rle, a.shadows.get()[n])) return fail("Error loading graphic data");
            }
            for (int d = 0; d < directions; ++d) {
                make_places(d);
                for (int n = 0; n < frames; ++n) {
                    const ShadowPlace& p = ptr<const ShadowPlace>(table)[frames * d + n];
                    a.shadow_numbers[d].get()[n] = p.number;
                    int16_t (&place)[3] = a.shadow_places[d].get()[n];
                    place[0] = int16_t(-p.x); place[1] = int16_t(-p.y); place[2] = p.unknown;
                }
            }
            release(table);
        } else return fail("Corrupted GAV file - SHDW tag expected");
    }
    close_file(file);
    return true;
}

void free_type(ObjectType& type) {
    type.used = 0;
    const auto free_if_any = [](auto& p) { if (p) release(p.value); };
    const auto free_pictures = [](Ptr<Surface>& list, int32_t count) {
        for (int32_t n = 0; n < count; ++n) release_pixels(list.get()[n]);
        release(list.value);
    };
    for (AnimationSet& a : std::span(type.animations.get(), 64)) {
        if (!a.used) continue;
        if (a.owns_pictures) free_pictures(a.pictures, a.picture_count);
        else a.pictures.value = 0;
        for (auto& f : a.frames) free_if_any(f);
        if (!a.shadows) continue;
        if (a.owns_pictures) free_pictures(a.shadows, shadows_there(a));
        for (int d = 0; d < 8; ++d) { free_if_any(a.shadow_numbers[d]); free_if_any(a.shadow_places[d]); }
    }
    release(type.animations.value);
    for (uint16_t n = 0; n < type.palette_count; ++n) release(type.palettes[n]);
}

namespace {
void animations_of(const ObjectType& type, Outputs& out) { if (type.used) out.push_back({type.animations.value, 64 * sizeof(AnimationSet)}); }
} // namespace
void everything_of(const ObjectType& type, Outputs& out) {
    if (!type.used) return;
    animations_of(type, out);
    for (const AnimationSet& a : std::span(type.animations.get(), 64)) if (a.used && a.owns_pictures) {
        out.push_back({a.pictures.value, uint32_t(a.picture_count) * uint32_t(sizeof(Surface))});
        if (a.shadows) out.push_back({a.shadows.value, uint32_t(shadows_there(a)) * uint32_t(sizeof(Surface))});
    }
}
namespace {
constexpr Function kFunctions[] = {
    {.where = 0x411704, .name = "load an animation", .run = [](Call& c) { c.r.eax = load_animation(ptr<char>(c.r.eax), ref<ObjectType>(c.r.edx), int16_t(c.r.ebx)); }, .prologue = 10,
     .outputs = [](const Call& c, Outputs& out) { out.push_back(whole(c.r.eax)); animations_of(ref<ObjectType>(c.r.edx), out); out.push_back(sounds()); }},
    {.where = 0x40ca80, .name = "free a type of objects", .run = [](Call& c) { free_type(ref<ObjectType>(c.r.eax)); }, .prologue = 6, .result = 0,
     .outputs = [](const Call& c, Outputs& out) { everything_of(ref<ObjectType>(c.r.eax), out); }},
    // 0x41343c and 0x40ca40, which free the types that the next level does not want, jump back into their first five bytes, so they cannot
    // be hooked. They call this one.
};
} // namespace
std::span<const Function> animation_functions() { return kFunctions; }
} // namespace ijh::port::resource
