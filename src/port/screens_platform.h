#pragma once
// The screen, the mouse and the settings file as the game's own code sees them. screens_platform.cpp is today's version on top of src/win32; the finished
// program needs another one of the same functions.
#include <cstdint>
#include <string>
#include "runtime/guest.h"

namespace ijh::port::platform {
// ---- pictures: 16 bits a pixel, from the top 5 of red, 6 of green and 5 of blue ---------------------------------------------------------------------
using Picture = guest::addr;              // 0: none
struct Pixels { guest::addr at; int pitch /* bytes */, w, h; };
struct Screen { Picture shown, next; };

void start_screen();                      // before the others; these three end the program if something is missing
Screen open_screen(int w, int h);
void close_screen(Picture shown);
Picture make_picture(int w, int h);       // black
void drop_picture(Picture);
Pixels lock(Picture);                     // to read and write it, until unlock
void unlock(Picture);
void show(Picture shown);                 // shows the next picture and waits for the monitor, which is the clock of the menus. The next one then has what was shown before
void copy(Picture to, Picture from, int w, int h);                // the left top corner

// ---- mouse ---------------------------------------------------------------------------------------------------------------------------------------------
struct Mouse { int16_t dx, dy; bool left, right; };               // moved since the last time, in pixels
void open_mouse();
void close_mouse();
Mouse read_mouse();

// ---- IronJohn.INI --------------------------------------------------------------------------------------------------------------------------------------
std::string setting(const char* section, const char* name, const std::string& otherwise);
int setting(const char* section, const char* name, int otherwise);

std::string command_line();
void show_error(const std::string&);      // and waits until it is closed
} // namespace ijh::port::platform
