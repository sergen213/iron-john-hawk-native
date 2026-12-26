// Installations that already exist: listing, identification, validation, registration.
#include "installer/internal.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include "core/log.h"

namespace ijh::installer {
namespace detail {
namespace {
std::vector<MissingResource> missing_in(const fs::path& dir, const std::optional<Manifest>& manifest) {
    auto out = missing_resources(presence_of(dir));
    if (manifest) add_altered(out, manifest->files);
    return out;
}

// Without a record: every known file that is there, and those the game needs. Music is left out, see known.cpp.
std::vector<FileEntry> expected_files(const Presence& have) {
    std::vector<FileEntry> out;
    for (const auto& f : catalogue().files)
        if (f.resource != Resource::Music && (is_required(f.resource) || have.contains(ascii_lower(f.path)))) out.push_back({std::string(f.path), f.size, std::string(f.digest)});
    return out;
}
} // namespace

Validation validate(const fs::path& game_dir, bool full_hash, const ProgressFn& progress, const std::atomic<bool>* cancel) {
    using Kind = ValidationIssue::Kind;
    Validation out;
    std::error_code ec;
    if (!fs::is_directory(game_dir, ec)) {
        out.issues.push_back({game_dir.string(), Kind::Missing, "the directory does not exist"});
        return out;
    }
    out.version = identify(game_dir);
    const auto manifest = load_manifest(game_dir);
    const auto files = manifest ? manifest->files : expected_files(presence_of(game_dir));
    if (!manifest && fs::exists(game_dir / kManifestName, ec)) out.issues.push_back({std::string(kManifestName), Kind::Damaged, "the import record is unreadable"});

    uint64_t total = 0, done = 0;
    for (const auto& f : files) total += f.size;
    for (const auto& f : files) {
        if (cancel && *cancel) break;
        if (is_user_file(f.path)) continue;
        const auto report = [&](double fraction) { if (progress) progress({Stage::Verify, std::min(1.0, fraction), f.path}); };
        const auto issue = [&](Kind kind, std::string detail) { out.issues.push_back({f.path, kind, std::move(detail), is_required(resource_of(f.path))}); };
        report(total ? double(done) / double(total) : 0);
        ++out.checked_files;
        const uint64_t base = done;
        done += f.size;
        const auto path = resolve_nocase(game_dir, f.path);
        const bool unused = is_unused(resource_of(f.path));
        if (!path) {
            if (!unused) issue(Kind::Missing, "missing");
            continue;
        }
        if (!fs::is_regular_file(fs::status(*path, ec))) { issue(Kind::Damaged, "not a file"); continue; }
        const uint64_t size = fs::file_size(*path, ec);
        if (!manifest && !unused && is_cut_short(f.path, size)) continue; // listed in `missing`
        if (ec || size != f.size) { issue(Kind::WrongSize, std::format("{} bytes instead of {}", size, f.size)); continue; }
        if (resource_of(f.path) == Resource::Program) { // identify() has read it already
            if (out.version.program == Program::Modified) issue(Kind::Damaged, "changed by a patch; the game does not need this file");
            else if (out.version.program != Program::Runnable) issue(out.version.exe_sha256.empty() ? Kind::Unreadable : Kind::Damaged, "not the original; the game does not need this file");
            continue;
        }
        if (!full_hash) {
            const int fd = ::open(path->c_str(), O_RDONLY | O_CLOEXEC);
            if (fd < 0) { issue(Kind::Unreadable, std::strerror(errno)); continue; }
            ::close(fd);
            continue;
        }
        uint64_t read = 0;
        const auto hash = hash_file(*path, cancel, [&](uint64_t n) { read += n; report(total ? double(base + read) / double(total) : 1); });
        if (!hash) {
            if (errno != ECANCELED) issue(Kind::Unreadable, std::strerror(errno));
        } else if (hash->digest != f.digest) issue(Kind::Damaged, "the content differs from the original");
    }
    out.missing = missing_in(game_dir, manifest);
    out.ok = std::ranges::all_of(out.issues, [](const ValidationIssue& i) { return is_unused(resource_of(i.file)); }) && !(cancel && *cancel);
    out.complete = out.ok && out.missing.empty();
    return out;
}

Installation describe(const Paths& paths, const fs::path& game_dir) {
    std::error_code ec;
    Installation out;
    out.game_dir = fs::weakly_canonical(game_dir, ec);
    if (ec || out.game_dir.empty()) out.game_dir = fs::absolute(game_dir, ec);
    if (!out.game_dir.has_filename()) out.game_dir = out.game_dir.parent_path();
    const bool in_installs = out.game_dir.parent_path() == fs::weakly_canonical(paths.installs(), ec);
    const auto manifest = load_manifest(out.game_dir);
    out.id = in_installs ? out.game_dir.filename().string() : "ext-" + sha256_of({reinterpret_cast<const uint8_t*>(out.game_dir.c_str()), out.game_dir.native().size()}).substr(0, 12);
    out.managed = manifest.has_value() || in_installs;
    out.version = identify(out.game_dir);
    if (manifest) {
        out.imported_at = manifest->imported_at;
        if (!manifest->sources.empty()) out.media = manifest->sources.front().path;
    }
    out.missing = missing_in(out.game_dir, manifest);
    return out;
}
} // namespace detail

using namespace detail;

GameVersion identify(const fs::path& game_dir) {
    try {
        const auto manifest = load_manifest(game_dir);
        const DataCheck data = check_data(presence_of(game_dir, true));
        GameVersion v{"unknown", "No game data found", manifest ? manifest->version.source : "directory", {}, data.state == DataState::Known, Program::Unknown};
        if (const auto exe = resolve_nocase(game_dir, kExeName)) try {
            const ProgramFile program = restore_program(read_all(*open_file(*exe), kMaxProgram));
            v.exe_sha256 = program.found_sha256;
            v.program = program.state;
        } catch (const Failure& f) { // nothing that the game needs
            log::warn(log::Cat::Installer, "{}: {}", exe->string(), f.message);
        }
        // An import that lost or damaged its data is still known by its record.
        if (manifest || data.state == DataState::Known || data.state == DataState::Incomplete) {
            v.id = catalogue().id;
            v.label = catalogue().label;
            if (data.foreign) v.label += std::format(", damaged: {} has the wrong size", data.foreign->path);
            else if (data.missing) v.label += std::format(", incomplete: {} of the files the game needs {} missing", data.missing, data.missing == 1 ? "is" : "are");
        } else if (data.foreign) v.label = std::format("Iron John Hawk: The Shards of Power, unsupported version: {} is not that of the 1998 disc", data.foreign->path);
        return v;
    } catch (const std::exception& e) {
        log::error(log::Cat::Installer, "identify {}: {}", game_dir.string(), e.what());
        return {"unknown", "Unreadable", "directory", {}, false, Program::Unknown};
    }
}

Validation validate(const fs::path& game_dir, bool full_hash) {
    try {
        return detail::validate(game_dir, full_hash, {}, nullptr);
    } catch (const std::exception& e) {
        Validation out;
        out.issues.push_back({game_dir.string(), ValidationIssue::Kind::Unreadable, e.what()});
        return out;
    }
}

std::vector<Installation> list_installations(const Paths& paths) {
    std::vector<Installation> out;
    try {
        // Also a copy that lost one of the two, so that it can be repaired.
        const auto has_game = [](const fs::path& dir) { return resolve_nocase(dir, kMainArchive) || resolve_nocase(dir, kExeName); };
        const auto add = [&](const fs::path& dir) {
            auto i = describe(paths, dir);
            if (!std::ranges::contains(out, i.game_dir, &Installation::game_dir)) out.push_back(std::move(i));
        };
        const Registry registry = load_registry(paths);
        std::vector<fs::path> roots{paths.installs()};
        roots.insert(roots.end(), registry.import_roots.begin(), registry.import_roots.end());
        for (const auto& root : roots) {
            std::error_code ec;
            std::vector<fs::path> dirs;
            for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code ignored;
                const fs::path& dir = it->path();
                if (!it->is_directory(ignored) || dir.filename().native().contains(kStagingInfix)) continue;
                // Below our own directory a game without a manifest is still ours (and repairable).
                if (load_manifest(dir) || (root == roots.front() && (fs::exists(dir / kManifestName, ignored) || has_game(dir)))) dirs.push_back(dir);
            }
            std::ranges::sort(dirs);
            for (const auto& d : dirs) add(d);
        }
        for (const auto& d : registry.directories)
            if (has_game(d)) add(d);
    } catch (const std::exception& e) {
        log::error(log::Cat::Installer, "listing installations: {}", e.what());
    }
    return out;
}

