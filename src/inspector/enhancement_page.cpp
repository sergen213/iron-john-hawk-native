#include "enhance/enlarge.h"
#include "inspector/describe.h"
#include "inspector/pages.h"
#include <QCheckBox>
#include <QHeaderView>
#include <QElapsedTimer>
#include <QInputDialog>
#include <QMouseEvent>
#include <QSlider>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <sstream>

namespace ijh::inspector {
using namespace formats;
namespace {
const QStringList algorithm_names{"None (blocks)", "Smooth (Lanczos)", "Sharp (edge directed)", "xBRZ"};
const QStringList kind_names{"Background", "Sprite", "Scenery", "Interface", "Shadow"};

struct Options {
    int algorithm = int(Upscaler::Xbrz), factor = 4, kind = -1; // kind -1: the one that fits the file
    bool soft = true;
    double gamma = 1, contrast = 1, saturation = 1, sharpness = 0;
    std::string save() const { std::ostringstream s; s << algorithm << ' ' << factor << ' ' << kind << ' ' << soft << ' ' << gamma << ' ' << contrast << ' ' << saturation << ' ' << sharpness; return s.str(); }
    static std::optional<Options> load(const std::string& text) {
        Options o;
        std::istringstream s(text);
        if (!(s >> o.algorithm >> o.factor >> o.kind >> o.soft >> o.gamma >> o.contrast >> o.saturation >> o.sharpness)) return std::nullopt;
        if (o.algorithm < 0 || o.algorithm > 3 || o.factor < 2 || o.factor > 4 || o.kind < -1 || o.kind >= enhance::kKinds) return std::nullopt;
        return o;
    }
};

struct Original { // a picture as the enlarger takes it
    int w = 0, h = 0;
    std::vector<uint32_t> pixels, context;
    enhance::Kind kind = enhance::Kind::Sprite;
    Facts facts;
    int directions = 1, frames = 1, tiles = 0;
    std::string error;
};

Original load(const Library& library, const Resource& resource, int direction, int frame, int tile, bool shadow) {
    Original o;
    const std::string path = normalise_name(resource.path);
    const auto take = [&](const Image& image) { o.w = image.width; o.h = image.height; o.pixels = image.rgba; };
    o.facts.group("Original");
    o.facts.add("File", path);
    if (resource.type == ResourceType::level) {
        const auto data = load_level(library.files, path.substr(0, path.size() - 1) + "txt", o.error);
        const LevelMap* map = data ? data->level.map(0) : nullptr;
        if (!map) { if (o.error.empty()) o.error = "the level has no map"; return o; }
        std::vector<int> used;
        for (int i = 0; i < int(map->cells.size()); ++i) if (map->cells[size_t(i)]) used.push_back(i);
        o.tiles = int(used.size());
        if (used.empty()) { o.error = "the map is empty"; return o; }
        const int cell = used[size_t(std::clamp(tile, 0, o.tiles - 1))], left = cell % map->width * map->tile_width, top = cell / map->width * map->tile_height;
        std::vector<std::string> problems;
        const Image whole = compose_map(library.files, data->level, problems);
        if (whole.rgba.empty()) { o.error = "the map cannot be drawn"; return o; }
        constexpr int border = enhance::kBorder;
        const auto cut = [&](int margin) {
            std::vector<uint32_t> out;
            out.reserve(size_t(map->tile_width + 2 * margin) * size_t(map->tile_height + 2 * margin));
            for (int y = -margin; y < map->tile_height + margin; ++y) for (int x = -margin; x < map->tile_width + margin; ++x)
                out.push_back(whole.rgba[size_t(std::clamp(top + y, 0, whole.height - 1)) * size_t(whole.width) + size_t(std::clamp(left + x, 0, whole.width - 1))]);
            return out;
        };
        o.w = map->tile_width; o.h = map->tile_height;
        o.pixels = cut(0);
        o.context = cut(border);
        o.kind = enhance::Kind::Background;
        o.facts.add("Tile", QString("%1 of %2, at %3, %4 of the map").arg(std::clamp(tile, 0, o.tiles - 1) + 1).arg(o.tiles).arg(left).arg(top));
    } else if (resource.type == ResourceType::sprite) {
        const auto sprite = load_sprite(library.files, path, o.error);
        if (!sprite) return o;
        o.directions = sprite->directions;
        o.frames = sprite->frame_count;
        direction = std::clamp(direction, 0, std::max(o.directions - 1, 0));
        frame = std::clamp(frame, 0, std::max(o.frames - 1, 0));
        o.facts.add("Frame", QString("%1 of direction %2, %3").arg(frame).arg(direction).arg(direction < 8 ? direction_names[direction] : ""));
        if (shadow) {
            const auto at = size_t(direction * sprite->frame_count + frame);
            const int number = at < sprite->shadow_refs.size() ? sprite->shadow_refs[at].picture : -1;
            if (number < 0) { o.error = "This frame has no shadow"; return o; }
            if (const auto image = to_image(sprite->shadows[size_t(number)], nullptr, o.error)) take(*image);
            for (auto& p : o.pixels) p = p >> 24 ? 0xff000000u : 0;
            o.kind = enhance::Kind::Shadow;
        } else if (const auto image = compose_frame(*sprite, direction, frame, false, o.error)) take(image->image);
    } else if (resource.type == ResourceType::picture) {
        const auto tga = load_picture(library.files, path, o.error);
        if (!tga) return o;
        const bool key = tga->has_key();
        take(tga->to_image(key));
        o.kind = key ? enhance::Kind::Interface : enhance::Kind::Background;
    } else if (const auto image = picture_of(library.files, resource, o.error)) {
        take(*image);
        o.kind = enhance::Kind::Interface;
    }
    if (o.pixels.empty() && o.error.empty()) o.error = "There is nothing to draw";
    o.facts.add("Pixels", QString("%1 x %2").arg(o.w).arg(o.h));
    return o;
}

// The colour settings of the game, as its shader applies them to the finished picture (src/renderer/shaders/sprite.frag).
void grade(std::vector<uint32_t>& pixels, int w, int h, const Options& o) {
    if (o.gamma == 1 && o.contrast == 1 && o.saturation == 1 && o.sharpness == 0) return;
    const auto source = pixels;
    const auto channel = [](uint32_t p, int c) { return float(p >> (8 * c) & 255) / 255; };
    std::array<uint8_t, 1025> curve; // contrast and gamma
    for (size_t i = 0; i < curve.size(); ++i) curve[i] = uint8_t(std::pow(std::clamp((double(i) / 1024 - 0.5) * o.contrast + 0.5, 0.0, 1.0), 1 / o.gamma) * 255 + 0.5);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const size_t i = size_t(y) * size_t(w) + size_t(x);
        if (!(source[i] >> 24)) continue;
        std::array<float, 3> c;
        for (int k = 0; k < 3; ++k) {
            c[size_t(k)] = channel(source[i], k);
            if (o.sharpness <= 0) continue;
            const std::array<float, 4> n{channel(source[x + 1 < w ? i + 1 : i], k), channel(source[x ? i - 1 : i], k), channel(source[y + 1 < h ? i + size_t(w) : i], k), channel(source[y ? i - size_t(w) : i], k)};
            const float mean = (n[0] + n[1] + n[2] + n[3]) / 4;
            c[size_t(k)] = std::clamp(c[size_t(k)] + (c[size_t(k)] - mean) * 1.5f * float(o.sharpness), std::min(c[size_t(k)], std::ranges::min(n)), std::max(c[size_t(k)], std::ranges::max(n)));
        }
        const float grey = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
        uint32_t out = source[i] & 0xff000000u;
        for (int k = 0; k < 3; ++k) out |= uint32_t(curve[size_t(std::clamp(grey + (c[size_t(k)] - grey) * float(o.saturation), 0.0f, 1.0f) * 1024)]) << (8 * k);
        pixels[i] = out;
    }
}
QImage image_of(const std::vector<uint32_t>& pixels, int w, int h) {
    return pixels.empty() ? QImage() : QImage(reinterpret_cast<const uchar*>(pixels.data()), w, h, qsizetype(w) * 4, QImage::Format_RGBA8888).convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

class CompareView : public PanView {
public:
    enum class Mode { Split, Beside, Original, Enlarged, Difference };
    void set_images(QImage original, QImage enlarged, bool keep) {
        const bool same = keep && original.size() == original_.size();
        original_ = std::move(original);
        enlarged_ = std::move(enlarged);
        difference_ = {};
        arrange(same);
    }
    void set_mode(Mode m) { const bool other = (m == Mode::Beside) != (mode_ == Mode::Beside); mode_ = m; arrange(!other); }

protected:
    double fit_limit() const override { return 16; }
    void paint_content(QPainter& p, const QRectF& visible) override {
        const QRectF one(QPointF(0, 0), QSizeF(original_.size()));
        const auto ground = [&](const QRectF& r) {
            const QRectF part = r & visible;
            if (part.isEmpty()) return;
            p.save();
            p.resetTransform();
            paint_backdrop(p, QRectF(to_view(part.topLeft()), to_view(part.bottomRight())), backdrop_);
            p.restore();
        };
        const auto draw = [&](const QRectF& to, const QImage& image, bool blocks) {
            const double shown = zoom() * original_.width() / std::max(image.width(), 1) * devicePixelRatioF();
            p.setRenderHint(QPainter::SmoothPixmapTransform, !blocks || shown < 1);
            p.drawImage(to, image);
        };
        switch (mode_) {
        case Mode::Split: {
            const double at = one.width() * split_;
            ground(one);
            p.save();
            p.setClipRect(QRectF(0, 0, at, one.height()));
            draw(one, original_, true);
            p.setClipRect(QRectF(at, 0, one.width() - at, one.height()));
            draw(one, enlarged_, zoom() * original_.width() >= 2.0 * enlarged_.width());
            p.restore();
            break;
        }
        case Mode::Beside:
            ground(one);
            draw(one, original_, true);
            ground(one.translated(one.width() + gap, 0));
            draw(one.translated(one.width() + gap, 0), enlarged_, zoom() * original_.width() >= 2.0 * enlarged_.width());
            break;
        case Mode::Original: ground(one); draw(one, original_, true); break;
        case Mode::Enlarged: ground(one); draw(one, enlarged_, zoom() * original_.width() >= 2.0 * enlarged_.width()); break;
        case Mode::Difference:
            if (difference_.isNull()) make_difference();
            draw(one, difference_, false);
            break;
        }
    }
    void paint_over(QPainter& p) override {
        if (mode_ != Mode::Split) return;
        const double x = to_view({original_.width() * split_, 0}).x();
        p.setPen(QPen(QColor(0, 0, 0, 150), 3));
        p.drawLine(QPointF(x, 0), QPointF(x, height()));
        p.setPen(QPen(Qt::white, 1));
        p.drawLine(QPointF(x, 0), QPointF(x, height()));
        p.setBrush(Qt::white);
        p.setRenderHint(QPainter::Antialiasing);
        p.drawEllipse(QPointF(x, height() / 2.0), 6, 6);
        const auto label = [&](double left, const QString& t) { p.fillRect(QRectF(left, 6, p.fontMetrics().horizontalAdvance(t) + 12, p.fontMetrics().height() + 6), QColor(10, 12, 20, 200)); p.setPen(Qt::white); p.drawText(QPointF(left + 6, 9 + p.fontMetrics().ascent()), t); };
        label(x - p.fontMetrics().horizontalAdvance("Original") - 18, "Original");
        label(x + 6, "Enlarged");
    }
    void mousePressEvent(QMouseEvent* e) override {
        moving_ = mode_ == Mode::Split && !original_.isNull() && std::abs(e->position().x() - to_view({original_.width() * split_, 0}).x()) < 8;
        if (!moving_) PanView::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (moving_) { split_ = std::clamp(to_content(e->position()).x() / original_.width(), 0.0, 1.0); update(); return; }
        PanView::mouseMoveEvent(e);
        if (!original_.isNull() && !(e->buttons() & Qt::LeftButton)) setCursor(mode_ == Mode::Split && std::abs(e->position().x() - to_view({original_.width() * split_, 0}).x()) < 8 ? Qt::SplitHCursor : Qt::CrossCursor);
    }
    void mouseReleaseEvent(QMouseEvent* e) override { if (moving_) moving_ = false; else PanView::mouseReleaseEvent(e); }

private:
    static constexpr double gap = 12;
    void arrange(bool keep) {
        if (original_.isNull()) { set_content({}, false); return; }
        set_content(QRectF(0, 0, mode_ == Mode::Beside ? original_.width() * 2 + gap : original_.width(), original_.height()), keep);
    }
    void make_difference() {
        const QImage blocks = original_.scaled(enlarged_.size(), Qt::IgnoreAspectRatio, Qt::FastTransformation);
        difference_ = QImage(enlarged_.size(), QImage::Format_RGB32);
        for (int y = 0; y < blocks.height(); ++y) {
            const auto *a = reinterpret_cast<const QRgb*>(blocks.constScanLine(y)), *b = reinterpret_cast<const QRgb*>(enlarged_.constScanLine(y));
            auto* to = reinterpret_cast<QRgb*>(difference_.scanLine(y));
            const auto d = [](int p, int q) { return std::min(std::abs(p - q) * 2, 255); };
            for (int x = 0; x < blocks.width(); ++x) to[x] = qRgb(d(qRed(a[x]), qRed(b[x])), d(qGreen(a[x]), qGreen(b[x])), d(qBlue(a[x]), qBlue(b[x])));
        }
    }
    QImage original_, enlarged_, difference_;
    Mode mode_ = Mode::Split;
    double split_ = 0.5;
    bool moving_ = false;
};

struct Measure { int algorithm, factor; double ms; };
double enlarge_ms(const Original& o, const Options& options, enhance::Kind kind, std::vector<uint32_t>* result) {
    QElapsedTimer clock;
    clock.start();
    auto out = enhance::enlarge({o.pixels.data(), o.w, o.h, o.w}, o.context, options.factor, Upscaler(options.algorithm), kind, options.soft);
    const double ms = double(clock.nsecsElapsed()) * 1e-6;
    if (result) *result = std::move(out);
    return ms;
}

class EnhancementPage : public PageBase {
public:
    explicit EnhancementPage(Session& session) : PageBase(session), list_(new EntryList("pictures")), view_(new CompareView), algorithm_(choice("Algorithm", algorithm_names)), factor_(choice("Factor", {"2 x", "3 x", "4 x"})), kind_(choice("Treated as", {})),
        soft_(new QCheckBox("Soft edges")), shadow_(new QCheckBox("Shadow")), direction_(new QSlider(Qt::Horizontal)), frame_(new QSlider(Qt::Horizontal)), tile_(new QSlider(Qt::Horizontal)), presets_(choice("Saved settings", {})), facts_(new FactView), table_(new QTreeWidget) {
        algorithm_->setObjectName("algorithm");
        factor_->setObjectName("factor");
        kind_->addItem("Automatic kind");
        kind_->addItems(kind_names);
        auto* mode = choice("Comparison", {"Split", "Side by side", "Original", "Enlarged", "Difference"});
        mode->setObjectName("comparison");
        auto* backdrop = choice("Background", backdrop_names);
        auto* bar = new QWidget;
        bar->setLayout(flow({view_->zoom_controls(), mode, algorithm_, factor_, kind_, backdrop, soft_, shadow_}, 0));
        rows_ = {row("Direction", direction_), row("Frame", frame_), row("Tile", tile_)};
        auto* below = new QWidget;
        auto* below_layout = new QHBoxLayout(below);
        below_layout->setContentsMargins(0, 0, 0, 0);
        for (auto* r : rows_) below_layout->addWidget(r, 1);

        auto* settings = new QWidget;
        auto* column_layout = new QVBoxLayout(settings);
        column_layout->setContentsMargins(0, 6, 0, 0);
        column_layout->addWidget(small_label("Colours of the finished picture"));
        const auto percent = [](int low, int high, int start) {
            auto* s = new QSlider(Qt::Horizontal);
            s->setRange(low, high);
            s->setValue(start);
            return s;
        };
        gamma_ = percent(50, 200, 100);
        contrast_ = percent(50, 200, 100);
        saturation_ = percent(0, 200, 100);
        sharpness_ = percent(0, 100, 0);
        for (const auto& [name, slider] : {std::pair{"Gamma", gamma_}, {"Contrast", contrast_}, {"Saturation", saturation_}, {"Sharpness", sharpness_}}) column_layout->addWidget(row(name, slider));
        auto* reset = tool_button("Neutral colours", nullptr, "Sets the four values back");
        auto* save = tool_button("Save as…", "saves", "Keeps these settings under a name, apart from the settings of the game");
        auto* remove = tool_button("Delete", nullptr, "Deletes the chosen saved settings");
        auto* presets_row = new QWidget;
        presets_row->setLayout(flow({reset, presets_, save, remove}, 0));
        column_layout->addWidget(presets_row);
        column_layout->addWidget(facts_, 1);
        auto* measure = tool_button("Measure all", nullptr, "Enlarges this picture with every algorithm and factor");
        measure->setProperty("measure", true);
        table_->setHeaderLabels({"Algorithm", "Factor", "Time", "Speed"});
        table_->setRootIsDecorated(false);
        table_->setAccessibleName("Speed of the algorithms");
        table_->setObjectName("speeds");
        table_->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
        table_->header()->setStretchLastSection(false);
        auto* tabs = new QTabWidget;
        tabs->addTab(settings, "Settings");
        tabs->addTab(column({measure, table_}, 1), "Speed");
        arrange(list_, column({bar, view_, below}, 1), tabs);

        delay_.setSingleShot(true);
        delay_.setInterval(60);
        connect(&delay_, &QTimer::timeout, this, [this] { enlarge(true); });
        connect(list_, &EntryList::chosen, this, [this](const QString& key) { path_ = key.toStdString(); load_original(false); });
        for (auto* s : {direction_, frame_, tile_}) connect(s, &QSlider::valueChanged, this, [this] { load_original(true); });
        connect(shadow_, &QCheckBox::toggled, this, [this] { load_original(false); });
        for (auto* c : {algorithm_, factor_, kind_}) connect(c, &QComboBox::currentIndexChanged, this, [this] { enlarge(true); });
        connect(soft_, &QCheckBox::toggled, this, [this] { enlarge(true); });
        for (auto* s : {gamma_, contrast_, saturation_, sharpness_}) connect(s, &QSlider::valueChanged, this, [this] { delay_.start(); });
        connect(mode, &QComboBox::currentIndexChanged, this, [this](int i) { view_->set_mode(CompareView::Mode(i)); });
        connect(backdrop, &QComboBox::currentIndexChanged, this, [this](int i) { view_->set_backdrop(Backdrop(i)); });
        connect(reset, &QToolButton::clicked, this, [this] { gamma_->setValue(100); contrast_->setValue(100); saturation_->setValue(100); sharpness_->setValue(0); });
        connect(measure, &QToolButton::clicked, this, [this] { measure_all(); });
        connect(save, &QToolButton::clicked, this, [this] { save_preset(); });
        connect(remove, &QToolButton::clicked, this, [this] {
            auto all = session_.settings.section("enhancement_presets");
            all.erase(presets_->currentData().toString().toStdString());
            store_presets(all, {});
        });
        connect(presets_, &QComboBox::activated, this, [this](int i) { if (i > 0) if (const auto o = Options::load(session_.settings.section("enhancement_presets")[presets_->itemData(i).toString().toStdString()])) apply(*o); });
        connect(&session_, &Session::opened, this, [this] { fill(); });
        store_presets(session_.settings.section("enhancement_presets"), {});
        apply(Options{});
        fill();
    }
    void show_resource(const QString& path, int) override {
        if (path.isEmpty() || !list_->select(path.toStdString())) if (!list_->current()) list_->select_first();
    }

private:
    static QWidget* row(const QString& name, QSlider* slider) {
        auto* box = new QWidget;
        auto* layout = new QHBoxLayout(box);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* label = small_label(name);
        auto* value = new QLabel(QString::number(slider->value()));
        value->setMinimumWidth(28);
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        slider->setAccessibleName(name);
        slider->setMinimumWidth(60);
        connect(slider, &QSlider::valueChanged, value, [value](int v) { value->setText(QString::number(v)); });
        label->setMinimumWidth(66);
        layout->addWidget(label);
        layout->addWidget(slider, 1);
        layout->addWidget(value);
        return box;
    }
    Options options() const {
        return {algorithm_->currentIndex(), factor_->currentIndex() + 2, kind_->currentIndex() - 1, soft_->isChecked(), gamma_->value() / 100.0, contrast_->value() / 100.0, saturation_->value() / 100.0, sharpness_->value() / 100.0};
    }
    void apply(const Options& o) {
        {
            std::vector<std::unique_ptr<QSignalBlocker>> quiet;
            for (QObject* w : std::initializer_list<QObject*>{algorithm_, factor_, kind_, soft_}) quiet.push_back(std::make_unique<QSignalBlocker>(w));
            algorithm_->setCurrentIndex(o.algorithm);
            factor_->setCurrentIndex(o.factor - 2);
            kind_->setCurrentIndex(o.kind + 1);
            soft_->setChecked(o.soft);
        }
        gamma_->setValue(int(std::lround(o.gamma * 100)));
        contrast_->setValue(int(std::lround(o.contrast * 100)));
        saturation_->setValue(int(std::lround(o.saturation * 100)));
        sharpness_->setValue(int(std::lround(o.sharpness * 100)));
        enlarge(true);
    }
    void store_presets(const std::map<std::string, std::string>& all, const QString& current) {
        if (all != session_.settings.section("enhancement_presets")) {
            session_.settings.set_section("enhancement_presets", all);
            if (!session_.save_settings()) facts_->show_facts([&] { Facts f; f.add("Problem", "The settings cannot be written to " + qs(session_.settings_file())); return f; }());
        }
        const QSignalBlocker quiet(presets_);
        presets_->clear();
        presets_->addItem(all.empty() ? "No saved settings" : "Saved settings");
        for (const auto& [name, value] : all) presets_->addItem(QString::fromStdString(name), QString::fromStdString(name));
        presets_->setCurrentIndex(std::max(presets_->findData(current), 0));
    }
    void save_preset() {
        auto* ask = new QInputDialog(this);
        ask->setObjectName("preset_name");
        ask->setAttribute(Qt::WA_DeleteOnClose);
        ask->setWindowTitle("Save settings");
        ask->setLabelText("Name");
        ask->setTextValue(presets_->currentData().toString());
        connect(ask, &QInputDialog::textValueSelected, this, [this](const QString& text) {
            QString name = text.simplified();
            name.remove('=').remove('[').remove(']').remove(';').remove('#'); // signs of the settings file
            if (name.isEmpty()) return;
            auto all = session_.settings.section("enhancement_presets");
            all[name.toStdString()] = options().save();
            store_presets(all, name);
        });
        ask->open();
    }
    void fill() {
        std::vector<Entry> entries;
        if (session_.library()) entries = entries_of(*session_.library(), {ResourceType::level, ResourceType::sprite, ResourceType::picture, ResourceType::sprite_picture, ResourceType::font});
        list_->set_entries(std::move(entries));
        if (session_.library()) return;
        original_.reset();
        view_->set_images({}, {}, false);
        view_->set_message("No game is open");
        facts_->show_facts({});
    }
    void load_original(bool keep) {
        const Resource* resource = session_.library() ? session_.library()->find(path_) : nullptr;
        if (!resource) return;
        shadow_->setVisible(resource->type == ResourceType::sprite);
        session_.run(this, ticket_, [resource, d = direction_->value(), f = frame_->value(), t = tile_->value(), shadow = shadow_->isChecked()](const std::shared_ptr<const Library>& library, const std::atomic<bool>&) {
            return std::make_shared<const Original>(load(*library, *resource, d, f, t, shadow));
        }, [this, keep](std::shared_ptr<const Original> o) {
            original_ = std::move(o);
            const int last[] = {original_->directions - 1, original_->frames - 1, original_->tiles - 1};
            QSlider* sliders[] = {direction_, frame_, tile_};
            for (size_t i = 0; i < 3; ++i) {
                const QSignalBlocker quiet(sliders[i]);
                sliders[i]->setRange(0, std::max(last[i], 0));
                rows_[i]->setVisible(last[i] > 0);
                rows_[i]->findChildren<QLabel*>().last()->setText(QString::number(sliders[i]->value()));
            }
            table_->clear();
            enlarge(keep);
        });
    }
    enhance::Kind kind_of(const Original& o, const Options& wanted) const { return wanted.kind < 0 ? o.kind : enhance::Kind(wanted.kind); }
    void enlarge(bool keep) {
        if (!original_) return;
        if (!original_->error.empty()) { view_->set_images({}, {}, false); view_->set_message(text(original_->error)); facts_->show_facts(original_->facts); return; }
        struct Result { QImage original, enlarged; Facts facts; };
        session_.run(this, enlarge_ticket_, [o = original_, wanted = options(), kind = kind_of(*original_, options())](const auto&, const std::atomic<bool>&) {
            std::vector<uint32_t> out;
            const double ms = enlarge_ms(*o, wanted, kind, &out);
            const int w = o->w * wanted.factor, h = o->h * wanted.factor;
            Result r{image_of(o->pixels, o->w, o->h), {}, o->facts};
            QElapsedTimer clock;
            clock.start();
            grade(out, w, h, wanted);
            const double colors = double(clock.nsecsElapsed()) * 1e-6;
            r.enlarged = image_of(out, w, h);
            r.facts.group("Enlarged");
            r.facts.add("Pixels", QString("%1 x %2").arg(w).arg(h));
            r.facts.add("Treated as", kind_names[int(kind)]);
            r.facts.add("Memory", QString("%1, was %2").arg(human_size(out.size() * 4), human_size(o->pixels.size() * 4)));
            r.facts.add("Time", QString("%1 ms on one processor").arg(ms, 0, 'f', 2));
            r.facts.add("Speed", QString("%1 million pixels per second").arg(w * double(h) / 1000 / std::max(ms, 0.001), 0, 'f', 1));
            if (colors > 0.05) r.facts.add("Colours", QString("%1 ms here; the game does this on the graphics card").arg(colors, 0, 'f', 1));
            return r;
        }, [this, keep](Result r) {
            view_->set_images(std::move(r.original), std::move(r.enlarged), keep);
            facts_->show_facts(r.facts);
        });
    }
    void measure_all() {
        if (!original_ || !original_->error.empty()) return;
        table_->clear();
        new QTreeWidgetItem(table_, {"Measuring…"});
        session_.run(this, measure_ticket_, [o = original_, base = options(), kind = kind_of(*original_, options())](const auto&, const std::atomic<bool>& stop) {
            std::vector<Measure> list;
            for (int a = 0; a < algorithm_names.size(); ++a)
                for (int f = 2; f <= 4 && !stop; ++f) {
                    Options one = base;
                    one.algorithm = a;
                    one.factor = f;
                    double best = 1e9, total = 0; // the best of several runs: others disturb the clock
                    for (int i = 0; i < 5 && total < 200; ++i) { const double ms = enlarge_ms(*o, one, kind, nullptr); best = std::min(best, ms); total += ms; }
                    list.push_back({a, f, best});
                }
            return list;
        }, [this, o = original_](std::vector<Measure> list) {
            table_->clear();
            for (const Measure& m : list)
                new QTreeWidgetItem(table_, {algorithm_names[m.algorithm].section(" (", 0, 0), QString("%1 x").arg(m.factor), QString("%1 ms").arg(m.ms, 0, 'f', 2), QString("%1 MP/s").arg(o->w * double(o->h) * m.factor * m.factor / 1000 / std::max(m.ms, 0.001), 0, 'f', 0)});
        });
    }
    EntryList* list_;
    CompareView* view_;
    QComboBox *algorithm_, *factor_, *kind_;
    QCheckBox *soft_, *shadow_;
    QSlider *direction_, *frame_, *tile_, *gamma_, *contrast_, *saturation_, *sharpness_;
    QComboBox* presets_;
    FactView* facts_;
    QTreeWidget* table_;
    std::array<QWidget*, 3> rows_{};
    std::shared_ptr<const Original> original_;
    QTimer delay_;
    std::string path_;
    Ticket ticket_, enlarge_ticket_, measure_ticket_;
};
} // namespace
PageBase* make_enhancement_page(Session& session) { return new EnhancementPage(session); }
} // namespace ijh::inspector
