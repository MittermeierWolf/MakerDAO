"""A* over the nav grid.

The oracle exercises the algorithm on synthetic grids: Python's ARL reader skips the
bulk ``NAVI`` lists by design (never load hundreds of thousands of cells), so the
retail grid is only available on the C++ side. The two implementations therefore
share **golden values** — cost, cell count and digest — pinned here and asserted by
the native test, which is what keeps them from drifting apart.
"""

from __future__ import annotations

import pytest

from dao_port.nav_grid import NavGrid
from dao_port.nav_path import (
    DIAGONAL_COST,
    STRAIGHT_COST,
    NavPathError,
    find_path,
    path_digest,
)


def _grid(columns: int, rows: int, blocked: set[tuple[int, int]] | None = None,
          cell_size: float = 1.0) -> NavGrid:
    """A grid whose cells are all walkable except ``blocked``."""
    blocked = blocked or set()
    flags = []
    regions = []
    for row in range(rows):
        for column in range(columns):
            if (column, row) in blocked:
                flags.append(0)
                regions.append(-1)
            else:
                flags.append(1)
                regions.append(1)
    return NavGrid(
        columns=columns,
        rows=rows,
        cell_size=cell_size,
        clearance=0.5,
        base_position=(0.0, 0.0, 0.0),
        normal=(0.0, 0.0, 1.0),
        flags=flags,
        regions=regions,
    )


def test_diagonal_path_across_an_open_grid():
    grid = _grid(5, 5)
    path = find_path(grid, (0.5, 0.5), (4.5, 4.5))
    assert path is not None
    assert path.cells[0] == (0, 0)
    assert path.cells[-1] == (4, 4)
    assert path.steps == 4
    assert path.cost == 4 * DIAGONAL_COST
    assert path.cells == ((0, 0), (1, 1), (2, 2), (3, 3), (4, 4))
    # Golden value the native implementation must reproduce.
    assert f"{path_digest(path):016x}" == "3ec7b5cbec5a687e"


def test_wall_forces_the_same_detour_in_both_implementations():
    blocked = {(1, row) for row in range(3)}
    grid = _grid(4, 4, blocked)
    path = find_path(grid, (0.5, 0.5), (2.5, 0.5))
    assert path is not None
    assert path.cells[0] == (0, 0)
    assert path.cells[-1] == (2, 0)
    # Down, around the wall at row 3, and back up: no cell may be blocked.
    assert all(cell not in blocked for cell in path.cells)
    # Around the wall: three straight steps down, two across, three back up. No
    # diagonal is taken because every diagonal around a corner would cut it.
    assert path.cost == 8 * STRAIGHT_COST
    assert f"{path_digest(path):016x}" == "ef02bba37673068b"


def test_unreachable_goal_returns_none():
    blocked = {(column, 1) for column in range(5)}
    grid = _grid(5, 3, blocked)
    assert find_path(grid, (0.5, 0.5), (2.5, 2.5)) is None


def test_outside_or_blocked_endpoints_raise():
    grid = _grid(3, 3, {(1, 1)})
    with pytest.raises(NavPathError):
        find_path(grid, (-5.0, 0.5), (1.5, 1.5))
    with pytest.raises(NavPathError):
        find_path(grid, (0.5, 0.5), (1.5, 1.5))


def test_no_corner_cutting():
    # Diagonal between (1,1) and (2,2) is refused because (2,1) is blocked.
    grid = _grid(3, 3, {(2, 1)})
    path = find_path(grid, (1.5, 1.5), (2.5, 2.5))
    assert path is not None
    # The only legal route is around: through (1,2) or (2,0)... (2,0) is not adjacent.
    assert path.cells == ((1, 1), (1, 2), (2, 2))
    assert path.cost == 2 * STRAIGHT_COST
    assert f"{path_digest(path):016x}" == "fb6f1fc6bd05f058"
