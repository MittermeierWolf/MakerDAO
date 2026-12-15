#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/physics/phy_scene.hpp"
#include "dao/physics/pose.hpp"
#include "dao/world/appearance.hpp"
#include "dao/world/area_objects.hpp"
#include "dao/world/body_parts.hpp"

namespace dao::world {

/// One collision primitive of a creature, in the creature's local (bind) space.
///
/// The `.phy` files of a creature's body parts carry the shapes under the
/// skeleton node they belong to: the shape pose (`6060`/`6061`) is relative to
/// that bone's bind pose, so the local pose here is
/// `bone_world_pose * shape_pose`. Capsule conventions in the data (measured
/// against the meshes, see phase 42.7): the long axis is the shape's local +Z,
/// the shape position is one cap centre, and `height` is the distance between
/// the two cap centres.
struct ActorPrimitive {
  std::string kind;  ///< "capsule", "box" or "sphere"
  physics::Pose pose = physics::kIdentityPose;
  double radius = 0.0;
  double height = 0.0;
  std::array<double, 3> dimensions{};
};

/// One placed creature with its `.phy` collision resolved.
struct ActorCollision {
  std::string tag;
  std::string template_resref;
  physics::Pose pose = physics::kIdentityPose;  ///< world placement, Z-up
  std::vector<ActorPrimitive> primitives;
  std::size_t meshes = 0;
  std::size_t missing_phy = 0;
};

struct ActorCollisionSummary {
  std::vector<ActorCollision> actors;
  std::size_t creatures = 0;
  std::size_t missing_templates = 0;
  std::size_t missing_phy = 0;
  std::size_t shapes = 0;
};

/// Resolve the collision primitives of every creature in ``area`` by reading
/// the `.phy` of its body-part meshes and placing each shape through its bone's
/// bind pose. Creatures whose template, appearance or meshes cannot be resolved
/// are skipped; the summary counts them.
[[nodiscard]] ActorCollisionSummary read_actor_collisions(
    const AreaObjects& area, const content::ResourceManager& manager,
    const AppearanceTable& appearances, VariationTables& variations);

}  // namespace dao::world
