#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "dao/content/savegame.hpp"
#include "dao/platform/platform.hpp"
#include "dao/ui/save_menu.hpp"
#include "test_support.hpp"

namespace {

dao::content::SaveSlotInfo make_slot(const std::filesystem::path& root,
                                     const std::string& character,
                                     const std::string& save_folder,
                                     const std::string& area,
                                     const std::string& character_name,
                                     const std::string& save_name) {
  const auto save_path = root / "Characters" / character / "Saves" / save_folder /
                         "savegame.das";
  std::filesystem::create_directories(save_path.parent_path());
  std::ofstream(save_path).put('x');
  dao::content::SaveSlotInfo slot;
  slot.character_folder = character;
  slot.save_folder = save_folder;
  slot.save_path = save_path;
  dao::content::SaveMetadata metadata;
  metadata.area_name = area;
  metadata.name = character_name;
  metadata.save_name = save_name;
  metadata.time_played = 758;
  metadata.description = "Story text";
  slot.metadata = metadata;
  dao::content::CharacterXml character_xml;
  character_xml.name = character_name;
  character_xml.folder = character;
  slot.character = character_xml;
  slot.has_character_xml = true;
  return slot;
}

}  // namespace

int main() {
  return dao::test::run("save_menu", [] {
    const auto root =
        std::filesystem::temp_directory_path() / ("dao_save_menu_tests_" + std::to_string(dao::platform::process_id()));
    std::filesystem::remove_all(root);
    auto auto_slot = make_slot(root, "Aedan", "AutoSave_1", "Castle Cousland", "Aedan", "");
    auto quick_slot = make_slot(root, "Aedan", "QuickSave_1", "Castle Cousland", "Aedan", "");
    auto hero_slot = make_slot(root, "Hero", "Slot_1", "Camp", "Hero", "Camp");
    const auto now = std::filesystem::file_time_type::clock::now();
    std::error_code error;
    std::filesystem::last_write_time(auto_slot.save_path, now - std::chrono::hours(2), error);
    std::filesystem::last_write_time(hero_slot.save_path, now - std::chrono::hours(1), error);
    std::filesystem::last_write_time(quick_slot.save_path, now, error);

    dao::ui::SaveMenuState state;
    state.populate({auto_slot, quick_slot, hero_slot});
    CHECK_MSG(state.groups.size() == 2, "two characters discovered");
    CHECK_MSG(state.group() != nullptr && state.group()->folder == "Aedan",
          "newest character (Aedan QuickSave) is first");
    CHECK_MSG(state.group() != nullptr && state.group()->character_name == "Aedan",
          "character name comes from character XML");
    CHECK_MSG(state.group() != nullptr && state.group()->slots.size() == 2,
          "Aedan has two slots");
    CHECK_MSG(state.selected_slot() != nullptr &&
              state.selected_slot()->label == "Quick Save (1) - Castle Cousland",
          "newest Quick Save label matches the engine's SaveFile.as text");
    CHECK_MSG(state.selected_slot() != nullptr && state.selected_slot()->time_played == 758,
          "time played stored from metadata");
    state.move_selection(1);
    CHECK_MSG(state.selected_slot() != nullptr &&
              state.selected_slot()->label == "Auto-save (1) - Castle Cousland",
          "second slot is the Auto-save");
    state.move_selection(1);
    CHECK_MSG(state.selected == 0, "selection wraps at the end of the list");
    state.move_selection(-1);
    CHECK_MSG(state.selected == 1, "selection wraps backwards");
    state.next_character();
    CHECK_MSG(state.group() != nullptr && state.group()->folder == "Hero",
          "Switch Character advances to the next character");
    CHECK_MSG(state.selected_slot() != nullptr &&
              state.selected_slot()->label == "Camp",
          "manual slot uses the custom save name without a Save (N) prefix");
    state.next_character();
    CHECK_MSG(state.group() != nullptr && state.group()->folder == "Aedan",
          "Switch Character wraps around");

    // Save-mode model: New Save first (selected), existing character saves
    // after it, no character switching.
    dao::ui::SaveMenuState save_state;
    save_state.populate_for_save({auto_slot, quick_slot, hero_slot}, "Aedan", "Aedan",
                                 "Castle Cousland", 867);
    CHECK_MSG(save_state.mode == dao::ui::SaveMenuMode::Save, "save mode set");
    CHECK_MSG(save_state.group() != nullptr && save_state.group()->slots.size() == 3,
          "New Save plus two existing Aedan slots");
    CHECK_MSG(save_state.selected_slot() != nullptr &&
              save_state.selected_slot()->is_new_save &&
              save_state.selected_slot()->label == "New Save",
          "New Save is first and selected");
    CHECK_MSG(save_state.selected_slot() != nullptr &&
              save_state.selected_slot()->area == "Castle Cousland" &&
              save_state.selected_slot()->time_played == 867,
          "New Save shows current location and playtime");
    save_state.move_selection(1);
    CHECK_MSG(save_state.selected_slot() != nullptr &&
              !save_state.selected_slot()->is_new_save &&
              save_state.selected_slot()->label == "Quick Save (1) - Castle Cousland",
          "existing slot follows New Save with the same AddSaveFileInfo label");
    save_state.next_character();
    CHECK_MSG(save_state.group() != nullptr && save_state.group()->folder == "Aedan",
          "save mode does not switch character");

    // Hover state, hit-testing and reset-on-populate (GPU hover quads rely on
    // these shared rectangles/ids matching the CPU renderer).
    state.hover_button = 1;
    state.hover_row = 2;
    state.button_rollover[1] = 0.75;
    state.row_rollover[2] = 0.5;
    state.reset_hover();
    CHECK_MSG(state.hover_button == -1 && state.hover_row == -1 &&
                  state.button_rollover[1] == 0.0 && state.row_rollover[2] == 0.0,
              "reset_hover clears hover targets and rollover progress");
    dao::ui::SaveMenuRenderer empty_renderer(std::filesystem::path{});
    using namespace dao::ui::save_layout;
    CHECK_MSG(empty_renderer.hover_row_at(state, kListX + 10.0,
                                          kListY + kRowStride + 4.0) == 1,
              "hover_row_at maps the list area to the visible row");
    CHECK_MSG(empty_renderer.hover_row_at(state, kListX + 10.0, kListY - 4.0) == -1,
              "hover_row_at rejects the area above the list");
    CHECK_MSG(empty_renderer.button_at(state, kPrimaryLoadButton.x + 5.0,
                                       kPrimaryLoadButton.y + 5.0) ==
                  static_cast<int>(dao::ui::SaveMenuButton::Primary),
              "button_at finds the primary Load button");
    CHECK_MSG(empty_renderer.button_at(state, kCancelButton.x + 5.0, kCancelButton.y + 5.0) ==
                  static_cast<int>(dao::ui::SaveMenuButton::Cancel),
              "button_at finds Cancel");
    CHECK_MSG(empty_renderer.button_at(save_state, kSwitchCharacterButton.x + 5.0,
                                       kSwitchCharacterButton.y + 5.0) == -1,
              "save mode has no Switch Character button");
    save_state.hover_button = 0;
    save_state.hover_row = 1;
    save_state.populate_for_save({auto_slot, quick_slot, hero_slot}, "Aedan", "Aedan",
                                 "Castle Cousland", 867);
    CHECK_MSG(save_state.hover_button == -1 && save_state.hover_row == -1,
              "populate clears hover state");

    std::filesystem::remove_all(root, error);
  });
}
