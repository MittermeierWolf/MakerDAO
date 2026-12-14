#include "dao/physics/world_builder.hpp"

#include <cstddef>
#include <cstdint>

namespace dao::physics {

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
          for (std::size_t axis = 0; axis < 3; ++axis) {
            desc.half_extents[axis] = (*primitive.dimensions)[axis] / 2.0;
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
      for (std::size_t axis = 0; axis < 3; ++axis) {
        desc.half_extents[axis] = (*primitive.dimensions)[axis] / 2.0;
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
      desc.shape = BodyShape::capsule;
      desc.radius = *primitive.radius;
      desc.height = *primitive.height;
    } else {
      continue;
    }
    world.add_body(desc);
  }
}

}  // namespace dao::physics
