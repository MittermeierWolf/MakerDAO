"""Rigid placement of area objects (Python oracle for ``dao::render``).

The area format stores a position and an ``(x, y, z, w)`` quaternion. The world
is Z-up, so the rotation is applied unchanged. Float32 output is produced with
``struct`` so digests match the C++ double-computation-then-cast path.
"""

from __future__ import annotations

import struct

_IDENTITY = (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0)


def _float32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def placement_matrix(
    position: tuple[float, float, float],
    orientation: tuple[float, float, float, float],
) -> tuple[float, ...]:
    """Column-major 4x4 transform: rotate by the quaternion, then translate."""

    x, y, z, w = orientation
    length = x * x + y * y + z * z + w * w
    if not length > 0.0:
        return (
            1.0, 0.0, 0.0, 0.0,
            0.0, 1.0, 0.0, 0.0,
            0.0, 0.0, 1.0, 0.0,
            _float32(position[0]), _float32(position[1]), _float32(position[2]), 1.0,
        )
    scale = 1.0 / length
    xx = x * x * scale
    yy = y * y * scale
    zz = z * z * scale
    xy = x * y * scale
    xz = x * z * scale
    yz = y * z * scale
    wx = w * x * scale
    wy = w * y * scale
    wz = w * z * scale

    matrix = [
        1.0 - 2.0 * (yy + zz), 2.0 * (xy + wz), 2.0 * (xz - wy), 0.0,
        2.0 * (xy - wz), 1.0 - 2.0 * (xx + zz), 2.0 * (yz + wx), 0.0,
        2.0 * (xz + wy), 2.0 * (yz - wx), 1.0 - 2.0 * (xx + yy), 0.0,
        position[0], position[1], position[2], 1.0,
    ]
    return tuple(_float32(value) for value in matrix)


def transform_point(matrix: tuple[float, ...], point: tuple[float, float, float]) -> tuple[float, float, float]:
    """Apply a column-major transform to a point (used by tests and tools)."""

    x, y, z = point
    return (
        matrix[0] * x + matrix[4] * y + matrix[8] * z + matrix[12],
        matrix[1] * x + matrix[5] * y + matrix[9] * z + matrix[13],
        matrix[2] * x + matrix[6] * y + matrix[10] * z + matrix[14],
    )


__all__ = ["placement_matrix", "transform_point"]
