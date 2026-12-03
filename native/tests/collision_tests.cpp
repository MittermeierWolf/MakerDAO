#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/physics/opf_scene.hpp"
#include "dao/physics/phy_scene.hpp"
#include "dao/physics/pose.hpp"
#include "dao/world/area_collision.hpp"
#include "dao/world/model_collision.hpp"
#include "dao/world/room_layout.hpp"

namespace {

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

void check_close(double actual, double expected, double tolerance = 1e-6) {
  if (std::abs(actual - expected) > tolerance) {
    throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +
                             ": expected " + std::to_string(expected) + " but got " +
                             std::to_string(actual));
  }
}

void check_pose(const dao::physics::Pose& pose, const dao::physics::Pose& expected,
                double tolerance = 1e-6) {
  for (std::size_t index = 0; index < pose.size(); ++index) {
    check_close(pose[index], expected[index], tolerance);
  }
}

dao::physics::PhyMesh make_triangle_mesh() {
  dao::physics::PhyMesh mesh;
  mesh.vertices = {0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F};
  mesh.triangles = {0, 1, 2};
  mesh.flags = 7;
  return mesh;
}

dao::physics::PhyScene make_scene() {
  dao::physics::PhyScene scene;
  scene.name = "model";
  scene.entry = "model.phy";

  dao::physics::PhyShape mesh;
  mesh.kind = dao::physics::ShapeKind::mesh;
  mesh.mesh = make_triangle_mesh();
  scene.shapes.push_back(mesh);

  dao::physics::PhyShape box;
  box.kind = dao::physics::ShapeKind::box;
  box.name = "box_0";
  box.position = std::array<double, 3>{10.0, 0.0, 0.0};
  box.dimensions = std::array<double, 3>{1.0, 2.0, 3.0};
  scene.shapes.push_back(box);
  return scene;
}

void test_room_model_pose_translation() {
  dao::world::RoomLayout room;
  room.entry = "room.rml";
  room.position = std::array<double, 3>{1.0, 2.0, 3.0};

  dao::world::RoomModel model;
  model.file = "model";
  model.position = std::array<double, 3>{4.0, 5.0, 6.0};

  const auto pose = dao::world::room_model_pose(&room, model);
  check_pose(pose, {1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 5.0, 7.0, 9.0});
}

void test_room_model_pose_rotation_and_scale() {
  dao::world::RoomLayout room;
  const auto half = std::sin(3.14159265358979323846 / 4.0);
  room.orientation = std::array<double, 4>{0.0, 0.0, half, half};

  dao::world::RoomModel model;
  model.file = "model";
  model.position = std::array<double, 3>{1.0, 0.0, 0.0};
  model.scale = 2.0;

  const auto pose = dao::world::room_model_pose(&room, model);
  // The room rotates the model position 90 degrees around Z. The model scale
  // multiplies the rotation block but not the translation.
  check_close(pose[9], 0.0, 1e-9);
  check_close(pose[10], 1.0, 1e-9);
  check_close(pose[11], 0.0, 1e-9);
  check_close(pose[0], 0.0, 1e-9);
  check_close(pose[1], -2.0, 1e-9);
  check_close(pose[3], 2.0, 1e-9);
  check_close(pose[4], 0.0, 1e-9);
}

void test_place_scene() {
  const auto scene = make_scene();
  dao::physics::Pose pose = dao::physics::kIdentityPose;
  pose[9] = 5.0;
  pose[10] = 5.0;
  pose[11] = 5.0;

  const auto collision = dao::world::place_scene(scene, pose);
  CHECK(collision.model == "model");
  CHECK(collision.entry == "model.phy");
  CHECK(collision.meshes.size() == 1);
  CHECK(collision.primitives.size() == 1);
  CHECK(collision.triangle_count() == 1);
  CHECK(collision.vertex_count() == 3);

  const auto& mesh = collision.meshes.front();
  CHECK(mesh.flags == 7);
  CHECK(mesh.vertices.size() == 9);
  check_close(mesh.vertices[0], 5.0);
  check_close(mesh.vertices[1], 5.0);
  check_close(mesh.vertices[2], 5.0);
  check_close(mesh.vertices[3], 6.0);
  check_close(mesh.vertices[7], 6.0);

  CHECK(collision.bounds_min.has_value());
  CHECK(collision.bounds_max.has_value());
  check_close((*collision.bounds_min)[0], 5.0);
  check_close((*collision.bounds_max)[0], 6.0);
  check_close((*collision.bounds_max)[1], 6.0);
  check_close((*collision.bounds_max)[2], 5.0);

  const auto& primitive = collision.primitives.front();
  CHECK(primitive.kind == "box");
  check_close(primitive.pose[9], 15.0);
  check_close(primitive.pose[10], 5.0);
  check_close(primitive.pose[11], 5.0);
  CHECK(primitive.dimensions.has_value());
  check_close((*primitive.dimensions)[2], 3.0);
}

