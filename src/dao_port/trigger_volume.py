"""Trigger volumes (the ARE ``Geometry`` polygon) and point containment.

A placed trigger row in the ``ARE`` carries a ``Geometry`` list of points
relative to the trigger position: local XY forms the trigger polygon, the Z of
each vertex is its terrain height. The volume is treated as a vertical prism
(Z ignored). Rows without a tag or a ``.utt`` template are editor polygons with
no script and are skipped.

The C++ runtime has the same reader in
``native/src/world/trigger_volume.cpp``.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

from .area_objects import AreaObjects
from .model_collision import pose_from


@dataclass(frozen=True)
class TriggerVolume:
    tag: str
    template: str
    object_index: int
    position: tuple[float, float, float]
    orientation: tuple[float, float, float, float]
    polygon: tuple[tuple[float, float], ...]


def read_trigger_volumes(area: AreaObjects) -> tuple[TriggerVolume, ...]:
    """Volumes of the placed triggers that have a polygon, tag and template."""
    volumes: list[TriggerVolume] = []
    for index, obj in enumerate(area.objects):
        if obj.kind != "trigger" or len(obj.geometry) < 3:
            continue
        if not obj.tag or not obj.template_resref:
            continue
        volumes.append(
            TriggerVolume(
                tag=obj.tag,
                template=obj.template_resref,
                object_index=index,
                position=obj.position,
                orientation=obj.orientation,
                polygon=tuple((point[0], point[1]) for point in obj.geometry),
            )
        )
    return tuple(volumes)


def trigger_contains(volume: TriggerVolume, x: float, y: float) -> bool:
    """Whether world ``(x, y)`` is inside the polygon (even-odd crossing test)."""
    if len(volume.polygon) < 3:
        return False
    pose = pose_from(volume.position, volume.orientation)
    dx = x - volume.position[0]
    dy = y - volume.position[1]
    # Local coordinates are R^T * delta (pose stores row-major R in [0..8]).
    lx = pose[0] * dx + pose[3] * dy
    ly = pose[1] * dx + pose[4] * dy
    inside = False
    count = len(volume.polygon)
    for i in range(count):
        ax, ay = volume.polygon[i - 1]
        bx, by = volume.polygon[i]
        if (ay > ly) != (by > ly):
            cross_x = ax + (ly - ay) / (by - ay) * (bx - ax)
            if lx < cross_x:
                inside = not inside
    return inside


def polygon_area(volume: TriggerVolume) -> float:
    """Signed area of the trigger polygon (shoelace); sign is winding."""
    if len(volume.polygon) < 3:
        return 0.0
    total = 0.0
    count = len(volume.polygon)
    for index in range(count):
        x1, y1 = volume.polygon[index - 1]
        x2, y2 = volume.polygon[index]
        total += x1 * y2 - x2 * y1
    return total / 2.0


def polygon_perimeter(volume: TriggerVolume) -> float:
    if len(volume.polygon) < 3:
        return 0.0
    total = 0.0
    count = len(volume.polygon)
    for index in range(count):
        x1, y1 = volume.polygon[index - 1]
        x2, y2 = volume.polygon[index]
        total += math.hypot(x2 - x1, y2 - y1)
    return total
