#pragma once
// Passes presses on to the program. It looks at its keys once per step of 69 ms and forgets a press whose release arrives
// before that. So a change waits until the program has seen the one before it; everything else goes through at once.
#include <array>
#include <chrono>
#include <deque>
#include "input/keys.h"

namespace ijh::input {
using Clock = std::chrono::steady_clock;

class Program {                                             // the running game, or a stand-in for tests
public:
    virtual ~Program() = default;
    virtual void feed(Code, bool down) = 0;
    virtual void feed_motion(int dx, int dy) = 0;           // game pixels
    virtual bool seen(Code, bool down) const = 0;           // whether its own state shows the change
};

class Feeder {
public:
    explicit Feeder(Program& p) : program_(p) {}
    void hold(Code, Clock::time_point now);                 // counted: two keys may mean the same
    void let(Code, Clock::time_point now);
    void pump(Clock::time_point now);
    bool pending() const;
    void release_all();
    static constexpr std::chrono::milliseconds kPatience{250}; // the program does not look at its keys at all
private:
    struct Line { int holders = 0; bool down = false, waiting = false; Clock::time_point fed; std::deque<bool> todo; };
    void add(Line&, Code, bool down, Clock::time_point);
    void pump(Line&, Code, Clock::time_point);
    Program& program_;
    std::array<Line, kCodeCount> lines_;
};
} // namespace ijh::input
