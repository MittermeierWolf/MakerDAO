#include "viewer/chargen_backdrop.hpp"

#include <chrono>
#include <deque>

#include "viewer/camera.hpp"
#include "viewer/common.hpp"
#include "viewer/effects.hpp"
#include "viewer/lighting.hpp"
#include "viewer/material_loading.hpp"
#include "viewer/room.hpp"
#include "viewer/room_assembly.hpp"
#include "viewer/scene.hpp"
#include "viewer/scene_draw.hpp"

namespace dao::viewer {
namespace {

constexpr double kPi = 3.14159265358979323846;
// Retail GUIPaperdollScene::UpdateCamera constants (DAODecomp 0x007B38A0 and
// the .data block 0x00C0FD64..0x00C0FD84).
constexpr double kCharGenSubjectHeight = 1.9;
// Full-body framing measured against the retail still: subject occupies ~92%
// of the window height with the head ~7.6% below the top and boots near the
// bottom edge, so the camera looks slightly above the subject centre.
constexpr double kBodyFitMargin = 1.086;
constexpr double kBodyLookUp = 0.075;
// Character centre fraction across the live 3D viewport (retail: character
// centre at ~0.40 of the screen, 3D viewport ending at ~0.63 => 0.635).
constexpr double kBodyCenterFraction = 0.635;
constexpr double kCameraFovDegrees = 45.0;
constexpr double kCameraPitchDegrees = -10.0;
// The software stage renders raw linear values without the engine's display
// grade; boost the `_lc` figure lights so the character reads like the retail
// key-lit preview against the dark stone room, then apply the grade below.
constexpr float kCharacterLightBoost = 2.0F;

struct ChargenFog {
  bool enabled = false;
  std::array<float, 3> colour{0.0F, 0.0F, 0.0F};
  float cap = 1.0F;
  float density = 0.0F;
};

void apply_stage_fog(dao::render::DrawItem& item, const ChargenFog& fog) {
  item.fog_enabled = fog.enabled && fog.density > 0.0F;
  if (!item.fog_enabled) {
    return;
  }
  item.fog_colour[0] = fog.colour[0];
  item.fog_colour[1] = fog.colour[1];
  item.fog_colour[2] = fog.colour[2];
  item.fog_colour[3] = 1.0F;
  item.fog_params[0] = 1.0F - std::clamp(fog.cap, 0.0F, 1.0F);
  item.fog_params[1] = fog.density * fog.density;
}

bool is_head_material(const std::string& name) {
  static constexpr const char* kNeedles[] = {"_hed",  "_har_", "_eye",   "_ulm",
                                             "_brow", "_lash", "_stache", "_beard", "_brd_"};
  for (const char* needle : kNeedles) {
    if (name.find(needle) != std::string::npos) {
      return true;
    }
  }
  return false;
}

std::array<double, 3> rotate_y(const std::array<double, 3>& v, double angle) {
  const double cosine = std::cos(angle);
  const double sine = std::sin(angle);
  return {v[0] * cosine + v[2] * sine, v[1], -v[0] * sine + v[2] * cosine};
}

std::array<double, 3> cross(const std::array<double, 3>& a, const std::array<double, 3>& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

std::array<double, 3> normalise(const std::array<double, 3>& v) {
  const double length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (length < 1e-12) {
    return {0.0, 0.0, 0.0};
  }
  return {v[0] / length, v[1] / length, v[2] / length};
}

// Apply the per-part linear blend skinning and part placement to one vertex.
std::array<double, 3> posed_vertex(const std::vector<dao::render::Mat4>* palette,
                                   const dao::render::Vertex& vertex, const Mat4& part_model,
                                   const Mat4& world) {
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
    if (total > 1e-4F) {
      px = sx;
      py = sy;
      pz = sz;
    }
  }
  const Mat4 model_world = Mat4::multiply(world, part_model);
  return {model_world.m[0] * px + model_world.m[4] * py + model_world.m[8] * pz +
              model_world.m[12],
          model_world.m[1] * px + model_world.m[5] * py + model_world.m[9] * pz +
              model_world.m[13],
          model_world.m[2] * px + model_world.m[6] * py + model_world.m[10] * pz +
              model_world.m[14]};
}

}  // namespace

struct StageCamera {
  std::array<double, 3> forward{0.0, 0.0, 1.0};
  std::array<double, 3> target{0.0, 0.0, 0.0};
  std::array<double, 3> eye{0.0, 0.0, 0.0};
  std::array<double, 3> look_point{0.0, 0.0, 1.0};
  Mat4 vp{};
  double distance = 0.0;
};

struct ChargenStage::Impl {
  bool ready = false;
  std::vector<dao::render::MeshData> meshes;
  std::vector<dao::render::DrawItem> room_items;
  std::deque<std::string> room_names;
  std::vector<FxInstance> fx_instances;
  std::map<std::string, FxKind> fx_kinds;
  std::map<std::string, dao::render::Texture> fx_textures;
  ChargenFog fog;
  dao::render::WorldLighting character_lighting{};
  dao::render::Texture shadow_texture;
  dao::render::MeshData shadow_mesh;
  // Cached static room layer for the software fallback (colour + depth).
  bool room_cache_valid = false;
  std::array<float, 16> room_cache_vp{};
  double room_cache_fx_time = 0.0;
  std::vector<std::uint8_t> room_cache_color;
  std::vector<float> room_cache_depth;
  std::vector<std::array<double, 3>> posed_scratch;
  std::array<double, 3> char_position_area{0.0, 0.0, 0.0};
  std::array<double, 4> char_orientation{0.0, 0.0, 0.0, 1.0};
  Mat4 char_world{};

