#include <QCoreApplication>
#include <QProgressBar>
#include "launcher/diagnostics.h"
#include "launcher/pages.h"

namespace fs = std::filesystem;
namespace ijh::launcher {
namespace {
struct Usage { uint64_t bytes = 0; int files = 0; };
Usage measure(const fs::path& root) {
    Usage out;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code file;
        if (!it->is_regular_file(file)) continue;
        if (const auto size = it->file_size(file); !file) { out.bytes += size; ++out.files; }
    }
    return out;
}

class CacheView : public Page {
    Q_DECLARE_TR_FUNCTIONS(CachePage)
public:
    explicit CacheView(Context& context) : Page(tr("Image cache"), tr("Enlarged images are kept here, so the game does not have to make them while you play.")), context_(context) {
        banner_ = new Banner;
        body->addWidget(banner_);
        auto* now = new Card(tr("Enlarged images"));
        size_ = text_label({}, "big");
        size_->setObjectName("cache_size");
        now->body->addWidget(size_);
        now->body->addWidget(text_label(tr("Images that are missing are made during the game. Making all of them now takes a while, but the game then runs evenly from the start."), "muted"));
        generate_ = button(tr("Make all images now"), "graphics", true);
        generate_->setObjectName("generate");
        rebuild_ = button(tr("Rebuild"));
        rebuild_->setObjectName("rebuild");
        rebuild_->setToolTip(tr("Deletes everything and makes it again with the present settings."));
        clear_ = button(tr("Clear…"));
        clear_->setObjectName("clear");
        stop_ = button(tr("Stop"));
        stop_->setObjectName("stop");
        stop_->hide();
        bar_ = new QProgressBar;
        bar_->setTextVisible(false);
        bar_->setAccessibleName(tr("Progress"));
        bar_->hide();
        step_ = new QLabel;
        step_->setObjectName("status");
        step_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        step_->hide();
        now->body->addWidget(bar_);
        now->body->addWidget(step_);
        now->body->addLayout(button_row({generate_, rebuild_, clear_, stop_}));
        note_ = text_label({}, "muted");
        now->body->addWidget(note_);
        body->addWidget(now);

        auto* place = new Card(tr("Folder"));
        auto* open = button(tr("Open folder"), "folder");
        place->add_row(tr("Where the images are"), qs(context_.enhancement_dir()), open);
        place->body->addWidget(text_label(tr("The cache can be deleted at any time. Your game files and saves are somewhere else."), "muted"));
        body->addWidget(place);

        connect(generate_, &QPushButton::clicked, this, [this] { run("--generate-enhancements"); });
        connect(rebuild_, &QPushButton::clicked, this, [this] { run("--rebuild-enhancement-cache"); });
        connect(clear_, &QPushButton::clicked, this, [this] {
            ask(this, tr("Delete all enlarged images?"), tr("They are made again when they are needed."), tr("Delete"), [this] { run("--clear-enhancement-cache"); });
        });
        connect(stop_, &QPushButton::clicked, this, [this] {
            stopped_ = true;
            stop_->setEnabled(false);
            if (process_) process_->terminate();
        });
        connect(open, &QPushButton::clicked, this, [this] { open_folder(context_.enhancement_dir()); });
        connect(&context_, &Context::busy_changed, this, [this] { refresh_buttons(); });
        connect(&context_, &Context::installation_changed, this, [this] { refresh_buttons(); });
        connect(&context_.settings, &SettingsStore::changed, this, [this] { refresh_buttons(); });
        refresh_buttons();
    }

protected:
    void showEvent(QShowEvent* e) override { Page::showEvent(e); measure_size(); }

private:
    void measure_size() {
        if (process_ || measuring_) return;
        measuring_ = true;
        QtConcurrent::run(measure, context_.enhancement_dir()).then(this, [this](const Usage& u) {
            measuring_ = false;
            used_ = u.files > 0;
            size_->setText(used_ ? tr("%1 in %n files", nullptr, u.files).arg(human_size(u.bytes)) : tr("Empty"));
            refresh_buttons();
        });
    }

    void refresh_buttons() {
        const bool idle = !context_.busy();
        generate_->setEnabled(idle && context_.ready());
        rebuild_->setEnabled(idle && context_.ready() && used_);
        clear_->setEnabled(idle && used_);
        note_->setText(!context_.ready() ? tr("Import the game first.") : !context_.settings.get().enhanced ? tr("The enhanced picture is switched off, so the game does not use these images now.") : QString());
        note_->setVisible(!note_->text().isEmpty());
    }

    // "progress <done> <total> <text>"
    void show_progress(const QString& line) {
        if (!line.startsWith("progress ")) return;
        bool ok_done = false, ok_total = false;
        const int done = line.section(' ', 1, 1).toInt(&ok_done), total = line.section(' ', 2, 2).toInt(&ok_total);
        if (!ok_done || !ok_total || total <= 0) return;
        bar_->setRange(0, total);
        bar_->setValue(std::clamp(done, 0, total));
        step_->setText(step_->fontMetrics().elidedText(tr("%1 of %2").arg(done).arg(total) + "   " + line.section(' ', 3), Qt::ElideMiddle, std::max(100, bar_->width())));
    }

    void run(const QString& command) {
        if (context_.busy()) return;
        if (!context_.settings.flush()) return; // the images depend on the settings; the window says why
        const bool clearing = command == "--clear-enhancement-cache";
        banner_->clear();
        stopped_ = false;
        bar_->setRange(0, 0);
        step_->clear();
        for (auto* w : std::initializer_list<QWidget*>{bar_, step_}) w->show();
        stop_->setVisible(!clearing);
        stop_->setEnabled(true);
        context_.begin_job();
        if (!clearing) stop_->setFocus();
        process_ = run_tool(this, context_.services.game_binary, context_.game_arguments({command}), [this, clearing](const ToolResult& r) {
            process_ = nullptr;
            for (auto* w : std::initializer_list<QWidget*>{bar_, step_, stop_}) w->hide();
            context_.end_job();
            generate_->setFocus();
            if (!r.started) banner_->show_message(Tone::Bad, tr("The game program could not be started"), qs(context_.services.game_binary) + "\n" + r.output);
            else if (stopped_) banner_->show_message(Tone::Info, tr("Stopped"), tr("The finished images are kept. The next run goes on from here."));
            else if (r.crashed || r.exit_code) {
                QStringList lines;
                for (const auto& l : r.output.split('\n')) if (!l.startsWith("progress ") && !l.trimmed().isEmpty()) lines << l;
                banner_->show_message(Tone::Bad, clearing ? tr("The cache was not cleared") : tr("The images could not be made"), last_lines(lines.join('\n'), 4));
            } else banner_->show_message(Tone::Good, clearing ? tr("The cache is empty") : tr("All images are ready"));
            measure_size();
        }, [this](const QString& line) { show_progress(line); });
    }

    Context& context_;
    Banner* banner_;
    QLabel *size_, *step_, *note_;
    QPushButton *generate_, *rebuild_, *clear_, *stop_;
    QProgressBar* bar_;
    QPointer<QProcess> process_;
    bool stopped_ = false, used_ = false, measuring_ = false;
};
} // namespace

QWidget* make_cache_page(Context& context) { return new CacheView(context); }
} // namespace ijh::launcher
