// Recognises what the user chose, by content rather than by name, and lists what of the game it can deliver.
#include "installer/internal.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include "core/log.h"

namespace ijh::installer {
namespace detail {
namespace {
constexpr uint64_t kMaxCue = 1u << 20;
constexpr size_t kVolumeProbe = 40 * 2448; // enough of an image for its volume descriptor in every sector format
constexpr uint32_t kRawSector = 2352;

std::string base_name(std::string_view path) { return std::string(path.substr(path.rfind('/') + 1)); }
std::string folder_of(std::string_view path) { const size_t s = path.rfind('/'); return s == path.npos ? std::string() : std::string(path.substr(0, s + 1)); }
std::string extension_of(std::string_view path) { const std::string n = ascii_lower(base_name(path)); const size_t d = n.rfind('.'); return d == n.npos ? std::string() : n.substr(d + 1); }
fs::path parent_of(const fs::path& path) { return path.has_parent_path() ? path.parent_path() : fs::path("."); }

class Memory final : public ByteSource {
public:
    explicit Memory(std::vector<uint8_t> d) : data_(std::move(d)) {}
    uint64_t size() const override { return data_.size(); }
    void read(uint64_t at, void* to, size_t count) const override {
        if (at > data_.size() || count > data_.size() - at) throw Failure(Error::InvalidData, "A file in the archive is incomplete.");
        if (count) std::memcpy(to, data_.data() + at, count);
    }
private:
    std::vector<uint8_t> data_;
};

// The files of an archive that has not been unpacked; good enough to recognise the game.
class MemberTree final : public Tree {
public:
    MemberTree(fs::path archive, const std::vector<Member>& members, Context context) : archive_(std::move(archive)), context_(std::move(context)) {
        for (const auto& m : members) add({m.path, m.size, 0});
    }
    Source open(const TreeFile& f) const override { return std::make_shared<Memory>(read_member(archive_, f.path, kMaxProgram, context_)); }
private:
    fs::path archive_;
    Context context_;
};

const TreeFile* shallowest(const Tree& tree, std::string_view name) {
    const TreeFile* best = nullptr;
    const auto depth = [](const TreeFile& f) { return std::ranges::count(f.path, '/'); };
    const std::string wanted = ascii_lower(name);
    for (const auto& f : tree.files)
        if (ascii_lower(base_name(f.path)) == wanted && (!best || depth(f) < depth(*best))) best = &f;
    return best;
}

std::string track_path(int number) { return std::format("music/track{:02}.wav", number); }

// ---- tree -> game --------------------------------------------------------------------------------------------
// Where the game lies in the tree, and whether it is a disc or an installed game.
bool locate(Medium& m) {
    const TreeFile* archive = shallowest(*m.tree, kMainArchive);
    if (!archive) return false;
    m.root = folder_of(archive->path);
    const std::string lower = ascii_lower(m.root);
    if ((lower == "data/" || lower.ends_with("/data/")) && !m.tree->find(m.root + std::string(kExeName))) {
        m.disc_layout = true;
        m.root.resize(m.root.size() - 5);
    }
    return true;
}
const TreeFile* program_of(const Medium& m) { return m.tree->find(m.root + (m.disc_layout ? "PROGRAM/" : "") + std::string(kExeName)); }

// The path in the installed game; empty for what does not belong to it: setup, drivers, and anything third parties added.
std::string installed_path(const Medium& m, std::string_view path) {
    if (!path.starts_with(m.root)) return {};
    path.remove_prefix(m.root.size());
    std::string lower = ascii_lower(path);
    if (m.disc_layout)
        for (const std::string_view folder : {"program/", "data/"})
            if (lower.starts_with(folder)) { path.remove_prefix(folder.size()); lower.erase(0, folder.size()); break; }
    if (const KnownFile* f = known_file(path)) return std::string(f->path);
    const std::string ext = extension_of(lower);
    if (lower.starts_with("save/") && (ext == "sav" || ext == "lvl")) return "SAVE/" + std::string(path.substr(5));
    return {};
}

void name_game(MediaInfo& info) {
    info.edition = catalogue().id;
    info.label = catalogue().label;
    info.region = catalogue().region;
    info.language = catalogue().language;
}

void add_notes(MediaInfo& info) {
    if (info.program == Program::Modified) info.notes.push_back("The original program in this copy was changed by somebody else. The import restores its bytes; the game does not need it.");
    else if (info.program == Program::Unknown && !info.exe_sha256.empty()) info.notes.push_back(std::format("The {} in this copy is not the original one and is left out; the game does not need it.", kExeName));
    if (info.audio_tracks == 0 && info.code == Error::None) info.notes.push_back("There is no CD audio here, so the game will have no music. A BIN/CUE image or the original CD has it.");
}

// Finds the game in the tree, checks that its data are those we know and fills in the rest of info.
void recognise(Medium& m) {
    MediaInfo& info = m.info;
    if (m.tree && locate(m)) {
        if (info.kind == MediaKind::Unknown) info.kind = m.disc_layout ? MediaKind::DiscFolder : MediaKind::GameFolder;
        if (const TreeFile* exe = program_of(m)) try {
            const ProgramFile program = restore_program(read_all(*m.tree->open(*exe), kMaxProgram));
            info.program = program.state;
            info.exe_sha256 = program.found_sha256;
        } catch (const Failure& f) {
            if (f.code != Error::InvalidData) throw; // a damaged one is left out, see write_items()
        }
        name_game(info);
    } else {
        const bool program = m.tree && shallowest(*m.tree, kExeName);
        m.tree.reset();
        if (m.audio.empty() && info.code == Error::None) throw Failure(Error::NotIronJohn, program ? "There is only a program file here, not the game. Choose the original disc, an image of it, or the installed game." : "Iron John Hawk: The Shards of Power was not found here.");
        if (info.code == Error::None) info.kind = MediaKind::MusicFolder;
        info.label = "Music only";
    }

    Presence have;
    info.required_bytes = kHeadroom;
    for (const auto& i : items_of(m)) { have.emplace(ascii_lower(i.path), i.size); info.required_bytes += i.size; }
    info.audio_tracks = int(std::ranges::count_if(have, [](const auto& f) { return f.first.starts_with("music/"); }));
    if (m.tree)
        if (const DataCheck data = check_data(have); data.foreign)
            throw Failure(Error::UnsupportedVersion, std::format("This version of the game is not supported: its {} has {} bytes, but that of the 1998 disc has {}. It is another version, or the file is damaged.", data.foreign->path, data.foreign_size, data.foreign->size));
    info.missing = missing_resources(have);
}

// ---- images --------------------------------------------------------------------------------------------------
SectorLayout need_layout(const ByteSource& raw) {
    const auto layout = detect_sectors(raw);
    if (!layout) throw Failure(Error::UnknownMedia, "The image has no CD file system. It is damaged, or not the image of a data CD.");
    return *layout;
}

std::optional<fs::path> companion(const fs::path& dir, const std::string& name) {
    std::error_code ec;
    if (const auto p = resolve_nocase(dir, name); p && fs::is_regular_file(*p, ec)) return p;
    // Sheets often keep the absolute path of the computer they were made on.
    if (const auto p = resolve_nocase(dir, base_name(name)); p && fs::is_regular_file(*p, ec)) return p;
    return std::nullopt;
}

std::string join_names(const std::vector<std::string>& names) {
    std::string out;
    for (const auto& n : names) out += (out.empty() ? "\"" : ", \"") + n + "\"";
    return out;
}

void open_cue(Medium& m, const fs::path& path) {
    const auto text = read_all(*open_file(path), kMaxCue);
    const CueSheet cue = parse_cue({reinterpret_cast<const char*>(text.data()), text.size()});
    m.info.kind = MediaKind::CueSheet;
    if (cue.sessions > 1) m.info.notes.push_back(std::format("The disc has {} sessions; the first data track is used.", cue.sessions));
    std::vector<Source> files;
    for (const auto& f : cue.files) {
        const auto found = companion(parent_of(path), f.name);
        files.push_back(found ? open_file(*found) : nullptr);
        if (found) m.info.media_bytes += files.back()->size();
        else m.info.missing_companions.push_back(f.name);
    }
    bool data = false;
    for (size_t i = 0; i < cue.tracks.size(); ++i) {
        const CueTrack& t = cue.tracks[i];
        const Source& file = files[t.file];
        if (t.mode != "audio") {
            if (data) continue;
            data = true;
            if (!file) continue;
            const Extent e = track_extent(cue, i, file->size());
            const Source raw = slice(file, e.at, e.count);
            const SectorLayout layout = need_layout(*raw);
            if (const uint32_t declared = sector_size(t.mode); declared != layout.stride) m.info.notes.push_back(std::format("The CUE sheet promises sectors of {} bytes, but the image has {}; the image was believed.", declared, layout.stride));
            m.tree = open_iso(user_data(raw, layout));
        } else if (file) try {
            const std::string& type = cue.files[t.file].type;
            const auto wav = wav_pcm(file);
            if (!wav && type != "binary" && type != "motorola") throw Failure(Error::InvalidData, std::format("Track {} has the format \"{}\", which is not supported.", t.number, type));
            const Source& pcm = wav ? *wav : file;
            const Extent e = track_extent(cue, i, pcm->size());
            m.audio.push_back({t.number, slice(pcm, e.at, e.count), !wav && type == "motorola"});
        } catch (const Failure& f) { m.info.notes.push_back(f.message); }
    }
    if (!data) m.info.notes.push_back("The CUE sheet describes a disc without a data track.");
    else if (!m.tree) {
        m.info.code = Error::MissingCompanion;
        m.info.error = std::format("The CUE sheet needs files that are missing: {}. Put them next to it and try again.", join_names(m.info.missing_companions));
    } else if (!m.info.missing_companions.empty()) m.info.notes.push_back(std::format("Files named by the CUE sheet are missing: {}. Their tracks will be missing in the game.", join_names(m.info.missing_companions)));
}

// The sheet beside an image that describes it. A track file alone says nothing about the others.
std::optional<fs::path> cue_beside(const fs::path& image) {
    std::error_code ec;
    size_t entries = 0;
    const std::string wanted = ascii_lower(image.filename().string());
    for (fs::directory_iterator it(parent_of(image), ec), end; !ec && it != end && entries < kMaxEntries; it.increment(ec), ++entries) {
        std::error_code ignored;
        if (extension_of(it->path().string()) != "cue" || !it->is_regular_file(ignored)) continue;
        try {
            const auto text = read_all(*open_file(it->path()), kMaxCue);
            for (const auto& f : parse_cue({reinterpret_cast<const char*>(text.data()), text.size()}).files)
                if (ascii_lower(base_name(f.name)) == wanted) return it->path();
        } catch (const Failure&) {} // another disc's broken sheet does not matter here
    }
    return std::nullopt;
}

// A raw image of the whole known disc: its track table is known even when the CUE sheet is lost.
bool is_known_disc(uint64_t raw_size, SectorLayout layout, const Volume& volume) {
    return layout.stride == kRawSector && volume.date == catalogue().volume_date && raw_size == uint64_t(catalogue().track_starts.back()) * kRawSector;
}

void open_plain_image(Medium& m, const fs::path& path) {
    const Source raw = open_file(path);
    m.info.kind = MediaKind::IsoImage;
    m.info.media_bytes = raw->size();
    const SectorLayout layout = need_layout(*raw);
    const Source data = user_data(raw, layout);
    m.tree = open_iso(data);
    m.audio = loose_tracks(parent_of(path), path.stem().string(), m.info.notes);
    if (!m.audio.empty()) return;
    const Volume volume = read_volume(*data);
    if (is_known_disc(raw->size(), layout, volume)) {
        const auto starts = catalogue().track_starts;
        for (size_t i = 0; i + 1 < starts.size(); ++i) m.audio.push_back({int(i) + 2, slice(raw, uint64_t(starts[i]) * kRawSector, uint64_t(starts[i + 1] - starts[i]) * kRawSector), false});
        m.info.notes.push_back("The CUE sheet of this image is missing. The track table of the known disc was used instead.");
    } else if (layout.stride == kRawSector && raw->size() / kRawSector > uint64_t(volume.sectors) + 750) { // ten seconds: more than any gap behind the data
        m.info.missing_companions.push_back(path.stem().string() + ".cue");
        m.info.notes.push_back(std::format("This image also holds CD audio, but only its CUE sheet says where, and that is missing. Put \"{}\" next to it to get the music.", m.info.missing_companions.back()));
    }
}

// ---- archives ------------------------------------------------------------------------------------------------
struct Choice { MediaKind kind = MediaKind::Unknown; /* of a disc image */ std::string main; std::vector<Member> take; };

Choice choose(const fs::path& path, const std::vector<Member>& all, const Context& context) {
    Choice out;
    const auto with = [&](std::initializer_list<std::string_view> ext) { // the shallowest, then the largest
        const Member* best = nullptr;
        const auto rank = [](const Member& x) { return std::pair(-std::ranges::count(x.path, '/'), x.size); };
        for (const auto& m : all)
            if (std::ranges::contains(ext, extension_of(m.path)) && (!best || rank(m) > rank(*best))) best = &m;
        return best;
    };
    const Member* found = with({"cue"});
    if (found) out.kind = MediaKind::CueSheet;
    else if ((found = with({"iso", "bin", "img", "mdf"}))) out.kind = MediaKind::IsoImage;
    if (found) {
        out.main = found->path;
        const std::string folder = folder_of(found->path);
        for (const auto& m : all)
            if (m.path.starts_with(folder) && std::ranges::contains(std::initializer_list<std::string_view>{"cue", "iso", "bin", "img", "mdf", "wav", "raw", "cdr"}, extension_of(m.path))) out.take.push_back(m);
        return out;
    }
    Medium listed;
    listed.tree = std::make_shared<MemberTree>(path, all, context);
    if (locate(listed)) {
        out.main = listed.root;
        for (const auto& m : all)
            if (!installed_path(listed, m.path).empty()) out.take.push_back(m);
        return out;
    }
    if (shallowest(*listed.tree, kExeName)) throw Failure(Error::NotIronJohn, "This archive only holds a program file, not the game.");
    if (with({"zip", "7z", "rar"})) throw Failure(Error::UnknownMedia, "This archive holds another archive. Unpack it first and choose the inner one.");
    throw Failure(Error::NotIronJohn, "Iron John Hawk: The Shards of Power was not found in this archive.");
}

// What can be told about a packed disc image without unpacking it.
void preview_image(Medium& m, const fs::path& path, const Choice& c, const Context& context) {
    MediaInfo& info = m.info;
    std::string image = c.main;
    std::vector<int> tracks;
    const std::string folder = folder_of(c.main);
    if (c.kind == MediaKind::CueSheet) {
        const auto text = read_member(path, c.main, kMaxCue, context);
        const CueSheet cue = parse_cue({reinterpret_cast<const char*>(text.data()), text.size()});
        const auto member = [&](const std::string& name) {
            for (const std::string& n : {folder + name, folder + base_name(name)})
                if (const auto it = std::ranges::find(c.take, ascii_lower(n), [](const Member& x) { return ascii_lower(x.path); }); it != c.take.end()) return it->path;
            return std::string();
        };
        for (const auto& f : cue.files) if (member(f.name).empty()) info.missing_companions.push_back(f.name);
        image.clear();
        for (const auto& t : cue.tracks) {
            const std::string file = member(cue.files[t.file].name);
            if (t.mode == "audio" && !file.empty()) tracks.push_back(t.number);
            if (t.mode != "audio" && image.empty()) image = file;
        }
        if (image.empty()) throw Failure(Error::MissingCompanion, std::format("The disc image in this archive is incomplete; missing: {}.", join_names(info.missing_companions)));
    } else
        for (const auto& t : c.take) if (const auto n = parse_track_name(base_name(t.path)); n && n->number > 1) tracks.push_back(n->number);

    const auto head = std::make_shared<Memory>(read_member(path, image, kVolumeProbe, context));
    const SectorLayout layout = need_layout(*head);
    const Volume volume = read_volume(*user_data(head, layout));
    if (c.kind == MediaKind::IsoImage && tracks.empty() && is_known_disc(std::ranges::find(c.take, image, &Member::path)->size, layout, volume))
        for (size_t i = 0; i + 1 < catalogue().track_starts.size(); ++i) tracks.push_back(int(i) + 2);
    info.audio_tracks = int(tracks.size());
    info.required_bytes = kHeadroom;
    for (const auto& f : catalogue().files) info.required_bytes += f.size;
    if (volume.date != catalogue().volume_date) { info.label = "Unknown disc; it is identified after unpacking"; return; }
    // A known disc has all its files; only the audio tracks can have been left out.
    name_game(info);
    Presence have;
    for (const auto& f : catalogue().files) if (f.resource != Resource::Music) have.emplace(ascii_lower(f.path), f.size);
    for (const int t : tracks) have.emplace(track_path(t), kMaxFile);
    info.missing = missing_resources(have);
}

void open_archive(Medium& m, const fs::path& path, const Context& context, const fs::path& scratch) {
    const Choice c = choose(path, list_archive(path, context), context);
    uint64_t unpacked = 0;
    for (const auto& t : c.take) unpacked += t.size;
    if (!scratch.empty()) {
        context.line(std::format("unpacking {} of the archive's files, {} bytes", c.take.size(), unpacked));
        const fs::path to = scratch / "media";
        unpack_members(path, c.take, to, context);
        m = open_medium(to / c.main, context, scratch / "inner");
        m.temporary = true;
    } else if (c.kind != MediaKind::Unknown) {
        preview_image(m, path, c, context);
        m.info.kind = c.kind;
    } else {
        m.tree = std::make_shared<MemberTree>(path, c.take, context);
        recognise(m);
    }
    m.info.inside = m.info.kind;
    m.info.kind = MediaKind::Archive;
    m.info.path = path;
    std::error_code ec;
    m.info.media_bytes = fs::file_size(path, ec);
    if (c.kind != MediaKind::Unknown) m.info.required_bytes += unpacked; // loose files are moved, not copied
}

// ---- folders and drives --------------------------------------------------------------------------------------
fs::path drive_below(const fs::path& mounted) {
    struct stat st{};
    return ::stat(mounted.c_str(), &st) == 0 && major(st.st_dev) == 11 ? fs::path(std::format("/dev/sr{}", minor(st.st_dev))) : fs::path();
}

// Whoever chose the program on the disc, or one of its two main folders, meant the disc.
fs::path disc_around(const fs::path& chosen) {
    std::error_code ec;
    const fs::path dir = fs::canonical(chosen, ec);
    const std::string name = ascii_lower(dir.filename().string());
    if (ec || (name != "program" && name != "data")) return chosen;
    const bool disc = resolve_nocase(dir.parent_path(), "PROGRAM\\PROG.FNT") && resolve_nocase(dir.parent_path(), "DATA\\" + std::string(kMainArchive));
    return disc ? dir.parent_path() : chosen;
}

void open_folder(Medium& m, const fs::path& chosen) {
    const fs::path dir = disc_around(chosen);
    m.tree = open_directory(dir);
    if (shallowest(*m.tree, kMainArchive)) {
        if (const fs::path drive = drive_below(dir); !drive.empty()) m.audio = device_tracks(drive);
        else if (!shallowest(*m.tree, "track02.wav")) m.audio = loose_tracks(dir, "", m.info.notes);
        for (const auto& f : m.tree->files) m.info.media_bytes += f.size;
        return;
    }
    std::vector<fs::path> cues, images;
    for (const auto& f : m.tree->files) {
        if (f.path.contains('/')) continue;
        const std::string ext = extension_of(f.path);
        if (ext == "cue") cues.push_back(dir / f.path);
        else if (ext == "iso" || (ext == "bin" && !parse_track_name(f.path)) || ext == "img" || ext == "mdf") images.push_back(dir / f.path);
    }
    if ((cues.empty() ? images : cues).size() > 1) throw Failure(Error::UnknownMedia, "There are several disc images in this folder. Choose one of them.");
    if (!cues.empty()) { m.tree.reset(); open_cue(m, cues.front()); }
    else if (!images.empty()) { m.tree.reset(); open_plain_image(m, images.front()); }
    else m.audio = loose_tracks(dir, "", m.info.notes);
}

bool lies_beside_the_game(const fs::path& path) {
    static constexpr std::string_view kNames[] = {"setup.exe", "autorun.exe", "autorun.inf", "ijwin.exe", "misc.gob"};
    return std::ranges::contains(kNames, ascii_lower(path.filename().string()));
}
} // namespace

Medium open_medium(const fs::path& path, const Context& context, const fs::path& scratch) {
    Medium m;
    m.info.path = path;
    std::error_code ec;
    const auto status = fs::status(path, ec);
    if (!fs::exists(status)) throw Failure(ec && ec != std::errc::no_such_file_or_directory && ec != std::errc::not_a_directory ? Error::Io : Error::NotFound, std::format("\"{}\" was not found{}.", path.string(), ec ? ": " + ec.message() : ""));
    if (fs::is_block_file(status)) {
        m.info.kind = MediaKind::CdDevice;
        const Source raw = open_file(path);
        if (!disc_present(path)) throw Failure(Error::NotFound, "There is no disc in the drive.");
        m.info.media_bytes = raw->size();
        m.tree = open_iso(user_data(raw, need_layout(*raw)));
        m.audio = device_tracks(path);
    } else if (fs::is_directory(status)) open_folder(m, path);
    else if (fs::is_regular_file(status)) {
        if (lies_beside_the_game(path)) open_folder(m, parent_of(path));
        else if (extension_of(path.string()) == "cue") open_cue(m, path);
        else if (looks_like_archive(path)) {
            open_archive(m, path, context, scratch);
            add_notes(m.info);
            return m;
        } else if (const auto cue = cue_beside(path)) open_cue(m, *cue);
        else open_plain_image(m, path);
    } else throw Failure(Error::UnknownMedia, std::format("\"{}\" is neither a file, a folder nor a drive.", path.string()));
    recognise(m);
    // An unpacked archive passes through here as well and gets its notes above.
    if (scratch.empty() || !path.native().starts_with(scratch.parent_path().native())) add_notes(m.info);
    return m;
}

std::vector<Item> items_of(const Medium& m) {
    std::vector<Item> out;
    std::map<std::string, size_t> seen;
    const auto add = [&](Item i) {
        i.resource = resource_of(i.path);
        if (seen.emplace(ascii_lower(i.path), out.size()).second) out.push_back(std::move(i));
    };
    if (m.tree)
        for (const auto& f : m.tree->files)
            if (std::string path = installed_path(m, f.path); !path.empty()) add({std::move(path), {}, f.size, &f, nullptr});
    for (const auto& t : m.audio)
        if (const std::string path = track_path(t.number); known_file(path)) add({path, {}, t.pcm->size() + 44, nullptr, &t});
    return out;
}

void write_item(const Medium& m, const Item& item, const fs::path& to, const Context& context, const BytesFn& on_bytes) {
    if (item.resource == Resource::Program) {
        const ProgramFile program = restore_program(read_all(*m.tree->open(*item.loose), kMaxProgram));
        if (program.state == Program::Unknown) throw Failure(Error::InvalidData, "not the original program; the game does not need it"); // left out
        write_new_file(to, [&](const Sink& sink) { sink(program.bytes); });
        on_bytes(program.bytes.size());
        return;
    }
    if (item.loose && m.temporary)
        if (const auto native = m.tree->native(*item.loose)) {
            std::error_code ec;
            fs::create_directories(to.parent_path(), ec);
            if (!fs::exists(to, ec) && ::rename(native->c_str(), to.c_str()) == 0) { on_bytes(item.size); return; }
        }
    write_new_file(to, [&](const Sink& sink) {
        if (item.loose) return copy(*m.tree->open(*item.loose), [&](std::span<const uint8_t> d) { sink(d); on_bytes(d.size()); }, context);
        if (item.track->pcm->size() > kMaxFile) throw Failure(Error::InvalidData, "An audio track is far longer than a CD.");
        const uint32_t n = uint32_t(item.track->pcm->size());
        std::vector<uint8_t> h;
        const auto text = [&](std::string_view s) { h.insert(h.end(), s.begin(), s.end()); };
        const auto word = [&](uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) h.push_back(uint8_t(v >> (8 * i))); };
        text("RIFF"); word(n + 36, 4); text("WAVEfmt "); word(16, 4); word(1, 2); word(2, 2); word(44100, 4); word(176400, 4); word(4, 2); word(16, 2); text("data"); word(n, 4);
        sink(h);
        std::vector<uint8_t> swapped;
        copy(*item.track->pcm, [&](std::span<const uint8_t> d) {
            on_bytes(d.size());
            if (!item.track->big_endian) return sink(d);
            swapped.assign(d.begin(), d.end());
            for (size_t i = 0; i + 1 < swapped.size(); i += 2) std::swap(swapped[i], swapped[i + 1]);
            sink(swapped);
        }, context);
    });
}
} // namespace detail

