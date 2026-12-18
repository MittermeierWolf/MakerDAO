#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "dao/content/container.hpp"
#include "dao/content/resource_manager.hpp"
#include "dao/world/cutscene.hpp"

namespace fs = std::filesystem;
using dao::content::ResourceManager;
using dao::content::ResourceManagerOptions;

namespace {

[[nodiscard]] std::string hex_digest(std::uint64_t value) {
  std::ostringstream text;
  text << std::hex << std::setw(16) << std::setfill('0') << value;
  return text.str();
}

[[nodiscard]] std::size_t track_count(const dao::world::CutScene& scene) {
  std::size_t total = 0;
  for (const auto& actor : scene.actors) {
    total += actor.tracks.size();
  }
  return total;
}

[[nodiscard]] int scan(const ResourceManager& manager, bool verbose, std::size_t limit) {
  const auto started = std::chrono::steady_clock::now();
  std::uint64_t resources = 0;
  std::uint64_t readable = 0;
  std::uint64_t protected_v22 = 0;
  std::uint64_t errors = 0;
  for (const auto& name : manager.list_extension(".cut")) {
    ++resources;
    const auto resolution = manager.resolve(name);
    if (!resolution.winner) {
      continue;
    }
    const auto& candidate = *resolution.winner;
    if (candidate.version && *candidate.version == "V2.2") {
      ++protected_v22;
      continue;
    }
    try {
      const auto bytes =
          dao::content::read_entry_payload(manager.root() / candidate.container, candidate.name);
      const auto scene = dao::world::parse_cut(bytes, candidate.name);
      ++readable;
      if (verbose) {
        std::cout << candidate.container << '\t' << candidate.name << '\t' << scene.end_script << '\t'
                  << scene.actors.size() << '\t' << track_count(scene) << '\t'
                  << hex_digest(scene.digest) << '\n';
      }
      if (limit != 0 && readable >= limit) {
        break;
      }
    } catch (const std::exception& error) {
      ++errors;
      std::cerr << "error\t" << candidate.container << '\t' << candidate.name << '\t' << error.what()
                << '\n';
    }
  }
  const auto seconds =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  std::cerr << "resources\t" << resources << '\n'
            << "readable\t" << readable << '\n'
            << "protected_v22\t" << protected_v22 << '\n'
            << "errors\t" << errors << '\n'
            << "seconds\t" << std::fixed << std::setprecision(2) << seconds << '\n';
  return errors == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    std::optional<std::string> cut_name;
    ResourceManagerOptions options;
    bool scan_mode = false;
    bool verbose = false;
    std::size_t limit = 0;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-cut <root> --cut <name.cut> [--verbose]\n"
                     "       dao-cut <root> --scan [-v] [--limit <n>]\n";
        return 0;
      }
      if (argument == "--scan") {
        scan_mode = true;
      } else if (argument == "--limit") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--limit requires a value");
        }
        limit = std::stoul(argv[++index]);
      } else if (argument == "--cut") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--cut requires a resource name");
        }
        cut_name = argv[++index];
      } else if (argument == "-v" || argument == "--verbose") {
        verbose = true;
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
    ResourceManager manager(root, std::move(options));
    if (scan_mode) {
      return scan(manager, verbose, limit);
    }
    if (!cut_name) {
      throw std::runtime_error("missing --cut or --scan");
    }
    const auto resolution = manager.resolve(*cut_name);
    if (!resolution.winner) {
      throw std::runtime_error("cutscene resource not found: " + *cut_name);
    }
    const auto& candidate = *resolution.winner;
    if (candidate.version && *candidate.version == "V2.2") {
      throw std::runtime_error("cutscene is in protected V2.2 content");
    }
    const auto bytes =
        dao::content::read_entry_payload(manager.root() / candidate.container, candidate.name);
    const auto scene = dao::world::parse_cut(bytes, candidate.name);
    std::cout << (scene.end_script.empty() ? candidate.name : scene.end_script) << '\t'
              << "cub=" << scene.cub << '\t' << "duration=" << scene.duration
              << "\tactors=" << scene.actors.size() << "\ttracks=" << track_count(scene)
              << "\tdigest=" << hex_digest(scene.digest) << '\n';
    if (verbose) {
      for (const auto& actor : scene.actors) {
        std::cout << "  " << actor.tag << '\t' << actor.template_name << "\ttracks="
                  << actor.tracks.size() << '\n';
        for (const auto& track : actor.tracks) {
          std::size_t points = 0;
          for (const auto& curve : track.curves) {
            points += curve.points.size();
          }
          std::cout << "    type=" << track.type_id << "\t[" << track.start << ',' << track.end
                    << "]\tcurves=" << track.curves.size() << "\tpoints=" << points << '\t'
                    << track.name << '\n';
        }
      }
    }
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "dao-cut: " << error.what() << '\n';
    return 2;
  }
}
