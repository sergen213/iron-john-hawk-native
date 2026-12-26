// Import, supplement, repair and management, on synthetic media.
#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <gtest/gtest.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include "core/config.h"
#include "fixtures.h"
#include "installer/cli.h"

using namespace fixture;

namespace {
bool lacks(const std::vector<MissingResource>& all, Resource r, bool placeholder = false) {
    return std::ranges::any_of(all, [&](const MissingResource& m) { return m.resource == r && m.placeholder == placeholder; });
}

class Installer : public testing::Test {
protected:
    void SetUp() override {
        // Spaces and every alphabet the specification names.
        std::string t = (fs::temp_directory_path() / "ijh Żółć ěšč ığşİ Straße Игра XXXXXX").string();
        ASSERT_NE(::mkdtemp(t.data()), nullptr);
        dir = t;
        ::setenv("HOME", (dir / "home").c_str(), 1);
        ::setenv("XDG_DATA_HOME", (dir / "home/data").c_str(), 1);
        ::setenv("XDG_CONFIG_HOME", (dir / "home/config").c_str(), 1);
        ::setenv("XDG_STATE_HOME", (dir / "home/state").c_str(), 1);
        paths = Paths::from_environment();
    }
    void TearDown() override {
        detail::free_bytes_override = {};
        std::error_code ec;
        for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
            if (it->is_directory() && !it->is_symlink()) fs::permissions(it->path(), fs::perms::owner_all, fs::perm_options::add, ec);
        fs::remove_all(dir);
    }

    static std::string iso(const Files& f = game()) { return make_iso(disc(f), kDate); }
    // One file per track like the real dumps, with the pregap of track 2 in its file.
    fs::path write_disc(const fs::path& at) {
        put(at / "Game (Track 1).bin", raw_sectors(iso()));
        put(at / "Game (Track 2).bin", std::string(150 * kFrame, '\0') + music().at(2));
        put(at / "Game (Track 3).bin", music().at(3));
        put(at / "Game.cue", "FILE \"Game (Track 1).bin\" BINARY\r\n  TRACK 01 MODE1/2352\r\n    INDEX 01 00:00:00\r\n"
                             "FILE \"Game (Track 2).bin\" BINARY\r\n  TRACK 02 AUDIO\r\n    INDEX 00 00:00:00\r\n    INDEX 01 00:02:00\r\n"
                             "FILE \"Game (Track 3).bin\" BINARY\r\n  TRACK 03 AUDIO\r\n    INDEX 01 00:00:00\r\n");
        return at / "Game.cue";
    }
    // All tracks in one file like the user's dump; returns the starts of the audio tracks and the end.
    std::vector<uint32_t> write_whole(const fs::path& bin) {
        const std::string data = raw_sectors(iso());
        put(bin, data + music().at(2) + music().at(3));
        const auto a = uint32_t(data.size() / kFrame), b = a + uint32_t(music().at(2).size() / kFrame);
        return {a, b, b + uint32_t(music().at(3).size() / kFrame)};
    }
    // What the RIP version looks like: patched program, emptied films, no music, foreign tools, lower-case names.
    static Files rip() {
        Files f = game();
        f.erase("IJWIN.EXE");
        f["ijwin.exe"] = patched();
        f["VIDEOS/END1.SMK"] = "stand-in";
        f["VIDEOS/INTRO.SMK"].resize(9000);
        f["ATM.DLL"] = "tool";
        f["CLASS.NFO"] = "text";
        f["IronJohn.INI"] = "[Paths]\r\nCDDPath=.\\\r\n";
        return f;
    }
    static Files rip_imported() {
        Files f = game();
        f["VIDEOS/END1.SMK"] = "stand-in";
        f["VIDEOS/INTRO.SMK"].resize(9000);
        return f;
    }
    static void write_folder(const fs::path& at, const Files& files) { for (const auto& [name, content] : files) put(at / name, content); }

    Result import(const fs::path& media, std::vector<fs::path> supplements = {}, bool replace = false, const ProgressFn& progress = {}) {
        return import_media(paths, {media, {}, std::move(supplements), replace}, progress, cancel);
    }
    static Files content(const fs::path& at) {
        Files out;
        for (const auto& e : fs::recursive_directory_iterator(at))
            if (e.is_regular_file() && e.path().filename() != "manifest.json") out[e.path().lexically_relative(at).string()] = get(e.path());
        return out;
    }
    static size_t count(const fs::path& p) { std::error_code ec; return size_t(std::distance(fs::directory_iterator(p, ec), {})); }
    static int cli(std::vector<std::string> args) {
        testing::internal::CaptureStdout();
        testing::internal::CaptureStderr();
        const int code = run_cli(args).value_or(-1);
        testing::internal::GetCapturedStdout();
        testing::internal::GetCapturedStderr();
        return code;
    }

    Originals originals;
    fs::path dir;
    Paths paths;
    std::atomic<bool> cancel{false};
};
} // namespace

// ---- detection and import of every kind of medium ----------------------------------------------------------------
TEST_F(Installer, CueWithOneFilePerTrack) {
    const fs::path cue = write_disc(dir / "dump");
    const MediaInfo info = inspect(cue);
    EXPECT_EQ(info.code, Error::None) << info.error;
    EXPECT_EQ(info.kind, MediaKind::CueSheet);
    EXPECT_EQ(info.edition, "synthetic");
    EXPECT_EQ(info.program, Program::Runnable);
    EXPECT_EQ(info.audio_tracks, 2);
    EXPECT_TRUE(info.missing.empty());

    const Result r = import(cue);
    ASSERT_TRUE(r) << r.message;
    EXPECT_EQ(r.installation->game_dir, fs::canonical(paths.installs()) / "synthetic");
    EXPECT_TRUE(r.installation->version.supported);
    EXPECT_TRUE(r.installation->missing.empty());
    EXPECT_EQ(content(r.installation->game_dir), with_music(game())) << "flat, spelled as on the disc, without setup, drivers and settings";
    EXPECT_TRUE(validate(r.installation->game_dir, true).complete);
}

