#pragma once
// Shared by the installer sources and its tests; not for other modules.
#include <atomic>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "installer/installer.h"

namespace ijh::installer::detail {
namespace fs = std::filesystem;

inline constexpr std::string_view kExeName = "IJWIN.EXE";
inline constexpr std::string_view kMainArchive = "MISC.GOB";
inline constexpr std::string_view kSettingsFile = "IronJohn.INI"; // written by the original setup; ijh-native provides its content itself
inline constexpr std::string_view kManifestName = "manifest.json";
inline constexpr std::string_view kStagingInfix = ".staging-";
inline constexpr uint64_t kHeadroom = 32u << 20;
// Media are untrusted. A CD holds less than 1 GB, so these bounds never meet a genuine one.
inline constexpr uint64_t kMaxFile = 2ull << 30, kMaxTotal = 4ull << 30;
inline constexpr size_t kMaxEntries = 20'000;

// Leaves an operation; the public functions turn it into a Result.
struct Failure : std::exception {
    Error code;
    std::string message;
    Failure(Error c, std::string m) : code(c), message(std::move(m)) {}
    const char* what() const noexcept override { return message.c_str(); }
};

struct Context {
    const std::atomic<bool>* cancel = nullptr;
    ProgressFn progress;
    std::function<void(std::string_view)> log;
    void check() const { if (cancel && *cancel) throw Failure(Error::Cancelled, "Cancelled."); }
    void line(std::string_view s) const { if (log) log(s); }
    void report(Stage stage, double fraction, std::string file = {}) const { if (progress) progress({stage, fraction, std::move(file)}); }
};

// ---- names -------------------------------------------------------------------------------------------------
std::string ascii_lower(std::string_view);
bool valid_utf8(std::string_view);
// True for absolute paths and any ".." component, with either slash.
bool has_traversal(std::string_view);
// A plain relative path with '/' separators that is safe to create below a directory of ours.
bool is_safe_relative(std::string_view);
std::string latin1_to_utf8(std::string_view);

// ---- hashing and files -------------------------------------------------------------------------------------
class Hasher { // SHA-256
public:
    Hasher();
    ~Hasher();
    Hasher(const Hasher&) = delete;
    Hasher& operator=(const Hasher&) = delete;
    void add(std::span<const uint8_t>);
    std::string hex();
private:
    void* context_;
};
struct FileHash { std::string digest; uint64_t size = 0; };
using BytesFn = std::function<void(uint64_t)>;
using Sink = std::function<void(std::span<const uint8_t>)>;
std::string sha256_of(std::span<const uint8_t>);
// nullopt with errno set on I/O errors, with errno == ECANCELED when cancelled. sync also flushes the file to disk.
std::optional<FileHash> hash_file(const fs::path&, const std::atomic<bool>* cancel = nullptr, const BytesFn& on_bytes = {}, bool sync = false);
// Creates `to` (never follows or replaces anything there) and its parent directories; body gets a sink for the content.
void write_new_file(const fs::path& to, const std::function<void(const Sink&)>& body);
std::string iso_time();
// Free bytes for unprivileged users at path or its nearest existing parent.
uint64_t free_bytes(const fs::path&);
// Test seam for "disk full"; empty = statvfs.
extern std::function<uint64_t(const fs::path&)> free_bytes_override;

// ---- known originals ---------------------------------------------------------------------------------------
struct FileEntry { std::string path; uint64_t size = 0; std::string digest; };
struct KnownFile { std::string_view path; Resource resource; uint64_t size; std::string_view digest; };
struct BytePatch { uint32_t at; uint8_t original, changed; };
// The one known pressing. Paths are those of the installed game, spelled as on the disc.
struct Catalogue {
    std::string_view id, label, region, language;
    std::string_view exe;         // SHA-256
    std::string_view volume_date; // creation time in the ISO 9660 volume descriptor
    std::span<const KnownFile> files;
    std::span<const BytePatch> patches;      // what third parties are known to have changed in the program
    std::span<const uint32_t> track_starts;  // of tracks 2 and up, then the end of the disc; in sectors
};
const Catalogue& catalogue();
extern const Catalogue* catalogue_override; // test seam: synthetic media cannot have the real hashes
const KnownFile* known_file(std::string_view path); // ignores ASCII case; nullptr when unknown

struct ProgramFile { Program state = Program::Unknown; std::string found_sha256; std::vector<uint8_t> bytes; /* the original, unless Unknown */ };
ProgramFile restore_program(std::vector<uint8_t> found);
inline constexpr uint64_t kMaxProgram = 16u << 20;

// Saved games and settings change while playing: never compared, repaired or overwritten.
bool is_user_file(std::string_view path);
bool is_required(Resource);
bool is_unused(Resource); // the original program and its libraries: ijh-native never reads them, so they are never missing
Resource resource_of(std::string_view path);
bool is_cut_short(std::string_view path, uint64_t size); // smaller than the original
enum class Match { Unknown /* no such file */, Same, Different };
Match compare_with_known(std::string_view path, uint64_t size, std::string_view sha256);

using Presence = std::map<std::string, uint64_t>; // lower-case path below the game folder -> size
std::vector<MissingResource> missing_resources(const Presence& have);
Presence presence_of(const fs::path& game_dir, bool only_game_data = false);
// Whether the files of Resource::GameData are those of the known version, by name and size. The game starts without a
// level, so a missing or damaged one is only reported as missing.
enum class DataState { None /* not one of them is there */, Known, Incomplete /* some are absent, the others fit */, Foreign /* one has another size */ };
struct DataCheck { DataState state = DataState::None; size_t missing = 0; const KnownFile* foreign = nullptr; uint64_t foreign_size = 0; };
DataCheck check_data(const Presence& have);
// Tells a game folder from one of another game that also has a MISC.GOB. A damaged copy still counts by its program.
bool holds_game(const fs::path& dir);
// Also names files whose recorded content is not that of the original.
void add_altered(std::vector<MissingResource>&, const std::vector<FileEntry>& files);
std::vector<MissingResource> lacking(const std::vector<FileEntry>& files);
std::string describe_missing(const std::vector<MissingResource>&); // "music (9 files), films (39 incomplete files)"

// ---- reading media -----------------------------------------------------------------------------------------
class ByteSource {
public:
    virtual ~ByteSource() = default;
    virtual uint64_t size() const = 0;
    virtual void read(uint64_t at, void* to, size_t count) const = 0; // all of it, or a Failure
};
using Source = std::shared_ptr<const ByteSource>;
Source open_file(const fs::path&); // regular file or block device
Source slice(Source, uint64_t at, uint64_t count);
void copy(const ByteSource&, const Sink&, const Context&);
std::vector<uint8_t> read_all(const ByteSource&, uint64_t limit);

struct SectorLayout { uint32_t stride = 2048, header = 0; bool operator==(const SectorLayout&) const = default; };
// Finds the ISO 9660 volume descriptor under every known sector format, whatever the file is called.
std::optional<SectorLayout> detect_sectors(const ByteSource&);
Source user_data(Source raw, SectorLayout); // the 2048 data bytes of each sector
struct Volume { std::string date; uint32_t sectors = 0; };
Volume read_volume(const ByteSource& data); // empty when it is no ISO 9660 volume

struct TreeFile { std::string path; uint64_t size = 0, at = 0; };
class Tree {
public:
    virtual ~Tree() = default;
    virtual Source open(const TreeFile&) const = 0;
    virtual std::optional<fs::path> native(const TreeFile&) const { return std::nullopt; }
    const TreeFile* find(std::string_view path) const; // ignores ASCII case
    std::vector<TreeFile> files; // every path is_safe_relative
protected:
    void add(TreeFile); // ignores a second spelling of the same name
private:
    std::map<std::string, size_t> index_;
};
std::shared_ptr<Tree> open_iso(Source data);
std::shared_ptr<Tree> open_directory(const fs::path&);

struct AudioTrack { int number = 0; Source pcm; /* 44.1 kHz, 16 bit, stereo */ bool big_endian = false; };
struct CueTrack { int number = 0; std::string mode; size_t file = 0; std::optional<uint32_t> index0; uint32_t index1 = 0; };
struct CueSheet { struct File { std::string name, type; }; std::vector<File> files; std::vector<CueTrack> tracks; int sessions = 1; };
CueSheet parse_cue(std::string_view text);
struct Extent { uint64_t at = 0, count = 0; };
// Where the track lies in its file. The pregap (index 00) belongs to no track; a CD player skips it as well.
Extent track_extent(const CueSheet&, size_t track, uint64_t file_size);
uint32_t sector_size(std::string_view mode); // 0 when unknown
std::optional<Source> wav_pcm(Source file); // the samples, when it has the CD format
// "Name (Track 02).bin", "track02.wav": the prefix and the number.
struct TrackName { std::string prefix; int number = 0; };
std::optional<TrackName> parse_track_name(std::string_view file_name);
std::vector<AudioTrack> loose_tracks(const fs::path& dir, std::string_view preferred_prefix, std::vector<std::string>& notes);
bool is_silent(const ByteSource&, uint64_t at, uint64_t count);
std::vector<AudioTrack> device_tracks(const fs::path& device);
bool disc_present(const fs::path& device);

// ---- archives ----------------------------------------------------------------------------------------------
// RAR 3 and 4; see rar.cpp.
struct RarFile {
    std::string name; // as written: with either slash, and not checked
    uint64_t size = 0, packed = 0, at = 0;
    uint32_t crc = 0;
    uint8_t version = 0;
    bool stored = false, solid = false, encrypted = false, link = false;
};
bool is_rar4(const ByteSource&);
class RarArchive {
public:
    explicit RarArchive(Source);
    ~RarArchive();
    const std::vector<RarFile>& files() const { return files_; }
    void extract(size_t index, const Sink&); // checks size and CRC; the sink may throw to stop early
private:
    struct State;
    Source source_;
    std::vector<RarFile> files_;
    std::unique_ptr<State> state_;
};
struct Member { std::string path; uint64_t size = 0; };
bool looks_like_archive(const fs::path&);
std::vector<Member> list_archive(const fs::path&, const Context&); // files only, checked names, without macOS debris
std::vector<uint8_t> read_member(const fs::path&, const std::string& member, size_t limit, const Context&); // its beginning
void unpack_members(const fs::path&, const std::vector<Member>&, const fs::path& to, const Context&);

// ---- media -------------------------------------------------------------------------------------------------
struct Medium {
    MediaInfo info;
    std::shared_ptr<Tree> tree;
    std::string root;              // "" or "FOLDER/": where the disc or the game lies in the tree
    bool disc_layout = false;      // PROGRAM and DATA still apart, as on the disc
    std::vector<AudioTrack> audio;
    bool temporary = false;        // the tree lies in our scratch directory, so files can be moved instead of copied
};
// Throws Failure. Without a scratch directory archives are only listed, which is enough for info.
Medium open_medium(const fs::path&, const Context&, const fs::path& scratch = {});
struct Item {
    std::string path;
    Resource resource = Resource::GameData;
    uint64_t size = 0;
    // Exactly one is set; they point into the medium.
    const TreeFile* loose = nullptr;
    const AudioTrack* track = nullptr;
};
// Everything of the game that the medium can deliver, under its path in the installed game.
std::vector<Item> items_of(const Medium&);
void write_item(const Medium&, const Item&, const fs::path& to, const Context&, const BytesFn& on_bytes);

// ---- manifest and registry --------------------------------------------------------------------------------
struct SourceRecord { std::string kind, path, program_sha256 /* as found; the imported one is the original */; uint64_t bytes = 0; };
struct Manifest {
    std::string id, imported_at, tool_version;
    GameVersion version;
    std::vector<SourceRecord> sources; // the first one is the medium of the import, the others are supplements
    std::vector<FileEntry> files;
};
std::string to_json(const Manifest&);
std::optional<Manifest> load_manifest(const fs::path& game_dir);

struct Registry { std::vector<std::string> import_roots, directories; }; // absolute paths
Registry load_registry(const Paths&);
bool save_registry(const Paths&, const Registry&);

// ---- installations -----------------------------------------------------------------------------------------
Installation describe(const Paths&, const fs::path& game_dir);
Validation validate(const fs::path& game_dir, bool full_hash, const ProgressFn&, const std::atomic<bool>* cancel);
Installation find_installation(const Paths&, const fs::path& game_dir);
} // namespace ijh::installer::detail
