#pragma once
// Writes tiny Smacker films: every 4x4 block is one of three plain colours or stays as it was, the sound is plain PCM.
// The layout follows the public descriptions of the format (multimedia.cx); nothing comes from the game.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ijh::test {
struct SmackerFilm {
    static constexpr int width = 32, height = 16, blocks = width / 4 * (height / 4), rate = 22050, channels = 2;
    enum Cell : uint8_t { Keep, One, Two, High };                     // palette entries 1, 2 and 200
    using Color = std::array<uint8_t, 3>;                             // 0 to 63 each
    using Palette = std::array<Color, 4>;                             // entries 0, 1, 2 and 200
    struct Frame { std::array<Cell, blocks> cells{}; std::optional<Palette> palette; std::vector<int16_t> sound; };

    int32_t speed = 100;                                              // ms a picture; negative: hundredths of that
    bool sound = false;
    std::vector<Frame> frames;

    Frame& add(Cell all, std::optional<Palette> palette = {}) { Frame f; f.cells.fill(all); f.palette = palette; return frames.emplace_back(f); }
    static uint8_t level(int six_bits) { return uint8_t(six_bits * 65 >> 4); }

    std::string bytes() const {
        std::string sizes, flags, data;
        for (const Frame& f : frames) {
            std::string one;
            if (f.palette) one += packed(*f.palette);
            if (sound) {
                std::string pcm;
                for (const int16_t v : f.sound) pcm += word(uint16_t(v));
                one += dword(uint32_t(pcm.size()) + 4) + pcm;
            }
            Bits b;
            for (const Cell c : f.cells) { b.put(c >> 1, 1); b.put(c & 1, 1); } // the way down the tree below
            one += b.done();
            one.resize((one.size() + 3) & ~size_t(3));
            sizes += dword(uint32_t(one.size()));
            flags += char((f.palette ? 1 : 0) | (sound ? 2 : 0));
            data += one;
        }
        const std::string trees = tree();
        std::string head = "SMK2" + dword(width) + dword(height) + dword(uint32_t(frames.size())) + dword(uint32_t(speed)) + dword(0);
        for (int i = 0; i < 7; ++i) head += dword(i == 0 && sound ? 1 << 16 : 0);
        head += dword(uint32_t(trees.size())) + dword(16) + dword(16) + dword(16) + dword(64);
        for (int i = 0; i < 7; ++i) head += dword(i == 0 && sound ? 0x70000000u | rate : 0); // present, 16 bit, stereo
        return head + dword(0) + sizes + flags + trees + data;
    }

private:
    struct Bits { // lowest bit first
        std::string out;
        int used = 8;
        void put(uint32_t v, int n) { for (int i = 0; i < n; ++i) { if (used == 8) { out += '\0'; used = 0; } out.back() = char(uint8_t(out.back()) | (v >> i & 1) << used++); } }
        std::string done() const { return out; }
    };
    static std::string word(uint16_t v) { return {char(v), char(v >> 8)}; }
    static std::string dword(uint32_t v) { return word(uint16_t(v)) + word(uint16_t(v >> 16)); }
    static std::string packed(const Palette& p) {
        const auto color = [](const Color& c) { return std::string{char(c[0]), char(c[1]), char(c[2])}; };
        std::string s = '\0' + color(p[0]) + color(p[1]) + color(p[2]) + char(0x80 | 127) + char(0x80 | 68) + color(p[3]) + char(0x80 | 54); // skips 128, 69 and 55 entries
        s.resize((s.size() + 3) & ~size_t(3));
        s[0] = char(s.size() / 4);
        return s;
    }
    static std::string tree() {
        Bits b;
        b.put(0, 3);                                                  // no trees for two-coloured and full blocks
        b.put(1, 1);
        const auto leaf = [&](uint32_t v) { b.put(0, 1); b.put(v, 8); };
        b.put(1, 1); b.put(1, 1); leaf(2); leaf(3); b.put(0, 1);      // low byte of a block type: 2 keeps, 3 fills one block
        b.put(1, 1); b.put(1, 1); b.put(1, 1); leaf(0); leaf(1); b.put(1, 1); leaf(2); leaf(200); b.put(0, 1); // high byte: the colour
        for (const uint32_t escape : {0xfff0u, 0xfff1u, 0xfff2u}) b.put(escape, 16);
        b.put(1, 1);
        for (uint32_t c = 0; c < 4; ++c) {
            if (c % 2 == 0) b.put(1, 1);
            b.put(0, 1); b.put(c != Keep, 1); b.put(c >> 1, 1); b.put(c & 1, 1);
        }
        b.put(0, 1);
        return b.done() + std::string(8, '\0');
    }
};
} // namespace ijh::test
