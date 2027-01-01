#include "dao/render/render.hpp"
#include "dao/render/vulkan.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <chrono>
#include <cstdio>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>

namespace dao::render {
namespace {

/// Rasteriser counters per worker thread, merged after the band pass: bumping a
/// shared counter per fragment would cost more than the shading.
thread_local std::size_t tls_triangles = 0;
thread_local std::size_t tls_fragments = 0;
thread_local std::size_t tls_depth_passed = 0;
/// Scanline range owned by the current worker. It has to be thread-local: as
/// instance members the workers overwrote each other's bounds.
thread_local int tls_band_first = 0;
thread_local int tls_band_last = 0;
/// Material pairs that fought for the same pixel with near-equal depth.
thread_local std::map<std::string, std::size_t> tls_zfight;

/// Persistent worker pool for the band pass. Spawning ~24 threads per frame cost
/// about 1.4 ms of overhead; the pool parks them between frames instead. Work is
/// handed out round-robin (worker ``w`` takes ``w, w+n, w+2n, ...``) so the hot
/// loop never touches a lock.
class BandPool {
 public:
  explicit BandPool(std::size_t workers) : workers_(workers) {
    threads_.reserve(workers);
    for (std::size_t index = 0; index < workers; ++index) {
      threads_.emplace_back([this, index] { work(index); });
    }
  }

  ~BandPool() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stopping_ = true;
      ++generation_;
    }
    wake_.notify_all();
    for (auto& thread : threads_) {
      thread.join();
    }
  }

  BandPool(const BandPool&) = delete;
  BandPool& operator=(const BandPool&) = delete;

  void run(std::size_t count, const std::function<void(std::size_t)>& task) {
    if (count == 0) {
      return;
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      task_ = &task;
      count_ = count;
      remaining_.store(workers_, std::memory_order_relaxed);
      ++generation_;
    }
    wake_.notify_all();
    std::unique_lock<std::mutex> lock(mutex_);
    finished_.wait(lock, [this] {
      return remaining_.load(std::memory_order_acquire) == 0;
    });
    task_ = nullptr;
  }

  [[nodiscard]] std::size_t size() const noexcept { return workers_; }

 private:
  void work(std::size_t index) {
    std::uint64_t seen = 0;
    while (true) {
      const std::function<void(std::size_t)>* task = nullptr;
      std::size_t count = 0;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        wake_.wait(lock, [this, &seen] { return stopping_ || generation_ != seen; });
        if (stopping_) {
          return;
        }
        seen = generation_;
        task = task_;
        count = count_;
      }
      if (task != nullptr) {
        for (std::size_t task_index = index; task_index < count; task_index += workers_) {
          (*task)(task_index);
        }
      }
      if (remaining_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        std::lock_guard<std::mutex> lock(mutex_);
        finished_.notify_all();
      }
    }
  }

  std::size_t workers_ = 1;
  std::vector<std::thread> threads_;
  std::mutex mutex_;
  std::condition_variable wake_;
  std::condition_variable finished_;
  const std::function<void(std::size_t)>* task_ = nullptr;
  std::size_t count_ = 0;
  std::atomic<std::size_t> remaining_{0};
  std::uint64_t generation_ = 0;
  bool stopping_ = false;
};

BandPool& band_pool(std::size_t workers) {
  static std::unique_ptr<BandPool> pool;
  static std::size_t pool_workers = 0;
  if (!pool || pool_workers != workers) {
    pool = std::make_unique<BandPool>(workers);
    pool_workers = workers;
  }
  return *pool;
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
  if (std::getenv("DAO_ZFIGHT_DEBUG") != nullptr) {
    writers_.assign(pixels, nullptr);
  } else {
    writers_.clear();
  }
  for (std::size_t index = 0; index < pixels; ++index) {
    color_[index * 4 + 0] = clear.r;
    color_[index * 4 + 1] = clear.g;
    color_[index * 4 + 2] = clear.b;
    color_[index * 4 + 3] = clear.a;
  }
}

