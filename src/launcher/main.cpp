#include <QApplication>
#include <QCommandLineParser>
#include <QStandardPaths>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>
#include <cstdio>
#include "core/log.h"
#include "launcher/main_window.h"
#include "version.h"

namespace fs = std::filesystem;
using namespace ijh;
using namespace ijh::launcher;

namespace {
InstallerApi native_installer() {
    return {installer::inspect, installer::detect_media, installer::import_media, installer::supplement, installer::repair, installer::validate,
            installer::list_installations, installer::detect_external, installer::register_directory};
}

// Beside the launcher when installed; build trees keep every program in its module's directory.
fs::path find_game_binary() {
    const fs::path here = fp(QCoreApplication::applicationDirPath());
    std::error_code ec;
    if (const fs::path build = here.parent_path() / "app" / "ijh-native"; !fs::exists(here / "ijh-native", ec) && fs::exists(build, ec)) return build;
    return here / "ijh-native";
}
// Qt reads its scale while the application object is made, which is before the options are parsed. The setting enlarges
// what the desktop asks for; a QT_SCALE_FACTOR of the user's own wins.
bool apply_scale(int argc, char** argv) {
    if (qEnvironmentVariableIsSet("QT_SCALE_FACTOR")) return false;
    Paths paths = Paths::from_environment();
    constexpr std::string_view option = "--config-dir";
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        if (a == option && i + 1 < argc) paths.config = argv[++i];
        else if (a.starts_with(option) && a.size() > option.size() && a[option.size()] == '=') paths.config = a.substr(option.size() + 1);
    }
    const int percent = Settings::load(paths.config_file()).launcher_scale;
    return percent > 100 && qputenv("QT_SCALE_FACTOR", QByteArray::number(percent / 100.0));
}
fs::path find_inspector() {
    const fs::path here = fp(QCoreApplication::applicationDirPath()) / "ijh-inspector";
    std::error_code ec;
    return fs::exists(here, ec) ? here : fp(QStandardPaths::findExecutable("ijh-inspector"));
}
} // namespace

int main(int argc, char** argv) {
    const bool scaled = apply_scale(argc, argv);
    QApplication app(argc, argv);
    if (scaled) qunsetenv("QT_SCALE_FACTOR"); // not for the inspector, which this program starts
    QApplication::setApplicationName("ijh-launcher");
    QApplication::setApplicationVersion(IJH_VERSION);
    QGuiApplication::setDesktopFileName("ijh-native");

    QCommandLineParser arguments;
    arguments.setApplicationDescription("Launcher for ijh-native");
    arguments.addHelpOption();
    arguments.addVersionOption();
    const QCommandLineOption show("launcher", "Show the launcher even when it is set to be skipped.");
    const QCommandLineOption skip("skip-launcher", "Start the game at once when it is installed.");
    const QCommandLineOption import("import-media", "Open the import wizard with this disc image, archive, CD-ROM or folder.", "path");
    const QCommandLineOption config("config-dir", "Settings directory (default $XDG_CONFIG_HOME/ijh-native).", "directory");
    const QCommandLineOption data("data-dir", "Imported games and saves (default $XDG_DATA_HOME/ijh-native).", "directory");
    arguments.addOptions({show, skip, import, config, data});
    arguments.process(app);

    Paths paths = Paths::from_environment();
    std::vector<std::string> directories;
    for (const auto& [option, path] : {std::pair{&config, &paths.config}, {&data, &paths.data}}) {
        if (!arguments.isSet(*option)) continue;
        if (arguments.value(*option).isEmpty()) {
            std::fprintf(stderr, "--%s needs a value\n", qPrintable(option->names().first()));
            return 2;
        }
        *path = fs::absolute(fp(arguments.value(*option)));
        directories.insert(directories.end(), {"--" + option->names().first().toStdString(), path->string()});
    }
    log::open_file(paths.state / "logs" / "ijh-launcher.log");
    installer::remove_stale_staging(paths);

    int result = 0;
    {
        MainWindow window({paths, native_installer(), find_game_binary(), directories, find_inspector()});
        const bool wants_import = arguments.isSet(import);
        const bool direct = !wants_import && !arguments.isSet(show) && (arguments.isSet(skip) || window.context().settings.get().skip_launcher);
        if (direct && window.context().ready()) {
            // The window stays hidden; it appears only if the game fails.
            window.stop_after_game();
            window.play();
            if (!window.game().running()) window.show();
        } else {
            window.show();
            if (wants_import) window.open_wizard(arguments.value(import));
        }
        result = QApplication::exec();
    }
    QThreadPool::globalInstance()->waitForDone();
    return result;
}
