#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <set>
#include "input/router.h"

using namespace ijh;
using namespace ijh::input;
using namespace std::chrono_literals;

namespace {
// Looks at its keys only in step(), and forgets a press that is over by then, like the original.
struct FakeProgram final : Program {
    std::vector<std::pair<Code, bool>> fed;
    std::set<Code> now, seen_down, pressed; // pressed: every key it has noticed
    int dx = 0, dy = 0;
    void feed(Code c, bool down) override { fed.push_back({c, down}); if (down) now.insert(c); else now.erase(c); }
    void feed_motion(int x, int y) override { dx += x; dy += y; }
    bool seen(Code c, bool down) const override { return seen_down.contains(c) == down; }
    void step() { seen_down = now; pressed.insert(now.begin(), now.end()); }
};
struct Input : testing::Test {
    Settings settings;
    FakeProgram program;
    std::optional<Router> router;
    GameView view{.direction = 0, .turn_unit = 100, .turn_rest = 50, .health = 100, .weapon = 41, .rounds = 50};
    PadState pad{};
    Clock::time_point now{1s};
    Router& r() { if (!router) router.emplace(settings, program); return *router; }
    void update(std::chrono::milliseconds dt = 4ms) { now += dt; r().update(view, pad, now); }
    void run(int steps) { for (int i = 0; i < steps * 17; ++i) { update(); if (i % 17 == 16) program.step(); } }
    void key(const char* name, bool down) { r().press(*press_from_name(name), down, now); }
    double& control(const char* name) { return pad[size_t(*control_from_name(name))]; }
    void tap(const char* name) { control(name) = 1; run(1); control(name) = 0; run(3); }
};
bool holds(const FakeProgram& p, std::set<Code> codes) { return p.now == codes; }
} // namespace

TEST_F(Input, KnowsEveryNameInItsTable) {
    std::set<std::string> ids;
    for (const auto& a : actions()) {
        EXPECT_TRUE(ids.insert(a.id).second) << a.id;
        EXPECT_NE(places(a.id), 0u) << a.id;
        for (const auto& n : a.default_keys) EXPECT_TRUE(valid_name(n, false)) << a.id << ' ' << n;
        for (const auto& n : a.default_buttons) EXPECT_TRUE(valid_name(n, true)) << a.id << ' ' << n;
    }
    EXPECT_TRUE(conflicts(settings).empty());
}
TEST_F(Input, ParsesNames) {
    EXPECT_EQ(split_names("W||Up|"), (std::vector<std::string>{"W", "Up"}));
    EXPECT_TRUE(split_names("").empty());
    EXPECT_EQ(control_from_name("righttrigger"), control_from_name("+righttrigger"));
    EXPECT_NE(control_from_name("+leftx"), control_from_name("-leftx"));
    for (const char* bad : {"", "+", "leftx", "-lefttrigger", "+a", "button7"}) EXPECT_FALSE(control_from_name(bad)) << bad;
    EXPECT_FALSE(press_from_name("No Such Key"));
    EXPECT_EQ(press_from_name("Mouse Right"), kMouseRight);
    EXPECT_EQ(control_text("a", Family::PlayStation), "✕");
    EXPECT_EQ(control_text("a", Family::Switch), "B");
    EXPECT_EQ(control_text("+righttrigger", Family::Switch), "ZR");
    EXPECT_EQ(control_text("paddle2", Family::SteamDeck), "L4");
    EXPECT_EQ(control_text("-lefty", Family::Xbox), "left stick up");
}
TEST_F(Input, FindsConflictsWithinOneScreenOnly) {
    settings.keys["jump"] = "w";                            // the name of a key in any case
    settings.keys["item_use"] = "Space";                    // free in the inventory
    settings.buttons["shoot"] = "+lefttrigger";
    const auto c = conflicts(settings);
    ASSERT_EQ(c.size(), 2u);
    EXPECT_FALSE(c[0].button);
    EXPECT_EQ(c[0].first->id, "forward"); EXPECT_EQ(c[0].second->id, "jump");
    EXPECT_TRUE(c[1].button);
    EXPECT_EQ(c[1].first->id, "run"); EXPECT_EQ(c[1].second->id, "shoot");
}

