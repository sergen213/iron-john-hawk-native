#include <QCoreApplication>
#include <QProcess>
#include "launcher/pages.h"

namespace ijh::launcher {
namespace {
class ToolsView : public Page {
    Q_DECLARE_TR_FUNCTIONS(ToolsPage)
public:
    explicit ToolsView(Context& context) : Page(tr("Tools")), context_(context) {
        banner_ = new Banner;
        body->addWidget(banner_);
        auto* look = new Card(tr("Look inside the game"));
        inspect_ = button(tr("Start"), "search");
        inspect_->setObjectName("inspector");
        look->add_row(tr("Inspector"), tr("Shows levels, images, animations, sounds and texts of your copy. It changes nothing."), inspect_);
        state_ = text_label({}, "muted");
        look->body->addWidget(state_);
        body->addWidget(look);
        auto* check = new Card(tr("Check the game files"));
        validate_ = button(tr("Check"), "check");
        validate_->setObjectName("validate");
        check->add_row(tr("Validate resources"), tr("Reads every file and compares it with the original."), validate_);
        body->addWidget(check);

        connect(inspect_, &QPushButton::clicked, this, [this] {
            const QStringList arguments{"--game-dir", qs(context_.state.installation->game_dir)};
            if (!QProcess::startDetached(qs(context_.services.inspector_binary), arguments)) banner_->show_message(Tone::Bad, tr("The inspector could not be started"), qs(context_.services.inspector_binary));
        });
        connect(validate_, &QPushButton::clicked, this, [this] {
            if (context_.busy()) return;
            banner_->show_message(Tone::Info, tr("Reading every file…"));
            run_async(context_, this, [validate = context_.services.installer.validate, dir = context_.state.installation->game_dir] { return validate(dir, true); }, [this](const installer::Validation& v) {
                context_.set_validation(v);
                if (v.ok && v.missing.empty()) banner_->show_message(Tone::Good, tr("All files are in order"), tr("%n files checked.", nullptr, int(v.checked_files)));
                else banner_->show_message(v.ok ? Tone::Warn : Tone::Bad, v.ok ? tr("The files are intact, but parts of the game are missing") : tr("%n files have a problem", nullptr, int(v.issues.size())), tr("The Installation page lists them and can repair them."));
            });
        });
        connect(&context_, &Context::installation_changed, this, [this] { refresh(); });
        connect(&context_, &Context::busy_changed, this, [this] { refresh(); });
        refresh();
    }

private:
    void refresh() {
        const bool have = context_.state.installation.has_value(), installed = !context_.services.inspector_binary.empty();
        inspect_->setEnabled(have && installed);
        validate_->setEnabled(have && !context_.busy());
        state_->setText(!installed ? tr("The inspector is not installed. It is a separate download: put ijh-inspector next to this program.") : !have ? tr("Import the game first.") : QString());
        state_->setVisible(!state_->text().isEmpty());
    }
    Context& context_;
    Banner* banner_;
    QLabel* state_;
    QPushButton *inspect_, *validate_;
};
} // namespace

QWidget* make_tools_page(Context& context) { return new ToolsView(context); }
} // namespace ijh::launcher
