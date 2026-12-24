#pragma once
// Parts that several pages use. The colours come from the launcher (launcher/theme.h).
#include "inspector/session.h"
#include <QAbstractButton>
#include <QAbstractListModel>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QSplitter>
#include <QToolButton>
#include <QTreeWidget>
#include <QWidget>

namespace ijh::inspector {
void apply_look(const std::string& choice); // the launcher's theme with smaller controls
QToolButton* tool_button(const QString& text, const char* icon_name, const QString& tip, bool checkable = false);
void refresh_icons(QWidget* root);          // after a change of the theme
QLabel* small_label(const QString&);
QComboBox* choice(const QString& name, const QStringList& items);
QLayout* flow(std::initializer_list<QWidget*>, int margin = 6); // left to right, wraps
QWidget* column(std::initializer_list<QWidget*>, int stretch_index = -1);
void set_choice(QComboBox*, int index); // without a signal

enum class Backdrop { Checker, Dark, Light, Grey, Key };
extern const QStringList backdrop_names;
void paint_backdrop(QPainter&, const QRectF& device_area, Backdrop);

// A picture area with zoom at the pointer, dragging, keys and a message in place of a missing picture.
class PanView : public QWidget {
    Q_OBJECT
public:
    explicit PanView(QWidget* parent = nullptr);
    void set_content(const QRectF& area, bool keep_view); // in content coordinates; without keep_view it fits the window
    void set_message(const QString&);                     // empty: show the content
    void set_backdrop(Backdrop b) { backdrop_ = b; update(); }
    double zoom() const { return zoom_; }
    void set_zoom(double, QPointF anchor);                // anchor: the point of the window that stays
    void zoom_by(double factor) { set_zoom(zoom_ * factor, rect().center()); }
    void fit();
    void center_on(QPointF content);
    QPointF to_content(QPointF p) const { return (p - offset_) / zoom_; }
    QPointF to_view(QPointF p) const { return p * zoom_ + offset_; }
    QRectF visible() const { return QRectF(to_content({0, 0}), QSizeF(size()) / zoom_); }
    QWidget* zoom_controls();                             // buttons and the zoom as text
signals:
    void zoom_changed(double);
    void hovered(QPointF content);
    void clicked(QPointF content);
protected:
    virtual void paint_content(QPainter&, const QRectF& visible) = 0; // painter in content coordinates
    virtual void paint_over(QPainter&) {}                             // painter in window coordinates
    virtual double fit_limit() const { return 8; }                    // fit() does not enlarge more than that
    QRectF content() const { return area_; }
    Backdrop backdrop_ = Backdrop::Checker;
    void paintEvent(QPaintEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override {}
    void keyPressEvent(QKeyEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void focusInEvent(QFocusEvent*) override { update(); }
    void focusOutEvent(QFocusEvent*) override { update(); }
private:
    void keep_in_reach();
    QRectF area_;
    QString message_;
    double zoom_ = 1;
    QPointF offset_, pressed_at_, dragged_from_;
    bool pressed_ = false, dragging_ = false, fitted_ = true;
};

class ImageView : public PanView {
    Q_OBJECT
public:
    using PanView::PanView;
    void set_image(const QImage&, bool keep_view = false);
    const QImage& image() const { return image_; }
    void set_origin(std::optional<QPoint> o) { origin_ = o; update(); }
protected:
    void paint_content(QPainter&, const QRectF&) override;
    void paint_over(QPainter&) override;
private:
    QImage image_;
    std::optional<QPoint> origin_;
};

// Names and values in groups. Ctrl+C copies the selected lines.
struct Fact { QString name, value; bool group = false; };
class Facts : public std::vector<Fact> {
public:
    void group(const QString& name) { push_back({name, {}, true}); }
    void add(const QString& name, const QString& value) { push_back({name, value, false}); }
    void note(const QString& sentence) { push_back({sentence, {}, false}); } // uses the whole line
    void add(const QString& name, std::string_view value) { add(name, text(value)); }
    void add(const QString& name, const std::string& value) { add(name, text(value)); }
    void add(const QString& name, const char* value) { add(name, QString::fromUtf8(value)); }
    template <class N> requires std::is_arithmetic_v<N> void add(const QString& name, N value) { add(name, QString::number(value)); }
};
class FactView : public QTreeWidget {
    Q_OBJECT
public:
    explicit FactView(QWidget* parent = nullptr);
    void show_facts(const Facts&);
protected:
    void keyPressEvent(QKeyEvent*) override;
};

// Searchable list. The text in front is what one looks for, the one behind it is shown less strongly.
struct Entry { QString name, detail; std::string key; int number = 0; };
class EntryList : public QWidget {
    Q_OBJECT
public:
    explicit EntryList(const QString& what, QWidget* parent = nullptr);
    void set_entries(std::vector<Entry>); // keeps the selection if the key is still there
    bool select(std::string_view key);    // announces it like a click; clears the search if that hides it
    void select_first();
    const Entry* current() const;
    int count() const;
    QLineEdit* search;
    QListView* view;
signals:
    void chosen(const QString& key);
private:
    class Model;
    class Filter;
    Model* model_;
    Filter* filter_;
    QLabel* status_;
    void show_count();
};
std::vector<Entry> entries_of(const Library&, std::initializer_list<ResourceType>);

class PaletteView : public QWidget {
    Q_OBJECT
public:
    explicit PaletteView(QWidget* parent = nullptr);
    void set_colors(std::vector<QRgb>);
    QSize sizeHint() const override { return {256, 180}; }
    int heightForWidth(int w) const override;
    bool hasHeightForWidth() const override { return true; }
protected:
    void paintEvent(QPaintEvent*) override;
    bool event(QEvent*) override;
private:
    int columns() const { return colors_.size() > 128 ? 16 : 8; }
    std::vector<QRgb> colors_;
};

// A page has a list at the left, its view in the middle and details at the right.
class PageBase : public QWidget {
    Q_OBJECT
public:
    PageBase(Session&, QWidget* parent = nullptr);
    virtual void show_resource(const QString& path, int line) = 0; // empty: anything
    virtual QString shown() const;                                 // the chosen resource, as show_resource takes it
    virtual void leave() {}                                        // another page is opened: stop sounds and films
signals:
    void status(const QString&); // what is under the pointer
protected:
    void arrange(QWidget* left, QWidget* middle, QWidget* right, int left_width = 250, int right_width = 300);
    Session& session_;
};
QString human_size(uint64_t bytes);
QString file_name(std::string_view path); // last part, in capital letters
} // namespace ijh::inspector
