#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/physics/pose.hpp"
#include "dao/world/actor_collision.hpp"
#include "dao/world/area_objects.hpp"

namespace dao::world {

/// ``placeable_types.gda`` (GFF4): appearance id -> model base, e.g.
/// ``225`` -> ``PLC_LrgWdDrR_01_0``. Rows carry ``10005`` id, ``10006`` name,
/// ``10008`` model, ``10009`` anb.
struct PlaceableTable {
  std::map<std::uint32_t, std::string> models;
  /// 10009: the placeable's `.anb` animation (``PRB_door.anb`` / ``PRB_door_dbl.anb``
  /// for doors); used to tell interactable doors from static props.
  std::map<std::uint32_t, std::string> animations;
};

[[nodiscard]] PlaceableTable load_placeable_table(const content::ResourceManager& manager);

/// Model file name for a placeable type row: lower-case, variant ``_0`` added
/// only when the row omits the digit, ``.mmh`` appended.
[[nodiscard]] std::string placeable_mesh_name(const std::string& model_base);

/// One placed prop (an ARE ``placeable`` object) with its `.phy` collision
/// resolved. The primitives are in the prop's local (model) space; ``pose`` is
/// the ARE placement in the Z-up world. Primitive conventions are the `.phy`
/// ones shared with actors (capsule axis local +Z with position at one cap
/// centre and `height` between the caps; box `dimensions` are half extents).
struct PlaceableCollision {
  /// Index of the source row in ``AreaObjects::objects`` (stable across the
  /// viewer's per-object tables).
  std::size_t object_index = 0;
  std::string tag;
  std::string template_resref;
  std::uint32_t appearance = 0;
  std::string mesh;  ///< model stem, e.g. ``plc_tevbrazier1_0``
  physics::Pose pose = physics::kIdentityPose;  ///< world placement, Z-up
  std::vector<ActorPrimitive> primitives;
};

struct PlaceableCollisionSummary {
  std::vector<PlaceableCollision> placeables;
  std::size_t total = 0;
  std::size_t missing_templates = 0;
  std::size_t missing_models = 0;
  std::size_t missing_phy = 0;
  std::size_t shapes = 0;
};

/// Resolve the collision primitives of every placeable in ``area`` through its
/// ``.utp`` -> ``Appearance`` -> ``placeable_types.gda`` -> ``.mmh``/``.phy``.
[[nodiscard]] PlaceableCollisionSummary read_placeable_collisions(
    const AreaObjects& area, const content::ResourceManager& manager,
    const PlaceableTable& table);

}  // namespace dao::world
