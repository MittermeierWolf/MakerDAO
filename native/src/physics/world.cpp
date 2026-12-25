#include "dao/physics/world.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>

// The Jolt headers must be included after Jolt.h.
#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/PhysicsSystem.h>

namespace dao::physics {
namespace {

using Pose = dao::physics::Pose;

[[nodiscard]] std::array<double, 3> pose_translation(const Pose& pose) {
  return {pose[9], pose[10], pose[11]};
}

// --- Null backend --------------------------------------------------------

/// A character that ignores the world: it moves kinematically and is always
/// considered grounded.
class NullCharacter final : public Character {
 public:
  explicit NullCharacter(std::array<double, 3> position) : position_(position) {}
  std::array<double, 3> move(const std::array<double, 3>& direction, double speed,
                             double dt) override {
    position_[0] += direction[0] * speed * dt;
    position_[1] += direction[1] * speed * dt;
    position_[2] += direction[2] * speed * dt;
    return position_;
  }
  std::array<double, 3> position() const override { return position_; }
  void set_position(const std::array<double, 3>& position) override { position_ = position; }
  bool on_ground() const override { return true; }
  std::string_view backend_name() const override { return "null"; }

 private:
  std::array<double, 3> position_;
};

class NullWorld final : public World {
 public:
  BodyId add_body(const BodyDesc& desc) override {
    const BodyId id = ++next_;
    poses_.emplace(id, desc.pose);
    return id;
  }
  void remove_body(BodyId id) override { poses_.erase(id); }
  std::unique_ptr<Character> add_character(const CharacterDesc& desc) override {
    return std::make_unique<NullCharacter>(desc.position);
  }
  void step(double) override {}
  Pose body_pose(BodyId id) const override {
    const auto found = poses_.find(id);
    if (found == poses_.end()) {
      return kIdentityPose;
    }
    return found->second;
  }
  bool body_active(BodyId) const override { return false; }
  void set_gravity(const std::array<double, 3>& gravity) override { gravity_ = gravity; }
  std::array<double, 3> gravity() const override { return gravity_; }
  std::size_t body_count() const override { return poses_.size(); }
  std::string_view backend_name() const override { return "null"; }
  bool raycast(const std::array<double, 3>&, const std::array<double, 3>&, double,
               RaycastHit&) const override {
    return false;
  }

 private:
  BodyId next_ = 0;
  std::unordered_map<BodyId, Pose> poses_;
  std::array<double, 3> gravity_{0.0, 0.0, -9.81};
};

// --- Jolt backend --------------------------------------------------------

// Register Jolt's global state (allocator, factory, types) exactly once per
// process. The factory is intentionally never destroyed: it lives for the
// whole runtime, which is the common integration pattern.
void ensure_jolt_registered() {
  static std::once_flag once;
  std::call_once(once, [] {
    JPH::RegisterDefaultAllocator();
    JPH::Factory::sInstance = new JPH::Factory();
    JPH::RegisterTypes();
  });
}

namespace layers {
constexpr JPH::ObjectLayer kNonMoving = 0;
constexpr JPH::ObjectLayer kMoving = 1;
constexpr JPH::ObjectLayer kNumLayers = 2;
}  // namespace layers

class ObjectLayerPairFilterImpl final : public JPH::ObjectLayerPairFilter {
 public:
  bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
    // Static collides only with moving; moving collides with everything.
    return a != layers::kNonMoving || b != layers::kNonMoving;
  }
};

class BroadPhaseLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface {
 public:
  BroadPhaseLayerInterfaceImpl() {
    mapping_[layers::kNonMoving] = JPH::BroadPhaseLayer(0);
    mapping_[layers::kMoving] = JPH::BroadPhaseLayer(1);
  }
  unsigned int GetNumBroadPhaseLayers() const override { return 2; }
  JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
    JPH_ASSERT(layer < layers::kNumLayers);
    return mapping_[layer];
  }

 private:
  JPH::BroadPhaseLayer mapping_[layers::kNumLayers];
};