TEST_F(Installer, WholeDiscInOneFile) {
    const auto starts = write_whole(dir / "one.BIN");
    const std::string sheet = "FILE \"C:\\Rips\\ONE.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\nTRACK 02 AUDIO\nINDEX 01 " + msf(starts[0]) + "\nTRACK 03 AUDIO\nINDEX 01 " + msf(starts[1]) + "\n";
    // Without its sheet the music cannot be found, and that is said.
    std::string longer = get(dir / "one.BIN") + std::string(800 * kFrame, 'x');
    put(dir / "lost/other.bin", longer);
    const MediaInfo lost = inspect(dir / "lost/other.bin");
    EXPECT_EQ(lost.code, Error::None);
    EXPECT_EQ(lost.missing_companions, std::vector<std::string>{"other.cue"});
    EXPECT_TRUE(lacks(lost.missing, Resource::Music));

    put(dir / "one.cue", sheet);
    EXPECT_EQ(inspect(dir / "one.BIN").kind, MediaKind::CueSheet) << "the BIN file finds its sheet";
    const Result r = import(dir / "one.BIN");
    ASSERT_TRUE(r) << r.message;
    EXPECT_EQ(content(r.installation->game_dir), with_music(game()));
}

TEST_F(Installer, KnownDiscNeedsNoCueSheet) {
    originals.set_track_starts(write_whole(dir / "IJ.bin"));
    const MediaInfo info = inspect(dir / "IJ.bin");
    EXPECT_EQ(info.audio_tracks, 2);
    const Result r = import(dir / "IJ.bin");
    ASSERT_TRUE(r) << r.message;
    EXPECT_EQ(content(r.installation->game_dir), with_music(game()));
}

TEST_F(Installer, CueVariants) {
    // MODE1/2048 data, big-endian and WAV tracks, a relative folder and another case.
    std::string big = music().at(2);
    for (size_t i = 0; i < big.size(); i += 2) std::swap(big[i], big[i + 1]);
    put(dir / "x/Tracks/DATA.ISO", iso());
    put(dir / "x/Tracks/two.raw", big);
    put(dir / "x/Tracks/three.wav", wav(music().at(3)));
    put(dir / "x/disc.cue", "FILE \"tracks/data.iso\" BINARY\nTRACK 01 MODE1/2048\nINDEX 01 00:00:00\nFILE \"tracks/TWO.raw\" MOTOROLA\nTRACK 02 AUDIO\nINDEX 01 00:00:00\nFILE \"tracks/three.wav\" WAVE\nTRACK 03 AUDIO\nINDEX 01 00:00:00\n");
    const Result r = import(dir / "x/disc.cue");
    ASSERT_TRUE(r) << r.message;
    EXPECT_EQ(content(r.installation->game_dir), with_music(game()));
}

TEST_F(Installer, MissingAudioFileLeavesItsTrackOut) {
    const fs::path cue = write_disc(dir / "dump");
    fs::remove(dir / "dump/Game (Track 3).bin");
    const MediaInfo info = inspect(cue);
    EXPECT_EQ(info.code, Error::None);
    EXPECT_EQ(info.missing_companions, std::vector<std::string>{"Game (Track 3).bin"});
    const Result r = import(cue);
    ASSERT_TRUE(r) << r.message;
    ASSERT_EQ(r.installation->missing.size(), 1u);
    EXPECT_EQ(r.installation->missing[0].files, std::vector<std::string>{"music/track03.wav"});
    EXPECT_TRUE(r.message.contains("NOT complete")) << r.message;
    EXPECT_FALSE(validate(r.installation->game_dir, true).complete);
}

TEST_F(Installer, MissingDataFileIsAnError) {
    const fs::path cue = write_disc(dir / "dump");
    fs::remove(dir / "dump/Game (Track 1).bin");
    const MediaInfo info = inspect(cue);
    EXPECT_EQ(info.code, Error::MissingCompanion);
    EXPECT_TRUE(info.error.contains("Game (Track 1).bin"));
    EXPECT_EQ(import(cue).error, Error::MissingCompanion);
    EXPECT_FALSE(fs::exists(paths.installs()));
}

TEST_F(Installer, IsoUnderAnyName) {
    for (const auto& [name, data] : {std::pair("a/disc.iso", iso()), std::pair("b/disc.img", iso()), std::pair("c/really raw.iso", raw_sectors(iso()))}) {
        put(dir / name, data);
        const MediaInfo info = inspect(dir / name);
        EXPECT_EQ(info.kind, MediaKind::IsoImage) << name;
        EXPECT_EQ(info.edition, "synthetic") << name;
        EXPECT_TRUE(lacks(info.missing, Resource::Music));
        EXPECT_TRUE(std::ranges::any_of(info.notes, [](const std::string& n) { return n.contains("no music"); })) << "an ISO image has no music";
    }
    const Result r = import(dir / "a/disc.iso");
    ASSERT_TRUE(r) << r.message;
    EXPECT_EQ(content(r.installation->game_dir), game());
}

