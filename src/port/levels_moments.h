#pragma once
// Which call of the loop of a level (0x42b11c) a hooked function gets. src/game counts the steps, sleeps and draws a wider picture at these calls.
// The original's loop is known by the return address, ours says it itself.
#include <cstdint>
#include "runtime/guest.h"

namespace ijh::port::level {
enum class Moment : uint8_t {
    None,
    StepBegins,                           // 0x427760 reads the clock
    ViewFollows,                          // 0x42a910 moves the view for the picture of this step
    PictureDone,                          // 0x42ee94 unlocks the screen after the picture
    StepWaits,                            // 0x427760 reads the clock until the next step is due
};
Moment moment(guest::addr return_address);

class During {                            // for the length of the call that it is about
public:
    explicit During(Moment);
    ~During();
    During(const During&) = delete;
    During& operator=(const During&) = delete;
};
} // namespace ijh::port::level
