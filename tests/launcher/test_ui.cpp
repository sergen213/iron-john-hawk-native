#include <QApplication>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSlider>
#include <QTableWidget>
#include <QTest>
#include <SDL3/SDL.h>
#include <fcntl.h>
#include <sys/file.h>
#include <gtest/gtest.h>
#include "fixture.h"
#include "input/actions.h"
#include "launcher/diagnostics.h"
#include "launcher/import_wizard.h"
#include "launcher/main_window.h"
#include "launcher/texts.h"
#include "launcher/file_picker.h"
#include "launcher/keys.h"
#include "launcher/saves.h"

using namespace ijh;
using namespace ijh::launcher;
using namespace ijh::launcher::test;
using installer::Error;

namespace {
constexpr int kPatience = 120'000; // ms; only a hang takes that long, however busy the machine is
template <class F> bool wait_for(F f) { return QTest::qWaitFor(f, kPatience); }
// Looks of the controller's timer, which is as fast as this one and runs in the same thread.
void wait_polls(int n = 4) {
    QTimer timer;
    int seen = 0;
    QObject::connect(&timer, &QTimer::timeout, [&] { ++seen; });
    timer.start(16);
    EXPECT_TRUE(wait_for([&] { return seen >= n; }));
}
struct Ui : testing::Test {
    World world;
    std::unique_ptr<MainWindow> window;
    void SetUp() override {
        Settings s;
        s.launcher_language = "en";
        s.launcher_theme = "light";
        s.save(world.paths.config_file());
        world.installer.info = FakeInstaller::good_disc();
        script(world.binary, "exit 0\n");
    }
    MainWindow& open() {
        window = std::make_unique<MainWindow>(world.services());
        window->show();
        return *window;
    }
    void edit_config(auto&& f) { auto s = saved(); f(s); s.save(world.paths.config_file()); }
    Settings saved() const { return Settings::load(world.paths.config_file()); }
    template <class T = QWidget> T* find(const char* name) const {
        auto* w = window->centralWidget()->findChild<T*>(name);
        EXPECT_TRUE(w) << name;
        return w;
    }
    void click(const char* name) { QTest::mouseClick(find<QAbstractButton>(name), Qt::LeftButton); }
    bool on_step(ImportWizard::Step step) { return wait_for([&] { return window->wizard() && window->wizard()->step() == step && !window->context().busy(); }); }
    bool idle() { return wait_for([&] { return !window->context().busy(); }); }
    // Text of the message strips that can be seen.
    QString banners() const {
        QString out;
        for (auto* b : window->centralWidget()->findChildren<QFrame*>("banner"))
            if (b->isVisible()) for (auto* l : b->findChildren<QLabel*>()) out += l->accessibleName();
        return out;
    }
};
} // namespace

// ---- which screen opens ----
TEST_F(Ui, ValidInstallationOpensTheLauncherNotTheWizard) {
    const auto dir = world.install();
    edit_config([&](Settings& s) { s.game_dir = dir; });
    open();
    EXPECT_FALSE(window->wizard());
    EXPECT_EQ(window->page(), PlayPage);
    EXPECT_TRUE(find<QPushButton>("play")->isEnabled());
    EXPECT_EQ(find<QPushButton>("play")->text(), "Play");
}
TEST_F(Ui, NothingInstalledOpensTheWizard) {
    open();
    ASSERT_TRUE(window->wizard());
    EXPECT_EQ(window->wizard()->step(), ImportWizard::Source);
    click("skip"); // still usable without the game
    EXPECT_FALSE(window->wizard());
    EXPECT_EQ(find<QPushButton>("play")->text(), "Import the game");
    click("play");
    EXPECT_TRUE(window->wizard());
}
TEST_F(Ui, EarlierImportIsFoundWithoutConfiguration) {
    const auto dir = world.install();
    open();
    EXPECT_FALSE(window->wizard());
    window->context().settings.flush();
    EXPECT_EQ(saved().game_dir, dir);
}
TEST_F(Ui, MissingFolderFallsBackToAnotherImport) {
    const auto dir = world.install();
    edit_config([&](Settings& s) { s.game_dir = world.temp.path / "unplugged"; });
    open();
    EXPECT_FALSE(window->wizard());
    EXPECT_EQ(window->context().settings.get().game_dir, dir);
}
TEST_F(Ui, CopyInAPrefixIsUsedWithoutTheWizard) {
    world.installer.external = {FakeInstaller::at(world.temp.path / "prefix/IronJohn", false)};
    open();
    EXPECT_FALSE(window->wizard());
    EXPECT_EQ(window->context().settings.get().game_dir, world.installer.external[0].game_dir);
}
TEST_F(Ui, DamagedInstallationOpensTheInstallationPage) {
    const auto dir = world.install();
    world.installer.damaged = {dir};
    world.install("other-copy"); // a damaged choice is reported, never swapped silently
    edit_config([&](Settings& s) { s.game_dir = dir; });
    open();
    EXPECT_FALSE(window->wizard());
    EXPECT_EQ(window->page(), InstallationPage);
    EXPECT_TRUE(banners().contains("Objects.gob")) << banners().toStdString();
    window->play();
    EXPECT_FALSE(window->game().running());
}

