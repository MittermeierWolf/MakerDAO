#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "dao/content/container.hpp"
#include "dao/content/resource_manager.hpp"
#include "dao/world/actor_binding.hpp"
#include "dao/world/appearance.hpp"
#include "dao/world/body_parts.hpp"
#include "dao/world/area_objects.hpp"
#include "dao/world/cutscene.hpp"

namespace fs = std::filesystem;
using dao::content::ResourceManager;
using dao::world::ActorBinding;
using dao::world::AppearanceTable;
using dao::world::AreaTemplates;
using dao::world::BindingReason;
using dao::world::CutScene;

namespace {

[[nodiscard]] std::string hex_digest(std::uint64_t value) {
  std::ostringstream text;
  text << std::hex << std::setw(16) << std::setfill('0') << value;
  return text.str();
}

[[nodiscard]] AppearanceTable load_appearances(const ResourceManager& manager) {
  const auto resolution = manager.resolve("apr_base.gda");
  if (!resolution.winner) {
    throw std::runtime_error("apr_base.gda was not found");
  }
  return AppearanceTable::parse(manager.read_resolution(resolution), resolution.winner->name);
}

[[nodiscard]] AreaTemplates load_area(const ResourceManager& manager, std::string_view area) {
  const auto resolution = manager.resolve(area);
  if (!resolution.winner) {
    throw std::runtime_error("area " + std::string(area) + " was not found");
  }
  const auto objects = dao::world::parse_area_objects(manager.read_resolution(resolution));
  AreaTemplates templates;
  for (const auto& object : objects.objects) {
    if (object.tag && object.template_resref) {
      templates.emplace(*object.tag, *object.template_resref);
    }
  }
  return templates;
}

[[nodiscard]] CutScene load_cut(const ResourceManager& manager, const std::string& name) {
  const auto resolution = manager.resolve(name);
  if (!resolution.winner) {
    throw std::runtime_error("cutscene " + name + " was not found");
  }
  return dao::world::parse_cut(manager.read_resolution(resolution), resolution.winner->name);
}

void print_bindings(const std::vector<ActorBinding>& bindings) {
  for (const auto& binding : bindings) {
    const auto model = binding.appearance ? binding.appearance->model : std::string("-");
    std::cout << std::left << std::setw(30) << binding.tag << ' ' << std::setw(18)
              << dao::world::to_string(binding.reason) << ' ' << std::setw(12) << model << ' '
              << binding.meshes.size() << " meshes\n";
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: dao-actors <root> [--cut NAME] [--scan] [--limit N] [--verbose]"
                 " [--area RESREF]...\n";
    return 2;
  }
  const fs::path root = argv[1];
  std::optional<std::string> cut_name;
  bool scan = false;
  bool verbose = false;
  std::size_t limit = 0;
  std::vector<std::string> areas;
  for (int index = 2; index < argc; ++index) {
    const std::string argument = argv[index];
    if (argument == "--cut" && index + 1 < argc) {
      cut_name = argv[++index];
    } else if (argument == "--scan") {
      scan = true;
    } else if (argument == "--verbose") {
      verbose = true;
    } else if (argument == "--limit" && index + 1 < argc) {
      limit = static_cast<std::size_t>(std::stoul(argv[++index]));
    } else if (argument == "--area" && index + 1 < argc) {
      areas.emplace_back(argv[++index]);
    } else {
      std::cerr << "unknown argument: " << argument << '\n';
      return 2;
    }
  }

  try {
    const ResourceManager manager(root);
    const auto appearances = load_appearances(manager);
    dao::world::VariationTables variations(manager);
    AreaTemplates templates;
    for (const auto& area : areas) {
      for (const auto& [tag, template_name] : load_area(manager, area)) {
        templates.emplace(tag, template_name);
      }
    }

    if (cut_name) {
      const auto scene = load_cut(manager, *cut_name);
      const auto bindings =
          dao::world::bind_actors(scene, manager, appearances, templates, &variations);
      print_bindings(bindings);
      std::cout << "digest " << hex_digest(dao::world::binding_digest(bindings)) << '\n';
      return 0;
    }

    static_cast<void>(scan);
    std::uint64_t cuts = 0;
    std::uint64_t slots = 0;
    std::uint64_t bound = 0;
    std::uint64_t skipped = 0;
    std::uint64_t errors = 0;
    for (const auto& name : manager.list_extension(".cut")) {
      const auto resolution = manager.resolve(name);
      if (!resolution.winner) {
        continue;
      }
      if (resolution.winner->version && *resolution.winner->version == "V2.2") {
        ++skipped;
        continue;
      }
      try {
        const auto scene = dao::world::parse_cut(manager.read_resolution(resolution),
                                                 resolution.winner->name);
        const auto bindings =
            dao::world::bind_actors(scene, manager, appearances, templates, &variations);
        ++cuts;
        slots += bindings.size();
        std::size_t cut_bound = 0;
        for (const auto& binding : bindings) {
          if (binding.reason == BindingReason::bound) {
            ++cut_bound;
          }
        }
        bound += cut_bound;
        if (verbose) {
          std::cout << resolution.winner->container << '\t' << resolution.winner->name << '\t'
                    << bindings.size() << '\t' << cut_bound << '\t'
                    << hex_digest(dao::world::binding_digest(bindings)) << '\n';
        }
        if (limit != 0 && cuts >= limit) {
          break;
        }
      } catch (const std::exception& error) {
        ++errors;
        std::cerr << "error\t" << resolution.winner->name << '\t' << error.what() << '\n';
      }
    }
    std::cout << "cuts " << cuts << ", slots " << slots << ", bound " << bound
              << ", protected " << skipped << ", errors " << errors << '\n';
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n';
    return 1;
  }
}
