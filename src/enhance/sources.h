#pragma once
// The pictures of an installation as the running game shows them: the pixels and keys are those of scene::Image.
#include "enhance/enlarge.h"
#include "formats/game_files.h"
#include "formats/sprite.h"
#include <filesystem>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace ijh::enhance {
struct Source {
    uint64_t key = 0;
    Kind kind = Kind::Sprite;
    int w = 0, h = 0;
    std::vector<uint32_t> pixels;
    std::vector<uint32_t> context; // see enlarge()
};

// The map of a level with its tiles and masks. Knows the surroundings that a single tile of the scene lacks.
class LevelArt {
public:
    // Use one GameFiles per thread. The result does not need it and can be shared by threads.
    static std::shared_ptr<const LevelArt> load(const formats::GameFiles&, std::string_view level_path, std::string& error);
    // By the program's level number: the upper half of scene::Scene::level.
    static std::shared_ptr<const LevelArt> load(const formats::GameFiles&, int number, std::string& error);

    struct Item { uint64_t key = 0; Kind kind = Kind::Background; int x = 0, y = 0, w = 0, h = 0; int mask = -1; bool alone = true; };
    int number() const { return number_; }
    const std::vector<Item>& items() const { return items_; } // every key once, tiles first
    const Item* find(uint64_t key) const;
    Source source(const Item&) const;

private:
    struct Mask { std::vector<uint16_t> rows; std::vector<uint8_t> runs; };
    int number_ = 0, w_ = 0, h_ = 0;
    std::vector<uint16_t> map_; // RGB565, black where the map has no tile
    std::vector<Item> items_;
    std::vector<Mask> masks_;
    std::unordered_map<uint64_t, size_t> index_;
};

// Loads the maps of levels when somebody first asks and keeps the last two. For the sources of requests: may take a second, any thread.
class LevelArts {
public:
    explicit LevelArts(std::filesystem::path game_dir) : game_dir_(std::move(game_dir)) {}
    std::shared_ptr<const LevelArt> get(int number); // null if there is no such level
private:
    std::filesystem::path game_dir_;
    std::mutex mutex_;
    std::optional<formats::GameFiles> files_;
    bool opened_ = false;
    std::list<std::pair<int, std::shared_ptr<const LevelArt>>> recent_; // newest first
};

// A picture or shadow of an animation. Empty and damaged ones give nothing.
std::optional<Source> sprite_source(const formats::SpritePicture&, const formats::Palette*);
uint64_t sprite_key(const formats::SpritePicture&, const formats::Palette*); // 0: nothing to draw
} // namespace ijh::enhance
