#pragma once
// What the game draws, told to whoever wants to show it in another way. All calls come from the game's thread, before the drawing itself.
#include "port/blit.h"

namespace ijh::port {
class Listener {
public:
    virtual ~Listener() = default;
    virtual void map_begins(int /*camera_x*/, int /*camera_y*/, const Map&) {}       // a new picture of the level
    virtual void map_ends() {}
    virtual void image(int /*x*/, int /*y*/, const resource::Surface&, const Effects*) {}        // on the screen; null: as it is
    virtual void map_in_front(const Mask&, int /*x0*/, int /*y0*/, int /*x1*/, int /*y1*/) {}    // of the last image; on the map
    virtual void world_ends() {}                                                     // finished pixels; now the scripts draw the display
    virtual bool picture(int /*x*/, int /*y*/, const resource::Surface&) { return false; }       // outside of the world; true: do not draw it
};
void set_listener(Listener*);             // null: nobody
Listener& listener();
} // namespace ijh::port
