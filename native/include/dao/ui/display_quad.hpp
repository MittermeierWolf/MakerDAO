#pragma once

#include "dao/render/render.hpp"

namespace dao::ui {

/// One screen-space textured quad in logical output pixels. Shared by the
/// animated title screen and the layered Options menu GPU presenter.
struct DisplayQuad {
  const dao::render::Texture* texture = nullptr;
  /// Corners in logical pixels: top-left, top-right, bottom-left, bottom-right.
  float corners[4][2] = {};
  /// Texture coordinates matching the corner order.
  float uv[4][2] = {{0.0F, 0.0F}, {1.0F, 0.0F}, {0.0F, 1.0F}, {1.0F, 1.0F}};
  /// RGB multiplier applied to the sampled texel (white leaves it unchanged).
  float tint[3] = {1.0F, 1.0F, 1.0F};
  float alpha = 1.0F;
  bool multiply = false;
};

}  // namespace dao::ui
