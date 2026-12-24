#include "inspector/library.h"
#include "formats/save.h"
#include <algorithm>
#include <fcntl.h>
#include <format>
#include <fstream>
#include <ranges>
#include <set>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ijh::inspector {
using namespace formats;
namespace fs = std::filesystem;

std::optional<Blob> map_file(const fs::path& path, std::string& error) {
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    struct stat info {};
    if (fd < 0 || fstat(fd, &info) != 0 || !S_ISREG(info.st_mode)) {
        error = path.string() + ": cannot be read";
        if (fd >= 0) close(fd);
        return std::nullopt;
    }
    const auto size = static_cast<size_t>(info.st_size);
    if (!size) { close(fd); return Blob{}; }
    void* data = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (data == MAP_FAILED) { error = path.string() + ": cannot be read"; return std::nullopt; }
    return Blob{std::shared_ptr<const void>(data, [size](const void* p) { munmap(const_cast<void*>(p), size); }), Bytes(static_cast<const uint8_t*>(data), size)};
}

std::shared_ptr<const Library> Library::open(const fs::path& root, std::string& error) {
    auto files = GameFiles::open(root, error);
    if (!files) return nullptr;
    const std::shared_ptr<Library> library(new Library(std::move(*files)));
    library->resources = list_resources(library->files);
    for (size_t i = 0; i < library->resources.size(); ++i) library->index_.emplace(normalise_name(library->resources[i].path), i);
    library->names = load_script_names(library->files);
    for (const std::string& path : find_levels(library->files)) {
        LevelEntry entry{path, path.substr(0, path.rfind('\\')), 0};
        std::string ignored; // the level page and the report show it
        if (const auto data = library->files.read(GameFiles::compiled_name(path)))
            if (const auto level = parse_level(*data, ignored)) entry.id = level->id.value_or(0);
        library->levels.push_back(std::move(entry));
    }
    std::ranges::stable_sort(library->levels, {}, &LevelEntry::id);
    return library;
}

const Resource* Library::find(std::string_view path) const {
    for (const std::string& name : {GameFiles::compiled_name(path), normalise_name(path)})
        if (const auto found = index_.find(name); found != index_.end()) return &resources[found->second];
    return nullptr;
}
std::optional<fs::path> Library::loose_path(const Resource& resource) const {
    if (resource.archive >= 0) return std::nullopt;
    const std::string name = normalise_name(resource.path);
    const auto found = std::ranges::lower_bound(files.loose(), name, {}, &GameFiles::Loose::name);
    return found != files.loose().end() && found->name == name ? std::optional(found->path) : std::nullopt;
}
std::string Library::location(const Resource& resource) const {
    if (resource.archive >= 0) return files.archives()[static_cast<size_t>(resource.archive)].path.lexically_relative(files.root()).string();
    const auto path = loose_path(resource);
    return path ? path->lexically_relative(files.root()).string() : std::string();
}
std::optional<Blob> Library::read(const std::shared_ptr<const Library>& self, const Resource& resource, std::string& error) const {
    if (const auto path = loose_path(resource)) return map_file(*path, error);
    if (const auto data = files.read(resource.path)) return Blob{self, *data};
    error = resource.path + ": cannot be read";
    return std::nullopt;
}

std::vector<const Reference*> References::uses(std::string_view path) const {
    std::vector<const Reference*> result;
    for (const auto& r : list) if (r.from == path) result.push_back(&r);
    return result;
}
std::vector<const Reference*> References::used_by(std::string_view path) const {
    std::vector<const Reference*> result;
    for (const auto& r : list) if (r.to == path) result.push_back(&r);
    return result;
}

