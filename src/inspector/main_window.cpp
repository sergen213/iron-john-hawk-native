#include "inspector/main_window.h"
#include "launcher/theme.h"
#include <QActionGroup>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QShortcut>
#include <QStatusBar>
#include <QStyleHints>
#include <QVBoxLayout>

namespace ijh::inspector {
const PageInfo page_infos[page_count] = {
    {"Resources", "archive", "All files with details, contents, bytes and references"},
    {"Pictures", "picture", "Tiles, screens, buttons, fonts"},
    {"Animations", "animation", "Frames, directions, origins, shadows"},
    {"Sounds", "audio", "Waveform and playback"},
    {"Films", "film", "Frames and playback"},
    {"Scripts", "script", "Source text and instructions"},
    {"Levels", "map", "Whole maps with objects, areas and exits"},
    {"Collision", "collision", "Where one can stand and what blocks"},
    {"Lighting", "light", "Lights, shadows, height and depth"},
    {"Enhancement", "enhance", "Original and enlarged pictures"},
    {"Saved games", "saves", "Saved games and states of levels"},
    {"Report", "diagnostics", "Damaged and missing files"},
};
PageBase* make_page(PageId id, Session& s) {
    switch (id) {
    case PageId::Resources: return make_browser_page(s);
    case PageId::Pictures: return make_picture_page(s);
    case PageId::Animations: return make_animation_page(s);
    case PageId::Sounds: return make_sound_page(s);
    case PageId::Films: return make_film_page(s);
    case PageId::Scripts: return make_script_page(s);
    case PageId::Levels: return make_level_page(s, LevelMode::Map);
    case PageId::Collision: return make_level_page(s, LevelMode::Collision);
    case PageId::Lighting: return make_level_page(s, LevelMode::Lighting);
    case PageId::Enhancement: return make_enhancement_page(s);
    case PageId::Saves: return make_save_page(s);
    case PageId::Report: return make_report_page(s);
    }
    return nullptr;
}

MainWindow::MainWindow(Paths paths, const std::filesystem::path& game_folder, const std::string& theme) : session_(std::move(paths)), stack_(new QStackedWidget), empty_(new QWidget), empty_title_(new QLabel), empty_text_(new QLabel),
    place_(new QLabel), busy_(new QLabel), scan_(new QProgressBar), buttons_(new QButtonGroup(this)) {
    setWindowTitle("Iron John Hawk Inspector");
    setWindowIcon(QIcon(launcher::svg_pixmap(":/icon/ijh-inspector.svg", {128, 128}, 1)));
    setMinimumSize(900, 560);
    resize(1280, 800);
    setAcceptDrops(true);
    set_theme(theme.empty() ? session_.settings.get("window.theme") : theme);

    empty_->setObjectName("page");
    empty_title_->setObjectName("title");
    empty_title_->setAlignment(Qt::AlignCenter);
    empty_text_->setAlignment(Qt::AlignCenter);
    empty_text_->setWordWrap(true);
    auto* choose = new QPushButton("Choose the game folder…");
    choose->setObjectName("choose");
    choose->setProperty("primary", true);
    connect(choose, &QPushButton::clicked, this, &MainWindow::choose_folder);
    auto* middle = new QVBoxLayout(empty_);
    middle->setContentsMargins(80, 0, 80, 0);
    middle->setSpacing(14);
    middle->addStretch(1);
    middle->addWidget(empty_title_);
    middle->addWidget(empty_text_);
    middle->addWidget(choose, 0, Qt::AlignCenter);
    middle->addStretch(1);
    stack_->addWidget(empty_);

    auto* root = new QWidget;
    auto* row = new QHBoxLayout(root);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    row->addWidget(make_sidebar());
    row->addWidget(stack_, 1);
    setCentralWidget(root);

    scan_->setTextVisible(false);
    scan_->setFixedWidth(140);
    scan_->hide();
    statusBar()->setSizeGripEnabled(false);
    statusBar()->setContentsMargins(8, 0, 8, 0);
    statusBar()->addWidget(place_, 1);
    statusBar()->addPermanentWidget(busy_);
    statusBar()->addPermanentWidget(scan_);

    connect(&session_, &Session::opened, this, &MainWindow::show_state);
    connect(&session_, &Session::busy_changed, this, [this](bool busy) { busy_->setText(busy ? "Working…" : session_.library() && !session_.report() ? "Reading all files" : QString()); });
    connect(&session_, &Session::scan_progress, this, [this](int done, int steps) { if (session_.report()) return; scan_->setRange(0, steps); scan_->setValue(done); scan_->show(); });
    connect(&session_, &Session::report_changed, this, [this] { scan_->hide(); busy_->clear(); });
    connect(&session_, &Session::show_requested, this, [this](const QString& name, int line) { show_resource(name, line); });
    connect(&session_, &Session::show_on_requested, this, [this](int page, const QString& path) { open_page(PageId(page), path); });
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] { if (theme_ != "light" && theme_ != "dark") set_theme(theme_); });
    for (int i = 0; i < page_count; ++i) {
        const Qt::Key keys[] = {Qt::Key_1, Qt::Key_2, Qt::Key_3, Qt::Key_4, Qt::Key_5, Qt::Key_6, Qt::Key_7, Qt::Key_8, Qt::Key_9, Qt::Key_0};
        const auto key = i < 10 ? QKeySequence(Qt::CTRL | keys[i]) : QKeySequence(Qt::CTRL | Qt::SHIFT | keys[i - 10]);
        connect(new QShortcut(key, this), &QShortcut::activated, this, [this, i] { open_page(PageId(i)); });
    }
    connect(new QShortcut(QKeySequence::Find, this), &QShortcut::activated, this, &MainWindow::focus_search);
    connect(new QShortcut(QKeySequence::Open, this), &QShortcut::activated, this, &MainWindow::choose_folder);

    if (game_folder.empty()) show_state();
    else session_.open(game_folder);
}

