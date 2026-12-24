#pragma once
#include "formats/bytes.h"
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace ijh::formats {
struct GobEntry {
    std::string name; // as stored, folders separated by backslashes
    uint64_t offset = 0;
    uint64_t size = 0;
};

// A read-only GOB archive. A file is mapped, so entries are views into it and live as long as the archive.
class Gob {
public:
    static std::optional<Gob> open(const std::filesystem::path&, std::string& error);
    // `data` must outlive the archive.
    static std::optional<Gob> parse(Bytes data, std::string& error);

    const std::vector<GobEntry>& entries() const { return entries_; } // stored order
    const GobEntry* find(std::string_view name) const;                // any case, '/' or '\'
    Bytes read(const GobEntry& entry) const { return data_.subspan(entry.offset, entry.size); }

private:
    bool read_index(uint64_t offset, const std::string& prefix, int depth, std::string& error);
    std::shared_ptr<const void> mapping_;
    Bytes data_;
    uint64_t records_ = 0;
    std::vector<GobEntry> entries_;
    std::unordered_map<std::string, size_t> index_; // normalised name
};

// Lower case, single backslashes, none at the start.
std::string normalise_name(std::string_view windows_path);
} // namespace ijh::formats
