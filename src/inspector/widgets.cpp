#include "inspector/widgets.h"
#include "launcher/theme.h"
#include <QApplication>
#include <QClipboard>
#include <QHeaderView>
#include <QHelpEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLocale>
#include <QScrollBar>
#include <QSortFilterProxyModel>
#include <QStyledItemDelegate>
#include <QToolTip>
#include <QWheelEvent>
#include <cmath>

namespace ijh::inspector {
using launcher::theme;

namespace {
// Denser than the launcher, which is made for fingers and controllers.
constexpr const char* kSheet = R"(
* { font-size: 13px; }
QLabel#title { font-size: 20px; font-weight: 800; }
QLabel#muted { color: @muted; }
QLabel#name { font-weight: 700; font-size: 15px; }
QWidget#sidebar QToolButton { padding: 6px 8px; font-size: 14px; border-radius: 6px; }
QPushButton { padding: 5px 12px; min-height: 18px; border-radius: 5px; }
QPushButton:focus { padding: 4px 11px; }
QToolButton#tool { background: @raised; color: @text; border: 1px solid @border; border-radius: 5px; padding: 4px 7px; }
QToolButton#tool:hover { border-color: @accent_text; }
QToolButton#tool:pressed { background: @border; }
QToolButton#tool:checked { background: @accent; color: @on_accent; border-color: @accent; }
QToolButton#tool:focus { border: 2px solid @focus; padding: 3px 6px; }
QToolButton#tool:disabled { color: @muted; background: transparent; }
QLineEdit, QSpinBox, QDoubleSpinBox { background: @raised; border: 1px solid @control; border-radius: 5px; padding: 4px 6px; }
QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus { border: 2px solid @focus; padding: 3px 5px; }
QComboBox { background: @raised; color: @text; border: 1px solid @control; border-radius: 5px; padding: 4px 8px; min-height: 18px; }
QComboBox:focus { border: 2px solid @focus; padding: 3px 7px; }
QComboBox:disabled { color: @muted; border-color: @border; }
QComboBox::drop-down { border: none; width: 20px; }
QComboBox::down-arrow { image: url(@arrow); width: 12px; height: 12px; }
QComboBox QAbstractItemView::item { min-height: 24px; }
QMenu::item { padding: 6px 20px; }
QTreeView, QListView, QTableView, QPlainTextEdit, QScrollArea#facts { background: @surface; alternate-background-color: @window; border: 1px solid @border; border-radius: 5px; outline: none; }
QTreeView:focus, QListView:focus, QTableView:focus, QPlainTextEdit:focus { border: 1px solid @focus; }
QTreeView::item, QListView::item, QTableView::item { padding: 2px 4px; border: none; }
QTreeView::item:selected, QListView::item:selected, QTableView::item:selected { background: @accent; color: @on_accent; }
QTreeView::branch { background: transparent; }
QHeaderView::section { padding: 4px 6px; }
QPlainTextEdit { font-size: 12px; }
QTabWidget::pane { border: none; }
QTabBar::tab { background: transparent; color: @muted; padding: 6px 10px; border: none; border-bottom: 2px solid @border; font-weight: 600; }
QTabBar::tab:selected { color: @text; border-bottom: 2px solid @accent_text; }
QTabBar::tab:focus { color: @accent_text; }
QSlider { min-height: 22px; }
QSlider::groove:horizontal { height: 4px; }
QSlider::handle:horizontal { width: 12px; height: 12px; margin: -6px 0; border-radius: 8px; }
QSlider::handle:horizontal:focus { width: 10px; height: 10px; border: 3px solid @focus; }
QSplitter::handle { background: transparent; }
QStatusBar { background: @surface; border-top: 1px solid @border; }
QStatusBar::item { border: none; }
QProgressBar { min-height: 8px; max-height: 8px; border-radius: 4px; }
QProgressBar::chunk { border-radius: 4px; }
QCheckBox { spacing: 7px; }
QCheckBox::indicator { width: 14px; height: 14px; border: 1px solid @control; border-radius: 3px; background: @raised; }
QCheckBox::indicator:checked { background: @accent; border-color: @accent; image: url(:/art/tick.svg); }
QCheckBox:focus { color: @accent_text; }
)";

QString filled(QString sheet) {
    const auto& t = theme();
    for (const auto& [name, color] : {std::pair{"@accent_text", t.accent_text}, {"@on_accent", t.on_accent}, {"@accent", t.accent}, {"@window", t.window}, {"@surface", t.surface},
                                      {"@raised", t.raised}, {"@border", t.border}, {"@control", t.control}, {"@text", t.text}, {"@muted", t.muted}, {"@focus", t.focus}})
        sheet.replace(QLatin1String(name), color.name());
    return sheet.replace("@arrow", t.dark ? ":/art/arrow-light.svg" : ":/art/arrow-dark.svg");
}

class FlowLayout : public QLayout {
public:
    explicit FlowLayout(int margin) { setContentsMargins(margin, margin, margin, margin); }
    ~FlowLayout() override { while (auto* item = takeAt(0)) delete item; }
    void addItem(QLayoutItem* item) override { items_.append(item); }
    int count() const override { return int(items_.size()); }
    QLayoutItem* itemAt(int i) const override { return items_.value(i); }
    QLayoutItem* takeAt(int i) override { return i >= 0 && i < items_.size() ? items_.takeAt(i) : nullptr; }
    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange({0, 0, width, 0}, false); }
    void setGeometry(const QRect& r) override { QLayout::setGeometry(r); arrange(r, true); }
    QSize sizeHint() const override { return minimumSize(); }
    QSize minimumSize() const override {
        QSize s;
        for (const auto* item : items_) s = s.expandedTo(item->minimumSize());
        const auto m = contentsMargins();
        return s + QSize(m.left() + m.right(), m.top() + m.bottom());
    }
private:
    int arrange(const QRect& outer, bool apply) const {
        constexpr int gap = 5;
        const QRect r = outer.marginsRemoved(contentsMargins());
        int x = r.x(), y = r.y(), row = 0;
        QList<std::pair<QLayoutItem*, QRect>> line;
        const auto finish = [&] { // in the middle of the row
            for (const auto& [item, place] : line) if (apply) item->setGeometry(place.translated(0, (row - place.height()) / 2));
            line.clear();
        };
        for (auto* item : items_) {
            if (item->isEmpty()) continue;
            const QSize size = item->sizeHint().boundedTo({r.width(), 1000});
            if (x > r.x() && x + size.width() > r.x() + r.width()) { finish(); x = r.x(); y += row + gap; row = 0; }
            line.append({item, {{x, y}, size}});
            x += size.width() + gap;
            row = std::max(row, size.height());
        }
        finish();
        return y + row - r.y() + contentsMargins().top() + contentsMargins().bottom();
    }
    QList<QLayoutItem*> items_;
};
} // namespace