TEST_F(Input, DefaultsPassEveryKeyUnchanged) {
    for (const auto screen : {Screen::Level, Screen::Inventory, Screen::Dialog, Screen::Page}) {
        view.screen = screen;
        update();
        for (int p = 0; p < kMouse4; ++p) {
            program.fed.clear();
            r().press(p, true, now); program.step(); r().press(p, false, now); program.step();
            const auto c = original_code(p);
            if (!c) { EXPECT_TRUE(program.fed.empty()) << p; continue; }
            EXPECT_EQ(program.fed, (std::vector<std::pair<Code, bool>>{{*c, true}, {*c, false}})) << p;
        }
    }
}
TEST_F(Input, AssignedKeySendsTheOriginalOne) {
    settings.keys["jump"] = "J|Mouse Middle";
    settings.keys["back"] = "W";                            // taken from walking forward, which keeps its other key
    settings.keys["always_run"] = "";
    update();
    key("J", true); EXPECT_TRUE(holds(program, {0x39})); key("J", false); run(2);
    key("Mouse Middle", true); EXPECT_TRUE(holds(program, {0x39})); key("Mouse Middle", false); run(2);
    key("Space", true); EXPECT_TRUE(holds(program, {0x39})); key("Space", false); run(2);
    key("W", true); EXPECT_TRUE(holds(program, {0x1f})); key("W", false); run(2);
    key("Up", true); EXPECT_TRUE(holds(program, {0xc8})); key("Up", false); run(2);
    key("CapsLock", true); EXPECT_TRUE(holds(program, {})); key("CapsLock", false);
    view.screen = Screen::Inventory; run(2);
    key("W", true); EXPECT_TRUE(holds(program, {0x11})); key("W", false); run(2); // assignments of the level end with it
    view.screen = Screen::Dialog; run(2);
    key("J", true); EXPECT_TRUE(holds(program, {0x24}));    // typing a name
}
TEST_F(Input, ReleasesWhatWasPressedWhenTheScreenChanges) {
    settings.keys["forward"] = "E";
    update();
    key("E", true); run(1);
    EXPECT_TRUE(holds(program, {0x11}));
    view.screen = Screen::Inventory; run(1);
    key("E", false); run(1);
    EXPECT_TRUE(holds(program, {}));
}
TEST_F(Input, ShortPressIsSeen) {
    update();
    key("Space", true); key("Space", false);
    EXPECT_TRUE(r().pending());
    run(2);
    EXPECT_TRUE(program.pressed.contains(0x39));
    EXPECT_TRUE(holds(program, {}));
    EXPECT_FALSE(r().pending());
}
TEST_F(Input, ReleaseIsNotHeldBackForever) {              // a level is being loaded and nobody looks
    update();
    key("Space", true); key("Space", false);
    update(300ms);
    EXPECT_TRUE(holds(program, {}));
}
TEST_F(Input, TwoKeysForOneActionAreCounted) {
    settings.keys["forward"] = "T|G";
    update();
    key("T", true); key("G", true); program.step(); key("T", false); run(1);
    EXPECT_TRUE(holds(program, {0x11}));
    key("G", false); run(1);
    EXPECT_TRUE(holds(program, {}));
}
TEST_F(Input, LosingTheFocusReleasesEverything) {
    control("a") = 1; update();
    key("W", true); run(1);
    EXPECT_TRUE(holds(program, {0x11, 0x39}));
    r().release_all();
    EXPECT_TRUE(holds(program, {}));
    run(2);                                                 // the button is still down when the window comes back
    EXPECT_TRUE(holds(program, {}));
    control("a") = 0; run(1); control("a") = 1; run(1);
    EXPECT_TRUE(holds(program, {0x39}));
}

