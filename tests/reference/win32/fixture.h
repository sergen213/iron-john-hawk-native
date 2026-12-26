#pragma once
// The program's imports, called as the program calls them, with a host that remembers what it was given.
#include "support/folder.h"
#include "reference/guest_thread.h"
#include "reference/win32/internal.h"
#include <cstring>
#include <format>
#include <mutex>

namespace ijh::test {
struct RecordingHost final : host::Application {
    struct Shown { int width, height; std::vector<uint16_t> pixels; };
    std::mutex mutex;
    std::vector<Shown> shown;
    std::vector<std::string> messages;
    void present(const host::Frame& f) override {
        Shown s{f.width, f.height, std::vector<uint16_t>(size_t(f.width) * size_t(f.height))};
        for (int y = 0; y < f.height; ++y) std::memcpy(&s.pixels[size_t(y) * size_t(f.width)], f.pixels + ptrdiff_t(y) * f.pitch, size_t(f.width) * 2);
        std::lock_guard l(mutex);
        shown.push_back(std::move(s));
    }
    int message_box(std::string_view t, std::string_view, uint32_t) override { std::lock_guard l(mutex); messages.emplace_back(t); return 1; }
};

class Win32 : public testing::Test {
protected:
    Folder disc, saves;
    static inline RecordingHost shown_host;
    void SetUp() override {
        ::setenv("SDL_AUDIODRIVER", "dummy", 1); // nothing is ever heard
        prepare_guest();
        host::Options o;
        o.game_dir = disc.path(); o.overlay_dir = saves.path(); o.arguments = "LEVEL.TXT";
        static std::once_flag once;
        host::install(o, shown_host);
        std::call_once(once, [] { win32::install(); }); // the thunks are not given back
        shown_host.shown.clear(); shown_host.messages.clear();
        on_guest([] { kernel("SetCurrentDirectoryA", {Block("C:\\IronJohn")}); });
    }
    static uint32_t kernel(std::string_view name, std::initializer_list<uint32_t> args = {}) { return import("kernel32", name, args); }
    static uint32_t miles(std::string_view name, std::initializer_list<uint32_t> args = {}) { return import("mss32", std::format("_{}@{}", name, args.size() * 4), args); }
};
} // namespace ijh::test
