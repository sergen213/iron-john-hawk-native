// The user's own copy of the game in the window. Skipped without IJH_GAME_DIR.
#include "fixture.h"
#include "inspector/level_view.h"
#include <QPlainTextEdit>

using namespace ijh::inspector;
using namespace ijh::inspector::test;
namespace {
class RealGame : public testing::Test {
protected:
    void SetUp() override {
        const char* folder = std::getenv("IJH_GAME_DIR");
        if (!folder) GTEST_SKIP() << "IJH_GAME_DIR is not set";
        paths = {root / "data", root / "config", root / "cache", root / "state"};
        window = std::make_unique<MainWindow>(paths, folder, "dark");
        window->show();
        ASSERT_TRUE(idle(*window));
        ASSERT_TRUE(window->session().library()) << qPrintable(window->session().error());
    }
    void TearDown() override { window.reset(); std::error_code code; fs::remove_all(root, code); }
    fs::path root = fs::temp_directory_path() / ("ijh-inspector-game-" + std::to_string(getpid()));
    ijh::Paths paths;
    std::unique_ptr<MainWindow> window;
};

TEST_F(RealGame, EveryKindOpensOnItsPageAndInTheBrowser) {
    std::map<ResourceType, int> seen;
    for (const Resource& r : window->session().library()->resources) {
        if (++seen[r.type] > 4) continue; // some of each kind; ijh-resources validate reads all of them
        SCOPED_TRACE(r.path);
        const auto key = QString::fromStdString(ijh::formats::normalise_name(r.path));
        window->open_page(PageId::Resources, key);
        ASSERT_TRUE(idle(*window));
        EXPECT_EQ(fact(window->page(PageId::Resources), "Problem"), "(no such fact)");
        window->show_resource(key);
        ASSERT_TRUE(idle(*window));
        EXPECT_EQ(window->current(), page_for(r.type));
        EXPECT_FALSE(window->grab().isNull());
    }
    EXPECT_GE(seen.size(), 15u);
}

TEST_F(RealGame, AllLevelsShowOnTheThreeLevelPages) {
    const auto levels = window->session().library()->levels;
    EXPECT_EQ(levels.size(), 22u);
    size_t exits = 0, exits_with_area = 0;
    for (const LevelEntry& level : levels)
        for (const PageId page : {PageId::Levels, PageId::Collision, PageId::Lighting}) {
            SCOPED_TRACE(level.path);
            window->open_page(page, QString::fromStdString(level.path));
            ASSERT_TRUE(idle(*window));
            const auto scene = part<LevelView>(*window)->scene();
            ASSERT_TRUE(scene);
            EXPECT_EQ(scene->data.path, level.path);
            EXPECT_TRUE(scene->problems.empty()) << scene->problems.front();
            EXPECT_FALSE(scene->objects.empty());
            EXPECT_FALSE(window->grab().isNull());
            if (page != PageId::Levels) continue;
            exits += scene->exits.size();
            for (const auto& e : scene->exits) exits_with_area += !e.areas.empty();
        }
    RecordProperty("exits", int(exits));
    RecordProperty("exits_with_area", int(exits_with_area));
    EXPECT_GE(exits_with_area * 10, exits * 7) << exits_with_area << " of " << exits << " exits have a place";
}

TEST_F(RealGame, ReportHasNoDamagedFile) {
    ASSERT_TRUE(scanned(*window));
    for (const Finding& f : window->session().report()->findings) EXPECT_NE(f.severity, Severity::Failure) << f.resource << ": " << f.text;
}

TEST_F(RealGame, SavedGamesShowTheirObjects) {
    for (const Resource& r : window->session().library()->resources) {
        if (r.type != ResourceType::saved_game) continue;
        SCOPED_TRACE(r.path);
        window->show_resource(QString::fromStdString(r.path));
        ASSERT_TRUE(idle(*window));
        const auto scene = part<LevelView>(*window)->scene();
        ASSERT_TRUE(scene);
        EXPECT_TRUE(scene->problems.empty()) << scene->problems.front();
        EXPECT_NE(std::ranges::find(scene->objects, 0, &SceneObject::handle), scene->objects.end()) << "the hero";
    }
}
} // namespace
