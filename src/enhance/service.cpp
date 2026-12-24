#include "enhance/service.h"
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <list>
#include <mutex>
#include <set>
#include <sys/resource.h>
#include <thread>
#include <tuple>
#include <unistd.h>
#include <unordered_map>

namespace ijh::enhance {
namespace {
struct Id {
    uint64_t key;
    Variant variant;
    bool operator==(const Id&) const = default;
};
struct IdHash {
    size_t operator()(const Id& i) const {
        const Variant& v = i.variant;
        return size_t(i.key ^ (uint64_t(v.kind) << 16 | uint64_t(v.algorithm) << 8 | uint64_t(v.factor) << 1 | uint64_t(v.soft_edges)) * 0x9e3779b97f4a7c15ull);
    }
};
using PicturePtr = std::shared_ptr<const Picture>;
constexpr size_t kWaitingFiles = size_t(128) << 20; // pictures kept for writing when there is nothing better to do
} // namespace

struct Service::State {
    struct Job { Request request; uint64_t order = 0; bool running = false; };
    struct Kept { PicturePtr picture; std::list<Id>::iterator age; };
    struct Unsaved { Id id; PicturePtr picture; };
    using Place = std::tuple<int, uint64_t>; // negative priority, order

    explicit State(std::filesystem::path folder, size_t limit) : cache(std::move(folder)), memory_limit(limit) {}
    const Cache cache;
    const size_t memory_limit;
    mutable std::mutex mutex;
    std::condition_variable wake;
    bool stop = false;
    uint64_t order = 0, round = 0;
    std::unordered_map<Id, Job, IdHash> jobs;
    std::set<std::pair<Place, const Id*>> queue; // the ids live in `jobs`
    std::deque<Result> results;
    std::unordered_map<Id, Kept, IdHash> memory;
    std::list<Id> ages;                          // newest first
    size_t memory_used = 0, unsaved_bytes = 0;
    std::deque<Unsaved> unsaved;
    std::vector<std::thread> threads;

    static Place place(const Job& j) { return {-j.request.priority, j.order}; }
    void remember(const Id& id, const PicturePtr& p) {
        if (p->bytes() > memory_limit / 4) return;
        const auto [at, fresh] = memory.try_emplace(id);
        if (!fresh) return;
        ages.push_front(id);
        at->second = {p, ages.begin()};
        memory_used += p->bytes();
        while (memory_used > memory_limit) {
            const auto old = memory.find(ages.back());
            memory_used -= old->second.picture->bytes();
            memory.erase(old);
            ages.pop_back();
        }
    }
    void work();
};

void Service::State::work() {
    ::setpriority(PRIO_PROCESS, id_t(::gettid()), 10); // the game's own threads come first
    std::unique_lock lock(mutex);
    while (true) {
        wake.wait(lock, [&] { return stop || !queue.empty() || !unsaved.empty(); });
        if (stop) return;
        if (queue.empty()) {
            const Unsaved u = std::move(unsaved.front());
            unsaved.pop_front();
            lock.unlock();
            cache.store(u.id.key, u.id.variant, *u.picture); // a full disk only costs the file
            lock.lock();
            unsaved_bytes -= u.picture->bytes();
            continue;
        }
        const Id id = *queue.begin()->second;
        queue.erase(queue.begin());
        Job& job = jobs.at(id);
        job.running = true;
        const auto source = std::move(job.request.source);
        const bool keep = job.request.keep && !cache.folder().empty();
        const uint64_t started = round;
        lock.unlock();

        PicturePtr picture;
        bool fresh = false;
        if (keep) if (auto p = cache.load(id.key, id.variant)) picture = std::make_shared<const Picture>(std::move(*p));
        if (!picture && source) {
            const Source s = source();
            if (s.w > 0 && s.h > 0 && s.pixels.size() == size_t(s.w) * size_t(s.h)) {
                const Variant& v = id.variant;
                picture = std::make_shared<const Picture>(Picture{s.w * v.factor, s.h * v.factor,
                    enlarge({s.pixels.data(), s.w, s.h, s.w}, s.context, v.factor, v.algorithm, v.kind, v.soft_edges)});
                fresh = true;
            }
        }

        lock.lock();
        if (picture) remember(id, picture);
        if (picture && fresh && keep && unsaved_bytes + picture->bytes() <= kWaitingFiles) {
            unsaved_bytes += picture->bytes();
            unsaved.push_back({id, picture});
            wake.notify_one();
        }
        if (started != round) continue; // cancelled; the entry in `jobs` is gone or belongs to a newer request
        jobs.erase(id);
        results.push_back({id.key, id.variant, std::move(picture)});
    }
}

Service::Service(std::filesystem::path folder, int threads, size_t memory_limit) : state_(std::make_unique<State>(std::move(folder), memory_limit)) {
    if (threads <= 0) threads = std::clamp(int(std::thread::hardware_concurrency()) / 2, 1, 6);
    for (int i = 0; i < threads; ++i) state_->threads.emplace_back([s = state_.get()] { s->work(); });
}
Service::~Service() {
    { std::lock_guard lock(state_->mutex); state_->stop = true; }
    state_->wake.notify_all();
    for (auto& t : state_->threads) t.join();
}

void Service::request(Request r) {
    State& s = *state_;
    const Id id{r.key, r.variant};
    {
        std::lock_guard lock(s.mutex);
        if (const auto kept = s.memory.find(id); kept != s.memory.end()) {
            s.ages.splice(s.ages.begin(), s.ages, kept->second.age);
            s.results.push_back({r.key, r.variant, kept->second.picture});
            return;
        }
        const auto [at, fresh] = s.jobs.try_emplace(id);
        State::Job& job = at->second;
        if (!fresh) {
            if (job.running || r.priority <= job.request.priority) return;
            s.queue.erase({State::place(job), &at->first});
            job.request.priority = r.priority;
        } else {
            job.request = std::move(r);
            job.order = s.order++;
        }
        s.queue.insert({State::place(job), &at->first});
    }
    s.wake.notify_one();
}

bool Service::poll(Result& r) {
    State& s = *state_;
    std::lock_guard lock(s.mutex);
    if (s.results.empty()) return false;
    r = std::move(s.results.front());
    s.results.pop_front();
    return true;
}

void Service::cancel_all() {
    State& s = *state_;
    std::unordered_map<Id, State::Job, IdHash> dropped; // destroyed after the lock is released
    std::deque<Result> old;
    std::lock_guard lock(s.mutex);
    ++s.round;
    s.queue.clear();
    s.jobs.swap(dropped);
    s.results.swap(old);
}

size_t Service::waiting() const {
    std::lock_guard lock(state_->mutex);
    return state_->jobs.size();
}
} // namespace ijh::enhance
