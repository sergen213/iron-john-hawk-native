#pragma once
#include "formats/gob.h"

namespace ijh::formats {
// Finds resources by the paths that levels and scripts use, for example LEVELS\1BEACH\BEACH\BCH0_0.TGA. Like the original it
// prefers a loose file, then asks the archive that replaces the deepest folder of the path, then the ones above it.
class GameFiles {
public:
    struct Archive {
        std::string folder; // normalised path that the archive stands for, for example levels\1beach\beach
        std::filesystem::path path;
        Gob gob;
    };
    struct Loose { std::string name; std::filesystem::path path; };
    struct Problem { std::string file, reason; };

    // Damaged archives are reported in problems() and left out. Fails only if the folder holds no usable archive.
    static std::optional<GameFiles> open(const std::filesystem::path& root, std::string& error);

    const std::filesystem::path& root() const { return root_; }
    const std::vector<Archive>& archives() const { return archives_; } // sorted by folder
    const std::vector<Loose>& loose() const { return loose_; }         // sorted by name, without the archives
    const std::vector<Problem>& problems() const { return problems_; }

    bool contains(std::string_view windows_path) const;
    // Views stay valid as long as this object. Loose files are read once and kept.
    std::optional<Bytes> read(std::string_view windows_path) const;
    // The compiled form that the original loads instead of a text: "x.scr" is "x.x", "level.txt" is "level.y".
    static std::string compiled_name(std::string_view windows_path);

private:
    const Archive* find_archive(std::string_view folder) const;
    const Loose* find_loose(std::string_view name) const;
    std::pair<const Archive*, const GobEntry*> find_packed(const std::string& name) const;
    std::filesystem::path root_;
    std::vector<Archive> archives_;
    std::vector<Loose> loose_;
    std::vector<Problem> problems_;
    mutable std::unordered_map<std::string, std::vector<uint8_t>> cache_;
};

std::optional<std::vector<uint8_t>> read_file(const std::filesystem::path&, std::string& error);
} // namespace ijh::formats
