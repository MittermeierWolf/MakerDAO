#include "dao/world/trigger_state.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "dao/gff3/gff3.hpp"
#include "dao/content/ncs.hpp"
#include "dao/content/script_vm.hpp"
#include "dao/world/area_templates.hpp"

namespace dao::world {
namespace {

[[nodiscard]] std::string ascii_lower(std::string text) {
  for (char& character : text) {
    if (character >= 'A' && character <= 'Z') {
      character = static_cast<char>(character - 'A' + 'a');
    }
  }
  return text;
}

/// ``VarTable`` entries carry ``Name``, ``Type`` and ``Value``; the value is an int
/// for ``VAR_INT`` and a string otherwise.
[[nodiscard]] std::map<std::string, content::VariableValue> read_var_table(
    const gff3::StructPtr& table) {
  std::map<std::string, content::VariableValue> variables;
  if (!table) {
    return variables;
  }
  const auto* field = table->find("VarTable");
  if (field == nullptr) {
    return variables;
  }
  const auto* list = std::get_if<std::vector<gff3::StructPtr>>(&field->value.storage);
  if (list == nullptr) {
    return variables;
  }
  for (const auto& entry : *list) {
    if (!entry) {
      continue;
    }
    std::string name;
    if (const auto* name_field = entry->find("Name"); name_field != nullptr) {
      if (const auto* text = std::get_if<std::string>(&name_field->value.storage);
          text != nullptr) {
        name = *text;
      }
    }
    if (name.empty()) {
      continue;
    }
    content::VariableValue variable;
    if (const auto* value_field = entry->find("Value"); value_field != nullptr) {
      if (const auto* number = std::get_if<std::int64_t>(&value_field->value.storage);
          number != nullptr) {
        variable = content::VariableValue::from_int(*number);
      } else if (const auto* text = std::get_if<std::string>(&value_field->value.storage);
                 text != nullptr) {
        variable = content::VariableValue::from_text(*text);
      }
    }
    variables[name] = std::move(variable);
  }
  return variables;
}

}  // namespace

const AreaObject* find_trigger(const AreaObjects& area, std::string_view tag) {
  for (const auto& object : area.objects) {
    if (object.kind != "trigger") {
      continue;
    }
    if (object.tag.has_value() && *object.tag == tag) {
      return &object;
    }
  }
  return nullptr;
}

TriggerState build_trigger_state(const AreaObject& object,
                                 std::span<const std::byte> template_payload) {
  return build_object_script_state(object, template_payload,
                                   object.template_resref.value_or("") + ".utt");
}

TriggerState build_object_script_state(const AreaObject& object,
                                       std::span<const std::byte> template_payload,
                                       std::string_view template_name) {
  if (!object.template_resref.has_value() || object.template_resref->empty()) {
    throw TriggerStateError(object.kind + " " + object.tag.value_or("<untagged>") +
                            " has no TemplateResRef");
  }
  const auto area_template =
      read_area_template_bytes(template_payload, std::filesystem::path(std::string(template_name)));

  TriggerState state;
  state.tag = object.tag.value_or("");
  state.template_resref = *object.template_resref;
  state.event_script = area_template.event_script.value_or("");
  state.variables = read_var_table(area_template.root);

  // The ARE row's own entries win over the template defaults.
  for (const auto& variable : object.variables) {
    content::VariableValue value;
    if (const auto* number = std::get_if<std::int64_t>(&variable.value.storage);
        number != nullptr) {
      value = content::VariableValue::from_int(*number);
    } else if (const auto* text = std::get_if<std::string>(&variable.value.storage);
               text != nullptr) {
      value = content::VariableValue::from_text(*text);
    }
    state.variables[variable.name] = std::move(value);
  }
  return state;
}

namespace {

[[nodiscard]] TriggerRunResult run_script_for_object(
    const TriggerState& state, const AreaObject& object, const content::ResourceManager& manager,
    content::GameState& game_state, content::GameEvent event,
    std::vector<content::ObjectState> area_objects) {
  if (state.event_script.empty()) {
    throw TriggerStateError(object.kind + " " + state.tag + " names no event script");
  }
  const auto script_bytes = manager.read(state.event_script + ".ncs");
  const auto script = content::read_ncs_bytes(script_bytes, state.event_script);

  content::Machine machine(script, state.variables);
  machine.set_event(std::move(event));
  content::ObjectState object_state;
  object_state.tag = state.tag;
  object_state.kind = object.kind.empty() ? std::string("object") : object.kind;
  object_state.active = object.active.value_or(true);
  object_state.position = object.position;
  object_state.group_id = object.group.has_value() ? static_cast<std::int32_t>(*object.group) : -1;
  object_state.team_id = object.team_id.value_or(-1);
  object_state.alive = object.max_health.value_or(0) > 0 ? object.health.value_or(0) > 0 : true;
  if (object.conversation.has_value()) {
    object_state.conversation = *object.conversation;
  }
  for (const auto& [name, value] : state.variables) {
    object_state.variables[name] = value.as_text();
  }
  if (!area_objects.empty()) {
    for (auto& placed : area_objects) {
      if (!placed.tag.empty() && ascii_lower(placed.tag) == ascii_lower(state.tag)) {
        const auto position = placed.position;
        const auto kind = placed.kind;
        const auto team_id = placed.team_id;
        const auto conversation = placed.conversation;
        const auto alive = placed.alive;
        const auto perceived = placed.perceived;
        placed = object_state;
        placed.position = position;
        placed.kind = kind.empty() ? object_state.kind : kind;
        placed.team_id = team_id;
        placed.conversation = conversation;
        placed.alive = alive;
        placed.perceived = perceived;
        goto replaced;
      }
    }
    area_objects.push_back(object_state);
  replaced:
    machine.set_object_list(std::move(area_objects));
  } else {
    machine.set_objects({{state.tag, object_state}});
  }
  machine.set_self(content::ObjectRef{state.tag, object_state.kind});
  machine.set_state(game_state);

  TriggerRunResult run;
  try {
    run.result = machine.run(script_bytes);
  } catch (const content::UnimplementedRoutine& error) {
    run.result = machine.result();
    run.result.halted = "unimplemented";
    run.error = error.what();
    run.routine = error.routine();
  } catch (const content::ScriptVmError& error) {
    run.result = machine.result();
    run.result.halted = "error";
    run.error = error.what();
  }
  // Module-object locals written by the script (cut caller parameters / persistent
  // script progression) belong to the host's running game state.
  game_state.module_variables = machine.state().module_variables;
  game_state.followers = machine.state().followers;
  game_state.group_hostility = machine.state().group_hostility;
  game_state.conversation_ambient = machine.state().conversation_ambient;
  game_state.conversation_parameter = machine.state().conversation_parameter;
  if (game_state.plots != nullptr) {
    game_state.plots->followers = game_state.followers;
  }
  return run;
}

}  // namespace

TriggerRunResult run_trigger_event(const TriggerState& state, const AreaObject& object,
                                   const content::ResourceManager& manager,
                                   content::GameState& game_state, std::int32_t event_type,
                                   std::vector<content::ObjectState> area_objects) {
  content::GameEvent event;
  event.kind = "trigger_enter";
  // The event's creator is the entering object (the hero in this runtime when known);
  // OBJECT_SELF stays the trigger whose script is running.
  event.creator = !game_state.hero_tag.empty() ? content::ObjectRef{game_state.hero_tag, "creature"}
                                               : content::ObjectRef{state.tag, "trigger"};
  event.type_id = event_type;
  if (game_state.plots != nullptr) {
    game_state.followers = game_state.plots->followers;
  }
  return run_script_for_object(state, object, manager, game_state, std::move(event),
                               std::move(area_objects));
}

TriggerRunResult run_placeable_use_script(const TriggerState& state, const AreaObject& object,
                                          const content::ResourceManager& manager,
                                          content::GameState& game_state, std::int32_t event_type,
                                          std::vector<content::ObjectState> area_objects) {
  content::GameEvent event;
  event.kind = "placeable_use";
  event.creator = !game_state.hero_tag.empty() ? content::ObjectRef{game_state.hero_tag, "creature"}
                                               : content::ObjectRef{};
  event.type_id = event_type;
  if (game_state.plots != nullptr) {
    game_state.followers = game_state.plots->followers;
  }
  return run_script_for_object(state, object, manager, game_state, std::move(event),
                               std::move(area_objects));
}

}  // namespace dao::world
