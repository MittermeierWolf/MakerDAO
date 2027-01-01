#pragma once

#include <array>
#include <cstdio>
#include <string>
#include <vector>

#include "dao/content/chargen.hpp"
#include "dao/ui/chargen_menu.hpp"
#include "viewer/appearance.hpp"

namespace dao::tools {

inline bool has_skin_overrides(const dao::viewer::HeadMorphOverrides& o) {
  return o.override_skin_complexion || o.override_skin_tone || o.override_blush_colour ||
         o.override_blush_intensity || o.override_eye_shadow_colour ||
         o.override_eye_shadow_intensity || o.override_lip_colour || o.override_lip_intensity ||
         o.override_tattoo || o.override_tattoo_colour || o.override_tattoo_intensity;
}

inline bool has_any_overrides(const dao::viewer::HeadMorphOverrides& o) {
  return o.override_hair || o.override_beard || o.override_hair_colour || o.override_brow_colour ||
         o.eyebrows != -2 || o.stubble != -2 || has_skin_overrides(o);
}

/// Resolve the character-creator slider choices against the loaded catalogues.
inline dao::viewer::HeadMorphOverrides chargen_morph_overrides(
    const dao::content::ChargenData& data, int race, int gender, int background,
    const std::array<int, 6>& hair, const ui::ChargenSkinSettings& skin) {
  dao::viewer::HeadMorphOverrides o;
  if (hair[0] >= 0) {
    if (const auto* set = data.hair_presets_for(race, gender);
        set != nullptr && hair[0] < static_cast<int>(set->presets.size())) {
      o.override_hair = true;
      o.hair_mesh = set->presets[static_cast<std::size_t>(hair[0])];
    }
  }
  if (hair[1] >= 0) {
    if (const auto* set = data.beard_presets_for(race, gender);
        set != nullptr && hair[1] < static_cast<int>(set->presets.size())) {
      o.override_beard = true;
      o.beard_mesh = set->presets[static_cast<std::size_t>(hair[1])];
    }
  }
  if (hair[2] >= 0 && hair[2] < static_cast<int>(data.hair_colors.size())) {
    o.override_hair_colour = true;
    o.hair_tint = data.hair_colors[static_cast<std::size_t>(hair[2])];
  }
  if (hair[3] != -2) {
    o.eyebrows = hair[3];
  }
  if (hair[4] >= 0) {
    o.stubble = hair[4];
  }
  if (hair[5] >= 0 && hair[5] < static_cast<int>(data.brow_stubble_colors.size())) {
    o.override_brow_colour = true;
    o.brow_tint = data.brow_stubble_colors[static_cast<std::size_t>(hair[5])];
  }

  if (skin.complexion >= 0 &&
      skin.complexion < static_cast<int>(data.skin_complexions.size())) {
    o.override_skin_complexion = true;
    o.skin_diffuse = data.skin_complexions[static_cast<std::size_t>(skin.complexion)];
  }
  if (skin.tone >= 0 && skin.tone < static_cast<int>(data.skin_colors.size())) {
    o.override_skin_tone = true;
    o.skin_tone_tint = data.skin_colors[static_cast<std::size_t>(skin.tone)];
  }
  if (skin.blush_color >= 0 &&
      skin.blush_color < static_cast<int>(data.blush_makeup_colors.size())) {
    o.override_blush_colour = true;
    o.blush_palette = data.blush_makeup_colors[static_cast<std::size_t>(skin.blush_color)];
  }
  if (skin.blush_intensity >= -0.5F) {
    o.override_blush_intensity = true;
    o.blush_intensity = skin.blush_intensity;
  }
  if (skin.eye_shadow_color >= 0 &&
      skin.eye_shadow_color < static_cast<int>(data.eye_makeup_colors.size())) {
    o.override_eye_shadow_colour = true;
    o.eye_shadow_palette = data.eye_makeup_colors[static_cast<std::size_t>(skin.eye_shadow_color)];
  }
  if (skin.eye_shadow_intensity >= -0.5F) {
    o.override_eye_shadow_intensity = true;
    o.eye_shadow_intensity = skin.eye_shadow_intensity;
  }
  if (skin.lip_color >= 0 && skin.lip_color < static_cast<int>(data.lip_makeup_colors.size())) {
    o.override_lip_colour = true;
    o.lip_palette = data.lip_makeup_colors[static_cast<std::size_t>(skin.lip_color)];
  }
  if (skin.lip_intensity >= -0.5F) {
    o.override_lip_intensity = true;
    o.lip_intensity = skin.lip_intensity;
  }
  const auto tattoos = data.tattoos_for(race, background);
  if (skin.tattoo >= 0 && skin.tattoo < static_cast<int>(tattoos.size())) {
    o.override_tattoo = true;
    o.tattoo_mask = tattoos[static_cast<std::size_t>(skin.tattoo)].mask;
    o.tattoo_channel = tattoos[static_cast<std::size_t>(skin.tattoo)].channel;
  }
  if (skin.tattoo_color >= 0 && skin.tattoo_color < static_cast<int>(data.tattoo_colors.size())) {
    o.override_tattoo_colour = true;
    o.tattoo_palette = data.tattoo_colors[static_cast<std::size_t>(skin.tattoo_color)];
  }
  if (skin.tattoo_intensity >= -0.5F) {
    o.override_tattoo_intensity = true;
    o.tattoo_intensity = skin.tattoo_intensity;
  }
  return o;
}

inline std::string morph_float_token(float value, bool enabled) {
  if (!enabled) {
    return "-";
  }
  char buffer[24];
  std::snprintf(buffer, sizeof(buffer), "%.4f", static_cast<double>(value));
  return buffer;
}

inline std::string name_token_or_none(const std::string& name, bool enabled) {
  if (!enabled) {
    return "-";
  }
  return name.empty() ? std::string("none") : name;
}

/// Serialize overrides for `--hero-morph` (6 hair tokens, plus 12 skin tokens
/// when any Skin-group override is active).
inline std::string head_morph_overrides_spec(const dao::viewer::HeadMorphOverrides& o) {
  std::string spec;
  auto add = [&spec](const std::string& token) {
    if (!spec.empty()) {
      spec.push_back('|');
    }
    spec += token;
  };
  add(o.override_hair ? o.hair_mesh : "-");
  add(name_token_or_none(o.beard_mesh, o.override_beard));
  add(o.override_hair_colour ? o.hair_tint : "-");
  add(o.override_brow_colour ? o.brow_tint : "-");
  add(o.eyebrows != -2 ? std::to_string(o.eyebrows) : "-2");
  add(o.stubble != -2 ? std::to_string(o.stubble) : "-2");
  if (has_skin_overrides(o)) {
    add(o.override_skin_complexion ? o.skin_diffuse : "-");
    add(o.override_skin_tone ? o.skin_tone_tint : "-");
    add(name_token_or_none(o.blush_palette, o.override_blush_colour));
    add(morph_float_token(o.blush_intensity, o.override_blush_intensity));
    add(name_token_or_none(o.eye_shadow_palette, o.override_eye_shadow_colour));
    add(morph_float_token(o.eye_shadow_intensity, o.override_eye_shadow_intensity));
    add(name_token_or_none(o.lip_palette, o.override_lip_colour));
    add(morph_float_token(o.lip_intensity, o.override_lip_intensity));
    add(name_token_or_none(o.tattoo_mask, o.override_tattoo));
    add(o.override_tattoo ? std::to_string(o.tattoo_channel) : "-");
    add(name_token_or_none(o.tattoo_palette, o.override_tattoo_colour));
    add(morph_float_token(o.tattoo_intensity, o.override_tattoo_intensity));
  }
  return spec;
}

}  // namespace dao::tools
