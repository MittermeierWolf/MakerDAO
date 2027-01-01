#pragma once
// appearance viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/scene.hpp"
#include "viewer/material.hpp"
#include "dao/world/model.hpp"
#include <unordered_map>

namespace dao::viewer {
struct Batch;


[[nodiscard]] std::int64_t gff3_integer(const dao::gff3::Struct3& root, std::string_view label,
                                        std::int64_t fallback);


[[nodiscard]] std::optional<std::uint32_t> appearance_type(const dao::gff3::Struct3& root);

/// Head recipe (``.mor``) of one actor: meshes, the tint ids of its skin, eyes
/// and hair, and the FaceM1 material overrides (diffuse / age maps + weights).
struct HeadMorph {
  std::vector<std::string> meshes;
  /// ``HeadPreset::weights`` / field 23018: morph-target model names and
  /// signed weights; the engine adds ``weight * (target - base)`` vertex
  /// deltas per matching material when building the head mesh.
  struct ModelWeight {
    std::string mesh;
    float weight = 0.0F;
  };
  std::vector<ModelWeight> morph_weights;
  std::string skin_tint;
  std::string eye_tint;
  std::string hair_tint;
  std::string face_diffuse;
  std::string face_normal;
  std::string face_age_diffuse;
  std::string face_age_normal;
  std::string face_brow_stubble;
  float face_age_weight = 0.0F;
  /// ``g_vFacialHairWeights``: [0] eyebrow blend weights across the four
  /// RGBA mask channels of ``mml_tBrowStubble``; [1] beard/stubble weights.
  std::array<std::array<float, 4>, 2> facial_hair_weights{};
  std::array<float, 4> facial_hair_colour{};
  bool has_facial_hair = false;
  /// ``mml_vTintMaskColours``: [0]/[1] diffuse/specular opacities (RGBA
  /// channels), [2]/[3] lip diffuse/specular, [4]/[5] eye shadow,
  /// [6]/[7] blush, [8]/[9] skin.
  std::array<std::array<float, 4>, 10> tint_mask_colours{};
  bool has_tint_mask_colours = false;
  /// ``mml_tTattooMask`` + ``mml_vTattooParameters``: per-channel mask weights
  /// (0..3) and the tattoo tint from the ``T1_TAT_*`` palette.
  std::string tattoo_mask;
  std::array<float, 4> tattoo_weights{};
  std::array<float, 4> tattoo_colour{0.0F, 0.0F, 0.0F, 1.0F};
  bool has_tattoo = false;
};


/// Character-creator Hair-group overrides applied on top of a loaded
/// HeadMorph preset (indices/names resolved from chargenmorphcfg.xml).
struct HeadMorphOverrides {
  bool override_hair = false;
  std::string hair_mesh;
  bool override_beard = false;
  std::string beard_mesh;  // empty removes the beard mesh
  bool override_hair_colour = false;
  std::string hair_tint;
  bool override_brow_colour = false;
  std::string brow_tint;
  int eyebrows = -2;  // -2 keep preset, -1 disable, 0..3 brow shape channel
  int stubble = -2;   // -2 keep preset, 0..15 facial-hair weight bits

  // Skin-group sliders (complexion, tone, makeup colors/intensities, tattoo).
  bool override_skin_complexion = false;
  std::string skin_diffuse;
  bool override_skin_tone = false;
  std::string skin_tone_tint;
  bool override_blush_colour = false;
  std::string blush_palette;
  bool override_blush_intensity = false;
  float blush_intensity = 1.0F;
  bool override_eye_shadow_colour = false;
  std::string eye_shadow_palette;
  bool override_eye_shadow_intensity = false;
  float eye_shadow_intensity = 1.0F;
  bool override_lip_colour = false;
  std::string lip_palette;
  bool override_lip_intensity = false;
  float lip_intensity = 1.0F;
  bool override_tattoo = false;
  std::string tattoo_mask;
  int tattoo_channel = 0;
  bool override_tattoo_colour = false;
  std::string tattoo_palette;
  bool override_tattoo_intensity = false;
  float tattoo_intensity = 1.0F;

