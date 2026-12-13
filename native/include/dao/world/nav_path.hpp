#pragma once

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "dao/world/nav_grid.hpp"

namespace dao::world {

/// One straight step, in the integer cost units both implementations share.
inline constexpr std::int64_t kNavStraightCost = 1000;
/// One diagonal step: ``sqrt(2) * 1000`` rounded down, so the heuristic never
/// overestimates.
inline constexpr std::int64_t kNavDiagonalCost = 1414;

/// A path across the nav grid, in cell coordinates.
struct NavPath {
  std::vector<std::pair<int, int>> cells;
  std::int64_t cost = 0;

  [[nodiscard]] std::size_t steps() const noexcept {
    return cells.empty() ? 0 : cells.size() - 1;
  }
};

/// A* between two world positions.
///
/// The nav grid is the walkability source the engine uses; the placement collision
/// only supplies heights (see ``docs/native/phase-36-level-geometry.md``). Throws
/// ``NavGridError`` when an endpoint is outside the grid or not walkable, and
/// returns nothing when no route exists.
///
/// The integer costs and the fixed neighbour order make the search reproducible:
/// ``src/dao_port/nav_path.py`` returns the same cells, and the tests pin the same
/// digests on both sides.
[[nodiscard]] std::optional<NavPath> find_path(const NavGrid& grid, double start_x,
                                               double start_y, double goal_x,
                                               double goal_y);

/// FNV-1a 64 over the cost and the cell run; the Python oracle computes the same.
[[nodiscard]] std::uint64_t path_digest(const NavPath& path);

}  // namespace dao::world