SoftwareBackend::RasterVertex SoftwareBackend::project(const Vertex& vertex,
                                                       const Mat4& transform,
                                                       const Mat4& normals,
                                                       bool lit, const DrawItem& item) const {
  RasterVertex out;
  // Linear blend skinning (CPU mirror of the GPU path): the four influences
  // blend the palette matrices before the view-projection.
  float px = vertex.px;
  float py = vertex.py;
  float pz = vertex.pz;
  float nx = vertex.nx;
  float ny = vertex.ny;
  float nz = vertex.nz;
  if (item.palette != nullptr) {
    float sx = 0.0F, sy = 0.0F, sz = 0.0F;
    float rnx = 0.0F, rny = 0.0F, rnz = 0.0F;
    for (int influence = 0; influence < 4; ++influence) {
      const float weight = vertex.weights[influence];
      if (weight == 0.0F || vertex.bones[influence] >= item.palette_size) {
        continue;
      }
      const Mat4& bone = item.palette[vertex.bones[influence]];
      sx += weight * (bone.m[0] * px + bone.m[4] * py + bone.m[8] * pz + bone.m[12]);
      sy += weight * (bone.m[1] * px + bone.m[5] * py + bone.m[9] * pz + bone.m[13]);
      sz += weight * (bone.m[2] * px + bone.m[6] * py + bone.m[10] * pz + bone.m[14]);
      rnx += weight * (bone.m[0] * nx + bone.m[4] * ny + bone.m[8] * nz);
      rny += weight * (bone.m[1] * nx + bone.m[5] * ny + bone.m[9] * nz);
      rnz += weight * (bone.m[2] * nx + bone.m[6] * ny + bone.m[10] * nz);
    }
    // No renormalisation: the reference deform() accumulates weighted
    // positions as-is, and matching it matters more than normalising.
    px = sx;
    py = sy;
    pz = sz;
    nx = rnx;
    ny = rny;
    nz = rnz;
  }
  out.x = transform.m[0] * px + transform.m[4] * py +
          transform.m[8] * pz + transform.m[12];
  out.y = transform.m[1] * px + transform.m[5] * py +
          transform.m[9] * pz + transform.m[13];
  out.w = transform.m[3] * px + transform.m[7] * py +
          transform.m[11] * pz + transform.m[15];
  if (std::fabs(out.w) < 1e-6F) {
    out.w = out.w < 0.0F ? -1e-6F : 1e-6F;
  }
  out.inv_w = 1.0F / out.w;
  out.sx = (out.x * out.inv_w * 0.5F + 0.5F) * static_cast<float>(width_);
  out.sy = (0.5F - out.y * out.inv_w * 0.5F) * static_cast<float>(height_);
  out.u = vertex.u;
  out.v = vertex.v;
  out.u2 = vertex.u2;
  out.v2 = vertex.v2;
  out.lr = vertex.lr;
  out.lg = vertex.lg;
  out.lb = vertex.lb;
  if (!lit) {
    return out;
  }
  if (item.world_lit) {
    // Static point lights / ambient / sun from the room's character light
    // recipe (``_lc.mmh``), evaluated in world space (z-up). The result is
    // carried in the three lightmap channels so the rasteriser's existing
    // per-channel multiplication applies unchanged.
    const auto& world = item.world;
    const float wx = world.m[0] * px + world.m[4] * py + world.m[8] * pz + world.m[12];
    const float wy = world.m[1] * px + world.m[5] * py + world.m[9] * pz + world.m[13];
    const float wz = world.m[2] * px + world.m[6] * py + world.m[10] * pz + world.m[14];
    float wnx = world.m[0] * nx + world.m[4] * ny + world.m[8] * nz;
    float wny = world.m[1] * nx + world.m[5] * ny + world.m[9] * nz;
    float wnz = world.m[2] * nx + world.m[6] * ny + world.m[10] * nz;
    const float wlength = std::sqrt(wnx * wnx + wny * wny + wnz * wnz);
    if (wlength > 1e-5F) {
      wnx /= wlength;
      wny /= wlength;
      wnz /= wlength;
    }
    const auto& lighting = item.lighting;
    float lr = lighting.ambient[0];
    float lg = lighting.ambient[1];
    float lb = lighting.ambient[2];
    if (lighting.sun_colour[0] > 0.0F || lighting.sun_colour[1] > 0.0F ||
        lighting.sun_colour[2] > 0.0F) {
      float sdx = -lighting.sun_direction[0];
      float sdy = -lighting.sun_direction[1];
      float sdz = -lighting.sun_direction[2];
      const float slen = std::sqrt(sdx * sdx + sdy * sdy + sdz * sdz);
      if (slen > 1e-5F) {
        sdx /= slen;
        sdy /= slen;
        sdz /= slen;
        const float ndl = std::max(0.0F, wnx * sdx + wny * sdy + wnz * sdz);
        lr += lighting.sun_colour[0] * ndl;
        lg += lighting.sun_colour[1] * ndl;
        lb += lighting.sun_colour[2] * ndl;
      }
    }
    for (int index = 0; index < lighting.count && index < 4; ++index) {
      const auto& light = lighting.lights[index];
      const float dx = light.position[0] - wx;
      const float dy = light.position[1] - wy;
      const float dz = light.position[2] - wz;
      const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
      const float reach = std::max(light.reach, 1e-4F);
      if (distance >= reach) {
        continue;
      }
      // ch1.psh / face0.psh: `saturate(d/reach)`, `theta = 2*pi*(0.25*t+0.5) - pi
      // = pi/2*t`, `sincos`, diffuse * cos^2(theta)`.
      const float ratio = std::clamp(distance / reach, 0.0F, 1.0F);
      const float cosine = std::cos(0.5F * 3.14159265358979323846F * ratio);
      const float attenuation = cosine * cosine;
      const float inverse = 1.0F / std::max(distance, 1e-5F);
      const float ndl =
          std::max(0.0F, (wnx * dx + wny * dy + wnz * dz) * inverse);
      const float weight = ndl * attenuation;
      lr += light.colour[0] * weight;
      lg += light.colour[1] * weight;
      lb += light.colour[2] * weight;
    }
    out.light = 1.0F;
    out.lr = lr;
    out.lg = lg;
    out.lb = lb;
    return out;
  }
  const float vnx = normals.m[0] * nx + normals.m[4] * ny + normals.m[8] * nz;
  const float vny = normals.m[1] * nx + normals.m[5] * ny + normals.m[9] * nz;
  const float vnz = normals.m[2] * nx + normals.m[6] * ny + normals.m[10] * nz;
  nx = vnx;
  ny = vny;
  nz = vnz;
  const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
  if (length > 1e-5F) {
    nx /= length;
    ny /= length;
    nz /= length;
  }
  out.light = 0.25F + 0.75F * std::max(0.0F, nz);
  return out;
}

