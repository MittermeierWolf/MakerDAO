#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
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
#include "dao/physics/opf_scene.hpp"
#include "dao/world/area_collision.hpp"

namespace fs = std::filesystem;
using dao::hash::Fnv1a64;
using dao::physics::Pose;
using dao::physics::TriangleSoup;
using dao::world::AreaCollision;
using dao::world::ModelInstance;

namespace {

[[nodiscard]] std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

[[nodiscard]] std::string format_number(double value) {
  if (std::isnan(value)) {
    return "nan";
  }
  std::ostringstream text;
  text << std::fixed << std::setprecision(6) << value;
  return text.str();
}

[[nodiscard]] std::string optional_vector(const std::optional<std::array<double, 3>>& value) {
  if (!value) {
    return "-";
  }
  std::string text;
  for (std::size_t index = 0; index < value->size(); ++index) {
    if (index != 0) {
      text.push_back(' ');
    }
    text += format_number((*value)[index]);
  }
  return text;
}

[[nodiscard]] std::string relative_to(const fs::path& path, const fs::path& root) {
  const auto relative = path.lexically_relative(root);
  if (relative.empty()) {
    return path.generic_string();
  }
  return relative.generic_string();
}

[[nodiscard]] std::string joined_missing(const std::vector<std::string>& missing) {
  std::string text;
  for (const auto& name : missing) {
    if (!text.empty()) {
      text.push_back(',');
    }
    text += name;
  }
  return text;
}

void hash_optional_number(Fnv1a64& hasher, const std::optional<double>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    hasher.f64(*value);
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

void hash_soup(Fnv1a64& hasher, const TriangleSoup& soup) {
  hasher.u32(static_cast<std::uint32_t>(soup.vertices.size()));
  for (const auto value : soup.vertices) {
    hasher.u32(std::bit_cast<std::uint32_t>(value));
  }
  hasher.u32(static_cast<std::uint32_t>(soup.triangles.size()));
  for (const auto value : soup.triangles) {
    hasher.u32(std::bit_cast<std::uint32_t>(value));
  }
  hasher.u32(static_cast<std::uint32_t>(soup.groups.size()));
  for (const auto value : soup.groups) {
    hasher.u32(std::bit_cast<std::uint32_t>(value));
  }
  hash_optional_array3(hasher, soup.bounds_min);
  hash_optional_array3(hasher, soup.bounds_max);
}

[[nodiscard]] std::uint64_t digest(const AreaCollision& collision, const fs::path& root) {
  Fnv1a64 hasher;
  hasher.str(collision.environment);
  hasher.u8(collision.area ? 1 : 0);
  if (collision.area) {
    hasher.str(*collision.area);
  }
  hasher.u8(collision.static_path ? 1 : 0);
  if (collision.static_path) {
    hasher.str(relative_to(*collision.static_path, root));
  }

  const std::size_t static_triangles =
      collision.static_soup ? collision.static_soup->triangle_count() : 0;
  std::size_t model_triangles = 0;
  std::set<std::string> model_names;
  for (const auto& instance : collision.models) {
    model_triangles += instance.collision.triangle_count();
    model_names.insert(instance.model);
  }

  hasher.u32(static_cast<std::uint32_t>(static_triangles));
  hasher.u32(static_cast<std::uint32_t>(collision.models.size()));
  hasher.u32(static_cast<std::uint32_t>(model_names.size()));
  hasher.u32(static_cast<std::uint32_t>(model_triangles));
  hasher.u32(static_cast<std::uint32_t>(collision.vertices()));
  hasher.u32(static_cast<std::uint32_t>(collision.triangle_count()));
  hasher.u32(static_cast<std::uint32_t>(collision.primitive_count()));
  hasher.u32(static_cast<std::uint32_t>(collision.empty_instances()));
  hash_optional_array3(hasher, collision.soup.bounds_min);
  hash_optional_array3(hasher, collision.soup.bounds_max);

  hasher.u32(static_cast<std::uint32_t>(collision.missing.size()));
  for (const auto& name : collision.missing) {
    hasher.str(name);
  }

  if (collision.static_soup) {
    hasher.u8(1);
    hash_soup(hasher, *collision.static_soup);
  } else {
    hasher.u8(0);
  }
  hasher.u8(1);
  hash_soup(hasher, collision.soup);

  hasher.u32(static_cast<std::uint32_t>(collision.models.size()));
  for (const auto& instance : collision.models) {
    hasher.str(instance.room);
    hasher.str(instance.model);
    hasher.str(instance.entry);
    hasher.str(relative_to(instance.container, root));
    hash_pose(hasher, instance.collision.pose);
    hasher.u32(static_cast<std::uint32_t>(instance.collision.meshes.size()));
    for (const auto& mesh : instance.collision.meshes) {
      hasher.u32(static_cast<std::uint32_t>(mesh.vertices.size()));
      for (const auto value : mesh.vertices) {
        hasher.u32(std::bit_cast<std::uint32_t>(value));
      }
      hasher.u32(static_cast<std::uint32_t>(mesh.triangles.size()));
      for (const auto value : mesh.triangles) {
        hasher.u32(value);
      }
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

  return hasher.value();
}

[[nodiscard]] std::string line_for(const std::string& relative, const AreaCollision& collision,
                                   const fs::path& root) {
  const std::size_t static_triangles =
      collision.static_soup ? collision.static_soup->triangle_count() : 0;
  std::size_t model_triangles = 0;
  std::set<std::string> model_names;
  for (const auto& instance : collision.models) {
    model_triangles += instance.collision.triangle_count();
    model_names.insert(instance.model);
  }

  std::vector<std::string> columns;
  columns.push_back(relative);
  columns.push_back(collision.environment);
  columns.push_back(collision.area ? *collision.area : "-");
  columns.push_back(collision.static_path ? relative_to(*collision.static_path, root) : "-");
  columns.push_back(std::to_string(static_triangles));
  columns.push_back(std::to_string(collision.models.size()));
  columns.push_back(std::to_string(model_names.size()));
  columns.push_back(std::to_string(model_triangles));
  columns.push_back(std::to_string(collision.vertices()));
  columns.push_back(std::to_string(collision.triangle_count()));
  columns.push_back(std::to_string(collision.primitive_count()));
  columns.push_back(std::to_string(collision.empty_instances()));
  columns.push_back(optional_vector(collision.soup.bounds_min));
  columns.push_back(optional_vector(collision.soup.bounds_max));
  columns.push_back(std::to_string(collision.missing.size()));
  columns.push_back(joined_missing(collision.missing));
  std::ostringstream hex;
  hex << std::hex << std::setw(16) << std::setfill('0') << digest(collision, root);
  columns.push_back(hex.str());

  std::string line;
  for (const auto& column : columns) {
    if (!line.empty()) {
      line.push_back('\t');
    }
    line += column;
  }
  return line;
}

[[nodiscard]] fs::path resolve_root(const fs::path& root) {
  std::error_code error;
  const auto absolute = fs::absolute(root, error);
  if (error) {
    return root;
  }
  const auto canonical = fs::weakly_canonical(absolute, error);
  return error ? absolute : canonical;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    bool verbose = false;
    bool include_static = true;
    bool include_models = true;
    std::vector<fs::path> targets;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-v" || argument == "--verbose") {
        verbose = true;
      } else if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-area-collision-scan <root> [-v] [--target <arl-or-env>]..."
                     " [--no-static] [--no-models]\n";
        return 0;
      } else if (argument == "--no-static") {
        include_static = false;
      } else if (argument == "--no-models") {
        include_models = false;
      } else if (argument == "--target") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--target needs a path");
        }
        targets.emplace_back(argv[++index]);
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
    root = resolve_root(root);

    const auto started = std::chrono::steady_clock::now();
    std::vector<fs::path> files;
    std::error_code error;
    if (!targets.empty()) {
      for (auto target : targets) {
        if (target.is_relative()) {
          const auto under_root = root / target;
          if (fs::exists(under_root, error)) {
            error.clear();
            target = under_root;
          }
        }
        files.push_back(fs::weakly_canonical(target, error));
        error.clear();
      }
    } else {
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
        if (lower(iterator->path().extension().string()) == ".arl") {
          files.push_back(iterator->path());
        }
      }
    }
    std::sort(files.begin(), files.end());

