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
  static constexpr const char* kNeedles[] = {"_hed",  "_har_", "_eye", "_ulm", "_brow",
                                             "_lash", "_stache", "_beard", "_brd_"};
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

std::array<std::uint8_t, 3> portrait_background_color(int index) {
  static constexpr std::array<std::array<std::uint8_t, 3>, 20> kColors{{
      {126, 126, 126}, {92, 108, 128}, {88, 112, 88},  {122, 76, 76},  {104, 88, 126},
      {78, 112, 112},  {122, 100, 78}, {112, 112, 78}, {98, 98, 110},  {128, 92, 64},
      {72, 104, 80},   {86, 92, 126},  {126, 92, 102}, {130, 118, 96}, {96, 116, 84},
      {126, 104, 76},  {112, 70, 82},  {76, 106, 122}, {112, 114, 118}, {126, 110, 74},
  }};
  index = std::clamp(index, 1, 20);
  return kColors[static_cast<std::size_t>(index - 1)];
}

bool render_head_portrait(const std::vector<dao::render::MeshData>& meshes,
                          const std::vector<dao::render::DrawItem>& items, int size,
                          std::vector<std::uint8_t>& out_rgba,
                          const HeadPortraitOptions& options,
                          const std::vector<dao::render::Mat4>* palette) {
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
      float px = vertex.px;
      float py = vertex.py;
      float pz = vertex.pz;
      if (palette != nullptr && !palette->empty()) {
        float sx = 0.0F, sy = 0.0F, sz = 0.0F, total = 0.0F;
        for (int influence = 0; influence < 4; ++influence) {
          const float weight = vertex.weights[influence];
          if (weight == 0.0F || vertex.bones[influence] >= palette->size()) {
            continue;
          }
          const Mat4& bone = (*palette)[vertex.bones[influence]];
          sx += weight * (bone.m[0] * px + bone.m[4] * py + bone.m[8] * pz + bone.m[12]);
          sy += weight * (bone.m[1] * px + bone.m[5] * py + bone.m[9] * pz + bone.m[13]);
          sz += weight * (bone.m[2] * px + bone.m[6] * py + bone.m[10] * pz + bone.m[14]);
          total += weight;
        }
        if (total > 1.0e-4F) {
          px = sx;
          py = sy;
          pz = sz;
        }
      }
      minimum[0] = std::min(minimum[0], px);
      minimum[1] = std::min(minimum[1], py);
      minimum[2] = std::min(minimum[2], pz);
      maximum[0] = std::max(maximum[0], px);
      maximum[1] = std::max(maximum[1], py);
      maximum[2] = std::max(maximum[2], pz);
      if (face) {
        face_min[0] = std::min(face_min[0], static_cast<double>(px));
        face_min[1] = std::min(face_min[1], static_cast<double>(py));
        face_min[2] = std::min(face_min[2], static_cast<double>(pz));
        face_max[0] = std::max(face_max[0], static_cast<double>(px));
        face_max[1] = std::max(face_max[1], static_cast<double>(py));
        face_max[2] = std::max(face_max[2], static_cast<double>(pz));
        ++face_count;
      }
      if (eye) {
        eye_sum[0] += px;
        eye_sum[1] += py;
        eye_sum[2] += pz;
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

  const double head_center[3] = {0.5 * (minimum[0] + maximum[0]),
                                 0.5 * (minimum[1] + maximum[1]),
                                 0.5 * (minimum[2] + maximum[2])};
  const double extent_x = maximum[0] - minimum[0];
  const double extent_y = maximum[1] - minimum[1];
  const double extent_z = maximum[2] - minimum[2];
  if (std::getenv("DAO_HUD_DEBUG") != nullptr) {
    std::fprintf(stderr, "hud portrait: forward=(%.3f,%.3f) extents=(%.3f,%.3f,%.3f)\n", forward_x,
                 forward_y, extent_x, extent_y, extent_z);
  }
  // 3/4 view: retail party portraits look toward the viewer's right, so orbit
  // the camera to the character's right of the face direction.
  constexpr double kPi = 3.14159265358979323846;
  // The slider defaults (-7.5 pitch, 23.5 yaw, 0.675 distance, 0.007/0.038
  // offsets) are the shipped portraits.gda default row and act as neutral
  // deltas, preserving the previous 3/4 HUD portrait framing.
  const double yaw_delta = static_cast<double>(options.yaw - 23.5F) * kPi / 180.0;
  const double pitch_delta = static_cast<double>(options.pitch - (-7.5F)) * kPi / 180.0;
  const double horizontal_delta = static_cast<double>(options.horizontal - 0.007F);
  const double vertical_delta = static_cast<double>(options.vertical - 0.038F);
  const double distance_scale = options.distance > 0.0001F
                                    ? static_cast<double>(options.distance) / 0.675
                                    : 1.0;
  constexpr double kCameraYaw = -0.45;  // radians around +Z
  const double camera_yaw = kCameraYaw + yaw_delta;
  const double cosine = std::cos(camera_yaw);
  const double sine = std::sin(camera_yaw);
  // Rotate the horizontal forward vector around +Z.
  const double view_x = forward_x * cosine - forward_y * sine;
  const double view_y = forward_x * sine + forward_y * cosine;
  constexpr double kFov = 0.52;  // ~30 degrees vertical
  double center[3] = {head_center[0], head_center[1], head_center[2]};
  double half_size = std::max({extent_x, extent_y, extent_z, 0.08}) * 0.5;
  if (options.bust) {
    // Retail portrait medallion is a bust: include shoulders and upper
    // torso armor with the head rather than cropping at the neck. Frame ~0.8 m
    // around the head; lower torso/lower body falls outside the circle.
    half_size = std::max({extent_x, extent_y, extent_z, 0.08}) * 0.95;
    center[2] = head_center[2] - extent_z * 0.38;
    center[0] = head_center[0];
    center[1] = head_center[1];
  }
  const double distance =
      (half_size / std::tan(kFov * 0.5) * 1.18 + half_size * 0.35) * distance_scale;
  const double right_x = -view_y;
  const double right_y = view_x;
  const double shift_h = horizontal_delta * 6.0 * half_size;
  const double shift_v = vertical_delta * 6.0 * half_size;
  const double horizontal_eye = std::cos(pitch_delta) * distance;
  const std::array<double, 3> eye{center[0] + view_x * horizontal_eye + right_x * shift_h,
                                  center[1] + view_y * horizontal_eye + right_y * shift_h,
                                  center[2] + 0.05 * extent_z + std::sin(pitch_delta) * distance +
                                      shift_v};
  const std::array<double, 3> target{center[0] + right_x * shift_h,
                                     center[1] + right_y * shift_h,
                                     center[2] + 0.02 * extent_z + shift_v};
  const auto view = make_look_at(eye, target, {0.0, 0.0, 1.0});
  const auto projection = make_perspective(kFov, 1.0, 0.01, distance + half_size * 8.0 + 1.0);
  const auto view_projection = Mat4::multiply(projection, view);

  dao::render::SoftwareBackend backend;
  backend.begin_frame(size, size, dao::render::Color{0, 0, 0, 0});
  const auto draw_portrait_item = [&](std::size_t index) {
    const auto& source = items[index];
    dao::render::DrawItem item = source;
    item.mesh = &meshes[index];
    item.transform = view_projection;
    item.normals = Mat4{};
    item.lit = false;
    item.palette = palette != nullptr && !palette->empty() ? palette->data() : nullptr;
    item.palette_size = palette != nullptr ? static_cast<int>(palette->size()) : 0;
    item.depth_test = true;
    item.blend = dao::render::Blend::Opaque;
    // Clothing atlases may carry an all-zero alpha channel; use the material's
    // own alpha-test decision (HairAlpha / lashes remain tested).
    item.alpha_test = source.alpha_test;
    item.world_lit = false;
    backend.draw(item);
  };
  if (options.bust) {
    for (std::size_t index = 0; index < items.size(); ++index) {
      draw_portrait_item(index);
    }
  } else {
    for (const std::size_t index : head_indices) {
      draw_portrait_item(index);
    }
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
      if (options.background_enabled) {
        const double source_alpha = pixel[3] / 255.0;
        pixel[0] = static_cast<std::uint8_t>(std::lround(
            pixel[0] * source_alpha + options.background_rgb[0] * (1.0 - source_alpha)));
        pixel[1] = static_cast<std::uint8_t>(std::lround(
            pixel[1] * source_alpha + options.background_rgb[1] * (1.0 - source_alpha)));
        pixel[2] = static_cast<std::uint8_t>(std::lround(
            pixel[2] * source_alpha + options.background_rgb[2] * (1.0 - source_alpha)));
        pixel[3] = static_cast<std::uint8_t>(std::lround(255.0 * coverage));
        continue;
      }
      if (coverage < 1.0) {
        pixel[3] = static_cast<std::uint8_t>(std::lround(pixel[3] * coverage));
      }
    }
  }
  return true;
}

