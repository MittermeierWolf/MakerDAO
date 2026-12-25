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

void test_character_null() {
  auto world = dao::physics::make_null_world();
  dao::physics::CharacterDesc desc;
  desc.position = {1.0, 2.0, 3.0};
  auto character = world->add_character(desc);
  check(character->backend_name() == "null", "null character backend");
  check(character->on_ground(), "null character is grounded");
  const auto p = character->move({1.0, 0.0, 0.0}, 2.0, 0.5);
  check(near(p[0], 2.0, 1e-9) && near(p[1], 2.0, 1e-9) && near(p[2], 3.0, 1e-9),
        "null character moves kinematically");
  character->set_position({5.0, 6.0, 7.0});
  const auto teleported = character->position();
  check(near(teleported[0], 5.0, 1e-9) && near(teleported[1], 6.0, 1e-9) &&
            near(teleported[2], 7.0, 1e-9),
        "null character teleports");
  const auto after = character->move({1.0, 0.0, 0.0}, 1.0, 0.5);
  check(near(after[0], 5.5, 1e-9) && near(after[1], 6.0, 1e-9),
        "null character continues from teleported position");
}

void test_character_jolt() {
  using namespace dao::physics;

  auto add_floor = [](World& world, std::array<double, 3> half) {
    BodyDesc floor;
    floor.shape = BodyShape::box;
    floor.dynamic = false;
    floor.half_extents = half;
    floor.pose = kIdentityPose;
    world.add_body(floor);
  };

  // Stand on a flat floor.
  {
    auto world = make_jolt_world();
    add_floor(*world, {10.0, 10.0, 1.0});  // top at z = 1
    CharacterDesc desc;
    desc.position = {0.0, 0.0, 2.0};
    auto character = world->add_character(desc);
    for (int i = 0; i < 60; ++i) {
      character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
    }
    check(character->on_ground(), "jolt character stands on the floor");
    check(near(character->position()[2], 1.0, 0.1),
          "character feet rest on the floor top");
    character->set_position({2.0, 0.0, 1.0});
    for (int i = 0; i < 30; ++i) {
      character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
    }
    check(near(character->position()[0], 2.0, 0.1) &&
              near(character->position()[2], 1.0, 0.1),
          "jolt character teleports and settles at the new position");
    const auto step = character->move({1.0, 0.0, 0.0}, 1.0, 0.1);
    check(step[0] > 2.02, "jolt character moves from the teleported position");
  }

  // Walk into a wall and stop.
  {
    auto world = make_jolt_world();
    add_floor(*world, {10.0, 10.0, 1.0});
    BodyDesc wall;
    wall.shape = BodyShape::box;
    wall.dynamic = false;
    wall.half_extents = {0.5, 10.0, 5.0};  // face at x = 4.5
    wall.pose = kIdentityPose;
    wall.pose[9] = 5.0;
    wall.pose[11] = 5.0;
    world->add_body(wall);
    CharacterDesc desc;
    desc.position = {0.0, 0.0, 2.0};
    auto character = world->add_character(desc);
    for (int i = 0; i < 240; ++i) {
      character->move({1.0, 0.0, 0.0}, 2.0, 1.0 / 60.0);
    }
    const double x = character->position()[0];
    check(x < 4.5, "character does not pass through the wall");
    check(x > 3.5, "character reached the wall");
  }

  // Walk up a ramp.
  {
    auto world = make_jolt_world();
    BodyDesc ramp;
    ramp.shape = BodyShape::mesh;
    ramp.dynamic = false;
    ramp.vertices = {0.0f, -2.0f, 1.0f, 0.0f, 2.0f, 1.0f, 2.0f, 2.0f, 3.0f,
                     2.0f, -2.0f, 3.0f};
    ramp.triangles = {0, 2, 1, 0, 3, 2};
    world->add_body(ramp);
    CharacterDesc desc;
    desc.position = {0.5, 0.0, 2.0};
    auto character = world->add_character(desc);
    for (int i = 0; i < 30; ++i) {
      character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
    }
    const double z_start = character->position()[2];
    for (int i = 0; i < 120; ++i) {
      character->move({1.0, 0.0, 0.0}, 1.0, 1.0 / 60.0);
    }
    check(character->position()[2] > z_start + 0.3, "character climbs the ramp");
  }

  // Walk off an edge and fall.
  {
    auto world = make_jolt_world();
    add_floor(*world, {5.0, 5.0, 1.0});  // top z = 1, edge at x = 5
    CharacterDesc desc;
    desc.position = {0.0, 0.0, 2.0};
    auto character = world->add_character(desc);
    for (int i = 0; i < 30; ++i) {
      character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
    }
    for (int i = 0; i < 240; ++i) {
      character->move({1.0, 0.0, 0.0}, 2.0, 1.0 / 60.0);
    }
    const auto p = character->position();
    check(p[0] > 5.0, "character walked past the edge");
    check(!character->on_ground(), "character is airborne after the edge");
    check(p[2] < 1.0, "character fell below the floor top");
  }
}

