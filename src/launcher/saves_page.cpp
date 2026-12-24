#include <QCoreApplication>
#include <QDateTime>
#include <QListWidget>
#include "launcher/media_picker.h"
#include "launcher/pages.h"
#include "launcher/saves.h"
#include "launcher/theme.h"

namespace fs = std::filesystem;
namespace ijh::launcher {
namespace {
QString date(std::time_t time) { return time ? QLocale().toString(QDateTime::fromSecsSinceEpoch(time), QLocale::ShortFormat) : QString("–"); }

class SavesView : public Page {
    Q_DECLARE_TR_FUNCTIONS(SavesPage)
public:
    explicit SavesView(Context& context) : Page(tr("Saves")), context_(context) {
        banner_ = new Banner;
        body->addWidget(banner_);
        auto* card = new Card(tr("Saved games"));
        auto* list = new QWidget;
        list->setObjectName("slots");
        slots_ = new QVBoxLayout(list);
        slots_->setContentsMargins(0, 0, 0, 0);
        slots_->setSpacing(10);
        empty_ = text_label(tr("No saved games yet. Play the game, or import saves from another installation."), "muted");
        empty_->setObjectName("no_saves");
        card->body->addWidget(list);
        card->body->addWidget(empty_);
        import_ = button(tr("Import saves…"), "disc");
        import_->setObjectName("import_saves");
        auto* open = button(tr("Open save folder"), "folder");
        card->body->addLayout(button_row({import_, open}));
        body->addWidget(card);

        auto* automatic = new Card(tr("Automatic saves"));
        std::vector<Option<int>> counts{{tr("Off"), 0}};
        for (const int n : {1, 3, 5, 10}) counts.push_back({tr("Keep the last %n", nullptr, n), n});
        auto* autosaves = bind_choice(context, &Settings::autosaves, counts, [](int n) { return tr("Keep the last %n", nullptr, n); });
        autosaves->setObjectName("autosaves");
        automatic->add_row(tr("Save at level changes"), tr("They are kept apart from your own six saves. The original game has none."), autosaves);
        auto* automatic_list = new QWidget;
        automatic_slots_ = new QVBoxLayout(automatic_list);
        automatic_slots_->setContentsMargins(0, 0, 0, 0);
        automatic_slots_->setSpacing(10);
        automatic->body->addWidget(automatic_list);
        body->addWidget(automatic);

        auto* backups = new Card(tr("Backups"));
        backup_list_ = new QListWidget;
        backup_list_->setObjectName("backups");
        backup_list_->setAccessibleName(tr("Backups"));
        scroll_by_touch(backup_list_);
        no_backups_ = text_label(tr("No backups yet."), "muted");
        backups->body->addWidget(backup_list_);
        backups->body->addWidget(no_backups_);
        backup_ = button(tr("Back up now"));
        backup_->setObjectName("backup");
        restore_ = button(tr("Restore selected…"));
        restore_->setObjectName("restore");
        auto* open_backups = button(tr("Open backup folder"), "folder");
        backups->body->addLayout(button_row({backup_, restore_, open_backups}));
        body->addWidget(backups);

        auto* place = new Card(tr("Save folder"));
        folder_ = text_label({}, "facts");
        folder_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        place->body->addWidget(folder_);
        auto* change = button(tr("Change…"));
        standard_ = button(tr("Use the standard folder"));
        place->body->addLayout(button_row({change, standard_}));
        body->addWidget(place);

        connect(import_, &QPushButton::clicked, this, [this] {
            choose_folder(this, tr("Choose the game folder or save folder to import from"), [this](const fs::path& from) { import(from); });
        });
        connect(open, &QPushButton::clicked, this, [this] { open_folder(context_.save_dir()); });
        connect(open_backups, &QPushButton::clicked, this, [this] { open_folder(context_.backup_dir()); });
        connect(backup_list_, &QListWidget::currentRowChanged, this, [this](int row) { restore_->setEnabled(row >= 0); });
        connect(backup_, &QPushButton::clicked, this, [this] {
            work([save = context_.save_dir(), to = context_.backup_dir()] { return saves::backup(save, to); }, tr("Backup made"));
        });
        connect(restore_, &QPushButton::clicked, this, [this] {
            const int row = backup_list_->currentRow();
            if (row < 0) return;
            const auto chosen = backups_[size_t(row)];
            ask(this, tr("Restore this backup?"), tr("Your saves go back to %1. The present saves are backed up first.").arg(date(chosen.time)), tr("Restore"), [this, from = chosen.folder] {
                work([from, save = context_.save_dir(), to = context_.backup_dir()] { return saves::restore(from, save, to); }, tr("Backup restored"));
            });
        });
        connect(change, &QPushButton::clicked, this, [this] {
            choose_folder(this, tr("Choose the save folder"), [this](const fs::path& dir) {
                if (!context_.set_save_dir(dir)) banner_->show_message(Tone::Bad, tr("The save folder cannot be in the original game folder"), tr("That folder is never changed. To use the saves in it, choose Import saves."));
            });
        });
        connect(standard_, &QPushButton::clicked, this, [this] { context_.settings.change([](Settings& s) { s.save_dir.clear(); }); });
        connect(&context_, &Context::installation_changed, this, [this] { refresh(); });
        connect(&context_.settings, &SettingsStore::changed, this, [this] { if (context_.save_dir() != shown_dir_) refresh(); });
        refresh();
    }

