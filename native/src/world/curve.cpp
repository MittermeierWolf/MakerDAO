#include "dao/world/curve.hpp"

#include <cmath>

namespace dao::world {
namespace {

constexpr float kBezierEpsilon = 1e-5F;

float cubic_coordinate(const float points[4][2], int coordinate, float s) {
  const float u = 1.0F - s;
  const float u2 = u * u;
  const float w0 = u2 * u;
  const float w1 = static_cast<float>(3.0 * static_cast<double>(u2) * static_cast<double>(s));
  const float s2 = s * s;
  const float w2 = static_cast<float>(3.0 * static_cast<double>(u) * static_cast<double>(s2));
  const float w3 = s2 * s;
  return ((w1 * points[1][coordinate] + w0 * points[0][coordinate]) +
          w2 * points[2][coordinate]) +
         w3 * points[3][coordinate];
}

float solve_parameter(const float points[4][2], float time) {
  float high = 1.0F;
  float low = 0.0F;
  float mid = 0.0F;
  for (int iteration = 0; iteration < 20; ++iteration) {
    mid = static_cast<float>(static_cast<double>(high - low) * 0.5 + static_cast<double>(low));
    const float error = cubic_coordinate(points, 0, mid) - time;
    if (std::fabs(error) <= kBezierEpsilon) {
      break;
    }
    if (error > 0.0F) {
      high = mid;
    } else {
      low = mid;
    }
  }
  return mid;
}

}  // namespace

float curve_value_at(const CurveKey& curve, double t) {
  const float time = static_cast<float>(t);
  if (curve.points.empty()) {
    return static_cast<float>(curve.value);
  }
  const auto count = curve.points.size();
  const float first_time = static_cast<float>(curve.points[0].a);
  const float first_value = static_cast<float>(curve.points[0].b);
  if (time <= first_time) {
    return first_value;
  }
  const float last_time = static_cast<float>(curve.points[count - 1].a);
  const float last_value = static_cast<float>(curve.points[count - 1].b);
  if (time >= last_time) {
    return last_value;
  }
  std::size_t index = 0;
  bool found = false;
  for (std::size_t i = 1; i < count; ++i) {
    const float vertex_time = static_cast<float>(curve.points[i].a);
    if (time - 0.0001 < static_cast<double>(vertex_time) &&
        static_cast<double>(vertex_time) < time + 0.0001) {
      return static_cast<float>(curve.points[i].b);
    }
    if (time < vertex_time) {
      index = i - 1;
      found = true;
      break;
    }
  }
  if (!found) {
    return static_cast<float>(curve.value);
  }
  const CurveTangent* tangent = index < curve.tangents.size() ? &curve.tangents[index] : nullptr;
  const int kind = tangent != nullptr ? tangent->kind : 0;
  if (kind == 0) {
    float controls[4][2];
    controls[0][0] = static_cast<float>(curve.points[index].a);
    controls[0][1] = static_cast<float>(curve.points[index].b);
    controls[1][0] = tangent != nullptr ? static_cast<float>(tangent->in_a) : 0.0F;
    controls[1][1] = tangent != nullptr ? static_cast<float>(tangent->in_b) : 0.0F;
    controls[2][0] = tangent != nullptr ? static_cast<float>(tangent->out_a) : 0.0F;
    controls[2][1] = tangent != nullptr ? static_cast<float>(tangent->out_b) : 0.0F;
    controls[3][0] = static_cast<float>(curve.points[index + 1].a);
    controls[3][1] = static_cast<float>(curve.points[index + 1].b);
    const float parameter = solve_parameter(controls, time);
    return cubic_coordinate(controls, 1, parameter);
  }
  if (kind == 1) {
    const float t0 = static_cast<float>(curve.points[index].a);
    const float v0 = static_cast<float>(curve.points[index].b);
    const float t1 = static_cast<float>(curve.points[index + 1].a);
    const float v1 = static_cast<float>(curve.points[index + 1].b);
    const float fraction = t1 != t0 ? (time - t0) / (t1 - t0) : 0.0F;
    return static_cast<float>(static_cast<double>(v0) +
                              static_cast<double>(fraction) *
                                  (static_cast<double>(v1) - static_cast<double>(v0)));
  }
  if (kind == 2) {
    return static_cast<float>(curve.points[index].b);
  }
  return static_cast<float>(curve.value);
}

}  // namespace dao::world