TEST_F(Ui, MissingFileOfAnImportSuggestsRepair) {
    const auto dir = world.install();
    world.installer.damaged = {dir};
    open(); // not configured: found as an earlier import, and still no wizard
    EXPECT_FALSE(window->wizard());
    EXPECT_EQ(window->page(), InstallationPage);
    EXPECT_TRUE(banners().contains("LEVEL.GOB: missing")) << banners().toStdString();
    EXPECT_TRUE(banners().contains("Repair"));
    EXPECT_FALSE(banners().contains("not supported"));
    EXPECT_TRUE(find("repair")->isEnabled());

    window->open_wizard(); // importing again leads to the same answer
    window->wizard()->use_in_place(dir);
    ASSERT_TRUE(on_step(ImportWizard::Finished));
    EXPECT_EQ(find<QLabel>("result_title")->text(), error_headline(Error::InvalidData));
}
TEST_F(Ui, ChangedProgramDoesNotStopTheGame) {
    const auto dir = world.install();
    world.installer.modified = {dir};
    edit_config([&](Settings& s) { s.game_dir = dir; });
    open();
    EXPECT_EQ(window->page(), PlayPage);
    EXPECT_TRUE(window->context().ready());
    EXPECT_EQ(window->context().state.condition(), Condition::Good);
    EXPECT_EQ(find<QPushButton>("play")->text(), "Play");
}
TEST_F(Ui, ForeignDataAreExplainedAndNotStarted) {
    const auto dir = world.temp.path / "C/Other";
    world.installer.known = {FakeInstaller::at(dir, false)};
    world.installer.foreign = {dir};
    edit_config([&](Settings& s) { s.game_dir = dir; });
    open();
    EXPECT_EQ(window->page(), InstallationPage);
    EXPECT_EQ(window->context().state.condition(), Condition::Unsupported);
    EXPECT_TRUE(banners().contains("not those of the 1998 disc")) << banners().toStdString();
    window->play();
    EXPECT_FALSE(window->game().running());
}
TEST_F(Ui, MissingOptionalPartsAreShownAndDoNotStopTheGame) {
    const auto dir = world.install();
    world.installer.lacks[dir] = {FakeInstaller::music()};
    open();
    EXPECT_EQ(window->page(), PlayPage);
    EXPECT_EQ(find<QPushButton>("play")->text(), "Play");
    EXPECT_TRUE(find<QLabel>("play_state")->text().contains("Music"));
    window->open_page(InstallationPage);
    EXPECT_TRUE(banners().contains("not complete")) << banners().toStdString();
    EXPECT_TRUE(find("complete")->isVisible());
    EXPECT_FALSE(banners().contains("in order"));
    click("verify");
    ASSERT_TRUE(idle());
    EXPECT_FALSE(banners().contains("in order"));
}

