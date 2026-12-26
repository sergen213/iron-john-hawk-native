// The loader with small PE files made here. The rules are those of a Watcom executable: a fixed address, and sections of
// uninitialised data that claim a size in the file but have no place there.
#include "support/folder.h"
#include "reference/guest_thread.h"
#include <cstdlib>
#include <thread>

using namespace ijh::test;
namespace {
constexpr addr kBase = 0x00400000;
struct Exe {
    std::string bytes = std::string(0x600, '\0');
    void put(size_t at, uint32_t v, int n = 4) { for (int i = 0; i < n; ++i) bytes[at + size_t(i)] = char(v >> (8 * i)); }
    void text(size_t at, std::string_view s) { bytes.replace(at, s.size(), s); }
    static constexpr size_t kPe = 0x80, kOptional = kPe + 24, kSections = kOptional + 224;
    // Code at 0x1000 (file 0x200), data at 0x2000 (file 0x400), 0x3000 bytes of uninitialised data at 0x3000.
    Exe() {
        text(0, "MZ"); put(0x3c, kPe);
        text(kPe, std::string_view("PE\0\0", 4)); put(kPe + 4, 0x14c, 2); put(kPe + 6, 3, 2); put(kPe + 20, 224, 2);
        put(kOptional, 0x10b, 2); put(kOptional + 16, 0x1000); put(kOptional + 28, kBase); put(kOptional + 32, 0x1000); put(kOptional + 36, 0x200);
        put(kOptional + 56, 0x6000); put(kOptional + 60, 0x200); put(kOptional + 92, 16);
        section(0, ".text", 0x100, 0x1000, 0x200, 0x200);
        section(1, ".data", 0x200, 0x2000, 0x200, 0x400);
        section(2, ".bss", 0, 0x3000, 0x3000, 0);
        // Imports: one name of one library.
        put(kOptional + 96 + 8, 0x2000); put(kOptional + 96 + 12, 40);
        put(0x400, 0x2040); put(0x40c, 0x2060); put(0x410, 0x2050);
        put(0x440, 0x2070); put(0x450, 0x2070); text(0x460, "TESTLIB.dll"); text(0x472, "Answer");
        // entry: call [402050h]; add eax, [403000h]; ret
        const uint8_t code[] = {0xff, 0x15, 0x50, 0x20, 0x40, 0, 0x03, 0x05, 0, 0x30, 0x40, 0, 0xc3};
        text(0x200, {reinterpret_cast<const char*>(code), sizeof code});
    }
    void section(size_t n, const char* name, uint32_t virtual_size, uint32_t rva, uint32_t raw_size, uint32_t raw) {
        const size_t at = kSections + n * 40;
        text(at, name); put(at + 8, virtual_size); put(at + 12, rva); put(at + 16, raw_size); put(at + 20, raw);
    }
};
void new_process() { GTEST_FLAG_SET(death_test_style, "threadsafe"); }
uint32_t run_to_the_end(const Module& m) {
    std::string error;
    if (!start_main(m, 0x100000, error)) return ~0u;
    uint32_t result = ~0u;
    for (int i = 0; i < 12'000 && !has_exited(&result); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return result;
}
int bound_program() {
    prepare_guest();
    export_symbol("testlib", "Answer", make_thunk("Answer", [](Call& c) { c.r.eax = 42; }, 0));
    std::string error;
    const Folder dir;
    const auto m = load_module(dir.put("Game.EXE", Exe().bytes), false, error);
    const bool good = m && m->base == kBase && m->name == "game" && find_module("GAME.EXE") && module_at(kBase + 0x2000) && !module_at(kBase + 0x6000)
        && ref<uint32_t>(kBase + 0x5ffc) == 0 && describe(kBase + 0x1234) == "game:0x401234";
    return good && run_to_the_end(*m) == 42 ? 0 : 1;
}
int unbound_program() {
    std::string error;
    const Folder dir;
    const auto m = load_module(dir.put("game.exe", Exe().bytes), false, error);
    return m && run_to_the_end(*m) == 4 ? 0 : 1;
}
} // namespace

// The image can be mapped only once per process.
TEST(LoaderDeathTest, MapsBindsAndRunsAProgram) {
    new_process();
    EXPECT_EXIT(_exit(bound_program()), testing::ExitedWithCode(0), "");
}
TEST(LoaderDeathTest, UnknownImportsMatterOnlyWhenCalled) {
    new_process();
    EXPECT_EXIT(_exit(unbound_program()), testing::ExitedWithCode(0), "TESTLIB.dll!Answer, which is not implemented");
}
TEST(Loader, DamagedFilesAreRefused) {
    Folder dir;
    std::vector<std::pair<const char*, std::string>> all{{"empty", ""}, {"short", "MZ"}, {"text", std::string(5000, 'x')}, {"cut in the data", Exe().bytes.substr(0, 0x500)}, {"cut in the headers", Exe().bytes.substr(0, 0x130)}};
    const auto with = [&](const char* what, size_t at, uint32_t v, int n = 4) { Exe e; e.put(at, v, n); all.emplace_back(what, e.bytes); };
    with("header outside", 0x3c, 0x5f0); with("header far outside", 0x3c, 0xfffffff0); with("no signature", Exe::kPe, 0);
    with("other processor", Exe::kPe + 4, 0x8664, 2); with("64 bit", Exe::kOptional, 0x20b, 2); with("too many sections", Exe::kPe + 6, 0xffff, 2);
    with("huge image", Exe::kOptional + 56, 0xf0000000); with("huge headers", Exe::kOptional + 60, 0x10000);
    with("section behind the image", Exe::kSections + 12, 0x7000); with("section wraps around", Exe::kSections + 12, 0xfffffff0);
    with("raw data outside", Exe::kSections + 20, 0x5f0); with("raw data far outside", Exe::kSections + 20, 0xfffffff0);
    with("large uninitialised data", Exe::kSections + 80 + 16, 0x10000);
    for (const auto& [what, bytes] : all) {
        std::string error;
        EXPECT_FALSE(load_module(dir.put("bad.exe", bytes), false, error)) << what;
        EXPECT_NE(error.find("bad.exe"), std::string::npos) << what << ": " << error;
    }
    std::string error;
    EXPECT_FALSE(load_module(dir / "missing.exe", false, error));
    EXPECT_FALSE(error.empty());
}
TEST(Loader, PatchesOnlyTheVerifiedCode) {
    const addr f = code({0xb8, 1, 0, 0, 0, 0xc3}); // mov eax, 1
    const uint8_t wrong[] = {0xb8, 2}, right[] = {0xb8, 1}, now[] = {0xb8, 9};
    patch(f, wrong, now);
    EXPECT_EQ(ref<uint8_t>(f + 1), 1);
    patch(f, right, now);
    on_guest([&] { EXPECT_EQ(call(f), 9u); });
}
