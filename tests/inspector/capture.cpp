// inspector_capture <game folder> <output directory> [light|dark] [1280x800]
// Draws every page to PNG files, offscreen and without sound. The pictures show the user's game: keep them out of the repository.
#include "fixture.h"
#include "inspector/level_view.h"
#include <QApplication>
#include <QDialog>
#include <QTabWidget>
#include <cstdio>

using namespace ijh;
using namespace ijh::inspector;
using namespace ijh::inspector::test;

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("SDL_AUDIODRIVER", "dummy");
    QApplication app(argc, argv);
    if (argc < 3) { std::fprintf(stderr, "usage: %s <game folder> <output directory> [light|dark] [1280x800]\n", argv[0]); return 2; }
    const fs::path out = argv[2], scratch = fs::temp_directory_path() / ("ijh-inspector-capture-" + std::to_string(getpid()));
    fs::create_directories(out);
    const auto size = QString(argc > 4 ? argv[4] : "1280x800").split('x');
    int failures = 0;
    {
        const Paths paths{scratch / "data", scratch / "config", scratch / "cache", scratch / "state"};
        const std::string theme = argc > 3 ? argv[3] : "light";
        const auto fit = [&](MainWindow& w) { w.resize(size.value(0).toInt(), size.value(1).toInt()); w.show(); };
        const auto save = [&](MainWindow& w, const std::string& name) {
            if (!idle(w)) { std::fprintf(stderr, "%s: not ready\n", name.c_str()); ++failures; }
            QTest::qWait(40);
            failures += !w.grab().save(QString::fromStdString(out / (name + ".png")));
        };
        {
            MainWindow none(paths, {}, theme);
            fit(none);
            save(none, "00-no-game");
        }
        MainWindow w(paths, fs::absolute(argv[1]), theme);
        fit(w);
        if (!idle(w) || !w.session().library()) { std::fprintf(stderr, "%s\n", qPrintable(w.session().error())); return 1; }
        const auto tab = [&](int i) { for (auto* t : w.page(w.current())->findChildren<QTabWidget*>()) t->setCurrentIndex(i); };
        const auto pick = [&](const char* name, int i) { if (auto* box = part<QComboBox>(w, name)) box->setCurrentIndex(i); idle(w); };
        const auto toggle = [&](std::initializer_list<const char*> names) {
            for (const char* name : names) for (auto* b : w.page(w.current())->findChildren<QToolButton*>()) if (b->text() == name) b->click();
        };
        const auto level = [&](PageId page, const char* folder) { w.open_page(page, QString("levels\\%1\\level.txt").arg(folder)); idle(w); };
        w.open_page(PageId::Resources, "levels\\1beach\\beach\\level.y");
        save(w, "01-resources-level");
        tab(1); save(w, "02-resources-contents");
        tab(2); save(w, "03-resources-bytes");
        scanned(w);
        tab(3); save(w, "04-resources-references");
        toggle({"Export…"});
        if (auto* dialog = w.findChild<QDialog*>("export_dialog")) {
            QTest::qWait(40);
            failures += !dialog->grab().save(QString::fromStdString(out / "04b-export.png"));
            dialog->close();
        }
        w.show_resource("levels\\1beach\\beach\\bch0_0.tga"); save(w, "05-picture-tile");
        w.show_resource("comicb.yaf"); save(w, "06-picture-font");
        w.show_resource("objects\\john\\die.gav"); idle(w);
        if (auto* s = w.page(w.current())->findChild<QSlider*>()) s->setValue(s->maximum() / 2);
        toggle({"Bounds", "Body", "Points", "Onion skin"}); save(w, "07-animation");
        w.show_resource("music\\track02.wav"); save(w, "08-sound");
        for (const Resource& r : w.session().library()->resources) if (r.type == ResourceType::movie) {
            w.show_resource(QString::fromStdString(r.path));
            idle(w);
            if (auto* s = w.page(w.current())->findChild<QSlider*>()) s->setValue(s->maximum() / 2);
            break;
        }
        save(w, "09-film");
        w.show_resource("levels\\1beach\\beach\\lc_beach.x"); idle(w);
        if (auto* find = part<QLineEdit>(w, "find")) find->setText("NEWLEVEL");
        save(w, "10-script");
        toggle({"In all scripts"}); save(w, "11-script-matches");
        w.page(w.current())->findChild<QComboBox*>()->setCurrentIndex(1); tab(1); save(w, "11b-script-instructions");
        level(PageId::Levels, "1beach\\beach"); save(w, "12-level");
        toggle({"Grid", "Names", "Masks", "Solid", "Trigger", "Light areas", "Way points", "Camera limits"}); save(w, "13-level-all-layers");
        toggle({"Grid", "Names", "Masks", "Light areas", "Way points"});
        if (auto* view = part<LevelView>(w)) {
            view->set_zoom(1, view->to_view({672, 562}));
            view->center_on({672, 562});
            QTest::mouseClick(view, Qt::LeftButton, {}, view->rect().center());
        }
        save(w, "14-level-chosen");
        tab(4); save(w, "14b-level-exits"); tab(0);
        level(PageId::Levels, "6nazi\\lab"); toggle({"Way points", "Point lights"}); save(w, "15-level-lab");
        level(PageId::Collision, "1beach\\beach"); save(w, "16-collision");
        level(PageId::Lighting, "6nazi\\lab"); toggle({"Test light"}); save(w, "17-lighting");
        if (auto* view = part<LevelView>(w); view && !view->lighting().extra.empty()) {
            const Light& l = view->lighting().extra[0];
            view->set_zoom(1, {});
            view->center_on(QPointF(l.x, l.y - l.z));
            save(w, "17b-lighting-close");
            view->fit();
        }
        pick("ground", 1); save(w, "18-lighting-height");
        pick("ground", 2); save(w, "19-lighting-depth");
        pick("ground", 3); save(w, "20-lighting-objects");
        w.open_page(PageId::Enhancement, "objects\\john\\die.gav"); save(w, "21-enhancement-sprite");
        w.open_page(PageId::Enhancement, "levels\\1beach\\beach\\level.y"); idle(w);
        for (auto* b : w.page(w.current())->findChildren<QToolButton*>()) if (b->property("measure").toBool()) b->click();
        idle(w);
        tab(1); save(w, "22-enhancement-tile");
        w.show_resource("save\\00000\\save.sav"); save(w, "23-saved-game");
        tab(3); save(w, "24-saved-game-variables");
        w.open_page(PageId::Report); save(w, "25-report");
    }
    std::error_code code;
    fs::remove_all(scratch, code);
    return failures ? 1 : 0;
}
