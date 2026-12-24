#pragma once
// Cuts images into pieces for the lines of the picture (spans.h).
#include "port/data.h"
#include "port/resources.h"
#include "port/spans.h"

namespace ijh::port {
#pragma pack(push, 1)
struct Effects {                          // how an image is drawn; 0x1e bytes
    uint16_t flags;                       // Piece::Flag
    uint32_t mixed;
    uint16_t mix_flags;
    uint32_t mirrored, unknown_0c;
    uint32_t scanned;
    uint16_t scan_row;                    // on the screen, from the image's top
    int16_t dx, dy;
    guest::Ptr<const uint16_t> palette;   // instead of the image's own
};
struct Mask {                             // the shape of an area on the map
    uint8_t there;                        // 0: the area has none
    uint16_t x0, y0, x1, y1;
    uint16_t run_count, row_count;
    guest::Ptr<const uint16_t> rows;      // where the runs of each row begin
    guest::Ptr<const uint8_t> runs;       // lengths, by turns inside and outside of the shape
};
#pragma pack(pop)
static_assert(sizeof(Effects) == 0x1e && sizeof(Mask) == 0x15);

class Tile {                              // the picture of a cell of the map, which stays in memory while this exists
public:
    explicit Tile(int cell) : name_(ref<uint16_t>(0x50eb20 + addr(cell) * 2)), surface_(guest::call(0x4044f0, {name_})) {}
    ~Tile() { guest::call(0x4046e4, {name_}); }
    Tile(const Tile&) = delete;
    Tile& operator=(const Tile&) = delete;
    addr at() const { return surface_; }
    const resource::Surface* operator->() const { return ptr<const resource::Surface>(surface_); }
private:
    uint32_t name_;
    addr surface_;
};

using Place = void (*)(int x, int y, const Piece&);       // where the pieces go
void cut_image(int x, int y, const resource::Surface&, const Effects*, Place);
// The map within the rectangle and the shape: what stands in front of an object is painted over it again.
void cut_map(const Mask&, int x0, int y0, int x1, int y1, Place);
} // namespace ijh::port