Report make_report(const fs::path& game_folder, const std::function<void(size_t, size_t)>& progress, const std::atomic<bool>& stop) {
    Report report;
    std::string error;
    const auto files = GameFiles::open(game_folder, error);
    if (!files) { report.findings.push_back({Severity::Failure, "", error}); return report; }
    for (const auto& p : files->problems()) report.findings.push_back({Severity::Failure, p.file, p.reason});
    const auto resources = list_resources(*files);
    const auto levels = find_levels(*files);
    const size_t steps = resources.size() + levels.size();
    size_t done = 0;
    const auto advance = [&] { if (++done % 16 == 0 || done == steps) progress(done, steps); };

    std::set<std::tuple<std::string, std::string, std::string>> known;
    const auto link = [&](const std::string& from, std::string_view to, std::string how, bool compiled = false) {
        std::string target = normalise_name(to);
        if (compiled && files->contains(GameFiles::compiled_name(to))) target = GameFiles::compiled_name(to);
        if (!known.emplace(from, target, how).second) return;
        const bool missing = !files->contains(target);
        report.references.list.push_back({from, std::move(target), std::move(how), missing});
    };
    // The compiled form is what the program reads and what the list of resources holds.
    const auto real = [&](std::string_view path) { const auto name = GameFiles::compiled_name(path); return files->contains(name) ? name : normalise_name(path); };

    for (const Resource& resource : resources) {
        if (stop) return report;
        std::vector<std::string> notes;
        const std::string path = normalise_name(resource.path);
        if (const auto problem = check_resource(*files, resource, notes)) report.findings.push_back({Severity::Failure, path, *problem});
        for (auto& note : notes) report.findings.push_back({Severity::Note, path, std::move(note)});
        ++report.checked;
        if (resource.type == ResourceType::script) {
            if (const auto module = load_script(*files, path, error))
                for (const ScriptReference& ref : script_references(*module)) {
                    if (ref.path.contains('%')) continue; // the script completes it while it runs
                    const auto where = std::format("procedure {}, line {}", ref.procedure, ref.line);
                    switch (ref.kind) {
                    case ScriptReference::Kind::movie: link(path, "videos\\" + ref.path, "film, " + where); break;
                    case ScriptReference::Kind::level: link(path, ref.path, "level, " + where, true); break;
                    case ScriptReference::Kind::sound: link(path, ref.path, "sound, " + where); break;
                    case ScriptReference::Kind::picture: link(path, ref.path, "picture, " + where); break;
                    }
                }
        } else if (resource.type == ResourceType::sprite) {
            if (const auto sprite = load_sprite(*files, path, error)) {
                std::set<std::string> sounds;
                for (const auto& frame : sprite->frames)
                    for (const auto& part : frame.parts)
                        if (part.kind == FramePart::Kind::sound && sounds.insert(normalise_name(part.sound)).second) link(path, "sound\\" + part.sound, "sound of a frame");
            }
        }
        advance();
    }
    for (const std::string& path : levels) {
        if (stop) return report;
        const std::string from = real(path);
        const auto data = load_level(*files, path, error);
        if (!data) { report.findings.push_back({Severity::Failure, from, error}); advance(); continue; }
        const Level& level = data->level;
        for (size_t i = 0; i < level.tiles.size(); ++i) link(from, level.tiles[i], std::format("tile {}", i + 1));
        for (const auto& mask : level.area_masks) link(from, mask.file, "areas");
        if (!level.loading_picture.empty()) link(from, level.loading_picture, "loading picture");
        if (!level.script.empty()) link(from, level.script, "global script", true);
        if (level.cd_track.value_or(-1) > 1) link(from, std::format("music\\track{:02}.wav", *level.cd_track), "music");
        for (const ObjectHandle& handle : level.handles) {
            if (!handle.script.empty()) link(from, handle.script, std::format("script of handle {}", handle.id), true);
            for (const Action& action : handle.actions)
                if (action.kind == Action::Kind::file) link(from, action.sprite, std::format("handle {}, action {}", handle.id, action.id));
        }
        for (const Placement& object : level.objects)
            if (!level.handle(object.handle)) report.findings.push_back({Severity::Failure, from, std::format("an object uses handle {}, which does not exist", object.handle)});
        advance();
    }
    std::map<std::string, std::set<std::string>> missing; // file, named by
    for (const auto& r : report.references.list) if (r.missing) missing[r.to].insert(r.from);
    for (const auto& [file, users] : missing) {
        std::string by = "not there; named by ";
        for (bool first = true; const auto& user : users) { by += (first ? "" : ", ") + user; first = false; }
        report.findings.push_back({Severity::Missing, file, by});
    }
    std::ranges::stable_sort(report.findings, {}, &Finding::severity);
    return report;
}

std::string report_text(const Report& report) {
    static constexpr std::string_view names[] = {"FAIL", "MISSING", "NOTE"};
    std::string text;
    for (const Finding& f : report.findings) text += std::format("{:<8}{}: {}\n", names[static_cast<size_t>(f.severity)], f.resource, f.text);
    return text + std::format("{} resources checked, {} references followed\n", report.checked, report.references.list.size());
}

namespace {
bool inside_game(const Library& library, const fs::path& path) { // follows links
    std::error_code code;
    const auto to = fs::weakly_canonical(fs::absolute(path, code), code), root = fs::weakly_canonical(library.files.root(), code);
    return std::ranges::mismatch(root, to).in1 == root.end();
}
} // namespace
std::string export_problem(const Library& library, const fs::path& target) {
    if (target.empty()) return "Choose a folder.";
    if (inside_game(library, target)) return "This folder belongs to the game, and the inspector never writes there.";
    std::error_code code;
    if (fs::exists(target, code) && !fs::is_directory(target, code)) return "This is a file, not a folder.";
    return {};
}