TEST_F(Installer, ArchivesOfImages) {
    write_disc(dir / "dump");
    Files members;
    std::vector<RarMember> rar;
    for (const auto& [name, data] : content(dir / "dump")) { members["Диск ě/" + name] = data; rar.push_back({"disc\\" + name, data, name.ends_with("1).bin") ? rar_pack(data) : ""}); }
    members["__MACOSX/Диск ě/._Game.cue"] = "debris";
    make_archive(dir / "game.zip", members);
    make_archive(dir / "game.7z", members, true);
    put(dir / "game.rar", make_rar(rar));
    for (const char* name : {"game.zip", "game.7z", "game.rar"}) {
        const MediaInfo info = inspect(dir / name);
        EXPECT_EQ(info.kind, MediaKind::Archive) << info.error;
        EXPECT_EQ(info.inside, MediaKind::CueSheet);
        EXPECT_EQ(info.edition, "synthetic") << "known without unpacking";
        EXPECT_EQ(info.audio_tracks, 2);
        const Result r = import(dir / name);
        ASSERT_TRUE(r) << name << r.message;
        EXPECT_EQ(content(r.installation->game_dir), with_music(game()));
        EXPECT_EQ(count(paths.installs()), 1u) << "no staging directory stays";
        fs::remove_all(paths.installs());
    }
}

TEST_F(Installer, DiscFolders) {
    write_folder(dir / "disc", disc(game()));
    for (const char* chosen : {"disc", "disc/SETUP.EXE", "disc/AUTORUN.EXE", "disc/PROGRAM/IJWIN.EXE", "disc/DATA"}) EXPECT_EQ(inspect(dir / chosen).kind, MediaKind::DiscFolder) << chosen;
    const Files before = content(dir / "disc");
    const Result r = import(dir / "disc/SETUP.EXE");
    ASSERT_TRUE(r) << r.message;
    EXPECT_EQ(content(r.installation->game_dir), game());
    EXPECT_EQ(content(dir / "disc"), before);
    // The same disc packed as a folder.
    make_archive(dir / "disc.zip", disc(game()));
    EXPECT_EQ(inspect(dir / "disc.zip").inside, MediaKind::DiscFolder);
    EXPECT_EQ(import(dir / "disc.zip").error, Error::AlreadyImported);
}

TEST_F(Installer, InstalledFolderBringsItsSavedGames) {
    Files old = game();
    old["SAVE/00007/SAVE.SAV"] = "my save";
    old["other.exe"] = "not ours";
    write_folder(dir / "Program Files/Iron John", old);
    EXPECT_EQ(inspect(dir / "Program Files/Iron John").kind, MediaKind::GameFolder);
    const Result r = import(dir / "Program Files");
    ASSERT_TRUE(r) << r.message;
    Files want = game();
    want["SAVE/00007/SAVE.SAV"] = "my save";
    EXPECT_EQ(content(r.installation->game_dir), want);
}

// ---- the program ---------------------------------------------------------------------------------------------------
TEST_F(Installer, PatchedProgramIsRestored) {
    make_archive(dir / "rip.zip", rip());
    write_folder(dir / "rip folder", rip());
    for (const char* media : {"rip.zip", "rip folder"}) {
        const MediaInfo info = inspect(dir / media);
        EXPECT_EQ(info.program, Program::Modified);
        EXPECT_EQ(info.exe_sha256, detail::sha256_of(bytes(patched())));
        const Result r = import(dir / media);
        ASSERT_TRUE(r) << r.message;
        EXPECT_EQ(content(r.installation->game_dir), rip_imported());
        EXPECT_TRUE(r.installation->version.supported);
        EXPECT_TRUE(lacks(r.installation->missing, Resource::Music));
        EXPECT_TRUE(lacks(r.installation->missing, Resource::Films, true)) << "an emptied film is not a film";
        const Validation v = validate(r.installation->game_dir, true);
        EXPECT_TRUE(v.ok);
        EXPECT_FALSE(v.complete);
        fs::remove_all(paths.installs());
    }
    EXPECT_EQ(get(dir / "rip folder/ijwin.exe"), patched()) << "the source stays as it is";
}

TEST(InstallerProgram, OnlyKnownChangesAreUndone) {
    Originals originals;
    const auto restore = [](const std::string& s) { return detail::restore_program({s.begin(), s.end()}); };
    EXPECT_EQ(restore(program()).state, Program::Runnable);
    for (const size_t n : {1u, 2u}) {
        const auto p = restore(patched(n));
        EXPECT_EQ(p.state, Program::Modified);
        EXPECT_EQ(std::string(p.bytes.begin(), p.bytes.end()), program());
    }
    std::string both = patched();
    both[0x40] ^= 1;
    for (const std::string& s : {foreign(), both, program() + "x", program().substr(0, 0x18), std::string()}) EXPECT_EQ(restore(s).state, Program::Unknown);
}

TEST_F(Installer, UnknownProgramIsLeftOut) {
    Files other = with_music(game()), want = other;
    other["IJWIN.EXE"] = foreign();
    want.erase("IJWIN.EXE");
    write_folder(dir / "other", other);
    const GameVersion version = identify(dir / "other");
    EXPECT_TRUE(version.supported) << "only the data count";
    EXPECT_EQ(version.id, "synthetic");
    EXPECT_EQ(version.program, Program::Unknown);
    EXPECT_EQ(version.exe_sha256, detail::sha256_of(bytes(foreign())));
    const Validation in_place = validate(dir / "other", true);
    EXPECT_TRUE(in_place.complete);
    ASSERT_EQ(in_place.issues.size(), 1u) << "it is still told";
    EXPECT_FALSE(in_place.issues[0].required);

    EXPECT_EQ(inspect(dir / "other").code, Error::None);
    const Result r = import(dir / "other");
    ASSERT_TRUE(r) << r.message;
    EXPECT_TRUE(r.installation->version.supported);
    EXPECT_EQ(content(r.installation->game_dir), want);
    EXPECT_TRUE(validate(r.installation->game_dir, true).complete);
}