namespace {
QIcon tool_icon(const QString& name) { // chosen buttons have the colour of the accent
    QIcon icon = launcher::icon(name, theme().text);
    const QIcon chosen = launcher::icon(name, theme().on_accent);
    for (const QSize size : chosen.availableSizes()) icon.addPixmap(chosen.pixmap(size), QIcon::Normal, QIcon::On);
    return icon;
}
} // namespace

void apply_look(const std::string& choice) {
    launcher::apply_theme(choice);
    qApp->setStyleSheet(qApp->styleSheet() + filled(kSheet));
}

QToolButton* tool_button(const QString& text, const char* icon_name, const QString& tip, bool checkable) {
    auto* b = new QToolButton;
    b->setObjectName("tool");
    b->setText(text);
    b->setToolTip(tip);
    b->setAccessibleName(text.isEmpty() ? tip : text);
    b->setCheckable(checkable);
    b->setFocusPolicy(Qt::StrongFocus);
    b->setIconSize({16, 16});
    b->setToolButtonStyle(text.isEmpty() ? Qt::ToolButtonIconOnly : icon_name ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonTextOnly);
    if (icon_name) {
        b->setProperty("icon_name", icon_name);
        b->setIcon(tool_icon(icon_name));
    }
    return b;
}
void refresh_icons(QWidget* root) {
    for (auto* b : root->findChildren<QAbstractButton*>())
        if (const QString name = b->property("icon_name").toString(); !name.isEmpty()) b->setIcon(b->property("sidebar").toBool() ? launcher::icon(name, theme().sidebar_text) : tool_icon(name));
}
QLabel* small_label(const QString& text) {
    auto* label = new QLabel(text);
    label->setObjectName("muted");
    return label;
}
QComboBox* choice(const QString& name, const QStringList& items) {
    auto* box = new QComboBox;
    box->addItems(items);
    box->setAccessibleName(name);
    box->setToolTip(name);
    box->setFocusPolicy(Qt::StrongFocus);
    return box;
}
void set_choice(QComboBox* box, int index) {
    const QSignalBlocker quiet(box);
    box->setCurrentIndex(index);
}
QLayout* flow(std::initializer_list<QWidget*> widgets, int margin) {
    auto* layout = new FlowLayout(margin);
    for (auto* w : widgets) layout->addWidget(w);
    return layout;
}
QWidget* column(std::initializer_list<QWidget*> widgets, int stretch_index) {
    auto* box = new QWidget;
    auto* layout = new QVBoxLayout(box);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    int i = 0;
    for (auto* w : widgets) { layout->addWidget(w, i == stretch_index ? 1 : 0); ++i; }
    return box;
}

