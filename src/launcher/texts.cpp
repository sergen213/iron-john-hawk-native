#include "launcher/texts.h"
#include <QCoreApplication>

namespace ijh::launcher {
namespace {
struct T { Q_DECLARE_TR_FUNCTIONS(Texts) };

QString kind_name(installer::MediaKind kind) {
    using enum installer::MediaKind;
    switch (kind) {
    case Unknown: break;
    case CdDevice: return T::tr("CD-ROM");
    case IsoImage: return T::tr("Disc image (ISO)");
    case CueSheet: return T::tr("Disc image (BIN/CUE)");
    case Archive: return T::tr("Archive");
    case DiscFolder: return T::tr("Disc contents in a folder");
    case GameFolder: return T::tr("Game folder");
    case MusicFolder: return T::tr("Music tracks only");
    }
    return T::tr("Unknown");
}
} // namespace

QString known_word(const std::string& word) {
    [[maybe_unused]] static constexpr const char* words[] = {QT_TRANSLATE_NOOP("Texts", "North America"), QT_TRANSLATE_NOOP("Texts", "English")};
    return QCoreApplication::translate("Texts", word.c_str());
}

QString error_headline(installer::Error error) {
    using enum installer::Error;
    switch (error) {
    case None: return {};
    case NotFound: return T::tr("The file or folder was not found");
    case UnknownMedia: return T::tr("This kind of file is not known");
    case NotIronJohn: return T::tr("This is not Iron John Hawk: The Shards of Power");
    case MissingCompanion: return T::tr("Part of the disc image is missing");
    case NoSpace: return T::tr("There is not enough free space");
    case ExtractFailed: return T::tr("The game files could not be unpacked");
    case Cancelled: return T::tr("Import cancelled");
    case InvalidData: return T::tr("The game files are incomplete or damaged");
    case Incompatible: return T::tr("These files do not fit this copy");
    case AlreadyImported: return T::tr("The game is already imported");
    case UnsupportedVersion: return T::tr("This version of the game program is not known");
    case Io: return T::tr("The files could not be read or written");
    }
    return {};
}

QString stage_name(installer::Stage stage) {
    using enum installer::Stage;
    switch (stage) {
    case Inspect: return T::tr("Checking the original");
    case CheckSpace: return T::tr("Checking free space");
    case Unpack: return T::tr("Unpacking the archive");
    case Extract: return T::tr("Copying the game files");
    case Music: return T::tr("Copying the music");
    case Verify: return T::tr("Verifying every file");
    case Commit: return T::tr("Finishing");
    case Done: return T::tr("Done");
    }
    return {};
}

QString media_name(const installer::MediaInfo& m) {
    return m.kind == installer::MediaKind::Archive && m.inside != installer::MediaKind::Unknown ? T::tr("%1 with: %2").arg(kind_name(m.kind), kind_name(m.inside)) : kind_name(m.kind);
}

QString resource_name(installer::Resource r) {
    using enum installer::Resource;
    switch (r) {
    case Program: return T::tr("Game program");
    case GameData: return T::tr("Game data");
    case Levels: return T::tr("Levels");
    case Sounds: return T::tr("Sounds");
    case Films: return T::tr("Films");
    case Music: return T::tr("Music");
    case Saves: return T::tr("Saved games of the disc");
    case Libraries: return T::tr("Program libraries of the publisher");
    }
    return {};
}

QString missing_text(const installer::MissingResource& m) {
    if (m.placeholder) return T::tr("Cut short or altered, as in RIP versions");
    using enum installer::Resource;
    switch (m.resource) {
    case Program: case GameData: return T::tr("Missing: the game cannot start without it");
    case Libraries: return T::tr("Missing, but not needed here");
    case Levels: case Sounds: case Music: case Films: case Saves: break;
    }
    return T::tr("Missing: %n files", nullptr, int(m.files.size()));
}

QString program_text(installer::Program p) {
    using enum installer::Program;
    switch (p) {
    case Runnable: return {};
    case Modified: return T::tr("The program in this copy was changed by somebody else, so it is not started. Importing the copy restores the original program.");
    case Unknown: break;
    }
    return T::tr("The program of this copy is not known, so it cannot be started here.");
}

QString edition_label(const installer::GameVersion& v) { return v.label.empty() ? T::tr("Unknown edition") : QString::fromStdString(v.label); }
} // namespace ijh::launcher
