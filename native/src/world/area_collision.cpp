#include "dao/world/area_collision.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/world/area_layout.hpp"
#include "dao/world/room_layout.hpp"

namespace dao::world {
namespace {

namespace fs = std::filesystem;

[[nodiscard]] std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
    return static_cast<char>(std::tolower(character));
  });
  return value;
}

[[nodiscard]] bool ends_with_ci(std::string_view text, std::string_view suffix) {
  if (text.size() < suffix.size()) {
    return false;
  }
  const auto tail = text.substr(text.size() - suffix.size());
  return std::equal(tail.begin(), tail.end(), suffix.begin(), suffix.end(),
                    [](char left, char right) {
                      return std::tolower(static_cast<unsigned char>(left)) ==
                             std::tolower(static_cast<unsigned char>(right));
                    });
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

struct EnvironmentPaths {
  fs::path directory;
  fs::path main_rim;
  std::optional<fs::path> opf;
  std::optional<fs::path> arl;
};

[[nodiscard]] EnvironmentPaths environment_paths(const fs::path& target) {
  std::error_code error;
  EnvironmentPaths paths;
  if (fs::is_directory(target, error)) {
    auto directory = target;
    if (directory.filename().empty()) {
      directory = directory.parent_path();
    }
    paths.directory = directory;
    const auto name = directory.filename().string();
    paths.main_rim = directory / (name + ".rim");
    const auto opf = directory.parent_path() / (name + ".opf");
    const auto arl = directory.parent_path() / (name + ".arl");
    if (fs::is_regular_file(opf, error)) {
      paths.opf = opf;
    }
    if (fs::is_regular_file(arl, error)) {
      paths.arl = arl;
    }
    return paths;
  }

  const auto suffix = lower_ascii(target.extension().string());
  if (suffix == ".opf") {
    paths.opf = target;
    paths.directory = target.parent_path() / target.stem();
    paths.main_rim = paths.directory / (target.stem().string() + ".rim");
    auto arl = target;
    const auto arl_path = arl.replace_extension(".arl");
    if (fs::is_regular_file(arl_path, error)) {
      paths.arl = arl_path;
    }
    return paths;
  }
  if (suffix == ".arl") {
    paths.arl = target;
    auto opf = target;
    const auto opf_path = opf.replace_extension(".opf");
    if (fs::is_regular_file(opf_path, error)) {
      paths.opf = opf_path;
    }
    paths.directory = target.parent_path() / target.stem();
    paths.main_rim = paths.directory / (target.stem().string() + ".rim");
    return paths;
  }
  throw AreaCollisionError("expected an environment directory, .arl or .opf, got " +
                           target.string());
}

[[nodiscard]] std::map<std::string, std::vector<content::ResourceCandidate>> lower_index(
    const std::map<std::string, std::vector<content::ResourceCandidate>>& index) {
  std::map<std::string, std::vector<content::ResourceCandidate>> normalized;
  for (const auto& [name, candidates] : index) {
    auto& target = normalized[lower_ascii(name)];
    target.insert(target.end(), candidates.begin(), candidates.end());
  }
  return normalized;
}

void include_bounds(std::optional<std::array<double, 3>>& minimum,
                    std::optional<std::array<double, 3>>& maximum,
                    const std::array<double, 3>& low, const std::array<double, 3>& high) {
  if (!minimum) {
    minimum = low;
    maximum = high;
    return;
  }
  for (std::size_t axis = 0; axis < 3; ++axis) {
    (*minimum)[axis] = std::min((*minimum)[axis], low[axis]);
    (*maximum)[axis] = std::max((*maximum)[axis], high[axis]);
  }
}

[[nodiscard]] std::pair<std::optional<std::array<double, 3>>,
                        std::optional<std::array<double, 3>>>
merge_bounds(const physics::TriangleSoup* static_soup,
             const std::vector<ModelInstance>& models) {
  std::optional<std::array<double, 3>> minimum;
  std::optional<std::array<double, 3>> maximum;
  if (static_soup != nullptr && static_soup->bounds_min && static_soup->bounds_max) {
    include_bounds(minimum, maximum, *static_soup->bounds_min, *static_soup->bounds_max);
  }
  for (const auto& instance : models) {
    if (instance.collision.bounds_min && instance.collision.bounds_max) {
      include_bounds(minimum, maximum, *instance.collision.bounds_min,
                     *instance.collision.bounds_max);
    }
  }
  return {minimum, maximum};
}

}  // namespace

std::size_t AreaCollision::primitive_count() const noexcept {
  std::size_t total = 0;
  for (const auto& instance : models) {
    total += instance.collision.primitives.size();
  }
  return total;
}

