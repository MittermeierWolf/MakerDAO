#include "viewer/main_hud_setup.hpp"

#include <cstdio>
#include <utility>

namespace dao::viewer {

void configure_main_hud(
    dao::ui::MainHudState& state, std::string area_label,
    const std::optional<dao::world::NavGrid>& navigation,
    const std::function<std::string(std::uint32_t, std::string_view)>& localize_menu) {
  state.area_label = std::move(area_label);
  static constexpr std::uint32_t kNavStrrefs[dao::ui::kHudNavCount] = {
      373296, 373300, 373299, 373298, 373297, 373302, 373305, 0, 373304};
  static constexpr const char* kNavFallbacks[dao::ui::kHudNavCount] = {
      "Character Record", "Spells & Talents",
      "Skills",           "Inventory",
      "Journal",          "Map",
      "Tactics",          "Party",
      "Main Menu"};
  for (int index = 0; index < dao::ui::kHudNavCount; ++index) {
    state.nav_labels[static_cast<std::size_t>(index)] =
        kNavStrrefs[index] != 0 ? localize_menu(kNavStrrefs[index], kNavFallbacks[index])
                                : std::string(kNavFallbacks[index]);
  }
  if (!navigation.has_value()) {
    std::printf("hud: no navigation grid for this area; minimap shows only the frame\n");
    std::fflush(stdout);
    return;
  }
  auto minimap = dao::ui::build_minimap_map(*navigation);
  if (minimap.width <= 0 || minimap.height <= 0) {
    std::printf("hud: navigation grid is empty; minimap shows only the frame\n");
    std::fflush(stdout);
    return;
  }
  state.minimap_map.width = minimap.width;
  state.minimap_map.height = minimap.height;
  state.minimap_map.rgba = std::move(minimap.rgba);
  state.minimap_map.mipmaps = false;
  ++state.minimap_map.revision;
  state.map_min_x = minimap.min_x;
  state.map_min_y = minimap.min_y;
  state.map_max_x = minimap.max_x;
  state.map_max_y = minimap.max_y;
  std::printf("hud: minimap map %dx%d (%zu walkable cells)\n", minimap.width, minimap.height,
              navigation->walkable_count());
  std::fflush(stdout);
}

}  // namespace dao::viewer
