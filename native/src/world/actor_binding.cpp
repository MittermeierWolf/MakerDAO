#include "dao/world/actor_binding.hpp"

#include <algorithm>
#include <cctype>
#include <string>

#include "dao/gff3/gff3.hpp"

namespace dao::world {
namespace {

constexpr std::uint64_t kFnvOffset = 1469598103934665603ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

[[nodiscard]] std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
    return static_cast<char>(std::tolower(character));
  });
  return value;
}

[[nodiscard]] std::string trim(std::string_view text) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
    ++begin;
  }
  while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
    --end;
  }
  return std::string(text.substr(begin, end - begin));
}

void mix(std::uint64_t& digest, std::string_view text) {
  for (const unsigned char byte : text) {
    digest ^= byte;
    digest *= kFnvPrime;
  }
  digest ^= 0xFF;
  digest *= kFnvPrime;
}

constexpr std::string_view kRoleNames[] = {"MASTER", "OWNER", "PLAYER",
                                           "PRIMARY CAMERA", "CAMERA", "MASTER CAMERA"};

[[nodiscard]] bool is_role_name(std::string_view upper) {
  for (const auto name : kRoleNames) {
    if (upper == name) {
      return true;
    }
  }
  return false;
}

[[nodiscard]] std::optional<std::uint32_t> appearance_type(const gff3::Struct3& root) {
  const auto* data = root.find("Appearance Data");
  if (data == nullptr) {
    return std::nullopt;
  }
  const auto* structure = std::get_if<gff3::StructPtr>(&data->value.storage);
  if (structure == nullptr || !*structure) {
    return std::nullopt;
  }
  const auto* entry = (*structure)->find("Appearance_Type");
  if (entry == nullptr) {
    return std::nullopt;
  }
  const auto* number = std::get_if<std::int64_t>(&entry->value.storage);
  if (number == nullptr) {
    return std::nullopt;
  }
  return static_cast<std::uint32_t>(*number);
}

}  // namespace

std::string_view to_string(BindingReason reason) noexcept {
  switch (reason) {
    case BindingReason::role:
      return "role";
    case BindingReason::scene:
      return "scene";
    case BindingReason::part_model:
      return "part-model";
    case BindingReason::bound:
      return "bound";
    case BindingReason::needs_area:
      return "needs-area";
    case BindingReason::no_mesh:
      return "no-mesh";
    case BindingReason::unknown_appearance:
      return "unknown-appearance";
    case BindingReason::protected_template:
      return "protected-template";
    case BindingReason::no_template:
      return "no-template";
  }
  return "unknown";
}

bool looks_like_object_tag(std::string_view tag) {
  if (tag.size() < 6) {
    return false;
  }
  for (std::size_t index = 0; index < 3; ++index) {
    if (std::islower(static_cast<unsigned char>(tag[index])) == 0) {
      return false;
    }
  }
  std::size_t digits = 0;
  std::size_t cursor = 3;
  while (cursor < tag.size() && std::isdigit(static_cast<unsigned char>(tag[cursor])) != 0) {
    ++digits;
    ++cursor;
  }
  if (digits < 2 || digits > 3) {
    return false;
  }
  if (cursor >= tag.size()) {
    return false;
  }
  const unsigned char next = static_cast<unsigned char>(tag[cursor]);
  return std::islower(next) != 0 || std::isdigit(next) != 0 || next == '_';
}

std::pair<std::optional<std::string>, std::optional<std::string>> classify_actor(
    std::string_view tag) {
  const auto stripped = trim(tag);
  const auto colon = stripped.find(':');
  if (colon != std::string::npos) {
    auto role_text = trim(std::string_view(stripped).substr(0, colon));
    auto target_text = trim(std::string_view(stripped).substr(colon + 1));
    std::transform(role_text.begin(), role_text.end(), role_text.begin(),
                   [](unsigned char character) {
                     return static_cast<char>(std::toupper(character));
                   });
    return {role_text.empty() ? std::nullopt : std::optional<std::string>(role_text),
            target_text.empty() ? std::nullopt : std::optional<std::string>(target_text)};
  }
  const auto upper = lower_ascii(stripped);
  std::string upper_name = upper;
  std::transform(upper_name.begin(), upper_name.end(), upper_name.begin(),
                 [](unsigned char character) {
                   return static_cast<char>(std::toupper(character));
                 });
  if (is_role_name(upper_name)) {
    return {upper_name, std::nullopt};
  }
  if (upper_name.rfind("HENCHMAN", 0) == 0) {
    const auto digits = trim(std::string_view(upper_name).substr(8));
    if (!digits.empty() &&
        std::all_of(digits.begin(), digits.end(), [](unsigned char character) {
          return std::isdigit(character) != 0;
        })) {
      return {upper_name, std::nullopt};
    }
  }
  for (const auto prefix : {"HENCH", "PARTY", "STORAGE", "SUMMON"}) {
    if (upper_name == prefix) {
      return {upper_name, std::nullopt};
    }
  }
  return {std::nullopt, stripped.empty() ? std::nullopt : std::optional<std::string>(stripped)};
}

