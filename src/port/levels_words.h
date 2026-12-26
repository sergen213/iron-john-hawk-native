#pragma once
// The original's reader of texts, for levels and scripts that are not compiled: words separated by blanks, "texts in quotation marks", remarks from ; or /
// to the end of the line, and #define, #include and #message. The disc has no such file, but the settings ReadBinaryText and ReadXFiles let the program use them.
#include <cstdint>
#include "port/resources.h"

namespace ijh::port::words {
#pragma pack(push, 1)
struct OpenText {
    uint16_t line;
    char name[0x32];
    guest::Ptr<resource::File> file;
};
struct Definition { guest::Ptr<Definition> next; int32_t value; char name[25]; };
struct Reader {
    guest::Ptr<OpenText> current;
    guest::Ptr<OpenText> outer[16];                  // that have included it
    uint16_t depth;
    uint16_t bucket_count;
    guest::Ptr<guest::Ptr<Definition>> buckets;      // the definitions by a sum of their characters
    int32_t free;                                    // definitions; they are used from the last to the first
    guest::Ptr<Definition> definitions;
    uint32_t is_open;
};
#pragma pack(pop)
static_assert(sizeof(OpenText) == 0x38 && sizeof(Definition) == 0x21 && sizeof(Reader) == 0x58 && offsetof(Reader, buckets) == 0x48);

constexpr guest::addr kWord = 0x4e6c50;              // where the last word lies; at most 127 characters

void open(Reader&, char* name);                      // turns the name into capitals [0x4153d8]
void close(Reader&);                                 // [0x4154c0]
[[noreturn]] void complain(const Reader&, const std::string& message);      // with file and line [0x414a00]
std::string place(const Reader&);

char* next(Reader&);                                 // the first word of the next line that has one, in capitals; nullptr at the end [0x414d88]
// The next word of the same line. All but the first two complain if there is none or if it is of another kind.
char* next_in_line(Reader&);                         // nullptr if there is none [0x414b8c]
bool number_if_any(Reader&, int32_t&);               // a number or something defined [0x4151b0]
int32_t number(Reader&);                             // [0x41510c]
double decimal(Reader&);                             // [0x41513c]
bool truth(Reader&);                                 // [0x41516c]
char* text(Reader&);                                 // [0x4150e4]

void capitals(char* text);
void add_memory(const Reader&, resource::Outputs&);  // what a comparison has to keep, besides the reader itself
} // namespace ijh::port::words
