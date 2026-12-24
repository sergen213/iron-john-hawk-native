#include "inspector/describe.h"
#include "inspector/hex_view.h"
#include "inspector/pages.h"
#include "launcher/theme.h"
#include <set>
#include <QHeaderView>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QVBoxLayout>

namespace ijh::inspector {
namespace {
constexpr int path_role = Qt::UserRole, type_role = Qt::UserRole + 1;

class BrowserPage : public PageBase {
public:
    explicit BrowserPage(Session& session) : PageBase(session), search_(new QLineEdit), type_(choice("Type", {"All types"})), tree_(new QTreeWidget), count_(small_label({})), name_(new QLabel),
        open_(tool_button("Open", "search", "Show on the page made for this type (Enter)")), export_(tool_button("Export…", "export", "Copy the chosen files or folders out of the game")), tabs_(new QTabWidget),
        picture_(new ImageView), facts_(new FactView), content_(new QPlainTextEdit), hex_(new HexView), meaning_(small_label({})), links_(new QTreeWidget) {
        search_->setPlaceholderText("Search names");
        search_->setAccessibleName("Search names");
        search_->setClearButtonEnabled(true);
        search_->setProperty("page_search", true);
        type_->setObjectName("type");
        tree_->setObjectName("resources");
        tree_->setAccessibleName("Resources");
        tree_->setHeaderLabels({"Name", "Type", "Size"});
        tree_->setUniformRowHeights(true);
        tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
        tree_->setIndentation(14);
        tree_->header()->setStretchLastSection(false);
        tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        tree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        tree_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        content_->setReadOnly(true);
        content_->setLineWrapMode(QPlainTextEdit::NoWrap);
        content_->setAccessibleName("Contents");
        links_->setObjectName("links");
        links_->setAccessibleName("References");
        links_->setHeaderLabels({"File", "How"});
        links_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        links_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        links_->header()->setStretchLastSection(false);
        links_->setIndentation(12);
        name_->setObjectName("name");
        name_->setText("Nothing chosen");
        name_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        name_->setMinimumWidth(80);

        auto* overview = new QSplitter;
        overview->addWidget(facts_);
        overview->addWidget(column({picture_, picture_->zoom_controls()}, 0));
        overview->setHandleWidth(8);
        overview->setSizes({300, 400});
        tabs_->addTab(overview, "Overview");
        tabs_->addTab(content_, "Contents");
        tabs_->addTab(column({hex_, meaning_}, 0), "Bytes");
        tabs_->addTab(links_, "References");
        auto* head = new QWidget;
        auto* row = new QHBoxLayout(head);
        row->setContentsMargins(2, 0, 2, 0);
        row->addWidget(name_, 1);
        row->addWidget(open_);
        row->addWidget(export_);
        arrange(column({search_, type_, tree_, count_}, 2), column({head, tabs_}, 1), nullptr, 420);

        connect(search_, &QLineEdit::textChanged, this, [this] { filter(); });
        connect(search_, &QLineEdit::returnPressed, tree_, qOverload<>(&QWidget::setFocus));
        connect(type_, &QComboBox::currentIndexChanged, this, [this] { filter(); });
        connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) { show_item(item); });
        connect(tree_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { if (!item->childCount()) emit session_.show_requested(item->data(0, path_role).toString(), 0); });
        connect(open_, &QToolButton::clicked, this, [this] { if (!path_.empty()) emit session_.show_requested(QString::fromStdString(path_), 0); });
        connect(export_, &QToolButton::clicked, this, [this] { export_chosen(); });
        connect(hex_, &HexView::caret_moved, meaning_, &QLabel::setText);
        connect(links_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { if (const auto path = item->data(0, path_role).toString(); !path.isEmpty()) show_resource(path, 0); });
        connect(&session_, &Session::opened, this, [this] { fill(); });
        connect(&session_, &Session::report_changed, this, [this] { show_links(); });
        fill();
    }

    void show_resource(const QString& path, int) override {
        if (path.isEmpty()) return;
        if (const auto found = items_.find(path.toStdString()); found != items_.end()) {
            if (found->second->isHidden()) { search_->clear(); type_->setCurrentIndex(0); }
            for (auto* p = found->second->parent(); p; p = p->parent()) p->setExpanded(true);
            tree_->setCurrentItem(found->second);
            tree_->scrollToItem(found->second, QAbstractItemView::PositionAtCenter);
        }
    }