class ObjectVsBroadPhaseLayerFilterImpl final
    : public JPH::ObjectVsBroadPhaseLayerFilter {
 public:
  bool ShouldCollide(JPH::ObjectLayer object_layer,
                     JPH::BroadPhaseLayer broad_phase_layer) const override {
    return object_layer != layers::kNonMoving || broad_phase_layer != JPH::BroadPhaseLayer(0);
  }
};

[[nodiscard]] JPH::Vec3 to_vec3(const std::array<double, 3>& value) {
  return JPH::Vec3(static_cast<float>(value[0]), static_cast<float>(value[1]),
                   static_cast<float>(value[2]));
}

/// Heap-allocate the shape settings of one primitive body. The caller owns the
/// returned settings through a Jolt ``Ref``.
[[nodiscard]] JPH::ShapeSettings* new_primitive_settings(const BodyDesc& desc) {
  const float density = static_cast<float>(desc.density);
  switch (desc.shape) {
    case BodyShape::box: {
      auto* settings = new JPH::BoxShapeSettings(to_vec3(desc.half_extents),
                                                 static_cast<float>(desc.convex_radius));
      settings->SetDensity(density);
      return settings;
    }
    case BodyShape::sphere: {
      auto* settings = new JPH::SphereShapeSettings(static_cast<float>(desc.radius));
      settings->SetDensity(density);
      return settings;
    }
    case BodyShape::capsule: {
      const float half_height =
          std::max(0.0f, static_cast<float>(desc.height - 2.0 * desc.radius) / 2.0f);
      auto* settings =
          new JPH::CapsuleShapeSettings(half_height, static_cast<float>(desc.radius));
      settings->SetDensity(density);
      return settings;
    }
    default:
      return nullptr;
  }
}

// Build the Jolt rotation quaternion from the row-major 3x3 in a Pose. Jolt
// stores Mat44 column-major, so the columns are the transpose of the stored
// rows.
[[nodiscard]] JPH::Quat pose_rotation(const Pose& pose) {
  JPH::Mat44 matrix = JPH::Mat44::sIdentity();
  matrix.SetColumn3(0, JPH::Vec3(static_cast<float>(pose[0]), static_cast<float>(pose[3]),
                                 static_cast<float>(pose[6])));
  matrix.SetColumn3(1, JPH::Vec3(static_cast<float>(pose[1]), static_cast<float>(pose[4]),
                                 static_cast<float>(pose[7])));
  matrix.SetColumn3(2, JPH::Vec3(static_cast<float>(pose[2]), static_cast<float>(pose[5]),
                                 static_cast<float>(pose[8])));
  return matrix.GetQuaternion();
}

/// A Jolt-backed walking character: a capsule swept through the static world
/// with gravity along -Z and walking stairs/sticking to the floor enabled.
class JoltCharacter final : public Character {
 public:
  JoltCharacter(JPH::PhysicsSystem* system, JPH::TempAllocator* temp_allocator,
                const JPH::Vec3& gravity, const CharacterDesc& desc)
      : system_(system), temp_allocator_(temp_allocator), gravity_(gravity) {
    const float half_height =
        std::max(0.0f, static_cast<float>(desc.height - 2.0 * desc.radius) / 2.0f);
    const float radius = static_cast<float>(desc.radius);
    // The capsule is Y-up in Jolt; the game's world is Z-up, so rotate it
    // about X by +90 degrees. The shape is then shifted up by half the
    // cylinder height plus the cap radius so its bottom cap sits at the shape
    // origin (the character's position is the feet). The inner shape is
    // heap-allocated because DecoratedShapeSettings takes ownership.
    const JPH::Quat y_up_to_z_up =
        JPH::Quat::sEulerAngles(JPH::Vec3(JPH::JPH_PI / 2.0f, 0.0f, 0.0f));
    JPH::RotatedTranslatedShapeSettings offset_settings(
        JPH::Vec3(0.0f, 0.0f, half_height + radius), y_up_to_z_up,
        new JPH::CapsuleShape(half_height, radius));
    const auto shape_result = offset_settings.Create();
    if (shape_result.HasError()) {
      throw WorldError(shape_result.GetError().c_str());
    }
    shape_ = shape_result.Get();

    JPH::CharacterVirtualSettings settings;
    settings.mShape = shape_;
    settings.mUp = JPH::Vec3(0.0f, 0.0f, 1.0f);
    settings.mSupportingVolume = JPH::Plane(JPH::Vec3(0.0f, 0.0f, 1.0f),
                                            -static_cast<float>(desc.radius));
    settings.mMaxSlopeAngle = JPH::DegreesToRadians(static_cast<float>(desc.max_slope_angle));
    settings.mMass = static_cast<float>(desc.mass);
    settings.mEnhancedInternalEdgeRemoval = true;

    update_settings_.mStickToFloorStepDown = JPH::Vec3(0.0f, 0.0f, -0.5f);
    update_settings_.mWalkStairsStepUp = JPH::Vec3(0.0f, 0.0f, 0.4f);

    character_ = std::make_unique<JPH::CharacterVirtual>(
        &settings, to_vec3(desc.position), JPH::Quat::sIdentity(), system_);
  }

