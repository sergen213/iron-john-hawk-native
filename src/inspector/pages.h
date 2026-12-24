#pragma once
#include "inspector/widgets.h"

namespace ijh::inspector {
struct PageInfo { const char *title, *icon, *tip; };
extern const PageInfo page_infos[page_count];

PageBase* make_browser_page(Session&);
PageBase* make_picture_page(Session&);
PageBase* make_animation_page(Session&);
PageBase* make_sound_page(Session&);
PageBase* make_film_page(Session&);
PageBase* make_script_page(Session&);
enum class LevelMode { Map, Collision, Lighting };
PageBase* make_level_page(Session&, LevelMode);
PageBase* make_enhancement_page(Session&);
PageBase* make_save_page(Session&);
PageBase* make_report_page(Session&);
PageBase* make_page(PageId, Session&);

// Asks for a folder and what to write, then copies on a worker thread.
void open_export_dialog(QWidget* parent, Session&, std::vector<const Resource*>);
} // namespace ijh::inspector
