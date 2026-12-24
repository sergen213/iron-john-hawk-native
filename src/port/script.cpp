#include "port/script.h"
#include "formats/script.h"
#include "port/script_engine.h"
#include <array>
#include <cstring>
#include <format>
#include <iterator>
#include <utility>
#include <vector>

namespace ijh::port {
namespace engine {
namespace {
// Scripts run in the game's main thread only, and scopes end in reverse order.
constexpr uint32_t kStack = 1 << 16;
addr g_stack = 0;
uint32_t g_used = 0;
uint32_t with_text(addr function, std::string_view text, bool as_parameter) {
    const Scratch copy(uint32_t(text.size()) + 1);
    std::memcpy(ptr(copy.at()), text.data(), text.size());
    ref<char>(copy.at() + addr(text.size())) = 0;
    if (!as_parameter) return call(function, {}, {copy.at()});
    const Shared<std::array<char, 4>> format({'%', 's', 0, 0});
    return call(function, {}, {format.at(), copy.at()});
}
} // namespace
Scratch::Scratch(uint32_t bytes) : bytes_((bytes + 15) & ~15u) {
    if (!g_stack) g_stack = guest::alloc(kStack);
    at_ = g_used + bytes_ <= kStack ? g_stack + g_used : guest::alloc(bytes_);
    if (at_ == g_stack + g_used) g_used += bytes_; else bytes_ = 0;
}
Scratch::~Scratch() { if (bytes_) g_used -= bytes_; else guest::free(at_); }
void message(std::string_view text) { with_text(0x40697c, text, true); }
void remark(std::string_view text) { with_text(0x40697c, text, false); }
void give_up(std::string_view text) { with_text(0x406a7c, text, false); }
} // namespace engine

namespace script {
namespace {
const std::array<Operation, formats::operation_count>& operations() {
    static const auto all = [] {
        std::array<Operation, formats::operation_count> a{};
        for (const auto group : {flow_operations(), object_operations(), place_operations(), media_operations()}) for (const Entry& e : group) a[size_t(e.number)] = e.run;
        return a;
    }();
    return all;
}

void run(Object& self, const Module& module, int number, addr given) {
    const Procedure& procedure = module.procedures[number];
    uint16_t& depth = ref<uint16_t>(0x50e5a2);
    --depth;
    ref<addr>(0x4f2b20 + addr(depth) * 4) = given;
    const int16_t* const words = procedure.words.get();
    uint16_t slot = 0;
    for (int at = 0; at < procedure.length;) {
        Step step{self, module, words + at + 1, slot};
        const int operation = step.operation();
        if (operation >= formats::operation_count) break;     // damaged; the original reads past the end of its table
        if (const Operation f = operations()[size_t(operation)]) f(step);
        const formats::Operation& form = formats::operation(operation);
        if (step.jump != -1) at = step.jump;
        else at += form.min_args == form.max_args ? 2 + form.min_args : 3 + uint16_t(step.word(1));   // else the number of parameters comes first
        if (step.leave) break;
    }
    ++depth;
}
} // namespace

// While both versions are compared, what runs a procedure is called where the original has it, so that each is compared by itself.
void run_procedure(Object& self, const Module& module, int number, const Parameters* p) {
    if (!rehearsal::comparing()) run(self, module, number, guest::to_guest(p));
    else engine::call(0x41e354, {.eax = guest::to_guest(&self), .ecx = guest::to_guest(p), .edx = guest::to_guest(&module), .ebx = uint32_t(number)});
}
namespace {
void run_own(Object& self, int number, const Parameters* p) { run_procedure(self, script::module(self.module), number, p); }
void answer(Object& o, int event, const Parameters* p) {
    const Object::EventHandler& h = o.events[event];
    if (h.source == Object::EventHandler::GlobalModule) run_procedure(o, global_module(), int(h.procedure), p);
    else if (h.source != Object::EventHandler::None) run_own(o, int(h.procedure), p);
}
} // namespace
void run_own_procedure(Object& self, int number, const Parameters* p) {
    if (!rehearsal::comparing()) run_own(self, number, p);
    else engine::call(0x426488, {.eax = guest::to_guest(&self), .edx = uint32_t(number), .ebx = guest::to_guest(p)});
}
void tell(Object& o, int event, const Parameters& p) {
    if (!rehearsal::comparing()) answer(o, event, &p);
    else engine::call(0x4264bc, {.eax = guest::to_guest(&o), .edx = uint32_t(event), .ebx = guest::to_guest(&p)});
}

addr formatted(const Object& self, const Module& module, const char* pattern, const int16_t* parameters) {
    char* const digits = ptr<char>(0x50e7fc);                 // the last number stays there
    // Calls out(text, length) for each piece.
    const auto pieces = [&](auto out) {
        const int16_t* next = parameters;
        for (const char* p = pattern; *p; ++p) {
            if (*p != '%') { out(p, 1); continue; }
            if (!*++p) break;
            if (*p == '%') out(p, 1);
            else if (*p == 'd') {
                *std::format_to(digits, "{}", int16_t(value_of(self, *next++))) = 0;
                out(digits, std::strlen(digits));
            } else if (*p == 's') {
                const char* const text = module.texts[int16_t(value_of(self, *next++))].get();
                out(text, std::strlen(text));
            }
        }
    };
    uint32_t length = 0;
    pieces([&](const char*, size_t n) { length += uint32_t(n); });
    const addr result = engine::take_memory(length + 1);
    if (!result) return 0;
    char* to = ptr<char>(result);
    pieces([&](const char* text, size_t n) { std::memcpy(to, text, n); to += n; });
    *to = 0;
    return result;
}
Text::Text(const Step& s, int number, int first) : at_(formatted(s.self, s.module, s.module.texts[number].get(), s.words + first)) {}
Text::~Text() { if (at_) engine::give_back(at_); }
void Text::upper_case() { for (char* c = ptr<char>(at_); *c; ++c) if (*c >= 'a' && *c <= 'z') *c = char(*c - 'a' + 'A'); }

std::string describe(addr function, const guest::Regs& r) {
    if (function != 0x41e354) return {};
    const uint32_t number = (r.edx - guest::to_guest(&script::module(0))) / uint32_t(sizeof(Module));
    std::string text = std::format("; object {}, {} procedure {}:", int(ptr<Object>(r.eax) - &object(0)), r.edx == guest::to_guest(&global_module()) ? "global" : std::format("module {}", number), r.ebx);
    const Procedure& p = ref<Module>(r.edx).procedures[r.ebx];
    const std::span<const uint16_t> words(ptr<const uint16_t>(p.words.value), p.length);
    std::vector<formats::Instruction> code;
    std::string error;
    formats::decode_procedure(words, code, error);
    for (size_t n = 0; n < code.size() && n < 12; ++n) {
        text += std::format(" {}", formats::operation(code[n].op).name);
        for (const uint16_t a : code[n].args) text += std::format(" {}", int16_t(a));
        text += ';';
    }
    return text;
}

namespace {
Object& object_at(uint32_t a) { return ref<Object>(a); }
const Parameters* parameters_at(uint32_t a) { return ptr<const Parameters>(a); }
void on_procedure(guest::Call& c) { run(object_at(c.r.eax), ref<Module>(c.r.edx), int(c.r.ebx), c.r.ecx); c.r.eax = 1; }
bool prove_procedure(guest::Call& c, addr original) {
    static bool tried = false;
    const bool ready = map().cells != 0;      // the level is there
    const bool good = !ready || std::exchange(tried, true) || compare_made_up_procedures(ref<Module>(c.r.edx), object_at(c.r.eax), {0x41e354, on_procedure, 0, ~0u});
    return rehearsal::proof<0x41e354, on_procedure>(c, original) && good;
}
void on_own_procedure(guest::Call& c) { run_own(object_at(c.r.eax), int(c.r.edx), parameters_at(c.r.ebx)); }
void on_event(guest::Call& c) { answer(object_at(c.r.eax), int(c.r.edx), parameters_at(c.r.ebx)); }
void on_format(guest::Call& c) { c.r.eax = formatted(object_at(c.r.eax), ref<Module>(c.r.edx), ptr<const char>(c.r.ebx), ptr<const int16_t>(c.r.ecx)); }

constexpr Function kFunctions[] = {
    {.where = 0x41e354, .name = "run a procedure", .run = on_procedure, .prologue = 5, .prove = prove_procedure},
    {.where = 0x426488, .name = "run its own procedure", .run = on_own_procedure, .prologue = 14, .result = 0, .prove = rehearsal::proof<0x426488, on_own_procedure, 0>},
    {.where = 0x4264bc, .name = "tell an object", .run = on_event, .prologue = 5, .result = 0, .prove = rehearsal::proof<0x4264bc, on_event, 0>},
    {.where = 0x41dc80, .name = "fill in a text", .run = on_format, .prologue = 6, .prove = rehearsal::proof<0x41dc80, on_format>},
    {.where = 0x41be1c, .name = "value of a variable", .run = [](guest::Call& c) { c.r.eax = uint32_t(value_of(object_at(c.r.eax), int16_t(c.r.edx))); }, .prologue = 5,
     .vary = [](std::mt19937& random, guest::Regs& r) { r.edx = uint32_t(int32_t(some_variable(random, object_at(r.eax)))); }},
    {.where = 0x41c850, .name = "change a variable", .run = [](guest::Call& c) { c.r.eax = assign(object_at(c.r.eax), int16_t(c.r.edx), int16_t(c.r.ebx)); }, .prologue = 7,
     .vary = [](std::mt19937& random, guest::Regs& r) {
         do r.edx = uint32_t(int32_t(some_variable(random, object_at(r.eax)))); while (r.edx % 1000 == 4 && r.edx >= 22000);   // not every animation exists
         r.ebx = uint32_t(int32_t(int16_t(random())));
     }},
    {.where = 0x411264, .name = "show an animation", .run = [](guest::Call& c) { show_animation(object_at(c.r.eax), uint8_t(c.r.edx)); }, .prologue = 6, .result = 0},
    {.where = 0x41de68, .name = "angle", .run = [](guest::Call& c) { c.r.eax = uint32_t(angle(int16_t(c.r.eax), int16_t(c.r.edx))); }, .prologue = 7,
     .vary = [](std::mt19937& random, guest::Regs& r) { const int n = random() % 2 ? 40 : 2000; r.eax = uint32_t(int(random() % uint32_t(2 * n)) - n); r.edx = uint32_t(int(random() % uint32_t(2 * n)) - n); }},
    {.where = 0x41df68, .name = "direction", .run = [](guest::Call& c) { c.r.eax = uint32_t(direction(int32_t(c.r.eax), int32_t(c.r.edx))); }, .prologue = 5, .result = 0xff,
     .vary = [](std::mt19937& random, guest::Regs& r) { const int n = random() % 2 ? 40 : 2000; r.eax = uint32_t(int(random() % uint32_t(2 * n)) - n); r.edx = uint32_t(int(random() % uint32_t(2 * n)) - n); }},
    {.where = 0x4192d0, .name = "keep between", .run = [](guest::Call& c) { c.r.eax = uint32_t(between(int16_t(c.r.edx), int16_t(c.r.eax), int16_t(c.r.ebx))); }, .prologue = 6, .result = 0xffff,
     .vary = [](std::mt19937& random, guest::Regs& r) { for (uint32_t* p : {&r.eax, &r.edx, &r.ebx}) *p = uint32_t(int(random() % 30) - 15); }},
};
} // namespace
} // namespace script

std::span<const Function> scripts() {
    static const std::vector<Function> all = [] {
        std::vector<Function> v;
        for (const auto list : {std::span<const Function>(script::kFunctions), script::step_functions(), script::object_functions(), script::place_functions(), script::media_functions()}) v.insert(v.end(), list.begin(), list.end());
        if (rehearsal::comparing()) for (const Function& f : v) rehearsal::check_on_the_way(f);
        return v;
    }();
    return all;
}
} // namespace ijh::port
