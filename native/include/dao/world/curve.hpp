#pragma once

#include "dao/world/cutscene.hpp"

namespace dao::world {

/// Evaluate a ``CURV`` curve at cutscene time ``t`` (seconds).
///
/// Semantics (phase 44): base value when there are no keys; clamp to the first
/// and last key; a key within 1e-4 s wins; segment kind 0 is a cubic Bezier
/// solved by bisection (20 iterations, epsilon 1e-5), kind 1 is linear and
/// kind 2 holds the segment's first key.  Arithmetic is float32 to match the
/// engine and the Python oracle.
[[nodiscard]] float curve_value_at(const CurveKey& curve, double t);

/// ``EC::Cutscene::Curve::SlopeAt`` (0x007D2760): slope of the segment at
/// ``t`` (Bezier derivative / segment length, or linear delta / length; step
/// curves and curves with <=1 key return 0).
[[nodiscard]] float curve_slope_at(const CurveKey& curve, double t);

}  // namespace dao::world
