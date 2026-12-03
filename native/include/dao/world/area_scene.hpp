#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/resource_index.hpp"
#include "dao/world/area_collision.hpp"
#include "dao/world/area_layout.hpp"
#include "dao/world/navigation.hpp"
#include "dao/world/room_layout.hpp"

namespace dao::world {

class AreaSceneError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Environment directory and ``.arl`` path of a name, directory, ARL or OPF.
struct EnvironmentPaths {
  std::filesystem::path directory;
  std::filesystem::path arl_path;
};

/// Resolve an environment reference the same way as the Python oracle. A bare
/// name requires ``root`` and resolves under ``packages/core/env``.
[[nodiscard]] EnvironmentPaths resolve_environment(
    std::string_view target, const std::optional<std::filesystem::path>& root = std::nullopt);

/// One area joined from ``ARL`` metadata, the navigation grid, the room
/// layouts and the collision soup.
struct AreaScene {
  std::string environment;
  std::filesystem::path directory;
  std::filesystem::path arl_path;
  AreaLayout layout;
  std::optional<NavigationGrid> navigation;
  std::vector<RoomLayout> rooms;
  std::optional<AreaCollision> collision;
  std::vector<std::string> warnings;

  [[nodiscard]] std::size_t room_count() const noexcept { return rooms.size(); }
  [[nodiscard]] std::size_t model_instances() const noexcept;
  [[nodiscard]] std::optional<std::int64_t> navigation_cells() const noexcept;
};

struct AreaSceneOptions {
  bool include_navigation = true;
  bool include_collision = true;
  std::optional<std::filesystem::path> root;
  /// Optional prebuilt index, shared by scans to avoid rebuilding it per area.
  const std::map<std::string, std::vector<content::ResourceCandidate>>* index = nullptr;
  std::size_t max_triangles = physics::kDefaultMaxTriangles;
};

/// Load one area scene in memory. Missing navigation is reported through
/// ``warnings`` and does not fail; missing layouts or RIMs do.
[[nodiscard]] AreaScene load_area_scene(std::string_view target,
                                        const AreaSceneOptions& options = {});

}  // namespace dao::world
