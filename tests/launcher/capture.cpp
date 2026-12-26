// launcher_capture <output directory> [language] [light|dark]
// Renders every page and wizard state offscreen with made-up data. QT_SCALE_FACTOR=2 renders at 200 %;
// IJH_CAPTURE_SIZE=1280x800 sets the logical window size.
#include <QApplication>
#include <QScrollBar>
#include <QTest>
#include <cstdio>
#include "fixture.h"
#include "launcher/import_wizard.h"
#include "launcher/main_window.h"
#include "launcher/file_picker.h"
#include "launcher/saves.h"

using namespace ijh;
using namespace ijh::launcher;
using namespace ijh::launcher::test;

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("SDL_AUDIODRIVER", "dummy");
    QApplication app(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    if (argc < 2) { std::fprintf(stderr, "usage: %s <output directory> [language] [light|dark]\n", argv[0]); return 2; }
    const QString out = QString::fromLocal8Bit(argv[1]);
    const auto parts = qEnvironmentVariable("IJH_CAPTURE_SIZE", "1280x800").split('x');
    const QSize size(parts.value(0).toInt(), parts.value(1).toInt());

    const auto settings = [&](World& world) {
        Settings s;
        s.launcher_language = argc > 2 ? argv[2] : "en";
        s.launcher_theme = argc > 3 ? argv[3] : "light";
        s.save(world.paths.config_file());
        world.installer.info = FakeInstaller::good_disc();
        world.installer.info.required_bytes = 1'100'000'000;
        script(world.binary, R"(cat > "$3" <<'J'
{"version":"0.1.0","renderer":{"backend":"vulkan","initialized":true},"tests":[
{"name":"installation_files","status":"PASS","duration_ms":12},{"name":"renderer_start","status":"PASS","duration_ms":148},
{"name":"audio_output","status":"FAIL","reason":"No playback device","duration_ms":31},{"name":"controller","status":"SKIPPED","reason":"No controller connected"},
{"name":"video_playback","status":"BLOCKED","reason":"Film files are missing"},{"name":"campaign_progression","status":"UNVERIFIED","reason":"Extended gameplay validation pending"}]}
J
exit 1)");
    };
    int failures = 0;
    const auto shot = [&](MainWindow& window, const QString& name) {
        QTest::qWait(80);
        failures += !window.grab().save(out + "/" + name + ".png");
    };
    // Dialogs are windows of their own.
    const auto dialog_shot = [&](MainWindow& window, const char* object, const QString& name) {
        auto* dialog = window.findChild<QDialog*>(object);
        if (!dialog) { ++failures; return; }
        QTest::qWait(30);
        failures += !dialog->grab().save(out + "/" + name + ".png");
        dialog->reject();
        QTest::qWait(10);
    };
    const auto bottom = [](QWidget* page) { if (auto* area = qobject_cast<QScrollArea*>(page)) area->verticalScrollBar()->setValue(area->verticalScrollBar()->maximum()); };
    const auto idle = [](MainWindow& window) { return QTest::qWaitFor([&] { return !window.context().busy(); }, 5000); };

    {
        World world;
        settings(world);
        const auto dir = world.install();
        world.installer.known[0].media = "/home/ada/IJ980826.cue";
        world.installer.lacks[dir] = {{installer::Resource::Films, {"VIDEOS/INTRO.SMK"}, false, true}};
        world.installer.known.push_back(FakeInstaller::at(world.paths.installs() / "old-copy", false));
        const fs::path own = world.paths.saves(), backups = world.paths.data / "save-backups";
        put_slot(dir, 0, "Level 4", 9);
        put_slot(dir, 1, "Level 2", 4);
        put_slot(own, 1, "Before the bridge", 5);
        put_slot(own, 2, "Second try");
        saves::backup(own, backups);
        saves::restore(saves::list_backups(backups)[0].folder, own, backups);
        put(own / "SAVE/00004/SAVE.SAV", "damaged");
        put(world.paths.cache / "enhanced/a.bin", std::string(3'400'000, 'x'));
        MainWindow window(world.services());
        window.resize(size);
        window.show();
        const char* names[] = {"play", "installation", "display", "graphics", "cache", "sound", "controls", "saves", "tools", "diagnostics"};
        for (int i = 0; i < PageCount; ++i) {
            window.open_page(PageId(i));
            QTest::qWait(60); // sizes are measured beside the window
            shot(window, QString("%1-%2").arg(i + 1, 2, 10, QChar('0')).arg(names[i]));
            auto* area = window.centralWidget()->findChildren<QStackedWidget*>().first()->currentWidget();
            if (qobject_cast<QScrollArea*>(area)->verticalScrollBar()->maximum() > 0) {
                bottom(area);
                shot(window, QString("%1-%2-end").arg(i + 1, 2, 10, QChar('0')).arg(names[i]));
            }
        }
        QTest::mouseClick(window.centralWidget()->findChild<QPushButton*>("self_test"), Qt::LeftButton);
        idle(window);
        qobject_cast<QScrollArea*>(window.centralWidget()->findChildren<QStackedWidget*>().first()->currentWidget())->verticalScrollBar()->setValue(0);
        shot(window, "11-diagnostics-results");
        window.open_page(InstallationPage);
        QTest::mouseClick(window.centralWidget()->findChild<QPushButton*>("verify"), Qt::LeftButton);
        idle(window);
        shot(window, "12-installation-verified");
        window.open_page(ControlsPage);
        QTest::mouseClick(window.centralWidget()->findChild<QPushButton*>("key_jump"), Qt::LeftButton);
        dialog_shot(window, "bind_dialog", "13-change-key");
        window.open_page(CachePage);
        script(world.binary, "echo progress 1234 5021 Objects.gob/HERO/WALK07.GAV; sleep 0.6\n");
        QTest::mouseClick(window.centralWidget()->findChild<QPushButton*>("generate"), Qt::LeftButton);
        QTest::qWait(250);
        shot(window, "14-cache-working");
        idle(window);
    }
    {
        World world;
        settings(world);
        MainWindow window(world.services());
        window.resize(size);
        window.show();
        const auto press = [&](const char* name) { QTest::mouseClick(window.centralWidget()->findChild<QAbstractButton*>(name), Qt::LeftButton); };
        shot(window, "20-wizard-choose");
        const fs::path media = world.temp.path / "Downloads";
        for (const char* name : {"IJ980826.cue", "IJ980826.bin", "holiday.iso", "notes.txt"}) put(media / name, std::string(300'000, 'x'));
        fs::create_directories(media / "Old games");
        press("choose_cue");
        if (auto* picker = window.findChild<FilePicker*>("file_picker")) picker->show_folder(qs(media));
        dialog_shot(window, "file_picker", "20-wizard-file-dialog");
        bottom(window.centralWidget()->findChildren<QStackedWidget*>().first()->currentWidget());
        shot(window, "20-wizard-choose-end");
        window.wizard()->open_media("/home/ada/IJ980826.cue");
        idle(window);
        shot(window, "21-wizard-check");
        world.installer.hold = true;
        press("import");
        QTest::qWait(150);
        shot(window, "22-wizard-progress");
        world.installer.import_error = installer::Error::ExtractFailed;
        world.installer.hold = false;
        idle(window);
        shot(window, "23-wizard-error");
        world.installer.import_error = installer::Error::None;
        press("retry");
        idle(window);
        press("import");
        idle(window);
        shot(window, "24-wizard-done");

        window.open_wizard();
        world.installer.external = {FakeInstaller::at("/tmp/ijh-capture-prefix/IronJohn", false)};
        press("search");
        idle(window);
        bottom(window.centralWidget()->findChildren<QStackedWidget*>().first()->currentWidget());
        shot(window, "25-wizard-search");
        fs::remove_all("/tmp/ijh-capture-prefix");

        auto unusual = FakeInstaller::good_disc();
        unusual.code = installer::Error::NotIronJohn;
        unusual.error = "The disc has another name and none of the game's files.";
        world.installer.info = unusual;
        window.open_wizard();
        window.wizard()->open_media("/home/ada/other.iso");
        idle(window);
        shot(window, "26-wizard-wrong-file");

        unusual = FakeInstaller::good_disc();
        unusual.code = installer::Error::MissingCompanion;
        unusual.missing_companions = {"IJ980826 (Track 03).bin", "IJ980826 (Track 07).bin"};
        world.installer.info = unusual;
        window.wizard()->open_media("/home/ada/IJ980826.cue");
        idle(window);
        shot(window, "27-wizard-missing-track");

        unusual = FakeInstaller::good_disc();
        unusual.kind = installer::MediaKind::Archive;
        unusual.inside = installer::MediaKind::GameFolder;
        unusual.label.clear();
        unusual.region.clear();
        unusual.audio_tracks = 0;
        unusual.program = installer::Program::Unknown;
        unusual.missing = {{installer::Resource::GameData, {"SCRIPT.GOB"}, true, false}, {installer::Resource::Films, {"VIDEOS/INTRO.SMK"}, false, true}, FakeInstaller::music()};
        world.installer.info = unusual;
        window.open_wizard();
        window.wizard()->open_media("/home/ada/IronJohnHawk.rar");
        idle(window);
        world.installer.info = FakeInstaller::good_disc();
        window.wizard()->add_supplement("/home/ada/music.cue");
        idle(window);
        shot(window, "28-wizard-incomplete");
        world.installer.import_lacks = {unusual.missing[0], unusual.missing[1]};
        press("import");
        idle(window);
        shot(window, "29-wizard-not-startable");
        window.open_page(PlayPage);
        shot(window, "30-play-not-startable");
        world.installer.import_lacks = {FakeInstaller::music()};
        world.installer.info.kind = installer::MediaKind::IsoImage;
        world.installer.info.audio_tracks = 0;
        world.installer.info.missing = world.installer.import_lacks;
        window.open_wizard();
        window.wizard()->open_media("/home/ada/IronJohn.iso");
        idle(window);
        press("import");
        idle(window);
        shot(window, "31-wizard-done-without-music");
        world.installer.import_error = installer::Error::AlreadyImported;
        world.installer.info.required_bytes = uint64_t(1) << 60;
        window.open_wizard();
        window.wizard()->open_media("/home/ada/IronJohn.iso");
        idle(window);
        shot(window, "32-wizard-no-space");
        world.installer.info.required_bytes = 1'000'000;
        window.wizard()->open_media("/home/ada/IronJohn.iso");
        idle(window);
        press("import");
        idle(window);
        shot(window, "33-wizard-already-imported");
    }
    {
        World world;
        settings(world);
        world.installer.damaged = {world.install()};
        Settings s = Settings::load(world.paths.config_file());
        s.game_dir = world.installer.known[0].game_dir;
        s.save(world.paths.config_file());
        MainWindow window(world.services());
        window.resize(size);
        window.show();
        shot(window, "40-installation-damaged");
        window.open_page(PlayPage);
        shot(window, "41-play-damaged");
    }
    { // before any game data exists
        World world;
        settings(world);
        MainWindow window(world.services());
        window.resize(size);
        window.show();
        for (const auto& [page, name] : {std::pair{PlayPage, "50-empty-play"}, {InstallationPage, "51-empty-installation"}, {CachePage, "52-empty-cache"}, {SavesPage, "53-empty-saves"}, {ToolsPage, "54-empty-tools"}}) {
            window.open_page(page);
            shot(window, name);
        }
    }
    return failures ? 1 : 0;
}