    void import(const fs::path& from) {
        const auto run = [this, from](bool replace) {
            work([from, replace, save = context_.save_dir(), to = context_.backup_dir()] { return saves::import(from, save, to, replace); }, tr("Saves imported"));
        };
        if (saves::fits(from, context_.save_dir())) return run(false);
        ask(this, tr("Replace your saves?"), tr("The game has only six places for saves, and not enough are free. Saves in %1 take the places with the same number. Yours are backed up first.").arg(qs(from)), tr("Import"), [run] { run(true); });
    }

protected:
    void showEvent(QShowEvent* e) override { refresh(); Page::showEvent(e); }

private:
    template <class Work> void work(Work job, const QString& headline) {
        if (context_.busy()) return;
        run_async(context_, this, std::move(job), [this, headline](const saves::Outcome& r) {
            refresh();
            if (r.game_running) return banner_->show_message(Tone::Warn, tr("The game is running"), tr("Close it first, then try again."));
            if (!r) return banner_->show_message(Tone::Bad, tr("Nothing was changed"), QString::fromStdString(r.error));
            QStringList lines{tr("%n saved games", nullptr, r.copied)};
            QStringList damaged;
            for (const int n : r.damaged) damaged << QString::number(n + 1);
            if (!damaged.isEmpty()) lines << tr("Damaged and left out: %1").arg(damaged.join(", "));
            if (!r.backup.empty()) lines << tr("Backup: %1").arg(qs(r.backup));
            banner_->show_message(damaged.isEmpty() ? Tone::Good : Tone::Warn, headline, lines.join('\n'));
        });
    }

    QWidget* slot_row(const saves::Slot& s) {
        auto* box = new QWidget;
        box->setObjectName("slot");
        auto* row = new QHBoxLayout(box);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(14);
        auto* picture = new QLabel;
        picture->setFixedSize(64, 64);
        if (const auto& t = s.thumbnail; !t.rgba.empty()) {
            const QImage image(reinterpret_cast<const uchar*>(t.rgba.data()), t.width, t.height, t.width * 4, QImage::Format_RGBA8888);
            auto pixmap = QPixmap::fromImage(image.scaled(picture->size() * devicePixelRatioF(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            pixmap.setDevicePixelRatio(devicePixelRatioF());
            picture->setPixmap(pixmap);
        } else picture->setPixmap(icon("warning", theme().bad).pixmap(QSize(40, 40), devicePixelRatioF()));
        picture->setAlignment(Qt::AlignCenter);
        row->addWidget(picture);
        auto* words = new QVBoxLayout;
        words->setSpacing(2);
        words->addStretch(1);
        const QString name = s.name.empty() ? tr("Without a name") : QString::fromLatin1(s.name.c_str());
        words->addWidget(text_label(s.automatic() ? name : QString("%1.  %2").arg(s.number + 1).arg(name), "rowtitle"));
        QStringList facts;
        if (!s.level.empty()) facts << QString::fromLatin1(s.level.c_str());
        if (s.levels) facts << tr("%n levels visited", nullptr, s.levels);
        facts << date(s.time) << human_size(s.bytes);
        words->addWidget(text_label(facts.join("  ·  "), "muted"));
        if (!s.problem.empty()) {
            auto* problem = text_label(tr("Damaged: %1").arg(QString::fromStdString(s.problem)));
            problem->setStyleSheet("color: " + theme().bad.name());
            words->addWidget(problem);
        }
        words->addStretch(1);
        row->addLayout(words, 1);
        if (!s.own) {
            auto* badge = new QLabel(tr("From the disc"));
            badge->setObjectName("badge");
            row->addWidget(badge, 0, Qt::AlignVCenter);
        }
        return box;
    }

    void refresh() {
        shown_dir_ = context_.save_dir();
        const auto found = saves::list(shown_dir_, context_.state.installation ? context_.state.installation->game_dir : fs::path());
        for (auto* list : {slots_, automatic_slots_}) while (auto* item = list->takeAt(0)) { delete item->widget(); delete item; }
        for (const auto& s : found) {
            auto* list = s.automatic() ? automatic_slots_ : slots_;
            if (list->count() || s.automatic()) { auto* line = new QFrame; line->setObjectName("line"); list->addWidget(line); }
            list->addWidget(slot_row(s));
        }
        for (auto* list : {slots_, automatic_slots_}) list->parentWidget()->setVisible(list->count() > 0);
        empty_->setVisible(slots_->count() == 0);

        backups_ = saves::list_backups(context_.backup_dir());
        backup_list_->clear();
        for (const auto& b : backups_) {
            auto* item = new QListWidgetItem((b.time ? date(b.time) : qs(b.folder.filename())) + "   " + tr("%n saved games", nullptr, b.saves) + (b.automatic ? "   " + tr("(made automatically)") : QString()), backup_list_);
            item->setSizeHint({0, 42});
        }
        backup_list_->setFixedHeight(std::max(1, int(std::min<size_t>(5, backups_.size()))) * 42 + 8);
        backup_list_->setVisible(!backups_.empty());
        no_backups_->setVisible(backups_.empty());
        restore_->setEnabled(backup_list_->currentRow() >= 0);
        backup_->setEnabled(std::ranges::any_of(found, [](const saves::Slot& s) { return s.own && !s.automatic(); }));
        folder_->setText(qs(shown_dir_));
        standard_->setEnabled(!context_.settings.get().save_dir.empty());
    }

    Context& context_;
    Banner* banner_;
    QVBoxLayout *slots_, *automatic_slots_;
    QLabel *empty_, *no_backups_, *folder_;
    QListWidget* backup_list_;
    QPushButton *import_, *backup_, *restore_, *standard_;
    fs::path shown_dir_;
    std::vector<saves::Backup> backups_;
};
} // namespace

QWidget* make_saves_page(Context& context) { return new SavesView(context); }
} // namespace ijh::launcher
