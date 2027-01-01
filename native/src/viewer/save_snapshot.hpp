#pragma once
// Runtime save snapshot construction for the area viewer (extracted from the
// menu-save lambda wiring in run_area_view): builds a SAVE V1.1 GFF4 SaveGame
// from a loaded base save or from the live area/player/plot state.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/actors.hpp"
#include "dao/content/savegame.hpp"

namespace dao::content {
struct GameState;
}

namespace dao::viewer {

struct SaveSnapshotInput {
  const std::vector<AreaObject>* area_objects = nullptr;
  const std::string* area_name = nullptr;
  const std::optional<dao::content::SaveGame>* loaded_save = nullptr;
  const std::string* player_template = nullptr;
  const std::string* hero_gender = nullptr;
  const std::string* hero_race = nullptr;
  const std::string* hero_class = nullptr;
  const int* hero_background = nullptr;
  const std::string* hero_sound_set = nullptr;
  const dao::content::SavedPortrait* hero_portrait = nullptr;
  const std::string* hero_morph_blob = nullptr;
  const std::shared_ptr<dao::content::PlotTable>* plot_table = nullptr;
  const std::shared_ptr<dao::content::PlotState>* plot_state = nullptr;
  const dao::content::GameState* script_state = nullptr;
  const std::vector<DoorBody>* doors = nullptr;
  double player_x = 0.0;
  double player_y = 0.0;
  double player_z = 0.0;
  double player_yaw = 0.0;
  std::int32_t time_played = 0;
  const std::string* character_name = nullptr;
  const std::string* area_display_name = nullptr;
  const std::string* save_name = nullptr;
  const std::string* documents_root = nullptr;
};

/// Builds the save model from the live area/player/plot state.
[[nodiscard]] std::optional<dao::content::SaveGame> build_save_snapshot(SaveSnapshotInput& input);

struct RuntimeSaveOutInput {
  const std::optional<dao::content::SaveGame>* loaded_save = nullptr;
  const std::vector<AreaObject>* area_objects = nullptr;
  const std::vector<DoorBody>* doors = nullptr;
  const std::shared_ptr<dao::content::PlotState>* plot_state = nullptr;
  const dao::content::GameState* script_state = nullptr;
  const std::string* save_out_path = nullptr;
  const std::string* save_slot = nullptr;
  const std::string* load_save_path = nullptr;
  const std::string* documents_root = nullptr;
  double player_x = 0.0;
  double player_y = 0.0;
  double player_z = 0.0;
  double player_yaw = 0.0;
};

/// Patches the loaded base save with the current runtime state and writes it
/// to `--save-out` or a portable `--save-slot` path.
void write_runtime_save_out(RuntimeSaveOutInput& input);

}  // namespace dao::viewer