// ---- import wizard ----
TEST_F(Ui, ImportEndsWithPlay) {
    open();
    window->wizard()->open_media("/tmp/disc.cue");
    ASSERT_TRUE(on_step(ImportWizard::Check));
    EXPECT_TRUE(find<QPushButton>("import")->isEnabled());
    EXPECT_FALSE(find("in_place")->isVisible());
    world.installer.hold = true;
    click("import");
    ASSERT_TRUE(wait_for([&] { return world.installer.import_running.load(); }));
    EXPECT_EQ(window->wizard()->step(), ImportWizard::Working);
    world.installer.hold = false;
    ASSERT_TRUE(on_step(ImportWizard::Finished));
    EXPECT_EQ(world.installer.request.media, "/tmp/disc.cue");
    EXPECT_EQ(saved().game_dir, world.paths.installs() / "ij980826");
    EXPECT_TRUE(find("play")->isVisible());

    script(world.binary, "echo \"$@\" > '" + (world.temp.path / "arguments").string() + "'\n");
    QSignalSpy stopped(&window->game(), &GameRunner::stopped);
    click("play");
    ASSERT_TRUE(stopped.wait(kPatience));
    EXPECT_EQ(slurp(world.temp.path / "arguments"), "--skip-launcher\n");
    EXPECT_FALSE(window->wizard());
}
TEST_F(Ui, CancelledImportInstallsNothing) {
    open();
    window->wizard()->open_media("/tmp/disc.cue");
    ASSERT_TRUE(on_step(ImportWizard::Check));
    world.installer.hold = true;
    click("import");
    ASSERT_TRUE(wait_for([&] { return world.installer.import_running.load(); }));
    click("cancel");
    ASSERT_TRUE(on_step(ImportWizard::Check));
    EXPECT_TRUE(world.installer.saw_cancel);
    EXPECT_TRUE(saved().game_dir.empty());
    EXPECT_TRUE(find("import")->isEnabled()); // can be started again
}
TEST_F(Ui, FailedImportExplainsAndOffersRetry) {
    world.installer.import_error = Error::ExtractFailed;
    open();
    window->wizard()->open_media("/tmp/disc.cue");
    ASSERT_TRUE(on_step(ImportWizard::Check));
    click("import");
    ASSERT_TRUE(on_step(ImportWizard::Finished));
    EXPECT_EQ(find<QLabel>("result_title")->text(), error_headline(Error::ExtractFailed));
    EXPECT_FALSE(find("play")->isVisible());
    EXPECT_TRUE(saved().game_dir.empty());
    world.installer.import_error = Error::None;
    click("retry");
    ASSERT_TRUE(on_step(ImportWizard::Check));
}
TEST_F(Ui, UnusableMediaCannotBeImported) {
    open();
    auto* wizard = window->wizard();
    for (const auto code : {Error::UnknownMedia, Error::NotIronJohn, Error::InvalidData, Error::Io}) {
        world.installer.info.code = code;
        wizard->open_media("/tmp/other.iso");
        ASSERT_TRUE(idle());
        EXPECT_EQ(wizard->step(), ImportWizard::Source);
        EXPECT_TRUE(banners().contains(error_headline(code)));
    }

    world.installer.info = FakeInstaller::good_disc();
    world.installer.info.missing_companions = {"Track 03.bin"};
    world.installer.info.code = Error::MissingCompanion;
    wizard->open_media("/tmp/disc.cue");
    ASSERT_TRUE(on_step(ImportWizard::Check));
    EXPECT_FALSE(find("import")->isEnabled());
    EXPECT_TRUE(banners().contains("Track 03.bin"));

    world.installer.info = FakeInstaller::good_disc();
    world.installer.info.required_bytes = uint64_t(1) << 60;
    click("back");
    wizard->open_media("/tmp/disc.cue");
    ASSERT_TRUE(on_step(ImportWizard::Check));
    EXPECT_FALSE(find("import")->isEnabled());

    world.installer.info = FakeInstaller::good_disc();
    world.installer.info.kind = installer::MediaKind::MusicFolder;
    click("back");
    wizard->open_media("/tmp/music");
    ASSERT_TRUE(idle());
    EXPECT_EQ(wizard->step(), ImportWizard::Source);
    EXPECT_TRUE(banners().contains("only music"));
}
TEST_F(Ui, IncompleteImportSaysSoAndCanBeCompleted) {
    world.installer.import_lacks = {FakeInstaller::music()};
    open();
    window->wizard()->open_media("/tmp/disc.iso");
    ASSERT_TRUE(on_step(ImportWizard::Check));
    click("import");
    ASSERT_TRUE(on_step(ImportWizard::Finished));
    EXPECT_NE(find<QLabel>("result_title")->text(), "Your game is ready");
    EXPECT_TRUE(find("play")->isVisible());
    ASSERT_TRUE(find("complete")->isVisible());

    window->wizard()->complete_with("/tmp/wrong.cue");
    ASSERT_TRUE(on_step(ImportWizard::Finished));
    EXPECT_EQ(find<QLabel>("result_title")->text(), error_headline(Error::Incompatible));
    EXPECT_TRUE(find("play")->isVisible()); // the installation is as good as before

    window->wizard()->complete_with("/tmp/disc.cue");
    ASSERT_TRUE(on_step(ImportWizard::Finished));
    EXPECT_EQ(find<QLabel>("result_title")->text(), "Your game is ready");
    EXPECT_FALSE(find("complete")->isVisible());
}
TEST_F(Ui, CopyWithoutALevelCanBePlayed) {
    world.installer.info.missing = world.installer.import_lacks = {{installer::Resource::Levels, {"levels/2Cliff/CLIFF.GOB"}, true, false}};
    open();
    window->wizard()->open_media("/tmp/rip.zip");
    ASSERT_TRUE(on_step(ImportWizard::Check));
    EXPECT_TRUE(banners().contains("parts are missing")) << banners().toStdString();
    click("import");
    ASSERT_TRUE(on_step(ImportWizard::Finished));
    EXPECT_TRUE(find<QLabel>("result_title")->text().contains("parts are missing"));
    EXPECT_TRUE(find("play")->isVisible());
    EXPECT_TRUE(find("complete")->isVisible());
    EXPECT_TRUE(window->context().ready());
}
TEST_F(Ui, CopyWithoutNeededFilesIsNotReady) {
    world.installer.info.missing = world.installer.import_lacks = {{installer::Resource::GameData, {"SCRIPT.GOB"}, true, false}};
    open();
    window->wizard()->open_media("/tmp/rip.zip");
    ASSERT_TRUE(on_step(ImportWizard::Check));
    EXPECT_TRUE(banners().contains("parts are missing")) << banners().toStdString();
    window->wizard()->add_supplement("/tmp/music.cue");
    ASSERT_TRUE(idle());
    click("import");
    ASSERT_TRUE(on_step(ImportWizard::Finished));
    EXPECT_EQ(world.installer.request.supplements, std::vector<fs::path>{"/tmp/music.cue"});
    EXPECT_FALSE(find("play")->isVisible());
    EXPECT_FALSE(window->context().ready());
    EXPECT_EQ(window->context().state.condition(), Condition::Incomplete);
}
TEST_F(Ui, ImportingTwiceOffersToReplace) {
    world.installer.import_error = Error::AlreadyImported;
    open();
    window->wizard()->open_media("/tmp/disc.cue");
    ASSERT_TRUE(on_step(ImportWizard::Check));
    click("import");
    ASSERT_TRUE(on_step(ImportWizard::Finished));
    EXPECT_FALSE(world.installer.request.replace);
    EXPECT_TRUE(find("play")->isVisible());
    click("again");
    ASSERT_TRUE(on_step(ImportWizard::Finished));
    EXPECT_TRUE(world.installer.request.replace);
    EXPECT_FALSE(find("again")->isVisible());
}
TEST_F(Ui, GameFolderCanBeUsedInPlace) {
    const fs::path dir = world.temp.path / "C/IronJohn";
    fs::create_directories(dir);
    world.installer.info.kind = installer::MediaKind::GameFolder;
    open();
    window->wizard()->open_media(dir);
    ASSERT_TRUE(on_step(ImportWizard::Check));
    click("in_place");
    ASSERT_TRUE(on_step(ImportWizard::Finished));
    EXPECT_EQ(saved().game_dir, dir);
    window->open_page(InstallationPage);
    EXPECT_FALSE(find("repair")->isEnabled()); // never written to
}
TEST_F(Ui, DroppedCueSheetWinsOverItsTracks) {
    open();
    window->wizard()->open_paths({"/tmp/Track 01.bin", "/tmp/DISC.CUE", "/tmp/Track 02.bin"});
    ASSERT_TRUE(on_step(ImportWizard::Check));
    click("import");
    ASSERT_TRUE(on_step(ImportWizard::Finished));
    EXPECT_EQ(world.installer.request.media, "/tmp/DISC.CUE");
}
TEST_F(Ui, SearchAndDriveResultsLeadOn) {
    open();
    click("choose_disc");
    ASSERT_TRUE(idle());
    auto* box = window->findChild<QMessageBox*>("problem");
    ASSERT_TRUE(box);
    delete box;
    world.installer.discs = {FakeInstaller::good_disc()};
    world.installer.discs[0].path = "/dev/sr0";
    click("choose_disc");
    ASSERT_TRUE(on_step(ImportWizard::Check));
    click("back");
    world.installer.external = {FakeInstaller::at(world.temp.path / "prefix/IronJohn", false)};
    click("search");
    ASSERT_TRUE(idle());
    click("found");
    ASSERT_TRUE(on_step(ImportWizard::Finished));
    EXPECT_EQ(saved().game_dir, world.installer.external[0].game_dir);
}
TEST_F(Ui, ChosenDestinationReachesTheInstaller) {
    open();
    window->wizard()->open_media("/tmp/disc.cue");
    ASSERT_TRUE(on_step(ImportWizard::Check));
    find<QLineEdit>("destination")->setText("relative");
    EXPECT_FALSE(find("import")->isEnabled());
    const fs::path target = world.temp.path / "Büyük Disk";
    find<QLineEdit>("destination")->setText(qs(target));
    click("import");
    ASSERT_TRUE(on_step(ImportWizard::Finished));
    EXPECT_EQ(world.installer.request.destination_root, target);
}
TEST_F(Ui, ClosingDuringAnImportAsksFirst) {
    open();
    window->wizard()->open_media("/tmp/disc.cue");
    ASSERT_TRUE(on_step(ImportWizard::Check));
    world.installer.hold = true;
    click("import");
    ASSERT_TRUE(wait_for([&] { return world.installer.import_running.load(); }));
    window->close();
    EXPECT_TRUE(window->isVisible());
    auto* question = window->findChild<QMessageBox*>("question");
    ASSERT_TRUE(question);
    for (auto* b : question->buttons()) if (question->buttonRole(b) == QMessageBox::AcceptRole) b->click();
    ASSERT_TRUE(wait_for([&] { return !window->isVisible(); }));
    EXPECT_TRUE(world.installer.saw_cancel);
}

