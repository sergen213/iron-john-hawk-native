#pragma once
// Keyboard, mouse and gamepads of the running game. Main thread only.
#include <map>
#include <memory>
#include "input/router.h"

union SDL_Event;
namespace ijh::input {
class Input {
public:
    explicit Input(const Settings&);
    ~Input();
    void open();                                            // after SDL_Init
    void close();
    // Events of keys, mouse, gamepads and the window's focus; pixels: size of a window unit in game pixels.
    void handle(const SDL_Event&, double pixels, double pixels_down);
    void update();                                          // once per pass of the main loop
    int patience() const;                                   // milliseconds until update() is wanted again without any event
    double rest_x() const { return router_.rest_x(); }
    double rest_y() const { return router_.rest_y(); }

private:
    void add_pad(uint32_t id);
    void remove_pad(uint32_t id);
    void use_pad(SDL_Gamepad*);
    PadState read_pad() const;

    Settings settings_;
    std::unique_ptr<Program> program_;
    Router router_;
    std::map<uint32_t, SDL_Gamepad*> pads_;
    SDL_Gamepad* pad_ = nullptr;                            // the one that is played with
    bool focused_ = true, pointing_ = false;
};
} // namespace ijh::input
