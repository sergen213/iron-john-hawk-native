// Made-up procedures for the comparison: every operation with random parameters, also those that no script of the game uses.
#include "core/log.h"
#include "formats/script.h"
#include "port/script.h"
#include "port/script_engine.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <vector>

namespace ijh::port::script {
namespace {
// Parameters of an operation, one letter each:
// v value  d variable to change  o object  a area  l light  L light area  p picture  b buffer  n sound  f font  t text and its parameters  T only a text
// e event  c comparison  k not 0  s size from 5 on  i number of a local variable  g number of a game variable  G name of one  x, y tile
// * up to six more values  2 three to seven pairs of values
struct Pattern { int operation; const char* parameters; };
constexpr Pattern kPatterns[] = {
    {4, "t"}, {5, "t"}, {6, "t"}, {7, "v"}, {8, "d"}, {9, "d"}, {10, "dv"}, {11, "dv"}, {12, "dv"}, {13, "dv"}, {14, "dk"}, {15, "dv"}, {16, "dv"}, {17, "dv"}, {18, "dv"},
    {19, "dv"}, {20, "dd"}, {21, "d"}, {22, "dk"}, {23, "dk"}, {24, "e*"}, {25, "e*"}, {26, "e*"}, {27, "e*"}, {28, "oe*"}, {29, "doa"}, {30, "d"}, {31, "do"}, {32, "dvvvv"},
    {33, "d"}, {34, "do"}, {35, "dvvvv"}, {36, "d"}, {37, "do"}, {38, "dvvvv"}, {39, "ddvv"}, {40, "ddvv"}, {41, "o"}, {42, "vvv"}, {44, "se*"}, {45, "se*"},
    {46, "dd"}, {47, "vv"}, {48, "vv"}, {49, "vv"}, {50, "vv"}, {51, "dd"}, {52, "vv"}, {53, "vv"}, {54, "vv"}, {55, "vv"}, {56, "s"}, {57, "vvs"}, {58, "oo"}, {59, "oo"},
    {60, "o"}, {61, "o"}, {62, "o"}, {63, ""}, {64, "iv"}, {65, "di"}, {66, "dG"}, {67, "gv"}, {68, "dg"}, {69, "xysv"}, {70, "ddo"}, {71, "o"}, {72, "dd"}, {73, "dd"}, {74, "ddo"},
    {75, "ddo"}, {76, "doo"}, {77, "dovvv"}, {78, ""}, {79, ""}, {80, "ddt"}, {81, "p"}, {82, "vvp"}, {83, "df"}, {84, "dt"}, {85, "dft"}, {86, "vvt"}, {87, "vt"},
    {88, "vvft"}, {89, "vvft"}, {90, "vvvvv"}, {91, "vvvvv"}, {92, ""}, {93, ""}, {94, "ddvv"}, {95, "dd"}, {96, "b"}, {97, "b"}, {98, "vvvvb"}, {99, ""}, {100, ""}, {101, "v"},
    {102, "ddt"}, {103, "ddt"}, {104, "n"}, {105, "n"}, {106, "nv"}, {107, "nvvv"}, {108, "nv"}, {109, "dn"}, {110, "dnvvv"}, {111, "n"}, {112, "dn"}, {113, ""}, {114, ""},
    {115, "v"}, {116, "d"}, {117, "ddvs2"}, {118, "ddvs2"}, {119, "dda"}, {120, "a"}, {121, "aa"}, {122, "av"}, {123, "avvv"}, {124, "avvv"}, {125, "da"}, {126, "da"},
    {127, "dvv"}, {128, "dvvva"}, {129, "da"}, {130, "dv"}, {131, "da"}, {132, "dd"}, {133, "dd"}, {134, "dda"}, {135, "dda"}, {136, "ddd"}, {137, "vvv"}, {138, "ddvvvvvvv"},
    {139, "l"}, {140, "lvvv"}, {141, "dddl"}, {142, "lvvv"}, {143, "lv"}, {144, "ddvvvvs2"}, {145, "L"}, {146, "Lv"}, {147, "Lvvv"}, {148, "dddL"}, {149, "Lvvv"}, {150, "dv"},
    {151, "dL"}, {152, "d"}, {153, "do"}, {154, "dvvv"}, {155, ""}, {156, "dddP"}, {157, "dvvv"}, {158, "t"}, {159, "dTv"}, {160, "dTv"}, {161, "v"}, {162, "dv"}, {163, "vv"},
    {164, "T"}, {165, "T"}, {166, "T"}, {167, "TT"}, {168, "db"}, {169, "db"}, {170, ""}, {171, ""}, {172, "v"}, {173, "v"}, {174, "v"}, {175, "vvvvvss"}, {176, ""},
    {179, "dTT"}, {180, "vTT"}, {181, ""}, {182, ""}, {183, ""}, {184, ""}, {185, ""}, {186, ""}, {187, ""}, {188, "d"}, {189, ""}, {190, ""}, {191, "ddd"}, {192, ""}, {193, ""},
    {194, ""}, {195, ""},
};
constexpr const char* kTargetPatterns[] = {"o", "vvv", "vvv", "vvv", "vvv", "ss", "v", "vvvs", "vvv", "vvvss"};       // SETTGT, by its first parameter
constexpr int kProcedures = 6000, kLongest = 5;

class Author {
public:
    Author(const Module& m, const Object& self) : self_(self) {
        for (int n = 0; n < 256; ++n) {
            const char* const text = m.texts[n].get();
            if (text && !std::strstr(text, "%s")) texts_.push_back(n);
        }
    }
    std::mt19937& random() { return random_; }
    int in(int from, int to) { return from + int(random_() % uint32_t(to - from + 1)); }
    bool reads_clock() const { return reads_clock_; }
    std::vector<int16_t> procedure() {
        words_.clear();
        reads_clock_ = false;
        for (int n = in(1, kLongest); n > 0; --n) {
            switch (in(0, 9)) {
            case 0: branch(); break;
            case 1: target(); break;
            default: any(); break;
            }
        }
        return words_;
    }
    std::array<int, formats::operation_count> uses{};
private:
    void begin(int operation) { words_.push_back(1); words_.push_back(int16_t(operation)); ++uses[size_t(operation)]; }
    int value() {
        switch (in(0, 3)) {
        case 0: return in(-3, 7);
        case 1: return in(-400, 1200);
        default: return some_variable(random_, self_);
        }
    }
    int changeable() {
        static constexpr int kFields[] = {0, 1, 2, 5, 10, 11, 12, 13, 14, 19, 23, 24, 25, 26, 27, 28, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39};
        switch (in(0, 4)) {
        case 0: return 22000 + kFields[in(0, int(std::size(kFields)) - 1)];
        case 1: return self_.target ? 23000 + kFields[in(0, int(std::size(kFields)) - 1)] : 20000;
        case 2: return 21000 + in(0, 499);
        case 3: return in(0, 5) ? 20000 + in(0, 99) : 23200 + in(0, 1);
        default: return 20000 + in(0, 9);
        }
    }
    int one(char kind) {
        switch (kind) {
        case 'd': return changeable();
        case 'o': return in(0, 1) ? in(0, 30) : in(0, 255);
        case 'a': return in(0, 1) ? in(0, 30) : in(0, 199);
        case 'l': return in(0, 31);
        case 'L': return in(0, 49);
        case 'p': case 'b': case 'n': return in(0, 15);
        case 'f': return in(0, 1);
        case 'T': return texts_.empty() ? 0 : texts_[random_() % texts_.size()];
        case 'e': return in(0, 15);
        case 'k': { const int v = in(1, 200); return in(0, 3) ? v : -v; }
        case 's': return in(5, 90);
        case 'i': return in(0, 99);
        case 'g': return in(0, 499);
        case 'G': return 21000 + in(0, 499);
        case 'x': return in(0, map().columns - 1);
        case 'y': return in(0, map().rows - 1);
        case 'P': return in(0, 15);
        default: return value();
        }
    }
    void parameters(int operation, const char* kinds, const std::vector<int>& before = {}) {
        std::vector<int> all = before;
        for (const char* k = kinds; *k; ++k) {
            if (*k == 't') { all.push_back(one('T')); for (int n = in(3, 6); n > 0; --n) all.push_back(value()); }
            else if (*k == '*') for (int n = in(0, 6); n > 0; --n) all.push_back(value());
            else if (*k == '2') for (int n = in(3, 7) * 2; n > 0; --n) all.push_back(in(0, 900));
            else all.push_back(one(*k));
        }
        const formats::Operation& form = formats::operation(operation);
        if (form.min_args != form.max_args) words_.push_back(int16_t(all.size()));
        for (const int v : all) words_.push_back(int16_t(v));
    }
    void any() {
        const Pattern& p = kPatterns[random_() % std::size(kPatterns)];
        if (std::strchr(p.parameters, 't') || std::strchr(p.parameters, 'T')) if (texts_.empty()) return;
        if (p.operation == 69 && !(map().used && map().columns && map().rows)) return;
        if (p.operation == 116) { begin(115); parameters(115, "v"); }       // it depends on what this has left
        reads_clock_ |= p.operation == 181 || p.operation == 182 || p.operation == 187;
        begin(p.operation);
        parameters(p.operation, p.parameters);
        if (p.operation == 41 || p.operation == 42) keep_target();
    }
    // Notes which target was found and takes one that exists, since operations on a missing one crash in the original too.
    void keep_target() {
        begin(10); words_.push_back(int16_t(21000 + in(490, 499))); words_.push_back(24001);
        std::vector<int> used;
        for (int n = 0; n < 256; ++n) if (object(n).used) used.push_back(n);
        begin(43); words_.insert(words_.end(), {2, 0, int16_t(used[random_() % used.size()])});
    }
    void target() {
        const int kind = in(0, 10);
        begin(43);
        parameters(43, kind < 10 ? kTargetPatterns[kind] : "v", {kind});
        keep_target();
    }
    void branch() {                       // over the next operation, by comparison or always; or a pan, or the end
        const int what = in(0, 9);
        if (what == 0) { begin(3); return; }
        if (what < 4) {                   // its two ends differ, since it divides by their distance
            const int operation = in(177, 178), x = in(0, 500), y = in(0, 500);
            begin(operation);
            parameters(operation, "ddd", {});
            words_.resize(words_.size() - 3);
            for (const int v : {changeable(), 20000 + in(0, 99), 21000 + in(0, 499)}) words_.push_back(int16_t(v));
            // The first three are changed; the place is read from the second and the third.
            for (const int v : {x, y, x + in(1, 300), y - in(1, 300), in(1, 40)}) words_.push_back(int16_t(v));
            return;
        }
        const bool compares = what < 9;
        begin(compares ? 0 : in(1, 2));
        if (compares) { words_.push_back(int16_t(value())); words_.push_back(int16_t(in(1, 6))); words_.push_back(int16_t(value())); }
        const size_t patch = words_.size();
        words_.push_back(0);
        begin(8); words_.push_back(int16_t(changeable()));
        words_[patch] = int16_t(words_.size());
    }

