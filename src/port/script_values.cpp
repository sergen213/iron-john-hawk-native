// Numbers and variables of the scripts, and their geometry.
#include "port/script_engine.h"
#include "port/script_math.h"
#include "port/script.h"
#include <algorithm>
#include <cstdlib>

namespace ijh::port::script {
namespace {
struct Family { int first, end; };        // of variable names
constexpr int kVariables = 20000;
constexpr Family kLocals{20000, 20100}, kParameters{20100, 20110};
constexpr int kParameterCount = 20150, kJoystick = 20400, kMouse = 20450, kKeys = 20500, kChangedKeys = 20628, kGame = 21000, kGameEnd = 21500;
constexpr int kOwn = 22000, kOwnEnd = 22110, kTarget = 23000, kFieldsEnd = 23110, kScreen = 23200, kState = 24000;

// Fields of an object.
enum Field {
    X, Y, Z, Direction, Animation, WantedAnimation, Frame, Class = 9, VelocityX, VelocityY, VelocityZ, Radius, Height, Floor, Wall, StandsOn, Touched, Paused,
    FrameX, FrameY, FrameZ, Red, Green, Blue, Alpha, ShadowX, ShadowY, Magnet = 30, RedScale, GreenScale, BlueScale, DrawsBlue, BlueOffset, ShadowDisabled,
    OffsetX, OffsetY, MeetsSome
};
enum ScreenField { ViewX, ViewY, ViewWidth, ViewHeight, Gravity, SkipPressed };

int32_t field(const Object& o, int name) {
    const auto movement = [&](int axis) { return object_class(o.object_class).animations.get()[o.animation].frames[o.direction].get()[int(o.frame)].move[axis]; };
    switch (name) {
    case X: return int32_t(o.x);
    case Y: return int32_t(o.y);
    case Z: return int32_t(o.z);
    case Direction: return o.direction;
    case Animation: return o.animation;
    case WantedAnimation: return o.wanted_animation;
    case Frame: return int32_t(o.frame);
    case Class: return o.object_class;
    case VelocityX: return int32_t(o.velocity[0]);
    case VelocityY: return int32_t(o.velocity[1]);
    case VelocityZ: return int32_t(o.velocity[2]);
    case Radius: return o.radius;
    case Height: return o.height;
    case Floor: return o.floor;
    case Wall: return o.wall;
    case StandsOn: return o.unknown_68;
    case Touched: return o.touched;
    case Paused: return int32_t(o.paused);
    case FrameX: return movement(0);
    case FrameY: return movement(1);
    case FrameZ: return movement(2);
    case Red: return o.own_light[0];
    case Green: return o.own_light[1];
    case Blue: return o.own_light[2];
    case Alpha: return o.alpha;
    case ShadowX: return object_class(o.object_class).shadow_x;
    case ShadowY: return object_class(o.object_class).shadow_y;
    case Magnet: return o.magnet;
    case RedScale: return o.light_scale[0];
    case GreenScale: return o.light_scale[1];
    case BlueScale: return o.light_scale[2];
    case DrawsBlue: return int32_t(o.draws_blue);
    case BlueOffset: return o.blue_offset;
    case ShadowDisabled: return int32_t(o.shadow_disabled);
    case OffsetX: return o.x_offset;
    case OffsetY: return o.y_offset;
    case MeetsSome: return int32_t(o.meets_some);
    default: return name;                 // as in the original: the number of the unknown field
    }
}
bool set_field(Object& o, int name, int16_t v) {
    switch (name) {
    case X: o.x = v; break;
    case Y: o.y = v; break;
    case Z: o.z = v; break;
    case Direction: o.direction = int8_t(v); break;
    case Animation: show_animation(o, uint8_t(v)); break;
    case WantedAnimation: o.wanted_animation = int8_t(v); break;
    case Frame: o.frame = v; break;
    case Class: o.object_class = uint16_t(v); break;
    case VelocityX: o.velocity[0] = v; break;
    case VelocityY: o.velocity[1] = v; break;
    case VelocityZ: o.velocity[2] = v; break;
    case Radius: o.radius = uint16_t(v); break;
    case Height: o.height = uint16_t(v); break;
    case Paused: o.paused = uint32_t(int32_t(v)); break;
    case Red: o.own_light[0] = uint8_t(v); break;
    case Green: o.own_light[1] = uint8_t(v); break;
    case Blue: o.own_light[2] = uint8_t(v); break;
    case Alpha: o.alpha = int8_t(v); break;
    case ShadowX: object_class(o.object_class).shadow_x = v; break;
    case ShadowY: object_class(o.object_class).shadow_y = v; break;
    case Magnet: o.magnet = uint16_t(v); break;
    case RedScale: o.light_scale[0] = uint8_t(v); break;
    case GreenScale: o.light_scale[1] = uint8_t(v); break;
    case BlueScale: o.light_scale[2] = uint8_t(v); break;
    case DrawsBlue: o.draws_blue = uint32_t(int32_t(v)); break;
    case BlueOffset: o.blue_offset = uint16_t(v); break;
    case ShadowDisabled: o.shadow_disabled = uint32_t(int32_t(v)); break;
    case OffsetX: o.x_offset = v; break;
    case OffsetY: o.y_offset = v; break;
    case MeetsSome: o.meets_some = uint32_t(int32_t(v)); break;
    default: return false;
    }
    return true;
}

int32_t joystick(int n) {                 // present, two buttons, x, y
    static constexpr addr kPlaces[] = {0x448754, 0x44875c, 0x44875e, 0x448758, 0x44875a};
    return ref<int16_t>(kPlaces[n]);
}
int32_t mouse(int n) {
    const uint16_t buttons = ref<uint16_t>(0x4693c2);
    switch (n) {
    case 0: return int32_t(ref<uint32_t>(0x4693ac));           // present
    case 1: return ref<int16_t>(0x4693c4);
    case 2: return ref<int16_t>(0x4693c0);
    case 3: return ref<int16_t>(0x4693d0);                      // moved by
    case 4: return ref<int16_t>(0x4693ce);
    case 5: return buttons & 1;
    default: return buttons & 2;
    }
}
constexpr addr kKeysDown = 0x468dd0, kKeysBefore = 0x468e50;   // 128 bytes each
// The three keys that lock have their state in bits instead.
bool lock_state(int key, int32_t& state) {
    const int bit = key == 58 ? 2 : key == 70 ? 1 : key == 69 ? 4 : 0;
    if (bit) state = (ref<uint8_t>(0x468ef0) & bit) != 0;
    return bit != 0;
}
} // namespace

const Parameters& parameters() { return ref<Parameters>(ref<addr>(0x4f2b20 + addr(ref<uint16_t>(0x50e5a2)) * 4)); }

int32_t value_of(const Object& self, int16_t name) {
    const int n = name;
    if (n < kVariables) return n;
    if (n < kLocals.end) return self.locals[n - kLocals.first];
    if (n < kParameters.end) { const Parameters& p = parameters(); return n - kParameters.first < p.count ? p.values[n - kParameters.first] : 0; }
    if (n == kParameterCount) return parameters().count;
    if (n >= kJoystick && n < kJoystick + 5) return joystick(n - kJoystick);
    if (n >= kMouse && n < kMouse + 7) return mouse(n - kMouse);
    if (n < kChangedKeys) {
        int32_t state;
        return lock_state(n - kKeys, state) ? state : ref<uint8_t>(kKeysDown + addr(n - kKeys)) != 0;
    }
    if (n < kChangedKeys + 128) {         // 1: pressed since the last step, -1: released
        const int key = n - kChangedKeys;
        int32_t state;
        return lock_state(key, state) ? state : (ref<uint8_t>(kKeysDown + addr(key)) != 0) - (ref<uint8_t>(kKeysBefore + addr(key)) != 0);
    }
    if (n < kGameEnd) return game_variable(n - kGame);
    if (n < kFieldsEnd) return n < kOwnEnd ? field(self, n - kOwn) : field(*self.target, n - kTarget);
    switch (n) {
    case kScreen + ViewX: return camera_x();
    case kScreen + ViewY: return camera_y();
    case kScreen + ViewWidth: return view().width;
    case kScreen + ViewHeight: return view().height;
    case kScreen + Gravity: return int32_t(gravity());
    case kScreen + SkipPressed: return ref<int32_t>(0x512410);
    case kState: return self.target.value != 0;
    case kState + 1: return uint16_t((int32_t(self.target.value) - int32_t(guest::to_guest(&object(0)))) / int32_t(sizeof(Object)));
    case kState + 2: return uint16_t((int32_t(guest::to_guest(&self)) - int32_t(guest::to_guest(&object(0)))) / int32_t(sizeof(Object)));
    case kState + 3: return self.path_length != 0;
    case kState + 4: return self.path_length;
    default: return n;
    }
}
bool assign(Object& self, int16_t name, int16_t v) {
    const int n = name;
    if (n >= kGame && n < kGameEnd) { game_variable(n - kGame) = v; return true; }
    if (n >= kOwn && n < kFieldsEnd) return n < kOwnEnd ? set_field(self, n - kOwn, v) : set_field(*self.target, n - kTarget, v);
    if (n == kScreen + ViewX || n == kScreen + ViewY) {
        (n == kScreen + ViewX ? camera_x() : camera_y()) = v;
        ref<addr>(0x512458) = 0;          // the view follows nothing any more
        return true;
    }
    if (n < kLocals.first || n >= kLocals.end) return false;
    self.locals[n - kLocals.first] = v;
    return true;
}
void show_animation(Object& o, uint8_t animation) {
    if (o.animation == animation) return;
    o.animation = animation;
    if (object_class(o.object_class).animations.get()[animation].palette) engine::call(0x40fa94, {.eax = guest::to_guest(&o)});   // light palette
}
int random() {                            // the generator of the C library that the original was built with
    static const addr seed = guest::call(0x434f65);
    uint32_t& s = ref<uint32_t>(seed);
    s = s * 0x41c64e6d + 0x3039;
    return int(s >> 16 & 0x7fff);
}

int distance(int x0, int y0, int x1, int y1) {
    const int x = std::abs(x1 - x0), y = std::abs(y1 - y0);
    return x + y - (std::min(x, y) >> 1);
}
int direction(int x, int y) {
    const int across = std::abs(x), along = std::abs(y);
    if (along < across * 2 / 7) return x < 0 ? 6 : 2;
    if (across < along * 5 / 6) return y < 0 ? 0 : 4;
    if (x < 0) return y < 0 ? 7 : 5;
    return y < 0 ? 1 : 3;
}
int angle(int16_t x, int16_t y) { return (int16_t(int(x87::atan2_times(x, -y, 180.0) * 0.3183101550488765)) + 360) % 360; }
double flattened(double angle) {
    const double a = x87::acos_of_positive(x87::square_of_cosine(angle));
    if (angle < 3.14159) return angle <= 1.570795 ? a : 3.14159 - a;
    return angle < 4.712385 ? a + 3.14159 : 6.28318 - a;
}
int between(int16_t v, int16_t a, int16_t b) { return std::clamp(v, std::min(a, b), std::max(a, b)); }
} // namespace ijh::port::script
