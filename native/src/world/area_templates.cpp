#include "dao/world/area_templates.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "dao/content/container.hpp"
#include "dao/hash/fnv1a.hpp"

namespace dao::world {
namespace {

using dao::gff3::Field3;
using dao::gff3::FieldType;
using dao::gff3::GFF3File;
using dao::gff3::LocString;
using dao::gff3::Struct3;
using dao::gff3::StructPtr;
using dao::gff3::Value;
using dao::hash::Fnv1a64;

[[nodiscard]] std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
    return static_cast<char>(std::tolower(character));
  });
  return value;
}

[[nodiscard]] std::optional<std::string> expected_type(std::string_view name) {
  const auto dot = name.find_last_of('.');
  if (dot == std::string_view::npos) {
    return std::nullopt;
  }
  const auto extension = lower_ascii(std::string(name.substr(dot)));
  if (extension == ".utc") {
    return "UTC";
  }
  if (extension == ".utp") {
    return "UTP";
  }
  if (extension == ".utt") {
    return "UTT";
  }
  if (extension == ".utm") {
    return "UTM";
  }
  return std::nullopt;
}

[[nodiscard]] const Field3* find_field(const Struct3& root, std::string_view label) {
  return root.find(label);
}

[[nodiscard]] std::optional<std::string> string_field(const Struct3& root, std::string_view label) {
  const auto* field = find_field(root, label);
  if (field == nullptr || (field->type != FieldType::string && field->type != FieldType::resref)) {
    return std::nullopt;
  }
  if (const auto* value = std::get_if<std::string>(&field->value.storage)) {
    return *value;
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<LocString> locstring_field(const Struct3& root,
                                                       std::string_view label) {
  const auto* field = find_field(root, label);
  if (field == nullptr || field->type != FieldType::locstring) {
    return std::nullopt;
  }
  if (const auto* value = std::get_if<LocString>(&field->value.storage)) {
    return *value;
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<std::int32_t> int_field(const Struct3& root, std::string_view label) {
  const auto* field = find_field(root, label);
  if (field == nullptr) {
    return std::nullopt;
  }
  if (const auto* value = std::get_if<std::int64_t>(&field->value.storage)) {
    return static_cast<std::int32_t>(*value);
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<double> number_field(const Struct3& root, std::string_view label) {
  const auto* field = find_field(root, label);
  if (field == nullptr) {
    return std::nullopt;
  }
  if (const auto* value = std::get_if<std::int64_t>(&field->value.storage)) {
    return static_cast<double>(*value);
  }
  if (const auto* value = std::get_if<double>(&field->value.storage)) {
    return *value;
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<std::pair<std::int32_t, std::int32_t>> creature_template_health(
    const Struct3& root) {
  std::map<std::int32_t, double> base;
  std::map<std::int32_t, double> modifier;
  std::map<std::int32_t, double> current;
  if (const auto* properties = find_field(root, "PropertyList"); properties != nullptr) {
    if (const auto* entries = std::get_if<std::vector<StructPtr>>(&properties->value.storage);
        entries != nullptr) {
      for (const auto& entry : *entries) {
        if (!entry) {
          continue;
        }
        const auto index = int_field(*entry, "Index");
        if (!index.has_value()) {
          continue;
        }
        if (const auto value = number_field(*entry, "Base"); value.has_value()) {
          base[*index] = *value;
        }
        if (const auto value = number_field(*entry, "Modifier"); value.has_value()) {
          modifier[*index] = *value;
        }
        if (const auto value = number_field(*entry, "Current"); value.has_value()) {
          current[*index] = *value;
        }
      }
    }
  }
  const double constitution =
      (base.contains(6) ? base[6] : 0.0) + (modifier.contains(6) ? modifier[6] : 0.0);
  const double derived = std::max(constitution - 10.0, 0.0) * 5.0;
  const double health_base = base.contains(7) ? base[7] : 1.0;
  const double health_modifier = modifier.contains(7) ? modifier[7] : 0.0;
  const double max_health = health_base + health_modifier + derived;
  const double health = current.contains(7) ? current[7] : max_health;
  return std::pair<std::int32_t, std::int32_t>{static_cast<std::int32_t>(std::lround(health)),
                                               static_cast<std::int32_t>(std::lround(max_health))};
}

void hash_struct(Fnv1a64& hasher, const Struct3& value, std::set<std::uint32_t>& active);

void hash_value(Fnv1a64& hasher, const Value& value, std::set<std::uint32_t>& active) {
  if (const auto* number = std::get_if<std::int64_t>(&value.storage)) {
    hasher.add("i");
    hasher.i64(*number);
  } else if (const auto* real = std::get_if<double>(&value.storage)) {
    hasher.add("d");
    hasher.f64(*real);
  } else if (const auto* text = std::get_if<std::string>(&value.storage)) {
    hasher.add("s");
    hasher.str(*text);
  } else if (const auto* loc = std::get_if<LocString>(&value.storage)) {
    hasher.add("l");
    hasher.u32(loc->total_size);
    hasher.u32(loc->string_ref);
    hasher.u32(static_cast<std::uint32_t>(loc->strings.size()));
    for (const auto& [language, content] : loc->strings) {
      hasher.u32(language);
      hasher.str(content);
    }
  } else if (const auto* raw = std::get_if<dao::gff3::VoidValue>(&value.storage)) {
    hasher.add("v");
    hasher.u32(raw->offset);
  } else if (const auto* child = std::get_if<StructPtr>(&value.storage)) {
    if (*child) {
      hash_struct(hasher, **child, active);
    }
  } else if (const auto* list = std::get_if<std::vector<StructPtr>>(&value.storage)) {
    hasher.add("L");
    hasher.u32(static_cast<std::uint32_t>(list->size()));
    for (const auto& entry : *list) {
      if (entry) {
        hash_struct(hasher, *entry, active);
      }
    }
  }
}

void hash_struct(Fnv1a64& hasher, const Struct3& value, std::set<std::uint32_t>& active) {
  if (active.contains(value.index)) {
    hasher.add("r");
    hasher.u32(value.index);
    return;
  }
  active.insert(value.index);
  hasher.add("t");
  hasher.u32(value.type_id);
  hasher.u32(value.index);
  hasher.u32(static_cast<std::uint32_t>(value.fields.size()));
  for (const auto& field : value.fields) {
    hasher.str(field.label);
    hasher.u32(static_cast<std::uint32_t>(field.type));
    hash_value(hasher, field.value, active);
  }
  active.erase(value.index);
}

}  // namespace

AreaTemplate read_area_template_bytes(std::span<const std::byte> data, std::filesystem::path source,
                                      std::string resource_name) {
  GFF3File document;
  try {
    document = dao::gff3::parse_gff3(data, resource_name.empty() ? source.string() : resource_name);
  } catch (const dao::gff3::GFF3Error& error) {
    throw AreaTemplateError(std::string("cannot read area template: ") + error.what());
  }

  auto expected = expected_type(resource_name);
  if (!expected) {
    expected = expected_type(source.filename().string());
  }
  if (!expected) {
    const auto& file_type = document.header.file_type;
    if (file_type == "UTC" || file_type == "UTP" || file_type == "UTT" || file_type == "UTM") {
      expected = file_type;
    }
  }
  if (!expected) {
    throw AreaTemplateError("unsupported area template type: " + document.header.file_type);
  }
  if (document.header.file_type != *expected) {
    throw AreaTemplateError("template type mismatch: expected " + *expected + ", got " +
                            document.header.file_type);
  }
  if (!document.root) {
    throw AreaTemplateError("area template has no top-level struct");
  }

  AreaTemplate result;
  result.source = std::move(source);
  result.resource_name = std::move(resource_name);
  result.file_type = document.header.file_type;
  result.version = document.header.version;
  result.struct_count = document.struct_count;
  result.root = std::move(document.root);
  result.template_resref = string_field(*result.root, "TemplateResRef");
  result.tag = string_field(*result.root, "Tag");
  result.loc_name = locstring_field(*result.root, "LocName");
  result.description = locstring_field(*result.root, "Description");
  result.conversation = string_field(*result.root, "Conversation");
  result.dialog_resref = string_field(*result.root, "DialogResRef");
  result.sound_set = string_field(*result.root, "SoundSet");
  result.event_script = string_field(*result.root, "EventScript");
  result.rank = int_field(*result.root, "Rank");
  result.group_id = int_field(*result.root, "GroupId");
  result.team_id = int_field(*result.root, "TeamId");
  if (result.file_type == "UTC") {
    if (const auto health = creature_template_health(*result.root); health.has_value()) {
      result.health = health->first;
      result.max_health = health->second;
    }
  }
  return result;
}

std::size_t apply_area_template_script_metadata(AreaObjects& area,
                                                content::ResourceManager& manager) {
  const auto bindings = resolve_area_object_templates(area, manager);
  std::size_t applied = 0;
  for (const auto& binding : bindings.bindings) {
    if (!binding.template_index.has_value() || binding.object_index >= area.objects.size() ||
        *binding.template_index >= bindings.templates.size()) {
      continue;
    }
    const auto& value = bindings.templates[*binding.template_index].value;
    auto& object = area.objects[binding.object_index];
    bool updated = false;
    const std::string conversation =
        value.dialog_resref.has_value() && !value.dialog_resref->empty()
            ? *value.dialog_resref
            : (value.conversation.has_value() ? *value.conversation : std::string());
    if (!conversation.empty()) {
      object.conversation = conversation;
      updated = true;
    }
    if (value.group_id.has_value()) {
      object.group = *value.group_id;
      updated = true;
    }
    if (value.team_id.has_value() && !object.team_id.has_value()) {
      object.team_id = *value.team_id;
      updated = true;
    }
    if (object.kind == "creature" && value.max_health.has_value()) {
      object.health = value.health.value_or(*value.max_health);
      object.max_health = *value.max_health;
      updated = true;
    }
    if (updated) {
      ++applied;
    }
  }
  return applied;
}

std::vector<TemplateReferenceResolution> resolve_template_references(
    content::ResourceManager& manager, const AreaTemplate& value) {
  struct Target {
    const char* field;
    const char* extension;
    const std::optional<std::string>* resref;
  };
  const Target targets[] = {
      {"conversation", ".dlg", &value.conversation},
      {"dialog_resref", ".dlg", &value.dialog_resref},
      {"event_script", ".ncs", &value.event_script},
  };

  std::vector<TemplateReferenceResolution> result;
  for (const auto& target : targets) {
    if (target.resref == nullptr || !target.resref->has_value()) {
      continue;
    }
    TemplateReferenceResolution reference;
    reference.field = target.field;
    reference.extension = target.extension;
    reference.resref = *target.resref;
    if (reference.resref->empty()) {
      reference.status = "missing_resref";
      result.push_back(std::move(reference));
      continue;
    }
    const auto resource_name = *reference.resref + target.extension;
    reference.resource_name = resource_name;
    const auto resolution = manager.resolve(resource_name);
    reference.ambiguous = resolution.ambiguous;
    reference.tied = resolution.tied;
    if (!resolution.winner) {
      reference.status = "not_found";
    } else {
      const auto& candidate = *resolution.winner;
      reference.resource_name = candidate.name;
      reference.container = candidate.container;
      reference.status =
          (candidate.version && *candidate.version == "V2.2") ? "protected_v22" : "resolved";
    }
    result.push_back(std::move(reference));
  }
  return result;
}

AreaTemplateBindings resolve_area_object_templates(const AreaObjects& area,
                                                   content::ResourceManager& manager) {
  struct CachedBinding {
    std::string status;
    std::optional<std::string> container;
    bool ambiguous = false;
    bool tied = false;
    std::optional<std::size_t> template_index;
  };

  const std::map<std::string, std::string> extensions = {
      {"creature", ".utc"}, {"placeable", ".utp"}, {"trigger", ".utt"}};
  std::map<std::string, CachedBinding> cache;
  AreaTemplateBindings result;
  result.bindings.reserve(area.objects.size());

  for (std::size_t index = 0; index < area.objects.size(); ++index) {
    const auto& object = area.objects[index];
    AreaObjectTemplateBinding binding;
    binding.object_index = index;
    binding.kind = object.kind;
    binding.template_resref = object.template_resref;

    const auto extension = extensions.find(object.kind);
    if (extension == extensions.end()) {
      binding.status = "unsupported_kind";
    } else if (!object.template_resref || object.template_resref->empty()) {
      binding.status = "missing_resref";
    } else {
      const auto resource_name = *object.template_resref + extension->second;
      binding.resource_name = resource_name;
      auto cached = cache.find(resource_name);
      if (cached == cache.end()) {
        CachedBinding value;
        const auto resolution = manager.resolve(resource_name);
        value.ambiguous = resolution.ambiguous;
        value.tied = resolution.tied;
        if (!resolution.winner) {
          value.status = "not_found";
        } else {
          const auto& candidate = *resolution.winner;
          value.container = candidate.container;
          if (candidate.version && *candidate.version == "V2.2") {
            value.status = "protected_v22";
          } else {
            try {
              const auto bytes =
                  content::read_entry_payload(manager.root() / candidate.container, candidate.name);
              auto template_value = read_area_template_bytes(bytes, {}, candidate.name);
              auto references = resolve_template_references(manager, template_value);
              value.status = "resolved";
              value.template_index = result.templates.size();
              result.templates.push_back(ResolvedAreaTemplate{
                  candidate.name,
                  candidate.container,
                  resolution.ambiguous,
                  resolution.tied,
                  std::move(template_value),
                  std::move(references),
              });
            } catch (const std::exception&) {
              value.status = "invalid";
            }
          }
        }
        cached = cache.emplace(resource_name, std::move(value)).first;
      }
      binding.status = cached->second.status;
      binding.container = cached->second.container;
      binding.ambiguous = cached->second.ambiguous;
      binding.tied = cached->second.tied;
      binding.template_index = cached->second.template_index;
    }

    ++result.counts[binding.status];
    result.bindings.push_back(std::move(binding));
  }
  return result;
}

std::uint64_t template_digest(const AreaTemplate& value) {
  Fnv1a64 hasher;
  hasher.str(value.file_type);
  hasher.str(value.version);
  hasher.u32(value.struct_count);
  std::set<std::uint32_t> active;
  hash_struct(hasher, *value.root, active);
  return hasher.value();
}

}  // namespace dao::world
