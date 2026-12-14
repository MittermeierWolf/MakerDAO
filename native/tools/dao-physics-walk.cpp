// Spawn a CharacterVirtual on the static collision of one area and move it:
// either straight in a fixed direction, or along the route the nav grid
// computes between two points. This is the stage 4 proof that the character
// controller works against the real world — the nav grid decides what is
// walkable, and the capsule decides each physical step.
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "dao/content/resource_index.hpp"
#include "dao/json/writer.hpp"
#include "dao/physics/opf_scene.hpp"
#include "dao/physics/world.hpp"
#include "dao/physics/world_builder.hpp"
#include "dao/world/area_collision.hpp"
#include "dao/world/nav_grid.hpp"
#include "dao/world/nav_path.hpp"

namespace fs = std::filesystem;
using dao::json::Writer;

namespace {

[[nodiscard]] std::vector<std::byte> read_file(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw std::runtime_error("cannot open " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto end = stream.tellg();
  if (end < 0) {
    throw std::runtime_error("cannot size " + path.string());
  }
  std::vector<std::byte> data(static_cast<std::size_t>(end));
  stream.seekg(0, std::ios::beg);
  if (!data.empty()) {
    stream.read(reinterpret_cast<char*>(data.data()),
                static_cast<std::streamsize>(data.size()));
  }
  return data;
}

[[nodiscard]] std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

/// Resolve an environment name/dir/.arl/.opf to its directory and .arl, the
/// same way the area viewer does. (Local copy: ``area_scene.hpp`` also pulls
/// ``area_layout.hpp``, whose kNav* constants collide with ``nav_grid.hpp``.)
struct EnvironmentPaths {
  fs::path directory;
  fs::path arl_path;
};

[[nodiscard]] EnvironmentPaths resolve_environment(std::string_view target,
                                                   const fs::path& root) {
  const std::string raw(target);
  const fs::path path(raw);
  std::error_code error;
  const bool has_separator =
      raw.find('/') != std::string::npos || raw.find('\\') != std::string::npos;
  if (!has_separator && path.extension().empty() && !fs::is_directory(path, error)) {
    error.clear();
    const auto directory = root / "packages" / "core" / "env" / raw;
    return {directory, directory.parent_path() / (raw + ".arl")};
  }
  if (fs::is_directory(path, error)) {
    error.clear();
    return {path, path.parent_path() / (path.filename().string() + ".arl")};
  }
  const auto suffix = lower_ascii(path.extension().string());
  if (suffix == ".arl") {
    return {path.parent_path() / path.stem(), path};
  }
  if (suffix == ".opf") {
    const auto directory = path.parent_path() / path.stem();
    return {directory, directory.parent_path() / (directory.filename().string() + ".arl")};
  }
  throw std::runtime_error("expected an environment name, directory, .arl or .opf, got " +
                           path.string());
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    std::string target;
    std::array<double, 2> at{-15.0, 120.0};
    std::optional<std::array<double, 2>> to;
    double feet_z = 20.0;
    std::array<double, 2> direction{1.0, 0.0};
    double speed = 2.0;
    int settle_steps = 120;
    int walk_steps = 240;
    bool json_out = false;
    bool push = false;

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
      } else if (argument == "--to") {
        if (index + 2 >= argc) {
          throw std::runtime_error("--to needs X Y");
        }
        to = std::array<double, 2>{std::stod(argv[index + 1]), std::stod(argv[index + 2])};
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
      } else if (argument == "--push") {
        push = true;
      } else if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-physics-walk <root> --area <env> [--at X Y]"
                     " [--to X Y | --dir DX DY] [--push] [--feet-z Z] [--speed S]"
                     " [--settle N] [--steps N] [--json]\n";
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
    const auto paths = resolve_environment(target, root);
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

    std::size_t path_cells = 0;
    bool reached = true;
    std::optional<double> push_displacement;
    if (to) {
      // The route comes from the nav grid; the capsule decides each step.
      const auto grid = dao::world::NavGrid::parse_from_arl(
          read_file(paths.arl_path), paths.arl_path.string());
      const auto path = dao::world::find_path(grid, at[0], at[1], (*to)[0], (*to)[1]);
      if (!path) {
        std::cerr << "dao-physics-walk: no nav path between (" << at[0] << ", " << at[1]
                  << ") and (" << (*to)[0] << ", " << (*to)[1] << ")\n";
        return 1;
      }
      path_cells = path->cells.size();
      for (std::size_t cell = 1; cell < path->cells.size(); ++cell) {
        const auto waypoint = grid.cell_center(path->cells[cell].first,
                                               path->cells[cell].second);
        for (int step = 0; step < 480; ++step) {
          const auto position = character->position();
          const double dx = waypoint[0] - position[0];
          const double dy = waypoint[1] - position[1];
          const double length = std::hypot(dx, dy);
          if (length < 0.3) {
            break;
          }
          character->move({dx / length, dy / length, 0.0}, speed, 1.0 / 60.0);
          if (step + 1 == 480) {
            reached = false;
          }
        }
      }
    } else {
      const double direction_length =
          std::sqrt(direction[0] * direction[0] + direction[1] * direction[1]);
      if (direction_length < 1e-9) {
        throw std::runtime_error("--dir must not be zero");
      }
      const std::array<double, 3> unit{direction[0] / direction_length,
                                       direction[1] / direction_length, 0.0};

      std::optional<dao::physics::World::BodyId> push_body;
      if (push) {
        // A standing dynamic capsule (the actor), two metres ahead on the floor.
        dao::physics::BodyDesc capsule;
        capsule.shape = dao::physics::BodyShape::capsule;
        capsule.dynamic = true;
        capsule.radius = 0.3;
        capsule.height = 1.8;
        capsule.density = 50.0;
        capsule.friction = 0.1;
        // Y-up capsule -> Z-up: +90 degrees about X.
        const std::array<double, 4> orientation = {0.7071067811865476, 0.0, 0.0,
                                                   0.7071067811865476};
        const std::array<double, 3> position = {rest[0] + unit[0] * 2.0,
                                                rest[1] + unit[1] * 2.0,
                                                rest[2] + 0.9};
        capsule.pose = dao::physics::pose_from(&position, &orientation, 1.0);
        push_body = world->add_body(capsule);
        for (int i = 0; i < 120; ++i) {
          world->step(1.0 / 60.0);  // settle the capsule onto the floor
        }
      }

      for (int i = 0; i < walk_steps; ++i) {
        character->move(unit, speed, 1.0 / 60.0);
        if (push) {
          world->step(1.0 / 60.0);  // integrate the pushed body
        }
      }

      if (push_body) {
        const auto pose = world->body_pose(*push_body);
        push_displacement = std::hypot(pose[9] - (rest[0] + unit[0] * 2.0),
                                       pose[10] - (rest[1] + unit[1] * 2.0));
      }
    }
    const auto end = character->position();
    const auto elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started);

    if (json_out) {
      Writer writer(true);
      writer.begin_object();
      writer.key("environment");
      writer.value(collision.environment);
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
      if (to) {
        writer.key("destination");
        writer.begin_array();
        writer.value((*to)[0]);
        writer.value((*to)[1]);
        writer.end_array();
        writer.key("path_cells");
        writer.value(path_cells);
        writer.key("reached");
        writer.value(reached);
      }
      if (push_displacement) {
        writer.key("push_displacement");
        writer.value(*push_displacement);
      }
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
                << '\t' << (character->on_ground() ? "ground" : "air");
      if (to) {
        std::cout << '\t' << path_cells << '\t' << (reached ? "reached" : "short");
      }
      if (push_displacement) {
        std::cout << '\t' << *push_displacement;
      }
      std::cout << '\n';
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
