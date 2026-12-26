#include "app/script.h"
#include "core/log.h"
#include "formats/png.h"
#include "game/game.h"
#include "input/game_view.h"
#include "input/keys.h"
#include "input/virtual_pad.h"
#include "runtime/guest.h"
#include "host/host.h"
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keyboard.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;
using namespace std::chrono_literals;
namespace ijh::app {
bool save_picture(const Picture& p, const fs::path& file) {
    formats::Image image;
    image.width = p.width; image.height = p.height;
    image.rgba.resize(size_t(p.width) * size_t(p.height));
    for (size_t i = 0; i < image.rgba.size(); ++i) {
        uint16_t v;
        std::memcpy(&v, &p.pixels[i * 2], 2);
        uint32_t r = v >> 11, g = v >> 5 & 63, b = v & 31;
        r = r << 3 | r >> 2; g = g << 2 | g >> 4; b = b << 3 | b >> 2;
        image.rgba[i] = r | g << 8 | b << 16 | 0xff000000u;
    }
    std::string error;
    return formats::write_png(file, image, error);
}

ScriptResult run_script(const fs::path& file, const fs::path& out, FrameStore& frames, const std::function<bool(const fs::path&)>& save_window) {
    std::ifstream in(file);
    if (!in) return {false, "cannot read " + file.string()};
    fs::create_directories(out);
    std::string line;
    int number = 0;
    using clock = std::chrono::steady_clock;
    const auto sleep = [](int ms) {
        const auto end = clock::now() + std::chrono::milliseconds(ms);
        while (clock::now() < end && !guest::has_exited()) std::this_thread::sleep_for(std::min<std::chrono::nanoseconds>(10ms, end - clock::now()));
    };
    // The program looks at the keys once per step or picture. On a busy machine that can take longer than the key is held.
    const auto seen = [&](uint32_t k, bool down) { for (const auto end = clock::now() + 5s; !input::game_has_seen(input::Code(k), down) && clock::now() < end && !guest::has_exited();) std::this_thread::sleep_for(1ms); };
    while (std::getline(in, line)) {
        ++number;
        std::istringstream s(line);
        std::string op, a;
        if (!(s >> op) || op[0] == '#') continue;
        const auto wrong = [&](const std::string& what) { return ScriptResult{false, std::format("line {}: {}", number, what)}; };
        if (guest::has_exited() && op != "wait_exit") return wrong("the game has exited");
        int x = 0, y = 0;
        const auto button = [&] { std::string b; s >> b; return b == "right" ? 1 : 0; };
        const auto key = [&]() -> std::optional<uint32_t> { std::string n; if (s >> std::ws && s.peek() == '"') { s.get(); std::getline(s, n, '"'); } else s >> n; return input::dik_from_name(n); };
        if (op == "wait") { s >> x; sleep(x); }
        else if (op == "move") { s >> x >> y; host::feed_mouse_motion(x, y); sleep(40); }
        else if (op == "press" || op == "release") { host::feed_mouse_button(button(), op == "press"); sleep(40); }
        else if (op == "click") { const int b = button(); host::feed_mouse_button(b, true); sleep(100); host::feed_mouse_button(b, false); sleep(60); }
        else if (op == "key" || op == "hold" || op == "let") {
            const auto k = key();
            if (!k) return wrong("unknown key in: " + line);
            if (op != "let") host::feed_key(*k, true);
            if (op == "key") { if (!(s >> x)) x = 100; sleep(x); seen(*k, true); }
            if (op != "hold") { host::feed_key(*k, false); sleep(40); seen(*k, false); }
        }
        else if (op == "keyboard") {
            s >> a;
            SDL_Event e{};
            e.key.scancode = SDL_GetScancodeFromName(a.c_str());
            if (e.key.scancode == SDL_SCANCODE_UNKNOWN) return wrong("unknown key in: " + line);
            if (!(s >> x)) x = 100;
            for (const bool down : {true, false}) { e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP; e.key.down = down; SDL_PushEvent(&e); if (down) sleep(x); }
            sleep(40);
        }
        else if (op == "pad") { if (const std::string e = input::virtual_pad(s, sleep); !e.empty()) return wrong(e); }
        else if (op == "screen") {
            constexpr std::string_view names[] = {"level", "inventory", "dialog", "page"}; // input::Screen
            s >> a >> x;
            const auto n = std::ranges::find(names, a);
            if (n == std::end(names)) return wrong("unknown screen " + a);
            for (const auto end = clock::now() + std::chrono::milliseconds(x); input::look_at_game().screen != input::Screen(n - names); sleep(10))
                if (clock::now() > end || guest::has_exited()) return wrong("the game does not show: " + a);
        }
        else if (op == "ticks") { s >> x; for (const uint64_t end = host::clock_ticks() + uint64_t(x); host::clock_ticks() < end && !guest::has_exited();) std::this_thread::sleep_for(1ms); }
        else if (op == "level") { // leaves loading pictures and dialogs until a level runs
            const uint64_t before = game::level_steps();
            const auto space = *input::to_dik(SDL_SCANCODE_SPACE);
            for (int n = 0; game::level_steps() < before + 3; ++n) {
                if (n > 240 || guest::has_exited()) return wrong("no level began");
                if (n % 2 == 0) { host::feed_key(space, true); sleep(150); host::feed_key(space, false); }
                sleep(250);
            }
        }
        else if (op == "steps") { // of the level loop
            s >> x;
            const uint64_t end = game::level_steps() + uint64_t(x);
            for (int ms = 0; game::level_steps() < end && !guest::has_exited(); ms += 2) { if (ms > 900000) return wrong("no level is running"); sleep(2); }
        }
        else if (op == "place") { double at[3]{}; if (!(s >> at[0] >> at[1] >> at[2] >> x)) return wrong("place X Y Z DIRECTION"); game::place_hero(at[0], at[1], at[2], int(x)); }
        else if (op == "change") { s >> x; if (!frames.wait_change(frames.changed(), std::chrono::milliseconds(x))) return wrong("the picture did not change"); }
        else if (op == "stable") {
            s >> x >> y;
            const auto end = clock::now() + std::chrono::milliseconds(y);
            for (uint64_t seen = frames.changed(); clock::now() < end; seen = frames.changed())
                if (!frames.wait_change(seen, std::chrono::milliseconds(x))) break;
        }
        else if (op == "film_end") {
            s >> x;
            for (const auto end = clock::now() + std::chrono::milliseconds(x); host::film_playing() && !guest::has_exited(); sleep(10))
                if (clock::now() > end) return wrong("the film is still playing");
        }
        else if (op == "shot") {
            s >> a;
            Picture p;
            if (!frames.take(p)) return wrong("no picture yet");
            if (!save_picture(p, out / a)) return {false, "cannot write " + (out / a).string()};
            log::info(log::Cat::App, "script: {} taken after level step {}", a, game::level_steps());
        }
        else if (op == "window") { s >> a; if (save_window && !save_window(out / a)) return wrong("cannot save the window picture"); }
        else if (op == "mark") { std::getline(s >> std::ws, a); log::info(log::Cat::App, "script: {} (tick {}, pictures {}, changed {})", a, host::clock_ticks(), frames.stored(), frames.changed()); }
        else if (op == "copy") { // a file the game wrote, by its Windows path
            std::string to;
            s >> a >> to;
            const fs::path from = host::host_path(a, false);
            std::error_code ec;
            if (from.empty() || !fs::copy_file(from, out / to, fs::copy_options::overwrite_existing, ec)) return wrong(a + " does not exist");
        }
        else if (op == "wait_exit") {
            s >> x;
            const auto end = clock::now() + std::chrono::seconds(x ? x : 20);
            while (!guest::has_exited()) if (clock::now() > end) return wrong("the game did not exit"); else std::this_thread::sleep_for(20ms);
        }
        else if (op == "quit") { host::post_close(); return {true, {}}; }
        else return wrong("unknown command " + op);
    }
    return {true, {}};
}
} // namespace ijh::app
