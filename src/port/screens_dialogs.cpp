// The main menu and the dialogs: what they are made of, how they are drawn, and what the keyboard and the mouse do there.
#include "port/screens.h"
#include "port/screens_files.h"
#include "port/script_engine.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <string>

namespace ijh::port::screen {
using namespace guest;
namespace {
struct Plan { Entry::Kind kind; const char *plain, *marked, *pressed; int x, y, key; };       // of an entry; the names of its pictures
enum Key : uint8_t { Escape = 0x01, Backspace = 0x0e, Return = 0x1c, Space = 0x39, Home = 0x47, Up = 0x48, Left = 0x4b, Right = 0x4d, EndOfLine = 0x4f, Down = 0x50, Delete = 0x53 };
constexpr Entry::Kind Panel = Entry::Panel, Button = Entry::Button, Slider = Entry::Slider, Check = Entry::Check, Field = Entry::Field;

enum MainEntry { NewGame = 1, LoadGame, Options, Credits, Quit };
constexpr Plan kMainMenu[] = {
    {Panel, "TITLE.TGA", nullptr, nullptr, 0, 0, 0},
    {Button, nullptr, "HNEWGME.TGA", "SNEWGME.TGA", 459, 207, 0x31 /* N */}, {Button, nullptr, "HLOADGME.TGA", "SLOADGME.TGA", 459, 244, 0x26 /* L */},
    {Button, nullptr, "HOPTIONS.TGA", "SOPTIONS.TGA", 459, 280, 0x18 /* O */}, {Button, nullptr, "HCREDITS.TGA", "SCREDITS.TGA", 454, 317, 0x2e /* C */},
    {Button, nullptr, "HQGME.TGA", "SQGME.TGA", 459, 353, 0x10 /* Q */}};
enum OptionsEntry { SoundVolume = 1, MusicVolume, MouseSpeed, Gore, OptionsGood, OptionsCancel };
constexpr Plan kOptions[] = {
    {Panel, "OPTIONS.TGA", nullptr, nullptr, 200, 50, 0},
    {Slider, nullptr, nullptr, nullptr, 222, 139, 0}, {Slider, nullptr, nullptr, nullptr, 222, 182, 0}, {Slider, nullptr, nullptr, nullptr, 222, 225, 0}, {Check, nullptr, nullptr, nullptr, 311, 269, 0},
    {Button, nullptr, nullptr, "OPBTN04S.TGA", 318, 317, Return}, {Button, nullptr, nullptr, "OPBTN03S.TGA", 252, 317, Escape}};
enum GamesEntry { FirstGame = 1, LastGame = 6, GamesGood, GamesCancel };       // of both dialogs for saved games
constexpr int kGames = LastGame;
constexpr Plan kLoad[] = {                // the keys of the rows are those of the digits 1 to 6
    {Panel, "LOADPNL.TGA", nullptr, nullptr, 200, 50, 0},
    {Button, nullptr, "LSBTN01H.TGA", "LSBTN01S.TGA", 213, 134, 2}, {Button, nullptr, "LSBTN02H.TGA", "LSBTN02S.TGA", 213, 156, 3}, {Button, nullptr, "LSBTN03H.TGA", "LSBTN03S.TGA", 213, 178, 4},
    {Button, nullptr, "LSBTN04H.TGA", "LSBTN04S.TGA", 213, 200, 5}, {Button, nullptr, "LSBTN05H.TGA", "LSBTN05S.TGA", 213, 222, 6}, {Button, nullptr, "LSBTN06H.TGA", "LSBTN06S.TGA", 213, 244, 7},
    {Button, nullptr, nullptr, "LSBTN07S.TGA", 215, 304, Return}, {Button, nullptr, nullptr, "LSBTN09S.TGA", 277, 304, Escape}};
constexpr Plan kSave[] = {
    {Panel, "LOADPNL.TGA", nullptr, nullptr, 200, 50, 0},
    {Field, nullptr, "LSBTN01H.TGA", "LSBTN01S.TGA", 213, 134, 0}, {Field, nullptr, "LSBTN02H.TGA", "LSBTN02S.TGA", 213, 156, 0}, {Field, nullptr, "LSBTN03H.TGA", "LSBTN03S.TGA", 213, 178, 0},
    {Field, nullptr, "LSBTN04H.TGA", "LSBTN04S.TGA", 213, 200, 0}, {Field, nullptr, "LSBTN05H.TGA", "LSBTN05S.TGA", 213, 222, 0}, {Field, nullptr, "LSBTN06H.TGA", "LSBTN06S.TGA", 213, 244, 0},
    {Button, "LSBTN08D.TGA", nullptr, "LSBTN08S.TGA", 215, 304, Return}, {Button, nullptr, nullptr, "LSBTN09S.TGA", 277, 304, Escape}};

constexpr addr kMainDialog = 0x467d76, kOptionsDialog = 0x464c80, kLoadDialog = 0x465a20, kSaveDialog = 0x466d54, kGameList = 0x466a42;
Entry* dialog(addr a) { return ptr<Entry>(a); }
SavedGame& game(int n) { return ref<SavedGame>(kGameList + addr(n * int(sizeof(SavedGame)))); }

int32_t& typing() { return ref<int32_t>(0x445fec); }               // in the marked field
int32_t& open_dialogs() { return ref<int32_t>(0x445ff0); }
addr& shown_present() { return ref<addr>(0x445ff4); }              // picture of the present place, beside the list
int32_t& pointer_shown() { return ref<int32_t>(0x445ff8); }
int32_t& marked() { return ref<int32_t>(0x445ffc); }               // entry of the uppermost dialog
char* text_before() { return ptr<char>(0x4689d4); }                // somebody clicked to change it
struct Common {                           // pictures that dialogs share, and the sound of buttons
    static constexpr addr click = 0x4688c1, slider = 0x46596c, marked_slider = 0x4659f0, tick = 0x4659c4, marked_check = 0x465998;
};
addr& typed_keys() { return ref<addr>(0x465968); }
int music_volume() { return ref<int32_t>(0x459e2c); }
constexpr const char kUnnamed[] = "Iron John Saved Game";

// ---- what others do for a dialog, by their addresses, so that a comparison notices it --------------------------------------------------------------------------
bool is_down(int key) { return ref<uint8_t>(0x468dd0 + addr(key)); }
void read_keys() { engine::call(0x40add4); }
void read_mouse() { engine::call(0x40bd8c); }
void wait_for_release(int key) { while (is_down(key)) read_keys(); }
void wait_for_button() { while (left_button()) read_mouse(); }
void click() { engine::call(0x426dfc, {.eax = Common::click}); }
void try_sound_volume(int v) { engine::call(0x426bbc, {.eax = uint32_t(v)}); }
bool take_key(char& c, uint8_t& key) {
    const engine::Shared<char> typed;
    const engine::Shared<uint8_t> code;
    if (!engine::call(0x40b71c, {.eax = typed_keys(), .edx = typed.at(), .ebx = code.at()})) return false;
    c = *typed; key = *code;
    return true;
}
void forget_typed_keys() {
    char c;
    uint8_t key;
    while (take_key(c, key)) read_keys();
}
void load_picture(const char* name, Surface& s) { // [0x408d8c]
    const engine::Shared<std::array<char, 32>> path;
    std::strcat(std::strcpy(path->data(), "MISC\\"), name);
    engine::call(0x42f5b0, {.eax = path.at(), .edx = to_guest(&s)});
}
void drop(addr picture) { engine::call(0x42f718, {.eax = picture}); }
void draw(const Entry* d, int mark, bool pressed) { engine::call(0x4090a0, {.eax = to_guest(d), .edx = uint32_t(mark), .ebx = pressed}); }
int run(const Entry* d) { return int(engine::call(0x40940c, {.eax = to_guest(d)})); }
void limit(int x0, int y0, int x1, int y1) { engine::call(0x40c290, {.eax = uint32_t(x0), .ecx = uint32_t(y1), .edx = uint32_t(y0), .ebx = uint32_t(x1)}); }
void draw_text_by_address(int x, int y, const char* text) { engine::draw_text(int16_t(x), int16_t(y), to_guest(text), font(DialogFont)); }

struct Place { int x, y; bool operator==(const Place&) const = default; };
constexpr Place kNowhere{-0x10000, 0};
Place pointer() { return {pointer_x(), pointer_y()}; }
// The dialog that was run last and where the pointer was at the end. Only when it is run again at once does the original, by the leftovers in its memory,
// know that the pointer has not moved.
struct { const Entry* dialog = nullptr; Place pointer = kNowhere; } g_last;

// ---- opening and closing -------------------------------------------------------------------------------------------------------------------------------------------
constexpr int kStep = 15, kMost = 10;     // of a slider: pixels between two values, and the last value
template <size_t N> void open(Entry* d, const Plan (&plan)[N]) { // [0x408de4]
    for (const Plan& p : plan) {
        Entry& e = *d++;
        e = {};
        e.kind = p.kind;
        // The size is that of the first picture there is.
        for (const auto& [name, picture] : {std::pair{p.pressed, &e.pressed}, {p.marked, &e.marked}, {p.plain, &e.plain}}) if (name) {
            load_picture(name, *picture);
            e.w = int(picture->w); e.h = int(picture->h);
        }
        e.x = p.x; e.y = p.y; e.value = p.key;
        if (p.kind == Slider) { e.most = kMost; e.h = 20; e.y -= 10; e.w = kMost * kStep + 10; }
        if (p.kind == Check) e.w = e.h = kStep;
    }
    d->kind = Entry::End;
    engine::call(0x40c694);               // shows the pointer
}
void close(Entry* d) { // [0x408ffc]; the pictures of saved games are never given back, as in the original
    engine::call(0x40c6ec);
    for (; d->kind != Entry::End; ++d) for (const Surface* s : {&d->plain, &d->marked, &d->pressed}) if (has_pixels(*s)) drop(to_guest(s));
}
void enter() { // [0x408c78]
    typing() = 0;
    g_last = {};
    if (++open_dialogs() == 1) {
        const engine::Shared<std::array<char, 17>> sound(std::to_array("SOUND\\CLICK1.WAV"));
        engine::call(0x426c3c, {.eax = sound.at(), .edx = Common::click});
        load_picture("OPBTN01H.TGA", ref<Surface>(Common::slider));
        load_picture("OPBTN01S.TGA", ref<Surface>(Common::marked_slider));
        load_picture("OPBTN02S.TGA", ref<Surface>(Common::tick));
        load_picture("OPBTN02H.TGA", ref<Surface>(Common::marked_check));
        typed_keys() = engine::call(0x40b698, {.eax = 0x400});
    }
    marked() = 0;
    engine::call(0x42ece4);               // the dialog is drawn over what is shown
}
void leave() { // [0x408d28]
    if (!--open_dialogs()) {
        engine::call(0x40b6e4, {.eax = typed_keys()});
        for (const addr picture : {Common::slider, Common::marked_slider, Common::tick, Common::marked_check}) drop(picture);
        engine::call(0x426dbc, {.eax = Common::click});
    }
    marked() = 0;
}
// The pointer stays in the dialog and what surrounds it, and can go everywhere on the page afterwards.
void keep_pointer_in(const Entry& panel) {
    limit(200, 50, int(panel.plain.w) + 185, int(panel.plain.h) + 35);
    engine::call(0x40c820);
}
void leave_dialog(Entry* d) { close(d); leave(); limit(0, 0, kPageWidth, canvas().h); }

// ---- drawing -----------------------------------------------------------------------------------------------------------------------------------------------------------
constexpr int kPictureX = 351, kPictureY = 244, kPresentY = 131, kTextX = 4, kTextY = 6;
void draw_picture(int x, int y, addr picture) { engine::draw_picture(x, y, picture); }
void draw_if_there(int x, int y, const Surface& s) { if (has_pixels(s)) draw_picture(x, y, to_guest(&s)); }
void draw_dialog(const Entry* d, int mark, bool pressed) {
    for (int n = 0; d->kind != Entry::End; ++d, ++n) {
        const Entry& e = *d;
        const bool is_marked = n == mark;
        const auto text = [&] { draw_text_by_address(e.x + kTextX, e.y + kTextY, e.text); };
        switch (e.kind) {
        case Panel: case Button:
            draw_if_there(e.x, e.y, !is_marked ? e.plain : pressed ? e.pressed : has_pixels(e.marked) ? e.marked : e.plain);
            text();
            if (is_marked) draw_if_there(kPictureX, kPictureY, e.saved_picture);
            break;
        case Slider: draw_picture(e.x + (e.value - e.least) * kStep, e.y + 10, is_marked ? Common::marked_slider : Common::slider); break;
        case Check:
            if (is_marked) draw_picture(e.x, e.y, Common::marked_check);
            if (e.value) draw_picture(e.x, e.y, Common::tick);
            break;
        case Field:
            if (is_marked) {
                draw_if_there(e.x, e.y, typing() ? e.pressed : e.marked);
                if (typing()) {
                    const Font& f = ref<Font>(font(DialogFont));
                    const int top = e.y + kTextY, x = int16_t(e.x + kTextX + text_width(std::string(e.text, size_t(e.cursor)).c_str(), f));
                    engine::draw_line(x, int16_t(top + f.height - 3), x, int16_t(top), engine::color(0, 0, 0));
                }
                draw_if_there(kPictureX, kPictureY, e.saved_picture);
                if (shown_present()) draw_picture(kPictureX, kPresentY, shown_present());
            }
            text();
            break;
        default: break;
        }
    }
    if (pointer_shown()) engine::call(0x40c754);
    engine::call(0x42e77c);
}

// ---- running -----------------------------------------------------------------------------------------------------------------------------------------------------------
bool can_be_marked(const Entry& e) { return e.kind != Panel && (e.kind != Button || has_pixels(e.marked)); }
bool pointed_at(const Entry& e) { return pointer_x() >= e.x && pointer_x() <= e.x + e.w && pointer_y() >= e.y && pointer_y() <= e.y + e.h; }
bool can_be_typed(char c) { return c >= ' ' && c <= '~'; }

void type(Entry& e, char c, uint8_t key) {
    constexpr size_t kMostCharacters = 79;
    size_t length = std::strlen(e.text), at = size_t(e.cursor);
    const auto erase = [&](size_t n) { std::memmove(e.text + n, e.text + n + 1, length - n); };
    switch (key) {
    case Backspace: if (at > 0) { if (at <= length) erase(at - 1); --e.cursor; } break;
    case Delete: if (at < length) erase(at); break;
    case Home: e.cursor = 0; break;
    case EndOfLine: e.cursor = int(length); break;
    case Left: if (at > 0) --e.cursor; break;
    case Right: if (at < length) ++e.cursor; break;
    default: break;
    }
    if (!can_be_typed(c)) return;
    length = std::strlen(e.text); at = size_t(e.cursor);
    if (length >= kMostCharacters || uint32_t(text_width(e.text, ref<Font>(font(DialogFont)))) >= e.marked.w - 12) return;
    if (at <= length) std::memmove(e.text + at + 1, e.text + at, length + 1 - at);
    e.text[at] = c;
    ++e.cursor;
}
void change_text(Entry& e) {
    char c;
    uint8_t key;
    if (!engine::call(0x40b70c, {.eax = typed_keys()}) || !take_key(c, key)) return;
    type(e, c, key);
    if (!is_down(Escape)) return;
    typing() = 0;
    click();
    wait_for_release(Escape);
    e.text[0] = 0; e.cursor = 0;
}

// A dialog that has just been drawn as pressed, until the key or the button is let go.
void begin_press(const Entry* d, int n) { draw(d, n, true); click(); }
int run_dialog(Entry* const d) {
    int count = 0;
    while (d[count].kind != Entry::End) ++count;
    while (!can_be_marked(d[marked()])) ++marked();
    const bool sound_slider_is_here = d == dialog(kOptionsDialog);
    const auto try_volume = [&](const Entry& e, int v) { if (sound_slider_is_here && &e == &d[SoundVolume]) try_sound_volume(v); };
    const auto mark_next = [&](int step) {
        const int before = marked();
        do {
            marked() += step;
            if (marked() < 0) marked() = count - 1;
            if (marked() >= count) marked() = 0;
        } while (marked() != before && !can_be_marked(d[marked()]));
    };
    Place seen = g_last.dialog == d && !rehearsal::active() ? g_last.pointer : kNowhere;
    const auto chosen = [&](int n) { draw(d, n, false); if (!rehearsal::active()) g_last = {d, seen}; return n; };
    for (;;) {
        draw(d, marked(), typing());
        read_keys();
        engine::call(0x40c734);           // the pointer
        if (typing()) change_text(d[marked()]);
        if (!typing()) {
            if (pointer() != seen) for (int n = 0; n < count; ++n) if (can_be_marked(d[n]) && pointed_at(d[n]) && n != marked()) { marked() = n; typing() = 0; }
            if (is_down(Up)) { mark_next(-1); draw(d, marked(), false); click(); wait_for_release(Up); }
            if (is_down(Down)) { mark_next(1); click(); draw(d, marked(), false); wait_for_release(Down); }
        }
        for (int n = 0; n < count; ++n) {
            Entry& e = d[n];
            // Return first begins to change a marked text, and Escape first ends that.
            const bool for_text = typing() ? e.value == Escape : d[marked()].kind == Field && e.value == Return;
            if (e.kind == Button && e.value && is_down(e.value) && !for_text) {
                begin_press(d, n);
                wait_for_release(e.value);
                return chosen(n);
            }
            if (!left_button() || !pointed_at(e)) continue;
            switch (e.kind) {
            case Button:
                begin_press(d, n);
                wait_for_button();
                return chosen(n);
            case Slider: {
                draw(d, n, false);
                const int v = (pointer_x() - e.x) / kStep;
                if (v == e.value) break;
                try_volume(e, e.value);   // as in the original: the volume of before
                click();
                e.value = v;
                break;
            }
            case Check: e.value = !e.value; draw(d, n, false); click(); wait_for_button(); break;
            case Field:
                if (typing()) std::strcpy(d[marked()].text, text_before());
                d[marked()].cursor = 0;
                marked() = n;
                typing() = 1;
                forget_typed_keys();
                std::strcpy(text_before(), e.text);
                break;
            default: break;
            }
        }
        if (!typing()) {
            Entry& e = d[marked()];
            switch (e.kind) {
            case Button:
                if (!is_down(Return)) break;
                begin_press(d, marked());
                wait_for_release(Return);
                return chosen(marked());
            case Field:
                if (!is_down(Return)) break;
                click();
                wait_for_release(Return);
                typing() = 1;
                forget_typed_keys();
                break;
            case Slider:
                if (is_down(Right)) {
                    e.value = std::min(e.value + 1, e.most);
                    draw(d, marked(), false);
                    try_volume(e, e.value);
                    click();
                    wait_for_release(Right);
                }
                if (is_down(Left)) {
                    e.value = std::max(e.value - 1, e.least);
                    try_volume(e, e.value);
                    click();
                    wait_for_release(Left);
                }
                break;
            case Check:
                if (!is_down(Space)) break;
                e.value = !e.value;
                draw(d, marked(), false);
                click();
                wait_for_release(Space);
                break;
            default: break;
            }
        }
        seen = pointer();
    }
}

// ---- the dialogs ---------------------------------------------------------------------------------------------------------------------------------------------------------
void list_games(Entry* d) {
    engine::call(0x429558, {.eax = kGameList, .edx = kGames});
    for (int n = 0; n < kGames; ++n) if (const SavedGame& g = game(n); g.used) {
        std::strcpy(d[FirstGame + n].text, g.name);
        d[FirstGame + n].saved_picture = g.picture;
    }
}
void open_games(Entry* d, const Plan (&plan)[9], addr present) {
    enter();
    open(d, plan);
    keep_pointer_in(d[0]);
    shown_present() = present;
    list_games(d);
}
bool choose_place(addr present, int32_t& slot, char* name) { // [0x408660]
    Entry* const d = dialog(kSaveDialog);
    open_games(d, kSave, present);
    bool good = false;
    for (;;) {
        int chosen = run(d);
        if (chosen == GamesCancel) break;
        if (chosen == GamesGood && ((chosen = marked()) < FirstGame || chosen > LastGame)) continue;
        slot = chosen - FirstGame;
        std::strcpy(name, d[chosen].text);
        good = true;
        break;
    }
    if (!*name) std::strcpy(name, kUnnamed);
    leave_dialog(d);
    return good;
}
bool choose_game(addr present, int32_t& slot) { // [0x408884]
    Entry* const d = dialog(kLoadDialog);
    open_games(d, kLoad, present);
    bool good = false;
    do {
        const int chosen = run(d);
        if (chosen == GamesCancel) break;
        slot = (chosen == GamesGood ? marked() : chosen) - FirstGame;
        good = game(slot).used;
    } while (!good);
    leave_dialog(d);
    return good;
}
void change_options() { // [0x408a30]
    Entry* const d = dialog(kOptionsDialog);
    enter();
    open(d, kOptions);
    keep_pointer_in(d[0]);
    struct Setting { int32_t& value; int entry; const char* name; };
    const Setting settings[] = {{ref<int32_t>(0x45a368), Gore, "Violence"}, {ref<int32_t>(0x45a03c), SoundVolume, "SoundVolume"},
                                {ref<int32_t>(0x459e2c), MusicVolume, "MusicVolume"}, {ref<int32_t>(0x45a360), MouseSpeed, "MouseSensitivity"}};
    for (const Setting& s : settings) d[s.entry].value = s.value;
    int chosen;
    do chosen = run(d); while (chosen != OptionsGood && chosen != OptionsCancel);
    // As in the original, a volume that was tried stays until the end of the program, even if the dialog is cancelled.
    if (chosen == OptionsGood) for (const Setting& s : settings) {
        s.value = d[s.entry].value;
        const engine::Shared<std::array<char, 24>> name;
        std::strcpy(name->data(), s.name);
        constexpr addr kSection = 0x4448cc, kFile = 0x4447b8;
        engine::call(0x40a190, {.eax = kSection, .ecx = kFile, .edx = name.at(), .ebx = uint32_t(s.value)});
    }
    leave_dialog(d);
}

void show_credits() { // [0x409e40]
    constexpr size_t kMostLines = 1000;
    constexpr int kLine = 20, kRows = 400;
    g_last = {};
    engine::call(0x417ea0, {.eax = 2});   // music
    engine::call(0x417c88, {.eax = uint32_t(music_volume())});
    const engine::Shared<std::array<char, 19>> name(std::to_array("SCRIPT\\CREDITS.TXT"));
    const engine::Shared<std::array<char, 2>> mode({'r', 0});
    const addr in = file::open(name.at(), mode.at());
    std::vector<addr> lines;
    for (std::string line; line != "<eof>" && lines.size() < kMostLines && !file::at_end(in);) {
        line.clear();
        for (char c; (c = file::get(in)) != '\n';) line += c;
        line.resize(std::min(line.size(), line.find('\r')));
        lines.push_back(engine::take_memory(uint32_t(line.size()) + 1));
        std::memcpy(ptr(lines.back()), line.c_str(), line.size() + 1);
    }
    const float end = float(int(lines.size()) * kLine + kRows);
    for (float at = -250; !is_down(Space) && !is_down(Escape) && at < end; at += 1) {
        read_keys();
        engine::call(0x42eddc);
        for (int y = 0; y < kRows; ++y) std::memset(ptr(canvas().pixels + addr(y) * canvas().pitch), 0, size_t(canvas().w) * 2);
        for (size_t n = 0; n < lines.size(); ++n) {
            const float y = float(int(n) * kLine) - at;
            if (y >= kRows || y <= -kLine) continue;
            const int width = text_width(ptr<const char>(lines[n]), ref<Font>(font(TextFont)));
            engine::draw_text(int16_t(kPageWidth / 2 - width / 2), int16_t(int(y)), lines[n], font(TextFont));
        }
        engine::call(0x42ee94);
        engine::call(0x42e77c);
    }
    for (const addr line : lines) engine::give_back(line);
    file::close(in);
}

void main_menu() { // [0x408b28]
    Entry* const d = dialog(kMainDialog);
    const auto appear = [&] { enter(); open(d, kMainMenu); };
    const auto disappear = [&] { close(d); leave(); };
    const auto play_music = [&](bool again) {
        if (again) engine::call(0x417ea0, {.eax = ~0u});
        engine::call(0x417c88, {.eax = uint32_t(music_volume())});
    };
    const auto draw_without_pointer = [&] { // into both pictures, so that none stays behind the dialog
        pointer_shown() = 0;
        draw(d, marked(), true); draw(d, marked(), true);
        pointer_shown() = 1;
    };
    appear();
    play_music(false);
    for (;;) switch (run(d)) {
    case NewGame: {
        disappear();
        const engine::Shared<std::array<char, 30>> name(std::to_array("LEVELS\\1BEACH\\BEACH\\LEVEL.TXT"));
        engine::call(0x403800, {.eax = name.at()});
        appear();
        play_music(true);
        break;
    }
    case LoadGame: {
        draw_without_pointer();
        const engine::Shared<uint32_t> slot;
        if (!engine::call(0x408884, {.eax = 0, .edx = slot.at()})) break;
        disappear();
        engine::call(0x40384c, {.eax = *slot});
        appear();
        play_music(true);
        break;
    }
    case Options: draw_without_pointer(); engine::call(0x408a30); break;
    case Credits: engine::call(0x409e40); break;
    case Quit: disappear(); return;
    default: break;
    }
}

// ---- for the comparison ----------------------------------------------------------------------------------------------------------------------------------------------------
struct Given { int32_t slot; char name[88]; };
Given& given() { static const addr a = alloc(sizeof(Given)); return ref<Given>(a); }
constexpr addr kTrialDialog = kSaveDialog;                         // room for 10 entries
void vary_dialog(std::mt19937& r, Regs& regs) {
    const auto some = [&](int from, int to) { return from + int(r() % uint32_t(to - from + 1)); };
    Entry* const d = dialog(r() % 4 ? kTrialDialog : kOptionsDialog);
    const int count = some(3, d == dialog(kTrialDialog) ? 9 : 7);
    for (int n = 0; n < count; ++n) {
        Entry& e = d[n];
        e = {};
        e.kind = n == 1 ? Entry::Kind(some(2, 4)) : n == count - 1 ? Button : Entry::Kind(some(0, 4));         // only a button ends a dialog
        for (Surface* s : {&e.plain, &e.marked, &e.pressed, &e.saved_picture}) *s = {.type = 1, .w = uint32_t(some(20, 300)), .h = uint32_t(some(5, 90)), .origin_x = 0, .origin_y = 0, .flags = r() % 4 != 0, .unused = {}, .bytes = 0, .pixels = addr(r() % 8), .palette = 0};
        e.x = some(0, 500); e.y = some(0, 350); e.w = some(10, 300); e.h = some(5, 120);
        e.most = some(1, 10); e.value = e.kind == Button ? (n == count - 1 || r() % 3 ? some(0, 1) * 27 + 1 : some(0, 60)) : some(0, e.kind == Check ? 1 : e.most);
        const int length = some(0, 40);
        for (int k = 0; k < length; ++k) e.text[k] = char(some(' ', '~'));
        e.cursor = some(0, length);
    }
    d[count].kind = Entry::End;
    marked() = some(0, 1); typing() = d[1].kind == Field && marked() == 1 && r() % 2;
    std::strcpy(text_before(), d[1].text);
    shown_present() = r() % 2 ? to_guest(&d[0].plain) : 0; pointer_shown() = r() % 2;
    ref<int16_t>(0x4693c4) = int16_t(some(0, 640)); ref<int16_t>(0x4693c0) = int16_t(some(0, 400)); ref<uint16_t>(0x4693c2) = uint16_t(r() % 2);
    regs.eax = to_guest(d); regs.edx = uint32_t(some(0, count - 1)); regs.ebx = r() % 2;
}
void whole_dialog(const Regs& r, std::vector<Function::Output>& out) { // src/game/saves.cpp runs a copy of the load dialog
    uint32_t count = 0;
    while (ptr<const Entry>(r.eax)[count].kind != Entry::End) ++count;
    out.push_back({r.eax, count * uint32_t(sizeof(Entry))});
}
void vary_games(std::mt19937& r, Regs& regs) {
    given() = {};
    open_dialogs() = int(r() % 2);
    regs.eax = r() % 2 ? kGameList : 0; regs.edx = to_guest(&given().slot); regs.ebx = to_guest(given().name);
}
void games_result(const Regs& r, std::vector<Function::Output>& out) { out.push_back({r.edx, 4}); if (r.ebx == to_guest(given().name)) out.push_back({r.ebx, sizeof(Given::name)}); }
void name_result(const Regs& r, std::vector<Function::Output>& out) { out.push_back({r.edx, 4}); out.push_back({r.ebx, sizeof(Given::name)}); }
void vary_menu(std::mt19937& r, Regs&) {
    open_dialogs() = int(r() % 2);
    for (const addr a : {0x45a368u, 0x45a03cu, 0x459e2cu, 0x45a360u}) ref<int32_t>(a) = int(r() % 11);
}
void on_run(Call& c) { c.r.eax = uint32_t(run_dialog(ptr<Entry>(c.r.eax))); }
void on_draw(Call& c) { draw_dialog(ptr<const Entry>(c.r.eax), int(c.r.edx), c.r.ebx != 0); }
void on_save(Call& c) { c.r.eax = choose_place(c.r.eax, ref<int32_t>(c.r.edx), ptr<char>(c.r.ebx)); }
void on_load(Call& c) { c.r.eax = choose_game(c.r.eax, ref<int32_t>(c.r.edx)); }
void on_options(Call&) { change_options(); }
void on_credits(Call&) { show_credits(); }
void on_menu(Call&) { main_menu(); }
bool prove_credits(Call& c, addr original) { // both write into the picture, so it is locked for them
    const Locked locked;
    return proof<0x409e40, on_credits>(c, original);
}

// Goes with them: 0x408c78 0x408d28 0x408d8c 0x408de4 0x408ffc 0x409074 0x404c84 0x404ca8 0x404ccc 0x404cf0
constexpr Function kFunctions[] = {
    {.where = 0x408660, .name = "dialog for a place to save", .run = on_save, .prologue = 7, .prove = proof<0x408660, on_save, ~0u, vary_games, 3000, name_result>},
    {.where = 0x408884, .name = "dialog for a saved game", .run = on_load, .prologue = 5, .prove = proof<0x408884, on_load, ~0u, vary_games, 3000, games_result>},
    {.where = 0x408a30, .name = "dialog for the options", .run = on_options, .prologue = 8, .result = 0, .prove = proof<0x408a30, on_options, 0, vary_menu>},
    {.where = 0x408b28, .name = "main menu", .run = on_menu, .prologue = 6, .result = 0, .prove = proof<0x408b28, on_menu, 0, vary_menu>},
    {.where = 0x4090a0, .name = "draw a dialog and show it", .run = on_draw, .prologue = 7, .result = 0, .prove = proof<0x4090a0, on_draw, 0, vary_dialog, 5000>},
    {.where = 0x40940c, .name = "run a dialog until a choice", .run = on_run, .prologue = 6, .prove = proof<0x40940c, on_run, ~0u, vary_dialog, 5000, whole_dialog>},
    {.where = 0x409e40, .name = "show the credits", .run = on_credits, .prologue = 6, .result = 0, .prove = prove_credits},
};
} // namespace
std::span<const Function> dialog_functions() { return kFunctions; }
} // namespace ijh::port::screen