const QStringList backdrop_names{"Chequered", "Dark", "Light", "Grey", "Magenta"};
void paint_backdrop(QPainter& p, const QRectF& area, Backdrop backdrop) {
    switch (backdrop) {
    case Backdrop::Dark: p.fillRect(area, QColor("#101014")); return;
    case Backdrop::Light: p.fillRect(area, QColor("#f4f4f4")); return;
    case Backdrop::Grey: p.fillRect(area, QColor("#808080")); return;
    case Backdrop::Key: p.fillRect(area, QColor("#ff00ff")); return;
    case Backdrop::Checker: break;
    }
    static const QPixmap tile = [] {
        QPixmap pixmap(16, 16);
        pixmap.fill(QColor("#8a8d96"));
        QPainter q(&pixmap);
        q.fillRect(0, 0, 8, 8, QColor("#74777f"));
        q.fillRect(8, 8, 8, 8, QColor("#74777f"));
        return pixmap;
    }();
    p.drawTiledPixmap(area, tile);
}

PanView::PanView(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(160, 120);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setCursor(Qt::CrossCursor);
}
void PanView::set_content(const QRectF& area, bool keep_view) {
    message_.clear();
    const bool same = keep_view && !area_.isEmpty();
    area_ = area;
    if (same && !fitted_) keep_in_reach();
    else fit();
    update();
}
void PanView::set_message(const QString& message) { message_ = message; update(); }
void PanView::fit() {
    fitted_ = true;
    if (area_.isEmpty() || width() < 20 || height() < 20) return;
    const double full = std::min((width() - 16) / area_.width(), (height() - 16) / area_.height());
    zoom_ = std::clamp(full > 1 ? std::floor(full) : full, 0.02, fit_limit()); // whole numbers keep the pixels even
    offset_ = QPointF(width(), height()) / 2 - area_.center() * zoom_;
    offset_ = {std::round(offset_.x()), std::round(offset_.y())};
    emit zoom_changed(zoom_);
    update();
}
void PanView::set_zoom(double zoom, QPointF anchor) {
    zoom = std::clamp(zoom, 0.02, 64.0);
    offset_ = anchor - (anchor - offset_) * (zoom / zoom_);
    zoom_ = zoom;
    fitted_ = false;
    keep_in_reach();
    emit zoom_changed(zoom_);
    update();
}
void PanView::center_on(QPointF p) {
    offset_ = QPointF(width(), height()) / 2 - p * zoom_;
    fitted_ = false;
    keep_in_reach();
    update();
}
void PanView::keep_in_reach() { // some of the content always stays in the window
    if (area_.isEmpty()) return;
    constexpr double rest = 40;
    offset_.setX(std::clamp(offset_.x(), rest - area_.right() * zoom_, width() - rest - area_.left() * zoom_));
    offset_.setY(std::clamp(offset_.y(), rest - area_.bottom() * zoom_, height() - rest - area_.top() * zoom_));
    offset_ = {std::round(offset_.x()), std::round(offset_.y())};
}
void PanView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme().dark ? QColor("#0b0e18") : QColor("#dfe3ec"));
    if (!message_.isEmpty() || area_.isEmpty()) {
        p.setPen(theme().muted);
        p.drawText(rect().adjusted(20, 20, -20, -20), Qt::AlignCenter | Qt::TextWordWrap, message_);
    } else {
        p.save();
        p.translate(offset_);
        p.scale(zoom_, zoom_);
        paint_content(p, visible() & area_);
        p.restore();
        paint_over(p);
    }
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(hasFocus() ? theme().focus : theme().border, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(rect().adjusted(0, 0, -1, -1));
}
void PanView::wheelEvent(QWheelEvent* e) {
    if (area_.isEmpty()) return e->ignore();
    const double steps = e->pixelDelta().isNull() ? e->angleDelta().y() / 120.0 : e->pixelDelta().y() / 60.0;
    if (steps != 0) set_zoom(zoom_ * std::pow(1.25, steps), e->position());
    e->accept();
}
void PanView::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton && e->button() != Qt::MiddleButton) return e->ignore();
    pressed_ = true;
    dragging_ = false;
    pressed_at_ = e->position();
    dragged_from_ = offset_;
}
void PanView::mouseMoveEvent(QMouseEvent* e) {
    if (pressed_ && !dragging_ && (e->position() - pressed_at_).manhattanLength() >= QApplication::startDragDistance()) { dragging_ = true; setCursor(Qt::ClosedHandCursor); }
    if (dragging_) {
        offset_ = dragged_from_ + e->position() - pressed_at_;
        fitted_ = false;
        keep_in_reach();
        update();
    } else if (!area_.isEmpty() && message_.isEmpty()) emit hovered(to_content(e->position()));
}
void PanView::mouseReleaseEvent(QMouseEvent* e) {
    if (pressed_ && !dragging_ && e->button() == Qt::LeftButton && !area_.isEmpty() && message_.isEmpty()) emit clicked(to_content(e->position()));
    if (dragging_) setCursor(Qt::CrossCursor);
    pressed_ = dragging_ = false;
}
void PanView::keyPressEvent(QKeyEvent* e) {
    const double step = e->modifiers() & Qt::ShiftModifier ? 200 : 50;
    QPointF move;
    switch (e->key()) {
    case Qt::Key_Plus: case Qt::Key_Equal: return zoom_by(1.25);
    case Qt::Key_Minus: return zoom_by(0.8);
    case Qt::Key_0: return fit();
    case Qt::Key_1: return set_zoom(1, rect().center());
    case Qt::Key_Left: move = {step, 0}; break;
    case Qt::Key_Right: move = {-step, 0}; break;
    case Qt::Key_Up: move = {0, step}; break;
    case Qt::Key_Down: move = {0, -step}; break;
    default: return QWidget::keyPressEvent(e);
    }
    offset_ += move;
    fitted_ = false;
    keep_in_reach();
    update();
}
void PanView::resizeEvent(QResizeEvent*) { fitted_ ? fit() : keep_in_reach(); }
QWidget* PanView::zoom_controls() {
    auto* box = new QWidget;
    auto* row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(4);
    auto* out = tool_button({}, "minus", "Smaller (-)");
    auto* in = tool_button({}, "plus", "Larger (+)");
    auto* one = tool_button("1:1", nullptr, "Original size (1)");
    auto* all = tool_button("Fit", nullptr, "Show all (0)");
    auto* value = new QLabel("100 %");
    value->setMinimumWidth(52);
    value->setAlignment(Qt::AlignCenter);
    connect(out, &QToolButton::clicked, this, [this] { zoom_by(0.8); });
    connect(in, &QToolButton::clicked, this, [this] { zoom_by(1.25); });
    connect(one, &QToolButton::clicked, this, [this] { set_zoom(1, rect().center()); });
    connect(all, &QToolButton::clicked, this, &PanView::fit);
    connect(this, &PanView::zoom_changed, value, [value](double z) { value->setText(QString("%1 %").arg(z * 100, 0, 'f', z < 0.1 ? 1 : 0)); });
    for (auto* w : std::initializer_list<QWidget*>{out, value, in, one, all}) row->addWidget(w);
    row->addStretch(1);
    return box;
}

