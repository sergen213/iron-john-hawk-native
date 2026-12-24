#pragma once
// The picture of a level is not painted at once. Each line is a list of pieces that together fill its width; what is drawn
// later cuts its place out of the pieces before it. Pieces that let something through keep a list of what lies below them.
// At the end every line is painted from left to right, so that hardly any pixel is written twice.
#include <cstdint>
#include <deque>
#include <vector>

namespace ijh::port {
struct Piece {
    enum Kind : uint8_t { Nothing, Pixels /* 16 bit */, Coloured /* bytes into a palette */, Filled };
    enum Flag : uint8_t { Mirrored = 2, Mixed = 8, Adds = 0x10, Scanned = 0x40 };
    Kind kind = Nothing;
    uint8_t flags = 0;
    const uint8_t* data = nullptr;
    int16_t skip = 0, count = 0;          // pixels left out at the beginning, and shown
    const uint16_t* palette = nullptr;
    uint16_t colour = 0;                  // of a filled piece
    uint16_t cut = 0;                     // pixels left out at the end, where mirrored pieces begin to read
    const Piece* below = nullptr;
    Piece* next = nullptr;
};

class Spans {
public:
    void reset(int width, int height);    // every line one piece of nothing
    void insert(int x, int y, Piece);
    void paint(uint8_t* pixels, int pitch) const;  // RGB565; without the last line, as in the original
    int width() const { return width_; }
    int height() const { return int(lines_.size()); }
private:
    Piece* make(const Piece&);
    void remove(int y, Piece* before);
    int width_ = 0;
    std::vector<Piece*> lines_;
    std::deque<Piece> pool_;              // pieces of this picture; reused for the next
    size_t used_ = 0;
};
} // namespace ijh::port
