#include <QCoreApplication>
#include <QDateTime>
#include "launcher/pages.h"
#include "launcher/saves.h"
#include "launcher/texts.h"
#include "launcher/theme.h"

namespace ijh::launcher {
struct Play { Q_DECLARE_TR_FUNCTIONS(PlayPage) };

namespace {
// The picture takes the height the settings below it leave free.
class PlayView : public Page {
public:
    explicit PlayView(Context& context) : Page({}), hero(new Hero), context_(context) {
        hero->setFixedHeight(268);
        body->addWidget(hero);
        last_ = new QWidget(hero);
        auto* row = new QHBoxLayout(last_);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(12);
        picture_ = new QLabel;
        picture_->setFixedSize(56, 56);
        words_ = new QLabel;
        words_->setObjectName("last_save");
        words_->setTextFormat(Qt::PlainText);
        words_->setStyleSheet("color: #d9dff0; font-size: 15px;");
        row->addWidget(picture_);
        row->addWidget(words_, 1);
        go_on = button(Play::tr("Continue"));
        go_on->setObjectName("continue");
        connect(go_on, &QPushButton::clicked, this, [this] { emit context_.play_requested(slot_); });
    }
    QPushButton* go_on;
    Hero* hero;
    QWidget* last_save() const { return last_; }
protected:
    void resizeEvent(QResizeEvent* e) override {
        Page::resizeEvent(e);
        fit();
    }
    void showEvent(QShowEvent* e) override {
        const auto slots_now = saves::list(context_.save_dir(), {});
        const auto* save = context_.ready() ? saves::newest(slots_now) : nullptr;
        last_->setVisible(save);
        go_on->setVisible(save);
        if (save) {
            slot_ = save->number;
            const auto& t = save->thumbnail;
            const QImage image(reinterpret_cast<const uchar*>(t.rgba.data()), t.width, t.height, t.width * 4, QImage::Format_RGBA8888);
            auto pixmap = QPixmap::fromImage(image.scaled(picture_->size() * devicePixelRatioF(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            pixmap.setDevicePixelRatio(devicePixelRatioF());
            picture_->setPixmap(pixmap);
            const QString name = words_->fontMetrics().elidedText(QString::fromLatin1(save->name.c_str()), Qt::ElideRight, 250);
            words_->setText(Play::tr("Last save: %1").arg(name) + "\n" + QLocale().toString(QDateTime::fromSecsSinceEpoch(save->time), QLocale::ShortFormat));
        }
        Page::showEvent(e);
        fit();
    }
private:
    void fit() {
        const int others = widget()->layout()->heightForWidth(viewport()->width()) - hero->height();
        hero->setFixedHeight(std::clamp(viewport()->height() - others, std::max(230, hero->minimumSizeHint().height()), 520));
    }
    Context& context_;
    int slot_ = -1;
    QWidget* last_;
    QLabel *picture_, *words_;
};
} // namespace

QWidget* make_play_page(Context& context) {
    auto* page = new PlayView(context);
    auto* hero = page->hero;
    auto* inside = new QVBoxLayout(hero);
    inside->setContentsMargins(30, 18, 30, 20);
    inside->setSpacing(6);
    auto* name = new QLabel("Iron John Hawk");
    name->setStyleSheet("color: #ffffff; font-size: 40px; font-weight: 900;");
    auto* subtitle = new QLabel("The Shards of Power");
    subtitle->setStyleSheet("color: #f1c56b; font-size: 20px; font-weight: 700;");
    auto* state = new QLabel;
    state->setObjectName("play_state");
    state->setWordWrap(true);
    state->setTextFormat(Qt::PlainText);
    state->setMaximumWidth(360);
    state->setStyleSheet("color: #d9dff0; font-size: 15px;");
    auto* play = button({}, "play", true);
    play->setObjectName("play");
    play->setIconSize({24, 24});
    inside->addStretch(1);
    inside->addWidget(name);
    inside->addWidget(subtitle);
    inside->addWidget(state);
    inside->addSpacing(6);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(12);
    buttons->addWidget(play);
    buttons->addWidget(page->go_on);
    buttons->addStretch(1);
    inside->addLayout(buttons);
    inside->addSpacing(4);
    inside->addWidget(page->last_save(), 0, Qt::AlignLeft);
    inside->addStretch(1);

    auto* heading = new QHBoxLayout;
    heading->setSpacing(12);
    auto* look = text_label(Play::tr("How it looks"), "section");
    look->setWordWrap(false);
    auto* chosen = new QLabel;
    chosen->setObjectName("badge");
    heading->addWidget(look);
    heading->addWidget(chosen);
    heading->addStretch(1);
    page->body->addLayout(heading);
    page->body->addWidget(make_preset_tiles(context));
    follow(context, chosen, [&context, chosen] { chosen->setText(preset_name(context.settings.preset())); });

    auto* start = new Card(Play::tr("Start"));
    auto* intro = bind_toggle(context, &Settings::skip_intro);
    intro->setObjectName("skip_intro");
    start->add_row(Play::tr("Skip the opening films"), {}, intro);
    auto* direct = bind_toggle(context, &Settings::skip_launcher);
    direct->setObjectName("skip_launcher");
    start->add_row(Play::tr("Start the game directly"), Play::tr("Skips this window. Start with the option --launcher to see it again.").replace("--launcher", QString(u"-\u2060-\u2060launcher") /* no line break inside */), direct);
    page->body->addWidget(start);

    const auto refresh = [&context, state, play] {
        const auto& s = context.state;
        QStringList lines;
        switch (s.route) {
        case Route::Play: {
            play->setText(Play::tr("Play"));
            QStringList missing;
            for (const auto& m : s.validation.missing) missing << resource_name(m.resource);
            if (!missing.isEmpty()) lines << Play::tr("Missing: %1. See Installation.").arg(missing.join(", "));
            else if (s.condition() == Condition::Playable) lines << Play::tr("Some extra files have a problem; see Installation.");
            break;
        }
        case Route::Repair:
            play->setText(s.condition() == Condition::Damaged ? Play::tr("Repair the game") : Play::tr("See what is missing"));
            lines << (s.condition() == Condition::Damaged ? Play::tr("Some game files are missing or damaged.") : s.condition() == Condition::Incomplete ? Play::tr("Files the game needs are missing.") : Play::tr("This version of the game is not known."));
            break;
        case Route::Import:
            play->setText(Play::tr("Import the game"));
            lines << Play::tr("No game files yet.");
            break;
        }
        state->setText(lines.join('\n'));
        state->setVisible(!lines.isEmpty());
        play->setIcon(s.route == Route::Play ? icon("play", theme().on_accent) : QIcon());
    };
    QObject::connect(&context, &Context::installation_changed, play, refresh);
    refresh();
    QObject::connect(play, &QPushButton::clicked, play, [&context] {
        switch (context.state.route) {
        case Route::Play: emit context.play_requested(-1); break;
        case Route::Repair: emit context.page_requested(InstallationPage); break;
        case Route::Import: emit context.wizard_requested({}); break;
        }
    });
    page->setFocusProxy(play);
    return page;
}
} // namespace ijh::launcher
