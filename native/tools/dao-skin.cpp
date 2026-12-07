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
#include <vector>

#include "dao/content/container.hpp"
#include "dao/content/resource_manager.hpp"
#include "dao/hash/fnv1a.hpp"
#include "dao/world/mesh.hpp"
#include "dao/world/model.hpp"
#include "dao/world/skinning.hpp"

namespace fs = std::filesystem;
using dao::content::ResourceManager;
using dao::content::ResourceManagerOptions;

namespace {

[[nodiscard]] std::string hex_digest(std::uint64_t value) {
  std::ostringstream text;
  text << std::hex << std::setw(16) << std::setfill('0') << value;
  return text.str();
}

/// FNV-1a64 over sub-mesh names, vertex counts and the bind-pose and demo-pose
/// deformed positions; the Python oracle computes the same digest.
[[nodiscard]] std::uint64_t skin_digest(const dao::world::RenderModel& model,
                                        const dao::world::SkinData& skin,
                                        const dao::world::ModelHierarchy& hierarchy,
                                        const dao::world::Skeleton& skeleton) {
  const auto bind = dao::world::deform(model, skin, hierarchy, skeleton);
  const auto demo_worlds =
      dao::world::node_world_poses(skeleton, dao::world::demo_pose_local(skeleton));
  const auto demo = dao::world::deform(model, skin, hierarchy, skeleton, demo_worlds);
  dao::hash::Fnv1a64 digest;
  const std::size_t count = std::min(bind.size(), demo.size());
  for (std::size_t index = 0; index < count; ++index) {
    digest.str(model.submeshes[index].name);
    digest.u32(static_cast<std::uint32_t>(bind[index].size() / 3));
    digest.add(std::as_bytes(std::span<const float>(bind[index])));
    digest.add(std::as_bytes(std::span<const float>(demo[index])));
  }
  return digest.value();
}

struct LoadedModel {
  dao::world::ModelHierarchy hierarchy;
  dao::world::Skeleton skeleton;
  dao::world::Mesh mesh;
  dao::world::SkinData skin;
  dao::world::RenderModel model;
};

[[nodiscard]] LoadedModel load(const ResourceManager& manager, const std::string& name) {
  const auto resolution = manager.resolve(name);
  if (!resolution.winner) {
    throw dao::world::ModelError("model resource was not found: " + name);
  }
  const auto& candidate = *resolution.winner;
  if (candidate.version && *candidate.version == "V2.2") {
    throw dao::world::ModelError("model resource is in protected V2.2 content: " + name);
  }
  const auto mmh_bytes =
      dao::content::read_entry_payload(manager.root() / candidate.container, candidate.name);
  LoadedModel loaded;
  loaded.hierarchy = dao::world::parse_mmh(mmh_bytes, candidate.name);
  loaded.skeleton = dao::world::parse_skeleton(mmh_bytes, candidate.name);
  const auto mesh_resolution = manager.resolve(loaded.hierarchy.mesh_name);
  if (!mesh_resolution.winner) {
    throw dao::world::ModelError("mesh resource was not found: " + loaded.hierarchy.mesh_name);
  }
  const auto& mesh_candidate = *mesh_resolution.winner;
  if (mesh_candidate.version && *mesh_candidate.version == "V2.2") {
    throw dao::world::ModelError("mesh resource is in protected V2.2 content: " +
                                 loaded.hierarchy.mesh_name);
  }
  const auto msh_bytes =
      dao::content::read_entry_payload(manager.root() / mesh_candidate.container, mesh_candidate.name);
  loaded.mesh = dao::world::parse_msh(msh_bytes, mesh_candidate.name);
  loaded.skin = dao::world::read_skin_data(loaded.mesh);
  loaded.model = dao::world::build_render_model(loaded.mesh, loaded.hierarchy);
  return loaded;
}

[[nodiscard]] int scan(const ResourceManager& manager, bool verbose, std::size_t limit) {
  const auto started = std::chrono::steady_clock::now();
  std::uint64_t resources = 0;
  std::uint64_t readable = 0;
  std::uint64_t static_models = 0;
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
      const auto skeleton = dao::world::parse_skeleton(mmh_bytes, candidate.name);
      if (skeleton.bone_count == 0) {
        ++static_models;
        continue;
      }
      if (hierarchy.mesh_name.empty()) {
        ++unresolved_mesh;
        continue;
      }
      const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
      if (!mesh_resolution.winner || (mesh_resolution.winner->version &&
                                      *mesh_resolution.winner->version == "V2.2")) {
        ++unresolved_mesh;
        continue;
      }
      const auto& mesh_candidate = *mesh_resolution.winner;
      const auto msh_bytes = dao::content::read_entry_payload(manager.root() / mesh_candidate.container,
                                                             mesh_candidate.name);
      const auto mesh = dao::world::parse_msh(msh_bytes, mesh_candidate.name);
      const auto skin = dao::world::read_skin_data(mesh);
      const auto model = dao::world::build_render_model(mesh, hierarchy);
      const auto digest = skin_digest(model, skin, hierarchy, skeleton);
      ++readable;
      if (verbose) {
        std::cout << candidate.container << '\t' << candidate.name << '\t' << skeleton.bone_count
                  << '\t' << skeleton.nodes.size() << '\t' << model.submeshes.size() << '\t'
                  << model.vertex_count() << '\t' << hex_digest(digest) << '\n';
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
            << "static_models\t" << static_models << '\n'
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
    std::optional<std::string> model_name;
    ResourceManagerOptions options;
    bool scan_mode = false;
    bool verbose = false;
    std::size_t limit = 0;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-skin <root> --model <name.mmh>\n"
                     "       dao-skin <root> --scan [-v] [--limit <n>]\n";
        return 0;
      }
      if (argument == "--scan") {
        scan_mode = true;
      } else if (argument == "--limit") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--limit requires a value");
        }
        limit = std::stoul(argv[++index]);
      } else if (argument == "--model") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--model requires a resource name");
        }
        model_name = argv[++index];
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
      throw std::runtime_error("missing installation root");
    }
    ResourceManager manager(target, std::move(options));
    if (scan_mode) {
      return scan(manager, verbose, limit);
    }
    if (!model_name) {
      throw std::runtime_error("missing --model or --scan");
    }
    const auto loaded = load(manager, *model_name);
    const auto bind = dao::world::deform(loaded.model, loaded.skin, loaded.hierarchy, loaded.skeleton);
    const auto demo_worlds = dao::world::node_world_poses(
        loaded.skeleton, dao::world::demo_pose_local(loaded.skeleton));
    const auto demo = dao::world::deform(loaded.model, loaded.skin, loaded.hierarchy,
                                         loaded.skeleton, demo_worlds);
    dao::hash::Fnv1a64 digest;
    const std::size_t count = std::min(bind.size(), demo.size());
    for (std::size_t index = 0; index < count; ++index) {
      digest.str(loaded.model.submeshes[index].name);
      digest.u32(static_cast<std::uint32_t>(bind[index].size() / 3));
      digest.add(std::as_bytes(std::span<const float>(bind[index])));
      digest.add(std::as_bytes(std::span<const float>(demo[index])));
    }
    std::cout << loaded.hierarchy.name << "\tbones=" << loaded.skeleton.bone_count
              << "\tsubmeshes=" << loaded.model.submeshes.size()
              << "\tvertices=" << loaded.model.vertex_count()
              << "\tdigest=" << hex_digest(digest.value()) << '\n';
    if (verbose && !bind.empty() && bind[0].size() >= 3) {
      std::cout << "bind0\t" << bind[0][0] << '\t' << bind[0][1] << '\t' << bind[0][2] << '\n'
                << "demo0\t" << demo[0][0] << '\t' << demo[0][1] << '\t' << demo[0][2] << '\n';
    }
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "dao-skin: " << error.what() << '\n';
    return 2;
  }
}
