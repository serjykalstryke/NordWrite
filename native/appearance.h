#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <ui/geometry.h>
#include <ui/softglass_material.h>

namespace nord::ui { class Painter; class Window; }

namespace nordwrite {

using Material = nord::ui::SoftGlassMaterial;

class Appearance {
public:
    explicit Appearance(nord::ui::Window& window);
    ~Appearance();
    void show();

    void setProjectPalette(
        std::optional<nord::ui::SoftGlassPalette> palette);

    nord::ui::SoftGlassPalette defaultPalette() const;
    void onChanged(std::function<void()> callback);
    void drawMaterial(nord::ui::Painter&, nord::ui::RectF, double radius, Material) const;

    nord::ui::Color paper() const;
    nord::ui::Color paperInk() const;
    nord::ui::Color matte() const;
    nord::ui::Color rail() const;
    nord::ui::Color navigation() const;
    nord::ui::Color onNavigation() const;
    nord::ui::Color navigationMuted() const;
    nord::ui::Color navigationSelection() const;
    nord::ui::Color surface() const;
    nord::ui::Color inset() const;
    nord::ui::Color border() const;
    nord::ui::Color rim() const;
    nord::ui::Color shadow() const;
    nord::ui::Color ink() const;
    nord::ui::Color secondaryInk() const;
    nord::ui::Color accent() const;
    nord::ui::Color onAccent() const;
    nord::ui::Color emission() const;
    nord::ui::Color focusRing() const;
    nord::ui::Color success() const;
    bool isDark() const;
    bool reducedEffects() const;
    bool reducedMotion() const;
    bool reducedTransparency() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace nordwrite
