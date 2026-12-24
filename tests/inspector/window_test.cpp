#include "fixture.h"
#include "inspector/level_view.h"
#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QPlainTextEdit>
#include <QPushButton>

using namespace ijh::inspector;
using namespace ijh::inspector::test;
namespace {
class Window : public testing::Test {
protected:
    void SetUp() override { open(); }
    void open() {
        window = std::make_unique<MainWindow>(world.paths, world.game, "light");
        window->show();
        ASSERT_TRUE(idle(*window));
        ASSERT_TRUE(window->session().library()) << qPrintable(window->session().error());
    }
    void show(const char* name) { window->show_resource(name); ASSERT_TRUE(idle(*window)); }
    World world;
    std::unique_ptr<MainWindow> window;
};

TEST_F(Window, EveryKindOpensOnItsPageAndInTheBrowser) {
    std::set<ResourceType> kinds;
    const auto resources = window->session().library()->resources;
    for (const Resource& r : resources) {
        SCOPED_TRACE(r.path);
        kinds.insert(r.type);
        const std::string key = ijh::formats::normalise_name(r.path);
        window->open_page(PageId::Resources, QString::fromStdString(key));
        ASSERT_TRUE(idle(*window));
        EXPECT_EQ(fact(window->page(PageId::Resources), "Name"), file_name(key));
        EXPECT_FALSE(window->grab().isNull());
        window->show_resource(QString::fromStdString(key));
        ASSERT_TRUE(idle(*window));
        EXPECT_EQ(window->current(), page_for(r.type));
        EXPECT_FALSE(window->grab().isNull());
    }
    EXPECT_EQ(kinds.size(), size_t(ijh::formats::resource_type_count) - 1) << "all but archives, which hold the others";
}

TEST_F(Window, EveryPageOpensWithoutAChoice) {
    for (int i = 0; i < page_count; ++i) {
        SCOPED_TRACE(page_infos[i].title);
        window->open_page(PageId(i));
        ASSERT_TRUE(idle(*window));
        EXPECT_EQ(window->current(), PageId(i));
        EXPECT_FALSE(window->grab().isNull());
    }
}

TEST_F(Window, SearchHidesOtherFilesAndTheirFolders) {
    auto* tree = part<QTreeWidget>(*window, "resources");
    auto* search = part<QLineEdit>(*window);
    search->setText("sound/tone");
    int visible = 0;
    const auto count = [&](auto&& self, QTreeWidgetItem* item) -> void { if (item->isHidden()) return; if (!item->childCount()) ++visible; for (int i = 0; i < item->childCount(); ++i) self(self, item->child(i)); };
    for (int i = 0; i < tree->topLevelItemCount(); ++i) count(count, tree->topLevelItem(i));
    EXPECT_EQ(visible, 1);
    window->open_page(PageId::Resources, "t0.tga"); // hidden by the search
    EXPECT_TRUE(search->text().isEmpty());
    EXPECT_EQ(tree->currentItem()->text(0), "T0.TGA");
}

TEST_F(Window, ExportAsksForAFolderOutsideOfTheGame) {
    window->open_page(PageId::Resources, "t0.tga");
    ASSERT_TRUE(idle(*window));
    for (auto* b : window->page(PageId::Resources)->findChildren<QToolButton*>()) if (b->text() == "Export…") b->click();
    auto* dialog = window->findChild<QDialog*>("export_dialog");
    ASSERT_TRUE(dialog);
    auto* start = dialog->findChild<QPushButton*>("start");
    auto* folder = dialog->findChild<QLineEdit*>("folder");
    EXPECT_FALSE(start->isEnabled()) << "nothing is written without a choice";
    folder->setText(QString::fromStdString(world.game / "sub"));
    EXPECT_FALSE(start->isEnabled());
    folder->setText(QString::fromStdString(world.root / "copies"));
    ASSERT_TRUE(start->isEnabled());
    start->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return dialog->findChild<QLabel*>("problem")->text().startsWith("1 of 1"); }, 20000));
    EXPECT_EQ(slurp(world.root / "copies/T0.TGA"), slurp(world.game / "T0.TGA"));
}

TEST_F(Window, AnimationStepsAndPlaysAtTheSpeedOfTheGame) {
    std::vector<uint8_t> long_one = build::gav(16); // 8 directions of 2 frames
    put(world.game / "WALK.GAV", long_one);
    open();
    show("walk.gav");
    auto* page = window->page(PageId::Animations);
    auto* slider = page->findChild<QSlider*>();
    ASSERT_EQ(slider->maximum(), 1);
    EXPECT_EQ(part<QComboBox>(*window, "direction")->count(), 8);
    EXPECT_TRUE(fact(page, "Duration").contains("69.4 ms"));
    QTest::keyClick(page, Qt::Key_Period);
    EXPECT_EQ(slider->value(), 1);
    QTest::keyClick(page, Qt::Key_Period);
    EXPECT_EQ(slider->value(), 0) << "around the end";
    int steps = 0;
    QObject::connect(slider, &QSlider::valueChanged, slider, [&] { ++steps; });
    QElapsedTimer clock;
    clock.start();
    QTest::keyClick(page, Qt::Key_Space);
    ASSERT_TRUE(QTest::qWaitFor([&] { return steps >= 10; }, 10000));
    EXPECT_GE(clock.elapsed(), 600) << "10 steps take 694 ms";
    QTest::keyClick(page, Qt::Key_Space);
    const int stopped = steps;
    QTest::qWait(150);
    EXPECT_EQ(steps, stopped);
}

