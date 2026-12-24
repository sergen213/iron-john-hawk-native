#include "inspector/describe.h"
#include "inspector/pages.h"
#include "launcher/theme.h"
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

namespace ijh::inspector {
using namespace formats;
namespace {
constexpr double steps_per_second = 72.0 / 5; // the game's clock

struct Loaded {
    std::shared_ptr<const Library> keep; // the sprite points into its data
    std::optional<Sprite> sprite;
    std::vector<Frame> frames; // of one direction
    Facts facts;
    int direction = 0;
    std::string error;
};

// Coordinates: the object stands at 0, 0.
class AnimationView : public PanView {
public:
    bool shadow = true, origin = true, box = false, body = false, points = false, onion = false, alpha = false;
    void show_frames(const Loaded* loaded, bool keep) {
        loaded_ = loaded;
        area_ = {};
        if (loaded) for (const Frame& f : loaded->frames) area_ |= QRect(f.body_at, f.body.size()) | QRect(f.shadow_at, f.shadow.size());
        if (area_.isEmpty()) { set_content({}, false); set_message("This direction shows nothing"); return; }
        set_content(area_.adjusted(-8, -8, 8, 8), keep);
    }
    void show_frame(int index) { index_ = index; update(); }

protected:
    void paint_content(QPainter& p, const QRectF& visible) override {
        p.save();
        p.resetTransform();
        paint_backdrop(p, QRectF(to_view(visible.topLeft()), to_view(visible.bottomRight())), alpha ? Backdrop::Dark : backdrop_);
        p.restore();
        const int count = int(loaded_->frames.size());
        if (index_ >= count) return;
        p.setRenderHint(QPainter::SmoothPixmapTransform, zoom() < 1);
        if (onion && count > 1)
            for (const int by : {-2, 2, -1, 1}) {
                const int other = index_ + by;
                if (other < 0 || other >= count) continue;
                p.setOpacity(std::abs(by) == 1 ? 0.4 : 0.2);
                draw_flat(p, loaded_->frames[size_t(other)], by < 0 ? QColor("#ff5b4f") : QColor("#4fa8ff"));
                p.setOpacity(1);
            }
        const Frame& f = loaded_->frames[size_t(index_)];
        if (alpha) return draw_flat(p, f, Qt::white);
        if (shadow && !f.shadow.isNull()) p.drawImage(f.shadow_at, f.shadow);
        if (!f.body.isNull()) p.drawImage(f.body_at, f.body);
    }
    void paint_over(QPainter& p) override {
        if (index_ >= int(loaded_->frames.size())) return;
        const Frame& f = loaded_->frames[size_t(index_)];
        const SpriteFrame& data = loaded_->sprite->frame(loaded_->direction, index_);
        const auto rect = [&](const QRect& r) { return QRectF(to_view(QPointF(r.topLeft())), QSizeF(r.size()) * zoom()); };
        p.setBrush(Qt::NoBrush);
        if (box) {
            p.setPen(QPen(QColor("#ff5b4f"), 1));
            if (!f.body.isNull()) p.drawRect(rect({f.body_at, f.body.size()}));
            p.setPen(QPen(QColor("#9a86ff"), 1, Qt::DashLine));
            if (shadow && !f.shadow.isNull()) p.drawRect(rect({f.shadow_at, f.shadow.size()}));
        }
        if (const FramePart* c = body_of(data); body && c) { // a cylinder: circles on the floor and above, seen as the level shows them
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(QColor("#3ddc84"), 1.5));
            const QPointF at = to_view({0, 0});
            const double r = c->radius * zoom(), h = c->height * zoom();
            p.drawEllipse(at, r, r);
            p.setPen(QPen(QColor("#3ddc84"), 1, Qt::DashLine));
            p.drawEllipse(at - QPointF(0, h), r, r);
            p.drawLine(at - QPointF(r, 0), at - QPointF(r, h));
            p.drawLine(at + QPointF(r, 0), at + QPointF(r, -h));
        }
        if (points)
            for (const FramePart& part : data.parts) {
                if (part.kind != FramePart::Kind::point) continue;
                const QPointF at = to_view(QPointF(part.x, part.y - part.z));
                p.setPen(QPen(Qt::black, 3));
                p.drawEllipse(at, 4, 4);
                p.setPen(QPen(QColor("#ffcf40"), 1.5));
                p.drawEllipse(at, 4, 4);
                p.drawText(at + QPointF(8, 4), QString("point %1").arg(part.id));
            }
        if (origin) {
            const QPointF at = to_view({0, 0});
            for (const auto& pen : {QPen(QColor(0, 0, 0, 160), 3), QPen(QColor("#ffcf40"), 1)}) {
                p.setPen(pen);
                p.drawLine(at - QPointF(10, 0), at + QPointF(10, 0));
                p.drawLine(at - QPointF(0, 10), at + QPointF(0, 10));
            }
        }
    }

private:
    static void draw_flat(QPainter& p, const Frame& f, const QColor& color) {
        if (f.body.isNull()) return;
        QImage flat = f.body.copy();
        QPainter q(&flat);
        q.setCompositionMode(QPainter::CompositionMode_SourceIn);
        q.fillRect(flat.rect(), color);
        q.end();
        p.drawImage(f.body_at, flat);
    }
    const Loaded* loaded_ = nullptr;
    QRect area_;
    int index_ = 0;
};

class AnimationPage : public PageBase {
public:
    explicit AnimationPage(Session& session) : PageBase(session), list_(new EntryList("animations")), view_(new AnimationView), facts_(new FactView), palette_(new PaletteView),
        direction_(choice("Direction", {})), speed_(choice("Speed", {"0.1 x", "0.25 x", "0.5 x", "14.4 steps/s (original)", "2 x", "4 x"})), play_(tool_button("Play", "play", "Play or stop (Space)", true)), slider_(new QSlider(Qt::Horizontal)), number_(new QLabel) {
        direction_->setObjectName("direction");
        speed_->setObjectName("speed");
        speed_->setCurrentIndex(3);
        play_->setObjectName("tool");
        slider_->setAccessibleName("Frame");
        slider_->setMinimumWidth(80);
        number_->setMinimumWidth(80);
        view_->setObjectName("animation");
        auto* backdrop = choice("Background", backdrop_names);
        auto* bar = new QWidget;
        const auto option = [this](const char* name, const char* tip, bool AnimationView::* flag) {
            auto* b = tool_button(name, nullptr, tip, true);
            b->setChecked(view_->*flag);
            connect(b, &QToolButton::toggled, this, [this, flag](bool on) { view_->*flag = on; view_->update(); });
            return b;
        };
        bar->setLayout(flow({view_->zoom_controls(), direction_, backdrop, option("Shadow", "The shadow on the floor", &AnimationView::shadow), option("Origin", "Where the object stands", &AnimationView::origin),
                             option("Bounds", "Borders of picture and shadow", &AnimationView::box), option("Body", "The cylinder for collisions", &AnimationView::body), option("Points", "Named places such as the muzzle", &AnimationView::points),
                             option("Onion skin", "The two frames before (red) and after (blue)", &AnimationView::onion), option("Alpha", "Only what is visible, in white", &AnimationView::alpha)}, 0));
        auto* back = tool_button({}, "previous", "Previous frame (,)");
        auto* next = tool_button({}, "next", "Next frame (.)");
        auto* compare = tool_button("Compare enlarged", "enhance", "This animation on the enhancement page");
        auto* transport = new QWidget;
        auto* row = new QHBoxLayout(transport);
        row->setContentsMargins(0, 0, 0, 0);
        for (auto* w : std::initializer_list<QWidget*>{play_, back, next}) row->addWidget(w);
        row->addWidget(slider_, 1);
        row->addWidget(number_);
        row->addWidget(speed_);
        row->addWidget(compare);
        arrange(list_, column({bar, view_, transport}, 1), column({facts_, palette_}, 0));

        timer_.setTimerType(Qt::PreciseTimer);
        connect(&timer_, &QTimer::timeout, this, [this] { tick(); });
        connect(play_, &QToolButton::toggled, this, [this](bool on) { play(on); });
        connect(speed_, &QComboBox::currentIndexChanged, this, [this] { if (timer_.isActive()) play(true); });
        connect(back, &QToolButton::clicked, this, [this] { step(-1); });
        connect(next, &QToolButton::clicked, this, [this] { step(1); });
        connect(slider_, &QSlider::valueChanged, this, [this](int i) { show_frame(i); });
        connect(direction_, &QComboBox::currentIndexChanged, this, [this](int d) { if (d >= 0) open(path_, d); });
        connect(backdrop, &QComboBox::currentIndexChanged, this, [this](int i) { view_->set_backdrop(Backdrop(i)); });
        connect(compare, &QToolButton::clicked, this, [this] { if (!path_.empty()) emit session_.show_on_requested(int(PageId::Enhancement), QString::fromStdString(path_)); });
        connect(list_, &EntryList::chosen, this, [this](const QString& key) { open(key.toStdString(), -1); });
        connect(view_, &PanView::hovered, this, [this](QPointF p) { emit status(QString("%1, %2 from the origin").arg(std::floor(p.x())).arg(std::floor(p.y()))); });
        connect(&session_, &Session::opened, this, [this] { fill(); });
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
        list_->set_entries(session_.library() ? entries_of(*session_.library(), {ResourceType::sprite}) : std::vector<Entry>{});
        if (session_.library()) return;
        view_->set_message("No game is open");
        view_->show_frames(nullptr, false);
        loaded_ = {};
        facts_->show_facts({});
        palette_->set_colors({});
    }
    void open(const std::string& path, int direction) { // -1: another file; stays with the direction if it has it
        const Resource* resource = session_.library() ? session_.library()->find(path) : nullptr;
        if (!resource) return;
        const bool same = path == path_;
        path_ = path;
        session_.run(this, ticket_, [resource, wanted = direction < 0 ? std::max(direction_->currentIndex(), 0) : direction](const std::shared_ptr<const Library>& library, const std::atomic<bool>& stop) {
            Loaded l{library, {}, {}, describe(*library, *resource).facts, 0, {}};
            l.sprite = load_sprite(library->files, resource->path, l.error);
            if (!l.sprite) return l;
            l.direction = wanted < l.sprite->directions ? wanted : 0;
            for (int i = 0; i < l.sprite->frame_count && !stop; ++i) {
                auto frame = make_frame(*l.sprite, l.direction, i, l.error);
                l.frames.push_back(frame ? std::move(*frame) : Frame{});
            }
            return l;
        }, [this, same](Loaded l) {
            loaded_ = std::move(l);
            const int directions = loaded_.sprite ? loaded_.sprite->directions : 0, count = int(loaded_.frames.size());
            {
                const QSignalBlocker quiet(direction_), quiet_too(slider_);
                direction_->clear();
                for (int d = 0; d < directions; ++d) direction_->addItem(directions == 1 ? QString("one direction") : QString("%1 %2").arg(d).arg(d < 8 ? direction_names[d] : ""));
                direction_->setCurrentIndex(loaded_.direction);
                direction_->setEnabled(directions > 1);
                slider_->setRange(0, std::max(count - 1, 0));
                if (!same) slider_->setValue(0);
            }
            std::vector<QRgb> colors;
            if (loaded_.sprite && loaded_.sprite->palette)
                for (const uint16_t c : *loaded_.sprite->palette) { const uint32_t v = rgba_from_555(c); colors.push_back(qRgb(int(v & 255), int(v >> 8 & 255), int(v >> 16 & 255))); }
            palette_->set_colors(std::move(colors));
            if (!loaded_.sprite) { view_->set_content({}, false); view_->set_message(text(loaded_.error)); facts_->show_facts(loaded_.facts); return; }
            view_->show_frames(&loaded_, same);
            show_frame(slider_->value());
        });
    }
    void show_frame(int index) {
        view_->show_frame(index);
        const int count = int(loaded_.frames.size());
        number_->setText(count ? QString("%1 of %2").arg(index + 1).arg(count) : QString());
        if (!loaded_.sprite || index >= count) return;
        if (timer_.isActive()) return; // the numbers would only flicker
        Facts f;
        const SpriteFrame& data = loaded_.sprite->frame(loaded_.direction, index);
        f.group(QString("Frame %1").arg(index));
        f.add("Duration", QString("1 step = 5 of 72 ticks = %1 ms").arg(1000 / steps_per_second, 0, 'f', 1));
        f.add("Begins at", QString("%1 ms").arg(index * 1000 / steps_per_second, 0, 'f', 0));
        f.add("Moves object", QString("%1, %2, height %3").arg(data.move_x).arg(data.move_y).arg(data.move_z));
        for (const FramePart& part : data.parts) switch (part.kind) {
            case FramePart::Kind::picture: {
                const SpritePicture& p = loaded_.sprite->pictures[size_t(part.picture)];
                f.add("Picture", QString("%1: %2 x %3 at %4, %5%6").arg(part.picture).arg(p.width).arg(p.height).arg(part.x).arg(part.y).arg(part.mirrored ? ", mirrored" : ""));
                f.add("Origin", QString("%1, %2").arg(p.origin_x).arg(p.origin_y));
                f.add("Coding", coding_name(p.coding));
                break;
            }
            case FramePart::Kind::sound: f.add("Sound", part.sound); break;
            case FramePart::Kind::body: f.add("Body", QString("radius %1, height %2").arg(part.radius).arg(part.height)); break;
            case FramePart::Kind::point: f.add(QString("Point %1").arg(part.id), QString("%1, %2, height %3").arg(part.x).arg(part.y).arg(part.z)); break;
            }
        if (const auto at = size_t(loaded_.direction * loaded_.sprite->frame_count + index); at < loaded_.sprite->shadow_refs.size())
            f.add("Shadow", loaded_.sprite->shadow_refs[at].picture < 0 ? QString("none") : QString("%1 at %2, %3").arg(loaded_.sprite->shadow_refs[at].picture).arg(loaded_.sprite->shadow_refs[at].x).arg(loaded_.sprite->shadow_refs[at].y));
        f.insert(f.end(), loaded_.facts.begin(), loaded_.facts.end());
        facts_->show_facts(f);
    }
    void step(int by) {
        play_->setChecked(false);
        if (const int count = int(loaded_.frames.size())) slider_->setValue((slider_->value() + by + count) % count);
    }
    void play(bool on) {
        play_->setText(on ? "Stop" : "Play");
        play_->setChecked(on);
        timer_.stop();
        if (!on) { show_frame(slider_->value()); return; }
        static constexpr double factors[] = {0.1, 0.25, 0.5, 1, 2, 4};
        rate_ = steps_per_second * factors[speed_->currentIndex()];
        first_ = slider_->value();
        clock_.start();
        timer_.start(std::max(int(500 / rate_), 4)); // twice per step, so that a late timer never shows
    }
    void tick() {
        if (const int count = int(loaded_.frames.size())) slider_->setValue(int((first_ + qint64(double(clock_.nsecsElapsed()) * 1e-9 * rate_)) % count));
    }
    EntryList* list_;
    AnimationView* view_;
    FactView* facts_;
    PaletteView* palette_;
    QComboBox *direction_, *speed_;
    QToolButton* play_;
    QSlider* slider_;
    QLabel* number_;
    Loaded loaded_;
    std::string path_;
    QTimer timer_;
    QElapsedTimer clock_;
    double rate_ = steps_per_second;
    qint64 first_ = 0;
    Ticket ticket_;
};
} // namespace
PageBase* make_animation_page(Session& session) { return new AnimationPage(session); }
} // namespace ijh::inspector
