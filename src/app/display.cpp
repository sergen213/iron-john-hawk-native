#include "app/display.h"
#include "app/backdrop.h"
#include "app/script.h"
#include "core/log.h"
#include "formats/png.h"
#include "game/game.h"
#include "runtime/guest.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <thread>
#include <utility>

namespace fs = std::filesystem;
namespace ijh::app {
using clock = std::chrono::steady_clock;

Display::Display(const Settings& s, const Paths& p) : settings_(s), paths_(p), view_(settings_, paths_), overlay_on_(s.overlay), input_(settings_) {}
Display::~Display() { close(); }
void Display::close() {
    release_canvas();
    input_.close();
}
void Display::release_canvas() {
    if (canvas_) {
        overlay_.release(*canvas_);
        view_.release(*canvas_);
        if (layer_) canvas_->destroy_layer(layer_);
        if (backdrop_) canvas_->destroy_layer(backdrop_);
    }
    layer_ = backdrop_ = 0;
    canvas_.reset();
    if (window_) SDL_DestroyWindow(window_);
    window_ = nullptr;
}

bool Display::open(std::string& error) {
    SDL_SetHint(SDL_HINT_APP_ID, "ijh-native");
    SDL_SetHint(SDL_HINT_APP_NAME, "Iron John Hawk: The Shards of Power");
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) { error = std::string("no display: ") + SDL_GetError(); return false; }
    input_.open();
    wake_event_ = SDL_RegisterEvents(1);
    return create_canvas(error);
}
bool Display::create_canvas(std::string& error) {
    WindowRequest r;
    r.title = "Iron John Hawk: The Shards of Power";
    r.mode = settings_.window_mode; r.display = settings_.display; r.vsync = settings_.vsync;
    r.w = settings_.width; r.h = settings_.height;
    if (r.w <= 0 || r.h <= 0) {
        // The largest whole multiple of the original size that leaves room for panels and decorations.
        SDL_Rect area{0, 0, 1280, 800};
        int n = 0;
        SDL_DisplayID* ids = SDL_GetDisplays(&n);
        if (n > 0) SDL_GetDisplayUsableBounds(ids[std::clamp(settings_.display, 0, n - 1)], &area);
        SDL_free(ids);
        const int k = std::max(1, std::min((area.w - 40) / 640, (area.h - 60) / 400));
        r.h = 400 * k;
        r.w = 640 * k;
    }
    WindowCanvas wc = create_window_and_canvas(r, settings_.renderer);
    if (!wc.canvas) { error = wc.error; return false; }
    if (!wc.error.empty()) log::warn(log::Cat::Renderer, "{}", wc.error);
    window_ = wc.window;
    canvas_ = std::move(wc.canvas);
    SDL_SetWindowMinimumSize(window_, 400, 300);
    SDL_GetWindowSizeInPixels(window_, &win_w_, &win_h_);
    if (const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window_)); m && m->refresh_rate > 1) refresh_ = m->refresh_rate;
    SDL_SetWindowRelativeMouseMode(window_, true); // the game draws its own pointer and reads motion only
    log::info(log::Cat::Renderer, "{} window {}x{} px", renderer_name(), win_w_, win_h_);
    return true;
}
std::string Display::renderer_name() const { if (!canvas_) return "none"; const auto s = canvas_->stats(); return s.backend + " (" + s.device + ")"; }

