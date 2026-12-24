#include "inspector/pages.h"
#include "launcher/theme.h"
#include <QApplication>
#include <QClipboard>
#include <QHeaderView>
#include <QProgressBar>
#include <QVBoxLayout>

namespace ijh::inspector {
namespace {
class ReportPage : public PageBase {
public:
    explicit ReportPage(Session& session) : PageBase(session), head_(new QLabel), bar_(new QProgressBar), search_(new QLineEdit), table_(new QTreeWidget) {
        head_->setObjectName("name");
        bar_->setTextVisible(false);
        search_->setPlaceholderText("Search findings");
        search_->setAccessibleName("Search findings");
        search_->setClearButtonEnabled(true);
        search_->setProperty("page_search", true);
        search_->setMaximumWidth(300);
        table_->setObjectName("findings");
        table_->setAccessibleName("Findings");
        table_->setHeaderLabels({"Kind", "File", "Finding"});
        table_->setRootIsDecorated(false);
        table_->setAlternatingRowColors(true);
        table_->setUniformRowHeights(true);
        table_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        table_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        auto* copy = tool_button("Copy as text", nullptr, "The whole report, for a bug report");
        auto* row = new QHBoxLayout;
        row->addWidget(search_, 1);
        static constexpr const char* names[] = {"Damaged", "Missing", "Notes"};
        static constexpr const char* tips[] = {"Files that cannot be read as what they are", "Files that levels, scripts or animations name but that are not there", "Oddities that the program copes with"};
        for (int i = 0; i < 3; ++i) {
            shown_[i] = tool_button(names[i], nullptr, tips[i], true);
            shown_[i]->setChecked(true);
            connect(shown_[i], &QToolButton::toggled, this, [this] { filter(); });
            row->addWidget(shown_[i]);
        }
        row->addStretch(1);
        row->addWidget(copy);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(12, 12, 12, 12);
        layout->setSpacing(8);
        layout->addWidget(head_);
        layout->addWidget(bar_);
        layout->addLayout(row);
        layout->addWidget(table_, 1);
        layout->addWidget(small_label("Enter or a double click shows the file."));
        connect(copy, &QToolButton::clicked, this, [this] { if (session_.report()) QApplication::clipboard()->setText(QString::fromStdString(report_text(*session_.report()))); });
        connect(search_, &QLineEdit::textChanged, this, [this] { filter(); });
        connect(table_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { emit session_.show_on_requested(int(PageId::Resources), item->text(1)); });
        connect(&session_, &Session::opened, this, [this] { fill(); });
        connect(&session_, &Session::report_changed, this, [this] { fill(); });
        connect(&session_, &Session::scan_progress, this, [this](int done, int steps) { bar_->setRange(0, steps); bar_->setValue(done); });
        fill();
    }
    void show_resource(const QString&, int) override {}

private:
    void fill() {
        table_->clear();
        const auto& report = session_.report();
        bar_->setVisible(!report && session_.library());
        if (!report) { head_->setText(session_.library() ? "Every file is being read and every name followed…" : "No game is open"); return; }
        std::array<int, 3> counts{};
        static constexpr const char* kinds[] = {"damaged", "missing", "note"};
        const QColor colors[] = {launcher::theme().bad, launcher::theme().warn, launcher::theme().muted};
        for (const Finding& f : report->findings) {
            const auto s = size_t(f.severity);
            ++counts[s];
            auto* item = new QTreeWidgetItem(table_, {kinds[s], text(f.resource), text(f.text)});
            item->setForeground(0, colors[s]);
            item->setData(0, Qt::UserRole, int(s));
            item->setToolTip(2, text(f.text));
        }
        head_->setText(QString("%1 files read, %2 names followed: %3 damaged, %4 missing, %5 notes").arg(report->checked).arg(report->references.list.size()).arg(counts[0]).arg(counts[1]).arg(counts[2]));
        filter();
    }
    void filter() {
        for (int i = 0; i < table_->topLevelItemCount(); ++i) {
            auto* item = table_->topLevelItem(i);
            const QString words = search_->text().trimmed();
            item->setHidden(!shown_[item->data(0, Qt::UserRole).toInt()]->isChecked() || !(item->text(1).contains(words, Qt::CaseInsensitive) || item->text(2).contains(words, Qt::CaseInsensitive)));
        }
    }
    QLabel* head_;
    QProgressBar* bar_;
    QLineEdit* search_;
    QTreeWidget* table_;
    QToolButton* shown_[3];
};
} // namespace
PageBase* make_report_page(Session& session) { return new ReportPage(session); }
} // namespace ijh::inspector
