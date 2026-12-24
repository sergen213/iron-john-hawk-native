#include "builders.h"

using namespace ijh::formats;
namespace {
Bytes as_bytes(std::string_view s) { return {reinterpret_cast<const uint8_t*>(s.data()), s.size()}; }

void check(const Level& level) {
    EXPECT_EQ(level.id, 101);
    EXPECT_EQ(level.loading_picture, "a\\b.tga");
    EXPECT_EQ(level.loading_bar_x, 25);
    EXPECT_EQ(level.loading_bar_y, 305);
    EXPECT_EQ(level.gravity, 1.5);
    EXPECT_EQ(level.step_up, 30);
    EXPECT_EQ(level.cd_track, 4);
    EXPECT_EQ(level.ambient_red, 0.5);
    EXPECT_EQ(level.ambient_blue, 1);
    EXPECT_EQ(level.script, "p.scr");
    ASSERT_EQ(level.area_masks.size(), 2u);
    EXPECT_EQ(level.area_masks[1].offset_x, -640);
    ASSERT_EQ(level.tiles.size(), 2u);
    EXPECT_TRUE(same_nocase(level.tiles[0], "T0.TGA"));
    ASSERT_TRUE(level.map(0));
    EXPECT_EQ(level.map(0)->pixel_width(), 128);
    EXPECT_EQ(level.map(0)->cells, (std::vector<uint16_t>{1, 0, 2, 1}));
    ASSERT_EQ(level.lights.size(), 1u);
    EXPECT_EQ(level.lights[0].range, 500);
    EXPECT_EQ(level.lights[0].green, 0.5);
    const ObjectHandle* handle = level.handle(7);
    ASSERT_TRUE(handle);
    EXPECT_TRUE(handle->persistent);
    EXPECT_EQ(handle->shadow_y, -3);
    ASSERT_EQ(handle->events.size(), 2u);
    EXPECT_FALSE(handle->events[0].global);
    EXPECT_EQ(handle->events[1].procedure, 6);
    ASSERT_EQ(handle->actions.size(), 3u);
    EXPECT_EQ(handle->actions[0].sprite, "m.gav");
    ASSERT_EQ(handle->actions[0].branches.size(), 2u);
    EXPECT_TRUE(handle->actions[0].branches[0].is_default);
    EXPECT_EQ(handle->actions[0].branches[0].frame, -1);
    EXPECT_EQ(handle->actions[0].branches[1].to_frame, 3);
    EXPECT_EQ(handle->actions[1].kind, Action::Kind::reversed);
    EXPECT_EQ(handle->actions[2].first_frame, 4);
    EXPECT_EQ(handle->actions[2].count, 2);
    ASSERT_EQ(level.objects.size(), 2u);
    const Placement& object = level.objects[0];
    EXPECT_EQ(object.index, 5);
    EXPECT_EQ(object.x, 100);
    EXPECT_EQ(object.z, -10);
    EXPECT_EQ(object.direction, 3);
    EXPECT_EQ(object.frame, 2);
    EXPECT_EQ(object.target_action, 1);
    EXPECT_EQ(object.magnet, 0);
    ASSERT_EQ(object.init.size(), 1u);
    EXPECT_EQ(object.init[0].variable, 22030);
    EXPECT_FALSE(level.objects[1].index);
}

TEST(Level, TextAndCompiledFormAreTheSame) {
    std::string error;
    const auto text = parse_level(as_bytes(build::level_text), error, build::level_include);
    ASSERT_TRUE(text) << error;
    check(*text);
    const auto data = build::level_y();
    const auto compiled = parse_level(data, error);
    ASSERT_TRUE(compiled) << error;
    check(*compiled);
}

TEST(Level, ErrorsNameTheLine) {
    std::string error;
    EXPECT_FALSE(parse_level(as_bytes("ID 1\nGRAVTY 2\n"), error));
    EXPECT_NE(error.find("level:2"), std::string::npos) << error;
    EXPECT_FALSE(parse_level(as_bytes("STEPUP\n4"), error)); // values stand on the line of their keyword
    EXPECT_FALSE(parse_level(as_bytes("#include gone.txt"), error));
    EXPECT_NE(error.find("gone.txt"), std::string::npos) << error;
    EXPECT_FALSE(parse_level(as_bytes("TILES 0 1\na.tga\nENDTILES\nMAP 0\nTILEW 8\nTILEH 8\nWIDTH 1\nHEIGHT 1\nMAP 2\nENDMAP"), error));
    EXPECT_NE(error.find("tile 2"), std::string::npos) << error;
}

TEST(Level, OldCompiledFilesAreRefused) {
    auto data = build::level_y();
    data[4] = 1;
    std::string error;
    EXPECT_FALSE(parse_level(data, error));
}

TEST(Level, CameraEdgesFollowTheUsedTiles) {
    LevelMap map{0, 10, 5, 2, 2, {1, 0, 1, 1}}; // an L
    std::vector<std::array<int, 4>> found;
    for (const MapEdge& e : map_edges(map)) found.push_back({static_cast<int>(e.side), e.from, e.to, e.at});
    EXPECT_EQ(found, (std::vector<std::array<int, 4>>{{2, 0, 10, 0}, {3, 0, 20, 10}, {2, 10, 20, 5}, {0, 0, 10, 0}, {1, 0, 5, 10}, {1, 5, 10, 20}}));
}

TEST(Level, ActionsLeadToTheirFile) {
    std::string error;
    const auto data = build::level_y();
    const auto level = parse_level(data, error);
    ASSERT_TRUE(level) << error;
    const auto part = resolve_action(*level->handle(7), 2);
    ASSERT_TRUE(part);
    EXPECT_EQ(part->sprite, "m.gav");
    EXPECT_EQ(part->first, 4);
    ObjectHandle circle;
    circle.actions.resize(2);
    circle.actions[0] = {.kind = Action::Kind::reversed, .id = 0, .sprite = {}, .source = 1, .branches = {}};
    circle.actions[1] = {.kind = Action::Kind::reversed, .id = 1, .sprite = {}, .source = 0, .branches = {}};
    EXPECT_FALSE(resolve_action(circle, 0));
}

TEST(Areas, KindsMasksAndPaths) {
    std::string error;
    auto file = parse_arm(build::arm({{48, false, false, true}, {5, true}, {0, false, true}}), error);
    ASSERT_TRUE(file) << error;
    ASSERT_EQ(file->areas.size(), 3u);
    EXPECT_EQ(file->areas[0].kind, Area::Kind::solid);
    EXPECT_EQ(file->areas[1].kind, Area::Kind::trigger);
    EXPECT_EQ(file->areas[1].id, 5);
    EXPECT_EQ(file->areas[2].kind, Area::Kind::light);
    EXPECT_EQ(file->areas[2].green, 20);
    EXPECT_EQ(file->areas[0].top, 50);
    ASSERT_EQ(file->areas[0].points.size(), 4u);
    ASSERT_EQ(file->paths.size(), 2u);
    EXPECT_EQ(file->paths[0].links, std::vector<uint16_t>{1});
    move_areas(*file, 1000, 0);
    EXPECT_EQ(file->areas[0].points[2].x, 1030);
    std::vector<MaskRun> runs;
    ASSERT_TRUE(decode_mask(file->areas[0].mask, runs));
    ASSERT_EQ(runs.size(), 2u); // the first run of a row is shown, and the last stored row is not used
    EXPECT_EQ(runs[0].x, 1100);
    EXPECT_EQ(runs[0].y, 200);
    EXPECT_EQ(runs[0].count, 1);
    EXPECT_EQ(runs[1].x, 1102);
    EXPECT_EQ(runs[1].y, 200);
    EXPECT_EQ(runs[1].count, 1);
}
} // namespace
