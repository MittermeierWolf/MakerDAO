#pragma once
// collision viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/scene.hpp"
#include "viewer/look_at.hpp"
#include "viewer/material.hpp"
#include "viewer/camera.hpp"
#include "viewer/room.hpp"

namespace dao::viewer {
using PhySceneCache = std::map<std::string, std::optional<dao::physics::PhyScene>>;
struct CollisionSoup;
void set_collision_soup(const CollisionSoup* soup);

/// World-space collision triangles, assembled from the ``.phy`` of the placed
/// models (the level shell's own ``.phy`` payloads carry no shapes).
struct CollisionSoup {
  std::vector<float> vertices;
  std::vector<std::uint32_t> triangles;
  /// ARL EnvRoomID of the room model each triangle belongs to (-1 for the
  /// environment's static opf scene), matching the physics actor room ids the
  /// engine reads back in ``IAreaLayout::RoomAt``.
  std::vector<int> triangle_room;
  std::size_t models = 0;
  std::size_t shapes = 0;
  std::size_t static_scenes = 0;

  /// Room id of the highest surface under ``(x, y)`` within the raycast window
  /// ``[z, z + 2]`` (``IAreaLayout::RoomAt`` casts down from ``z + 2`` with
  /// direction -Z and takes the first collision with a room id).
  [[nodiscard]] int room_at(double x, double y, double z) const {
    const double ceiling = z + 2.0;
    int best_room = -1;
    double best_height = -std::numeric_limits<double>::infinity();
    for (std::size_t index = 0; index + 2 < triangles.size(); index += 3) {
      const std::uint32_t ia = triangles[index] * 3;
      const std::uint32_t ib = triangles[index + 1] * 3;
      const std::uint32_t ic = triangles[index + 2] * 3;
      if (ic + 2 >= vertices.size()) {
        continue;
      }
      const double ax = vertices[ia], ay = vertices[ia + 1], az = vertices[ia + 2];
      const double bx = vertices[ib], by = vertices[ib + 1], bz = vertices[ib + 2];
      const double cx = vertices[ic], cy = vertices[ic + 1], cz = vertices[ic + 2];
      const double determinant = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy);
      if (determinant > -1e-9 && determinant < 1e-9) {
        continue;
      }
      const double wa = ((by - cy) * (x - cx) + (cx - bx) * (y - cy)) / determinant;
      const double wb = ((cy - ay) * (x - cx) + (ax - cx) * (y - cy)) / determinant;
      const double wc = 1.0 - wa - wb;
      if (wa < -1e-6 || wb < -1e-6 || wc < -1e-6) {
        continue;
      }
      const double height = wa * az + wb * bz + wc * cz;
      if (height > ceiling) {
        continue;
      }
      const int room = (index / 3) < triangle_room.size() ? triangle_room[index / 3] : -1;
      if (room < 0) {
        continue;
      }
      if (height > best_height) {
        best_height = height;
        best_room = room;
      }
    }
    return best_room;
  }

  /// Highest triangle surface under ``(x, y)``; nothing above ``ceiling`` counts.
  [[nodiscard]] std::optional<float> height_at(double x, double y,
                                               std::optional<double> ceiling = std::nullopt) const {
    std::optional<float> best;
    for (std::size_t index = 0; index + 2 < triangles.size(); index += 3) {
      const std::uint32_t ia = triangles[index] * 3;
      const std::uint32_t ib = triangles[index + 1] * 3;
      const std::uint32_t ic = triangles[index + 2] * 3;
      if (ic + 2 >= vertices.size()) {
        continue;
      }
      const double ax = vertices[ia], ay = vertices[ia + 1], az = vertices[ia + 2];
      const double bx = vertices[ib], by = vertices[ib + 1], bz = vertices[ib + 2];
      const double cx = vertices[ic], cy = vertices[ic + 1], cz = vertices[ic + 2];
      // Barycentric containment in the XY plane; vertical triangles support nothing.
      const double determinant = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy);
      if (determinant > -1e-9 && determinant < 1e-9) {
        continue;
      }
      const double wa = ((by - cy) * (x - cx) + (cx - bx) * (y - cy)) / determinant;
      const double wb = ((cy - ay) * (x - cx) + (ax - cx) * (y - cy)) / determinant;
      const double wc = 1.0 - wa - wb;
      if (wa < -1e-6 || wb < -1e-6 || wc < -1e-6) {
        continue;
      }
      const double z = wa * az + wb * bz + wc * cz;
      if (ceiling && z > *ceiling) {
        continue;
      }
      if (!best || z > *best) {
        best = static_cast<float>(z);
      }
    }
    return best;
  }
};


int collision_room_at(double x, double y, double z);

/// Add the environment's static PhysX scene (``<env>.opf``) to the soup.
void append_opf_soup(CollisionSoup& soup, const ResourceManager& manager,
                     const std::string& env);

/// A vertical drop larger than this in the walk test means the capsule left the
/// floor (a hole in the collision), so the walk stops there.
inline constexpr double kWalkFallLimit = 0.45;

/// Description of the shell's walking capsule: 1.8 m tall, 0.3 m radius, feet at
/// ``position`` (the same capsule `dao-physics-walk` spawns).
[[nodiscard]] dao::physics::CharacterDesc walk_character_desc(
    const std::array<double, 3>& feet);

/// The shell's walking body: a `CharacterVirtual` capsule swept through the
/// area's static collision (the same Jolt world `dao-physics-walk` builds). It
/// replaces the old height-probe gate: the capsule itself stops at walls,
/// follows ramps and sticks to the floor.
struct WalkBody {
  std::unique_ptr<dao::physics::World> world;
  std::unique_ptr<dao::physics::Character> character;
  bool collisions = false;  ///< false on the null backend (nav-only fallback)

  [[nodiscard]] bool ready() const noexcept { return character != nullptr; }

  /// Current feet position.
  [[nodiscard]] std::array<double, 3> position() const { return character->position(); }

  /// Let gravity settle the capsule onto whatever is under it.
  void settle(int steps = 60) {
    for (int index = 0; index < steps; ++index) {
      character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
    }
  }
};

/// Build the walking body over ``area_env``'s static collision. Falls back to the
/// null backend (a kinematic capsule, nav only) when the environment cannot be
/// loaded, so the shell still runs without physics.
[[nodiscard]] WalkBody build_walk_body(const ResourceManager& manager,
                                       const dao::world::AreaObjects& area,
                                       const std::string& area_env,
                                       const std::array<double, 3>& feet,
                                       const std::set<std::size_t>* skip_placeables = nullptr);

/// Add one placed model's static collision meshes to the soup.
void append_phy_soup(CollisionSoup& soup, const ResourceManager& manager,
                     const std::string& model_file, const Pose& world,
                     int room_id = -1, PhySceneCache* cache = nullptr);

}  // namespace dao::viewer