TEST_F(Window, ScriptSearchGoesThroughAllScripts) {
    show("m.x");
    auto* page = window->page(PageId::Scripts);
    auto* text = part<QPlainTextEdit>(*window, "script");
    ASSERT_TRUE(text->toPlainText().contains("NEWLEVEL"));
    auto* find = part<QLineEdit>(*window, "find");
    find->setText("newlevel");
    EXPECT_EQ(text->textCursor().selectedText(), "NEWLEVEL");
    find->setText("EXIT");
    for (auto* b : page->findChildren<QToolButton*>()) if (b->property("find_everywhere").toBool()) b->click();
    ASSERT_TRUE(idle(*window));
    QTreeWidget* hits = nullptr;
    for (auto* t : page->findChildren<QTreeWidget*>()) if (t->accessibleName() == "Matches in all scripts") hits = t;
    ASSERT_TRUE(hits);
    QTreeWidgetItem* in_p = nullptr;
    for (int i = 0; i < hits->topLevelItemCount(); ++i) if (hits->topLevelItem(i)->text(0) == "p.x") in_p = hits->topLevelItem(i)->child(0);
    ASSERT_TRUE(in_p);
    emit hits->itemActivated(in_p, 0);
    ASSERT_TRUE(idle(*window));
    EXPECT_TRUE(text->textCursor().selectedText().contains("EXIT"));
}

TEST_F(Window, ClickOnTheMapShowsWhatIsThere) {
    show("levels/one/test/level.txt");
    auto* page = window->page(PageId::Levels);
    auto* view = page->findChild<LevelView*>();
    ASSERT_TRUE(view->scene());
    view->set_layer(Layer::Solid, true);
    view->set_layer(Layer::Doors, false);
    // Upper side of the square 10,20 to 30,40 at height 50 lies above the map; its front reaches down to y 35 at height 5.
    QTest::mouseClick(view, Qt::LeftButton, {}, view->to_view({20, 10}).toPoint());
    EXPECT_EQ(view->selected().kind, Pick::Kind::Area);
    EXPECT_EQ(fact(page, "Heights"), "5 to 50");
    EXPECT_EQ(fact(page, "Pixel"), "20, 10");
}

TEST_F(Window, SavedGameShowsItsVariablesByName) {
    show("save/00000/save.sav");
    auto* page = window->page(PageId::Saves);
    EXPECT_EQ(fact(page, "Health"), "77");
    EXPECT_TRUE(fact(page, "Problem").contains("not found")) << "its level is not in this folder";
    show("save/00000/00101.lvl");
    EXPECT_TRUE(page->findChild<LevelView*>()->scene()) << "found by the number of the level";
    bool named = false;
    for (auto* t : page->findChildren<QTreeWidget*>()) for (int i = 0; i < t->topLevelItemCount(); ++i) named |= t->topLevelItem(i)->text(0) == "G1  HeroName";
    EXPECT_TRUE(named);
}

TEST_F(Window, EnlargedPictureFollowsTheChosenFactor) {
    window->open_page(PageId::Enhancement, "t0.tga");
    ASSERT_TRUE(idle(*window));
    auto* page = window->page(PageId::Enhancement);
    EXPECT_EQ(fact(page, "Treated as"), "Background");
    for (int factor = 2; factor <= 4; ++factor) for (int algorithm = 0; algorithm < 4; ++algorithm) {
        part<QComboBox>(*window, "factor")->setCurrentIndex(factor - 2);
        part<QComboBox>(*window, "algorithm")->setCurrentIndex(algorithm);
        ASSERT_TRUE(idle(*window));
        QString size;
        auto* facts = page->findChild<FactView*>();
        for (int i = 0; i < facts->topLevelItemCount(); ++i) if (facts->topLevelItem(i)->text(0) == "Pixels") size = facts->topLevelItem(i)->text(1);
        EXPECT_EQ(size, QString("%1 x %2").arg(64 * factor).arg(40 * factor));
    }
}

TEST_F(Window, OtherFolderReplacesEverything) {
    show("t0.tga");
    window->session().open(world.root / "nothing here");
    ASSERT_TRUE(idle(*window));
    EXPECT_FALSE(window->session().library());
    EXPECT_FALSE(window->session().error().isEmpty());
    EXPECT_TRUE(window->findChild<QPushButton*>("choose")->isVisible());
    World other;
    window->session().open(other.game);
    ASSERT_TRUE(idle(*window));
    EXPECT_EQ(window->current(), PageId::Pictures);
    EXPECT_TRUE(part<ImageView>(*window)->isVisible());
}

TEST_F(Window, ChangeOfThemeKeepsTheChosenFile) {
    for (const char* name : {"m.gav", "sound/tone.wav", "levels/one/test/level.txt"}) {
        show(name);
        const PageId page = window->current();
        const QString before = window->page(page)->shown();
        ASSERT_FALSE(before.isEmpty());
        window->set_theme("dark");
        ASSERT_TRUE(idle(*window));
        EXPECT_EQ(window->current(), page);
        EXPECT_EQ(window->page(page)->shown(), before);
        window->set_theme("light");
        ASSERT_TRUE(idle(*window));
    }
}

TEST_F(Window, ClosingWhileFilesAreReadIsSafe) {
    for (int i = 0; i < page_count; ++i) window->open_page(PageId(i));
    window.reset();
}
} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("SDL_AUDIODRIVER", "dummy");
    testing::InitGoogleTest(&argc, argv);
    QApplication app(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    return RUN_ALL_TESTS();
}