Result register_directory(const Paths& paths, const fs::path& game_dir) {
    try {
        std::error_code ec;
        const fs::path dir = fs::canonical(game_dir, ec);
        if (ec || !fs::is_directory(dir, ec)) return {Error::NotFound, std::format("\"{}\" is not a directory.", game_dir.string()), {}};
        if (!holds_game(dir)) return {Error::NotIronJohn, std::format("\"{}\" does not contain an installed game: the {} of the 1998 disc and the other game files are expected there.", dir.string(), kMainArchive), {}};
        if (!valid_utf8(dir.native())) return {Error::Io, "The directory name is not valid UTF-8.", {}};
        const auto known = list_installations(paths);
        if (const auto it = std::ranges::find(known, dir, &Installation::game_dir); it != known.end()) return {Error::None, {}, *it};
        Registry registry = load_registry(paths);
        registry.directories.push_back(dir.string());
        if (!save_registry(paths, registry)) return {Error::Io, std::format("The list of installations in \"{}\" cannot be written.", paths.data.string()), {}};
        log::info(log::Cat::Installer, "registered {}", dir.string());
        return {Error::None, {}, describe(paths, dir)};
    } catch (const std::exception& e) {
        return {Error::Io, e.what(), {}};
    }
}
} // namespace ijh::installer
