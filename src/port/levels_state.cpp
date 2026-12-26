// The state of a level in a file: when the hero leaves it (IJDATA\00101.LVL) and at the end of a saved game. It has everything that its description does not
// bring back by itself. Not saved, as in the original: the light on an object and its colours, which follow from the lamps, and how it is drawn (Effects).
#include <algorithm>
#include <cstring>
#include "core/log.h"
#include "port/levels.h"
#include "port/levels_platform.h"
#include "port/levels_trial.h"

namespace ijh::port::level {
using namespace guest;
using namespace resource;
namespace {
constexpr uint16_t kObjectsFollow = 0x4f42;

// Both ways go through the same list of parts, so that they cannot differ.
struct Writer {
    static constexpr bool kReads = false;
    File& file;
    void bytes(void* from, uint32_t size, uint32_t count = 1) { write(file, from, size, count); }
};
struct Reader {
    static constexpr bool kReads = true;
    File& file;
    void bytes(void* to, uint32_t size, uint32_t count = 1) { read(file, to, size, count); }
};
template <class Way, class... Parts> void parts(Way& way, Parts&... p) { (way.bytes(&p, sizeof p), ...); }
template <class Way, class T> void block(Way& way, guest::Ptr<const T>& p, uint32_t bytes) { way.bytes(ptr(p.value), bytes); }

// A list of the used ones: how many, and for each its number and what `part` does. When reading, `part` finds it marked as used.
template <class T, class F> void used_ones(Writer& way, uint32_t count, T at, F part) {
    uint16_t used = 0;
    for (uint32_t n = 0; n < count; ++n) used += at(n).used != 0;
    parts(way, used);
    for (uint32_t n = 0; n < count; ++n) {
        if (!at(n).used) continue;
        uint16_t number = uint16_t(n);
        parts(way, number);
        part(at(n));
    }
}
template <class T, class F> void used_ones(Reader& way, uint32_t, T at, F part) {
    for (auto left = read<uint16_t>(way.file); left; --left) {
        auto& one = at(read<uint16_t>(way.file));
        one.used = 1;
        part(one);
    }
}

// An object is written as its number.
void reference(Writer& way, Ptr<Object>& o) {
    uint16_t number = o ? uint16_t(int32_t(o.value - to_guest(&object(0))) / int32_t(sizeof(Object))) : kNoNumber;
    parts(way, number);
}
void reference(Reader& way, Ptr<Object>& o) {
    const auto number = read<uint16_t>(way.file);
    o.value = number == kNoNumber ? 0 : to_guest(&object(number));
}

// ---- parts of a level ------------------------------------------------------------------------------------------------------------------
template <class Way> void map(Way& way, Map& m) {
    parts(way, m.tile_w, m.tile_h, m.columns, m.rows, m.barrier_count);
    way.bytes(m.barriers, sizeof(Barrier), m.barrier_count);
    const uint32_t bytes = uint32_t(m.columns) * m.rows * 4;
    if constexpr (Way::kReads) m.cells = allocate(bytes);
    way.bytes(ptr(m.cells), bytes);
}
template <class Way> void object(Way& way, Object& o) {
    parts(way, o.removed, o.x, o.y, o.z);
    parts(way, o.velocity, o.step, o.contacts, o.still);
    parts(way, o.radius, o.height, o.unknown_5e, o.wall, o.floor, o.touched, o.unknown_68);
    parts(way, o.object_class, o.paused, o.animation, o.direction, o.frame, o.wanted_animation, o.unknown_7c, o.module, o.events, o.locals);
    reference(way, o.target);
    parts(way, o.path_length);
    way.bytes(o.path, sizeof(Object::WayPoint), o.path_length);
    parts(way, o.own_light, o.light_scale, o.has_mask, o.mask_area, o.shadow_disabled, o.has_shadow_area, o.shadow_area, o.alpha, o.magnet, o.meets_some);
    parts(way, o.x_offset, o.y_offset, o.draws_blue, o.blue_offset);
}
template <class Way> void any_area(Way& way, Area& a) {
    parts(way, a.solid, a.id, a.x0, a.y0, a.x1, a.y1, a.bottom, a.top, a.only_some, a.corner_count);
    way.bytes(a.corners, sizeof(Corner), a.corner_count);
    way.bytes(a.slopes, sizeof(double), a.corner_count);
    way.bytes(a.angles, sizeof(double), a.corner_count);
    way.bytes(a.lengths, sizeof(uint16_t), a.corner_count);
}
template <class Way> void solid_area(Way& way, Area& a) {
    any_area(way, a);
    Mask& m = mask_of(a);
    parts(way, m.there);
    if (!m.there) return;
    parts(way, m.x0, m.y0, m.x1, m.y1, m.run_count, m.row_count);
    if constexpr (Way::kReads) { m.rows.value = allocate(m.row_count * 2u); m.runs.value = allocate(m.run_count); }
    block(way, m.rows, m.row_count * 2u);
    block(way, m.runs, m.run_count);
}
template <class Way> void world(Way& way) {
    uint16_t marker = kObjectsFollow;            // nobody looks at it
    parts(way, marker);
    used_ones(way, kObjects, [](uint32_t n) -> Object& { return port::object(int(n)); }, [&](Object& o) { object(way, o); });
    used_ones(way, kAreas, [](uint32_t n) -> Area& { return area(int(n)); }, [&](Area& a) { solid_area(way, a); });
    used_ones(way, kLightAreas, [](uint32_t n) -> Area& { return light_area(int(n)); }, [&](Area& a) { any_area(way, a); parts(way, reinterpret_cast<Color&>(a.mask)); });
    used_ones(way, kLamps, [](uint32_t n) -> Lamp& { return lamp(int(n)); }, [&](Lamp& l) { parts(way, l.x, l.y, l.z, l.color, l.range); });
    parts(way, counts().way_points);
    way.bytes(&way_point(0), sizeof(WayPoint), uint32_t(counts().way_points));
}
template <class Way> void view_and_rules(Way& way) {
    parts(way, ref<double>(0x4ee1f8), ref<int16_t>(0x4ee200));               // gravity and climb_height()
    used_ones(way, kMaps, map_at, [&](Map& m) { map(way, m); });
    parts(way, track());
    if constexpr (Way::kReads) outside::play_track(track());
    parts(way, ambient(), camera_x(), camera_y(), followed_number());
    for (uint32_t n = 0; n < followed_number(); ++n) reference(way, followed(n));
}

// ---- what scripts have loaded -------------------------------------------------------------------------------------------------------------
// First the numbers of the free slots in the order of their list, then all others with what is in them.
template <class Next, class F> void write_slots(Writer& way, uint32_t count, uint16_t free, Next next, F part) {
    bool is_free[256] = {};
    for (;; free = next(free)) {
        parts(way, free);
        if (free == kNoNumber) break;
        is_free[free] = true;
    }
    for (uint32_t n = 0; n < count; ++n) {
        if (is_free[n]) continue;
        uint16_t number = uint16_t(n);
        parts(way, number);
        part(number);
    }
}
template <class Next, class F> void read_slots(Reader& way, uint32_t count, uint16_t& first, Next next, F part) {
    uint16_t* free = &first;
    for (parts(way, *free); *free != kNoNumber; parts(way, *free)) { --count; free = &next(*free); }
    while (count--) part(read<uint16_t>(way.file));
}
uint16_t& next_picture(uint32_t n) { return picture_slot(n).next_free; }
uint16_t& next_buffer(uint32_t n) { return buffer_slot(n).next_free; }
void put_text(Writer& way, const char* text) {
    uint16_t length = uint16_t(std::strlen(text));
    parts(way, length);
    write(way.file, text, length, 1);
}

void write_scripts(Writer& way) {
    way.bytes(&script::game_variable(0), kGameVariables * sizeof(int16_t));
    write_slots(way, kPictureSlots, free_picture_slot(), next_picture, [&](uint16_t n) { put_text(way, picture_slot(n).name.get()); });
    write_slots(way, kSoundSlots, free_sound_slot(), sound_slot, [&](uint16_t n) {
        uint16_t times = outside::repetitions(sound_slot(n));
        parts(way, times);
        put_text(way, outside::sound_name(sound_slot(n)));
    });
    write_slots(way, kBufferSlots, free_buffer_slot(), next_buffer, [&](uint16_t n) { parts(way, buffer_slot(n).width, buffer_slot(n).height); });
}
void read_scripts(Reader& way) {
    way.bytes(&script::game_variable(0), kGameVariables * sizeof(int16_t));
    read_slots(way, kPictureSlots, free_picture_slot(), next_picture, [&](uint16_t n) {
        script::PictureSlot& slot = picture_slot(n);
        const auto length = read<uint16_t>(way.file);
        slot.name.value = allocate(length + 1u);
        way.bytes(slot.name.get(), length);
        slot.name.get()[length] = 0;
        if (!load_file(slot.name.value, reinterpret_cast<Surface&>(slot.picture))) give_up(std::string("SCR: Unable to reload bitmap \"") + slot.name.get() + "\".");
    });
    read_slots(way, kSoundSlots, free_sound_slot(), sound_slot, [&](uint16_t n) {
        char* const name = ptr<char>(0x50e5ac);
        const auto times = read<uint16_t>(way.file), length = read<uint16_t>(way.file);
        way.bytes(name, length);
        name[length] = 0;
        if (!outside::load_sound(name, sound_slot(n))) give_up(std::string("SCR: Unable to reload sound \"") + name + "\".");
        if (times != kNoNumber) outside::repeat_silently(sound_slot(n), times);     // the scripts set the volume in the next step
    });
    read_slots(way, kBufferSlots, free_buffer_slot(), next_buffer, [&](uint16_t n) {
        const auto width = read<uint32_t>(way.file), height = read<uint32_t>(way.file);
        if (!outside::make_buffer(width, height, to_guest(&buffer_slot(n)))) give_up("SCR: Unable to restore offscreen buffer.");
    });
}
} // namespace

void write_state(File& f) {
    Writer way{f};
    parts(way, number());
    view_and_rules(way);
    world(way);
    write_scripts(way);
}
void read_state(File& f) {
    Reader way{f};
    const auto saved = read<uint16_t>(f);
    if (saved != number()) { log::warn(log::Cat::Simulation, "the state is that of level {}, not {}", saved, number()); number() = saved; }
    view_and_rules(way);
    world(way);
    pictures_shown() = 0;
    read_scripts(way);
}

namespace {
void given_file(const Call& c, Outputs& out) { out.push_back({c.r.eax, sizeof(File)}); out.push_back(sounds()); }
// Goes with them: 0x40cc6c 0x40cfc8 0x40d0f4 0x40d248 0x40d308 0x40d3fc 0x40d434 0x40d45c 0x40d778 0x40d8a4 0x40d9f8 0x40da80 0x40db44 0x40db7c 0x419454 0x4198bc
constexpr Function kFunctions[] = {
    {.where = 0x4281c4, .name = "write the state of a level", .run = [](Call& c) { write_state(ref<File>(c.r.eax)); }, .prologue = 5, .result = 0, .outputs = given_file,
     .vary = trial::vary_state_to_write, .variations = 300, .probe = [](Call&, addr) {}},
    {.where = 0x428428, .name = "read the state of a level", .run = [](Call& c) { read_state(ref<File>(c.r.eax)); }, .prologue = 5, .result = 0, .outputs = given_file,
     .vary = trial::vary_state_to_read, .variations = 100, .probe = [](Call&, addr) {}, .plays_sounds = true},
};
} // namespace
std::span<const Function> state_functions() { return kFunctions; }
} // namespace ijh::port::level
