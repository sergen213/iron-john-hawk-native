// What a step of the game does for each object: its scripts, the actions of its picture and the next picture.
#include "port/listener.h"
#include "port/physics.h"
#include "port/script.h"
#include "port/script_engine.h"
#include <algorithm>

namespace ijh::port::script {
namespace {
constexpr int kObjects = 256;
bool level_ends() { return ref<uint32_t>(0x512464); }

const Frame& shown(const Object& o) { return object_class(o.object_class).animations.get()[o.animation].frames[o.direction].get()[int(o.frame)]; }

void draw_display() {
    if (!rehearsal::active()) listener().world_ends();
    for (int n = 0; n < kObjects; ++n) tell(object(n), Draw, *engine::Shared<Parameters>());
}
void update(Object& o) { tell(o, Update, *engine::Shared<Parameters>()); }
void destroy(Object& o) { tell(o, Destroy, *engine::Shared<Parameters>()); o.used = 0; }

void act(Object& o, const Frame::Action& a) {
    switch (a.kind) {
    case Frame::Action::Sound: {
        const engine::Sound sound(ref<uint16_t>(0x4693e0 + addr(uint16_t(a.values[2])) * 2));
        sound.set_volume(volume_at(int(o.x), int(o.y - o.z)));
        sound.play();
        break;
    }
    case Frame::Action::Body: o.radius = uint16_t(a.values[0]); o.height = uint16_t(a.values[1]); break;
    case Frame::Action::Event: {
        engine::Shared<Parameters> p({.count = 7});
        std::copy_n(a.values + 1, 7, p->values);
        tell(o, uint16_t(a.values[0]), *p);
        break;
    }
    default: break;
    }
}
void show(Object& o, const Frame::Branch& b) { show_animation(o, b.animation); o.direction = b.direction; o.frame = b.frame; }
void next_frame(Object& o) {
    const Frame& f = shown(o);
    const auto frame_of = [&](int n) { return n < 0 ? int8_t(f.actions[7].values[7] >> 8) : f.branches[n].frame; };
    int n = 0;
    while (o.wanted_animation != -1 && frame_of(n) != -1 && n != 16) {
        if (uint8_t(o.wanted_animation) != f.branches[n].animation) { ++n; continue; }
        show(o, f.branches[n]);
        o.wanted_animation = -1;
        n = -1;                           // as in the original, whose list then begins one byte before the first branch
    }
    if ((o.wanted_animation == -1 && n != -1) || n == 16 || frame_of(n) == -1) show(o, f.branches[0]);
}

void step() {
    step_objects();                       // movement and collisions
    for (int n = 0; n < kObjects; ++n) {
        Object& o = object(n);
        if (!o.used) continue;
        if (o.removed) { destroy(o); continue; }
        const Frame& f = shown(o);        // stays, even if an event changes the animation
        for (const Frame::Action& a : f.actions) { if (a.kind == Frame::Action::None) break; act(o, a); }
        update(o);
        if (level_ends()) return;
        if (!o.paused) next_frame(o);
    }
}

void on_draw(guest::Call&) { draw_display(); }
void on_update(guest::Call& c) { update(ref<Object>(c.r.eax)); c.r.eax = 1; }
void on_destroy(guest::Call& c) { destroy(ref<Object>(c.r.eax)); c.r.eax = 1; }
void on_step(guest::Call& c) { step(); c.r.eax = 1; }
constexpr Function kFunctions[] = {
    {.where = 0x410e20, .name = "objects draw the display", .run = on_draw, .prologue = 7, .result = 0, .prove = rehearsal::proof<0x410e20, on_draw, 0>},
    {.where = 0x410e58, .name = "step of the game", .run = on_step, .prologue = 5, .prove = rehearsal::proof<0x410e58, on_step>},
    {.where = 0x4116d8, .name = "destroy an object", .run = on_destroy, .prologue = 6, .prove = rehearsal::proof<0x4116d8, on_destroy>},
    {.where = 0x426510, .name = "update an object", .run = on_update, .prologue = 6, .prove = rehearsal::proof<0x426510, on_update>},
};
} // namespace

double volume_at(int x, int y) {          // of a place on the map picture; 100 is the loudest
    const int d = distance(x, y, camera_x() + game_width() / 2, camera_y() + view().height / 2);
    const double v = 2500.0 / (d ? d : 1);
    return std::min(v * v, 100.0);
}
std::span<const Function> step_functions() { return kFunctions; }
} // namespace ijh::port::script