void SoftwareBackend::draw(const DrawItem& item) {
  if (item.mesh == nullptr || item.mesh->indices.size() < 3) {
    return;
  }
  queued_.push_back(item);
}

void SoftwareBackend::project_item(const DrawItem& item, ProjectedItem& projected) const {
  const auto& mesh = *item.mesh;
  projected.vertices.clear();
  projected.vertices.reserve(mesh.vertices.size());
  float low = std::numeric_limits<float>::infinity();
  float high = -std::numeric_limits<float>::infinity();
  for (const auto& vertex : mesh.vertices) {
    const auto raster = project(vertex, item.transform, item.normals, item.lit, item);
    if (raster.w > 1e-6F) {
      const float screen_y =
          (0.5F - raster.y / raster.w * 0.5F) * static_cast<float>(height_);
      low = std::min(low, screen_y);
      high = std::max(high, screen_y);
    }
    projected.vertices.push_back(raster);
  }
  projected.min_y = low;
  projected.max_y = high;
}

void SoftwareBackend::rasterise_item(const DrawItem& item,
                                     const ProjectedItem& projected) const {
  const auto& mesh = *item.mesh;
  for (std::size_t index = 0; index + 2 < mesh.indices.size(); index += 3) {
    const auto ia = mesh.indices[index];
    const auto ib = mesh.indices[index + 1];
    const auto ic = mesh.indices[index + 2];
    if (ia >= projected.vertices.size() || ib >= projected.vertices.size() ||
        ic >= projected.vertices.size()) {
      continue;
    }
    rasterise(item, projected.vertices[ia], projected.vertices[ib], projected.vertices[ic]);
  }
}

void SoftwareBackend::draw_instanced(const MeshData& mesh, const Texture* texture,
                                     const Mat4& view_projection, const Mat4& normals,
                                     bool lit, Color colour,
                                     std::span<const Instance> instances) {
  for (const auto& instance : instances) {
    DrawItem item;
    item.mesh = &mesh;
    item.texture = texture;
    item.transform = Mat4::multiply(view_projection, instance.transform);
    item.normals = normals;
    item.lit = lit;
    item.colour = colour;
    item.palette = instance.palette;
    item.palette_size = instance.palette_size;
    draw(item);
  }
}

void SoftwareBackend::rasterise(const DrawItem& item, const RasterVertex& a,
                                const RasterVertex& b, const RasterVertex& c) const {
  // Near-plane clip (``w > 0``). A triangle that straddles the camera plane
  // projects inside-out and paints a wedge across the whole frame, which is what
  // made interior views look like shattered glass.
  constexpr float kNearEpsilon = 1e-3F;
  const std::array<RasterVertex, 3> input{a, b, c};
  std::array<RasterVertex, 4> polygon{};
  std::size_t count = 0;
  for (std::size_t index = 0; index < 3; ++index) {
    const auto& current = input[index];
    const auto& next = input[(index + 1) % 3];
    const bool current_inside = current.w > kNearEpsilon;
    const bool next_inside = next.w > kNearEpsilon;
    if (current_inside) {
      polygon[count++] = current;
    }
    if (current_inside != next_inside) {
      const float span = next.w - current.w;
      const float t = span == 0.0F ? 0.0F : (kNearEpsilon - current.w) / span;
      RasterVertex cut;
      cut.x = current.x + (next.x - current.x) * t;
      cut.y = current.y + (next.y - current.y) * t;
      cut.w = kNearEpsilon;
      cut.inv_w = 1.0F / kNearEpsilon;
      cut.sx = (cut.x * cut.inv_w * 0.5F + 0.5F) * static_cast<float>(width_);
      cut.sy = (0.5F - cut.y * cut.inv_w * 0.5F) * static_cast<float>(height_);
      cut.u = current.u + (next.u - current.u) * t;
      cut.v = current.v + (next.v - current.v) * t;
      cut.u2 = current.u2 + (next.u2 - current.u2) * t;
      cut.v2 = current.v2 + (next.v2 - current.v2) * t;
      cut.light = current.light + (next.light - current.light) * t;
      polygon[count++] = cut;
    }
  }
  for (std::size_t index = 1; index + 1 < count; ++index) {
    rasterise_triangle(item, polygon[0], polygon[index], polygon[index + 1]);
  }
}

