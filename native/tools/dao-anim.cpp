#include <algorithm>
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
#include "dao/world/animation.hpp"

namespace fs = std::filesystem;
using dao::content::ResourceManager;
using dao::content::ResourceManagerOptions;

namespace {

[[nodiscard]] std::string hex_digest(std::uint64_t value) {
  std::ostringstream text;
  text << std::hex << std::setw(16) << std::setfill('0') << value;
  return text.str();
}

[[nodiscard]] int scan(const ResourceManager& manager, bool verbose, std::size_t limit) {
  const auto started = std::chrono::steady_clock::now();
  std::uint64_t resources = 0;
  std::uint64_t readable = 0;
  std::uint64_t protected_v22 = 0;
  std::uint64_t unsupported = 0;
  std::uint64_t errors = 0;
  for (const auto& name : manager.list_extension(".ani")) {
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
      const auto animation = dao::world::parse_ani(bytes, candidate.name);
      ++readable;
      if (verbose) {
        std::cout << candidate.container << '\t' << candidate.name << '\t' << animation.name << '\t'
                  << animation.channels.size() << '\t' << hex_digest(animation.digest) << '\n';
      }
      if (limit != 0 && readable >= limit) {
        break;
      }
    } catch (const dao::world::UnsupportedAnimation&) {
      ++unsupported;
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
            << "unsupported_64\t" << unsupported << '\n'
            << "errors\t" << errors << '\n'
            << "seconds\t" << std::fixed << std::setprecision(2) << seconds << '\n';
  return errors == 0 ? 0 : 1;
}

[[nodiscard]] int scan_evt(const ResourceManager& manager, bool verbose, std::size_t limit) {
  const auto started = std::chrono::steady_clock::now();
  std::uint64_t resources = 0;
  std::uint64_t readable = 0;
  std::uint64_t protected_v22 = 0;
  std::uint64_t errors = 0;
  for (const auto& name : manager.list_extension(".evt")) {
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
      const auto events = dao::world::parse_evt(bytes, candidate.name);
      ++readable;
      if (verbose) {
        std::cout << candidate.container << '\t' << candidate.name << '\t' << events.events.size()
                  << '\t' << hex_digest(events.digest) << '\n';
      }
      if (limit != 0 && readable >= limit) {
        break;
      }
    } catch (const std::exception& error) {
      ++errors;
      std::cerr << "error\t" << candidate.container << '\t' << candidate.name << '\t'
                << error.what() << '\n';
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
    std::optional<std::string> anim_name;
    ResourceManagerOptions options;
    bool scan_mode = false;
    bool scan_evt_mode = false;
    bool verbose = false;
    std::size_t limit = 0;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-anim <root> --anim <name.ani>\n"
                     "       dao-anim <root> --scan [-v] [--limit <n>]\n"
                     "       dao-anim <root> --scan-evt [-v] [--limit <n>]\n";
        return 0;
      }
      if (argument == "--scan") {
        scan_mode = true;
      } else if (argument == "--scan-evt") {
        scan_evt_mode = true;
      } else if (argument == "--limit") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--limit requires a value");
        }
        limit = std::stoul(argv[++index]);
      } else if (argument == "--anim") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--anim requires a resource name");
        }
        anim_name = argv[++index];
      } else if (argument == "--language") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--language requires a value");
        }
        options.language = argv[++index];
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
    if (scan_evt_mode) {
      return scan_evt(manager, verbose, limit);
    }
    if (!anim_name) {
      throw std::runtime_error("missing --anim or --scan");
    }
    const auto resolution = manager.resolve(*anim_name);
    if (!resolution.winner) {
      throw std::runtime_error("animation resource not found: " + *anim_name);
    }
    const auto& candidate = *resolution.winner;
    if (candidate.version && *candidate.version == "V2.2") {
      throw std::runtime_error("animation is in protected V2.2 content");
    }
    const auto bytes =
        dao::content::read_entry_payload(manager.root() / candidate.container, candidate.name);
    const auto animation = dao::world::parse_ani(bytes, candidate.name);
    std::cout << animation.name << '\t' << "length=" << animation.length
              << "\tchannels=" << animation.channels.size()
              << "\tdigest=" << hex_digest(animation.digest) << '\n';
    if (verbose) {
      for (const auto& channel : animation.channels) {
        std::cout << "  " << channel.name << '\t'
                  << (channel.rotation ? "rotation" : "translation") << '\t' << "frames="
                  << channel.keyframes.size() << '\n';
        for (const auto& keyframe : channel.keyframes) {
          std::cout << "    " << keyframe.raw_time;
          const int components = channel.rotation ? 4 : 3;
          for (int component = 0; component < components; ++component) {
            std::cout << '\t' << std::setprecision(17) << keyframe.value[component];
          }
          std::cout << '\n';
        }
      }
    }
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "dao-anim: " << error.what() << '\n';
    return 2;
  }
}