  std::array<double, 3> move(const std::array<double, 3>& direction, double speed,
                             double dt) override {
    auto& character = *character_;
    const JPH::Vec3 up = character.GetUp();
    JPH::Vec3 velocity;
    if (character.GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround &&
        !character.IsSlopeTooSteep(character.GetGroundNormal())) {
      velocity = character.GetGroundVelocity();
    } else {
      velocity = character.GetLinearVelocity().Dot(up) * up;
    }
    velocity += gravity_ * static_cast<float>(dt);
    velocity += JPH::Vec3(static_cast<float>(direction[0]), static_cast<float>(direction[1]),
                          static_cast<float>(direction[2])) *
                static_cast<float>(speed);
    character.SetLinearVelocity(velocity);
    character.ExtendedUpdate(static_cast<float>(dt), gravity_, update_settings_,
                             system_->GetDefaultBroadPhaseLayerFilter(layers::kMoving),
                             system_->GetDefaultLayerFilter(layers::kMoving),
                             JPH::BodyFilter{}, JPH::ShapeFilter{}, *temp_allocator_);
    const JPH::RVec3 position = character.GetPosition();
    return {static_cast<double>(position.GetX()), static_cast<double>(position.GetY()),
            static_cast<double>(position.GetZ())};
  }

  std::array<double, 3> position() const override {
    const JPH::RVec3 position = character_->GetPosition();
    return {static_cast<double>(position.GetX()), static_cast<double>(position.GetY()),
            static_cast<double>(position.GetZ())};
  }

  void set_position(const std::array<double, 3>& position) override {
    character_->SetPosition(JPH::RVec3(to_vec3(position)));
    character_->SetLinearVelocity(JPH::Vec3::sZero());
  }

  bool on_ground() const override {
    return character_->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround;
  }

  std::string_view backend_name() const override { return "jolt"; }

 private:
  JPH::PhysicsSystem* system_ = nullptr;
  JPH::TempAllocator* temp_allocator_ = nullptr;
  JPH::Vec3 gravity_{0.0f, 0.0f, -9.81f};
  JPH::RefConst<JPH::Shape> shape_;
  JPH::CharacterVirtual::ExtendedUpdateSettings update_settings_;
  std::unique_ptr<JPH::CharacterVirtual> character_;
};

class JoltWorld final : public World {
 public:
  JoltWorld() {
    // The allocator must be registered before any Jolt object that allocates
    // is constructed, so this runs before the members below are created.
    ensure_jolt_registered();
    temp_allocator_ = std::make_unique<JPH::TempAllocatorImpl>(10 * 1024 * 1024);
    const unsigned int hardware_threads = std::thread::hardware_concurrency();
    const int worker_threads =
        static_cast<int>(hardware_threads > 1 ? hardware_threads - 1 : 1);
    job_system_ = std::make_unique<JPH::JobSystemThreadPool>(
        JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, worker_threads);
    system_.Init(kMaxBodies, 0, kMaxBodyPairs, kMaxContactConstraints,
                 broad_phase_layer_interface_, object_vs_broadphase_filter_,
                 object_pair_filter_);
    system_.SetGravity(JPH::Vec3(0.0f, 0.0f, -9.81f));
  }

