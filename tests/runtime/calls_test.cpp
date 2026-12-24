// Calls from native code into the program: registers, stack arguments, bounds of the stack, and what happens when code faults.
#include "support/guest_thread.h"
#include <atomic>
#include <csignal>
#include <cstdlib>
#include <sys/mman.h>
#include <thread>

using namespace ijh::test;

TEST(Calls, WatcomRegistersAndStackArguments) {
    // eax + 2 edx + 4 ebx + 8 ecx + 16 [esp+4] + 32 [esp+8]
    const addr f = code({0x8d, 0x04, 0x50, 0x8d, 0x04, 0x98, 0x8d, 0x04, 0xc8, 0x8b, 0x4c, 0x24, 4, 0xc1, 0xe1, 4, 0x01, 0xc8, 0x8b, 0x4c, 0x24, 8, 0xc1, 0xe1, 5, 0x01, 0xc8, 0xc3});
    on_guest([&] {
        Regs r{};
        r.eax = 1; r.edx = 10; r.ebx = 100; r.ecx = 1000;
        EXPECT_EQ(call_with(f, r, {3, 5}), 1u + 20 + 400 + 8000 + 48 + 160);
        EXPECT_EQ(r.eax, 1u); // the caller's copy stays
    });
}
TEST(Calls, CalleeMayPopItsArguments) {
    const addr caller_pops = code({0x8b, 0x44, 0x24, 4, 0x2b, 0x44, 0x24, 8, 0xc3});           // eax = a - b
    const addr callee_pops = code({0x8b, 0x44, 0x24, 4, 0x2b, 0x44, 0x24, 8, 0xc2, 8, 0});
    on_guest([&] {
        for (int i = 0; i < 100'000; ++i) { // a stack that leaks four bytes per call would run out
            ASSERT_EQ(call(caller_pops, {9, 4}), 5u);
            ASSERT_EQ(call(callee_pops, {9, 4}), 5u);
        }
    });
}
TEST(Calls, SeventeenArgumentsInOrder) {
    const addr last = code({0x8b, 0x44, 0x24, 0x44, 0xc3}), first = code({0x8b, 0x44, 0x24, 4, 0xc3}); // [esp+4+16*4], [esp+4]
    on_guest([&] {
        EXPECT_EQ(call(last, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17}), 17u);
        EXPECT_EQ(call(first, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17}), 1u);
    });
}
TEST(Calls, StackBoundsHoldTheStackInUse) {
    const addr esp = code({0x89, 0xe0, 0xc3}); // mov eax, esp
    on_guest([&] {
        const Bounds b = stack_bounds();
        EXPECT_EQ(b.high - b.low, 0x100000u);
        const addr at = call(esp);
        EXPECT_GE(at, b.low); EXPECT_LT(at, b.high);
        EXPECT_GT(at, b.high - 0x1000) << "a fresh stack begins at its end";
        EXPECT_EQ(ref<uint32_t>(current()->teb + 4), b.high); // where the C library looks
        EXPECT_EQ(ref<uint32_t>(current()->teb + 8), b.low);
    });
    EXPECT_EQ(stack_bounds().low, 0u); EXPECT_EQ(stack_bounds().high, 0u); // no guest thread
}
TEST(Calls, StackSizesAreRoundedUp) {
    static Bounds seen;
    const addr look = make_thunk("look", [](Call& c) { seen = stack_bounds(); c.r.eax = 7; }, 4);
    for (const auto& [asked, given] : {std::pair{0u, 0x100000u}, {0x100000u, 0x100000u}, {0x180001u, 0x190000u}}) {
        prepare_guest();
        EXPECT_EQ(exit_code_of(create_thread(look, 0, asked, false, nullptr)), 7u);
        EXPECT_EQ(seen.high - seen.low, given);
    }
}
TEST(Calls, CallerAddressIsTheReturnAddress) {
    static addr seen;
    prepare_guest();
    const addr t = make_thunk("who", [](Call&) { seen = caller_address(); }, 0);
    const addr f = alloc_code(8);
    const uint8_t text[] = {0xb8, uint8_t(t), uint8_t(t >> 8), uint8_t(t >> 16), uint8_t(t >> 24), 0xff, 0xd0, 0xc3}; // mov eax, t; call eax; ret
    std::copy(std::begin(text), std::end(text), ptr<uint8_t>(f));
    on_guest([&] { call(f); });
    EXPECT_EQ(seen, f + 7);
    EXPECT_EQ(caller_address(), 0u);
}
TEST(Calls, DeepNestingAcrossTheBorder) {
    static addr self;
    prepare_guest();
    self = make_thunk("down", [](Call& c) { c.r.eax = c.args[0] ? 1 + call(self, {c.args[0] - 1}) : 0; }, 4);
    on_guest([] { EXPECT_EQ(call(self, {200}), 200u); });
}
TEST(Calls, ThreadsGetTheirMemoryBack) {
    prepare_guest();
    static Bounds seen;
    const addr look = make_thunk("look", [](Call&) { seen = stack_bounds(); }, 4);
    std::vector<addr> stacks;
    for (int i = 0; i < 300; ++i) {
        exit_code_of(create_thread(look, 0, 0x800000, false, nullptr)); // 300 stacks of 8 MiB do not fit at once
        ASSERT_NE(seen.low, 0u) << i;
        stacks.push_back(std::exchange(seen, {}).low);
    }
    EXPECT_LE(*std::ranges::max_element(stacks) - *std::ranges::min_element(stacks), 0x4000000u); // the thread may still be leaving when the next begins
}
TEST(Memory, ExhaustionIsReportedNotFatal) {
    prepare_guest();
    EXPECT_EQ(alloc(size_t(3) << 30), 0u);
    std::vector<addr> all;
    for (addr a; (a = alloc_pages(256u << 20));) { all.push_back(a); ASSERT_LT(all.size(), 20u); }
    EXPECT_GE(all.size(), 4u);
    EXPECT_EQ(alloc(300u << 20), 0u);
    const addr small = alloc(100); // small blocks still find room
    EXPECT_NE(small, 0u);
    EXPECT_EQ(guest::realloc(small, 300u << 20), 0u);
    EXPECT_EQ(alloc_size(small), 100u); // and stay valid when they cannot grow
    guest::free(small);
    for (const addr a : all) free_pages(a, 256u << 20);
    const addr again = alloc(300u << 20);
    EXPECT_NE(again, 0u);
    guest::free(again);
}
TEST(Memory, PagesComeBackZeroedAndNotExecutable) {
    prepare_guest();
    const addr a = alloc_pages(0x10000, true);
    std::memset(ptr(a), 0xc3, 0x10000);
    free_pages(a, 0x10000);
    const addr b = alloc_pages(0x10000);
    ASSERT_EQ(a, b);
    EXPECT_TRUE(std::all_of(ptr<uint8_t>(b), ptr<uint8_t>(b) + 0x10000, [](uint8_t v) { return v == 0; }));
    free_pages(b, 0x10000);
}
TEST(Memory, FreeingTwiceIsNoticed) {
    prepare_guest();
    const addr a = alloc(64);
    guest::free(a);
    guest::free(a); // logged
    const addr b = alloc(64), c = alloc(64);
    EXPECT_NE(b, c);
    guest::free(b); guest::free(c);
}