// ---- settings ----
TEST_F(Ui, OpeningEveryPageKeepsUnusualSettings) {
    edit_config([&](Settings& s) {
        s.game_dir = world.install();
        s.width = 1234; s.height = 777; s.fps_limit = 75; s.background_fps = 7; s.display = 5; s.audio_device = "Gone";
        s.mouse_sensitivity = 5.5; s.gamma = 1.03; s.stick_curve = 3.3; s.stick_dead_zone = 13; s.autosaves = 7; s.shadow_softness = 33; s.log_level = "off";
        s.keys = {{"jump", "J"}, {"unknown action", "K"}};
    });
    std::ofstream(world.paths.config_file(), std::ios::app) << "[future]\noption = 1\n";
    open();
    for (int i = 0; i < PageCount; ++i) window->open_page(PageId(i));
    window->context().settings.change([](Settings& s) { s.vsync = false; });
    window->context().settings.flush();
    const auto after = saved();
    EXPECT_FALSE(after.vsync);
    EXPECT_EQ(std::tie(after.width, after.height, after.fps_limit, after.background_fps, after.display, after.audio_device), std::make_tuple(1234, 777, 75, 7, 5, std::string("Gone")));
    EXPECT_EQ(std::tie(after.mouse_sensitivity, after.gamma, after.stick_curve, after.stick_dead_zone, after.autosaves, after.shadow_softness, after.log_level),
              std::make_tuple(5.5, 1.03, 3.3, 13, 7, 33, std::string("off")));
    EXPECT_EQ(after.keys, (std::map<std::string, std::string>{{"jump", "J"}, {"unknown action", "K"}}));
    IniFile ini;
    ini.load(world.paths.config_file());
    EXPECT_EQ(ini.get("future.option"), "1");
}
TEST_F(Ui, EveryPresetCanBeChosenAndEdited) {
    world.install();
    open();
    for (const char* name : {"ultra", "medium", "steam_deck", "low", "high", "classic"}) {
        click(name);
        click(name); // a second click keeps it
        for (const char* other : {"classic", "low", "medium", "high", "ultra", "steam_deck"})
            EXPECT_EQ(find<QAbstractButton>(other)->isChecked(), std::string(other) == name) << name << ' ' << other;
    }
    EXPECT_FALSE(window->context().settings.get().enhanced);
    click("high");
    window->context().settings.change([](Settings& s) { s.contact_shadows += 10; });
    EXPECT_FALSE(find<QAbstractButton>("high")->isChecked());
    EXPECT_FALSE(window->context().settings.preset());
    EXPECT_TRUE(window->context().settings.get().enhanced);
}
TEST_F(Ui, GraphicsControlsNeedTheMasterSwitch) {
    world.install();
    open();
    window->context().settings.apply(Settings::Preset::Classic);
    window->open_page(GraphicsPage);
    const char* controls[] = {"background_upscaler", "sprite_upscaler", "upscale_factor", "smooth_edges", "smooth_motion", "camera", "camera_smoothing", "lighting", "shadows", "shadow_opacity", "shadow_softness", "contact_shadows"};
    for (const char* name : controls) EXPECT_FALSE(find(name)->isEnabled()) << name;
    click("enhanced");
    for (const char* name : controls) EXPECT_TRUE(find(name)->isEnabled()) << name;
    window->context().settings.change([](Settings& s) { s.shadows = Shadows::Original; });
    EXPECT_FALSE(find("shadow_softness")->isEnabled());
    EXPECT_TRUE(find("contact_shadows")->isEnabled());
}
TEST_F(Ui, ControlsWorkFromTheKeyboard) {
    world.install();
    open();
    ASSERT_TRUE(QTest::qWaitForWindowActive(window.get(), kPatience));
    QTest::keyClick(window.get(), Qt::Key_6, Qt::ControlModifier);
    ASSERT_EQ(window->page(), SoundPage);
    auto* slider = find<QSlider>("master_volume_slider");
    slider->setFocus();
    QTest::keyClick(slider, Qt::Key_Left);
    QTest::keyClick(window.get(), Qt::Key_0, Qt::ControlModifier);
    ASSERT_EQ(window->page(), DiagnosticsPage);
    window->open_page(PlayPage);
    QTest::keyClick(find("skip_launcher"), Qt::Key_Space);
    window->context().settings.flush();
    EXPECT_EQ(saved().master_volume, 95);
    EXPECT_TRUE(saved().skip_launcher);
}

