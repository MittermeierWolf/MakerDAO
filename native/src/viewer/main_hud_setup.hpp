#pragma once
// Static initialisation of the main HUD state (labels + minimap map).  Kept in
// the viewer layer so dao-area-view stays orchestration-only.
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "dao/ui/main_hud.hpp"
#include "dao/world/nav_grid.hpp"

namespace dao::viewer {

/// Fills the area label, the localized nine menu-bar tooltip labels and the
/// minimap map texture/bounds from the area's navigation grid.
void configure_main_hud(
    dao::ui::MainHudState& state, std::string area_label,
    const std::optional<dao::world::NavGrid>& navigation,
    const std::function<std::string(std::uint32_t, std::string_view)>& localize_menu);

}  // namespace dao::viewer