bool render_paperdoll(const std::vector<PaperdollPart>& parts, int width, int height,
                      std::vector<std::uint8_t>& out_rgba, double camera_yaw, bool bust,
                      double screen_offset_x) {
  if (width <= 0 || height <= 0 || parts.empty()) {
    return false;
  }
  // Model-space bounds (Z-up: X left/right, Y front/back, Z up).  When a
  // part supplies an animation palette, bound the *posed* vertices (linear
  // blend skinning, matching the software rasteriser) and then apply the
  // part's model-space placement (identity for the body, the socket node for
  // an attached sheathed weapon), so the camera frames the live stance and
  // the hilt above the shoulder.
  float minimum[3] = {1.0e9F, 1.0e9F, 1.0e9F};
  float maximum[3] = {-1.0e9F, -1.0e9F, -1.0e9F};
  float body_minimum[3] = {1.0e9F, 1.0e9F, 1.0e9F};
  float body_maximum[3] = {-1.0e9F, -1.0e9F, -1.0e9F};
  float head_minimum[3] = {1.0e9F, 1.0e9F, 1.0e9F};
  float head_maximum[3] = {-1.0e9F, -1.0e9F, -1.0e9F};
  bool has_head = false;
  std::size_t vertices = 0;
  for (std::size_t part_index = 0; part_index < parts.size(); ++part_index) {
    const auto& part = parts[part_index];
    if (part.meshes == nullptr || part.items == nullptr ||
        part.meshes->size() != part.items->size() || part.meshes->empty()) {
      continue;
    }
    const bool skinned = part.palette != nullptr && !part.palette->empty();
    const Mat4& model = part.model;
    for (std::size_t mesh_index = 0; mesh_index < part.meshes->size(); ++mesh_index) {
      const auto& mesh = (*part.meshes)[mesh_index];
      const std::string item_name = lowered((*part.items)[mesh_index].debug_name);
      const bool head_mesh = bust && part_index == 0 && is_head_material(item_name);
      for (const auto& vertex : mesh.vertices) {
        float px = vertex.px;
        float py = vertex.py;
        float pz = vertex.pz;
        if (skinned) {
          float sx = 0.0F, sy = 0.0F, sz = 0.0F;
          float total = 0.0F;
          for (int influence = 0; influence < 4; ++influence) {
            const float weight = vertex.weights[influence];
            if (weight == 0.0F || vertex.bones[influence] >= part.palette->size()) {
              continue;
            }
            const Mat4& bone = (*part.palette)[vertex.bones[influence]];
            sx += weight * (bone.m[0] * px + bone.m[4] * py + bone.m[8] * pz + bone.m[12]);
            sy += weight * (bone.m[1] * px + bone.m[5] * py + bone.m[9] * pz + bone.m[13]);
            sz += weight * (bone.m[2] * px + bone.m[6] * py + bone.m[10] * pz + bone.m[14]);
            total += weight;
          }
          if (total > 1.0e-4F) {
            px = sx;
            py = sy;
            pz = sz;
          }
        }
        const float mx = model.m[0] * px + model.m[4] * py + model.m[8] * pz + model.m[12];
        const float my = model.m[1] * px + model.m[5] * py + model.m[9] * pz + model.m[13];
        const float mz = model.m[2] * px + model.m[6] * py + model.m[10] * pz + model.m[14];
        minimum[0] = std::min(minimum[0], mx);
        minimum[1] = std::min(minimum[1], my);
        minimum[2] = std::min(minimum[2], mz);
        maximum[0] = std::max(maximum[0], mx);
        maximum[1] = std::max(maximum[1], my);
        maximum[2] = std::max(maximum[2], mz);
        if (part_index == 0) {
          body_minimum[0] = std::min(body_minimum[0], mx);
          body_minimum[1] = std::min(body_minimum[1], my);
          body_minimum[2] = std::min(body_minimum[2], mz);
          body_maximum[0] = std::max(body_maximum[0], mx);
          body_maximum[1] = std::max(body_maximum[1], my);
          body_maximum[2] = std::max(body_maximum[2], mz);
        }
        if (head_mesh) {
          head_minimum[0] = std::min(head_minimum[0], mx);
          head_minimum[1] = std::min(head_minimum[1], my);
          head_minimum[2] = std::min(head_minimum[2], mz);
          head_maximum[0] = std::max(head_maximum[0], mx);
          head_maximum[1] = std::max(head_maximum[1], my);
          head_maximum[2] = std::max(head_maximum[2], mz);
          has_head = true;
        }
        ++vertices;
      }
    }
  }
  if (vertices == 0 || maximum[2] <= minimum[2]) {
    return false;
  }
  double center[3];
  double body_height = maximum[2] - minimum[2];
  double body_width = std::max(static_cast<double>(maximum[0] - minimum[0]),
                               static_cast<double>(maximum[1] - minimum[1]));
  const double aspect = static_cast<double>(width) / static_cast<double>(height);
  bool use_bust = bust && has_head && head_maximum[2] > head_minimum[2];
  double half_size = 0.0;
  if (use_bust) {
    const double head_center[3] = {0.5 * (head_minimum[0] + head_maximum[0]),
                                   0.5 * (head_minimum[1] + head_maximum[1]),
                                   0.5 * (head_minimum[2] + head_maximum[2])};
    const double head_height = head_maximum[2] - head_minimum[2];
    const double head_width = std::max(static_cast<double>(head_maximum[0] - head_minimum[0]),
                                       static_cast<double>(head_maximum[1] - head_minimum[1]));
    center[0] = head_center[0];
    center[1] = head_center[1];
    center[2] = head_center[2] - head_height * 0.26;
    half_size = std::max(head_height * 1.86, head_width * 0.5 / aspect) * 1.02;
  } else {
    // Full-body chargen framing centres the body silhouette and ignores the
    // sheathed weapon's horizontal extent (the hilt stays in frame vertically).
    const bool have_body = body_maximum[0] > body_minimum[0];
    center[0] = have_body ? 0.5 * (body_minimum[0] + body_maximum[0])
                          : 0.5 * (minimum[0] + maximum[0]);
    center[1] = have_body ? 0.5 * (body_minimum[1] + body_maximum[1])
                          : 0.5 * (minimum[1] + maximum[1]);
    const double bottom = have_body ? body_minimum[2] : minimum[2];
    body_height = maximum[2] - bottom;
    center[2] = 0.5 * (bottom + maximum[2]);
    body_width = have_body ? std::max(static_cast<double>(body_maximum[0] - body_minimum[0]),
                                      static_cast<double>(body_maximum[1] - body_minimum[1]))
                           : body_width;
    const double half_height = body_height * 0.5;
    const double half_width = body_width * 0.5 / aspect;
    // Fill most of the panel height with a small floor/head margin like the
    // retail race/gender stage (narrower than the old 1.16 fit).
    half_size = std::max(half_height, half_width) * 1.02;
  }
  // Front three-quarter view: same orbit convention as the HUD portraits
  // (character faces +Y; camera moved toward the viewer's right). The chargen
  // preview passes a drag-controlled camera_yaw so the character turntable can
  // be orbited freely around the vertical axis.
  const double cosine = std::cos(camera_yaw);
  const double sine = std::sin(camera_yaw);
  const double view_x = 0.0 * cosine - 1.0 * sine;
  const double view_y = 0.0 * sine + 1.0 * cosine;
  constexpr double kFov = 0.52;  // ~30 degrees vertical
  const double distance = half_size / std::tan(kFov * 0.5) + half_size * 0.02;
  // Horizontal screen-space composition offset (fraction of the visible frame
  // width): positive values move the character toward the right edge while
  // keeping the same scale/depth, matching the retail Race/Gender stage where
  // the column/plinth occupies the left third and the hero stands right.
  const double right_x = -view_y;
  const double right_y = view_x;
  const double visible_width = 2.0 * half_size * aspect;
  const double shift_x = -screen_offset_x * visible_width;
  const std::array<double, 3> eye{center[0] + view_x * distance + right_x * shift_x,
                                  center[1] + view_y * distance + right_y * shift_x,
                                  center[2] + body_height * 0.02};
  const std::array<double, 3> target{center[0] + right_x * shift_x,
                                     center[1] + right_y * shift_x,
                                     center[2] - body_height * 0.01};
  const auto view = make_look_at(eye, target, {0.0, 0.0, 1.0});
  const auto projection =
      make_perspective(kFov, aspect, 0.02, distance + half_size * 8.0 + 2.0);
  const auto view_projection = Mat4::multiply(projection, view);
  // View-space rotation for the legacy headlight normal shading.
  Mat4 normals = view;
  normals.m[12] = 0.0F;
  normals.m[13] = 0.0F;
  normals.m[14] = 0.0F;

  dao::render::SoftwareBackend backend;
  backend.begin_frame(width, height, dao::render::Color{0, 0, 0, 0});
  // Studio lighting for the menu preview: warm key light from the camera's
  // upper right, cool fill from the left, low ambient. Lighting space is the
  // character's model space (Z-up, facing +Y) so the highlight direction stays
  // fixed relative to the turned paper-doll pose.
  dao::render::WorldLighting studio;
  studio.count = 3;
  // Low cool ambient + warm amber key on the viewer's right + cyan fill on
  // the viewer's left, matching the retail chargen studio frame's face/armor
  // wrap.  Camera yaw ~ -0.25 puts screen-right towards model -X.
  studio.ambient[0] = 0.15F;
  studio.ambient[1] = 0.16F;
  studio.ambient[2] = 0.19F;
  studio.ambient[3] = 1.0F;
  studio.lights[0].position[0] = -0.85F;
  studio.lights[0].position[1] = 0.45F;
  studio.lights[0].position[2] = 2.0F;
  studio.lights[0].reach = 4.6F;
  studio.lights[0].colour[0] = 1.22F;
  studio.lights[0].colour[1] = 0.90F;
  studio.lights[0].colour[2] = 0.58F;
  studio.lights[0].colour[3] = 1.0F;
  // Warm low bounce on the legs/boots.
  studio.lights[1].position[0] = 0.25F;
  studio.lights[1].position[1] = 1.15F;
  studio.lights[1].position[2] = 0.25F;
  studio.lights[1].reach = 2.6F;
  studio.lights[1].colour[0] = 0.38F;
  studio.lights[1].colour[1] = 0.21F;
  studio.lights[1].colour[2] = 0.10F;
  studio.lights[1].colour[3] = 1.0F;
  // Cool cyan fill from the viewer's left so the shadow side reads like the
  // retail portrait's carved blue-green cheek.
  studio.lights[2].position[0] = 1.15F;
  studio.lights[2].position[1] = 0.65F;
  studio.lights[2].position[2] = 1.5F;
  studio.lights[2].reach = 4.0F;
  studio.lights[2].colour[0] = 0.28F;
  studio.lights[2].colour[1] = 0.50F;
  studio.lights[2].colour[2] = 0.68F;
  studio.lights[2].colour[3] = 1.0F;
  for (const auto& part : parts) {
    if (part.meshes == nullptr || part.items == nullptr ||
        part.meshes->size() != part.items->size() || part.meshes->empty()) {
      continue;
    }
    const Mat4 part_view = Mat4::multiply(view_projection, part.model);
    Mat4 part_normals = normals;
    if (part.model.m[0] != 1.0F || part.model.m[5] != 1.0F || part.model.m[10] != 1.0F ||
        part.model.m[1] != 0.0F || part.model.m[4] != 0.0F) {
      part_normals = part.model;
      part_normals.m[12] = 0.0F;
      part_normals.m[13] = 0.0F;
      part_normals.m[14] = 0.0F;
    }
    for (std::size_t index = 0; index < part.meshes->size(); ++index) {
      dao::render::DrawItem item = (*part.items)[index];
      item.mesh = &(*part.meshes)[index];
      item.transform = part_view;
      item.normals = part_normals;
      item.lit = true;
      item.palette = part.palette != nullptr && !part.palette->empty() ? part.palette->data()
                                                                       : nullptr;
      item.palette_size = part.palette != nullptr ? static_cast<int>(part.palette->size()) : 0;
      item.depth_test = true;
      item.blend = dao::render::Blend::Opaque;
      // Preserve the material-driven alpha-test flag: opaque clothing atlases
      // (e.g. female PF_ARM_LGTa) can carry an all-zero DDS alpha channel and
      // must not be discarded. Hair (HairAlpha.mat) and eyelashes still alpha-test.
      item.alpha_test = (*part.items)[index].alpha_test;
      item.world = Mat4{};
      item.world_lit = true;
      item.lighting = studio;
      item.lightmap = nullptr;
      item.glow[0] = item.glow[1] = item.glow[2] = item.glow[3] = 0.0F;
      backend.draw(item);
    }
  }
  auto surface = backend.resolve();
  if (surface.width != width || surface.height != height) {
    return false;
  }
  out_rgba = std::move(surface.rgba);
  return true;
}

}  // namespace dao::viewer
