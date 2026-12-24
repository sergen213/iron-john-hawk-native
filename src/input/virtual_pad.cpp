#include "input/virtual_pad.h"
#include "core/log.h"
#include "input/controls.h"
#include <SDL3/SDL.h>

namespace ijh::input {
namespace {
SDL_JoystickID g_id = 0;
SDL_Joystick* g_pad = nullptr;                              // of the script's thread; SDL locks its joysticks itself

bool rumble(void*, Uint16 low, Uint16 high) { log::info(log::Cat::Input, "virtual gamepad: rumble {} {}", low, high); return true; }
std::string plug(const std::string& kind) {
    if (g_pad) return "the gamepad is plugged in already";
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.name = "Virtual gamepad";
    if (kind == "playstation") { d.vendor_id = 0x054c; d.product_id = 0x0ce6; }
    else if (kind == "switch") { d.vendor_id = 0x057e; d.product_id = 0x2009; }
    else if (kind == "deck") { d.vendor_id = 0x28de; d.product_id = 0x1205; }
    else if (kind.empty() || kind == "xbox") { d.vendor_id = 0x045e; d.product_id = 0x0b12; }
    else return "unknown kind of gamepad: " + kind;
    d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT; d.naxes = SDL_GAMEPAD_AXIS_COUNT;
    d.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1; d.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    d.Rumble = &rumble;
    g_id = SDL_AttachVirtualJoystick(&d);
    g_pad = g_id ? SDL_OpenJoystick(g_id) : nullptr;
    if (!g_pad) return SDL_GetError();
    // Triggers rest at the lower end of a joystick axis.
    for (const int a : {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER}) SDL_SetJoystickVirtualAxis(g_pad, a, SDL_JOYSTICK_AXIS_MIN);
    return {};
}
} // namespace

std::string virtual_pad(std::istream& s, const std::function<void(int)>& sleep) {
    std::string op, name;
    s >> op;
    if (op == "plug") { s >> name; return plug(name); }
    if (!g_pad) return "no gamepad is plugged in";
    if (op == "unplug") { SDL_CloseJoystick(g_pad); g_pad = nullptr; return SDL_DetachVirtualJoystick(g_id) ? std::string() : SDL_GetError(); }
    if (!(s >> name)) return "the name is missing";
    constexpr int kShort = 40;                              // so that the main loop has seen it before the next command
    int ms = 0;
    if (op == "button" || op == "hold" || op == "let") {
        const auto b = SDL_GetGamepadButtonFromString(name.c_str());
        if (b == SDL_GAMEPAD_BUTTON_INVALID) return "unknown button " + name;
        if (op != "let") SDL_SetJoystickVirtualButton(g_pad, b, true);
        if (op == "button") sleep(s >> ms ? ms : 100);
        if (op != "hold") SDL_SetJoystickVirtualButton(g_pad, b, false);
        sleep(kShort);
        return {};
    }
    const bool stick = op == "stick", right = name == "right";
    if ((!stick && op != "trigger") || (!right && name != "left")) return "unknown command " + op + " " + name;
    double x = 0, y = 0;
    if (!(s >> x) || (stick && !(s >> y))) return "the value is missing";
    const auto set = [&](SDL_GamepadAxis a, double v) { SDL_SetJoystickVirtualAxis(g_pad, a, Sint16(std::clamp(v, -1.0, 1.0) * 32767)); };
    const auto put = [&](double a, double b) {
        if (stick) { set(right ? SDL_GAMEPAD_AXIS_RIGHTX : SDL_GAMEPAD_AXIS_LEFTX, a); set(right ? SDL_GAMEPAD_AXIS_RIGHTY : SDL_GAMEPAD_AXIS_LEFTY, b); }
        else set(right ? SDL_GAMEPAD_AXIS_RIGHT_TRIGGER : SDL_GAMEPAD_AXIS_LEFT_TRIGGER, a * 2 - 1);
    };
    put(x, y);
    if (s >> ms) { sleep(ms); put(0, 0); }
    sleep(kShort);
    return {};
}
} // namespace ijh::input