void SoftwareBackend::rasterise_triangle(const DrawItem& item, const RasterVertex& a,
                                         const RasterVertex& b, const RasterVertex& c) const {
  ++tls_triangles;
  const float inv_a = a.inv_w;
  const float inv_b = b.inv_w;
  const float inv_c = c.inv_w;

  const std::array<float, 6> pa{a.sx, a.sy, a.u, a.v, a.u2, a.v2};
  const std::array<float, 6> pb{b.sx, b.sy, b.u, b.v, b.u2, b.v2};
  const std::array<float, 6> pc{c.sx, c.sy, c.u, c.v, c.u2, c.v2};
  // Interpolation attributes for lightmap atlas coordinates are read from the
  // extra pair only when a lightmap is present.

  const float area = (pb[0] - pa[0]) * (pc[1] - pa[1]) - (pb[1] - pa[1]) * (pc[0] - pa[0]);
  if (std::fabs(area) < 1e-5F) {
    return;
  }
  // Optional back-face culling, selected by ``DAO_CULL`` (1: keep negative area,
  // 2: keep positive). Interior views need it; the meshes' winding decides which
  // sign is "front".
  // Culling is opt-in. The level mixes windings between assets (floor tiles and
  // walls disagree), so a global rule deletes whichever group is wound the other
  // way; it is only a diagnostic until culling becomes per-material.
  // ``DAO_CULL``: 0 off (default), 1 keep negative area, 2 keep positive area.
  if (const char* cull = std::getenv("DAO_CULL")) {
    const int mode = std::atoi(cull);
    if ((mode == 1 && area >= 0.0F) || (mode == 2 && area <= 0.0F)) {
      return;
    }
  }
  const int min_x = std::max(0, static_cast<int>(std::floor(std::min({pa[0], pb[0], pc[0]}))));
  const int max_x =
      std::min(width_ - 1, static_cast<int>(std::ceil(std::max({pa[0], pb[0], pc[0]}))));
  const int min_y =
      std::max(tls_band_first, static_cast<int>(std::floor(std::min({pa[1], pb[1], pc[1]}))));
  const int max_y = std::min(tls_band_last - 1,
                             static_cast<int>(std::ceil(std::max({pa[1], pb[1], pc[1]}))));

  for (int y = min_y; y <= max_y; ++y) {
    for (int x = min_x; x <= max_x; ++x) {
      const float px = static_cast<float>(x) + 0.5F;
      const float py = static_cast<float>(y) + 0.5F;
      // Barycentrics exactly as the viewer's reference rasteriser computes them.
      const float w0 = ((pb[0] - px) * (pc[1] - py) - (pb[1] - py) * (pc[0] - px)) / area;
      const float w1 = ((pc[0] - px) * (pa[1] - py) - (pc[1] - py) * (pa[0] - px)) / area;
      const float w2 = 1.0F - w0 - w1;
      if (w0 < 0.0F || w1 < 0.0F || w2 < 0.0F) {
        continue;
      }
      const float inv_w = w0 * inv_a + w1 * inv_b + w2 * inv_c;
      const float depth = 1.0F / inv_w;
      ++tls_fragments;
      const auto offset = static_cast<std::size_t>(y) * width_ + x;
      if (item.depth_test) {
        if (depth >= depth_[offset]) {
          continue;
        }
        ++tls_depth_passed;
      }
      if (!writers_.empty()) {
        const auto* previous = writers_[offset];
        if (previous != nullptr && item.debug_name != nullptr &&
            std::fabs(depth - depth_[offset]) < 2.0e-4F) {
          std::string key(previous);
          key += " | ";
          key += item.debug_name;
          ++tls_zfight[key];
        }
        writers_[offset] = item.debug_name;
      }
      if (const char* probe = std::getenv("DAO_PIXEL_DEBUG")) {
        const int probe_x = std::atoi(probe);
        const char* comma = std::strchr(probe, ',');
        const int probe_y = comma != nullptr ? std::atoi(comma + 1) : -1;
        if (x == probe_x && y == probe_y && item.debug_name != nullptr) {
          std::fprintf(stderr, "pixel (%d,%d) written by %s depth %.9f\n", x, y,
                       item.debug_name, static_cast<double>(depth));
        }
      }

      const float u = (w0 * pa[2] * inv_a + w1 * pb[2] * inv_b + w2 * pc[2] * inv_c) / inv_w;
      const float v = (w0 * pa[3] * inv_a + w1 * pb[3] * inv_b + w2 * pc[3] * inv_c) / inv_w;
      const float u2 = (w0 * pa[4] * inv_a + w1 * pb[4] * inv_b + w2 * pc[4] * inv_c) / inv_w;
      const float v2 = (w0 * pa[5] * inv_a + w1 * pb[5] * inv_b + w2 * pc[5] * inv_c) / inv_w;
      const float light = item.lit
                              ? (w0 * a.light * inv_a + w1 * b.light * inv_b +
                                 w2 * c.light * inv_c) / inv_w
                              : 1.0F;
      float lm[3];
      lm[0] = (w0 * a.lr * inv_a + w1 * b.lr * inv_b + w2 * c.lr * inv_c) / inv_w;
      lm[1] = (w0 * a.lg * inv_a + w1 * b.lg * inv_b + w2 * c.lg * inv_c) / inv_w;
      lm[2] = (w0 * a.lb * inv_a + w1 * b.lb * inv_b + w2 * c.lb * inv_c) / inv_w;
      if (item.world_lit && item.lightmap != nullptr && item.lightmap->width > 0 &&
          item.lightmap->height > 0) {
        // Per-pixel baked lightmap: Static1 adds the atlas RGB and scales the
        // real-time static lights by the atlas alpha (illumination mask).
        const float wrapped_u2 = u2 - std::floor(u2);
        const float wrapped_v2 = v2 - std::floor(v2);
        const int lx = std::clamp(
            static_cast<int>(wrapped_u2 * static_cast<float>(item.lightmap->width)), 0,
            item.lightmap->width - 1);
        const int ly = std::clamp(
            static_cast<int>(wrapped_v2 * static_cast<float>(item.lightmap->height)), 0,
            item.lightmap->height - 1);
        const auto* lm_texel = item.lightmap->rgba.data() +
                               (static_cast<std::size_t>(ly) * item.lightmap->width + lx) * 4;
        const float lm_alpha = static_cast<float>(lm_texel[3]) / 255.0F;
        lm[0] = static_cast<float>(lm_texel[0]) / 255.0F + lm_alpha * lm[0];
        lm[1] = static_cast<float>(lm_texel[1]) / 255.0F + lm_alpha * lm[1];
        lm[2] = static_cast<float>(lm_texel[2]) / 255.0F + lm_alpha * lm[2];
      }

      Color colour = item.colour;
      std::uint8_t texel_alpha = 255;
      if (item.texture != nullptr && item.texture->width > 0 && item.texture->height > 0) {
        const float wrapped_u = u - std::floor(u);
        const float wrapped_v = v - std::floor(v);
        const int tx = std::clamp(static_cast<int>(wrapped_u *
                                                   static_cast<float>(item.texture->width)),
                                  0, item.texture->width - 1);
        const int ty = std::clamp(static_cast<int>(wrapped_v *
                                                   static_cast<float>(item.texture->height)),
                                  0, item.texture->height - 1);
        const auto* texel = item.texture->rgba.data() +
                            (static_cast<std::size_t>(ty) * item.texture->width + tx) * 4;
        if (item.alpha_test && texel[3] == 0) {
          continue;
        }
        texel_alpha = texel[3];
        if (item.tint_luminance) {
          const float lum = (0.299F * static_cast<float>(texel[0]) +
                             0.587F * static_cast<float>(texel[1]) +
                             0.114F * static_cast<float>(texel[2])) /
                            255.0F;
          colour = Color{
              static_cast<std::uint8_t>(std::clamp(item.tint[0] * 255.0F * lum * light * lm[0], 0.0F, 255.0F)),
              static_cast<std::uint8_t>(std::clamp(item.tint[1] * 255.0F * lum * light * lm[1], 0.0F, 255.0F)),
              static_cast<std::uint8_t>(std::clamp(item.tint[2] * 255.0F * lum * light * lm[2], 0.0F, 255.0F)),
              255};
        } else if (item.tint_mask != nullptr && item.tint_mask->width > 0) {
          const int mx = std::clamp(
              static_cast<int>(wrapped_u * static_cast<float>(item.tint_mask->width)), 0,
              item.tint_mask->width - 1);
          const int my = std::clamp(
              static_cast<int>(wrapped_v * static_cast<float>(item.tint_mask->height)), 0,
              item.tint_mask->height - 1);
          const auto* mask = item.tint_mask->rgba.data() +
                             (static_cast<std::size_t>(my) * item.tint_mask->width + mx) * 4;
          const float weight = static_cast<float>(mask[3]) / 255.0F;
          const auto blend = [&](std::uint8_t channel, int slot) {
            const float raw = static_cast<float>(channel) * light * lm[slot];
            const float tinted_value =
                static_cast<float>(channel) * item.tint[slot] * light * lm[slot];
            return static_cast<std::uint8_t>(
                std::clamp(raw + (tinted_value - raw) * weight, 0.0F, 255.0F));
          };
          colour = Color{blend(texel[0], 0), blend(texel[1], 1), blend(texel[2], 2), 255};
        }
        // Lighting belongs here too: this branch used to multiply by the tint
        // only, so every textured surface came out unlit while the GPU path
        // shaded it. That mismatch looked like a Vulkan bug in the area viewer.
        // (Must be the final else: when the hair luminance branch ran, this
        // block overwrote its colour with raw packed-texel purple/magenta.)
        else {
          const auto tinted = [&](std::uint8_t channel, int slot) {
            return static_cast<std::uint8_t>(std::clamp(
                static_cast<float>(channel) * item.tint[slot] * light * lm[slot], 0.0F, 255.0F));
          };
          colour = Color{tinted(texel[0], 0), tinted(texel[1], 1), tinted(texel[2], 2), 255};
        }
      } else {
        colour = Color{static_cast<std::uint8_t>(std::clamp(item.colour.r * light * lm[0], 0.0F, 255.0F)),
                       static_cast<std::uint8_t>(std::clamp(item.colour.g * light * lm[1], 0.0F, 255.0F)),
                       static_cast<std::uint8_t>(std::clamp(item.colour.b * light * lm[2], 0.0F, 255.0F)),
                       255};
      }
      if (item.glow[0] != 0.0F || item.glow[1] != 0.0F || item.glow[2] != 0.0F ||
          item.glow[3] != 0.0F) {
        const float alpha_factor = std::clamp(1.0F - item.glow[3], 0.0F, 1.0F);
        auto boost = [&](std::uint8_t channel, int slot) {
          const float denominator = 1.0F - std::clamp(item.glow[slot], 0.0F, 0.98F);
          const float value = static_cast<float>(channel) / 255.0F;
          const float division =
              denominator > 1.0E-5F ? value / denominator : value;
          return static_cast<std::uint8_t>(
              std::clamp(std::clamp(division, 0.0F, 1.0F) * alpha_factor, 0.0F, 1.0F) * 255.0F);
        };
        colour = Color{boost(colour.r, 0), boost(colour.g, 1), boost(colour.b, 2),
                       colour.a};
      }
      if (item.fog_enabled) {
        const float fog_ratio = std::clamp(depth * depth * item.fog_params[1], 0.0F, 80.0F);
        const float fog_factor = std::max(std::exp2(-fog_ratio), item.fog_params[0]);
        const auto fog_channel = [&](std::uint8_t channel, int slot) {
          const float target = item.fog_colour[slot];
          const float value = static_cast<float>(channel) / 255.0F;
          const float mixed = target + fog_factor * (value - target);
          return static_cast<std::uint8_t>(std::clamp(mixed, 0.0F, 1.0F) * 255.0F);
        };
        colour = Color{fog_channel(colour.r, 0), fog_channel(colour.g, 1),
                       fog_channel(colour.b, 2), colour.a};
      }
      if (item.blend == Blend::Additive) {
        if (texel_alpha == 0) {
          continue;
        }
        auto* target = color_.data() + offset * 4;
        // Original Addv blend: SRC_ALPHA / ONE with the pixel shader
        // clamping alpha to max(rgb) (vfx0_addv.psh). White-RGB shape-in-alpha
        // cards (dot_blur) and near-black beam/dust cards must fade with
        // their alpha instead of painting their quad as a white square.
        const float peak = static_cast<float>(std::max({colour.r, colour.g, colour.b})) / 255.0F;
        const float source_alpha = std::min(
            static_cast<float>(texel_alpha) / 255.0F * static_cast<float>(item.colour.a) / 255.0F,
            peak);
        for (int channel = 0; channel < 3; ++channel) {
          const std::uint8_t source_channel =
              channel == 0 ? colour.r : (channel == 1 ? colour.g : colour.b);
          target[channel] = static_cast<std::uint8_t>(std::clamp(
              static_cast<float>(target[channel]) +
                  static_cast<float>(source_channel) * source_alpha,
              0.0F, 255.0F));
        }
        target[3] = 255;
        continue;
      }
      if (item.blend == Blend::Multiply) {
        // dst * mix(1, src, alpha); source alpha is carried by colour.a.
        const float source_alpha =
            static_cast<float>(item.colour.a) / 255.0F;
        const float amount = std::clamp(source_alpha, 0.0F, 1.0F);
        auto* target = color_.data() + offset * 4;
        for (int channel = 0; channel < 3; ++channel) {
          const std::uint8_t source_channel =
              channel == 0 ? colour.r : (channel == 1 ? colour.g : colour.b);
          const float factor =
              1.0F - amount * (1.0F - static_cast<float>(source_channel) / 255.0F);
          target[channel] = static_cast<std::uint8_t>(std::clamp(
              static_cast<float>(target[channel]) * factor, 0.0F, 255.0F));
        }
        target[3] = 255;
        continue;
      }
      if (item.blend == Blend::Alpha) {
        // Source-over. The alpha comes from the texel (the HUD's glyph atlas has a
        // transparent background) multiplied by the item colour's own alpha.
        const float source_alpha =
            static_cast<float>(texel_alpha) / 255.0F * static_cast<float>(item.colour.a) / 255.0F;
        if (source_alpha <= 0.0F) {
          continue;
        }
        auto* target = color_.data() + offset * 4;
        for (int channel = 0; channel < 3; ++channel) {
          const std::uint8_t source_channel =
              channel == 0 ? colour.r : (channel == 1 ? colour.g : colour.b);
          target[channel] = static_cast<std::uint8_t>(std::clamp(
              static_cast<float>(source_channel) * source_alpha +
                  static_cast<float>(target[channel]) * (1.0F - source_alpha),
              0.0F, 255.0F));
        }
        target[3] = 255;
        continue;
      }
      if (item.depth_test) {
        depth_[offset] = depth;
      }
      color_[offset * 4 + 0] = colour.r;
      color_[offset * 4 + 1] = colour.g;
      color_[offset * 4 + 2] = colour.b;
      color_[offset * 4 + 3] = 255;
    }
  }
}