void ImageView::set_image(const QImage& image, bool keep_view) {
    image_ = image;
    if (image.isNull()) { set_content({}, false); set_message("Nothing to draw"); return; }
    set_content(QRectF(QPointF(0, 0), QSizeF(image.size())), keep_view);
}
void ImageView::paint_content(QPainter& p, const QRectF& visible) {
    p.save();
    p.resetTransform();
    paint_backdrop(p, QRectF(to_view(visible.topLeft()), to_view(visible.bottomRight())), backdrop_);
    p.restore();
    p.setRenderHint(QPainter::SmoothPixmapTransform, zoom() < 1);
    p.drawImage(QPointF(0, 0), image_);
}
void ImageView::paint_over(QPainter& p) {
    if (!origin_) return;
    const QPointF at = to_view(QPointF(*origin_));
    p.setPen(QPen(QColor(0, 0, 0, 160), 3));
    for (int pass = 0; pass < 2; ++pass) {
        p.drawLine(at - QPointF(9, 0), at + QPointF(9, 0));
        p.drawLine(at - QPointF(0, 9), at + QPointF(0, 9));
        p.setPen(QPen(QColor("#ffcf40"), 1));
    }
}

FactView::FactView(QWidget* parent) : QTreeWidget(parent) {
    setColumnCount(2);
    setHeaderHidden(true);
    setRootIsDecorated(false);
    setIndentation(0);
    setUniformRowHeights(true);
    setSelectionMode(ExtendedSelection);
    setTextElideMode(Qt::ElideRight);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    header()->setStretchLastSection(true);
    setAccessibleName("Details");
}
void FactView::show_facts(const Facts& facts) {
    const int position = verticalScrollBar()->value();
    clear();
    int width = 0;
    QList<QTreeWidgetItem*> items;
    for (const Fact& fact : facts) {
        auto* item = new QTreeWidgetItem({fact.name, fact.value});
        if (fact.group) {
            item->setForeground(0, theme().accent_text);
            QFont bold = font();
            bold.setBold(true);
            item->setFont(0, bold);
        } else if (fact.value.isEmpty()) item->setToolTip(0, fact.name);
        else {
            item->setForeground(0, theme().muted);
            item->setToolTip(0, fact.name);
            item->setToolTip(1, fact.value);
            width = std::max(width, fontMetrics().horizontalAdvance(fact.name));
        }
        items << item;
    }
    addTopLevelItems(items);
    for (qsizetype i = 0; i < items.size(); ++i) if (facts[size_t(i)].group || facts[size_t(i)].value.isEmpty()) setFirstColumnSpanned(int(i), {}, true);
    setColumnWidth(0, std::clamp(width + 18, 70, 150));
    verticalScrollBar()->setValue(position);
}
void FactView::keyPressEvent(QKeyEvent* e) {
    if (!e->matches(QKeySequence::Copy)) return QTreeWidget::keyPressEvent(e);
    QStringList lines;
    for (int i = 0; i < topLevelItemCount(); ++i)
        if (const auto* item = topLevelItem(i); item->isSelected()) lines << item->text(0) + (item->text(1).isEmpty() ? "" : "\t" + item->text(1));
    QApplication::clipboard()->setText(lines.join('\n'));
}

