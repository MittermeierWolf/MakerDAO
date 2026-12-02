#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/hash/fnv1a.hpp"
#include "dao/physics/opf_scene.hpp"

namespace fs = std::filesystem;
using dao::physics::OpfShapeKind;

namespace {

[[nodiscard]] std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

void hash_numbers(dao::hash::Fnv1a64& hasher, std::span<const double> values) {
  hasher.u32(static_cast<std::uint32_t>(values.size()));
  for (const auto value : values) {
    hasher.f64(value);
  }
}

void hash_optional_numbers(dao::hash::Fnv1a64& hasher,
                           const std::optional<std::vector<double>>& values) {
  hasher.u8(values ? 1 : 0);
  if (values) {
    hash_numbers(hasher, *values);
  }
}

void hash_optional_number(dao::hash::Fnv1a64& hasher, const std::optional<double>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    hasher.f64(*value);
  }
}

void hash_optional_integer(dao::hash::Fnv1a64& hasher,
                           const std::optional<std::int64_t>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    hasher.i64(*value);
  }
}

void hash_pose(dao::hash::Fnv1a64& hasher, const dao::physics::Pose& pose) {
  for (const auto value : pose) {
    hasher.f64(value);
  }
}

[[nodiscard]] std::uint64_t digest(const dao::physics::PhysicsScene& scene,
                                   const dao::physics::CollisionScene& collision,
                                   const dao::physics::TriangleSoup& soup) {
  dao::hash::Fnv1a64 hasher;
  hasher.str(scene.collection_id);
  hasher.str(scene.sdk_version);
  hasher.str(scene.nxu_version);

  hasher.u32(static_cast<std::uint32_t>(scene.meshes.size()));
  for (const auto& mesh : scene.meshes) {
    hasher.str(mesh.mesh_id);
    hasher.u32(static_cast<std::uint32_t>(mesh.vertices));
    hasher.u32(static_cast<std::uint32_t>(mesh.triangles));
    hasher.u8(mesh.bounds_min ? 1 : 0);
    if (mesh.bounds_min) {
      for (const auto value : *mesh.bounds_min) {
        hasher.f64(value);
      }
    }
    hasher.u8(mesh.bounds_max ? 1 : 0);
    if (mesh.bounds_max) {
      for (const auto value : *mesh.bounds_max) {
        hasher.f64(value);
      }
    }
  }

  hasher.u32(static_cast<std::uint32_t>(scene.actors.size()));
  for (const auto& actor : scene.actors) {
    hasher.str(actor.actor_id);
    hasher.str(actor.name);
    hasher.u8(actor.has_body ? 1 : 0);
    hash_optional_numbers(hasher, actor.global_pose);
    hasher.u32(static_cast<std::uint32_t>(actor.shapes.size()));
    for (const auto& shape : actor.shapes) {
      hasher.str(std::string(dao::physics::to_string(shape.kind)));
      hasher.str(shape.mesh_data);
      hash_optional_numbers(hasher, shape.local_pose);
      hash_optional_integer(hasher, shape.group);
      hash_optional_number(hasher, shape.radius);
      hash_optional_number(hasher, shape.height);
      hash_optional_numbers(hasher, shape.dimensions);
      hasher.str(shape.name);
    }
  }

  hasher.u32(static_cast<std::uint32_t>(collision.meshes.size()));
  for (const auto& [id, mesh] : collision.meshes) {
    hasher.str(id);
    hasher.u32(static_cast<std::uint32_t>(mesh.points.size()));
    for (const auto point : mesh.points) {
      hasher.f64(static_cast<double>(point));
    }
    hasher.u32(static_cast<std::uint32_t>(mesh.triangles.size()));
    for (const auto index : mesh.triangles) {
      hasher.u32(static_cast<std::uint32_t>(index));
    }
  }

  hasher.u32(static_cast<std::uint32_t>(collision.actors.size()));
  for (const auto& actor : collision.actors) {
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
      hasher.str(std::string(dao::physics::to_string(primitive.kind)));
      hasher.str(primitive.actor);
      hash_optional_integer(hasher, primitive.group);
      hash_pose(hasher, primitive.pose);
      hash_optional_number(hasher, primitive.radius);
      hash_optional_number(hasher, primitive.height);
      hasher.u8(primitive.dimensions ? 1 : 0);
      if (primitive.dimensions) {
        for (const auto value : *primitive.dimensions) {
          hasher.f64(value);
        }
      }
    }
  }

  hasher.u32(static_cast<std::uint32_t>(soup.vertices.size()));
  for (const auto value : soup.vertices) {
    hasher.f64(static_cast<double>(value));
  }
  hasher.u32(static_cast<std::uint32_t>(soup.triangles.size()));
  for (const auto value : soup.triangles) {
    hasher.u32(static_cast<std::uint32_t>(value));
  }
  hasher.u32(static_cast<std::uint32_t>(soup.groups.size()));
  for (const auto value : soup.groups) {
    hasher.u32(static_cast<std::uint32_t>(value));
  }
  for (const auto* bounds : {&soup.bounds_min, &soup.bounds_max}) {
    hasher.u8(*bounds ? 1 : 0);
    if (*bounds) {
      for (const auto value : **bounds) {
        hasher.f64(value);
      }
    }
  }
  return hasher.value();
}

