#pragma once
// effects viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/material.hpp"

namespace dao::viewer {
/// One animation key from a ``nemt`` emitter's ``amap``: time fraction, scale
/// factors and the colour/alpha ramp (fields 6040-6043).
struct FxCurveKey {
  float time = 0.0F;
  float scale_y = 1.0F;
  float scale_x = 1.0F;
  float r = 1.0F;
  float g = 1.0F;
  float b = 1.0F;
  float a = 1.0F;
};

/// One ``nemt`` emitter in a ``fxe_*`` effect hierarchy. The values are the
/// original fields: particle count (6011), lifetime (6013), base sprite size
/// (6280/6281), spawn cylinder radius/height (6286/6287), sheet rows/columns
/// (6181/6182), playback fps (6180), and the local transform/curve inside the
/// generic 6999 list (6047/6048/6039... followed by 6040-6043 keys).
struct FxEmitterDef {
  std::string name;
  std::string model;
  std::string material_library;
  std::array<float, 3> offset{0.0F, 0.0F, 0.0F};
  std::array<float, 4> rotation{0.0F, 0.0F, 0.0F, 1.0F};
  int particle_count = 1;
  float lifetime = 1.0F;
  float spawn_radius = 0.0F;
  float spawn_height = 0.0F;
  float base_width = 1.0F;
  float base_height = 1.0F;
  std::array<float, 4> color{1.0F, 1.0F, 1.0F, 1.0F};
  int sheet_rows = 1;
  int sheet_cols = 1;
  float fps = 0.0F;
  std::vector<FxCurveKey> keys;
};


[[nodiscard]] std::string trimmed_text(const std::string& text);


[[nodiscard]] float fx_number(const dao::gff4::FieldValue4* field, float fallback);


[[nodiscard]] std::array<float, 4> fx_vector4(const dao::gff4::FieldValue4* field,
                                              std::array<float, 4> fallback);


[[nodiscard]] std::array<float, 3> fx_vector3(const dao::gff4::FieldValue4* field,
                                              std::array<float, 3> fallback);


void read_fx_curve(const dao::gff4::Struct4& amap, FxEmitterDef& emitter);


void parse_fx_emitter(const dao::gff4::Struct4& structure, FxEmitterDef& emitter);


void collect_fx_emitters(const dao::gff4::Struct4& structure,
                         std::vector<FxEmitterDef>& out);


[[nodiscard]] std::array<float, 3> fx_transform_point(
    const Mat4& matrix, const std::array<float, 3>& point);


[[nodiscard]] std::array<float, 3> fx_transform_direction(
    const Mat4& matrix, const std::array<float, 3>& direction);


[[nodiscard]] std::array<float, 3> fx_normalise(std::array<float, 3> value);


[[nodiscard]] std::array<float, 3> fx_rotate(const std::array<float, 4>& quat,
                                             const std::array<float, 3>& value);


[[nodiscard]] float fx_hash01(std::uint32_t seed);

template <typename Emitter>
void fx_eval_curve_ext(const Emitter& emitter, float age, float& scale_x, float& scale_y,
                       std::array<float, 4>& color) {
  scale_x = 1.0F;
  scale_y = 1.0F;
  color = {1.0F, 1.0F, 1.0F, 1.0F};
  if (emitter.keys.empty()) {
    color = emitter.color;
    return;
  }
  const auto sample = [](const FxCurveKey& key) {
    return std::array<float, 6>{key.scale_y, key.scale_x, key.r, key.g, key.b, key.a};
  };
  const float t = std::clamp(age, 0.0F, 1.0F);
  auto previous = emitter.keys.front();
  if (t <= previous.time) {
    scale_y = previous.scale_y;
    scale_x = previous.scale_x;
    color = {previous.r, previous.g, previous.b, previous.a};
    color[0] *= emitter.color[0];
    color[1] *= emitter.color[1];
    color[2] *= emitter.color[2];
    color[3] *= emitter.color[3];
    return;
  }
  for (const auto& key : emitter.keys) {
    if (t <= key.time && key.time > previous.time) {
      const float span = key.time - previous.time;
      const float f = (t - previous.time) / span;
      const auto a = sample(previous);
      const auto b = sample(key);
      scale_y = a[0] + (b[0] - a[0]) * f;
      scale_x = a[1] + (b[1] - a[1]) * f;
      color = {a[2] + (b[2] - a[2]) * f, a[3] + (b[3] - a[3]) * f,
               a[4] + (b[4] - a[4]) * f, a[5] + (b[5] - a[5]) * f};
      color[0] *= emitter.color[0];
      color[1] *= emitter.color[1];
      color[2] *= emitter.color[2];
      color[3] *= emitter.color[3];
      return;
    }
    previous = key;
  }
  scale_y = previous.scale_y;
  scale_x = previous.scale_x;
  color = {previous.r * emitter.color[0], previous.g * emitter.color[1],
           previous.b * emitter.color[2], previous.a * emitter.color[3]};
}

struct SkySettings {
  std::string skydome_model;
  std::array<float, 3> sun_direction{0.0F, 0.0F, -1.0F};
  std::array<float, 3> sun_color{1.0F, 1.0F, 1.0F};
  /// ``3149``: ``EnvAreaSunlightColorChar`` (fallback: ``sun_color``).
  std::array<float, 3> sun_color_char{1.0F, 1.0F, 1.0F};
  /// ``3122``: ``EnvAreaChunkIsChunk`` -> exterior layout (layoutType 1).
  bool is_chunk = false;
  /// ``3148``: ``EnvAreaSunlightCanBeOccludedChar``.
  bool sun_can_be_occluded = false;
  // AtmoData fields used by mml_vFogParams (mm_GFF4ARL "ENV" atmosphere).
  std::array<float, 3> fog_color{0.0F, 0.0F, 0.0F};
  float fog_intensity = 0.0F;
  float fog_cap = 1.0F;
  float fog_tactical_multiplier = 0.0F;
};


[[nodiscard]] SkySettings read_sky_settings(const std::filesystem::path& path);

}  // namespace dao::viewer
