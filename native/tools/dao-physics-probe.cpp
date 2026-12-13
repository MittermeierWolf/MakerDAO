#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/resource_index.hpp"
#include "dao/hash/fnv1a.hpp"
#include "dao/json/writer.hpp"
#include "dao/physics/opf_scene.hpp"
#include "dao/world/area_collision.hpp"

namespace fs = std::filesystem;
using dao::hash::Fnv1a64;
using dao::json::Writer;
using dao::physics::CollisionScene;
using dao::physics::Pose;

namespace {

[[nodiscard]] fs::path resolve_root(const fs::path& root) {
  std::error_code error;
  const auto absolute = fs::absolute(root, error);
  if (error) {
    return root;
  }
  const auto canonical = fs::weakly_canonical(absolute, error);
  return error ? absolute : canonical;
}

[[nodiscard]] std::string relative_to(const fs::path& path, const fs::path& root) {
  const auto relative = path.lexically_relative(root);
  if (relative.empty()) {
    return path.generic_string();
  }
  return relative.generic_string();
}

// Resolve the target the same way the oracle does: a bare environment name
// resolves under ``packages/core/env``; a path (directory, .arl or .opf) is
// resolved relative to the root when it is not absolute.
[[nodiscard]] fs::path resolve_target(const fs::path& root, const std::string& target) {
  std::error_code error;
  fs::path path(target);
  const bool has_separator =
      target.find('/') != std::string::npos || target.find('\\') != std::string::npos;
  if (!has_separator && path.extension().empty() && !fs::is_directory(path, error)) {
    error.clear();
    const auto environment = root / "packages" / "core" / "env" / target;
    if (fs::is_directory(environment, error)) {
      error.clear();
      return fs::weakly_canonical(environment, error);
    }
  }
  if (path.is_relative()) {
    const auto under_root = root / path;
    if (fs::exists(under_root, error)) {
      error.clear();
      path = under_root;
    }
  }
  const auto canonical = fs::weakly_canonical(path, error);
  return error ? path : canonical;
}

// --- digest --------------------------------------------------------------

void hash_optional_number(Fnv1a64& hasher, const std::optional<double>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    hasher.f64(*value);
  }
}

void hash_optional_integer(Fnv1a64& hasher, const std::optional<std::int64_t>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    hasher.i64(*value);
  }
}

void hash_optional_array3(Fnv1a64& hasher,
                          const std::optional<std::array<double, 3>>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    for (const auto component : *value) {
      hasher.f64(component);
    }
  }
}

void hash_pose(Fnv1a64& hasher, const Pose& pose) {
  for (const auto component : pose) {
    hasher.f64(component);
  }
}

void hash_f32_span(Fnv1a64& hasher, const std::vector<float>& values) {
  hasher.u32(static_cast<std::uint32_t>(values.size()));
  for (const auto value : values) {
    hasher.f32(value);
  }
}

void hash_u32_span(Fnv1a64& hasher, const std::vector<std::uint32_t>& values) {
  hasher.u32(static_cast<std::uint32_t>(values.size()));
  for (const auto value : values) {
    hasher.u32(value);
  }
}

void hash_i32_span(Fnv1a64& hasher, const std::vector<std::int32_t>& values) {
  hasher.u32(static_cast<std::uint32_t>(values.size()));
  for (const auto value : values) {
    hasher.u32(static_cast<std::uint32_t>(value));
  }
}

void hash_static_scene(Fnv1a64& hasher, const CollisionScene& scene,
                       const std::string& relative_path) {
  hasher.str(relative_path);

  hasher.u32(static_cast<std::uint32_t>(scene.meshes.size()));
  for (const auto& [id, mesh] : scene.meshes) {
    hasher.str(id);
    hash_f32_span(hasher, mesh.points);
    hash_i32_span(hasher, mesh.triangles);
  }

  hasher.u32(static_cast<std::uint32_t>(scene.actors.size()));
  for (const auto& actor : scene.actors) {
    hasher.str(actor.actor_id);
    hasher.str(actor.name);
    hash_pose(hasher, actor.pose);
    hasher.u32(static_cast<std::uint32_t>(actor.meshes.size()));
    for (const auto& instance : actor.meshes) {
      hasher.str(instance.mesh_id);
      hash_pose(hasher, instance.pose);
      hash_optional_integer(hasher, instance.group);
    }
    hasher.u32(static_cast<std::uint32_t>(actor.primitives.size()));
    for (const auto& primitive : actor.primitives) {
      hasher.str(dao::physics::to_string(primitive.kind));
      hasher.str(primitive.actor);
      hash_optional_integer(hasher, primitive.group);
      hash_pose(hasher, primitive.pose);
      hash_optional_number(hasher, primitive.radius);
      hash_optional_number(hasher, primitive.height);
      hash_optional_array3(hasher, primitive.dimensions);
    }
  }
}

