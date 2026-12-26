#pragma once
// Levels: their description, geometry, objects and scripts, the way into and out of them, their state in a file, and saved games.
// Addresses in brackets are those of the original function.
#include <cstdint>
#include <string>
#include <vector>
#include "port/areas.h"
#include "port/blit.h"
#include "port/data.h"
#include "port/port.h"
#include "port/resources.h"
#include "port/script.h"

namespace ijh::port::level {
using guest::ptr;
using resource::File;
using resource::LevelText;
using resource::Surface;

// ---- the program's data about the present level ------------------------------------------------------------------------
constexpr uint16_t kNoNumber = 0xffff;                         // also: no picture, no sound, no object
constexpr int kObjects = 256, kAreas = 200, kLightAreas = 50, kLamps = 32, kTypes = 64, kMaps = 32, kTiles = 256;
inline uint16_t& number() { return ref<uint16_t>(0x51246c); }            // of the level, kNoNumber if its description has none
inline addr& name() { return ref<addr>(0x51241c); }                      // of its description, on the heap
inline Map& map_at(uint32_t n) { return ref<Map>(0x50ed20 + n * 0x1b2); }
inline uint16_t& tile(uint32_t n) { return ref<uint16_t>(0x50eb20 + n * 2); }                       // in the picture cache; 0 is none
inline guest::Ptr<Object>& followed(uint32_t n) { return ref<guest::Ptr<Object>>(0x512458 + n * 4); }  // by the view
inline uint16_t& followed_number() { return ref<uint16_t>(0x51246e); }
inline int32_t& track() { return ref<int32_t>(0x512400); }               // of the music
inline Color& ambient() { return ref<Color>(0x5124c1); }                 // light where no lamp shines
inline int32_t& pictures_shown() { return ref<int32_t>(0x512404); }      // of the level so far, counted to 2
#pragma pack(push, 1)
struct WayPoint { int16_t x, y, z; uint16_t link_count, links[8]; };     // for objects that look for a way
struct AreaCounts { int32_t light_areas, areas, way_points; int16_t unknown; uint16_t sounds; };
#pragma pack(pop)
static_assert(sizeof(WayPoint) == 0x18 && sizeof(AreaCounts) == 16);
inline WayPoint& way_point(int32_t n) { return ref<WayPoint>(0x47c8d8 + addr(n) * addr(sizeof(WayPoint))); }
inline AreaCounts& counts() { return ref<AreaCounts>(0x4e3c08); }        // of what the level's files have brought
inline uint16_t& animation_sound(uint32_t n) { return ref<uint16_t>(0x4693e0 + n * 2); }
inline Mask& mask_of(Area& a) { return reinterpret_cast<Mask&>(a.mask); }

// What scripts have loaded or made: slots in use, and a list of the free ones that begins with the last freed.
constexpr uint32_t kPictureSlots = 256, kSoundSlots = 256, kBufferSlots = 8, kGameVariables = 500;
inline script::PictureSlot& picture_slot(uint32_t n) { return ref<script::PictureSlot>(0x4eefc0 + n * addr(sizeof(script::PictureSlot))); }
inline uint16_t& sound_slot(uint32_t n) { return ref<uint16_t>(0x50d7e0 + n * 2); }                 // number of the sound, or the next free slot
inline script::Buffer& buffer_slot(uint32_t n) { return ref<script::Buffer>(0x50d6a0 + n * addr(sizeof(script::Buffer))); }
inline uint16_t& free_picture_slot() { return ref<uint16_t>(0x50e5aa); }
inline uint16_t& free_sound_slot() { return ref<uint16_t>(0x50e5a6); }
inline uint16_t& free_buffer_slot() { return ref<uint16_t>(0x50e5a4); }

// The picture while a level is loaded, and its bar.
inline Surface& loading_picture() { return ref<Surface>(0x5123b8); }
inline uint32_t& has_loading_picture() { return ref<uint32_t>(0x5123e4); }
struct BarPlace { int32_t x, y; };
inline BarPlace& bar_place() { return ref<BarPlace>(0x5123f8 + 0); }
static_assert(sizeof(BarPlace) == 8);
constexpr BarPlace kUsualBar{0x106, 0xcb}, kBarOnPicture{0x1d2, 0x149};
constexpr int32_t kUnknownSize = 0x1400000;
inline int32_t& load_size() { return ref<int32_t>(0x512408); }           // how much is read for the level, once that is known

// ---- folders and names: levels_folders.cpp ------------------------------------------------------------------------------
std::string with_backslash(std::string folder);
std::string with_extension(std::string path, const char* extension);     // [0x407748]
std::string level_state_folder();                                        // IJDATA, for the levels that the hero has left
std::string level_state_file(uint16_t number);
std::string saved_game_folder(int slot);
bool is_folder(const char* path);                                        // [0x4072ec]
bool make_folders(const char* path);                                     // and those around it; false if the last one is there already [0x40733c]
bool remove_folder(const char* path);                                    // with all that is in it [0x4073d4]
bool remove_files(const std::string& pattern);                           // [0x407688]
bool copy_files(const std::string& pattern, const std::string& to_folder);   // [0x4074a0]
std::string first_free_name(const char* pattern);                        // with a number that no file has yet [0x407848]

// ---- the description: levels_reader.cpp ------------------------------------------------------------------------------------
struct TextUse { bool compiled, compiles; uint32_t version; };           // read the compiled form; otherwise write it while the text is read
void open_text(LevelText&, char* name, TextUse);                         // [0x404d20]
void close_text(LevelText&);                                             // [0x404f20]
constexpr addr kLevelKeywords = 0x446fb0;                                // the original's list
constexpr int32_t kLevelKeywordCount = 28;
enum Keyword : int8_t {                                                  // numbers in that list
    End = -1, Id, LoadScreen, Size, Gravity, StepUp, Tiles, EndTiles, AreaMask, AreaMaskOffset, MapSection, TileWidth, TileHeight, Width, Height, EndMap,
    Backdrop, Horizontal, Vertical, EndBackdrop, Handle, ObjectSection, EndObject, Script, CdTrack, Red, Green, Blue, PointLight,
};
inline int8_t& keyword() { return ref<int8_t>(0x5124c4); }               // the last one
constexpr int8_t kNoKeyword = kLevelKeywordCount;                        // the description is still at its beginning
void read_level(LevelText&, bool state_follows);                         // leaves out what the state in a file brings [0x42875c]

// ---- geometry: levels_geometry.cpp -----------------------------------------------------------------------------------------
void load_areas(char* name, int16_t x, int16_t y);                       // an ARM file, moved by x, y [0x412ff8]
void outline(Map&);                                                      // the lines that the view keeps away from [0x429de8]

// ---- objects and their world: levels_world.cpp --------------------------------------------------------------------------------
bool set_up_object(Object&, int type, LevelText* = nullptr);             // with what the text says about it [0x4113a8]
bool read_object(LevelText&, Object&);                                   // [0x41495c]
void skip_object(LevelText&);                                            // [0x4149d8]
void tell_restored();                                                    // all objects, after a state has been read [0x40dba4]
void default_rules();                                                    // [0x415520]
void clear_world();                                                      // [0x40c888]
void free_world();                                                       // [0x40c9a8]
void free_unwanted_types();                                              // persistent ones that the level does not need [0x41343c]
void free_persistent_types();                                            // [0x40ca40]

// ---- scripts: levels_scripts.cpp ------------------------------------------------------------------------------------------------
bool load_module(char* name, uint32_t& number);                          // or finds it; turns the name into capitals [0x41b324]
bool load_global_module(char* name);                                     // false: there is one already [0x41b388]
void clear_scripts();                                                    // [0x419324]
void free_scripts();                                                     // [0x419408]

// ---- the state in a file: levels_state.cpp ------------------------------------------------------------------------------------------
void write_state(File&);                                                 // [0x4281c4]
void read_state(File&);                                                  // [0x428428]

// ---- saved games: levels_saves.cpp ---------------------------------------------------------------------------------------------------
constexpr uint32_t kPreviewSide = 80, kPreviewBytes = kPreviewSide * kPreviewSide * 2, kLongestGameName = 80;
#pragma pack(push, 1)
struct GameInList { uint32_t used; uint16_t length; char name[81]; Surface picture; };
#pragma pack(pop)
static_assert(sizeof(GameInList) == 0x83);
void save_game(int slot, const char* name, const Surface& picture);      // [0x4298c0]
void load_game(int slot);                                                // [0x429ad8]
void list_games(GameInList*, uint32_t count);                            // [0x429558]

// ---- from one level to the next: levels_play.cpp ----------------------------------------------------------------------------------------
void enter(char* name);                                                  // [0x428ff4]
void leave();                                                            // [0x4294b4]
bool end();                                                              // when no other level follows [0x42a3f0]
uint32_t& in_level();
TextUse text_use();                                                      // as the settings want it
void end_loading();
bool step();                                                             // of the running level; true: the player has left the game [0x42b11c]

std::span<const Function> folder_functions(), reader_functions(), geometry_functions(), world_functions(), script_functions(), state_functions(), save_functions(), play_functions();
} // namespace ijh::port::level
