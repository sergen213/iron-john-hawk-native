#include "input/router.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace ijh::input {
namespace {
constexpr Code kEsc = 0x01, kEnter = 0x1c, kSpace = 0x39, kUp = 0xc8, kLeft = 0xcb, kRight = 0xcd, kDown = 0xd0, kForward = 0x11, kShift = 0x2a, kHome = 0xc7, kDelete = 0xd3;
constexpr double kStepsPerSecond = 14.4;                    // the game's; it turns by at most one per step for a key
constexpr double kPointerSpeed = 420;                       // game pixels a second
constexpr double kPress = 0.35, kRelease = 0.25;            // of the way after the dead zone
constexpr double kFullTurn = 0.9;
constexpr int kScreenUp = 0;                                // the hero's direction when he walks up the screen
double value(const PadState& p, int control) { return p[size_t(control)]; }
double axis(const PadState& p, SDL_GamepadAxis a) { return value(p, axis_control(a, false)) - value(p, axis_control(a, true)); }
bool turns(Code c) { return c == kLeft || c == kRight; }
} // namespace

Router::Router(const Settings& s, Program& p)
    : program_(p), feeder_(p), level_keys_(assign(s, kLevel)), inventory_keys_(assign(s, kInventory)), direct_(s.stick_direct), rumble_percent_(s.rumble) {
    for (const auto& a : actions()) {
        Assigned x{&a, code_of(a.id), {}};
        for (const auto& name : names_of(s.buttons, a, true)) if (const auto c = control_from_name(name)) x.controls.push_back(*c);
        if (x.controls.empty()) continue;
        if (a.id == "quick_items") { quick_control_ = x.controls.front(); continue; }
        if (places(a.id) & kLevel) level_pad_.push_back(x);
        if (places(a.id) & kInventory) inventory_pad_.push_back(std::move(x));
    }
}

// Every key keeps its meaning until another action takes it. An action with an empty entry takes its own keys out.
Router::Keys Router::assign(const Settings& s, unsigned place) {
    Keys keys;
    for (int i = 0; i < kPressCount; ++i) keys[size_t(i)] = original_code(i);
    const auto each = [&](auto&& f) { for (const auto& a : actions()) if (const auto own = s.keys.find(a.id); own != s.keys.end() && (places(a.id) & place)) f(a, split_names(own->second)); };
    each([&](const ActionInfo& a, const std::vector<std::string>& names) {
        if (names.empty()) for (const auto& n : a.default_keys) if (const auto k = press_from_name(n)) keys[size_t(*k)].reset();
    });
    each([&](const ActionInfo& a, const std::vector<std::string>& names) {
        for (const auto& n : names)
            if (const auto k = press_from_name(n)) keys[size_t(*k)] = std::ranges::contains(a.default_keys, n) ? original_code(*k) : code_of(a.id) >= 0 ? std::optional<Code>(code_of(a.id)) : std::nullopt;
    });
    return keys;
}

void Router::press(int press, bool down, Clock::time_point now) {
    if (press < 0 || press >= kPressCount) return;
    auto& held = held_[size_t(press)];
    if (down) {
        pad_used_ = false;
        if (held) return;
        const auto code = view_.screen == Screen::Level ? level_keys_[size_t(press)] : view_.screen == Screen::Inventory ? inventory_keys_[size_t(press)] : original_code(press);
        if (!code) return;
        held = code;
        feeder_.hold(*code, now);
    } else if (held) feeder_.let(*std::exchange(held, std::nullopt), now);
}
void Router::motion(double dx, double dy, double pixels) {
    const double size = points() ? pixels : 1;
    motion_x_ += dx * size; motion_y_ += dy * size;
    send_motion();
}
void Router::send_motion() {
    const int dx = int(motion_x_), dy = int(motion_y_);
    motion_x_ -= dx; motion_y_ -= dy;
    if (dx || dy) program_.feed_motion(dx, dy);
}
void Router::release_all() {
    feeder_.release_all();
    held_ = {}; wanted_ = {}; typing_.clear(); typed_.reset(); on_ = {};
    motion_x_ = motion_y_ = 0;
    returned_ = true;
}

