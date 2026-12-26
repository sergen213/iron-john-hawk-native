#include "port/levels_words.h"
#include <cstdlib>
#include <cstring>
#include <format>
#include <string_view>
#include "core/log.h"

namespace ijh::port::words {
using namespace guest;
using namespace resource;
namespace {
constexpr size_t kLongest = 127, kLongestName = 24;
constexpr uint32_t kDefinitions = 0x1000;
constexpr uint32_t kOuterTexts = 16;
constexpr uint16_t kBucketCounts[] = {8191, 4093, 2039, 1021, 509, 251, 127, 61, 31, 13, 7, 3, 2, 1};

bool is_blank(int c) { return std::strchr(" \t\v\r\f\xad", char(c)); }         // a character 0 is one too
bool begins_remark(int c) { return c == ';' || c == '/'; }
File& file(const Reader& r) { return *r.current->file; }
// Up to the end of the line, which stays for next(). False: the text ends first.
bool skip_line(File& f) {
    int c;
    do c = get(f); while (c != '\n' && c != -1);
    if (c == '\n') unget('\n', f);
    return c == '\n';
}
bool consists_of(const char* word, const char* characters) { return !word[std::strspn(word, characters)]; }

void open_text(Reader& r, File* f, const char* name) {
    unget('\n', *f);                                 // each line begins behind the end of another
    r.current.value = allocate(sizeof(OpenText));
    r.current->file.value = to_guest(f);
    std::string_view(name).copy(r.current->name, sizeof r.current->name);
    r.current->line = 0;
}
// Goes back to the text that has included this one. False: there is none.
bool close_text(Reader& r) {
    close_file(r.current->file.get());
    release(r.current.value);
    if (!r.depth) return false;
    r.current = r.outer[--r.depth];
    return true;
}

Ptr<Definition>& bucket(const Reader& r, const char* name) {
    uint32_t sum = 0;
    for (const char* c = name; *c; c += 2) {         // characters in pairs
        sum += uint32_t(uint8_t(c[1])) << 8 | uint8_t(c[0]);
        if (!c[1]) break;
    }
    return r.buckets.get()[uint16_t(sum % r.bucket_count)];
}
Definition* find(const Reader& r, const char* name) {
    Definition* d = bucket(r, name).get();
    while (d && std::strcmp(d->name, name)) d = d->next.get();
    return d;
}
void define(Reader& r, const char* name, int32_t value) {
    if (Definition* const known = find(r, name)) { known->value = value; return; }
    if (!r.free) complain(r, "there is no more room for definitions");
    Definition& d = r.definitions.get()[--r.free];
    d.next = bucket(r, name);
    bucket(r, name).value = to_guest(&d);
    d.value = value;
    std::strcpy(d.name, name);
}

std::string rest_of_line(Reader& r) {
    std::string rest;
    // A text that ends in this line keeps the original busy for ever.
    for (int c; (c = get(file(r))) != '\n' && c != -1;) rest += char(c);
    unget('\n', file(r));
    return rest;
}
bool follow_directive(Reader& r, const char* word) {
    const auto is = [&](const char* directive) { return !std::strcmp(word, directive); };
    const auto tell = [](const std::string& message) { log::debug(log::Cat::Simulation, "{}", message); };
    if (is("#DEFINE")) {
        const char* const name = next_in_line(r);
        if (!name) complain(r, "#define has no name");
        if (std::strlen(name) > kLongestName) complain(r, std::format("a name has more than {} characters", kLongestName));
        char copy[kLongestName + 1];
        std::strcpy(copy, name);
        capitals(copy);
        int32_t value = 0;
        number_if_any(r, value);
        define(r, copy, value);
    } else if (is("#INCLUDE")) {
        char* const name = next_in_line(r);
        if (!name) complain(r, "#include has no file name");
        if (r.depth >= kOuterTexts) complain(r, "too many texts include each other");
        File* const f = open_file(name, "r");
        if (!f) complain(r, std::format("cannot open {}", name));
        r.outer[r.depth++] = r.current;
        open_text(r, f, name);
    } else if (is("#MESSAGE")) tell(rest_of_line(r));
    else if (is("#MEMRESET")) used_memory() = 0;
    else if (is("#MEMCHECK")) tell(rest_of_line(r) + std::to_string(used_memory()));
    else if (is("#MEMAVAIL")) tell(std::format("Memory available: {}", free_memory()));
    else return false;
    return true;
}
} // namespace

void capitals(char* text) { for (; *text; ++text) if (*text >= 'a' && *text <= 'z') *text = char(*text - 'a' + 'A'); }
std::string place(const Reader& r) { return std::format("File:{} Line:{}: ", r.current->name, r.current->line); }
void complain(const Reader& r, const std::string& message) {
    give_up(place(r) + message);
    std::abort();                                    // give_up() has ended the program
}

void open(Reader& r, char* name) {
    File* const f = open_file(name, "r");
    if (!f) give_up(std::format("Unable to open file \"{}\".", name));
    open_text(r, f, name);
    r.depth = 0;
    const uint16_t* count = kBucketCounts;
    while (*count > kDefinitions / 2) ++count;
    r.bucket_count = *count;
    r.buckets.value = allocate(r.bucket_count * uint32_t(sizeof(Ptr<Definition>)));
    r.free = kDefinitions;
    r.definitions.value = allocate(kDefinitions * uint32_t(sizeof(Definition)));
    r.is_open = 1;
}
void close(Reader& r) {
    if (r.current) while (close_text(r)) {}
    release(r.definitions.value);
    release(r.buckets.value);
    r.is_open = 0;
}

char* next(Reader& r) {
    if (!r.current) return nullptr;
    for (;;) {
        const int c = get(file(r));
        if (c == -1) { if (!close_text(r)) return nullptr; continue; }
        if (c != '\n') continue;                     // whatever nobody has read of the last line
        ++r.current->line;
        char* const word = next_in_line(r);
        if (!word) continue;
        capitals(word);
        if (!follow_directive(r, word)) return word;
    }
}
char* next_in_line(Reader& r) {
    if (!r.current) return nullptr;
    char* const word = ptr<char>(kWord);
    std::memset(word, 0, kLongest + 1);
    File& f = file(r);
    int c;
    do c = get(f); while (c != -1 && c != '\n' && c != '"' && is_blank(c));
    if (c == -1) return nullptr;
    if (c == '\n') { unget(c, f); return nullptr; }
    if (begins_remark(c)) { skip_line(f); return nullptr; }
    size_t length = 0;
    if (c == '"') {                                  // up to the next one, even in another line
        while ((c = get(f)) != -1 && c != '"') if (length < kLongest) word[length++] = char(c);
        return word;
    }
    do {
        if (length < kLongest) word[length++] = char(c);
        c = get(f);
    } while (c != -1 && c != '\n' && !is_blank(c) && !begins_remark(c));
    if (c == '\n') unget(c, f);
    else if (c != -1 && begins_remark(c)) skip_line(f);
    return word;
}
bool number_if_any(Reader& r, int32_t& n) {
    char* const word = next_in_line(r);
    if (!word) return false;
    capitals(word);
    if (const Definition* const d = find(r, word)) { n = d->value; return true; }
    if (!consists_of(word, "-0123456789")) complain(r, std::format("{} is not a number", word));
    const char* digit = word + (*word == '-');
    uint32_t value = 0;                              // too many digits leave the lowest 32 bits
    for (; *digit >= '0' && *digit <= '9'; ++digit) value = value * 10 + uint32_t(*digit - '0');
    n = int32_t(*word == '-' ? 0 - value : value);
    return true;
}
int32_t number(Reader& r) {
    int32_t n = 0;
    if (!number_if_any(r, n)) complain(r, "a number is missing");
    return n;
}
double decimal(Reader& r) {
    const char* const word = next_in_line(r);
    if (!word) complain(r, "a number is missing");
    if (!consists_of(word, "-.0123456789")) complain(r, std::format("{} is not a number", word));
    return std::strtod(word, nullptr);
}
bool truth(Reader& r) {
    char* const word = next_in_line(r);
    if (!word) complain(r, "TRUE or FALSE is missing");
    capitals(word);
    if (!std::strcmp(word, "TRUE")) return true;
    if (!std::strcmp(word, "FALSE")) return false;
    const Definition* const d = find(r, word);
    if (!d) complain(r, std::format("{} is neither TRUE nor FALSE", word));
    return d->value;
}
char* text(Reader& r) {
    char* const word = next_in_line(r);
    if (!word) complain(r, "a text is missing");
    return word;
}

void add_memory(const Reader& r, Outputs& out) {
    const auto add = [&](Ptr<OpenText> t) {
        if (!t) return;
        out.push_back({t.value, sizeof(OpenText)});
        out.push_back({t->file.value, sizeof(File)});
    };
    add(r.current);
    for (uint32_t n = 0; n < r.depth; ++n) add(r.outer[n]);
    out.push_back({r.buckets.value, r.bucket_count * uint32_t(sizeof(Ptr<Definition>))});
    out.push_back({r.definitions.value, kDefinitions * uint32_t(sizeof(Definition))});
}
} // namespace ijh::port::words