void test_character_pushes_body() {
  using namespace dao::physics;
  auto world = make_jolt_world();

  BodyDesc floor;
  floor.shape = BodyShape::box;
  floor.dynamic = false;
  floor.half_extents = {10.0, 10.0, 1.0};
  floor.pose = kIdentityPose;
  world->add_body(floor);

  // A light, low-friction dynamic box the character can shove.
  BodyDesc box;
  box.shape = BodyShape::box;
  box.dynamic = true;
  box.half_extents = {0.4, 0.4, 0.4};
  box.pose = kIdentityPose;
  box.pose[9] = 3.0;
  box.pose[11] = 1.0;
  box.density = 50.0;
  box.friction = 0.1;
  const auto box_id = world->add_body(box);
  for (int i = 0; i < 60; ++i) {
    world->step(1.0 / 60.0);
  }
  const double box_before = world->body_pose(box_id)[9];

  CharacterDesc desc;
  desc.position = {0.0, 0.0, 1.0};
  auto character = world->add_character(desc);
  for (int i = 0; i < 30; ++i) {
    character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
  }
  for (int i = 0; i < 300; ++i) {
    character->move({1.0, 0.0, 0.0}, 2.0, 1.0 / 60.0);
    world->step(1.0 / 60.0);
  }
  const double box_after = world->body_pose(box_id)[9];
  check(box_after > box_before + 0.1, "character pushes the dynamic box forward");
}

void test_compound_actor_body() {
  using namespace dao::physics;
  auto world = make_jolt_world();

  BodyDesc floor;
  floor.shape = BodyShape::box;
  floor.dynamic = false;
  floor.half_extents = {10.0, 10.0, 1.0};
  floor.pose = kIdentityPose;
  world->add_body(floor);

  // A creature-shaped compound: a box body and a `.phy` capsule above it
  // (capsule axis +Z, position at one cap centre, height = segment length;
  // `.phy` box dimensions are half extents).
  dao::world::ActorCollision actor;
  actor.tag = "test_actor";
  actor.pose = kIdentityPose;
  actor.pose[9] = 3.0;
  actor.pose[11] = 1.0;  // floor top

  dao::world::ActorPrimitive body;
  body.kind = "box";
  body.pose = kIdentityPose;
  body.pose[11] = 0.5;
  body.dimensions = {0.3, 0.3, 0.5};
  actor.primitives.push_back(body);

  dao::world::ActorPrimitive head;
  head.kind = "capsule";
  head.pose = kIdentityPose;
  head.pose[11] = 1.0;
  head.radius = 0.15;
  head.height = 0.4;  // cap centres 1.0 -> 1.4, extent 0.85 -> 1.55
  actor.primitives.push_back(head);

  const auto id = add_actor_collision(*world, actor, 50.0, 0.1);
  check(id != World::kInvalid, "compound actor body is created");
  for (int i = 0; i < 60; ++i) {
    world->step(1.0 / 60.0);
  }
  check(near(world->body_pose(id)[9], 3.0, 0.05), "compound actor rests on the floor");

  CharacterDesc desc;
  desc.position = {0.0, 0.0, 1.0};
  auto character = world->add_character(desc);
  for (int i = 0; i < 30; ++i) {
    character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
  }
  for (int i = 0; i < 300; ++i) {
    character->move({1.0, 0.0, 0.0}, 2.0, 1.0 / 60.0);
    world->step(1.0 / 60.0);
  }
  check(world->body_pose(id)[9] > 3.0 + 0.1, "character pushes the compound actor body");
}

void test_static_actor_body_blocks_character() {
  using namespace dao::physics;
  auto world = make_jolt_world();

  BodyDesc floor;
  floor.shape = BodyShape::box;
  floor.dynamic = false;
  floor.half_extents = {10.0, 10.0, 1.0};
  world->add_body(floor);

  dao::world::ActorCollision actor;
  actor.tag = "npc";
  actor.pose = kIdentityPose;
  actor.pose[9] = 3.0;
  actor.pose[11] = 1.0;  // floor top
  dao::world::ActorPrimitive body;
  body.kind = "box";
  body.pose = kIdentityPose;
  body.pose[11] = 0.5;
  body.dimensions = {0.3, 0.3, 0.5};
  actor.primitives.push_back(body);

  const auto id = add_actor_collision(*world, actor, 1000.0, 0.5, 0.0, false);
  check(id != World::kInvalid, "static actor collider is created");

  CharacterDesc desc;
  desc.position = {0.0, 0.0, 1.0};
  auto character = world->add_character(desc);
  for (int i = 0; i < 30; ++i) {
    character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
  }
  for (int i = 401; i-- > 0;) {
    character->move({1.0, 0.0, 0.0}, 2.0, 1.0 / 60.0);
    world->step(1.0 / 60.0);
  }
  check(near(world->body_pose(id)[9], 3.0, 1.0e-6), "static actor stays put");
  check(character->position()[0] < 3.0 - 0.3, "character is blocked by the static actor");
}

