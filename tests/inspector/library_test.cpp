#include "fixture.h"
#include "inspector/hex_view.h"

using namespace ijh::inspector;
using namespace ijh::inspector::test;
using ijh::formats::Area;
namespace {
class Opened : public testing::Test {
protected:
    void SetUp() override {
        std::string error;
        library = Library::open(world.game, error);
        ASSERT_TRUE(library) << error;
    }
    World world;
    std::shared_ptr<const Library> library;
    std::atomic<bool> stop = false;
};
Area square(int from, int to, int bottom, int top, Area::Kind kind = Area::Kind::solid) {
    Area a;
    a.kind = kind;
    a.left = a.top_y = from; a.right = a.bottom_y = to;
    a.bottom = bottom; a.top = top;
    a.points = {{from, from}, {to, from}, {to, to}, {from, to}};
    a.mask.kind = 1;
    return a;
}

TEST_F(Opened, ReportFindsMissingFilesAndWhoNamesThem) {
    const Report report = make_report(world.game, [](size_t, size_t) {}, stop);
    const auto finding = [&](std::string_view name) { return std::ranges::find(report.findings, name, &Finding::resource); };
    ASSERT_NE(finding("videos\\gone.smk"), report.findings.end());
    EXPECT_EQ(finding("videos\\gone.smk")->severity, Severity::Missing);
    EXPECT_NE(finding("videos\\gone.smk")->text.find("m.x"), std::string::npos);
    EXPECT_NE(finding("sound\\bang.wav"), report.findings.end()) << "named by a frame of m.gav";
    EXPECT_EQ(finding("sound\\tone.wav"), report.findings.end());
    const auto users = report.references.used_by("m.x");
    ASSERT_EQ(users.size(), 1u) << "the level names the text, the program reads the compiled form";
    EXPECT_EQ(users[0]->from, "levels\\one\\test\\level.y");
    EXPECT_EQ(report.checked, library->resources.size());
}

TEST_F(Opened, ExportCopiesFilesAndNeverTouchesTheGame) {
    std::vector<const Resource*> all;
    for (const auto& r : library->resources) all.push_back(&r);
    const auto quiet = [](size_t) {};
    EXPECT_EQ(export_resources(library, all, world.game / "copies", {}, quiet, stop).written, 0u);
    EXPECT_FALSE(fs::exists(world.game / "copies"));
    fs::create_directory_symlink(world.game, world.root / "link");
    EXPECT_EQ(export_resources(library, all, world.root / "link/copies", {}, quiet, stop).written, 0u);

    const auto done = export_resources(library, all, world.root / "out", {}, quiet, stop);
    EXPECT_TRUE(done.problems.empty()) << done.problems.front();
    EXPECT_EQ(done.written, all.size());
    EXPECT_EQ(slurp(world.root / "out/T0.TGA"), slurp(world.game / "T0.TGA"));
    EXPECT_EQ(slurp(world.root / "out/LEVELS/ONE/TEST/LEVEL.SIZ"), std::string("\0\4\0\0", 4));

    // A link at the place of a copy must not lead the bytes back into the game.
    const auto before = slurp(world.game / "T1.TGA");
    fs::create_directories(world.root / "trap");
    fs::create_symlink(world.game / "T1.TGA", world.root / "trap/T0.TGA");
    const std::vector<const Resource*> one{library->find("t0.tga")};
    EXPECT_EQ(export_resources(library, one, world.root / "trap", {}, quiet, stop).written, 0u);
    EXPECT_EQ(slurp(world.game / "T1.TGA"), before);

    EXPECT_EQ(export_resources(library, one, world.root / "png", {true}, quiet, stop).written, 1u);
    EXPECT_EQ(QImage(QString::fromStdString(world.root / "png/T0.TGA.png")).size(), QSize(64, 40));
}

TEST_F(Opened, ExitsAndEntrancesComeFromTheScript) {
    std::string error;
    const auto scene = load_scene(*library, library->levels.at(0).path, error);
    ASSERT_TRUE(scene) << error;
    ASSERT_EQ(scene->exits.size(), 1u);
    EXPECT_EQ(scene->exits[0].level, "levels\\one\\other\\level.txt");
    EXPECT_EQ(scene->exits[0].area_id, 77);
    ASSERT_EQ(scene->exits[0].areas.size(), 1u);
    EXPECT_EQ(scene->data.areas[scene->exits[0].areas[0]].kind, Area::Kind::trigger);
    ASSERT_EQ(scene->entrances.size(), 1u);
    EXPECT_EQ(scene->entrances[0].code, 12);
    EXPECT_EQ(scene->entrances[0].x, 70);
    EXPECT_EQ(scene->entrances[0].y, 60);
    EXPECT_EQ(scene->entrances[0].z, 5);
}

TEST_F(Opened, SavedStateReplacesObjectsAndAreas) {
    std::string error;
    const auto data = build::level_state();
    const auto state = ijh::formats::parse_level_state(data, error);
    ASSERT_TRUE(state) << error;
    const auto scene = load_scene(*library, library->levels.at(0).path, *state, error);
    ASSERT_TRUE(scene) << error;
    EXPECT_EQ(scene->data.areas.size(), 3u) << "two areas and a light area";
    EXPECT_EQ(scene->data.level.lights.size(), 1u);
    EXPECT_FALSE(scene->problems.empty()) << "handle 0 is not in this level";
}

TEST(Rules, AreaHidesWhatIsBehindItAndBelowItsTop) {
    const Area box = square(100, 200, 0, 50);
    EXPECT_TRUE(hides(box, 150, 90, 0)) << "behind";
    EXPECT_TRUE(hides(box, 150, 100, 0)) << "at the back side";
    EXPECT_FALSE(hides(box, 150, 90, 50)) << "as high as the upper side";
    EXPECT_FALSE(hides(box, 150, 201, 0)) << "in front";
    EXPECT_FALSE(hides(box, 150, 150, 0)) << "past the back side";
    EXPECT_FALSE(hides(square(100, 200, 0, 50, Area::Kind::trigger), 150, 90, 0));
    Area plain = box;
    plain.mask.kind = 0;
    EXPECT_FALSE(hides(plain, 150, 90, 0));
}
TEST(Rules, ShadowLiesOnTheHighestFloorBelow) {
    const std::vector<Area> areas{square(0, 100, 0, 30), square(0, 100, 0, 60), square(0, 100, 0, 90), square(0, 100, 0, 70, Area::Kind::trigger)};
    EXPECT_EQ(floor_at(areas, 50, 50, 80), 60);
    EXPECT_EQ(floor_at(areas, 50, 50, 10), 0);
    EXPECT_EQ(floor_at(areas, 100, 50, 80), 0) << "the border does not belong to an area";
}
TEST(Rules, LightAddsUpLikeInTheProgram) {
    const Rgb dark{51, 51, 51};
    EXPECT_EQ(light_at({}, {}, {255, 0, 128}, {}, 0, 0, 0, 90)[0], 255);
    EXPECT_NEAR(light_at({}, {}, dark, {}, 0, 0, 0, 90)[0], 51, 1);
    const std::vector<Light> lamp{{100, 0, 0, {255, 255, 255}, 100}};
    // Half of the lamp at its range: 1 - (1 - 0.2) (1 - 0.5) = 0.6
    EXPECT_NEAR(light_at({}, lamp, dark, {}, 0, 0, 0, 90)[0], 153, 2);
    EXPECT_NEAR(light_at({}, lamp, dark, {}, 601, 0, 0, 90)[0], 51, 1) << "beyond five times the range";
    Area blue = square(0, 100, 0, 50, Area::Kind::light);
    blue.red = blue.green = 0;
    EXPECT_LE(light_at({blue}, {}, dark, {}, 50, 50, 20, 90)[0], 1) << "replaces the ambient light";
    EXPECT_EQ(light_at({blue}, {}, dark, {}, 50, 50, 20, 90)[2], 255);
    EXPECT_NEAR(light_at({blue}, {}, dark, {}, 50, 50, 60, 90)[0], 51, 1) << "above the area";
}
TEST(Rules, SurfaceTellsTopFromFront) {
    Scene scene;
    QImage map(200, 200, QImage::Format_RGB32);
    map.fill(Qt::black);
    scene.map = Pyramid(map);
    Area box = square(40, 80, 0, 40); // upper side at 0 to 40 on the map, front from 40 to 80
    box.mask.left = 40; box.mask.top = 0; box.mask.right = 80; box.mask.bottom = 80;
    for (int y = 0; y < 80; ++y) { box.mask.rows.push_back(uint16_t(box.mask.runs.size())); box.mask.runs.push_back(40); }
    scene.data.areas = {box};
    const Surface s = make_surface(scene, std::atomic<bool>(false));
    EXPECT_EQ(s.at(60, 20).z, 40);
    EXPECT_EQ(s.at(60, 20).y, 60);
    EXPECT_NEAR(s.at(60, 60).z, 20, 1) << "half way down the front";
    EXPECT_NEAR(s.at(60, 60).y, 80, 1);
    EXPECT_EQ(s.at(100, 60).area, -1);
    EXPECT_EQ(s.at(100, 60).y, 60);
}
TEST(Hex, MeaningOfTheLastBytes) {
    const std::vector<uint8_t> data{0xff, 0xff, 0x01};
    EXPECT_TRUE(HexView::meaning(data, 0).contains("s16 -1  u16 65535"));
    EXPECT_FALSE(HexView::meaning(data, 0).contains("s32"));
    EXPECT_FALSE(HexView::meaning(data, 2).contains("s16"));
    EXPECT_EQ(HexView::meaning({}, 0), "no bytes");
}
} // namespace