#ifndef DAO_HAS_VULKAN
std::unique_ptr<Backend> create_vulkan_backend(const WindowTarget*) { return nullptr; }

bool vulkan_available() { return false; }
#endif

void SoftwareBackend::flush() { render_pending(); }

void SoftwareBackend::save_state(std::vector<std::uint8_t>& out_color,
                                std::vector<float>& out_depth) const {
  out_color = color_;
  out_depth = depth_;
}

bool SoftwareBackend::restore_state(const std::vector<std::uint8_t>& in_color,
                                    const std::vector<float>& in_depth) {
  if (in_color.size() != color_.size() || in_depth.size() != depth_.size()) {
    return false;
  }
  color_ = in_color;
  depth_ = in_depth;
  return true;
}

void SoftwareBackend::render_pending() {
  // Rasterise the queued draws in horizontal bands, one thread per band. Every
  // band owns whole scanlines, so the image is identical to the serial order
  // while modern cores actually get used.
  const auto raster_started = std::chrono::steady_clock::now();
  if (!queued_.empty() && height_ > 0) {
    std::size_t workers = std::thread::hardware_concurrency();
    if (const char* override_count = std::getenv("DAO_SOFTWARE_THREADS")) {
      const int requested = std::atoi(override_count);
      if (requested > 0) {
        workers = static_cast<std::size_t>(requested);
      }
    }
    if (workers == 0) {
      workers = 1;
    }
    workers = std::min<std::size_t>(workers, static_cast<std::size_t>(height_));
    const int band_height = std::max(1, height_ / static_cast<int>(workers));
    // Projection is the expensive per-vertex step and does not depend on the
    // band, so it happens once per item instead of once per band.
    std::vector<ProjectedItem> projected(queued_.size());
    // Projection is per-item and independent, so it parallelises too; the band
    // pass then reads the finished buffers. Both phases go through the persistent
    // pool, so a frame costs two wake-ups instead of two dozen thread spawns.
    auto& pool = band_pool(workers);
    pool.run(queued_.size(), [this, &projected](std::size_t index) {
      project_item(queued_[index], projected[index]);
    });
    std::vector<std::array<std::size_t, 3>> counters(workers, {0, 0, 0});
    std::map<std::string, std::size_t> zfight;
    std::mutex zfight_mutex;
    const auto raster_items = [&](std::size_t begin, std::size_t end) {
      if (begin >= end) {
        return;
      }
      pool.run(workers, [this, workers, band_height, &counters, &projected, &zfight,
                         &zfight_mutex, begin, end](std::size_t worker) {
        const int first = static_cast<int>(worker) * band_height;
        const int last =
            worker + 1 == workers ? height_ : first + band_height;
        tls_band_first = first;
        tls_band_last = last;
        tls_triangles = tls_fragments = tls_depth_passed = 0;
        for (std::size_t index = begin; index < end; ++index) {
          // Skip whole items that cannot touch this band. Binning individual
          // triangles was measured and is slower: the pass costs more than the
          // setup it saves.
          if (projected[index].max_y < static_cast<float>(first) ||
              projected[index].min_y >= static_cast<float>(last)) {
            continue;
          }
          rasterise_item(queued_[index], projected[index]);
        }
        counters[worker][0] += tls_triangles;
        counters[worker][1] += tls_fragments;
        counters[worker][2] += tls_depth_passed;
        if (!tls_zfight.empty()) {
          std::lock_guard<std::mutex> lock(zfight_mutex);
          for (const auto& [key, count] : tls_zfight) {
            zfight[key] += count;
          }
          tls_zfight.clear();
        }
      });
    };
    // Split point between scene draws and screen-space overlays. HUD, dialogue
    // and menu quads are the alpha-blended !depth_test items the Vulkan path
    // also replays after its post chain; the menu backdrop blur only touches
    // the scene drawn before them so the HUD stays sharp.
    std::size_t overlay_begin = queued_.size();
    for (std::size_t index = 0; index < queued_.size(); ++index) {
      if (!queued_[index].depth_test && queued_[index].blend == Blend::Alpha) {
        overlay_begin = index;
        break;
      }
    }
    const int blur_radius =
        backdrop_blur_px_ > 0.5F ? static_cast<int>(std::lround(backdrop_blur_px_)) : 0;
    if (blur_radius > 0 && overlay_begin > 0 && overlay_begin < queued_.size()) {
      raster_items(0, overlay_begin);
      blur_backdrop(blur_radius);
      raster_items(overlay_begin, queued_.size());
    } else {
      raster_items(0, queued_.size());
      if (blur_radius > 0) {
        blur_backdrop(blur_radius);
      }
    }
    if (std::getenv("DAO_ZFIGHT_DEBUG") != nullptr && !zfight.empty()) {
      std::vector<std::pair<std::size_t, std::string>> ranked;
      ranked.reserve(zfight.size());
      for (const auto& [key, count] : zfight) {
        ranked.emplace_back(count, key);
      }
      std::sort(ranked.begin(), ranked.end(), std::greater<>());
      for (std::size_t index = 0; index < std::min<std::size_t>(ranked.size(), 10); ++index) {
        std::fprintf(stderr, "zfight x%-6zu %s\n", ranked[index].first,
                     ranked[index].second.c_str());
      }
    }
    stats_.triangles = stats_.fragments = stats_.depth_passed = 0;
    for (const auto& counter : counters) {
      stats_.triangles += counter[0];
      stats_.fragments += counter[1];
      stats_.depth_passed += counter[2];
    }
    queued_.clear();
  }
  if (std::getenv("DAO_SOFTWARE_TIMING") != nullptr) {
    const double elapsed =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - raster_started)
            .count();
    std::fprintf(stderr, "software raster %.2f ms\n", elapsed);
  }
}

