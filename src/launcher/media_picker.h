#pragma once
#include "launcher/context.h"

namespace ijh::launcher {
// File, folder and drive choice for original media. Every function calls back only when something was chosen.
using MediaChosen = std::function<void(const std::filesystem::path&)>;
void choose_image(QWidget* parent, const MediaChosen&);
void choose_archive(QWidget* parent, const MediaChosen&);
void choose_installer(QWidget* parent, const MediaChosen&);
void choose_folder(QWidget* parent, const QString& title, const MediaChosen&);
void choose_disc(Context&, QWidget* parent, const MediaChosen&);
// Menu below the button with all kinds of original media. `known` is offered first when it still exists.
void show_media_menu(Context&, QWidget* button, const std::filesystem::path& known, const MediaChosen&);
} // namespace ijh::launcher
