#pragma once
// Enlarges single pictures of the game by 2, 3 or 4 on the CPU. Pure functions: the same input gives the same output on every
// machine, so animation frames that share pixels also share the enlarged ones.
#include "core/config.h"
#include <cstdint>
#include <span>
#include <vector>

namespace ijh::enhance {
enum class Kind : uint8_t {
    Background, // map tile, opaque
    Sprite,     // hard alpha; the colour of transparent pixels is ignored
    Scenery,    // cut-out of the map: transparent pixels hold the colours of the map. Colours come out as in Background
    Interface,  // hard alpha, bitmap text, bars and icons: always xBRZ, which keeps straight lines hard, unless the algorithm is Off
    Shadow,     // only alpha counts; the result is black with smooth coverage
};
constexpr int kKinds = 5;
constexpr uint32_t kAlgorithmVersion = 1; // raise when a result changes

struct View { const uint32_t* pixels = nullptr; int w = 0, h = 0, stride = 0; }; // RGBA8, straight alpha, stride in pixels

// Pixels of the map around the source that a seamless result needs.
constexpr int kBorder = 8;

// `context` is empty or a picture of (w + 2 * kBorder) x (h + 2 * kBorder) pixels with the source in its middle and the map around
// it; Sprite, Interface and Shadow ignore it. Without it the edge pixels are repeated. Tiles cut from one picture and enlarged
// with their context are equal to the enlarged picture.
// `soft_edges` gives a smooth contour in the place of the steps; without it alpha stays 0 or 255 in blocks.
// The result has w * factor x h * factor pixels. Where nothing is visible nearby it is 0.
std::vector<uint32_t> enlarge(View source, std::span<const uint32_t> context, int factor, Upscaler, Kind, bool soft_edges);
} // namespace ijh::enhance
