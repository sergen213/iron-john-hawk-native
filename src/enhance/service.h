#pragma once
// Enlarges pictures for the running game on threads of its own. No call waits for work or for the disk.
#include "enhance/cache.h"
#include "enhance/sources.h"
#include <functional>
#include <memory>

namespace ijh::enhance {
struct Request {
    uint64_t key = 0;
    Variant variant;
    int priority = 0;                // higher first; what is on the screen before what may come
    bool keep = true;                // on disk too. Off for pictures that change all the time, like the display
    std::function<Source()> source;  // called on a worker, only if the picture is not in the cache; an empty source fails
};
struct Result {
    uint64_t key = 0;
    Variant variant;
    std::shared_ptr<const Picture> picture; // null if the source gave nothing
};

class Service {
public:
    // threads 0: a sensible number for a computer that runs the game as well. An empty folder means no disk cache.
    explicit Service(std::filesystem::path cache_folder, int threads = 0, size_t memory_limit = size_t(256) << 20);
    ~Service();                      // drops what waits, finishes what runs
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;

    void request(Request);           // asking again before the result is there only raises the priority
    bool poll(Result&);              // false: nothing finished
    void cancel_all();               // nothing requested before this call is delivered afterwards
    size_t waiting() const;          // requests without a result yet

private:
    struct State;
    std::unique_ptr<State> state_;
};
} // namespace ijh::enhance
