#pragma once
// A small synthetic game and writers for the media it can come on. Nothing here is taken from the real game.
#include <archive.h>
#include <archive_entry.h>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
#include <zlib.h>
#include "installer/internal.h"

namespace fixture {
namespace fs = std::filesystem;
using namespace ijh;
using namespace ijh::installer;
using Files = std::map<std::string, std::string>;

inline void put(const fs::path& p, std::string_view s) { fs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << s; }
inline std::string get(const fs::path& p) { std::ifstream in(p, std::ios::binary); return {std::istreambuf_iterator<char>(in), {}}; }
inline std::span<const uint8_t> bytes(std::string_view s) { return {reinterpret_cast<const uint8_t*>(s.data()), s.size()}; }

inline void word(std::string& out, uint64_t v, int n) { for (int i = 0; i < n; ++i) out += char(v >> (8 * i)); }
inline void patch(std::string& out, size_t at, uint64_t v, int n) { for (int i = 0; i < n; ++i) out[at + size_t(i)] = char(v >> (8 * i)); }

// Content that does not compress to nothing and differs for every seed.
inline std::string noise(size_t n, uint32_t seed) {
    std::string out(n, '\0');
    for (char& c : out) { seed = seed * 1664525 + 1013904223; c = char(seed >> 24 & 0x3f); }
    return out;
}

constexpr size_t kFrame = 2352;
inline std::string wav(const std::string& pcm) {
    std::string h = "RIFF";
    word(h, pcm.size() + 36, 4);
    h += "WAVEfmt ";
    word(h, 16, 4); word(h, 1, 2); word(h, 2, 2); word(h, 44100, 4); word(h, 176400, 4); word(h, 4, 2); word(h, 16, 2);
    h += "data";
    word(h, pcm.size(), 4);
    return h + pcm;
}

// The program, and what third parties make of it: two known changes, and one nobody knows.
inline constexpr detail::BytePatch kPatches[] = {{0x10, 0x75, 0x90}, {0x20, 0x57, 0xC3}};
inline std::string program() {
    std::string p = noise(3000, 77);
    for (const auto& c : kPatches) p[c.at] = char(c.original);
    return p;
}
inline std::string patched(size_t changes = std::size(kPatches)) {
    std::string p = program();
    for (size_t i = 0; i < changes; ++i) p[kPatches[i].at] = char(kPatches[i].changed);
    return p;
}
inline std::string foreign() { std::string p = program(); p[0x40] ^= 1; return p; }

// What an installation holds, spelled as on the disc.
inline Files game() {
    return {{"IJWIN.EXE", program()}, {"mss32.dll", "sound library"}, {"prog.fnt", noise(300, 1)}, {"MISC.GOB", noise(150'000, 2)}, {"Objects.gob", noise(90'000, 3)},
        {"levels/1Beach/BEACH.GOB", noise(200'000, 4)}, {"levels/2Cliff/Cliff.gob", noise(5'000, 5)}, {"sound/GUN2.WAV", noise(900, 6)}, {"sound/aargh.wav", noise(1'100, 7)},
        {"VIDEOS/INTRO.SMK", noise(70'000, 8)}, {"VIDEOS/END1.SMK", noise(60'000, 9)}, {"SAVE/00000/SAVE.SAV", "sample save"}, {"SAVE/00000/00101.LVL", noise(700, 10)}};
}
inline std::map<int, std::string> music() { return {{2, noise(kFrame * 40, 20)}, {3, noise(kFrame * 30, 22)}}; }
inline Files with_music(Files f) { for (const auto& [n, pcm] : music()) f["music/track0" + std::to_string(n) + ".wav"] = wav(pcm); return f; }

inline Files disc(const Files& installed) {
    Files out{{"SETUP.EXE", "setup"}, {"AUTORUN.EXE", "autorun"}, {"data1.cab", "support files"}, {"DirectX/dsetup.dll", "directx"}, {"Drivers/x.exe", "driver"}};
    for (const auto& [path, content] : installed) {
        const bool data = path.ends_with(".gob") || path.ends_with(".GOB");
        if (path.starts_with("levels/") || path.starts_with("VIDEOS/") || path.starts_with("SAVE/")) out[path] = content;
        else out[(data || path.starts_with("sound/") ? "DATA/" : "PROGRAM/") + path] = content;
    }
    return out;
}

// ---- disc images -----------------------------------------------------------------------------------------------
// ISO 9660 with short upper-case names, and Joliet with the real ones.
inline std::string make_iso(const Files& files, const std::string& date, bool joliet = true) {
    std::map<std::string, std::vector<std::string>> tree{{"", {}}}; // folder -> files
    std::vector<std::string> folders{""};
    for (const auto& [path, content] : files) {
        const size_t slash = path.rfind('/');
        const std::string folder = slash == path.npos ? "" : path.substr(0, slash);
        for (size_t at = folder.find('/'); !folder.empty(); at = folder.find('/', at + 1)) {
            const std::string f = folder.substr(0, at);
            if (tree.try_emplace(f).second) folders.push_back(f);
            if (at == folder.npos) break;
        }
        tree[folder].push_back(path);
    }
    const int trees = joliet ? 2 : 1;
    size_t next = 20;
    std::map<std::string, size_t> folder_at[2], file_at;
    for (int t = 0; t < trees; ++t) for (const auto& f : folders) folder_at[t][f] = next++;
    for (const auto& [path, content] : files) { file_at[path] = next; next += content.size() / 2048 + 1; }
    std::string out(next * 2048, '\0');
    const auto record = [&](std::string name, size_t sector, size_t size, bool folder) {
        std::string r(33, '\0');
        patch(r, 2, sector, 4); patch(r, 10, size, 4); r[25] = folder ? 2 : 0; r[32] = char(name.size());
        r += name;
        if (r.size() % 2) r += '\0';
        r[0] = char(r.size());
        return r;
    };
    const auto base = [](const std::string& p) { return p.substr(p.rfind('/') + 1); };
    for (int t = 0; t < trees; ++t) {
        int serial = 0;
        const auto spelled = [&](const std::string& path, bool folder) {
            std::string n = base(path);
            if (t == 1) { std::string wide; for (const char c : n + (folder ? "" : ";1")) { wide += '\0'; wide += c; } return wide; }
            for (char& c : n) c = char(std::toupper(c));
            if (const size_t dot = n.find('.'); !folder && (dot > 8 || n.size() > 12)) n = n.substr(0, 5) + "~" + std::to_string(++serial) + n.substr(dot, 4);
            return n + (folder ? "" : ";1");
        };
        for (const auto& f : folders) {
            std::string d = record(std::string(1, '\0'), folder_at[t][f], 2048, true) + record("\1", folder_at[t][f.substr(0, f.rfind('/') == f.npos ? 0 : f.rfind('/'))], 2048, true);
            for (const auto& sub : folders) if (!sub.empty() && (sub.rfind('/') == sub.npos ? "" : sub.substr(0, sub.rfind('/'))) == f) d += record(spelled(sub, true), folder_at[t][sub], 2048, true);
            for (const auto& path : tree[f]) d += record(spelled(path, false), file_at[path], files.at(path).size(), false);
            if (d.size() > 2048) throw std::logic_error("fixture folder too large");
            out.replace(folder_at[t][f] * 2048, d.size(), d);
        }
        std::string v(2048, '\0');
        v[0] = t == 0 ? 1 : 2;
        v.replace(1, 5, "CD001");
        if (t == 1) v.replace(88, 3, "%/E");
        patch(v, 80, next, 4); patch(v, 128, 2048, 2);
        v.replace(156, 34, record(std::string(1, '\0'), folder_at[t][""], 2048, true));
        v.replace(813, 16, date);
        out.replace((16 + size_t(t)) * 2048, 2048, v);
    }
    const size_t end = (16 + size_t(trees)) * 2048;
    out[end] = char(255);
    out.replace(end + 1, 5, "CD001");
    for (const auto& [path, content] : files) out.replace(file_at[path] * 2048, content.size(), content);
    return out;
}

inline std::string raw_sectors(const std::string& iso) {
    std::string out;
    for (size_t i = 0; i < iso.size(); i += 2048) {
        out += std::string("\0\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\0", 12) + std::string("\0\2\0\1", 4) + iso.substr(i, 2048) + std::string(288, '\x55');
    }
    return out;
}
inline std::string msf(size_t frames) {
    return std::format("{:02}:{:02}:{:02}", frames / 75 / 60, frames / 75 % 60, frames % 75);
}

// ---- archives --------------------------------------------------------------------------------------------------
inline void make_archive(const fs::path& to, const Files& files, bool seven_zip = false) {
    fs::create_directories(to.parent_path());
    const auto old = ::uselocale(::newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr));
    ::archive* a = ::archive_write_new();
    seven_zip ? ::archive_write_set_format_7zip(a) : ::archive_write_set_format_zip(a);
    if (::archive_write_open_filename(a, to.c_str()) != ARCHIVE_OK) throw std::runtime_error("cannot write archive");
    for (const auto& [name, content] : files) {
        ::archive_entry* e = ::archive_entry_new();
        ::archive_entry_set_pathname_utf8(e, name.c_str());
        ::archive_entry_set_size(e, int64_t(content.size()));
        ::archive_entry_set_filetype(e, AE_IFREG);
        ::archive_entry_set_perm(e, 0644);
        ::archive_write_header(a, e);
        ::archive_write_data(a, content.data(), content.size());
        ::archive_entry_free(e);
    }
    ::archive_write_close(a);
    ::archive_write_free(a);
    ::freelocale(::uselocale(old));
}

// ---- RAR 4 -----------------------------------------------------------------------------------------------------
struct RarMember { std::string name, data, packed; /* empty: stored */ uint32_t size = 0; int flags = 0; };
inline std::string rar_block(int type, int flags, const std::string& fields, const std::string& data = {}) {
    std::string h;
    word(h, uint64_t(type), 1); word(h, uint64_t(flags), 2); word(h, 7 + fields.size(), 2);
    h += fields;
    std::string out;
    word(out, ::crc32(0, bytes(h).data(), uInt(h.size())) & 0xFFFF, 2);
    return out + h + data;
}
inline std::string make_rar(const std::vector<RarMember>& members, int archive_flags = 0) {
    std::string out = std::string("Rar!\x1A\x07\0", 7) + rar_block(0x73, archive_flags, std::string(6, '\0'));
    for (const auto& m : members) {
        const std::string& body = m.packed.empty() ? m.data : m.packed;
        std::string f;
        word(f, body.size(), 4); word(f, m.packed.empty() ? m.data.size() : m.size ? m.size : m.data.size(), 4); word(f, 2, 1);
        word(f, ::crc32(0, bytes(m.data).data(), uInt(m.data.size())), 4); word(f, 0, 4); word(f, 29, 1); word(f, m.packed.empty() ? 0x30 : 0x33, 1);
        word(f, m.name.size(), 2); word(f, 0x20, 4);
        out += rar_block(0x74, 0x8000 | m.flags, f + m.name, body);
    }
    return out + rar_block(0x7B, 0x4000, "");
}
// The simplest thing WinRAR's method can say: every byte in nine bits, and runs as a match with the byte before.
inline std::string rar_pack(const std::string& data) {
    std::string out;
    uint32_t have = 0, n = 0;
    const auto put_bits = [&](uint32_t v, int count) { for (int i = count; i-- > 0;) { have = have << 1 | (v >> i & 1); if (++n == 8) { out += char(have); have = n = 0; } } };
    const auto zeros = [&](uint32_t count) { put_bits(1, 1); put_bits(count - 11, 7); };
    put_bits(0, 2); // an LZ block with new tables
    for (int i = 0; i < 20; ++i) put_bits(i == 9 || i == 19, 4);
    for (int i = 0; i < 257; ++i) put_bits(0, 1);
    zeros(14); put_bits(0, 1); zeros(27); // 271: three bytes
    put_bits(0, 1); zeros(104);           // distance 1
    for (size_t i = 0; i < data.size();) {
        if (i > 0 && i + 3 <= data.size() && data[i] == data[i - 1] && data[i + 1] == data[i] && data[i + 2] == data[i]) { put_bits(257, 9); put_bits(0, 9); i += 3; }
        else put_bits(uint8_t(data[i++]), 9);
    }
    put_bits(256, 9); put_bits(1, 2);
    put_bits(0, 7);
    return out;
}

// ---- catalogue -------------------------------------------------------------------------------------------------
inline const std::string kDate = "2030010100000000";

// The catalogue of the synthetic game, as long as the object lives.
class Originals {
public:
    Originals() {
        const auto keep = [&](std::string s) -> std::string_view { return texts_.emplace_back(std::move(s)); };
        for (const auto& [path, content] : with_music(game())) {
            const Resource r = path == "IJWIN.EXE" ? Resource::Program : path.ends_with(".dll") ? Resource::Libraries : path.starts_with("levels/") ? Resource::Levels : path.starts_with("sound/") ? Resource::Sounds
                : path.starts_with("VIDEOS/") ? Resource::Films : path.starts_with("music/") ? Resource::Music : path.starts_with("SAVE/") ? Resource::Saves : Resource::GameData;
            files_.push_back({keep(path), r, content.size(), keep(detail::sha256_of(bytes(content)))});
        }
        catalogue_ = {"synthetic", "Synthetic game", "Nowhere", "English", keep(detail::sha256_of(bytes(program()))), kDate, files_, kPatches, starts_};
        detail::catalogue_override = &catalogue_;
    }
    ~Originals() { detail::catalogue_override = nullptr; }
    Originals(const Originals&) = delete;
    Originals& operator=(const Originals&) = delete;
    // Where the music lies in an image of the whole disc.
    void set_track_starts(std::vector<uint32_t> v) { starts_ = std::move(v); catalogue_.track_starts = starts_; }
private:
    std::deque<std::string> texts_;
    std::vector<detail::KnownFile> files_;
    std::vector<uint32_t> starts_{0};
    detail::Catalogue catalogue_;
};
} // namespace fixture