bool Router::on(int c, const PadState& p) { return on_[size_t(c)] = value(p, c) >= (on_[size_t(c)] ? kRelease : kPress); }

void Router::change_screen(const PadState& raw, Clock::time_point now) {
    // A button that is still down from the last screen must not act in the next one. Walking may go on.
    for (int c = 0; c < kControlCount; ++c)
        stale_[size_t(c)] = value(raw, c) > 0 && !(view_.screen == Screen::Level && (is_stick(c) || is_dpad(c)));
    on_ = {};
    pointing_ = false; moving_ = -1; turned_from_ = -1;
    stop_typing(now);
    motion_x_ = motion_y_ = 0;
}

void Router::update(const GameView& view, const PadState& raw, Clock::time_point now) {
    const double seconds = last_ == Clock::time_point{} ? 0 : std::min(0.1, std::chrono::duration<double>(now - last_).count());
    last_ = now;
    const GameView before = std::exchange(view_, view);
    if (before.screen != view.screen) change_screen(raw, now);
    if (std::exchange(returned_, false)) for (int c = 0; c < kControlCount; ++c) stale_[size_t(c)] = value(raw, c) > 0;
    for (int c = 0; c < kControlCount; ++c) if (value(raw, c) >= kPress && value(raw_, c) < kPress) pad_used_ = true;
    raw_ = raw;
    PadState pad = raw;
    for (size_t c = 0; c < pad.size(); ++c) {
        if (raw[c] <= 0) stale_[c] = false;
        if (stale_[c]) pad[c] = 0;
    }

    Wanted wanted{};
    switch (view.screen) {
    case Screen::Level: level(view, pad, wanted, seconds, now); break;
    case Screen::Inventory:
        pointer(pad, wanted, seconds);
        inventory(pad, wanted);
        navigation(pad, wanted, false, now);
        break;
    case Screen::Dialog:
        pointer(pad, wanted, seconds);
        navigation(pad, wanted, true, now);
        dialog(view, pad, wanted);
        break;
    case Screen::Page:                                      // Enter ends films, help and pictures; Esc not every picture
        for (const auto b : {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_BACK}) wanted[size_t(kEnter)] |= on(b, pad);
        break;
    }
    if (pad_used_ && before.screen == Screen::Level && view.screen == Screen::Level) feel(before);
    for (size_t c = 0; c < wanted.size(); ++c)
        if (wanted[c] != wanted_[c]) { if (wanted[c]) feeder_.hold(Code(c), now); else feeder_.let(Code(c), now); }
    wanted_ = wanted;
    feeder_.pump(now);
    type_on(now);
}

