// The modules of scripts: read from their files, compiled (*.X) or as text, and freed. Procedures are lists of words as port/script.h describes them.
#include <cstring>
#include <strings.h>
#include <string>
#include <vector>
#include "port/levels.h"
#include "port/levels_platform.h"
#include "port/levels_trial.h"
#include "port/levels_words.h"

namespace ijh::port::level {
using namespace guest;
using namespace resource;
using script::Module;
using script::Procedure;
namespace {
constexpr uint32_t kModules = 64;
bool compiled_allowed() { return ref<uint32_t>(0x45a250); }               // settings ReadXFiles and WriteXFiles
bool writes_compiled() { return ref<uint32_t>(0x45a038); }
uint32_t& scripts_are_there() { return ref<uint32_t>(0x446ef0); }

addr copy_to_heap(const void* from, uint32_t bytes) {
    const addr to = allocate(bytes);
    std::memcpy(ptr(to), from, bytes);
    return to;
}

// ---- compiled ---------------------------------------------------------------------------------------------------------------------
void read_compiled(File& f, Module& m) {
    for (auto& text : m.texts) {
        const uint32_t length = read<uint32_t>(f);
        text.value = 0;
        if (length == ~0u) continue;
        text.value = allocate(length + 1);
        read(f, ptr(text.value), length, 1);
        ref<char>(text.value + length) = 0;
    }
    for (Procedure& p : m.procedures) {
        p = {read<uint32_t>(f), 0, {}};
        if (!p.used) continue;
        const uint32_t length = read<uint32_t>(f);
        p.length = uint16_t(length);
        if (!length) continue;
        p.words.value = allocate(length * 2);
        read(f, ptr(p.words.value), 2, length);
    }
}
void write_compiled(File& f, Module& m) {
    const auto number = [&](uint32_t n) { write(f, &n, sizeof n, 1); };
    for (const auto& text : m.texts) {
        const uint32_t length = text ? uint32_t(std::strlen(text.get())) : 0;   // the original needs all 256 texts, or it reads at address 0
        number(length);
        if (length) write(f, text.get(), length, 1);
    }
    for (Procedure& p : m.procedures) {
        number(p.used);
        if (!p.used) continue;
        number(p.length);
        if (p.length) write(f, p.words.get(), 2, p.length);
        else p.words.value = 0;
    }
}
void load_compiled(char* name, Module& m) {
    File* const f = open_file(name, "rb");
    if (!f) return;
    read_compiled(*f, m);
    close_file(f);
}
void store_compiled(char* name, Module& m) {
    File* const f = open_file(name, "wb");
    if (!f) return;
    write_compiled(*f, m);
    close_file(f);
}

// ---- from text ----------------------------------------------------------------------------------------------------------------------
enum Operation : int16_t { If, Jump, Goto };        // Goto is one of the text itself, the other two also come from IF, ELSE, WHILE and END
constexpr uint32_t kOperations = 196;               // also the number of any other word; the original finds its form behind the table, where the sound's flag stands for one parameter
struct Form { guest::Ptr<const char> name; uint16_t least, most; };         // how many parameters; if they differ, their number comes first
const Form& form(uint32_t operation) { return ref<Form>(0x4468d0 + operation * 8); }
uint32_t operation_number(const char* word) {
    uint32_t n = 0;
    while (n < kOperations && (!form(n).name || std::strcmp(word, form(n).name.get()))) ++n;
    return n;
}

class Compiler {
public:
    explicit Compiler(words::Reader& text) : text_(text) {}
    std::vector<int16_t> procedure() {               // up to ENDPROC
        for (;;) {
            char* const word = words::next(text_);
            if (!word) words::complain(text_, "ENDPROC is missing");
            const auto is = [&](const char* w) { return !std::strcmp(word, w); };
            if (is("ENDPROC")) break;
            const size_t length = std::strlen(word);
            if (is("GOTO")) go_to();
            else if (length && word[length - 1] == ':') { word[length - 1] = 0; label(word).place = here(); }
            else if (is("IF")) begin_block(false);
            else if (is("ELSE")) otherwise();
            else if (is("WHILE")) begin_block(true);
            else if (is("END")) end_block();
            else operation(operation_number(word));
        }
        put_places();
        return std::move(code_);
    }
private:
    struct Label { std::string name; int16_t place; };
    struct Block { bool repeats; size_t open_jump; };       // where the place after the block has to be put in

