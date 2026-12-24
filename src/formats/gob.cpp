#include "formats/gob.h"
#include <cerrno>
#include <fcntl.h>
#include <format>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ijh::formats {
namespace {
constexpr size_t header_size = 0x18, index_header_size = 0x10, record_size = 0x120;
constexpr uint32_t is_folder = 1, is_packed = 2;
constexpr int max_depth = 16;
// Real archives have at most a few hundred records. The limit stops an index whose folders point back at itself.
constexpr uint64_t max_records = 1 << 16;
} // namespace

std::string normalise_name(std::string_view path) {
    std::string result;
    result.reserve(path.size());
    for (char c : path) {
        if (c == '/') c = '\\';
        if (c == '\\' && (result.empty() || result.back() == '\\')) continue;
        result += to_lower(c);
    }
    return result;
}

std::optional<Gob> Gob::open(const std::filesystem::path& path, std::string& error) {
    const auto fail = [&]() -> std::optional<Gob> {
        error = std::format("{}: {}", path.string(), std::strerror(errno));
        return std::nullopt;
    };
    const int file = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0) return fail();
    struct stat info{};
    if (::fstat(file, &info) != 0) { auto result = fail(); ::close(file); return result; }
    const auto size = static_cast<size_t>(info.st_size);
    if (!S_ISREG(info.st_mode) || size < header_size) {
        ::close(file);
        error = path.string() + ": too short for a GOB archive";
        return std::nullopt;
    }
    void* const memory = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, file, 0);
    if (memory == MAP_FAILED) { auto result = fail(); ::close(file); return result; }
    ::close(file);
    std::shared_ptr<const void> mapping(memory, [size](const void* p) { ::munmap(const_cast<void*>(p), size); });
    auto gob = parse({static_cast<const uint8_t*>(memory), size}, error);
    if (gob) gob->mapping_ = std::move(mapping);
    else error = path.string() + ": " + error;
    return gob;
}

std::optional<Gob> Gob::parse(Bytes data, std::string& error) {
    ByteReader reader(data);
    if (reader.tag() != "AGOB") { error = "no AGOB signature"; return std::nullopt; }
    if (const auto version = reader.get<uint32_t>(); version != 1) {
        error = std::format("unknown GOB version {}", version);
        return std::nullopt;
    }
    reader.take(8);
    const auto index = reader.get<uint64_t>();
    if (!reader.ok()) { error = "truncated GOB header"; return std::nullopt; }
    Gob gob;
    gob.data_ = data;
    if (!gob.read_index(index, {}, 0, error)) return std::nullopt;
    return gob;
}

bool Gob::read_index(uint64_t offset, const std::string& prefix, int depth, std::string& error) {
    if (offset > data_.size()) { error = std::format("index at {:#x} is outside the archive", offset); return false; }
    ByteReader reader(data_.subspan(offset));
    const auto size = reader.get<uint64_t>(), count = reader.get<uint64_t>();
    if (!reader.ok() || count > reader.left() / record_size || size != index_header_size + count * record_size) {
        error = std::format("damaged index at {:#x}", offset);
        return false;
    }
    if ((records_ += count) > max_records) { error = "too many entries"; return false; }
    for (uint64_t i = 0; i < count; ++i) {
        const auto flags = reader.get<uint32_t>();
        const auto start = reader.get<uint64_t>(), stored = reader.get<uint64_t>(), unpacked = reader.get<uint64_t>();
        std::string name = prefix + ByteReader::c_string(reader.take(record_size - 28));
        if (flags & is_folder) {
            if (depth == max_depth) { error = "folders are nested too deeply"; return false; }
            if (!read_index(start, name + '\\', depth + 1, error)) return false;
            continue;
        }
        // The original has a hook for packed entries, but no known archive uses it and its method is unknown.
        if ((flags & is_packed) || stored != unpacked) { error = name + ": packed entries are not supported"; return false; }
        if (start > data_.size() || stored > data_.size() - start) { error = name + ": data is outside the archive"; return false; }
        if (!index_.emplace(normalise_name(name), entries_.size()).second) { error = name + ": stored twice"; return false; }
        entries_.push_back({std::move(name), start, stored});
    }
    return true;
}

const GobEntry* Gob::find(std::string_view name) const {
    const auto found = index_.find(normalise_name(name));
    return found == index_.end() ? nullptr : &entries_[found->second];
}
} // namespace ijh::formats