  [[nodiscard]] StageCamera compute_camera(const std::vector<PaperdollPart>& parts, int width,
                                           int height, bool head_preset,
                                           double orbit_yaw) const;
  bool update_shadow(const std::vector<PaperdollPart>& parts, const StageCamera& cam);
  void draw_room(dao::render::Backend& backend, const StageCamera& cam) const;
  void draw_shadow(dao::render::Backend& backend, const StageCamera& cam) const;
  void draw_character(dao::render::Backend& backend,
                      const std::vector<PaperdollPart>& parts, const StageCamera& cam,
                      bool character_changed) const;
  void draw_fx(dao::render::Backend& backend, const StageCamera& cam, double fx_seconds) const;
  static void apply_grade(std::vector<std::uint8_t>& out_rgba);
};

StageCamera ChargenStage::Impl::compute_camera(const std::vector<PaperdollPart>& parts, int width,
                                              int height, bool head_preset,
                                              double orbit_yaw) const {
  StageCamera cam;
  const Mat4& world = char_world;
  const std::array<double, 3> char_pos{world.m[12], world.m[13], world.m[14]};
  const std::array<double, 3> world_up{0.0, 1.0, 0.0};
  const double pitch = std::abs(kCameraPitchDegrees) * kPi / 180.0;
  // Retail GUIPaperdollScene camera: orbit yaw 150 deg (2.618 rad) around the
  // stage, 10 deg down pitch (same Y-up orbit the viewer uses for its derived
  // retail camera probe: forward = (sin yaw * cos p, -sin p, -cos yaw * cos p)).
  constexpr double kCameraYaw = 2.618;
  std::array<double, 3> forward{std::sin(kCameraYaw) * std::cos(pitch), -std::sin(pitch),
                                -std::cos(kCameraYaw) * std::cos(pitch)};
  std::array<double, 3> target;
  double distance = 0.0;
  double shift = 0.0;
  const double fov_degrees = kCameraFovDegrees;
  const double aspect = static_cast<double>(width) / static_cast<double>(height);

  if (head_preset) {
    // Head/bust close-up: locate the posed head bounds in world space.
    bool have_head = false;
    double lo[3] = {1.0e9, 1.0e9, 1.0e9};
    double hi[3] = {-1.0e9, -1.0e9, -1.0e9};
    auto grow = [&](const std::array<double, 3>& p) {
      for (int axis = 0; axis < 3; ++axis) {
        lo[axis] = std::min(lo[axis], p[axis]);
        hi[axis] = std::max(hi[axis], p[axis]);
      }
    };
    const auto& body_part = parts.front();
    if (body_part.meshes != nullptr && body_part.items != nullptr &&
        body_part.meshes->size() == body_part.items->size()) {
      for (std::size_t index = 0; index < body_part.meshes->size(); ++index) {
        const auto& source_item = (*body_part.items)[index];
        const std::string name =
            lower_text(source_item.debug_name != nullptr ? source_item.debug_name : "");
        if (!is_head_material(name)) {
          continue;
        }
        for (const auto& vertex : (*body_part.meshes)[index].vertices) {
          grow(posed_vertex(body_part.palette, vertex, body_part.model, world));
        }
        have_head = true;
      }
    }
    double head_height = 0.28;
    std::array<double, 3> head_center{char_pos[0], char_pos[1] + 1.62, char_pos[2]};
    if (have_head && hi[1] > lo[1]) {
      head_height = hi[1] - lo[1];
      for (int axis = 0; axis < 3; ++axis) {
        head_center[axis] = 0.5 * (lo[axis] + hi[axis]);
      }
    } else {
      // Fallback: body bounds top quarter.
      double blo[3] = {1.0e9, 1.0e9, 1.0e9};
      double bhi[3] = {-1.0e9, -1.0e9, -1.0e9};
      for (const auto& part : parts) {
        if (part.meshes == nullptr || part.meshes->empty()) {
          continue;
        }
        for (std::size_t index = 0; index < part.meshes->size(); ++index) {
          for (const auto& vertex : (*part.meshes)[index].vertices) {
            const auto p = posed_vertex(part.palette, vertex, part.model, world);
            for (int axis = 0; axis < 3; ++axis) {
              blo[axis] = std::min(blo[axis], p[axis]);
              bhi[axis] = std::max(bhi[axis], p[axis]);
            }
          }
        }
      }
      if (bhi[1] > blo[1]) {
        head_center = {0.5 * (blo[0] + bhi[0]), bhi[1] - 0.11 * (bhi[1] - blo[1]),
                       0.5 * (blo[2] + bhi[2])};
        head_height = 0.28;
      }
    }
    // Bust framing scale matches the phase-170 panel (head height * 1.86,
    // ~1.27 m visible) so head/shoulders/upper chest fill the wider preview
    // with margins beside both pauldrons.
    const double half_height = head_height * 1.86 * 1.02;
    distance = half_height / std::tan(0.5 * fov_degrees * kPi / 180.0);
    target = {head_center[0], head_center[1] - head_height * 0.26, head_center[2]};
  } else {
    const double half_height = kCharGenSubjectHeight * 0.5;
    distance = half_height / std::tan(0.5 * fov_degrees * kPi / 180.0) * kBodyFitMargin;
    target = {char_pos[0], char_pos[1] + half_height + kBodyLookUp, char_pos[2]};
    const double visible_height = 2.0 * distance * std::tan(0.5 * fov_degrees * kPi / 180.0);
    const double half_width = 0.5 * visible_height * aspect;
    shift = (1.0 - 2.0 * kBodyCenterFraction) * half_width;
  }

  if (std::abs(orbit_yaw) > 1e-6) {
    forward = rotate_y(forward, orbit_yaw);
    const std::array<double, 3> pivot{char_pos[0], 0.0, char_pos[2]};
    const std::array<double, 3> offset_target{target[0] - pivot[0], 0.0, target[2] - pivot[2]};
    const auto rotated_target = rotate_y(offset_target, orbit_yaw);
    target[0] = pivot[0] + rotated_target[0];
    target[2] = pivot[2] + rotated_target[2];
  }
  const auto right = normalise(cross(forward, world_up));
  std::array<double, 3> eye{target[0] - forward[0] * distance, target[1] - forward[1] * distance,
                            target[2] - forward[2] * distance};
  if (shift != 0.0) {
    const double lateral = shift;
    eye[0] += lateral * right[0];
    eye[1] += lateral * right[1];
    eye[2] += lateral * right[2];
  }
  // The retail camera keeps its fixed orientation while sliding along its
  // right rail; it does NOT re-aim at the subject (re-aiming cancels the
  // off-centre composition). Build the view from eye + forward.
  const std::array<double, 3> look_point{eye[0] + forward[0], eye[1] + forward[1],
                                         eye[2] + forward[2]};
  const auto view = make_look_at(eye, look_point, world_up);
  const auto projection = make_perspective(fov_degrees * kPi / 180.0, aspect, 0.1, 200.0);
  cam.forward = forward;
  cam.target = target;
  cam.eye = eye;
  cam.look_point = look_point;
  cam.vp = Mat4::multiply(projection, view);
  cam.distance = distance;
  return cam;
}

bool ChargenStage::Impl::update_shadow(const std::vector<PaperdollPart>& parts,
                                       const StageCamera& cam) {
  (void)cam;
  if (parts.empty() || parts.front().meshes == nullptr || parts.front().items == nullptr ||
      parts.front().meshes->size() != parts.front().items->size() ||
      parts.front().meshes->empty()) {
    return false;
  }
  const Mat4& world = char_world;
  const std::array<double, 3> char_pos{world.m[12], world.m[13], world.m[14]};
  const auto& body_part = parts.front();
  double min_y = 1.0e9;
  posed_scratch.clear();
  std::size_t posed_count = 0;
  for (std::size_t index = 0; index < body_part.meshes->size(); ++index) {
    posed_count += (*body_part.meshes)[index].vertices.size();
  }
  posed_scratch.reserve(posed_count);
  for (std::size_t index = 0; index < body_part.meshes->size(); ++index) {
    for (const auto& vertex : (*body_part.meshes)[index].vertices) {
      const auto p = posed_vertex(body_part.palette, vertex, body_part.model, world);
      min_y = std::min(min_y, p[1]);
      posed_scratch.push_back(p);
    }
  }
  double lo_x = 1.0e9, hi_x = -1.0e9, lo_z = 1.0e9, hi_z = -1.0e9;
  bool have_feet = false;
  for (const auto& p : posed_scratch) {
    if (p[1] > min_y + 0.20) {
      continue;
    }
    lo_x = std::min(lo_x, p[0]);
    hi_x = std::max(hi_x, p[0]);
    lo_z = std::min(lo_z, p[2]);
    hi_z = std::max(hi_z, p[2]);
    have_feet = true;
  }
  if (!have_feet) {
    return false;
  }
  const double cx = 0.5 * (lo_x + hi_x);
  const double cz = 0.5 * (lo_z + hi_z);
  const double rx = std::clamp(0.5 * (hi_x - lo_x) * 1.55 + 0.09, 0.26, 0.52);
  const double rz = std::clamp(0.5 * (hi_z - lo_z) * 1.55 + 0.07, 0.22, 0.40);
  // The warm key light sits front-left of the stage: the cast blob shifts
  // slightly toward the opposite side.
  std::array<double, 3> shadow_dir{0.55, 0.0, -0.45};
  if (character_lighting.count > 0) {
    const auto& key = character_lighting.lights[static_cast<std::size_t>(
        character_lighting.count - 1)];
    const double dx = char_pos[0] - key.position[0];
    const double dz = char_pos[2] - key.position[2];
    const double len = std::hypot(dx, dz);
    if (len > 1e-3) {
      shadow_dir = {dx / len, 0.0, dz / len};
    }
  }
  const double scx = cx + shadow_dir[0] * 0.16;
  const double scz = cz + shadow_dir[2] * 0.16;
  const double floor_y = std::max(min_y, char_pos[1]) + 0.008;
  const float corners[4][3] = {
      {static_cast<float>(scx - rx), static_cast<float>(floor_y),
       static_cast<float>(scz - rz)},
      {static_cast<float>(scx + rx), static_cast<float>(floor_y),
       static_cast<float>(scz - rz)},
      {static_cast<float>(scx - rx), static_cast<float>(floor_y),
       static_cast<float>(scz + rz)},
      {static_cast<float>(scx + rx), static_cast<float>(floor_y),
       static_cast<float>(scz + rz)}};
  const float uvs[4][2] = {{0.0F, 0.0F}, {1.0F, 0.0F}, {0.0F, 1.0F}, {1.0F, 1.0F}};
  shadow_mesh.vertices.clear();
  shadow_mesh.indices = {0, 1, 2, 2, 1, 3};
  for (int corner = 0; corner < 4; ++corner) {
    dao::render::Vertex vertex;
    vertex.px = corners[corner][0];
    vertex.py = corners[corner][1];
    vertex.pz = corners[corner][2];
    vertex.nx = 0.0F;
    vertex.ny = 1.0F;
    vertex.nz = 0.0F;
    vertex.u = uvs[corner][0];
    vertex.v = uvs[corner][1];
    shadow_mesh.vertices.push_back(vertex);
  }
  return true;
}

void ChargenStage::Impl::draw_room(dao::render::Backend& backend, const StageCamera& cam) const {
  for (const auto& stored : room_items) {
    dao::render::DrawItem item = stored;
    item.transform = cam.vp;
    item.view_position[0] = static_cast<float>(cam.eye[0]);
    item.view_position[1] = static_cast<float>(cam.eye[1]);
    item.view_position[2] = static_cast<float>(cam.eye[2]);
    item.view_position[3] = 1.0F;
    backend.draw(item);
  }
}

void ChargenStage::Impl::draw_shadow(dao::render::Backend& backend,
                                     const StageCamera& cam) const {
  if (shadow_mesh.vertices.empty()) {
    return;
  }
  backend.mark_dynamic(shadow_mesh);
  dao::render::DrawItem shadow;
  shadow.mesh = &shadow_mesh;
  shadow.texture = &shadow_texture;
  shadow.transform = cam.vp;
  shadow.lit = false;
  shadow.world_lit = false;
  shadow.depth_test = true;
  shadow.alpha_test = false;
  shadow.blend = dao::render::Blend::Alpha;
  shadow.colour = dao::render::Color{0, 0, 0, 255};
  shadow.debug_name = "chargen_shadow";
  backend.draw(shadow);
}

void ChargenStage::Impl::draw_character(dao::render::Backend& backend,
                                        const std::vector<PaperdollPart>& parts,
                                        const StageCamera& cam, bool character_changed) const {
  const Mat4& world = char_world;
  for (const auto& part : parts) {
    if (part.meshes == nullptr || part.items == nullptr ||
        part.meshes->size() != part.items->size() || part.meshes->empty()) {
      continue;
    }
    const Mat4 part_world = Mat4::multiply(world, part.model);
    const Mat4 combined = Mat4::multiply(cam.vp, part_world);
    Mat4 normal_matrix = part_world;
    normal_matrix.m[12] = 0.0F;
    normal_matrix.m[13] = 0.0F;
    normal_matrix.m[14] = 0.0F;
    for (std::size_t index = 0; index < part.meshes->size(); ++index) {
      if (character_changed) {
        backend.mark_dynamic((*part.meshes)[index]);
      }
      dao::render::DrawItem item = (*part.items)[index];
      item.mesh = &(*part.meshes)[index];
      item.transform = combined;
      item.normals = normal_matrix;
      item.lit = true;
      item.world_lit = true;
      item.world = part_world;
      item.lighting = character_lighting;
      item.lightmap = nullptr;
      item.lightmapped = false;
      item.depth_test = true;
      item.blend = dao::render::Blend::Opaque;
      item.alpha_test = (*part.items)[index].alpha_test;
      item.palette =
          part.palette != nullptr && !part.palette->empty() ? part.palette->data() : nullptr;
      item.palette_size = part.palette != nullptr ? static_cast<int>(part.palette->size()) : 0;
      item.glow[0] = item.glow[1] = item.glow[2] = item.glow[3] = 0.0F;
      apply_stage_fog(item, fog);
      item.view_position[0] = static_cast<float>(cam.eye[0]);
      item.view_position[1] = static_cast<float>(cam.eye[1]);
      item.view_position[2] = static_cast<float>(cam.eye[2]);
      item.view_position[3] = 1.0F;
      if (item.debug_name == nullptr) {
        item.debug_name = "character";
      }
      backend.draw(item);
    }
  }
}

void ChargenStage::Impl::draw_fx(dao::render::Backend& backend, const StageCamera& cam,
                                 double fx_seconds) const {
  draw_fx_cards(backend, cam.vp, cam.eye, cam.look_point, fx_instances,
                const_cast<std::map<std::string, FxKind>&>(fx_kinds),
                const_cast<std::map<std::string, dao::render::Texture>&>(fx_textures),
                fx_seconds);
}

void ChargenStage::Impl::apply_grade(std::vector<std::uint8_t>& out_rgba) {
  // Low-key display grade calibrated against the retail chargen still: lift the
  // dark stone floor/wall to the retail midtones, warm the stone/skin balance
  // and keep the chamber corners falling off into shadow.
  constexpr float kExposure = 0.90F;
  constexpr float kGamma = 0.86F;
  static const auto grade_lut = [] {
    constexpr float gains[3] = {1.08F, 1.00F, 0.86F};
    std::array<std::array<std::uint8_t, 256>, 3> table{};
    for (std::size_t channel = 0; channel < 3; ++channel) {
      for (int value = 0; value < 256; ++value) {
        float linear = std::clamp(static_cast<float>(value) / 255.0F * kExposure, 0.0F, 1.0F);
        linear = std::pow(linear, kGamma) * gains[channel];
        table[channel][static_cast<std::size_t>(value)] =
            static_cast<std::uint8_t>(std::clamp(linear * 255.0F, 0.0F, 255.0F));
      }
    }
    return table;
  }();
  for (std::size_t index = 0; index + 3U < out_rgba.size(); index += 4U) {
    const std::uint8_t r = out_rgba[index];
    const std::uint8_t g = out_rgba[index + 1U];
    const std::uint8_t b = out_rgba[index + 2U];
    out_rgba[index] = grade_lut[0][r];
    out_rgba[index + 1U] = grade_lut[1][g];
    out_rgba[index + 2U] = grade_lut[2][b];
    out_rgba[index + 3U] = 255U;
  }
}
std::array<int, 2> chargen_preview_internal_size(int display_width, int display_height,
                                                  int max_height) {
  if (display_width <= 0 || display_height <= 0) {
    return {1, 1};
  }
  max_height = std::max(1, max_height);
  if (display_height <= max_height) {
    return {display_width, display_height};
  }
  const double scale = static_cast<double>(max_height) / static_cast<double>(display_height);
  return {std::max(1, static_cast<int>(std::lround(display_width * scale))), max_height};
}

ChargenStage::ChargenStage() : impl_(std::make_unique<Impl>()) {}
ChargenStage::~ChargenStage() = default;
bool ChargenStage::ready() const { return impl_->ready; }

bool ChargenStage::build(const ResourceManager& manager, std::string* error) {
  impl_->ready = false;
  const auto fail = [&](const char* reason) {
    if (error != nullptr) {
      *error = reason;
    }
    return false;
  };
  const auto area_resolution = manager.resolve("char_stage.are");
  if (area_resolution.missing() || !area_resolution.winner.has_value()) {
    return fail("char_stage.are missing");
  }
  std::string area_env;
  std::unique_ptr<dao::world::AreaObjects> area;
  std::array<double, 3> waypoint{0.0, 0.0, 0.0};
  std::array<double, 4> waypoint_orientation{0.0, 0.0, 0.0, 1.0};
  bool have_chargen = false;
  bool have_player = false;
  try {
    const auto document = dao::gff3::parse_gff3(manager.read_resolution(area_resolution),
                                                area_resolution.winner->name);
    if (!document.root) {
      return fail("unreadable char_stage.are");
    }
    if (const auto* layout = document.root->find("Layout"); layout != nullptr) {
      if (const auto* text = std::get_if<std::string>(&layout->value.storage);
          text != nullptr) {
        area_env = *text;
        while (!area_env.empty() && (area_env.back() == '\0' || area_env.back() == ' ')) {
          area_env.pop_back();
        }
      }
    }
    auto parsed = dao::world::parse_area_objects(document);
    for (const auto& object : parsed.objects) {
      if (object.kind != "waypoint" || !object.tag.has_value()) {
        continue;
      }
      if (*object.tag == "char_chargen") {
        waypoint = object.position;
        waypoint_orientation = object.orientation;
        have_chargen = true;
        break;
      }
      if (!have_player && *object.tag == "char_player") {
        waypoint = object.position;
        waypoint_orientation = object.orientation;
        have_player = true;
      }
    }
    area = std::make_unique<dao::world::AreaObjects>(std::move(parsed));
  } catch (const std::exception&) {
    return fail("failed to read char_stage.are");
  }
  if (area_env.empty() || !area) {
    return fail("char_stage layout missing");
  }
  (void)have_chargen;

  Accumulator accumulator;
  CollisionSoup collision;
  std::vector<const AreaObject*> creatures;
  std::vector<std::int64_t> exclude_flags;
  std::vector<std::string> exclude_models;
  bool render_rooms = true;
  bool interactive = false;
  bool cut_requested = false;
  double cut_time = 0.0;
  std::optional<dao::world::PlaybackSample> cut_sample;
  std::optional<dao::world::CutScene> cut_scene_data;
  std::optional<dao::world::Stage> cut_stage_data;
  bool cut_has_stage = false;
  dao::world::StagePlacement cut_stage_placement;
  std::map<std::string, dao::world::CubNode> cut_cub_nodes;
  std::map<int, std::string> cut_weapon_part_names;
  std::vector<double> cut_actor_heights;
  std::optional<dao::content::SaveGame> loaded_save;
  dao::render::MeshData sky_mesh;
  dao::render::Texture sky_texture;
  bool has_sky = false;
  bool sky_textured = false;
  const std::array<double, 3> no_look_at{0.0, 0.0, 0.0};
  bool no_has_look_at = false;
  float room_radius = 0.0F;
  double room_scale = 1.0;
  double tile_shrink = 1.0;
  RoomAssemblyState room_state{
      .area = *area,
      .manager = const_cast<ResourceManager&>(manager),
      .area_env = area_env,
      .creatures = creatures,
      .collision = collision,
      .accumulator = accumulator,
      .look_at = no_look_at,
      .has_look_at = no_has_look_at,
      .room_radius = room_radius,
      .room_scale = room_scale,
      .tile_shrink = tile_shrink,
      .exclude_flags = exclude_flags,
      .exclude_models = exclude_models,
      .render_rooms = render_rooms,
      .interactive = interactive,
      .cut_requested = cut_requested,
      .cut_time = cut_time,
      .cut_sample = cut_sample,
      .cut_scene_data = cut_scene_data,
      .cut_stage_data = cut_stage_data,
      .cut_has_stage = cut_has_stage,
      .cut_stage_placement = cut_stage_placement,
      .cut_cub_nodes = cut_cub_nodes,
      .cut_weapon_part_names = cut_weapon_part_names,
      .cut_actor_heights = cut_actor_heights,
      .loaded_save = loaded_save,
      .fx_instances = impl_->fx_instances,
      .fx_kinds = impl_->fx_kinds,
      .fx_textures = impl_->fx_textures,
      .sky_mesh = sky_mesh,
      .sky_texture = sky_texture,
      .has_sky = has_sky,
      .sky_textured = sky_textured};
  try {
    assemble_area_rooms(room_state);
  } catch (const std::exception&) {
    return fail("failed to assemble char_stage room");
  }
  if (accumulator.batches.empty()) {
    return fail("char_stage has no room geometry");
  }

  std::size_t tinted = 0;
  std::size_t textured = 0;
  const std::string no_tint;
  MaterialLoadingState material_state{.manager = const_cast<ResourceManager&>(manager),
                                      .accumulator = accumulator,
                                      .hair_tint = no_tint,
                                      .skin_tint = no_tint,
                                      .eye_tint = no_tint,
                                      .meshes = impl_->meshes,
                                      .tinted = tinted,
                                      .textured = textured};
  load_area_materials(material_state);

  // Environment fog from the layout ARL (same source as room assembly).
  if (const auto layout_path = find_area_layout(manager.root(), area_env)) {
    const auto sky = read_sky_settings(*layout_path);
    impl_->fog.enabled = sky.fog_intensity > 0.0F;
    impl_->fog.colour = sky.fog_color;
    impl_->fog.cap = sky.fog_cap;
    impl_->fog.density = sky.fog_intensity;
  }

  // Room draw items: Static1 per-pixel model (lightmap RGB + alpha-masked
  // realtime `_ll` stage lights + nalt ambient), same as the area renderer.
  impl_->room_items.clear();
  impl_->room_items.reserve(accumulator.batches.size());
  std::size_t mesh_index = 0;
  for (auto& [name, batch] : accumulator.batches) {
    if (mesh_index >= impl_->meshes.size()) {
      break;
    }
    dao::render::DrawItem item;
    item.mesh = &impl_->meshes[mesh_index];
    const MaterialResources* resources = batch.material_res;
    const dao::render::Texture* diffuse =
        resources != nullptr ? &resources->texture
                             : (batch.texture.width > 0 ? &batch.texture : nullptr);
    item.texture = diffuse != nullptr && diffuse->width > 0 ? diffuse : nullptr;
    item.lit = true;
    item.world_lit = true;
    item.world = Mat4{};
    item.lighting = level_lighting_for_room(batch.lighting_room);
    item.lightmap = batch.lightmap_texture;
    item.lightmapped = batch.lightmapped;
    item.alpha_test = batch.alpha_test;
    impl_->room_names.push_back(name);
    item.debug_name = impl_->room_names.back().c_str();
    std::copy(std::begin(batch.tint), std::end(batch.tint), item.tint);
    item.tint_luminance = batch.tint_luminance;
    item.colour = batch.colour;
    if (resources != nullptr) {
      item.tint_mask = resources->tint_mask.width > 0 ? &resources->tint_mask : nullptr;
      item.normal_map = resources->normal_map.width > 0 ? &resources->normal_map : nullptr;
      item.specular_mask =
          resources->specular_mask.width > 0 ? &resources->specular_mask : nullptr;
      std::copy(std::begin(resources->falloff), std::end(resources->falloff), item.falloff);
      item.specular_mult = resources->specular_mult;
    } else if (batch.tint_mask.width > 0) {
      item.tint_mask = &batch.tint_mask;
    }
    item.glow[0] = item.glow[1] = item.glow[2] = item.glow[3] = 0.0F;
    apply_stage_fog(item, impl_->fog);
    impl_->room_items.push_back(item);
    ++mesh_index;
  }

  if (std::getenv("DAO_CHARGEN_BACKDROP_DEBUG") != nullptr) {
    // Probe the room surface height around the char_chargen waypoint.
    const double cx = waypoint[0];
    const double cz = -waypoint[1];
    float low = 1e9F, high = -1e9F;
    for (const auto& mesh : impl_->meshes) {
      for (const auto& vertex : mesh.vertices) {
        if (std::abs(vertex.px - static_cast<float>(cx)) < 1.2F &&
            std::abs(vertex.pz - static_cast<float>(cz)) < 1.2F) {
          low = std::min(low, vertex.py);
          high = std::max(high, vertex.py);
        }
      }
    }
    std::fprintf(stderr, "chargen stage: floor probe near waypoint y %.3f..%.3f (waypoint y %.3f)\n",
                 low, high, waypoint[2]);
  }
  // Character lighting: `_lc` figure lights (affectDomain 1) evaluated in
  // world space, with the `_ll` nalt ambient as the indirect fill stand-in.
  dao::render::WorldLighting lighting{};
  const CharacterLightSet* level_set = nullptr;
  const CharacterLightSet* figure_set = nullptr;
  const CharacterLightSet* ambient_set = nullptr;
  for (const auto& set : character_light_sets()) {
    if (!set.level_lights.empty() && level_set == nullptr) {
      level_set = &set;
    }
    if (!set.lights.empty() && figure_set == nullptr) {
      figure_set = &set;
    }
    if (set.has_ambient && ambient_set == nullptr) {
      ambient_set = &set;
    }
  }
  // `_lc` figure lights carry the validated retail chargen key/fill rig
  // (warm key + green/teal fills); `_ll` level lights at reach 3 fall off too
  // hard on the legs and leave the character murky.
  const CharacterLightSet* chosen = figure_set != nullptr ? figure_set : level_set;
  for (int channel = 0; channel < 3; ++channel) {
    const float ambient =
        ambient_set != nullptr ? ambient_set->ambient[static_cast<std::size_t>(channel)] : 0.03F;
    lighting.ambient[channel] = ambient * kCharacterLightBoost;
  }
  lighting.ambient[3] = 1.0F;
  if (chosen != nullptr) {
    const auto& source_lights =
        chosen == figure_set ? chosen->lights : chosen->level_lights;
    lighting.count = static_cast<int>(std::min<std::size_t>(source_lights.size(), 4));
    for (int index = 0; index < lighting.count; ++index) {
      const auto& source = source_lights[static_cast<std::size_t>(index)];
      auto& destination = lighting.lights[static_cast<std::size_t>(index)];
      destination.position[0] = source.position[0];
      destination.position[1] = source.position[1];
      destination.position[2] = source.position[2];
      destination.reach = source.reach;
      for (std::size_t channel = 0; channel < 3; ++channel) {
        destination.colour[channel] = source.colour[channel] * kCharacterLightBoost;
      }
      destination.colour[3] = 1.0F;
    }
  }
  impl_->character_lighting = lighting;

  // Soft contact/cast shadow blob: 64x64 radial-alpha texture drawn on the
  // flagstone plane under the posed feet (alpha-blended black).
  {
    constexpr int kShadowSize = 64;
    impl_->shadow_texture.width = kShadowSize;
    impl_->shadow_texture.height = kShadowSize;
    impl_->shadow_texture.mipmaps = false;
    impl_->shadow_texture.rgba.assign(static_cast<std::size_t>(kShadowSize * kShadowSize * 4), 0);
    for (int y = 0; y < kShadowSize; ++y) {
      for (int x = 0; x < kShadowSize; ++x) {
        const double nx = (x + 0.5) / kShadowSize * 2.0 - 1.0;
        const double ny = (y + 0.5) / kShadowSize * 2.0 - 1.0;
        const double r2 = nx * nx + ny * ny;
        const double falloff = r2 < 1.0 ? std::pow(1.0 - r2, 2.0) : 0.0;
        const double tight = r2 < 1.0 ? std::pow(1.0 - r2, 4.0) * 0.35 : 0.0;
        const double alpha = std::clamp(0.62 * falloff + tight, 0.0, 0.85);
        auto* texel =
            impl_->shadow_texture.rgba.data() + (static_cast<std::size_t>(y) * kShadowSize + x) * 4;
        texel[0] = 0;
        texel[1] = 0;
        texel[2] = 0;
        texel[3] = static_cast<std::uint8_t>(std::lround(alpha * 255.0));
      }
    }
  }
  impl_->char_position_area = waypoint;
  impl_->char_orientation = waypoint_orientation;
  impl_->char_world = Mat4::multiply(
      y_up_to_z_up(), dao::render::placement_matrix(waypoint, waypoint_orientation));
  impl_->ready = true;
  if (std::getenv("DAO_CHARGEN_BACKDROP_DEBUG") != nullptr) {
    std::fprintf(stderr,
                 "chargen stage: ready room batches %zu fx emitters %zu char lights %d ambient "
                 "%.3f fog(%d %.4f %.3f) waypoint %.3f %.3f %.3f yaw %.1fdeg\n",
                 impl_->room_items.size(), impl_->fx_instances.size(), lighting.count,
                 lighting.ambient[0], impl_->fog.enabled ? 1 : 0, impl_->fog.density,
                 impl_->fog.cap, waypoint[0], waypoint[1], waypoint[2],
                 2.0 * std::atan2(waypoint_orientation[2], waypoint_orientation[3]) * 180.0 / kPi);
  }
  return true;
}

bool ChargenStage::render(const std::vector<PaperdollPart>& parts, int width, int height,
                          bool head_preset, double orbit_yaw, double fx_seconds,
                          std::vector<std::uint8_t>& out_rgba) const {
  if (!impl_->ready || width <= 0 || height <= 0 || parts.empty()) {
    return false;
  }
  const StageCamera cam =
      impl_->compute_camera(parts, width, height, head_preset, orbit_yaw);
  dao::render::SoftwareBackend backend;
  backend.begin_frame(width, height, dao::render::Color{6, 5, 4, 255});
  std::array<float, 16> current_vp{};
  std::copy(std::begin(cam.vp.m), std::end(cam.vp.m), current_vp.begin());
  const bool cache_hit =
      impl_->room_cache_valid && impl_->room_cache_vp == current_vp &&
      impl_->room_cache_fx_time == fx_seconds &&
      backend.restore_state(impl_->room_cache_color, impl_->room_cache_depth);
  if (!cache_hit) {
    impl_->draw_room(backend, cam);
    impl_->draw_fx(backend, cam, fx_seconds);
    backend.flush();
    impl_->room_cache_vp = current_vp;
    impl_->room_cache_fx_time = fx_seconds;
    backend.save_state(impl_->room_cache_color, impl_->room_cache_depth);
    impl_->room_cache_valid = true;
  }
  impl_->update_shadow(parts, cam);
  impl_->draw_shadow(backend, cam);
  impl_->draw_character(backend, parts, cam, false);
  auto surface = backend.resolve();
  if (surface.width != width || surface.height != height || surface.rgba.empty()) {
    return false;
  }
  out_rgba = std::move(surface.rgba);
  Impl::apply_grade(out_rgba);
  return true;
}

bool ChargenStage::draw_to_backend(dao::render::Backend& backend,
                                   const std::vector<PaperdollPart>& parts, int window_width,
                                   int window_height, int preview_width, int preview_height,
                                   bool head_preset, double orbit_yaw, double fx_seconds,
                                   bool character_changed) const {
  if (!impl_->ready || window_width <= 0 || window_height <= 0 || preview_width <= 0 ||
      preview_height <= 0 || parts.empty()) {
    return false;
  }
  StageCamera cam = impl_->compute_camera(parts, preview_width, preview_height, head_preset,
                                          orbit_yaw);
  // Map the preview camera NDC x[-1,1] into the left window fraction
  // [0, preview_width / window_width]; y stays full-window height.
  const double fraction =
      std::clamp(static_cast<double>(preview_width) / static_cast<double>(window_width), 0.0, 1.0);
  Mat4 mapped = cam.vp;
  for (std::size_t col : {static_cast<std::size_t>(0), static_cast<std::size_t>(4),
                          static_cast<std::size_t>(8), static_cast<std::size_t>(12)}) {
    mapped.m[col] = static_cast<float>(
        fraction * cam.vp.m[col] + (fraction - 1.0) * cam.vp.m[col + 3]);
  }
  cam.vp = mapped;
  impl_->draw_room(backend, cam);
  impl_->draw_fx(backend, cam, fx_seconds);
  impl_->update_shadow(parts, cam);
  impl_->draw_shadow(backend, cam);
  impl_->draw_character(backend, parts, cam, character_changed);
  return true;
}

}  // namespace dao::viewer
