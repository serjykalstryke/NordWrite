#include "appearance.h"

#include <base/paths.h>
#include <base/settings.h>
#include "writing_dialog.h"
#include <ui/label.h>
#include <ui/painter.h>
#include <ui/layout.h>
#include <ui/segmented_control.h>
#include <ui/theme.h>
#include <ui/softglass_palette.h>
#include <ui/softglass_material.h>
#include <ui/window.h>

#include <vector>
#include <array>
#include <cstdlib>
#include <filesystem>

namespace nordwrite {
namespace ui = nord::ui;
namespace base = nord::base;
using ui::Color;

namespace {
struct PaletteChoice {
    const char* name;
    ui::SoftGlassPalette palette;
};

constexpr std::array palettes{
    PaletteChoice{"Boreal", ui::SoftGlassPalette::Boreal},
    PaletteChoice{"Arctic", ui::SoftGlassPalette::Arctic},
    PaletteChoice{"Tundra", ui::SoftGlassPalette::Tundra}
};

constexpr std::array modes{"System", "Light", "Dark"};

std::string settingsFile() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const auto config = xdg && std::filesystem::path(xdg).is_absolute()
        ? std::filesystem::path(xdg) : std::filesystem::path(base::paths::configHome());
    return (config / "nord-write" / "appearance.conf").string();
}

} // namespace

struct Appearance::State {
    ui::Window& window;
    base::Settings preferences{settingsFile()};
    ui::Theme desktop = ui::Theme::baseTheme();
    int paletteIndex = 0;
    int modeIndex = 0;
    bool dark = false;
    bool applying = false;
    bool reduceMotion = false, reduceTransparency = false;
    ui::SoftGlassColors roles{};
    base::Subscription desktopChanges;
    std::function<void()> changed;
    std::unique_ptr<ui::DialogWindow> panel;

    explicit State(ui::Window& parent) : window(parent) {
        reduceMotion = preferences.boolValue("ReduceMotion", desktop.reduceMotion);
        reduceTransparency = preferences.boolValue("ReduceTransparency", desktop.reduceTransparency);
        if (desktop.palette) {
            for (size_t i = 0; i < palettes.size(); ++i)
                if (palettes[i].palette == *desktop.palette)
                    paletteIndex = static_cast<int>(i);
        }

        const auto palette = preferences.stringValue("Palette");
        const auto mode = preferences.stringValue("Mode");
        for (size_t i = 0; i < palettes.size(); ++i)
            if (palette == palettes[i].name) paletteIndex = static_cast<int>(i);
        for (size_t i = 0; i < modes.size(); ++i)
            if (mode == modes[i]) modeIndex = static_cast<int>(i);
        desktopChanges = ui::Theme::changed().connect([this] {
            if (applying) return;
            desktop = ui::Theme::baseTheme();
            apply();
        });
        apply();
    }

    void apply() {
        dark = modeIndex == 2 || (modeIndex == 0 && desktop.darkMode);
        const auto palette = palettes[paletteIndex].palette;

        const auto effectivePalette =
            ui::Theme::applicationPaletteOverride()
                .value_or(palette);

        roles = ui::softGlassColors(
            effectivePalette, dark);

        auto theme = ui::softGlassTheme(
            desktop, palette, dark);

        theme.reduceTransparency = reduceTransparency;
        theme.reduceMotion = reduceMotion;

        applying = true;
        ui::Theme::setCurrent(theme);
        applying = false;
        if (changed) changed();
    }

    void material(
        ui::Painter& painter,
        ui::RectF rect,
        double radius,
        Material kind)
    {
        ui::paintSoftGlassMaterial(
            painter, rect, radius, kind);
    }