MediaInfo inspect(const std::filesystem::path& media) {
    MediaInfo failed;
    failed.path = media;
    try {
        return detail::open_medium(media, {}).info;
    } catch (const detail::Failure& f) {
        failed.code = f.code;
        failed.error = f.message;
    } catch (const std::exception& e) {
        failed.code = Error::Io;
        failed.error = e.what();
    }
    return failed;
}

std::vector<MediaInfo> detect_media() {
    namespace fs = std::filesystem;
    std::vector<MediaInfo> out;
    try {
        const auto try_medium = [&](const fs::path& p) {
            MediaInfo i = inspect(p);
            const bool good = i.code == Error::None && i.kind != MediaKind::MusicFolder;
            if (good) out.push_back(std::move(i));
            return good;
        };
        std::vector<std::string> done;
        std::error_code ec;
        for (fs::directory_iterator it("/sys/class/block", ec), end; !ec && it != end; it.increment(ec)) {
            const std::string name = it->path().filename().string();
            if (name.starts_with("sr") && detail::disc_present("/dev/" + name) && try_medium("/dev/" + name)) done.push_back("/dev/" + name);
        }
        // Mounted images, and drives that only the desktop may open.
        std::ifstream mounts("/proc/self/mounts");
        for (std::string line; std::getline(mounts, line);) {
            const size_t a = line.find(' '), b = line.find(' ', a + 1), c = line.find(' ', b + 1);
            if (c == line.npos) continue;
            const std::string device = line.substr(0, a), type = line.substr(b + 1, c - b - 1);
            if ((type != "iso9660" && type != "udf") || std::ranges::contains(done, device)) continue;
            std::string at;
            for (size_t i = a + 1; i < b; ++i) {
                if (line[i] == '\\' && i + 3 < b) { at += char((line[i + 1] - '0') * 64 + (line[i + 2] - '0') * 8 + (line[i + 3] - '0')); i += 3; }
                else at += line[i];
            }
            try_medium(at);
        }
    } catch (const std::exception& e) {
        log::error(log::Cat::Installer, "looking for discs: {}", e.what());
    }
    return out;
}
} // namespace ijh::installer