Surface SoftwareBackend::resolve() {
  render_pending();
  Surface surface;
  surface.width = width_;
  surface.height = height_;
  surface.rgba = std::move(color_);
  return surface;
}

void SoftwareBackend::blur_backdrop(int radius) const {
  if (radius <= 0 || width_ <= 0 || height_ <= 0 ||
      color_.size() != static_cast<std::size_t>(width_) * height_ * 4) {
    return;
  }
  const int width = width_;
  const int height = height_;
  const int window = radius * 2 + 1;
  std::vector<std::uint8_t> temp(color_.size());
  // Horizontal pass: color_ -> temp (clamped edge duplication keeps the
  // window length constant).
  for (int y = 0; y < height; ++y) {
    const std::uint8_t* source = color_.data() + static_cast<std::size_t>(y) * width * 4;
    std::uint8_t* target = temp.data() + static_cast<std::size_t>(y) * width * 4;
    int sum[3] = {0, 0, 0};
    for (int dx = -radius; dx <= radius; ++dx) {
      const int x = std::clamp(dx, 0, width - 1);
      for (int channel = 0; channel < 3; ++channel) {
        sum[channel] += source[x * 4 + channel];
      }
    }
    for (int x = 0; x < width; ++x) {
      for (int channel = 0; channel < 3; ++channel) {
        target[x * 4 + channel] = static_cast<std::uint8_t>(sum[channel] / window);
      }
      target[x * 4 + 3] = 255;
      const int leaving = std::clamp(x - radius, 0, width - 1);
      const int entering = std::clamp(x + radius + 1, 0, width - 1);
      for (int channel = 0; channel < 3; ++channel) {
        sum[channel] += source[entering * 4 + channel] - source[leaving * 4 + channel];
      }
    }
  }
  // Vertical pass: temp -> color_ with one running sum per column. Rows are
  // streamed sequentially (adding the entering row, dropping the leaving row)
  // so both reads are cache-friendly; only the sums array is strided by 3.
  std::vector<int> column_sum(static_cast<std::size_t>(width) * 3, 0);
  for (int dy = -radius; dy <= radius; ++dy) {
    const int sy = std::clamp(dy, 0, height - 1);
    const std::uint8_t* source = temp.data() + static_cast<std::size_t>(sy) * width * 4;
    for (int x = 0; x < width; ++x) {
      int* sum = column_sum.data() + static_cast<std::size_t>(x) * 3;
      sum[0] += source[x * 4 + 0];
      sum[1] += source[x * 4 + 1];
      sum[2] += source[x * 4 + 2];
    }
  }
  for (int y = 0; y < height; ++y) {
    std::uint8_t* target = color_.data() + static_cast<std::size_t>(y) * width * 4;
    for (int x = 0; x < width; ++x) {
      const int* sum = column_sum.data() + static_cast<std::size_t>(x) * 3;
      target[x * 4 + 0] = static_cast<std::uint8_t>(sum[0] / window);
      target[x * 4 + 1] = static_cast<std::uint8_t>(sum[1] / window);
      target[x * 4 + 2] = static_cast<std::uint8_t>(sum[2] / window);
      target[x * 4 + 3] = 255;
    }
    const int leaving = std::clamp(y - radius, 0, height - 1);
    const int entering = std::clamp(y + radius + 1, 0, height - 1);
    const std::uint8_t* leave_source =
        temp.data() + static_cast<std::size_t>(leaving) * width * 4;
    const std::uint8_t* enter_source =
        temp.data() + static_cast<std::size_t>(entering) * width * 4;
    for (int x = 0; x < width; ++x) {
      int* sum = column_sum.data() + static_cast<std::size_t>(x) * 3;
      sum[0] += enter_source[x * 4 + 0] - leave_source[x * 4 + 0];
      sum[1] += enter_source[x * 4 + 1] - leave_source[x * 4 + 1];
      sum[2] += enter_source[x * 4 + 2] - leave_source[x * 4 + 2];
    }
  }
}

}  // namespace dao::render