    void show() {
        if (panel && panel->window()) return;
        panel = std::make_unique<WritingDialog>(&window, "Writing appearance", 408);
        auto* form = panel->setContent<ui::Column>();
        form->setSpacing(10);
        form->setMargins({8, 0, 8, 6});
        ui::LayoutHints fill{};
        fill.fillWidth = true;
        form->addChild<ui::Label>("Default color palette");

        if (ui::Theme::applicationPaletteOverride()) {
            auto* info = form->addChild<ui::Label>(
                "The active project has its own palette. "
                "This setting applies to projects "
                "using the default appearance.");

            info->setWrap(true);
            info->setLayoutHints(fill);
        }
        auto* palette = form->addChild<ui::SegmentedControl>(
            std::vector<std::string>{palettes[0].name, palettes[1].name, palettes[2].name});
        palette->setLayoutHints(fill);
        palette->setName("Color palette");
        palette->setCurrentIndex(paletteIndex);
        form->addChild<ui::Label>("Appearance");
        auto* mode = form->addChild<ui::SegmentedControl>(std::vector<std::string>(modes.begin(), modes.end()));
        mode->setLayoutHints(fill);
        mode->setName("Appearance");
        mode->setCurrentIndex(modeIndex);
        auto* error = form->addChild<ui::Label>("Could not save this preference. It will apply for this session.");
        error->setWrap(true);
        error->setLayoutHints(fill);
        error->setVisible(false);
        palette->onCurrentChanged = [this, error](int index) {
            paletteIndex = index;
            preferences.setValue("Palette", palettes[index].name);
            error->setVisible(!preferences.sync());
            apply();
        };
        mode->onCurrentChanged = [this, error](int index) {
            modeIndex = index;
            preferences.setValue("Mode", modes[index]);
            error->setVisible(!preferences.sync());
            apply();
        };
        auto* done = form->addChild<ui::DialogButton>("Done");
        done->onClicked = [this] { panel->close(); };
        panel->show();
    }
};

Appearance::Appearance(ui::Window& window) : state_(std::make_unique<State>(window)) {}
Appearance::~Appearance() = default;
void Appearance::onChanged(std::function<void()> callback) { state_->changed = std::move(callback); }
void Appearance::show() { state_->show(); }

ui::SoftGlassPalette Appearance::defaultPalette() const
{
    return palettes[state_->paletteIndex].palette;
}

void Appearance::setProjectPalette(
    std::optional<ui::SoftGlassPalette> palette)
{
    if (ui::Theme::applicationPaletteOverride() == palette)
        return;

    state_->roles = ui::softGlassColors(
        palette.value_or(defaultPalette()),
        state_->dark);

    state_->applying = true;

    ui::Theme::setApplicationPaletteOverride(palette);

    state_->applying = false;

    if (state_->changed)
        state_->changed();
}
Color Appearance::paper() const { return state_->roles.paper; }
Color Appearance::matte() const { return state_->roles.matte; }
Color Appearance::rail() const { return state_->roles.rail; }
Color Appearance::border() const { return state_->roles.border; }
Color Appearance::ink() const { return state_->roles.ink; }
Color Appearance::accent() const { return state_->roles.accent; }
void Appearance::drawMaterial(ui::Painter& p,ui::RectF rect,double radius,Material kind) const {
    state_->material(p,rect,radius,kind);
}
Color Appearance::paperInk() const { return state_->roles.ink; }
Color Appearance::onAccent() const { return state_->roles.engraved; }
Color Appearance::surface() const { return state_->roles.surface; }
Color Appearance::inset() const { return state_->roles.well; }
Color Appearance::navigation() const { return state_->roles.navigation; }
Color Appearance::onNavigation() const { return state_->roles.navText; }
Color Appearance::navigationMuted() const { return state_->roles.navMuted; }
Color Appearance::navigationSelection() const { return state_->roles.navSelection; }
Color Appearance::secondaryInk() const { return state_->roles.secondary; }
Color Appearance::rim() const { return state_->roles.rim; }
Color Appearance::shadow() const { return state_->roles.shadow; }
Color Appearance::emission() const { return state_->roles.emission; }
Color Appearance::focusRing() const { return state_->roles.focus; }
Color Appearance::success() const { return state_->roles.success; }
bool Appearance::reducedTransparency() const { return state_->reduceTransparency; }
bool Appearance::reducedMotion() const { return state_->reduceMotion; }
bool Appearance::reducedEffects() const { return reducedMotion() || reducedTransparency(); }
bool Appearance::isDark() const { return state_->dark; }

} // namespace nordwrite
