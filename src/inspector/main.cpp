#include "core/log.h"
#include "inspector/main_window.h"
#include "version.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>

using namespace ijh;
using namespace ijh::inspector;

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QApplication::setApplicationName("ijh-inspector");
    QApplication::setApplicationVersion(IJH_VERSION);
    QGuiApplication::setDesktopFileName("ijh-inspector");

    static constexpr const char* pages[page_count] = {"resources", "pictures", "animations", "sounds", "films", "scripts", "levels", "collision", "lighting", "enhancement", "saves", "report"};
    QStringList names;
    for (const char* p : pages) names << p;
    QCommandLineParser arguments;
    arguments.setApplicationDescription("Looks into the files of your own copy of Iron John Hawk. The game folder is only read.");
    arguments.addHelpOption();
    arguments.addVersionOption();
    const QCommandLineOption game("game-dir", "Folder of the installed or imported game (default: the one of ijh-native).", "folder");
    const QCommandLineOption page("page", "Page to begin with: " + names.join(", ") + ".", "name");
    const QCommandLineOption theme("theme", "Look: light or dark (default: as chosen in the window).", "name");
    const QCommandLineOption config("config-dir", "Settings directory (default $XDG_CONFIG_HOME/ijh-native).", "folder");
    const QCommandLineOption data("data-dir", "Imported games and saves (default $XDG_DATA_HOME/ijh-native).", "folder");
    arguments.addOptions({game, page, theme, config, data});
    arguments.addPositionalArgument("resource", "File to show, by its name in the game such as LEVELS/1BEACH/BEACH/LEVEL.TXT, or a saved game.", "[resource]");
    arguments.process(app);
    const auto fail = [](const QString& text) { std::fprintf(stderr, "%s\n", qPrintable(text)); return 2; };
    const qsizetype first = names.indexOf(arguments.value(page));
    if (arguments.isSet(page) && first < 0) return fail("--page: unknown page " + arguments.value(page));
    if (arguments.isSet(theme) && arguments.value(theme) != "light" && arguments.value(theme) != "dark") return fail("--theme: light or dark");
    for (const auto* option : {&game, &config, &data}) if (arguments.isSet(*option) && arguments.value(*option).isEmpty()) return fail("--" + option->names().first() + " needs a value");

    Paths paths = Paths::from_environment();
    if (arguments.isSet(config)) paths.config = std::filesystem::absolute(fp(arguments.value(config)));
    if (arguments.isSet(data)) paths.data = std::filesystem::absolute(fp(arguments.value(data)));
    log::open_file(paths.state / "logs" / "ijh-inspector.log");
    const auto folder = arguments.isSet(game) ? std::filesystem::absolute(fp(arguments.value(game))) : Settings::load(paths.config_file()).game_dir;

    MainWindow window(paths, folder, arguments.value(theme).toStdString());
    if (first >= 0) window.open_page(PageId(first));
    if (const auto wanted = arguments.positionalArguments(); !wanted.isEmpty()) {
        const QString name = QFileInfo::exists(wanted[0]) ? QFileInfo(wanted[0]).absoluteFilePath() : wanted[0];
        first >= 0 && !name.startsWith('/') ? window.open_page(PageId(first), QString::fromStdString(formats::normalise_name(name.toStdString()))) : window.show_resource(name);
    }
    window.show();
    return QApplication::exec();
}
