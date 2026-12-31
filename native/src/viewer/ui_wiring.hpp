#pragma once
// UI overlay / menu input wiring for the area viewer (extracted from the UI
// lambda wiring in run_area_view).
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/dialogue.hpp"

#include <functional>

namespace dao::viewer {

struct UiWiringState {
  Uint32& menu_input_epoch;
  int& last_menu_mouse_x;
  int& last_menu_mouse_y;
  Uint32& last_save_click_ticks;
  std::size_t& last_save_click_index;
  const std::optional<dao::content::SaveGame>& loaded_save;
  const std::string& area_name;
  ResourceManager& manager;
  const double& elapsed_play_seconds;
  dao::ui::GameMenuState& game_menu;
  const double& ui_time_seconds;
  dao::ui::GameMenuRenderer& game_menu_renderer;
  dao::ui::SaveMenuState& save_menu_state;
  dao::ui::SaveMenuRenderer& save_menu_renderer;
  dao::ui::JournalMenuState& journal_menu_state;
  dao::ui::JournalMenuRenderer& journal_menu_renderer;
  dao::ui::InventoryMenuState& inventory_menu_state;
  dao::ui::InventoryMenuRenderer& inventory_menu_renderer;
  dao::render::Texture& ui_texture;
  bool& ui_texture_ready;
  bool& ui_dirty;
  int& last_caret_phase;
  const bool& menu_debug;
  SDL_Window* window = nullptr;
  int width = 0;
  int height = 0;
  dao::render::MeshData& ui_mesh;
  dao::render::Texture& ui_white_texture;
  dao::render::Texture& ui_pause_normal_texture;
  dao::render::Texture& ui_pause_focus_texture;
  dao::render::Texture& ui_pause_labels_texture;
  dao::render::Backend& backend;
  std::function<const TalkTexts&()> load_texts;
  /// Persistent per-frame hover quad meshes (must outlive resolve()).
  std::vector<dao::render::MeshData> ui_quad_meshes;
};

void ui_reset_menu_input(UiWiringState& state);
[[nodiscard]] std::string ui_current_area_display_name(UiWiringState& state);
[[nodiscard]] std::uint32_t ui_current_time_played(UiWiringState& state);
[[nodiscard]] std::string ui_localize_menu(UiWiringState& state, std::uint32_t strref,
                                           std::string_view fallback);
void ui_redraw_overlay(UiWiringState& state);
void ui_draw_overlay(UiWiringState& state);

}  // namespace dao::viewer
