// Display, Graphics and Sound, and the presets.
#include <QCoreApplication>
#include <QGuiApplication>
#include <QScreen>
#include <QSlider>
#include <SDL3/SDL.h>
#include "launcher/pages.h"

namespace ijh::launcher {
namespace {
struct P { Q_DECLARE_TR_FUNCTIONS(SettingsPages) };

template <class Get, class Set> QWidget* make_slider(Context& context, int low, int high, int step, Get get, Set set) {
    auto* box = new QWidget;
    auto* row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(12);
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(low, high);
    slider->setSingleStep(step);
    slider->setPageStep(step * 2);
    slider->setMinimumWidth(130);
    slider->setMaximumWidth(260);
    auto* label = new QLabel;
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    label->setMinimumWidth(label->fontMetrics().horizontalAdvance("1000 %") + 6);
    row->addWidget(slider, 1);
    row->addWidget(label);
    box->setFocusProxy(slider);
    QObject::connect(box, &QObject::objectNameChanged, slider, [slider](const QString& name) { slider->setObjectName(name + "_slider"); });
    follow(context, slider, [&context, slider, label, get] {
        const int value = get(context.settings.get());
        slider->setValue(value);
        label->setText(P::tr("%1%", "percent").arg(value));
    });
    QObject::connect(slider, &QSlider::valueChanged, slider, [&context, set](int v) { context.settings.change([&](Settings& s) { set(s, v); }); });
    return box;
}

QStringList playback_devices() {
    QStringList names;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return names;
    int count = 0;
    if (auto* ids = SDL_GetAudioPlaybackDevices(&count)) {
        for (int i = 0; i < count; ++i)
            if (const char* name = SDL_GetAudioDeviceName(ids[i])) names << QString::fromUtf8(name);
        SDL_free(ids);
    }
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    names.removeDuplicates();
    return names;
}

struct Resolution { int width, height; };
Choice* resolution_choice(Context& context) {
    auto* box = new Choice;
    QSize largest(1920, 1080);
    for (const auto* screen : QGuiApplication::screens()) largest = largest.expandedTo(screen->size() * screen->devicePixelRatio());
    auto sizes = std::make_shared<std::vector<Resolution>>(std::vector<Resolution>{{0, 0}});
    box->addItem(P::tr("Automatic"));
    const auto add = [box, sizes](int w, int h) { sizes->push_back({w, h}); box->addItem(QString("%1 × %2").arg(w).arg(h)); };
    for (const auto [w, h] : std::initializer_list<Resolution>{{640, 400}, {1280, 720}, {1280, 800}, {1440, 900}, {1600, 900}, {1920, 1080}, {1920, 1200}, {2560, 1080}, {2560, 1440}, {2560, 1600}, {3440, 1440}, {3840, 2160}})
        if (w <= largest.width() && h <= largest.height()) add(w, h);
    follow(context, box, [&context, box, sizes, add] {
        const Resolution now{context.settings.get().width, context.settings.get().height};
        const auto same = [&](const Resolution& r) { return r.width == now.width && r.height == now.height; };
        if (std::ranges::none_of(*sizes, same)) add(now.width, now.height);
        box->setCurrentIndex(int(std::ranges::find_if(*sizes, same) - sizes->begin()));
        box->update();
    });
    QObject::connect(box, &QComboBox::currentIndexChanged, box, [&context, sizes](int i) {
        if (i >= 0) context.settings.change([&](Settings& s) { s.width = (*sizes)[size_t(i)].width; s.height = (*sizes)[size_t(i)].height; });
    });
    return box;
}
} // namespace

Toggle* bind_toggle(Context& context, bool Settings::* member) {
    auto* toggle = new Toggle;
    follow(context, toggle, [&context, toggle, member] { toggle->setChecked(context.settings.get().*member); toggle->update(); });
    QObject::connect(toggle, &QAbstractButton::toggled, toggle, [&context, member](bool on) { context.settings.change([&](Settings& s) { s.*member = on; }); });
    return toggle;
}
QWidget* bind_slider(Context& context, int Settings::* member, int low, int high, int step) {
    return make_slider(context, low, high, step, [member](const Settings& s) { return s.*member; }, [member](Settings& s, int v) { s.*member = v; });
}
QWidget* bind_slider(Context& context, double Settings::* member, int low, int high, int step) {
    return make_slider(context, low, high, step, [member](const Settings& s) { return qRound(s.*member * 100); }, [member](Settings& s, int v) { s.*member = v / 100.0; });
}

QString preset_name(std::optional<Settings::Preset> preset) {
    using enum Settings::Preset;
    if (!preset) return P::tr("Own mix");
    switch (*preset) {
    case Classic: return P::tr("Classic");
    case Low: return P::tr("Enhanced Low");
    case Medium: return P::tr("Enhanced Medium");
    case High: return P::tr("Enhanced High");
    case Ultra: return P::tr("Enhanced Ultra");
    case SteamDeck: return P::tr("Steam Deck");
    }
    return {};
}

QWidget* make_preset_tiles(Context& context) {
    using enum Settings::Preset;
    struct Entry { Settings::Preset preset; const char* name; QString text; PresetTile::Look look; };
    const Entry entries[] = {
        {Classic, "classic", P::tr("The original picture, pixel for pixel."), {20, false, false, 0, false}},
        {Low, "low", P::tr("Wide and smooth, for simple graphics chips."), {20, true, true, 0, false}},
        {Medium, "medium", P::tr("Sharper images and soft light for most computers."), {30, true, true, 0.3, false}},
        {High, "high", P::tr("Finer images and richer light."), {60, true, true, 0.6, false}},
        {Ultra, "ultra", P::tr("The finest images and all effects."), {120, true, true, 1, false}},
        {SteamDeck, "steam_deck", P::tr("Made for its screen of 1280 × 800."), {30, true, true, 0.3, true}},
    };
    std::vector<Tile*> tiles;
    for (const auto& e : entries) {
        auto* tile = new PresetTile(preset_name(e.preset), e.text, e.look);
        tile->setObjectName(e.name);
        // Clicking the active tile must not switch it off, so the mark always comes from the settings.
        const auto refresh = [&context, tile, preset = e.preset] { tile->setChecked(context.settings.preset() == preset); tile->update(); };
        follow(context, tile, refresh);
        QObject::connect(tile, &QAbstractButton::clicked, tile, [&context, preset = e.preset] { context.settings.apply(preset); });
        tiles.push_back(tile);
    }
    return new TileGrid(std::move(tiles));
}

QWidget* make_display_page(Context& context) {
    auto* page = new Page(P::tr("Display"), P::tr("Changes are saved right away and used the next time the game starts."));
    auto* picture = new Card(P::tr("Picture"));
    auto* aspect = bind_choice<Aspect>(context, &Settings::aspect, {{P::tr("Original 16:10"), Aspect::Original}, {P::tr("As wide as the screen"), Aspect::Auto}, {P::tr("Wide 16:9"), Aspect::Wide16x9}, {P::tr("Ultrawide 21:9"), Aspect::Wide21x9}, {P::tr("Double wide 32:9"), Aspect::Wide32x9}});
    aspect->setObjectName("aspect");
    picture->add_row(P::tr("Aspect ratio"), P::tr("Wide pictures really show more of the map on both sides. Nothing is stretched or cut off."), aspect);
    picture->add_row(P::tr("Scaling"), P::tr("How the finished picture is fitted to the size of the screen."),
                     bind_choice<Filter>(context, &Settings::filter, {{P::tr("Sharp pixels"), Filter::Nearest}, {P::tr("Smooth"), Filter::Smooth}, {P::tr("Whole steps only"), Filter::Integer}}));
    page->body->addWidget(picture);

    auto* window = new Card(P::tr("Window"));
    window->add_row(P::tr("Window mode"), {}, bind_choice<WindowMode>(context, &Settings::window_mode, {{P::tr("Window"), WindowMode::Windowed}, {P::tr("Borderless full screen"), WindowMode::Borderless}, {P::tr("Exclusive full screen"), WindowMode::Fullscreen}}));
    auto* size = resolution_choice(context);
    size->setObjectName("resolution");
    enable_when(context, size, [](const Settings& s) { return s.window_mode == WindowMode::Windowed; });
    window->add_row(P::tr("Window size"), P::tr("Full screen always uses the desktop resolution."), size);
    std::vector<Option<int>> displays;
    // SDL lists the primary display first; the game uses the same order.
    auto screens = QGuiApplication::screens();
    if (auto* primary = QGuiApplication::primaryScreen()) { screens.removeOne(primary); screens.prepend(primary); }
    for (const auto* s : screens) displays.push_back({s->name().isEmpty() ? QString::number(displays.size() + 1) : QString("%1: %2").arg(displays.size() + 1).arg(s->name()), int(displays.size())});
    window->add_row(P::tr("Screen"), {}, bind_choice(context, &Settings::display, displays, [](int v) { return P::tr("%1: not connected").arg(v + 1); }));
    page->body->addWidget(window);

    auto* smooth = new Card(P::tr("Speed and graphics card"));
    smooth->add_row(P::tr("Graphics system"), P::tr("Automatic picks the best one for your computer."),
                    bind_choice<Backend>(context, &Settings::renderer, {{P::tr("Automatic"), Backend::Auto}, {"Vulkan", Backend::Vulkan}, {"OpenGL", Backend::OpenGL}}));
    smooth->add_row(P::tr("Vertical sync"), P::tr("Prevents torn pictures."), bind_toggle(context, &Settings::vsync));
    const auto fps = [](int v) { return P::tr("%1 frames per second").arg(v); };
    std::vector<Option<int>> limits{{P::tr("No limit"), 0}}, background;
    for (const int v : {30, 60, 90, 120, 144, 165, 240}) limits.push_back({fps(v), v});
    for (const int v : {5, 10, 15, 30, 60}) background.push_back({fps(v), v});
    smooth->add_row(P::tr("Frame rate limit"), P::tr("A lower limit saves battery. The speed of the game stays the same."), bind_choice(context, &Settings::fps_limit, limits, fps));
    smooth->add_row(P::tr("In the background"), P::tr("Lower rate while another window is in front."), bind_choice(context, &Settings::background_fps, background, fps));
    page->body->addWidget(smooth);

    auto* colours = new Card(P::tr("Colours"));
    auto* gamma = bind_slider(context, &Settings::gamma, 50, 200, 5);
    gamma->setObjectName("gamma");
    colours->add_row(P::tr("Gamma"), P::tr("Brightens dark places without washing out bright ones."), gamma);
    colours->add_row(P::tr("Contrast"), P::tr("Difference between dark and bright."), bind_slider(context, &Settings::contrast, 50, 200, 5));
    colours->add_row(P::tr("Saturation"), P::tr("Strength of the colours."), bind_slider(context, &Settings::saturation, 0, 200, 5));
    colours->add_row(P::tr("Sharpness"), P::tr("Makes edges of the finished picture crisper."), bind_slider(context, &Settings::sharpness, 0, 100, 5));
    auto* reset = button(P::tr("Original colours"));
    reset->setObjectName("reset_colours");
    enable_when(context, reset, [](const Settings& s) { return s.gamma != 1 || s.contrast != 1 || s.saturation != 1 || s.sharpness != 0; });
    QObject::connect(reset, &QPushButton::clicked, reset, [&context] { context.settings.change([](Settings& s) { s.gamma = s.contrast = s.saturation = 1; s.sharpness = 0; }); });
    colours->body->addLayout(button_row({reset}));
    page->body->addWidget(colours);
    return page;
}

QWidget* make_graphics_page(Context& context) {
    auto* page = new Page(P::tr("Graphics"), P::tr("These settings change only the picture. The rules and saved games stay the same."));
    auto* master = new Card;
    auto* enhanced = bind_toggle(context, &Settings::enhanced);
    enhanced->setObjectName("enhanced");
    master->add_row(P::tr("Enhanced picture"), P::tr("Builds the picture anew from the game's own images. Off shows the original, and the settings below have no effect."), enhanced);
    page->body->addWidget(master);

    const auto on = [](const Settings& s) { return s.enhanced; };
    const auto add = [&](Card* card, const QString& title, const QString& text, QWidget* control, const char* name, auto condition) {
        control->setObjectName(name);
        enable_when(context, control, condition);
        card->add_row(title, text, control);
    };
    const auto upscalers = [] { return std::vector<Option<Upscaler>>{{P::tr("Off"), Upscaler::Off}, {P::tr("Smooth (Lanczos)"), Upscaler::Smooth}, {P::tr("Sharp edges (FSR 1)"), Upscaler::Sharp}, {P::tr("Clean lines (xBRZ)"), Upscaler::Xbrz}}; };

    auto* images = new Card(P::tr("Images"));
    add(images, P::tr("Backgrounds"), P::tr("Enlarges landscapes and buildings with this method."), bind_choice(context, &Settings::background_upscaler, upscalers()), "background_upscaler", on);
    add(images, P::tr("Figures and objects"), P::tr("Enlarges people, animals and things with this method."), bind_choice(context, &Settings::sprite_upscaler, upscalers()), "sprite_upscaler", on);
    std::vector<Option<int>> factors;
    for (const int v : {2, 3, 4}) factors.push_back({P::tr("%1 times").arg(v), v});
    add(images, P::tr("Enlargement"), P::tr("More is finer, but needs more graphics memory and cache."), bind_choice(context, &Settings::upscale_factor, factors), "upscale_factor",
        [](const Settings& s) { return s.enhanced && (s.background_upscaler != Upscaler::Off || s.sprite_upscaler != Upscaler::Off); });
    add(images, P::tr("Soft edges"), P::tr("Figures get smooth outlines instead of stepped ones."), bind_toggle(context, &Settings::smooth_edges), "smooth_edges", on);
    page->body->addWidget(images);

    auto* motion = new Card(P::tr("Motion"));
    add(motion, P::tr("Smooth motion"), P::tr("Fills in the movement between the game's 14 pictures a second."), bind_toggle(context, &Settings::smooth_motion), "smooth_motion", on);
    add(motion, P::tr("Camera"), P::tr("How the view follows the hero."), bind_choice<Camera>(context, &Settings::camera, {{P::tr("Original steps"), Camera::Original}, {P::tr("Smooth"), Camera::Smooth}, {P::tr("Smooth, on whole pixels"), Camera::PixelPerfect}}), "camera", on);
    add(motion, P::tr("Camera softness"), P::tr("Lets the view start and stop more gently."), bind_slider(context, &Settings::camera_smoothing, 0, 100, 5), "camera_smoothing", [](const Settings& s) { return s.enhanced && s.camera != Camera::Original; });
    page->body->addWidget(motion);

    auto* light = new Card(P::tr("Light and shadow"));
    add(light, P::tr("Light"), P::tr("Lamps, fire and shots shine on their surroundings."), bind_choice<Level>(context, &Settings::lighting, {{P::tr("Off"), Level::Off}, {P::tr("Low"), Level::Low}, {P::tr("Medium"), Level::Medium}, {P::tr("High"), Level::High}}), "lighting", on);
    add(light, P::tr("Shadows"), P::tr("Soft shadows have no hard pixels at their edge."), bind_choice<Shadows>(context, &Settings::shadows, {{P::tr("Original"), Shadows::Original}, {P::tr("Soft"), Shadows::Soft}}), "shadows", on);
    const auto soft = [](const Settings& s) { return s.enhanced && s.shadows == Shadows::Soft; };
    add(light, P::tr("Shadow strength"), P::tr("100% is as dark as in the original."), bind_slider(context, &Settings::shadow_opacity, 0, 100, 5), "shadow_opacity", soft);
    add(light, P::tr("Shadow softness"), P::tr("Width of the soft edge."), bind_slider(context, &Settings::shadow_softness, 0, 100, 5), "shadow_softness", soft);
    add(light, P::tr("Contact shadows"), P::tr("Darkens the ground right under the feet, so figures stand more firmly."), bind_slider(context, &Settings::contact_shadows, 0, 100, 5), "contact_shadows", on);
    page->body->addWidget(light);
    return page;
}

QWidget* make_sound_page(Context& context) {
    auto* page = new Page(P::tr("Sound"));
    auto* volume = new Card(P::tr("Volume"));
    auto* master = bind_slider(context, &Settings::master_volume, 0, 100, 5);
    master->setObjectName("master_volume");
    volume->add_row(P::tr("Overall"), {}, master);
    volume->add_row(P::tr("Music"), {}, bind_slider(context, &Settings::music_volume, 0, 100, 5));
    volume->add_row(P::tr("Sound effects"), {}, bind_slider(context, &Settings::effects_volume, 0, 100, 5));
    volume->add_row(P::tr("Voices"), {}, bind_slider(context, &Settings::voice_volume, 0, 100, 5));
    volume->body->addWidget(text_label(P::tr("These come on top of the volumes set inside the game."), "muted"));
    page->body->addWidget(volume);
    auto* output = new Card(P::tr("Output"));
    std::vector<Option<std::string>> devices{{P::tr("System default"), {}}};
    for (const auto& name : playback_devices()) devices.push_back({name, name.toStdString()});
    output->add_row(P::tr("Sound device"), P::tr("System default follows the choice in your desktop settings."),
                    bind_choice(context, &Settings::audio_device, devices, [](const std::string& v) { return P::tr("%1 (not connected)").arg(QString::fromStdString(v)); }));
    page->body->addWidget(output);
    return page;
}
} // namespace ijh::launcher