[[nodiscard]] std::uint64_t digest(const dao::world::AreaCollision& collision,
                                   const std::optional<CollisionScene>& static_scene,
                                   const fs::path& root) {
  Fnv1a64 hasher;
  hasher.str(collision.environment);
  hasher.u8(collision.area ? 1 : 0);
  if (collision.area) {
    hasher.str(*collision.area);
  }

  hasher.u8(static_scene ? 1 : 0);
  if (static_scene) {
    hash_static_scene(hasher, *static_scene,
                      relative_to(*collision.static_path, root));
  }

  hasher.u32(static_cast<std::uint32_t>(collision.models.size()));
  for (const auto& instance : collision.models) {
    hasher.str(instance.room);
    hasher.str(instance.model);
    hasher.str(instance.entry);
    hasher.str(relative_to(instance.container, root));
    hash_pose(hasher, instance.collision.pose);
    hasher.u32(static_cast<std::uint32_t>(instance.collision.meshes.size()));
    for (const auto& mesh : instance.collision.meshes) {
      hash_f32_span(hasher, mesh.vertices);
      hash_u32_span(hasher, mesh.triangles);
      hasher.u32(mesh.flags);
    }
    hasher.u32(static_cast<std::uint32_t>(instance.collision.primitives.size()));
    for (const auto& primitive : instance.collision.primitives) {
      hasher.str(primitive.kind);
      hash_pose(hasher, primitive.pose);
      hash_optional_number(hasher, primitive.radius);
      hash_optional_number(hasher, primitive.height);
      hash_optional_array3(hasher, primitive.dimensions);
    }
    hash_optional_array3(hasher, instance.collision.bounds_min);
    hash_optional_array3(hasher, instance.collision.bounds_max);
  }

  hasher.u32(static_cast<std::uint32_t>(collision.missing.size()));
  for (const auto& name : collision.missing) {
    hasher.str(name);
  }
  return hasher.value();
}

// --- JSON ----------------------------------------------------------------

void write_pose(Writer& writer, const Pose& pose) {
  writer.begin_array();
  for (const auto component : pose) {
    writer.value(component);
  }
  writer.end_array();
}

void write_optional_number(Writer& writer, const std::optional<double>& value) {
  if (value) {
    writer.value(*value);
  } else {
    writer.null();
  }
}

void write_optional_array3(Writer& writer,
                           const std::optional<std::array<double, 3>>& value) {
  if (!value) {
    writer.null();
    return;
  }
  writer.begin_array();
  for (const auto component : *value) {
    writer.value(component);
  }
  writer.end_array();
}

void write_optional_integer(Writer& writer, const std::optional<std::int64_t>& value) {
  if (value) {
    writer.value(*value);
  } else {
    writer.null();
  }
}

void write_f32_array(Writer& writer, const std::vector<float>& values) {
  writer.begin_array();
  for (const auto value : values) {
    writer.value(static_cast<double>(value));
  }
  writer.end_array();
}

void write_u32_array(Writer& writer, const std::vector<std::uint32_t>& values) {
  writer.begin_array();
  for (const auto value : values) {
    writer.value(static_cast<std::int64_t>(value));
  }
  writer.end_array();
}

void write_i32_array(Writer& writer, const std::vector<std::int32_t>& values) {
  writer.begin_array();
  for (const auto value : values) {
    writer.value(static_cast<std::int64_t>(value));
  }
  writer.end_array();
}

