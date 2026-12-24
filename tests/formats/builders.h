#pragma once
#include "formats/save.h"
#include "formats/resources.h"
#include <algorithm>
#include <gtest/gtest.h>

// Small files in the game's formats, made up for the tests.
namespace build {
using ijh::formats::Bytes;

struct Writer {
    std::vector<uint8_t> data;
    template <class T> Writer& put(T value) {
        const auto* raw = reinterpret_cast<const uint8_t*>(&value);
        data.insert(data.end(), raw, raw + sizeof value);
        return *this;
    }
    Writer& u8(int v) { return put(static_cast<uint8_t>(v)); }
    Writer& u16(int v) { return put(static_cast<uint16_t>(v)); }
    Writer& u32(uint32_t v) { return put(v); }
    Writer& text(std::string_view s) { data.insert(data.end(), s.begin(), s.end()); return *this; }
    Writer& padded(std::string_view s, size_t size) { text(s); return zeros(size - s.size()); }
    Writer& zeros(size_t count) { data.insert(data.end(), count, 0); return *this; }
    Writer& bytes(const std::vector<uint8_t>& more) { data.insert(data.end(), more.begin(), more.end()); return *this; }
    template <class T> void patch(size_t at, T value) { std::memcpy(&data[at], &value, sizeof value); }
};

struct GobFile { std::string name; std::vector<uint8_t> data; };
inline std::vector<uint8_t> gob(const std::vector<GobFile>& files) {
    Writer w;
    w.text("AGOB").u32(1).zeros(8).put<uint64_t>(0);
    std::vector<uint64_t> offsets;
    for (const auto& file : files) { offsets.push_back(w.data.size()); w.bytes(file.data); }
    w.patch<uint64_t>(16, w.data.size());
    w.put<uint64_t>(16 + files.size() * 0x120).put<uint64_t>(files.size());
    for (size_t i = 0; i < files.size(); ++i)
        w.u32(0).put(offsets[i]).put<uint64_t>(files[i].data.size()).put<uint64_t>(files[i].data.size()).padded(files[i].name, 260);
    return w.data;
}

// Pixels are given in file order: the bottom row first.
inline std::vector<uint8_t> tga(int width, int height, const std::vector<uint16_t>& pixels) {
    Writer w;
    w.zeros(2).u8(2).zeros(9).u16(width).u16(height).u8(16).u8(0);
    for (const auto p : pixels) w.u16(p);
    return w.data;
}

inline Writer picture(int coding, int width, int height, int origin_x, int origin_y, const std::vector<uint8_t>& data) {
    Writer w;
    w.u32(static_cast<uint32_t>(coding)).u32(static_cast<uint32_t>(width)).u32(static_cast<uint32_t>(height)).put<int32_t>(origin_x).put<int32_t>(origin_y);
    w.zeros(12).u32(static_cast<uint32_t>(data.size())).bytes(data);
    return w;
}
inline void chunk(Writer& w, std::string_view tag, const std::vector<uint8_t>& data) { w.text(tag).u32(static_cast<uint32_t>(data.size())).bytes(data); }

// Two directions of one frame: a 3x2 picture with a hole, shown plain and mirrored, a sound, a body, a point and a shadow.
inline std::vector<uint8_t> gav(int stored_directions = 2) {
    Writer w;
    w.text("GAVF").u32(0).u32(5).u16(stored_directions).u16(1);
    const int frames = stored_directions == 16 ? 16 : stored_directions;
    for (int i = 0; i < frames; ++i) {
        chunk(w, "FRAM", Writer{}.u16(4).u16(i + 1).u16(-2).u16(0).data);
        chunk(w, "FREL", Writer{}.u8(1).u16(i % 2 ? 2 : 0).u16(1).u16(-1).u16(0).zeros(9).data);
        chunk(w, "FREL", Writer{}.u8(2).zeros(4).padded("bang.wav  ", 13).data);
        chunk(w, "FREL", Writer{}.u8(3).u16(20).u16(90).zeros(13).data);
        chunk(w, "FREL", Writer{}.u8(4).u16(7).u16(-5).u16(6).u16(40).zeros(9).data);
    }
    Writer palette;
    palette.u16(0x7c00).u16(0x03e0).u16(0x001f).zeros(506);
    chunk(w, "PALT", palette.data);
    w.text("GRPH").u32(0).u16(1);
    // Row 1: colours 0 1 2. Row 2: one skipped, then colours 1 1; the second run belongs to region 3.
    chunk(w, "GRHD", picture(6, 3, 2, 1, 1, {2, 3, 0, 1, 2, 0, 1, 3 << 2 | 2, 2, 1, 1}).data);
    w.text("SADW").u32(0).u16(frames);
    for (int i = 0; i < frames; ++i) w.u16(0).u16(0).u16(0).u16(0);
    w.text("GRPH").u32(0).u16(1);
    chunk(w, "GRHD", picture(5, 4, 1, 2, 0, {1, 2, 1, 0}).data);
    w.patch<uint32_t>(4, static_cast<uint32_t>(w.data.size()));
    return w.data;
}

inline std::vector<uint8_t> yaf() {
    Writer w;
    w.u8(2);
    for (int i = 0; i < 128; ++i) w.u8(i == 'A' ? 3 : 1).u16(i == 'A' ? 1 : 0);
    w.u16(4);
    for (int p : {0, 1, 0, 1, 0, 1, 1, 0}) w.u16(p);
    return w.data;
}

struct AreaSpec { int id = 0; bool trigger = false, light = false, mask = false; };
// Every area is the square 10,20 to 30,40 with heights from 5 to 50; masks are 3x1 at 100,200.
inline std::vector<uint8_t> arm(const std::vector<AreaSpec>& areas) {
    Writer w;
    w.u32(7).u32(0).u32(static_cast<uint32_t>(areas.size())).u32(2).zeros(16);
    for (const auto& a : areas) {
        Writer r;
        r.u16(10).u16(20).u16(30).u16(40).u16(5).u16(50).u8(4);
        for (int v : {10, 20, 30, 20, 30, 40, 10, 40}) r.u16(v);
        r.zeros(0x85 - r.data.size());
        r.u16(a.id).u32(a.trigger).u32(a.light).u8(10).u8(20).u8(30);
        r.zeros(0x9f - r.data.size());
        r.u8(a.mask).u16(100).u16(200).u16(103).u16(201).u16(a.mask ? 5 : 0).u16(a.mask ? 2 : 0);
        r.zeros(0x1b0 - r.data.size());
        w.bytes(r.data);
        if (a.mask && !a.light) w.u16(0).u16(3).u8(1).u8(1).u8(1).u8(0).u8(2);
    }
    for (int i = 0; i < 2; ++i) {
        w.u16(i * 10).u16(20).u16(30).u16(1).u16(1 - i);
        for (int n = 0; n < 7; ++n) w.u16(0xffff);
    }
    return w.data;
}

// The compiled form of a level; the calls follow the keywords of the text form.
struct Tokens : Writer {
    Tokens() { u32(0xfefefefe).u32(2); }
    Tokens& word(int index) { u16(0xfed1).put<int32_t>(index); return *this; }
    Tokens& number(int v) { u16(0xfed5).put<int32_t>(v); return *this; }
    Tokens& numbers(std::initializer_list<int> list) { for (int v : list) number(v); return *this; }
    Tokens& maybe(std::optional<int> v) { u16(0xfed4).u32(v.has_value()); if (v) put<int32_t>(*v); return *this; }
    Tokens& real(float v) { u16(0xfed7).put(v); return *this; }
    Tokens& truth(bool v) { u16(0xfed9).u32(v); return *this; }
    Tokens& string(std::string_view s) { u16(0xfed3).u32(static_cast<uint32_t>(s.size() + 1)).text(s).u8(0); return *this; }
};
// The same level as level_text.
inline std::vector<uint8_t> level_y() {
    Tokens t;
    t.word(0).number(101).word(1).string("a\\b.tga").maybe(25).maybe(305).word(3).real(1.5f).word(4).number(30);
    t.word(7).string("x.arm").word(8).string("y.arm").number(-640).number(8).word(23).number(4).word(24).real(0.5f);
    t.word(5).number(0).number(2);
    t.padded("T0.TGA", 64).padded("T1.TGA", 64);
    t.word(6).word(9).number(0).word(10).number(64).word(11).number(40).word(12).number(2).word(13).number(2);
    t.word(9).numbers({1, 0}).word(9).numbers({2, 1}).word(14);
    t.word(15).word(16).word(17).word(18);
    t.word(22).string("p.scr").word(27).numbers({3, 10, 20, 30}).real(1).real(0.5f).real(0).number(500);
    t.word(19).number(7).word(2).string("m.scr").word(1).truth(true).word(3).numbers({2, 5}).word(4).numbers({3, 6}).word(7).number(4).word(8).number(-3);
    t.word(9).number(0).string("m.gav").word(13).numbers({-1, -1, 1, -1, 0}).word(14).numbers({2, 0, 0, 1, 3}).word(12);
    t.word(10).number(1).number(0).word(12).word(11).numbers({2, 0, 4, 2}).word(12).word(15).numbers({20001, 9}).word(0);
    t.word(20).maybe(5).word(16).number(7).word(18).number(100).word(19).number(200).word(20).number(-10).word(21).number(3).word(9).number(1);
    t.word(22).real(2).word(23).number(1).word(24).number(0).word(25).real(1).word(15).numbers({22030, 1}).word(17);
    t.word(20).maybe({}).word(16).number(7).word(17).word(-1);
    return t.data;
}
inline constexpr std::string_view level_text = R"(
; comment
#include defs.txt
#define START -1
id 101
LoadScreen "a\b.tga" 25 305   // the bar
GRAVITY 1.5
STEPUP 30
AREAMASK x.arm
AREAMASKOFS y.arm -640 8
CDTRACK TRACK
RED .5
TILES 0 2
  t0.tga
  "T1.TGA"
ENDTILES
MAP 0
TILEW 64 TILEH 40
WIDTH 2
HEIGHT 2
MAP 1 0
MAP 2 1
ENDMAP
BACKDROP HOR VER ENDBACKDROP
SCRIPT p.scr
POINTLIGHT 3 10 20 30 1 0.5 0 500
HANDLE MONSTER
  SCRIPT m.scr
  PERSISTENT TRUE
  EVENTLOCAL 2 5
  EVENTGLOBAL 3 6
  SHADOWX 4
  SHADOWY -3
  ACTION 0 m.gav
    DBRANCH -1 START 1 -1 0
    BRANCH 2 0 0 1 3
  ENDACTION
  RACTION 1 0 ENDACTION
  SACTION 2 0 4 2 ENDACTION
  INIT 20001 9
ENDHANDLE
OBJECT 5 HANDLE MONSTER
  X 100 Y 200 Z -10 DIR 3 ACTION 1 FRAME 2 DESTACTION 1 PBMAGNET 0 RED 1 INIT 22030 1
ENDOBJECT
OBJECT
  HANDLE MONSTER
ENDOBJECT
)";
inline std::optional<std::string> level_include(std::string_view path) {
    return path == "defs.txt" ? std::optional<std::string>("#define TRACK 4\n#define monster 7") : std::nullopt;
}

