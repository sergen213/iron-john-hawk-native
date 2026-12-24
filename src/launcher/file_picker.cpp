#include "launcher/file_picker.h"
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QScreen>
#include <QStandardPaths>
#include <QStorageInfo>
#include "launcher/theme.h"
#include "launcher/widgets.h"

namespace ijh::launcher {
namespace {
constexpr int kPath = Qt::UserRole, kFolder = Qt::UserRole + 1;
QString last_folder; // for the next dialog

QListWidget* large_list(const QString& name) {
    auto* list = new QListWidget;
    list->setAccessibleName(name);
    list->setIconSize({24, 24});
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setTextElideMode(Qt::ElideMiddle);
    list->setUniformItemSizes(true);
    scroll_by_touch(list);
    return list;
}
QListWidgetItem* add(QListWidget* list, const char* icon_name, const QString& text, const QString& path, bool folder) {
    QIcon picture = icon(icon_name, folder ? theme().accent_text : theme().muted);
    picture.addPixmap(icon(icon_name, theme().on_accent).pixmap(QSize(72, 72)), QIcon::Selected);
    auto* item = new QListWidgetItem(picture, text, list);
    item->setData(kPath, path);
    item->setData(kFolder, folder);
    item->setSizeHint({0, 46});
    return item;
}
} // namespace

FilePicker::FilePicker(QWidget* parent, Mode mode, const QString& title, const QStringList& patterns) : QDialog(parent), mode_(mode), patterns_(patterns) {
    setObjectName("file_picker");
    setWindowTitle(title);
    setAttribute(Qt::WA_DeleteOnClose);
    const QSize room = parent ? parent->window()->size() : screen()->availableSize();
    resize(room.boundedTo({980, 700}) - QSize(24, 24));

    auto* all = new QVBoxLayout(this);
    all->setContentsMargins(20, 16, 20, 18);
    all->setSpacing(12);
    all->addWidget(text_label(title, "section"));
    auto* where = new QHBoxLayout;
    where->setSpacing(10);
    up_ = button(tr("Up"), "up");
    up_->setObjectName("up");
    up_->setAutoDefault(false);
    path_ = new QLineEdit;
    path_->setObjectName("path");
    path_->setAccessibleName(tr("Folder"));
    where->addWidget(up_);
    where->addWidget(path_, 1);
    all->addLayout(where);

    auto* lists = new QHBoxLayout;
    lists->setSpacing(12);
    places_ = large_list(tr("Places"));
    places_->setObjectName("places");
    places_->setFixedWidth(std::clamp(width() / 4, 150, 230));
    entries_ = large_list(tr("Contents of the folder"));
    entries_->setObjectName("entries");
    lists->addWidget(places_);
    lists->addWidget(entries_, 1);
    all->addLayout(lists, 1);
    empty_ = text_label({}, "muted");
    all->addWidget(empty_);

    auto* bottom = new QHBoxLayout;
    bottom->setSpacing(10);
    if (mode == File && !patterns.isEmpty()) {
        all_files_ = new Toggle;
        all_files_->setObjectName("all_files");
        all_files_->setAccessibleName(tr("Show all files"));
        bottom->addWidget(all_files_);
        bottom->addWidget(new QLabel(tr("Show all files")));
        connect(all_files_, &QAbstractButton::toggled, this, [this] { show_folder(folder_); });
    }
    bottom->addStretch(1);
    auto* cancel = button(tr("Cancel"));
    cancel->setAutoDefault(false);
    choose_ = button(mode == File ? tr("Open") : tr("Choose this folder"), nullptr, true);
    choose_->setObjectName("choose");
    choose_->setAutoDefault(false);
    bottom->addWidget(cancel);
    bottom->addWidget(choose_);
    all->addLayout(bottom);

    connect(up_, &QPushButton::clicked, this, [this] { const QString child = folder_; show_folder(QFileInfo(folder_).path(), child); });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(choose_, &QPushButton::clicked, this, &FilePicker::choose);
    connect(path_, &QLineEdit::editingFinished, this, [this] {
        const QFileInfo typed(path_->text().trimmed());
        if (typed.isDir()) { if (typed.absoluteFilePath() != folder_) show_folder(typed.absoluteFilePath()); }
        else if (typed.isFile() && mode_ == File) show_folder(typed.absolutePath(), typed.absoluteFilePath());
        else path_->setText(folder_);
    });
    connect(places_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { show_folder(item->data(kPath).toString()); });
    connect(entries_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { if (item->data(kFolder).toBool()) enter_current(); });
    connect(entries_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) {
        // The first click of a double click on a folder already opened it; the second one lands on something else.
        if (!entered_.isValid() || entered_.elapsed() > QApplication::doubleClickInterval()) enter_current();
    });
    connect(entries_, &QListWidget::currentItemChanged, this, &FilePicker::refresh_choice);
    for (auto* list : {places_, entries_}) list->installEventFilter(this);
    fill_places();
}