QWidget* MainWindow::make_sidebar() {
    auto* side = new QWidget;
    side->setObjectName("sidebar");
    side->setAttribute(Qt::WA_StyledBackground);
    side->setFixedWidth(158);
    auto* layout = new QVBoxLayout(side);
    layout->setContentsMargins(8, 10, 8, 8);
    layout->setSpacing(3);
    const auto entry = [&](const PageInfo& info) {
        auto* b = new QToolButton;
        b->setText(info.title);
        b->setToolTip(info.tip);
        b->setAccessibleDescription(info.tip);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setIconSize({20, 20});
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setFocusPolicy(Qt::StrongFocus);
        b->setProperty("sidebar", true);
        b->setProperty("icon_name", info.icon);
        b->setIcon(launcher::icon(info.icon, launcher::theme().sidebar_text));
        layout->addWidget(b);
        return b;
    };
    for (int i = 0; i < page_count; ++i) {
        auto* b = entry(page_infos[i]);
        b->setCheckable(true);
        b->setChecked(i == 0);
        buttons_->addButton(b, i);
    }
    connect(buttons_, &QButtonGroup::idClicked, this, [this](int id) { open_page(PageId(id)); });
    layout->addStretch(1);
    connect(entry({"Game folder", "folder", "Open the folder of another copy (Ctrl+O)"}), &QToolButton::clicked, this, &MainWindow::choose_folder);
    auto* look = entry({"Look", "display", "Light or dark"});
    auto* menu = new QMenu(look);
    auto* group = new QActionGroup(menu);
    for (const auto& [name, value] : {std::pair{"As the desktop", ""}, {"Light", "light"}, {"Dark", "dark"}}) {
        auto* action = menu->addAction(name);
        action->setCheckable(true);
        action->setChecked(theme_ == value);
        group->addAction(action);
        connect(action, &QAction::triggered, this, [this, value = std::string(value)] { session_.settings.set("window.theme", value); session_.save_settings(); set_theme(value); });
    }
    look->setMenu(menu);
    look->setPopupMode(QToolButton::InstantPopup);
    return side;
}

