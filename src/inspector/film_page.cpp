#include "inspector/describe.h"
#include "inspector/film.h"
#include "inspector/pages.h"
#include <set>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

namespace ijh::inspector {
namespace {
class FilmPage : public PageBase {
public:
    explicit FilmPage(Session& session) : PageBase(session), list_(new EntryList("films")), view_(new ImageView), facts_(new FactView), users_(new QTreeWidget), play_(tool_button("Play", "play", "Play or stop (Space)", true)),
        slider_(new QSlider(Qt::Horizontal)), number_(new QLabel), problem_(new QLabel) {
        auto* back = tool_button({}, "previous", "Previous frame (,)");
        auto* next = tool_button({}, "next", "Next frame (.)");
        slider_->setAccessibleName("Frame");
        slider_->setRange(0, 0);
        number_->setMinimumWidth(150);
        problem_->hide();
        problem_->setWordWrap(true);
        users_->setHeaderHidden(true);
        users_->setRootIsDecorated(false);
        users_->setAccessibleName("Named by");
        auto* bar = new QWidget;
        auto* row = new QHBoxLayout(bar);
        row->setContentsMargins(0, 0, 0, 0);
        for (auto* w : std::initializer_list<QWidget*>{play_, back, next}) row->addWidget(w);
        row->addWidget(slider_, 1);
        row->addWidget(number_);
        arrange(list_, column({view_->zoom_controls(), view_, problem_, bar}, 1), column({facts_, small_label("Named by"), users_}, 0));
        connect(list_, &EntryList::chosen, this, [this](const QString& key) { open(key.toStdString()); });
        connect(play_, &QToolButton::toggled, this, [this](bool on) { play(on); });
        connect(back, &QToolButton::clicked, this, [this] { step(-1); });
        connect(next, &QToolButton::clicked, this, [this] { step(1); });
        connect(slider_, &QSlider::valueChanged, this, [this](int i) { request(i); });
        connect(slider_, &QSlider::sliderMoved, this, [this] { play_->setChecked(false); });
        connect(&timer_, &QTimer::timeout, this, [this] { tick(); });
        connect(view_, &PanView::hovered, this, [this](QPointF p) { emit status(QString("%1, %2").arg(int(p.x())).arg(int(p.y()))); });
        connect(users_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { emit session_.show_requested(item->text(0), 0); });
        connect(&session_, &Session::opened, this, [this] { fill(); });
        connect(&session_, &Session::report_changed, this, [this] { show_users(); });
        fill();
    }
    void show_resource(const QString& path, int) override {
        if (path.isEmpty() || !list_->select(path.toStdString())) if (!list_->current()) list_->select_first();
    }
    void leave() override { play_->setChecked(false); }

protected:
    void keyPressEvent(QKeyEvent* e) override {
        switch (e->key()) {
        case Qt::Key_Space: return play_->toggle();
        case Qt::Key_Comma: return step(-1);
        case Qt::Key_Period: return step(1);
        default: PageBase::keyPressEvent(e);
        }
    }

private:
    void fill() {
        play_->setChecked(false);
        list_->set_entries(session_.library() ? entries_of(*session_.library(), {ResourceType::movie}) : std::vector<Entry>{});
        if (session_.library()) { if (!list_->count()) view_->set_message("This copy of the game has no films"); return; }
        film_.reset();
        path_.clear();
        view_->set_message("No game is open");
        facts_->show_facts({});
        users_->clear();
    }
    void open(const std::string& path) {
        const auto& library = session_.library();
        const Resource* resource = library ? library->find(path) : nullptr;
        if (!resource) return;
        play_->setChecked(false);
        frame_ticket_.cancel();
        path_ = path;
        struct Loaded { std::shared_ptr<Film> film; Facts facts; std::string error; };
        session_.run(this, ticket_, [resource](const std::shared_ptr<const Library>& lib, const std::atomic<bool>&) {
            Loaded l{nullptr, describe(*lib, *resource).facts, {}};
            if (const auto file = lib->loose_path(*resource)) l.film = Film::open(*file, l.error);
            else l.error = "Films inside of archives cannot be played. Export the file first.";
            if (!l.film) return l;
            l.facts.group("Film");
            l.facts.add("Pixels", QString("%1 x %2").arg(l.film->width()).arg(l.film->height()));
            l.facts.add("Frames", l.film->frames());
            l.facts.add("Frame time", QString("%1 ms, %2 per second").arg(l.film->frame_ms(), 0, 'f', 1).arg(1000 / l.film->frame_ms(), 0, 'f', 2));
            l.facts.add("Length", QString("%1 s").arg(l.film->frames() * l.film->frame_ms() / 1000, 0, 'f', 1));
            const auto& sound = l.film->sound();
            l.facts.add("Sound", sound ? QString("%1 Hz, %2, %3 s").arg(sound->rate).arg(sound->channels == 1 ? "one channel" : "two channels").arg(sound->seconds(), 0, 'f', 1) : QString("none"));
            return l;
        }, [this](Loaded l) {
            film_ = std::move(l.film);
            facts_->show_facts(l.facts);
            fresh_ = true;
            play_->setEnabled(film_ != nullptr);
            {
                const QSignalBlocker quiet(slider_);
                slider_->setRange(0, film_ ? std::max(film_->frames() - 1, 0) : 0);
                slider_->setValue(0);
            }
            if (film_) request(0);
            else view_->set_message(text(l.error));
        });
        show_users();
    }
    void request(int index) {
        if (!film_) return;
        number_->setText(QString("%1 of %2   %3 s").arg(index + 1).arg(film_->frames()).arg(index * film_->frame_ms() / 1000, 0, 'f', 2));
        if (timer_.isActive() && frame_ticket_.active()) return; // too slow for the film: leave frames out
        session_.run(this, frame_ticket_, [film = film_, index](const auto&, const std::atomic<bool>& stop) { return film->frame(index, stop); }, [this, index](QImage image) {
            if (image.isNull()) { view_->set_message(QString("Frame %1 is damaged").arg(index)); return; }
            view_->set_image(image, !fresh_);
            fresh_ = false;
        });
    }
    void step(int by) { play_->setChecked(false); slider_->setValue(slider_->value() + by); }
    void play(bool on) {
        play_->setText(on ? "Stop" : "Play");
        timer_.stop();
        player_.stop();
        problem_->hide();
        if (!on || !film_) { if (on) play_->setChecked(false); return; }
        if (slider_->value() >= slider_->maximum()) slider_->setValue(0);
        first_ms_ = slider_->value() * film_->frame_ms();
        if (film_->sound()) {
            std::string error;
            if (!player_.play(film_->sound(), first_ms_ / 1000, false, error)) {
                problem_->setText(QString::fromStdString("The film plays without sound: " + error));
                problem_->show();
            }
        }
        clock_.start();
        timer_.start(8);
    }
    void tick() {
        const double ms = player_.playing() ? player_.position() * 1000 : first_ms_ + double(clock_.nsecsElapsed()) * 1e-6;
        const int index = int(ms / film_->frame_ms());
        if (index > slider_->maximum()) { play_->setChecked(false); return; }
        slider_->setValue(index);
    }
    void show_users() {
        users_->clear();
        if (!session_.report() || path_.empty()) return;
        std::set<std::string> names;
        for (const Reference* r : session_.report()->references.used_by(path_)) names.insert(r->from);
        for (const auto& name : names) new QTreeWidgetItem(users_, {text(name)});
    }
    EntryList* list_;
    ImageView* view_;
    FactView* facts_;
    QTreeWidget* users_;
    QToolButton* play_;
    QSlider* slider_;
    QLabel *number_, *problem_;
    std::shared_ptr<Film> film_;
    Player player_;
    QTimer timer_;
    QElapsedTimer clock_;
    double first_ms_ = 0;
    bool fresh_ = true;
    std::string path_;
    Ticket ticket_, frame_ticket_;
};
} // namespace
PageBase* make_film_page(Session& session) { return new FilmPage(session); }
} // namespace ijh::inspector
