#include <QCoreApplication>
#include <QDialog>
#include <QGridLayout>
#include <QKeyEvent>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include "input/actions.h"
#include "launcher/keys.h"
#include "launcher/pages.h"
#include "launcher/theme.h"

namespace ijh::launcher {
namespace {
struct P { Q_DECLARE_TR_FUNCTIONS(ControlsPage) };
using Bindings = std::map<std::string, std::string> Settings::*;
constexpr int kField = 236; // width of a key field
constexpr int kPatience = 8; // seconds the dialog waits for the controller

using input::ActionInfo;

// Reads a mouse button or the wheel, where a click does not mean "press this button of the dialog".
class MouseField : public QLabel {
public:
    explicit MouseField(std::function<void(const char*)> caught) : QLabel(P::tr("or a mouse button or the wheel here")), caught_(std::move(caught)) {
        setObjectName("mouse_field");
        setAlignment(Qt::AlignCenter);
        setMinimumHeight(64);
        setStyleSheet(QString("QLabel { border: 2px dashed %1; border-radius: 8px; color: %2; }").arg(theme().control.name(), theme().muted.name()));
    }
protected:
    void mousePressEvent(QMouseEvent* e) override {
        switch (e->button()) {
        case Qt::LeftButton: return caught_("Mouse Left");
        case Qt::RightButton: return caught_("Mouse Right");
        case Qt::MiddleButton: return caught_("Mouse Middle");
        case Qt::BackButton: return caught_("Mouse 4");
        case Qt::ForwardButton: return caught_("Mouse 5");
        default: break;
        }
    }
    void wheelEvent(QWheelEvent* e) override { if (const int y = e->angleDelta().y()) caught_(y > 0 ? "Wheel Up" : "Wheel Down"); }
private:
    std::function<void(const char*)> caught_;
};
std::string join(const std::vector<std::string>& names) {
    std::string out;
    for (const auto& n : names) out += (out.empty() ? "" : "|") + n;
    return out;
}

// Waits for one key or controller button.
class BindDialog : public QDialog {
public:
    BindDialog(QWidget* parent, Context& context, const ActionInfo& action, Bindings member) : QDialog(parent), context_(context), action_(action), member_(member) {
        const bool pad = member == &Settings::buttons;
        setObjectName("bind_dialog");
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(action_label(action.label));
        setMinimumWidth(460);
        auto* all = new QVBoxLayout(this);
        all->setContentsMargins(24, 20, 24, 20);
        all->setSpacing(14);
        all->addWidget(text_label(action_label(action.label), "big"));
        prompt_ = text_label({}, nullptr);
        all->addWidget(prompt_);
        keep_ = new Toggle;
        keep_->setObjectName("keep");
        keep_->setFocusPolicy(Qt::NoFocus); // the space bar must reach the action, not the switch
        keep_->setAccessibleName(P::tr("Keep the present choice as well"));
        auto* row = new QHBoxLayout;
        row->addWidget(keep_);
        row->addWidget(text_label(P::tr("Keep the present choice as well")), 1);
        all->addLayout(row);
        const auto add = [&](const QString& text, const char* name, auto run) {
            auto* b = button(text);
            b->setObjectName(name);
            b->setFocusPolicy(Qt::NoFocus);
            connect(b, &QPushButton::clicked, this, run);
            return b;
        };
        auto* original = add(P::tr("Original"), "original", [this] { store(std::nullopt); });
        auto* none = add(P::tr("Nothing"), "nothing", [this] { store(std::vector<std::string>{}); });
        auto* cancel = add(P::tr("Cancel"), "cancel_bind", [this] { reject(); });
        all->addLayout(button_row({original, none, cancel}));
        if (!pad) {
            all->insertWidget(2, new MouseField([this](const char* name) { take(name); }));
            prompt_->setText(P::tr("Press the new key. Esc cancels."));
            return;
        }
        if (!context.gamepad.connected()) {
            prompt_->setText(P::tr("Connect a controller to choose a button."));
            keep_->setEnabled(false);
            return;
        }
        context.gamepad.capture(this, [this](const QString& name) { take(name); });
        const auto tick = [this] {
            if (left_-- == 0) return reject(); // the way out for somebody without a keyboard
            prompt_->setText(P::tr("Press the new button or move a stick. Cancels in %1.").arg(left_ + 1));
        };
        connect(&timer_, &QTimer::timeout, this, tick);
        timer_.start(1000);
        tick();
    }

protected:
    void keyPressEvent(QKeyEvent* e) override {
        if (e->key() == Qt::Key_Escape) return reject();
        if (member_ == &Settings::keys && !e->isAutoRepeat())
            if (const QString name = sdl_key_name(*e); !name.isEmpty()) take(name);
    }
    bool focusNextPrevChild(bool) override { return false; } // Tab is a key like any other here

private:
    void take(const QString& name) {
        auto names = keep_->isChecked() ? input::names_of(context_.settings.get().*member_, action_, member_ == &Settings::buttons) : std::vector<std::string>{};
        if (!std::ranges::contains(names, name.toStdString())) names.push_back(name.toStdString());
        store(names);
    }
    const std::vector<std::string>& defaults() const { return member_ == &Settings::keys ? action_.default_keys : action_.default_buttons; }
    void store(const std::optional<std::vector<std::string>>& names) {
        context_.settings.change([&](Settings& s) {
            if (!names || *names == defaults()) (s.*member_).erase(action_.id);
            else (s.*member_)[action_.id] = join(*names);
        });
        accept();
    }
    Context& context_;
    const ActionInfo action_;
    const Bindings member_;
    QLabel* prompt_;
    Toggle* keep_;
    QTimer timer_;
    int left_ = kPatience;
};

// The stick as it is (hollow) and as the game gets it (filled).
class StickView : public QWidget {
public:
    explicit StickView(Context& context) : context_(context) {
        setFixedSize(108, 108);
        setAccessibleName(P::tr("Position of the left stick"));
        connect(&context.gamepad, &Gamepad::stick_moved, this, qOverload<>(&QWidget::update));
        connect(&context.gamepad, &Gamepad::connection_changed, this, qOverload<>(&QWidget::update));
        connect(&context.settings, &SettingsStore::changed, this, qOverload<>(&QWidget::update));
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto& t = theme();
        const auto& s = context_.settings.get();
        const QPointF centre(width() / 2.0, height() / 2.0);
        const double radius = width() / 2.0 - 8, dead = s.stick_dead_zone / 100.0;
        p.setPen(QPen(t.control, 1.5));
        p.setBrush(t.raised);
        p.drawEllipse(centre, radius, radius);
        p.setPen(Qt::NoPen);
        p.setBrush(t.border);
        p.drawEllipse(centre, radius * dead, radius * dead);
        if (!context_.gamepad.connected()) return;
        const input::Stick raw{context_.gamepad.left_x(), context_.gamepad.left_y()};
        input::Stick sent = input::shape_stick(raw, s.stick_dead_zone, s.stick_curve);
        if (s.stick_snap) sent = input::snap_to_eight(sent);
        const auto place = [&](input::Stick v) { return centre + QPointF(v.x, v.y) / std::max(1.0, std::hypot(v.x, v.y)) * radius; };
        p.setBrush(t.accent);
        p.drawEllipse(place(sent), 7, 7);
        p.setPen(QPen(t.text, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(place(raw), 5, 5);
    }
private:
    Context& context_;
};

QWidget* make_binding_table(Context& context) {
    const auto actions = input::actions();
    auto* card = new Card(P::tr("Keys and buttons"));
    card->body->addWidget(text_label(P::tr("Choose a field to change it. Letters are named as on a US keyboard."), "muted"));
    auto* table = new QWidget;
    auto* grid = new QGridLayout(table);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(0, 1);
    grid->addWidget(text_label(P::tr("Keyboard"), "muted"), 0, 1);
    grid->addWidget(text_label(P::tr("Controller"), "muted"), 0, 2);
    struct Row { QLabel* note; QPushButton *keys, *buttons; };
    std::vector<Row> rows;
    for (size_t i = 0; i < actions.size(); ++i) {
        const auto& action = actions[i];
        auto* words = new QVBoxLayout;
        words->setSpacing(0);
        words->addWidget(text_label(action_label(action.label), "rowtitle"));
        Row row{text_label({}, "hint"), nullptr, nullptr};
        words->addWidget(row.note);
        grid->addLayout(words, int(i) + 1, 0);
        const auto field = [&](Bindings member, int column, const std::string& name) {
            auto* b = button({});
            b->setObjectName(QString::fromStdString(name + action.id));
            b->setFixedWidth(kField);
            grid->addWidget(b, int(i) + 1, column);
            QObject::connect(b, &QPushButton::clicked, b, [&context, b, &action, member] { (new BindDialog(b->window(), context, action, member))->open(); });
            return b;
        };
        row.keys = field(&Settings::keys, 1, "key_");
        row.buttons = field(&Settings::buttons, 2, "button_");
        rows.push_back(row);
    }
    const auto refresh = [&context, rows, actions] {
        const auto& s = context.settings.get();
        const auto conflicts = input::conflicts(s);
        for (size_t i = 0; i < actions.size(); ++i) {
            QStringList shared;
            for (const auto& c : conflicts)
                if (c.first == &actions[i] || c.second == &actions[i])
                    shared << P::tr("%1 is also used for: %2").arg(c.button ? button_label(c.name, context.gamepad.family()) : key_label(c.name), action_label((c.first == &actions[i] ? c.second : c.first)->label));
            for (const bool pad : {false, true}) {
                QStringList labels;
                for (const auto& n : input::names_of(pad ? s.buttons : s.keys, actions[i], pad)) labels << (pad ? button_label(n, context.gamepad.family()) : key_label(n));
                auto* field = pad ? rows[i].buttons : rows[i].keys;
                field->ensurePolished(); // the font that measures the text comes from the style sheet
                const QString text = labels.isEmpty() ? QString("–") : labels.join(", ");
                field->setText(field->fontMetrics().elidedText(text, Qt::ElideRight, kField - 36));
                field->setToolTip(field->text() != text ? text : QString());
                field->setAccessibleName(QString("%1, %2: %3").arg(action_label(actions[i].label), pad ? P::tr("Controller") : P::tr("Keyboard"), text));
            }
            rows[i].note->setText(shared.join('\n'));
            rows[i].note->setVisible(!shared.isEmpty());
        }
    };
    follow(context, table, refresh);
    QObject::connect(&context.gamepad, &Gamepad::connection_changed, table, refresh); // other buttons, other names
    card->body->addWidget(table);
    auto* reset = button(P::tr("All as in the original"));
    reset->setObjectName("reset_bindings");
    enable_when(context, reset, [](const Settings& s) { return !s.keys.empty() || !s.buttons.empty(); });
    QObject::connect(reset, &QPushButton::clicked, reset, [&context] { context.settings.change([](Settings& s) { s.keys.clear(); s.buttons.clear(); }); });
    card->body->addLayout(button_row({reset}));
    return card;
}
} // namespace

QWidget* make_controls_page(Context& context) {
    auto* page = new Page(P::tr("Controls"));
    auto* pad = new Card(P::tr("Controller"));
    const auto on = [](const Settings& s) { return s.controller; };
    auto* status = text_label({}, "muted");
    status->setObjectName("controller_name");
    const auto show_name = [&context, status] { status->setText(context.gamepad.connected() ? P::tr("Connected: %1").arg(context.gamepad.name()) : P::tr("No controller is connected.")); };
    QObject::connect(&context.gamepad, &Gamepad::connection_changed, status, show_name);
    show_name();
    pad->body->addWidget(status);
    pad->add_row(P::tr("Use a controller"), P::tr("Mouse and keyboard keep working."), bind_toggle(context, &Settings::controller));
    auto* dead = bind_slider(context, &Settings::stick_dead_zone, 0, 90, 5);
    dead->setObjectName("dead_zone");
    enable_when(context, dead, on);
    pad->add_row(P::tr("Dead zone"), P::tr("How far the stick moves before the hero reacts. Raise it if he walks by himself."), dead);
    auto* curve = bind_choice<double>(context, &Settings::stick_curve, {{P::tr("Even"), 1.0}, {P::tr("Gentle start"), 1.5}, {P::tr("Very gentle start"), 2.0}, {P::tr("Quick start"), 0.7}});
    enable_when(context, curve, on);
    pad->add_row(P::tr("Response"), P::tr("How strongly small movements of the stick count."), curve);
    auto* snap = bind_toggle(context, &Settings::stick_snap);
    enable_when(context, snap, on);
    pad->add_row(P::tr("Snap to eight directions"), P::tr("Keeps the hero on the straight lines the game knows."), snap);
    auto* direct = bind_toggle(context, &Settings::stick_direct);
    direct->setObjectName("stick_direct");
    enable_when(context, direct, on);
    pad->add_row(P::tr("Walk where the stick points"), P::tr("Otherwise left and right turn the hero, as the arrow keys do."), direct);
    pad->add_row(P::tr("Try the stick"), P::tr("Ring: your stick. Dot: what the game gets."), new StickView(context));
    auto* rumble = bind_slider(context, &Settings::rumble, 0, 100, 10);
    enable_when(context, rumble, on);
    pad->add_row(P::tr("Vibration"), P::tr("0% switches it off."), rumble);
    auto* test = button(P::tr("Test vibration"));
    test->setObjectName("test_rumble");
    const auto can_test = [&context, test] { test->setEnabled(context.gamepad.connected() && context.settings.get().controller && context.settings.get().rumble > 0); };
    follow(context, test, can_test);
    QObject::connect(&context.gamepad, &Gamepad::connection_changed, test, can_test);
    auto* answer = text_label({}, "muted");
    answer->hide();
    QObject::connect(test, &QPushButton::clicked, test, [&context, answer] {
        const bool works = context.gamepad.rumble(context.settings.get().rumble);
        answer->setText(P::tr("This controller cannot vibrate."));
        answer->setVisible(!works);
    });
    pad->body->addLayout(button_row({test}));
    pad->body->addWidget(answer);
    page->body->addWidget(pad);

    page->body->addWidget(make_binding_table(context));

    auto* mouse = new Card(P::tr("Mouse"));
    mouse->add_row(P::tr("Mouse speed"), P::tr("100% follows your desktop settings."), bind_slider(context, &Settings::mouse_sensitivity, 10, 400, 10));
    page->body->addWidget(mouse);

    auto* keys = new Card(P::tr("Keys of this program"));
    const auto key = [&](const char* name, const QString& what) { auto* label = new QLabel(name); label->setObjectName("badge"); keys->add_row(what, {}, label); };
    key("F10", P::tr("Performance display on or off"));
    key("F11", P::tr("Full screen or window"));
    key("F12", P::tr("Save a screenshot"));
    page->body->addWidget(keys);
    return page;
}
} // namespace ijh::launcher
