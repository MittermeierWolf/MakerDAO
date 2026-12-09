#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "dao/render/placement.hpp"

namespace {

int failures = 0;

#define CHECK(condition)                                              \
  do {                                                                \
    if (!(condition)) {                                               \
      std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #condition); \
      ++failures;                                                     \
    }                                                                 \
  } while (0)

bool close(float a, float b, float tolerance = 1e-6F) {
  return std::fabs(a - b) <= tolerance;
}

}  // namespace

int main() {
  using dao::render::Mat4;
  using dao::render::placement_matrix;

  // Identity orientation keeps the basis; translation lands in the last column.
  const auto identity = placement_matrix({1.0, 2.0, 3.0}, {0.0, 0.0, 0.0, 1.0});
  CHECK(close(identity.m[0], 1.0F));
  CHECK(close(identity.m[5], 1.0F));
  CHECK(close(identity.m[10], 1.0F));
  CHECK(close(identity.m[12], 1.0F));
  CHECK(close(identity.m[13], 2.0F));
  CHECK(close(identity.m[14], 3.0F));

  // Quarter turn about +Z maps +X to +Y.
  const float half = static_cast<float>(std::sqrt(0.5));
  const auto quarter = placement_matrix({0.0, 0.0, 0.0}, {0.0, 0.0, half, half});
  CHECK(close(quarter.m[0], 0.0F));
  CHECK(close(quarter.m[1], 1.0F));
  CHECK(close(quarter.m[4], -1.0F));
  CHECK(close(quarter.m[5], 0.0F));

  // Quarter turn about +X maps +Y to +Z.
  const auto about_x = placement_matrix({0.0, 0.0, 0.0}, {half, 0.0, 0.0, half});
  CHECK(close(about_x.m[5], 0.0F));
  CHECK(close(about_x.m[6], 1.0F));
  CHECK(close(about_x.m[9], -1.0F));
  CHECK(close(about_x.m[10], 0.0F));

  // Unnormalised quaternions are normalised first.
  const auto doubled = placement_matrix({0.0, 0.0, 0.0}, {0.0, 0.0, half * 2.0F, half * 2.0F});
  CHECK(close(doubled.m[1], 1.0F));

  // Degenerate quaternion: translation survives, rotation stays identity.
  const auto degenerate = placement_matrix({4.0, 5.0, 6.0}, {0.0, 0.0, 0.0, 0.0});
  CHECK(close(degenerate.m[0], 1.0F));
  CHECK(close(degenerate.m[12], 4.0F));

  // Multiplication order: rotation is applied before translation.
  const auto placed = placement_matrix({10.0, 0.0, 0.0}, {0.0, 0.0, half, half});
  const auto applied = Mat4::multiply(placed, Mat4::translation(1.0F, 0.0F, 0.0F));
  CHECK(close(applied.m[12], 10.0F));
  CHECK(close(applied.m[13], 1.0F));

  if (failures == 0) {
    std::puts("placement tests passed");
  }
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