void test_place_scene_empty_bounds() {
  dao::physics::PhyScene scene;
  scene.name = "empty";
  scene.entry = "empty.phy";
  dao::physics::PhyShape box;
  box.kind = dao::physics::ShapeKind::sphere;
  box.radius = 2.0;
  scene.shapes.push_back(box);

  const auto collision = dao::world::place_scene(scene, dao::physics::kIdentityPose);
  CHECK(collision.meshes.empty());
  CHECK(collision.primitives.size() == 1);
  CHECK(!collision.bounds_min.has_value());
  CHECK(!collision.bounds_max.has_value());
}

void test_merge_collision() {
  dao::physics::TriangleSoup static_soup;
  static_soup.vertices = {0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F};
  static_soup.triangles = {0, 1, 2};
  static_soup.groups = {4};
  static_soup.bounds_min = std::array<double, 3>{0.0, 0.0, 0.0};
  static_soup.bounds_max = std::array<double, 3>{1.0, 1.0, 0.0};

  dao::world::ModelInstance instance;
  instance.room = "room.rml";
  instance.model = "model";
  instance.entry = "model.phy";
  instance.container = "env.rim";
  instance.collision = dao::world::place_scene(make_scene(), dao::physics::kIdentityPose);

  const std::vector<dao::world::ModelInstance> models{instance};
  const auto soup = dao::world::merge_collision(&static_soup, models);

  CHECK(soup.vertices.size() == 18);
  CHECK(soup.triangles.size() == 6);
  CHECK(soup.triangles[0] == 0);
  CHECK(soup.triangles[3] == 3);
  CHECK(soup.triangles[4] == 4);
  CHECK(soup.triangles[5] == 5);
  CHECK(soup.groups.size() == 2);
  CHECK(soup.groups[0] == 4);
  CHECK(soup.groups[1] == dao::world::kModelGroup);
  CHECK(soup.bounds_min.has_value());
  CHECK(soup.bounds_max.has_value());
  check_close((*soup.bounds_max)[0], 1.0);
  check_close((*soup.bounds_max)[1], 1.0);
  check_close((*soup.bounds_max)[2], 0.0);

  bool rejected = false;
  try {
    static_cast<void>(dao::world::merge_collision(&static_soup, models, 1));
  } catch (const dao::world::AreaCollisionError&) {
    rejected = true;
  }
  CHECK(rejected);
}

void test_merge_collision_without_static() {
  dao::world::ModelInstance instance;
  instance.collision = dao::world::place_scene(make_scene(), dao::physics::kIdentityPose);
  const std::vector<dao::world::ModelInstance> models{instance};

  const auto soup = dao::world::merge_collision(nullptr, models);
  CHECK(soup.vertices.size() == 9);
  CHECK(soup.triangles.size() == 3);
  CHECK(soup.groups.size() == 1);
  CHECK(soup.groups[0] == dao::world::kModelGroup);
}

void test_missing_environment() {
  bool rejected = false;
  try {
    dao::world::AreaCollisionOptions options;
    static_cast<void>(dao::world::read_area_collision("surely-not-here.arl", options));
  } catch (const dao::world::AreaCollisionError&) {
    rejected = true;
  }
  CHECK(rejected);
}

void test_missing_phy() {
  bool phy_rejected = false;
  try {
    static_cast<void>(
        dao::world::find_phy_container("definitely-missing/room.rim", "model"));
  } catch (const dao::world::ModelCollisionError&) {
    phy_rejected = true;
  }
  CHECK(phy_rejected);

  bool layout_rejected = false;
  try {
    static_cast<void>(dao::world::read_model_collision("definitely-missing/room.rim",
                                                       "room.rml", "model"));
  } catch (const dao::world::ModelCollisionError&) {
    layout_rejected = true;
  }
  CHECK(layout_rejected);
}

void test_merge_empty() {
  const std::vector<dao::world::ModelInstance> models;
  const auto soup = dao::world::merge_collision(nullptr, models);
  CHECK(soup.vertices.empty());
  CHECK(soup.triangles.empty());
  CHECK(soup.groups.empty());
  CHECK(!soup.bounds_min.has_value());
  CHECK(!soup.bounds_max.has_value());
}

}  // namespace

int main() {
  try {
    test_room_model_pose_translation();
    test_room_model_pose_rotation_and_scale();
    test_place_scene();
    test_place_scene_empty_bounds();
    test_merge_collision();
    test_merge_collision_without_static();
    test_missing_environment();
    test_missing_phy();
    test_merge_empty();
    std::cout << "collision tests passed\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "collision tests failed: " << exception.what() << '\n';
    return 1;
  }
}
