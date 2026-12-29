#pragma once
// Reusable script execution for area load events, cut end scripts and dialogue
// action scripts. The VM owns the bytecode semantics; this joins a script
// resource, a GameState (module locals + plot state) and the current area's
// objects/variables, then reports what the script asked the host to do.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/content/savegame.hpp"
#include "dao/content/script_vm.hpp"
#include "dao/world/area_objects.hpp"

namespace dao::world {

struct ScriptRunReport {
  content::ExecutionResult result;
  /// Area object rows after the script, including script-mutated variables and
  /// team/group/active fields that the host must carry forward.
  std::vector<content::ObjectState> objects;
  std::string error;
  std::optional<std::uint16_t> routine;
};

/// Placed area objects in the shape the script VM answers `GetObjectByTag`
/// and nearest-object queries from: tag/kind/active/position/group plus each
/// object's own VarTable strings.
[[nodiscard]] std::vector<content::ObjectState> build_area_script_objects(const AreaObjects& area);

/// Refresh volatile object state (positions, active flags and the geometric
/// 60 m creature perception set) from the current area rows while keeping
/// script-mutated fields such as team/group ids and variables.
void refresh_area_script_objects(const AreaObjects& area,
                                 std::vector<content::ObjectState>& objects);

/// Seed the VM's group hostility table from a save game's campaign
/// ``SavegameGroupList`` (field 16450) rows.
void apply_save_group_hostility(content::GameState& state, const content::SaveGame& save);

/// Seed group hostility from a module IFO's GFF3 ``GroupMasterlist`` (the
/// engine's ``GroupHostility::LoadMasterlist``). Tries ``<module>.ifo``,
/// ``campaign.ifo`` and ``module.ifo``; returns the number of hostile pairs
/// seeded (0 when no IFO resource is present in this installation).
std::size_t apply_module_group_hostility(content::GameState& state,
                                         const content::ResourceManager& manager,
                                         std::string_view module_name = {});

/// Apply one script `SendGameEventRunDatabase` event to the plot manager. Event
/// 27 names a plot (resref or GUID in string1) and one of its flags (string2) and
/// carries the new boolean in param2; it is how plot scripts trigger another
/// plot's flag script and journal side effects.
[[nodiscard]] bool apply_plot_flag_event(content::PlotState& plots,
                                         const content::DispatchedEvent& event);

/// Run any compiled script resource through the VM. ``state`` is updated with
/// module locals the script wrote (cut caller locals survive across scripts).
ScriptRunReport run_named_script(const content::ResourceManager& manager,
                                 std::string_view script_name, content::GameState& state,
                                 std::map<std::string, content::VariableValue> variables = {},
                                 content::ObjectRef self = {},
                                 std::map<std::string, content::ObjectState> objects = {},
                                 std::optional<content::GameEvent> event = std::nullopt,
                                 std::vector<content::ObjectState> object_list = {});

/// Run the area's own ``<area>.ncs`` script for one area-load event. The ARE
/// VarTable seeds the script variables, every placed object is known by tag,
/// and OBJECT_SELF is the area object.
ScriptRunReport run_area_event_script(
    const content::ResourceManager& manager, const AreaObjects& area, std::string_view area_name,
    std::string_view hero_tag, const std::shared_ptr<content::PlotState>& plots,
    std::map<std::string, content::VariableValue>& module_variables, std::int32_t event_type,
    content::GameState* runtime_state = nullptr);

/// Run a cut's ``EndScript`` the way GameModeCutscene::Leave does: no event,
/// OBJECT_SELF invalid, module locals supplied by the host caller.
ScriptRunReport run_cut_end_script(const content::ResourceManager& manager,
                                   std::string_view script_name, std::string_view area_name,
                                   std::string_view hero_tag,
                                   const std::shared_ptr<content::PlotState>& plots,
                                   std::map<std::string, content::VariableValue>& module_variables,
                                   content::GameState* runtime_state = nullptr);

/// Run ``sp_module_start.ncs`` for EVENT_TYPE_MODULE_START (19). The script sets
/// the module locals (CUTSCENE_SET_PLOT*, PARTY_PICKER...) and records a
/// ``LoadCutscene`` request for the universal intro cut.
ScriptRunReport run_module_start_script(
    const content::ResourceManager& manager, std::string_view area_name, std::string_view hero_tag,
    const std::shared_ptr<content::PlotState>& plots,
    std::map<std::string, content::VariableValue>& module_variables,
    content::GameState* runtime_state = nullptr);

/// Run a plot definition's script for EVENT_TYPE_PLOT_FLAG_SET (27), carrying
/// the engine's event payload: string 0 = plot GUID, string 1 = template resref;
/// integer 1 = flag, 2 = new value, 3 = old value, 4 = flag > 127,
/// 5 = entry type (PlotManager::RunPlotScript).
ScriptRunReport run_plot_flag_script(
    const content::ResourceManager& manager, std::string_view script_name,
    std::string_view area_name, std::string_view hero_tag,
    const std::shared_ptr<content::PlotState>& plots,
    std::map<std::string, content::VariableValue>& module_variables,
    const content::PlotDefinition& definition, std::int32_t flag, bool value, bool old_value,
    std::vector<content::ObjectState> area_objects = {},
    content::GameState* runtime_state = nullptr);

}  // namespace dao::world
