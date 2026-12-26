// Names of files, and whole folders of them: the states of the levels that belong to a saved game are copied and removed together. The original changes
// into the folders for that, and refuses drives that do not exist; whole paths make both needless.
#include <cstdio>
#include <cstring>
#include <format>
#include "port/levels.h"
#include "port/levels_platform.h"
#include "port/levels_trial.h"

namespace ijh::port::level {
using namespace guest;
using namespace resource;
namespace {
constexpr addr kStateFolder = 0x45a14c, kSaveFolder = 0x459c20;          // texts, from the settings
constexpr uint32_t kCopied = 0xffff;                                    // at a time
bool is_hidden(const outside::Entry& e) { return e.name.starts_with('.'); }   // above all . and ..

struct Pattern { std::string folder, mask; };
Pattern split(const std::string& pattern) {
    const size_t cut = pattern.rfind('\\');
    return cut == pattern.npos ? Pattern{".", pattern} : Pattern{pattern.substr(0, cut), pattern.substr(cut + 1)};
}

bool remove_matching(const std::string& folder, const std::string& mask);
bool remove_tree(const std::string& folder) { return is_folder(folder.c_str()) && remove_matching(folder, "*.*") && files::remove_folder(folder.c_str()); }
bool remove_matching(const std::string& folder, const std::string& mask) {
    for (const outside::Entry& e : outside::list(folder + '\\' + mask)) {
        const std::string path = folder + '\\' + e.name;
        if (!is_hidden(e) && !(e.is_folder ? remove_tree(path) : files::remove(path.c_str()))) return false;
    }
    return true;
}

bool copy_file(std::string from, std::string to, void* buffer) {
    File* const out = open_file(to.data(), "wb");
    if (!out) return false;
    File* const in = open_file(from.data(), "rb");
    uint32_t n = 0;
    bool good = in;
    if (in) do {
        n = read(*in, buffer, 1, kCopied);
        good = write(*out, buffer, 1, n) == n;
    } while (good && n == kCopied);
    close_file(in);
    close_file(out);
    return good;
}
// Files only: nothing that the game copies has folders in it. The original has a branch for them too, but it leaves the end of a longer name before in the path.
bool copy_matching(const std::string& from, const std::string& mask, const std::string& to, void* buffer) {
    for (const outside::Entry& e : outside::list(from + '\\' + mask))
        if (!e.is_folder && !is_hidden(e) && !copy_file(from + '\\' + e.name, to + '\\' + e.name, buffer)) return false;
    return true;
}
} // namespace

std::string with_backslash(std::string folder) {
    if (!folder.ends_with('\\')) folder += '\\';
    return folder;
}
// A point anywhere in the path counts, also one in the name of a folder, unless a backslash follows it.
std::string with_extension(std::string path, const char* extension) {
    const size_t point = path.rfind('.');
    if (point == path.npos || path[point + 1] == '\\') path += '.';
    else path.resize(point + 1);
    return path + extension;
}
std::string level_state_folder() { return with_backslash(ptr<char>(kStateFolder)); }
std::string level_state_file(uint16_t number) { return level_state_folder() + std::format("{:05}.lvl", number); }
std::string saved_game_folder(int slot) { return with_backslash(ptr<char>(kSaveFolder)) + std::format("{:05}", uint32_t(slot)).substr(0, 5); }

bool is_folder(const char* path) {
    for (const outside::Entry& e : outside::list(path)) if (e.is_folder) return true;
    return false;
}
bool make_folders(const char* path) {
    std::string so_far;
    if (path[0] && path[1] == ':') { so_far.assign(path, 2); path += 2; }
    if (*path == '\\') so_far += *path++;
    for (; *path; so_far += *path++) if (*path == '\\' && !is_folder(so_far.c_str()) && !files::make_folder(so_far.c_str())) return false;
    return so_far.ends_with('\\') || files::make_folder(so_far.c_str());
}
bool remove_folder(const char* path) { return remove_tree(path); }
bool remove_files(const std::string& pattern) {
    const auto [folder, mask] = split(pattern);
    return is_folder(folder.c_str()) && remove_matching(folder, mask);
}
bool copy_files(const std::string& pattern, const std::string& to_folder) {
    const auto [folder, mask] = split(pattern);
    if (!is_folder(folder.c_str()) || !is_folder(to_folder.c_str())) return false;
    addr buffer = allocate(kCopied);
    const bool copied = copy_matching(folder, mask, to_folder, ptr(buffer));
    release(buffer);
    return copied;
}
std::string first_free_name(const char* pattern) {
    char name[0x104];
    int n = 0;
    do std::snprintf(name, sizeof name, pattern, n++); while (files::exists(name));
    return name;
}

namespace {
void given_name(const Call& c, Outputs& out) { out.push_back({c.r.edx, 0x104}); }
// Goes with them: 0x406b44 0x406b6c 0x406b94 0x406c50 0x406c8c 0x406fa0 0x4070a4 0x407140 0x407174 0x407254 0x407748
constexpr Function kFunctions[] = {
    {.where = 0x4072ec, .name = "is it a folder", .run = [](Call& c) { c.r.eax = is_folder(ptr<char>(c.r.eax)); }, .prologue = 8, .vary = trial::use_folders, .variations = 1, .probe = [](Call& c, addr) { c.r.eax = kStateFolder; }},
    {.where = 0x40733c, .name = "make folders", .run = [](Call& c) { c.r.eax = make_folders(ptr<char>(c.r.eax)); }, .prologue = 9},
    {.where = 0x4073d4, .name = "remove a folder", .run = [](Call& c) { c.r.eax = remove_folder(ptr<char>(c.r.eax)); }, .prologue = 9},
    {.where = 0x4074a0, .name = "copy files", .run = [](Call& c) { c.r.eax = copy_files(ptr<char>(c.r.eax), ptr<char>(c.r.edx)); }, .prologue = 9},
    {.where = 0x407688, .name = "remove files", .run = [](Call& c) { c.r.eax = remove_files(ptr<char>(c.r.eax)); }, .prologue = 7},
    {.where = 0x407848, .name = "first free name", .run = [](Call& c) { std::strcpy(ptr<char>(c.r.edx), first_free_name(ptr<char>(c.r.eax)).c_str()); }, .prologue = 5, .result = 0, .outputs = given_name},
};
} // namespace
std::span<const Function> folder_functions() { return kFunctions; }
} // namespace ijh::port::level