class EntryList::Model : public QAbstractListModel {
public:
    using QAbstractListModel::QAbstractListModel;
    std::vector<Entry> entries;
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(entries.size()); }
    QVariant data(const QModelIndex& i, int role) const override {
        const Entry& e = entries[size_t(i.row())];
        if (role == Qt::DisplayRole) return e.name;
        if (role == Qt::UserRole) return e.detail;
        if (role == Qt::ToolTipRole || role == Qt::AccessibleTextRole) return e.detail.isEmpty() ? e.name : e.name + "  " + e.detail;
        return {};
    }
    void replace(std::vector<Entry> next) { beginResetModel(); entries = std::move(next); endResetModel(); }
};
class EntryList::Filter : public QSortFilterProxyModel {
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void set_words(const QString& text) {
        words_ = text.simplified().split(' ', Qt::SkipEmptyParts);
        invalidate();
    }
protected:
    bool filterAcceptsRow(int row, const QModelIndex&) const override { // every word, anywhere
        const Entry& e = static_cast<Model*>(sourceModel())->entries[size_t(row)];
        return std::ranges::all_of(words_, [&](const QString& w) { return e.name.contains(w, Qt::CaseInsensitive) || e.detail.contains(w, Qt::CaseInsensitive); });
    }
private:
    QStringList words_;
};
namespace {
class EntryPainter : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem& o, const QModelIndex&) const override { return {100, o.fontMetrics.height() + 9}; }
    void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& index) const override {
        const bool selected = o.state & QStyle::State_Selected;
        if (selected) p->fillRect(o.rect, theme().accent);
        else if (o.state & QStyle::State_MouseOver) p->fillRect(o.rect, theme().window);
        const QRect r = o.rect.adjusted(8, 0, -8, 0);
        const QString name = index.data(Qt::DisplayRole).toString(), detail = index.data(Qt::UserRole).toString();
        const int width = std::min(o.fontMetrics.horizontalAdvance(name), r.width());
        p->setPen(selected ? theme().on_accent : theme().text);
        p->drawText(r, Qt::AlignVCenter | Qt::AlignLeft, o.fontMetrics.elidedText(name, Qt::ElideRight, r.width()));
        const QRect rest = r.adjusted(width + 10, 0, 0, 0);
        if (rest.width() < 30) return;
        p->setPen(selected ? theme().on_accent : theme().muted);
        p->drawText(rest, Qt::AlignVCenter | Qt::AlignRight, o.fontMetrics.elidedText(detail, Qt::ElideLeft, rest.width()));
    }
};
} // namespace