TEST_F(Installer, ProgramAndLibrariesAreNotNeeded) {
    Files data = with_music(game());
    data.erase("IJWIN.EXE");
    data.erase("mss32.dll");
    write_folder(dir / "data only", data);
    EXPECT_TRUE(identify(dir / "data only").supported);
    EXPECT_TRUE(validate(dir / "data only", true).complete);
    const Result used = register_directory(paths, dir / "data only");
    ASSERT_TRUE(used) << used.message;
    EXPECT_TRUE(used.installation->missing.empty());

    write_folder(dir / "disc", disc(data));
    EXPECT_EQ(inspect(dir / "disc/DATA").kind, MediaKind::DiscFolder);
    make_archive(dir / "data.zip", data);
    for (const char* media : {"data only", "disc", "data.zip"}) {
        const MediaInfo info = inspect(dir / media);
        EXPECT_EQ(info.code, Error::None) << info.error;
        EXPECT_EQ(info.edition, "synthetic");
        EXPECT_TRUE(info.missing.empty()) << media;
        const Result r = import(dir / media);
        ASSERT_TRUE(r) << r.message;
        EXPECT_TRUE(r.installation->version.supported);
        EXPECT_TRUE(r.installation->missing.empty());
        EXPECT_EQ(content(r.installation->game_dir), data);
        EXPECT_TRUE(validate(r.installation->game_dir, true).complete);
        EXPECT_EQ(list_installations(paths).size(), 2u);
        fs::remove_all(paths.installs());
    }
}

TEST_F(Installer, ImportStaysCompleteWithoutItsProgram) {
    const fs::path cue = write_disc(dir / "dump");
    const Result first = import(cue);
    ASSERT_TRUE(first) << first.message;
    const fs::path at = first.installation->game_dir;
    put(at / "IJWIN.EXE", patched());
    const Validation changed = validate(at, true);
    EXPECT_TRUE(changed.complete);
    EXPECT_TRUE(changed.version.supported);
    EXPECT_EQ(changed.issues.size(), 1u);
    // A medium without the program can still repair the rest.
    Files data = game();
    data.erase("IJWIN.EXE");
    write_folder(dir / "data only", data);
    put(at / "MISC.GOB", "damaged");
    EXPECT_FALSE(identify(at).supported);
    const Result repaired = repair(paths, *first.installation, dir / "data only", {}, cancel);
    EXPECT_TRUE(repaired) << repaired.message;
    EXPECT_EQ(get(at / "MISC.GOB"), game().at("MISC.GOB"));

    fs::remove(at / "IJWIN.EXE");
    const Validation without = validate(at, true);
    EXPECT_TRUE(without.issues.empty());
    EXPECT_TRUE(without.complete);
    EXPECT_TRUE(without.version.supported);
    EXPECT_EQ(import(cue).error, Error::AlreadyImported);
}

