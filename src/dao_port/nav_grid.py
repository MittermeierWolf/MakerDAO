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

Room ids here are the *navigation* room ids. They are not guaranteed to match
the ``RoomInfo.room_id`` of the RML set: ``lak401d`` walks reference room ``5``
while the RML rooms are ``0, 8, 11994, 12065, ...``, so the two id spaces still
need to be tied together.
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
    room: int
    link: int

    @property
    def walkable(self) -> bool:
        return self.flag == WALKABLE and self.room >= 0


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
    rooms: Sequence[int] = ()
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
            room=self.rooms[flat] if self.rooms else -1,
            link=self.links[flat] if self.links else 0,
        )

    def is_walkable(self, x: float, y: float) -> bool:
        cell = self.cell_at(x, y)
        return cell is not None and cell.walkable

    def walkable_count(self) -> int:
        if not self.rooms:
            return sum(1 for flag in self.flags if flag == WALKABLE)
        return sum(1 for room in self.rooms if room >= 0)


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
        rooms=[int(v) for v in _value(grid, CELL_ROOM, [])],
        links=[int(v) for v in _value(grid, CELL_LINK, [])],
    )
