// Put the placed placeables (props) of one area into the Jolt world from their
// `.utp` -> `placeable_types.gda` -> `.mmh`/`.phy` collision. Static bodies by
// default (the game's placeables are immovable); `--dynamic` turns each prop
// into a compound body, settles it and lets a CharacterVirtual push it.
//
// Usage: dao-physics-props <root> --area <are-name> [--tag TEXT] [--dynamic]
//                           [--settle N] [--at X Y] [--dir DX DY] [--feet-z Z]
//                           [--speed S] [--steps N] [--push] [--json]
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/resource_index.hpp"
#include "dao/content/resource_manager.hpp"
#include "dao/hash/fnv1a.hpp"
#include "dao/json/writer.hpp"
#include "dao/physics/world.hpp"
#include "dao/physics/world_builder.hpp"
#include "dao/world/area_collision.hpp"
#include "dao/world/area_objects.hpp"
#include "dao/world/placeable_collision.hpp"

namespace fs = std::filesystem;
using dao::json::Writer;

namespace {

[[nodiscard]] std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

/// FNV-1a64 over the resolved placeable collision, matching
/// ``native/tools/compare_physics_props.py``.
[[nodiscard]] std::uint64_t prop_digest(
    const std::vector<const dao::world::PlaceableCollision*>& placeables) {
  dao::hash::Fnv1a64 hasher;
  hasher.u32(static_cast<std::uint32_t>(placeables.size()));
  for (const auto* placeable : placeables) {
    hasher.str(placeable->tag);
    hasher.str(placeable->template_resref);
    hasher.str(placeable->mesh);
    hasher.u32(placeable->appearance);
    for (const double value : placeable->pose) {
      hasher.f64(value);
    }
    hasher.u32(static_cast<std::uint32_t>(placeable->primitives.size()));
    for (const auto& primitive : placeable->primitives) {
      hasher.str(primitive.kind);
      for (const double value : primitive.pose) {
        hasher.f64(value);
      }
      hasher.f64(primitive.radius);
      hasher.f64(primitive.height);
      for (const double value : primitive.dimensions) {
        hasher.f64(value);
      }
    }
  }
  return hasher.value();
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    std::string area_name;
    std::string tag_filter;
    std::array<double, 2> at{0.0, 0.0};
    std::array<double, 2> direction{0.0, 1.0};
    double feet_z = 20.0;
    double speed = 2.0;
    double density = 1000.0;
    double friction = 0.5;
    int walk_steps = 240;
    int settle_steps = 60;
    bool dynamic = false;
    bool push = false;
    bool json_out = false;

    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "--area") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--area needs a value");
        }
        area_name = argv[++index];
      } else if (argument == "--tag") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--tag needs a value");
        }
        tag_filter = argv[++index];
      } else if (argument == "--dynamic") {
        dynamic = true;
      } else if (argument == "--at") {
        if (index + 2 >= argc) {
          throw std::runtime_error("--at needs X Y");
        }
        at = {std::stod(argv[index + 1]), std::stod(argv[index + 2])};
        index += 2;
      } else if (argument == "--dir") {
        if (index + 2 >= argc) {
          throw std::runtime_error("--dir needs DX DY");
        }
        direction = {std::stod(argv[index + 1]), std::stod(argv[index + 2])};
        index += 2;
      } else if (argument == "--feet-z") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--feet-z needs a value");
        }
        feet_z = std::stod(argv[++index]);
      } else if (argument == "--speed") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--speed needs a value");
        }
        speed = std::stod(argv[++index]);
      } else if (argument == "--density") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--density needs a value");
        }
        density = std::stod(argv[++index]);
      } else if (argument == "--friction") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--friction needs a value");
        }
        friction = std::stod(argv[++index]);
      } else if (argument == "--steps") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--steps needs a value");
        }
        walk_steps = std::stoi(argv[++index]);
      } else if (argument == "--settle") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--settle needs a value");
        }
        settle_steps = std::stoi(argv[++index]);
      } else if (argument == "--push") {
        push = true;
      } else if (argument == "--json") {
        json_out = true;
      } else if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-physics-props <root> --area <are-name> [--tag TEXT] [--dynamic]"
                     " [--at X Y] [--dir DX DY] [--feet-z Z] [--speed S] [--density D]"
                     " [--friction F] [--settle N] [--steps N] [--push] [--json]\n";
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
    if (area_name.empty()) {
      throw std::runtime_error("missing --area");
    }
    if (!fs::is_directory(root)) {
      throw std::runtime_error("not a directory: " + root.string());
    }
    if (push && !dynamic) {
      throw std::runtime_error("--push requires --dynamic");
    }

    const auto started = std::chrono::steady_clock::now();
    const auto index = dao::content::build_index(root);
    const auto are_key = lower_ascii(area_name.ends_with(".are") ? area_name : area_name + ".are");
    const auto area_entry = index.find(are_key);
    if (area_entry == index.end() || area_entry->second.empty()) {
      throw std::runtime_error("area not found: " + are_key);
    }
    const auto& are_candidate = area_entry->second.front();
    const auto area =
        dao::world::read_area_objects_from_rim(root / are_candidate.container, are_candidate.name);
    if (!area.layout) {
      throw std::runtime_error("area has no Layout environment: " + area_name);
    }
    const fs::path env_directory = root / "packages" / "core" / "env" / *area.layout;
    if (!fs::is_directory(env_directory)) {
      throw std::runtime_error("environment directory not found: " + env_directory.string());
    }

    dao::world::AreaCollisionOptions options;
    options.root = root;
    options.index = &index;
    options.include_static = false;
    options.include_models = true;
    const auto collision = dao::world::read_area_collision(env_directory, options);

    auto world = dao::physics::make_jolt_world();
    if (collision.static_path) {
      const auto scene = dao::physics::read_collision_scene(*collision.static_path);
      dao::physics::add_collision_scene(*world, scene);
    }
    for (const auto& instance : collision.models) {
      dao::physics::add_model_collision(*world, instance.collision);
    }
    const std::size_t static_bodies = world->body_count();

    dao::content::ResourceManager manager(root, index);
    const auto table = dao::world::load_placeable_table(manager);
    const auto props = dao::world::read_placeable_collisions(area, manager, table);

    std::vector<dao::physics::World::BodyId> bodies;
    std::vector<std::array<double, 3>> initial;
    std::vector<std::string> tags;
    std::vector<const dao::world::PlaceableCollision*> added;
    const std::size_t before_props = world->body_count();
    for (const auto& prop : props.placeables) {
      if (!tag_filter.empty() && prop.tag.find(tag_filter) == std::string::npos) {
        continue;
      }
      added.push_back(&prop);
      if (dynamic) {
        const auto id = dao::physics::add_placeable_collision(*world, prop, true, density, friction);
        if (id != dao::physics::World::kInvalid) {
          bodies.push_back(id);
          initial.push_back({prop.pose[9], prop.pose[10], prop.pose[11]});
          tags.push_back(prop.tag);
        }
      } else {
        dao::physics::add_placeable_collision(*world, prop, false);
      }
    }
    const std::size_t prop_bodies = world->body_count() - before_props;
    std::ostringstream digest_stream;
    digest_stream << std::hex << std::setw(16) << std::setfill('0') << prop_digest(added);
    const std::string digest_hex = digest_stream.str();

    double max_settle_drift = 0.0;
    std::size_t settle_moved = 0;
    std::vector<std::array<double, 3>> settled;
    if (dynamic) {
      for (int step = 0; step < settle_steps; ++step) {
        world->step(1.0 / 60.0);
      }
      settled.reserve(bodies.size());
      for (std::size_t i = 0; i < bodies.size(); ++i) {
        const auto pose = world->body_pose(bodies[i]);
        settled.push_back({pose[9], pose[10], pose[11]});
        const double drift = std::hypot(pose[9] - initial[i][0], pose[10] - initial[i][1]);
        if (std::getenv("DAO_PROPS_DEBUG") != nullptr && drift > 0.05) {
          std::cerr << "settle " << i << " tag=" << tags[i] << " drift=" << drift << " from ("
                    << initial[i][0] << ", " << initial[i][1] << ", " << initial[i][2]
                    << ") to (" << pose[9] << ", " << pose[10] << ", " << pose[11] << ")\n";
        }
        if (drift > 0.05) {
          ++settle_moved;
        }
        max_settle_drift = std::max(max_settle_drift, drift);
      }
    }

    std::size_t pushed = 0;
    double max_push = 0.0;
    std::array<double, 3> character_position{at[0], at[1], 0.0};
    if (push) {
      const double length = std::hypot(direction[0], direction[1]);
      if (length < 1e-9) {
        throw std::runtime_error("--dir must not be zero");
      }
      const std::array<double, 3> unit{direction[0] / length, direction[1] / length, 0.0};
      dao::physics::CharacterDesc desc;
      desc.radius = 0.3;
      desc.height = 1.8;
      desc.position = {at[0], at[1], feet_z};
      auto character = world->add_character(desc);
      for (int step = 0; step < 120; ++step) {
        character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
      }
      for (int step = 0; step < walk_steps; ++step) {
        character->move(unit, speed, 1.0 / 60.0);
        world->step(1.0 / 60.0);
      }
      character_position = character->position();
      for (std::size_t i = 0; i < bodies.size(); ++i) {
        const auto pose = world->body_pose(bodies[i]);
        const double moved = std::hypot(pose[9] - settled[i][0], pose[10] - settled[i][1]);
        if (std::getenv("DAO_PROPS_DEBUG") != nullptr && moved > 0.05) {
          std::cerr << "push " << i << " tag=" << tags[i] << " moved=" << moved << " from ("
                    << settled[i][0] << ", " << settled[i][1] << ", " << settled[i][2]
                    << ") to (" << pose[9] << ", " << pose[10] << ", " << pose[11] << ")\n";
        }
        if (moved > 0.05) {
          ++pushed;
        }
        max_push = std::max(max_push, moved);
      }
    }

    const auto elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started);
    if (json_out) {
      Writer writer(true);
      writer.begin_object();
      writer.key("area");
      writer.value(area_name);
      writer.key("environment");
      writer.value(*area.layout);
      writer.key("placeables");
      writer.value(props.total);
      writer.key("resolved");
      writer.value(added.size());
      writer.key("missing_templates");
      writer.value(props.missing_templates);
      writer.key("missing_models");
      writer.value(props.missing_models);
      writer.key("missing_phy");
      writer.value(props.missing_phy);
      writer.key("shapes");
      writer.value(props.shapes);
      writer.key("digest");
      writer.value(digest_hex);
      writer.key("dynamic");
      writer.value(dynamic);
      writer.key("prop_bodies");
      writer.value(prop_bodies);
      writer.key("static_bodies");
      writer.value(static_bodies);
      writer.key("max_settle_drift");
      writer.value(max_settle_drift);
      writer.key("settle_moved");
      writer.value(settle_moved);
      if (push) {
        writer.key("pushed_props");
        writer.value(pushed);
        writer.key("max_push");
        writer.value(max_push);
        writer.key("character_position");
        writer.begin_array();
        writer.value(character_position[0]);
        writer.value(character_position[1]);
        writer.value(character_position[2]);
        writer.end_array();
      }
      writer.key("elapsed_s");
      writer.value(elapsed.count());
      writer.end_object();
      std::cout << writer.take() << '\n';
    } else {
      std::cout << *area.layout << '\t' << props.total << '\t' << added.size() << '\t'
                << props.shapes << '\t' << prop_bodies << '\t' << max_settle_drift << '\t'
                << digest_hex;
      if (push) {
        std::cout << '\t' << pushed << '\t' << max_push;
      }
      std::cout << '\n';
    }
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count() << " s\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "dao-physics-props: " << exception.what() << '\n';
    return 2;
  }
}
