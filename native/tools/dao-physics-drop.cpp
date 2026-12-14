// Drop a box through the static collision of one area using the Jolt backend,
// and report where it comes to rest. This is the stage 3 test: the resting
// floor height must match the oracle's ``height_at`` for the same point, not
// the nav grid.
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/resource_index.hpp"
#include "dao/json/writer.hpp"
#include "dao/physics/opf_scene.hpp"
#include "dao/physics/world.hpp"
#include "dao/physics/world_builder.hpp"
#include "dao/world/area_collision.hpp"
#include "dao/world/area_scene.hpp"

namespace fs = std::filesystem;
using dao::json::Writer;
using dao::physics::World;

int main(int argc, char** argv) {
  try {
    fs::path root;
    std::string target;
    std::array<double, 2> at{-11.52, 16.40};
    std::array<double, 3> half_extents{0.5, 0.5, 0.5};
    double drop_z = 45.0;
    int max_steps = 600;
    bool json_out = false;

    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "--area") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--area needs a value");
        }
        target = argv[++index];
      } else if (argument == "--at") {
        if (index + 2 >= argc) {
          throw std::runtime_error("--at needs X Y");
        }
        at = {std::stod(argv[index + 1]), std::stod(argv[index + 2])};
        index += 2;
      } else if (argument == "--box") {
        if (index + 3 >= argc) {
          throw std::runtime_error("--box needs HX HY HZ");
        }
        half_extents = {std::stod(argv[index + 1]), std::stod(argv[index + 2]),
                        std::stod(argv[index + 3])};
        index += 3;
      } else if (argument == "--drop-z") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--drop-z needs a value");
        }
        drop_z = std::stod(argv[++index]);
      } else if (argument == "--steps") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--steps needs a value");
        }
        max_steps = std::stoi(argv[++index]);
      } else if (argument == "--json") {
        json_out = true;
      } else if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-physics-drop <root> --area <env|dir|.arl|.opf>"
                     " [--at X Y] [--box HX HY HZ] [--drop-z Z] [--steps N]"
                     " [--json]\n";
        return 0;
      } else if (argument.starts_with('-')) {
        throw std::runtime_error("unknown option: " + std::string(argument));
      } else if (root.empty()) {
        root = argument;
      } else {
        throw std::runtime_error("unexpected argument: " + std::string(argument));
      }
    }

    if (root.empty()) {
      throw std::runtime_error("missing installation root");
    }
    if (target.empty()) {
      throw std::runtime_error("missing --area");
    }
    if (!fs::is_directory(root)) {
      throw std::runtime_error("not a directory: " + root.string());
    }

    const auto started = std::chrono::steady_clock::now();
    const auto paths = dao::world::resolve_environment(target, root);

    const auto index = dao::content::build_index(root);

    dao::world::AreaCollisionOptions options;
    options.root = root;
    options.index = &index;
    options.include_static = false;  // the .opf is read directly for per-shape data
    options.include_models = true;
    const auto collision = dao::world::read_area_collision(paths.directory, options);

    std::optional<dao::physics::CollisionScene> static_scene;
    if (collision.static_path) {
      static_scene = dao::physics::read_collision_scene(*collision.static_path);
    }

    auto world = dao::physics::make_jolt_world();
    if (static_scene) {
      dao::physics::add_collision_scene(*world, *static_scene);
    }
    for (const auto& instance : collision.models) {
      dao::physics::add_model_collision(*world, instance.collision);
    }

    dao::physics::BodyDesc box;
    box.shape = dao::physics::BodyShape::box;
    box.dynamic = true;
    box.half_extents = half_extents;
    box.pose = dao::physics::kIdentityPose;
    box.pose[9] = at[0];
    box.pose[10] = at[1];
    box.pose[11] = drop_z;
    box.restitution = 0.0;
    const auto box_id = world->add_body(box);

    int steps = 0;
    while (world->body_active(box_id) && steps < max_steps) {
      world->step(1.0 / 60.0);
      ++steps;
    }

    const auto pose = world->body_pose(box_id);
    const double floor_height = pose[11] - half_extents[2];
    const auto elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started);

    if (json_out) {
      Writer writer(true);
      writer.begin_object();
      writer.key("environment");
      writer.value(collision.environment);
      writer.key("at");
      writer.begin_array();
      writer.value(at[0]);
      writer.value(at[1]);
      writer.end_array();
      writer.key("half_extents");
      writer.begin_array();
      writer.value(half_extents[0]);
      writer.value(half_extents[1]);
      writer.value(half_extents[2]);
      writer.end_array();
      writer.key("rest_position");
      writer.begin_array();
      writer.value(pose[9]);
      writer.value(pose[10]);
      writer.value(pose[11]);
      writer.end_array();
      writer.key("floor_height");
      writer.value(floor_height);
      writer.key("asleep");
      writer.value(!world->body_active(box_id));
      writer.key("static_bodies");
      writer.value(world->body_count() - 1);
      writer.key("steps");
      writer.value(static_cast<std::int64_t>(steps));
      writer.key("elapsed_s");
      writer.value(elapsed.count());
      writer.end_object();
      std::cout << writer.take() << '\n';
    } else {
      std::cout << collision.environment << '\t' << at[0] << '\t' << at[1] << '\t'
                << pose[9] << '\t' << pose[10] << '\t' << pose[11] << '\t'
                << floor_height << '\t'
                << (world->body_active(box_id) ? "active" : "asleep") << '\t' << steps
                << '\n';
    }

    std::cerr << "static_bodies\t" << world->body_count() - 1 << '\n';
    std::cerr << "missing\t" << collision.missing.size() << '\n';
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count()
              << " s\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "dao-physics-drop: " << exception.what() << '\n';
    return 2;
  }
}
