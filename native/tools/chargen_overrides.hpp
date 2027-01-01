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

inline bool has_eye_overrides(const dao::viewer::HeadMorphOverrides& o) {
  return o.override_eye_shape || o.override_eye_spacing || o.override_eye_height ||
         o.override_eye_size || o.override_eye_colour;
}

inline bool has_nose_overrides(const dao::viewer::HeadMorphOverrides& o) {
  return o.override_nose_shape || o.override_bridge_depth || o.override_bridge_width ||
         o.override_nose_height || o.override_nose_depth || o.override_tip_width ||
         o.override_nose_size || o.override_tip_depth || o.override_nostril_width;
}

inline bool has_mouth_overrides(const dao::viewer::HeadMorphOverrides& o) {
  return o.override_mouth_height || o.override_lip_size || o.override_mouth_width ||
         o.override_overbite_underbite;
}

inline bool has_jaw_overrides(const dao::viewer::HeadMorphOverrides& o) {
  return o.override_cheekbone_depth || o.override_cheekbone_width ||
         o.override_cheek_shallow_full || o.override_cheekbone_height || o.override_cheek_width ||
         o.override_brow_depth || o.override_brow_height || o.override_chin_height ||
         o.override_chin_depth || o.override_chin_width || o.override_jaw_width;
}

inline bool has_neck_overrides(const dao::viewer::HeadMorphOverrides& o) {
  return o.override_ear_height || o.override_ear_size || o.override_neck_thickness;
}

inline bool has_any_overrides(const dao::viewer::HeadMorphOverrides& o) {
  return o.override_hair || o.override_beard || o.override_hair_colour || o.override_brow_colour ||
         o.eyebrows != -2 || o.stubble != -2 || has_skin_overrides(o) || has_eye_overrides(o) ||
         has_nose_overrides(o) || has_mouth_overrides(o) || has_jaw_overrides(o) ||
         has_neck_overrides(o);
}

/// Race/gender index used by GUIPaperdoll::GetRaceGenderIndex/GetMorphSliderScales:
/// human male 0/female 1, dwarf male 2/female 3, elf male 4/female 5.
inline int charger_race_gender_index(int race, int gender) {
  const int female = gender == 2 ? 1 : 0;
  if (race == 1) {
    return 2 + female;
  }
  if (race == 2) {
    return 4 + female;
  }
  return female;
}

inline void eye_slider_scales(int race_gender, int kind, float& lo, float& hi) {
  lo = 1.0F;
  hi = 1.0F;
  if (kind == 1) {  // spacing id 4
    switch (race_gender) {
      case 0:
        lo = 0.8F;
        hi = 1.0F;
        break;
      case 1:
        lo = 0.6F;
        hi = 1.0F;
        break;
      case 4:
        lo = 0.8F;
        hi = 0.8F;
        break;
      case 5:
        lo = 0.6F;
        hi = 0.6F;
        break;
      default:
        break;
    }
  } else if (kind == 3) {  // size id 6
    switch (race_gender) {
      case 2:
        lo = 0.3F;
        hi = 0.3F;
        break;
      case 3:
        lo = 0.6F;
        hi = 0.3F;
        break;
      default:
        lo = 0.5F;
        hi = 0.3F;
        break;
    }
  }
}

inline float slider_value_to_weight(float value, float lo, float hi) {
  if (value < 0.0F) {
    return lo * value;
  }
  return hi * value;
}