    const auto index = dao::content::build_index(root);

    std::vector<std::string> lines;
    std::uint64_t errors = 0;
    std::uint64_t instances = 0;
    std::uint64_t triangles = 0;
    for (const auto& path : files) {
      const auto relative = path.lexically_relative(root).generic_string();
      try {
        dao::world::AreaCollisionOptions options;
        options.root = root;
        options.index = &index;
        options.include_static = include_static;
        options.include_models = include_models;
        const auto collision = dao::world::read_area_collision(path, options);
        instances += collision.models.size();
        triangles += collision.triangle_count();
        lines.push_back(line_for(relative, collision, root));
      } catch (const std::exception& exception) {
        ++errors;
        if (verbose) {
          std::cerr << relative << ": " << exception.what() << '\n';
        }
      }
    }

    std::sort(lines.begin(), lines.end());
    for (const auto& line : lines) {
      std::cout << line << '\n';
    }

    const auto elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started);
    std::cerr << "files\t" << files.size() << '\n';
    std::cerr << "read\t" << lines.size() << '\n';
    std::cerr << "instances\t" << instances << '\n';
    std::cerr << "triangles\t" << triangles << '\n';
    std::cerr << "errors\t" << errors << '\n';
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count() << " s\n";
    return errors == 0 ? 0 : 1;
  } catch (const std::exception& exception) {
    std::cerr << "dao-area-collision-scan: " << exception.what() << '\n';
    return 2;
  }
}
