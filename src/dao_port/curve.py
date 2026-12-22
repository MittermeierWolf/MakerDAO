"""Evaluate ``CURV`` cutscene curves.

A curve has a base value and a list of keys (time, value).  The observed
engine semantics (phase 44, three transition kinds):

* no keys -> the base value (``0x14e6``);
* time before the first / after the last key -> clamped to that key's value;
* within 1e-4 s of a key -> that key's value;
* kind 0: cubic Bezier from key ``i`` to ``i+1``; the two stored control
  points are the inner Bezier handles.  The parameter is solved by bisection
  (20 iterations, epsilon 1e-5) over the time coordinate;
* kind 1: linear interpolation between the keys;
* kind 2: step/hold -- the value of key ``i`` until key ``i+1`` is reached.

Arithmetic is emulated in IEEE-754 binary32 to stay close to the engine's
``float`` evaluation and to the C++ port.
"""

from __future__ import annotations

import math
import struct

from .cutscene import CurveKey

_BEZIER_EPSILON = 1e-5  # float32 constant in the engine


def f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def _cubic(points: tuple[tuple[float, float], ...], coordinate: int, s: float) -> float:
    u = f32(1.0 - s)
    u2 = f32(u * u)
    w0 = f32(u2 * u)
    w1 = f32(3.0 * u2 * s)
    s2 = f32(s * s)
    w2 = f32(3.0 * u * s2)
    w3 = f32(s2 * s)
    value = f32(w1 * points[1][coordinate])
    value = f32(value + f32(w0 * points[0][coordinate]))
    value = f32(value + f32(w2 * points[2][coordinate]))
    value = f32(value + f32(w3 * points[3][coordinate]))
    return value


def _solve_parameter(points: tuple[tuple[float, float], ...], time: float) -> float:
    high = 1.0
    low = 0.0
    mid = 0.0
    for _ in range(20):
        mid = f32(f32(high - low) * 0.5 + low)
        error = f32(_cubic(points, 0, mid) - time)
        if math.fabs(error) <= _BEZIER_EPSILON:
            break
        if error > 0.0:
            high = mid
        else:
            low = mid
    return mid


def _bezier_derivative(points: tuple[tuple[float, float], ...], time: float) -> float:
    """Bezier::DerivativeAt (0x007CCF90): the curve-value derivative."""
    s = _solve_parameter(points, time)
    term = ((3.0 - s * 12.0) + s * 9.0 * s) * points[1][1]
    term += points[0][1] * ((s * 6.0 - 3.0 * s * s) - 3.0)
    term += points[2][1] * (s * 6.0 - s * 9.0 * s)
    term += points[3][1] * (3.0 * s * s)
    return f32(term)


def slope_at(curve: CurveKey, t: float) -> float:
    """Evaluate Cutscene::Curve::SlopeAt (0x007D2760) at time ``t``."""
    points = curve.points
    count = len(points)
    if count <= 1:
        return 0.0
    time = f32(t)
    first_time = f32(points[0].a)
    last_time = f32(points[count - 1].a)
    if time <= first_time:
        time = first_time
    elif time >= last_time:
        time = last_time
    index = 0
    for i in range(1, count):
        if f32(points[i].a) >= time:
            index = i - 1
            break
    next_index = index + 1
    segment = f32(f32(points[next_index].a) - f32(points[index].a))
    if segment <= 1e-6:
        return 0.0
    tangent = curve.tangents[index] if index < len(curve.tangents) else None
    kind = tangent.kind if tangent is not None else 0
    if kind == 0:
        p0 = (f32(points[index].a), f32(points[index].b))
        p3 = (f32(points[next_index].a), f32(points[next_index].b))
        if tangent is not None:
            c1 = (f32(tangent.in_a), f32(tangent.in_b))
            c2 = (f32(tangent.out_a), f32(tangent.out_b))
        else:
            c1 = (0.0, 0.0)
            c2 = (0.0, 0.0)
        controls = (p0, c1, c2, p3)
        return f32(_bezier_derivative(controls, time) / segment)
    if kind == 1:
        v0 = f32(points[index].b)
        v1 = f32(points[next_index].b)
        return f32(f32(v1 - v0) / segment)
    return 0.0


def value_at(curve: CurveKey, t: float) -> float:
    """Evaluate ``curve`` at cutscene time ``t`` (seconds)."""

    time = f32(t)
    points = curve.points
    if not points:
        return f32(curve.value)
    count = len(points)
    first_time = f32(points[0].a)
    first_value = f32(points[0].b)
    if time <= first_time:
        return first_value
    last_time = f32(points[count - 1].a)
    last_value = f32(points[count - 1].b)
    if time >= last_time:
        return last_value
    index = 0
    found = False
    for i in range(1, count):
        vertex_time = f32(points[i].a)
        if time - 0.0001 < vertex_time and vertex_time < time + 0.0001:
            return f32(points[i].b)
        if time < vertex_time:
            index = i - 1
            found = True
            break
    if not found:
        return f32(curve.value)
    tangent = curve.tangents[index] if index < len(curve.tangents) else None
    kind = tangent.kind if tangent is not None else 0
    if kind == 0:
        p0 = (f32(points[index].a), f32(points[index].b))
        p3 = (f32(points[index + 1].a), f32(points[index + 1].b))
        if tangent is not None:
            c1 = (f32(tangent.in_a), f32(tangent.in_b))
            c2 = (f32(tangent.out_a), f32(tangent.out_b))
        else:
            c1 = (0.0, 0.0)
            c2 = (0.0, 0.0)
        controls = (p0, c1, c2, p3)
        parameter = _solve_parameter(controls, time)
        return _cubic(controls, 1, parameter)
    if kind == 1:
        t0 = f32(points[index].a)
        v0 = f32(points[index].b)
        t1 = f32(points[index + 1].a)
        v1 = f32(points[index + 1].b)
        fraction = f32(f32(time - t0) / f32(t1 - t0)) if t1 != t0 else 0.0
        return f32(v0 + fraction * (v1 - v0))
    if kind == 2:
        return f32(points[index].b)
    return f32(curve.value)