inline std::vector<uint8_t> script_x(const ijh::formats::ScriptModule& module) {
    Writer w;
    for (const auto& text : module.strings) {
        if (text) w.u32(static_cast<uint32_t>(text->size())).text(*text);
        else w.u32(0xffffffff);
    }
    for (int i = 0; i < 64; ++i) {
        const auto found = module.procedures.find(i);
        w.u32(found != module.procedures.end());
        if (found == module.procedures.end()) continue;
        w.u32(static_cast<uint32_t>(found->second.size()));
        for (const auto word : found->second) w.u16(word);
    }
    return w.data;
}

// The state of a level with a map of 2x1 tiles, the hero, one area of each kind, a point light and two path points.
inline std::vector<uint8_t> level_state() {
    Writer w;
    w.u16(101).put(2.0).u16(25).u16(1);
    w.u16(0).u16(64).u16(40).u16(2).u16(1).u16(1).u8(2).u32(0).u32(128).u32(0).u32(1).u32(2);
    w.u32(4).u8(255).u8(128).u8(0).put<int32_t>(-5).put<int32_t>(7).u16(1).u16(0);
    w.u16(0x4f42).u16(1);
    w.u16(0).u32(0).put(100.5).put(200.0).put(30.0).put(1.0).put(-1.0).put(0.5).zeros(0x36 - 24).u16(20).u16(90).zeros(12).u16(0).u32(0).u16(12).u8(6);
    w.put(3.5).zeros(9 + 0x50);
    for (int i = 0; i < 100; ++i) w.u16(i == 9 ? 77 : -1);
    w.u16(0xffff).u16(1).u16(1).u16(2).u16(3).zeros(39);
    const auto area = [&](int index, int trigger) {
        w.u16(index).u32(1).u16(48).u16(1).u16(2).u16(3).u16(4).u16(5).u16(6).u32(static_cast<uint32_t>(trigger)).u8(1).u16(1).u16(2).zeros(18);
    };
    w.u16(2);
    area(0, 0);
    w.u8(1).u16(0).u16(0).u16(3).u16(0).u16(2).u16(1).u16(0).u8(1).u8(2);
    area(4, 1);
    w.u8(0);
    w.u16(1);
    area(0, 0);
    w.u8(1).u8(2).u8(3);
    w.u16(1).u16(3).u16(10).u16(20).u16(30).u8(255).u8(0).u8(51).u16(400);
    w.u32(1).u16(1).u16(2).u16(3).u16(0).zeros(16);
    for (int i = 0; i < 500; ++i) w.u16(i);
    const auto free_from = [&](int first, int count) { for (int i = first; i < count; ++i) w.u16(i); w.u16(0xffff); };
    free_from(1, 256);
    w.u16(0).u16(5).text("a.tga");
    free_from(0, 256);
    free_from(1, 8);
    w.u16(0).u32(640).u32(400);
    return w.data;
}
inline std::vector<uint8_t> saved_game() {
    Writer w;
    w.u16(4).text("Name");
    for (int i = 0; i < 80 * 80; ++i) w.u16(i == 0 ? 0xf800 : 0);
    w.u16(16).text("A\\LEVEL\\TEST.TXT").bytes(level_state());
    return w.data;
}
} // namespace build
