#include "viewer/portraits.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "viewer/camera.hpp"

namespace dao::viewer {

namespace {

std::string lowered(const char* text) {
  if (text == nullptr) {
    return {};
  }
  std::string result(text);
  for (char& character : result) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  return result;
}

bool is_head_material(const std::string& name) {
  static constexpr const char* kNeedles[] = {"_hed",  "_har_", "_eye",    "_ulm",
                                             "_brow", "_lash", "_stache", "_beard"};
  for (const char* needle : kNeedles) {
    if (name.find(needle) != std::string::npos) {
      return true;
    }
  }
  return false;
}

bool is_face_material(const std::string& name) { return name.find("_hed") != std::string::npos; }

bool is_eye_material(const std::string& name) { return name.find("_eye") != std::string::npos; }

}  // namespace

bool render_head_portrait(const std::vector<dao::render::MeshData>& meshes,
                          const std::vector<dao::render::DrawItem>& items, int size,
                          std::vector<std::uint8_t>& out_rgba) {
  if (size <= 0 || meshes.size() != items.size()) {
    return false;
  }
  std::vector<std::size_t> head_indices;
  std::vector<std::string> names;
  for (std::size_t index = 0; index < items.size(); ++index) {
    std::string name = lowered(items[index].debug_name);
    if (is_head_material(name)) {
      head_indices.push_back(index);
      names.push_back(name);
    }
  }
  if (head_indices.empty()) {
    if (std::getenv("DAO_HUD_DEBUG") != nullptr) {
      std::fprintf(stderr, "hud: no head material among %zu items:", items.size());
      for (std::size_t index = 0; index < items.size() && index < 16; ++index) {
        std::fprintf(stderr, " '%s'",
                     items[index].debug_name != nullptr ? items[index].debug_name : "");
      }
      std::fprintf(stderr, "\n");
    }
    return false;
  }

  // Model-space head bounds (meshes are bind-pose, Y up).  Hair/eyes/lashes
  // share the face's model space, so their union frames the whole head.
  float minimum[3] = {1.0e9F, 1.0e9F, 1.0e9F};
  float maximum[3] = {-1.0e9F, -1.0e9F, -1.0e9F};
  double face_min[3] = {1.0e9, 1.0e9, 1.0e9};
  double face_max[3] = {-1.0e9, -1.0e9, -1.0e9};
  double eye_sum[3] = {0.0, 0.0, 0.0};
  std::size_t eye_count = 0;
  std::size_t face_count = 0;
  for (std::size_t head = 0; head < head_indices.size(); ++head) {
    const auto& mesh = meshes[head_indices[head]];
    const bool face = is_face_material(names[head]);
    const bool eye = is_eye_material(names[head]);
    for (const auto& vertex : mesh.vertices) {
      minimum[0] = std::min(minimum[0], vertex.px);
      minimum[1] = std::min(minimum[1], vertex.py);
      minimum[2] = std::min(minimum[2], vertex.pz);
      maximum[0] = std::max(maximum[0], vertex.px);
      maximum[1] = std::max(maximum[1], vertex.py);
      maximum[2] = std::max(maximum[2], vertex.pz);
      if (face) {
        face_min[0] = std::min(face_min[0], static_cast<double>(vertex.px));
        face_min[1] = std::min(face_min[1], static_cast<double>(vertex.py));
        face_min[2] = std::min(face_min[2], static_cast<double>(vertex.pz));
        face_max[0] = std::max(face_max[0], static_cast<double>(vertex.px));
        face_max[1] = std::max(face_max[1], static_cast<double>(vertex.py));
        face_max[2] = std::max(face_max[2], static_cast<double>(vertex.pz));
        ++face_count;
      }
      if (eye) {
        eye_sum[0] += vertex.px;
        eye_sum[1] += vertex.py;
        eye_sum[2] += vertex.pz;
        ++eye_count;
      }
    }
  }
  if (maximum[0] <= minimum[0]) {
    return false;
  }
  if (std::getenv("DAO_HUD_DEBUG") != nullptr) {
    std::fprintf(stderr,
                 "hud portrait: %zu head parts bbox (%.3f,%.3f,%.3f)-(%.3f,%.3f,%.3f) "
                 "face_center_z=%.3f eye=(%.3f,%.3f,%.3f) eyes=%zu\n",
                 head_indices.size(), minimum[0], minimum[1], minimum[2], maximum[0], maximum[1],
                 maximum[2], 0.5 * (face_min[2] + face_max[2]),
                 eye_count > 0 ? eye_sum[0] / eye_count : 0.0,
                 eye_count > 0 ? eye_sum[1] / eye_count : 0.0,
                 eye_count > 0 ? eye_sum[2] / eye_count : 0.0, eye_count);
  }

  // Head bbox for the DAO humanoid model space is Z-up (the actor bodies are
  // built in model space: X left/right, Y front/back, Z up ~1.86m).  The face
  // looks along the horizontal (X,Y) direction from the face centre to the eye
  // centroid; +Y is the fallback bind-pose facing.
  double forward_x = 0.0;
  double forward_y = 1.0;
  if (eye_count > 0 && face_count > 0) {
    const double face_center_x = 0.5 * (face_min[0] + face_max[0]);
    const double face_center_y = 0.5 * (face_min[1] + face_max[1]);
    const double delta_x = eye_sum[0] / static_cast<double>(eye_count) - face_center_x;
    const double delta_y = eye_sum[1] / static_cast<double>(eye_count) - face_center_y;
    const double length = std::hypot(delta_x, delta_y);
    if (length > 1e-3) {
      forward_x = delta_x / length;
      forward_y = delta_y / length;
    }
  }

  const double center[3] = {0.5 * (minimum[0] + maximum[0]), 0.5 * (minimum[1] + maximum[1]),
                            0.5 * (minimum[2] + maximum[2])};
  const double extent_x = maximum[0] - minimum[0];
  const double extent_y = maximum[1] - minimum[1];
  const double extent_z = maximum[2] - minimum[2];
  if (std::getenv("DAO_HUD_DEBUG") != nullptr) {
    std::fprintf(stderr, "hud portrait: forward=(%.3f,%.3f) extents=(%.3f,%.3f,%.3f)\n", forward_x,
                 forward_y, extent_x, extent_y, extent_z);
  }
  const double half_size = std::max({extent_x, extent_y, extent_z, 0.08}) * 0.5;
  // 3/4 view: retail party portraits look toward the viewer's right, so orbit
  // the camera to the character's right of the face direction.
  constexpr double kCameraYaw = -0.45;  // radians around +Z
  const double cosine = std::cos(kCameraYaw);
  const double sine = std::sin(kCameraYaw);
  // Rotate the horizontal forward vector around +Z.
  const double view_x = forward_x * cosine - forward_y * sine;
  const double view_y = forward_x * sine + forward_y * cosine;
  constexpr double kFov = 0.52;  // ~30 degrees vertical
  const double distance = half_size / std::tan(kFov * 0.5) * 1.18 + half_size * 0.35;
  const std::array<double, 3> eye{center[0] + view_x * distance, center[1] + view_y * distance,
                                  center[2] + 0.05 * extent_z};
  const std::array<double, 3> target{center[0], center[1], center[2] + 0.02 * extent_z};
  const auto view = make_look_at(eye, target, {0.0, 0.0, 1.0});
  const auto projection = make_perspective(kFov, 1.0, 0.01, distance + half_size * 8.0 + 1.0);
  const auto view_projection = Mat4::multiply(projection, view);

  dao::render::SoftwareBackend backend;
  backend.begin_frame(size, size, dao::render::Color{0, 0, 0, 0});
  for (const std::size_t index : head_indices) {
    const auto& source = items[index];
    dao::render::DrawItem item = source;
    item.mesh = &meshes[index];
    item.transform = view_projection;
    item.normals = Mat4{};
    item.lit = false;
    item.palette = nullptr;
    item.palette_size = 0;
    item.depth_test = true;
    item.blend = dao::render::Blend::Opaque;
    item.alpha_test = true;
    item.world_lit = false;
    backend.draw(item);
  }
  auto surface = backend.resolve();
  if (surface.width != size || surface.height != size) {
    return false;
  }
  out_rgba = std::move(surface.rgba);
  // Circular alpha mask matching the portrait hole (diameter ~70 of 72 px).
  const double radius = static_cast<double>(size) * 0.5 - 0.6;
  const double center_pixel = static_cast<double>(size) * 0.5;
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      const double dx = x + 0.5 - center_pixel;
      const double dy = y + 0.5 - center_pixel;
      const double distance_pixels = std::hypot(dx, dy);
      std::uint8_t* pixel = out_rgba.data() + (static_cast<std::size_t>(y) * size + x) * 4;
      if (distance_pixels >= radius) {
        pixel[3] = 0;
        continue;
      }
      const double coverage = std::clamp(radius - distance_pixels, 0.0, 1.0);
      if (coverage < 1.0) {
        pixel[3] = static_cast<std::uint8_t>(std::lround(pixel[3] * coverage));
      }
    }
  }
  return true;
}

}  // namespace dao::viewer
