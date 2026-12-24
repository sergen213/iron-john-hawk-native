#include "inspector/describe.h"
#include "inspector/pages.h"
#include <QVBoxLayout>
#include <unordered_map>

namespace ijh::inspector {
namespace {
struct Loaded {
    Facts facts;
    QImage normal, opaque, alpha; // with the key left out, as stored, visible pixels white
    std::optional<QPoint> origin;
    std::vector<QRgb> colors; // most used first
    std::string error;
};
QImage alpha_picture(const QImage& image) {
    QImage out(image.size(), QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) {
        const auto* from = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        auto* to = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < image.width(); ++x) { const int a = qAlpha(from[x]); to[x] = qRgb(a, a, a); }
    }
    return out;
}
std::vector<QRgb> most_used(const QImage& image, size_t& different) {
    std::unordered_map<QRgb, int> counts;
    for (int y = 0; y < image.height(); ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) if (qAlpha(line[x]) == 255) ++counts[line[x]];
    }
    different = counts.size();
    std::vector<std::pair<int, QRgb>> order;
    for (const auto& [color, n] : counts) order.emplace_back(n, color);
    const size_t keep = std::min<size_t>(order.size(), 128);
    std::ranges::partial_sort(order, order.begin() + ptrdiff_t(keep), std::greater{});
    std::vector<QRgb> colors;
    for (size_t i = 0; i < keep; ++i) colors.push_back(order[i].second);
    return colors;
}
Loaded load(const Library& library, const Resource& resource) {
    Loaded l;
    l.facts = describe(library, resource).facts;
    const auto picture = picture_of(library.files, resource, l.error);
    if (!picture) return l;
    l.normal = to_qimage(*picture);
    l.opaque = l.normal;
    const auto data = library.files.read(resource.path).value_or(formats::Bytes{});
    std::string error;
    if (resource.type == ResourceType::picture) {
        if (const auto tga = formats::parse_tga(data, error)) l.opaque = to_qimage(tga->to_image(false));
    } else if (resource.type == ResourceType::sprite_picture) {
        if (const auto p = formats::parse_rle(data, error)) l.origin = QPoint(p->origin_x, p->origin_y);
    }
    if (l.normal.isNull()) return l;
    l.alpha = alpha_picture(l.normal);
    size_t different = 0;
    l.colors = most_used(l.normal, different);
    l.facts.group("Colours");
    l.facts.add("Different", different);
    l.facts.add("Shown below", QString("the %1 most used").arg(l.colors.size()));
    return l;
}

class PicturePage : public PageBase {
public:
    explicit PicturePage(Session& session) : PageBase(session), list_(new EntryList("pictures")), view_(new ImageView), facts_(new FactView), palette_(new PaletteView),
        mode_(choice("What is drawn", {"As in the game", "With the key colour", "Alpha only"})), origin_(tool_button("Origin", nullptr, "The point that lies on the drawing position", true)) {
        auto* backdrop = choice("Background", backdrop_names);
        mode_->setObjectName("mode");
        origin_->setChecked(true);
        auto* bar = new QWidget;
        bar->setLayout(flow({view_->zoom_controls(), mode_, backdrop, origin_}, 0));
        arrange(list_, column({bar, view_}, 1), column({facts_, palette_}, 0));
        connect(list_, &EntryList::chosen, this, [this](const QString& key) { open(key.toStdString()); });
        connect(mode_, &QComboBox::currentIndexChanged, this, [this] { draw(true); });
        connect(origin_, &QToolButton::toggled, this, [this] { draw(true); });
        connect(backdrop, &QComboBox::currentIndexChanged, this, [this](int i) { view_->set_backdrop(Backdrop(i)); });
        connect(view_, &PanView::hovered, this, [this](QPointF p) {
            const QPoint at(int(std::floor(p.x())), int(std::floor(p.y())));
            if (!loaded_.opaque.rect().contains(at)) { emit status({}); return; }
            const QRgb c = loaded_.opaque.pixel(at);
            const bool hidden = !qAlpha(loaded_.normal.pixel(at));
            emit status(QString("%1, %2   red %3  green %4  blue %5   0x%6%7").arg(at.x()).arg(at.y()).arg(qRed(c)).arg(qGreen(c)).arg(qBlue(c))
                            .arg((qRed(c) >> 3) << 10 | (qGreen(c) >> 3) << 5 | qBlue(c) >> 3, 4, 16, QChar('0')).arg(hidden ? "   transparent" : ""));
        });
        connect(&session_, &Session::opened, this, [this] { fill(); });
        fill();
    }
    void show_resource(const QString& path, int) override {
        if (path.isEmpty() || !list_->select(path.toStdString())) if (!list_->current()) list_->select_first();
    }

private:
    void fill() {
        list_->set_entries(session_.library() ? entries_of(*session_.library(), {ResourceType::picture, ResourceType::sprite_picture, ResourceType::font}) : std::vector<Entry>{});
        if (!session_.library()) { loaded_ = {}; facts_->show_facts({}); palette_->set_colors({}); view_->set_message("No game is open"); }
    }
    void open(const std::string& path) {
        const Resource* resource = session_.library() ? session_.library()->find(path) : nullptr;
        if (!resource) return;
        session_.run(this, ticket_, [resource](const std::shared_ptr<const Library>& library, const std::atomic<bool>&) { return load(*library, *resource); }, [this](Loaded l) {
            loaded_ = std::move(l);
            facts_->show_facts(loaded_.facts);
            palette_->set_colors(loaded_.colors);
            draw(false);
        });
    }
    void draw(bool keep) {
        if (!loaded_.error.empty()) { view_->set_message(text(loaded_.error)); return; }
        const int mode = mode_->currentIndex();
        view_->set_origin(origin_->isChecked() ? loaded_.origin : std::nullopt);
        view_->set_image(mode == 0 ? loaded_.normal : mode == 1 ? loaded_.opaque : loaded_.alpha, keep);
        if (loaded_.normal.isNull()) view_->set_message("This picture has no pixels");
    }
    EntryList* list_;
    ImageView* view_;
    FactView* facts_;
    PaletteView* palette_;
    QComboBox* mode_;
    QToolButton* origin_;
    Loaded loaded_;
    Ticket ticket_;
};
} // namespace
PageBase* make_picture_page(Session& session) { return new PicturePage(session); }
} // namespace ijh::inspector
