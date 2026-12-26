// Settings files as on Windows: lines of [section] and key=value. The rest of a file stays as it is.
#include "host/host.h"
#include <cctype>
#include <fstream>
#include <strings.h>

namespace ijh::host {
namespace {
struct Ini { std::vector<std::string> lines; };
std::mutex g_ini_mutex;
std::string trim(std::string_view s) { while (!s.empty() && isspace(uint8_t(s.front()))) s.remove_prefix(1); while (!s.empty() && isspace(uint8_t(s.back()))) s.remove_suffix(1); return std::string(s); }
bool same(std::string_view a, std::string_view b) { return a.size() == b.size() && strncasecmp(a.data(), b.data(), a.size()) == 0; }
// The game names its file without a folder and changes the current directory, so a bare name means the game's folder.
std::filesystem::path ini_path(std::string_view file, bool write) {
    return host_path(file.find_first_of("\\/") == file.npos ? "C:\\IronJohn\\" + std::string(file) : std::string(file), write);
}
Ini read_ini(std::string_view file) {
    Ini ini;
    std::ifstream in(ini_path(file, false), std::ios::binary);
    for (std::string line; std::getline(in, line);) { if (line.ends_with('\r')) line.pop_back(); ini.lines.push_back(std::move(line)); }
    return ini;
}
// Index of the key's line, or of the line where it belongs; found tells which. npos: no such section.
size_t find_key(const Ini& ini, std::string_view section, std::string_view key, bool& found) {
    found = false;
    for (size_t i = 0; i < ini.lines.size(); ++i) {
        const std::string head = trim(ini.lines[i]);
        if (head.size() < 2 || head.front() != '[' || head.back() != ']' || !same(trim(std::string_view(head).substr(1, head.size() - 2)), section)) continue;
        size_t last = i + 1;
        for (size_t k = i + 1; k < ini.lines.size(); ++k) {
            const std::string line = trim(ini.lines[k]);
            if (line.starts_with('[')) break;
            if (!line.empty()) last = k + 1;
            const auto eq = line.find('=');
            if (eq != line.npos && !line.starts_with(';') && same(trim(std::string_view(line).substr(0, eq)), key)) { found = true; return k; }
        }
        return last;
    }
    return std::string::npos;
}
} // namespace

std::optional<std::string> read_setting(std::string_view file, std::string_view section, std::string_view key) {
    std::lock_guard l(g_ini_mutex);
    const Ini ini = read_ini(file);
    bool found;
    const size_t at = find_key(ini, section, key, found);
    if (!found) return {};
    std::string v = trim(std::string_view(ini.lines[at]).substr(ini.lines[at].find('=') + 1));
    if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front()) v = v.substr(1, v.size() - 2);
    return v;
}
bool write_setting(std::string_view file, std::string_view section, std::string_view key, std::optional<std::string_view> value) {
    std::lock_guard l(g_ini_mutex);
    Ini ini = read_ini(file);
    bool found;
    const size_t at = find_key(ini, section, key, found);
    if (!value) { if (found) ini.lines.erase(ini.lines.begin() + ptrdiff_t(at)); }
    else {
        const std::string line = std::string(key) + "=" + std::string(*value);
        if (found) ini.lines[at] = line;
        else if (at == std::string::npos) { ini.lines.push_back("[" + std::string(section) + "]"); ini.lines.push_back(line); }
        else ini.lines.insert(ini.lines.begin() + ptrdiff_t(at), line);
    }
    const auto path = ini_path(file, true);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    for (const auto& s : ini.lines) out << s << "\r\n";
    out.flush();
    return !path.empty() && out;
}
} // namespace ijh::host