// ---- guest side ----------------------------------------------------------------------------------------------
void Display::wake() {
    if (wake_pending_.exchange(true)) return;
    SDL_Event e{};
    e.type = wake_event_;
    SDL_PushEvent(&e);
}
void Display::present(const win32::Frame& f) {
    auto s = f.bpp == 16 ? scene::take(f.pixels, f.pitch, f.width, f.height) : nullptr;
    const bool news = frames_.store(f, win32::film_playing());
    bool changed = news;
    if (settings_.enhanced) {
        auto pointer = scene::take_pointer();
        std::lock_guard l(scenes_mutex_);
        if (pointer.image) {
            const auto at = scene::pointer_place(0, 0);
            changed |= at != new_pointer_at_;
            new_pointer_at_ = at;
        }
        changed |= pointer != new_pointer_;
        new_pointer_ = std::move(pointer);
        changed |= s != nullptr || scenes_.empty() || scenes_.back() != nullptr;
        if (s || scenes_.empty() || scenes_.back()) scenes_.push_back(std::move(s));
        if (scenes_.size() > 8) scenes_.erase(scenes_.begin());       // the window is not drawn at the moment
    }
    if (changed) wake();
}
void Display::take_scenes() {
    std::vector<scene::ScenePtr> todo;
    { std::lock_guard l(scenes_mutex_); todo.swap(scenes_); pointer_ = new_pointer_; }
    for (auto& s : todo) view_.add(std::move(s));
}
void Display::draw_backdrop(const Layout& l, bool fresh) {
    const bool wanted = settings_.enhanced && !fills_ && !view_.active() && !picture_.film && picture_.bpp == 16 && crop_w_ == 640 && (l.x > 0 || l.y > 0);
    const double w = win_w_ / l.scale, h = win_h_ / l.scale;
    const int cells_w = int(std::ceil(w / kBackdropCell)), cells_h = int(std::ceil(h / kBackdropCell));
    if (backdrop_ && (!wanted || cells_w != backdrop_w_ || cells_h != backdrop_h_)) { canvas_->destroy_layer(backdrop_); backdrop_ = 0; }
    if (!wanted || (backdrop_ && !fresh)) return;
    const Backdrop b = make_backdrop(reinterpret_cast<const uint16_t*>(picture_.pixels.data()), picture_.width, crop_w_, picture_.height, w, h);
    if (!backdrop_) { backdrop_ = canvas_->create_layer(b.w, b.h, kBackdropCell); backdrop_w_ = b.w; backdrop_h_ = b.h; }
    canvas_->upload_layer(backdrop_, {0, 0, b.w, b.h}, b.pixels.data(), size_t(b.w) * 4, PixelFormat::RGBA8, true);
}
int Display::message_box(std::string_view text, std::string_view caption, uint32_t flags) {
    const auto answer = std::make_shared<std::promise<int>>(); // the caller may give up first when the game is told to exit
    auto result = answer->get_future();
    on_main([this, answer, t = std::string(text), c = std::string(caption), flags] {
        const uint32_t kind = flags & 0xf; // 1 OK/Cancel, 4 Yes/No
        const SDL_MessageBoxButtonData yes_no[] = {{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 7, "No"}, {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 6, "Yes"}};
        const SDL_MessageBoxButtonData ok_cancel[] = {{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 2, "Cancel"}, {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "OK"}};
        const SDL_MessageBoxButtonData ok[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 1, "OK"}};
        SDL_MessageBoxData d{};
        d.flags = flags & 0x10 ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION;
        d.window = window_; d.title = c.c_str(); d.message = t.c_str();
        d.buttons = kind == 4 ? yes_no : kind == 1 ? ok_cancel : ok;
        d.numbuttons = kind == 4 || kind == 1 ? 2 : 1;
        int id = 1;
        if (!SDL_ShowMessageBox(&d, &id)) id = kind == 4 ? 7 : 1;
        answer->set_value(id);
    });
    while (result.wait_for(std::chrono::milliseconds(100)) != std::future_status::ready) if (guest::has_exited()) return 2;
    return result.get();
}
void Display::on_main(std::function<void()> f) { { std::lock_guard l(tasks_mutex_); tasks_.push_back(std::move(f)); } wake(); }

