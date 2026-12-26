// The screen, the mouse and the settings by way of the emulated DirectDraw, DirectInput and Windows (src/win32). The objects lie where the original has them,
// so that its code can go on with them.
#include "port/screens_platform.h"
#include "port/resources.h"
#include "port/screens.h"
#include "port/screens_watch.h"
#include "port/script_engine.h"
#include <array>
#include <cstring>
#include <utility>

namespace ijh::port::platform {
using namespace guest;
using watch::Method;
namespace {
addr& direct_draw() { return ref<addr>(0x447088); }
addr& window() { return ref<addr>(0x512a04); }
addr& mouse() { return ref<addr>(0x469398); }
constexpr addr kSettings = 0x4447b8;      // name of the file
constexpr uint32_t kTooMany = 0x104;      // characters of a setting

enum Import : addr {                      // places in the program's table of imports
    CoCreateInstance = 0x43f364, CoInitialize = 0x43f368, CoUninitialize = 0x43f36c, CreateWindowExA = 0x43f37c, DefWindowProcA = 0x43f380, DestroyWindow = 0x43f384,
    LoadIconA = 0x43f3a0, MessageBoxA = 0x43f3a8, PostQuitMessage = 0x43f3b0, RegisterClassA = 0x43f3b4, SetCursor = 0x43f3bc, ShowCursor = 0x43f3c8, ShowWindow = 0x43f3cc,
    UpdateWindow = 0x43f3d4, GetCommandLineA = 0x43f508, GetPrivateProfileIntA = 0x43f558, GetPrivateProfileStringA = 0x43f55c, DirectInputCreateA = 0x43f634,
};
uint32_t system(Import f, std::initializer_list<uint32_t> a = {}) { return guest::call(ref<addr>(f), a); }
uint32_t method(addr object, uint32_t offset, std::initializer_list<uint32_t> a) { return guest::call(ref<addr>(ref<addr>(object) + offset), a); }
void require(uint32_t result, const char* what) { if (int32_t(result) < 0) resource::give_up(std::string("Cannot ") + what + "."); }

#pragma pack(push, 1)
struct WindowClass { uint32_t style; addr procedure; uint32_t class_bytes, window_bytes; addr instance, icon, cursor, background, menu, name; };
struct Description { uint32_t size = 0x6c, flags = 0, h = 0, w = 0, pitch = 0, buffers = 0, unused[3]{}; addr pixels = 0; uint32_t more[16]{}, caps = 0; };  // DDSURFACEDESC
struct MouseState { int32_t x, y, z; uint8_t buttons[4]; };
struct Property { uint32_t size, header_size, object, how, value; };
#pragma pack(pop)
static_assert(sizeof(Description) == 0x6c && offsetof(Description, pixels) == 0x24 && offsetof(Description, caps) == 0x68);
constexpr uint32_t kHasCaps = 1, kHasSize = 6, kHasBuffers = 0x20;

// ---- the window, which nobody sees: it only tells whether the program is active ----------------------------------------------------------------------------
constexpr addr kProcedure = 0x42dad0, kFocusChanged = 0x42c414;
int32_t& active() { return ref<int32_t>(0x447080); }
uint32_t window_message(uint32_t w, uint32_t message, uint32_t a, uint32_t b) {
    enum { Destroy = 2, Paint = 0xf, ActivateProgram = 0x1c, ChooseCursor = 0x20 };
    switch (message) {
    case Destroy: system(PostQuitMessage, {0}); break;
    case Paint: return 1;
    case ActivateProgram:
        if (int32_t(a) == active()) break;
        engine::call(kFocusChanged, {.eax = !a});
        active() = int32_t(a);
        break;
    case ChooseCursor: system(SetCursor, {0}); return 1;
    default: break;
    }
    return system(DefWindowProcA, {w, message, a, b});
}
void open_window(int w, int h) {
    const engine::Shared<std::array<char, 10>> name({'I', 'r', 'o', 'n', ' ', 'J', 'o', 'h', 'n', 0});
    const addr instance = ref<addr>(0x5129e8);
    const engine::Shared<WindowClass> window_class({3, kProcedure, 0, 0, instance, system(LoadIconA, {instance, 0x7f00}), 0, 0, 0, name.at()});
    system(RegisterClassA, {window_class.at()});
    const addr made = system(CreateWindowExA, {0x40000, name.at(), name.at(), 0x80000000, 0, 0, uint32_t(w), uint32_t(h), 0, 0, instance, 0});
    if (!made) resource::give_up("Cannot create the window.");
    engine::call(0x42cb2c, {.eax = made});                    // keeps it
    system(ShowCursor, {0}); system(ShowWindow, {made, 5}); system(UpdateWindow, {made});
}
Picture make_surface(const Description& wanted) {
    const engine::Shared<Description> description(wanted);
    const engine::Shared<addr> made;
    require(watch::call(Method::MakeSurface, {direct_draw(), description.at(), made.at(), 0}), "make a picture");
    return *made;
}
} // namespace

void start_screen() {
    if (direct_draw()) return;
    constexpr addr kClass = 0x42d030, kInterface = 0x42d060;
    system(CoInitialize, {0});
    require(system(CoCreateInstance, {kClass, 0, 7, kInterface, 0x447088}), "start DirectDraw");
    require(method(direct_draw(), 0x48, {direct_draw(), 0}), "start DirectDraw");
}
Screen open_screen(int w, int h) {
    constexpr uint32_t kWholeScreen = 0x11, kShownWithNext = 0x218, kNext = 4;
    open_window(w, h);
    const addr d = direct_draw();
    require(method(d, 0x50, {d, window(), kWholeScreen}), "take over the screen");
    require(method(d, 0x54, {d, uint32_t(w), uint32_t(h), 16, 0, 0}), "change the size of the screen");
    const Picture shown = make_surface({.flags = kHasCaps | kHasBuffers, .buffers = 1, .caps = kShownWithNext});
    const engine::Shared<uint32_t> caps(kNext);
    const engine::Shared<addr> next;
    require(method(shown, 0x30, {shown, caps.at(), next.at()}), "find the second picture of the screen");
    return {shown, *next};
}
void close_screen(Picture shown) {
    const addr d = direct_draw();
    if (!d) return;
    method(d, 0x4c, {d});                                     // the size of before
    drop_picture(shown);                                      // with the next one
    system(DestroyWindow, {window()});
    engine::call(0x42cb2c, {.eax = 0});
    method(d, 0x08, {d});
    system(CoUninitialize);
    direct_draw() = 0;
}
Picture make_picture(int w, int h) {
    return make_surface({.flags = kHasCaps | kHasSize, .h = uint32_t(h), .w = uint32_t(w), .caps = 0x840});
}
void drop_picture(Picture p) { watch::call(Method::Release, {p}); }
Pixels lock(Picture p) {
    constexpr uint32_t kWait = 0x801;
    const engine::Shared<Description> d;
    watch::call(Method::Lock, {p, 0, d.at(), kWait, 0});
    return {d->pixels, int(d->pitch), int(d->w), int(d->h)};
}
void unlock(Picture p) { watch::call(Method::Unlock, {p, 0}); }
void show(Picture shown) { watch::call(Method::Flip, {shown, 0, 1}); }
void copy(Picture to, Picture from, int w, int h) {
    const engine::Shared<std::array<int32_t, 4>> area({0, 0, w, h});
    watch::call(Method::CopyFast, {to, 0, 0, from, area.at(), 0x10});
}

// ---- mouse ---------------------------------------------------------------------------------------------------------------------------------------------
void open_mouse() {
    constexpr addr kSystemMouse = 0x42c670, kFormat = 0x43e780;
    const engine::Shared<addr> input;
    require(system(DirectInputCreateA, {ref<addr>(0x5129e8), 0x500, input.at(), 0}), "start DirectInput");
    const addr i = *input;
    require(method(i, 0x0c, {i, kSystemMouse, 0x469398, 0}), "find the mouse");
    method(i, 0x08, {i});
    const addr m = mouse();
    const engine::Shared<Property> relative({0x14, 0x10, 0, 0, 1});
    method(m, 0x2c, {m, kFormat});
    method(m, 0x34, {m, window(), 6});
    method(m, 0x18, {m, 2, relative.at()});
    method(m, 0x1c, {m});
}
void close_mouse() {
    const addr m = std::exchange(mouse(), 0);
    if (m) method(m, 0x08, {m});
}
Mouse read_mouse() {
    const engine::Shared<MouseState> s;
    watch::call(Method::MouseState, {mouse(), sizeof(MouseState), s.at()});
    return {int16_t(s->x), int16_t(s->y), bool(s->buttons[0] & 0x80), bool(s->buttons[1] & 0x80)};
}

// ---- IronJohn.INI --------------------------------------------------------------------------------------------------------------------------------------
namespace {
class Text {                              // for the program's memory
public:
    explicit Text(const std::string& s) : block_(uint32_t(s.size()) + 1) { std::memcpy(ptr(block_.at()), s.c_str(), s.size() + 1); }
    addr at() const { return block_.at(); }
private:
    engine::Scratch block_;
};
} // namespace
std::string setting(const char* section, const char* name, const std::string& otherwise) {
    const Text s(section), n(name), o(otherwise);
    const engine::Scratch found(kTooMany);
    system(GetPrivateProfileStringA, {s.at(), n.at(), o.at(), found.at(), kTooMany, kSettings});
    return ptr<char>(found.at());
}
int setting(const char* section, const char* name, int otherwise) {
    const Text s(section), n(name);
    return int(system(GetPrivateProfileIntA, {s.at(), n.at(), uint32_t(otherwise), kSettings}));
}
std::string command_line() { return ptr<char>(system(GetCommandLineA)); }
void show_error(const std::string& what) {
    const Text text(what), title("Iron John");
    system(MessageBoxA, {0, text.at(), title.at(), 0x10});
}

void on_window_message(Call& c) { c.r.eax = window_message(c.args[0], c.args[1], c.args[2], c.args[3]); }
} // namespace ijh::port::platform
