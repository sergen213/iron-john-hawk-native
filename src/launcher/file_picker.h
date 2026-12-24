#pragma once
// File and folder dialog with large rows, for controller and touch screen; desktop dialogs cannot be used that way.
#include <QDialog>
#include <QElapsedTimer>
#include <QStringList>
#include <filesystem>
#include <functional>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
namespace ijh::launcher {
class Toggle;
class FilePicker : public QDialog {
    Q_OBJECT
public:
    enum Mode { File, Folder };
    // patterns: for example "*.cue"; compared without regard to case. Empty shows every file.
    FilePicker(QWidget* parent, Mode, const QString& title, const QStringList& patterns = {});
    void show_folder(const QString& folder, const QString& select = {});
    QString folder() const { return folder_; }

signals:
    void chosen(const QString& path);

protected:
    bool eventFilter(QObject*, QEvent*) override;

private:
    void fill_places();
    void enter_current();  // folder: open it; file: choose it
    void choose();
    void refresh_choice();

    Mode mode_;
    QStringList patterns_;
    QString folder_;
    QLineEdit* path_;
    QListWidget *places_, *entries_;
    QLabel* empty_;
    Toggle* all_files_ = nullptr;
    QPushButton *up_, *choose_;
    QElapsedTimer entered_;
};

// Opens the dialog, starting in the folder used last; `chosen` is not called when it is cancelled.
void pick(QWidget* parent, FilePicker::Mode, const QString& title, const QStringList& patterns, std::function<void(const std::filesystem::path&)> chosen);
} // namespace ijh::launcher
