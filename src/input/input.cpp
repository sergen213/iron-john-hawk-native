#include "input/input.h"
#include "core/log.h"
#include "win32/host.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <utility>

namespace ijh::input {
namespace {
struct Game final : Program {
    void feed(Code c, bool down) override { if (c < 256) win32::feed_key(uint32_t(c), down); else win32::feed_mouse_button(c - kButtonLeft, down); }
    void feed_motion(int dx, int dy) override { win32::feed_mouse_motion(dx, dy); }
    bool seen(Code c, bool down) const override { return game_has_seen(c, down); }
};
int mouse_press(uint8_t button) {
    switch (button) {
    case SDL_BUTTON_LEFT: return kMouseLeft;
    case SDL_BUTTON_RIGHT: return kMouseRight;
    case SDL_BUTTON_MIDDLE: return kMouseMiddle;
    case SDL_BUTTON_X1: return kMouse4;
    case SDL_BUTTON_X2: return kMouse5;
    default: return -1;
    }
}
} // namespace

Input::Input(const Settings& s) : settings_(s), program_(std::make_unique<Game>()), router_(s, *program_) {}
Input::~Input() { close(); }
void Input::open() {
    if (settings_.controller && !SDL_InitSubSystem(SDL_INIT_GAMEPAD)) log::warn(log::Cat::Input, "no controller support: {}", SDL_GetError());
    for (const bool button : {false, true})
        for (const auto& [action, names] : button ? settings_.buttons : settings_.keys) {
            if (!places(action)) log::warn(log::Cat::Input, "unknown action in the settings: {}", action);
            for (const auto& n : split_names(names)) if (!valid_name(n, button)) log::warn(log::Cat::Input, "unknown {} for {}: {}", button ? "button" : "key", action, n);
        }
    for (const auto& c : conflicts(settings_)) log::warn(log::Cat::Input, "{} is assigned twice: {}, {}", c.name, c.first->label, c.second->label);
}
void Input::close() {
    for (const auto& [id, pad] : pads_) SDL_CloseGamepad(pad);
    pads_.clear();
    pad_ = nullptr;
}

void Input::use_pad(SDL_Gamepad* pad) {
    if (pad == pad_) return;
    pad_ = pad;
    if (pad) log::info(log::Cat::Input, "controller: {} ({})", SDL_GetGamepadName(pad), family_name(family_of(pad)));
}
void Input::add_pad(uint32_t id) {
    if (!settings_.controller || pads_.contains(id)) return;
    SDL_Gamepad* pad = SDL_OpenGamepad(id);
    if (!pad) { log::warn(log::Cat::Input, "a controller could not be opened: {}", SDL_GetError()); return; }
    pads_[id] = pad;
    if (!pad_) use_pad(pad);
}
void Input::remove_pad(uint32_t id) {
    const auto it = pads_.find(id);
    if (it == pads_.end()) return;
    SDL_Gamepad* gone = it->second;
    pads_.erase(it);
    if (gone == pad_) {                                     // the next update finds nothing pressed
        log::info(log::Cat::Input, "the controller is gone");
        pad_ = nullptr;
        if (!pads_.empty()) use_pad(pads_.begin()->second);
    }
    SDL_CloseGamepad(gone);
}

void Input::handle(const SDL_Event& e, double pixels, double pixels_down) {
    const auto now = Clock::now();
    switch (e.type) {
    case SDL_EVENT_WINDOW_FOCUS_GAINED: focused_ = true; break;
    case SDL_EVENT_WINDOW_FOCUS_LOST: focused_ = false; router_.release_all(); break;
    case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: if (!e.key.repeat) router_.press(e.key.scancode, e.key.down, now); break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: router_.press(mouse_press(e.button.button), e.button.down, now); break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (const int steps = e.wheel.integer_y; steps) { const int p = steps > 0 ? kWheelUp : kWheelDown; router_.press(p, true, now); router_.press(p, false, now); }
        break;
    case SDL_EVENT_MOUSE_MOTION: router_.motion(e.motion.xrel * settings_.mouse_sensitivity, e.motion.yrel * settings_.mouse_sensitivity * pixels_down / pixels, pixels); break;
    case SDL_EVENT_GAMEPAD_ADDED: add_pad(e.gdevice.which); break;
    case SDL_EVENT_GAMEPAD_REMOVED: remove_pad(e.gdevice.which); break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: if (const auto it = pads_.find(e.gbutton.which); it != pads_.end()) use_pad(it->second); break;
    default: break;
    }
}
PadState Input::read_pad() const {
    PadState p{};
    if (!pad_) return p;
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b) p[size_t(b)] = SDL_GetGamepadButton(pad_, SDL_GamepadButton(b));
    const auto axis = [&](SDL_GamepadAxis a) { return std::clamp(SDL_GetGamepadAxis(pad_, a) / 32767.0, -1.0, 1.0); };
    for (const auto t : {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER}) if (const double v = axis(t); v > 0.05) p[size_t(axis_control(t, false))] = v;
    put_sticks(p, {axis(SDL_GAMEPAD_AXIS_LEFTX), axis(SDL_GAMEPAD_AXIS_LEFTY)}, {axis(SDL_GAMEPAD_AXIS_RIGHTX), axis(SDL_GAMEPAD_AXIS_RIGHTY)},
        {settings_.stick_dead_zone, settings_.stick_curve, settings_.stick_snap});
    return p;
}
void Input::update() {
    if (!focused_) return;
    router_.update(look_at_game(), read_pad(), Clock::now());
    // The desktop's speed and acceleration for the pointer; the bare motion, as DirectInput gave it, for turning.
    if (const bool now = router_.points(); now != std::exchange(pointing_, now)) SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE, now ? "1" : "0");
    if (const auto r = router_.take_rumble(); r && pad_) SDL_RumbleGamepad(pad_, Uint16(r->low * 65535), Uint16(r->high * 65535), Uint32(r->ms));
}
int Input::patience() const { return router_.pending() ? 2 : pad_ && focused_ ? 8 : 250; }
} // namespace ijh::input