EntryList::EntryList(const QString& what, QWidget* parent) : QWidget(parent), search(new QLineEdit), view(new QListView), model_(new Model(this)), filter_(new Filter(this)), status_(small_label({})) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(5);
    search->setPlaceholderText("Search " + what);
    search->setAccessibleName("Search " + what);
    search->setClearButtonEnabled(true);
    search->setProperty("page_search", true);
    filter_->setSourceModel(model_);
    view->setModel(filter_);
    view->setItemDelegate(new EntryPainter(view));
    view->setUniformItemSizes(true);
    view->setMouseTracking(true);
    view->setAccessibleName(what);
    view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layout->addWidget(search);
    layout->addWidget(view, 1);
    layout->addWidget(status_);
    connect(search, &QLineEdit::textChanged, this, [this](const QString& text) { filter_->set_words(text); show_count(); });
    connect(search, &QLineEdit::returnPressed, this, [this] { if (!current()) select_first(); view->setFocus(); });
    connect(view->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& now) {
        if (now.isValid()) emit chosen(QString::fromStdString(model_->entries[size_t(filter_->mapToSource(now).row())].key));
    });
}
void EntryList::show_count() {
    const int all = int(model_->entries.size()), shown = filter_->rowCount();
    status_->setText(shown == all ? QString("%1 entries").arg(all) : QString("%1 of %2 entries").arg(shown).arg(all));
}
int EntryList::count() const { return int(model_->entries.size()); }
const Entry* EntryList::current() const {
    const auto index = view->currentIndex();
    return index.isValid() ? &model_->entries[size_t(filter_->mapToSource(index).row())] : nullptr;
}
void EntryList::set_entries(std::vector<Entry> entries) {
    const std::string key = current() ? current()->key : std::string();
    {
        const QSignalBlocker quiet(view->selectionModel());
        model_->replace(std::move(entries));
        for (size_t i = 0; !key.empty() && i < model_->entries.size(); ++i)
            if (model_->entries[i].key == key) view->setCurrentIndex(filter_->mapFromSource(model_->index(int(i))));
    }
    show_count();
}
bool EntryList::select(std::string_view key) {
    const auto found = std::ranges::find(model_->entries, key, &Entry::key);
    if (found == model_->entries.end()) return false;
    const auto source = model_->index(int(found - model_->entries.begin()));
    if (!filter_->mapFromSource(source).isValid()) search->clear();
    const auto index = filter_->mapFromSource(source);
    if (index == view->currentIndex()) emit chosen(QString::fromUtf8(key.data(), qsizetype(key.size())));
    else view->setCurrentIndex(index);
    view->scrollTo(index, QAbstractItemView::PositionAtCenter);
    return true;
}
void EntryList::select_first() { if (filter_->rowCount()) view->setCurrentIndex(filter_->index(0, 0)); }