namespace {
Image glyph_sheet(const Font& font) { // the strip of the file is far too wide to look at: 16 characters in a row
    constexpr int columns = 16, gap = 2;
    const Image strip = font.to_image();
    int cell = 1;
    for (const auto& g : font.glyphs) cell = std::max(cell, g.width);
    Image sheet{columns * (cell + gap) - gap, int(font.glyphs.size()) / columns * (font.height + gap) - gap, {}};
    sheet.rgba.resize(size_t(sheet.width) * size_t(sheet.height));
    for (int i = 0; i < int(font.glyphs.size()); ++i) {
        const auto& g = font.glyphs[size_t(i)];
        for (int y = 0; y < font.height; ++y)
            for (int x = 0; x < g.width && g.x + x < strip.width; ++x)
                sheet.rgba[size_t(i / columns * (font.height + gap) + y) * size_t(sheet.width) + size_t(i % columns * (cell + gap) + x)] = strip.rgba[size_t(y) * size_t(strip.width) + size_t(g.x + x)];
    }
    return sheet;
}
} // namespace

std::optional<Image> picture_of(const GameFiles& files, const Resource& resource, std::string& error) {
    const auto data = files.read(resource.path);
    if (!data) { error = "cannot be read"; return std::nullopt; }
    switch (resource.type) {
    case ResourceType::picture: {
        const auto tga = parse_tga(*data, error);
        return tga ? std::optional(tga->to_image(true)) : std::nullopt;
    }
    case ResourceType::sprite_picture: {
        const auto picture = parse_rle(*data, error);
        return picture ? to_image(*picture, nullptr, error) : std::nullopt;
    }
    case ResourceType::font: {
        const auto font = normalise_name(resource.path).ends_with(".yaf") ? parse_yaf(*data, error) : parse_fnt(*data, error);
        return font ? std::optional(glyph_sheet(*font)) : std::nullopt;
    }
    case ResourceType::sprite: {
        const auto sprite = parse_gav(*data, error);
        if (!sprite || !sprite->frame_count) return std::nullopt;
        auto frame = compose_frame(*sprite, 0, 0, true, error);
        return frame ? std::optional(std::move(frame->image)) : std::nullopt;
    }
    case ResourceType::saved_game: {
        auto header = parse_saved_game_header(*data, error);
        return header ? std::optional(std::move(header->thumbnail)) : std::nullopt;
    }
    default: error = "has no picture"; return std::nullopt;
    }
}

ExportResult export_resources(const std::shared_ptr<const Library>& library, const std::vector<const Resource*>& chosen, const fs::path& folder, ExportOptions options,
                              const std::function<void(size_t)>& progress, const std::atomic<bool>& stop) {
    ExportResult result;
    if (auto problem = export_problem(*library, folder); !problem.empty()) { result.problems.push_back(std::move(problem)); return result; }
    for (size_t i = 0; i < chosen.size() && !stop; ++i) {
        const Resource& resource = *chosen[i];
        fs::path target = folder;
        bool safe = true;
        for (const auto part : std::views::split(resource.path, '\\')) {
            const std::string_view name(part.begin(), part.end());
            safe &= !name.empty() && name != "." && name != ".." && !name.contains('/') && !name.contains('\0');
            target /= name;
        }
        const bool drawn = options.pictures_as_png && (resource.type == ResourceType::picture || resource.type == ResourceType::sprite ||
                                                       resource.type == ResourceType::sprite_picture || resource.type == ResourceType::font);
        if (drawn) target += ".png";
        std::string error;
        std::error_code code;
        if (!safe) error = "the name is not safe for a file";
        else if (inside_game(*library, target)) error = "a link leads into the game folder";
        else if (fs::create_directories(target.parent_path(), code); code) error = code.message();
        else {
            if (drawn) {
                if (const auto image = picture_of(library->files, resource, error)) write_png(target, *image, error);
            } else if (const auto blob = library->read(library, resource, error)) {
                std::ofstream file(target, std::ios::binary);
                if (!file.write(reinterpret_cast<const char*>(blob->data.data()), static_cast<std::streamsize>(blob->data.size())) || !file.flush()) error = "cannot be written";
            }
        }
        if (error.empty()) ++result.written;
        else result.problems.push_back(resource.path + ": " + error);
        progress(i + 1);
    }
    return result;
}
} // namespace ijh::inspector