  // Eyes-group shape sliders (morph target weights) and eye colour.
  bool override_eye_shape = false;
  std::string eye_shape_face;
  std::string eye_shape_lashes;
  float eye_shape_weight = 0.0F;
  bool override_eye_spacing = false;
  float eye_spacing_weight = 0.0F;
  bool override_eye_height = false;
  float eye_height_weight = 0.0F;
  bool override_eye_size = false;
  float eye_size_weight = 0.0F;
  bool override_eye_colour = false;
  std::string eye_tint;

  // Nose-group shape sliders (morph target weights).
  bool override_nose_shape = false;
  std::string nose_shape_target;
  float nose_shape_weight = 0.0F;
  bool override_bridge_depth = false;
  float bridge_depth_weight = 0.0F;
  bool override_bridge_width = false;
  float bridge_width_weight = 0.0F;
  bool override_nose_height = false;
  float nose_height_weight = 0.0F;
  bool override_nose_depth = false;
  float nose_depth_weight = 0.0F;
  bool override_tip_width = false;
  float tip_width_weight = 0.0F;
  bool override_nose_size = false;
  float nose_size_weight = 0.0F;
  bool override_tip_depth = false;
  float tip_depth_weight = 0.0F;
  bool override_nostril_width = false;
  float nostril_width_weight = 0.0F;

  // Mouth-group shape sliders (morph target weights).
  bool override_mouth_height = false;
  float mouth_height_weight = 0.0F;
  bool override_lip_size = false;
  float lip_size_weight = 0.0F;
  bool override_mouth_width = false;
  float mouth_width_weight = 0.0F;
  bool override_overbite_underbite = false;
  float overbite_underbite_weight = 0.0F;

  // Jaw/Cheeks-group shape sliders (morph target weights).
  bool override_cheekbone_depth = false;
  float cheekbone_depth_weight = 0.0F;
  bool override_cheekbone_width = false;
  float cheekbone_width_weight = 0.0F;
  bool override_cheek_shallow_full = false;
  float cheek_shallow_full_weight = 0.0F;
  bool override_cheekbone_height = false;
  float cheekbone_height_weight = 0.0F;
  bool override_cheek_width = false;
  float cheek_width_weight = 0.0F;
  bool override_brow_depth = false;
  float brow_depth_weight = 0.0F;
  bool override_brow_height = false;
  float brow_height_weight = 0.0F;
  bool override_chin_height = false;
  float chin_height_weight = 0.0F;
  bool override_chin_depth = false;
  float chin_depth_weight = 0.0F;
  bool override_chin_width = false;
  float chin_width_weight = 0.0F;
  bool override_jaw_width = false;
  float jaw_width_weight = 0.0F;

