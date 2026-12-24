#pragma once
// Enlarged pictures on disk. Every file stands alone, is written under another name first and carries a checksum, so several
// processes may use one folder, and a damaged file only means that the picture is made again.
#include "enhance/enlarge.h"
#include <filesystem>
#include <optional>
#include <string>

namespace ijh::enhance {
struct Picture { int w = 0, h = 0; std::vector<uint32_t> pixels; size_t bytes() const { return pixels.size() * 4; } };

// How a picture is enlarged. Get it from variant(), so that the game and the preprocessing ask for the same files.
struct Variant {
    Kind kind = Kind::Background;
    Upscaler algorithm = Upscaler::Sharp;
    int factor = 4;
    bool soft_edges = true;
    bool operator==(const Variant&) const = default;
};
Variant variant(Kind, const Settings&);

class Cache {
public:
    explicit Cache(std::filesystem::path folder) : folder_(std::move(folder)) {}
    static std::filesystem::path folder_in(const std::filesystem::path& cache) { return cache / "enhanced"; }
    const std::filesystem::path& folder() const { return folder_; }

    std::optional<Picture> load(uint64_t key, const Variant&) const; // removes the file if it is damaged
    bool contains(uint64_t key, const Variant&) const;               // looks at the header and the length only
    bool store(uint64_t key, const Variant&, const Picture&) const;

    struct Size { uint64_t bytes = 0; size_t files = 0; };
    Size size() const;
    struct Validation { size_t good = 0, damaged = 0; };
    Validation validate() const;                                     // reads everything, removes damaged files
    bool clear() const;                                              // removes only files of this class
    void limit(uint64_t bytes) const;                                // removes the longest unused files
    std::filesystem::path path(uint64_t key, const Variant&) const;

private:
    std::filesystem::path folder_;
};
} // namespace ijh::enhance
