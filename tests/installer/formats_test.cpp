// Readers for names, CUE sheets, sectors, ISO 9660 and RAR 4.
#include <gtest/gtest.h>
#include <random>
#include "fixtures.h"

using namespace fixture;
using namespace ijh::installer::detail;

namespace {
class Memory final : public ByteSource {
public:
    explicit Memory(std::string d) : data(std::move(d)) {}
    uint64_t size() const override { return data.size(); }
    void read(uint64_t at, void* to, size_t n) const override {
        if (at > data.size() || n > data.size() - at) throw Failure(Error::InvalidData, "end");
        std::copy_n(data.data() + at, n, static_cast<char*>(to));
    }
    std::string data;
};
Source memory(std::string s) { return std::make_shared<Memory>(std::move(s)); }
std::string text(const ByteSource& s) { const auto v = read_all(s, 1u << 30); return {v.begin(), v.end()}; }
Error error_of(const std::function<void()>& f) {
    try { f(); } catch (const Failure& e) { return e.code; }
    return Error::None;
}
std::string unpack(const std::string& rar, size_t index = 0) {
    RarArchive a(memory(rar));
    std::string out;
    a.extract(index, [&](std::span<const uint8_t> d) { out.append(d.begin(), d.end()); });
    return out;
}
} // namespace

TEST(InstallerNames, OnlyPlainRelativePathsAreSafe) {
    for (const char* good : {"a", "levels/1Beach/BEACH.GOB", "Żółć/ěšč/ığş/Straße/Игра.gob", "a b/c..d", "..a"}) EXPECT_TRUE(is_safe_relative(good)) << good;
    for (const char* bad : {"", "/a", "../a", "a/../b", "a/..", "C:/a", "a\\b", "a//b", "a/", "./a", "a\nb", "a:b", "\xff\xfe"}) EXPECT_FALSE(is_safe_relative(bad)) << bad;
    EXPECT_FALSE(is_safe_relative(std::string(256, 'x')));
}

TEST(InstallerNames, TrackFiles) {
    const auto redump = parse_track_name("Iron John Hawk (USA) (Track 02).bin");
    ASSERT_TRUE(redump);
    EXPECT_EQ(redump->number, 2);
    EXPECT_EQ(redump->prefix, "iron john hawk (usa)");
    EXPECT_EQ(parse_track_name("TRACK10.WAV")->number, 10);
    EXPECT_FALSE(parse_track_name("soundtrack.wav"));
    EXPECT_FALSE(parse_track_name("track02.txt"));
    EXPECT_FALSE(parse_track_name("track 123.bin"));
}

TEST(InstallerCue, OneFilePerTrack) {
    const CueSheet cue = parse_cue("\xEF\xBB\xBF" "FILE \"a (Track 1).bin\" BINARY\r\n  TRACK 01 MODE1/2352\r\n    INDEX 01 00:00:00\r\nFILE \"a (Track 2).bin\" BINARY\r\n  TRACK 02 AUDIO\r\n    INDEX 00 00:00:00\r\n    INDEX 01 00:02:00\r\n");
    ASSERT_EQ(cue.tracks.size(), 2u);
    EXPECT_EQ(cue.files[1].name, "a (Track 2).bin");
    const Extent e = track_extent(cue, 1, 200 * kFrame + 7);
    EXPECT_EQ(e.at, 150 * kFrame) << "the pregap is not part of the track";
    EXPECT_EQ(e.count, 50 * kFrame) << "whole frames only";
}

TEST(InstallerCue, OneFileWithMixedSectorSizes) {
    const CueSheet cue = parse_cue("FILE my game.bin BINARY\nTRACK 1 MODE1/2048\nINDEX 1 0:0:0\nTRACK 2 AUDIO\nINDEX 0 0:4:0\nINDEX 1 0:6:0\nTRACK 3 AUDIO\nINDEX 1 0:8:0\n");
    EXPECT_EQ(cue.files[0].name, "my game.bin");
    const uint64_t size = 300 * 2048 + 400 * kFrame;
    EXPECT_EQ(track_extent(cue, 0, size).count, 300u * 2048);
    EXPECT_EQ(track_extent(cue, 1, size).at, 300 * 2048 + 150 * kFrame);
    EXPECT_EQ(track_extent(cue, 1, size).count, 150 * kFrame);
    EXPECT_EQ(track_extent(cue, 2, size).count, 100 * kFrame);
}

