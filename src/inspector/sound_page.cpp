#include "inspector/describe.h"
#include "inspector/pages.h"
#include "inspector/player.h"
#include "launcher/theme.h"
#include <set>
#include <QMouseEvent>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

namespace ijh::inspector {
namespace {
using launcher::theme;
QString time_text(double s) { return QString("%1:%2").arg(int(s) / 60).arg(s - int(s) / 60 * 60, 6, 'f', 3, QChar('0')); }

// The whole sound. A click moves the position.
class WaveView : public QWidget {
public:
    WaveView() {
        setMinimumHeight(140);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName("Waveform");
    }
    std::function<void(double)> on_seek, on_hover;
    void set_sound(std::shared_ptr<const Sound> s) { sound_ = std::move(s); at_ = 0; picture_ = {}; update(); }
    void set_message(const QString& m) { message_ = m; update(); }
    void set_position(double seconds) {
        if (x_of(seconds) == x_of(at_)) return;
        at_ = seconds;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        if (!sound_ || sound_->pcm.empty()) {
            p.fillRect(rect(), theme().surface);
            p.setPen(theme().muted);
            p.drawText(rect(), Qt::AlignCenter, sound_ ? "This sound is empty" : message_);
        } else {
            const QSize wanted = size() * devicePixelRatioF();
            if (picture_.size() != wanted || dark_ != theme().dark) draw(wanted);
            p.drawPixmap(rect(), picture_);
            p.setPen(QPen(theme().focus, 2));
            p.drawLine(x_of(at_), 0, x_of(at_), height());
        }
        p.setPen(theme().border);
        p.drawRect(rect().adjusted(0, 0, -1, -1));
    }
    void mousePressEvent(QMouseEvent* e) override { seek(e); }
    void mouseMoveEvent(QMouseEvent* e) override { if (e->buttons() & Qt::LeftButton) seek(e); }

private:
    void seek(QMouseEvent* e) { if (sound_ && on_seek) on_seek(std::clamp(e->position().x() / std::max(width(), 1), 0.0, 1.0) * sound_->seconds()); }
    int x_of(double s) const { return sound_ && sound_->seconds() > 0 ? int(s / sound_->seconds() * width()) : 0; }
    void draw(QSize size) {
        dark_ = theme().dark;
        picture_ = QPixmap(size);
        picture_.fill(theme().surface);
        QPainter p(&picture_);
        const double middle = size.height() / 2.0, scale = middle * 0.95 / 32768;
        p.setPen(theme().border);
        p.drawLine(QPointF(0, middle), QPointF(size.width(), middle));
        p.setPen(theme().accent_text);
        const auto& peaks = sound_->peaks;
        const auto& pcm = sound_->pcm;
        for (int x = 0; x < size.width(); ++x) {
            Sound::Peak peak{INT16_MAX, INT16_MIN};
            if (peaks.size() >= size_t(size.width())) {
                for (size_t i = peaks.size() * size_t(x) / size_t(size.width()); i < std::max(peaks.size() * size_t(x + 1) / size_t(size.width()), size_t(1)); ++i) peak = {std::min(peak.low, peaks[i].low), std::max(peak.high, peaks[i].high)};
            } else {
                const size_t from = pcm.size() * size_t(x) / size_t(size.width()), to = std::min(std::max(pcm.size() * size_t(x + 1) / size_t(size.width()), from + 1), pcm.size());
                for (size_t i = from; i < to; ++i) peak = {std::min(peak.low, pcm[i]), std::max(peak.high, pcm[i])};
            }
            p.drawLine(QPointF(x, middle - peak.high * scale), QPointF(x, middle - peak.low * scale));
        }
    }
    std::shared_ptr<const Sound> sound_;
    QString message_;
    QPixmap picture_;
    bool dark_ = false;
    double at_ = 0;
};

class SoundPage : public PageBase {
public:
    explicit SoundPage(Session& session) : PageBase(session), list_(new EntryList("sounds")), wave_(new WaveView), facts_(new FactView), users_(new QTreeWidget),
        play_(tool_button("Play", "play", "Play or stop (Space)", true)), loop_(tool_button("Repeat", nullptr, "Begin again at the end", true)), time_(new QLabel), problem_(new QLabel) {
        auto* volume = new QSlider(Qt::Horizontal);
        volume->setRange(0, 100);
        volume->setValue(70);
        volume->setMaximumWidth(140);
        volume->setAccessibleName("Volume");
        volume->setToolTip("Volume");
        play_->setProperty("play_button", true);
        problem_->setWordWrap(true);
        problem_->hide();
        users_->setHeaderHidden(true);
        users_->setRootIsDecorated(false);
        users_->setAccessibleName("Named by");
        auto* bar = new QWidget;
        auto* row = new QHBoxLayout(bar);
        row->setContentsMargins(0, 0, 0, 0);
        row->addWidget(play_);
        row->addWidget(loop_);
        row->addWidget(time_);
        row->addStretch(1);
        row->addWidget(small_label("Volume"));
        row->addWidget(volume);
        arrange(list_, column({wave_, problem_, bar}, 0), column({facts_, small_label("Named by"), users_}, 0));
        connect(list_, &EntryList::chosen, this, [this](const QString& key) { open(key.toStdString()); });
        connect(play_, &QToolButton::toggled, this, [this](bool on) { on ? start(at_) : stop(); });
        connect(loop_, &QToolButton::toggled, this, [this] { if (play_->isChecked()) start(player_.position()); });
        connect(volume, &QSlider::valueChanged, this, [this](int v) { player_.set_volume(v); });
        connect(&timer_, &QTimer::timeout, this, [this] {
            if (!player_.playing()) { at_ = 0; play_->setChecked(false); return; }
            at_ = player_.position();
            show_time();
        });
        connect(users_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { emit session_.show_requested(item->text(0), 0); });
        wave_->on_seek = [this](double s) { at_ = s; if (play_->isChecked()) start(s); show_time(); };
        connect(&session_, &Session::opened, this, [this] { fill(); });
        connect(&session_, &Session::report_changed, this, [this] { show_users(); });
        fill();
    }
    void show_resource(const QString& path, int) override {
        if (path.isEmpty() || !list_->select(path.toStdString())) if (!list_->current()) list_->select_first();
    }
    void leave() override { play_->setChecked(false); }

protected:
    void keyPressEvent(QKeyEvent* e) override { e->key() == Qt::Key_Space ? play_->toggle() : PageBase::keyPressEvent(e); }

private:
    void fill() {
        play_->setChecked(false);
        list_->set_entries(session_.library() ? entries_of(*session_.library(), {ResourceType::sound}) : std::vector<Entry>{});
        if (session_.library()) return;
        path_.clear();
        sound_.reset();
        wave_->set_sound(nullptr);
        wave_->set_message("No game is open");
        facts_->show_facts({});
        users_->clear();
    }
    void open(const std::string& path) {
        const Resource* resource = session_.library() ? session_.library()->find(path) : nullptr;
        if (!resource) return;
        play_->setChecked(false);
        path_ = path;
        struct Loaded { std::shared_ptr<const Sound> sound; Facts facts; std::string error; };
        session_.run(this, ticket_, [resource](const std::shared_ptr<const Library>& library, const std::atomic<bool>&) {
            Loaded l{nullptr, describe(*library, *resource).facts, {}};
            const auto blob = library->read(library, *resource, l.error);
            if (blob) l.sound = decode_wav(blob->data, l.error);
            if (!l.sound) return l;
            l.facts.group("Sound");
            l.facts.add("Length", time_text(l.sound->seconds()));
            l.facts.add("Rate", QString("%1 Hz").arg(l.sound->rate));
            l.facts.add("Channels", l.sound->channels == 1 ? "one" : "two");
            l.facts.add("Samples", QString("%1 bits, %2").arg(l.sound->bits).arg(l.sound->coding));
            const auto level = [](double v) { return v > 0 ? QString("%1 dB").arg(20 * std::log10(v), 0, 'f', 1) : QString("silent"); };
            l.facts.add("Loudest", level(l.sound->loudest));
            l.facts.add("Average", level(l.sound->average));
            return l;
        }, [this](Loaded l) {
            sound_ = std::move(l.sound);
            at_ = 0;
            facts_->show_facts(l.facts);
            wave_->set_message(text(l.error));
            wave_->set_sound(sound_);
            play_->setEnabled(sound_ != nullptr);
            show_time();
        });
        show_users();
    }
    void start(double from) {
        std::string error;
        const bool ok = player_.play(sound_, from, loop_->isChecked(), error);
        problem_->setVisible(!ok);
        problem_->setText(QString::fromStdString("This sound cannot be played: " + error));
        play_->setText(ok ? "Stop" : "Play");
        if (ok) timer_.start(16);
        else play_->setChecked(false);
    }
    void stop() {
        timer_.stop();
        player_.stop();
        play_->setText("Play");
        show_time();
    }
    void show_time() {
        wave_->set_position(at_);
        time_->setText(sound_ ? time_text(at_) + " of " + time_text(sound_->seconds()) : QString());
    }
    void show_users() {
        users_->clear();
        if (!session_.report() || path_.empty()) return;
        std::set<std::string> names;
        for (const Reference* r : session_.report()->references.used_by(path_)) names.insert(r->from);
        for (const auto& name : names) new QTreeWidgetItem(users_, {text(name)});
    }
    EntryList* list_;
    WaveView* wave_;
    FactView* facts_;
    QTreeWidget* users_;
    QToolButton *play_, *loop_;
    QLabel *time_, *problem_;
    std::shared_ptr<const Sound> sound_;
    Player player_;
    QTimer timer_;
    double at_ = 0;
    std::string path_;
    Ticket ticket_;
};
} // namespace
PageBase* make_sound_page(Session& session) { return new SoundPage(session); }
} // namespace ijh::inspector
