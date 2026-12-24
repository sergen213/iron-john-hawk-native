#include "enhance/cache.h"
#include "enhance/key.h"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <emmintrin.h>
#include <fcntl.h>
#include <format>
#include <sys/stat.h>
#include <type_traits>
#include <unistd.h>
#include <utility>

namespace fs = std::filesystem;
namespace ijh::enhance {
namespace {
constexpr std::string_view kEnding = ".enh", kTemporary = ".tmp";
constexpr int kMaxSide = 32768;

struct Header {
    char magic[4] = {'I', 'J', 'H', 'E'};
    uint32_t format = 1;
    uint64_t key = 0;
    uint8_t kind = 0, algorithm = 0, factor = 0, soft_edges = 0;
    int32_t w = 0, h = 0;
    uint32_t planes = 0, unused[2] = {};
    uint64_t length = 0;     // of what follows
    uint64_t checksum = 0;   // of everything, with this field 0
};
static_assert(sizeof(Header) == 56 && std::has_unique_object_representations_v<Header>); // no padding: the checksum covers it

class File {
public:
    explicit File(int fd) : fd_(fd) {}
    ~File() { if (fd_ >= 0) ::close(fd_); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    explicit operator bool() const { return fd_ >= 0; }
    int get() const { return fd_; }
    bool read(void* to, size_t n) const {
        for (auto* p = static_cast<char*>(to); n;) {
            const ssize_t r = ::read(fd_, p, n);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) return false;
            p += r; n -= size_t(r);
        }
        return true;
    }
    bool write(const void* from, size_t n) const {
        for (auto* p = static_cast<const char*>(from); n;) {
            const ssize_t r = ::write(fd_, p, n);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) return false;
            p += r; n -= size_t(r);
        }
        return true;
    }
    bool close() { return ::close(std::exchange(fd_, -1)) == 0; }
private:
    int fd_;
};
File open_for_reading(const fs::path& p) { return File(::open(p.c_str(), O_RDONLY | O_CLOEXEC)); }

uint64_t checksum(Header h, const std::vector<uint8_t>& body) {
    h.checksum = 0;
    return hash(body.data(), body.size(), hash(&h, sizeof h, 0));
}
uint32_t planes_of(Kind k) { return k == Kind::Background ? 3 : k == Kind::Shadow ? 1 : 4; }
bool plausible(const Header& h) {
    return !std::memcmp(h.magic, "IJHE", 4) && h.format == 1 && h.kind < kKinds && h.w > 0 && h.h > 0 && h.w <= kMaxSide && h.h <= kMaxSide
        && h.planes == planes_of(Kind(h.kind)) && int64_t(h.w) * h.h <= int64_t(1) << 28;
}
// The header of a file whose length fits it.
bool read_header(const File& f, Header& h) {
    struct stat s;
    return f && ::fstat(f.get(), &s) == 0 && f.read(&h, sizeof h) && plausible(h) && uint64_t(s.st_size) == sizeof h + h.length;
}

// ---- file contents ----------------------------------------------------------------------------------------------
// Reading has to be much quicker than enlarging again, so this is no general compression. A picture becomes planes of green,
// red - green, blue - green and alpha, or what the kind needs of them; each value is the difference from
// left + above - above left, folded to 0, -1, 1, -2 ... In smooth pictures these are small. They are packed in groups of 128:
// first a bit per group that tells whether it has anything but zeros, then for each such group the number of bits per value for
// its eight blocks of 16 (four bits each) and the values.
constexpr size_t kGroup = 128, kBlock = 16;

uint8_t fold(uint8_t v) { return uint8_t(v << 1 ^ (v & 0x80 ? 0xff : 0)); }
uint8_t unfold(uint8_t v) { return uint8_t(v >> 1 ^ (v & 1 ? 0xff : 0)); }

std::vector<uint8_t> split(const Picture& p, uint32_t planes) {
    const size_t w = size_t(p.w), n = p.pixels.size();
    std::vector<uint8_t> out((n * planes + kGroup - 1) / kGroup * kGroup), row(w), last(w);
    for (uint32_t plane = 0; plane < planes; ++plane) {
        uint8_t* to = out.data() + n * plane;
        const bool alpha = planes == 1 || plane == 3;
        std::ranges::fill(last, uint8_t(0));
        for (size_t y = 0; y < size_t(p.h); ++y, to += w) {
            const uint32_t* from = &p.pixels[y * w];
            if (alpha) for (size_t x = 0; x < w; ++x) row[x] = uint8_t(from[x] >> 24);
            else if (plane == 0) for (size_t x = 0; x < w; ++x) row[x] = uint8_t(from[x] >> 8);
            else { const int shift = plane == 1 ? 0 : 16; for (size_t x = 0; x < w; ++x) row[x] = uint8_t((from[x] >> shift) - (from[x] >> 8)); }
            to[0] = fold(uint8_t(row[0] - last[0]));
            for (size_t x = 1; x < w; ++x) to[x] = fold(uint8_t(row[x] - last[x] - row[x - 1] + last[x - 1]));
            std::swap(row, last);
        }
    }
    return out;
}
// row[x] += from[0] + ... + from[x], unfolded
void add_sums(const uint8_t* from, size_t w, uint8_t* row) {
    const __m128i one = _mm_set1_epi8(1), low = _mm_set1_epi8(0x7f);
    __m128i sum = _mm_setzero_si128();
    size_t x = 0;
    for (; x + 16 <= w; x += 16) {
        __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(from + x));
        v = _mm_xor_si128(_mm_and_si128(_mm_srli_epi16(v, 1), low), _mm_sub_epi8(_mm_setzero_si128(), _mm_and_si128(v, one)));
        v = _mm_add_epi8(v, _mm_slli_si128(v, 1));
        v = _mm_add_epi8(v, _mm_slli_si128(v, 2));
        v = _mm_add_epi8(v, _mm_slli_si128(v, 4));
        v = _mm_add_epi8(v, _mm_slli_si128(v, 8));
        v = _mm_add_epi8(v, sum);
        auto* const to = reinterpret_cast<__m128i*>(row + x);
        _mm_storeu_si128(to, _mm_add_epi8(_mm_loadu_si128(to), v));
        sum = _mm_set1_epi8(char(_mm_extract_epi16(v, 7) >> 8));
    }
    for (uint8_t last = uint8_t(_mm_cvtsi128_si32(sum)); x < w; ++x) { last = uint8_t(last + unfold(from[x])); row[x] = uint8_t(row[x] + last); }
}
void join(const std::vector<uint8_t>& in, uint32_t planes, Picture& p) {
    const size_t w = size_t(p.w), n = p.pixels.size();
    std::vector<uint8_t> row(w);
    if (planes == 3) std::ranges::fill(p.pixels, 0xff000000u);
    for (uint32_t plane = 0; plane < planes; ++plane) {
        const uint8_t* from = in.data() + n * plane;
        const bool alpha = planes == 1 || plane == 3;
        std::ranges::fill(row, uint8_t(0));
        for (size_t y = 0; y < size_t(p.h); ++y, from += w) {
            uint32_t* to = &p.pixels[y * w];
            add_sums(from, w, row.data());
            if (alpha) for (size_t x = 0; x < w; ++x) to[x] |= uint32_t(row[x]) << 24;
            else if (plane == 0) for (size_t x = 0; x < w; ++x) to[x] |= uint32_t(row[x]) << 8;
            else { const int shift = plane == 1 ? 0 : 16; for (size_t x = 0; x < w; ++x) to[x] |= uint32_t(uint8_t(row[x] + (to[x] >> 8))) << shift; }
        }
    }
}

