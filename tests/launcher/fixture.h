#pragma once
#include <algorithm>
#include <map>
#include <atomic>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include <unistd.h>
#include "formats/builders.h"
#include "launcher/services.h"

namespace ijh::launcher::test {
namespace fs = std::filesystem;

struct TempDir {
    fs::path path;
    TempDir() { char name[] = "/tmp/ijh-launcher-XXXXXX"; path = mkdtemp(name); }
    ~TempDir() { std::error_code ec; fs::remove_all(path, ec); }
};

inline void put(const fs::path& p, std::string_view text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}
inline std::string slurp(const fs::path& p) {
    std::ostringstream out;
    out << std::ifstream(p, std::ios::binary).rdbuf();
    return out.str();
}
// A made-up saved game that the reader accepts.
inline std::string saved_game(std::string_view name = "Name") {
    const auto data = build::saved_game(); // begins with the length of its name and the name
    const size_t rest = 2 + size_t(data[0]);
    std::string out{char(name.size()), '\0'};
    return out.append(name).append(data.begin() + std::ptrdiff_t(rest), data.end());
}
inline void put_slot(const fs::path& save_dir, int number, std::string_view name, int levels = 2) {
    const fs::path slot = save_dir / "SAVE" / ("0000" + std::to_string(number));
    put(slot / "SAVE.SAV", saved_game(name));
    for (int i = 1; i <= levels; ++i) put(slot / ("0010" + std::to_string(i) + ".LVL"), std::string(name) + " level");
}
inline fs::path script(const fs::path& p, std::string_view body) {
    put(p, "#!/bin/sh\n" + std::string(body));
    fs::permissions(p, fs::perms::owner_all);
    return p;
}

// Stands in for ijh_installer.
struct FakeInstaller {
    std::vector<installer::Installation> known, external;
    std::map<fs::path, installer::MediaInfo> media;   // answers of inspect(); other paths get `info`
    installer::MediaInfo info;
    std::vector<installer::MediaInfo> discs;
    installer::Error import_error = installer::Error::None;
    std::vector<installer::MissingResource> import_lacks;
    std::atomic<bool> hold = false;         // import waits here until released or cancelled
    std::atomic<bool> saw_cancel = false, import_running = false;
    std::vector<fs::path> damaged, modified, foreign; // modified: with an original program that somebody changed; foreign: with other data
    std::map<fs::path, std::vector<installer::MissingResource>> lacks;
    installer::ImportRequest request;

    static installer::GameVersion version() { return {"ij980826", "Iron John Hawk: The Shards of Power (1998 CD-ROM, IJ980826)", "disc", std::string(64, 'a'), true, installer::Program::Runnable}; }
    static installer::Installation at(const fs::path& dir, bool managed = true) {
        fs::create_directories(dir);
        return {.id = dir.filename(), .game_dir = dir, .version = version(), .managed = managed, .imported_at = "2026-12-23T15:20:00Z", .media = {}, .missing = {}};
    }
    static installer::MissingResource music() { return {installer::Resource::Music, {"music/track02.wav", "music/track03.wav"}, false, false}; }
    static installer::MediaInfo good_disc() {
        installer::MediaInfo i;
        i.kind = installer::MediaKind::CueSheet;
        i.edition = "ij980826";
        i.label = version().label;
        i.region = "North America";
        i.language = "English";
        i.program = installer::Program::Runnable;
        i.audio_tracks = 9;
        i.media_bytes = 640'000'000;
        i.required_bytes = 1'000'000;
        return i;
    }

