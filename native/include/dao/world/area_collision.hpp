#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/content/resource_index.hpp"
#include "dao/physics/opf_scene.hpp"
#include "dao/world/model_collision.hpp"
#include "dao/world/room_layout.hpp"

namespace dao::world {

/// Triangle group used for model collision in the merged soup. ``.opf``
/// groups are small non-negative integers, so a negative value keeps both
/// sources distinguishable.
inline constexpr std::int32_t kModelGroup = -2;

struct ModelInstance {
  std::string room;
  std::string model;
  std::string entry;
  std::string container;
  ModelCollision collision;
};

struct AreaCollision {
  std::string environment;
  std::optional<std::string> area;
  std::optional<physics::TriangleSoup> static_soup;
  std::optional<std::string> static_path;
  std::vector<ModelInstance> models;
  std::vector<std::string> missing;
  physics::TriangleSoup soup;

  [[nodiscard]] std::size_t vertices() const noexcept { return soup.vertices.size() / 3; }
  [[nodiscard]] std::size_t triangle_count() const noexcept { return soup.triangle_count(); }
  [[nodiscard]] std::size_t primitive_count() const noexcept;
  [[nodiscard]] std::size_t empty_instances() const noexcept;
};

class AreaCollisionError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct AreaCollisionOptions {
  std::size_t max_triangles = physics::kDefaultMaxTriangles;
  bool include_static = true;
  bool include_models = true;
  /// Installation root. When set and ``index`` is null, the resource index is
  /// built here and shared models are resolved through it.
  std::optional<std::filesystem::path> root;
  /// Optional prebuilt index, used by scans to avoid rebuilding it per area.
  const std::map<std::string, std::vector<content::ResourceCandidate>>* index = nullptr;
};

/// Map lower-case ``.phy`` names to the first container/entry that holds them,
/// in the same container order as the oracle.
[[nodiscard]] std::map<std::string, std::pair<std::filesystem::path, std::string>>
build_phy_index(const std::vector<std::filesystem::path>& containers);

/// Read every room layout of the environment's main RIM, skipping failures.
[[nodiscard]] std::vector<RoomLayout> read_room_layouts(
    const std::filesystem::path& main_rim);

/// Merge the static soup and every placed model into one world soup.
[[nodiscard]] physics::TriangleSoup merge_collision(
    const physics::TriangleSoup* static_soup, const std::vector<ModelInstance>& models,
    std::size_t max_triangles = physics::kDefaultMaxTriangles);

/// Assemble the world collision of one environment directory, ``.arl`` or
/// ``.opf``.
[[nodiscard]] AreaCollision read_area_collision(
    const std::filesystem::path& target,
    const AreaCollisionOptions& options = {});

/// Highest collision triangle surface at ``(x, y)`` at or below ``ceiling``
/// (``std::nullopt`` = no upper bound), in world space.  Mirrors
/// ``dao_port.collision_scene.height_at``: barycentric XY containment and
/// linear Z interpolation in double; vertical triangles support nothing.
[[nodiscard]] std::optional<double> height_below(const physics::TriangleSoup& soup, double x,
                                                 double y,
                                                 std::optional<double> ceiling = std::nullopt);

}  // namespace dao::world