template <int Bits> void put_block(const uint8_t* from, uint8_t* to) {
    for (int half = 0; half < 2; ++half, from += 8, to += Bits) {
        uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v |= uint64_t(from[i]) << (i * Bits);
        std::memcpy(to, &v, Bits);
    }
}
template <int Bits> void get_block(const uint8_t* from, uint8_t* to) {
    for (int half = 0; half < 2; ++half, from += Bits, to += 8) {
        uint64_t v = 0;
        std::memcpy(&v, from, Bits);
        for (int i = 0; i < 8; ++i) to[i] = uint8_t(v >> (i * Bits) & ((1u << Bits) - 1));
    }
}
using Block = void (*)(const uint8_t*, uint8_t*);
constexpr Block kPut[] = {nullptr, put_block<1>, put_block<2>, put_block<3>, put_block<4>, put_block<5>, put_block<6>, put_block<7>, put_block<8>};
constexpr Block kGet[] = {nullptr, get_block<1>, get_block<2>, get_block<3>, get_block<4>, get_block<5>, get_block<6>, get_block<7>, get_block<8>};

std::vector<uint8_t> pack(const std::vector<uint8_t>& in) {
    const size_t groups = in.size() / kGroup, marks = (groups + 7) / 8;
    std::vector<uint8_t> out(marks + groups * (4 + kGroup));
    size_t at = marks;
    for (size_t g = 0; g < groups; ++g) {
        const uint8_t* from = &in[g * kGroup];
        uint32_t widths = 0;
        for (size_t b = 0; b < kGroup / kBlock; ++b) {
            uint64_t lo, hi;
            std::memcpy(&lo, from + b * kBlock, 8);
            std::memcpy(&hi, from + b * kBlock + 8, 8);
            uint64_t all = lo | hi;
            all |= all >> 32; all |= all >> 16; all |= all >> 8;
            widths |= uint32_t(std::bit_width(uint8_t(all))) << (4 * b);
        }
        if (!widths) continue;
        out[g / 8] |= uint8_t(1u << (g % 8));
        std::memcpy(&out[at], &widths, 4);
        at += 4;
        for (size_t b = 0; b < kGroup / kBlock; ++b)
            if (const uint32_t bits = widths >> (4 * b) & 15) { kPut[bits](from + b * kBlock, &out[at]); at += bits * 2; }
    }
    out.resize(at);
    return out;
}
// `out` is zero and a whole number of groups long.
bool unpack(const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
    const size_t groups = out.size() / kGroup;
    size_t at = (groups + 7) / 8;
    if (in.size() < at) return false;
    for (size_t g = 0; g < groups; ++g) {
        if (!(in[g / 8] >> (g % 8) & 1)) continue;
        if (in.size() - at < 4) return false;
        uint32_t widths, length = 0;
        std::memcpy(&widths, &in[at], 4);
        at += 4;
        for (size_t b = 0; b < kGroup / kBlock; ++b) { const uint32_t bits = widths >> (4 * b) & 15; if (bits > 8) return false; length += bits * 2; }
        if (in.size() - at < length) return false;
        for (size_t b = 0; b < kGroup / kBlock; ++b)
            if (const uint32_t bits = widths >> (4 * b) & 15) { kGet[bits](in.data() + at, &out[g * kGroup + b * kBlock]); at += bits * 2; }
    }
    return at == in.size();
}