    InstallerApi api() {
        InstallerApi a;
        a.inspect = [this](const fs::path& p) {
            const auto known_media = media.find(p);
            auto i = known_media == media.end() ? info : known_media->second;
            i.path = p;
            return i;
        };
        a.detect_media = [this] { return discs; };
        const auto work = [this](const installer::ProgressFn& progress, const std::atomic<bool>& cancel) {
            import_running = true;
            progress({installer::Stage::Extract, 0.42, "levels/4jungle/LEVEL.GOB"});
            while (hold && !cancel) std::this_thread::sleep_for(std::chrono::milliseconds(2));
            saw_cancel = cancel.load();
            import_running = false;
        };
        a.import_media = [this, work](const Paths& paths, const installer::ImportRequest& r, const installer::ProgressFn& progress, const std::atomic<bool>& cancel) -> installer::Result {
            request = r;
            work(progress, cancel);
            if (cancel) return {installer::Error::Cancelled, "cancelled", {}};
            const auto made = at((r.destination_root.empty() ? paths.installs() : r.destination_root) / "ij980826");
            if (import_error == installer::Error::AlreadyImported && !r.replace) return {import_error, {}, made};
            if (import_error != installer::Error::None && import_error != installer::Error::AlreadyImported) return {import_error, "data1.cab: the data ends too early", {}};
            lacks[made.game_dir] = import_lacks;
            known = {made};
            return {installer::Error::None, {}, made};
        };
        a.supplement = [this, work](const Paths&, const installer::Installation& i, const fs::path& from, const installer::ProgressFn& progress, const std::atomic<bool>& cancel) -> installer::Result {
            work(progress, cancel);
            if (cancel) return {installer::Error::Cancelled, {}, {}};
            if (from.filename() == "wrong.cue") return {installer::Error::Incompatible, "The music has other lengths.", {}};
            lacks.erase(i.game_dir);
            return {installer::Error::None, {}, i};
        };
        a.repair = [this](const Paths&, const installer::Installation& i, const fs::path&, const installer::ProgressFn&, const std::atomic<bool>&) -> installer::Result {
            std::erase(damaged, i.game_dir);
            return {installer::Error::None, {}, i};
        };
        a.validate = [this](const fs::path& dir, bool) {
            installer::Validation v;
            v.version = version();
            v.checked_files = 61;
            if (std::ranges::contains(modified, dir)) v.version = {"ij980826", version().label, "directory", std::string(64, 'b'), true, installer::Program::Modified};
            if (std::ranges::contains(damaged, dir)) v.issues = {{"Objects.gob", installer::ValidationIssue::Kind::Damaged, {}}, {"levels/3Desert/LEVEL.GOB", installer::ValidationIssue::Kind::Missing, {}}};
            if (std::ranges::contains(foreign, dir)) {
                v.version = {"unknown", {}, "directory", std::string(64, 'a'), false, installer::Program::Runnable};
                v.issues = {{"MISC.GOB", installer::ValidationIssue::Kind::WrongSize, {}}};
            }
            if (const auto l = lacks.find(dir); l != lacks.end()) v.missing = l->second;
            if (std::ranges::contains(v.missing, installer::Resource::GameData, &installer::MissingResource::resource)) v.version.supported = false;
            v.ok = v.issues.empty();
            if (std::ranges::contains(modified, dir)) v.issues.push_back({"IJWIN.EXE", installer::ValidationIssue::Kind::Damaged, {}, false});
            v.complete = v.ok && v.missing.empty();
            return v;
        };
        a.list_installations = [this](const Paths&) { return known; };
        a.detect_external = [this] { return external; };
        a.register_directory = [this](const Paths&, const fs::path& dir) -> installer::Result {
            if (!fs::is_directory(dir)) return {installer::Error::NotFound, dir, {}};
            for (const auto& k : known) if (k.game_dir == dir) return {installer::Error::None, {}, k};
            return {installer::Error::None, {}, at(dir, false)};
        };
        return a;
    }
};

struct World {
    TempDir temp;
    Paths paths{temp.path / "data", temp.path / "config", temp.path / "cache", temp.path / "state"};
    FakeInstaller installer;
    fs::path binary = temp.path / "bin" / "ijh-native";
    std::vector<std::string> directory_arguments;
    fs::path inspector;
    Services services() { return {paths, installer.api(), binary, directory_arguments, inspector}; }
    fs::path install(const std::string& name = "ij980826") {
        installer.known.push_back(FakeInstaller::at(paths.installs() / name));
        return installer.known.back().game_dir;
    }
};
} // namespace ijh::launcher::test