TEST_F(Installer, ForeignDataAreRefused) {
    Files other = game(); // with the original program
    other["MISC.GOB"] = noise(140'000, 50);
    other["levels/1Beach/BEACH.GOB"] = noise(210'000, 51);
    put(dir / "other.iso", iso(other));
    write_folder(dir / "other", other);
    for (const char* media : {"other.iso", "other"}) {
        EXPECT_EQ(inspect(dir / media).code, Error::UnsupportedVersion);
        const Result r = import(dir / media);
        EXPECT_EQ(r.error, Error::UnsupportedVersion);
        EXPECT_TRUE(r.message.contains("not supported")) << r.message;
    }
    // Packed, the image of an unknown disc is only recognised after unpacking.
    make_archive(dir / "other.zip", {{"other.iso", make_iso(disc(other), "2031010100000000")}});
    EXPECT_EQ(import(dir / "other.zip").error, Error::UnsupportedVersion);
    EXPECT_FALSE(fs::exists(paths.installs()));
    const GameVersion version = identify(dir / "other");
    EXPECT_FALSE(version.supported);
    EXPECT_EQ(version.id, "unknown");
    EXPECT_EQ(version.program, Program::Runnable);
    EXPECT_TRUE(version.label.contains("unsupported version")) << version.label;
    other.erase("IJWIN.EXE");
    write_folder(dir / "another game", other);
    EXPECT_EQ(register_directory(paths, dir / "another game").error, Error::NotIronJohn);
}

TEST_F(Installer, LevelsDoNotDecideTheVersion) {
    const fs::path cue = write_disc(dir / "disc");
    for (const bool truncated : {false, true}) {
        Files partial = game();
        if (truncated) partial["levels/2Cliff/Cliff.gob"].resize(2'000);
        else partial.erase("levels/2Cliff/Cliff.gob");
        const fs::path from = dir / (truncated ? "truncated" : "absent");
        write_folder(from, partial);
        const MediaInfo info = inspect(from);
        EXPECT_EQ(info.code, Error::None) << info.error;
        EXPECT_TRUE(lacks(info.missing, Resource::Levels, truncated));
        const Result r = import(from);
        ASSERT_TRUE(r) << r.message;
        EXPECT_TRUE(r.message.contains("NOT complete")) << r.message;
        EXPECT_TRUE(r.installation->version.supported);
        EXPECT_EQ(content(r.installation->game_dir), partial);
        const auto level = std::ranges::find(r.installation->missing, Resource::Levels, &MissingResource::resource);
        ASSERT_NE(level, r.installation->missing.end());
        EXPECT_TRUE(level->required);
        EXPECT_EQ(level->placeholder, truncated);
        const Validation v = validate(r.installation->game_dir, true);
        EXPECT_TRUE(v.ok);
        EXPECT_FALSE(v.complete);
        const Result later = supplement(paths, *r.installation, cue, {}, cancel);
        ASSERT_TRUE(later) << later.message;
        EXPECT_TRUE(validate(r.installation->game_dir, true).complete);
        fs::remove_all(paths.installs());
    }
}

TEST_F(Installer, MissingDataCanBeAddedLater) {
    Files partial = game();
    partial.erase("Objects.gob");
    write_folder(dir / "partial", partial);
    const Result first = import(dir / "partial");
    ASSERT_TRUE(first) << first.message;
    EXPECT_EQ(first.installation->id, "synthetic");
    EXPECT_FALSE(first.installation->version.supported);
    EXPECT_TRUE(first.installation->version.label.contains("incomplete")) << first.installation->version.label;
    const Result later = supplement(paths, *first.installation, write_disc(dir / "disc"), {}, cancel);
    ASSERT_TRUE(later) << later.message;
    EXPECT_TRUE(later.installation->version.supported);
    EXPECT_TRUE(later.installation->missing.empty());
}

// ---- things that are not the game --------------------------------------------------------------------------------
TEST_F(Installer, InvalidSelections) {
    put(dir / "broken.zip", "PK\x03\x04" + noise(5000, 1));
    put(dir / "text.zip", "this is no archive");
    put(dir / "noise.iso", noise(100'000, 2));
    put(dir / "other.iso", make_iso({{"readme.txt", "x"}}, "2031010100000000"));
    make_archive(dir / "photos.zip", {{"holiday.jpg", "x"}});
    make_archive(dir / "nocd.zip", {{"fix/ijwin.exe", patched()}});
    make_archive(dir / "nested.zip", {{"game.zip", "PK"}});
    fs::create_directory(dir / "empty");
    EXPECT_EQ(inspect(dir / "absent.iso").code, Error::NotFound);
    EXPECT_NE(inspect(dir / "broken.zip").code, Error::None);
    EXPECT_EQ(inspect(dir / "text.zip").code, Error::UnknownMedia);
    EXPECT_EQ(inspect(dir / "noise.iso").code, Error::UnknownMedia);
    EXPECT_EQ(inspect(dir / "other.iso").code, Error::NotIronJohn);
    EXPECT_EQ(inspect(dir / "photos.zip").code, Error::NotIronJohn);
    EXPECT_EQ(inspect(dir / "nocd.zip").code, Error::NotIronJohn);
    EXPECT_EQ(inspect(dir / "nested.zip").code, Error::UnknownMedia);
    EXPECT_EQ(inspect(dir / "empty").code, Error::NotIronJohn);
    for (const char* f : {"broken.zip", "noise.iso", "photos.zip", "nocd.zip"}) EXPECT_FALSE(import(dir / f)) << f;
    EXPECT_FALSE(fs::exists(paths.installs()));
}

TEST_F(Installer, ArchiveNamesCannotLeaveTheDestination) {
    for (const char* evil : {"../../evil.gob", "/tmp/evil.gob", "a/../../evil.gob", "..\\..\\evil.gob"}) {
        Files members = game();
        members[evil] = "evil";
        make_archive(dir / "evil.zip", members);
        EXPECT_EQ(import(dir / "evil.zip").error, Error::InvalidData) << evil;
        std::vector<RarMember> rar{{evil, "evil", {}}};
        for (const auto& [name, data] : game()) rar.push_back({name, data, {}});
        put(dir / "evil.rar", make_rar(rar));
        EXPECT_EQ(import(dir / "evil.rar").error, Error::InvalidData) << evil;
    }
    EXPECT_FALSE(fs::exists(paths.installs()));
    EXPECT_FALSE(fs::exists(dir / "evil.gob"));
}

// ---- supplements -------------------------------------------------------------------------------------------------
TEST_F(Installer, OriginalDiscCompletesTheRipVersion) {
    make_archive(dir / "rip.zip", rip());
    const fs::path cue = write_disc(dir / "disc");
    const Result at_once = import(dir / "rip.zip", {cue});
    ASSERT_TRUE(at_once) << at_once.message;
    EXPECT_TRUE(at_once.installation->missing.empty()) << at_once.message;
    EXPECT_EQ(content(at_once.installation->game_dir), with_music(game()));

    fs::remove_all(paths.installs());
    const Result first = import(dir / "rip.zip");
    ASSERT_TRUE(first);
    put(first.installation->game_dir / "SAVE/00000/SAVE.SAV", "my save");
    const Result later = supplement(paths, *first.installation, cue, {}, cancel);
    ASSERT_TRUE(later) << later.message;
    EXPECT_TRUE(validate(first.installation->game_dir, true).complete);
    EXPECT_EQ(get(first.installation->game_dir / "SAVE/00000/SAVE.SAV"), "my save");
    EXPECT_TRUE(supplement(paths, *later.installation, cue, {}, cancel).message.contains("Nothing is missing"));
}

TEST_F(Installer, ForeignFilesAreNotMixedIn) {
    put(dir / "game.iso", iso());
    Files partial = game();
    partial.erase("VIDEOS/INTRO.SMK");
    write_folder(dir / "no intro", partial);
    const Result first = import(dir / "no intro");
    ASSERT_TRUE(first) << first.message;
    EXPECT_TRUE(lacks(first.installation->missing, Resource::Films));
    const Files before = content(first.installation->game_dir);
    Files changed = game();
    changed["VIDEOS/INTRO.SMK"] = noise(70'000, 99);
    write_folder(dir / "modded", changed);
    EXPECT_EQ(supplement(paths, *first.installation, dir / "modded", {}, cancel).error, Error::Incompatible);
    EXPECT_EQ(content(first.installation->game_dir), before);
    EXPECT_TRUE(supplement(paths, *first.installation, dir / "game.iso", {}, cancel));
    EXPECT_EQ(get(first.installation->game_dir / "VIDEOS/INTRO.SMK"), game().at("VIDEOS/INTRO.SMK"));
}

// ---- damage, space, cancellation, interruption ---------------------------------------------------------------------
TEST_F(Installer, DamagedMedia) {
    Files f = game();
    f["levels/1Beach/BEACH.GOB"][500] ^= 1;
    write_folder(dir / "scratched", f);
    const Result level = import(dir / "scratched");
    ASSERT_TRUE(level) << level.message;
    EXPECT_TRUE(lacks(level.installation->missing, Resource::Levels, true)) << "a wrong level is reported, never passed off as the original";
    EXPECT_TRUE(level.message.contains("NOT complete"));
    fs::remove_all(paths.installs());

    const std::string whole = iso();
    put(dir / "short.iso", whole.substr(0, whole.size() / 2));
    EXPECT_EQ(import(dir / "short.iso").error, Error::InvalidData);
    EXPECT_FALSE(fs::exists(paths.installs()));
}

TEST_F(Installer, NotEnoughSpace) {
    put(dir / "game.iso", iso());
    detail::free_bytes_override = [](const fs::path&) { return uint64_t(1000); };
    const Result r = import(dir / "game.iso");
    EXPECT_EQ(r.error, Error::NoSpace);
    EXPECT_TRUE(r.message.contains("MB needed")) << r.message;
    EXPECT_FALSE(fs::exists(paths.installs()));
    make_archive(dir / "packed.zip", {{"game.iso", iso()}});
    EXPECT_GT(inspect(dir / "packed.zip").required_bytes, inspect(dir / "game.iso").required_bytes) << "a packed image needs room to be unpacked";
}

TEST_F(Installer, CancellationLeavesNothing) {
    write_disc(dir / "dump");
    make_archive(dir / "game.zip", content(dir / "dump"));
    for (const Stage stage : {Stage::Inspect, Stage::Unpack, Stage::Extract, Stage::Music, Stage::Verify, Stage::Commit}) {
        cancel = false;
        bool reached = false;
        const Result r = import(dir / "game.zip", {}, false, [&](const Progress& p) { if (p.stage == stage) { reached = true; cancel = true; } });
        EXPECT_TRUE(reached) << int(stage);
        EXPECT_EQ(r.error, Error::Cancelled) << int(stage) << r.message;
        EXPECT_FALSE(fs::exists(paths.installs())) << int(stage);
    }
}
TEST_F(Installer, KilledImportIsCleanedUp) {
    put(dir / "game.iso", iso());
    const pid_t child = ::fork();
    if (child == 0) {
        import(dir / "game.iso", {}, false, [](const Progress& p) { if (p.stage == Stage::Verify) ::raise(SIGKILL); });
        ::_exit(0);
    }
    int status = 0;
    ::waitpid(child, &status, 0);
    ASSERT_TRUE(WIFSIGNALED(status));
    ASSERT_EQ(count(paths.installs()), 1u);
    EXPECT_TRUE(list_installations(paths).empty()) << "a partial import is not an installation";
    EXPECT_TRUE(remove_stale_staging(paths));
    EXPECT_EQ(count(paths.installs()), 0u);
    EXPECT_FALSE(remove_stale_staging(paths));
    EXPECT_TRUE(import(dir / "game.iso"));
}

TEST_F(Installer, CleanupSparesARunningImport) {
    put(dir / "game.iso", iso());
    bool removed = true;
    const Result r = import(dir / "game.iso", {}, false, [&](const Progress& p) { if (p.stage == Stage::Extract && p.fraction > 0) removed = remove_stale_staging(paths); });
    EXPECT_FALSE(removed);
    EXPECT_TRUE(r) << r.message;
}

TEST_F(Installer, ReadOnlySourcesStayUntouched) {
    const fs::path cue = write_disc(dir / "dump");
    const Files before = content(dir / "dump");
    for (const auto& e : fs::directory_iterator(dir / "dump")) fs::permissions(e.path(), fs::perms::owner_read);
    fs::permissions(dir / "dump", fs::perms::owner_read | fs::perms::owner_exec);
    const Result r = import(cue);
    EXPECT_TRUE(r) << r.message;
    EXPECT_EQ(content(dir / "dump"), before);
}

// ---- duplicates, reimport, repair ----------------------------------------------------------------------------------
TEST_F(Installer, DuplicateImports) {
    const fs::path cue = write_disc(dir / "dump");
    put(dir / "game.iso", iso());
    ASSERT_TRUE(import(cue));
    const Result same = import(cue), poorer = import(dir / "game.iso");
    EXPECT_EQ(same.error, Error::AlreadyImported);
    ASSERT_TRUE(same.installation);
    EXPECT_EQ(same.installation->id, "synthetic");
    EXPECT_EQ(poorer.error, Error::AlreadyImported) << "the image adds nothing";
    EXPECT_EQ(count(paths.installs()), 1u);
}

TEST_F(Installer, RicherMediumIsNoDuplicate) {
    put(dir / "game.iso", iso());
    ASSERT_TRUE(import(dir / "game.iso"));
    const Result r = import(write_disc(dir / "dump"));
    ASSERT_TRUE(r) << r.message;
    EXPECT_EQ(r.installation->id, "synthetic-2");
    EXPECT_TRUE(r.installation->missing.empty());

    // "Import again" can name the one installation that is meant.
    put(r.installation->game_dir / "SAVE/00000/SAVE.SAV", "second");
    const Result again = import_media(paths, {dir / "dump/Game.cue", r.installation->game_dir, {}, true}, {}, cancel);
    ASSERT_TRUE(again) << again.message;
    EXPECT_EQ(again.installation->game_dir, r.installation->game_dir);
    EXPECT_EQ(get(again.installation->game_dir / "SAVE/00000/SAVE.SAV"), "second");
    EXPECT_EQ(count(paths.installs()), 2u);
}

TEST_F(Installer, ReimportKeepsWhatIsThePlayers) {
    const fs::path cue = write_disc(dir / "dump");
    put(dir / "game.iso", iso());
    const Result first = import(cue);
    ASSERT_TRUE(first) << first.message;
    const fs::path at = first.installation->game_dir;
    put(paths.saves() / "slot", "host save");
    put(at / "SAVE/00000/SAVE.SAV", "my save"); // over a sample save, whose other file the game deleted
    fs::remove(at / "SAVE/00000/00101.LVL");
    put(at / "SAVE/00009/SAVE.SAV", "another");
    put(at / "IronJohn.INI", "my settings");
    put(at / "MISC.GOB", "damaged");
    const Result r = import(dir / "game.iso", {}, true);
    ASSERT_TRUE(r) << r.message;
    EXPECT_EQ(r.installation->game_dir, at);
    Files want = with_music(game()); // the image has no music, so the music of the first import stays
    want.erase("SAVE/00000/00101.LVL");
    want["SAVE/00000/SAVE.SAV"] = "my save";
    want["SAVE/00009/SAVE.SAV"] = "another";
    want["IronJohn.INI"] = "my settings";
    EXPECT_EQ(content(at), want);
    EXPECT_EQ(get(paths.saves() / "slot"), "host save");
    EXPECT_TRUE(validate(at, true).complete);
    EXPECT_EQ(count(paths.installs()), 1u);
}

TEST_F(Installer, Repair) {
    const fs::path cue = write_disc(dir / "dump");
    const Result first = import(cue);
    ASSERT_TRUE(first);
    const fs::path at = first.installation->game_dir;
    const Files original = content(at);
    EXPECT_TRUE(repair(paths, *first.installation, cue, {}, cancel).message.contains("intact"));

    std::string flipped = original.at("levels/1Beach/BEACH.GOB");
    flipped[10] ^= 1;
    put(at / "levels/1Beach/BEACH.GOB", flipped);
    put(at / "music/track02.wav", "short");
    put(at / "IJWIN.EXE", patched());
    fs::remove(at / "VIDEOS/INTRO.SMK");
    put(at / "SAVE/00000/SAVE.SAV", "my save");
    const Validation quick = validate(at, false), full = validate(at, true);
    EXPECT_EQ(quick.issues.size(), 3u) << "the program is always compared";
    EXPECT_FALSE(quick.ok);
    ASSERT_EQ(full.issues.size(), 4u);
    EXPECT_TRUE(std::ranges::any_of(full.issues, [](const ValidationIssue& i) { return i.file == "levels/1Beach/BEACH.GOB" && i.kind == ValidationIssue::Kind::Damaged && i.required; }));

    put(dir / "game.iso", iso());
    const Result partly = repair(paths, *first.installation, dir / "game.iso", {}, cancel);
    EXPECT_EQ(partly.error, Error::InvalidData);
    EXPECT_TRUE(partly.message.contains("music/track02.wav")) << partly.message;
    const Result r = repair(paths, *first.installation, cue, {}, cancel);
    EXPECT_TRUE(r) << r.message;
    Files want = original;
    want["SAVE/00000/SAVE.SAV"] = "my save";
    EXPECT_EQ(content(at), want);
}

TEST_F(Installer, RepairRefusesOtherContentAndForeignDirectories) {
    const Result first = import(write_disc(dir / "disc"));
    ASSERT_TRUE(first);
    put(first.installation->game_dir / "MISC.GOB", "damaged");
    Files changed = game();
    changed["MISC.GOB"] = noise(150'000, 99);
    write_folder(dir / "modded", changed);
    EXPECT_EQ(repair(paths, *first.installation, dir / "modded", {}, cancel).error, Error::InvalidData);
    EXPECT_EQ(get(first.installation->game_dir / "MISC.GOB"), "damaged") << "a changed archive is no repair";

    write_folder(dir / "windows", game());
    const Result external = register_directory(paths, dir / "windows");
    ASSERT_TRUE(external) << external.message;
    EXPECT_FALSE(external.installation->managed);
    EXPECT_EQ(repair(paths, *external.installation, dir / "disc/Game.cue", {}, cancel).error, Error::InvalidData);
    EXPECT_EQ(content(dir / "windows"), game());
}

TEST_F(Installer, RepairWithoutARecord) {
    const fs::path cue = write_disc(dir / "dump");
    const Result first = import(cue);
    ASSERT_TRUE(first);
    const fs::path at = first.installation->game_dir;
    put(at / "manifest.json", "{ torn");
    fs::remove(at / "Objects.gob");
    put(at / "SAVE/00000/SAVE.SAV", "my save");
    EXPECT_FALSE(validate(at, false).ok);
    ASSERT_EQ(list_installations(paths).size(), 1u);
    const Result r = repair(paths, list_installations(paths)[0], cue, {}, cancel);
    ASSERT_TRUE(r) << r.message;
    EXPECT_TRUE(validate(at, true).complete);
    EXPECT_EQ(get(at / "SAVE/00000/SAVE.SAV"), "my save");
}

// ---- installations -------------------------------------------------------------------------------------------------
TEST_F(Installer, CustomDestinationIsRemembered) {
    put(dir / "game.iso", iso());
    const fs::path at = dir / "kart SD/oyunlar ğ";
    const Result r = import_media(paths, {dir / "game.iso", at, {}, false}, {}, cancel);
    ASSERT_TRUE(r) << r.message;
    EXPECT_EQ(r.installation->game_dir, fs::canonical(at) / "synthetic");
    ASSERT_EQ(list_installations(paths).size(), 1u);
    fs::create_directory(at / "ijh.staging-dead");
    EXPECT_TRUE(remove_stale_staging(paths));
}

TEST_F(Installer, SomebodyElsesDirectoryIsLeftAlone) {
    put(dir / "game.iso", iso());
    put(paths.installs() / "synthetic/notes.txt", "mine");
    const Result r = import(dir / "game.iso");
    ASSERT_TRUE(r) << r.message;
    EXPECT_EQ(r.installation->id, "synthetic-2");
    EXPECT_EQ(get(paths.installs() / "synthetic/notes.txt"), "mine");
}

TEST_F(Installer, UsedInPlace) {
    write_folder(dir / "game", game());
    const Validation v = validate(dir / "game", true);
    EXPECT_TRUE(v.ok) << "known files need no record";
    EXPECT_TRUE(v.version.supported);
    EXPECT_FALSE(v.complete) << "a Windows installation has no music";
    fs::remove(dir / "game/levels/2Cliff/Cliff.gob");
    const Validation broken = validate(dir / "game", false);
    EXPECT_TRUE(std::ranges::any_of(broken.issues, [](const ValidationIssue& i) { return i.file == "levels/2Cliff/Cliff.gob" && i.required; }));
    EXPECT_EQ(register_directory(paths, dir).error, Error::NotIronJohn);

    write_folder(dir / "rip", rip());
    EXPECT_EQ(identify(dir / "rip").program, Program::Modified);
    EXPECT_TRUE(identify(dir / "rip").supported) << "the game does not need its program";
    EXPECT_TRUE(validate(dir / "rip", false).ok);
}

TEST_F(Installer, FoundInWinePrefixes) {
    write_folder(dir / "home/.wine/drive_c/Games/Iron John", game());
    const auto found = detect_external();
    ASSERT_EQ(found.size(), 1u);
    EXPECT_TRUE(found[0].version.supported);
    EXPECT_FALSE(found[0].managed);
}

TEST_F(Installer, CommandLine) {
    const std::string cue = write_disc(dir / "dump").string(), image = (dir / "game.iso").string();
    put(image, iso());
    EXPECT_EQ(run_cli(std::vector<std::string>{"--game-dir", "x"}), std::nullopt);
    EXPECT_EQ(cli({"--import-media"}), int(ExitCode::Usage));
    EXPECT_EQ(cli({"--list-installations", "--validate-assets"}), int(ExitCode::Usage));
    EXPECT_EQ(cli({"--validate-assets"}), int(ExitCode::NotFound));
    EXPECT_EQ(cli({"--inspect-media", cue}), int(ExitCode::Ok));
    EXPECT_EQ(cli({"--import-iso", cue}), int(ExitCode::BadMedia));
    EXPECT_EQ(cli({"--import-iso", image}), int(ExitCode::Incomplete)) << "an import without music does not count as complete";
    EXPECT_EQ(Settings::load(paths.config_file()).game_dir, fs::canonical(paths.installs()) / "synthetic");
    EXPECT_EQ(cli({"--import-media", image}), int(ExitCode::AlreadyImported));
    EXPECT_EQ(cli({"--verify-installation"}), int(ExitCode::Incomplete));
    EXPECT_EQ(cli({"--supplement-installation", cue}), int(ExitCode::Ok));
    EXPECT_EQ(cli({"--verify-installation"}), int(ExitCode::Ok));
    put(paths.installs() / "synthetic/Objects.gob", "x");
    EXPECT_EQ(cli({"--validate-assets"}), int(ExitCode::Invalid));
    EXPECT_EQ(cli({"--repair-installation"}), int(ExitCode::Ok)) << "from the medium of the import";
    EXPECT_EQ(cli({"--import-cue=" + cue, "--replace"}), int(ExitCode::Ok));
    EXPECT_EQ(cli({"--list-installations"}), int(ExitCode::Ok));
    Files other = game();
    other["MISC.GOB"] = noise(140'000, 50);
    write_folder(dir / "other", other);
    EXPECT_EQ(cli({"--import-media", (dir / "other").string()}), int(ExitCode::Unsupported));
}
