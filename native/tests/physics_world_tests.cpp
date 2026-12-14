// Hermetic test for the physics World interface and its two backends. It does
// not touch the installation: the Jolt backend is exercised with synthetic
// geometry only, so the solver is proven on this machine before stage 3 feeds
// it the area's real static collision.
#include <cmath>
#include <iostream>

#include "dao/physics/opf_scene.hpp"
#include "dao/physics/world.hpp"
#include "dao/physics/world_builder.hpp"
#include "dao/world/model_collision.hpp"

namespace {

int failures = 0;

void check(bool condition, const char* message) {
  if (!condition) {
    ++failures;
    std::cerr << "FAIL: " << message << '\n';
  }
}

bool near(double left, double right, double tolerance) {
  return std::fabs(left - right) <= tolerance;
}

using dao::physics::BodyDesc;
using dao::physics::BodyShape;
using dao::physics::World;

void test_null_backend() {
  auto world = dao::physics::make_null_world();
  check(world->backend_name() == "null", "null backend name");

  BodyDesc box;
  box.shape = BodyShape::box;
  box.dynamic = true;
  box.half_extents = {0.5, 0.5, 0.5};
  box.pose = dao::physics::kIdentityPose;

  const auto id = world->add_body(box);
  check(id != World::kInvalid, "null add_body returns a valid id");
  check(world->body_count() == 1, "null body count");
  world->step(1.0 / 60.0);
  check(!world->body_active(id), "null body is never active");

  const auto pose = world->body_pose(id);
  check(near(pose[9], 0.0, 1e-9) && near(pose[10], 0.0, 1e-9) &&
            near(pose[11], 0.0, 1e-9),
        "null body keeps its initial pose");

  world->remove_body(id);
  check(world->body_count() == 0, "null remove_body");
}

void test_jolt_box_floor() {
  auto world = dao::physics::make_jolt_world();
  check(world->backend_name() == "jolt", "jolt backend name");

  // Static floor: a box centred at the origin, top face at z = 1.
  BodyDesc floor;
  floor.shape = BodyShape::box;
  floor.dynamic = false;
  floor.half_extents = {10.0, 10.0, 1.0};
  floor.pose = dao::physics::kIdentityPose;
  const auto floor_id = world->add_body(floor);
  check(floor_id != World::kInvalid, "jolt add static floor");
  check(!world->body_active(floor_id), "static floor is not active");

  // Dynamic box dropped from z = 5.
  BodyDesc box;
  box.shape = BodyShape::box;
  box.dynamic = true;
  box.half_extents = {0.5, 0.5, 0.5};
  box.pose = dao::physics::kIdentityPose;
  box.pose[11] = 5.0;
  const auto box_id = world->add_body(box);
  check(box_id != World::kInvalid, "jolt add dynamic box");

  for (int i = 0; i < 600 && world->body_active(box_id); ++i) {
    world->step(1.0 / 60.0);
  }
  const auto pose = world->body_pose(box_id);
  // Floor top (1) + half-extent (0.5) = 1.5.
  check(near(pose[11], 1.5, 0.05), "box rests on the box floor");
  check(!world->body_active(box_id), "box went to sleep");
}

void test_jolt_mesh_floor() {
  auto world = dao::physics::make_jolt_world();

  // Flat quad floor at z = 1, two triangles wound counter-clockwise from +z.
  BodyDesc floor;
  floor.shape = BodyShape::mesh;
  floor.dynamic = false;
  floor.vertices = {
      -10.0f, -10.0f, 1.0f,  //
      10.0f,  -10.0f, 1.0f,  //
      10.0f,  10.0f,  1.0f,  //
      -10.0f, 10.0f,  1.0f,
  };
  floor.triangles = {0, 1, 2, 0, 2, 3};
  const auto floor_id = world->add_body(floor);
  check(floor_id != World::kInvalid, "jolt add static mesh floor");

  BodyDesc box;
  box.shape = BodyShape::box;
  box.dynamic = true;
  box.half_extents = {0.5, 0.5, 0.5};
  box.pose = dao::physics::kIdentityPose;
  box.pose[11] = 5.0;
  const auto box_id = world->add_body(box);

  for (int i = 0; i < 600 && world->body_active(box_id); ++i) {
    world->step(1.0 / 60.0);
  }
  const auto pose = world->body_pose(box_id);
  check(near(pose[11], 1.5, 0.05), "box rests on the mesh floor");
}

void test_world_builder() {
  using namespace dao::physics;

  // A static scene with one mesh (a quad floor) and one box primitive, both
  // fed through the builder. The mesh geometry is local (z = 0) and placed at
  // world z = 1 via the instance pose; the box has full extents and must be
  // halved by the builder.
  CollisionScene scene;
  MeshGeometry mesh;
  mesh.mesh_id = "floor";
  mesh.points = {-10.0f, -10.0f, 0.0f, 10.0f, -10.0f, 0.0f, 10.0f, 10.0f, 0.0f,
                 -10.0f, 10.0f, 0.0f};
  mesh.triangles = {0, 1, 2, 0, 2, 3};
  scene.meshes["floor"] = mesh;

  ActorCollision actor;
  actor.actor_id = "a0";
  actor.name = "floor_actor";
  actor.pose = kIdentityPose;
  actor.pose[11] = 1.0;  // floor top at z = 1
  MeshInstance instance;
  instance.mesh_id = "floor";
  instance.pose = actor.pose;
  actor.meshes.push_back(instance);

  CollisionPrimitive box;
  box.kind = OpfShapeKind::box;
  box.pose = kIdentityPose;
  box.pose[9] = 5.0;  // offset so it does not sit under the drop point
  box.dimensions = std::array<double, 3>{2.0, 2.0, 1.0};  // full extents
  actor.primitives.push_back(box);
  scene.actors.push_back(actor);

  auto world = make_jolt_world();
  add_collision_scene(*world, scene);
  check(world->body_count() == 2, "builder adds one mesh and one box");

  // A placed .phy model collision: one world-space mesh and one box primitive.
  dao::world::ModelCollision model;
  dao::world::WorldMesh world_mesh;
  world_mesh.vertices = {-1.0f, -1.0f, 0.0f, 1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 0.0f,
                         -1.0f, 1.0f, 0.0f};
  world_mesh.triangles = {0, 1, 2, 0, 2, 3};
  model.meshes.push_back(world_mesh);
  dao::world::WorldPrimitive primitive;
  primitive.kind = "sphere";
  primitive.pose = kIdentityPose;
  primitive.pose[9] = 30.0;
  primitive.radius = 0.5;
  model.primitives.push_back(primitive);
  add_model_collision(*world, model);
  check(world->body_count() == 4, "builder adds one model mesh and one sphere");

  // A dynamic box dropped at the origin must land on the mesh floor at 1.5.
  BodyDesc dropped;
  dropped.shape = BodyShape::box;
  dropped.dynamic = true;
  dropped.half_extents = {0.5, 0.5, 0.5};
  dropped.pose = kIdentityPose;
  dropped.pose[11] = 5.0;
  const auto id = world->add_body(dropped);
  for (int i = 0; i < 600 && world->body_active(id); ++i) {
    world->step(1.0 / 60.0);
  }
  check(near(world->body_pose(id)[11], 1.5, 0.05), "box lands on the builder floor");
}

}  // namespace

int main() {
  test_null_backend();
  test_jolt_box_floor();
  test_jolt_mesh_floor();
  test_world_builder();

  if (failures != 0) {
    std::cerr << failures << " failure(s)\n";
    return 1;
  }
  std::cout << "physics-world tests passed\n";
  return 0;
}
