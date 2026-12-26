#include "installer/internal.h"
#include <algorithm>
#include <unordered_map>

namespace ijh::installer {
std::string_view to_string(Resource r) {
    static constexpr std::string_view kNames[] = {"program", "original libraries", "game data", "levels", "sounds", "films", "music", "saved games of the disc"};
    return kNames[size_t(r)];
}
std::string_view to_string(MediaKind k) {
    static constexpr std::string_view kNames[] = {"unknown", "CD-ROM", "ISO image", "CUE/BIN image", "archive", "disc folder", "game folder", "music files"};
    return kNames[size_t(k)];
}

namespace detail {
namespace {
constexpr uint64_t kMusicTolerance = 5 * 176'400; // drives and pressings cut tracks differently by a moment

// Names, sizes and digests of what the setup of the disc installs, and of the music as we write it (from index 01 of
// each track). Another drive reads audio with another sample offset, so a music digest only confirms.
constexpr KnownFile kFiles[] = {
#include "installer/known_files.inc"
};
// See docs/executable-versions.md.
constexpr BytePatch kPatches[] = {
    {0x1743E, 0x75, 0x90}, {0x1743F, 0x14, 0x90}, {0x175F0, 0x75, 0x90}, {0x175F1, 0x3B, 0x90}, // CD check
    {0x01F86, 0x57, 0xC3}, {0x01FC3, 0x55, 0xC3}, // two functions that return at once
};
constexpr uint32_t kTrackStarts[] = {268528, 279557, 287504, 292435, 298497, 306811, 311534, 316484, 324925, 331911};
constexpr Catalogue kCatalogue{
    "ij980826", "Iron John Hawk: The Shards of Power (1998 CD-ROM, IJ980826)", "North America", "English",
    "6dd5cd80559771e7f11890f07e9cbebeb76b972bddbaa3f9f05ecfdd80df506f", "1998082617110500", kFiles, kPatches, kTrackStarts};
} // namespace

const Catalogue* catalogue_override = nullptr;
const Catalogue& catalogue() { return catalogue_override ? *catalogue_override : kCatalogue; }

const KnownFile* known_file(std::string_view path) {
    const std::string p = ascii_lower(path);
    if (catalogue_override) {
        const auto it = std::ranges::find(catalogue().files, p, [](const KnownFile& f) { return ascii_lower(f.path); });
        return it == catalogue().files.end() ? nullptr : &*it;
    }
    static const auto index = [] {
        std::unordered_map<std::string, const KnownFile*> out;
        for (const auto& f : kFiles) out.emplace(ascii_lower(f.path), &f);
        return out;
    }();
    const auto it = index.find(p);
    return it == index.end() ? nullptr : it->second;
}

ProgramFile restore_program(std::vector<uint8_t> found) {
    ProgramFile out{Program::Unknown, sha256_of(found), std::move(found)};
    if (out.found_sha256 == catalogue().exe) { out.state = Program::Runnable; return out; }
    std::vector<uint8_t> restored = out.bytes;
    for (const auto& p : catalogue().patches)
        if (p.at < restored.size() && restored[p.at] == p.changed) restored[p.at] = p.original;
    // Only the digest decides, so any other difference leaves the file unknown.
    if (sha256_of(restored) == catalogue().exe) { out.state = Program::Modified; out.bytes = std::move(restored); }
    return out;
}

DataCheck check_data(const Presence& have) {
    DataCheck out;
    size_t present = 0;
    for (const auto& f : catalogue().files) {
        if (f.resource != Resource::GameData) continue;
        const auto it = have.find(ascii_lower(f.path));
        if (it == have.end()) { ++out.missing; continue; }
        if (it->second != f.size) return {DataState::Foreign, 0, &f, it->second};
        ++present;
    }
    out.state = !out.missing ? DataState::Known : present ? DataState::Incomplete : DataState::None;
    return out;
}

bool holds_game(const fs::path& dir) {
    return resolve_nocase(dir, kMainArchive) && (resolve_nocase(dir, kExeName) || check_data(presence_of(dir, true)).state != DataState::Foreign);
}

bool is_user_file(std::string_view path) {
    const std::string p = ascii_lower(path);
    return p.starts_with("save/") || p == ascii_lower(kSettingsFile);
}

bool is_required(Resource r) { return r == Resource::GameData || r == Resource::Levels; }
bool is_unused(Resource r) { return r == Resource::Program || r == Resource::Libraries; }

Resource resource_of(std::string_view path) {
    if (const KnownFile* f = known_file(path)) return f->resource;
    return is_user_file(path) ? Resource::Saves : Resource::GameData;
}

bool is_cut_short(std::string_view path, uint64_t size) {
    const KnownFile* f = known_file(path);
    return f && !is_user_file(path) && size + (f->resource == Resource::Music ? kMusicTolerance : 0) < f->size;
}

Match compare_with_known(std::string_view path, uint64_t size, std::string_view sha256) {
    const KnownFile* f = known_file(path);
    if (!f) return Match::Unknown;
    if (f->size == size && f->digest == sha256) return Match::Same;
    // Music of the right length is as good: see kFiles.
    if (f->resource == Resource::Music && std::max(size, f->size) - std::min(size, f->size) <= kMusicTolerance) return Match::Same;
    return Match::Different;
}

namespace {
void add_missing(std::vector<MissingResource>& out, Resource r, std::string_view path, bool placeholder) {
    if (is_unused(r)) return;
    auto it = std::ranges::find_if(out, [&](const MissingResource& m) { return m.resource == r && m.placeholder == placeholder; });
    if (it == out.end()) it = out.insert(out.end(), MissingResource{r, {}, is_required(r), placeholder});
    it->files.emplace_back(path);
}
} // namespace

std::vector<MissingResource> missing_resources(const Presence& have) {
    std::vector<MissingResource> out;
    for (const auto& f : catalogue().files) {
        // A slot that the player deleted or saved over is not a gap in the game.
        if (is_user_file(f.path)) continue;
        const auto it = have.find(ascii_lower(f.path));
        if (it == have.end()) add_missing(out, f.resource, f.path, false);
        else if (is_cut_short(f.path, it->second)) add_missing(out, f.resource, f.path, true);
    }
    return out;
}

Presence presence_of(const fs::path& game_dir, bool only_game_data) {
    Presence out;
    for (const auto& f : catalogue().files) {
        if (only_game_data && f.resource != Resource::GameData) continue;
        std::error_code ec;
        const auto path = resolve_nocase(game_dir, f.path);
        if (!path || !fs::is_regular_file(*path, ec)) continue;
        if (const uint64_t size = fs::file_size(*path, ec); !ec) out.emplace(ascii_lower(f.path), size);
    }
    return out;
}

void add_altered(std::vector<MissingResource>& out, const std::vector<FileEntry>& files) {
    for (const auto& f : files)
        if (!is_user_file(f.path) && !is_cut_short(f.path, f.size) && compare_with_known(f.path, f.size, f.digest) == Match::Different) add_missing(out, resource_of(f.path), f.path, true);
}

std::vector<MissingResource> lacking(const std::vector<FileEntry>& files) {
    Presence have;
    for (const auto& f : files) have.emplace(ascii_lower(f.path), f.size);
    auto out = missing_resources(have);
    add_altered(out, files);
    return out;
}

std::string describe_missing(const std::vector<MissingResource>& all) {
    std::string out;
    for (const auto& m : all) out += std::format("{}{} ({}{} {})", out.empty() ? "" : ", ", to_string(m.resource), m.files.size(), m.placeholder ? " incomplete" : "", m.files.size() == 1 ? "file" : "files");
    return out;
}
} // namespace detail
} // namespace ijh::installer
