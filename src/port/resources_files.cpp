#include "port/resources_files.h"
#include "core/log.h"
#include "port/resources_journal.h"
#include "host/host.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <format>
#include <functional>
#include <mutex>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace fs = std::filesystem;
namespace ijh::port::files {
using namespace guest;
namespace {
// The original streams are structures of 26 bytes. The program looks into them itself in one place (0x418ec5), for the flag of
// the end, so ours have an image with that flag, and its address is the stream's number.
constexpr uint32_t kImage = 32, kFlags = 12, kEnded = 0x10;
constexpr size_t kStreams = 64;
std::mutex g_mutex;
std::array<Open, kStreams> g_open;
addr images() { static const addr a = alloc(kStreams * kImage); return a; }

Open* find(Stream s) {
    const uint32_t n = (s - images()) / kImage;
    return s >= images() && n < kStreams && g_open[n].used ? &g_open[n] : nullptr;
}
void set_ended(Open& o, bool ended) {
    o.ended = ended;
    ref<uint32_t>(images() + uint32_t(&o - g_open.data()) * kImage + kFlags) = ended ? kEnded : 0;
}

std::shared_ptr<const uint8_t> map(const fs::path& path, uint32_t& bytes) {
    static const uint8_t nothing = 0;
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    struct stat info{};
    std::shared_ptr<const uint8_t> result;
    if (fd >= 0 && ::fstat(fd, &info) == 0 && S_ISREG(info.st_mode)) {
        const size_t n = size_t(info.st_size);
        void* const p = n ? ::mmap(nullptr, n, PROT_READ, MAP_PRIVATE, fd, 0) : const_cast<uint8_t*>(&nothing);
        if (p != MAP_FAILED) result = {static_cast<const uint8_t*>(p), [n](const uint8_t* a) { if (n) ::munmap(const_cast<uint8_t*>(a), n); }};
        bytes = uint32_t(n);
    }
    if (fd >= 0) ::close(fd);
    return result;
}
bool store(const std::string& path, const std::vector<uint8_t>& bytes) {
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    size_t done = 0;
    while (fd >= 0 && done < bytes.size()) {
        const ssize_t n = ::write(fd, bytes.data() + done, bytes.size() - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        done += size_t(n);
    }
    const bool ok = fd >= 0 && done == bytes.size();
    if (!ok) log::error(log::Cat::Filesystem, "write {}: {}", path, std::strerror(errno));
    if (fd >= 0) ::close(fd);
    return ok;
}

int next(Open& o) {
    if (o.pushed >= 0) { ++o.at; return std::exchange(o.pushed, -1); }
    if (o.at >= o.bytes) { set_ended(o, true); return -1; }
    return o.data.get()[o.at++];
}
int character(Open& o) {
    if (!o.data) return -1;
    int c = next(o);
    if (o.binary) return c;
    if (c == '\r') c = next(o);
    if (c == 0x1a) { set_ended(o, true); c = -1; } // Ctrl+Z ends a text
    return c;
}
const fs::path& own_folder() {            // for everything that the game writes
    static const fs::path own = host::host_path("C:\\IronJohn\\ASIDE", true).parent_path();
    return own;
}
// Makes the folders on the way that the disc has. If what happens now is to be taken back, they are too.
fs::path path_to_write(const char* name) {
    if (!journal::dry()) return host::host_path(name, true);
    const auto folders = [] {
        std::vector<fs::path> all;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(own_folder(), ec), end; !ec && it != end; it.increment(ec)) if (it->is_directory(ec)) all.push_back(it->path());
        return all;
    };
    const auto before = folders();
    fs::path path = host::host_path(name, true);
    for (const fs::path& f : folders()) if (!std::ranges::contains(before, f)) journal::undo_later([f] { std::error_code e; fs::remove(f, e); });   // the outer ones come first
    return path;
}
// Puts the file aside if what happens to it now is to be taken back.
void about_to_change(const fs::path& path) {
    if (!journal::dry()) return;
    std::error_code ec;
    static std::atomic<int> count{0};
    const fs::path aside = own_folder() / ("ASIDE" + std::to_string(count++));   // not beside it or in the current folder, which may have to become empty
    const bool there = fs::exists(path, ec);
    if (there) fs::rename(path, aside, ec);
    journal::undo_later([=] { std::error_code e; fs::remove(path, e); if (there) fs::rename(aside, path, e); });
}
} // namespace

Stream open(const char* name, const char* mode) {
    std::lock_guard lock(g_mutex);
    const auto slot = std::ranges::find(g_open, false, &Open::used);
    if (slot == g_open.end()) return 0;
    Open o;
    o.name = name;
    o.writing = *mode != 'r';
    o.binary = std::strchr(mode, 'b');
    o.path = o.writing ? path_to_write(name) : host::host_path(name, false);
    if (o.path.empty()) return 0;
    if (!o.writing || *mode == 'a') {
        o.data = map(o.path, o.bytes);
        if (!o.data && !o.writing) return 0;
    }
    if (o.writing) {
        if (o.data) o.written.assign(o.data.get(), o.data.get() + o.bytes);
        o.data = nullptr;
        o.at = uint32_t(o.written.size());
        if (!journal::dry() && !store(o.path, o.written)) return 0;
    }
    log::debug(log::Cat::Filesystem, "open {} {}", mode, o.path);
    o.used = true;
    *slot = std::move(o);
    set_ended(*slot, false);
    return images() + uint32_t(slot - g_open.begin()) * kImage;
}
int close(Stream s) {
    std::lock_guard lock(g_mutex);
    Open* const o = find(s);
    if (!o) return -1;
    bool ok = true;
    if (o->writing) {
        const std::string_view all(reinterpret_cast<const char*>(o->written.data()), o->written.size());
        const std::string_view end = all.substr(all.size() - std::min<size_t>(all.size(), 130));     // of a text, to be read in a report
        const bool is_text = std::ranges::all_of(end, [](char c) { return c == '\n' || c == '\r' || c == '\t' || (c >= ' ' && c < 127); });
        journal::note(std::format("write {} {} bytes {:x}{}", o->path, all.size(), std::hash<std::string_view>{}(all), is_text ? std::format(" \"{}\"", end) : ""));
        if (!journal::dry()) ok = store(o->path, o->written);
    }
    *o = {};
    return ok ? 0 : -1;
}
uint32_t read(void* to, uint32_t size, uint32_t count, Stream s) {
    std::lock_guard lock(g_mutex);
    Open* const o = find(s);
    const uint32_t wanted = size * count;
    if (!o || !o->data || !wanted) return 0;
    auto* p = static_cast<uint8_t*>(to);
    uint32_t n = 0;
    if (o->binary && o->pushed < 0) {
        n = std::min(wanted, o->bytes - std::min(o->at, o->bytes));
        std::memcpy(p, o->data.get() + o->at, n);
        o->at += n;
        if (n < wanted) set_ended(*o, true);
    } else for (int c; n < wanted && (c = character(*o)) >= 0; ++n) p[n] = uint8_t(c);
    return n / size;
}
uint32_t write(const void* from, uint32_t size, uint32_t count, Stream s) {
    std::lock_guard lock(g_mutex);
    Open* const o = find(s);
    if (!o || !o->writing) return 0;
    const auto* p = static_cast<const uint8_t*>(from);
    const auto put = [&](uint8_t c) { if (o->at < o->written.size()) o->written[o->at] = c; else o->written.push_back(c); ++o->at; };
    if (o->written.size() < o->at) o->written.resize(o->at);
    if (o->binary && o->at == o->written.size()) {
        o->written.insert(o->written.end(), p, p + size * count);
        o->at = uint32_t(o->written.size());
    } else for (uint32_t n = 0; n < size * count; ++n) {
        if (p[n] == '\n' && !o->binary) put('\r');
        put(p[n]);
    }
    return count;
}
int seek(Stream s, int32_t offset, uint32_t whence) {
    std::lock_guard lock(g_mutex);
    Open* const o = find(s);
    if (!o || whence > FromEnd) return -1;
    const int64_t end = o->writing ? int64_t(o->written.size()) : o->bytes;
    const int64_t at = offset + (whence == FromHere ? int64_t(o->at) : whence == FromEnd ? end : 0);
    if (at < 0) return -1;
    o->at = uint32_t(at);
    o->pushed = -1;
    set_ended(*o, false);
    return 0;
}
int32_t tell(Stream s) {
    std::lock_guard lock(g_mutex);
    const Open* const o = find(s);
    return o ? int32_t(o->at) : -1;
}
int get(Stream s) {
    std::lock_guard lock(g_mutex);
    Open* const o = find(s);
    return o ? character(*o) : -1;
}
void unget(int c, Stream s) {
    std::lock_guard lock(g_mutex);
    Open* const o = find(s);
    if (!o || c == -1) return;
    --o->at;                              // at the start too, where the original's library allows it until something has been read
    o->pushed = c & 0xff;
    set_ended(*o, false);
}
bool at_end(Stream s) {
    std::lock_guard lock(g_mutex);
    const Open* const o = find(s);
    return o && o->ended;
}

bool exists(const char* name) { return !host::host_path(name, false).empty(); }
uint32_t size(const char* name) {
    std::error_code ec;
    const auto bytes = fs::file_size(host::host_path(name, false), ec);
    return ec ? 0 : uint32_t(bytes);
}
bool remove(const char* name) {
    // Not path_to_write(): it would make the folders on the way, and a saved game of the disc counts as replaced as soon as its folder is there.
    const fs::path path = host::host_path(name, false);
    std::error_code ec;
    const bool there = !path.empty() && path.string().starts_with(own_folder().string()) && fs::is_regular_file(path, ec);
    journal::note(std::format("remove {} {}", path.string(), there));
    if (!there) return false;
    about_to_change(path);
    fs::remove(path, ec);
    return !ec;
}
bool copy(const char* from, const char* to) {
    const fs::path source = host::host_path(from, false), target = path_to_write(to);
    std::error_code ec;
    if (source.empty() || target.empty()) return false;
    journal::note(std::format("copy {} to {}", source.string(), target.string()));
    about_to_change(target);
    if (source != target) fs::copy_file(source, target, fs::copy_options::overwrite_existing, ec);
    return !ec;
}
bool make_folder(const char* name) {
    std::error_code ec;
    const bool new_one = !exists(name);
    const fs::path path = path_to_write(name);
    const bool made = new_one && !path.empty() && fs::create_directory(path, ec);
    journal::note(std::format("make folder {} {}", path.string(), made));
    if (made && journal::dry()) journal::undo_later([=] { std::error_code e; fs::remove(path, e); });
    return made;
}
bool remove_folder(const char* name) {
    std::error_code ec;
    const fs::path path = host::host_path(name, false);
    const bool removed = path.string().starts_with(own_folder().string()) && fs::is_directory(path, ec) && fs::remove(path, ec);
    journal::note(std::format("remove folder {} {}", path.string(), removed));
    if (removed && journal::dry()) journal::undo_later([=] { std::error_code e; fs::create_directory(path, e); });
    return removed;
}

State state() {
    std::lock_guard lock(g_mutex);
    size_t n = kStreams;
    while (n && !g_open[n - 1].used) --n;
    return {g_open.begin(), g_open.begin() + ptrdiff_t(n)};
}
void restore(const State& to) {
    std::lock_guard lock(g_mutex);
    for (size_t n = 0; n < kStreams; ++n) {
        g_open[n] = n < to.size() ? to[n] : Open{};
        set_ended(g_open[n], g_open[n].ended);
    }
}
std::string difference(const State& ours) {
    const State now = state();
    if (ours.size() != now.size()) return std::format(" {} streams open instead of {}", ours.size(), now.size());
    for (size_t n = 0; n < now.size(); ++n) {
        const Open &a = ours[n], &b = now[n];
        if (a.used != b.used || a.name != b.name || a.at != b.at || a.ended != b.ended || a.pushed != b.pushed || a.written != b.written)
            return std::format(" stream {}: '{}' at {} instead of '{}' at {}", n, a.name, a.at, b.name, b.at);
    }
    return {};
}

bool is_stream(Stream s) { std::lock_guard lock(g_mutex); return find(s); }
} // namespace ijh::port::files