// ---- presentation ----------------------------------------------------------------------------------------------
Layout Display::layout() const {
    if (fills_ && !view_.active()) return Layout::fill(win_w_, win_h_, shown_w_, shown_h_);
    return Layout::fit(win_w_, win_h_, 0, shown_w_, shown_h_, settings_.filter == Filter::Integer);
}
void Display::draw() {
    if (canvas_ && canvas_->lost()) {
        log::warn(log::Cat::Renderer, "the graphics device was lost; starting it again");
        release_canvas();
        // A graphics card without free memory loses the new device at once. Try for a while, then say so instead of flickering.
        const auto now = clock::now();
        if (now - first_loss_ > std::chrono::seconds(30)) { first_loss_ = now; losses_ = 0; }
        std::string error;
        if (++losses_ > 1) std::this_thread::sleep_for(std::chrono::milliseconds(200 * losses_));
        if (losses_ > 8 ? (error = "It was lost again each time.", true) : !create_canvas(error)) {
            log::error(log::Cat::Renderer, "{}", error);
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Iron John Hawk: The Shards of Power", ("The graphics device was lost and could not be started again.\n" + error).c_str(), nullptr);
            guest::request_exit(1);
        }
    }
    if (!canvas_ || win_w_ <= 0 || win_h_ <= 0) return;
    const bool fresh = frames_.take(picture_);
    take_scenes();
    if (fresh) {
        ++stats_.content;
        if (!view_.active()) {
            if (const int w = page_width(picture_, level_picture_); w != std::exchange(crop_w_, w)) log::debug(log::Cat::Renderer, "showing {} of {} pixels", w, picture_.width);
            fills_ = settings_.enhanced && settings_.filter != Filter::Integer && continues_right(picture_, crop_w_);
        } else if (picture_.bpp == 16 && picture_.width > 640) {
            const auto* px = reinterpret_cast<const uint16_t*>(picture_.pixels.data());
            level_picture_.assign(px, px + size_t(picture_.width) * size_t(picture_.height));
        }
    }
    moving_ = false;
    LayerId shown = 0;
    SceneView::Enlarged large;
    if (view_.active()) {
        const int64_t now = std::chrono::steady_clock::now().time_since_epoch() / std::chrono::nanoseconds(1);
        const auto f = view_.draw(*canvas_, now, layout().scale);
        shown = f.layer; shown_w_ = f.view_w; shown_h_ = f.view_h; moving_ = f.moving;
    } else if (picture_.width) {
        shown_w_ = crop_w_; shown_h_ = picture_.height;
        if (layer_ && (layer_w_ != picture_.width || layer_h_ != picture_.height)) { canvas_->destroy_layer(layer_); layer_ = 0; }
        const bool created = !layer_;
        if (created) { layer_ = canvas_->create_layer(picture_.width, picture_.height, 1); layer_w_ = picture_.width; layer_h_ = picture_.height; }
        if (fresh || created || scene_shown_) canvas_->upload_layer(layer_, {0, 0, picture_.width, picture_.height}, picture_.pixels.data(), size_t(picture_.pitch()), PixelFormat::RGB565, false);
        shown = layer_;
        if (scene_shown_ || crop_w_ != large_w_) { view_.forget_picture(); large_w_ = crop_w_; large_from_ = 0; }
        if (settings_.enhanced && picture_.bpp == 16) {
            const bool news = large_from_ != picture_.sequence;
            large = view_.picture(*canvas_, news ? reinterpret_cast<const uint16_t*>(picture_.pixels.data()) : nullptr, picture_.width, crop_w_, picture_.height);
            if (view_.picture_waits()) moving_ = true;                    // look again soon
            else large_from_ = picture_.sequence;
            // A new page is shown as it is when its enlargement takes long. Films run on: there an older picture does no harm.
            if (large_from_ == picture_.sequence) outdated_ = {};
            else if (outdated_ == clock::time_point{}) outdated_ = clock::now();
            else if (!picture_.film && clock::now() - outdated_ > std::chrono::milliseconds(120)) large = {};
        }
    }
    const bool scene_was_shown = std::exchange(scene_shown_, view_.active());
    const Layout l = layout();
    const Grade grade{float(settings_.gamma), float(settings_.contrast), float(settings_.saturation), float(settings_.sharpness) / 100};
    std::vector<PresentQuad> quads;
    draw_backdrop(l, fresh || scene_was_shown);
    if (backdrop_) quads.push_back({backdrop_, 0, {0, 0, float(backdrop_w_), float(backdrop_h_)}, {0, 0, float(win_w_), float(win_h_)}, Filter::Smooth, Blend::Opaque, grade});
    if (large.texture || shown) {
        const RectF from = large.texture ? RectF{0, 0, float(large.w), float(large.h)} : RectF{0, 0, float(l.view_w), float(l.view_h)};
        const RectF to{float(l.x), float(l.y), float(l.view_w * l.scale), float(l.view_h * l.scale_y)};
        quads.push_back({large.texture ? 0 : shown, large.texture, from, to, large.texture || scene_shown_ ? Filter::Smooth : settings_.filter, Blend::Opaque, grade});
        if (fills_ && !scene_shown_) {                                // the last column goes on to the right edge
            PresentQuad& page = quads.back();
            page.within = from;
            page.dest.w = std::max(to.w, float(win_w_));
            page.source.w = from.w * page.dest.w / to.w;
        }
    }
    if (pointer_.image) {
        const auto image = view_.single(*canvas_, *pointer_.image);
        pointer_at_ = scene::pointer_place(input_.rest_x(), input_.rest_y());
        const float w = float(pointer_.image->w), h = float(pointer_.image->h);
        quads.push_back({0, image.texture, {0, 0, w * image.factor, h * image.factor},
            {float(l.window_x(pointer_at_.x + pointer_.x)), float(l.window_y(pointer_at_.y + pointer_.y)), float(w * l.scale), float(h * l.scale_y)}, Filter::Smooth, Blend::Alpha, grade});
    }
    if (overlay_on_) {
        const auto s = canvas_->stats();
        const auto& iv = stats_.intervals;
        float mean = 0;
        const size_t n = std::min<size_t>(iv.size(), 120);
        for (size_t i = iv.size() - n; i < iv.size(); ++i) mean += iv[i];
        mean = n ? mean / float(n) : 0;
        std::vector<std::string> lines{
            std::format("{} {}", s.backend, s.device),
            std::format("present {:.1f}/s  {:.2f} ms  gpu {:.2f} ms", mean > 0 ? 1000 / mean : 0, mean, s.gpu_ms),
            std::format("game pictures {}  changed {}", frames_.stored(), frames_.changed()),
            std::format("window {}x{}  view {}x{}  scale {:.3f}", win_w_, win_h_, l.view_w, l.view_h, l.scale),
            std::format("game clock {:.1f}/s", game::rates().ticks),
            std::format("{}", view_.active() ? "composed picture" : "the game's own picture"),
            std::format("draws {}  upload {} KiB  textures {} MiB", s.draws, s.uploaded_bytes / 1024, s.texture_bytes >> 20)};
        overlay_.update(*canvas_, lines, iv);
        quads.push_back(overlay_.quad(std::max(1.0, std::round(win_h_ / 900.0))));
    }
    canvas_->present(quads);
}

