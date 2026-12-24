#include "input/feeder.h"
#include <algorithm>
#include <utility>

namespace ijh::input {
void Feeder::hold(Code c, Clock::time_point now) { auto& l = lines_[size_t(c)]; if (l.holders++ == 0) add(l, c, true, now); }
void Feeder::let(Code c, Clock::time_point now) { auto& l = lines_[size_t(c)]; if (l.holders > 0 && --l.holders == 0) add(l, c, false, now); }
void Feeder::add(Line& l, Code c, bool down, Clock::time_point now) {
    if (l.todo.size() >= 3) l.todo.pop_back();              // hammering faster than the program looks: the pair cancels out
    else l.todo.push_back(down);
    pump(l, c, now);
}
void Feeder::pump(Line& l, Code c, Clock::time_point now) {
    if (l.waiting && (program_.seen(c, l.down) || now - l.fed > kPatience)) l.waiting = false;
    if (l.waiting || l.todo.empty()) return;
    l.down = l.todo.front();
    l.todo.pop_front();
    program_.feed(c, l.down);
    l.fed = now; l.waiting = true;
}
void Feeder::pump(Clock::time_point now) { for (size_t c = 0; c < lines_.size(); ++c) if (!lines_[c].todo.empty()) pump(lines_[c], Code(c), now); }
bool Feeder::pending() const { return std::ranges::any_of(lines_, [](const Line& l) { return !l.todo.empty(); }); }
void Feeder::release_all() {
    for (size_t c = 0; c < lines_.size(); ++c)
        if (std::exchange(lines_[c], {}).down) program_.feed(Code(c), false);
}
} // namespace ijh::input
