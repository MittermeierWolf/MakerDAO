#include "dao/world/script_runner.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#include "dao/content/ncs.hpp"
#include "dao/content/script_vm.hpp"
#include "dao/gff3/gff3.hpp"
#include "dao/world/area_objects.hpp"

namespace dao::world {
namespace {

[[nodiscard]] content::VariableValue area_variable_value(const AreaVariable& variable) {
  if (const auto* number = std::get_if<std::int64_t>(&variable.value.storage); number != nullptr) {
    return content::VariableValue::from_int(*number);
  }
  if (const auto* text = std::get_if<std::string>(&variable.value.storage); text != nullptr) {
    return content::VariableValue::from_text(*text);
  }
  return content::VariableValue::from_int(0);
}

/// `CCCreature::CanPerceive`: living active creatures in the same area
/// within 60 m on the XY plane add each other to `perceivedIds`.
void refresh_perception(std::vector<content::ObjectState>& objects) {
  for (auto& object : objects) {
    if (object.kind == "creature") {
      object.perceived.clear();
    }
  }
  constexpr double kPerceptionRadius = 60.0;
  constexpr double kPerceptionRadiusSq = kPerceptionRadius * kPerceptionRadius;
  for (auto& source : objects) {
    if (source.kind != "creature" || !source.alive || !source.active || source.tag.empty()) {
      continue;
    }
    for (const auto& target : objects) {
      if (&source == &target || target.kind != "creature" || !target.alive || !target.active ||
          target.tag.empty()) {
        continue;
      }
      const double dx = target.position[0] - source.position[0];
      const double dy = target.position[1] - source.position[1];
      if (dx * dx + dy * dy < kPerceptionRadiusSq) {
        source.perceived.insert(target.tag);
      }
    }
  }
}

}  // namespace

namespace {
thread_local std::set<std::pair<std::string, std::int32_t>> active_plot_scripts;
}

bool apply_plot_flag_event(content::PlotState& plots, const content::DispatchedEvent& event) {
  if (event.event_id != 27 || event.string1.empty() || event.string2.empty()) {
    return false;
  }
  const content::PlotDefinition* definition = plots.table().find_resref(event.string1);
  if (definition == nullptr) {
    definition = plots.table().find_guid(event.string1);
  }
  if (definition == nullptr) {
    return false;
  }
  std::string wanted = event.string2;
  std::transform(wanted.begin(), wanted.end(), wanted.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  for (const auto& flag : definition->flags) {
    std::string name = flag.name;
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (name == wanted) {
      const bool value = event.param2 != 0;
      // A plot script commonly emits EVENT_TYPE_SET_PLOT for the flag that
      // just ran it.  PlotManager::SetPlotFlag still runs the script for the
      // same value, but event 27 is queued (not recursive); in this runtime
      // applying an unchanged value immediately would recurse until the depth
      // guard fires, so treat it as already satisfied instead.
      if (plots.get_flag(definition->guid, flag.flag_id) == value) {
        return true;
      }
      std::string guid_key = definition->guid;
      std::transform(guid_key.begin(), guid_key.end(), guid_key.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (active_plot_scripts.contains({guid_key, flag.flag_id})) {
        // The outer SetPlotFlag will store this value after the script returns.
        return true;
      }
      return plots.set_flag(definition->guid, flag.flag_id, value);
    }
  }
  return false;
}

ScriptRunReport run_named_script(const content::ResourceManager& manager,
                                 std::string_view script_name, content::GameState& state,
                                 std::map<std::string, content::VariableValue> variables,
                                 content::ObjectRef self,
                                 std::map<std::string, content::ObjectState> objects,
                                 std::optional<content::GameEvent> event,
                                 std::vector<content::ObjectState> object_list) {
  ScriptRunReport report;
  if (state.plots != nullptr) {
    state.followers = state.plots->followers;
  }
  const auto initial_followers = state.followers;
  try {
    const auto bytes = manager.read(std::string(script_name) + ".ncs");
    const auto script = content::read_ncs_bytes(bytes, std::string(script_name) + ".ncs");
    content::Machine machine(script, std::move(variables));
    machine.set_state(state);
    if (!self.tag.empty() || !self.kind.empty()) {
      machine.set_self(self);
    }
    if (!object_list.empty()) {
      machine.set_object_list(std::move(object_list));
    } else if (!objects.empty()) {
      machine.set_objects(std::move(objects));
    }
    if (event.has_value()) {
      machine.set_event(*event);
    }
    try {
      report.result = machine.run(bytes);
    } catch (const content::UnimplementedRoutine& error) {
      report.result = machine.result();
      report.result.halted = "unimplemented";
      report.error = error.what();
      report.routine = error.routine();
    } catch (const content::ScriptVmError& error) {
      report.result = machine.result();
      report.result.halted = "error";
      report.error = error.what();
    }
    report.objects = machine.updated_object_list();
    for (const auto& dispatched : report.result.dispatched) {
      if (dispatched.event_type == "command_start_conversation" && !dispatched.target_tag.empty()) {
        report.result.conversations.push_back(
            content::ConversationRequest{"", dispatched.target_tag, dispatched.string1});
      }
    }
    state.module_variables = machine.state().module_variables;
    state.followers = machine.state().followers;
    state.dog_name = machine.state().dog_name;
    state.group_hostility = machine.state().group_hostility;
    state.conversation_ambient = machine.state().conversation_ambient;
    state.conversation_parameter = machine.state().conversation_parameter;
  } catch (const std::exception& error) {
    report.result.halted = "error";
    report.error = error.what();
  }
  if (state.plots != nullptr) {
    // A plot script can call another plot script (SendGameEvent/SetPartyPlotFlag);
    // the shared PlotState is the engine's single party state, so merge this
    // run's follower changes onto whatever the nested scripts already wrote
    // instead of overwriting them with our stale pre-run snapshot.
    std::set<std::string> merged = state.plots->followers;
    for (const auto& follower : initial_followers) {
      if (state.followers.count(follower) == 0) {
        merged.erase(follower);
      }
    }
    for (const auto& follower : state.followers) {
      if (initial_followers.count(follower) == 0) {
        merged.insert(follower);
      }
    }
    state.followers = std::move(merged);
    state.plots->followers = state.followers;
  }
  return report;
}

std::vector<content::ObjectState> build_area_script_objects(const AreaObjects& area) {
  std::vector<content::ObjectState> object_list;
  object_list.reserve(area.objects.size());
  for (const auto& object : area.objects) {
    content::ObjectState object_state;
    object_state.kind = object.kind;
    object_state.active = object.active.value_or(true);
    object_state.position = object.position;
    object_state.group_id =
        object.group.has_value() ? static_cast<std::int32_t>(*object.group) : -1;
    object_state.team_id = object.team_id.value_or(-1);
    object_state.alive = object.max_health.value_or(0) > 0 ? object.health.value_or(0) > 0 : true;
    if (object.conversation.has_value()) {
      object_state.conversation = *object.conversation;
    }
    if (object.tag.has_value() && !object.tag->empty()) {
      object_state.tag = *object.tag;
    }
    for (const auto& variable : object.variables) {
      if (const auto* number = std::get_if<std::int64_t>(&variable.value.storage);
          number != nullptr) {
        object_state.variables[variable.name] = std::to_string(*number);
      } else if (const auto* text = std::get_if<std::string>(&variable.value.storage);
                 text != nullptr) {
        object_state.variables[variable.name] = *text;
      }
    }
    object_list.push_back(std::move(object_state));
  }
  refresh_perception(object_list);
  return object_list;
}

void refresh_area_script_objects(const AreaObjects& area,
                                 std::vector<content::ObjectState>& objects) {
  const std::size_t count = std::min(area.objects.size(), objects.size());
  for (std::size_t index = 0; index < count; ++index) {
    const auto& object = area.objects[index];
    auto& state = objects[index];
    if (state.kind != object.kind) {
      continue;
    }
    state.position = object.position;
    state.active = object.active.value_or(true);
  }
  refresh_perception(objects);
}

void apply_save_group_hostility(content::GameState& state, const content::SaveGame& save) {
  state.group_hostility.clear();
  for (const auto& row : save.group_hostilities) {
    for (const std::int32_t hostile : row.hostiles) {
      state.set_group_hostility(row.group_id, hostile, true);
    }
  }
}

std::size_t apply_module_group_hostility(content::GameState& state,
                                         const content::ResourceManager& manager,
                                         std::string_view module_name) {
  std::vector<std::string> candidates;
  if (!module_name.empty()) {
    candidates.push_back(std::string(module_name) + ".ifo");
  }
  candidates.emplace_back("campaign.ifo");
  candidates.emplace_back("module.ifo");
  for (const auto& candidate : candidates) {
    const auto resolution = manager.resolve(candidate);
    if (resolution.missing()) {
      continue;
    }
    try {
      const auto bytes = manager.read_resolution(resolution);
      const auto document = dao::gff3::parse_gff3(bytes, candidate);
      if (!document.root) {
        continue;
      }
      const auto* master = document.root->find("GroupMasterlist");
      if (master == nullptr) {
        continue;
      }
      const auto* rows = std::get_if<std::vector<dao::gff3::StructPtr>>(&master->value.storage);
      if (rows == nullptr) {
        continue;
      }
      state.group_hostility.clear();
      std::size_t pairs = 0;
      for (const auto& row : *rows) {
        if (!row) {
          continue;
        }
        std::int32_t group = 0;
        if (const auto* group_field = row->find("GroupID"); group_field != nullptr) {
          if (const auto* number = std::get_if<std::int64_t>(&group_field->value.storage);
              number != nullptr) {
            group = static_cast<std::int32_t>(*number);
          }
        }
        const auto* hostiles = row->find("GroupList");
        if (hostiles == nullptr) {
          continue;
        }
        if (const auto* entries =
                std::get_if<std::vector<dao::gff3::StructPtr>>(&hostiles->value.storage);
            entries != nullptr) {
          for (const auto& entry : *entries) {
            if (!entry) {
              continue;
            }
            const auto* hostile_field = entry->find("GroupHostile");
            if (hostile_field == nullptr) {
              continue;
            }
            if (const auto* number = std::get_if<std::int64_t>(&hostile_field->value.storage);
                number != nullptr) {
              state.set_group_hostility(group, static_cast<std::int32_t>(*number), true);
              ++pairs;
            }
          }
        }
      }
      return pairs;
    } catch (const std::exception&) {
      continue;
    }
  }
  return 0;
}

ScriptRunReport run_area_event_script(
    const content::ResourceManager& manager, const AreaObjects& area, std::string_view area_name,
    std::string_view hero_tag, const std::shared_ptr<content::PlotState>& plots,
    std::map<std::string, content::VariableValue>& module_variables, std::int32_t event_type,
    content::GameState* runtime_state) {
  content::GameState state;
  if (runtime_state != nullptr) {
    state = *runtime_state;
  }
  state.module = std::string(area_name);
  state.hero_tag = std::string(hero_tag);
  state.plots = plots;
  state.module_variables = module_variables;

  std::map<std::string, content::VariableValue> variables;
  for (const auto& variable : area.variables) {
    variables[variable.name] = area_variable_value(variable);
  }
  std::vector<content::ObjectState> object_list = build_area_script_objects(area);
  content::GameEvent event;
  event.kind = "area_load";
  event.type_id = event_type;
  if (!hero_tag.empty()) {
    event.creator = content::ObjectRef{std::string(hero_tag), "creature"};
  }
  ScriptRunReport report = run_named_script(manager, area_name, state, std::move(variables),
                                            content::ObjectRef{std::string(area_name), "area"}, {},
                                            std::move(event), std::move(object_list));
  module_variables = state.module_variables;
  if (runtime_state != nullptr) {
    *runtime_state = state;
  }
  return report;
}

ScriptRunReport run_cut_end_script(const content::ResourceManager& manager,
                                   std::string_view script_name, std::string_view area_name,
                                   std::string_view hero_tag,
                                   const std::shared_ptr<content::PlotState>& plots,
                                   std::map<std::string, content::VariableValue>& module_variables,
                                   content::GameState* runtime_state) {
  content::GameState state;
  if (runtime_state != nullptr) {
    state = *runtime_state;
  }
  state.module = std::string(area_name);
  state.hero_tag = std::string(hero_tag);
  state.plots = plots;
  state.module_variables = module_variables;
  ScriptRunReport report = run_named_script(manager, script_name, state);
  module_variables = state.module_variables;
  if (runtime_state != nullptr) {
    *runtime_state = state;
  }
  return report;
}

ScriptRunReport run_module_start_script(
    const content::ResourceManager& manager, std::string_view area_name, std::string_view hero_tag,
    const std::shared_ptr<content::PlotState>& plots,
    std::map<std::string, content::VariableValue>& module_variables,
    content::GameState* runtime_state) {
  content::GameState state;
  if (runtime_state != nullptr) {
    state = *runtime_state;
  }
  state.module = std::string(area_name);
  state.hero_tag = std::string(hero_tag);
  state.plots = plots;
  state.module_variables = module_variables;
  content::GameEvent event;
  event.kind = "module_start";
  event.type_id = 19;
  if (!hero_tag.empty()) {
    event.creator = content::ObjectRef{std::string(hero_tag), "creature"};
  }
  ScriptRunReport report =
      run_named_script(manager, "sp_module_start", state, {}, {}, {}, std::move(event));
  module_variables = state.module_variables;
  if (runtime_state != nullptr) {
    *runtime_state = state;
  }
  return report;
}

ScriptRunReport run_plot_flag_script(
    const content::ResourceManager& manager, std::string_view script_name,
    std::string_view area_name, std::string_view hero_tag,
    const std::shared_ptr<content::PlotState>& plots,
    std::map<std::string, content::VariableValue>& module_variables,
    const content::PlotDefinition& definition, std::int32_t flag, bool value, bool old_value,
    std::vector<content::ObjectState> area_objects, content::GameState* runtime_state) {
  content::GameState state;
  if (runtime_state != nullptr) {
    state = *runtime_state;
  }
  state.module = std::string(area_name);
  state.hero_tag = std::string(hero_tag);
  state.plots = plots;
  state.module_variables = module_variables;
  content::GameEvent event;
  event.kind = "plot_flag";
  event.type_id = 27;  // EVENT_TYPE_PLOT_FLAG_SET
  const content::ObjectRef creator{std::string(hero_tag), "creature"};
  event.creator = creator;
  event.objects = {creator};
  event.strings[0] = definition.guid;
  event.strings[1] = definition.resref;
  event.integers[1] = flag;
  event.integers[2] = value ? 1 : 0;
  event.integers[3] = old_value ? 1 : 0;
  event.integers[4] = flag > 127 ? 1 : 0;
  event.integers[5] = definition.entry_type;
  std::string active_key = definition.guid;
  std::transform(active_key.begin(), active_key.end(), active_key.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  active_plot_scripts.insert({active_key, flag});
  ScriptRunReport report = run_named_script(manager, script_name, state, {}, creator, {},
                                            std::move(event), std::move(area_objects));
  active_plot_scripts.erase({active_key, flag});
  module_variables = state.module_variables;
  if (runtime_state != nullptr) {
    *runtime_state = state;
  }
  return report;
}

}  // namespace dao::world
