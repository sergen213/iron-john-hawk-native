#include "enhance/generate.h"
#include "enhance/sources.h"
#include "formats/resources.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <deque>
#include <format>
#include <iostream>
#include <mutex>
#include <thread>
#include <unordered_set>

namespace ijh::enhance {
namespace {
// One level or animation file with the pictures of it that are missing in the cache.
struct Group { std::string path; bool level = false; std::vector<uint64_t> keys; };

bool wanted(const Variant& v) { return v.kind == Kind::Shadow ? v.soft_edges : v.algorithm != Upscaler::Off; }

class Workers {
public:
    using Job = std::function<bool()>;
    explicit Workers(int n) { for (int i = 0; i < n; ++i) threads_.emplace_back([this] { work(); }); }
    ~Workers() {
        { std::lock_guard lock(mutex_); stop_ = true; jobs_.clear(); }
        more_.notify_all();
        for (auto& t : threads_) t.join();
    }
    size_t room() const { return threads_.size() * 2; }
    void add(Job j) { { std::lock_guard lock(mutex_); jobs_.push_back(std::move(j)); ++open_; } more_.notify_one(); }
    // Waits until at most `n` jobs are open, or for a moment. True if so.
    bool settle(size_t n) { std::unique_lock lock(mutex_); return less_.wait_for(lock, std::chrono::milliseconds(100), [&] { return open_ <= n; }); }
    size_t good() const { std::lock_guard lock(mutex_); return good_; }
    size_t bad() const { std::lock_guard lock(mutex_); return bad_; }
private:
    void work() {
        std::unique_lock lock(mutex_);
        while (true) {
            more_.wait(lock, [&] { return stop_ || !jobs_.empty(); });
            if (stop_) return;
            const Job job = std::move(jobs_.front());
            jobs_.pop_front();
            lock.unlock();
            const bool ok = job();
            lock.lock();
            ++(ok ? good_ : bad_);
            --open_;
            less_.notify_all();
        }
    }
    mutable std::mutex mutex_;
    std::condition_variable more_, less_;
    std::deque<Job> jobs_;
    std::vector<std::thread> threads_;
    size_t open_ = 0, good_ = 0, bad_ = 0;
    bool stop_ = false;
};

template <class Use> void each_picture(const formats::Sprite& s, Use use) {
    for (const auto& p : s.pictures) use(p, s.colors());
    for (const auto& p : s.shadows) use(p, static_cast<const formats::Palette*>(nullptr));
}
} // namespace

GenerateResult generate(const std::filesystem::path& game_dir, const Settings& settings, const Cache& cache, const Progress& progress, int threads) {
    GenerateResult result;
    const auto files = formats::GameFiles::open(game_dir, result.error);
    if (!files) return result;
    std::error_code ec;
    std::filesystem::create_directories(cache.folder(), ec);
    if (ec) { result.error = std::format("cannot create {}: {}", cache.folder().string(), ec.message()); return result; }

    size_t total = 0;
    const auto tell = [&](size_t done, const std::string& text) {
        if (!result.cancelled && progress && !progress(done, total, text)) result.cancelled = true;
        return !result.cancelled;
    };
    // First what there is and what is missing.
    std::vector<Group> groups;
    std::unordered_set<uint64_t> seen;
    const auto check = [&](Group& g, uint64_t key, Kind kind) {
        const Variant v = variant(kind, settings);
        if (!key || !wanted(v) || !seen.insert(key).second) return;
        ++total;
        if (cache.contains(key, v)) ++result.present; else g.keys.push_back(key);
    };
    if (!tell(0, "looking for pictures")) return result;
    if (wanted(variant(Kind::Background, settings)))
        for (const std::string& path : formats::find_levels(*files)) {
            std::string problem;
            const auto art = LevelArt::load(*files, path, problem);
            if (!art) { ++result.failed; continue; }
            Group g{path, true, {}};
            for (const auto& item : art->items()) check(g, item.key, item.kind);
            if (!g.keys.empty()) groups.push_back(std::move(g));
            if (!tell(0, "looking for pictures")) return result;
        }
    if (wanted(variant(Kind::Sprite, settings)) || wanted(variant(Kind::Shadow, settings)))
        for (const auto& r : formats::list_resources(*files)) {
            Group g{r.path, false, {}};
            std::string problem;
            const auto look = [&](const formats::SpritePicture& p, const formats::Palette* palette) {
                check(g, sprite_key(p, palette), p.coding == formats::Coding::shadow && !palette ? Kind::Shadow : Kind::Sprite);
            };
            if (r.type == formats::ResourceType::sprite) {
                if (const auto s = formats::load_sprite(*files, r.path, problem)) each_picture(*s, look);
            } else if (r.type == formats::ResourceType::sprite_picture) {
                if (const auto data = files->read(r.path)) if (const auto p = formats::parse_rle(*data, problem)) look(*p, nullptr);
            } else continue;
            if (!g.keys.empty()) groups.push_back(std::move(g));
            if (result.cancelled) return result;
        }

    if (threads <= 0) threads = std::max(1, int(std::thread::hardware_concurrency()));
    std::atomic<bool> unwritable{false}, stop{false};
    std::string text = "ready";
    {
        Workers workers(threads);
        const auto done = [&] { return result.present + workers.good() + workers.bad(); };
        const auto make = [&](const Source& s) {
            if (stop) return false;
            const Variant v = variant(s.kind, settings);
            const Picture p{s.w * v.factor, s.h * v.factor, enlarge({s.pixels.data(), s.w, s.h, s.w}, s.context, v.factor, v.algorithm, v.kind, v.soft_edges)};
            if (cache.store(s.key, v, p)) return true;
            unwritable = true;
            return false;
        };
        const auto add = [&](Workers::Job job) {
            while (!workers.settle(workers.room())) if (!tell(done(), text)) return;
            if (tell(done(), text) && !unwritable) workers.add(std::move(job));
        };
        for (const Group& g : groups) {
            if (result.cancelled || unwritable) break;
            text = g.path;
            std::string problem;
            const std::unordered_set<uint64_t> missing(g.keys.begin(), g.keys.end());
            if (g.level) {
                const auto art = LevelArt::load(*files, g.path, problem);
                if (!art) { result.failed += g.keys.size(); continue; }
                for (const auto& item : art->items())
                    if (missing.contains(item.key)) add([&make, art, &item] { return make(art->source(item)); });
                continue;
            }
            // The pixels stay in the mapped archive as long as `files` lives.
            const auto queue = [&](const formats::SpritePicture& p, const formats::Palette* palette, const std::shared_ptr<const formats::Sprite>& owner) {
                if (missing.contains(sprite_key(p, palette)))
                    add([&make, p, palette, owner] { const auto s = sprite_source(p, palette); return s && make(*s); });
            };
            if (const auto sprite = formats::load_sprite(*files, g.path, problem)) {
                const auto owner = std::make_shared<const formats::Sprite>(*sprite);
                std::unordered_set<uint64_t> once;
                each_picture(*owner, [&](const auto& p, const formats::Palette* palette) { if (once.insert(sprite_key(p, palette)).second) queue(p, palette, owner); });
            } else if (const auto data = files->read(g.path)) {
                if (const auto p = formats::parse_rle(*data, problem)) queue(*p, nullptr, nullptr);
            }
        }
        if (result.cancelled || unwritable) stop = true;
        while (!workers.settle(0)) if (!stop && !tell(done(), text)) stop = true;
        if (!stop) tell(done(), "finished");
        result.made = workers.good();
        if (!stop) result.failed += workers.bad();
    }
    if (unwritable) result.error = std::format("cannot write to {}", cache.folder().string());
    return result;
}

namespace {
std::atomic<bool> g_stopped{false};
extern "C" void stop_generating(int) { g_stopped = true; }
} // namespace

bool is_command(std::string_view a) { return a == "--generate-enhancements" || a == "--rebuild-enhancement-cache" || a == "--clear-enhancement-cache"; }

int run_cli(std::span<const std::string> args, const Settings& settings, const Paths& paths) {
    bool make = false, clear = false;
    int threads = 0;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--generate-enhancements") make = true;
        else if (a == "--rebuild-enhancement-cache") make = clear = true;
        else if (a == "--clear-enhancement-cache") clear = true;
        else if (a == "--threads") {
            const std::string_view t = i + 1 < args.size() ? std::string_view(args[++i]) : std::string_view();
            if (const auto [p, ec] = std::from_chars(t.data(), t.data() + t.size(), threads); ec != std::errc{} || p != t.data() + t.size() || threads < 1) {
                std::cerr << "--threads needs a number\n";
                return 2;
            }
        }
    }
    if (!make && !clear) { std::cerr << "nothing to do\n"; return 2; }
    const Cache cache(Cache::folder_in(paths.cache));
    if (make && settings.game_dir.empty()) { std::cerr << "no installation of the game was found\n"; return 1; }
    if (clear && !cache.clear()) { std::cerr << "cannot clear " << cache.folder().string() << '\n'; return 1; }
    if (!make) return 0;

