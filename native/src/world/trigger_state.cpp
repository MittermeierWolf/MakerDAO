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
#include "dao/world/area_templates.hpp"

namespace dao::world {
namespace {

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
    if (const auto* name_field = entry->find("Name");
        name_field != nullptr) {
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
  if (!object.template_resref.has_value() || object.template_resref->empty()) {
    throw TriggerStateError("trigger " + object.tag.value_or("<untagged>") +
                            " has no TemplateResRef");
  }
  const auto area_template = read_area_template_bytes(
      template_payload, std::filesystem::path(object.template_resref.value_or("") + ".utt"));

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

}  // namespace dao::world
