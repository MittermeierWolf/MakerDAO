#include "dao/world/actor_collision.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "dao/gff3/gff3.hpp"
#include "dao/world/model.hpp"
#include "dao/world/skinning.hpp"

namespace dao::world {
namespace {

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

/// Mesh name with ``.mmh`` stripped and a trailing ``_<digits>`` variant removed
/// (``hf_arm_lgtd_2.mmh`` -> ``hf_arm_lgtd``), matching the viewer's rule that
/// the ``_0``/``_2``/``_3`` variants are one geometry.
[[nodiscard]] std::string mesh_base(std::string name) {
  const auto dot = name.rfind(".mmh");
  if (dot != std::string::npos && dot + 4 == name.size()) {
    name.resize(dot);
  }
  const auto underscore = name.rfind('_');
  if (underscore != std::string::npos && underscore + 1 < name.size()) {
    const bool digits = std::all_of(name.begin() + static_cast<std::ptrdiff_t>(underscore) + 1,
                                    name.end(),
                                    [](unsigned char c) { return std::isdigit(c) != 0; });
    if (digits) {
      name.resize(underscore);
    }
  }
  return name;
}

[[nodiscard]] physics::Pose shape_pose(const physics::PhyShape& shape) {
  return physics::pose_from(shape.position ? &*shape.position : nullptr,
                            shape.rotation ? &*shape.rotation : nullptr, 1.0);
}

}  // namespace

ActorCollisionSummary read_actor_collisions(const AreaObjects& area,
                                            const content::ResourceManager& manager,
                                            const AppearanceTable& appearances,
                                            VariationTables& variations) {
  ActorCollisionSummary summary;

  for (const auto& object : area.objects) {
    if (object.kind != "creature" || !object.template_resref) {
      continue;
    }
    ++summary.creatures;

    const auto template_resolution = manager.resolve(*object.template_resref + ".utc");
    if (template_resolution.missing()) {
      ++summary.missing_templates;
      continue;
    }
    gff3::GFF3File document;
    try {
      document = gff3::parse_gff3(manager.read_resolution(template_resolution),
                                  template_resolution.winner->name);
    } catch (const std::exception&) {
      ++summary.missing_templates;
      continue;
    }
    if (!document.root) {
      ++summary.missing_templates;
      continue;
    }
    const auto type_id = appearance_type(*document.root);
    const auto* appearance = type_id ? appearances.lookup(*type_id) : nullptr;
    if (appearance == nullptr) {
      ++summary.missing_templates;
      continue;
    }

    std::vector<std::string> meshes = appearance->mesh_names();
    if (appearance->model.empty()) {
      const auto parts = assemble_body(document, *appearance, gender_code(*document.root),
                                       manager, variations);
      meshes.clear();
      for (const auto& part : parts) {
        meshes.insert(meshes.end(), part.meshes.begin(), part.meshes.end());
      }
    }

    // Keep one entry per base geometry: the `_0/_2/_3` variants share the same
    // collision and would otherwise add the same capsules three times.
    std::set<std::string> seen_bases;
    ActorCollision actor;
    actor.tag = object.tag.value_or("");
    actor.template_resref = *object.template_resref;
    actor.pose = physics::pose_from(&object.position, &object.orientation, 1.0);

    for (const auto& mesh : meshes) {
      const auto base = mesh_base(mesh);
      if (!seen_bases.insert(base).second) {
        continue;
      }
      std::string stem = mesh;
      if (stem.size() >= 4 && stem.compare(stem.size() - 4, 4, ".mmh") == 0) {
        stem.resize(stem.size() - 4);
      }
      const auto mmh_resolution = manager.resolve(mesh);
      if (mmh_resolution.missing()) {
        continue;
      }
      const auto phy_resolution = manager.resolve(stem + ".phy");
      if (phy_resolution.missing()) {
        ++actor.missing_phy;
        continue;
      }

      try {
        // Skeleton bind pose of the part mesh, keyed by node name. The `.phy`
        // tree mirrors the model skeleton and its shapes hang from bone nodes.
        const auto skeleton =
            parse_skeleton(manager.read_resolution(mmh_resolution), mmh_resolution.winner->name);
        const auto node_worlds = node_world_poses(skeleton);
        std::map<std::string, physics::Pose> bone_poses;
        for (std::size_t index = 0; index < skeleton.nodes.size() && index < node_worlds.size();
             ++index) {
          bone_poses.emplace(skeleton.nodes[index].name, node_worlds[index]);
        }
        const auto scene = physics::parse_phy(manager.read_resolution(phy_resolution),
                                              phy_resolution.winner->name);
        ++actor.meshes;
        for (const auto& shape : scene.shapes) {
          if (shape.kind != physics::ShapeKind::capsule &&
              shape.kind != physics::ShapeKind::box &&
              shape.kind != physics::ShapeKind::sphere) {
            continue;
          }
          physics::Pose bone = physics::kIdentityPose;
          if (!shape.bone.empty()) {
            const auto found = bone_poses.find(shape.bone);
            if (found == bone_poses.end()) {
              continue;
            }
            bone = found->second;
          }
          ActorPrimitive primitive;
          primitive.kind = std::string(physics::to_string(shape.kind));
          primitive.pose = physics::compose(bone, shape_pose(shape));
          primitive.radius = shape.radius.value_or(0.0);
          primitive.height = shape.height.value_or(0.0);
          if (shape.dimensions) {
            primitive.dimensions = *shape.dimensions;
          }
          actor.primitives.push_back(std::move(primitive));
          ++summary.shapes;
        }
      } catch (const std::exception&) {
        ++actor.missing_phy;
        continue;
      }
    }

    summary.missing_phy += actor.missing_phy;
    if (!actor.primitives.empty()) {
      summary.actors.push_back(std::move(actor));
    }
  }
  return summary;
}

}  // namespace dao::world
