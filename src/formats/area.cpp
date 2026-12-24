#include "formats/area.h"
#include <algorithm>
#include <format>

namespace ijh::formats {
namespace {
constexpr size_t area_record = 0x1b0, path_record = 0x18;
constexpr int max_points = 30; // the records have room for 30 points between 0x0d and 0x85
} // namespace

std::optional<AreaFile> parse_arm(Bytes data, std::string& error) {
    ByteReader in(data);
    const auto version = in.get<uint32_t>();
    in.take(4);
    const auto area_count = in.get<uint32_t>(), path_count = in.get<uint32_t>();
    in.take(16);
    if (!in.ok() || version != 7) { error = std::format("unknown area file version {}", version); return std::nullopt; }
    if (area_count > in.left() / area_record || path_count > in.left() / path_record) { error = "truncated area file"; return std::nullopt; }
    AreaFile file;
    file.areas.resize(area_count);
    for (size_t i = 0; i < area_count; ++i) {
        Area& area = file.areas[i];
        const Bytes raw = in.take(area_record);
        ByteReader record(raw);
        if (!in.ok()) { error = "truncated area file"; return std::nullopt; }
        area.left = record.get<int16_t>();
        area.top_y = record.get<int16_t>();
        area.right = record.get<int16_t>();
        area.bottom_y = record.get<int16_t>();
        area.bottom = record.get<int16_t>();
        area.top = record.get<int16_t>();
        const int count = record.get<uint8_t>();
        if (count > max_points) { error = std::format("area {} has {} points", i, count); return std::nullopt; }
        area.points.resize(static_cast<size_t>(count));
        for (Point& point : area.points) {
            point.x = record.get<int16_t>();
            point.y = record.get<int16_t>();
        }
        ByteReader tail(raw.subspan(0x85));
        area.id = tail.get<uint16_t>();
        const auto trigger = tail.get<uint32_t>(), light = tail.get<uint32_t>();
        area.kind = light ? Area::Kind::light : trigger ? Area::Kind::trigger : Area::Kind::solid;
        const auto red = tail.get<uint8_t>(), green = tail.get<uint8_t>(), blue = tail.get<uint8_t>();
        if (light) { area.red = red; area.green = green; area.blue = blue; continue; }
        ByteReader mask(raw.subspan(0x9f));
        area.mask.kind = mask.get<uint8_t>();
        if (!area.mask.kind) continue;
        area.mask.left = mask.get<int16_t>();
        area.mask.top = mask.get<int16_t>();
        area.mask.right = mask.get<int16_t>();
        area.mask.bottom = mask.get<int16_t>();
        const auto run_bytes = mask.get<uint16_t>(), rows = mask.get<uint16_t>();
        const Bytes row_data = in.take(size_t{rows} * 2), run_data = in.take(run_bytes);
        if (!in.ok() || rows != std::max(0, area.mask.bottom - area.mask.top + 1)) {
            error = std::format("area {} has a damaged mask", i);
            return std::nullopt;
        }
        area.mask.rows.resize(rows);
        if (rows) std::memcpy(area.mask.rows.data(), row_data.data(), row_data.size());
        area.mask.runs.assign(run_data.begin(), run_data.end());
    }
    file.paths.resize(path_count);
    for (PathPoint& point : file.paths) {
        point.x = in.get<int16_t>();
        point.y = in.get<int16_t>();
        point.z = in.get<int16_t>();
        const auto links = in.get<uint16_t>();
        if (links > 8) { error = std::format("path point with {} links", links); return std::nullopt; }
        for (int i = 0; i < 8; ++i) {
            const auto link = in.get<uint16_t>(); // the ones after `links` are leftovers of the editor
            if (i >= links) continue;
            if (link >= path_count) { error = std::format("path point links to {} of {}", link, path_count); return std::nullopt; }
            point.links.push_back(link);
        }
    }
    if (!in.ok()) { error = "truncated area file"; return std::nullopt; }
    if (in.left()) { error = std::format("{} bytes after the area file", in.left()); return std::nullopt; }
    return file;
}

void move_areas(AreaFile& file, int dx, int dy) {
    for (Area& area : file.areas) {
        area.left += dx;
        area.right += dx;
        area.top_y += dy;
        area.bottom_y += dy;
        for (Point& point : area.points) { point.x += dx; point.y += dy; }
        area.mask.left += dx;
        area.mask.right += dx;
        area.mask.top += dy;
        area.mask.bottom += dy;
    }
}

bool decode_mask(const Area::Mask& mask, std::vector<MaskRun>& runs) {
    runs.clear();
    if (!mask.kind) return true;
    const auto rows = static_cast<size_t>(std::max(0, mask.bottom - mask.top));
    for (size_t row = 0; row < std::min(rows, mask.rows.size()); ++row) {
        const size_t end = row + 1 < mask.rows.size() ? mask.rows[row + 1] : mask.runs.size();
        if (end < mask.rows[row] || end > mask.runs.size()) return false;
        int x = mask.left;
        bool shown = true;
        for (size_t at = mask.rows[row]; at < end; ++at, shown = !shown) {
            const int count = mask.runs[at];
            if (x + count > mask.right) return false;
            if (shown && count) runs.push_back({x, mask.top + static_cast<int>(row), count});
            x += count;
        }
    }
    return true;
}
} // namespace ijh::formats