// ---- input --------------------------------------------------------------------------------------------------------
void Display::set_fullscreen(bool on) {
    if (on && settings_.window_mode != WindowMode::Fullscreen) SDL_SetWindowFullscreenMode(window_, nullptr);
    SDL_SetWindowFullscreen(window_, on);
}
void Display::handle(const SDL_Event& e) {
    switch (e.type) {
    case SDL_EVENT_QUIT: case SDL_EVENT_WINDOW_CLOSE_REQUESTED: win32::post_close(); break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: SDL_GetWindowSizeInPixels(window_, &win_w_, &win_h_); if (canvas_) canvas_->resize(); dirty_ = true; break;
    case SDL_EVENT_WINDOW_EXPOSED: case SDL_EVENT_WINDOW_RESTORED: case SDL_EVENT_WINDOW_SHOWN: visible_ = true; dirty_ = true; break;
    case SDL_EVENT_WINDOW_MINIMIZED: case SDL_EVENT_WINDOW_OCCLUDED: case SDL_EVENT_WINDOW_HIDDEN:
        visible_ = false;
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: focused_ = true; win32::post_focus(true); dirty_ = true; break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        focused_ = false;
        win32::post_focus(false);
        break;
    case SDL_EVENT_KEY_DOWN:                                // keys of this program do not reach the game
        if (!e.key.repeat) {
            const bool alt = e.key.mod & SDL_KMOD_LALT;
            if (e.key.scancode == SDL_SCANCODE_F11 || (alt && e.key.scancode == SDL_SCANCODE_RETURN)) { set_fullscreen(!(SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN)); return; }
            if (e.key.scancode == SDL_SCANCODE_F10) { overlay_on_ = !overlay_on_; dirty_ = true; return; }
            if (e.key.scancode == SDL_SCANCODE_F12) {
                char name[64];
                const time_t t = time(nullptr);
                tm v; localtime_r(&t, &v);
                std::strftime(name, sizeof name, "ijh-%Y%m%d-%H%M%S.png", &v);
                if (!canvas_) return;
                int w, h;
                const auto px = canvas_->read_window(w, h);
                formats::Image image{w, h, px};
                std::string err;
                std::error_code ec;
                fs::create_directories(paths_.data / "screenshots", ec);
                if (!px.empty() && formats::write_png(paths_.data / "screenshots" / name, image, err)) log::info(log::Cat::App, "saved screenshot {}", name);
                else log::warn(log::Cat::App, "screenshot not saved: {}", err);
                return;
            }
        }
        break;
    default: break;
    }
    const Layout l = layout();
    const double density = SDL_GetWindowPixelDensity(window_);
    input_.handle(e, density / l.scale, density / l.scale_y);
}

