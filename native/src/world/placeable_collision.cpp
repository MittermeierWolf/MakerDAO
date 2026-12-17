#include "dao/world/placeable_collision.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/gff3/gff3.hpp"
#include "dao/gff4/gff4.hpp"
#include "dao/world/model.hpp"
#include "dao/world/skinning.hpp"

namespace dao::world {
namespace {

[[nodiscard]] std::optional<std::uint32_t> placeable_appearance(const gff3::Struct3& root) {
  const auto* field = root.find("Appearance");
  if (field == nullptr) {
    return std::nullopt;
  }
  const auto* number = std::get_if<std::int64_t>(&field->value.storage);
  if (number == nullptr) {
    return std::nullopt;
  }
  return static_cast<std::uint32_t>(*number);
}

[[nodiscard]] physics::Pose shape_pose(const physics::PhyShape& shape) {
  return physics::pose_from(shape.position ? &*shape.position : nullptr,
                            shape.rotation ? &*shape.rotation : nullptr, 1.0);
}

}  // namespace

PlaceableTable load_placeable_table(const content::ResourceManager& manager) {
  PlaceableTable table;
  const auto resolution = manager.resolve("placeable_types.gda");
  if (resolution.missing()) {
    return table;
  }
  gff4::GFF4File document;
  try {
    document = gff4::parse_gff4(manager.read_resolution(resolution), "placeable_types.gda");
  } catch (const std::exception&) {
    return table;
  }
  if (!document.top_level) {
    return table;
  }
  const auto* rows = document.top_level->get(10003);
  if (rows == nullptr || rows->value.kind != gff4::ValueKind::list) {
    return table;
  }
  for (const auto& entry : rows->value.list) {
    if (entry.kind != gff4::ValueKind::struct_value || !entry.structure) {
      continue;
    }
    const auto* id_field = entry.structure->get(10005);
    const auto* model_field = entry.structure->get(10008);
    if (id_field == nullptr || model_field == nullptr) {
      continue;
    }
    std::string model = model_field->value.text;
    while (!model.empty() && (model.back() == '\0' || model.back() == ' ')) {
      model.pop_back();
    }
    if (model.empty()) {
      continue;
    }
    const auto id = static_cast<std::uint32_t>(id_field->value.integer);
    table.models[id] = std::move(model);
    if (const auto* animation_field = entry.structure->get(10009)) {
      std::string animation = animation_field->value.text;
      while (!animation.empty() && (animation.back() == '\0' || animation.back() == ' ')) {
        animation.pop_back();
      }
      table.animations[id] = std::move(animation);
    }
  }
  return table;
}

std::string placeable_mesh_name(const std::string& model_base) {
  std::string name = model_base;
  std::transform(name.begin(), name.end(), name.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  if (name.empty()) {
    return name;
  }
  // ``10008`` already carries the variant suffix (``PLC_..._0``); only add one
  // when the row omits the trailing digit.
  if (name.back() < '0' || name.back() > '9') {
    name += "_0";
  }
  name += ".mmh";
  return name;
}

PlaceableCollisionSummary read_placeable_collisions(const AreaObjects& area,
                                                    const content::ResourceManager& manager,
                                                    const PlaceableTable& table) {
  PlaceableCollisionSummary summary;

  std::size_t object_index = 0;
  for (const auto& object : area.objects) {
    const std::size_t current_object_index = object_index++;
    if (object.kind != "placeable") {
      continue;
    }
    ++summary.total;
    if (!object.template_resref) {
      ++summary.missing_templates;
      continue;
    }
    const auto template_resolution = manager.resolve(*object.template_resref + ".utp");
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
    const auto appearance = placeable_appearance(*document.root);
    if (!appearance) {
      ++summary.missing_templates;
      continue;
    }
    const auto found = table.models.find(*appearance);
    if (found == table.models.end()) {
      ++summary.missing_models;
      continue;
    }
    const auto mesh = placeable_mesh_name(found->second);
    const auto mmh_resolution = manager.resolve(mesh);
    if (mmh_resolution.missing()) {
      ++summary.missing_models;
      continue;
    }
    std::string stem = mesh;
    if (stem.size() >= 4 && stem.compare(stem.size() - 4, 4, ".mmh") == 0) {
      stem.resize(stem.size() - 4);
    }
    const auto phy_resolution = manager.resolve(stem + ".phy");
    if (phy_resolution.missing()) {
      ++summary.missing_phy;
      continue;
    }

    try {
      // The prop's `.phy` mirrors the model skeleton the same way an actor's
      // body part does; its shapes hang from bone nodes (``GOB`` for props).
      const auto skeleton =
          parse_skeleton(manager.read_resolution(mmh_resolution), mmh_resolution.winner->name);
      const auto node_worlds = node_world_poses(skeleton);
      std::map<std::string, physics::Pose> bone_poses;
      for (std::size_t index = 0; index < skeleton.nodes.size() && index < node_worlds.size();
           ++index) {
        bone_poses.emplace(skeleton.nodes[index].name, node_worlds[index]);
      }
      const auto scene =
          physics::parse_phy(manager.read_resolution(phy_resolution), phy_resolution.winner->name);
      PlaceableCollision placeable;
      placeable.object_index = current_object_index;
      placeable.tag = object.tag.value_or("");
      placeable.template_resref = *object.template_resref;
      placeable.appearance = *appearance;
      placeable.mesh = stem;
      placeable.pose = physics::pose_from(&object.position, &object.orientation, 1.0);
      for (const auto& shape : scene.shapes) {
        if (shape.kind != physics::ShapeKind::capsule &&
            shape.kind != physics::ShapeKind::box &&
            shape.kind != physics::ShapeKind::sphere) {
          continue;
        }
        physics::Pose bone = physics::kIdentityPose;
        if (!shape.bone.empty()) {
          const auto bone_found = bone_poses.find(shape.bone);
          if (bone_found == bone_poses.end()) {
            continue;
          }
          bone = bone_found->second;
        }
        ActorPrimitive primitive;
        primitive.kind = std::string(physics::to_string(shape.kind));
        primitive.pose = physics::compose(bone, shape_pose(shape));
        primitive.radius = shape.radius.value_or(0.0);
        primitive.height = shape.height.value_or(0.0);
        if (shape.dimensions) {
          primitive.dimensions = *shape.dimensions;
        }
        placeable.primitives.push_back(std::move(primitive));
        ++summary.shapes;
      }
      if (!placeable.primitives.empty()) {
        summary.placeables.push_back(std::move(placeable));
      }
    } catch (const std::exception&) {
      ++summary.missing_phy;
      continue;
    }
  }
  return summary;
}

}  // namespace dao::world
