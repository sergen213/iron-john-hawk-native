#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <string_view>

namespace ijh {
// Flat "section.key" -> value store in INI form. Unknown keys survive a load/save round trip, a damaged
// line is dropped with a warning, and save() replaces the file atomically. Both the launcher and the game
// use the typed Settings below; add new options there, never as ad-hoc string keys.
class IniFile {
public:
    bool load(const std::filesystem::path&);
    bool save(const std::filesystem::path&) const;
    std::string get(std::string_view key, std::string_view fallback = {}) const;
    void set(std::string_view key, std::string value) { values_[std::string(key)] = std::move(value); }
    std::map<std::string, std::string> section(std::string_view name) const;
    void set_section(std::string_view name, const std::map<std::string, std::string>& entries); // replaces it
private:
    std::map<std::string, std::string, std::less<>> values_;
};

enum class Backend { Auto, Vulkan, OpenGL };
enum class WindowMode { Windowed, Borderless, Fullscreen };
enum class Aspect { Original, Wide16x9, Wide21x9, Wide32x9, Auto };  // Original = the game's 640x400 (16:10); wider ones show more of the map
enum class Filter { Nearest, Smooth, Integer };          // how a finished picture is scaled to the window
enum class Upscaler { Off, Smooth, Sharp, Xbrz };        // how single images are enlarged beforehand: Lanczos, edge-directed (FSR 1), xBRZ
enum class Camera { Original, Smooth, PixelPerfect };    // Original = 14.4 steps a second; Smooth = between them; PixelPerfect = the same on whole game pixels
enum class Level { Off, Low, Medium, High };             // Off = as in the original
enum class Shadows { Original, Soft };

struct Settings {
    std::filesystem::path game_dir;               // imported or user-selected installation
    std::filesystem::path save_dir;               // empty = Paths::saves()

    Backend renderer = Backend::Auto;
    WindowMode window_mode = WindowMode::Borderless;
    int width = 0, height = 0;                    // windowed size; 0 = pick from the desktop
    int display = 0;
    Aspect aspect = Aspect::Original;
    Filter filter = Filter::Nearest;
    bool vsync = true;
    int fps_limit = 0;                            // 0 = no limit (vsync still applies)
    int background_fps = 30;
    double gamma = 1.0, contrast = 1.0, saturation = 1.0; // 0.5 to 2
    int sharpness = 0;                            // 0 to 100, of the finished picture

    // The enhanced picture is composed again from the game's own images. All of this is off in the original look.
    bool enhanced = false;                        // master switch; everything below needs it
    Upscaler background_upscaler = Upscaler::Sharp, sprite_upscaler = Upscaler::Sharp;
    int upscale_factor = 4;                       // 2, 3 or 4
    bool smooth_edges = true;                     // sprites get soft instead of stepped edges
    bool smooth_motion = true;                    // objects move between the game's 14.4 pictures a second
    Camera camera = Camera::Smooth;
    int camera_smoothing = 0;                     // 0 to 100: extra easing on top of the interpolation
    Level lighting = Level::Medium;
    Shadows shadows = Shadows::Soft;
    int shadow_opacity = 100;                     // percent of the original's darkness
    int shadow_softness = 50;                     // 0 to 100
    int contact_shadows = 0;                      // 0 to 100: extra darkness right under the feet

    int master_volume = 100, music_volume = 100, effects_volume = 100, voice_volume = 100;
    std::string audio_device;                     // empty = system default

    double mouse_sensitivity = 1.0;
    std::map<std::string, std::string> keys;      // game action -> SDL key names separated by '|'; absent = the original's key (input/actions.h)
    bool controller = true;
    std::map<std::string, std::string> buttons;   // game action -> SDL gamepad button or axis names separated by '|'
    int stick_dead_zone = 20;                     // percent
    double stick_curve = 1.0;                     // exponent, 1 = linear
    bool stick_snap = true;                       // to the eight directions of the game
    bool stick_direct = false;                    // the stick points where the hero walks on the screen instead of turning him
    int rumble = 50;                              // percent, 0 = off

    bool skip_intro = false;
    int autosaves = 0;                            // number of rotating automatic saves kept at level changes, 0 = off
    bool skip_launcher = false;
    std::string launcher_language;                // "en", "de", "tr"; empty = desktop locale
    std::string launcher_theme;                   // "light", "dark"; empty = follow the desktop
    int launcher_scale = 0;                       // percent, 100 to 200; 0 = as the desktop says
    std::string log_level = "info";
    bool overlay = false;

    bool set(std::string_view key, std::string_view value); // as in the file, e.g. "display.aspect", "16:9"; false: unknown or not understood
    static Settings load(const std::filesystem::path&);
    bool save(const std::filesystem::path&) const; // keeps unknown keys already in the file
    // Presentation only: none touches anything the simulation or a saved game depends on. Window, sound and input stay.
    enum class Preset { Classic, Low, Medium, High, Ultra, SteamDeck };
    void apply(Preset);
};
} // namespace ijh
