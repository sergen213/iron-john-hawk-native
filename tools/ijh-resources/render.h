#pragma once
#include "formats/resources.h"
#include <set>

// Pictures of resources for the command `render`. All functions give nothing and an error text if they fail.
namespace ijh::tool {
struct RenderOptions {
    std::optional<int> direction, frame; // one sprite frame instead of a sheet
    bool shadow = false;
    std::set<std::string, std::less<>> layers = {"tiles"};
};
inline constexpr std::string_view level_layers[] = {"tiles", "objects", "masks", "solids", "triggers", "lights", "paths", "edges"};

std::optional<formats::Image> render(const formats::GameFiles&, const formats::Resource&, const RenderOptions&, std::string& error);
} // namespace ijh::tool
