#pragma once
#include <QAbstractButton>
#include <QBoxLayout>
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <filesystem>
#include <functional>
#include <vector>
#include "installer/installer.h"

class QGridLayout;
class QAbstractScrollArea;
namespace ijh::launcher {
// The hawk over the ruins at dusk. Text and buttons placed inside sit on its dark left side.
class Hero : public QWidget {
public:
    explicit Hero(QWidget* parent = nullptr);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QPixmap art_;
};

class Toggle : public QAbstractButton {
public:
    explicit Toggle(QWidget* parent = nullptr);
    QSize sizeHint() const override { return {64, 44}; } // larger than the drawing, for fingers
protected:
    void paintEvent(QPaintEvent*) override;
};

// Combo box painted in the theme. Ignores the wheel unless focused, so scrolling a page changes nothing.
class Choice : public QComboBox {
public:
    explicit Choice(QWidget* parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {150, 44}; }
protected:
    void paintEvent(QPaintEvent*) override;
    void wheelEvent(QWheelEvent*) override;
};

// Large button with a picture on the left, a title and a sentence that wraps.
class Tile : public QAbstractButton {
public:
    Tile(const char* icon_name, const QString& title, const QString& text, QWidget* parent = nullptr);
    QSize sizeHint() const override { return {290, 84}; }
    int height_at(int width) const;
protected:
    void paintEvent(QPaintEvent*) override;
    bool event(QEvent*) override;
    virtual QSize picture_size() const { return {28, 28}; }
    virtual void paint_picture(QPainter&, const QRect&);
private:
    std::string icon_;
    QString description_;
};

// One of the presets. The small picture shows its kind: hard or soft pixels, original or wide, more or less light.
class PresetTile : public Tile {
public:
    struct Look { int lines; bool smooth, wide; double glow; bool handheld; }; // lines: height the drawing is made at before it is enlarged
    PresetTile(const QString& title, const QString& text, Look);
protected:
    QSize picture_size() const override { return {84, 54}; }
    void paint_picture(QPainter&, const QRect&) override;
private:
    Look look_;
};

// Tiles in as many columns as fit, all of the same size.
class TileGrid : public QWidget {
public:
    explicit TileGrid(std::vector<Tile*>);
protected:
    void resizeEvent(QResizeEvent*) override;
private:
    QGridLayout* layout_;
    std::vector<Tile*> tiles_;
    int columns_ = 0;
};

// The parts of the original game: a row for each missing one with what that means, then the complete ones together.
class ResourceList : public QWidget {
public:
    explicit ResourceList(QWidget* parent = nullptr);
    void show_resources(const std::vector<installer::MissingResource>& missing, bool only_missing);
};

enum class Tone { Info, Good, Warn, Bad };
QColor tone_color(Tone);
// Coloured message strip with an icon; hidden while empty.
class Banner : public QFrame {
public:
    explicit Banner(QWidget* parent = nullptr);
    void show_message(Tone, const QString& headline, const QString& detail = {});
    void clear();
private:
    QLabel *icon_, *text_;
};

// Rounded box of setting rows.
class Card : public QFrame {
public:
    explicit Card(const QString& title = {}, QWidget* parent = nullptr);
    void add_row(const QString& title, const QString& description, QWidget* control);
    QVBoxLayout* body;
private:
    bool first_row_ = true;
};

// Scrolling page with a title; content stays at a readable width.
class Page : public QScrollArea {
public:
    explicit Page(const QString& title, const QString& subtitle = {}, QWidget* parent = nullptr);
    QVBoxLayout* body;
protected:
    void resizeEvent(QResizeEvent*) override;
private:
    QVBoxLayout* outer_;
};

QLabel* text_label(const QString& text, const char* style = nullptr); // wraps, plain text
QPushButton* button(const QString& text, const char* icon_name = nullptr, bool primary = false);
QLayout* button_row(std::initializer_list<QWidget*> buttons);          // wraps on narrow windows
void repolish(QWidget*);
QString human_size(uint64_t bytes);
void scroll_by_touch(QAbstractScrollArea*); // a finger moves the content, as on a phone

// Message with a details box, for errors that need an answer. Non-blocking.
void show_problem(QWidget* parent, const QString& headline, const QString& detail, const std::filesystem::path& log_folder = {});
void ask(QWidget* parent, const QString& question, const QString& detail, const QString& yes, std::function<void()> on_yes);
void open_folder(const std::filesystem::path&); // creates it first, so an empty save folder opens too
} // namespace ijh::launcher
