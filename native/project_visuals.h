#pragma once

#include "projects.h"
#include <ui/sidebar.h>

namespace nordwrite {

inline std::optional<nord::ui::SoftGlassPalette>
projectPalette(const std::string& accent)
{
    using Palette = nord::ui::SoftGlassPalette;

    if (accent == "boreal") return Palette::Boreal;
    if (accent == "arctic") return Palette::Arctic;
    if (accent == "tundra") return Palette::Tundra;

    return std::nullopt;
}

inline std::string projectIcon(
    const std::string& kind,
    const ProjectAppearance& appearance)
{
    if (!appearance.icon.empty())
        return appearance.icon;

    if (kind == "Novel") return "book";
    if (kind == "Short fiction") return "file";
    if (kind == "Poetry") return "feather";
    if (kind == "Nonfiction") return "book";
    if (kind == "Essays") return "notebook";

    return "folder";
}

} // namespace nordwrite