// These end the process, so each runs in one of its own, which begins from main().
namespace {
void in_new_process() { GTEST_FLAG_SET(death_test_style, "threadsafe"); }
template <class F> bool eventually(F f) {
    for (uint32_t ms = 0; ms < kPatience; ms += 10) { if (f()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    return false;
}
int without_memory_at(uintptr_t taken) {
    void* p = mmap(reinterpret_cast<void*>(taken), 0x10000, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    return p == reinterpret_cast<void*>(taken) && !init_memory() ? 0 : 1;
}
int fault_in_the_guest() {
    static std::string report;
    set_crash_hook([](const char* r) { report = r; });
    create_thread(code({0x90, 0xa1, 0x10, 0, 0, 0, 0xc3}), 0, 0, false, nullptr); // nop; mov eax, [10h]; without any handler
    uint32_t result = 0;
    return eventually([&] { return has_exited(&result) && crashed(); }) && result == 0xc0000005 && !report.empty() ? 0 : 1;
}
int exit_while_waiting() {
    const std::function<void()> body = [] {
        const uint32_t hs[] = {handles().add(new EventObject(true, false))};
        wait_objects(hs, false, ~0u);
    };
    const uint32_t t = start_on_guest(body);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    request_exit(3);
    request_exit(4);                                                 // the first one counts
    uint32_t result = 0;
    return eventually([&] { return handles().as<ThreadObject>(t)->exit_code() != 0x103; }) && has_exited(&result) && result == 3 && !crashed() ? 0 : 1;
}
} // namespace
TEST(MemoryDeathTest, OccupiedLowAddressesAreReported) {
    in_new_process();
    for (const uintptr_t taken : {0x00400000, 0x08000000, 0x40000000}) EXPECT_EXIT(_exit(without_memory_at(taken)), testing::ExitedWithCode(0), "cannot reserve guest memory");
}
TEST(FaultDeathTest, FaultInNativeCodeEndsTheProcess) { // a bug of ours must not look like one of the game
    in_new_process();
    EXPECT_EXIT(on_guest([] { volatile uintptr_t nowhere = 8; *reinterpret_cast<volatile int*>(nowhere) = 1; }), [](int status) { return !(WIFEXITED(status) && WEXITSTATUS(status) == 0); }, "host code"); // AddressSanitizer turns the signal into an exit status
}
TEST(FaultDeathTest, GuestFaultStopsTheGuestAndKeepsUsAlive) { in_new_process(); EXPECT_EXIT(_exit(fault_in_the_guest()), testing::ExitedWithCode(0), ""); }
TEST(ExitDeathTest, WaitingThreadsEndWithTheProgram) { in_new_process(); EXPECT_EXIT(_exit(exit_while_waiting()), testing::ExitedWithCode(0), ""); }