  BodyId add_body(const BodyDesc& desc) override {
    JPH::ShapeSettings::ShapeResult shape_result;
    switch (desc.shape) {
      case BodyShape::compound: {
        if (desc.parts.empty()) {
          throw WorldError("compound body needs at least one part");
        }
        JPH::Ref<JPH::StaticCompoundShapeSettings> settings =
            new JPH::StaticCompoundShapeSettings();
        for (const auto& part : desc.parts) {
          if (part.shape == BodyShape::compound || part.shape == BodyShape::mesh) {
            throw WorldError("compound parts must be box, sphere or capsule");
          }
          JPH::ShapeSettings* sub = new_primitive_settings(part);
          if (sub == nullptr) {
            throw WorldError("unsupported compound part shape");
          }
          settings->AddShape(to_vec3(pose_translation(part.pose)),
                             pose_rotation(part.pose), sub);
        }
        shape_result = settings->Create();
        break;
      }
      case BodyShape::box: {
        JPH::BoxShapeSettings settings(to_vec3(desc.half_extents),
                                       static_cast<float>(desc.convex_radius));
        settings.SetDensity(static_cast<float>(desc.density));
        shape_result = settings.Create();
        break;
      }
      case BodyShape::sphere: {
        JPH::SphereShapeSettings settings(static_cast<float>(desc.radius));
        settings.SetDensity(static_cast<float>(desc.density));
        shape_result = settings.Create();
        break;
      }
      case BodyShape::capsule: {
        const float half_height =
            std::max(0.0f, static_cast<float>(desc.height - 2.0 * desc.radius) / 2.0f);
        JPH::CapsuleShapeSettings settings(half_height, static_cast<float>(desc.radius));
        settings.SetDensity(static_cast<float>(desc.density));
        shape_result = settings.Create();
        break;
      }
      case BodyShape::mesh: {
        if (desc.vertices.size() % 3 != 0 || desc.triangles.size() % 3 != 0) {
          throw WorldError("mesh body needs xyz vertices and index triples");
        }
        JPH::Array<JPH::Float3> vertices;
        vertices.reserve(desc.vertices.size() / 3);
        for (std::size_t i = 0; i + 2 < desc.vertices.size(); i += 3) {
          vertices.emplace_back(JPH::Float3{desc.vertices[i], desc.vertices[i + 1],
                                            desc.vertices[i + 2]});
        }
        JPH::Array<JPH::IndexedTriangle> triangles;
        triangles.reserve(desc.triangles.size() / 3);
        for (std::size_t i = 0; i + 2 < desc.triangles.size(); i += 3) {
          triangles.emplace_back(JPH::IndexedTriangle(
              desc.triangles[i], desc.triangles[i + 1], desc.triangles[i + 2], 0));
        }
        JPH::MeshShapeSettings settings(std::move(vertices), std::move(triangles));
        shape_result = settings.Create();
        break;
      }
    }
    if (shape_result.HasError()) {
      throw WorldError(shape_result.GetError().c_str());
    }
    JPH::RefConst<JPH::Shape> shape = shape_result.Get();

    const auto position = pose_translation(desc.pose);
    JPH::BodyCreationSettings settings(
        shape.GetPtr(), JPH::RVec3(to_vec3(position)), pose_rotation(desc.pose),
        desc.dynamic ? JPH::EMotionType::Dynamic : JPH::EMotionType::Static,
        desc.dynamic ? layers::kMoving : layers::kNonMoving);
    settings.mFriction = static_cast<float>(desc.friction);
    settings.mRestitution = static_cast<float>(desc.restitution);

    auto& body_interface = system_.GetBodyInterface();
    const JPH::BodyID jolt_id = body_interface.CreateAndAddBody(
        settings, desc.dynamic ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
    return static_cast<BodyId>(jolt_id.GetIndexAndSequenceNumber()) + 1;
  }

  void remove_body(BodyId id) override {
    if (id == kInvalid) {
      return;
    }
    auto& body_interface = system_.GetBodyInterface();
    const JPH::BodyID jolt_id(static_cast<std::uint32_t>(id - 1));
    body_interface.RemoveBody(jolt_id);
    body_interface.DestroyBody(jolt_id);
  }

  std::unique_ptr<Character> add_character(const CharacterDesc& desc) override {
    return std::make_unique<JoltCharacter>(&system_, temp_allocator_.get(),
                                           to_vec3(gravity_), desc);
  }

  void step(double dt) override {
    const float delta = static_cast<float>(dt);
    const int collision_steps = static_cast<int>(std::max(1.0, std::ceil(delta / (1.0 / 60.0))));
    system_.Update(delta, collision_steps, temp_allocator_.get(), job_system_.get());
  }

  Pose body_pose(BodyId id) const override {
    if (id == kInvalid) {
      return kIdentityPose;
    }
    auto& body_interface = system_.GetBodyInterface();
    const JPH::BodyID jolt_id(static_cast<std::uint32_t>(id - 1));
    const JPH::RVec3 position = body_interface.GetPosition(jolt_id);
    const JPH::Quat rotation = body_interface.GetRotation(jolt_id);

    const std::array<double, 4> quaternion{static_cast<double>(rotation.GetX()),
                                           static_cast<double>(rotation.GetY()),
                                           static_cast<double>(rotation.GetZ()),
                                           static_cast<double>(rotation.GetW())};
    const auto matrix = dao::physics::quaternion_matrix(&quaternion);
    Pose pose{};
    for (std::size_t i = 0; i < 9; ++i) {
      pose[i] = matrix[i];
    }
    pose[9] = static_cast<double>(position.GetX());
    pose[10] = static_cast<double>(position.GetY());
    pose[11] = static_cast<double>(position.GetZ());
    return pose;
  }

  bool body_active(BodyId id) const override {
    if (id == kInvalid) {
      return false;
    }
    return system_.GetBodyInterface().IsActive(JPH::BodyID(static_cast<std::uint32_t>(id - 1)));
  }

  void set_gravity(const std::array<double, 3>& gravity) override {
    gravity_ = gravity;
    system_.SetGravity(to_vec3(gravity));
  }

  std::array<double, 3> gravity() const override { return gravity_; }

  std::size_t body_count() const override { return system_.GetNumBodies(); }

  std::string_view backend_name() const override { return "jolt"; }

  bool raycast(const std::array<double, 3>& origin, const std::array<double, 3>& direction,
               double max_distance, RaycastHit& hit) const override {
    JPH::RRayCast ray(to_vec3(origin), to_vec3(direction) * static_cast<float>(max_distance));
    JPH::RayCastResult result;
    if (!system_.GetNarrowPhaseQuery().CastRay(ray, result)) {
      return false;
    }
    hit.distance = static_cast<double>(result.mFraction) * max_distance;
    hit.point = {origin[0] + direction[0] * hit.distance, origin[1] + direction[1] * hit.distance,
                 origin[2] + direction[2] * hit.distance};
    return true;
  }

 private:
  static constexpr std::uint32_t kMaxBodies = 65536;
  static constexpr std::uint32_t kMaxBodyPairs = 65536;
  static constexpr std::uint32_t kMaxContactConstraints = 10240;

  BroadPhaseLayerInterfaceImpl broad_phase_layer_interface_;
  ObjectVsBroadPhaseLayerFilterImpl object_vs_broadphase_filter_;
  ObjectLayerPairFilterImpl object_pair_filter_;
  std::unique_ptr<JPH::TempAllocatorImpl> temp_allocator_;
  std::unique_ptr<JPH::JobSystemThreadPool> job_system_;
  JPH::PhysicsSystem system_;
  std::array<double, 3> gravity_{0.0, 0.0, -9.81};
};

}  // namespace

std::unique_ptr<World> make_null_world() { return std::make_unique<NullWorld>(); }

std::unique_ptr<World> make_jolt_world() { return std::make_unique<JoltWorld>(); }

}  // namespace dao::physics