std::optional<Picture> read(const File& f, const Header& h) {
    std::vector<uint8_t> body;
    if (h.length > (uint64_t(1) << 31)) return std::nullopt;
    body.resize(h.length);
    if (!f.read(body.data(), body.size()) || checksum(h, body) != h.checksum) return std::nullopt;
    std::vector<uint8_t> raw((size_t(h.w) * size_t(h.h) * h.planes + kGroup - 1) / kGroup * kGroup);
    if (!unpack(body, raw)) return std::nullopt;
    Picture p{h.w, h.h, std::vector<uint32_t>(size_t(h.w) * size_t(h.h))};
    join(raw, h.planes, p);
    return p;
}

struct Found { fs::path path; uint64_t bytes; fs::file_time_type used; bool temporary; };
std::vector<Found> files_in(const fs::path& folder) {
    std::vector<Found> list;
    std::error_code ec;
    for (fs::directory_iterator dir(folder, ec), end; !ec && dir != end; dir.increment(ec)) {
        std::error_code inner;
        if (dir->path().filename().string().size() != 2 || !dir->is_directory(inner)) continue;
        for (fs::directory_iterator file(dir->path(), inner); !inner && file != end; file.increment(inner)) {
            const std::string ending = file->path().extension().string();
            std::error_code gone; // another process may remove it meanwhile
            if ((ending != kEnding && ending != kTemporary) || !file->is_regular_file(gone)) continue;
            Found f{file->path(), file->file_size(gone), {}, ending == kTemporary};
            if (!gone) f.used = file->last_write_time(gone);
            if (!gone) list.push_back(std::move(f));
        }
    }
    return list;
}
// Left behind by a process that was killed.
bool abandoned(const Found& f) { return f.temporary && fs::file_time_type::clock::now() - f.used > std::chrono::hours(1); }
} // namespace

Variant variant(Kind kind, const Settings& s) {
    Variant v{kind, s.background_upscaler, std::clamp(s.upscale_factor, 2, 4), s.smooth_edges};
    switch (kind) {
    case Kind::Background: v.soft_edges = false; break; // has no edges
    case Kind::Scenery: break;
    case Kind::Sprite: v.algorithm = s.sprite_upscaler; break;
    case Kind::Interface: v.algorithm = Upscaler::Xbrz; break;
    case Kind::Shadow: v.algorithm = Upscaler::Smooth; v.soft_edges = s.shadows == Shadows::Soft; break;
    }
    return v;
}