void write_static(Writer& writer, const CollisionScene& scene,
                  const std::string& relative_path, bool vertices) {
  writer.begin_object();
  writer.key("path");
  writer.value(relative_path);

  std::size_t vertex_count = 0;
  std::size_t triangle_count = 0;
  std::map<std::string, std::size_t> kinds;
  for (const auto& [id, mesh] : scene.meshes) {
    vertex_count += mesh.points.size() / 3;
    triangle_count += mesh.triangles.size() / 3;
  }
  for (const auto& actor : scene.actors) {
    kinds["triangle_mesh"] += actor.meshes.size();
    for (const auto& primitive : actor.primitives) {
      kinds[std::string(dao::physics::to_string(primitive.kind))] += 1;
    }
  }

  writer.key("meshes");
  writer.value(scene.meshes.size());
  writer.key("vertices");
  writer.value(vertex_count);
  writer.key("triangles");
  writer.value(triangle_count);
  writer.key("actors");
  writer.value(scene.actors.size());

  writer.key("shapes");
  writer.begin_object();
  for (const auto& [kind, count] : kinds) {
    writer.key(kind);
    writer.value(count);
  }
  writer.end_object();

  writer.key("actor_list");
  writer.begin_array();
  for (const auto& actor : scene.actors) {
    writer.begin_object();
    writer.key("id");
    writer.value(actor.actor_id);
    writer.key("name");
    writer.value(actor.name);
    writer.key("pose");
    write_pose(writer, actor.pose);
    writer.key("shapes");
    writer.begin_array();
    for (const auto& instance : actor.meshes) {
      writer.begin_object();
      writer.key("kind");
      writer.value(std::string_view{"triangle_mesh"});
      writer.key("group");
      write_optional_integer(writer, instance.group);
      writer.key("pose");
      write_pose(writer, instance.pose);
      writer.key("mesh");
      writer.value(instance.mesh_id);
      const auto found = scene.meshes.find(instance.mesh_id);
      writer.key("vertices");
      if (found != scene.meshes.end()) {
        writer.value(found->second.points.size() / 3);
      } else {
        writer.null();
      }
      writer.key("triangles");
      if (found != scene.meshes.end()) {
        writer.value(found->second.triangles.size() / 3);
      } else {
        writer.null();
      }
      writer.end_object();
    }
    for (const auto& primitive : actor.primitives) {
      writer.begin_object();
      writer.key("kind");
      writer.value(std::string(dao::physics::to_string(primitive.kind)));
      writer.key("group");
      write_optional_integer(writer, primitive.group);
      writer.key("pose");
      write_pose(writer, primitive.pose);
      writer.key("radius");
      write_optional_number(writer, primitive.radius);
      writer.key("height");
      write_optional_number(writer, primitive.height);
      writer.key("dimensions");
      write_optional_array3(writer, primitive.dimensions);
      writer.end_object();
    }
    writer.end_array();
    writer.end_object();
  }
  writer.end_array();

  writer.key("mesh_list");
  writer.begin_array();
  for (const auto& [id, mesh] : scene.meshes) {
    writer.begin_object();
    writer.key("id");
    writer.value(id);
    writer.key("vertices");
    writer.value(mesh.points.size() / 3);
    writer.key("triangles");
    writer.value(mesh.triangles.size() / 3);
    if (vertices) {
      writer.key("points");
      write_f32_array(writer, mesh.points);
      writer.key("indices");
      write_i32_array(writer, mesh.triangles);
    }
    writer.end_object();
  }
  writer.end_array();

  writer.end_object();
}

