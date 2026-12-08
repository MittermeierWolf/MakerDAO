#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/world/appearance.hpp"
#include "dao/world/body_parts.hpp"
#include "dao/world/cutscene.hpp"

namespace dao::world {

/// Why an actor slot did or did not resolve to geometry.
enum class BindingReason {
  role,           ///< runtime-party role (MASTER/PLAYER/HENCHMAN n/camera)
  scene,          ///< film-only slot (camera shot, VFX, marker)
  part_model,     ///< humanoid appearance assembled from parts
  bound,          ///< template -> appearance -> mesh
  needs_area,     ///< instance tag absent from every readable area
  no_mesh,        ///< appearance names a model with no mesh on disk
  unknown_appearance,
  protected_template,  ///< V2.2 payload
  no_template,
};

[[nodiscard]] std::string_view to_string(BindingReason reason) noexcept;

/// ``Tag -> TemplateResRef`` of the placed objects of the candidate areas.
using AreaTemplates = std::map<std::string, std::string>;

struct ActorBinding {
  std::string tag;
  std::optional<std::string> role;
  std::optional<std::string> target;
  std::string template_name;
  bool template_found = false;
  const Appearance* appearance = nullptr;
  std::vector<std::string> meshes;
  std::vector<Part> parts;  ///< humanoid assembly (equipment, head, nude slots)
  BindingReason reason = BindingReason::no_template;

  [[nodiscard]] bool bound() const noexcept {
    return appearance != nullptr && !meshes.empty();
  }
};

/// ``(role, target tag)`` for a slot tag; see ``classify_actor`` in Python.
[[nodiscard]] std::pair<std::optional<std::string>, std::optional<std::string>>
classify_actor(std::string_view tag);

[[nodiscard]] bool looks_like_object_tag(std::string_view tag);

[[nodiscard]] std::vector<ActorBinding> bind_actors(
    const CutScene& scene, const content::ResourceManager& manager,
    const AppearanceTable& appearances, const AreaTemplates& area_templates = {},
    VariationTables* variations = nullptr);

/// FNV-1a64 over the digest fields of every binding, in order.
[[nodiscard]] std::uint64_t binding_digest(const std::vector<ActorBinding>& bindings);

}  // namespace dao::world
