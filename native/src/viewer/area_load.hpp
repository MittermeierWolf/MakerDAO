#pragma once
// Area / placed-entity loading for the area viewer (extracted from
// run_area_view): resolve and read the ARE rows, apply saved creature state,
// apply standalone cutscene final placements and dispatch --use placeable use.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/triggers.hpp"

namespace dao::viewer {

enum class AreaLoadStatus { Continue, Done, Failed };

struct AreaLoadInput {
  ResourceManager* manager = nullptr;
  const std::string* area_name = nullptr;
  const std::optional<dao::content::SaveGame>* loaded_save = nullptr;
  const std::string* apply_cut_final_name = nullptr;
  const std::string* use_object_tag = nullptr;
  const std::string* player_template = nullptr;
  const std::shared_ptr<dao::content::PlotState>* plot_state = nullptr;
  const std::string* area_entry = nullptr;
  const dao::content::Resolution* area_resolution = nullptr;
  dao::runtime::AreaTransitionOutcome* transition = nullptr;
  std::map<std::string, dao::content::VariableValue>* module_variables = nullptr;
};

struct AreaLoadOutput {
  std::optional<dao::world::AreaObjects> area;
  AreaLoadStatus status = AreaLoadStatus::Continue;
  int exit_code = 0;
};

/// Reads the area and applies saved/cut-final/placeable-use entity state.
[[nodiscard]] AreaLoadOutput prepare_area_objects(AreaLoadInput& input);

}  // namespace dao::viewer