void test_placeable_bodies() {
  using namespace dao::physics;

  // A placed prop: one `.phy` box (dimensions are half extents).
  dao::world::PlaceableCollision crate;
  crate.tag = "crate";
  crate.mesh = "plc_crate_0";
  crate.pose = kIdentityPose;
  crate.pose[9] = 2.0;
  crate.pose[11] = 1.5;  // box centre 0.5 above the floor top (z = 1)
  dao::world::ActorPrimitive box;
  box.kind = "box";
  box.pose = kIdentityPose;
  box.dimensions = {0.5, 0.5, 0.5};
  crate.primitives.push_back(box);

  // Static placement: the character stops at the box instead of passing through.
  {
    auto world = make_jolt_world();
    BodyDesc floor;
    floor.shape = BodyShape::box;
    floor.dynamic = false;
    floor.half_extents = {20.0, 20.0, 1.0};
    floor.pose = kIdentityPose;
    world->add_body(floor);
    add_placeable_collision(*world, crate, false);
    CharacterDesc desc;
    desc.position = {0.0, 0.0, 1.0};
    auto walker = world->add_character(desc);
    for (int i = 0; i < 30; ++i) {
      walker->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
    }
    for (int i = 0; i < 240; ++i) {
      walker->move({1.0, 0.0, 0.0}, 2.0, 1.0 / 60.0);
    }
    check(walker->position()[0] < 1.3, "static placeable box blocks the character");
  }

  // Dynamic placement: a compound body that the character can push.
  {
    auto world = make_jolt_world();
    BodyDesc floor;
    floor.shape = BodyShape::box;
    floor.dynamic = false;
    floor.half_extents = {20.0, 20.0, 1.0};
    floor.pose = kIdentityPose;
    world->add_body(floor);
    const auto id = add_placeable_collision(*world, crate, true, 50.0, 0.05);
    check(id != World::kInvalid, "dynamic placeable body is created");
    for (int i = 0; i < 60; ++i) {
      world->step(1.0 / 60.0);
    }
    check(near(world->body_pose(id)[11], 1.5, 0.05), "dynamic placeable rests on the floor");
    CharacterDesc desc;
    desc.position = {0.0, 0.0, 1.0};
    auto walker = world->add_character(desc);
    for (int i = 0; i < 30; ++i) {
      walker->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
    }
    for (int i = 0; i < 180; ++i) {
      walker->move({1.0, 0.0, 0.0}, 2.0, 1.0 / 60.0);
      world->step(1.0 / 60.0);
    }
    check(world->body_pose(id)[9] > 2.05, "character pushes the dynamic placeable body");
  }
}

void test_raycast() {
  using namespace dao::physics;
  RaycastHit hit;
  auto null_world = make_null_world();
  check(!null_world->raycast({0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, 20.0, hit),
        "null raycast reports no hit");

  auto world = make_jolt_world();
  BodyDesc wall;
  wall.shape = BodyShape::box;
  wall.dynamic = false;
  wall.half_extents = {0.5, 0.5, 2.0};
  wall.pose = kIdentityPose;
  wall.pose[9] = 5.0;
  world->add_body(wall);

  check(world->raycast({0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, 20.0, hit),
        "jolt raycast hits the wall");
  check(near(hit.distance, 4.5, 0.05), "jolt raycast distance reaches the wall face");
  check(near(hit.point[0], 4.5, 0.05), "jolt raycast returns the hit point");
  check(!world->raycast({0.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, 20.0, hit),
        "jolt raycast misses when pointing away");
  check(!world->raycast({0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, 4.0, hit),
        "jolt raycast respects max distance");
}

}  // namespace

int main() {
  test_null_backend();
  test_jolt_box_floor();
  test_jolt_mesh_floor();
  test_world_builder();
  test_character_null();
  test_character_jolt();
  test_character_pushes_body();
  test_compound_actor_body();
  test_static_actor_body_blocks_character();
  test_placeable_bodies();
  test_raycast();

  if (failures != 0) {
    std::cerr << failures << " failure(s)\n";
    return 1;
  }
  std::cout << "physics-world tests passed\n";
  return 0;
}
