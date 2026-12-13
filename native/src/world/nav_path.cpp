#include "dao/world/nav_path.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <limits>
#include <queue>
#include <string>
#include <utility>

#include "dao/hash/fnv1a.hpp"

namespace dao::world {
namespace {

/// Fixed expansion order; the Python oracle uses the same list.
constexpr std::array<std::array<int, 3>, 8> kNeighbours = {{
    {{1, 0, static_cast<int>(kNavStraightCost)}},
    {{-1, 0, static_cast<int>(kNavStraightCost)}},
    {{0, 1, static_cast<int>(kNavStraightCost)}},
    {{0, -1, static_cast<int>(kNavStraightCost)}},
    {{1, 1, static_cast<int>(kNavDiagonalCost)}},
    {{1, -1, static_cast<int>(kNavDiagonalCost)}},
    {{-1, 1, static_cast<int>(kNavDiagonalCost)}},
    {{-1, -1, static_cast<int>(kNavDiagonalCost)}},
}};

[[nodiscard]] bool walkable_cell(const NavGrid& grid, int column, int row) {
  if (column < 0 || row < 0 || column >= grid.columns() || row >= grid.rows()) {
    return false;
  }
  const std::size_t flat = static_cast<std::size_t>(row) * grid.columns() + column;
  const auto& flags = grid.flags();
  const auto& regions = grid.regions();
  if (flat >= flags.size()) {
    return false;
  }
  const int region = flat < regions.size() ? regions[flat] : 0;
  return flags[flat] == 1 && region >= 0;
}

/// Octile distance with the integer step costs (never overestimates).
[[nodiscard]] std::int64_t heuristic(int ax, int ay, int bx, int by) {
  int dx = std::abs(ax - bx);
  int dy = std::abs(ay - by);
  if (dx < dy) {
    std::swap(dx, dy);
  }
  return kNavStraightCost * dx + (kNavDiagonalCost - kNavStraightCost) * dy;
}

struct Entry {
  std::int64_t priority = 0;
  std::int64_t flat = 0;
};

/// ``std::priority_queue`` is a max-heap; this comparator turns it into a min-heap
/// ordered by priority, then by cell index, so ties resolve identically on both
/// implementations.
struct EntryGreater {
  bool operator()(const Entry& left, const Entry& right) const {
    if (left.priority != right.priority) {
      return left.priority > right.priority;
    }
    return left.flat > right.flat;
  }
};

[[nodiscard]] std::pair<int, int> cell_of(const NavGrid& grid, double x, double y,
                                          const char* what) {
  const auto flat = grid.index(x, y);
  if (flat < 0) {
    throw NavGridError(std::string(what) + " is outside the grid");
  }
  const int column = static_cast<int>(flat % grid.columns());
  const int row = static_cast<int>(flat / grid.columns());
  if (!walkable_cell(grid, column, row)) {
    throw NavGridError(std::string(what) + " is not a walkable cell");
  }
  return {column, row};
}

}  // namespace

std::optional<NavPath> find_path(const NavGrid& grid, double start_x, double start_y,
                                 double goal_x, double goal_y) {
  const auto start = cell_of(grid, start_x, start_y, "start");
  const auto goal = cell_of(grid, goal_x, goal_y, "goal");
  if (start == goal) {
    NavPath same;
    same.cells.emplace_back(start);
    return same;
  }

  const auto columns = grid.columns();
  const auto total = static_cast<std::size_t>(grid.columns()) * grid.rows();
  const auto start_flat = static_cast<std::int64_t>(start.second) * columns + start.first;
  const auto goal_flat = static_cast<std::int64_t>(goal.second) * columns + goal.first;

  constexpr std::int64_t kUnreached = std::numeric_limits<std::int64_t>::max();
  std::vector<std::int64_t> best(total, kUnreached);
  std::vector<std::int64_t> came_from(total, -1);
  std::vector<bool> closed(total, false);
  std::priority_queue<Entry, std::vector<Entry>, EntryGreater> frontier;
  best[static_cast<std::size_t>(start_flat)] = 0;
  frontier.push({heuristic(start.first, start.second, goal.first, goal.second), start_flat});

  while (!frontier.empty()) {
    const auto current = frontier.top().flat;
    frontier.pop();
    if (closed[static_cast<std::size_t>(current)]) {
      continue;
    }
    if (current == goal_flat) {
      NavPath path;
      path.cost = best[static_cast<std::size_t>(goal_flat)];
      std::int64_t node = current;
      while (node != start_flat) {
        path.cells.emplace_back(static_cast<int>(node % columns),
                                static_cast<int>(node / columns));
        node = came_from[static_cast<std::size_t>(node)];
      }
      path.cells.emplace_back(start);
      std::reverse(path.cells.begin(), path.cells.end());
      return path;
    }
    closed[static_cast<std::size_t>(current)] = true;
    const int column = static_cast<int>(current % columns);
    const int row = static_cast<int>(current / columns);
    for (const auto& neighbour : kNeighbours) {
      const int next_column = column + neighbour[0];
      const int next_row = row + neighbour[1];
      if (!walkable_cell(grid, next_column, next_row)) {
        continue;
      }
      const bool diagonal = neighbour[0] != 0 && neighbour[1] != 0;
      if (diagonal && (!walkable_cell(grid, column + neighbour[0], row) ||
                       !walkable_cell(grid, column, row + neighbour[1]))) {
        // No corner cutting: both orthogonals must be walkable.
        continue;
      }
      const auto next_flat = static_cast<std::int64_t>(next_row) * columns + next_column;
      if (closed[static_cast<std::size_t>(next_flat)]) {
        continue;
      }
      const auto tentative = best[static_cast<std::size_t>(current)] + neighbour[2];
      if (tentative < best[static_cast<std::size_t>(next_flat)]) {
        best[static_cast<std::size_t>(next_flat)] = tentative;
        came_from[static_cast<std::size_t>(next_flat)] = current;
        frontier.push({tentative + heuristic(next_column, next_row, goal.first, goal.second),
                       next_flat});
      }
    }
  }
  return std::nullopt;
}

std::uint64_t path_digest(const NavPath& path) {
  hash::Fnv1a64 hasher;
  hasher.u32(static_cast<std::uint32_t>(path.cost));
  hasher.u32(static_cast<std::uint32_t>(path.cells.size()));
  for (const auto& [column, row] : path.cells) {
    hasher.u32(static_cast<std::uint32_t>(column));
    hasher.u32(static_cast<std::uint32_t>(row));
  }
  return hasher.value();
}

}  // namespace dao::world
