#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "dao/physics/pose.hpp"

namespace dao::physics {

/// Raised when a physics backend cannot carry out an operation.
class WorldError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Body kinds the backends can create.
enum class BodyShape : std::uint8_t { box, sphere, capsule, mesh };

/// Device-independent description of one rigid body. The pose is a world-space
/// row-major 3x4 (3x3 rotation + translation) in the game's Z-up world, the
/// same convention the collision soup uses. ``half_extents`` are box
/// half-sizes, so callers must halve the game's full box dimensions; ``height``
/// for a capsule is the full height including both caps (PhysX 2.8 semantics).
struct BodyDesc {
  BodyShape shape = BodyShape::box;
  bool dynamic = false;
  Pose pose = kIdentityPose;
  std::array<double, 3> half_extents{};
  double radius = 0.0;
  double height = 0.0;
  std::vector<float> vertices;        ///< mesh: xyz float triples
  std::vector<std::uint32_t> triangles;  ///< mesh: index triples
  double density = 1000.0;            ///< dynamic convex bodies only (kg/m^3)
  double friction = 0.5;
  double restitution = 0.0;
};

/// Abstract physics world. Stage 2 ships two backends: a null backend (the
/// game keeps running on it) and a Jolt backend. Stage 3 feeds the area's
/// static geometry through ``add_body``.
class World {
 public:
  using BodyId = std::uint64_t;
  static constexpr BodyId kInvalid = 0;

  virtual ~World() = default;

  virtual BodyId add_body(const BodyDesc& desc) = 0;
  virtual void remove_body(BodyId id) = 0;
  virtual void step(double dt) = 0;
  virtual Pose body_pose(BodyId id) const = 0;
  virtual bool body_active(BodyId id) const = 0;
  virtual void set_gravity(const std::array<double, 3>& gravity) = 0;
  virtual std::array<double, 3> gravity() const = 0;
  virtual std::size_t body_count() const = 0;
  virtual std::string_view backend_name() const = 0;
};

[[nodiscard]] std::unique_ptr<World> make_null_world();
[[nodiscard]] std::unique_ptr<World> make_jolt_world();

}  // namespace dao::physics
