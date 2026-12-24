#pragma once
#include "formats/picture.h"

namespace ijh::formats {
// What a frame carries besides its movement.
struct FramePart {
    enum class Kind : uint8_t { picture = 1, sound = 2, body = 3, point = 4 };
    Kind kind = Kind::picture;
    // picture: `picture` is drawn with its origin at (object x - x, object y - object z - y), flipped left to right if `mirrored`.
    // point: a named place such as the muzzle of a gun, relative to the object; `id` tells which.
    int x = 0, y = 0, z = 0;
    int picture = 0;
    bool mirrored = false;
    int id = 0;
    int radius = 0, height = 0; // body: collision cylinder of the object
    std::string sound;          // file in the folder SOUND, played when the frame is shown
};

struct SpriteFrame {
    int move_x = 0, move_y = 0, move_z = 0; // how far the object moves during this frame
    std::vector<FramePart> parts;
};

struct ShadowRef {
    int picture = -1; // index into Sprite::shadows, -1: none
    int x = 0, y = 0; // same meaning as in FramePart
};

// A GAV animation. It has no frame times: every frame lasts one step of the game, 5 ticks of its 72 Hz clock.
// Pictures point into the parsed data, which has to outlive the sprite.
struct Sprite {
    int version = 0;
    int stored_directions = 0; // 16 in some files, which the original reads as 8 directions of twice the frames
    int directions = 0;        // 0 up, 1 up right, 2 right ... 7 up left; files with one direction use only the first
    int frame_count = 0;       // per direction
    std::vector<SpriteFrame> frames;
    std::optional<Palette> palette;
    std::vector<SpritePicture> pictures;
    std::vector<SpritePicture> shadows;
    std::vector<ShadowRef> shadow_refs; // one per frame, or empty

    const SpriteFrame& frame(int direction, int index) const { return frames[static_cast<size_t>(direction * frame_count + index)]; }
    const Palette* colors() const { return palette ? &*palette : nullptr; }
};
std::optional<Sprite> parse_gav(Bytes, std::string& error);

struct FrameImage { Image image; int origin_x = 0, origin_y = 0; }; // origin: the object's position on the floor
// All pictures of a frame on top of each other, optionally over its shadow. Empty frames give an image without pixels.
std::optional<FrameImage> compose_frame(const Sprite&, int direction, int index, bool with_shadow, std::string& error);
} // namespace ijh::formats