    int16_t here() const { return int16_t(code_.size()); }
    void put(int v) { code_.push_back(int16_t(v)); }
    void begin(int operation) { put(text_.current->line); put(operation); }
    Label& label(const char* name) {
        for (Label& l : labels_) if (l.name == name) return l;
        return labels_.emplace_back(name, int16_t(-1));
    }
    void go_to() {
        char* const name = words::text(text_);
        words::capitals(name);
        const auto number = &label(name) - labels_.data();
        begin(Goto); put(int(number));
    }
    void begin_block(bool repeats) {
        begin(If);
        for (int n = 0; n < 3; ++n) put(words::number(text_));
        blocks_.push_back({repeats, code_.size()});
        put(0);
    }
    void otherwise() {
        begin(Jump);
        if (blocks_.empty()) words::complain(text_, "ELSE without IF");
        code_[blocks_.back().open_jump] = int16_t(here() + 1);
        blocks_.back().open_jump = code_.size();
        put(0);
    }
    void end_block() {
        if (blocks_.empty()) words::complain(text_, "END without IF or WHILE");
        const Block b = blocks_.back();
        blocks_.pop_back();
        if (b.repeats) { begin(Jump); put(int(b.open_jump) - 5); }              // to the beginning of the instruction
        code_[b.open_jump] = here();
    }
    void operation(uint32_t number) {
        const Form& f = form(number);
        begin(int(number));
        if (f.least == f.most) { for (int n = 0; n < f.least; ++n) put(words::number(text_)); return; }
        const size_t count_at = code_.size();
        put(0);
        int count = 0;
        for (; count < f.least; ++count) put(words::number(text_));
        for (int32_t v; count < f.most && words::number_if_any(text_, v); ++count) put(v);
        code_[count_at] = int16_t(count);
    }
    void put_places() {
        for (size_t at = 0; at < code_.size();) {
            const uint8_t operation = uint8_t(code_[at + 1]);
            if (operation == Goto) code_[at + 2] = labels_[size_t(code_[at + 2])].place;
            const Form& f = form(operation);
            at += f.least == f.most ? f.least + 2u : uint16_t(code_[at + 2]) + 3u;
        }
    }
    words::Reader& text_;
    std::vector<int16_t> code_;
    std::vector<Label> labels_;
    std::vector<Block> blocks_;
};
void compile(words::Reader& text, Module& m) {
    // Room that the original compiles in; a comparison counts the blocks.
    addr code = allocate(20000), labels = allocate(0x340);
    while (const char* const word = words::next(text)) {
        if (!std::strcmp(word, "PROC")) {
            Procedure& p = m.procedures[words::number(text)];
            const std::vector<int16_t> words = Compiler(text).procedure();
            p.used = 1;
            p.words.value = words.empty() ? 0 : copy_to_heap(words.data(), uint32_t(words.size() * 2));
            p.length = uint16_t(words.size());
        } else if (!std::strcmp(word, "STRING")) {
            const int32_t number = words::number(text);
            const char* const string = words::text(text);
            m.texts[number].value = copy_to_heap(string, uint32_t(std::strlen(string)) + 1);
        }
    }
    release(labels);
    release(code);
}

// SCRIPT\X.TXT is compiled in SCRIPT\X.X. The settings say whether the compiled one comes first.
void load(char* name, Module& m) {
    words::capitals(name);
    std::strcpy(ptr<char>(to_guest(&m) + offsetof(Module, name)), name);
    std::string compiled = name;
    if (compiled.size() > 4) { compiled.resize(compiled.size() - 3); compiled += 'X'; }
    char path[0x104], inside[0x104];
    const auto is_there = [&](const char* n) { return find_file(n, path, inside) != File::None; };
    if (compiled_allowed() && is_there(compiled.c_str())) load_compiled(compiled.data(), m);
    else if (is_there(name)) {
        static thread_local const addr place = alloc(sizeof(words::Reader));
        words::Reader& text = ref<words::Reader>(place);
        words::open(text, name);
        compile(text, m);
        if (writes_compiled()) store_compiled(compiled.data(), m);
        words::close(text);
    } else if (is_there(compiled.c_str())) load_compiled(compiled.data(), m);
    else give_up(std::string("SCR: Unable to find script file \"") + name + "\".");
    m.used = 1;
}
void clear(Module& m) {
    m.used = 0;
    m.name[0] = 0;
    for (auto& text : m.texts) text.value = 0;
    for (Procedure& p : m.procedures) p = {};
}
void free(Module& m) {
    if (!m.used) return;
    for (auto& text : m.texts) if (text) release(text.value);
    for (Procedure& p : m.procedures) if (p.used && p.words) release(p.words.value);
}
} // namespace

bool load_module(char* name, uint32_t& number) {
    for (uint32_t n = 0; n < kModules; ++n) {
        Module& m = script::module(n);
        if (m.used && strcasecmp(m.name, name)) continue;
        if (!m.used) load(name, m);
        number = n;
        return true;
    }
    return false;
}
bool load_global_module(char* name) {
    if (script::global_module().used) return false;
    load(name, script::global_module());
    return true;
}
void clear_scripts() {
    std::memset(&script::game_variable(0), 0, kGameVariables * sizeof(int16_t));
    clear(script::global_module());
    for (uint32_t n = 0; n < kModules; ++n) clear(script::module(n));
    // All slots are free: each names the one before, and the last is the first to be used.
    const auto chain = [](uint32_t count, uint16_t& first, auto next) {
        first = kNoNumber;
        for (uint32_t n = 0; n < count; ++n) { next(n) = first; first = uint16_t(n); }
    };
    chain(kPictureSlots, free_picture_slot(), [](uint32_t n) -> uint16_t& { return picture_slot(n).next_free; });
    chain(kSoundSlots, free_sound_slot(), [](uint32_t n) -> uint16_t& { return sound_slot(n); });
    chain(kBufferSlots, free_buffer_slot(), [](uint32_t n) -> uint16_t& { return buffer_slot(n).next_free; });
    ref<uint16_t>(0x50e5a2) = 32;                                         // so many procedures may call each other
    scripts_are_there() = 1;
}
void free_scripts() {
    if (!scripts_are_there()) return;
    free(script::global_module());
    for (uint32_t n = 0; n < kModules; ++n) free(script::module(n));
    scripts_are_there() = 0;
}

namespace {
// Goes with them: 0x419bf8 0x419c44 0x419cb4 0x41c78c 0x42c090 0x42c0e8 0x42c140 0x42c1d4 0x42c254 0x42c2b0
constexpr Function kFunctions[] = {
    {.where = 0x41b324, .name = "load a module", .run = [](Call& c) { c.r.eax = load_module(ptr<char>(c.r.eax), ref<uint32_t>(c.r.edx)); }, .prologue = 6,
     .outputs = [](const Call& c, Outputs& out) { out.push_back({c.r.edx, 4}); out.push_back(whole(c.r.eax)); }, .vary = trial::vary_module, .variations = 400},
    {.where = 0x41b388, .name = "load the global module", .run = [](Call& c) { c.r.eax = load_global_module(ptr<char>(c.r.eax)); }, .prologue = 7,
     .outputs = [](const Call& c, Outputs& out) { out.push_back(whole(c.r.eax)); }},
    {.where = 0x419324, .name = "clear the scripts", .run = [](Call&) { clear_scripts(); }, .prologue = 11, .result = 0},
    {.where = 0x419408, .name = "free the scripts", .run = [](Call&) { free_scripts(); }, .prologue = 9, .result = 0},
};
} // namespace
std::span<const Function> script_functions() { return kFunctions; }
} // namespace ijh::port::level
