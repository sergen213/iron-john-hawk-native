#include "reference/guest_thread.h"
#include <atomic>
#include <thread>

using namespace ijh::test;
namespace {
uint32_t wait(uint32_t h, uint32_t ms = 0) { const uint32_t hs[] = {h}; return wait_objects(hs, false, ms); }
struct Handle {
    uint32_t value;
    explicit Handle(Object* o) : value(handles().add(o)) {}
    ~Handle() { handles().close(value); }
    template <class T> auto as() const { return handles().as<T>(value); }
};
} // namespace

TEST(Sync, SemaphoreCounts) {
    const Handle s(new SemaphoreObject(2, 3));
    EXPECT_EQ(wait(s.value), 0u); EXPECT_EQ(wait(s.value), 0u);
    EXPECT_EQ(wait(s.value), kWaitTimeout);
    int32_t before = -1;
    EXPECT_TRUE(s.as<SemaphoreObject>()->post(2, &before)); EXPECT_EQ(before, 0);
    EXPECT_FALSE(s.as<SemaphoreObject>()->post(2, &before)); EXPECT_EQ(before, 2); // more than the maximum: nothing is added
    EXPECT_FALSE(s.as<SemaphoreObject>()->post(0, nullptr));
    EXPECT_FALSE(s.as<SemaphoreObject>()->post(-1, nullptr));
    EXPECT_TRUE(s.as<SemaphoreObject>()->post(1, nullptr));
    for (int i = 0; i < 3; ++i) EXPECT_EQ(wait(s.value), 0u);
    EXPECT_EQ(wait(s.value), kWaitTimeout);
}
TEST(Sync, EveryPostWakesOneWaiter) {
    const Handle s(new SemaphoreObject(0, 1 << 20));
    std::atomic<int> taken{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) threads.emplace_back([&] { while (wait(s.value, kPatience) == 0) if (++taken > 1000) break; });
    for (int i = 0; i < 500; ++i) s.as<SemaphoreObject>()->post(2, nullptr);
    for (int ms = 0; taken < 1000 && ms < int(kPatience); ++ms) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    EXPECT_EQ(taken, 1000);
    EXPECT_EQ(wait(s.value), kWaitTimeout); // nothing is left over
    s.as<SemaphoreObject>()->post(4, nullptr);
    for (auto& t : threads) t.join();
    EXPECT_EQ(taken, 1004);
}
TEST(Sync, WaitForAllTakesNothingUntilAllAreReady) {
    const Handle s(new SemaphoreObject(1, 1)), e(new EventObject(false, false));
    const uint32_t both[] = {s.value, e.value};
    EXPECT_EQ(wait_objects(both, true, 5), kWaitTimeout);
    EXPECT_EQ(wait(s.value), 0u); // still there
    s.as<SemaphoreObject>()->post(1, nullptr);
    e.as<EventObject>()->set();
    EXPECT_EQ(wait_objects(both, true, 0), 0u);
    EXPECT_EQ(wait(s.value), kWaitTimeout); EXPECT_EQ(wait(e.value), kWaitTimeout);
}
TEST(Sync, MutexBelongsToAThread) {
    const Handle m(new MutexObject(0)), locked(new EventObject(true, false)), leave(new EventObject(true, false));
    const std::function<void()> owner = [&] {
        EXPECT_EQ(wait(m.value), 0u); EXPECT_EQ(wait(m.value), 0u); // twice
        locked.as<EventObject>()->set();
        EXPECT_EQ(wait(leave.value, kPatience), 0u);
        EXPECT_TRUE(m.as<MutexObject>()->unlock(current_thread_id())); EXPECT_TRUE(m.as<MutexObject>()->unlock(current_thread_id()));
        EXPECT_FALSE(m.as<MutexObject>()->unlock(current_thread_id()));
    };
    const uint32_t thread = start_on_guest(owner);
    on_guest([&] {
        EXPECT_EQ(wait(locked.value, kPatience), 0u);
        EXPECT_EQ(wait(m.value), kWaitTimeout);
        EXPECT_FALSE(m.as<MutexObject>()->unlock(current_thread_id()));
        leave.as<EventObject>()->set();
        EXPECT_EQ(wait(m.value, kPatience), 0u);
        m.as<MutexObject>()->unlock(current_thread_id());
    });
    exit_code_of(thread);
}
TEST(Sync, SuspendedThreadWaitsForResume) {
    prepare_guest();
    static std::atomic<int> ran;
    ran = 0;
    const addr body = make_thunk("run", [](Call& c) { ++ran; c.r.eax = 5; }, 4);
    uint32_t id = 0;
    const uint32_t t = create_thread(body, 0, 0, true, &id);
    EXPECT_NE(id, 0u);
    EXPECT_EQ(wait(t, 30), kWaitTimeout);
    EXPECT_EQ(ran, 0); EXPECT_EQ(handles().as<ThreadObject>(t)->exit_code(), 0x103u);
    EXPECT_EQ(handles().as<ThreadObject>(t)->resume(), 1u);
    EXPECT_EQ(exit_code_of(t), 5u);
    EXPECT_EQ(ran, 1);
}
TEST(Sync, HandlesAreCheckedAndReused) {
    for (const uint32_t bad : {0u, 1u, 0x40u + 4 * 100'000, 0xffffffffu, 0xfffffffeu}) {
        EXPECT_EQ(handles().get(bad), nullptr); EXPECT_FALSE(handles().close(bad)); EXPECT_EQ(wait(bad), kWaitFailed);
    }
    uint32_t highest = 0;
    for (int i = 0; i < 1000; ++i) { const Handle h(new EventObject(false, false)); highest = std::max(highest, h.value); }
    const Handle now(new EventObject(false, false));
    EXPECT_LE(highest, now.value);
    EXPECT_FALSE(now.as<SemaphoreObject>()); // another kind of object
    EXPECT_TRUE(now.as<EventObject>());
}