// ---- key bindings ----
TEST_F(Ui, KeysCanBeChangedAddedAndRestored) {
    world.install();
    open();
    window->open_page(ControlsPage);
    const auto dialog = [&] {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        click("key_jump");
        auto* d = window->findChild<QDialog*>("bind_dialog");
        EXPECT_TRUE(d);
        return d;
    };
    const auto keys = [&] { return window->context().settings.get().keys; };
    EXPECT_TRUE(find<QPushButton>("key_jump")->accessibleName().endsWith(": Space, Page up")); // the button may shorten it
    QTest::keyClick(dialog(), Qt::Key_J);
    EXPECT_EQ(keys(), (std::map<std::string, std::string>{{"jump", "J"}}));
    auto* d = dialog();
    d->findChild<QAbstractButton*>("keep")->click();
    QTest::keyClick(d, Qt::Key_Tab); // a key like any other here
    EXPECT_EQ(keys().at("jump"), "J|Tab");
    QTest::keyClick(dialog(), Qt::Key_Escape);
    EXPECT_EQ(keys().at("jump"), "J|Tab");
    dialog()->findChild<QAbstractButton*>("nothing")->click();
    EXPECT_EQ(keys().at("jump"), "");
    EXPECT_EQ(find<QPushButton>("key_jump")->text(), "–");
    dialog()->findChild<QAbstractButton*>("original")->click();
    EXPECT_TRUE(keys().empty());
    QTest::mouseClick(dialog()->findChild<QWidget*>("mouse_field"), Qt::RightButton); // also "Walk forward"
    EXPECT_EQ(keys().at("jump"), "Mouse Right");
    bool told = false;
    for (auto* l : window->centralWidget()->findChildren<QLabel*>("hint")) told |= l->text().contains("also used for: Walk forward");
    EXPECT_TRUE(told);
    click("reset_bindings");
    EXPECT_TRUE(keys().empty());
}
TEST_F(Ui, EveryActionIsTranslatedAndEveryDefaultHasALabel) {
    world.install();
    open();
    for (const char* language : {"de", "tr"}) {
        apply_language(language);
        for (const auto& a : input::actions()) EXPECT_NE(action_label(a.label), a.label) << language;
    }
    apply_language("en");
    for (const auto& a : input::actions())
        for (const auto& b : a.default_buttons) EXPECT_NE(button_label(b).toStdString(), b);
}
TEST(Keys, TwinsAreToldApartByTheirPosition) {
    const auto name = [](int linux_code, int qt_key) { return sdl_key_name(QKeyEvent(QEvent::KeyPress, qt_key, Qt::NoModifier, quint32(linux_code + 8), 0, 0)); };
    EXPECT_EQ(name(29, Qt::Key_Control), "Left Ctrl");
    EXPECT_EQ(name(97, Qt::Key_Control), "Right Ctrl");
    EXPECT_EQ(name(72, Qt::Key_Up), "Keypad 8"); // without number lock
    EXPECT_EQ(name(103, Qt::Key_Up), "Up");
    EXPECT_EQ(name(21, Qt::Key_Z), "Y"); // German keyboard: the game counts by position
    EXPECT_EQ(name(44, Qt::Key_Y), "Z");
    EXPECT_EQ(name(59, Qt::Key_F1), "F1");
    for (int code = 1; code < 112; ++code)
        if (const QString known = name(code, 0); !known.isEmpty()) { EXPECT_TRUE(input::valid_name(known.toStdString(), false)) << known.toStdString(); }
}
TEST_F(Ui, LauncherLanguageChangesAtOnce) {
    world.install();
    open();
    const QString english = page_info(SavesPage).name;
    for (const char* language : {"de", "tr"}) {
        window->context().settings.change([&](Settings& s) { s.launcher_language = language; });
        ASSERT_TRUE(wait_for([&] { return page_info(SavesPage).name != english; }));
        window->context().settings.flush();
        EXPECT_EQ(saved().launcher_language, language);
        window->context().settings.change([](Settings& s) { s.launcher_language = "en"; });
        ASSERT_TRUE(wait_for([&] { return page_info(SavesPage).name == english; }));
    }
}

TEST_F(Ui, SizeOfTheLauncherIsStoredAndUnusualOnesStay) {
    world.install();
    edit_config([](Settings& s) { s.launcher_scale = 110; });
    open();
    const auto entry = [&](int percent) -> QAction* {
        for (auto* a : window->centralWidget()->findChild<QMenu*>("sizes")->actions()) if (a->isCheckable() && a->data().toInt() == percent) return a;
        return nullptr;
    };
    ASSERT_TRUE(entry(110));
    EXPECT_TRUE(entry(110)->isChecked());
    entry(150)->trigger();
    window->context().settings.flush();
    EXPECT_EQ(saved().launcher_scale, 150);
}
TEST_F(Ui, ResolutionBelongsToWindowedMode) {
    world.install();
    open();
    window->open_page(DisplayPage);
    for (const auto& [mode, enabled] : {std::pair{WindowMode::Fullscreen, false}, {WindowMode::Windowed, true}, {WindowMode::Borderless, false}}) {
        window->context().settings.change([&](Settings& s) { s.window_mode = mode; });
        EXPECT_EQ(find("resolution")->isEnabled(), enabled);
    }
}

