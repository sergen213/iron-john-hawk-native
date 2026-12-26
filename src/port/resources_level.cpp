// The words of a level's description, one after the other. The compiled form has a tag in front of each word that says what
// follows. The text form is taken apart by levels_words.cpp; the disc has no such file.
#include "port/levels_words.h"
#include "port/resources.h"
#include <cstring>

namespace ijh::port::resource {
using namespace guest;
namespace {
enum Tag : uint16_t { Keyword = 0xfed1, TextIfAny, Text, NumberIfAny, Number, DecimalIfAny, Decimal, TruthIfAny, Truth };
constexpr addr kText = 0x45a870;                  // where the original puts a text

void compile(LevelText& t, Tag tag, const void* value, uint32_t bytes) {
    if (!t.compiles) return;
    write(*t.out, &tag, sizeof tag, 1);
    write(*t.out, value, bytes, 1);
}
void expect(LevelText& t, Tag tag, const char* complaint) { if (read<uint16_t>(*t.in) != tag) complain(t, complaint); }
} // namespace

words::Reader& words_of(LevelText& t) { return reinterpret_cast<words::Reader&>(t.words); }
void complain(LevelText& t, const std::string& message) { give_up(t.compiled ? message : words::place(words_of(t)) + message); }
void use_keywords(LevelText& t, addr list, int32_t count) { t.keywords.value = list; t.keyword_count = count; }

int32_t next_keyword(LevelText& t) {
    int32_t n = -1;
    if (!t.compiled) {
        if (const char* const word = words::next(words_of(t)))
            for (int32_t k = 0; k < t.keyword_count && n < 0; ++k) if (!std::strcmp(word, t.keywords.get()[k].get())) n = k;
        compile(t, Keyword, &n, 4);
    } else {
        File& f = *t.in;
        const auto skip = [&](uint32_t bytes) { seek(f, int32_t(bytes), files::FromHere); };
        for (;;) {
            const auto tag = read<uint16_t>(f);
            if (tag == Keyword) break;
            // Whatever the last keyword did not read is left out.
            switch (tag) {
            case TextIfAny: if (!read<uint32_t>(f)) break; [[fallthrough]];
            case Text: skip(read<uint32_t>(f)); break;
            case NumberIfAny: case DecimalIfAny: case TruthIfAny: if (!read<uint32_t>(f)) break; [[fallthrough]];
            case Number: case Decimal: case Truth: skip(4); break;
            default: complain(t, "DS: Invalid data tag found in binary file.");
            }
            if (at_end(f)) return -1;
        }
        n = read<int32_t>(f);
    }
    if (n >= t.keyword_count) complain(t, "Invalid keyword found: " + std::to_string(n));
    return n;
}
int32_t read_number(LevelText& t) {
    if (!t.compiled) { const int32_t n = words::number(words_of(t)); compile(t, Number, &n, 4); return n; }
    expect(t, Number, "DS: Expected integer data in binary file.");
    return read<int32_t>(*t.in);
}
bool read_number_if_any(LevelText& t, int32_t& n) {
    if (!t.compiled) {
        const uint32_t any = words::number_if_any(words_of(t), n);
        compile(t, NumberIfAny, &any, 4);
        if (any && t.compiles) write(*t.out, &n, 4, 1);
        return any;
    }
    if (read<uint16_t>(*t.in) != NumberIfAny) give_up("DS: Optional integer data expected in binary file.");
    if (!read<uint32_t>(*t.in)) return false;
    n = read<int32_t>(*t.in);
    return true;
}
int32_t read_truth(LevelText& t) {
    if (!t.compiled) { const int32_t n = words::truth(words_of(t)); compile(t, Truth, &n, 4); return n; }
    expect(t, Truth, "DS: Expected boolean data in binary file.");
    return read<int32_t>(*t.in);
}
float read_decimal(LevelText& t) {
    if (!t.compiled) { const float v = float(words::decimal(words_of(t))); compile(t, Decimal, &v, 4); return v; }
    expect(t, Decimal, "DS: Expected floating point data in binary file.");
    return read<float>(*t.in);
}
addr read_text(LevelText& t) {
    if (!t.compiled) {
        const addr text = to_guest(words::text(words_of(t)));
        const uint32_t length = uint32_t(std::strlen(ptr<char>(text))) + 1;
        compile(t, Text, &length, 4);
        if (t.compiles) write(*t.out, ptr(text), length, 1);
        return text;
    }
    expect(t, Text, "DS: String data expected in binary file.");
    const auto length = read<uint32_t>(*t.in);
    read(*t.in, ptr(kText), length, 1);
    return kText;
}

void level_text(LevelText& t, Outputs& out) {
    out.push_back({to_guest(&t), sizeof t});
    if (t.compiled) { out.push_back({t.in.value, sizeof(File)}); return; }
    words::add_memory(words_of(t), out);
    if (t.compiles) out.push_back({t.out.value, sizeof(File)});
}
namespace {
LevelText& text(const Call& c) { return ref<LevelText>(c.r.eax); }
void reader(const Call& c, Outputs& out) { level_text(text(c), out); }
constexpr Function kFunctions[] = {
    {.where = 0x404f5c, .name = "use a list of keywords", .run = [](Call& c) { use_keywords(text(c), c.r.ebx, int32_t(c.r.edx)); }, .prologue = 6, .result = 0, .outputs = reader},
    {.where = 0x404f88, .name = "next keyword", .run = [](Call& c) { c.r.eax = uint32_t(next_keyword(text(c))); }, .prologue = 5, .outputs = reader},
    {.where = 0x4051a0, .name = "read a number", .run = [](Call& c) { c.r.eax = uint32_t(read_number(text(c))); }, .prologue = 7, .outputs = reader},
    {.where = 0x405254, .name = "read a number if there is one", .run = [](Call& c) { c.r.eax = read_number_if_any(text(c), ref<int32_t>(c.r.edx)); }, .prologue = 7, .outputs = [](const Call& c, Outputs& out) { reader(c, out); out.push_back({c.r.edx, 4}); }},
    {.where = 0x405400, .name = "read a truth value", .run = [](Call& c) { c.r.eax = uint32_t(read_truth(text(c))); }, .prologue = 7, .outputs = reader},
    {.where = 0x4054b4, .name = "read a text", .run = [](Call& c) { c.r.eax = read_text(text(c)); }, .prologue = 5, .outputs = reader},
};
} // namespace
std::span<const Function> level_functions() { return kFunctions; }
} // namespace ijh::port::resource
