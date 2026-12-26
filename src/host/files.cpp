// The game's drive. Reads fall through from the writable overlay (saves, configuration) to the read-only installation;
// every write goes to the overlay, so an original installation is never modified.
#include "core/paths.h"
#include "host/drive.h"
#include "host/host.h"
#include <algorithm>
#include <fnmatch.h>
#include <map>
#include <strings.h>
#include <sys/statvfs.h>

namespace fs = std::filesystem;
namespace ijh::host {
namespace {
std::mutex g_cwd_mutex;
std::string g_cwd; // relative to the game directory, backslashes, no leading or trailing separator
} // namespace

// Guest path to a normalised path relative to the game directory; false when it is on another drive or above it.
bool normalise(std::string_view in, std::string& out) {
    std::vector<std::string> parts;
    const auto push = [&](std::string_view p) {
        for (size_t i = 0; i <= p.size();) {
            const size_t e = std::min(p.find_first_of("\\/", i), p.size());
            auto s = p.substr(i, e - i);
            i = e + 1;
            if (s != "." && s != "..") while (s.ends_with(' ') || s.ends_with('.')) s.remove_suffix(1); // like Windows; the scripts name "crate.wav   "
            if (s.empty() || s == ".") continue;
            if (s == "..") { if (parts.empty()) return false; parts.pop_back(); }
            else parts.emplace_back(s);
        }
        return true;
    };
    constexpr std::string_view root = "C:\\IronJohn", system = "C:\\WINDOWS";
    if (in.empty()) return false;
    if (in.size() >= 2 && in[1] == ':' && (in[0] | 32) == 'd') in.remove_prefix(std::min<size_t>(in.size(), 3)); // the disc: same merged view
    else if (in.size() > system.size() && strncasecmp(in.data(), system.data(), system.size()) == 0) in.remove_prefix(system.size() + 1); // configuration files without a path
    else if (in.size() >= 2 && in[1] == ':') {
        if (in.size() < root.size() || strncasecmp(in.data(), root.data(), root.size()) != 0) return false;
        in.remove_prefix(root.size());
        if (!in.empty() && in[0] != '\\' && in[0] != '/') return false;
    } else if (in[0] == '\\' || in[0] == '/') return false;
    else { std::lock_guard l(g_cwd_mutex); push(g_cwd); }
    if (!push(in)) return false;
    out.clear();
    for (const auto& p : parts) { if (!out.empty()) out += '\\'; out += to_utf8(p); }
    return true;
}
// A saved game is a folder SAVE\\NNNNN with one file per visited level. The disc ships some. A slot the player saved to
// replaces the disc's whole folder: mixed file by file, a new game would continue with levels of the disc's save.
bool own_slot(const std::string& rel) {
    constexpr size_t kLength = 10; // SAVE\\00000
    if (rel.size() < kLength || strncasecmp(rel.c_str(), "SAVE\\", 5) != 0 || (rel.size() > kLength && rel[kLength] != '\\')) return false;
    if (!std::all_of(rel.begin() + 5, rel.begin() + kLength, [](char c) { return c >= '0' && c <= '9'; })) return false;
    return resolve_nocase(options().overlay_dir, rel.substr(0, kLength)).has_value();
}
std::optional<fs::path> existing(const std::string& rel) {
    if (auto p = resolve_nocase(options().overlay_dir, rel)) return p;
    if (own_slot(rel)) return std::nullopt;
    return resolve_nocase(options().game_dir, rel);
}
// Overlay path for writing; creates parents that exist in the merged view.
std::optional<fs::path> writable(const std::string& rel) {
    if (auto p = resolve_nocase(options().overlay_dir, rel, true)) return p;
    const auto cut = rel.rfind('\\');
    if (cut == rel.npos) return std::nullopt;
    const std::string parent = rel.substr(0, cut);
    const auto real = existing(parent);
    if (!real || !fs::is_directory(*real)) return std::nullopt;
    // One level at a time: a level that exists under another spelling must not get a second directory.
    for (size_t end = parent.find('\\');; end = parent.find('\\', end + 1)) {
        std::error_code ec;
        if (const auto level = resolve_nocase(options().overlay_dir, parent.substr(0, end), true)) fs::create_directory(*level, ec);
        if (end == parent.npos) break;
    }
    return resolve_nocase(options().overlay_dir, rel, true);
}

fs::path host_path(std::string_view name, bool for_write) {
    std::string rel;
    if (!normalise(name, rel)) return {};
    const auto p = for_write ? writable(rel) : existing(rel);
    return p ? *p : fs::path{};
}
bool set_current_folder(std::string_view name) {
    std::string rel;
    if (!normalise(name, rel)) return false;
    const auto p = existing(rel);
    if (!p || !fs::is_directory(*p)) return false;
    std::lock_guard l(g_cwd_mutex);
    g_cwd = to_cp1252(rel);
    return true;
}
std::string current_folder() { std::lock_guard l(g_cwd_mutex); return g_cwd; }

std::vector<Entry> list_files(std::string_view pattern) {
    std::string rel;
    if (!normalise(pattern, rel)) return {};
    std::error_code ec;
    const auto entry = [&](const std::string& name, const fs::path& p) {
        const bool folder = fs::is_directory(p, ec);
        return Entry{name, folder, folder ? 0 : fs::file_size(p, ec), fs::last_write_time(p, ec)};
    };
    if (rel.empty()) return {entry("IronJohn", options().game_dir)};        // "." and the like name the game's folder itself; the program tests for folders this way (0x4072ec)
    const auto cut = rel.rfind('\\');
    const std::string dir = cut == rel.npos ? "" : rel.substr(0, cut);
    std::string mask = cut == rel.npos ? rel : rel.substr(cut + 1);
    if (mask == "*.*") mask = "*";
    struct Less { bool operator()(const std::string& a, const std::string& b) const { return strcasecmp(a.c_str(), b.c_str()) < 0; } };
    std::map<std::string, Entry, Less> merged;                // the overlay wins
    for (const fs::path& root : {options().overlay_dir, options().game_dir}) {
        if (root == options().game_dir && own_slot(dir)) break;
        const auto d = resolve_nocase(root, dir);
        if (!d) continue;
        for (fs::directory_iterator it(*d, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string name = to_cp1252(it->path().filename().string());
            if (fnmatch(to_cp1252(mask).c_str(), name.c_str(), FNM_CASEFOLD | FNM_NOESCAPE) == 0 && fs::exists(it->path())) merged.try_emplace(name, entry(name, it->path()));
        }
        if (mask == "*" && !dir.empty()) for (const char* dot : {".", ".."}) merged.try_emplace(dot, entry(dot, *d));
    }
    std::vector<Entry> all;
    for (auto& [_, e] : merged) all.push_back(std::move(e));
    return all;
}
uint64_t free_space() {
    struct statvfs v{};
    return statvfs(options().overlay_dir.c_str(), &v) == 0 ? uint64_t(v.f_bavail) * v.f_frsize : 1ull << 30;
}
} // namespace ijh::host
