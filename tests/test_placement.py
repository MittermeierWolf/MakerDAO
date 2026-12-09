from __future__ import annotations

import math

from dao_port.placement import placement_matrix, transform_point


def test_identity_orientation_keeps_the_basis() -> None:
    matrix = placement_matrix((1.0, 2.0, 3.0), (0.0, 0.0, 0.0, 1.0))
    assert matrix[0] == 1.0 and matrix[5] == 1.0 and matrix[10] == 1.0
    assert matrix[12] == 1.0 and matrix[13] == 2.0 and matrix[14] == 3.0


def test_quarter_turn_about_z_maps_x_to_y() -> None:
    half = math.sqrt(0.5)
    matrix = placement_matrix((0.0, 0.0, 0.0), (0.0, 0.0, half, half))
    x, y, z = transform_point(matrix, (1.0, 0.0, 0.0))
    assert abs(x) < 1e-6 and abs(y - 1.0) < 1e-6 and abs(z) < 1e-6


def test_quarter_turn_about_x_maps_y_to_z() -> None:
    half = math.sqrt(0.5)
    matrix = placement_matrix((0.0, 0.0, 0.0), (half, 0.0, 0.0, half))
    x, y, z = transform_point(matrix, (0.0, 1.0, 0.0))
    assert abs(x) < 1e-6 and abs(y) < 1e-6 and abs(z - 1.0) < 1e-6


def test_unnormalised_quaternion_is_normalised() -> None:
    half = math.sqrt(0.5) * 2.0
    matrix = placement_matrix((0.0, 0.0, 0.0), (0.0, 0.0, half, half))
    assert abs(matrix[1] - 1.0) < 1e-6


def test_degenerate_quaternion_keeps_translation() -> None:
    matrix = placement_matrix((4.0, 5.0, 6.0), (0.0, 0.0, 0.0, 0.0))
    assert matrix[0] == 1.0 and matrix[12] == 4.0
