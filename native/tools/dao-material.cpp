#include <chrono>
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
#include "dao/world/material.hpp"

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
  std::uint64_t errors = 0;
  for (const auto& name : manager.list_extension(".mao")) {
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
      const auto material = dao::world::parse_mao(bytes, candidate.name);
      ++readable;
      if (verbose) {
        std::cout << candidate.container << '\t' << candidate.name << '\t' << material.name
                  << '\t' << material.textures.size() << '\t' << hex_digest(material.digest)
                  << '\n';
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
    fs::path target;
    std::optional<std::string> resource;
    ResourceManagerOptions options;
    bool scan_mode = false;
    bool verbose = false;
    std::size_t limit = 0;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-material <file.mao>\n"
                     "       dao-material <root> --scan [-v] [--limit <n>]\n"
                     "       dao-material <root> --resource <name.mao>\n";
        return 0;
      }
      if (argument == "--scan") {
        scan_mode = true;
      } else if (argument == "--limit") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--limit requires a value");
        }
        limit = std::stoul(argv[++index]);
      } else if (argument == "--resource") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--resource requires a resource name");
        }
        resource = argv[++index];
      } else if (argument == "--language") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--language requires a value");
        }
        options.language = argv[++index];
      } else if (argument == "-v" || argument == "--verbose") {
        verbose = true;
      } else if (argument.starts_with('-')) {
        throw std::runtime_error("unknown option: " + std::string(argument));
      } else if (target.empty()) {
        target = argument;
      } else {
        throw std::runtime_error("unexpected argument: " + std::string(argument));
      }
    }
    if (target.empty()) {
      throw std::runtime_error("missing material file or installation root");
    }

    if (!scan_mode && !resource) {
      const auto material = dao::world::read_mao(target);
      const auto* diffuse = material.diffuse_resname();
      std::cout << material.name << " material="
                << (material.materials.empty() ? "(none)" : material.materials[0])
                << " textures=" << material.textures.size()
                << " diffuse=" << (diffuse == nullptr ? "(none)" : *diffuse)
                << " digest=" << hex_digest(material.digest) << '\n';
      return 0;
    }

    ResourceManager manager(target, std::move(options));
    if (scan_mode) {
      return scan(manager, verbose, limit);
    }
    const auto resolution = manager.resolve(*resource);
    if (!resolution.winner) {
      throw dao::world::MaterialError("material resource was not found: " + *resource);
    }
    const auto& candidate = *resolution.winner;
    if (candidate.version && *candidate.version == "V2.2") {
      throw dao::world::MaterialError("material resource is in protected V2.2 content");
    }
    const auto bytes =
        dao::content::read_entry_payload(manager.root() / candidate.container, candidate.name);
    const auto material = dao::world::parse_mao(bytes, candidate.name);
    const auto* diffuse = material.diffuse_resname();
    std::cout << material.name << " material="
              << (material.materials.empty() ? "(none)" : material.materials[0])
              << " textures=" << material.textures.size()
              << " diffuse=" << (diffuse == nullptr ? "(none)" : *diffuse)
              << " digest=" << hex_digest(material.digest) << '\n';
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "dao-material: " << error.what() << '\n';
    return 2;
  }
}
