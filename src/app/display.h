#pragma once
// The window: presents the newest guest picture, translates input, and runs requests from guest threads that need
// the main thread. Presentation never blocks the guest.
#include <atomic>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "app/frame_store.h"
#include "app/overlay.h"
#include "app/scene_view.h"
#include "core/config.h"
#include "core/paths.h"
#include "input/input.h"
#include "renderer/canvas.h"
#include "host/host.h"

union SDL_Event;
struct SDL_Cursor;

#include "app/layout.h"
namespace ijh::app {
struct FrameStats { // milliseconds between presents
    std::vector<float> intervals;
    uint64_t presents = 0, content = 0;
    double seconds = 0;
};

class Display final : public host::Application {
public:
    Display(const Settings&, const Paths&);
    ~Display() override;
    bool open(std::string& error);
    void close();                                     // main thread: window and GPU objects; other threads may still call in
    // Returns when the game has exited. While `uncapped` is set every iteration presents, for benchmarks.
    void run(const std::function<bool()>& keep_going, bool uncapped = false);
    bool save_window(const std::filesystem::path&);   // any thread; waits for the main thread
    void wake();                                      // any thread; a new picture is ready
    void on_main(std::function<void()>);              // any thread; runs soon, does not wait
    int window_width() const { return win_w_; }
    int window_height() const { return win_h_; }
    FrameStore& frames() { return frames_; }
    FrameStats take_stats();
    std::string renderer_name() const;
    Canvas* canvas() { return canvas_.get(); }

    // host::Application, on guest threads
    void present(const host::Frame&) override;
    int message_box(std::string_view text, std::string_view caption, uint32_t flags) override;

private:
    Layout layout() const;
    void take_scenes();
    void draw_backdrop(const Layout&, bool fresh);
    void draw();
    bool create_canvas(std::string& error);
    void release_canvas();                            // everything that lives on the GPU
    void handle(const SDL_Event&);
    void set_fullscreen(bool);

    Settings settings_;
    Paths paths_;
    SDL_Window* window_ = nullptr;
    std::unique_ptr<Canvas> canvas_;
    LayerId layer_ = 0;
    int layer_w_ = 0, layer_h_ = 0;
    LayerId backdrop_ = 0;                            // beside a page; 0: none is shown
    int backdrop_w_ = 0, backdrop_h_ = 0;
    Picture picture_;
    int shown_w_ = 640, shown_h_ = 400;               // the part of the game's picture, or of the composed one, that is shown
    std::vector<uint16_t> level_picture_;             // the last one of a level, only for a wide view
    int crop_w_ = 640;                                // of the game's own picture
    bool fills_ = false;                              // the page is continued to the edges of the window
    SceneView view_;
    std::mutex scenes_mutex_;
    scene::Pointer new_pointer_;                      // as of the last picture; with scenes_mutex_
    scene::Place new_pointer_at_;                     // guest thread
    scene::Pointer pointer_;
    scene::Place pointer_at_;                         // when it was last drawn
    std::vector<scene::ScenePtr> scenes_;             // from the guest thread, oldest first; null: no level on the screen
    std::chrono::steady_clock::time_point outdated_{}; // since when the enlarged picture is not the newest
    uint64_t large_from_ = 0;                         // Picture::sequence of the last picture that was enlarged
    int large_w_ = 0;
    bool scene_shown_ = false, moving_ = false;
    double refresh_ = 60;
    std::chrono::steady_clock::time_point first_loss_{}; // of the graphics device
    int losses_ = 0;
    FrameStore frames_;
    Overlay overlay_;
    FrameStats stats_;
    int win_w_ = 0, win_h_ = 0;
    bool focused_ = true, visible_ = true, dirty_ = true, overlay_on_ = false;
    input::Input input_;
    uint32_t wake_event_ = 0;
    std::atomic<bool> wake_pending_{false};
    std::mutex tasks_mutex_;
    std::vector<std::function<void()>> tasks_;
};
} // namespace ijh::app
