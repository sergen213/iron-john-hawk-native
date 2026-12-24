#pragma once
#include <QString>
#include "installer/installer.h"

namespace ijh::launcher {
// The installer's enums in the launcher's language.
QString known_word(const std::string&); // regions and languages that the importer names
QString error_headline(installer::Error);
QString stage_name(installer::Stage);
QString media_name(const installer::MediaInfo&);          // "Archive (disc image, BIN/CUE)"
QString resource_name(installer::Resource);
QString missing_text(const installer::MissingResource&);  // what its absence means
QString program_text(installer::Program);                 // why this program cannot be started; empty for Runnable
QString edition_label(const installer::GameVersion&);
} // namespace ijh::launcher
