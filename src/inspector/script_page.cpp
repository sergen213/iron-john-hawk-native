#include "inspector/describe.h"
#include "inspector/pages.h"
#include "launcher/theme.h"
#include <QKeyEvent>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTabWidget>
#include <QTextBlock>
#include <QVBoxLayout>

namespace ijh::inspector {
using namespace formats;
namespace {
constexpr int path_role = Qt::UserRole, line_role = Qt::UserRole + 1;

class Highlighter : public QSyntaxHighlighter {
public:
    using QSyntaxHighlighter::QSyntaxHighlighter;
protected:
    void highlightBlock(const QString& line) override {
        const auto& t = launcher::theme();
        static const QRegularExpression words(R"((;.*$)|("[^"]*")|\b(PROC|ENDPROC|IF|ELSE|END|WHILE|EXIT|GOTO|procedure|string|line)\b|\b([A-Z]{4,}[A-Z0-9]*)\b|(#\w+)|\b(-?\d+)\b)");
        const QColor colors[] = {t.muted, t.good, t.bad, t.accent_text, t.warn, t.warn};
        for (auto it = words.globalMatch(line); it.hasNext();) {
            const auto m = it.next();
            for (int g = 1; g <= 6; ++g) if (m.capturedLength(g)) {
                QTextCharFormat f;
                f.setForeground(colors[g - 1]);
                if (g == 3) f.setFontWeight(QFont::Bold);
                setFormat(int(m.capturedStart(g)), int(m.capturedLength(g)), f);
            }
        }
    }
};

struct Loaded { QString source, raw; std::vector<std::pair<int, QString>> procedures; std::vector<ScriptReference> files; Facts facts; };
struct Hit { std::string path; int line; QString text; };

class ScriptPage : public PageBase {
public:
    explicit ScriptPage(Session& session) : PageBase(session), list_(new EntryList("scripts and texts")), text_(new QPlainTextEdit), mode_(choice("Form", {"Source text", "Instructions"})), search_(new QLineEdit), found_(small_label({})),
        tabs_(new QTabWidget), procedures_(tree("Procedures")), files_(tree("Files")), hits_(tree("Matches in all scripts")), facts_(new FactView) {
        text_->setReadOnly(true);
        text_->setLineWrapMode(QPlainTextEdit::NoWrap);
        text_->setAccessibleName("Script");
        text_->setObjectName("script");
        text_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        highlighter_ = new Highlighter(text_->document());
        search_->setPlaceholderText("Find in this script");
        search_->setAccessibleName("Find in this script");
        search_->setClearButtonEnabled(true);
        search_->setObjectName("find");
        found_->setMinimumWidth(80);
        auto* back = tool_button({}, "up", "Previous match (Shift+Enter)");
        auto* next = tool_button({}, "down", "Next match (Enter)");
        auto* all = tool_button("In all scripts", "search", "Find this text in every script");
        all->setObjectName("tool");
        all->setProperty("find_everywhere", true);
        auto* bar = new QWidget;
        auto* row = new QHBoxLayout(bar);
        row->setContentsMargins(0, 0, 0, 0);
        row->addWidget(mode_);
        row->addWidget(search_, 1);
        for (auto* w : std::initializer_list<QWidget*>{found_, back, next, all}) row->addWidget(w);
        tabs_->addTab(procedures_, "Procedures");
        tabs_->addTab(files_, "Files");
        tabs_->addTab(hits_, "Matches");
        tabs_->addTab(facts_, "Details");
        arrange(list_, column({bar, text_}, 1), tabs_, 230, 320);
        connect(list_, &EntryList::chosen, this, [this](const QString& key) { open(key.toStdString(), wanted_line_); wanted_line_ = 0; });
        connect(mode_, &QComboBox::currentIndexChanged, this, [this] { show_text(0); });
        connect(search_, &QLineEdit::textChanged, this, [this] { mark(true); });
        connect(next, &QToolButton::clicked, this, [this] { find(false); });
        connect(back, &QToolButton::clicked, this, [this] { find(true); });
        connect(all, &QToolButton::clicked, this, [this] { find_everywhere(); });
        search_->installEventFilter(this);
        connect(procedures_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* i) { go_to_procedure(i->data(0, line_role).toInt()); });
        connect(procedures_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* i) { go_to_procedure(i->data(0, line_role).toInt()); });
        connect(files_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* i) { if (const auto p = i->data(0, path_role).toString(); !p.isEmpty()) emit session_.show_requested(p, 0); });
        connect(hits_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* i) { go_to_hit(i); });
        connect(&session_, &Session::opened, this, [this] { fill(); });
        fill();
    }
    void show_resource(const QString& path, int line) override {
        wanted_line_ = line;
        if (path.isEmpty() || !list_->select(path.toStdString())) if (!list_->current()) list_->select_first();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* e) override {
        if (watched == search_ && e->type() == QEvent::KeyPress)
            if (const auto* key = static_cast<QKeyEvent*>(e); key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) { find(key->modifiers() & Qt::ShiftModifier); return true; }
        return PageBase::eventFilter(watched, e);
    }
    void changeEvent(QEvent* e) override {
        if (e->type() == QEvent::PaletteChange) highlighter_->rehighlight();
        PageBase::changeEvent(e);
    }

private:
    static QTreeWidget* tree(const char* name) {
        auto* t = new QTreeWidget;
        t->setHeaderHidden(true);
        t->setRootIsDecorated(false);
        t->setIndentation(10);
        t->setUniformRowHeights(true);
        t->setAccessibleName(name);
        return t;
    }
    void fill() {
        list_->set_entries(session_.library() ? entries_of(*session_.library(), {ResourceType::script, ResourceType::script_text, ResourceType::text}) : std::vector<Entry>{});
        hits_->clear();
        listings_.clear();
        if (session_.library()) return;
        loaded_ = {};
        text_->clear();
        procedures_->clear();
        files_->clear();
        facts_->show_facts({});
    }
    void open(const std::string& path, int line) {
        const Resource* resource = nullptr; // the text itself, not its compiled twin
        if (session_.library()) for (const auto& r : session_.library()->resources) if (normalise_name(r.path) == path) resource = &r;
        if (!resource) return;
        session_.run(this, ticket_, [resource](const std::shared_ptr<const Library>& library, const std::atomic<bool>&) {
            Loaded l;
            auto d = describe(*library, *resource);
            l.facts = std::move(d.facts);
            l.source = std::move(d.content);
            std::string error;
            if (resource->type != ResourceType::script) return l;
            const auto module = parse_script(library->files.read(resource->path).value_or(Bytes{}), error);
            if (!module) { l.source = "Damaged: " + text(error); return l; }
            l.raw = raw_listing(*module);
            l.files = script_references(*module);
            for (const auto& [number, words] : module->procedures) l.procedures.emplace_back(number, QString("Procedure %1   %2 words").arg(number).arg(words.size()));
            return l;
        }, [this, line](Loaded l) {
            loaded_ = std::move(l);
            facts_->show_facts(loaded_.facts);
            procedures_->clear();
            for (const auto& [number, name] : loaded_.procedures) (new QTreeWidgetItem(procedures_, {name}))->setData(0, line_role, number);
            files_->clear();
            static constexpr const char* kinds[] = {"level", "film", "sound", "picture"};
            for (const auto& ref : loaded_.files) {
                auto* item = new QTreeWidgetItem(files_, {QString("%1  %2").arg(kinds[size_t(ref.kind)], text(ref.path))});
                const std::string path = ref.kind == ScriptReference::Kind::movie ? "videos\\" + ref.path : ref.path;
                item->setToolTip(0, QString("procedure %1, line %2").arg(ref.procedure).arg(ref.line));
                const Resource* target = ref.path.contains('%') || !session_.library() ? nullptr : session_.library()->find(path);
                if (target) item->setData(0, path_role, QString::fromStdString(normalise_name(target->path)));
                else item->setForeground(0, ref.path.contains('%') ? launcher::theme().muted : launcher::theme().bad);
            }
            mode_->setEnabled(!loaded_.raw.isEmpty());
            show_text(line);
        });
    }
    void show_text(int line) { // line: of the original source, as the instructions name it; negative: of the listing
        const bool raw = (mode_->currentIndex() == 1 || line > 0) && !loaded_.raw.isEmpty();
        set_choice(mode_, raw);
        text_->setPlainText(raw ? loaded_.raw : loaded_.source);
        mark(false);
        if (line > 0) { if (const int at = int(loaded_.raw.indexOf(QRegularExpression(QString("line %1\\b").arg(line)))); at >= 0) show_position(at); }
        else if (line < 0) show_position(text_->document()->findBlockByNumber(-line - 1).position());
    }
    void show_position(int position) {
        QTextCursor c(text_->document());
        c.setPosition(position);
        c.select(QTextCursor::LineUnderCursor);
        text_->setTextCursor(c);
        text_->centerCursor();
    }
    void go_to_procedure(int number) {
        const bool raw = mode_->currentIndex() == 1;
        const auto at = text_->toPlainText().indexOf(QRegularExpression(QString(raw ? "^procedure %1 " : "^PROC %1\\b").arg(number), QRegularExpression::MultilineOption));
        if (at >= 0) show_position(int(at));
    }
    void mark(bool move) { // all matches; the first one after the caret is chosen
        const QString words = search_->text();
        QList<QTextEdit::ExtraSelection> marks;
        int count = 0;
        if (!words.isEmpty()) {
            QTextCharFormat f;
            QColor back = launcher::theme().warn;
            back.setAlpha(90);
            f.setBackground(back);
            for (QTextCursor c = text_->document()->find(words, 0); !c.isNull(); c = text_->document()->find(words, c)) {
                ++count;
                if (marks.size() < 2000) marks.append({c, f});
            }
        }
        text_->setExtraSelections(marks);
        found_->setText(words.isEmpty() ? QString() : count == 1 ? QString("1 match") : QString("%1 matches").arg(count));
        if (!move || !count) return;
        QTextCursor c = text_->textCursor();
        c.setPosition(c.selectionStart());
        text_->setTextCursor(c);
        find(false);
    }
    void find(bool backwards) {
        const auto flags = backwards ? QTextDocument::FindBackward : QTextDocument::FindFlags();
        if (search_->text().isEmpty() || text_->find(search_->text(), flags)) return;
        QTextCursor c = text_->textCursor(); // around the end
        c.movePosition(backwards ? QTextCursor::End : QTextCursor::Start);
        text_->setTextCursor(c);
        text_->find(search_->text(), flags);
    }
    void find_everywhere() {
        const QString words = search_->text();
        if (words.isEmpty() || !session_.library()) { search_->setFocus(); return; }
        tabs_->setCurrentWidget(hits_);
        hits_->clear();
        new QTreeWidgetItem(hits_, {"Searching…"});
        if (!listings_.empty()) return show_hits(words);
        session_.run(this, search_ticket_, [](const std::shared_ptr<const Library>& library, const std::atomic<bool>& stop) {
            std::vector<std::pair<std::string, QString>> listings;
            for (const Resource& r : library->resources) {
                if (stop) break;
                std::string error;
                if (r.type == ResourceType::script) {
                    if (const auto module = parse_script(library->files.read(r.path).value_or(Bytes{}), error)) listings.emplace_back(normalise_name(r.path), text(list_script(*module, library->names)));
                } else if (r.type == ResourceType::script_text || r.type == ResourceType::text) listings.emplace_back(normalise_name(r.path), text(ByteReader::text(library->files.read(r.path).value_or(Bytes{}))));
            }
            return listings;
        }, [this, words](std::vector<std::pair<std::string, QString>> l) { listings_ = std::move(l); show_hits(words); });
    }
    void show_hits(const QString& words) {
        hits_->clear();
        int count = 0;
        constexpr int limit = 1000;
        for (const auto& [path, listing] : listings_) {
            QTreeWidgetItem* group = nullptr;
            qsizetype line_start = 0;
            int number = 1;
            for (qsizetype at = listing.indexOf(words, 0, Qt::CaseInsensitive); at >= 0 && count < limit; at = listing.indexOf(words, at, Qt::CaseInsensitive)) {
                for (qsizetype n; (n = listing.indexOf('\n', line_start)) >= 0 && n < at; ++number) line_start = n + 1;
                qsizetype end = listing.indexOf('\n', at);
                if (end < 0) end = listing.size();
                if (!group) { group = new QTreeWidgetItem(hits_, {text(path)}); group->setForeground(0, launcher::theme().accent_text); group->setToolTip(0, text(path)); }
                auto* item = new QTreeWidgetItem(group, {listing.mid(line_start, end - line_start).simplified()});
                item->setData(0, path_role, QString::fromStdString(path));
                item->setData(0, line_role, number);
                item->setToolTip(0, item->text(0));
                ++count;
                at = end;
            }
            if (group) group->setExpanded(true);
        }
        if (!count) new QTreeWidgetItem(hits_, {"No script has this text."});
        else if (count == limit) new QTreeWidgetItem(hits_, {QString("Only the first %1 matches are listed.").arg(limit)});
    }
    void go_to_hit(QTreeWidgetItem* i) {
        const QString path = i->data(0, path_role).toString();
        if (path.isEmpty()) return;
        set_choice(mode_, 0);
        wanted_line_ = -i->data(0, line_role).toInt();
        list_->select(path.toStdString());
    }
    EntryList* list_;
    QPlainTextEdit* text_;
    QComboBox* mode_;
    QLineEdit* search_;
    QLabel* found_;
    QTabWidget* tabs_;
    QTreeWidget *procedures_, *files_, *hits_;
    FactView* facts_;
    Highlighter* highlighter_;
    Loaded loaded_;
    std::vector<std::pair<std::string, QString>> listings_;
    int wanted_line_ = 0;
    Ticket ticket_, search_ticket_;
};
} // namespace
PageBase* make_script_page(Session& session) { return new ScriptPage(session); }
} // namespace ijh::inspector