bool FilePicker::eventFilter(QObject* object, QEvent* e) {
    if (e->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(e)->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            if (object == entries_) enter_current();
            else if (auto* item = places_->currentItem()) { show_folder(item->data(kPath).toString()); entries_->setFocus(); }
            return true;
        }
        if (key == Qt::Key_Backspace && object == entries_) { up_->click(); return true; }
    }
    return QDialog::eventFilter(object, e);
}

void FilePicker::fill_places() {
    const auto standard = [this](const char* icon_name, const QString& name, QStandardPaths::StandardLocation where) {
        const QString path = QStandardPaths::writableLocation(where);
        if (QFileInfo(path).isDir() && (where == QStandardPaths::HomeLocation || path != QDir::homePath())) add(places_, icon_name, name, path, true);
    };
    standard("home", tr("Home"), QStandardPaths::HomeLocation);
    standard("folder", tr("Downloads"), QStandardPaths::DownloadLocation);
    standard("folder", tr("Documents"), QStandardPaths::DocumentsLocation);
    standard("folder", tr("Desktop"), QStandardPaths::DesktopLocation);
    for (const auto& volume : QStorageInfo::mountedVolumes()) { // sticks, SD cards and discs
        const QString root = volume.rootPath();
        if (!volume.isReady() || !(root.startsWith("/run/media/") || root.startsWith("/media/") || root.startsWith("/mnt/"))) continue;
        add(places_, "disc", QFileInfo(root).fileName(), root, true)->setToolTip(root);
    }
    add(places_, "installation", tr("This computer"), "/", true);
}

void FilePicker::show_folder(const QString& folder, const QString& select) {
    QDir dir(folder);
    if (!dir.exists()) dir.setPath(QDir::homePath());
    folder_ = dir.absolutePath();
    path_->setText(folder_);
    up_->setEnabled(!dir.isRoot());
    entries_->clear();
    int files = 0;
    dir.setSorting(QDir::Name | QDir::IgnoreCase | QDir::DirsFirst | QDir::LocaleAware);
    const bool filtered = mode_ == File && !patterns_.isEmpty() && !all_files_->isChecked();
    for (const auto& info : dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot)) {
        const bool is_folder = info.isDir();
        if (!is_folder && filtered && !QDir::match(patterns_, info.fileName())) { ++files; continue; }
        auto* item = add(entries_, is_folder ? "folder" : "file", is_folder ? info.fileName() : info.fileName() + "   " + human_size(uint64_t(info.size())), info.absoluteFilePath(), is_folder);
        if (!is_folder && mode_ == Folder) item->setFlags(Qt::NoItemFlags); // shown so that the folder can be recognised
        if (info.absoluteFilePath() == select) entries_->setCurrentItem(item);
    }
    if (entries_->count() == 0) empty_->setText(files ? tr("No suitable files here. “Show all files” lists the others.") : tr("This folder is empty."));
    empty_->setVisible(entries_->count() == 0);
    if (!entries_->currentItem() && entries_->count() && mode_ == File) entries_->setCurrentRow(0);
    if (entries_->currentItem()) entries_->scrollToItem(entries_->currentItem());
    refresh_choice();
}

void FilePicker::enter_current() {
    const auto* item = entries_->currentItem();
    if (!item || !(item->flags() & Qt::ItemIsEnabled)) return;
    if (!item->data(kFolder).toBool()) return choose();
    entered_.start();
    show_folder(item->data(kPath).toString());
}

void FilePicker::refresh_choice() {
    const auto* item = entries_->currentItem();
    choose_->setEnabled(mode_ == Folder || (item && !item->data(kFolder).toBool()));
}

void FilePicker::choose() {
    const auto* item = entries_->currentItem();
    const QString path = mode_ == Folder ? folder_ : item ? item->data(kPath).toString() : QString();
    if (path.isEmpty()) return;
    last_folder = folder_;
    accept();
    emit chosen(path);
}

void pick(QWidget* parent, FilePicker::Mode mode, const QString& title, const QStringList& patterns, std::function<void(const std::filesystem::path&)> chosen) {
    auto* dialog = new FilePicker(parent->window(), mode, title, patterns);
    const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    dialog->show_folder(!last_folder.isEmpty() ? last_folder : QFileInfo(downloads).isDir() ? downloads : QDir::homePath());
    // Queued: the next step may open a dialog of its own or replace the page.
    QObject::connect(dialog, &FilePicker::chosen, parent, [chosen = std::move(chosen)](const QString& path) { chosen(path.toStdString()); }, Qt::QueuedConnection);
    dialog->open();
    dialog->findChild<QListWidget*>("entries")->setFocus();
}
} // namespace ijh::launcher
