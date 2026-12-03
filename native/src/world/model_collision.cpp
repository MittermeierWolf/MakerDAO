#include "dao/world/model_collision.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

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

[[nodiscard]] physics::Pose shape_pose(const physics::PhyShape& shape) {
  return physics::pose_from(shape.position ? &*shape.position : nullptr,
                            shape.rotation ? &*shape.rotation : nullptr, 1.0);
}

[[nodiscard]] std::pair<std::optional<std::array<double, 3>>,
                        std::optional<std::array<double, 3>>>
mesh_bounds(const std::vector<WorldMesh>& meshes) {
  std::optional<std::array<double, 3>> minimum;
  std::optional<std::array<double, 3>> maximum;
  for (const auto& mesh : meshes) {
    if (mesh.vertices.empty()) {
      continue;
    }
    std::array<double, 3> low{};
    std::array<double, 3> high{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
      low[axis] = mesh.vertices[axis];
      high[axis] = mesh.vertices[axis];
    }
    for (std::size_t index = 3; index + 2 < mesh.vertices.size(); index += 3) {
      for (std::size_t axis = 0; axis < 3; ++axis) {
        const auto value = static_cast<double>(mesh.vertices[index + axis]);
        low[axis] = std::min(low[axis], value);
        high[axis] = std::max(high[axis], value);
      }
    }
    if (!minimum) {
      minimum = low;
      maximum = high;
    } else {
      for (std::size_t axis = 0; axis < 3; ++axis) {
        (*minimum)[axis] = std::min((*minimum)[axis], low[axis]);
        (*maximum)[axis] = std::max((*maximum)[axis], high[axis]);
      }
    }
  }
  return {minimum, maximum};
}

}  // namespace

std::size_t ModelCollision::triangle_count() const noexcept {
  std::size_t total = 0;
  for (const auto& mesh : meshes) {
    total += mesh.triangle_count();
  }
  return total;
}

std::size_t ModelCollision::vertex_count() const noexcept {
  std::size_t total = 0;
  for (const auto& mesh : meshes) {
    total += mesh.vertex_count();
  }
  return total;
}

physics::Pose room_model_pose(const RoomLayout* room, const RoomModel& model) {
  const auto room_pose =
      physics::pose_from(room != nullptr && room->position ? &*room->position : nullptr,
                         room != nullptr && room->orientation ? &*room->orientation : nullptr,
                         1.0);
  const auto scale = model.scale ? *model.scale : 1.0;
  const auto model_pose = physics::pose_from(
      model.position ? &*model.position : nullptr,
      model.orientation ? &*model.orientation : nullptr, scale);
  return physics::compose(room_pose, model_pose);
}

ModelCollision place_scene(const physics::PhyScene& scene, const physics::Pose& pose) {
  ModelCollision collision;
  collision.model = scene.name;
  collision.entry = scene.entry;
  collision.pose = pose;
  collision.meshes.reserve(scene.shapes.size());
  collision.primitives.reserve(scene.shapes.size());

  for (const auto& shape : scene.shapes) {
    const auto world = physics::compose(pose, shape_pose(shape));
    if (shape.mesh) {
      WorldMesh mesh;
      mesh.vertices = physics::transform_points(shape.mesh->vertices, world);
      mesh.triangles = shape.mesh->triangles;
      mesh.flags = shape.mesh->flags;
      collision.meshes.push_back(std::move(mesh));
    } else {
      WorldPrimitive primitive;
      primitive.kind = std::string(physics::to_string(shape.kind));
      primitive.pose = world;
      primitive.radius = shape.radius;
      primitive.height = shape.height;
      primitive.dimensions = shape.dimensions;
      collision.primitives.push_back(std::move(primitive));
    }
  }

  auto [minimum, maximum] = mesh_bounds(collision.meshes);
  collision.bounds_min = minimum;
  collision.bounds_max = maximum;
  return collision;
}

std::pair<fs::path, std::string> find_phy_container(const fs::path& rml_container,
                                                    std::string_view model) {
  const auto target = lower_ascii(std::string(model) + ".phy");
  std::vector<fs::path> candidates{rml_container};
  std::error_code error;
  auto directory = rml_container.parent_path();
  if (directory.empty()) {
    directory = fs::path(".");
  }
  for (fs::directory_iterator iterator(directory, error), end; iterator != end;
       iterator.increment(error)) {
    if (error) {
      error.clear();
      continue;
    }
    const auto path = iterator->path();
    if (path == rml_container) {
      continue;
    }
    if (lower_ascii(path.extension().string()) != ".rim") {
      continue;
    }
    if (ends_with_ci(path.filename().string(), ".gpu.rim")) {
      continue;
    }
    candidates.push_back(path);
  }
  std::sort(candidates.begin() + 1, candidates.end(),
            [](const fs::path& left, const fs::path& right) {
              return left.string() < right.string();
            });

  for (const auto& container : candidates) {
    std::vector<std::string> names;
    try {
      names = physics::list_phy_entries(container);
    } catch (const std::exception&) {
      continue;
    }
    for (const auto& name : names) {
      if (lower_ascii(name) == target) {
        return {container, name};
      }
    }
  }
  throw ModelCollisionError("no .phy entry for model '" + std::string(model) + "'");
}

ModelCollision read_model_collision(
    const fs::path& rml_container, std::string_view rml_entry, std::string_view model,
    const std::optional<fs::path>& phy_container,
    const std::optional<std::string>& phy_entry) {
  RoomLayout room;
  try {
    room = read_room_layout(rml_container, rml_entry);
  } catch (const std::exception& error) {
    throw ModelCollisionError(error.what());
  }

  const auto wanted = lower_ascii(std::string(model));
  const RoomModel* record = nullptr;
  for (const auto& item : room.models) {
    if (lower_ascii(item.file) == wanted) {
      record = &item;
      break;
    }
  }
  if (record == nullptr) {
    throw ModelCollisionError("model '" + std::string(model) + "' is not in '" +
                              std::string(rml_entry) + "'");
  }

  fs::path container;
  std::string entry;
  if (phy_container && phy_entry) {
    container = *phy_container;
    entry = *phy_entry;
  } else if (phy_container) {
    container = *phy_container;
    entry = std::string(model) + ".phy";
  } else {
    std::tie(container, entry) = find_phy_container(rml_container, model);
  }

  physics::PhyScene scene;
  try {
    scene = physics::read_phy_entry(container, entry);
  } catch (const std::exception& error) {
    throw ModelCollisionError(error.what());
  }
  return place_scene(scene, room_model_pose(&room, *record));
}

}  // namespace dao::world
