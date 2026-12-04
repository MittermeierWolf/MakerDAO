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
#include "dao/world/mesh.hpp"
#include "dao/world/model.hpp"

namespace fs = std::filesystem;
using dao::content::ResourceManager;
using dao::content::ResourceManagerOptions;

namespace {

[[nodiscard]] std::string hex_digest(std::uint64_t value) {
  std::ostringstream text;
  text << std::hex << std::setw(16) << std::setfill('0') << value;
  return text.str();
}

/// Load the mesh referenced by an already-parsed hierarchy and assemble the
/// render model. Returns nullopt when the referenced mesh is absent or in
/// protected V2.2 content (such models are skipped, not errors).
[[nodiscard]] std::optional<dao::world::RenderModel> load_model(
    const ResourceManager& manager, const dao::world::ModelHierarchy& hierarchy) {
  const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
  if (!mesh_resolution.winner) {
    return std::nullopt;
  }
  const auto& mesh_candidate = *mesh_resolution.winner;
  if (mesh_candidate.version && *mesh_candidate.version == "V2.2") {
    return std::nullopt;
  }
  const auto msh_bytes = dao::content::read_entry_payload(
      manager.root() / mesh_candidate.container, mesh_candidate.name);
  const auto mesh = dao::world::parse_msh(msh_bytes, mesh_candidate.name);
  return dao::world::build_render_model(mesh, hierarchy);
}

[[nodiscard]] int scan(const ResourceManager& manager, bool verbose, std::size_t limit) {
  const auto started = std::chrono::steady_clock::now();
  std::uint64_t resources = 0;
  std::uint64_t readable = 0;
  std::uint64_t empty_hierarchy = 0;
  std::uint64_t unresolved_mesh = 0;
  std::uint64_t protected_v22 = 0;
  std::uint64_t errors = 0;
  for (const auto& name : manager.list_extension(".mmh")) {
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
      const auto mmh_bytes =
          dao::content::read_entry_payload(manager.root() / candidate.container, candidate.name);
      const auto hierarchy = dao::world::parse_mmh(mmh_bytes, candidate.name);
      if (hierarchy.mesh_name.empty()) {
        ++empty_hierarchy;
        continue;
      }
      const auto model = load_model(manager, hierarchy);
      if (!model) {
        ++unresolved_mesh;
        continue;
      }
      ++readable;
      if (verbose) {
        std::cout << candidate.container << '\t' << candidate.name << '\t' << model->name << '\t'
                  << model->submeshes.size() << '\t' << model->vertex_count() << '\t'
                  << model->triangle_count() << '\t' << hex_digest(model->digest) << '\n';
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
            << "empty_hierarchy\t" << empty_hierarchy << '\n'
            << "unresolved_mesh\t" << unresolved_mesh << '\n'
            << "protected_v22\t" << protected_v22 << '\n'
            << "errors\t" << errors << '\n'
            << "seconds\t" << std::fixed << std::setprecision(2) << seconds << '\n';
  return errors == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path target;
    fs::path msh_override;
    std::optional<std::string> resource;
    ResourceManagerOptions options;
    bool scan_mode = false;
    bool verbose = false;
    std::size_t limit = 0;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-model <file.mmh> [<file.msh>]\n"
                     "       dao-model <root> --scan [-v] [--limit <n>]\n"
                     "       dao-model <root> --resource <name.mmh>\n";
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
      } else if (msh_override.empty()) {
        msh_override = argument;
      } else {
        throw std::runtime_error("unexpected argument: " + std::string(argument));
      }
    }
    if (target.empty()) {
      throw std::runtime_error("missing model hierarchy file or installation root");
    }

    if (!scan_mode && !resource) {
      const auto mmh = dao::world::read_mmh(target);
      fs::path msh_path = msh_override.empty() ? target : fs::path(msh_override);
      if (msh_override.empty()) {
        msh_path.replace_extension(".msh");
      }
      const auto mesh = dao::world::read_msh(msh_path);
      const auto model = dao::world::build_render_model(mesh, mmh);
      std::cout << model.name << " submeshes=" << model.submeshes.size()
                << " vertices=" << model.vertex_count() << " triangles=" << model.triangle_count()
                << " digest=" << hex_digest(model.digest) << '\n';
      return 0;
    }

    ResourceManager manager(target, std::move(options));
    if (scan_mode) {
      return scan(manager, verbose, limit);
    }
    const auto resolution = manager.resolve(*resource);
    if (!resolution.winner) {
      throw dao::world::ModelError("model resource was not found: " + *resource);
    }
    const auto& candidate = *resolution.winner;
    if (candidate.version && *candidate.version == "V2.2") {
      throw dao::world::ModelError("model resource is in protected V2.2 content");
    }
    const auto mmh_bytes =
        dao::content::read_entry_payload(manager.root() / candidate.container, candidate.name);
    const auto hierarchy = dao::world::parse_mmh(mmh_bytes, candidate.name);
    if (hierarchy.mesh_name.empty()) {
      throw dao::world::ModelError("model resource is an empty hierarchy (no mesh reference)");
    }
    const auto model = load_model(manager, hierarchy);
    if (!model) {
      throw dao::world::ModelError("model resource references a missing mesh: " +
                                   hierarchy.mesh_name);
    }
    std::cout << model->name << " submeshes=" << model->submeshes.size()
              << " vertices=" << model->vertex_count() << " triangles=" << model->triangle_count()
              << " digest=" << hex_digest(model->digest) << '\n';
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "dao-model: " << error.what() << '\n';
    return 2;
  }
}