/// Resolve the character-creator slider choices against the loaded catalogues.
inline dao::viewer::HeadMorphOverrides chargen_morph_overrides(
    const dao::content::ChargenData& data, int race, int gender, int background,
    const std::array<int, 6>& hair, const ui::ChargenSkinSettings& skin,
    const ui::ChargenEyesSettings& eyes, const ui::ChargenNoseSettings& nose,
    const ui::ChargenMouthSettings& mouth, const ui::ChargenJawSettings& jaw,
    const ui::ChargenNeckSettings& neck) {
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
  const int race_gender = charger_race_gender_index(race, gender);
  if (eyes.shape >= 0) {
    o.override_eye_shape = true;
    if (eyes.shape > 0 && eyes.shape <= 4) {
      static constexpr const char* kEyeShapeNames[6][4][2] = {
          {{"UHM_CHM_09a_0", "ULM_CHM_09a_0"},
           {"UHM_CHM_10a_0", "ULM_CHM_10a_0"},
           {"UHM_CHM_11a_0", "ULM_CHM_11a_0"},
           {"UHM_CHM_12a_0", "ULM_CHM_12a_0"}},
          {{"UHM_CHF_07a_0", "ULM_CHF_07a_0"},
           {"UHM_CHF_08a_0", "ULM_CHF_08a_0"},
           {"UHM_CHF_09a_0", "ULM_CHF_09a_0"},
           {"UHM_CHF_10a_0", "ULM_CHF_10a_0"}},
          {{"UHM_CDM_02a_0", "ULM_CDM_02a_0"},
           {"UHM_CDM_03a_0", "ULM_CDM_03a_0"},
           {"UHM_CDM_04a_0", "ULM_CDM_04a_0"},
           {"UHM_CDM_05a_0", "ULM_CDM_05a_0"}},
          {{"UHM_CDF_02a_0", "ULM_CDF_02a_0"},
           {"UHM_CDF_03a_0", "ULM_CDF_03a_0"},
           {"UHM_CDF_04a_0", "ULM_CDF_04a_0"},
           {"UHM_CDF_05a_0", "ULM_CDF_05a_0"}},
          {{"UHM_CEM_03a_0", "ULM_CEM_03a_0"},
           {"UHM_CEM_04a_0", "ULM_CEM_04a_0"},
           {"UHM_CEM_05a_0", "ULM_CEM_05a_0"},
           {"UHM_CEM_06a_0", "ULM_CEM_06a_0"}},
          {{"UHM_CEF_02a_0", "ULM_CEF_02a_0"},
           {"UHM_CEF_03a_0", "ULM_CEF_03a_0"},
           {"UHM_CEF_04a_0", "ULM_CEF_04a_0"},
           {"UHM_CEF_05a_0", "ULM_CEF_05a_0"}},
      };
      static constexpr float kEyeShapeWeights[6][4] = {
          {1.0F, 1.0F, 1.0F, 0.8F}, {0.7F, 1.0F, 0.7F, 0.8F},
          {0.6F, 0.8F, 0.8F, 0.6F}, {0.6F, 0.7F, 0.6F, 0.7F},
          {0.7F, 0.7F, 0.8F, 0.7F}, {0.7F, 0.8F, 0.8F, 0.6F},
      };
      o.eye_shape_face = kEyeShapeNames[race_gender][eyes.shape - 1][0];
      o.eye_shape_lashes = kEyeShapeNames[race_gender][eyes.shape - 1][1];
      o.eye_shape_weight = kEyeShapeWeights[race_gender][eyes.shape - 1];
    }
  }
  auto apply_eye_slider = [&](float value, int kind, bool& flag, float& weight) {
    if (value < -1.5F) {
      return;
    }
    float lo = 1.0F;
    float hi = 1.0F;
    eye_slider_scales(race_gender, kind, lo, hi);
    flag = true;
    weight = slider_value_to_weight(std::clamp(value, -1.0F, 1.0F), lo, hi);
  };
  apply_eye_slider(eyes.spacing, 1, o.override_eye_spacing, o.eye_spacing_weight);
  apply_eye_slider(eyes.height, 2, o.override_eye_height, o.eye_height_weight);
  apply_eye_slider(eyes.size, 3, o.override_eye_size, o.eye_size_weight);
  if (eyes.color >= 0 && eyes.color < static_cast<int>(data.eye_colors.size())) {
    o.override_eye_colour = true;
    o.eye_tint = data.eye_colors[static_cast<std::size_t>(eyes.color)];
  }
  static constexpr const char* kNoseShapeNames[6][6] = {
      {"UH_CHM_04a_0", "UH_CHM_02a_0", "UH_CHM_01a_0", "UH_CHM_03a_0", "UH_CHM_05a_0",
       "UH_CHM_06a_0"},
      {"UH_CHF_02a_0", "UH_CHF_04a_0", "UH_CHF_01a_0", "UH_CHF_03a_0", nullptr, nullptr},
      {"UH_CDM_04a_0", "UH_CDM_03a_0", "UH_CDM_08a_0", "UH_CDM_09a_0", "UH_CDM_01a_0",
       "UH_CDM_02a_0"},
      {"UH_CDF_06a_0", "UH_CDF_03a_0", "UH_CDF_05a_0", "UH_CDF_01a_0", "UH_CDF_01a_0",
       "UH_CDF_04a_0"},
      {"UH_CEM_04a_0", "UH_CEM_03a_0", "UH_CEM_05a_0", "UH_CEM_02a_0", "UH_CEM_01a_0",
       nullptr},
      {"UH_CEF_03a_0", "UH_CEF_02a_0", "UH_CEF_06a_0", "UH_CEF_01a_0", "UH_CEF_04a_0",
       "UH_CEF_05a_0"},
  };
  static constexpr float kNoseShapeWeights[6][6] = {
      {0.8F, 0.8F, 0.8F, 0.8F, 1.0F, 1.0F},
      {0.9F, 0.7F, 0.8F, 0.7F, 0.0F, 0.0F},
      {0.6F, 0.8F, 0.6F, 0.7F, 1.0F, 0.7F},
      {0.1F, 0.6F, 0.5F, 0.7F, 0.5F, 0.6F},
      {0.7F, 0.8F, 0.8F, 0.8F, 0.6F, 0.0F},
      {0.6F, 0.7F, 0.7F, 0.8F, 0.8F, 0.8F},
  };
  static constexpr int kNoseShapeCount[6] = {6, 4, 6, 6, 5, 6};
  const int nose_shapes = kNoseShapeCount[race_gender];
  if (nose.shape >= 0) {
    o.override_nose_shape = true;
    if (nose.shape > 0 && nose.shape <= nose_shapes) {
      const char* name = kNoseShapeNames[race_gender][nose.shape - 1];
      if (name != nullptr) {
        o.nose_shape_target = name;
        o.nose_shape_weight = kNoseShapeWeights[race_gender][nose.shape - 1];
      }
    }
  }
  static constexpr float kNoseScales[8][6][2] = {
      {{1.0F, 0.6F}, {0.6F, 0.6F}, {1.0F, 1.0F}, {0.6F, 1.0F}, {0.6F, 1.0F}, {0.6F, 0.3F}},
      {{0.8F, 1.0F}, {0.2F, 0.8F}, {1.0F, 1.0F}, {0.3F, 0.6F}, {1.0F, 1.0F}, {0.2F, 0.5F}},
      {{0.5F, 0.6F}, {0.5F, 0.6F}, {0.6F, 0.8F}, {0.5F, 0.6F}, {0.5F, 0.6F}, {0.5F, 0.4F}},
      {{1.0F, 0.8F}, {0.6F, 0.6F}, {1.0F, 1.0F}, {0.6F, 1.0F}, {0.6F, 0.6F}, {0.6F, 0.4F}},
      {{0.8F, 1.0F}, {0.2F, 0.8F}, {1.0F, 1.0F}, {0.3F, 1.0F}, {0.5F, 0.8F}, {0.2F, 1.0F}},
      {{0.4F, 1.0F}, {0.3F, 0.8F}, {1.0F, 1.0F}, {0.3F, 1.0F}, {0.5F, 0.8F}, {0.3F, 0.6F}},
      {{0.8F, 0.8F}, {0.6F, 0.8F}, {1.0F, 1.0F}, {0.6F, 1.0F}, {0.6F, 0.6F}, {0.4F, 0.8F}},
      {{0.6F, 0.6F}, {0.3F, 1.0F}, {1.0F, 1.0F}, {0.3F, 1.0F}, {0.4F, 0.6F}, {0.3F, 0.5F}},
  };
  auto apply_nose_slider = [&](float value, int row, bool& flag, float& weight) {
    if (value < -1.5F) {
      return;
    }
    flag = true;
    weight = slider_value_to_weight(std::clamp(value, -1.0F, 1.0F),
                                    kNoseScales[row][race_gender][0],
                                    kNoseScales[row][race_gender][1]);
  };
  apply_nose_slider(nose.bridge_depth, 0, o.override_bridge_depth, o.bridge_depth_weight);
  apply_nose_slider(nose.bridge_width, 1, o.override_bridge_width, o.bridge_width_weight);
  apply_nose_slider(nose.nose_height, 2, o.override_nose_height, o.nose_height_weight);
  apply_nose_slider(nose.nose_depth, 3, o.override_nose_depth, o.nose_depth_weight);
  apply_nose_slider(nose.tip_width, 4, o.override_tip_width, o.tip_width_weight);
  apply_nose_slider(nose.nose_size, 5, o.override_nose_size, o.nose_size_weight);
  apply_nose_slider(nose.tip_depth, 6, o.override_tip_depth, o.tip_depth_weight);
  apply_nose_slider(nose.nostril_width, 7, o.override_nostril_width,
                    o.nostril_width_weight);
  static constexpr float kMouthScales[4][6][2] = {
      {{0.8F, 0.8F}, {0.6F, 0.6F}, {0.8F, 0.6F}, {0.8F, 0.6F}, {0.8F, 0.8F}, {0.6F, 0.6F}},
      {{1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}},
      {{0.8F, 1.0F}, {0.6F, 0.6F}, {1.0F, 1.0F}, {0.8F, 1.0F}, {0.7F, 0.6F}, {0.5F, 1.0F}},
      {{1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}},
  };
  auto apply_mouth_slider = [&](float value, int row, bool& flag, float& weight) {
    if (value < -1.5F) {
      return;
    }
    flag = true;
    weight = slider_value_to_weight(std::clamp(value, -1.0F, 1.0F),
                                    kMouthScales[row][race_gender][0],
                                    kMouthScales[row][race_gender][1]);
  };
  apply_mouth_slider(mouth.height, 0, o.override_mouth_height, o.mouth_height_weight);
  apply_mouth_slider(mouth.lip_size, 1, o.override_lip_size, o.lip_size_weight);
  apply_mouth_slider(mouth.width, 2, o.override_mouth_width, o.mouth_width_weight);
  apply_mouth_slider(mouth.overbite_underbite, 3, o.override_overbite_underbite,
                     o.overbite_underbite_weight);
  static constexpr float kJawScales[11][6][2] = {
      {{0.4F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {0.4F, 1.0F}, {0.4F, 1.0F}},
      {{0.5F, 0.4F}, {0.5F, 0.4F}, {1.0F, 0.4F}, {1.0F, 0.5F}, {0.5F, 0.4F}, {0.5F, 0.4F}},
      {{1.0F, 1.0F}, {1.0F, 0.7F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}},
      {{1.0F, 0.5F}, {1.0F, 0.5F}, {0.1F, 0.5F}, {1.0F, 0.5F}, {1.0F, 0.5F}, {1.0F, 0.5F}},
      {{1.0F, 0.4F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}},
      {{1.0F, 1.0F}, {0.8F, 0.8F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 0.8F}, {0.6F, 1.0F}},
      {{1.0F, 0.8F}, {0.8F, 0.6F}, {1.0F, 1.0F}, {1.0F, 0.6F}, {1.0F, 0.6F}, {1.0F, 0.6F}},
      {{0.8F, 0.8F}, {0.8F, 0.6F}, {1.0F, 1.0F}, {0.6F, 0.8F}, {0.8F, 0.8F}, {0.6F, 0.6F}},
      {{1.0F, 0.6F}, {0.6F, 0.6F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 0.6F}, {0.8F, 0.5F}},
      {{0.8F, 1.0F}, {0.6F, 0.8F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {0.6F, 1.0F}, {0.6F, 0.8F}},
      {{0.6F, 0.4F}, {0.6F, 0.6F}, {1.0F, 0.5F}, {0.8F, 0.6F}, {0.6F, 0.8F}, {0.6F, 0.6F}},
  };
  auto apply_jaw_slider = [&](float value, int row, bool invert, bool& flag, float& weight) {
    if (value < -1.5F) {
      return;
    }
    flag = true;
    const float lo = kJawScales[row][race_gender][0];
    const float hi = kJawScales[row][race_gender][1];
    if (invert) {
      weight = value < 0.0F ? (lo - lo * value) : (hi - hi * value);
    } else {
      weight = slider_value_to_weight(std::clamp(value, -1.0F, 1.0F), lo, hi);
    }
  };
  apply_jaw_slider(jaw.cheekbone_depth, 0, false, o.override_cheekbone_depth,
                   o.cheekbone_depth_weight);
  apply_jaw_slider(jaw.cheekbone_width, 1, false, o.override_cheekbone_width,
                   o.cheekbone_width_weight);
  apply_jaw_slider(jaw.cheek_shallow_full, 2, true, o.override_cheek_shallow_full,
                   o.cheek_shallow_full_weight);
  apply_jaw_slider(jaw.cheekbone_height, 3, false, o.override_cheekbone_height,
                   o.cheekbone_height_weight);
  apply_jaw_slider(jaw.cheek_width, 4, false, o.override_cheek_width, o.cheek_width_weight);
  apply_jaw_slider(jaw.brow_depth, 5, false, o.override_brow_depth, o.brow_depth_weight);
  apply_jaw_slider(jaw.brow_height, 6, false, o.override_brow_height, o.brow_height_weight);
  apply_jaw_slider(jaw.chin_height, 7, false, o.override_chin_height, o.chin_height_weight);
  apply_jaw_slider(jaw.chin_depth, 8, false, o.override_chin_depth, o.chin_depth_weight);
  apply_jaw_slider(jaw.chin_width, 9, false, o.override_chin_width, o.chin_width_weight);
  apply_jaw_slider(jaw.jaw_width, 10, false, o.override_jaw_width, o.jaw_width_weight);
  static constexpr float kNeckScales[3][6][2] = {
      {{1.0F, 0.6F}, {0.6F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 0.6F}, {1.0F, 1.0F}},
      {{0.2F, 1.0F}, {0.2F, 1.0F}, {1.0F, 1.0F}, {1.0F, 1.0F}, {0.4F, 1.0F}, {0.4F, 1.0F}},
      {{1.0F, 0.4F}, {0.6F, 0.4F}, {1.0F, 0.4F}, {0.6F, 1.0F}, {0.8F, 0.2F}, {0.4F, 0.3F}},
  };
  if (neck.ear_height >= -1.5F) {
    o.override_ear_height = true;
    const float value = std::clamp(neck.ear_height, -1.0F, 1.0F);
    o.ear_height_weight = slider_value_to_weight(value, kNeckScales[0][race_gender][0],
                                                 kNeckScales[0][race_gender][1]);
  }
  if (neck.ear_size >= -1.5F) {
    o.override_ear_size = true;
    const float value = std::clamp(neck.ear_size, -1.0F, 1.0F);
    // SetEarSize uses SliderWeightFromValue(0x20, &value, false, false): unsigned mapping.
    const float lo = kNeckScales[1][race_gender][0];
    const float hi = kNeckScales[1][race_gender][1];
    o.ear_size_weight = (value + 1.0F) * 0.5F * (lo + hi) - lo;
  }
  if (neck.neck_thickness >= -1.5F) {
    o.override_neck_thickness = true;
    const float value = std::clamp(neck.neck_thickness, -1.0F, 1.0F);
    o.neck_thickness_weight = slider_value_to_weight(value, kNeckScales[2][race_gender][0],
                                                     kNeckScales[2][race_gender][1]);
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

/// Serialize overrides for `--hero-morph` (6 hair tokens, plus 12 skin tokens when any
/// Skin-group override is active, plus 7 eye tokens when any Eyes-group override is active).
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
  if (has_skin_overrides(o) || has_eye_overrides(o) || has_nose_overrides(o) ||
      has_mouth_overrides(o) || has_jaw_overrides(o) || has_neck_overrides(o)) {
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
  if (has_eye_overrides(o) || has_nose_overrides(o) || has_mouth_overrides(o) ||
      has_jaw_overrides(o) || has_neck_overrides(o)) {
    add(o.override_eye_shape
            ? (o.eye_shape_face.empty() ? std::string("none") : o.eye_shape_face)
            : std::string("-"));
    add(o.override_eye_shape
            ? (o.eye_shape_lashes.empty() ? std::string("none") : o.eye_shape_lashes)
            : std::string("-"));
    add(morph_float_token(o.eye_shape_weight, o.override_eye_shape));
    add(morph_float_token(o.eye_spacing_weight, o.override_eye_spacing));
    add(morph_float_token(o.eye_height_weight, o.override_eye_height));
    add(morph_float_token(o.eye_size_weight, o.override_eye_size));
    add(o.override_eye_colour ? o.eye_tint : "-");
  }
  if (has_nose_overrides(o) || has_mouth_overrides(o) || has_jaw_overrides(o) ||
      has_neck_overrides(o)) {
    add(o.override_nose_shape
            ? (o.nose_shape_target.empty() ? std::string("none") : o.nose_shape_target)
            : std::string("-"));
    add(morph_float_token(o.nose_shape_weight, o.override_nose_shape));
    add(morph_float_token(o.bridge_depth_weight, o.override_bridge_depth));
    add(morph_float_token(o.bridge_width_weight, o.override_bridge_width));
    add(morph_float_token(o.nose_height_weight, o.override_nose_height));
    add(morph_float_token(o.nose_depth_weight, o.override_nose_depth));
    add(morph_float_token(o.tip_width_weight, o.override_tip_width));
    add(morph_float_token(o.nose_size_weight, o.override_nose_size));
    add(morph_float_token(o.tip_depth_weight, o.override_tip_depth));
    add(morph_float_token(o.nostril_width_weight, o.override_nostril_width));
  }
  if (has_mouth_overrides(o) || has_jaw_overrides(o) || has_neck_overrides(o)) {
    add(morph_float_token(o.mouth_height_weight, o.override_mouth_height));
    add(morph_float_token(o.lip_size_weight, o.override_lip_size));
    add(morph_float_token(o.mouth_width_weight, o.override_mouth_width));
    add(morph_float_token(o.overbite_underbite_weight, o.override_overbite_underbite));
  }
  if (has_jaw_overrides(o) || has_neck_overrides(o)) {
    add(morph_float_token(o.cheekbone_depth_weight, o.override_cheekbone_depth));
    add(morph_float_token(o.cheekbone_width_weight, o.override_cheekbone_width));
    add(morph_float_token(o.cheek_shallow_full_weight, o.override_cheek_shallow_full));
    add(morph_float_token(o.cheekbone_height_weight, o.override_cheekbone_height));
    add(morph_float_token(o.cheek_width_weight, o.override_cheek_width));
    add(morph_float_token(o.brow_depth_weight, o.override_brow_depth));
    add(morph_float_token(o.brow_height_weight, o.override_brow_height));
    add(morph_float_token(o.chin_height_weight, o.override_chin_height));
    add(morph_float_token(o.chin_depth_weight, o.override_chin_depth));
    add(morph_float_token(o.chin_width_weight, o.override_chin_width));
    add(morph_float_token(o.jaw_width_weight, o.override_jaw_width));
  }
  if (has_neck_overrides(o)) {
    add(morph_float_token(o.ear_height_weight, o.override_ear_height));
    add(morph_float_token(o.ear_size_weight, o.override_ear_size));
    add(morph_float_token(o.neck_thickness_weight, o.override_neck_thickness));
  }
  return spec;
}

}  // namespace dao::tools
