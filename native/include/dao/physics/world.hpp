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

/// Body kinds the backends can create. ``compound`` is a rigid body built from
/// several primitive ``parts`` (each with a pose local to the body), e.g. a
/// creature assembled from the bone-attached capsules of its ``.phy``.
enum class BodyShape : std::uint8_t { box, sphere, capsule, mesh, compound };

/// Device-independent description of a walking character (a capsule swept
/// through the static world). The game's world is Z-up, so the character's up
/// vector is +Z and gravity pulls toward -Z.
struct CharacterDesc {
  double radius = 0.3;      ///< capsule radius (m)
  double height = 1.8;      ///< full capsule height including both caps (m)
  std::array<double, 3> position{0.0, 0.0, 0.0};
  double max_slope_angle = 45.0;  ///< steepest walkable slope, degrees
  double mass = 70.0;             ///< kg
};

/// A walking character. The null backend moves it kinematically; the Jolt
/// backend sweeps a capsule through the world's static geometry.
class Character {
 public:
  virtual ~Character() = default;

  /// Move horizontally along ``direction`` (unit length, in the world's XY
  /// plane) at ``speed`` metres per second for ``dt`` seconds under gravity.
  /// Returns the resulting position (the capsule centre).
  virtual std::array<double, 3> move(const std::array<double, 3>& direction,
                                     double speed, double dt) = 0;
  virtual std::array<double, 3> position() const = 0;
  /// Teleport the capsule (cutscene FinalPos placement); clears its velocity
  /// so the next move continues from the new location instead of snapping back.
  virtual void set_position(const std::array<double, 3>& position) = 0;
  virtual bool on_ground() const = 0;
  virtual std::string_view backend_name() const = 0;
};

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
  /// Convex corner radius of a box (and future convex hull). Jolt's default
  /// ``cDefaultConvexRadius`` is 0.05 m, the same number the game's `.opf`
  /// shapes carry as PhysX ``skinWidth`` (``0.050000001`` = float32 0.05), and
  /// a box face still reaches its half extent along the axes.
  double convex_radius = 0.05;
  std::vector<float> vertices;        ///< mesh: xyz float triples
  std::vector<std::uint32_t> triangles;  ///< mesh: index triples
  double density = 1000.0;            ///< dynamic convex bodies only (kg/m^3)
  double friction = 0.5;
  double restitution = 0.0;
  /// Parts of a ``compound`` body: primitive bodies (box/sphere/capsule) whose
  /// ``pose`` is local to this body. Each part carries its own density/friction.
  std::vector<BodyDesc> parts;
};

/// One world-space point returned by a ray cast.
struct RaycastHit {
  double distance = 0.0;              ///< metres along the unit direction
  std::array<double, 3> point{0.0, 0.0, 0.0};  ///< world position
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
  virtual std::unique_ptr<Character> add_character(const CharacterDesc& desc) = 0;
  virtual void step(double dt) = 0;
  virtual Pose body_pose(BodyId id) const = 0;
  virtual bool body_active(BodyId id) const = 0;
  virtual void set_gravity(const std::array<double, 3>& gravity) = 0;
  virtual std::array<double, 3> gravity() const = 0;
  virtual std::size_t body_count() const = 0;
  virtual std::string_view backend_name() const = 0;
  /// Cast a ray from ``origin`` along the unit ``direction`` up to
  /// ``max_distance``. Returns true and fills ``hit`` when any static or
  /// dynamic body is hit; used for hover occlusion and picking.
  virtual bool raycast(const std::array<double, 3>& origin,
                       const std::array<double, 3>& direction, double max_distance,
                       RaycastHit& hit) const = 0;
};

[[nodiscard]] std::unique_ptr<World> make_null_world();
[[nodiscard]] std::unique_ptr<World> make_jolt_world();

}  // namespace dao::physics