    QString shown() const override { return QString::fromStdString(path_); }

private:
    void fill() {
        const auto library = session_.library();
        tree_->clear();
        items_.clear();
        path_.clear();
        show_item(nullptr);
        {
            const QSignalBlocker quiet(type_);
            type_->clear();
            type_->addItem("All types", -1);
        }
        if (!library) { count_->clear(); return; }
        std::map<std::string, QTreeWidgetItem*> folders;
        std::array<int, formats::resource_type_count> counts{};
        const QIcon folder_icon = launcher::icon("folder", launcher::theme().muted), archive_icon = launcher::icon("archive", launcher::theme().accent_text);
        const auto folder = [&](auto&& self, const std::string& path, std::string_view spelled) -> QTreeWidgetItem* {
            if (path.empty()) return nullptr;
            auto [entry, added] = folders.try_emplace(path);
            if (!added) return entry->second;
            const size_t cut = path.rfind('\\');
            auto* parent = self(self, cut == std::string::npos ? std::string() : path.substr(0, cut), spelled.substr(0, cut == std::string::npos ? 0 : cut));
            auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree_);
            item->setText(0, text(spelled.substr(cut + 1)));
            item->setIcon(0, folder_icon);
            return entry->second = item;
        };
        for (const Resource& r : library->resources) {
            const std::string key = formats::normalise_name(r.path);
            const size_t cut = key.rfind('\\');
            auto* parent = cut == std::string::npos ? nullptr : folder(folder, key.substr(0, cut), std::string_view(r.path).substr(0, cut));
            auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree_);
            item->setText(0, text(std::string_view(r.path).substr(cut + 1)));
            item->setText(1, text(formats::type_name(r.type)));
            item->setText(2, human_size(r.size));
            item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
            item->setForeground(1, launcher::theme().muted);
            item->setForeground(2, launcher::theme().muted);
            item->setData(0, path_role, QString::fromStdString(key));
            item->setData(0, type_role, int(r.type));
            items_.emplace(key, item);
            ++counts[size_t(r.type)];
        }
        for (const auto& archive : library->files.archives())
            if (const auto found = folders.find(archive.folder); found != folders.end()) {
                found->second->setIcon(0, archive_icon);
                found->second->setText(1, "archive");
                found->second->setForeground(1, launcher::theme().muted);
                found->second->setText(2, QString("%1 files").arg(archive.gob.entries().size()));
                found->second->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
                found->second->setForeground(2, launcher::theme().muted);
            }
        const QSignalBlocker quiet(type_);
        for (int t = 0; t < formats::resource_type_count; ++t)
            if (counts[size_t(t)]) type_->addItem(QString("%1 (%2)").arg(text(formats::type_name(ResourceType(t)))).arg(counts[size_t(t)]), t);
        filter();
    }
    void filter() {
        const QString words = search_->text().simplified().replace('/', '\\');
        const int type = type_->currentData().toInt();
        const bool active = !words.isEmpty() || type >= 0;
        int shown = 0;
        const auto visit = [&](auto&& self, QTreeWidgetItem* item) -> bool {
            bool any = false;
            if (item->data(0, path_role).isValid()) {
                any = (type < 0 || item->data(0, type_role).toInt() == type) && item->data(0, path_role).toString().contains(words, Qt::CaseInsensitive);
                shown += any;
            } else {
                for (int i = 0; i < item->childCount(); ++i) any |= self(self, item->child(i));
                item->setExpanded(active && any);
            }
            item->setHidden(!any);
            return any;
        };
        tree_->setUpdatesEnabled(false);
        for (int i = 0; i < tree_->topLevelItemCount(); ++i) visit(visit, tree_->topLevelItem(i));
        tree_->setUpdatesEnabled(true);
        count_->setText(active ? QString("%1 of %2 files").arg(shown).arg(items_.size()) : QString("%1 files").arg(shown));
    }
    void show_item(QTreeWidgetItem* item) {
        const QString path = item ? item->data(0, path_role).toString() : QString();
        path_ = path.toStdString();
        const auto library = session_.library();
        const Resource* resource = library && !path_.empty() ? library->find(path_) : nullptr;
        // find() prefers compiled forms; a text that has one is still shown itself.
        if (resource && formats::normalise_name(resource->path) != path_) for (const auto& r : library->resources) if (formats::normalise_name(r.path) == path_) resource = &r;
        open_->setEnabled(resource && page_for(resource->type) != PageId::Resources);
        export_->setEnabled(item != nullptr);
        name_->setText(item ? resource ? text(resource->path) : item->text(0) : "Nothing chosen");
        if (!resource) {
            ticket_.cancel();
            facts_->show_facts(folder_facts(item));
            picture_->set_message(item ? "Choose a file in this folder" : "Choose a file on the left");
            content_->clear();
            hex_->set_data({});
            show_links();
            return;
        }
        struct Loaded { Description description; Blob blob; std::string error; };
        session_.run(this, ticket_, [resource](const std::shared_ptr<const Library>& lib, const std::atomic<bool>&) {
            Loaded l{describe(*lib, *resource), {}, {}};
            if (auto blob = lib->read(lib, *resource, l.error)) l.blob = std::move(*blob);
            return l;
        }, [this](Loaded l) {
            if (!l.error.empty()) l.description.facts.add("Problem", l.error);
            facts_->show_facts(l.description.facts);
            if (l.description.picture.isNull()) picture_->set_message("No picture for this type");
            else picture_->set_image(l.description.picture);
            content_->setPlainText(l.description.content.isEmpty() ? "This type has no text. See the bytes." : l.description.content);
            hex_->set_data(std::move(l.blob));
        });
        show_links();
    }
    Facts folder_facts(QTreeWidgetItem* item) const {
        Facts f;
        if (!item) return f;
        int files = 0;
        const auto visit = [&](auto&& self, QTreeWidgetItem* i) -> void { if (!i->childCount()) ++files; for (int c = 0; c < i->childCount(); ++c) self(self, i->child(c)); };
        visit(visit, item);
        f.group(item->text(1) == "archive" ? "Archive" : "Folder");
        f.add("Name", item->text(0));
        f.add("Files", files);
        return f;
    }
    void show_links() {
        links_->clear();
        if (path_.empty()) return;
        const auto& report = session_.report();
        if (!report) { new QTreeWidgetItem(links_, {"The files are still being read…"}); return; }
        const auto add = [&](const QString& title, const std::vector<const Reference*>& list, bool from) {
            auto* group = new QTreeWidgetItem(links_, {QString("%1 (%2)").arg(title).arg(list.size())});
            for (const Reference* r : list) {
                const std::string& other = from ? r->from : r->to;
                auto* item = new QTreeWidgetItem(group, {text(other), text(r->how)});
                item->setToolTip(0, text(other));
                if (r->missing) { item->setText(1, "not there: " + text(r->how)); item->setForeground(1, launcher::theme().bad); }
                else item->setData(0, path_role, QString::fromStdString(other));
            }
            group->setExpanded(true);
        };
        add("Named by", report->references.used_by(path_), true);
        add("Names", report->references.uses(path_), false);
    }
    void export_chosen() {
        const auto library = session_.library();
        if (!library) return;
        std::set<std::string> names;
        const auto visit = [&](auto&& self, QTreeWidgetItem* item) -> void { // what the filter hides is not meant
            if (item->isHidden()) return;
            if (const auto path = item->data(0, path_role); path.isValid()) names.insert(path.toString().toStdString());
            for (int i = 0; i < item->childCount(); ++i) self(self, item->child(i));
        };
        for (auto* item : tree_->selectedItems()) visit(visit, item);
        std::vector<const Resource*> list;
        for (const Resource& r : library->resources) if (names.contains(formats::normalise_name(r.path))) list.push_back(&r);
        open_export_dialog(this, session_, std::move(list));
    }

    QLineEdit* search_;
    QComboBox* type_;
    QTreeWidget* tree_;
    QLabel *count_, *name_;
    QToolButton *open_, *export_;
    QTabWidget* tabs_;
    ImageView* picture_;
    FactView* facts_;
    QPlainTextEdit* content_;
    HexView* hex_;
    QLabel* meaning_;
    QTreeWidget* links_;
    std::map<std::string, QTreeWidgetItem*> items_;
    std::string path_;
    Ticket ticket_;
};
} // namespace
PageBase* make_browser_page(Session& session) { return new BrowserPage(session); }
} // namespace ijh::inspector
