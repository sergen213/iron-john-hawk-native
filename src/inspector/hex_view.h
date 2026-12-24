#pragma once
#include "inspector/library.h"
#include <QAbstractScrollArea>

namespace ijh::inspector {
// Bytes as numbers and characters. The caret shows what the bytes at its place mean.
class HexView : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit HexView(QWidget* parent = nullptr);
    void set_data(Blob);
    void go_to(size_t offset);
    size_t caret() const { return caret_; }
    static QString meaning(formats::Bytes, size_t offset);
signals:
    void caret_moved(const QString& meaning);
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override { layout_rows(); }
    void mousePressEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void focusInEvent(QFocusEvent*) override { viewport()->update(); }
    void focusOutEvent(QFocusEvent*) override { viewport()->update(); }
private:
    void layout_rows();
    int char_width() const { return fontMetrics().horizontalAdvance('0'); }
    int row_height() const { return fontMetrics().height() + 2; }
    Blob blob_;
    int per_row_ = 16;
    size_t caret_ = 0;
};
} // namespace ijh::inspector