std::size_t AreaCollision::empty_instances() const noexcept {
  std::size_t total = 0;
  for (const auto& instance : models) {
    if (instance.collision.meshes.empty() && instance.collision.primitives.empty()) {
      ++total;
    }
  }
  return total;
}

std::map<std::string, std::pair<fs::path, std::string>> build_phy_index(
    const std::vector<fs::path>& containers) {
  std::map<std::string, std::pair<fs::path, std::string>> index;
  for (const auto& container : containers) {
    std::vector<std::string> names;
    try {
      names = physics::list_phy_entries(container);
    } catch (const std::exception&) {
      continue;
    }
    for (const auto& name : names) {
      const auto key = lower_ascii(name);
      if (index.find(key) == index.end()) {
        index.emplace(key, std::make_pair(container, name));
      }
    }
  }
  return index;
}

std::vector<RoomLayout> read_room_layouts(const fs::path& main_rim) {
  std::vector<RoomLayout> layouts;
  for (const auto& entry : list_room_layouts(main_rim)) {
    try {
      layouts.push_back(read_room_layout(main_rim, entry));
    } catch (const std::exception&) {
      continue;
    }
  }
  return layouts;
}

physics::TriangleSoup merge_collision(const physics::TriangleSoup* static_soup,
                                      const std::vector<ModelInstance>& models,
                                      std::size_t max_triangles) {
  std::size_t static_triangles = 0;
  if (static_soup != nullptr) {
    static_triangles = static_soup->triangle_count();
  }
  std::size_t model_triangles = 0;
  for (const auto& instance : models) {
    model_triangles += instance.collision.triangle_count();
  }
  if (static_triangles + model_triangles > max_triangles) {
    throw AreaCollisionError(std::to_string(static_triangles + model_triangles) +
                             " triangles exceed the caller limit");
  }

  physics::TriangleSoup soup;
  if (static_soup != nullptr) {
    soup.vertices = static_soup->vertices;
    soup.triangles = static_soup->triangles;
    soup.groups = static_soup->groups;
  }

  for (const auto& instance : models) {
    for (const auto& mesh : instance.collision.meshes) {
      const auto base = static_cast<std::int64_t>(soup.vertices.size() / 3);
      soup.vertices.insert(soup.vertices.end(), mesh.vertices.begin(), mesh.vertices.end());
      soup.triangles.reserve(soup.triangles.size() + mesh.triangles.size());
      for (const auto index : mesh.triangles) {
        const auto value = base + static_cast<std::int64_t>(index);
        if (value > std::numeric_limits<std::int32_t>::max()) {
          throw AreaCollisionError("merged triangle index exceeds 32 bits");
        }
        soup.triangles.push_back(static_cast<std::int32_t>(value));
      }
      soup.groups.insert(soup.groups.end(), mesh.triangle_count(), kModelGroup);
    }
  }

  auto [minimum, maximum] = merge_bounds(static_soup, models);
  soup.bounds_min = minimum;
  soup.bounds_max = maximum;
  return soup;
}