TEST_F(Input, DeadZoneIsRoundAndTheRestIsStretched) {
    EXPECT_EQ(shape_stick({0.14, 0.14}, 20, 1).x, 0);
    EXPECT_NEAR(shape_stick({0.6, 0}, 20, 1).x, 0.5, 1e-9);
    EXPECT_NEAR(shape_stick({0.6, 0}, 20, 2).x, 0.25, 1e-9);
    EXPECT_NEAR(shape_stick({0, -1}, 20, 2).y, -1, 1e-9);
    const auto corner = shape_stick({1, 1}, 20, 1);         // some sticks reach the corner: still no longer than 1
    EXPECT_NEAR(std::hypot(corner.x, corner.y), 1, 1e-9);
    EXPECT_EQ(shape_stick({0, 0}, 0, 1).x, 0);
}
TEST_F(Input, SnapsToEightDirections) {
    for (int k = 0; k < 8; ++k)
        for (const double off : {-0.35, 0.0, 0.35}) {       // 20 degrees
            const double a = k * M_PI / 4 + off;
            const auto s = snap_to_eight({0.8 * std::cos(a), 0.8 * std::sin(a)});
            const auto sign = [](double v) { return std::abs(v) < 0.1 ? 0 : v < 0 ? -1 : 1; };
            EXPECT_EQ(sign(s.x), sign(std::cos(k * M_PI / 4))); EXPECT_EQ(sign(s.y), sign(std::sin(k * M_PI / 4)));
            for (const double v : {s.x, s.y}) EXPECT_TRUE(v == 0 || std::abs(std::abs(v) - 0.8) < 1e-9);
        }
}