    std::mt19937 random_{1998};
    const Object& self_;
    std::vector<int> texts_;
    std::vector<int16_t> words_;
    bool reads_clock_ = false;
};
} // namespace

int16_t some_variable(std::mt19937& random, const Object& o) {
    static constexpr int kFamilies[][2] = {{0, 20000}, {20000, 20110}, {20150, 20151}, {20400, 20405}, {20450, 20457}, {20500, 20756}, {21000, 21500}, {22000, 22040}, {23000, 23040}, {23200, 23206}, {24000, 24005}};
    for (;;) {
        const auto [first, end] = kFamilies[random() % std::size(kFamilies)];
        if (first != 23000 || o.target) return int16_t(first + int(random() % uint32_t(end - first)));
    }
}
bool compare_made_up_procedures(const Module& original, Object& self, const rehearsal::Subject& subject) {
    const Object real = self;
    const engine::Shared<Module> module(original);
    const engine::Scratch words(4096);
    const engine::Shared<Parameters> given;
    module->procedures[0] = {1, 0, {words.at()}};
    Author author(original, self);
    int different = 0;
    for (int n = 0; n < kProcedures; ++n) {
        self = real;
        self.used = 1;
        std::vector<int> used;
        for (int k = 0; k < 256; ++k) if (object(k).used) used.push_back(k);
        self.target.value = author.in(0, 7) ? guest::to_guest(&object(used[size_t(author.in(0, int(used.size()) - 1))])) : real.target.value;
        if (!self.target) self.target.value = guest::to_guest(&self);
        for (int k = 0; k < 10; ++k) self.locals[k] = int16_t(author.in(-500, 900));
        for (double& v : self.velocity) v = author.in(0, 3) ? author.in(-4000, 4000) / 100.0 : 0;
        given->count = uint16_t(author.in(0, 10));
        for (int16_t& v : given->values) v = int16_t(author.in(-50, 500));
        const std::vector<int16_t> p = author.procedure();
        std::ranges::copy(p, ptr<int16_t>(words.at()));
        module->procedures[0].length = uint16_t(p.size());
        const guest::Regs r = engine::Registers{.eax = guest::to_guest(&self), .ecx = given.at(), .edx = module.at(), .ebx = 0};
        // The clock may advance between the two runs, so what reads it has some more tries.
        bool good = false;
        for (int tries = author.reads_clock() ? 5 : 1; !good && tries > 0; --tries) good = rehearsal::agree(subject, r, tries == 1);
        different += !good;
    }
    self = real;
    int least = kProcedures;
    std::string never;
    for (int n = 0; n < formats::operation_count; ++n) {
        least = std::min(least, author.uses[size_t(n)]);
        if (!author.uses[size_t(n)]) never += std::format(" {}", formats::operation(n).name);
    }
    log::info(log::Cat::Simulation, "{} made-up procedures, {} different; each operation at least {} times{}{}", kProcedures, different, least, never.empty() ? "" : ", never:", never);
    return different == 0;
}
} // namespace ijh::port::script
