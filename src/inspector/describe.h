#pragma once
// Everything about one resource as text, for the browser.
#include "inspector/widgets.h"

namespace ijh::inspector {
struct Description {
    Facts facts;
    QImage picture;  // may be null
    QString content; // listing of what has no picture of its own
};
Description describe(const Library&, const Resource&);
QString coding_name(formats::Coding);
void add_level_facts(Facts&, const formats::LevelData&);
void add_state_facts(Facts&, const formats::LevelState&);
QString raw_listing(const formats::ScriptModule&); // instruction by instruction, with word positions
QString area_line(const formats::Area&, size_t index);
extern const char* const area_kinds[3];
extern const char* const direction_names[8];
} // namespace ijh::inspector