void MainWindow::set_theme(const std::string& choice) {
    theme_ = choice;
    apply_look(choice);
    refresh_icons(this);
    // Lists and details hold colours of the old theme, so the pages are made again.
    const QString shown = page(page_) ? page(page_)->shown() : QString();
    for (auto*& old : pages_) if (old) { old->leave(); stack_->removeWidget(old); old->deleteLater(); old = nullptr; }
    if (session_.library()) open_page(page_, shown);
}

void MainWindow::show_state() {
    const bool ready = session_.library() != nullptr;
    for (auto* b : buttons_->buttons()) b->setEnabled(ready);
    if (ready) {
        place_->setText(qs(session_.folder()));
        setWindowTitle("Iron John Hawk Inspector: " + qs(session_.folder().filename()));
        const QString wanted = std::exchange(wanted_, {});
        wanted.isEmpty() ? open_page(page_) : show_resource(wanted);
        focus_search();
        return;
    }
    scan_->hide();
    stack_->setCurrentWidget(empty_);
    const bool opening = session_.opening();
    empty_title_->setText(opening ? "Opening the game folder…" : session_.error().isEmpty() ? "Look into your own copy of the game" : "This folder cannot be opened");
    empty_text_->setText(opening ? qs(session_.folder()) : !session_.error().isEmpty() ? session_.error() : "Choose the folder with the installed or imported game. The inspector only reads it.");
    auto* choose = empty_->findChild<QPushButton*>("choose");
    choose->setVisible(!opening);
    if (!opening) choose->setFocus();
}

void MainWindow::focus_search() {
    for (auto* edit : stack_->currentWidget()->findChildren<QLineEdit*>()) if (edit->property("page_search").toBool()) { edit->setFocus(); edit->selectAll(); return; }
}

void MainWindow::open_page(PageId id, const QString& resource, int line) {
    page_ = id;
    buttons_->button(int(id))->setChecked(true);
    if (!session_.library()) { if (!resource.isEmpty()) wanted_ = resource; return; }
    PageBase*& page = pages_[size_t(id)];
    if (!page) {
        page = make_page(id, session_);
        connect(page, &PageBase::status, place_, &QLabel::setText);
        stack_->addWidget(page);
    }
    if (stack_->currentWidget() != page) {
        for (auto* other : pages_) if (other && other != page) other->leave();
        place_->setText(qs(session_.folder()));
        stack_->setCurrentWidget(page);
    }
    page->show_resource(resource, line);
}
void MainWindow::show_resource(const QString& name, int line) {
    if (!session_.library()) { wanted_ = name; return; }
    if (name.startsWith('/')) { open_page(PageId::Saves, name); return; }
    const Resource* resource = session_.library()->find(name.toStdString());
    if (!resource) { place_->setText(name + " is not in this game folder"); if (stack_->currentWidget() == empty_) open_page(page_); return; }
    open_page(page_for(resource->type), QString::fromStdString(formats::normalise_name(resource->path)), line);
}

void MainWindow::choose_folder() {
    if (choosing_) return;
    choosing_ = true;
    auto* picker = new QFileDialog(this, "Folder of the game", qs(session_.folder()));
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->setFileMode(QFileDialog::Directory);
    picker->setOption(QFileDialog::ShowDirsOnly);
    connect(picker, &QFileDialog::fileSelected, this, [this](const QString& path) { session_.open(fp(path)); });
    connect(picker, &QObject::destroyed, this, [this] { choosing_ = false; });
    picker->open();
}
void MainWindow::dragEnterEvent(QDragEnterEvent* e) { if (e->mimeData()->hasUrls() && e->mimeData()->urls().first().isLocalFile()) e->acceptProposedAction(); }
void MainWindow::dropEvent(QDropEvent* e) {
    const QString path = e->mimeData()->urls().first().toLocalFile();
    if (QFileInfo(path).isDir()) session_.open(fp(path));
    else show_resource(path);
}
} // namespace ijh::inspector