AreaCollision read_area_collision(const fs::path& target,
                                  const AreaCollisionOptions& options) {
  const auto paths = environment_paths(target);
  std::error_code error;
  if (!fs::is_regular_file(paths.main_rim, error)) {
    throw AreaCollisionError("main environment RIM not found: " + paths.main_rim.string());
  }
  if (options.index != nullptr && !options.root) {
    throw AreaCollisionError("root is required when a resource index is passed");
  }
  std::optional<fs::path> root_path;
  if (options.root) {
    root_path = resolve_root(*options.root);
  }

  std::optional<physics::TriangleSoup> static_soup;
  if (options.include_static) {
    if (!paths.opf) {
      // The oracle logs a warning and continues without static collision.
    } else {
      try {
        const auto scene = physics::read_collision_scene(*paths.opf, options.max_triangles);
        static_soup = physics::build_triangle_soup(scene, options.max_triangles);
      } catch (const std::exception& exception) {
        throw AreaCollisionError(exception.what());
      }
    }
  }

  std::vector<ModelInstance> instances;
  std::set<std::string> missing;
  if (options.include_models) {
    std::vector<fs::path> containers{paths.main_rim};
    for (fs::directory_iterator iterator(paths.directory, error), end; iterator != end;
         iterator.increment(error)) {
      if (error) {
        error.clear();
        continue;
      }
      const auto path = iterator->path();
      if (path == paths.main_rim) {
        continue;
      }
      if (lower_ascii(path.extension().string()) != ".rim") {
        continue;
      }
      if (ends_with_ci(path.filename().string(), ".gpu.rim")) {
        continue;
      }
      containers.push_back(path);
    }
    std::sort(containers.begin() + 1, containers.end(),
              [](const fs::path& left, const fs::path& right) {
                return left.string() < right.string();
              });

    const auto phy_index = build_phy_index(containers);

    std::optional<std::map<std::string, std::vector<content::ResourceCandidate>>> owned;
    const std::map<std::string, std::vector<content::ResourceCandidate>>* index =
        options.index;
    if (index == nullptr && root_path) {
      owned = content::build_index(*root_path);
      index = &*owned;
    }
    std::optional<std::map<std::string, std::vector<content::ResourceCandidate>>> lookup;
    if (index != nullptr) {
      lookup = lower_index(*index);
    }

    std::map<std::string, physics::PhyScene> cache;
    for (const auto& layout : read_room_layouts(paths.main_rim)) {
      for (const auto& model : layout.models) {
        if (model.file.empty()) {
          continue;
        }
        const auto key = lower_ascii(model.file + ".phy");
        std::optional<std::pair<fs::path, std::string>> resolved;
        const auto local = phy_index.find(key);
        if (local != phy_index.end()) {
          resolved = local->second;
        } else if (lookup) {
          const auto found = lookup->find(key);
          if (found != lookup->end()) {
            const auto candidates = content::resolve_candidates(found->second);
            if (!candidates.empty()) {
              if (!root_path) {
                throw AreaCollisionError("root is required to read indexed containers");
              }
              resolved = std::make_pair(*root_path / candidates.front().container,
                                        candidates.front().name);
            }
          }
        }
        if (!resolved) {
          missing.insert(model.file);
          continue;
        }

        const auto& container = resolved->first;
        const auto& entry = resolved->second;
        const auto cache_key = container.string() + '\n' + entry;
        auto cached = cache.find(cache_key);
        if (cached == cache.end()) {
          physics::PhyScene scene;
          try {
            scene = physics::read_phy_entry(container, entry);
          } catch (const std::exception&) {
            missing.insert(model.file);
            continue;
          }
          cached = cache.emplace(cache_key, std::move(scene)).first;
        }

        ModelInstance instance;
        instance.room = layout.entry;
        instance.model = model.file;
        instance.entry = entry;
        instance.container = container.string();
        instance.collision = place_scene(cached->second, room_model_pose(&layout, model));
        instances.push_back(std::move(instance));
      }
    }
  }

  AreaCollision result;
  result.environment = paths.directory.filename().string();
  result.static_soup = std::move(static_soup);
  if (paths.opf) {
    result.static_path = paths.opf->string();
  }
  result.models = std::move(instances);
  result.missing.assign(missing.begin(), missing.end());

  if (paths.arl) {
    try {
      result.area = read_area_layout(*paths.arl).area_name;
    } catch (const std::exception&) {
      // The oracle logs and leaves the area name unset.
    }
  }

  result.soup = merge_collision(result.static_soup ? &*result.static_soup : nullptr,
                                result.models, options.max_triangles);
  return result;
}

std::optional<double> height_below(const physics::TriangleSoup& soup, double x, double y,
                                   std::optional<double> ceiling) {
  std::optional<double> best;
  const auto& vertices = soup.vertices;
  const auto& triangles = soup.triangles;
  for (std::size_t index = 0; index + 2 < triangles.size(); index += 3) {
    const auto ia = static_cast<std::size_t>(triangles[index]) * 3;
    const auto ib = static_cast<std::size_t>(triangles[index + 1]) * 3;
    const auto ic = static_cast<std::size_t>(triangles[index + 2]) * 3;
    if (ia + 2 >= vertices.size() || ib + 2 >= vertices.size() || ic + 2 >= vertices.size()) {
      continue;
    }
    const double ax = vertices[ia], ay = vertices[ia + 1], az = vertices[ia + 2];
    const double bx = vertices[ib], by = vertices[ib + 1], bz = vertices[ib + 2];
    const double cx = vertices[ic], cy = vertices[ic + 1], cz = vertices[ic + 2];
    const double determinant = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy);
    if (determinant > -1e-9 && determinant < 1e-9) {
      continue;
    }
    const double weight_a = ((by - cy) * (x - cx) + (cx - bx) * (y - cy)) / determinant;
    const double weight_b = ((cy - ay) * (x - cx) + (ax - cx) * (y - cy)) / determinant;
    const double weight_c = 1.0 - weight_a - weight_b;
    if (weight_a < -1e-6 || weight_b < -1e-6 || weight_c < -1e-6) {
      continue;
    }
    const double z = weight_a * az + weight_b * bz + weight_c * cz;
    if (ceiling && z > *ceiling) {
      continue;
    }
    if (!best || z > *best) {
      best = z;
    }
  }
  return best;
}

}  // namespace dao::world
