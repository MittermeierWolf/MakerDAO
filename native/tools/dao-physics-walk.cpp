// Spawn a CharacterVirtual on the static collision of one area and walk it in
// a straight line, reporting the trajectory and ground state. This is the
// stage 4 proof that the character controller works against the real world,
// before it replaces the step-veto walking in the shell.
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

int main(int argc, char** argv) {
  try {
    fs::path root;
    std::string target;
    std::array<double, 2> at{-15.0, 120.0};
    double feet_z = 20.0;
    std::array<double, 2> direction{1.0, 0.0};
    double speed = 2.0;
    int settle_steps = 120;
    int walk_steps = 240;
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
      } else if (argument == "--feet-z") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--feet-z needs a value");
        }
        feet_z = std::stod(argv[++index]);
      } else if (argument == "--dir") {
        if (index + 2 >= argc) {
          throw std::runtime_error("--dir needs DX DY");
        }
        direction = {std::stod(argv[index + 1]), std::stod(argv[index + 2])};
        index += 2;
      } else if (argument == "--speed") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--speed needs a value");
        }
        speed = std::stod(argv[++index]);
      } else if (argument == "--settle") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--settle needs a value");
        }
        settle_steps = std::stoi(argv[++index]);
      } else if (argument == "--steps") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--steps needs a value");
        }
        walk_steps = std::stoi(argv[++index]);
      } else if (argument == "--json") {
        json_out = true;
      } else if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-physics-walk <root> --area <env> [--at X Y]"
                     " [--feet-z Z] [--dir DX DY] [--speed S] [--settle N]"
                     " [--steps N] [--json]\n";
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
    options.include_static = false;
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

    dao::physics::CharacterDesc desc;
    desc.radius = 0.3;
    desc.height = 1.8;
    desc.position = {at[0], at[1], feet_z};
    auto character = world->add_character(desc);

    for (int i = 0; i < settle_steps; ++i) {
      character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
    }
    const auto rest = character->position();

    const double direction_length = std::sqrt(direction[0] * direction[0] +
                                              direction[1] * direction[1]);
    if (direction_length < 1e-9) {
      throw std::runtime_error("--dir must not be zero");
    }
    const std::array<double, 3> unit{direction[0] / direction_length,
                                     direction[1] / direction_length, 0.0};
    for (int i = 0; i < walk_steps; ++i) {
      character->move(unit, speed, 1.0 / 60.0);
    }
    const auto end = character->position();
    const auto elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started);

    if (json_out) {
      Writer writer(true);
      writer.begin_object();
      writer.key("environment");
      writer.value(collision.environment);
      writer.key("start_feet");
      writer.begin_array();
      writer.value(at[0]);
      writer.value(at[1]);
      writer.value(feet_z);
      writer.end_array();
      writer.key("rest_feet");
      writer.begin_array();
      writer.value(rest[0]);
      writer.value(rest[1]);
      writer.value(rest[2]);
      writer.end_array();
      writer.key("end_feet");
      writer.begin_array();
      writer.value(end[0]);
      writer.value(end[1]);
      writer.value(end[2]);
      writer.end_array();
      writer.key("end_on_ground");
      writer.value(character->on_ground());
      writer.key("static_bodies");
      writer.value(world->body_count());
      writer.key("elapsed_s");
      writer.value(elapsed.count());
      writer.end_object();
      std::cout << writer.take() << '\n';
    } else {
      std::cout << collision.environment << '\t' << rest[0] << '\t' << rest[1] << '\t'
                << rest[2] << '\t' << end[0] << '\t' << end[1] << '\t' << end[2]
                << '\t' << (character->on_ground() ? "ground" : "air") << '\n';
    }
    std::cerr << "static_bodies\t" << world->body_count() << '\n';
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count()
              << " s\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "dao-physics-walk: " << exception.what() << '\n';
    return 2;
  }
}
