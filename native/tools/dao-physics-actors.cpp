// Load the real placed creatures of one area into the Jolt world as dynamic
// bodies built from the capsules of their body-part `.phy` files, then let a
// CharacterVirtual walk into them. This is the "real actors" proof of stage 5:
// the actors are the game data, not a synthetic capsule.
//
// Usage: dao-physics-actors <root> --area <are-name> [--at X Y] [--dir DX DY]
//                            [--steps N] [--push] [--json]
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
#include <map>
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
#include "dao/world/actor_collision.hpp"
#include "dao/world/appearance.hpp"
#include "dao/world/area_collision.hpp"
#include "dao/world/area_objects.hpp"
#include "dao/world/body_parts.hpp"

namespace fs = std::filesystem;
using dao::json::Writer;

namespace {

[[nodiscard]] std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

/// FNV-1a64 over the resolved actor collision, matching
/// ``native/tools/compare_physics_actors.py``.
[[nodiscard]] std::uint64_t actor_digest(
    const std::vector<const dao::world::ActorCollision*>& actors) {
  dao::hash::Fnv1a64 hasher;
  hasher.u32(static_cast<std::uint32_t>(actors.size()));
  for (const auto* actor : actors) {
    hasher.str(actor->tag);
    hasher.str(actor->template_resref);
    for (const double value : actor->pose) {
      hasher.f64(value);
    }
    hasher.u32(static_cast<std::uint32_t>(actor->primitives.size()));
    for (const auto& primitive : actor->primitives) {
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
    int walk_steps = 240;
    int settle_steps = 60;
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
        std::cout << "usage: dao-physics-actors <root> --area <are-name> [--tag TEXT] [--at X Y]"
                     " [--dir DX DY] [--feet-z Z] [--speed S] [--settle N] [--steps N]"
                     " [--push] [--json]\n";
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
    const auto appearance_resolution = manager.resolve("apr_base.gda");
    if (appearance_resolution.missing()) {
      throw std::runtime_error("apr_base.gda not found");
    }
    const auto appearances = dao::world::AppearanceTable::parse(
        manager.read_resolution(appearance_resolution), "apr_base.gda");
    dao::world::VariationTables variations(manager);
    const auto actors =
        dao::world::read_actor_collisions(area, manager, appearances, variations);

    std::vector<dao::physics::World::BodyId> bodies;
    std::vector<std::array<double, 3>> initial;
    std::vector<std::string> tags;
    std::vector<const dao::world::ActorCollision*> added;
    bodies.reserve(actors.actors.size());
    initial.reserve(actors.actors.size());
    for (const auto& actor : actors.actors) {
      if (!tag_filter.empty() && actor.tag.find(tag_filter) == std::string::npos) {
        continue;
      }
      const auto id = dao::physics::add_actor_collision(*world, actor);
      if (id != dao::physics::World::kInvalid) {
        bodies.push_back(id);
        initial.push_back({actor.pose[9], actor.pose[10], actor.pose[11]});
        tags.push_back(actor.tag);
        added.push_back(&actor);
      }
    }
    std::ostringstream digest_stream;
    digest_stream << std::hex << std::setw(16) << std::setfill('0') << actor_digest(added);
    const std::string digest_hex = digest_stream.str();
    if (std::getenv("DAO_ACTORS_DEBUG") != nullptr && !added.empty()) {
      const auto* first = added.front();
      std::cerr << std::setprecision(17) << "dbg actor " << first->tag << " " << first->primitives.size()
                << " pose " << first->pose[9] << " " << first->pose[10] << " " << first->pose[11];
      if (!first->primitives.empty()) {
        const auto& prim = first->primitives.front();
        std::cerr << " prim " << prim.kind << " r=" << prim.radius << " h=" << prim.height
                  << " p0=" << prim.pose[0] << " p1=" << prim.pose[1] << " p2=" << prim.pose[2]
                  << " t=" << prim.pose[9] << " " << prim.pose[10] << " " << prim.pose[11];
      }
      std::cerr << '\n';
    }

    // Settle: the actors are placed on the floor by the ARE; they should not
    // sink or fall through the static geometry.
    for (int step = 0; step < settle_steps; ++step) {
      world->step(1.0 / 60.0);
    }
    std::vector<std::array<double, 3>> settled;
    settled.reserve(bodies.size());
    double max_settle_drift = 0.0;
    std::size_t settle_moved = 0;
    for (std::size_t i = 0; i < bodies.size(); ++i) {
      const auto pose = world->body_pose(bodies[i]);
      settled.push_back({pose[9], pose[10], pose[11]});
      const double drift = std::hypot(pose[9] - initial[i][0], pose[10] - initial[i][1]);
      if (std::getenv("DAO_ACTORS_DEBUG") != nullptr && drift > 0.05) {
        std::cerr << "settle " << i << " tag=" << tags[i] << " drift=" << drift
                  << " from (" << initial[i][0] << ", " << initial[i][1] << ", " << initial[i][2]
                  << ") to (" << pose[9] << ", " << pose[10] << ", " << pose[11] << ")\n";
      }
      if (drift > 0.05) {
        ++settle_moved;
      }
      max_settle_drift = std::max(max_settle_drift, drift);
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
      // Drop the character onto the floor first.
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
        const double moved =
            std::hypot(pose[9] - settled[i][0], pose[10] - settled[i][1]);
        if (std::getenv("DAO_ACTORS_DEBUG") != nullptr && moved > 0.05) {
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
      writer.key("creatures");
      writer.value(actors.creatures);
      writer.key("missing_templates");
      writer.value(actors.missing_templates);
      writer.key("missing_phy");
      writer.value(actors.missing_phy);
      writer.key("shapes");
      writer.value(actors.shapes);
      writer.key("digest");
      writer.value(digest_hex);
      writer.key("actor_bodies");
      writer.value(bodies.size());
      writer.key("static_bodies");
      writer.value(static_bodies);
      writer.key("max_settle_drift");
      writer.value(max_settle_drift);
      writer.key("settle_moved");
      writer.value(settle_moved);
      if (push) {
        writer.key("pushed_actors");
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
      std::cout << *area.layout << '\t' << actors.creatures << '\t' << actors.actors.size()
                << '\t' << actors.shapes << '\t' << bodies.size() << '\t' << max_settle_drift
                << '\t' << digest_hex;
      if (push) {
        std::cout << '\t' << pushed << '\t' << max_push;
      }
      std::cout << '\n';
    }
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count() << " s\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "dao-physics-actors: " << exception.what() << '\n';
    return 2;
  }
}
