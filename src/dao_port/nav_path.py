"""A* path finding over an ARL navigation grid.

The grid is the source of walkability the engine itself uses (see
``docs/native/phase-36-level-geometry.md``): the placed ``.phy``/``.opf``
collision covers only a fraction of the floor, so a path is found on the grid and
the height along it comes from collision.

Costs are integers on purpose. ``1000`` per straight step and ``1414`` per diagonal
step keep the search exactly reproducible in C++ — the two implementations must
return the same cells for the same query, and floating-point costs would make the
tie-breaking depend on rounding.
"""

from __future__ import annotations

import heapq
from dataclasses import dataclass

from .nav_grid import NavGrid, _fnv_u32

STRAIGHT_COST = 1000
DIAGONAL_COST = 1414

#: Neighbour order is part of the contract: both implementations expand in this
#: order so that equal-cost paths resolve to the same cells.
NEIGHBOURS = (
    (1, 0, STRAIGHT_COST),
    (-1, 0, STRAIGHT_COST),
    (0, 1, STRAIGHT_COST),
    (0, -1, STRAIGHT_COST),
    (1, 1, DIAGONAL_COST),
    (1, -1, DIAGONAL_COST),
    (-1, 1, DIAGONAL_COST),
    (-1, -1, DIAGONAL_COST),
)


class NavPathError(ValueError):
    """Raised when a query cannot start or end on the grid."""


@dataclass(frozen=True)
class NavPath:
    start: tuple[int, int]
    goal: tuple[int, int]
    cells: tuple[tuple[int, int], ...]
    cost: int

    @property
    def steps(self) -> int:
        return max(0, len(self.cells) - 1)


def _walkable_at(grid: NavGrid, column: int, row: int) -> bool:
    if not (0 <= column < grid.columns and 0 <= row < grid.rows):
        return False
    flat = row * grid.columns + column
    flag = grid.flags[flat]
    region = grid.regions[flat] if grid.regions else 0
    return flag == 1 and region >= 0


def _heuristic(ax: int, ay: int, bx: int, by: int) -> int:
    """Octile distance with the integer step costs (never overestimates)."""
    dx = abs(ax - bx)
    dy = abs(ay - by)
    if dx < dy:
        dx, dy = dy, dx
    return STRAIGHT_COST * dx + (DIAGONAL_COST - STRAIGHT_COST) * dy


def _cell_of(grid: NavGrid, x: float, y: float, what: str) -> tuple[int, int]:
    flat = grid.index(x, y)
    if flat is None:
        raise NavPathError(f"{what} ({x:g}, {y:g}) is outside the grid")
    column = flat % grid.columns
    row = flat // grid.columns
    if not _walkable_at(grid, column, row):
        raise NavPathError(f"{what} ({x:g}, {y:g}) is not a walkable cell")
    return column, row


def find_path(grid: NavGrid, start: tuple[float, float],
              goal: tuple[float, float]) -> NavPath | None:
    """A* between two world positions, or ``None`` when no path exists."""
    start_cell = _cell_of(grid, start[0], start[1], "start")
    goal_cell = _cell_of(grid, goal[0], goal[1], "goal")
    if start_cell == goal_cell:
        return NavPath(start_cell, goal_cell, (start_cell,), 0)

    columns = grid.columns
    goal_flat = goal_cell[1] * columns + goal_cell[0]
    start_flat = start_cell[1] * columns + start_cell[0]

    best = {start_flat: 0}
    came_from: dict[int, int] = {}
    # Heap entries carry the flat index as the tie-break, so equal-cost frontiers
    # always expand in the same order on both sides.
    frontier = [(_heuristic(start_cell[0], start_cell[1], goal_cell[0], goal_cell[1]),
                 start_flat)]
    closed: set[int] = set()
    while frontier:
        _, current = heapq.heappop(frontier)
        if current in closed:
            continue
        if current == goal_flat:
            cells: list[tuple[int, int]] = []
            node = current
            while node != start_flat:
                cells.append((node % columns, node // columns))
                node = came_from[node]
            cells.append(start_cell)
            cells.reverse()
            return NavPath(start_cell, goal_cell, tuple(cells), best[goal_flat])
        closed.add(current)
        column = current % columns
        row = current // columns
        for dx, dy, step_cost in NEIGHBOURS:
            next_column = column + dx
            next_row = row + dy
            if not _walkable_at(grid, next_column, next_row):
                continue
            if dx != 0 and dy != 0:
                # No corner cutting: both orthogonals must be walkable.
                if not _walkable_at(grid, column + dx, row) or not _walkable_at(
                        grid, column, row + dy):
                    continue
            next_flat = next_row * columns + next_column
            if next_flat in closed:
                continue
            tentative = best[current] + step_cost
            if tentative < best.get(next_flat, 1 << 62):
                best[next_flat] = tentative
                came_from[next_flat] = current
                heapq.heappush(frontier,
                               (tentative + _heuristic(next_column, next_row,
                                                       goal_cell[0], goal_cell[1]),
                                next_flat))
    return None


def path_digest(path: NavPath) -> int:
    """FNV-1a 64 over the cost and the cell run, so C++ can be compared exactly."""
    value = 0xCBF29CE484222325
    for number in (path.cost, len(path.cells)):
        value = _fnv_u32(value, number)
    for column, row in path.cells:
        value = _fnv_u32(value, column)
        value = _fnv_u32(value, row)
    return value


def waypoints(grid: NavGrid, path: NavPath) -> list[tuple[float, float]]:
    """World cell centres along the path."""
    return [grid.cell_center(column, row) for column, row in path.cells]
