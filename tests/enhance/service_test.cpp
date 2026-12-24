#include "enhance/service.h"
#include "pictures.h"
#include <atomic>
#include <chrono>
#include <future>
#include <thread>

using namespace test;
using namespace std::chrono_literals;
namespace {
constexpr Variant kVariant{Kind::Sprite, Upscaler::Sharp, 2, true};
Source source(uint64_t key, int w = 20, int h = 16) { return {key, Kind::Sprite, w, h, painting(w, h, unsigned(key)).pixels, {}}; }
Request request(uint64_t key, int priority = 0, std::atomic<int>* calls = nullptr) {
    return {key, kVariant, priority, true, [=] { if (calls) ++*calls; return source(key); }};
}
std::vector<Result> collect(Service& s, size_t n) {
    std::vector<Result> out;
    const auto end = std::chrono::steady_clock::now() + 20s;
    while (out.size() < n && std::chrono::steady_clock::now() < end) { Result r; if (s.poll(r)) out.push_back(std::move(r)); else std::this_thread::sleep_for(1ms); }
    EXPECT_EQ(out.size(), n);
    return out;
}
// Holds the only worker until it is told to go on. Has to outlive the service.
struct Gate {
    std::promise<void> open, entered;
    std::shared_future<void> wait = open.get_future().share();
    Request request(uint64_t key) { return {key, kVariant, 100, true, [this, key] { entered.set_value(); wait.wait(); return source(key); }}; }
    void close(Service& s, uint64_t key) { s.request(request(key)); entered.get_future().wait(); }
};
} // namespace

TEST(Service, DeliversWhatEnlargeMakes) {
    const Folder f;
    Service s(f.path, 3);
    for (uint64_t k = 1; k <= 20; ++k) s.request(request(k));
    for (const Result& r : collect(s, 20)) {
        ASSERT_TRUE(r.picture);
        EXPECT_EQ(r.variant, kVariant);
        const Source from = source(r.key);
        EXPECT_EQ(r.picture->pixels, enlarge({from.pixels.data(), from.w, from.h, from.w}, {}, 2, Upscaler::Sharp, Kind::Sprite, true));
    }
    EXPECT_EQ(s.waiting(), 0u);
    Result r;
    EXPECT_FALSE(s.poll(r));
}

TEST(Service, OneAnswerForManyQuestions) {
    const Folder f;
    std::atomic<int> calls{0};
    Gate gate;
    Service s(f.path, 1);
    gate.close(s, 99);
    for (int i = 0; i < 50; ++i) s.request(request(1, i % 3, &calls));
    EXPECT_EQ(s.waiting(), 2u);
    gate.open.set_value();
    collect(s, 2);
    std::this_thread::sleep_for(20ms);
    Result r;
    EXPECT_FALSE(s.poll(r));
    s.request(request(1, 0, &calls)); // from memory now
    ASSERT_TRUE(s.poll(r));
    EXPECT_EQ(r.key, 1u);
    EXPECT_EQ(calls, 1);
}

TEST(Service, HigherPriorityFirstThenFirstCome) {
    Gate gate;
    Service s({}, 1);
    gate.close(s, 99);
    for (const auto& [key, priority] : {std::pair{1, 0}, {2, 5}, {3, 0}, {4, 5}, {5, 1}}) s.request(request(uint64_t(key), priority));
    s.request(request(3, 9)); // asked again, more urgent
    gate.open.set_value();
    std::vector<uint64_t> order;
    for (const Result& r : collect(s, 6)) order.push_back(r.key);
    EXPECT_EQ(order, (std::vector<uint64_t>{99, 3, 2, 4, 5, 1}));
}

TEST(Service, CallsDoNotWaitForTheWork) {
    Gate gate;
    Service s({}, 1);
    gate.close(s, 99);
    const auto start = std::chrono::steady_clock::now();
    for (uint64_t k = 1; k <= 500; ++k) s.request(request(k));
    Result r;
    EXPECT_FALSE(s.poll(r));
    s.cancel_all();
    EXPECT_LT(std::chrono::steady_clock::now() - start, 2s); // the worker is still held
    EXPECT_EQ(s.waiting(), 0u);
    gate.open.set_value();
}

TEST(Service, NothingOldAfterCancelling) {
    const Folder f;
    std::atomic<int> calls{0};
    Gate gate;
    Service s(f.path, 1);
    gate.close(s, 99);
    s.request(request(1, 0, &calls));
    s.cancel_all();
    s.request(request(2));
    gate.open.set_value();
    EXPECT_EQ(collect(s, 1)[0].key, 2u);
    std::this_thread::sleep_for(20ms);
    Result r;
    EXPECT_FALSE(s.poll(r));
    EXPECT_EQ(calls, 0);
    s.request(request(1, 0, &calls)); // can be asked for again
    EXPECT_EQ(collect(s, 1)[0].key, 1u);
}

TEST(Service, UsesTheFilesOfAnEarlierRun) {
    const Folder f;
    const Cache cache(f.path);
    {
        Service s(f.path, 2);
        for (uint64_t k = 1; k <= 5; ++k) s.request(request(k));
        Request passing = request(6);
        passing.keep = false;
        s.request(std::move(passing));
        collect(s, 6);
        for (int i = 0; i < 5000 && cache.size().files < 5; ++i) std::this_thread::sleep_for(1ms); // written when there is time
    }
    EXPECT_EQ(cache.size().files, 5u);
    EXPECT_FALSE(cache.contains(6, kVariant));
    std::atomic<int> calls{0};
    Service s(f.path, 2);
    for (uint64_t k = 1; k <= 5; ++k) s.request(request(k, 0, &calls));
    for (const Result& r : collect(s, 5)) EXPECT_TRUE(r.picture);
    EXPECT_EQ(calls, 0);
}

TEST(Service, ForgetsOldPicturesAboveTheLimit) {
    std::atomic<int> calls{0};
    const size_t one = 40 * 32 * 4;
    Service s({}, 1, one * 5);
    for (uint64_t k = 1; k <= 5; ++k) { s.request(request(k, 0, &calls)); collect(s, 1); }
    s.request(request(1, 0, &calls)); collect(s, 1); // used again
    s.request(request(6, 0, &calls)); collect(s, 1); // pushes out number 2
    EXPECT_EQ(calls, 6);
    s.request(request(1, 0, &calls)); collect(s, 1);
    EXPECT_EQ(calls, 6);
    s.request(request(2, 0, &calls)); collect(s, 1);
    EXPECT_EQ(calls, 7);
}

TEST(Service, AMissingSourceIsAnEmptyAnswer) {
    Service s({}, 1);
    s.request({1, kVariant, 0, true, [] { return Source{}; }});
    s.request({2, kVariant, 0, true, {}});
    for (const Result& r : collect(s, 2)) EXPECT_FALSE(r.picture);
}