fs::path Cache::path(uint64_t key, const Variant& v) const {
    static constexpr const char* kinds[] = {"map", "sprite", "scenery", "interface", "shadow"};
    static constexpr const char* algorithms[] = {"off", "smooth", "sharp", "xbrz"};
    const std::string name = std::format("{:016x}-{}-{}-{}x-{}-{}.{}", key, kinds[size_t(v.kind)], algorithms[size_t(v.algorithm)], v.factor,
                                         v.soft_edges ? "soft" : "hard", kKeyVersion, kAlgorithmVersion);
    return folder_ / name.substr(0, 2) / (name + std::string(kEnding));
}

bool Cache::contains(uint64_t key, const Variant& v) const {
    Header h;
    return read_header(open_for_reading(path(key, v)), h) && h.key == key;
}

std::optional<Picture> Cache::load(uint64_t key, const Variant& v) const {
    const fs::path name = path(key, v);
    const File f = open_for_reading(name);
    if (!f) return std::nullopt;
    Header h;
    if (read_header(f, h) && h.key == key && h.kind == uint8_t(v.kind) && h.factor == v.factor)
        if (auto p = read(f, h)) {
            ::futimens(f.get(), nullptr); // for limit()
            return p;
        }
    std::error_code ec;
    fs::remove(name, ec);
    return std::nullopt;
}

bool Cache::store(uint64_t key, const Variant& v, const Picture& p) const {
    Header h;
    h.key = key; h.kind = uint8_t(v.kind); h.algorithm = uint8_t(v.algorithm); h.factor = uint8_t(v.factor); h.soft_edges = v.soft_edges;
    h.w = p.w; h.h = p.h; h.planes = planes_of(v.kind);
    if (!plausible(h) || p.pixels.size() != size_t(p.w) * size_t(p.h)) return false;
    const std::vector<uint8_t> body = pack(split(p, h.planes));
    h.length = body.size();
    h.checksum = checksum(h, body);

    static std::atomic<unsigned> counter{0};
    const fs::path name = path(key, v), temporary = name.string() + std::format(".{}-{}{}", ::getpid(), counter++, kTemporary);
    std::error_code ec;
    fs::create_directories(name.parent_path(), ec);
    File f(::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644));
    if (!f) return false;
    bool ok = f.write(&h, sizeof h) && f.write(body.data(), body.size());
    ok = f.close() && ok; // no fsync: after a power failure the checksum tells
    if (ok && ::rename(temporary.c_str(), name.c_str()) == 0) return true;
    ::unlink(temporary.c_str());
    return false;
}

Cache::Size Cache::size() const {
    Size s;
    for (const Found& f : files_in(folder_)) { s.bytes += f.bytes; s.files += !f.temporary; }
    return s;
}

Cache::Validation Cache::validate() const {
    Validation v;
    for (const Found& found : files_in(folder_)) {
        std::error_code ec;
        if (found.temporary) { if (abandoned(found)) fs::remove(found.path, ec); continue; }
        const File f = open_for_reading(found.path);
        if (!f) continue;
        Header h;
        if (read_header(f, h) && read(f, h)) { ++v.good; continue; }
        ++v.damaged;
        fs::remove(found.path, ec);
    }
    return v;
}

bool Cache::clear() const {
    bool ok = true;
    for (const Found& f : files_in(folder_)) { std::error_code ec; fs::remove(f.path, ec); ok = ok && !ec; }
    std::error_code ec;
    for (int i = 0; i < 256; ++i) ::rmdir((folder_ / std::format("{:02x}", i)).c_str()); // only empty ones go
    ::rmdir(folder_.c_str());
    return ok;
}

void Cache::limit(uint64_t bytes) const {
    std::vector<Found> list = files_in(folder_);
    std::error_code ec;
    std::erase_if(list, [&](const Found& f) { if (abandoned(f)) fs::remove(f.path, ec); return f.temporary; });
    uint64_t total = 0;
    for (const Found& f : list) total += f.bytes;
    if (total <= bytes) return;
    std::ranges::sort(list, {}, &Found::used);
    for (const Found& f : list) {
        if (total <= bytes) break;
        if (fs::remove(f.path, ec)) total -= f.bytes;
    }
}
} // namespace ijh::enhance
