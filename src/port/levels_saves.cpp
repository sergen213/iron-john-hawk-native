// Saved games: a folder SAVE\00000 with SAVE.SAV (name, small picture, level and its state) and the states of all levels that the hero has left.
#include <cstring>
#include "port/levels.h"
#include "port/levels_platform.h"
#include "port/levels_trial.h"
#include "port/script_engine.h"

namespace ijh::port::level {
using namespace guest;
using namespace resource;
namespace {
constexpr const char kLevelStates[] = "*.LVL", kSaveFile[] = "\\SAVE.SAV";

void put_text(File& f, const char* text) {
    const uint16_t length = uint16_t(std::strlen(text));
    write(f, &length, sizeof length, 1);
    write(f, text, length, 1);
}
Surface small_picture(const uint8_t* pixels) {
    Surface s{};
    s.type = Surface::Plain;
    s.w = s.h = kPreviewSide;
    s.flags = 1;
    s.bytes = kPreviewBytes;
    s.pixels = allocate(s.bytes);
    std::memcpy(ptr(s.pixels), pixels, s.bytes);
    return s;
}
bool read_game(File& f, GameInList& game) {
    if (read(f, &game.length, sizeof game.length, 1) != 1 || game.length > kLongestGameName) return false;
    if (read(f, game.name, game.length, 1) != 1) return false;
    game.name[game.length] = 0;
    uint8_t pixels[kPreviewBytes];
    if (read(f, pixels, sizeof pixels, 1) != 1) return false;
    game.picture = small_picture(pixels);
    return true;
}
} // namespace

void save_game(int slot, const char* game_name, const Surface& picture) {
    const std::string folder = saved_game_folder(slot);
    if (is_folder(folder.c_str())) remove_folder(folder.c_str());
    make_folders(folder.c_str());
    std::string path = folder + kSaveFile;
    File* const f = open_file(path.data(), "wb");
    if (!f) give_up("WLD: Unable to create save game file.");
    put_text(*f, game_name);
    write(*f, ptr(picture.pixels), kPreviewBytes, 1);
    put_text(*f, ptr<char>(name()));
    outside::write_state_to(*f);
    close_file(f);
    copy_files(level_state_folder() + kLevelStates, folder);
}
void load_game(int slot) {
    outside::stop_track();
    has_loading_picture() = 0;
    bar_place() = kUsualBar;
    begin_count();
    in_level() = 1;
    clear_scripts();
    clear_world();
    default_rules();
    camera_x() = camera_y() = 0;
    outside::play_track(-1);
    outside::keep_track_playing();
    pictures_shown() = 0;
    ambient() = {0xff, 0xff, 0xff};

    const std::string folder = saved_game_folder(slot);
    if (!is_folder(folder.c_str())) give_up("WLD: Unable to open save game file.");
    remove_files(level_state_folder() + kLevelStates);
    copy_files(folder + '\\' + kLevelStates, level_state_folder());
    std::string path = folder + kSaveFile;
    File* const f = open_file(path.data(), "rb");
    if (!f) give_up("WLD: Unable to open save game file.");
    const auto name_length = read<uint16_t>(*f);
    seek(*f, int32_t(name_length + kPreviewBytes), files::FromHere);
    const auto length = read<uint16_t>(*f);
    name() = allocate(length + 1u);
    read(*f, ptr(name()), length, 1);
    ref<char>(name() + length) = 0;

    outside::begin_loading_picture();
    const engine::Shared<LevelText> text;
    open_text(*text, ptr<char>(name()), text_use());
    use_keywords(*text, kLevelKeywords, kLevelKeywordCount);
    keyword() = kNoKeyword;
    outside::read(*text, true);
    close_text(*text);
    outside::read_state_from(*f);
    close_file(f);
    end_loading();
}
// The first `count` slots. The program ends if one of them is damaged.
void list_games(GameInList* games, uint32_t count) {
    for (uint32_t n = 0; n < count; ++n) {
        GameInList& game = games[n];
        game.used = 0;
        const std::string folder = saved_game_folder(int(n));
        if (!is_folder(folder.c_str())) continue;
        std::string path = folder + kSaveFile;
        File* const f = open_file(path.data(), "rb");
        if (!f) continue;
        if (!read_game(*f, game)) give_up("WLD: Corrupted save file detected.");
        game.used = 1;
        close_file(f);
    }
}

namespace {
void what_loading_changes(const Call&, Outputs& out) { trial::add_what_scripts_change(out); trial::add_types(out); }
constexpr Function kFunctions[] = {
    {.where = 0x4298c0, .name = "save a game", .run = [](Call& c) { save_game(int(c.r.eax), ptr<char>(c.r.edx), ref<Surface>(c.r.ebx)); }, .prologue = 10, .result = 0,
     .vary = trial::vary_game_to_save, .variations = 6, .probe = [](Call&, addr) {}},
    {.where = 0x429ad8, .name = "load a game", .run = [](Call& c) { load_game(int(c.r.eax)); }, .prologue = 5, .result = 0, .outputs = what_loading_changes,
     .vary = trial::vary_game_to_load, .variations = 3, .probe = [](Call&, addr) {}, .stops_clock = true, .plays_sounds = true},
    {.where = 0x429558, .name = "list saved games", .run = [](Call& c) { list_games(ptr<GameInList>(c.r.eax), c.r.edx); }, .prologue = 5, .result = 0,
     .outputs = [](const Call& c, Outputs& out) { out.push_back({c.r.eax, c.r.edx * uint32_t(sizeof(GameInList))}); }, .vary = trial::vary_list, .variations = 6, .probe = [](Call&, addr) {}},
};
} // namespace
std::span<const Function> save_functions() { return kFunctions; }
} // namespace ijh::port::level
