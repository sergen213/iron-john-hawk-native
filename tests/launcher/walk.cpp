// launcher_walk controller|touch <disc image.cue> <ijh-native> <output directory>
// Goes through the import wizard of the real launcher with the user's own disc image and starts the game, using only a
// controller or only one finger. Run it in a private session: scripts/headless.sh --size 1280x800 build/.../launcher_walk ...
// The controller and the touch screen exist only inside this process. Exit status 0: the game was imported and started.
#include <QApplication>
#include <QLabel>
#include <QListWidget>
#include <QScroller>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTest>
#include <SDL3/SDL.h>
#include <csignal>
#include <cstdio>
#include <fstream>
#include "launcher/file_picker.h"
#include "launcher/import_wizard.h"
#include "launcher/main_window.h"

namespace fs = std::filesystem;
using namespace ijh;
using namespace ijh::launcher;

namespace {
int step_number = 0;
QString out;
bool say(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    std::fflush(stdout);
    if (auto* w = QApplication::activeWindow()) w->grab().save(QString("%1/%2-%3.png").arg(out).arg(++step_number, 2, 10, QChar('0')).arg(QString(what).left(40).replace(' ', '-').replace('/', '-')));
    return ok;
}

struct Input {
    virtual ~Input() = default;
    virtual bool use(QWidget*) = 0;                                      // reach it and press it
    virtual bool open_entry(QListWidget*, const QString& beginning) = 0; // of a list in the file dialog
};

class Controller : public Input {
public:
    Controller() {
        SDL_InitSubSystem(SDL_INIT_GAMEPAD);
        SDL_VirtualJoystickDesc d;
        SDL_INIT_INTERFACE(&d);
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        d.name = "Walk pad";
        d.naxes = SDL_GAMEPAD_AXIS_COUNT;
        d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        joystick_ = SDL_OpenJoystick(SDL_AttachVirtualJoystick(&d));
    }
    ~Controller() override { SDL_CloseJoystick(joystick_); }
    void press(SDL_GamepadButton b) {
        ++presses;
        SDL_SetJoystickVirtualButton(joystick_, b, true);
        QTest::qWait(50);
        SDL_SetJoystickVirtualButton(joystick_, b, false);
        QTest::qWait(50);
    }
    bool reach(QWidget* target) {
        for (int i = 0; i < 40; ++i) {
            auto* now = QApplication::focusWidget();
            if (now == target) return true;
            if (!now || !target->window()->isAncestorOf(now)) { press(SDL_GAMEPAD_BUTTON_DPAD_DOWN); continue; }
            const QRect a(now->mapTo(now->window(), QPoint()), now->size()), b(target->mapTo(target->window(), QPoint()), target->size());
            if (b.top() > a.bottom()) press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
            else if (b.bottom() < a.top()) press(SDL_GAMEPAD_BUTTON_DPAD_UP);
            else press(b.center().x() > a.center().x() ? SDL_GAMEPAD_BUTTON_DPAD_RIGHT : SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        }
        return QApplication::focusWidget() == target;
    }
    bool use(QWidget* w) override {
        if (!reach(w)) return false;
        press(SDL_GAMEPAD_BUTTON_SOUTH);
        return true;
    }
    bool open_entry(QListWidget* list, const QString& beginning) override {
        if (!reach(list)) return false;
        for (int i = 0; i < 60 && !(list->currentItem() && list->currentItem()->text().startsWith(beginning)); ++i) press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        if (!list->currentItem() || !list->currentItem()->text().startsWith(beginning)) return false;
        press(SDL_GAMEPAD_BUTTON_SOUTH);
        return true;
    }
    int presses = 0;
private:
    SDL_Joystick* joystick_ = nullptr;
};

class Finger : public Input {
public:
    void tap(QWidget* w, QPoint at) {
        const QPoint p = w->mapTo(w->window(), at);
        QTest::touchEvent(w->window(), device_).press(0, p, w->window());
        QTest::qWait(40);
        QTest::touchEvent(w->window(), device_).release(0, p, w->window());
        QTest::qWait(120);
    }
    // Moves the page under the finger until the widget can be seen as a whole.
    bool reveal(QWidget* w) {
        QScrollArea* area = nullptr;
        for (auto* p = w->parentWidget(); p && !area; p = p->parentWidget()) area = qobject_cast<QScrollArea*>(p);
        if (!area) return true;
        for (int i = 0; i < 30; ++i) {
            const int top = w->mapTo(area->viewport(), QPoint()).y(), height = area->viewport()->height();
            if (top >= 0 && top + w->height() <= height) return true;
            drag(area->viewport(), top < 0 ? 220 : -220);
        }
        return false;
    }
    void drag(QWidget* viewport, int dy) {
        const QPoint from(viewport->width() / 2, viewport->height() / 2);
        const auto at = [&](int y) { return viewport->mapTo(viewport->window(), from + QPoint(0, y)); };
        QTest::touchEvent(viewport->window(), device_).press(0, at(0), viewport->window());
        for (int i = 1; i <= 10; ++i) { QTest::qWait(16); QTest::touchEvent(viewport->window(), device_).move(0, at(dy * i / 10), viewport->window()); }
        QTest::qWait(120); // rest first, so that it does not keep rolling
        QTest::touchEvent(viewport->window(), device_).release(0, at(dy), viewport->window());
        QTest::qWait(250);
    }
    bool use(QWidget* w) override {
        if (!reveal(w)) return false;
        tap(w, w->rect().center());
        return true;
    }
    bool open_entry(QListWidget* list, const QString& beginning) override {
        for (int i = 0; i < list->count(); ++i) {
            auto* item = list->item(i);
            if (!item->text().startsWith(beginning)) continue;
            for (int n = 0; n < 30 && !list->viewport()->rect().contains(list->visualItemRect(item)); ++n) drag(list->viewport(), -200);
            tap(list->viewport(), list->visualItemRect(item).center());
            // A folder opens with one tap; a file is chosen with the button.
            if (auto* choose = list->window()->findChild<QPushButton*>("choose"); choose->isEnabled()) tap(choose, choose->rect().center());
            return true;
        }
        return false;
    }
private:
    QPointingDevice* device_ = QTest::createTouchDevice();
};

std::vector<pid_t> children() {
    std::vector<pid_t> found;
    std::error_code ec;
    for (const auto& task : fs::directory_iterator("/proc/self/task", ec)) {
        std::ifstream in(task.path() / "children");
        for (pid_t p; in >> p;) found.push_back(p);
    }
    return found;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 5 || !qEnvironmentVariableIsSet("IJH_HEADLESS_ID")) {
        std::fprintf(stderr, "usage, inside scripts/headless.sh: %s controller|touch <image.cue> <ijh-native> <output directory>\n", argv[0]);
        return 2;
    }
    const fs::path image = fs::canonical(argv[2]), binary = fs::canonical(argv[3]);
    out = QString::fromLocal8Bit(argv[4]);
    QTemporaryDir temp(out + "/walk-XXXXXX"); // beside the pictures: the import needs more room than /tmp may have
    const fs::path root = fs::absolute(temp.path().toStdString());
    fs::create_directories(root / "home");
    fs::create_directory_symlink(image.parent_path(), root / "home" / "Discs");
    qputenv("HOME", QByteArray::fromStdString((root / "home").string()));
    QApplication app(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    const bool by_controller = std::string_view(argv[1]) == "controller";
    std::unique_ptr<Input> input;
    if (by_controller) input = std::make_unique<Controller>();
    else input = std::make_unique<Finger>();

    const Paths paths{root / "data", root / "config", root / "cache", root / "state"};
    Settings s;
    s.launcher_language = "en";
    s.launcher_theme = "dark";
    s.save(paths.config_file());
    InstallerApi api{installer::inspect, installer::detect_media, installer::import_media, installer::supplement, installer::repair, installer::validate,
                     installer::list_installations, [] { return std::vector<installer::Installation>{}; } /* not the user's own prefixes */, installer::register_directory};
    MainWindow window({paths, api, binary, {"--config-dir", paths.config.string(), "--data-dir", paths.data.string()}, {}});
    window.show();
    if (!QTest::qWaitForWindowActive(&window)) return say(false, "the window is active"), 1;
    QTest::qWait(300);
    if (by_controller && !say(window.context().gamepad.connected(), "controller found")) return 1;
    const auto find = [&](const char* name) { return window.centralWidget()->findChild<QWidget*>(name); };
    const auto on = [&](ImportWizard::Step step, int limit) { return QTest::qWaitFor([&] { return window.wizard() && window.wizard()->step() == step && !window.context().busy(); }, limit); };

    if (!say(window.wizard() && input->use(find("choose_cue")), "disc image chosen as source")) return 1;
    auto* picker = window.findChild<FilePicker*>("file_picker");
    if (!say(picker && picker->isVisible(), "file dialog open")) return 1;
    auto* entries = picker->findChild<QListWidget*>("entries");
    if (!say(input->open_entry(entries, "Discs") && picker->folder().endsWith("/Discs"), "folder opened")) return 1;
    if (!say(input->open_entry(entries, QString::fromStdString(image.filename().string())), "file chosen")) return 1;
    if (!say(on(ImportWizard::Check, 30000), "image recognised")) return 1;
    if (!say(input->use(find("import")), "import started")) return 1;
    QTest::qWait(400);
    say(true, "import running");
    if (!say(on(ImportWizard::Finished, 600000) && window.context().ready(), "import finished")) return 1;
    if (!say(input->use(find("play")), "Play pressed")) return 1;
    if (!say(QTest::qWaitFor([&] { return window.game().running() && !window.isVisible(); }, 5000), "game runs and launcher hidden")) return 1;
    QTest::qWait(9000);
    const bool alive = window.game().running();
    QProcess::execute(QString::fromLocal8Bit(qgetenv("IJH_WALK_SHOT")), {"shot", out + "/90-game.png"});
    std::printf("%s  game still runs after 9 s\n", alive ? "PASS" : "FAIL");
    for (const pid_t p : children()) ::kill(p, SIGTERM);
    const bool back = say(QTest::qWaitFor([&] { return window.isVisible(); }, 15000), "launcher back after the game");
    for (auto* d : window.findChildren<QDialog*>()) d->reject();
    if (auto* pad = dynamic_cast<Controller*>(input.get())) std::printf("%d button presses\n", pad->presses);
    return alive && back ? 0 : 1;
}
