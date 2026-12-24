#include "formats/game_files.h"
#include <algorithm>
#include <fstream>

namespace ijh::formats {
namespace fs = std::filesystem;

std::optional<std::vector<uint8_t>> read_file(const fs::path& path, std::string& error) {
    std::error_code code;
    const auto size = fs::is_regular_file(path, code) ? fs::file_size(path, code) : 0;
    std::ifstream file(path, std::ios::binary);
    std::vector<uint8_t> data(code ? 0 : size);
    if (code || !file || !file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()))) {
        error = path.string() + ": cannot be read";
        return std::nullopt;
    }
    return data;
}

std::optional<GameFiles> GameFiles::open(const fs::path& root, std::string& error) {
    GameFiles files;
    files.root_ = root;
    std::error_code code;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, code), end; !code && it != end;
         it.increment(code)) {
        std::error_code ignored;
        if (!it->is_regular_file(ignored)) continue;
        std::string name = normalise_name(it->path().lexically_relative(root).generic_string());
        if (!name.ends_with(".gob")) { files.loose_.push_back({std::move(name), it->path()}); continue; }
        std::string reason;
        auto gob = Gob::open(it->path(), reason);
        if (gob) files.archives_.push_back({name.substr(0, name.size() - 4), it->path(), std::move(*gob)});
        else files.problems_.push_back({name, reason});
    }
    if (code) { error = root.string() + ": " + code.message(); return std::nullopt; }
    if (files.archives_.empty()) { error = root.string() + ": no usable GOB archive"; return std::nullopt; }
    std::ranges::sort(files.archives_, {}, &Archive::folder);
    std::ranges::sort(files.loose_, {}, &Loose::name);
    return files;
}

const GameFiles::Archive* GameFiles::find_archive(std::string_view folder) const {
    const auto found = std::ranges::lower_bound(archives_, folder, {}, &Archive::folder);
    return found != archives_.end() && found->folder == folder ? &*found : nullptr;
}

const GameFiles::Loose* GameFiles::find_loose(std::string_view name) const {
    const auto found = std::ranges::lower_bound(loose_, name, {}, &Loose::name);
    return found != loose_.end() && found->name == name ? &*found : nullptr;
}

std::pair<const GameFiles::Archive*, const GobEntry*> GameFiles::find_packed(const std::string& name) const {
    for (size_t end = name.rfind('\\'); end != std::string::npos && end > 0; end = name.rfind('\\', end - 1))
        if (const Archive* archive = find_archive(std::string_view(name).substr(0, end)))
            if (const GobEntry* entry = archive->gob.find(std::string_view(name).substr(end + 1))) return {archive, entry};
    return {};
}

bool GameFiles::contains(std::string_view path) const {
    const auto name = normalise_name(path);
    return find_loose(name) || find_packed(name).second;
}

std::optional<Bytes> GameFiles::read(std::string_view path) const {
    const auto name = normalise_name(path);
    if (const Loose* file = find_loose(name)) {
        const auto cached = cache_.find(name);
        if (cached != cache_.end()) return Bytes(cached->second);
        std::string error;
        auto data = read_file(file->path, error);
        if (!data) return std::nullopt;
        return Bytes(cache_.emplace(name, std::move(*data)).first->second);
    }
    if (const auto [archive, entry] = find_packed(name); entry) return archive->gob.read(*entry);
    return std::nullopt;
}

std::string GameFiles::compiled_name(std::string_view path) {
    std::string name = normalise_name(path);
    if (name.ends_with(".scr")) name.replace(name.size() - 4, 4, ".x");
    else if (name.ends_with(".txt")) name.replace(name.size() - 4, 4, ".y");
    return name;
}
} // namespace ijh::formats