TEST_F(Input, PadPlaysTheLevel) {
    update();
    control("-lefty") = control("+leftx") = control("righttrigger") = 1; run(1);
    EXPECT_TRUE(holds(program, {0x11, 0xcd, 0x1d}));
    control("-lefty") = control("+leftx") = control("righttrigger") = 0; run(2);
    EXPECT_TRUE(holds(program, {}));
}
TEST_F(Input, HalfPushedStickTurnsAtHalfTheSpeed) {
    update();
    control("+rightx") = 0.5; run(20);
    EXPECT_TRUE(holds(program, {}));
    EXPECT_NEAR(program.dx, 0.5 * 14.4 * 100 * (20 * 17 * 0.004), 20);
}
TEST_F(Input, QuickItemsReplaceTheDpad) {
    update();
    control("x") = 1; run(1);
    control("dpup") = 1; run(1);
    EXPECT_TRUE(program.pressed.contains(0x3b));
    control("x") = 0; run(3);                               // the D-pad is still down
    EXPECT_FALSE(program.pressed.contains(0x11));
    control("dpup") = 0; run(1); control("dpup") = 1; run(1);
    EXPECT_TRUE(program.pressed.contains(0x11));
}
TEST_F(Input, ButtonsDoNotLeakIntoTheNextScreen) {
    update();
    control("y") = control("-lefty") = 1; run(1);
    view.screen = Screen::Inventory;
    control("a") = 1;                                       // pressed in the same moment
    program.pressed.clear(); run(3);
    EXPECT_TRUE(holds(program, {}));
    view.screen = Screen::Level; run(2);
    EXPECT_TRUE(holds(program, {0x11}));                    // but he goes on walking
}
TEST_F(Input, PadOperatesDialogs) {
    view = {.screen = Screen::Dialog, .widget = Widget::Button, .entry = 1};
    update();
    tap("dpdown"); EXPECT_TRUE(program.pressed.contains(0xd0));
    tap("a"); EXPECT_TRUE(program.pressed.contains(0x1c));
    tap("b"); EXPECT_TRUE(program.pressed.contains(0x01));
    program.pressed.clear();
    view.widget = Widget::Switch; tap("a"); EXPECT_EQ(program.pressed, std::set<Code>{0x39});
    program.pressed.clear();
    view.widget = Widget::Slider; tap("a"); EXPECT_TRUE(program.pressed.empty());
}
TEST_F(Input, HeldDirectionRepeatsInMenus) {
    view = {.screen = Screen::Dialog, .widget = Widget::Button, .entry = 1};
    update();
    control("dpdown") = 1; run(20);
    EXPECT_GE(std::ranges::count(program.fed, std::pair{Code(0xd0), true}), 5);
}
TEST_F(Input, PadNamesANewSavedGame) {
    view = {.screen = Screen::Dialog, .widget = Widget::Text, .entry = 3, .text_length = 2};
    update();
    control("a") = 1; run(1); control("a") = 0;
    view.typing = true; run(60);
    std::vector<Code> typed;
    for (const auto& [c, down] : program.fed) if (down) typed.push_back(c);
    EXPECT_EQ(typed, (std::vector<Code>{0x1c, 0xc7, 0xd3, 0xd3, 0x2a, 0x22, 0x1e, 0x32, 0x12, 0x39, 0x04})); // Enter, two letters away, "Game 3"
    EXPECT_TRUE(holds(program, {}));
    program.pressed.clear(); tap("a");
    EXPECT_EQ(program.pressed, std::set<Code>{0x1c});
}
TEST_F(Input, InterruptedTypingLeavesNoKeyDown) {
    view = {.screen = Screen::Dialog, .widget = Widget::Text, .entry = 3};
    update();
    control("a") = 1; run(6);
    EXPECT_TRUE(program.now.contains(0x2a));
    view = {.screen = Screen::Inventory}; run(3);
    EXPECT_TRUE(holds(program, {}));
}
TEST_F(Input, RightStickPointsAndAClicks) {
    view.screen = Screen::Inventory;
    update();
    control("+rightx") = 1; run(5); control("+rightx") = 0; run(1);
    EXPECT_NEAR(program.dx, 420 * 5 * 17 * 0.004, 5);
    tap("a"); EXPECT_EQ(program.pressed, std::set<Code>{kButtonLeft});
    program.pressed.clear();
    tap("dpleft"); tap("a"); EXPECT_EQ(program.pressed, (std::set<Code>{0xcb, 0x16}));
}
TEST_F(Input, MouseTurnsByPlainMotionAndPointsAsFastAsTheDesktop) {
    constexpr double pixels = 1 / 3.6;                      // a window 2560 pixels wide
    update();
    r().motion(36, 0, pixels);
    EXPECT_EQ(program.dx, 36);                              // a level: what DirectInput gave the original
    for (const Screen s : {Screen::Dialog, Screen::Inventory}) {
        view.screen = s; update(); program.dx = program.dy = 0;
        for (int i = 0; i < 360; ++i) r().motion(1, -1, pixels);
        EXPECT_NEAR(program.dx, 100, 1); EXPECT_NEAR(program.dy, -100, 1); // nothing is lost by rounding
    }
}
TEST_F(Input, WalksWhereTheStickPoints) {
    settings.stick_direct = true;
    view.direction = 8;                                     // looks down the screen
    control("-lefty") = 1;
    update();
    for (int i = 0; i < 6; ++i) {                           // the program turns by whole units of mouse motion
        const int turn = int(std::floor((view.turn_rest + program.dx) / double(view.turn_unit)));
        program.dx = 0; view.direction = (view.direction + turn) & 15;
        run(1);
    }
    EXPECT_EQ(view.direction, 0);
    EXPECT_TRUE(holds(program, {0x11}));
}
TEST_F(Input, RumblesForHitsAndShotsOnlyWithThePadInUse) {
    update();
    view.health = 80; update();
    EXPECT_FALSE(r().take_rumble());
    control("righttrigger") = 1; update();
    view.rounds = 49; update();
    const auto shot = r().take_rumble();
    ASSERT_TRUE(shot);
    view.health = 50; update();
    const auto hit = r().take_rumble();
    ASSERT_TRUE(hit);
    EXPECT_GT(hit->low, shot->low);
    key("W", true); view.health = 40; update();
    EXPECT_FALSE(r().take_rumble());
    control("righttrigger") = 0; update(); control("righttrigger") = 1; update();
    view = {}; update();                                    // the level is over; no hero is no hit
    EXPECT_FALSE(r().take_rumble());
}
