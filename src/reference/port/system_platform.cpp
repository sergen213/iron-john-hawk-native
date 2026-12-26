// system_platform.h by way of the emulated Windows, for the comparison with the original.
#include "port/system_platform.h"
#include "port/script_engine.h"
#include <array>
#include <cstring>

namespace ijh::port::platform {
using namespace guest;
namespace {
enum Import : addr { MessageBoxA = 0x43f3a8, FindClose = 0x43f4ec, FindFirstFileA = 0x43f4f0, FindNextFileA = 0x43f4f4, GetCurrentDirectoryA = 0x43f514, GetDiskFreeSpaceA = 0x43f528, GetPrivateProfileIntA = 0x43f558 };
uint32_t system(Import f, std::initializer_list<uint32_t> a) { return guest::call(ref<addr>(f), a); }
constexpr uint32_t kPath = 0x104;
} // namespace

std::vector<Entry> list(const std::string& pattern) {
    constexpr uint32_t kNone = ~0u, kFolder = 0x10;
#pragma pack(push, 1)
    struct Found { uint32_t attributes; uint8_t times_and_size[40]; char name[260], alternate[14]; };
#pragma pack(pop)
    static_assert(sizeof(Found) == 318);
    static thread_local const addr place = guest::alloc(sizeof(Found)), text = guest::alloc(0x200);
    const Found& found = ref<Found>(place);
    std::vector<Entry> all;
    std::strncpy(ptr<char>(text), pattern.c_str(), 0x1ff);
    const uint32_t search = system(FindFirstFileA, {text, place});
    if (search == kNone) return all;
    do all.push_back({found.name, (found.attributes & kFolder) != 0}); while (system(FindNextFileA, {search, place}));
    system(FindClose, {search});
    return all;
}
std::string current_folder() {
    static const addr folder = alloc(kPath);
    return system(GetCurrentDirectoryA, {kPath, folder}) ? ptr<char>(folder) : "";
}
uint32_t free_space(char drive) {
    static const addr root = alloc(4), numbers = alloc(16);
    std::memcpy(ptr(root), "?:\\", 4);
    *ptr<char>(root) = drive;
    system(GetDiskFreeSpaceA, {root, numbers, numbers + 4, numbers + 8, numbers + 12});
    return ref<uint32_t>(numbers) * ref<uint32_t>(numbers + 4) * ref<uint32_t>(numbers + 8);
}
bool ask_again(addr text) {
    constexpr uint32_t kRetryOrCancel = 0x15, kCancel = 2;
    const engine::Shared<std::array<char, 10>> title(std::to_array("Iron John"));
    return system(MessageBoxA, {0, text, title.at(), kRetryOrCancel}) != kCancel;
}
int read_setting_for_script(addr section, addr key, addr file) { return int(engine::call(ref<addr>(GetPrivateProfileIntA), {}, {section, key, 0, file})); }
} // namespace ijh::port::platform
