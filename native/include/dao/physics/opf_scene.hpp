#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/physics/pose.hpp"
#include "dao/xml/xml.hpp"

namespace dao::physics {

/// Shape kinds described by a PhysX NxuStream2 ``.opf`` scene.
enum class OpfShapeKind : std::uint8_t {
  triangle_mesh,
  capsule,
  box,
  sphere,
  convex_mesh,
  height_field,
  plane,
};

[[nodiscard]] std::string_view to_string(OpfShapeKind kind) noexcept;

struct PhysicsMesh {
  std::string mesh_id;
  std::size_t vertices = 0;
  std::size_t triangles = 0;
  std::optional<std::array<double, 3>> bounds_min;
  std::optional<std::array<double, 3>> bounds_max;
};

struct PhysicsShape {
  OpfShapeKind kind = OpfShapeKind::triangle_mesh;
  std::string mesh_data;
  std::optional<std::vector<double>> local_pose;
  std::optional<std::int64_t> group;
  std::optional<double> radius;
  std::optional<double> height;
  std::optional<std::vector<double>> dimensions;
  /// PhysX 2.8 shape skin (``<skinWidth>``). Every shipped `.opf` inspected
  /// carries 0.050000001 (float32 0.05), equal to Jolt's default convex radius.
  std::optional<double> skin_width;
  std::string name;
};

struct PhysicsActor {
  std::string actor_id;
  std::string name;
  bool has_body = false;
  std::optional<std::vector<double>> global_pose;
  std::vector<PhysicsShape> shapes;
};

/// Descriptive view of one ``.opf`` scene (``physics_scene.py``).
struct PhysicsScene {
  std::string path;
  std::string collection_id;
  std::string sdk_version;
  std::string nxu_version;
  std::vector<PhysicsMesh> meshes;
  std::vector<PhysicsActor> actors;
};

/// A triangle mesh decoded from ``NxTriangleMeshDesc``.
struct MeshGeometry {
  std::string mesh_id;
  std::vector<float> points;
  std::vector<std::int32_t> triangles;

  [[nodiscard]] std::size_t triangle_count() const noexcept { return triangles.size() / 3; }
};

struct MeshInstance {
  std::string mesh_id;
  Pose pose = kIdentityPose;
  std::optional<std::int64_t> group;
};

struct CollisionPrimitive {
  OpfShapeKind kind = OpfShapeKind::box;
  std::string actor;
  std::optional<std::int64_t> group;
  Pose pose = kIdentityPose;
  std::optional<double> radius;
  std::optional<double> height;
  std::optional<std::array<double, 3>> dimensions;
  std::optional<double> skin_width;
};

struct ActorCollision {
  std::string actor_id;
  std::string name;
  Pose pose = kIdentityPose;
  std::vector<MeshInstance> meshes;
  std::vector<CollisionPrimitive> primitives;
};

/// A ``.opf`` scene converted to world-space collision (``collision_scene.py``).
struct CollisionScene {
  std::string path;
  std::map<std::string, MeshGeometry> meshes;
  std::vector<ActorCollision> actors;

  [[nodiscard]] std::size_t mesh_instances() const noexcept;
  [[nodiscard]] std::size_t instance_triangles() const noexcept;
};

struct TriangleSoup {
  std::vector<float> vertices;
  std::vector<std::int32_t> triangles;
  std::vector<std::int32_t> groups;
  std::optional<std::array<double, 3>> bounds_min;
  std::optional<std::array<double, 3>> bounds_max;

  [[nodiscard]] std::size_t triangle_count() const noexcept { return triangles.size() / 3; }
};

inline constexpr std::size_t kDefaultMaxTriangles = 4'000'000;

class OpfSceneError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Validate the two-word ``.opf`` header and parse the ``<NXUSTREAM2>`` XML
/// document. The binary cooked block after the closing tag is never parsed.
[[nodiscard]] xml::Node parse_opf_document(std::span<const std::byte> data);

[[nodiscard]] PhysicsScene parse_physics_scene(std::span<const std::byte> data,
                                               std::string source = {});
[[nodiscard]] PhysicsScene read_physics_scene(const std::filesystem::path& path);

[[nodiscard]] CollisionScene parse_collision_scene(
    std::span<const std::byte> data, std::string source = {},
    std::size_t max_triangles = kDefaultMaxTriangles);
[[nodiscard]] CollisionScene read_collision_scene(
    const std::filesystem::path& path,
    std::size_t max_triangles = kDefaultMaxTriangles);

[[nodiscard]] TriangleSoup build_triangle_soup(
    const CollisionScene& scene, std::size_t max_triangles = kDefaultMaxTriangles);

}  // namespace dao::physics
