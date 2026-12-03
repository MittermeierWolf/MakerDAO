#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/physics/phy_scene.hpp"
#include "dao/physics/pose.hpp"
#include "dao/world/room_layout.hpp"

namespace dao::world {

/// One world-space mesh of a placed ``.phy`` scene. Vertices are xyz float
/// triples and triangles index into them.
struct WorldMesh {
  std::vector<float> vertices;
  std::vector<std::uint32_t> triangles;
  std::uint32_t flags = 0;

  [[nodiscard]] std::size_t triangle_count() const noexcept { return triangles.size() / 3; }
  [[nodiscard]] std::size_t vertex_count() const noexcept { return vertices.size() / 3; }
};

/// A primitive shape placed in world space. The per-shape scalar is not a
/// geometric scale, so only rotation and translation are applied.
struct WorldPrimitive {
  std::string kind;
  physics::Pose pose = physics::kIdentityPose;
  std::optional<double> radius;
  std::optional<double> height;
  std::optional<std::array<double, 3>> dimensions;
};

/// One ``.phy`` scene placed through a room layout.
struct ModelCollision {
  std::string model;
  std::string entry;
  physics::Pose pose = physics::kIdentityPose;
  std::vector<WorldMesh> meshes;
  std::vector<WorldPrimitive> primitives;
  std::optional<std::array<double, 3>> bounds_min;
  std::optional<std::array<double, 3>> bounds_max;

  [[nodiscard]] std::size_t triangle_count() const noexcept;
  [[nodiscard]] std::size_t vertex_count() const noexcept;
};

class ModelCollisionError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// World pose of a model inside a room layout:
/// ``room * (T(model.position) * R(model.orientation) * S(model.scale))``.
[[nodiscard]] physics::Pose room_model_pose(const RoomLayout* room, const RoomModel& model);

/// Place every mesh and primitive of a ``.phy`` scene with ``pose``.
[[nodiscard]] ModelCollision place_scene(const physics::PhyScene& scene,
                                         const physics::Pose& pose);

/// Locate ``<model>.phy`` among the room layout container and its sibling
/// ``.rim`` files, case-insensitively and in the same order as the oracle.
[[nodiscard]] std::pair<std::filesystem::path, std::string> find_phy_container(
    const std::filesystem::path& rml_container, std::string_view model);

/// Read one model's collision and place it in world space.
[[nodiscard]] ModelCollision read_model_collision(
    const std::filesystem::path& rml_container, std::string_view rml_entry,
    std::string_view model,
    const std::optional<std::filesystem::path>& phy_container = std::nullopt,
    const std::optional<std::string>& phy_entry = std::nullopt);

}  // namespace dao::world
