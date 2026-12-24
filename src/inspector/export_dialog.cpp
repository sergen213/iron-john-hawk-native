#include "inspector/pages.h"
#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>

namespace ijh::inspector {
namespace {
class ExportDialog : public QDialog {
public:
    ExportDialog(QWidget* parent, Session& session, std::vector<const Resource*> chosen)
        : QDialog(parent), library_(session.library()), chosen_(std::move(chosen)), folder_(new QLineEdit), png_(new QCheckBox("Pictures, fonts and first frames of animations as PNG")), problem_(new QLabel), bar_(new QProgressBar),
          start_(new QPushButton("Export")), close_(new QPushButton("Cancel")) {
        setObjectName("export_dialog");
        setWindowTitle("Export");
        setAttribute(Qt::WA_DeleteOnClose);
        uint64_t size = 0;
        for (const auto* r : chosen_) size += r->size;
        auto* head = new QLabel(chosen_.size() == 1 ? QString("Export %1").arg(file_name(formats::normalise_name(chosen_[0]->path))) : QString("Export %1 files").arg(chosen_.size()));
        head->setObjectName("title");
        auto* note = new QLabel(QString("Copies %1 out of your game into a folder of your choice. The game folder is not changed. The files belong to the makers of the game: keep the copies for yourself.").arg(human_size(size)));
        note->setWordWrap(true);
        folder_->setObjectName("folder");
        folder_->setPlaceholderText("Folder for the copies");
        folder_->setAccessibleName("Folder for the copies");
        auto* browse = new QPushButton("Choose…");
        problem_->setWordWrap(true);
        problem_->setObjectName("problem");
        problem_->setMinimumWidth(480);
        bar_->setRange(0, int(chosen_.size()));
        bar_->setTextVisible(false);
        bar_->hide();
        start_->setObjectName("start");
        start_->setProperty("primary", true);
        start_->setDefault(true);
        auto* layout = new QVBoxLayout(this);
        layout->setSpacing(12);
        layout->addWidget(head);
        layout->addWidget(note);
        auto* row = new QHBoxLayout;
        row->addWidget(folder_, 1);
        row->addWidget(browse);
        layout->addLayout(row);
        layout->addWidget(png_);
        layout->addWidget(problem_);
        layout->addWidget(bar_);
        auto* buttons = new QHBoxLayout;
        buttons->addStretch(1);
        buttons->addWidget(close_);
        buttons->addWidget(start_);
        layout->addLayout(buttons);
        connect(folder_, &QLineEdit::textChanged, this, [this] { check(); });
        connect(browse, &QPushButton::clicked, this, [this] {
            auto* picker = new QFileDialog(this, "Folder for the copies", folder_->text().isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) : folder_->text());
            picker->setAttribute(Qt::WA_DeleteOnClose);
            picker->setFileMode(QFileDialog::Directory);
            picker->setOption(QFileDialog::ShowDirsOnly);
            connect(picker, &QFileDialog::fileSelected, folder_, &QLineEdit::setText);
            picker->open();
        });
        connect(start_, &QPushButton::clicked, this, [this] { run(); });
        connect(close_, &QPushButton::clicked, this, &QDialog::reject);
        check();
    }
    ~ExportDialog() override { ticket_.cancel(); }

private:
    void check() {
        const std::string problem = folder_->text().trimmed().isEmpty() ? "Choose a folder." : export_problem(*library_, fp(folder_->text().trimmed()));
        problem_->setText(QString::fromStdString(problem));
        start_->setEnabled(problem.empty());
    }
    void run() {
        for (QWidget* w : std::initializer_list<QWidget*>{folder_, png_, start_}) w->setEnabled(false);
        bar_->show();
        auto stop = ticket_.renew();
        const auto report = [self = QPointer<ExportDialog>(this), stop](size_t done) {
            if (done % 8 == 0) QMetaObject::invokeMethod(qApp, [self, done] { if (self) self->bar_->setValue(int(done)); });
        };
        // Not on the thread of the pages, which stay usable; this needs its own GameFiles for that.
        QtConcurrent::run([root = library_->files.root(), names = paths(), target = fp(folder_->text().trimmed()), png = png_->isChecked(), report, stop] {
            std::string error;
            const auto library = Library::open(root, error);
            if (!library) return ExportResult{0, {error}};
            std::vector<const Resource*> list;
            for (const auto& name : names) if (const auto* r = library->find(name)) list.push_back(r);
            return export_resources(library, list, target, {png}, report, *stop);
        }).then(this, [this](ExportResult result) {
            bar_->setValue(bar_->maximum());
            QString text = QString("%1 of %2 files written.").arg(result.written).arg(chosen_.size());
            for (size_t i = 0; i < std::min<size_t>(result.problems.size(), 8); ++i) text += '\n' + QString::fromStdString(result.problems[i]);
            if (result.problems.size() > 8) text += QString("\nand %1 more problems").arg(result.problems.size() - 8);
            problem_->setText(text);
            close_->setText("Close");
            close_->setFocus();
        });
    }
    std::vector<std::string> paths() const {
        std::vector<std::string> names;
        for (const auto* r : chosen_) names.push_back(r->path);
        return names;
    }
    std::shared_ptr<const Library> library_;
    std::vector<const Resource*> chosen_;
    QLineEdit* folder_;
    QCheckBox* png_;
    QLabel* problem_;
    QProgressBar* bar_;
    QPushButton *start_, *close_;
    Ticket ticket_;
};
} // namespace

void open_export_dialog(QWidget* parent, Session& session, std::vector<const Resource*> chosen) {
    if (chosen.empty() || !session.library()) return;
    (new ExportDialog(parent, session, std::move(chosen)))->open();
}
} // namespace ijh::inspector
