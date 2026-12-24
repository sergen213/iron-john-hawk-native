#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <vector>
#include "win32/host.h"

namespace ijh::app {
// Latest complete guest picture, RGB565 or XRGB8888. The guest thread stores, the main thread takes; neither waits for
// the other longer than one copy.
struct Picture { std::vector<uint8_t> pixels; int width = 0, height = 0, bpp = 16; bool film = false; uint64_t sequence = 0; int pitch() const { return width * bpp / 8; } };

// How much of a picture that is not a level is shown, from its left edge. Menu pages are made for 640 pixels. In a wider
// picture they stand at the left, and beside them is whatever was there before: black, the end of a film, a level. Films are
// centred by the program, and small windows over a level stay in it. `level`: its last picture, or empty.
int page_width(const Picture&, const std::vector<uint16_t>& level);

// Whether the picture of a page ends at the right in a plain gradient but not at the left, so that its last column can be
// continued to the edge of a wide window. Of all pages on the disc only the main menu is like that.
bool continues_right(const Picture&, int page_width);

class FrameStore {
public:
    // Returns false when the pixels equal the previous picture, so unchanged frames are not counted as content.
    bool store(const win32::Frame&, bool film = false);
    // Swaps the newest picture into out if it is newer than out.sequence.
    bool take(Picture& out);
    uint64_t stored() const { return stored_; }   // presents by the game
    uint64_t changed() const { return changed_; } // presents with different content
    bool wait_change(uint64_t after_changed, std::chrono::milliseconds);
private:
    std::mutex mutex_;
    std::condition_variable cv_;
    Picture latest_;
    std::atomic<uint64_t> stored_{0}, changed_{0};
};
} // namespace ijh::app
