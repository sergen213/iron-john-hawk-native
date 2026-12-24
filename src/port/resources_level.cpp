// The words of a level's description, one after the other. The compiled form has a tag in front of each word that says what
// follows. The text form is taken apart by the original's reader, which is called at its addresses; the game has no such file.
#include "port/resources.h"
#include <cstring>

namespace ijh::port::resource {
using namespace guest;
namespace {
enum Tag : uint16_t { Keyword = 0xfed1, TextIfAny, Text, NumberIfAny, Number, DecimalIfAny, Decimal, TruthIfAny, Truth };
constexpr addr kText = 0x45a870;                  // where the original puts a text
constexpr addr kNextWord = 0x414d88, kNextNumber = 0x41510c, kNextNumberIfAny = 0x4151b0, kNextTruth = 0x41516c, kNextText = 0x4150e4;

uint32_t from_text(LevelText& t, addr reader, addr edx = 0) {
    Regs r{};
    r.eax = to_guest(&t.words); r.edx = edx;
    return call_with(reader, r);
}
void compile(LevelText& t, Tag tag, const void* value, uint32_t bytes) {
    if (!t.compiles) return;
    write(*t.out, &tag, sizeof tag, 1);
    write(*t.out, value, bytes, 1);
}
void expect(LevelText& t, Tag tag, const char* complaint) { if (read<uint16_t>(*t.in) != tag) complain(t, complaint); }
} // namespace

void complain(LevelText& t, const std::string& message) { call(0x405708, {to_guest(&t), guest::strdup("%s"), guest::strdup(message)}); }
void use_keywords(LevelText& t, addr list, int32_t count) { t.keywords.value = list; t.keyword_count = count; }

int32_t next_keyword(LevelText& t) {
    int32_t n = -1;
    if (!t.compiled) {
        if (const addr word = from_text(t, kNextWord))
            for (int32_t k = 0; k < t.keyword_count && n < 0; ++k) if (!std::strcmp(ptr<char>(word), t.keywords.get()[k].get())) n = k;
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
    if (!t.compiled) { const auto n = ref<int32_t>(from_text(t, kNextNumber)); compile(t, Number, &n, 4); return n; }
    expect(t, Number, "DS: Expected integer data in binary file.");
    return read<int32_t>(*t.in);
}
bool read_number_if_any(LevelText& t, int32_t& n) {
    if (!t.compiled) {
        const uint32_t any = from_text(t, kNextNumberIfAny, to_guest(&n));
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
    if (!t.compiled) { const auto n = ref<int32_t>(from_text(t, kNextTruth)); compile(t, Truth, &n, 4); return n; }
    expect(t, Truth, "DS: Expected boolean data in binary file.");
    return read<int32_t>(*t.in);
}
addr read_text(LevelText& t) {
    if (!t.compiled) {
        const addr text = from_text(t, kNextText);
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

namespace {
LevelText& text(const Call& c) { return ref<LevelText>(c.r.eax); }
void reader(const Call& c, Outputs& out) {
    const LevelText& t = text(c);
    out.push_back({c.r.eax, sizeof t});
    if (t.compiled) out.push_back({t.in.value, sizeof(File)});
}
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
