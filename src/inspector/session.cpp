#include "inspector/session.h"

namespace ijh::inspector {
PageId page_for(ResourceType type) {
    switch (type) {
    case ResourceType::picture: case ResourceType::sprite_picture: case ResourceType::font: return PageId::Pictures;
    case ResourceType::sprite: return PageId::Animations;
    case ResourceType::sound: return PageId::Sounds;
    case ResourceType::movie: return PageId::Films;
    case ResourceType::script: case ResourceType::script_text: case ResourceType::text: return PageId::Scripts;
    case ResourceType::level: return PageId::Levels;
    case ResourceType::saved_game: case ResourceType::level_state: return PageId::Saves;
    default: return PageId::Resources;
    }
}

Session::Session(Paths p, QObject* parent) : QObject(parent), paths(std::move(p)) {
    settings.load(settings_file());
    reader_.setMaxThreadCount(1);
    scanner_.setMaxThreadCount(1);
    scanner_.setThreadPriority(QThread::LowPriority);
}
Session::~Session() {
    opening_.cancel();
    scanning_.cancel();
    reader_.clear();
    scanner_.clear();
    reader_.waitForDone();
    scanner_.waitForDone();
}

void Session::open(const std::filesystem::path& game_folder) {
    folder_ = game_folder;
    library_.reset();
    report_.reset();
    scenes_.clear();
    scanning_.cancel();
    error_.clear();
    using Result = std::pair<std::shared_ptr<const Library>, std::string>;
    run(this, opening_, [game_folder](const auto&, const auto&) {
        Result result;
        result.first = Library::open(game_folder, result.second);
        return result;
    }, [this](Result result) {
        library_ = std::move(result.first);
        error_ = QString::fromStdString(result.second);
        emit opened();
        if (library_) scan();
    });
    emit opened(); // the pages let go of the old folder
}

void Session::scan() {
    auto stop = scanning_.renew();
    QtConcurrent::run(&scanner_, [this, stop, folder = folder_] {
        return std::make_shared<const Report>(make_report(folder, [this](size_t done, size_t steps) { emit scan_progress(int(done), int(steps)); }, *stop));
    }).then(this, [this, stop](std::shared_ptr<const Report> report) {
        if (*stop) return;
        scanning_.finished(stop);
        report_ = std::move(report);
        emit report_changed();
    });
}

void Session::load_level_scene(QObject* owner, Ticket& ticket, const std::string& path, std::function<void(std::shared_ptr<const Scene>, QString)> done) {
    for (const auto& [name, scene] : scenes_) if (name == path) { ticket.cancel(); done(scene, {}); return; }
    using Result = std::pair<std::shared_ptr<const Scene>, std::string>;
    run(owner, ticket, [path](const std::shared_ptr<const Library>& library, const std::atomic<bool>&) {
        Result result;
        result.first = load_scene(*library, path, result.second);
        return result;
    }, [this, path, done = std::move(done)](Result result) {
        if (result.first) {
            if (scenes_.size() >= 2) scenes_.erase(scenes_.begin()); // a map takes up to 90 MB
            scenes_.emplace_back(path, result.first);
        }
        done(std::move(result.first), QString::fromStdString(result.second));
    });
}
} // namespace ijh::inspector
