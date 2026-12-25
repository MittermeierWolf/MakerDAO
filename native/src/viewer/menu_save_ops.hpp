#pragma once
// In-game pause menu save/load/exit wiring for the area viewer (extracted from
// the menu lambda wiring in run_area_view).
#include "viewer/support.hpp"
#include "viewer/common.hpp"

#include <functional>

namespace dao::viewer {

/// Shell state captured by the menu wiring lambdas.
struct MenuSaveState {
  dao::ui::SaveMenuState& save_menu_state;
  dao::ui::GameMenuState& game_menu;
  std::string& load_save_path;
  std::optional<dao::content::SaveGame>& loaded_save;
  std::string& pending_save_slot;
  bool& pending_save_new;
  bool& ui_dirty;
  bool& ui_text_input_started;
  double& saving_remaining;
  const std::string& current_character_folder;
  const std::string& current_character_name;
  std::function<std::string()> current_area_display_name;
  std::function<std::uint32_t()> current_time_played;
  std::function<std::optional<dao::content::SaveGame>()> build_save_game;
};

void menu_clear_pause_hover(MenuSaveState& state);
void menu_open_save_screen(MenuSaveState& state);
void menu_open_load_screen(MenuSaveState& state);
void menu_open_name_prompt(MenuSaveState& state, bool new_slot,
                           const std::filesystem::path& target_path,
                           const std::string& default_name, bool overwrite);
[[nodiscard]] std::string menu_next_manual_slot(const std::string& current_character_folder);
[[nodiscard]] bool menu_perform_save(MenuSaveState& state);
void menu_begin_saving_overlay(MenuSaveState& state);
void menu_leave_name_prompt(MenuSaveState& state);
void menu_resume_from_menu(MenuSaveState& state);

}  // namespace dao::viewer