[[nodiscard]] std::string bounds_text(const std::optional<std::array<double, 3>>& bounds) {
  if (!bounds) {
    return "-";
  }
  std::ostringstream stream;
  stream << std::fixed << std::setprecision(6) << (*bounds)[0] << ' ' << (*bounds)[1] << ' '
         << (*bounds)[2];
  return stream.str();
}

struct Totals {
  std::uint64_t files = 0;
  std::uint64_t errors = 0;
  std::uint64_t meshes = 0;
  std::uint64_t vertices = 0;
  std::uint64_t triangles = 0;
  std::uint64_t actors = 0;
  std::uint64_t instanced_triangles = 0;
};

void emit(std::vector<std::string>& lines, Totals& totals, std::span<const std::byte> data,
          const std::string& label, bool verbose) {
  try {
    const auto scene = dao::physics::parse_physics_scene(data, label);
    const auto collision = dao::physics::parse_collision_scene(data, label);
    const auto soup = dao::physics::build_triangle_soup(collision);

    ++totals.files;
    totals.meshes += scene.meshes.size();
    totals.actors += scene.actors.size();
    totals.instanced_triangles += collision.instance_triangles();
    std::array<std::uint64_t, 7> kinds{};
    for (const auto& actor : scene.actors) {
      for (const auto& shape : actor.shapes) {
        ++kinds[static_cast<std::size_t>(shape.kind)];
      }
    }
    std::uint64_t vertices = 0;
    std::uint64_t triangles = 0;
    for (const auto& mesh : scene.meshes) {
      vertices += mesh.vertices;
      triangles += mesh.triangles;
    }
    totals.vertices += vertices;
    totals.triangles += triangles;
    std::uint64_t body_actors = 0;
    std::uint64_t named_actors = 0;
    for (const auto& actor : scene.actors) {
      body_actors += actor.has_body ? 1 : 0;
      named_actors += actor.name.empty() ? 0 : 1;
    }

    std::ostringstream line;
    line << label << '\t' << scene.collection_id << '\t' << scene.sdk_version << '\t'
         << scene.nxu_version << '\t' << scene.meshes.size() << '\t' << vertices << '\t'
         << triangles << '\t' << scene.actors.size() << '\t' << body_actors << '\t'
         << named_actors;
    for (const auto count : kinds) {
      line << '\t' << count;
    }
    line << '\t' << collision.instance_triangles() << '\t' << soup.vertices.size() / 3 << '\t'
         << soup.triangle_count() << '\t' << bounds_text(soup.bounds_min) << '\t'
         << bounds_text(soup.bounds_max) << '\t' << std::hex << std::setw(16)
         << std::setfill('0') << digest(scene, collision, soup);
    lines.push_back(line.str());
  } catch (const std::exception& exception) {
    ++totals.errors;
    if (verbose) {
      std::cerr << label << ": " << exception.what() << '\n';
    }
  }
}

[[nodiscard]] std::vector<std::byte> read_file_bytes(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw std::runtime_error("cannot open " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto end = stream.tellg();
  if (end < 0) {
    throw std::runtime_error("cannot determine the size of " + path.string());
  }
  std::vector<std::byte> data(static_cast<std::size_t>(end));
  stream.seekg(0, std::ios::beg);
  if (!data.empty()) {
    stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!stream) {
      throw std::runtime_error("short read for " + path.string());
    }
  }
  return data;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    bool verbose = false;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-v" || argument == "--verbose") {
        verbose = true;
      } else if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-opf-scan <root> [-v]\n";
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
    if (!fs::is_directory(root)) {
      throw std::runtime_error("not a directory: " + root.string());
    }

    const auto started = std::chrono::steady_clock::now();
    std::vector<std::string> lines;
    Totals totals;
    std::vector<fs::path> files;
    std::error_code error;
    for (auto iterator = fs::recursive_directory_iterator(
             root, fs::directory_options::skip_permission_denied, error);
         iterator != fs::recursive_directory_iterator(); iterator.increment(error)) {
      if (error) {
        error.clear();
        continue;
      }
      if (!iterator->is_regular_file(error)) {
        continue;
      }
      if (lower(iterator->path().extension().string()) == ".opf") {
        files.push_back(iterator->path());
      }
    }
    std::sort(files.begin(), files.end());

    for (const auto& path : files) {
      try {
        const auto data = read_file_bytes(path);
        emit(lines, totals, data, path.lexically_relative(root).string(), verbose);
      } catch (const std::exception& exception) {
        ++totals.errors;
        if (verbose) {
          std::cerr << path.string() << ": " << exception.what() << '\n';
        }
      }
    }

    std::sort(lines.begin(), lines.end());
    for (const auto& line : lines) {
      std::cout << line << '\n';
    }

    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started);
    std::cerr << "files\t" << totals.files << '\n';
    std::cerr << "errors\t" << totals.errors << '\n';
    std::cerr << "meshes\t" << totals.meshes << '\n';
    std::cerr << "vertices\t" << totals.vertices << '\n';
    std::cerr << "triangles\t" << totals.triangles << '\n';
    std::cerr << "actors\t" << totals.actors << '\n';
    std::cerr << "instanced_triangles\t" << totals.instanced_triangles << '\n';
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count() << " s\n";
    return totals.errors == 0 ? 0 : 1;
  } catch (const std::exception& exception) {
    std::cerr << "dao-opf-scan: " << exception.what() << '\n';
    return 2;
  }
}
