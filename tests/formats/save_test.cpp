#include "builders.h"

using namespace ijh::formats;
namespace {
TEST(SavedGame, ReadsHeaderAndState) {
    const auto data = build::saved_game();
    std::string error;
    const auto header = parse_saved_game_header(data, error);
    ASSERT_TRUE(header) << error;
    EXPECT_EQ(header->name, "Name");
    EXPECT_EQ(header->level_path, "A\\LEVEL\\TEST.TXT");
    EXPECT_EQ(header->level_id, 101);
    EXPECT_EQ(header->thumbnail.rgba[0], 0xff0000ffu);
    const auto game = parse_saved_game(data, error);
    ASSERT_TRUE(game) << error;
    const LevelState& state = game->state;
    ASSERT_EQ(state.maps.size(), 1u);
    EXPECT_EQ(state.maps[0].cells, (std::vector<uint16_t>{1, 2}));
    EXPECT_EQ(state.edges[0][0].to, 128);
    EXPECT_EQ(state.view_x, -5);
    const SavedObject* hero = state.hero();
    ASSERT_TRUE(hero);
    EXPECT_EQ(hero->x, 100.5);
    EXPECT_EQ(hero->velocity_y, -1);
    EXPECT_EQ(hero->radius, 20);
    EXPECT_EQ(hero->action, 12);
    EXPECT_EQ(hero->direction, 6);
    EXPECT_EQ(hero->frame, 3.5);
    EXPECT_EQ(hero->locals[9], 77);
    EXPECT_EQ(hero->locals[10], -1);
    ASSERT_EQ(hero->route.size(), 1u);
    EXPECT_EQ(hero->route[0].z, 3);
    ASSERT_EQ(state.areas.size(), 2u);
    EXPECT_EQ(state.areas[1].index, 4);
    EXPECT_EQ(state.areas[1].area.kind, Area::Kind::trigger);
    ASSERT_EQ(state.area_lights.size(), 1u);
    EXPECT_EQ(state.area_lights[0].area.blue, 3);
    ASSERT_EQ(state.lights.size(), 1u);
    EXPECT_EQ(state.lights[0].range, 400);
    EXPECT_EQ(state.globals[154], 154);
    ASSERT_EQ(state.pictures.size(), 1u);
    EXPECT_EQ(state.pictures[0].path, "a.tga");
    EXPECT_TRUE(state.sounds.empty());
}

TEST(SavedGame, TruncatedStateIsAnError) {
    auto data = build::saved_game();
    std::string error;
    data.pop_back();
    EXPECT_FALSE(parse_saved_game(data, error));
    EXPECT_TRUE(parse_saved_game_header(data, error)); // a list of saved games can still show it
    data.resize(100);
    EXPECT_FALSE(parse_saved_game_header(data, error));
}
} // namespace
