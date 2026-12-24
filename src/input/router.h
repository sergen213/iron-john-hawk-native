#pragma once
// Turns what the user does into keys of the original. Without assignments every key and mouse button arrives as it is. The
// controller has a layout for each kind of screen. Main thread only; the window and SDL's devices are in input.h.
#include <optional>
#include <utility>
#include <vector>
#include "core/config.h"
#include "input/actions.h"
#include "input/controls.h"
#include "input/feeder.h"
#include "input/game_view.h"

namespace ijh::input {
class Router {
public:
    Router(const Settings&, Program&);
    void press(int press, bool down, Clock::time_point now); // key or mouse button, see keys.h
    // Of the mouse. A pointer goes as far on the screen as the desktop's would: `pixels` is the size of a step in game pixels.
    // In a level there is none; the hero turns by the plain motion, as in the original, whatever the size of the window.
    void motion(double dx, double dy, double pixels);
    bool points() const { return view_.screen != Screen::Level; }
    double rest_x() const { return motion_x_; }             // below one game pixel, not yet passed on
    double rest_y() const { return motion_y_; }
    void update(const GameView&, const PadState&, Clock::time_point now); // often, also when nothing happened
    void release_all();                                     // the window lost the focus
    bool pending() const { return feeder_.pending() || !typing_.empty(); }
    struct Rumble { double low = 0, high = 0; int ms = 0; };
    std::optional<Rumble> take_rumble() { return std::exchange(rumble_, std::nullopt); }

private:
    using Keys = std::array<std::optional<Code>, kPressCount>;
    using Wanted = std::array<bool, kCodeCount>;
    struct Assigned { const ActionInfo* action; Code code; std::vector<int> controls; };
    static Keys assign(const Settings&, unsigned place);
    void change_screen(const PadState& raw, Clock::time_point);
    void level(const GameView&, const PadState&, Wanted&, double seconds, Clock::time_point);
    void inventory(const PadState&, Wanted&);
    void dialog(const GameView&, const PadState&, Wanted&);
    void navigation(const PadState&, Wanted&, bool vertical, Clock::time_point);
    void pointer(const PadState&, Wanted&, double seconds);
    void walk_towards(const GameView&, const PadState&, Wanted&, Clock::time_point);
    void type_name(const GameView&);
    void type_on(Clock::time_point);
    void stop_typing(Clock::time_point);
    void feel(const GameView&);
    bool on(int control, const PadState&);                  // with some slack, so that a trembling stick does not hammer
    void send_motion();

    Program& program_;
    Feeder feeder_;
    Keys level_keys_, inventory_keys_;
    std::array<std::optional<Code>, kPressCount> held_;     // what each key that is down was passed on as
    std::vector<Assigned> level_pad_, inventory_pad_;
    int quick_control_ = -1;
    bool direct_ = false;
    int rumble_percent_ = 0;

    GameView view_;
    Clock::time_point last_{};
    PadState raw_{};
    std::array<bool, kControlCount> stale_{}, on_{};        // stale: held since before the screen changed
    Wanted wanted_{};
    bool pad_used_ = false;                                 // the last thing touched was the controller
    bool pointing_ = false;                                 // the right stick was used last: A clicks
    int moving_ = -1;                                       // direction of the marker in a menu, and since when
    Clock::time_point moving_since_{}, turned_at_{};
    double motion_x_ = 0, motion_y_ = 0;                    // not yet passed on
    int turned_from_ = -1;
    std::vector<std::pair<Code, bool>> typing_;             // still to be typed, last one first
    std::optional<std::pair<Code, bool>> typed_;            // the program has to see it before the next one
    Clock::time_point typed_at_{};
    bool returned_ = false;                                 // the window has just got the focus back
    std::optional<Rumble> rumble_;
};
} // namespace ijh::input
