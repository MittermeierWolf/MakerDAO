#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/resource_index.hpp"
#include "dao/hash/fnv1a.hpp"
#include "dao/world/area_scene.hpp"

namespace fs = std::filesystem;
using dao::hash::Fnv1a64;

namespace {

[[nodiscard]] std::string format_number(double value) {
  if (std::isnan(value)) {
    return "nan";
  }
  std::ostringstream text;
  text << std::fixed << std::setprecision(6) << value;
  return text.str();
}

[[nodiscard]] std::string optional_integer(const std::optional<std::int64_t>& value) {
  return value ? std::to_string(*value) : "-";
}

[[nodiscard]] std::string optional_boolean(const std::optional<bool>& value) {
  if (!value) {
    return "-";
  }
  return *value ? "1" : "0";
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

[[nodiscard]] std::string optional_orientation(
    const std::optional<std::array<double, 4>>& value) {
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

[[nodiscard]] std::string navigation_field(const dao::world::AreaScene& scene) {
  if (!scene.navigation) {
    return "-";
  }
  const auto& grid = *scene.navigation;
  std::ostringstream text;
  text << optional_integer(grid.columns) << ' ' << optional_integer(grid.rows) << ' '
       << optional_integer(scene.navigation_cells()) << ' '
       << (grid.cell_size ? format_number(*grid.cell_size) : "-") << ' '
       << (grid.clearance ? format_number(*grid.clearance) : "-") << ' '
       << optional_vector(grid.base_position) << ' ' << optional_vector(grid.normal) << ' '
       << grid.data_count << ' ' << grid.height_count << ' ' << grid.room_id_count << ' '
       << grid.link_count << ' ' << grid.link_id_count;
  return text.str();
}

[[nodiscard]] std::string collision_field(const dao::world::AreaScene& scene) {
  if (!scene.collision) {
    return "-";
  }
  const auto& collision = *scene.collision;
  std::size_t model_triangles = 0;
  for (const auto& instance : collision.models) {
    model_triangles += instance.collision.triangle_count();
  }
  std::ostringstream text;
  text << (collision.static_soup ? collision.static_soup->triangle_count() : 0) << ' '
       << collision.models.size() << ' ' << model_triangles << ' ' << collision.triangle_count()
       << ' ' << collision.vertices() << ' ' << collision.primitive_count() << ' '
       << collision.empty_instances() << ' ' << collision.missing.size() << ' '
       << optional_vector(collision.soup.bounds_min) << ' '
       << optional_vector(collision.soup.bounds_max);
  return text.str();
}

[[nodiscard]] std::string room_list_field(const dao::world::AreaScene& scene) {
  std::string text;
  for (const auto& room : scene.rooms) {
    if (!text.empty()) {
      text.push_back(';');
    }
    text += room.entry.empty() ? "-" : room.entry;
    text.push_back('|');
    text += optional_vector(room.position);
    text.push_back('|');
    text += optional_orientation(room.orientation);
    text.push_back('|');
    text += std::to_string(room.models.size());
  }
  return text.empty() ? "-" : text;
}

[[nodiscard]] std::string hash_fields(const std::vector<std::string>& fields) {
  Fnv1a64 hasher;
  for (const auto& field : fields) {
    hasher.str(field);
  }
  std::ostringstream text;
  text << std::hex << std::setw(16) << std::setfill('0') << hasher.value();
  return text.str();
}

[[nodiscard]] std::string line_for(const fs::path& root, const dao::world::AreaScene& scene,
                                   bool include_rooms) {
  std::vector<std::string> fields;
  fields.push_back(relative_to(scene.directory, root));
  fields.push_back(relative_to(scene.arl_path, root));
  fields.push_back(scene.environment);
  fields.push_back(scene.layout.area_name);
  fields.push_back(scene.layout.layout_name);
  fields.push_back(scene.layout.start_point_name);
  fields.push_back(scene.layout.skydome_model);
  fields.push_back(optional_integer(scene.layout.cutoff_height));
  fields.push_back(optional_boolean(scene.layout.cutoff_enabled));
  fields.push_back(std::to_string(scene.room_count()));
  fields.push_back(std::to_string(scene.model_instances()));
  fields.push_back(navigation_field(scene));
  fields.push_back(collision_field(scene));
  fields.push_back(scene.collision ? [&scene] {
    std::string joined;
    for (const auto& name : scene.collision->missing) {
      if (!joined.empty()) {
        joined.push_back(',');
      }
      joined += name;
    }
    return joined.empty() ? std::string("-") : joined;
  }() : std::string("-"));
  fields.push_back(include_rooms ? room_list_field(scene) : "-");

  std::string line;
  for (const auto& field : fields) {
    line += field;
    line.push_back('\t');
  }
  line += hash_fields(fields);
  return line;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    bool include_navigation = true;
    bool include_collision = true;
    bool include_rooms = false;
    bool verbose = false;
    std::size_t max_triangles = dao::physics::kDefaultMaxTriangles;
    std::vector<std::string> targets;

    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-v" || argument == "--verbose") {
        verbose = true;
      } else if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-area-scene <root> --target <env> [--target <env>]..."
                     " [--no-navigation] [--no-collision] [--rooms]"
                     " [--max-triangles <n>] [-v]\n";
        return 0;
      } else if (argument == "--no-navigation") {
        include_navigation = false;
      } else if (argument == "--no-collision") {
        include_collision = false;
      } else if (argument == "--rooms") {
        include_rooms = true;
      } else if (argument == "--target") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--target needs an environment reference");
        }
        targets.emplace_back(argv[++index]);
      } else if (argument == "--max-triangles") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--max-triangles needs a number");
        }
        max_triangles = static_cast<std::size_t>(std::stoull(argv[++index]));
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
    if (targets.empty()) {
      throw std::runtime_error("no --target given");
    }
    std::error_code error;
    root = fs::weakly_canonical(fs::absolute(root, error), error);
    if (error) {
      throw std::runtime_error("cannot resolve root: " + error.message());
    }

    std::optional<std::map<std::string, std::vector<dao::content::ResourceCandidate>>> index;
    if (include_collision) {
      index = dao::content::build_index(root);
    }

    const auto started = std::chrono::steady_clock::now();
    std::uint64_t errors = 0;
    for (const auto& target : targets) {
      try {
        dao::world::AreaSceneOptions options;
        options.include_navigation = include_navigation;
        options.include_collision = include_collision;
        options.root = root;
        options.index = index ? &*index : nullptr;
        options.max_triangles = max_triangles;
        const auto scene = dao::world::load_area_scene(target, options);
        if (verbose) {
          for (const auto& warning : scene.warnings) {
            std::cerr << target << ": " << warning << '\n';
          }
        }
        std::cout << line_for(root, scene, include_rooms) << '\n';
      } catch (const std::exception& exception) {
        ++errors;
        std::cerr << target << ": " << exception.what() << '\n';
      }
    }

    const auto elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started);
    std::cerr << "targets\t" << targets.size() << '\n';
    std::cerr << "errors\t" << errors << '\n';
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count() << " s\n";
    return errors == 0 ? 0 : 1;
  } catch (const std::exception& exception) {
    std::cerr << "dao-area-scene: " << exception.what() << '\n';
    return 2;
  }
}
