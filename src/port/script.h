#pragma once
// The game's scripts. A module has up to 256 texts and 64 procedures; a procedure is a list of 16-bit words, instruction after instruction: line in the
// source text, number of the operation, parameters. Parameters from 20000 on name a variable. src/formats/script.h reads the files.
#include <span>
#include <string>
#include "port/data.h"
#include "port/port.h"
#include "port/search.h"
#include "port/script_rehearsal.h"

namespace ijh::port::script {
#pragma pack(push, 1)
struct Procedure { uint32_t used; uint16_t length; guest::Ptr<const int16_t> words; };        // length in words
struct Module {                           // 0x6ac bytes
    uint32_t used;
    char name[0x28];                      // of its file
    guest::Ptr<const char> texts[256];
    Procedure procedures[64];
};
struct Parameters { uint16_t count = 0; int16_t values[11]{}; };
struct Picture { uint8_t unknown[44]; };
struct PictureSlot { uint16_t next_free; guest::Ptr<char> name; Picture picture; };           // that a script has loaded
struct Buffer {                           // that a script can draw to
    union { uint16_t next_free; addr pixels; };
    uint32_t pitch;                       // in bytes
    uint32_t width, height;
    uint8_t unknown_10[24];
};
#pragma pack(pop)
static_assert(sizeof(Procedure) == 10 && sizeof(Module) == 0x6ac && sizeof(PictureSlot) == 50 && sizeof(Buffer) == 40);

inline Module& module(uint32_t n) { return ref<Module>(0x4f2ba0 + n * addr(sizeof(Module))); }
inline Module& global_module() { return ref<Module>(0x50ddc8); }
inline int16_t& game_variable(int n) { return ref<int16_t>(0x50d9e0 + addr(n) * 2); }         // G0 to G499

// ---- values (script_values.cpp) ----------------------------------------------------------------------
int32_t value_of(const Object& self, int16_t name);           // of a number or a variable
bool assign(Object& self, int16_t name, int16_t value);       // false: it cannot be changed
void show_animation(Object&, uint8_t animation);
int random();
const Parameters& parameters();           // of the running procedure

// ---- geometry of the scripts (script_values.cpp) -------------------------------------------------------
inline int distance(int x0, int y0, int x1, int y1) { return flat_distance(x0, y0, x1, y1); }
int direction(int x, int y);              // 0 to 7, 0 is up, clockwise
int angle(int16_t x, int16_t y);          // 0 to 359, 0 is up, clockwise
double flattened(double angle);           // as the view shows an angle on the floor; radians
int between(int16_t value, int16_t one_end, int16_t other_end);
double volume_at(int x, int y);           // of a sound at a place of the map picture, 0 to 100 (script_step.cpp)

// ---- running (script.cpp) --------------------------------------------------------------------------------
void run_procedure(Object& self, const Module&, int procedure, const Parameters*);
void run_own_procedure(Object& self, int procedure, const Parameters*);
enum Event { Create, Destroy, Update, Strike, Struck, Draw, Restore };   // the rest is up to the scripts
void tell(Object&, int event, const Parameters&);             // runs what the object has for this event

// An instruction as its operation sees it.
struct Step {
    Object& self;
    const Module& module;
    const int16_t* words;                 // words[0] is the operation
    uint16_t& slot;                       // the last slot of a picture, sound or buffer in this run of the procedure
    int jump = -1;                        // goes on at this word
    bool leave = false;

    int operation() const { return uint8_t(words[0]); }
    int word(int n) const { return words[n]; }                                // the parameter itself
    int32_t full_value(int n) const { return value_of(self, words[n]); }
    int value(int n) const { return int16_t(full_value(n)); }
    void set(int n, int value) const { assign(self, words[n], int16_t(value)); }
    addr text(int n) const { return module.texts[n].value; }
};
using Operation = void (*)(Step&);
struct Entry { int number; Operation run; };
std::span<const Entry> flow_operations();      // script_flow.cpp: flow, arithmetic, variables, files
std::span<const Entry> object_operations();    // script_objects.cpp: objects, geometry, movement, paths
std::span<const Entry> place_operations();     // script_places.cpp: areas, lights, map, view
std::span<const Entry> media_operations();     // script_media.cpp: text, pictures, sound, film, dialogs

// A text of the module in the program's memory, with %d and %s filled in from the parameters that begin at words[first].
class Text {
public:
    Text(const Step&, int number, int first);
    ~Text();
    Text(const Text&) = delete;
    Text& operator=(const Text&) = delete;
    explicit operator bool() const { return at_ != 0; }
    addr at() const { return at_; }
    const char* get() const { return ptr<const char>(at_); }
    void upper_case();
private:
    addr at_;
};
addr formatted(const Object& self, const Module&, const char* pattern, const int16_t* parameters);  // the caller gives the memory back

// Rewritten functions of the original, by source file.
Functions step_functions();    // script_step.cpp
Functions object_functions();
Functions place_functions();
Functions media_functions();

std::string describe(addr function, const guest::Regs&);      // for messages of the comparison
// script_trial.cpp
int16_t some_variable(std::mt19937&, const Object& self);     // any that the object has, or a number
#ifdef IJH_REFERENCE
bool compare_made_up_procedures(const Module&, Object& self, const rehearsal::Subject&);
#else
// The finished program does not compare; without optimization the compiler keeps calls of these all the same.
inline bool compare_made_up_procedures(const Module&, Object&, const rehearsal::Subject&) { return true; }
#endif
} // namespace ijh::port::script
