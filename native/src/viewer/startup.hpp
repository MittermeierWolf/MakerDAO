#pragma once
// Startup bootstrap for the area viewer (extracted from run_area_view):
// save-load / option post-processing / CLI validation, plot table & flag state
// and LookAt resources + HUD/dialogue typefaces.
#include <map>
#include <set>
#include <vector>

#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/options.hpp"
#include "viewer/hud.hpp"
#include "viewer/session_state.hpp"
#include "dao/content/script_vm.hpp"

namespace dao::viewer {

struct ViewerOptions;

struct RunPrepareState {
  ViewerOptions& options;
  std::optional<dao::content::SaveGame>& loaded_save;
  std::optional<double>& loaded_yaw;
};

struct RunPrepareResult {
  bool ok = true;
  int exit_code = 0;
};

RunPrepareResult prepare_viewer_run(RunPrepareState& state);

[[nodiscard]] std::filesystem::path menu_art_directory();
[[nodiscard]] std::string character_folder_from_save_path(const std::filesystem::path& path);

struct PlotSetupState {
  const ResourceManager& manager;
  const std::string& player_template;
  const std::string& hero_gender;
  const std::string& hero_race;
  const std::string& hero_class;
  const std::optional<dao::content::SaveGame>& loaded_save;
  const std::vector<std::pair<std::string, int>>& plot_overrides;
  const SessionState* session_state = nullptr;
  const std::string* module_name = nullptr;
  const std::string* area_name = nullptr;
  std::map<std::string, dao::content::VariableValue>* module_variables = nullptr;
  /// Area objects the running area load published for script queries; empty
  /// until the area is loaded, then read lazily at each plot-script call.
  std::vector<dao::content::ObjectState>* script_objects = nullptr;
  /// Persistent viewer script VM state (group hostility and conversation flags).
  dao::content::GameState* script_state = nullptr;
  /// Host request sink filled by plot flag scripts and drained by the viewer.
  dao::content::ScriptRequestQueue* script_requests = nullptr;
};

struct PlotSetupResult {
  std::shared_ptr<dao::content::PlotTable> plot_table;
  std::shared_ptr<dao::content::PlotState> plot_state;
  dao::content::PlotFlagQuery plot_flag_lookup;
};

PlotSetupResult setup_plot_state(PlotSetupState& state);

/// Applies the starting DLC offer quest from an original new game: the
/// Stone Prisoner offer graph's ``shl000pt_main`` flag ``SHL_INSTALLED`` is
/// set so Sulcher's Pass appears in the Premium Content group and is selected
/// as the active quest.  Installs without that offer resource leave no entry.
void seed_dlc_offer_startup(const dao::content::PlotTable& plot_table,
                            dao::content::PlotState& plot_state);

/// Grants the journal unlocks that the original already has when Castle
/// Cousland starts (Human Noble): Father's Task active (written directly,
/// without pre-setting its plot flag so the opening dialogue branches
/// normally) and the Highever / Arl Rendon Howe / Duncan codex flags.
void seed_area_starter_journal(const dao::content::PlotTable& plot_table,
                               dao::content::PlotState& plot_state, const std::string& area_name);

struct ViewerResources {
  std::optional<LookAtResources> look_at_resources;
  std::unique_ptr<dao::ui::FontFace> hud_face;
  std::unique_ptr<dao::ui::FontFace> overlay_face;
  std::unique_ptr<dao::ui::FontFace> hover_face;
};

struct ResourcesSetupState {
  const ResourceManager& manager;
  const std::string& font_path;
  bool font_disabled = false;
  int height = 0;
};

ViewerResources load_viewer_resources(ResourcesSetupState& state);
void load_viewer_fonts(const ResourceManager& manager, const std::string& font_path,
                       bool font_disabled, int height,
                       std::unique_ptr<dao::ui::FontFace>& hud_face,
                       std::unique_ptr<dao::ui::FontFace>& overlay_face,
                       std::unique_ptr<dao::ui::FontFace>& hover_face);

}  // namespace dao::viewer
