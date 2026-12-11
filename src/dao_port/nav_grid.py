"""Area navigation grid (ARL ``ARPA``/``AreaGrid``): the authoritative walkability map.

The ARL keeps one grid per area:

* ``3086``/``3087`` columns and rows, ``3088`` cell size (metres),
  ``3089`` clearance (agent radius the grid was built for),
* ``3090`` base position, ``3091`` normal (``(0,0,1)`` for flat areas),
* ``3092`` per-cell flags (measured on ``lak401d``: ``10`` = 178,220,
  ``1`` = 43,567, ``9`` = 20,403; every flag-1 cell has a room id, but 23,434
  room cells carry flag ``10`` instead, so ``1`` is a *subset*, not the whole
  walkable set — the difference is not yet explained),
* ``3093`` per-cell height value, ``3114`` per-cell room id (``-1`` = none),
* ``3117`` per-cell link id.

Sizes are ``columns * rows``; ``lak401d`` measures 405 x 598 = 242,190 cells at
0.5 m, of which 67,001 carry a room id (walkable).

The ``3114`` ids are **regions**, not rooms. Measured on ``lak401d`` the grid
uses only ``{0, 1, 5, 6, 11, 15}`` while the RML set has 30 rooms
(``0, 8, 11994, ...``), and one region spans several rooms: region ``5`` covers
34,032 cells inside room ``13885``, 9,447 inside ``8``, 4,123 inside ``12236``,
plus six more rooms. Every walkable cell does fall inside some room's bounds
(0 unmapped), so the spatial join is 1:1 by position even though the id spaces
differ.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Any, Sequence

COLUMNS = 3086
ROWS = 3087
CELL_SIZE = 3088
CLEARANCE = 3089
BASE_POSITION = 3090
NORMAL = 3091
CELL_FLAGS = 3092
CELL_HEIGHT = 3093
CELL_ROOM = 3114
CELL_LINK = 3117
AREA_GRID = 3110

WALKABLE = 1


@dataclass(frozen=True)
class NavCell:
    column: int
    row: int
    flag: int
    height: int
    region: int
    link: int

    @property
    def room(self) -> int:
        """Backwards-compatible alias for :attr:`region`."""
        return self.region

    @property
    def walkable(self) -> bool:
        return self.flag == WALKABLE and self.region >= 0


@dataclass
class NavGrid:
    columns: int
    rows: int
    cell_size: float
    clearance: float
    base_position: tuple[float, float, float]
    normal: tuple[float, float, float]
    flags: Sequence[int]
    heights: Sequence[int] = ()
    regions: Sequence[int] = ()
    links: Sequence[int] = ()

    def __post_init__(self) -> None:
        expected = self.columns * self.rows
        if len(self.flags) != expected:
            raise ValueError(f"flags has {len(self.flags)} cells, expected {expected}")

    def index(self, x: float, y: float) -> int | None:
        """Flat index for a world position, or ``None`` when outside the grid."""
        column = int((x - self.base_position[0]) / self.cell_size)
        row = int((y - self.base_position[1]) / self.cell_size)
        if not (0 <= column < self.columns and 0 <= row < self.rows):
            return None
        return row * self.columns + column

    def cell_at(self, x: float, y: float) -> NavCell | None:
        flat = self.index(x, y)
        if flat is None:
            return None
        return NavCell(
            column=flat % self.columns,
            row=flat // self.columns,
            flag=self.flags[flat],
            height=self.heights[flat] if self.heights else 0,
            region=self.regions[flat] if self.regions else -1,
            link=self.links[flat] if self.links else 0,
        )

    def cell_center(self, column: int, row: int) -> tuple[float, float]:
        """World ``(x, y)`` of a cell centre."""
        return (
            self.base_position[0] + (column + 0.5) * self.cell_size,
            self.base_position[1] + (row + 0.5) * self.cell_size,
        )

    def is_walkable(self, x: float, y: float) -> bool:
        cell = self.cell_at(x, y)
        return cell is not None and cell.walkable

    def digest(self) -> int:
        """FNV-1a 64 over dimensions, flags and regions (matches the C++ side)."""
        hash_value = 0xCBF29CE484222325
        for value in (self.columns, self.rows, len(self.flags)):
            hash_value = _fnv_u32(hash_value, value)
        for flag in self.flags:
            hash_value = _fnv_u32(hash_value, flag)
        for region in self.regions:
            hash_value = _fnv_u32(hash_value, region)
        return hash_value

    def walkable_count(self) -> int:
        if not self.regions:
            return sum(1 for flag in self.flags if flag == WALKABLE)
        return sum(1 for region in self.regions if region >= 0)


def _fnv_u32(hash_value: int, value: int) -> int:
    for shift in range(0, 32, 8):
        hash_value ^= (int(value) >> shift) & 0xFF
        hash_value = (hash_value * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return hash_value


def _value(grid: Any, label: int, default: Any = None) -> Any:
    field = grid.get(label) if hasattr(grid, "get") else None
    if field is None:
        return default
    return getattr(field, "value", field)


def parse_nav_grid(grid: object) -> NavGrid:
    """Build a :class:`NavGrid` from the ARL's ``AreaGrid`` struct."""
    columns = int(_value(grid, COLUMNS, 0) or 0)
    rows = int(_value(grid, ROWS, 0) or 0)
    if columns <= 0 or rows <= 0:
        raise ValueError("navigation grid has no dimensions")
    base = tuple(float(v) for v in _value(grid, BASE_POSITION, (0.0, 0.0, 0.0)))
    normal = tuple(float(v) for v in _value(grid, NORMAL, (0.0, 0.0, 1.0)))
    return NavGrid(
        columns=columns,
        rows=rows,
        cell_size=float(_value(grid, CELL_SIZE, 0.5)),
        clearance=float(_value(grid, CLEARANCE, 0.0)),
        base_position=base,  # type: ignore[arg-type]
        normal=normal,  # type: ignore[arg-type]
        flags=[int(v) for v in _value(grid, CELL_FLAGS, [])],
        heights=[int(v) for v in _value(grid, CELL_HEIGHT, [])],
        regions=[int(v) for v in _value(grid, CELL_ROOM, [])],
        links=[int(v) for v in _value(grid, CELL_LINK, [])],
    )