// ---- saves ----
struct Saves : testing::Test {
    TempDir temp;
    fs::path own = temp.path / "saves", game = temp.path / "game", backups = temp.path / "backups";
    std::string text(const saves::Slot& s) { return std::to_string(s.number) + s.name + (s.own ? "" : "*"); }
    std::vector<std::string> shown() { std::vector<std::string> out; for (const auto& s : saves::list(own, game)) out.push_back(text(s)); return out; }
    using Names = std::vector<std::string>;
};
TEST_F(Saves, ListShowsWhatTheGameShows) {
    EXPECT_TRUE(shown().empty());
    put_slot(game, 0, "disc");
    put_slot(game, 1, "disc");
    put_slot(own, 1, "mine", 3);
    put(own / "SAVE/00007/SAVE.SAV", saved_game()); // the game has six places
    put(own / "SAVE/00002/SAVE.SAV", saved_game().substr(0, 14000));
    const auto all = saves::list(own, game);
    ASSERT_EQ(all.size(), 3u);
    EXPECT_EQ(text(all[0]), "0disc*");
    EXPECT_EQ(text(all[1]), "1mine");
    EXPECT_EQ(all[1].levels, 3);
    EXPECT_EQ(all[1].level, "Level");
    EXPECT_FALSE(all[2].problem.empty());
    EXPECT_EQ(saves::newest(all), &all[1]); // neither the disc's nor the damaged one
}
TEST_F(Saves, ImportUsesFreePlacesFirst) {
    const fs::path other = temp.path / "other";
    put_slot(own, 0, "mine");
    put_slot(other, 0, "a");
    put_slot(other, 3, "b");
    put(other / "SAVE/00004/SAVE.SAV", "damaged");
    put(other / "SAVE/00003/00101.LVL.bak", "not a level");
    ASSERT_TRUE(saves::fits(other, own));
    const auto r = saves::import(other / "SAVE", own, backups, false);
    ASSERT_TRUE(r) << r.error;
    EXPECT_EQ(r.copied, 2);
    EXPECT_EQ(r.damaged, std::vector<int>{4});
    EXPECT_EQ(shown(), (Names{"0mine", "1a", "3b"}));
    EXPECT_FALSE(fs::exists(own / "SAVE/00003/00101.LVL.bak"));
    EXPECT_EQ(slurp(other / "SAVE/00004/SAVE.SAV"), "damaged");
    ASSERT_EQ(saves::list_backups(backups).size(), 1u);
    EXPECT_TRUE(saves::list_backups(backups)[0].automatic);
}
TEST_F(Saves, FullSlotsAreReplacedOnlyOnRequest) {
    const fs::path other = temp.path / "other";
    for (int i = 0; i < 5; ++i) put_slot(own, i, "mine", 3);
    put_slot(other, 1, "a", 1);
    put_slot(other, 2, "b", 1);
    EXPECT_FALSE(saves::fits(other, own));
    EXPECT_FALSE(saves::import(other, own, backups, false));
    EXPECT_EQ(shown(), (Names{"0mine", "1mine", "2mine", "3mine", "4mine"}));
    const auto r = saves::import(other, own, backups, true);
    ASSERT_TRUE(r) << r.error;
    EXPECT_EQ(shown(), (Names{"0mine", "1a", "2b", "3mine", "4mine"}));
    EXPECT_FALSE(fs::exists(own / "SAVE/00001/00102.LVL")); // no level of the old save stays behind
    ASSERT_TRUE(saves::restore(r.backup, own, backups));
    EXPECT_EQ(shown(), (Names{"0mine", "1mine", "2mine", "3mine", "4mine"}));
}
TEST_F(Saves, RestoreGoesBackExactly) {
    put_slot(own, 0, "first");
    const auto kept = saves::backup(own, backups);
    ASSERT_TRUE(kept) << kept.error;
    put_slot(own, 0, "second");
    put_slot(own, 5, "later");
    const auto r = saves::restore(kept.backup, own, backups);
    ASSERT_TRUE(r) << r.error;
    EXPECT_EQ(shown(), Names{"0first"});
    EXPECT_EQ(saves::list_backups(backups).size(), 2u); // the saves from before the restore are kept
    ASSERT_TRUE(saves::restore(r.backup, own, backups));
    EXPECT_EQ(shown(), (Names{"0second", "5later"}));
}
TEST_F(Saves, AutomaticSavesAreListedButLeftAlone) {
    put_slot(own, 0, "mine");
    put(own / "SAVE/00100/SAVE.SAV", saved_game("old"));
    put(own / "SAVE/00101/SAVE.SAV", saved_game("new"));
    put(own / "SAVE/00120/SAVE.SAV", saved_game("unknown"));
    const auto hour = std::chrono::hours(1);
    fs::last_write_time(own / "SAVE/00000/SAVE.SAV", fs::file_time_type::clock::now() - 3 * hour);
    fs::last_write_time(own / "SAVE/00100/SAVE.SAV", fs::file_time_type::clock::now() - 2 * hour);
    EXPECT_EQ(shown(), (Names{"0mine", "101new", "100old"}));
    EXPECT_EQ(saves::newest(saves::list(own, game))->number, 101);
    const auto kept = saves::backup(own, backups);
    ASSERT_TRUE(kept);
    EXPECT_EQ(kept.copied, 1);
    ASSERT_TRUE(saves::restore(kept.backup, own, backups));
    EXPECT_EQ(shown(), (Names{"0mine", "101new", "100old"}));
}
TEST_F(Saves, NothingHappensWhileTheGameRuns) {
    put_slot(own, 0, "mine");
    const int lock = ::open((own / ".lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644); // as src/app/main.cpp does
    ASSERT_EQ(::flock(lock, LOCK_EX | LOCK_NB), 0);
    EXPECT_TRUE(saves::backup(own, backups).game_running);
    ::close(lock);
    EXPECT_TRUE(saves::backup(own, backups));
}
TEST_F(Ui, SavesPageBacksUpAndRestores) {
    world.install();
    put_slot(world.paths.saves(), 2, "First");
    open();
    window->open_page(SavesPage);
    const auto rows = [&] {
        QString out;
        for (auto* row : window->centralWidget()->findChildren<QWidget*>("slot")) for (auto* l : row->findChildren<QLabel*>("rowtitle")) out += l->text();
        return out;
    };
    EXPECT_EQ(rows(), "3.  First");
    click("backup");
    ASSERT_TRUE(idle());
    put_slot(world.paths.saves(), 2, "Second");
    auto* backups = find<QListWidget>("backups");
    ASSERT_EQ(backups->count(), 1);
    backups->setCurrentRow(0);
    click("restore");
    auto* question = window->findChild<QMessageBox*>("question");
    ASSERT_TRUE(question);
    for (auto* b : question->buttons()) if (question->buttonRole(b) == QMessageBox::AcceptRole) b->click();
    ASSERT_TRUE(idle());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT_EQ(rows(), "3.  First");
    EXPECT_EQ(backups->count(), 2);
}
TEST_F(Ui, PlayPageNamesTheLastSave) {
    world.install();
    put_slot(world.paths.saves(), 1, "At the beach");
    script(world.binary, "echo \"$@\" > '" + (world.temp.path / "arguments").string() + "'\n");
    open();
    EXPECT_TRUE(find<QLabel>("last_save")->text().contains("At the beach"));
    QSignalSpy stopped(&window->game(), &GameRunner::stopped);
    click("continue");
    ASSERT_TRUE(stopped.wait(kPatience));
    EXPECT_EQ(slurp(world.temp.path / "arguments"), "--skip-launcher --load 1\n");
    fs::remove_all(world.paths.saves());
    window->open_page(SavesPage);
    window->open_page(PlayPage);
    EXPECT_FALSE(find("last_save")->isVisible());
}

TEST_F(Ui, SaveFolderInTheOriginalGameIsRefused) {
    const auto game = world.install();
    open();
    auto& context = window->context();
    fs::create_directories(game / "SAVE");
    fs::create_directory_symlink(game, world.temp.path / "link");
    for (const auto& dir : {game, game / "SAVE", world.temp.path / "link/SAVE", world.paths.data / "other/.." / fs::relative(game, world.paths.data)}) {
        EXPECT_FALSE(context.set_save_dir(dir)) << dir;
        EXPECT_TRUE(context.settings.get().save_dir.empty());
    }
    EXPECT_TRUE(context.set_save_dir(game.string() + "-saves")); // a sibling with the same beginning
    EXPECT_EQ(context.settings.get().save_dir, game.string() + "-saves");
}

// ---- running the game ----
TEST_F(Ui, WindowHidesWhileTheGameRunsAndReturns) {
    world.install();
    script(world.binary, "sleep 0.3\n");
    open();
    window->play();
    ASSERT_TRUE(wait_for([&] { return !window->isVisible(); }));
    EXPECT_TRUE(window->game().running());
    ASSERT_TRUE(wait_for([&] { return window->isVisible(); }));
    EXPECT_FALSE(window->findChild<QMessageBox*>("problem"));
}
TEST_F(Ui, FailedGameShowsReasonAndLog) {
    world.install();
    for (const auto& [body, headline] : {std::pair{"echo no graphics device >&2; exit 3\n", "error code 3"}, {"kill -SEGV $$\n", "unexpectedly"}, {"", "could not be started"}}) {
        if (*body) script(world.binary, body);
        else fs::remove(world.binary);
        open();
        window->play();
        QMessageBox* box = nullptr;
        ASSERT_TRUE(wait_for([&] { return (box = window->findChild<QMessageBox*>("problem")) != nullptr; })) << headline;
        EXPECT_TRUE(window->isVisible());
        EXPECT_TRUE(box->text().contains(headline)) << box->text().toStdString();
        if (box->text().contains('3')) {
            EXPECT_TRUE(box->informativeText().contains("no graphics device"));
            EXPECT_TRUE(box->informativeText().contains(qs(world.paths.state / "logs"))) << box->informativeText().toStdString();
        }
        window.reset();
    }
}

TEST_F(Ui, DirectoryOptionsReachTheGameAndTheTools) {
    world.install();
    world.directory_arguments = {"--config-dir", "/a b"};
    script(world.binary, "for a; do echo \"$a\"; done > '" + (world.temp.path / "arguments").string() + "'\n");
    open();
    QSignalSpy stopped(&window->game(), &GameRunner::stopped);
    window->play();
    ASSERT_TRUE(stopped.wait(kPatience));
    EXPECT_EQ(slurp(world.temp.path / "arguments"), "--config-dir\n/a b\n--skip-launcher\n");
    window->open_page(DiagnosticsPage);
    click("self_test");
    ASSERT_TRUE(idle());
    EXPECT_TRUE(slurp(world.temp.path / "arguments").starts_with("--config-dir\n/a b\n--self-test\n"));
}

// ---- touch ----
TEST_F(Ui, AFingerScrollsAPageAndTapsAControl) {
    world.install();
    open();
    window->resize(1000, 600);
    window->open_page(GraphicsPage);
    ASSERT_TRUE(QTest::qWaitForWindowActive(window.get(), kPatience));
    static auto* const device = QTest::createTouchDevice(); // Qt keeps it until the end
    auto* master = find("enhanced");
    auto* area = qobject_cast<QScrollArea*>(window->centralWidget()->findChildren<QStackedWidget*>().first()->currentWidget());
    const bool before = window->context().settings.get().enhanced;
    const QPoint on_switch = master->mapTo(window.get(), master->rect().center());
    QTest::touchEvent(window.get(), device).press(0, on_switch, window.get());
    QTest::qWait(30);
    QTest::touchEvent(window.get(), device).release(0, on_switch, window.get());
    ASSERT_TRUE(wait_for([&] { return window->context().settings.get().enhanced != before; }));
    // A drag that begins on a control moves the page and does not press the control.
    QTest::touchEvent(window.get(), device).press(0, on_switch, window.get());
    for (int i = 1; i <= 10; ++i) { QTest::qWait(16); QTest::touchEvent(window.get(), device).move(0, on_switch - QPoint(0, 8 * i), window.get()); }
    QTest::touchEvent(window.get(), device).release(0, on_switch - QPoint(0, 80), window.get());
    EXPECT_TRUE(wait_for([&] { return area->verticalScrollBar()->value() > 30; }));
    QTest::qWait(200); // time for a press that must not come
    EXPECT_NE(window->context().settings.get().enhanced, before);
}

// ---- enhancement cache ----
TEST_F(Ui, ImageCacheShowsProgressAndCanBeStopped) {
    world.install();
    const fs::path cache = world.paths.cache / "enhanced", log = world.temp.path / "arguments";
    script(world.binary, "echo \"$@\" >> '" + log.string() + "'\ncase $1 in --clear*) rm -r '" + cache.string() + "';; *) mkdir -p '" + cache.string() + "'; echo 1234 > '" + cache.string() +
                             "/a'; echo progress 3 12 a b.tga; trap 'exit 130' TERM; [ $1 = --rebuild-enhancement-cache ] && while :; do sleep 0.02; done; exit 0;; esac\n");
    open();
    window->open_page(CachePage);
    auto* size = find<QLabel>("cache_size");
    ASSERT_TRUE(wait_for([&] { return size->text() == "Empty"; }));
    EXPECT_FALSE(find("clear")->isEnabled());
    click("generate");
    ASSERT_TRUE(idle());
    EXPECT_TRUE(banners().contains("All images are ready")) << banners().toStdString();
    ASSERT_TRUE(wait_for([&] { return size->text().contains("1 file"); })) << size->text().toStdString();
    click("rebuild");
    auto* step = window->centralWidget()->findChild<QProgressBar*>();
    ASSERT_TRUE(wait_for([&] { return step->maximum() == 12 && step->value() == 3; }));
    click("stop");
    ASSERT_TRUE(idle());
    EXPECT_TRUE(banners().contains("Stopped"));
    click("clear");
    for (auto* b : window->findChild<QMessageBox*>("question")->buttons()) if (b->text() == "Delete") b->click();
    ASSERT_TRUE(idle());
    ASSERT_TRUE(wait_for([&] { return size->text() == "Empty"; }));
    EXPECT_EQ(slurp(log), "--generate-enhancements\n--rebuild-enhancement-cache\n--clear-enhancement-cache\n");
}

// ---- file dialog ----
TEST_F(Ui, FileDialogShowsSuitableFilesAndOpensFolders) {
    open();
    const fs::path root = world.temp.path / "media";
    put(root / "disc/IJ980826.CUE", "x");
    put(root / "disc/readme.txt", "x");
    put(root / "notes.txt", "x");
    auto* dialog = new FilePicker(window.get(), FilePicker::File, "Choose", {"*.cue"});
    QSignalSpy chosen(dialog, &FilePicker::chosen);
    dialog->open();
    dialog->show_folder(qs(root));
    auto* entries = dialog->findChild<QListWidget*>("entries");
    ASSERT_EQ(entries->count(), 1);
    EXPECT_FALSE(dialog->findChild<QPushButton*>("choose")->isEnabled());
    QTest::keyClick(entries, Qt::Key_Return);
    EXPECT_EQ(dialog->folder(), qs(root / "disc"));
    ASSERT_EQ(entries->count(), 1);
    dialog->findChild<QAbstractButton*>("all_files")->click();
    EXPECT_EQ(entries->count(), 2);
    entries->setCurrentRow(0);
    QTest::keyClick(entries, Qt::Key_Return);
    ASSERT_EQ(chosen.count(), 1);
    EXPECT_EQ(chosen[0][0].toString(), qs(root / "disc/IJ980826.CUE"));
}

// ---- controller ----
// A controller that exists only inside this process.
class VirtualPad {
public:
    VirtualPad() {
        SDL_InitSubSystem(SDL_INIT_GAMEPAD);
        SDL_VirtualJoystickDesc d;
        SDL_INIT_INTERFACE(&d);
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        d.name = "Test pad";
        d.naxes = SDL_GAMEPAD_AXIS_COUNT;
        d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        id_ = SDL_AttachVirtualJoystick(&d);
        joystick_ = SDL_OpenJoystick(id_);
    }
    ~VirtualPad() { SDL_CloseJoystick(joystick_); SDL_DetachVirtualJoystick(id_); SDL_QuitSubSystem(SDL_INIT_GAMEPAD); }
    void press(SDL_GamepadButton b) {
        SDL_SetJoystickVirtualButton(joystick_, b, true);
        wait_polls();
        SDL_SetJoystickVirtualButton(joystick_, b, false);
        wait_polls();
    }
private:
    SDL_JoystickID id_ = 0;
    SDL_Joystick* joystick_ = nullptr;
};
TEST_F(Ui, ControllerMovesThroughPagesAndControls) {
    const VirtualPad attached;
    auto& pad = const_cast<VirtualPad&>(attached);
    world.install();
    open();
    ASSERT_TRUE(QTest::qWaitForWindowActive(window.get(), kPatience));
    ASSERT_TRUE(wait_for([&] { return window->context().gamepad.connected(); }));
    wait_polls(); // buttons count from the second look at a new controller
    if (window->context().gamepad.name() != "Test pad") GTEST_SKIP() << "a real controller is connected";
    pad.press(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    EXPECT_EQ(window->page(), InstallationPage);
    pad.press(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    EXPECT_EQ(window->page(), PlayPage);
    pad.press(SDL_GAMEPAD_BUTTON_EAST);
    for (int i = 0; i < GraphicsPage; ++i) pad.press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    EXPECT_EQ(window->page(), GraphicsPage);
    pad.press(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    ASSERT_EQ(QApplication::focusWidget(), find("enhanced"));
    const bool before = window->context().settings.get().enhanced;
    pad.press(SDL_GAMEPAD_BUTTON_SOUTH);
    EXPECT_NE(window->context().settings.get().enhanced, before);
    if (before) pad.press(SDL_GAMEPAD_BUTTON_SOUTH);
    // Down through every control of the page, and a list opened and changed.
    pad.press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    ASSERT_EQ(QApplication::focusWidget(), find("background_upscaler"));
    const auto upscaler = window->context().settings.get().background_upscaler;
    pad.press(SDL_GAMEPAD_BUTTON_SOUTH);
    ASSERT_TRUE(QApplication::activePopupWidget());
    pad.press(SDL_GAMEPAD_BUTTON_DPAD_UP);
    pad.press(SDL_GAMEPAD_BUTTON_SOUTH);
    EXPECT_FALSE(QApplication::activePopupWidget());
    EXPECT_NE(window->context().settings.get().background_upscaler, upscaler);
    for (int i = 0; i < 11; ++i) pad.press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    auto* last = QApplication::focusWidget();
    ASSERT_EQ(last, find("contact_shadows_slider"));
    EXPECT_FALSE(last->visibleRegion().isEmpty()); // the page scrolled along
    pad.press(SDL_GAMEPAD_BUTTON_EAST);
    pad.press(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    EXPECT_FALSE(QApplication::focusWidget()->visibleRegion().isEmpty());

    window->open_page(ControlsPage);
    click("button_jump");
    wait_polls();
    pad.press(SDL_GAMEPAD_BUTTON_NORTH);
    EXPECT_EQ(window->context().settings.get().buttons, (std::map<std::string, std::string>{{"jump", "y"}}));
}

// ---- diagnostics ----
TEST(SelfTestReport, UnknownResultsAreNeverPasses) {
    const auto r = parse_self_test(R"({"tests":[{"name":"a","status":"PASS","duration_ms":12},{"name":"b","status":"pass"},{"name":"c"},{"name":"d","status":"BLOCKED","reason":"no GPU"}]})");
    ASSERT_TRUE(r.valid);
    EXPECT_EQ(r.count(TestStatus::Pass), 1);
    EXPECT_EQ(r.count(TestStatus::Unverified), 2);
    EXPECT_EQ(r.count(TestStatus::Blocked), 1);
    EXPECT_FALSE(parse_self_test("{").valid);
    EXPECT_FALSE(parse_self_test(R"({"tests":[]})").valid);
}
TEST_F(Ui, SelfTestResultsAreShownAsReported) {
    world.install();
    script(world.binary, R"(echo '{"tests":[{"name":"a","status":"PASS"},{"name":"b","status":"UNVERIFIED","reason":"later"}]}' > "$3"; exit 0)");
    open();
    window->open_page(DiagnosticsPage);
    click("self_test");
    ASSERT_TRUE(idle());
    auto* results = find<QTableWidget>("results");
    ASSERT_EQ(results->rowCount(), 2);
    EXPECT_EQ(results->item(1, 0)->text(), "UNVERIFIED");
    EXPECT_FALSE(banners().contains("All tests passed"));

    script(world.binary, R"(echo '{"tests":[{"name":"a","status":"PASS"}]}' > "$3"; exit 1)");
    click("self_test");
    ASSERT_TRUE(idle());
    EXPECT_FALSE(banners().contains("All tests passed")); // the exit code disagrees with the report
    EXPECT_TRUE(banners().contains("error code 1"));

    script(world.binary, "echo broken; exit 1\n");
    click("self_test");
    ASSERT_TRUE(idle());
    EXPECT_FALSE(results->isVisible());
    EXPECT_TRUE(banners().contains("no results")) << banners().toStdString();
}

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    qputenv("QT_QPA_PLATFORM", "offscreen"); // never a window on the desktop, also when started by hand
    qputenv("SDL_AUDIODRIVER", "dummy");
    QApplication app(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    return RUN_ALL_TESTS();
}
