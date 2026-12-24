#pragma once
// What the inspector knows about a game folder. No widgets here; everything runs on worker threads and nothing writes to the folder.
#include "formats/resources.h"
#include <atomic>
#include <functional>
#include <map>

namespace ijh::inspector {
using formats::GameFiles;
using formats::Resource;
using formats::ResourceType;

struct Blob { std::shared_ptr<const void> owner; formats::Bytes data; }; // `owner` keeps the data alive
std::optional<Blob> map_file(const std::filesystem::path&, std::string& error);

struct LevelEntry { std::string path, folder; int id = 0; };

// An opened game folder. GameFiles keeps the loose files it has read without a lock, so `files` belongs to one worker thread
// (Session::run); long scans on other threads open their own.
class Library {
public:
    static std::shared_ptr<const Library> open(const std::filesystem::path&, std::string& error);
    GameFiles files;
    std::vector<Resource> resources; // sorted by path
    std::vector<LevelEntry> levels;  // sorted by number
    formats::ScriptNames names;

    // Finds a resource by its name in a level or script; prefers the compiled form of texts, like the program.
    const Resource* find(std::string_view path) const;
    // The data stays valid as long as the blob. Unlike GameFiles::read it does not keep large loose files in memory.
    std::optional<Blob> read(const std::shared_ptr<const Library>& self, const Resource&, std::string& error) const;
    std::optional<std::filesystem::path> loose_path(const Resource&) const; // nothing for files inside of archives
    std::string location(const Resource&) const;                            // archive or file, relative to the folder

private:
    explicit Library(GameFiles f) : files(std::move(f)) {}
    std::unordered_map<std::string, size_t> index_; // normalised path
};

// Which file names which.
struct Reference { std::string from, to, how; bool missing = false; }; // normalised paths; `to` is the file that is really read
struct References {
    std::vector<Reference> list;
    std::vector<const Reference*> uses(std::string_view path) const, used_by(std::string_view path) const;
};
enum class Severity : uint8_t { Failure, Missing, Note };
struct Finding { Severity severity; std::string resource, text; };
struct Report {
    References references;
    std::vector<Finding> findings;
    size_t checked = 0; // resources
};
// Parses everything and follows all names. `progress` gets the done and all steps.
Report make_report(const std::filesystem::path& game_folder, const std::function<void(size_t, size_t)>& progress, const std::atomic<bool>& stop);
std::string report_text(const Report&);

// Copies resources to a folder of the user. Refuses to write into the game folder.
struct ExportResult { size_t written = 0; std::vector<std::string> problems; };
struct ExportOptions { bool pictures_as_png = false; }; // otherwise the files as they are
std::string export_problem(const Library&, const std::filesystem::path& target); // empty if the folder may be used
ExportResult export_resources(const std::shared_ptr<const Library>&, const std::vector<const Resource*>&, const std::filesystem::path& target, ExportOptions,
                              const std::function<void(size_t)>& progress, const std::atomic<bool>& stop);
// The picture of a resource that has one: a picture, the characters of a font, the first frame of an animation, the thumbnail of a saved game.
std::optional<formats::Image> picture_of(const GameFiles&, const Resource&, std::string& error);
} // namespace ijh::inspector
