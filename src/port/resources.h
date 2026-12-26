#pragma once
// Memory, files, pictures and animations: the data as the program keeps it, and what the parts of this subsystem offer each
// other. Addresses in brackets are those of the original function.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "port/port.h"
#include "port/resources_files.h"

namespace ijh::port::resource {
using guest::addr;
using guest::ptr;
using guest::ref;

void give_up(const std::string& message);        // the original's error message, which ends the program [0x406a7c]

// ---- memory: resources_memory.cpp -----------------------------------------------------------------------------------
// The program's own heap, because original code still uses and frees these blocks. Contents are 0 at first.
addr allocate_quietly(uint32_t bytes);           // 0 if there is none left [0x40b804]
addr allocate(uint32_t bytes);                   // [0x40b898]
void release(addr& block);                       // and clears the pointer [0x40b8f8]
int32_t& used_memory();                          // for messages; both counts are in bytes [0x40b7bc]
int32_t& free_memory();                          // supposed to be left of 14 MB [0x40b7c4]

#pragma pack(push, 1)
// ---- archives: resources_archive.cpp --------------------------------------------------------------------------------
struct ArchiveRecord {                           // of a file in an archive
    enum : uint32_t { Folder = 1, Packed = 2 };
    uint32_t flags;
    uint64_t position, stored, bytes;
    char name[0x104];
};
struct ArchiveIndex { uint64_t bytes, count; ArchiveRecord records[1]; };
struct Archive {                                 // an archive that has been opened; it stays so until the level ends
    uint32_t users;
    files::Stream stream;                        // also its number for the functions below
    char name[0x104];
    guest::Ptr<ArchiveIndex> index;
    uint32_t owns_index;                         // 0: it belongs to the same archive's first entry
};
// ---- files: resources_open.cpp --------------------------------------------------------------------------------------
struct File {
    enum Kind : uint32_t { None, Loose, InArchive, InMemory };
    uint32_t magic;
    files::Stream stream;
    Kind kind;
    uint32_t is_open;
    int32_t start;                               // in the stream
    char name[0x104];
    ArchiveRecord record;                        // of a file that is read from its archive
    int32_t position;                            // from its start
    uint32_t has_pushed, unknown_240;
    uint8_t pushed;                              // put back by unget
    addr data;                                   // of a file in memory
    uint32_t bytes;
};
// ---- pictures: resources_pictures.cpp -------------------------------------------------------------------------------
struct Surface {                                 // a picture ready to be drawn, or a sprite in the form of its file
    enum Type : uint32_t { Plain = 1, Keyed = 2, Shadow = 5, Regions = 6 };
    uint32_t type, w, h;
    int32_t origin_x, origin_y;
    uint32_t flags;                              // 1: owns its pixels
    uint32_t unused[2];
    uint32_t bytes;
    addr pixels, palette;
};
struct Picture {                                 // an entry of the picture cache, in one of two lists
    guest::Ptr<Picture> next, previous;
    uint32_t name;                               // number of its file name
    int32_t offset;                              // in that file
    uint32_t users;                              // tiles that are this picture
    uint32_t loaded, locked;
    uint32_t bytes;                              // supposed: always 512000
    Surface surface;
    uint32_t marked;
};
struct PictureName { char path[0x50]; int32_t users; };
// ---- animations: resources_animations.cpp ---------------------------------------------------------------------------
struct AnimationPart {                           // of a frame, 17 bytes
    enum Kind : uint8_t { Picture = 1, Sound, Body, Point };
    Kind kind;
    uint8_t unknown[4];
    uint16_t sound;                              // place in the list of sounds
    uint8_t unknown_07[10];
};
struct FrameBranch { uint8_t animation, direction, frame; }; // what comes after a frame; 0xff: nothing
struct AnimationFrame {
    int16_t move[3];
    AnimationPart parts[8];
    FrameBranch branches[16];                         // the first is the normal way, the others are taken when a script asks for that animation
};
struct AnimationSet {                            // one action of a type of objects; see Animation in data.h
    uint32_t used, owns_pictures, frame_count;
    guest::Ptr<AnimationFrame> frames[8];        // one list per direction
    int32_t picture_count;
    guest::Ptr<Surface> pictures;
    guest::Ptr<int32_t> shadow_numbers[8];       // per direction: the shadow of each frame
    int32_t shadow_count;
    guest::Ptr<Surface> shadows;
    guest::Ptr<int16_t[3]> shadow_places[8];     // per direction and frame: x, y and one unknown number
    addr palette;
};
struct ObjectType {                              // see ObjectClass in data.h, which begins at `animations`
    uint32_t used, persistent;                   // persistent: may stay for the next level
    uint32_t wanted;                             // by the present level, if it is persistent
    guest::Ptr<AnimationSet> animations;         // 64
    uint16_t palette_count;
    addr palettes[64];
    uint8_t unknown_112;
    uint32_t has_script, script;                 // 0x113: from here on every object of the type gets a copy
    enum EventKind : uint8_t { InAll = 1, InOwn }; // the module of the procedure
    struct { EventKind kind; int32_t procedure; } events[9];
    uint8_t unknown_148[0x23];
    int16_t variables[100];                      // 0x16b: L0 to L99 at first
    uint8_t unknown_233[0x66];
    int16_t shadow_x, shadow_y;                  // 0x299
};
// ---- the description of a level: resources_level.cpp ------------------------------------------------------------------
struct LevelText {                               // compiled (LEVEL.Y) or as text (LEVEL.TXT)
    uint32_t is_open;
    uint8_t compiled;
    uint8_t words[0x58];                         // state of the original's reader of texts
    guest::Ptr<File> in;                         // compiled
    uint32_t compiles;                           // while a text is read, write its compiled form to `out`
    guest::Ptr<File> out;
    int32_t keyword_count;
    guest::Ptr<guest::Ptr<const char>> keywords;
};
#pragma pack(pop)
static_assert(sizeof(ArchiveRecord) == 0x120 && sizeof(Archive) == 0x114 && offsetof(Archive, index) == 0x10c);
static_assert(sizeof(File) == 0x24d && offsetof(File, record) == 0x118 && offsetof(File, position) == 0x238 && offsetof(File, pushed) == 0x244);
static_assert(sizeof(Surface) == 0x2c && sizeof(Picture) == 0x50 && offsetof(Picture, surface) == 0x20 && sizeof(PictureName) == 0x54);
static_assert(sizeof(AnimationPart) == 17 && sizeof(AnimationFrame) == 0xbe && sizeof(AnimationSet) == 0x80 && offsetof(AnimationSet, pictures) == 0x30);
static_assert(offsetof(AnimationSet, shadow_places) == 0x5c && sizeof(ObjectType) == 0x29d);
static_assert(offsetof(ObjectType, has_script) == 0x113 && offsetof(ObjectType, events) == 0x11b && offsetof(ObjectType, variables) == 0x16b && offsetof(ObjectType, shadow_x) == 0x299);
static_assert(sizeof(LevelText) == 0x71 && offsetof(LevelText, in) == 0x5d && offsetof(LevelText, keywords) == 0x6d);

namespace archive {
files::Stream open(const char* path);            // 0 if there is no such file [0x4079e4]
void close(files::Stream);                       // [0x407c1c]
const ArchiveRecord* find(files::Stream, const char* name); // [0x407fdc]
const ArchiveRecord* check_and_find(files::Stream, const char* name); // reads the header first [0x408414, 0x408474]
addr read(files::Stream, const char* name, uint32_t& bytes); // [0x4084b8]
void close_all();                                // [0x40795c]
} // namespace archive

// The original copies archives that it reads from the disc to the hard disk. [0x4063b4]
void use_copy_on_disk(char* path);               // of an archive; changed to the copy's
void use_copy_of_level(const char* archive);     // [0x4065bc]

File::Kind find_file(const char* name, char* path, char* inside); // [0x41841c]
File* open_file(char* name, const char* mode);   // turns the name into capitals [0x418750]
int close_file(File*);                           // [0x418b8c]
int seek(File&, int32_t offset, uint32_t whence); // [0x418c00]
int32_t tell(const File&);                       // [0x418c58]
uint32_t read(File&, void* to, uint32_t size, uint32_t count); // [0x418c78]
int get(File&);                                  // [0x418d24]
void unget(int c, File&);                        // [0x418ed4]
void begin_count();                              // of what is read, for the loading bar [0x4180cc]
int32_t read_so_far(uint32_t what);              // 0: all, 1: read as bytes, 2: as characters [0x4180e0]
bool at_end(const File&);                        // [0x418e48]
template <class T> T read(File& f) { T v{}; read(f, &v, sizeof v, 1); return v; }

enum class PictureKind : int8_t { Tga, Sprite, OldSprite, Rle }; // numbers of the original
bool picture_kind(const char* name, PictureKind&); // by its extension [0x42f52c]
bool load(File&, PictureKind, Surface&);         // [0x42f628]
bool load_file(addr name, Surface&);             // [0x42f5b0]
bool add_picture_file(char* path, uint16_t& number); // to the cache [0x4040dc]
void remove_picture(uint32_t number);            // [0x404378]
void end_cache();                                // [0x4040c8]
void release_pixels(Surface&);                   // [0x42f718]

uint32_t write(File&, const void* from, uint32_t size, uint32_t count); // [0x418d08]

void complain(LevelText&, const std::string& message); // about the file, and ends the program [0x405708]
void use_keywords(LevelText&, addr list, int32_t count); // [0x404f5c]
int32_t next_keyword(LevelText&);                // number in the list, -1: another word or the end [0x404f88]
int32_t read_number(LevelText&);                 // [0x4051a0]
bool read_number_if_any(LevelText&, int32_t&);   // [0x405254]
int32_t read_truth(LevelText&);                  // [0x405400]
float read_decimal(LevelText&);                  // [0x405344]
addr read_text(LevelText&);                      // [0x4054b4]

bool load_animation(char* name, ObjectType&, int action); // a GAV file [0x411704]
void free_type(ObjectType&);                     // [0x40ca80]
bool read_type(LevelText&, ObjectType&);         // [0x413478]
inline ObjectType& object_type(uint32_t n) { return ref<ObjectType>(0x471fb8 + n * addr(sizeof(ObjectType))); }

// What the comparisons need: memory outside of the program's data that a function changes.
using Outputs = std::vector<Function::Output>;
inline Function::Output whole(addr text) { return {text, text ? uint32_t(std::char_traits<char>::length(ptr<char>(text))) + 1 : 0}; }

void level_text(LevelText&, Outputs&);           // everything that reading on changes
Function::Output cached_pictures();
void everything_of(const ObjectType&, Outputs&); // that freeing it changes

// The list of loaded sounds, which animations add to.
inline Function::Output sounds() { return {ref<addr>(0x50e814), ref<addr>(0x50e814) ? ref<uint32_t>(0x50e81c) * 16 : 0}; }

std::span<const Function> memory_functions(), archive_functions(), disc_functions(), file_functions(), picture_functions(), animation_functions(), level_functions(), type_functions();
} // namespace ijh::port::resource