    g_stopped = false;
    struct sigaction action{}, old_int, old_term;
    action.sa_handler = stop_generating;
    sigaction(SIGINT, &action, &old_int);
    sigaction(SIGTERM, &action, &old_term);
    auto last = std::chrono::steady_clock::time_point{};
    size_t shown = size_t(-1);
    const auto show = [&](size_t done, size_t total, const std::string& text) {
        const auto now = std::chrono::steady_clock::now();
        if ((done == total && done != shown) || now - last > std::chrono::milliseconds(100)) {
            std::cout << "progress " << done << ' ' << total << ' ' << text << std::endl;
            last = now; shown = done;
        }
        return !g_stopped.load();
    };
    const GenerateResult r = generate(settings.game_dir, settings, cache, show, threads);
    sigaction(SIGINT, &old_int, nullptr);
    sigaction(SIGTERM, &old_term, nullptr);
    const auto size = cache.size();
    std::cout << std::format("{} new, {} already there, {} failed; {} files, {:.1f} MB in {}\n", r.made, r.present, r.failed, size.files, double(size.bytes) / 1e6, cache.folder().string());
    if (!r.error.empty()) { std::cerr << r.error << '\n'; return 1; }
    return r.cancelled ? 130 : 0;
}
} // namespace ijh::enhance
