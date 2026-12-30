#include "viewer/menu_save_ops.hpp"

namespace dao::viewer {

namespace {

std::filesystem::path viewer_documents_root(const std::string& override_root) {
  return override_root.empty() ? dao::content::portable_documents_root()
                               : std::filesystem::path(override_root);
}

void menu_stop_ui_text_input(MenuSaveState& state) {
  if (state.ui_text_input_started) {
    SDL_StopTextInput();
    state.ui_text_input_started = false;
  }
}
}  // namespace

void menu_clear_pause_hover(MenuSaveState& state) {
  auto& game_menu = state.game_menu;
  game_menu.pause_hover = -1;
  game_menu.pause_pressed = -1;
  game_menu.pause_rollover.fill(0.0);
}

void menu_open_save_screen(MenuSaveState& state) {
  auto current_area_display_name = [&state]() { return state.current_area_display_name(); };
  auto current_time_played = [&state]() { return state.current_time_played(); };
  auto clear_pause_hover = [&state]() { menu_clear_pause_hover(state); };
  auto& save_menu_state = state.save_menu_state;
  auto& game_menu = state.game_menu;
  auto& ui_dirty = state.ui_dirty;
  const auto& current_character_folder = state.current_character_folder;
  const auto& current_character_name = state.current_character_name;
  try {
    const auto documents_root = viewer_documents_root(state.documents_root);
    const auto slots = dao::content::discover_save_slots(documents_root);
    save_menu_state.populate_for_save(slots, current_character_folder, current_character_name,
                                      current_area_display_name(), current_time_played());
    clear_pause_hover();
    game_menu.screen = dao::ui::GameMenuScreen::SaveSelect;
    ui_dirty = true;
    std::printf("menu: Save Game (%s, %s)\n", current_character_folder.c_str(),
                current_area_display_name().c_str());
  } catch (const std::exception& error) {
    std::printf("menu: cannot open save list: %s\n", error.what());
  }
  std::fflush(stdout);
}

void menu_open_load_screen(MenuSaveState& state) {
  auto clear_pause_hover = [&state]() { menu_clear_pause_hover(state); };
  auto& save_menu_state = state.save_menu_state;
  auto& game_menu = state.game_menu;
  auto& ui_dirty = state.ui_dirty;
  const auto& current_character_folder = state.current_character_folder;
  try {
    const auto documents_root = viewer_documents_root(state.documents_root);
    const auto slots = dao::content::discover_save_slots(documents_root);
    // Saves belong to the character that created them: the in-game load
    // list only offers this character's own slots.
    std::vector<dao::content::SaveSlotInfo> own;
    for (const auto& slot : slots) {
      if (slot.character_folder == current_character_folder) {
        own.push_back(slot);
      }
    }
    save_menu_state.mode = dao::ui::SaveMenuMode::Load;
    save_menu_state.populate(own);
    clear_pause_hover();
    game_menu.screen = dao::ui::GameMenuScreen::LoadSelect;
    ui_dirty = true;
    std::printf("menu: Load Game (%zu save(s))\n", own.size());
  } catch (const std::exception& error) {
    std::printf("menu: cannot open load list: %s\n", error.what());
  }
  std::fflush(stdout);
}

void menu_open_name_prompt(MenuSaveState& state, bool new_slot,
                           const std::filesystem::path& target_path,
                           const std::string& default_name, bool overwrite) {
  auto& game_menu = state.game_menu;
  auto& pending_save_slot = state.pending_save_slot;
  auto& pending_save_new = state.pending_save_new;
  auto& ui_dirty = state.ui_dirty;
  auto& ui_text_input_started = state.ui_text_input_started;
  pending_save_new = new_slot;
  pending_save_slot = target_path.string();
  game_menu.clear_modal_hover();
  game_menu.name_input = default_name;
  game_menu.overwrite_prompt = overwrite;
  game_menu.modal_focus = 0;
  game_menu.screen = dao::ui::GameMenuScreen::SaveName;
  ui_dirty = true;
  if (std::getenv("DAO_SIM_INPUT") == nullptr) {
    SDL_StartTextInput();
    ui_text_input_started = true;
  }
  std::printf("menu: name save prompt default='%s'\n", default_name.c_str());
  std::fflush(stdout);
}

std::string menu_next_manual_slot(const std::string& current_character_folder,
                                  const std::string& documents_root) {
  const auto documents = viewer_documents_root(documents_root);
  const auto saves_dir = documents / "Characters" / current_character_folder / "Saves";
  int maximum = 0;
  std::error_code error;
  if (std::filesystem::is_directory(saves_dir, error)) {
    for (const auto& entry : std::filesystem::directory_iterator(saves_dir, error)) {
      if (!std::filesystem::is_regular_file(entry.path() / "savegame.das", error) || error) {
        continue;
      }
      const std::string name = entry.path().filename().string();
      const auto underscore = name.rfind('_');
      if (underscore == std::string::npos) {
        continue;
      }
      const std::string suffix = name.substr(underscore + 1);
      if (!suffix.empty() && std::all_of(suffix.begin(), suffix.end(),
                                         [](unsigned char c) { return std::isdigit(c) != 0; })) {
        maximum = std::max(maximum, std::stoi(suffix));
      }
    }
  }
  return "Slot_" + std::to_string(maximum + 1);
}

bool menu_perform_save(MenuSaveState& state) {
  auto build_save_game = [&state]() { return state.build_save_game(); };
  auto next_manual_slot = [&state]() {
    return menu_next_manual_slot(state.current_character_folder, state.documents_root);
  };
  auto& game_menu = state.game_menu;
  auto& load_save_path = state.load_save_path;
  auto& loaded_save = state.loaded_save;
  auto& pending_save_slot = state.pending_save_slot;
  auto& pending_save_new = state.pending_save_new;
  const auto& current_character_folder = state.current_character_folder;
  std::filesystem::path target_path;
  if (pending_save_new || pending_save_slot.empty()) {
    const auto documents_root = viewer_documents_root(state.documents_root);
    target_path = dao::content::portable_save_path(current_character_folder, next_manual_slot(),
                                                   documents_root);
  } else {
    target_path = pending_save_slot;
  }
  std::error_code error;
  std::filesystem::create_directories(target_path.parent_path(), error);
  auto model = build_save_game();
  if (!model) {
    std::printf("menu: cannot build save model\n");
    std::fflush(stdout);
    return false;
  }
  const bool from_scratch = !loaded_save;
  const dao::content::SaveMetadata metadata =
      model->metadata.value_or(dao::content::SaveMetadata{});
  try {
    std::size_t written = 0;
    bool xml_copied = false;
    if (from_scratch) {
      written = dao::content::write_new_save(target_path, {}, *model, metadata);
    } else {
      const std::filesystem::path base =
          load_save_path.empty() ? target_path : std::filesystem::path(load_save_path);
      written = dao::content::write_save(base, target_path, *model);
      // Keep the sibling .met in sync with the typed save name and
      // current area/time while preserving the base's other metadata.
      const auto meta_bytes = dao::content::build_metadata_bytes(metadata);
      std::ofstream meta_handle(target_path.string() + ".met", std::ios::binary | std::ios::trunc);
      if (meta_handle) {
        meta_handle.write(reinterpret_cast<const char*>(meta_bytes.data()),
                          static_cast<std::streamsize>(meta_bytes.size()));
      }
      xml_copied = dao::content::copy_character_xml_for(base, target_path);
    }
    if (from_scratch) {
      // The session now has a base save for subsequent overwrites.
      loaded_save = *model;
      load_save_path = target_path.string();
    }
    std::printf("menu: saving '%s' -> %s (%zu bytes, %s save, character XML %s)\n",
                game_menu.name_input.c_str(), target_path.string().c_str(), written,
                from_scratch ? "new from-scratch" : "patched",
                xml_copied ? "copied" : "not present");
    std::fflush(stdout);
    return true;
  } catch (const std::exception& error_save) {
    std::printf("menu: save failed: %s\n", error_save.what());
    std::fflush(stdout);
    return false;
  }
}

void menu_begin_saving_overlay(MenuSaveState& state) {
  auto stop_ui_text_input = [&state]() { menu_stop_ui_text_input(state); };
  auto& game_menu = state.game_menu;
  auto& ui_dirty = state.ui_dirty;
  auto& saving_remaining = state.saving_remaining;
  stop_ui_text_input();
  game_menu.screen = dao::ui::GameMenuScreen::Saving;
  saving_remaining = 0.8;
  ui_dirty = true;
}

void menu_leave_name_prompt(MenuSaveState& state) {
  auto stop_ui_text_input = [&state]() { menu_stop_ui_text_input(state); };
  auto& game_menu = state.game_menu;
  auto& ui_dirty = state.ui_dirty;
  stop_ui_text_input();
  game_menu.clear_modal_hover();
  game_menu.screen = dao::ui::GameMenuScreen::SaveSelect;
  ui_dirty = true;
}

void menu_resume_from_menu(MenuSaveState& state) {
  auto stop_ui_text_input = [&state]() { menu_stop_ui_text_input(state); };
  auto& game_menu = state.game_menu;
  auto& ui_dirty = state.ui_dirty;
  stop_ui_text_input();
  game_menu.resume();
  ui_dirty = true;
  std::printf("menu: resumed\n");
  std::fflush(stdout);
}

void menu_activate_pause(MenuActivationState& state, int index) {
  auto& game_menu = state.game_menu;
  auto& ui_dirty = state.ui_dirty;
  auto resume_from_menu = [&state]() { state.resume_from_menu(); };
  auto open_save_screen = [&state]() { state.open_save_screen(); };
  auto open_load_screen = [&state]() { state.open_load_screen(); };
  auto clear_pause_hover = [&state]() { state.clear_pause_hover(); };
  game_menu.pause_pressed = -1;
  switch (index) {
    case 0:
      resume_from_menu();
      break;
    case 1:
      open_save_screen();
      break;
    case 2:
      open_load_screen();
      break;
    case 3: {
      dao::ui::OptionsSettings settings;
      (void)load_options_settings(viewer_documents_root(state.documents_root), settings);
      const int resolution_index =
          dao::ui::options_resolution_index_for_size(state.width, state.height);
      if (resolution_index >= 0) {
        settings.resolution_index = resolution_index;
      }
      settings.fullscreen = state.fullscreen;
      game_menu.open_options(settings);
      ui_dirty = true;
      std::printf("menu: Options\n");
      std::fflush(stdout);
      break;
    }
    case 4:
      std::printf("menu: Player Profile: not wired yet\n");
      std::fflush(stdout);
      break;
    case 5:
      clear_pause_hover();
      game_menu.clear_modal_hover();
      game_menu.screen = dao::ui::GameMenuScreen::ExitConfirm;
      game_menu.modal_focus = 0;
      ui_dirty = true;
      std::printf("menu: Exit Game confirmation\n");
      std::fflush(stdout);
      break;
    default:
      break;
  }
}

void menu_activate_save_row(MenuActivationState& state) {
  auto& game_menu = state.game_menu;
  auto& save_menu_state = state.save_menu_state;
  dao::runtime::AreaTransitionOutcome* transition = state.transition;
  auto& running = state.running;
  auto open_name_prompt = [&state](bool new_slot, const std::filesystem::path& target_path,
                                   const std::string& default_name, bool overwrite) {
    state.open_name_prompt(new_slot, target_path, default_name, overwrite);
  };
  auto current_area_display_name = [&state]() { return state.current_area_display_name(); };
  const auto* selected = save_menu_state.selected_slot();
  if (selected == nullptr) {
    return;
  }
  if (game_menu.screen == dao::ui::GameMenuScreen::LoadSelect) {
    std::printf("menu: load selected %s\n", selected->save_path.string().c_str());
    if (transition != nullptr && !selected->save_path.empty()) {
      transition->load_save = selected->save_path.string();
    }
    running = false;
    std::fflush(stdout);
    return;
  }
  if (selected->is_new_save) {
    open_name_prompt(true, {}, current_area_display_name(), false);
  } else {
    open_name_prompt(false, selected->save_path, selected->label, true);
  }
}

void menu_activate_exit_choice(MenuActivationState& state) {
  auto& game_menu = state.game_menu;
  dao::runtime::AreaTransitionOutcome* transition = state.transition;
  auto& running = state.running;
  auto& ui_dirty = state.ui_dirty;
  if (game_menu.modal_focus == 0) {
    std::printf("menu: Exit Game -> return to main menu\n");
    if (transition != nullptr) {
      transition->return_to_menu = true;
    }
    running = false;
    std::fflush(stdout);
  } else {
    game_menu.clear_modal_hover();
    game_menu.screen = dao::ui::GameMenuScreen::Pause;
    ui_dirty = true;
    std::printf("menu: Exit Game cancelled\n");
    std::fflush(stdout);
  }
}

void menu_activate_name_choice(MenuActivationState& state) {
  auto& game_menu = state.game_menu;
  auto perform_save = [&state]() { return state.perform_save(); };
  auto begin_saving_overlay = [&state]() { state.begin_saving_overlay(); };
  auto leave_name_prompt = [&state]() { state.leave_name_prompt(); };
  if (game_menu.modal_focus == 0) {
    if (perform_save()) {
      begin_saving_overlay();
    }
  } else {
    leave_name_prompt();
    std::printf("menu: save name cancelled\n");
    std::fflush(stdout);
  }
}

}  // namespace dao::viewer
