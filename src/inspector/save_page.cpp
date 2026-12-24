#include "inspector/describe.h"
#include "inspector/level_view.h"
#include "inspector/pages.h"
#include "launcher/theme.h"
#include <QFileDialog>
#include <QHeaderView>
#include <QTabWidget>
#include <QVBoxLayout>
#include <format>

namespace ijh::inspector {
using namespace formats;
namespace {
constexpr std::string_view outside = "file:"; // keys of files that do not belong to the opened game

struct Loaded {
    Facts facts;
    QImage thumbnail;
    std::shared_ptr<const Scene> scene;
    std::optional<LevelState> state;
    std::string error;
};
// `level`: of a saved game; for the state of a level it is found by its number.
Loaded load(const Library& library, Bytes data, bool saved_game) {
    Loaded l;
    std::string level;
    if (saved_game) {
        auto game = parse_saved_game(data, l.error);
        if (!game) return l;
        l.facts.group("Saved game");
        l.facts.add("Name", game->name);
        l.facts.add("Level", game->level_path);
        l.thumbnail = to_qimage(game->thumbnail);
        level = game->level_path;
        l.state = std::move(game->state);
    } else l.state = parse_level_state(data, l.error);
    if (!l.state) return l;
    add_state_facts(l.facts, *l.state);
    if (level.empty())
        for (const LevelEntry& e : library.levels) if (e.id == l.state->level_id) level = e.path;
    if (level.empty()) l.error = "The level of this file is not in the game folder.";
    else l.scene = load_scene(library, level, *l.state, l.error);
    return l;
}

class SavePage : public PageBase {
public:
    explicit SavePage(Session& session) : PageBase(session), list_(new EntryList("saved games")), view_(new LevelView), thumbnail_(new QLabel), facts_(new FactView), picked_(new FactView), variables_(tree({"Variable", "Value"})), objects_(tree({"Object", "Place"})), tabs_(new QTabWidget) {
        auto* open = tool_button("Open a file…", "folder", "A SAVE.SAV or .LVL file from another place");
        thumbnail_->setAlignment(Qt::AlignCenter);
        thumbnail_->setAccessibleName("Picture of the saved game");
        variables_->setAccessibleName("Variables");
        objects_->setAccessibleName("Objects");
        auto* bar = new QWidget;
        auto* wrap = flow({view_->zoom_controls()}, 0);
        for (const Layer layer : {Layer::Objects, Layer::Shadows, Layer::Covering, Layer::Names, Layer::Solid, Layer::Trigger, Layer::LightAreas, Layer::Paths, Layer::Lights, Layer::Doors}) {
            const bool on = layer == Layer::Objects || layer == Layer::Shadows || layer == Layer::Covering;
            auto* b = tool_button(layer_infos[size_t(layer)].name, nullptr, layer_infos[size_t(layer)].tip, true);
            b->setChecked(on);
            view_->set_layer(layer, on);
            connect(b, &QToolButton::toggled, this, [this, layer](bool set) { view_->set_layer(layer, set); });
            wrap->addWidget(b);
        }
        view_->set_layer(Layer::Tiles, true);
        bar->setLayout(wrap);
        tabs_->addTab(column({thumbnail_, facts_}, 1), "State");
        tabs_->addTab(picked_, "Chosen");
        tabs_->addTab(objects_, "Objects");
        tabs_->addTab(variables_, "Variables");
        arrange(column({list_, open}, 0), column({bar, view_}, 1), tabs_, 260, 320);
        connect(list_, &EntryList::chosen, this, [this](const QString& key) { this->open(key.toStdString()); });
        connect(open, &QToolButton::clicked, this, [this] {
            auto* picker = new QFileDialog(this, "Open a saved game", qs(session_.paths.saves()), "Saved games and level states (*.SAV *.sav *.LVL *.lvl)");
            picker->setAttribute(Qt::WA_DeleteOnClose);
            picker->setFileMode(QFileDialog::ExistingFile);
            connect(picker, &QFileDialog::fileSelected, this, [this](const QString& path) { add_file(path); });
            picker->open();
        });
        connect(view_, &LevelView::picked, this, [this](const Pick& pick) { show_pick(pick); });
        connect(view_, &PanView::hovered, this, [this](QPointF p) { emit status(QString("map %1, %2").arg(int(p.x())).arg(int(p.y()))); });
        connect(objects_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
            if (!item) return;
            const Pick pick{Pick::Kind::Object, size_t(item->data(0, Qt::UserRole).toInt())};
            view_->select(pick, true);
            fill_pick(pick);
        });
        connect(&session_, &Session::opened, this, [this] { fill(); });
        fill();
    }
    void show_resource(const QString& path, int) override {
        if (path.startsWith('/')) { add_file(path); return; }
        if (path.startsWith(text(outside))) { add_file(path.mid(qsizetype(outside.size()))); return; }
        if (path.isEmpty() || !list_->select(path.toStdString())) if (!list_->current()) list_->select_first();
    }

private:
    static QTreeWidget* tree(const QStringList& columns) {
        auto* t = new QTreeWidget;
        t->setHeaderLabels(columns);
        t->setRootIsDecorated(false);
        t->setUniformRowHeights(true);
        t->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        t->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        t->header()->setStretchLastSection(false);
        return t;
    }
    void fill() {
        entries_.clear();
        const auto& library = session_.library();
        if (library) {
            for (Entry& e : entries_of(*library, {ResourceType::saved_game, ResourceType::level_state})) { e.detail = "in the game, " + e.detail; entries_.push_back(std::move(e)); }
            add_own_saves();
        }
        list_->set_entries(entries_);
        if (library) { if (entries_.empty()) view_->set_message("There are no saved games. Open a file from another place."); return; }
        view_->set_scene(nullptr);
        view_->set_message("No game is open");
        facts_->show_facts({});
        picked_->show_facts({});
        thumbnail_->clear();
        objects_->clear();
        variables_->clear();
    }
    void add_own_saves() { // of ijh-native
        std::error_code code;
        std::vector<std::filesystem::path> found;
        const auto options = std::filesystem::directory_options::skip_permission_denied;
        for (auto it = std::filesystem::recursive_directory_iterator(session_.paths.saves(), options, code); !code && it != std::filesystem::recursive_directory_iterator(); it.increment(code)) {
            if (it.depth() > 3) it.disable_recursion_pending();
            const auto type = resource_type(it->path().filename().string());
            if (type == ResourceType::saved_game || type == ResourceType::level_state) found.push_back(it->path());
        }
        std::ranges::sort(found);
        for (const auto& path : found) entries_.push_back({qs(path.filename()), "own saves, " + qs(path.parent_path().lexically_relative(session_.paths.saves())), std::string(outside) + path.string(), 0});
    }
    void add_file(const QString& path) {
        const std::string key = std::string(outside) + path.toStdString();
        if (std::ranges::find(entries_, key, &Entry::key) == entries_.end()) {
            entries_.push_back({qs(fp(path).filename()), qs(fp(path).parent_path()), key, 0});
            list_->set_entries(entries_);
        }
        list_->select(key);
    }
    void open(const std::string& key) {
        if (!session_.library()) return;
        view_->set_message("Loading…");
        session_.run(this, ticket_, [key](const std::shared_ptr<const Library>& library, const std::atomic<bool>&) {
            Loaded l;
            if (key.starts_with(outside)) {
                const std::string path = key.substr(outside.size());
                const auto blob = map_file(path, l.error);
                return blob ? load(*library, blob->data, resource_type(path) == ResourceType::saved_game) : l;
            }
            const Resource* r = library->find(key);
            const auto data = r ? library->files.read(r->path) : std::nullopt;
            if (!data) { l.error = "cannot be read"; return l; }
            return load(*library, *data, r->type == ResourceType::saved_game);
        }, [this](Loaded l) { show(std::move(l)); });
    }
    void show(Loaded l) {
        if (!l.error.empty()) l.facts.add("Problem", l.error);
        facts_->show_facts(l.facts);
        thumbnail_->setPixmap(l.thumbnail.isNull() ? QPixmap() : QPixmap::fromImage(l.thumbnail).scaled(160, 160));
        thumbnail_->setVisible(!l.thumbnail.isNull());
        view_->set_scene(l.scene);
        if (!l.scene) view_->set_message(text(l.error));
        else if (const SavedObject* hero = l.state->hero()) { // "Fit" shows the whole level
            view_->set_zoom(1, {});
            view_->center_on(QPointF(hero->x, hero->y - hero->z));
        }
        objects_->clear();
        variables_->clear();
        picked_->show_facts({});
        if (l.scene)
            for (size_t i = 0; i < l.scene->objects.size(); ++i) {
                const SceneObject& o = l.scene->objects[i];
                (new QTreeWidgetItem(objects_, {QString("%1  %2").arg(o.index).arg(o.name), QString("%1, %2, %3").arg(o.x).arg(o.y).arg(o.z)}))->setData(0, Qt::UserRole, int(i));
            }
        state_ = std::move(l.state);
        if (!state_) return;
        const auto& names = session_.library()->names.variables;
        for (int i = 0; i < int(state_->globals.size()); ++i) {
            const auto name = names.find(21000 + i);
            auto* item = new QTreeWidgetItem(variables_, {QString("G%1%2").arg(i).arg(name == names.end() || same_nocase(name->second, std::format("G{}", i)) ? QString() : "  " + text(name->second)), QString::number(state_->globals[size_t(i)])});
            if (!state_->globals[size_t(i)]) for (int c : {0, 1}) item->setForeground(c, launcher::theme().muted);
        }
    }
    void show_pick(const Pick& pick) { fill_pick(pick); tabs_->setCurrentWidget(picked_); }
    void fill_pick(const Pick& pick) {
        const auto& scene = view_->scene();
        if (!scene || !session_.library()) return;
        Facts f = facts_of(*scene, *session_.library(), pick);
        if (pick.kind == Pick::Kind::Object && state_) {
            const auto saved = std::ranges::find(state_->objects, scene->objects[pick.index].index, &SavedObject::index);
            if (saved != state_->objects.end()) {
                f.group("In the saved game");
                f.add("Speed", QString("%1, %2, height %3").arg(saved->velocity_x).arg(saved->velocity_y).arg(saved->velocity_z));
                f.add("Walks to", QString("%1 places").arg(saved->route.size()));
                for (size_t i = 0; i < saved->locals.size(); ++i) if (saved->locals[i] != 0 && saved->locals[i] != -1) f.add(QString("L%1").arg(i), saved->locals[i]);
            }
        }
        picked_->show_facts(f);
    }
    EntryList* list_;
    LevelView* view_;
    QLabel* thumbnail_;
    FactView *facts_, *picked_;
    QTreeWidget *variables_, *objects_;
    QTabWidget* tabs_;
    std::vector<Entry> entries_;
    std::optional<LevelState> state_;
    Ticket ticket_;
};
} // namespace
PageBase* make_save_page(Session& session) { return new SavePage(session); }
} // namespace ijh::inspector
