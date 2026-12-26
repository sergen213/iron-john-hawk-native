#pragma once
// Menus, dialogs, the picture and what is drawn on it, the pointer, and the way from the start of the program to a level. Addresses in brackets are those of
// the original function. What belongs to the machine lies behind screens_platform.h.
#include <cstddef>
#include <cstdint>
#include <span>
#include "port/data.h"
#include "port/port.h"
#include "port/resources.h"
#include "port/screens_platform.h"
#include "port/script_rehearsal.h"

namespace ijh::port::screen {
using resource::Surface;

#pragma pack(push, 1)
struct Link {                             // where the pixels of a buffer are
    platform::Picture picture;
    uint32_t is_part;                     // of another buffer, which has them
    int32_t x, y;                         // in there; always 0, because every size of the picture is a mode of the screen here
    addr whole;
};
struct Buffer {                           // something to draw to; see also Buffer in script.h
    addr pixels;                          // while it is locked
    uint32_t pitch;                       // in bytes
    int32_t w, h;
    int32_t left, top, right, bottom;     // where pictures may be drawn, with the last column and row
    int32_t locks;
    guest::Ptr<Link> link;
};
struct Canvas {                           // the most used values of the buffer that is drawn to
    uint32_t pitch;
    addr pixels;
    int32_t w, h, locks, left, top, right, bottom;
};
struct Font {
    struct Glyph { uint8_t width; uint16_t column; };
    uint8_t height;
    Glyph glyphs[128];
    uint16_t columns;                     // of the picture with all characters next to each other
    guest::Ptr<uint16_t> pixels;          // 0: nothing there
};
struct Entry {                            // of a dialog
    enum Kind : uint8_t { Panel, Button, Slider, Check, Field /* for a text */, End };
    Kind kind;
    Surface plain, marked, pressed;       // for a field, `pressed` is shown while somebody types
    Surface saved_picture;                // of a saved game, shown beside the list
    int32_t x, y, w, h;                   // 0xb1
    int32_t least, most;                  // 0xc1: of a slider
    int32_t value;                        // 0xc9: of a slider or check; for a button the key that presses it
    int32_t cursor;                       // 0xcd: in the text
    char text[200];
    int32_t unused;
};
struct EntryPlan {                        // what a dialog is made from
    Entry::Kind kind;
    addr plain, marked, pressed;          // names of pictures
    int32_t x, y, least, most, value;
    addr text;
};
struct SavedGame { uint32_t used; uint16_t length; char name[81]; Surface picture; };     // of the list for the dialogs
#pragma pack(pop)
static_assert(sizeof(Link) == 0x14 && sizeof(Buffer) == 0x28 && sizeof(Canvas) == 0x24 && sizeof(Font) == 0x187 && offsetof(Font, columns) == 0x181);
static_assert(sizeof(Entry) == 0x19d && offsetof(Entry, saved_picture) == 0x85 && offsetof(Entry, x) == 0xb1 && offsetof(Entry, text) == 0xd1);
static_assert(sizeof(EntryPlan) == 0x25 && sizeof(SavedGame) == 0x83 && offsetof(SavedGame, picture) == 0x57);

// ---- the picture (screens_canvas.cpp) -------------------------------------------------------------------------------------------------------------------
inline Buffer& shown_buffer() { return ref<Buffer>(0x512a30); }
inline Buffer& next_buffer() { return ref<Buffer>(0x512a58); }    // which show() makes visible
inline Buffer& screen_buffer() { return ref<Buffer>(0x512a80); }  // the part of it that the game draws to: all of it
inline addr& target() { return ref<addr>(0x447044); }             // the buffer that is drawn to
inline Canvas& canvas() { return ref<Canvas>(0x447048); }
constexpr int kPageWidth = 640;           // of menus and pages, also when the view of a level is wider
void lock(Buffer&);                       // [0x42ede4]
void unlock(Buffer&);                     // [0x42ee9c]
class Locked {                            // the target, for as long as this exists
public:
    Locked() : buffer_(ref<Buffer>(target())) { lock(buffer_); }
    ~Locked() { unlock(buffer_); }
    Locked(const Locked&) = delete;
    Locked& operator=(const Locked&) = delete;
private:
    Buffer& buffer_;
};

// ---- drawing (screens_drawing.cpp) ------------------------------------------------------------------------------------------------------------------------
void draw_surface(int x, int y, const Surface&, const uint16_t* palette);        // into the target, which it locks; the palette for films [0x40120c]
void draw_text(int16_t x, int16_t y, const char*, const Font&);                  // [0x42fc0c]
int text_width(const char*, const Font&);                                        // [0x42fbd4]
bool has_pixels(const Surface&);                                                 // [0x42f730]
Font* load_font(addr name);               // 0 if that fails [0x42f790]
Font* load_plain_font(addr name);         // 128 characters of 8 x 8 bits [0x42f938]
void free_font(addr);                     // [0x42fbb8]
void cut_picture(const uint16_t* from, int row, int x, int y, int w, int h, Surface& to);          // [0x42ffb0]
void start_drawing(int w, int h, uint32_t pieces, uint32_t more);                // [0x430270]
void end_drawing();                       // [0x430328]

// ---- pointer (screens_pointer.cpp) ------------------------------------------------------------------------------------------------------------------------
struct Pointer {                          // 0x469388
    int32_t y, x;                         // as of the last update
};
inline int pointer_x() { return ref<int16_t>(0x4693c4); }
inline int pointer_y() { return ref<int16_t>(0x4693c0); }
inline bool left_button() { return ref<uint8_t>(0x4693c2) & 1; }
void start_pointer();                     // [0x40bcb8]
void end_pointer();                       // [0x40bd20]
void limit_pointer(int x0, int y0, int x1, int y1);                              // [0x40c290]
void record_pointer(resource::File*);     // [0x40c2ac]
void end_recording();                     // [0x40c444]
void replay_pointer(resource::File*);     // [0x40c4c8]
void end_replay();                        // [0x40c63c]

// ---- what surrounds a level (screens_dialogs.cpp, screens_loading.cpp, screens_start.cpp) ----------------------------------------------------------------
enum FontNumber { SmallFont, TextFont, DialogFont, kFonts };
inline addr& font(FontNumber n) { return ref<addr>(0x44f010 + addr(n) * 4); }
constexpr addr kFontList = 0x44f010;

Functions canvas_functions(), drawing_functions(), pointer_functions(), dialog_functions(), loading_functions(), start_functions(), file_functions();

// ---- for the comparison (screens_trial.cpp) -----------------------------------------------------------------------------------------------------------------
// As Function::prove: a rehearsal of the real situation, and before the first one some in made-up situations.
struct Trial { rehearsal::Subject subject; void (*vary)(std::mt19937&, guest::Regs&); int variations; };
#ifdef IJH_REFERENCE
bool prove(const Trial&, guest::Call&, addr original);
const rehearsal::Table* effects();        // of the screens, on top of those of the scripts
// The same, and with it the made-up situations of related functions that play hardly calls. A difference in those counts here.
bool prove_with(std::span<const Trial> related, const Trial&, guest::Call&, addr original);
#else
// The finished program does not compare; without optimization the compiler keeps calls of these all the same.
inline bool prove(const Trial&, guest::Call&, addr) { return true; }
inline const rehearsal::Table* effects() { return nullptr; }
inline bool prove_with(std::span<const Trial>, const Trial&, guest::Call&, addr) { return true; }
#endif
template <addr Where, guest::Handler Run, uint32_t Result = 0, void (*Vary)(std::mt19937&, guest::Regs&) = nullptr, int Variations = 2000,
          void (*Outputs)(const guest::Regs&, std::vector<Function::Output>&) = nullptr>
bool proof(guest::Call& c, addr original) { return prove({{Where, Run, 0, Result, Outputs}, Vary, Variations}, c, original); }
// For what starts and stops devices: the original does it alone, and only its use shows that ours does it as well.
bool not_compared(guest::Call&, addr original);
} // namespace ijh::port::screen
