#include "dao/physics/world_builder.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace dao::physics {
namespace {

/// The `.phy` capsule convention (measured against the part meshes in phase
/// 42.7): the long axis is the shape's local +Z, the shape position is one cap
/// centre and `height` is the distance between the two cap centres. Convert to
/// the `BodyDesc` capsule convention: axis local +Y, origin at the capsule
/// centre, height = full extent including both caps.
void convert_phy_capsule(const Pose& pose, double radius, double height, BodyDesc& desc) {
  constexpr std::array<double, 4> y_to_z{0.7071067811865476, 0.0, 0.0, 0.7071067811865476};
  Pose oriented = compose(pose, pose_from(nullptr, &y_to_z, 1.0));
  const double half = height / 2.0;
  oriented[9] = pose[2] * half + pose[9];
  oriented[10] = pose[5] * half + pose[10];
  oriented[11] = pose[8] * half + pose[11];
  desc.shape = BodyShape::capsule;
  desc.pose = oriented;
  desc.radius = radius;
  desc.height = height + 2.0 * radius;
}

/// Copy one `.phy` primitive into a `BodyDesc` (shape, local pose, dimensions).
/// Conventions measured against the model meshes: capsule as above; **box
/// `dimensions` are half extents** (a cabinet's Box10 reads 0.611 x 0.285 x
/// 1.381 against mesh half extents 0.606 x 0.285 x 1.381, and the large door's
/// Box21 1.358 x 0.126 x 1.970 against 1.389 x 0.135 x 1.947); sphere radius
/// is the radius. Returns false when the primitive is incomplete/unsupported.
bool prepare_phy_primitive(const world::ActorPrimitive& primitive, BodyDesc& desc) {
  if (primitive.kind == "capsule") {
    if (primitive.radius <= 0.0 || primitive.height < 0.0) {
      return false;
    }
    convert_phy_capsule(primitive.pose, primitive.radius, primitive.height, desc);
    return true;
  }
  if (primitive.kind == "box") {
    desc.shape = BodyShape::box;
    desc.pose = primitive.pose;
    for (std::size_t axis = 0; axis < 3; ++axis) {
      desc.half_extents[axis] = primitive.dimensions[axis];
    }
    return true;
  }
  if (primitive.kind == "sphere") {
    if (primitive.radius <= 0.0) {
      return false;
    }
    desc.shape = BodyShape::sphere;
    desc.pose = primitive.pose;
    desc.radius = primitive.radius;
    return true;
  }
  return false;
}

}  // namespace

void add_collision_scene(World& world, const CollisionScene& scene) {
  for (const auto& actor : scene.actors) {
    for (const auto& instance : actor.meshes) {
      const auto found = scene.meshes.find(instance.mesh_id);
      if (found == scene.meshes.end()) {
        continue;
      }
      const auto& mesh = found->second;
      if (mesh.points.empty() || mesh.triangles.empty()) {
        continue;
      }
      BodyDesc desc;
      desc.shape = BodyShape::mesh;
      desc.dynamic = false;
      desc.pose = instance.pose;
      desc.vertices = mesh.points;
      desc.triangles.assign(mesh.triangles.begin(), mesh.triangles.end());
      world.add_body(desc);
    }
    for (const auto& primitive : actor.primitives) {
      BodyDesc desc;
      desc.dynamic = false;
      desc.pose = primitive.pose;
      switch (primitive.kind) {
        case OpfShapeKind::box:
          if (!primitive.dimensions) {
            continue;
          }
          desc.shape = BodyShape::box;
          // The `.opf` XML box descriptors keep their existing halving until
          // measured against the level geometry like the `.phy` ones were.
          for (std::size_t axis = 0; axis < 3; ++axis) {
            desc.half_extents[axis] = (*primitive.dimensions)[axis] / 2.0;
          }
          // The game's shapes carry PhysX skinWidth 0.05 (measured across all
          // sampled `.opf` files), equal to Jolt's default convex radius.
          if (primitive.skin_width) {
            desc.convex_radius = *primitive.skin_width;
          }
          break;
        case OpfShapeKind::sphere:
          if (!primitive.radius) {
            continue;
          }
          desc.shape = BodyShape::sphere;
          desc.radius = *primitive.radius;
          break;
        case OpfShapeKind::capsule:
          if (!primitive.radius || !primitive.height) {
            continue;
          }
          desc.shape = BodyShape::capsule;
          desc.radius = *primitive.radius;
          desc.height = *primitive.height;
          break;
        default:
          // convex_mesh, height_field and plane have no Jolt backend yet.
          continue;
      }
      world.add_body(desc);
    }
  }
}

