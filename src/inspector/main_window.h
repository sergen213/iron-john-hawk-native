#pragma once
#include "inspector/pages.h"
#include <QButtonGroup>
#include <QMainWindow>
#include <QProgressBar>
#include <QStackedWidget>

namespace ijh::inspector {
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(Paths, const std::filesystem::path& game_folder, const std::string& theme = {});
    Session& session() { return session_; }
    void open_page(PageId, const QString& resource = {}, int line = 0); // pages are made on first use
    void show_resource(const QString& name, int line = 0);              // any name, on its page
    PageBase* page(PageId id) const { return pages_[size_t(id)]; }
    PageId current() const { return page_; }
    void set_theme(const std::string& choice);
    void choose_folder();
protected:
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
private:
    QWidget* make_sidebar();
    void show_state();
    void focus_search();
    Session session_;
    QStackedWidget* stack_;
    QWidget* empty_;
    QLabel *empty_title_, *empty_text_, *place_, *busy_;
    QProgressBar* scan_;
    QButtonGroup* buttons_;
    std::array<PageBase*, page_count> pages_{};
    PageId page_ = PageId::Resources;
    QString wanted_; // to show as soon as the game is open
    std::string theme_;
    bool choosing_ = false;
};
} // namespace ijh::inspector
