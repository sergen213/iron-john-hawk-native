#pragma once
// Files as the program's C library gives them. The library is not rewritten; this takes its place, also for what is still
// original, so that a stream can be opened by one and read by the other.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "runtime/guest.h"

namespace ijh::port::files {
using Stream = guest::addr;               // 0: none

void install();                           // after the program is mapped

Stream open(const char* name, const char* mode);
int close(Stream);
uint32_t read(void* to, uint32_t size, uint32_t count, Stream);
uint32_t write(const void* from, uint32_t size, uint32_t count, Stream);
enum Whence : uint32_t { FromStart, FromHere, FromEnd };
int seek(Stream, int32_t offset, uint32_t whence);
int32_t tell(Stream);
int get(Stream);                          // -1 at the end
void unget(int c, Stream);
bool at_end(Stream);                      // something has tried to read past the end

bool exists(const char* name);
uint32_t size(const char* name);          // 0 if there is none
bool remove(const char* name);
bool copy(const char* from, const char* to);
bool make_folder(const char* name);       // false if it is there
bool remove_folder(const char* name);     // an empty one

// For the journal: the open streams with their positions.
struct Open {
    std::string name;
    std::shared_ptr<const uint8_t> data;  // of a file to read
    uint32_t bytes = 0;
    std::vector<uint8_t> written;         // to a file to write; it gets there when the stream is closed
    std::string path;
    uint32_t at = 0;
    int pushed = -1;                      // put back by unget
    bool used = false, writing = false, binary = false, ended = false;
    bool operator==(const Open&) const = default;
};
using State = std::vector<Open>;
State state();
void restore(const State&);
std::string difference(const State& ours);
} // namespace ijh::port::files