std::vector<ActorBinding> bind_actors(const CutScene& scene,
                                      const content::ResourceManager& manager,
                                      const AppearanceTable& appearances,
                                      const AreaTemplates& area_templates,
                                      VariationTables* variations) {
  std::vector<ActorBinding> bindings;
  bindings.reserve(scene.actors.size());
  for (const auto& actor : scene.actors) {
    ActorBinding binding;
    binding.tag = actor.tag;
    auto [role, target] = classify_actor(actor.tag);
    binding.role = role;
    binding.target = target;

    if (role && !target) {
      binding.template_name = actor.template_name;
      binding.reason = BindingReason::role;
      bindings.push_back(std::move(binding));
      continue;
    }

    std::string name = target.value_or(actor.template_name);
    if (name.empty() || name == "tools_null") {
      binding.template_name = name;
      binding.reason = BindingReason::no_template;
      bindings.push_back(std::move(binding));
      continue;
    }
    binding.template_name = name;

    auto utc_name = lower_ascii(name);
    if (utc_name.size() < 4 || utc_name.substr(utc_name.size() - 4) != ".utc") {
      utc_name += ".utc";
    }
    auto resolution = manager.resolve_variant(utc_name);
    if (!resolution.winner && !area_templates.empty() && target) {
      const auto found = area_templates.find(lower_ascii(*target));
      if (found != area_templates.end()) {
        name = found->second;
        binding.template_name = name;
        utc_name = lower_ascii(name);
        if (utc_name.size() < 4 || utc_name.substr(utc_name.size() - 4) != ".utc") {
          utc_name += ".utc";
        }
        resolution = manager.resolve_variant(utc_name);
      }
    }
    if (!resolution.winner) {
      const bool object_like = target && looks_like_object_tag(lower_ascii(*target));
      binding.reason = object_like ? BindingReason::needs_area : BindingReason::scene;
      bindings.push_back(std::move(binding));
      continue;
    }
    binding.template_found = true;

    gff3::GFF3File document;
    try {
      document = gff3::parse_gff3(manager.read_resolution(resolution), resolution.winner->name);
    } catch (const std::exception&) {
      binding.reason = BindingReason::protected_template;
      bindings.push_back(std::move(binding));
      continue;
    }

    const auto type_id = document.root ? appearance_type(*document.root) : std::nullopt;
    const Appearance* appearance = type_id ? appearances.lookup(*type_id) : nullptr;
    if (appearance == nullptr) {
      binding.reason = BindingReason::unknown_appearance;
      bindings.push_back(std::move(binding));
      continue;
    }
    binding.appearance = appearance;
    if (appearance->model.empty()) {
      binding.reason = BindingReason::part_model;
      if (variations != nullptr && document.root) {
        binding.parts = assemble_body(document, *appearance, gender_code(*document.root),
                                      manager, *variations);
      }
      bindings.push_back(std::move(binding));
      continue;
    }

    for (const auto& mesh_name : appearance->mesh_names()) {
      const auto mesh = manager.resolve_variant(mesh_name, std::nullopt, "low");
      if (mesh.winner) {
        binding.meshes.push_back(mesh.winner->name);
      }
    }
    binding.reason = binding.meshes.empty() ? BindingReason::no_mesh : BindingReason::bound;
    bindings.push_back(std::move(binding));
  }
  return bindings;
}

std::uint64_t binding_digest(const std::vector<ActorBinding>& bindings) {
  std::uint64_t digest = kFnvOffset;
  for (const auto& binding : bindings) {
    mix(digest, binding.tag);
    mix(digest, to_string(binding.reason));
    mix(digest, binding.appearance ? binding.appearance->model : std::string());
    mix(digest, std::to_string(binding.meshes.size()));
    for (const auto& mesh : binding.meshes) {
      mix(digest, lower_ascii(mesh));
    }
    mix(digest, std::to_string(binding.parts.size()));
    for (const auto& part : binding.parts) {
      mix(digest, part.item);
      mix(digest, part.table);
      mix(digest, part.variation.slot);
      mix(digest, part.variation.code);
      mix(digest, part.variation.suffix);
      mix(digest, std::to_string(part.meshes.size()));
      for (const auto& mesh : part.meshes) {
        mix(digest, lower_ascii(mesh));
      }
    }
  }
  return digest;
}

}  // namespace dao::world
