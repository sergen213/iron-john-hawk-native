// The objects of a level and what they stand on: set up, cleared and freed.
#include <cstring>
#include "port/levels.h"
#include "port/levels_platform.h"
#include "port/levels_trial.h"
#include "port/script_engine.h"

namespace ijh::port::level {
using namespace guest;
using namespace resource;
namespace {
// The original's list of keywords for types and for objects; those of types are in resources_types.cpp.
constexpr addr kObjectKeywords = 0x446808;
constexpr int32_t kObjectKeywordCount = 28;
enum KeywordInObject : int8_t {
    Action = 9, Init = 15, HandleOfObject, EndOfObject, X, Y, Z, Direction, FrameOfAction, WantedAction, Magnet, RedPart, GreenPart, BluePart,
};
constexpr uint32_t kLikeInType = 0x186;   // so many bytes of an object, from its module on, begin as its type has them
uint32_t& world_is_there() { return ref<uint32_t>(0x446804); }

int16_t read_short(LevelText& t) { return int16_t(read_number(t)); }
void tell(Object& o, script::Event e) { script::tell(o, e, *engine::Shared<script::Parameters>()); }

void begin(Object& o, int type) {
    o.object_class = uint16_t(type);
    o.used = 1; o.removed = 0;
    o.x = o.y = o.z = 0;
    for (double& v : o.velocity) v = 0;
    o.radius = o.height = 0;
    o.wall = o.floor = o.touched = o.unknown_68 = -1;
    o.paused = 0;
    o.animation = 0; o.direction = 0; o.frame = 0;
    o.wanted_animation = -1;
    o.has_mask = o.has_shadow_area = o.shadow_disabled = 0;
    o.shadow_area = kNoNumber;
    o.alpha = 0;
    o.magnet = 5;
    std::memcpy(ptr(to_guest(&o) + offsetof(Object, unknown_7c)), ptr(to_guest(&object_type(uint32_t(type))) + offsetof(ObjectType, has_script)), kLikeInType);
    for (int k = 0; k < 3; ++k) { o.own_light[k] = 0; o.light_scale[k] = 0xff; o.light[k] = 0; }
    std::memset(o.lit_palette, 0, sizeof o.lit_palette);
}
bool read_properties(Object& o, LevelText& t) {
    const auto light = [&] { return uint8_t(int(double(read_decimal(t)) * 255)); };
    for (;;) switch (int8_t(next_keyword(t))) {
    case EndOfObject: return true;
    case X: o.x = read_number(t); break;
    case Y: o.y = read_number(t); break;
    case Z: o.z = read_number(t); break;
    case Direction: o.direction = int8_t(read_number(t)); break;
    case Action: o.animation = uint16_t(read_number(t)); break;
    case FrameOfAction: o.frame = double(read_decimal(t)); break;
    case WantedAction: o.wanted_animation = int8_t(read_number(t)); break;
    case Magnet: o.magnet = uint16_t(read_number(t)); break;
    case RedPart: o.own_light[0] = light(); break;
    case GreenPart: o.own_light[1] = light(); break;
    case BluePart: o.own_light[2] = light(); break;
    case Init: { const int16_t name = read_short(t), value = read_short(t); script::assign(o, name, value); break; }
    default: complain(t, "Invalid keyword found in OBJECT section."); return false;
    }
}

void free_masks() {
    for (int n = 0; n < kAreas; ++n) {
        Mask& m = mask_of(area(n));
        if (!area(n).used || !m.there) continue;
        release(m.rows.value);
        release(m.runs.value);
    }
}
} // namespace

bool set_up_object(Object& o, int type, LevelText* t) {
    begin(o, type);
    if (t && !read_properties(o, *t)) return false;
    tell(o, script::Create);
    return true;
}
bool read_object(LevelText& t, Object& o) {
    use_keywords(t, kObjectKeywords, kObjectKeywordCount);
    if (next_keyword(t) != HandleOfObject) { complain(t, "OBJECT section must start with HANDLE."); return false; }
    const int type = read_short(t);
    if (type < 0 || type >= kTypes || !object_type(uint32_t(type)).used) { complain(t, "Invalid handle number specified."); return false; }
    return set_up_object(o, type, &t);
}
void skip_object(LevelText& t) {
    use_keywords(t, kObjectKeywords, kObjectKeywordCount);
    while (int8_t(next_keyword(t)) != EndOfObject) {}
}
void tell_restored() { for (int n = 0; n < kObjects; ++n) if (object(n).used) tell(object(n), script::Restore); }

void default_rules() {
    ref<double>(0x4ee1f8) = 2;            // gravity
    ref<int16_t>(0x4ee200) = 25;          // so much an object steps up without stopping
}
void clear_world() {
    for (int n = 0; n < kObjects; ++n) object(n) = {};
    for (int n = 0; n < kAreas; ++n) area(n) = {};
    for (int n = 0; n < kLightAreas; ++n) light_area(n) = {};
    for (uint32_t n = 0; n < kTypes; ++n) if (ObjectType& t = object_type(n); !t.persistent) t = {};
    for (int n = 0; n < kLamps; ++n) lamp(n).used = 0;
    counts() = {};
    world_is_there() = 1;
}
void free_world() {
    if (!world_is_there()) return;
    world_is_there() = 0;
    for (int n = 0; n < kObjects; ++n) if (object(n).used) { tell(object(n), script::Destroy); object(n).used = 0; }
    free_masks();
    for (uint32_t n = 0; n < kTypes; ++n) {
        ObjectType& t = object_type(n);
        if (!t.used) continue;
        if (t.persistent) t.wanted = 0; else free_type(t);
    }
    for (uint32_t n = 0; n < counts().sounds; ++n) outside::drop_sound(animation_sound(n));
    counts().light_areas = counts().areas = counts().way_points = 0;
    counts().sounds = 0;
}
void free_unwanted_types() {
    for (uint32_t n = 0; n < kTypes; ++n) if (ObjectType& t = object_type(n); t.used && t.persistent && !t.wanted) free_type(t);
}
void free_persistent_types() {
    for (uint32_t n = 0; n < kTypes; ++n) if (ObjectType& t = object_type(n); t.used) t.wanted = 0;
    free_unwanted_types();
}

namespace {
void text_and_object(const Call& c, Outputs& out) {
    if (c.r.ebx) level_text(ref<LevelText>(c.r.ebx), out);
    trial::add_what_scripts_change(out);
}
void given_text(const Call& c, Outputs& out) { level_text(ref<LevelText>(c.r.eax), out); trial::add_what_scripts_change(out); }
// Goes with them: 0x40c9cc 0x40ca40 0x40cbe4 0x41343c
constexpr Function kFunctions[] = {
    {.where = 0x4113a8, .name = "set up an object", .run = [](Call& c) { c.r.eax = set_up_object(ref<Object>(c.r.eax), int(c.r.edx), ptr<LevelText>(c.r.ebx)); }, .prologue = 7, .outputs = text_and_object},
    {.where = 0x41495c, .name = "read an object", .run = [](Call& c) { c.r.eax = read_object(ref<LevelText>(c.r.eax), ref<Object>(c.r.edx)); }, .prologue = 5, .outputs = given_text},
    {.where = 0x4149d8, .name = "skip an object", .run = [](Call& c) { skip_object(ref<LevelText>(c.r.eax)); }, .prologue = 5, .result = 0, .outputs = given_text},
    {.where = 0x40dba4, .name = "tell objects that they are restored", .run = [](Call&) { tell_restored(); }, .prologue = 6, .result = 0, .outputs = [](const Call&, Outputs& out) { trial::add_what_scripts_change(out); }},
    {.where = 0x415520, .name = "default rules", .run = [](Call& c) { default_rules(); c.r.eax = 1; }, .prologue = 7},
    {.where = 0x40c888, .name = "clear the world", .run = [](Call& c) { clear_world(); c.r.eax = 1; }, .prologue = 5},
    {.where = 0x40c9a8, .name = "free the world", .run = [](Call& c) { free_world(); c.r.eax = 1; }, .prologue = 7, .outputs = [](const Call&, Outputs& out) { trial::add_types(out); trial::add_what_scripts_change(out); }, .plays_sounds = true},
};
} // namespace
Functions world_functions() { return listed<kFunctions>(); }
} // namespace ijh::port::level
