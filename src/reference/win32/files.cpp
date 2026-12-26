// The game's drive. Reads fall through from the writable overlay (saves, configuration) to the read-only installation;
// every write goes to the overlay, so an original installation is never modified.
#include "host/drive.h"
#include "reference/win32/files.h"
#include "reference/win32/internal.h"
#include <algorithm>
#include <cerrno>
#include <deque>
#include <fcntl.h>
#include <fnmatch.h>
#include <map>
#include <mutex>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#include "core/paths.h"

namespace fs = std::filesystem;
namespace ijh::win32 {
using host::existing, host::normalise, host::own_slot, host::to_cp1252, host::to_utf8, host::writable;
namespace {
uint32_t win_error(int e) {
    switch (e) {
    case ENOENT: return 2; case ENOTDIR: return 3; case EACCES: case EPERM: case EROFS: return 5; case EEXIST: return 80; case ENOSPC: return 112; default: return 31;
    }
}
bool fail(uint32_t e) { set_last_error(e); return false; }

class FileObject final : public Object {
public:
    FileObject(int f, std::string n) : fd(f), name(std::move(n)) {}
    ~FileObject() override { if (fd >= 0) ::close(fd); }
    const int fd;
    const std::string name;
};

uint32_t CreateFileA(const char* name, uint32_t access, uint32_t, uint32_t, uint32_t disposition, uint32_t, uint32_t) {
    std::string rel;
    if (!name || !normalise(name, rel)) {
        // Output outside the game folder is swallowed.
        if (name && name[0] && access == 0x40000000) return handles().add(new FileObject(::open("/dev/null", O_WRONLY | O_CLOEXEC), name));
        set_last_error(3);
        return kInvalidHandle;
    }
    const bool write = access & 0x40000000 || disposition != 3;
    auto real = existing(rel);
    if (real && fs::is_directory(*real)) { set_last_error(5); return kInvalidHandle; }
    int flags = O_CLOEXEC | (access & 0x40000000 ? (access & 0x80000000 ? O_RDWR : O_WRONLY) : O_RDONLY);
    fs::path path;
    if (write) {
        // 1 CREATE_NEW, 2 CREATE_ALWAYS, 3 OPEN_EXISTING, 4 OPEN_ALWAYS, 5 TRUNCATE_EXISTING
        if (disposition == 1 && real) { set_last_error(80); return kInvalidHandle; }
        if ((disposition == 3 || disposition == 5) && !real) { set_last_error(2); return kInvalidHandle; }
        const auto target = writable(rel);
        if (!target) { set_last_error(3); return kInvalidHandle; }
        std::error_code ec;
        if (real && *real != *target && disposition != 2 && disposition != 5) fs::copy_file(*real, *target, ec); // copy up
        path = *target;
        flags |= disposition == 3 || disposition == 5 ? 0 : O_CREAT;
        if (disposition == 2 || disposition == 5) flags |= O_TRUNC;
    } else {
        if (!real) { set_last_error(2); log::debug(Cat::Filesystem, "not found: {}", to_utf8(name)); return kInvalidHandle; }
        path = *real;
    }
    const int fd = ::open(path.c_str(), flags, 0644);
    if (fd < 0) { set_last_error(win_error(errno)); log::warn(Cat::Filesystem, "cannot open {}: {}", path.string(), std::strerror(errno)); return kInvalidHandle; }
    set_last_error(disposition == 2 || disposition == 4 ? (real ? 183 : 0) : 0);
    log::debug(Cat::Filesystem, "open {} {}", write ? "rw" : "r", path.string());
    return handles().add(new FileObject(fd, rel));
}
uint32_t ReadFile(uint32_t h, void* buffer, uint32_t n, uint32_t* done, uint32_t) {
    auto f = handles().as<FileObject>(h);
    if (done) *done = 0;
    if (!f) return fail(6);
    uint32_t total = 0;
    while (total < n) {
        const ssize_t r = ::read(f->fd, static_cast<char*>(buffer) + total, n - total);
        if (r < 0) { if (errno == EINTR) continue; return fail(win_error(errno)); }
        if (!r) break;
        total += uint32_t(r);
    }
    if (done) *done = total;
    return 1;
}
uint32_t WriteFile(uint32_t h, const void* buffer, uint32_t n, uint32_t* done, uint32_t) {
    auto f = handles().as<FileObject>(h);
    if (done) *done = 0;
    if (!f) return fail(6);
    uint32_t total = 0;
    while (total < n) {
        const ssize_t r = ::write(f->fd, static_cast<const char*>(buffer) + total, n - total);
        if (r < 0) { if (errno == EINTR) continue; log::error(Cat::Filesystem, "write {}: {}", f->name, std::strerror(errno)); return fail(win_error(errno)); }
        total += uint32_t(r);
    }
    if (done) *done = total;
    return 1;
}
uint32_t SetFilePointer(uint32_t h, int32_t low, int32_t* high, uint32_t method) {
    auto f = handles().as<FileObject>(h);
    if (!f) { set_last_error(6); return ~0u; }
    const int64_t off = high ? (int64_t(*high) << 32) | uint32_t(low) : low;
    const int64_t r = ::lseek(f->fd, off, method == 0 ? SEEK_SET : method == 1 ? SEEK_CUR : SEEK_END);
    if (r < 0) { set_last_error(131); return ~0u; }
    if (high) *high = int32_t(r >> 32);
    set_last_error(0);
    return uint32_t(r);
}
uint32_t SetEndOfFile(uint32_t h) { auto f = handles().as<FileObject>(h); return f && ::ftruncate(f->fd, ::lseek(f->fd, 0, SEEK_CUR)) == 0; }
uint32_t FlushFileBuffers(uint32_t h) { auto f = handles().as<FileObject>(h); return f && ::fdatasync(f->fd) == 0; }
uint32_t GetFileType(uint32_t h) { auto f = handles().as<FileObject>(h); return f ? 1 : 0; }
uint32_t GetFileSize(uint32_t h, uint32_t* high) {
    auto f = handles().as<FileObject>(h);
    struct stat st;
    if (!f || fstat(f->fd, &st)) { set_last_error(6); return ~0u; }
    if (high) *high = uint32_t(uint64_t(st.st_size) >> 32);
    return uint32_t(st.st_size);
}
uint32_t GetStdHandle(uint32_t) { return 0; }
uint32_t SetStdHandle(uint32_t, uint32_t) { return 1; }
uint32_t SetHandleCount(uint32_t n) { return n; }

uint32_t attributes(const struct stat& st) { return S_ISDIR(st.st_mode) ? 0x10 : 0x20; }
uint32_t GetFileAttributesA(const char* name) {
    std::string rel;
    struct stat st;
    if (name && normalise(name, rel))
        if (const auto p = existing(rel); p && ::stat(p->c_str(), &st) == 0) return attributes(st);
    set_last_error(2);
    return ~0u;
}
uint32_t SetFileAttributesA(const char* name, uint32_t) { return GetFileAttributesA(name) != ~0u; }
uint32_t DeleteFileA(const char* name) {
    std::string rel;
    if (!normalise(name, rel)) return fail(3);
    const auto p = resolve_nocase(host::options().overlay_dir, rel);
    if (!p) return fail(existing(rel) ? 5 : 2);
    if (::unlink(p->c_str()) != 0) return fail(win_error(errno));
    return 1;
}
uint32_t CopyFileA(const char* from, const char* to, uint32_t must_be_new) {
    std::string a, b;
    if (!normalise(from, a) || !normalise(to, b)) return fail(3);
    const auto source = existing(a);
    if (!source) return fail(2);
    if (must_be_new && existing(b)) return fail(80);
    const auto target = writable(b);
    if (!target) return fail(3);
    std::error_code ec;
    if (*source != *target) fs::copy_file(*source, *target, fs::copy_options::overwrite_existing, ec);
    return ec ? fail(win_error(ec.value())) : 1;
}
uint32_t MoveFileA(const char* from, const char* to) {
    std::string a, b;
    if (!normalise(from, a) || !normalise(to, b)) return fail(3);
    const auto source = resolve_nocase(host::options().overlay_dir, a);
    if (!source) return fail(existing(a) ? 5 : 2);
    if (existing(b)) return fail(183);
    const auto target = writable(b);
    if (!target) return fail(3);
    return ::rename(source->c_str(), target->c_str()) == 0 ? 1 : fail(win_error(errno));
}
uint32_t CreateDirectoryA(const char* name, uint32_t) {
    std::string rel;
    if (!normalise(name, rel)) return fail(3);
    if (existing(rel)) return fail(183);
    const auto p = writable(rel);
    if (!p) return fail(3);
    if (::mkdir(p->c_str(), 0755) != 0) return fail(win_error(errno));
    return 1;
}
uint32_t RemoveDirectoryA(const char* name) {
    std::string rel;
    if (!normalise(name, rel)) return fail(3);
    const auto p = resolve_nocase(host::options().overlay_dir, rel);
    if (!p) return fail(existing(rel) ? 5 : 2);
    return ::rmdir(p->c_str()) == 0 ? 1 : fail(win_error(errno));
}
uint32_t SetCurrentDirectoryA(const char* name) { return host::set_current_folder(name) ? 1 : fail(3); }
uint32_t GetCurrentDirectoryA(uint32_t size, char* out) {
    const std::string cwd = host::current_folder(), s = cwd.empty() ? kGuestDir : std::string(kGuestDir) + "\\" + cwd;
    if (size <= s.size()) return uint32_t(s.size() + 1);
    std::memcpy(out, s.c_str(), s.size() + 1);
    return uint32_t(s.size());
}
uint32_t GetSystemDirectoryA(char* out, uint32_t n) { constexpr std::string_view s = "C:\\WINDOWS\\SYSTEM32"; if (n > s.size()) std::memcpy(out, s.data(), s.size() + 1); return uint32_t(s.size()); }
uint32_t GetWindowsDirectoryA(char* out, uint32_t n) { constexpr std::string_view s = "C:\\WINDOWS"; if (n > s.size()) std::memcpy(out, s.data(), s.size() + 1); return uint32_t(s.size()); }

#pragma pack(push, 1)
struct FindData { uint32_t attributes; uint64_t created, accessed, written; uint32_t size_high, size_low, reserved[2]; char name[260], alternate[14]; };
struct SystemTime { uint16_t year, month, weekday, day, hour, minute, second, ms; };
#pragma pack(pop)
static_assert(sizeof(FindData) == 318);
constexpr uint64_t kUnixEpoch = 116444736000000000ULL;

class FindObject final : public Object { public: std::deque<std::pair<std::string, struct stat>> entries; };
void next_entry(FindObject& f, FindData* out) {
    const auto [name, st] = f.entries.front();
    f.entries.pop_front();
    std::memset(out, 0, sizeof *out);
    out->attributes = attributes(st);
    const auto time = [](const timespec& t) { return kUnixEpoch + uint64_t(t.tv_sec) * 10'000'000 + uint64_t(t.tv_nsec) / 100; };
    out->created = out->written = time(st.st_mtim);
    out->accessed = time(st.st_atim);
    out->size_low = uint32_t(st.st_size); out->size_high = uint32_t(uint64_t(st.st_size) >> 32);
    std::strncpy(out->name, name.c_str(), sizeof out->name - 1);
}
uint32_t FindFirstFileA(const char* pattern, FindData* out) {
    std::string rel;
    if (!normalise(pattern, rel)) { set_last_error(3); return kInvalidHandle; }
    if (rel.empty()) { // "." and the like name the game's folder itself; the program tests for folders this way (0x4072ec)
        auto* self = new FindObject;
        struct stat st{};
        if (::stat(host::options().game_dir.c_str(), &st) != 0) { self->release(); set_last_error(2); return kInvalidHandle; }
        self->entries.emplace_back("IronJohn", st);
        next_entry(*self, out);
        return handles().add(self);
    }
    const auto cut = rel.rfind('\\');
    const std::string dir = cut == rel.npos ? "" : rel.substr(0, cut);
    std::string mask = cut == rel.npos ? rel : rel.substr(cut + 1);
    if (mask == "*.*") mask = "*";
    auto* found = new FindObject;
    struct Less { bool operator()(const std::string& a, const std::string& b) const { return strcasecmp(a.c_str(), b.c_str()) < 0; } };
    std::map<std::string, struct stat, Less> merged; // NTFS lists in name order; the overlay wins
    const bool wild = mask.find_first_of("*?") != mask.npos;
    for (const auto& root : {host::options().overlay_dir, host::options().game_dir}) {
        if (root == host::options().game_dir && own_slot(dir)) break;
        const auto d = resolve_nocase(root, dir);
        std::error_code ec;
        if (!d) continue;
        for (fs::directory_iterator it(*d, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string name = to_cp1252(it->path().filename().string());
            struct stat st;
            if (fnmatch(to_cp1252(mask).c_str(), name.c_str(), FNM_CASEFOLD | FNM_NOESCAPE) == 0 && ::stat(it->path().c_str(), &st) == 0) merged.try_emplace(name, st);
        }
        if (wild && mask == "*" && !dir.empty())
            for (const char* dot : {".", ".."}) { struct stat st; if (::stat(d->c_str(), &st) == 0) merged.try_emplace(dot, st); }
    }
    for (auto& e : merged) found->entries.push_back(e);
    if (found->entries.empty()) { found->release(); set_last_error(2); return kInvalidHandle; }
    next_entry(*found, out);
    return handles().add(found);
}
uint32_t FindNextFileA(uint32_t h, FindData* out) {
    auto f = handles().as<FindObject>(h);
    if (!f) return fail(6);
    if (f->entries.empty()) return fail(18);
    next_entry(*f.p, out);
    return 1;
}
uint32_t FindClose(uint32_t h) { return handles().close(h); }
// The guest aligns 64-bit numbers to four bytes only.
uint64_t read_time(const void* p) { uint64_t v; std::memcpy(&v, p, 8); return v; }
void write_time(void* p, uint64_t v) { std::memcpy(p, &v, 8); }
uint32_t FileTimeToLocalFileTime(const void* in, void* out) {
    const time_t t = time_t((read_time(in) - kUnixEpoch) / 10'000'000);
    tm v; localtime_r(&t, &v);
    write_time(out, read_time(in) + uint64_t(int64_t(v.tm_gmtoff) * 10'000'000));
    return 1;
}
uint32_t LocalFileTimeToFileTime(const void* in, void* out) {
    const time_t t = time_t((read_time(in) - kUnixEpoch) / 10'000'000);
    tm v; localtime_r(&t, &v);
    write_time(out, read_time(in) - uint64_t(int64_t(v.tm_gmtoff) * 10'000'000));
    return 1;
}
uint32_t FileTimeToDosDateTime(const void* in, uint16_t* date, uint16_t* time) {
    const time_t t = time_t((read_time(in) - kUnixEpoch) / 10'000'000);
    tm v; gmtime_r(&t, &v);
    if (v.tm_year < 80) return fail(87);
    *date = uint16_t((v.tm_year - 80) << 9 | (v.tm_mon + 1) << 5 | v.tm_mday);
    *time = uint16_t(v.tm_hour << 11 | v.tm_min << 5 | v.tm_sec / 2);
    return 1;
}
uint32_t DosDateTimeToFileTime(uint32_t date, uint32_t time, void* out) {
    tm v{};
    v.tm_year = int(date >> 9 & 127) + 80; v.tm_mon = int(date >> 5 & 15) - 1; v.tm_mday = int(date & 31);
    v.tm_hour = int(time >> 11 & 31); v.tm_min = int(time >> 5 & 63); v.tm_sec = int(time & 31) * 2;
    write_time(out, kUnixEpoch + uint64_t(timegm(&v)) * 10'000'000);
    return 1;
}
uint32_t FileTimeToSystemTime(const void* in, SystemTime* s) {
    const time_t t = time_t((read_time(in) - kUnixEpoch) / 10'000'000);
    tm v; gmtime_r(&t, &v);
    *s = {uint16_t(v.tm_year + 1900), uint16_t(v.tm_mon + 1), uint16_t(v.tm_wday), uint16_t(v.tm_mday), uint16_t(v.tm_hour), uint16_t(v.tm_min), uint16_t(v.tm_sec), uint16_t(read_time(in) / 10'000 % 1000)};
    return 1;
}
} // namespace

uint32_t file_open(const char* name, uint32_t access, uint32_t disposition) { return CreateFileA(name, access, 0, 0, disposition, 0, 0); }
int64_t file_read(uint32_t h, void* to, uint32_t n) { uint32_t done; return ReadFile(h, to, n, &done, 0) ? int64_t(done) : -1; }
void register_files() {
    constexpr const char* k = "kernel32";
    IJH_EXPORT(k, CreateFileA); IJH_EXPORT(k, ReadFile); IJH_EXPORT(k, WriteFile); IJH_EXPORT(k, SetFilePointer); IJH_EXPORT(k, SetEndOfFile);
    IJH_EXPORT(k, FlushFileBuffers); IJH_EXPORT(k, GetFileType); IJH_EXPORT(k, GetFileSize); IJH_EXPORT(k, GetStdHandle); IJH_EXPORT(k, SetStdHandle); IJH_EXPORT(k, SetHandleCount);
    IJH_EXPORT(k, GetFileAttributesA); IJH_EXPORT(k, SetFileAttributesA); IJH_EXPORT(k, DeleteFileA); IJH_EXPORT(k, CreateDirectoryA); IJH_EXPORT(k, CopyFileA); IJH_EXPORT(k, MoveFileA);
    IJH_EXPORT(k, SetCurrentDirectoryA); IJH_EXPORT(k, GetCurrentDirectoryA); IJH_EXPORT(k, GetSystemDirectoryA); IJH_EXPORT(k, GetWindowsDirectoryA);
    IJH_EXPORT(k, FindFirstFileA); IJH_EXPORT(k, FindNextFileA); IJH_EXPORT(k, FindClose);
    IJH_EXPORT(k, RemoveDirectoryA); IJH_EXPORT(k, LocalFileTimeToFileTime); IJH_EXPORT(k, FileTimeToDosDateTime); IJH_EXPORT(k, DosDateTimeToFileTime);
    IJH_EXPORT(k, FileTimeToLocalFileTime); IJH_EXPORT(k, FileTimeToSystemTime);
}
} // namespace ijh::win32