// ---- level ----------------------------------------------------------------------------------------------------------
void Router::level(const GameView& v, const PadState& given, Wanted& wanted, double seconds, Clock::time_point now) {
    PadState pad = given;
    if (quick_control_ >= 0 && on(quick_control_, pad)) {
        constexpr SDL_GamepadButton order[] = {SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT};
        for (int i = 0; i < 4; ++i) {
            const auto c = size_t(order[i]);
            wanted[size_t(0x3b + i)] = on(order[i], pad);
            if (pad[c] > 0) stale_[c] = true;               // one press, one use; and no walking when the other button is let go first
            pad[c] = 0;
        }
    }
    if (direct_) {
        walk_towards(v, pad, wanted, now);
        for (const auto a : {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY}) for (const bool n : {false, true}) pad[size_t(axis_control(a, n))] = 0;
    }
    double turn = 0;
    for (const auto& a : level_pad_)
        for (const int c : a.controls) {
            if (!turns(a.code) || !is_stick(c)) { wanted[size_t(a.code)] |= on(c, pad); continue; }
            // A stick that is not pushed all the way turns him slower than a key, as a slow hand on the mouse does.
            const double s = value(pad, c);
            if (s >= kFullTurn) wanted[size_t(a.code)] = true;
            else turn += a.code == kLeft ? -s : s;
        }
    if (turn != 0 && !wanted[size_t(kLeft)] && !wanted[size_t(kRight)] && v.turn_unit > 0) {
        motion_x_ += std::clamp(turn, -1.0, 1.0) * kStepsPerSecond * v.turn_unit * seconds;
        send_motion();
    }
}
// The stick points where he shall go on the screen. He turns as far per step as he does for a quick mouse.
void Router::walk_towards(const GameView& v, const PadState& pad, Wanted& wanted, Clock::time_point now) {
    const double x = axis(pad, SDL_GAMEPAD_AXIS_LEFTX), y = axis(pad, SDL_GAMEPAD_AXIS_LEFTY);
    if (std::hypot(x, y) < kPress || v.turn_unit <= 0) { turned_from_ = -1; return; }
    const int aim = int(std::lround(std::atan2(x, -y) / (std::numbers::pi / 8))) + kScreenUp;
    const int off = ((aim - v.direction + 8) & 15) - 8;     // -8 to 7, clockwise
    wanted[size_t(kForward)] = std::abs(off) <= 2;
    if (off == 0 || (turned_from_ == v.direction && now - turned_at_ < std::chrono::milliseconds(150))) return; // the last turn is not done yet
    const int by = std::clamp(off, -3, 3);
    turned_from_ = v.direction; turned_at_ = now;
    program_.feed_motion(by * v.turn_unit + (by < 0 && v.turn_rest == 0 ? 1 : 0), 0); // it rounds down when turning left
}
void Router::feel(const GameView& before) {
    if (rumble_percent_ <= 0 || before.turn_unit <= 0 || view_.turn_unit <= 0) return; // there is no hero while a level is loaded
    const double most = rumble_percent_ / 100.0;
    if (const int lost = before.health - view_.health; lost > 0) {
        const double s = std::min(1.0, 0.4 + lost / 40.0) * most;
        rumble_ = Rumble{s, s * 0.6, view_.health <= 0 ? 600 : 220};
    } else if (const int shot = before.rounds - view_.rounds; shot > 0 && before.weapon == view_.weapon) {
        switch (view_.weapon) {
        case 41: rumble_ = Rumble{0, 0.4 * most, 70}; break; // pistol
        case 42: rumble_ = Rumble{0.3 * most, 0.6 * most, 90}; break;
        case 43: rumble_ = Rumble{0.8 * most, 0.5 * most, 140}; break;
        case 44: rumble_ = Rumble{most, 0.5 * most, 220}; break;
        default: break;
        }
    }
}

