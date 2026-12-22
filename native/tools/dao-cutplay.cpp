#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/world/area_collision.hpp"
#include "dao/world/area_objects.hpp"
#include "dao/world/area_scene.hpp"
#include "dao/world/cutscene.hpp"
#include "dao/world/cutscene_playback.hpp"
#include "dao/world/stage.hpp"

namespace fs = std::filesystem;
using dao::content::ResourceManager;
using dao::world::PlaybackSample;

namespace {

[[nodiscard]] std::string hex_digest(std::uint64_t value) {
  std::ostringstream text;
  text << std::hex << std::setw(16) << std::setfill('0') << value;
  return text.str();
}

[[nodiscard]] std::vector<double> parse_times(const std::string& text) {
  std::vector<double> times;
  std::size_t start = 0;
  while (start <= text.size()) {
    const auto comma = text.find(',', start);
    const auto piece = text.substr(start, comma == std::string::npos ? comma : comma - start);
    if (!piece.empty()) {
      times.push_back(std::stod(piece));
    }
    if (comma == std::string::npos) {
      break;
    }
    start = comma + 1;
  }
  return times;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    std::optional<std::string> cut_name;
    std::vector<double> times;
    std::array<double, 3> conversation_turn_offset{0.0, 0.0, 0.0};
    bool verbose = false;
    bool ground = false;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-cutplay <root> --cut <name.cut> [--time T] [--times T1,T2,...]"
                     " [--ground] [--verbose]\n";
        return 0;
      }
      if (argument == "--cut") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--cut requires a value");
        }
        cut_name = argv[++index];
      } else if (argument == "--time") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--time requires a value");
        }
        times.push_back(std::stod(argv[++index]));
      } else if (argument == "--times") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--times requires a value");
        }
        for (const double value : parse_times(argv[++index])) {
          times.push_back(value);
        }
      } else if (argument == "-v" || argument == "--verbose") {
        verbose = true;
      } else if (argument == "--ground") {
        ground = true;
      } else if (argument == "--conversation-turn-offset") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--conversation-turn-offset requires x,y,z");
        }
        const std::string text = argv[++index];
        if (std::sscanf(text.c_str(), "%lf,%lf,%lf", &conversation_turn_offset[0],
                        &conversation_turn_offset[1], &conversation_turn_offset[2]) != 3) {
          throw std::runtime_error("--conversation-turn-offset expects x,y,z");
        }
      } else if (argument.starts_with('-')) {
        throw std::runtime_error("unknown option: " + std::string(argument));
      } else if (root.empty()) {
        root = argument;
      } else {
        throw std::runtime_error("unexpected argument: " + std::string(argument));
      }
    }
    if (root.empty() || !cut_name) {
      throw std::runtime_error("missing root or --cut");
    }
    if (times.empty()) {
      times.push_back(0.0);
    }
    ResourceManager manager(root);
    std::string name = *cut_name;
    if (name.size() < 4 || name.substr(name.size() - 4) != ".cut") {
      name += ".cut";
    }
    const auto resolution = manager.resolve(name);
    if (!resolution.winner) {
      throw std::runtime_error("cutscene resource not found: " + name);
    }
    const auto& candidate = *resolution.winner;
    if (candidate.version && *candidate.version == "V2.2") {
      throw std::runtime_error("cutscene is in protected V2.2 content");
    }
    const auto scene = dao::world::parse_cut(manager.read_resolution(resolution), candidate.name);
    dao::world::Stage stage;
    const bool has_stage = dao::world::load_stage(manager, scene.stage, stage);
    const auto placement =
        dao::world::stage_world_placement(manager, scene.area, scene.stage);

    dao::world::GroundHeightQuery ground_height;
    std::optional<dao::world::AreaCollision> ground_collision;
    if (ground && !scene.area.empty()) {
      std::string area_entry = scene.area;
      const std::string lowered = [&] {
        std::string text = area_entry;
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char character) {
                         return static_cast<char>(std::tolower(character));
                       });
        return text;
      }();
      if (lowered.size() < 4 || lowered.substr(lowered.size() - 4) != ".are") {
        area_entry += ".are";
      }
      const auto area_resolution = manager.resolve(area_entry);
      if (area_resolution.winner) {
        try {
          const auto objects = dao::world::parse_area_objects(
              manager.read_resolution(area_resolution));
          if (objects.layout && !objects.layout->empty()) {
            const auto paths =
                dao::world::resolve_environment(*objects.layout, manager.root());
            dao::world::AreaCollisionOptions options;
            options.root = manager.root();
            ground_collision = dao::world::read_area_collision(paths.directory, options);
          }
        } catch (const std::exception& error) {
          std::cerr << "dao-cutplay: ground unavailable: " << error.what() << '\n';
        }
      }
      if (ground_collision) {
        ground_height = [&soup = ground_collision->soup](double x, double y,
                                                         double ceiling) {
          return dao::world::height_below(soup, x, y, ceiling);
        };
      }
    }

    std::cout << "area\t" << scene.area << '\n';
    std::cout << "stage\t" << scene.stage << '\n';
    if (has_stage) {
      std::cout << "stage_digest\t" << hex_digest(stage.digest) << '\n';
    }
    std::cout << "digest\t" << hex_digest(scene.digest) << '\n';
    for (const double time : times) {
      const PlaybackSample sample = dao::world::sample_playback(
          scene, time, has_stage ? &stage : nullptr, placement, ground_height, {},
          conversation_turn_offset);
      std::cout << "sample\t" << std::setprecision(10) << time << '\t'
                << hex_digest(sample.digest) << '\n';
      if (verbose) {
        std::cout << "  camera\t" << sample.camera_index << '\t'
                  << sample.camera_position[0] << '\t' << sample.camera_position[1] << '\t'
                  << sample.camera_position[2] << "\tfov\t" << sample.camera_fov << '\t'
                  << "turnOffset\t" << sample.conversation_camera_turn_offset[0] << '\t'
                  << sample.conversation_camera_turn_offset[1] << '\t'
                  << sample.conversation_camera_turn_offset[2] << '\n';
        for (const auto& actor : sample.actors) {
          std::cout << "  actor\t" << actor.index << '\t' << actor.tag << '\t'
                    << actor.position[0] << '\t' << actor.position[1] << '\t' << actor.position[2]
                    << '\t' << actor.orientation[0] << '\t' << actor.orientation[1] << '\t'
                    << actor.orientation[2] << '\t' << actor.orientation[3] << '\t' << "clips\t"
                    << actor.clips.size();
          for (const auto& clip : actor.clips) {
            std::cout << '\t' << clip.track_index << '\t' << clip.clip << '\t' << clip.clip_time
                      << '\t' << clip.weight;
          }
          std::cout << '\n';
        }
      }
    }
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "dao-cutplay: " << error.what() << '\n';
    return 1;
  }
}
