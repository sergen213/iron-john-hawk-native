#include "launcher/settings_store.h"
#include <QFile>

namespace ijh::launcher {
SettingsStore::SettingsStore(std::filesystem::path file, QObject* parent) : QObject(parent), file_(std::move(file)), settings_(Settings::load(file_)) {
    timer_.setSingleShot(true);
    timer_.setInterval(250);
    connect(&timer_, &QTimer::timeout, this, &SettingsStore::flush);
}
SettingsStore::~SettingsStore() { flush(); }

bool SettingsStore::flush() {
    timer_.stop();
    if (!dirty_) return true;
    dirty_ = !settings_.save(file_);
    if (dirty_) emit save_failed(QString::fromStdString(file_.native()));
    return !dirty_;
}

void SettingsStore::reload() {
    if (!flush()) return;
    settings_ = Settings::load(file_);
    emit changed();
}

void SettingsStore::apply(Settings::Preset preset) {
    chosen_ = preset;
    change([preset](Settings& s) { s.apply(preset); });
}

namespace {
// Everything a preset decides.
auto look(const Settings& s) {
    return std::tie(s.aspect, s.filter, s.gamma, s.contrast, s.saturation, s.sharpness, s.enhanced, s.background_upscaler, s.sprite_upscaler, s.upscale_factor, s.smooth_edges,
                    s.smooth_motion, s.camera, s.camera_smoothing, s.lighting, s.shadows, s.shadow_opacity, s.shadow_softness, s.contact_shadows);
}
bool matches(const Settings& s, Settings::Preset preset) {
    Settings p;
    p.apply(preset);
    return look(p) == look(s);
}
} // namespace

bool on_steam_deck() {
    static const bool deck = [] {
        QFile product("/sys/class/dmi/id/product_name");
        if (!product.open(QIODevice::ReadOnly)) return false;
        const QByteArray name = product.readAll().trimmed();
        return name == "Jupiter" || name == "Galileo";
    }();
    return deck;
}

std::optional<Settings::Preset> SettingsStore::preset() const {
    using enum Settings::Preset;
    if (chosen_ && matches(settings_, *chosen_)) return chosen_;
    if (on_steam_deck() && matches(settings_, SteamDeck)) return SteamDeck;
    for (const auto p : {Classic, Low, Medium, High, Ultra, SteamDeck}) if (matches(settings_, p)) return p;
    return std::nullopt;
}
} // namespace ijh::launcher
