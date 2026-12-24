#pragma once
// What the pages share: the opened game, the worker threads and the way from one page to another.
#include "core/config.h"
#include "core/paths.h"
#include "inspector/scene.h"
#include <QObject>
#include <QPointer>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>

namespace ijh::inspector {
enum class PageId { Resources, Pictures, Animations, Sounds, Films, Scripts, Levels, Collision, Lighting, Enhancement, Saves, Report };
constexpr int page_count = 12;
PageId page_for(ResourceType);

// One request of a page. A new one, or the end of the page, cancels the one before.
class Ticket {
public:
    ~Ticket() { cancel(); }
    void cancel() { if (stop_) *stop_ = true; stop_.reset(); }
    std::shared_ptr<std::atomic<bool>> renew() { cancel(); return stop_ = std::make_shared<std::atomic<bool>>(false); }
    bool active() const { return stop_ != nullptr; }
    void finished(const std::shared_ptr<std::atomic<bool>>& which) { if (stop_ == which) stop_.reset(); }
private:
    std::shared_ptr<std::atomic<bool>> stop_;
};

struct ScriptText { std::string path, listing; };

class Session : public QObject {
    Q_OBJECT
public:
    explicit Session(Paths, QObject* parent = nullptr);
    ~Session() override;

    const Paths paths;
    IniFile settings; // inspector.ini, apart from the settings of the game
    std::filesystem::path settings_file() const { return paths.config / "inspector.ini"; }
    bool save_settings() const { return settings.save(settings_file()); }

    void open(const std::filesystem::path& game_folder);
    std::filesystem::path folder() const { return folder_; }
    const std::shared_ptr<const Library>& library() const { return library_; }
    const QString& error() const { return error_; }
    const std::shared_ptr<const Report>& report() const { return report_; } // null until the scan is through
    bool busy() const { return jobs_ > 0; } // apart from the scan of all files
    bool opening() const { return opening_.active(); }

    // Runs work(library, stop) on the thread that may read the game files and hands the result to done in this thread, unless the
    // owner is gone or the ticket has a newer request.
    template <class Work, class Done> void run(QObject* owner, Ticket& ticket, Work work, Done done) {
        using Result = std::invoke_result_t<Work, const std::shared_ptr<const Library>&, const std::atomic<bool>&>;
        auto stop = ticket.renew();
        begin();
        QtConcurrent::run(&reader_, [library = library_, stop, work = std::move(work)] {
            return *stop ? std::shared_ptr<Result>() : std::make_shared<Result>(work(library, *stop));
        }).then(this, [this, owner = QPointer<QObject>(owner), stop, &ticket, done = std::move(done)](std::shared_ptr<Result> result) mutable {
            end();
            if (!result || *stop || !owner) return;
            ticket.finished(stop);
            done(std::move(*result));
        });
    }
    // The prepared level; the last ones are kept.
    void load_level_scene(QObject* owner, Ticket&, const std::string& path, std::function<void(std::shared_ptr<const Scene>, QString error)> done);

signals:
    void opened();                  // library() or error() has changed
    void report_changed();
    void scan_progress(int done, int steps);
    void busy_changed(bool);
    void show_requested(const QString& path, int line);      // a resource, on the page made for it
    void show_on_requested(int page, const QString& path);   // on this page

private:
    void begin() { if (jobs_++ == 0) emit busy_changed(true); }
    void end() { if (--jobs_ == 0) emit busy_changed(false); }
    void scan();
    std::filesystem::path folder_;
    std::shared_ptr<const Library> library_;
    std::shared_ptr<const Report> report_;
    QString error_;
    std::vector<std::pair<std::string, std::shared_ptr<const Scene>>> scenes_;
    int jobs_ = 0;
    Ticket opening_, scanning_;
    QThreadPool reader_, scanner_;
};

inline QString qs(const std::filesystem::path& p) { return QString::fromStdString(p.native()); }
inline std::filesystem::path fp(const QString& s) { return s.toStdString(); }
} // namespace ijh::inspector
