#include "core/config.h"
#include "core/atomic_file.h"
#include "core/log.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <type_traits>

namespace fs = std::filesystem;
namespace ijh {
namespace {
std::string_view trim(std::string_view s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    return a == s.npos ? std::string_view{} : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

template <class E> struct Names;
template <> struct Names<Backend> { static constexpr std::string_view v[] = {"auto", "vulkan", "opengl"}; };
template <> struct Names<WindowMode> { static constexpr std::string_view v[] = {"windowed", "borderless", "fullscreen"}; };
template <> struct Names<Aspect> { static constexpr std::string_view v[] = {"original", "16:9", "21:9", "32:9", "auto"}; };
template <> struct Names<Filter> { static constexpr std::string_view v[] = {"nearest", "smooth", "integer"}; };
template <> struct Names<Upscaler> { static constexpr std::string_view v[] = {"off", "smooth", "sharp", "xbrz"}; };
template <> struct Names<Camera> { static constexpr std::string_view v[] = {"original", "smooth", "pixel-perfect"}; };
template <> struct Names<Level> { static constexpr std::string_view v[] = {"off", "low", "medium", "high"}; };
template <> struct Names<Shadows> { static constexpr std::string_view v[] = {"original", "soft"}; };

struct Reader {
    const IniFile& ini;
    bool* good = nullptr;                          // told about values that are not understood
    void bad(std::string_view key, std::string_view text) const { if (good) *good = false; else log::warn(log::Cat::App, "config: ignoring {}={}", key, text); }
    template <class T> void operator()(std::string_view key, T& out, double lo = 0, double hi = 0) const {
        const std::string text = ini.get(key, "\x01");
        if (text == "\x01") return;
        if constexpr (std::is_same_v<T, std::string>) out = text;
        else if constexpr (std::is_same_v<T, fs::path>) out = fs::path(text);
        else if constexpr (std::is_same_v<T, bool>) {
            if (text == "true" || text == "1" || text == "yes" || text == "on") out = true;
            else if (text == "false" || text == "0" || text == "no" || text == "off") out = false;
            else bad(key, text);
        }
        else if constexpr (std::is_enum_v<T>) {
            for (size_t i = 0; i < std::size(Names<T>::v); ++i)
                if (text == Names<T>::v[i]) { out = T(i); return; }
            bad(key, text);
        } else {
            T value{};
            const auto [p, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (ec != std::errc{} || p != text.data() + text.size() || !std::isfinite(double(value))) { bad(key, text); return; }
            out = hi > lo ? std::clamp(value, T(lo), T(hi)) : value;
        }
    }
};
struct Writer {
    IniFile& ini;
    template <class T> void operator()(std::string_view key, const T& v, double = 0, double = 0) const {
        if constexpr (std::is_same_v<T, std::string>) ini.set(key, v);
        else if constexpr (std::is_same_v<T, fs::path>) ini.set(key, v.string());
        else if constexpr (std::is_same_v<T, bool>) ini.set(key, v ? "true" : "false");
        else if constexpr (std::is_enum_v<T>) ini.set(key, std::string(Names<T>::v[int(v)]));
        else ini.set(key, std::format("{}", v));
    }
};
template <class S, class V> void visit(S& s, V&& f) {
    f("game.directory", s.game_dir); f("game.saves", s.save_dir);
    f("display.renderer", s.renderer); f("display.window_mode", s.window_mode);
    f("display.width", s.width, 0, 16384); f("display.height", s.height, 0, 16384); f("display.display", s.display, 0, 64);
    f("display.aspect", s.aspect); f("display.filter", s.filter);
    f("display.vsync", s.vsync); f("display.fps_limit", s.fps_limit, 0, 1000); f("display.background_fps", s.background_fps, 1, 1000);
    f("display.gamma", s.gamma, 0.5, 2); f("display.contrast", s.contrast, 0.5, 2); f("display.saturation", s.saturation, 0.0, 2); f("display.sharpness", s.sharpness, 0, 100);
    f("graphics.enhanced", s.enhanced); f("graphics.background_upscaler", s.background_upscaler); f("graphics.sprite_upscaler", s.sprite_upscaler);
    f("graphics.upscale_factor", s.upscale_factor, 2, 4); f("graphics.smooth_edges", s.smooth_edges); f("graphics.smooth_motion", s.smooth_motion);
    f("graphics.camera", s.camera); f("graphics.camera_smoothing", s.camera_smoothing, 0, 100); f("graphics.lighting", s.lighting);
    f("graphics.shadows", s.shadows); f("graphics.shadow_opacity", s.shadow_opacity, 0, 100); f("graphics.shadow_softness", s.shadow_softness, 0, 100);
    f("graphics.contact_shadows", s.contact_shadows, 0, 100);
    f("audio.master", s.master_volume, 0, 100); f("audio.music", s.music_volume, 0, 100); f("audio.effects", s.effects_volume, 0, 100); f("audio.voice", s.voice_volume, 0, 100); f("audio.device", s.audio_device);
    f("input.mouse_sensitivity", s.mouse_sensitivity, 0.1, 10); f("input.controller", s.controller);
    f("input.stick_dead_zone", s.stick_dead_zone, 0, 90); f("input.stick_curve", s.stick_curve, 0.25, 4); f("input.stick_snap", s.stick_snap); f("input.stick_direct", s.stick_direct); f("input.rumble", s.rumble, 0, 100);
    f("gameplay.skip_intro", s.skip_intro); f("gameplay.autosaves", s.autosaves, 0, 20);
    f("launcher.skip", s.skip_launcher); f("launcher.language", s.launcher_language); f("launcher.theme", s.launcher_theme); f("launcher.scale", s.launcher_scale, 0, 200);
    f("debug.log_level", s.log_level); f("debug.overlay", s.overlay);
}
} // namespace

bool IniFile::load(const fs::path& p) {
    std::ifstream in(p);
    if (!in) return false;
    std::string line, section;
    while (std::getline(in, line)) {
        const auto t = trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';') continue;
        if (t.front() == '[' && t.back() == ']') { section = trim(t.substr(1, t.size() - 2)); continue; }
        const auto eq = t.find('=');
        if (eq == t.npos || eq == 0) { log::warn(log::Cat::App, "config: dropping damaged line '{}'", t); continue; }
        values_[section + "." + std::string(trim(t.substr(0, eq)))] = trim(t.substr(eq + 1));
    }
    return true;
}
bool IniFile::save(const fs::path& p) const {
    std::string out, section = "\x01";
    for (const auto& [key, value] : values_) {
        const auto dot = key.find('.');
        if (key.substr(0, dot) != section) { section = key.substr(0, dot); out += '[' + section + "]\n"; }
        out += key.substr(dot + 1) + " = " + value + '\n';
    }
    return write_file_atomic(p, out);
}
std::map<std::string, std::string> IniFile::section(std::string_view name) const {
    std::map<std::string, std::string> out;
    const std::string prefix = std::string(name) + ".";
    for (const auto& [key, value] : values_) if (key.starts_with(prefix)) out[key.substr(prefix.size())] = value;
    return out;
}
void IniFile::set_section(std::string_view name, const std::map<std::string, std::string>& entries) {
    const std::string prefix = std::string(name) + ".";
    std::erase_if(values_, [&](const auto& e) { return e.first.starts_with(prefix); });
    for (const auto& [key, value] : entries) values_[prefix + key] = value;
}
std::string IniFile::get(std::string_view key, std::string_view fallback) const {
    const auto it = values_.find(key);
    return it == values_.end() ? std::string(fallback) : it->second;
}

bool Settings::set(std::string_view key, std::string_view value) {
    IniFile ini, known;
    visit(*this, Writer{known});
    if (known.get(key, "\x01") == "\x01") return false;
    ini.set(key, std::string(value));
    bool good = true;
    visit(*this, Reader{ini, &good});
    return good;
}
Settings Settings::load(const fs::path& p) {
    IniFile ini;
    ini.load(p);
    Settings s;
    visit(s, Reader{ini});
    s.keys = ini.section("keys"); s.buttons = ini.section("buttons");
    return s;
}
bool Settings::save(const fs::path& p) const {
    IniFile ini;
    ini.load(p);
    visit(*this, Writer{ini});
    ini.set_section("keys", keys); ini.set_section("buttons", buttons);
    return ini.save(p);
}
void Settings::apply(Preset p) {
    const Settings d;
    gamma = contrast = saturation = 1; sharpness = 0;
    aspect = Aspect::Original; filter = Filter::Nearest; enhanced = p != Preset::Classic;
    background_upscaler = d.background_upscaler; sprite_upscaler = d.sprite_upscaler; upscale_factor = 4;
    smooth_edges = smooth_motion = true; camera = Camera::Smooth; camera_smoothing = 0; lighting = Level::Medium;
    shadows = Shadows::Soft; shadow_opacity = 100; shadow_softness = 50; contact_shadows = 0;
    if (p == Preset::Classic) return;
    filter = Filter::Smooth; aspect = Aspect::Auto;
    switch (p) {
    case Preset::Low: background_upscaler = sprite_upscaler = Upscaler::Off; upscale_factor = 2; lighting = Level::Off; shadows = Shadows::Original; break;
    case Preset::SteamDeck: upscale_factor = 2; lighting = Level::Low; contact_shadows = 20; sharpness = 15; break; // 1280x800 is twice the original in both directions
    case Preset::Medium: upscale_factor = 2; lighting = Level::Low; contact_shadows = 20; break;
    case Preset::High: upscale_factor = 3; lighting = Level::Medium; contact_shadows = 30; break;
    case Preset::Ultra: lighting = Level::High; contact_shadows = 30; break;
    case Preset::Classic: break;
    }
}
} // namespace ijh