std::vector<Entry> entries_of(const Library& library, std::initializer_list<ResourceType> types) {
    std::vector<Entry> entries;
    for (const Resource& r : library.resources) {
        if (std::ranges::find(types, r.type) == types.end()) continue;
        const std::string key = formats::normalise_name(r.path);
        const size_t cut = key.rfind('\\');
        entries.push_back({file_name(key), cut == std::string::npos ? QString() : text(std::string_view(key).substr(0, cut)), key, int(r.type)});
    }
    std::ranges::stable_sort(entries, {}, [](const Entry& e) { return e.detail; });
    return entries;
}

PaletteView::PaletteView(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setAccessibleName("Colours");
}
void PaletteView::set_colors(std::vector<QRgb> colors) { colors_ = std::move(colors); updateGeometry(); update(); setVisible(!colors_.empty()); }
int PaletteView::heightForWidth(int w) const { return colors_.empty() ? 0 : int((int(colors_.size()) + columns() - 1) / columns()) * std::clamp(w / columns(), 4, 14); }
void PaletteView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const int n = columns(), cell = std::clamp(width() / n, 4, 14);
    for (int i = 0; i < int(colors_.size()); ++i) p.fillRect(i % n * width() / n, i / n * cell, (i % n + 1) * width() / n - i % n * width() / n - 1, cell - 1, QColor(colors_[size_t(i)]));
}
bool PaletteView::event(QEvent* e) {
    if (e->type() != QEvent::ToolTip) return QWidget::event(e);
    const auto* help = static_cast<QHelpEvent*>(e);
    const int n = columns(), cell = std::clamp(width() / n, 4, 14), i = help->pos().y() / cell * n + help->pos().x() * n / std::max(width(), 1);
    if (i < 0 || i >= int(colors_.size())) { QToolTip::hideText(); return true; }
    const QRgb c = colors_[size_t(i)];
    QToolTip::showText(help->globalPos(), QString("%1: red %2, green %3, blue %4").arg(i).arg(qRed(c)).arg(qGreen(c)).arg(qBlue(c)), this);
    return true;
}

PageBase::PageBase(Session& session, QWidget* parent) : QWidget(parent), session_(session) {
    setObjectName("page");
}
QString PageBase::shown() const {
    const auto* list = findChild<EntryList*>();
    return list && list->current() ? QString::fromStdString(list->current()->key) : QString();
}
void PageBase::arrange(QWidget* left, QWidget* middle, QWidget* right, int left_width, int right_width) {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    auto* split = new QSplitter;
    split->setHandleWidth(8);
    split->setChildrenCollapsible(false);
    QList<int> sizes;
    int middle_at = 0;
    if (left) { split->addWidget(left); sizes << left_width; left->setMinimumWidth(150); middle_at = 1; }
    split->addWidget(middle);
    sizes << 700;
    if (right) { split->addWidget(right); sizes << right_width; right->setMinimumWidth(200); }
    split->setStretchFactor(middle_at, 1);
    if (left) split->setStretchFactor(0, 0);
    if (right) split->setStretchFactor(middle_at + 1, 0);
    split->setSizes(sizes);
    layout->addWidget(split);
}

QString human_size(uint64_t bytes) { return bytes < 1024 ? QString("%1 bytes").arg(bytes) : QLocale().formattedDataSize(qint64(bytes), 1, QLocale::DataSizeTraditionalFormat); }
QString file_name(std::string_view path) { return text(path.substr(path.rfind('\\') + 1)).toUpper(); }
} // namespace ijh::inspector