// ---- menus ----------------------------------------------------------------------------------------------------------
void Router::pointer(const PadState& pad, Wanted& wanted, double seconds) {
    const double x = axis(pad, SDL_GAMEPAD_AXIS_RIGHTX), y = axis(pad, SDL_GAMEPAD_AXIS_RIGHTY), size = std::hypot(x, y);
    if (size > 0) {
        pointing_ = true;
        motion_x_ += x * size * kPointerSpeed * seconds; motion_y_ += y * size * kPointerSpeed * seconds; // slow near the middle
        send_motion();
    }
    if (pointing_) for (int c = 0; c < kControlCount; ++c) if ((is_dpad(c) || (is_stick(c) && c < axis_control(SDL_GAMEPAD_AXIS_RIGHTX, false))) && value(pad, c) >= kPress) pointing_ = false;
    wanted[size_t(kButtonLeft)] = on(SDL_GAMEPAD_BUTTON_RIGHT_STICK, pad) || (pointing_ && on(SDL_GAMEPAD_BUTTON_SOUTH, pad));
}
void Router::inventory(const PadState& pad, Wanted& wanted) {
    for (const auto& a : inventory_pad_)
        for (const int c : a.controls)
            if (!turns(a.code) && !(pointing_ && c == SDL_GAMEPAD_BUTTON_SOUTH)) wanted[size_t(a.code)] |= on(c, pad);
}
// Moves the marker, and goes on moving it while the direction is held. The program itself waits for the release.
void Router::navigation(const PadState& pad, Wanted& wanted, bool vertical, Clock::time_point now) {
    int way = -1;
    if (vertical) {
        const double x = axis(pad, SDL_GAMEPAD_AXIS_LEFTX), y = axis(pad, SDL_GAMEPAD_AXIS_LEFTY);
        if (std::max(std::abs(x), std::abs(y)) >= 0.5) way = std::abs(y) >= std::abs(x) ? (y < 0 ? kUp : kDown) : (x < 0 ? kLeft : kRight);
        if (on(SDL_GAMEPAD_BUTTON_DPAD_UP, pad)) way = kUp;
        else if (on(SDL_GAMEPAD_BUTTON_DPAD_DOWN, pad)) way = kDown;
        else if (on(SDL_GAMEPAD_BUTTON_DPAD_LEFT, pad)) way = kLeft;
        else if (on(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, pad)) way = kRight;
    } else
        for (const auto& a : inventory_pad_) if (turns(a.code)) for (const int c : a.controls) if (on(c, pad)) way = a.code;
    if (way != std::exchange(moving_, way)) moving_since_ = now;
    if (way < 0) return;
    const auto held = std::chrono::duration_cast<std::chrono::milliseconds>(now - moving_since_).count();
    wanted[size_t(way)] = held < 380 || (held - 380) / 70 % 2 == 1;
}
void Router::dialog(const GameView& v, const PadState& pad, Wanted& wanted) {
    const bool before = on_[SDL_GAMEPAD_BUTTON_SOUTH], a = on(SDL_GAMEPAD_BUTTON_SOUTH, pad);
    wanted[size_t(kEsc)] = on(SDL_GAMEPAD_BUTTON_EAST, pad) || on(SDL_GAMEPAD_BUTTON_START, pad);
    if (!a || pointing_) return;
    if (v.widget == Widget::Text && !v.typing) { if (!before && typing_.empty()) type_name(v); return; }
    if (!typing_.empty()) return;
    if (v.widget == Widget::Switch) wanted[size_t(kSpace)] = true;
    else if (v.widget != Widget::Slider) wanted[size_t(kEnter)] = true; // Enter on a slider would close the page
}
// Without a keyboard a saved game is called "Game 1" to "Game 6" after its row; the name of the game that it replaces would
// mislead. A second press of the button saves, Esc brings the old name back.
void Router::type_name(const GameView& v) {
    const auto tap = [&](Code c) { typing_.push_back({c, true}); typing_.push_back({c, false}); };
    tap(kEnter);
    tap(kHome);
    for (int i = 0; i < v.text_length; ++i) tap(kDelete);
    typing_.push_back({kShift, true}); tap(0x22); typing_.push_back({kShift, false});
    for (const Code c : {0x1e, 0x32, 0x12, 0x39}) tap(c);
    tap(0x02 + std::clamp(v.entry, 1, 9) - 1);
    std::ranges::reverse(typing_);
}
void Router::stop_typing(Clock::time_point now) {
    for (size_t i = typing_.size(); i-- > 0;)               // what is down now has a release to come, but no press before it
        if (const auto [code, down] = typing_[i]; !down && std::find(typing_.begin() + ptrdiff_t(i), typing_.end(), std::pair{code, true}) == typing_.end()) feeder_.let(code, now);
    typing_.clear();
    typed_.reset();
}
void Router::type_on(Clock::time_point now) {
    if (typing_.empty() || feeder_.pending()) return;
    const auto [code, down] = typing_.back();
    if (typed_ && !(program_.seen(typed_->first, typed_->second) || now - typed_at_ > Feeder::kPatience)) return;
    typing_.pop_back();
    if (down) feeder_.hold(code, now); else feeder_.let(code, now);
    typed_ = {code, down}; typed_at_ = now;
    if (typing_.empty()) typed_.reset();
}
} // namespace ijh::input