void add_model_collision(World& world, const world::ModelCollision& model) {
  for (const auto& mesh : model.meshes) {
    if (mesh.vertices.empty() || mesh.triangles.empty()) {
      continue;
    }
    BodyDesc desc;
    desc.shape = BodyShape::mesh;
    desc.dynamic = false;
    desc.pose = kIdentityPose;  // vertices are already world-space
    desc.vertices = mesh.vertices;
    desc.triangles = mesh.triangles;
    world.add_body(desc);
  }
  for (const auto& primitive : model.primitives) {
    BodyDesc desc;
    desc.dynamic = false;
    desc.pose = primitive.pose;
    if (primitive.kind == "box") {
      if (!primitive.dimensions) {
        continue;
      }
      desc.shape = BodyShape::box;
      // `.phy` box dimensions are half extents (see prepare_phy_primitive).
      for (std::size_t axis = 0; axis < 3; ++axis) {
        desc.half_extents[axis] = (*primitive.dimensions)[axis];
      }
    } else if (primitive.kind == "sphere") {
      if (!primitive.radius) {
        continue;
      }
      desc.shape = BodyShape::sphere;
      desc.radius = *primitive.radius;
    } else if (primitive.kind == "capsule") {
      if (!primitive.radius || !primitive.height) {
        continue;
      }
      convert_phy_capsule(primitive.pose, *primitive.radius, *primitive.height, desc);
    } else {
      continue;
    }
    world.add_body(desc);
  }
}

World::BodyId add_actor_collision(World& world, const world::ActorCollision& actor,
                                  double density, double friction, double restitution,
                                  bool dynamic) {
  BodyDesc body;
  body.shape = BodyShape::compound;
  body.dynamic = dynamic;
  body.pose = actor.pose;
  body.friction = friction;
  body.restitution = restitution;
  for (const auto& primitive : actor.primitives) {
    BodyDesc part;
    part.dynamic = dynamic;
    part.density = density;
    part.friction = friction;
    part.restitution = restitution;
    if (!prepare_phy_primitive(primitive, part)) {
      continue;
    }
    body.parts.push_back(std::move(part));
  }
  if (body.parts.empty()) {
    return World::kInvalid;
  }
  return world.add_body(body);
}

World::BodyId add_placeable_collision(World& world,
                                      const world::PlaceableCollision& placeable, bool dynamic,
                                      double density, double friction, double restitution) {
  if (dynamic) {
    BodyDesc body;
    body.shape = BodyShape::compound;
    body.dynamic = true;
    body.pose = placeable.pose;
    body.friction = friction;
    body.restitution = restitution;
    for (const auto& primitive : placeable.primitives) {
      BodyDesc part;
      part.dynamic = true;
      part.density = density;
      part.friction = friction;
      part.restitution = restitution;
      if (!prepare_phy_primitive(primitive, part)) {
        continue;
      }
      body.parts.push_back(std::move(part));
    }
    if (body.parts.empty()) {
      return World::kInvalid;
    }
    return world.add_body(body);
  }
  for (const auto& primitive : placeable.primitives) {
    BodyDesc desc;
    desc.dynamic = false;
    if (!prepare_phy_primitive(primitive, desc)) {
      continue;
    }
    desc.pose = compose(placeable.pose, desc.pose);
    world.add_body(desc);
  }
  return World::kInvalid;
}

std::vector<World::BodyId> add_placeable_collision_bodies(
    World& world, const world::PlaceableCollision& placeable, bool dynamic, double density,
    double friction, double restitution) {
  std::vector<World::BodyId> ids;
  if (dynamic) {
    const auto id =
        add_placeable_collision(world, placeable, true, density, friction, restitution);
    if (id != World::kInvalid) {
      ids.push_back(id);
    }
    return ids;
  }
  for (const auto& primitive : placeable.primitives) {
    BodyDesc desc;
    desc.dynamic = false;
    if (!prepare_phy_primitive(primitive, desc)) {
      continue;
    }
    desc.pose = compose(placeable.pose, desc.pose);
    const auto id = world.add_body(desc);
    if (id != World::kInvalid) {
      ids.push_back(id);
    }
  }
  return ids;
}

}  // namespace dao::physics
