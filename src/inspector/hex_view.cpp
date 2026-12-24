#include "inspector/hex_view.h"
#include "launcher/theme.h"
#include <QFontDatabase>
#include <QKeyEvent>
#include <QPainter>
#include <QScrollBar>
#include <cstring>

namespace ijh::inspector {
using launcher::theme;

HexView::HexView(QWidget* parent) : QAbstractScrollArea(parent) {
    // Not setFont: the style sheet sets the size of every widget and would win.
    setStyleSheet("font-family: monospace; font-size: 12px;");
    setFocusPolicy(Qt::StrongFocus);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFrameShape(NoFrame);
    setAccessibleName("Bytes");
}
void HexView::set_data(Blob blob) {
    blob_ = std::move(blob);
    caret_ = 0;
    layout_rows();
    verticalScrollBar()->setValue(0);
    emit caret_moved(meaning(blob_.data, 0));
}
void HexView::layout_rows() {
    const int fits = (viewport()->width() / std::max(char_width(), 1) - 12) / 4; // 8 digits, gaps, and "xx " + one character for each byte
    per_row_ = fits >= 32 ? 32 : fits >= 16 ? 16 : 8;
    const int rows = int((blob_.data.size() + size_t(per_row_) - 1) / size_t(per_row_)), shown = std::max(viewport()->height() / row_height(), 1);
    verticalScrollBar()->setRange(0, std::max(rows - shown, 0));
    verticalScrollBar()->setPageStep(shown);
    viewport()->update();
}
void HexView::go_to(size_t offset) {
    if (blob_.data.empty()) return;
    caret_ = std::min(offset, blob_.data.size() - 1);
    const int row = int(caret_ / size_t(per_row_)), shown = std::max(viewport()->height() / row_height(), 1);
    if (row < verticalScrollBar()->value()) verticalScrollBar()->setValue(row);
    if (row >= verticalScrollBar()->value() + shown) verticalScrollBar()->setValue(row - shown + 1);
    emit caret_moved(meaning(blob_.data, caret_));
    viewport()->update();
}
QString HexView::meaning(formats::Bytes data, size_t at) {
    if (at >= data.size()) return "no bytes";
    const auto value = [&]<class T>(T v) { std::memcpy(&v, &data[at], sizeof v); return v; };
    QString s = QString("Position %1 (0x%2)   u8 %3").arg(at).arg(at, 0, 16).arg(data[at]);
    if (data.size() - at >= 2) s += QString("   s16 %1  u16 %2").arg(value(int16_t{})).arg(value(uint16_t{}));
    if (data.size() - at >= 4) s += QString("   s32 %1   float %2").arg(value(int32_t{})).arg(double(value(float{})), 0, 'g', 5);
    return s;
}
void HexView::paintEvent(QPaintEvent*) {
    QPainter p(viewport());
    p.fillRect(viewport()->rect(), theme().surface);
    const int cw = char_width(), rh = row_height(), ascent = fontMetrics().ascent() + 1;
    static constexpr char digits[] = "0123456789abcdef";
    for (int line = 0; line * rh < viewport()->height(); ++line) {
        const size_t start = size_t(verticalScrollBar()->value() + line) * size_t(per_row_);
        if (start >= blob_.data.size()) break;
        const size_t count = std::min(blob_.data.size() - start, size_t(per_row_));
        const int y = line * rh, base = y + ascent, hex_x = 10 * cw, text_x = hex_x + per_row_ * 3 * cw + cw;
        p.setPen(theme().muted);
        p.drawText(cw / 2, base, QString("%1").arg(start, 8, 16, QChar('0')));
        if (caret_ >= start && caret_ < start + count) {
            const int i = int(caret_ - start);
            const QColor back = hasFocus() ? theme().accent : theme().border;
            p.fillRect(hex_x + i * 3 * cw - cw / 2, y, 3 * cw, rh, back);
            p.fillRect(text_x + i * cw, y, cw, rh, back);
        }
        for (size_t i = 0; i < count; ++i) {
            const uint8_t b = blob_.data[start + i];
            const bool here = start + i == caret_ && hasFocus();
            const char pair[] = {digits[b >> 4], digits[b & 15], 0};
            p.setPen(here ? theme().on_accent : b ? theme().text : theme().muted);
            p.drawText(hex_x + int(i) * 3 * cw, base, QLatin1String(pair));
            p.setPen(here ? theme().on_accent : b >= 32 && b < 127 ? theme().accent_text : theme().muted);
            p.drawText(text_x + int(i) * cw, base, QChar(b >= 32 && b < 127 ? char16_t(b) : u'.'));
        }
    }
}
void HexView::mousePressEvent(QMouseEvent* e) {
    const int cw = char_width(), hex_x = 10 * cw, text_x = hex_x + per_row_ * 3 * cw + cw, x = int(e->position().x());
    const int column = x >= text_x ? (x - text_x) / cw : x >= hex_x - cw / 2 ? (x - hex_x + cw / 2) / (3 * cw) : 0;
    const size_t row = size_t(verticalScrollBar()->value()) + size_t(std::max(int(e->position().y()), 0) / row_height());
    const size_t at = row * size_t(per_row_) + size_t(std::clamp(column, 0, per_row_ - 1));
    if (at < blob_.data.size()) go_to(at);
}
void HexView::keyPressEvent(QKeyEvent* e) {
    const auto by = [&](qint64 n) { go_to(size_t(std::max<qint64>(qint64(caret_) + n, 0))); };
    const int page = verticalScrollBar()->pageStep() * per_row_;
    switch (e->key()) {
    case Qt::Key_Left: return by(-1);
    case Qt::Key_Right: return by(1);
    case Qt::Key_Up: return by(-per_row_);
    case Qt::Key_Down: return by(per_row_);
    case Qt::Key_PageUp: return by(-page);
    case Qt::Key_PageDown: return by(page);
    case Qt::Key_Home: return go_to(e->modifiers() & Qt::ControlModifier ? 0 : caret_ - caret_ % size_t(per_row_));
    case Qt::Key_End: return go_to(e->modifiers() & Qt::ControlModifier ? SIZE_MAX : caret_ - caret_ % size_t(per_row_) + size_t(per_row_) - 1);
    default: QAbstractScrollArea::keyPressEvent(e);
    }
}
} // namespace ijh::inspector