TEST(InstallerCue, DamagedSheetsAreRefused) {
    for (const char* bad : {"", "hello", "TRACK 01 AUDIO\nINDEX 01 00:00:00", "FILE a BINARY\nTRACK 01 AUDIO", "FILE a BINARY\nTRACK 01 AUDIO\nINDEX 01 0:99:0", "FILE a BINARY\nTRACK 02 AUDIO\nINDEX 01 0:0:0\nTRACK 01 AUDIO\nINDEX 01 0:1:0"})
        EXPECT_EQ(error_of([&] { parse_cue(bad); }), Error::InvalidData) << bad;
    const CueSheet late = parse_cue("FILE a BINARY\nTRACK 01 AUDIO\nINDEX 01 10:00:00");
    EXPECT_EQ(error_of([&] { track_extent(late, 0, 1000); }), Error::InvalidData);
}

TEST(InstallerIso, EverySectorFormatIsFoundByContent) {
    const Files files{{"videos/long film name.smk", noise(5000, 1)}, {"a.txt", "text"}};
    const std::string iso = make_iso(files, kDate);
    EXPECT_EQ(detect_sectors(*memory(iso)), (SectorLayout{2048, 0}));
    const auto raw = memory(raw_sectors(iso));
    EXPECT_EQ(detect_sectors(*raw), (SectorLayout{2352, 16}));
    EXPECT_FALSE(detect_sectors(*memory(noise(200'000, 5))));
    const Source data = user_data(raw, *detect_sectors(*raw));
    EXPECT_EQ(read_volume(*data).date, kDate);
    EXPECT_EQ(read_volume(*data).sectors, iso.size() / 2048);
    const auto tree = open_iso(data);
    ASSERT_EQ(tree->files.size(), 2u);
    const auto* film = tree->find("VIDEOS/Long Film Name.SMK");
    ASSERT_TRUE(film);
    EXPECT_EQ(film->path, "videos/long film name.smk") << "the Joliet name, not the cut one";
    EXPECT_EQ(text(*tree->open(*film)), files.at("videos/long film name.smk"));
}

TEST(InstallerIso, WithoutJoliet) {
    const auto tree = open_iso(memory(make_iso({{"MISC.GOB", "x"}, {"VIDEOS/INTRO.SMK", "film"}}, kDate, false)));
    ASSERT_TRUE(tree->find("videos/intro.smk"));
}

TEST(InstallerIso, FilesBehindTheEndAreAnError) {
    std::string iso = make_iso({{"a.txt", "text"}, {"z.bin", noise(100'000, 1)}}, kDate);
    iso.resize(iso.size() - 60'000);
    const auto tree = open_iso(memory(iso));
    EXPECT_EQ(error_of([&] { tree->open(*tree->find("z.bin")); }), Error::InvalidData);
    EXPECT_NO_THROW(tree->open(*tree->find("a.txt")));
}

TEST(InstallerAudio, WavFilesOfTheCdFormatOnly) {
    const std::string pcm = noise(kFrame, 3);
    EXPECT_EQ(text(**wav_pcm(memory(wav(pcm)))), pcm);
    std::string mono = wav(pcm);
    mono[22] = 1;
    EXPECT_FALSE(wav_pcm(memory(mono)));
    EXPECT_FALSE(wav_pcm(memory(pcm)));
}

TEST(InstallerIso, NamesCannotLeaveTheDisc) {
    for (const auto& [plain, evil] : {std::pair("SAFEXXA.TXT", "../../A.TXT"), std::pair("SAFE_A.TXT", "/etc_A.TXT")}) {
        std::string iso = make_iso({{plain, "text"}}, kDate, false);
        const size_t at = iso.find(plain);
        ASSERT_NE(at, iso.npos);
        iso.replace(at, std::string(evil).size(), evil);
        EXPECT_EQ(error_of([&] { open_iso(memory(iso)); }), Error::InvalidData) << evil;
    }
}

TEST(InstallerRar, StoredAndPackedFiles) {
    const std::string a = noise(5000, 1), b = "abc" + std::string(70'000, 'x') + noise(3000, 2);
    const std::string rar = make_rar({{"dir\\stored.bin", a, {}}, {"packed.bin", b, rar_pack(b)}});
    const RarArchive archive(memory(rar));
    ASSERT_EQ(archive.files().size(), 2u);
    EXPECT_EQ(archive.files()[0].name, "dir\\stored.bin");
    EXPECT_EQ(archive.files()[1].size, b.size());
    EXPECT_EQ(unpack(rar, 0), a);
    EXPECT_EQ(unpack(rar, 1), b);
}

TEST(InstallerRar, SolidFilesInAnyOrder) {
    const std::string a = noise(4000, 1), b = noise(4000, 2), c = noise(4000, 3);
    const std::string rar = make_rar({{"a", a, rar_pack(a)}, {"b", b, rar_pack(b), 0, 0x10}, {"c", c, rar_pack(c), 0, 0x10}}, 8);
    RarArchive archive(memory(rar));
    for (const size_t i : {2u, 0u, 1u, 2u, 1u}) {
        std::string out;
        archive.extract(i, [&](std::span<const uint8_t> d) { out.append(d.begin(), d.end()); });
        EXPECT_EQ(out, i == 0 ? a : i == 1 ? b : c);
    }
}

TEST(InstallerRar, DamageIsNoticed) {
    const std::string a = noise(4000, 1), good = make_rar({{"a", a, rar_pack(a)}});
    std::string flipped = good;
    flipped[good.size() / 2] ^= 4;
    EXPECT_EQ(error_of([&] { unpack(flipped); }), Error::InvalidData);
    EXPECT_EQ(error_of([&] { unpack(good.substr(0, good.size() / 2)); }), Error::InvalidData);
    EXPECT_EQ(error_of([&] { unpack(make_rar({{"a", a, {}}}, 0x80)); }), Error::InvalidData) << "a password";
    EXPECT_EQ(error_of([&] { unpack(make_rar({{"a", a, {}}}, 1)); }), Error::MissingCompanion) << "one part of several";
}

// Media are untrusted: whatever the bytes are, the readers end with a result or a Failure, inside their bounds.
TEST(InstallerUntrusted, RandomDamageNeverEscapes) {
    const std::string iso = make_iso({{"DATA/MISC.GOB", "x"}, {"VIDEOS/INTRO.SMK", "y"}, {"levels/1Beach/a.gob", "z"}}, kDate);
    const std::string text_data = noise(3000, 1), rar = make_rar({{"a", text_data, rar_pack(text_data)}, {"b", text_data, {}}});
    std::mt19937 random(12345);
    const auto damage = [&](std::string d, size_t from, size_t to) {
        for (int k = 1 + int(random() % 4); k > 0; --k) d[from + random() % (to - from)] = random() % 3 ? char(random()) : char(0xff);
        return d;
    };
    for (int i = 0; i < 3000; ++i) {
        try {
            const auto tree = open_iso(memory(damage(iso, 16 * 2048, 29 * 2048)));
            for (const auto& f : tree->files) { ASSERT_TRUE(is_safe_relative(f.path)); text(*tree->open(f)); }
        } catch (const Failure&) {}
        try { unpack(damage(rar, 7, rar.size())); } catch (const Failure&) {}
    }
    // Noise as packed data: tables, filters, and the PPM model with little memory, so that it also runs full.
    for (int i = 0; i < 400; ++i) {
        std::string packed(20'000, '\0');
        for (char& c : packed) c = char(random());
        if (i % 4) { packed[0] = char(0xA0 | (2 + random() % 30)); packed[1] = char(random() % 2); }
        try { unpack(make_rar({{"a", {}, packed, 50'000'000}})); } catch (const Failure&) {}
    }
}
