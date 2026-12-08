#include "dao/render/render.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace dao::render {
namespace {

[[nodiscard]] float edge(float ax, float ay, float bx, float by, float px, float py) {
  return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}

}  // namespace

Mat4 Mat4::translation(float x, float y, float z) {
  Mat4 result;
  result.m[12] = x;
  result.m[13] = y;
  result.m[14] = z;
  return result;
}

Mat4 Mat4::scale(float x, float y, float z) {
  Mat4 result;
  result.m[0] = x;
  result.m[5] = y;
  result.m[10] = z;
  return result;
}

Mat4 Mat4::multiply(const Mat4& left, const Mat4& right) {
  Mat4 result;
  for (int column = 0; column < 4; ++column) {
    for (int row = 0; row < 4; ++row) {
      float sum = 0.0F;
      for (int inner = 0; inner < 4; ++inner) {
        sum += left.m[inner * 4 + row] * right.m[column * 4 + inner];
      }
      result.m[column * 4 + row] = sum;
    }
  }
  return result;
}

const std::uint8_t* Surface::pixel(std::int32_t x, std::int32_t y) const {
  if (x < 0 || y < 0 || x >= width || y >= height) {
    return nullptr;
  }
  return rgba.data() + (static_cast<std::size_t>(y) * width + x) * 4;
}

void SoftwareBackend::begin_frame(std::int32_t width, std::int32_t height, Color clear) {
  width_ = std::max(0, width);
  height_ = std::max(0, height);
  const auto pixels = static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_);
  color_.assign(pixels * 4, 0);
  depth_.assign(pixels, std::numeric_limits<float>::infinity());
  for (std::size_t index = 0; index < pixels; ++index) {
    color_[index * 4 + 0] = clear.r;
    color_[index * 4 + 1] = clear.g;
    color_[index * 4 + 2] = clear.b;
    color_[index * 4 + 3] = clear.a;
  }
}

SoftwareBackend::RasterVertex SoftwareBackend::project(const Vertex& vertex,
                                                       const Mat4& transform) const {
  RasterVertex out;
  out.x = transform.m[0] * vertex.px + transform.m[4] * vertex.py +
          transform.m[8] * vertex.pz + transform.m[12];
  out.y = transform.m[1] * vertex.px + transform.m[5] * vertex.py +
          transform.m[9] * vertex.pz + transform.m[13];
  out.z = transform.m[2] * vertex.px + transform.m[6] * vertex.py +
          transform.m[10] * vertex.pz + transform.m[14];
  out.w = transform.m[3] * vertex.px + transform.m[7] * vertex.py +
          transform.m[11] * vertex.pz + transform.m[15];
  if (std::fabs(out.w) < 1e-8F) {
    out.w = 1e-8F;
  }
  out.u = vertex.u;
  out.v = vertex.v;
  return out;
}

void SoftwareBackend::draw(const DrawItem& item) {
  if (item.mesh == nullptr || item.mesh->indices.size() < 3) {
    return;
  }
  const auto& mesh = *item.mesh;
  std::vector<RasterVertex> projected;
  projected.reserve(mesh.vertices.size());
  for (const auto& vertex : mesh.vertices) {
    projected.push_back(project(vertex, item.transform));
  }
  for (std::size_t index = 0; index + 2 < mesh.indices.size(); index += 3) {
    const auto ia = mesh.indices[index];
    const auto ib = mesh.indices[index + 1];
    const auto ic = mesh.indices[index + 2];
    if (ia >= projected.size() || ib >= projected.size() || ic >= projected.size()) {
      continue;
    }
    rasterise(item, projected[ia], projected[ib], projected[ic]);
  }
}

void SoftwareBackend::rasterise(const DrawItem& item, const RasterVertex& a,
                                const RasterVertex& b, const RasterVertex& c) const {
  // Perspective divide into normalised device coordinates, then viewport.
  auto to_screen = [this](const RasterVertex& vertex) {
    const float inv_w = 1.0F / vertex.w;
    return RasterVertex{vertex.x * inv_w, vertex.y * inv_w, vertex.z * inv_w, inv_w,
                        vertex.u * inv_w, vertex.v * inv_w};
  };
  const auto sa = to_screen(a);
  const auto sb = to_screen(b);
  const auto sc = to_screen(c);

  auto viewport = [this](float ndc_x, float ndc_y) {
    return std::pair<float, float>{(ndc_x * 0.5F + 0.5F) * static_cast<float>(width_),
                                   (1.0F - (ndc_y * 0.5F + 0.5F)) *
                                       static_cast<float>(height_)};
  };
  const auto [ax, ay] = viewport(sa.x, sa.y);
  const auto [bx, by] = viewport(sb.x, sb.y);
  const auto [cx, cy] = viewport(sc.x, sc.y);

  const float area = edge(ax, ay, bx, by, cx, cy);
  if (std::fabs(area) < 1e-8F) {
    return;
  }
  const int min_x = std::max(0, static_cast<int>(std::floor(std::min({ax, bx, cx}))));
  const int max_x = std::min(width_ - 1, static_cast<int>(std::ceil(std::max({ax, bx, cx}))));
  const int min_y = std::max(0, static_cast<int>(std::floor(std::min({ay, by, cy}))));
  const int max_y = std::min(height_ - 1, static_cast<int>(std::ceil(std::max({ay, by, cy}))));

  for (int y = min_y; y <= max_y; ++y) {
    for (int x = min_x; x <= max_x; ++x) {
      const float px = static_cast<float>(x) + 0.5F;
      const float py = static_cast<float>(y) + 0.5F;
      const float w0 = edge(bx, by, cx, cy, px, py) / area;
      const float w1 = edge(cx, cy, ax, ay, px, py) / area;
      const float w2 = 1.0F - w0 - w1;
      if (w0 < 0.0F || w1 < 0.0F || w2 < 0.0F) {
        continue;
      }
      const float depth = w0 * sa.z + w1 * sb.z + w2 * sc.z;
      const auto offset = static_cast<std::size_t>(y) * width_ + x;
      if (depth >= depth_[offset]) {
        continue;
      }
      Color colour = item.colour;
      if (item.texture != nullptr && item.texture->width > 0 && item.texture->height > 0) {
        const float u = w0 * sa.u + w1 * sb.u + w2 * sc.u;
        const float v = w0 * sa.v + w1 * sb.v + w2 * sc.v;
        const int tx = std::clamp(static_cast<int>(u * static_cast<float>(item.texture->width)),
                                  0, item.texture->width - 1);
        const int ty = std::clamp(static_cast<int>(v * static_cast<float>(item.texture->height)),
                                  0, item.texture->height - 1);
        const auto* texel = item.texture->rgba.data() +
                            (static_cast<std::size_t>(ty) * item.texture->width + tx) * 4;
        if (texel[3] == 0) {
          continue;
        }
        colour = Color{texel[0], texel[1], texel[2], texel[3]};
      }
      depth_[offset] = depth;
      color_[offset * 4 + 0] = colour.r;
      color_[offset * 4 + 1] = colour.g;
      color_[offset * 4 + 2] = colour.b;
      color_[offset * 4 + 3] = colour.a;
    }
  }
}

Surface SoftwareBackend::resolve() {
  Surface surface;
  surface.width = width_;
  surface.height = height_;
  surface.rgba = std::move(color_);
  return surface;
}

}  // namespace dao::render