void write_models(Writer& writer, const dao::world::AreaCollision& collision,
                  const fs::path& root, bool vertices) {
  std::size_t vertex_count = 0;
  std::size_t triangle_count = 0;
  std::size_t primitive_count = 0;
  std::set<std::string> names;
  for (const auto& instance : collision.models) {
    vertex_count += instance.collision.vertex_count();
    triangle_count += instance.collision.triangle_count();
    primitive_count += instance.collision.primitives.size();
    names.insert(instance.model);
  }

  writer.begin_object();
  writer.key("instances");
  writer.value(collision.models.size());
  writer.key("models");
  writer.value(names.size());
  writer.key("vertices");
  writer.value(vertex_count);
  writer.key("triangles");
  writer.value(triangle_count);
  writer.key("primitives");
  writer.value(primitive_count);
  writer.key("empty_instances");
  writer.value(collision.empty_instances());

  writer.key("instance_list");
  writer.begin_array();
  for (const auto& instance : collision.models) {
    writer.begin_object();
    writer.key("room");
    writer.value(instance.room);
    writer.key("model");
    writer.value(instance.model);
    writer.key("entry");
    writer.value(instance.entry);
    writer.key("container");
    writer.value(relative_to(instance.container, root));
    writer.key("pose");
    write_pose(writer, instance.collision.pose);
    writer.key("meshes");
    writer.value(instance.collision.meshes.size());
    writer.key("vertices");
    writer.value(instance.collision.vertex_count());
    writer.key("triangles");
    writer.value(instance.collision.triangle_count());
    writer.key("primitives");
    writer.begin_array();
    for (const auto& primitive : instance.collision.primitives) {
      writer.begin_object();
      writer.key("kind");
      writer.value(primitive.kind);
      writer.key("pose");
      write_pose(writer, primitive.pose);
      writer.key("radius");
      write_optional_number(writer, primitive.radius);
      writer.key("height");
      write_optional_number(writer, primitive.height);
      writer.key("dimensions");
      write_optional_array3(writer, primitive.dimensions);
      writer.end_object();
    }
    writer.end_array();
    if (vertices) {
      writer.key("mesh_list");
      writer.begin_array();
      for (const auto& mesh : instance.collision.meshes) {
        writer.begin_object();
        writer.key("vertices");
        write_f32_array(writer, mesh.vertices);
        writer.key("triangles");
        write_u32_array(writer, mesh.triangles);
        writer.key("flags");
        writer.value(static_cast<std::int64_t>(mesh.flags));
        writer.end_object();
      }
      writer.end_array();
    }
    writer.end_object();
  }
  writer.end_array();

  writer.end_object();
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    std::string target;
    bool include_static = true;
    bool include_models = true;
    bool vertices = false;
    bool pretty = false;
    bool verbose = false;
    std::size_t max_triangles = dao::physics::kDefaultMaxTriangles;

    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "--area") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--area needs an environment name or path");
        }
        target = argv[++index];
      } else if (argument == "--no-static") {
        include_static = false;
      } else if (argument == "--no-models") {
        include_models = false;
      } else if (argument == "--vertices") {
        vertices = true;
      } else if (argument == "--pretty") {
        pretty = true;
      } else if (argument == "-v" || argument == "--verbose") {
        verbose = true;
      } else if (argument == "--max-triangles") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--max-triangles needs a number");
        }
        max_triangles = static_cast<std::size_t>(std::stoull(argv[++index]));
      } else if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-physics-probe <root> --area <env|dir|.arl|.opf>"
                     " [--no-static] [--no-models] [--vertices] [--pretty]"
                     " [--max-triangles <n>] [-v]\n";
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
    root = resolve_root(root);

    const auto started = std::chrono::steady_clock::now();
    const auto resolved = resolve_target(root, target);

    // Build the resource index once; the collision reader resolves shared
    // models through it.
    const auto index = dao::content::build_index(root);

    dao::world::AreaCollisionOptions options;
    options.max_triangles = max_triangles;
    options.root = root;
    options.index = &index;
    options.include_static = false;  // the probe reads the .opf itself
    options.include_models = include_models;
    const auto collision = dao::world::read_area_collision(resolved, options);

    std::optional<CollisionScene> static_scene;
    if (include_static && collision.static_path) {
      static_scene = dao::physics::read_collision_scene(*collision.static_path,
                                                         max_triangles);
    }

    const auto value = digest(collision, static_scene, root);

    Writer writer(pretty);
    writer.begin_object();
    writer.key("environment");
    writer.value(collision.environment);
    writer.key("area");
    if (collision.area) {
      writer.value(*collision.area);
    } else {
      writer.null();
    }
    writer.key("static");
    if (static_scene) {
      write_static(writer, *static_scene, relative_to(*collision.static_path, root),
                   vertices);
    } else {
      writer.null();
    }
    writer.key("models");
    write_models(writer, collision, root, vertices);
    writer.key("missing");
    writer.begin_array();
    for (const auto& name : collision.missing) {
      writer.value(name);
    }
    writer.end_array();
    writer.key("digest");
    std::ostringstream hex;
    hex << std::hex << std::setw(16) << std::setfill('0') << value;
    writer.value(hex.str());
    writer.end_object();
    std::cout << writer.take() << '\n';

    const auto elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started);
    std::cerr << "static_meshes\t" << (static_scene ? static_scene->meshes.size() : 0)
              << '\n';
    std::cerr << "static_actors\t" << (static_scene ? static_scene->actors.size() : 0)
              << '\n';
    std::cerr << "model_instances\t" << collision.models.size() << '\n';
    std::cerr << "missing\t" << collision.missing.size() << '\n';
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count()
              << " s\n";
    if (verbose) {
      for (const auto& name : collision.missing) {
        std::cerr << "missing\t" << name << '\n';
      }
    }
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "dao-physics-probe: " << exception.what() << '\n';
    return 2;
  }
}
