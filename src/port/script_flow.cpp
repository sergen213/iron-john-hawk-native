// Operations of the scripts for flow, arithmetic, variables, files and timing.
#include "port/system_platform.h"
#include "port/script.h"
#include "port/script_engine.h"
#include <cstdlib>
#include <cstring>

namespace ijh::port::script {
namespace {
// ---- flow --------------------------------------------------------------------------------------------
void if_(Step& s) {
    const int a = s.value(1), b = s.value(3);
    bool holds = true;
    switch (s.value(2)) {
    case 1: holds = a < b; break;
    case 2: holds = a > b; break;
    case 3: holds = a == b; break;
    case 4: holds = a != b; break;
    case 5: holds = a <= b; break;
    case 6: holds = a >= b; break;
    default: break;
    }
    if (!holds) s.jump = s.word(4);
}
void go_to(Step& s) { s.jump = s.word(1); }
void leave(Step& s) { s.leave = true; }
void nothing(Step&) {}
void tell_message(const Text& t) {
    if (std::strstr(t.get(), "Quik")) engine::remark("a script misspells Quick");
    engine::message(t.get());
}
void error(Step& s) {
    const Text t(s, s.word(2), 3);
    if (!t) return;
    tell_message(t);
    engine::give_up("a script has found an error");
}
void warning(Step& s) { if (const Text t(s, s.word(2), 3); t) tell_message(t); }

// The parameters from `first` on, for a procedure or an event. words[1] is the number of all.
Parameters given(const Step& s, int first) {
    Parameters p;
    p.count = uint16_t(s.word(1) + 2 - first);
    for (int n = 0; n < p.count; ++n) p.values[n] = int16_t(s.value(first + n));
    return p;
}
void local_procedure(Step& s) { run_own_procedure(s.self, s.value(2), engine::Shared(given(s, 3)).operator->()); }
void global_procedure(Step& s) { run_procedure(s.self, global_module(), s.value(2), engine::Shared(given(s, 3)).operator->()); }
void event(Step& s) { tell(s.self, s.value(2), *engine::Shared(given(s, 3))); }
void target_event(Step& s) { if (s.self.target) tell(*s.self.target, s.value(2), *engine::Shared(given(s, 3))); }
void object_event(Step& s) { tell(object(s.value(2)), s.value(3), *engine::Shared(given(s, 4))); }

// ---- arithmetic: the first parameter changes; 16 bits remain --------------------------------------------
template <auto F> void change(Step& s) { s.set(1, F(s.value(1), s.value(2))); }
template <int By> void step_by(Step& s) { s.set(1, s.value(1) + By); }
void move(Step& s) { s.set(1, s.value(2)); }
void swap(Step& s) {
    const int a = s.value(1), b = s.value(2);
    s.set(1, b); s.set(2, a);
}
void absolute(Step& s) { s.set(1, std::abs(s.value(1))); }
void random_below(Step& s) { const int end = s.value(2); s.set(1, random() % end); }

// ---- variables of others ----------------------------------------------------------------------------------
void set_target_local(Step& s) { const int n = s.value(1); s.self.target->locals[n] = int16_t(s.value(2)); }
void get_target_local(Step& s) { s.set(1, s.self.target->locals[s.value(2)]); }
void number_of_variable(Step& s) { s.set(1, s.word(2) - 21000); }          // for the next two
void set_game_variable(Step& s) { const int n = s.value(1); game_variable(n) = int16_t(s.value(2)); }
void get_game_variable(Step& s) { s.set(1, game_variable(s.value(2))); }

// ---- files, and stores that last until the program ends -----------------------------------------------------
template <addr Function> void open(Step& s) {
    const engine::Shared<uint16_t> handle;
    const bool good = engine::call(Function, {.eax = s.text(s.word(2)), .edx = uint32_t(int32_t(int8_t(s.value(3)))), .ebx = handle.at()});
    s.set(1, good ? *handle : -1);
}
constexpr uint32_t kNumber = sizeof(int16_t);
void close(Step& s) { engine::call(0x4058f0, {.eax = uint16_t(s.value(1))}); }
void read(Step& s) {
    const uint32_t handle = uint16_t(s.value(2));
    const engine::Shared<int16_t> v;
    engine::call(0x405964, {.eax = v.at(), .ecx = handle, .edx = kNumber, .ebx = 1});
    s.set(1, *v);
}
void write(Step& s) {
    const engine::Shared<int16_t> v(int16_t(s.value(1)));
    engine::call(0x40593c, {.eax = v.at(), .ecx = uint16_t(s.value(2)), .edx = kNumber, .ebx = 1});
}
void delete_file(Step& s) { engine::call(0x4339c4, {.eax = s.text(s.word(1))}); }
void delete_store(Step& s) { engine::call(0x41926c, {.eax = s.text(s.word(1))}); }
constexpr addr kSettingsFile = 0x4447b8;  // its name
void read_setting(Step& s) { s.set(1, platform::read_setting_for_script(s.text(s.word(2)), s.text(s.word(3)), kSettingsFile)); }
void write_setting(Step& s) {
    const uint32_t v = uint32_t(s.value(1));
    engine::call(0x40a190, {.eax = s.text(s.word(2)), .ecx = kSettingsFile, .edx = s.text(s.word(3)), .ebx = v});
}

// ---- timing, for the developers ------------------------------------------------------------------------------
constexpr int kTicks = 72;                // of the clock in a second
uint32_t clock() { return ref<uint32_t>(0x50e8d4); }
uint32_t& load_start() { return ref<uint32_t>(0x50e8d0); }
void clear_load_time(Step&) { load_start() = clock(); }
double load_time() { return ref<double>(0x50e8c0) = (double(clock()) - double(load_start())) * (1.0 / kTicks); }
double frame_rate() {                     // over the last 16 pictures
    double sum = 0;
    for (int n = 0; n < 16; ++n) if (const uint32_t ticks = ref<uint32_t>(0x50e8e0 + addr(n) * 4)) sum += kTicks / ticks;
    return sum / 16;
}
void show_load_time(Step&) { load_time(); engine::remark("time to load"); }
void clear_load_size(Step&) { ref<int32_t>(0x4468c4) = ref<int32_t>(0x4468c8) = 0; }
void show_load_size(Step&) { engine::remark("bytes loaded"); }
void show_frame_rate(Step&) { engine::remark("frame rate"); load_time(); }
void get_frame_rate(Step& s) { s.set(1, int(frame_rate())); }

constexpr Entry kEntries[] = {
    {0, if_}, {1, go_to}, {2, go_to}, {3, leave}, {4, error}, {5, warning}, {6, nothing}, {7, nothing},
    {8, step_by<1>}, {9, step_by<-1>}, {10, move},
    {11, change<[](int a, int b) { return a + b; }>}, {12, change<[](int a, int b) { return a - b; }>}, {13, change<[](int a, int b) { return a * b; }>},
    {14, change<[](int a, int b) { return a / b; }>}, {15, change<[](int a, int b) { return a & b; }>}, {16, change<[](int a, int b) { return a | b; }>},
    {17, change<[](int a, int b) { return a ^ b; }>}, {18, change<[](int a, int b) { return a << (b & 31); }>}, {19, change<[](int a, int b) { return (a >> (b & 31)); }>},    // GCC 14 needs the outer brackets
    {20, swap}, {21, absolute}, {22, random_below}, {23, change<[](int a, int b) { return a % b; }>},
    {24, local_procedure}, {25, global_procedure}, {26, event}, {27, target_event}, {28, object_event},
    {64, set_target_local}, {65, get_target_local}, {66, number_of_variable}, {67, set_game_variable}, {68, get_game_variable},
    {159, open<0x405820>}, {160, open<0x405888>}, {161, close}, {162, read}, {163, write}, {164, delete_file}, {165, delete_store},
    {179, read_setting}, {180, write_setting},
    {181, clear_load_time}, {182, show_load_time}, {183, clear_load_size}, {184, show_load_size}, {185, nothing}, {186, nothing}, {187, show_frame_rate}, {188, get_frame_rate},
};
} // namespace
std::span<const Entry> flow_operations() { return kEntries; }
} // namespace ijh::port::script