  // Neck / Ears-group shape sliders (morph target weights).
  bool override_ear_height = false;
  float ear_height_weight = 0.0F;
  bool override_ear_size = false;
  float ear_size_weight = 0.0F;
  bool override_neck_thickness = false;
  float neck_thickness_weight = 0.0F;
};

[[nodiscard]] std::string trim_nul(std::string text);

/// Apply Hair-group overrides (hair/beard mesh slot, tints, facial-hair
/// weight rows) to an already-read morph.
void apply_head_morph_overrides(const ResourceManager& manager,
                                const HeadMorphOverrides& overrides, HeadMorph& morph);


[[nodiscard]] HeadMorph read_head_morph(const ResourceManager& manager, std::string_view name);
/// Decode an embedded morph document from raw GFF4 bytes (retail save field
/// 16950 MORP V0.1, or a preset MOP document).
[[nodiscard]] HeadMorph read_head_morph_blob(std::span<const std::byte> bytes,
                                             std::string_view source = "morph-blob");
/// Apply the preset's morph-target model weights to the render vertices of
/// ``model`` (material-matched target meshes, duplicate-seam alignment and
/// per-vertex position deltas as in the engine's ApplyMorph).
void apply_head_morph_targets(const ResourceManager& manager, const HeadMorph& morph,
                              dao::world::RenderModel& model,
                              std::unordered_map<std::string, dao::world::RenderModel>& target_cache);

/// Tint palette in a ``.tnt``; hair/eyes use ``14000``, skin carries its tone in
/// ``14006``.
[[nodiscard]] bool read_tint(const ResourceManager& manager, std::string_view id,
                             std::uint32_t field_label, float out[4]);

/// Mesh prefix (race letter + gender letter) used by the modular body parts,
/// e.g. ``em`` for an elf man and ``df`` for a dwarf woman.
[[nodiscard]] std::string body_mesh_prefix(const dao::world::Appearance& appearance,
                                           std::string_view gender);

/// Head recipe for templates that leave ``HeadMorph`` empty (the player
/// placeholders and any un-morphed humanoid). Without a hair mesh the generic
/// face part has no scalp and the back/top of the skull is missing, so pick the
/// game's default preset for the race/gender: ``hm_gen_player.mor`` for the
/// human man, otherwise the ``<race><gender>`` character preset (``.mop``), and
/// finally the bald armory default (which still supplies the scalp cap).
[[nodiscard]] HeadMorph default_head_morph(const ResourceManager& manager,
                                           const dao::world::Appearance& appearance,
                                           std::string_view gender);

/// Face material controls extracted from a ``.mor`` (aging/palette/brows/normal
/// maps). Shared by cut/area ``ActorBody`` actors and the walk-mode player body.
struct FaceShadeInputs {
  std::string diffuse;
  std::string age_diffuse;
  std::string normal;
  std::string age_normal;
  std::string brow_stubble;
  float age_weight = 0.0F;
  std::array<std::array<float, 4>, 10> tint_mask_colours{};
  bool has_tint_mask_colours = false;
  std::array<std::array<float, 4>, 2> hair_weights{};
  std::array<float, 4> hair_colour{};
  bool has_facial_hair = false;
  std::string tattoo_mask;
  std::array<float, 4> tattoo_weights{};
  std::array<float, 4> tattoo_colour{0.0F, 0.0F, 0.0F, 1.0F};
  bool has_tattoo = false;
};


[[nodiscard]] FaceShadeInputs face_shade_from_morph(const HeadMorph& morph);


[[nodiscard]] std::string normalized_dds_name(std::string raw);


[[nodiscard]] bool is_face_material_name(int tint_class, std::string_view name);


[[nodiscard]] bool face_hair_active(const FaceShadeInputs& inputs);

/// Bake the ``Face.mat`` morph layers (age diffuse blend, tint-mask palette with
/// RGB lip/eye/blush and alpha skin weights, eyebrow/beard mask) into `output`.
[[nodiscard]] bool bake_morph_face_texture(const ResourceManager& manager,
                                           const dao::render::Texture& source,
                                           const dao::render::Texture* tint_mask,
                                           const FaceShadeInputs& shade,
                                           dao::render::Texture& output,
                                           bool& palette_baked);

/// Composite the optional tattoo mask layer (``mml_tTattooMask``) into a baked
/// face diffuse texture using the ``T1_TAT_*`` palette colour and channel weights.
[[nodiscard]] bool apply_tattoo_layer(const ResourceManager& manager,
                                      const FaceShadeInputs& shade,
                                      dao::render::Texture& face_texture);

/// Load and blend the face's base/age normal map and perturb `batch` vertex
/// normals (walk-mode player and live actors both need the same shading).
void apply_morph_face_normal_map(const ResourceManager& manager,
                                 const std::string& material_name,
                                 const FaceShadeInputs& shade, Batch& batch,
                                 const dao::render::Texture* shared_normal = nullptr);

}  // namespace dao::viewer
