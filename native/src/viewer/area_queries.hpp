#pragma once
// Non-rendering diagnostic queries for the area viewer (extracted from
// run_area_view): --path query/walk/trigger report, --walk-test fan-out and
// --floor probes. Returns `{handled=true, code}` when a query ran, matching the
// shell's original early exit codes.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/collision.hpp"
#include "viewer/triggers.hpp"

namespace dao::viewer {

struct AreaQueriesState {
  const std::optional<std::array<double, 4>>& path_query;
  const std::vector<std::array<double, 2>>& floor_probes;
  const int& walk_test_steps;
  const std::optional<dao::world::NavGrid>& navigation;
  ResourceManager& manager;
  const dao::world::AreaObjects& area;
  const std::string& area_env;
  const std::string& area_name;
  CollisionSoup& collision;
  const std::shared_ptr<dao::content::PlotState>& plot_state;
  const std::string& player_template;
  const bool& has_look_at;
  const std::array<double, 3>& look_at;
  const std::vector<const AreaObject*>& creatures;
  std::map<std::string, dao::content::VariableValue>* module_variables = nullptr;
};

struct AreaQueriesResult {
  bool handled = false;
  int code = 0;
};

AreaQueriesResult run_area_queries(AreaQueriesState& state);

}  // namespace dao::viewer