void Display::run(const std::function<bool()>& keep_going, bool uncapped) {
    auto last = clock::now();
    const auto begin = last;
    while (keep_going()) {
        const auto now = clock::now();
        input_.update();
        const int limit = !focused_ ? settings_.background_fps : settings_.fps_limit;
        const bool paced = (moving_ || pointer_.image) && settings_.vsync && limit <= 0;  // the monitor sets the pace, unless nobody waits for it
        const auto due = paced ? last + std::chrono::nanoseconds(int64_t(0.6e9 / refresh_)) : limit > 0 && !uncapped ? last + std::chrono::nanoseconds(1'000'000'000 / limit) : last;
        SDL_Event e;
        // Sleep until something happens: a new guest picture, input, or the frame limiter's slot for a pending picture.
        int timeout = std::min(input_.patience(), overlay_on_ ? 100 : 250);
        if (dirty_ && visible_) timeout = std::min(timeout, std::max(0, int(std::chrono::ceil<std::chrono::milliseconds>(due - now).count())));
        if (uncapped) timeout = 0;
        if (SDL_WaitEventTimeout(&e, timeout)) {
            do {
                if (e.type == wake_event_) { wake_pending_ = false; dirty_ = true; }
                else handle(e);
            } while (SDL_PollEvent(&e));
        } else if (overlay_on_) dirty_ = true;
        std::vector<std::function<void()>> todo;
        { std::lock_guard l(tasks_mutex_); todo.swap(tasks_); }
        for (auto& f : todo) f();
        if (pointer_.image && scene::pointer_place(input_.rest_x(), input_.rest_y()) != pointer_at_) dirty_ = true;
        if (!visible_ && !uncapped) continue;
        if ((!dirty_ || clock::now() < due) && !uncapped) continue;
        draw();
        dirty_ = moving_;
        const auto done = clock::now();
        stats_.intervals.push_back(std::chrono::duration<float, std::milli>(done - last).count());
        if (stats_.intervals.size() > 1'000'000) stats_.intervals.erase(stats_.intervals.begin(), stats_.intervals.begin() + 500'000);
        ++stats_.presents;
        last = done;
    }
    stats_.seconds += std::chrono::duration<double>(clock::now() - begin).count();
}
FrameStats Display::take_stats() { return std::exchange(stats_, {}); }

bool Display::save_window(const fs::path& file) {
    const auto done = std::make_shared<std::promise<bool>>();
    auto f = done->get_future();
    on_main([this, done, file] {
        draw();
        int w = 0, h = 0;
        auto px = canvas_ ? canvas_->read_window(w, h) : decltype(canvas_->read_window(w, h)){};
        std::string err;
        done->set_value(!px.empty() && formats::write_png(file, formats::Image{w, h, std::move(px)}, err));
    });
    return f.wait_for(std::chrono::seconds(20)) == std::future_status::ready && f.get();
}
} // namespace ijh::app
