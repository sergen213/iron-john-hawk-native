// The geometry of a level: solid areas, areas with a light and way points from its ARM file, and the outline of its map.
#include <algorithm>
#include <cstddef>
#include <format>
#include "port/levels.h"
#include "port/levels_trial.h"

namespace ijh::port::level {
using namespace guest;
using namespace resource;
namespace {
#pragma pack(push, 1)
struct Header { uint32_t version, unknown_04, area_count, way_point_count; uint8_t unknown_10[16]; };
struct Record {                           // of an area
    int16_t x0, y0, x1, y1, bottom, top;
    uint8_t corner_count;
    Corner corners[30];
    uint16_t id;
    uint32_t only_some, is_light;
    Color light;
    uint8_t unknown_92[0xd];
    uint8_t has_mask;
    int16_t mask_x0, mask_y0, mask_x1, mask_y1;
    uint16_t run_count, row_count;
    uint8_t unknown_ac[8];
    double slopes[30];
    uint8_t unknown_1a4[0xc];
};
#pragma pack(pop)
static_assert(sizeof(Header) == 0x20 && sizeof(Record) == 0x1b0 && offsetof(Record, id) == 0x85 && offsetof(Record, has_mask) == 0x9f && offsetof(Record, slopes) == 0xb4);

void read_mask(File& f, const Record& r, Mask& m, int16_t x, int16_t y) {
    m.there = r.has_mask;
    m.x0 = uint16_t(r.mask_x0 + x); m.y0 = uint16_t(r.mask_y0 + y);
    m.x1 = uint16_t(r.mask_x1 + x); m.y1 = uint16_t(r.mask_y1 + y);
    m.run_count = r.run_count; m.row_count = r.row_count;
    m.rows.value = m.runs.value = 0;
    if (!m.there) return;
    m.rows.value = allocate(m.row_count * 2u);
    m.runs.value = allocate(m.run_count);
    read(f, ptr(m.rows.value), m.row_count * 2u, 1);
    read(f, ptr(m.runs.value), m.run_count, 1);
}
void read_area(File& f, int16_t x, int16_t y) {
    const Record r = read<Record>(f);
    Area& a = r.is_light ? light_area(counts().light_areas++) : area(counts().areas++);
    a.used = a.solid = 1;
    a.only_some = r.only_some;
    a.id = r.id;
    a.bottom = r.bottom; a.top = r.top;
    a.corner_count = r.corner_count;
    for (int n = 0; n < a.corner_count; ++n) a.corners[n] = {int16_t(r.corners[n].x + x), int16_t(r.corners[n].y + y)};
    measure(a);
    // These two are used as the file has them.
    std::copy_n(r.slopes, a.corner_count, a.slopes);
    a.x0 = int16_t(r.x0 + x); a.y0 = int16_t(r.y0 + y);
    a.x1 = int16_t(r.x1 + x); a.y1 = int16_t(r.y1 + y);
    if (r.is_light) reinterpret_cast<Color&>(a.mask) = r.light;
    else read_mask(f, r, mask_of(a), x, y);
}

// Finds the lines on one side of the used cells along a row or a column of the map.
class Follower {
public:
    Follower(Map& m, Barrier::Side side) : map_(m), side_(side) {}
    void at(bool on_edge, int along, int across) {
        if (on_edge == (line_ != nullptr)) return;
        if (on_edge) {
            line_ = &map_.barriers[map_.barrier_count++];
            line_->side = side_; line_->from = along; line_->at = across;
        } else { line_->to = along; line_ = nullptr; }
    }
private:
    Map& map_;
    Barrier::Side side_;
    Barrier* line_ = nullptr;
};
} // namespace

void load_areas(char* name, int16_t x, int16_t y) {
    File* const f = open_file(name, "rb");
    if (!f) give_up(std::format("Unable to open area/mask file {}.  XOfs = {}, YOfs = {}.", name, x, y));
    const Header h = read<Header>(*f);
    for (uint32_t n = 0; n < h.area_count; ++n) read_area(*f, x, y);
    read(*f, &way_point(counts().way_points), sizeof(WayPoint), h.way_point_count);       // these are not moved, as in the original
    counts().way_points += int32_t(h.way_point_count);
    close_file(f);
}

void outline(Map& m) {
    const auto used = [&, cells = ptr<const uint32_t>(m.cells)](int x, int y) { return x >= 0 && y >= 0 && x < m.columns && y < m.rows && cells[y * m.columns + x]; };
    m.barrier_count = 0;
    for (int y = 0; y < m.rows; ++y) {
        Follower top(m, Barrier::Top), bottom(m, Barrier::Bottom);
        for (int x = 0; x <= m.columns; ++x) {
            top.at(used(x, y) && !used(x, y - 1), x * m.tile_w, y * m.tile_h);
            bottom.at(used(x, y) && !used(x, y + 1), x * m.tile_w, (y + 1) * m.tile_h);
        }
    }
    for (int x = 0; x < m.columns; ++x) {
        Follower left(m, Barrier::Left), right(m, Barrier::Right);
        for (int y = 0; y <= m.rows; ++y) {
            left.at(used(x, y) && !used(x - 1, y), y * m.tile_h, x * m.tile_w);
            right.at(used(x, y) && !used(x + 1, y), y * m.tile_h, (x + 1) * m.tile_w);
        }
    }
}

namespace {
// Goes with them: 0x412fe8
constexpr Function kFunctions[] = {
    {.where = 0x412ff8, .name = "load areas", .run = [](Call& c) { load_areas(ptr<char>(c.r.eax), int16_t(c.r.edx), int16_t(c.r.ebx)); }, .prologue = 6, .result = 0,
     .vary = trial::vary_area_file, .variations = 40, .probe = [](Call&, addr) {}},
    {.where = 0x429de8, .name = "outline of the map", .run = [](Call& c) { outline(ref<Map>(c.r.eax)); }, .prologue = 5, .result = 0,
     .vary = trial::vary_map, .variations = 2000, .probe = [](Call&, addr) {}},
};
} // namespace
std::span<const Function> geometry_functions() { return kFunctions; }
} // namespace ijh::port::level
