#include <array>
#include <string>
#include <vector>

#include "viewer/options.hpp"
#include "test_support.hpp"

namespace {

dao::viewer::OptionParseResult parse(std::vector<std::string> args) {
  args.insert(args.begin(), "/nonexistent-root");
  args.insert(args.begin(), "dao-area-view");
  std::vector<char*> argv;
  argv.reserve(args.size());
  for (auto& arg : args) {
    argv.push_back(arg.data());
  }
  return dao::viewer::parse_viewer_options(static_cast<int>(argv.size()), argv.data());
}

void test_default_hero_morph_spec_is_accepted() {
  // The chargen launch always emits this all-touched "preset" spec; the -2
  // eyebrows/stubble sentinels must parse as untouched, not as invalid.
  const auto parsed = parse({"--area", "test", "--player", "p.utc",
                             "--hero-morph", "-|-|-|-|-2|-2"});
  CHECK(parsed.ok);
  const auto& morph = parsed.options.hero_morph;
  CHECK(!morph.override_hair);
  CHECK(!morph.override_beard);
  CHECK(!morph.override_hair_colour);
  CHECK(!morph.override_brow_colour);
  CHECK(morph.eyebrows == -2);
  CHECK(morph.stubble == -2);
}

void test_explicit_hero_morph_spec_parses() {
  const auto parsed = parse({"--area", "test", "--player", "p.utc",
                             "--hero-morph",
                             "hm_har_hb1a_0|hm_brd_b5a_0|t3_har_wht|t1_stb_wht|0|15"});
  CHECK(parsed.ok);
  const auto& morph = parsed.options.hero_morph;
  CHECK(morph.override_hair && morph.hair_mesh == "hm_har_hb1a_0");
  CHECK(morph.override_beard && morph.beard_mesh == "hm_brd_b5a_0");
  CHECK(morph.override_hair_colour && morph.hair_tint == "t3_har_wht");
  CHECK(morph.override_brow_colour && morph.brow_tint == "t1_stb_wht");
  CHECK(morph.eyebrows == 0);
  CHECK(morph.stubble == 15);
}

void test_skin_hero_morph_spec_parses() {
  const auto parsed = parse({"--area", "test", "--player", "p.utc",
                             "--hero-morph",
                             "-|none|-|-|-2|-2|uh_hed_fema_0d|t1_skn_001|t1_mub_ro2|0.8|"
                             "t1_mue_bl1|0.9|t1_mul_pi2|1.0|UH_PCT_H01_0T|2|T1_TAT_RED|0.6"});
  CHECK(parsed.ok);
  const auto& morph = parsed.options.hero_morph;
  CHECK(morph.override_skin_complexion && morph.skin_diffuse == "uh_hed_fema_0d");
  CHECK(morph.override_skin_tone && morph.skin_tone_tint == "t1_skn_001");
  CHECK(morph.override_blush_colour && morph.blush_palette == "t1_mub_ro2");
  CHECK(morph.override_blush_intensity && morph.blush_intensity > 0.79F &&
        morph.blush_intensity < 0.81F);
  CHECK(morph.override_eye_shadow_colour && morph.eye_shadow_palette == "t1_mue_bl1");
  CHECK(morph.override_eye_shadow_intensity && morph.eye_shadow_intensity > 0.89F &&
        morph.eye_shadow_intensity < 0.91F);
  CHECK(morph.override_lip_colour && morph.lip_palette == "t1_mul_pi2");
  CHECK(morph.override_lip_intensity && morph.lip_intensity == 1.0F);
  CHECK(morph.override_tattoo && morph.tattoo_mask == "UH_PCT_H01_0T");
  CHECK(morph.tattoo_channel == 2);
  CHECK(morph.override_tattoo_colour && morph.tattoo_palette == "T1_TAT_RED");
  CHECK(morph.override_tattoo_intensity && morph.tattoo_intensity > 0.59F &&
        morph.tattoo_intensity < 0.61F);
  CHECK(!parse({"--area", "test", "--player", "p.utc",
                "--hero-morph",
                "-|-|-|-|-2|-2|-|-|-|1.5|-|-|-|-|-|-|-|-"})
             .ok);
}

void test_eye_hero_morph_spec_parses() {
  const auto parsed = parse(
      {"--area", "test", "--player", "p.utc", "--hero-morph",
       "-|-|-|-|-2|-2|-|-|-|-|-|-|-|-|-|-|-|-|UHM_CHM_12a_0|ULM_CHM_12a_0|0.8|"
       "-0.6|0.0|0.5|t3_eye_grn"});
  CHECK(parsed.ok);
  const auto& morph = parsed.options.hero_morph;
  CHECK(morph.override_eye_shape && morph.eye_shape_face == "UHM_CHM_12a_0");
  CHECK(morph.eye_shape_lashes == "ULM_CHM_12a_0");
  CHECK(morph.eye_shape_weight > 0.79F && morph.eye_shape_weight < 0.81F);
  CHECK(morph.override_eye_spacing && morph.eye_spacing_weight < -0.59F &&
        morph.eye_spacing_weight > -0.61F);
  CHECK(morph.override_eye_height && morph.eye_height_weight == 0.0F);
  CHECK(morph.override_eye_size && morph.eye_size_weight > 0.49F &&
        morph.eye_size_weight < 0.51F);
  CHECK(morph.override_eye_colour && morph.eye_tint == "t3_eye_grn");
  const auto none = parse({"--area", "test", "--player", "p.utc",
                           "--hero-morph",
                           "-|-|-|-|-2|-2|-|-|-|-|-|-|-|-|-|-|-|-|none|none|0|-|-|-|-"});
  CHECK(none.ok && none.options.hero_morph.override_eye_shape &&
        none.options.hero_morph.eye_shape_face.empty());
  const auto combined = parse(
      {"--area", "test", "--player", "p.utc", "--hero-morph",
       "-|-|-|-|-2|-2|uh_hed_fema_0d|t1_skn_001|-|0.5|-|0.5|-|0.5|-|-|-|-|"
       "UHM_CHM_12a_0|ULM_CHM_12a_0|0.8|0.6|0.0|-0.4|t3_eye_blu"});
  CHECK(combined.ok);
  CHECK(combined.options.hero_morph.override_skin_complexion &&
        combined.options.hero_morph.skin_diffuse == "uh_hed_fema_0d");
  CHECK(combined.options.hero_morph.override_skin_tone &&
        combined.options.hero_morph.skin_tone_tint == "t1_skn_001");
  CHECK(combined.options.hero_morph.override_eye_spacing &&
        combined.options.hero_morph.eye_spacing_weight > 0.59F);
  CHECK(combined.options.hero_morph.override_eye_colour &&
        combined.options.hero_morph.eye_tint == "t3_eye_blu");
}

void test_nose_hero_morph_spec_parses() {
  const auto parsed = parse(
      {"--area", "test", "--player", "p.utc", "--hero-morph",
       "-|-|-|-|-2|-2|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|UH_CHM_06a_0|1.0|-0.6|0.8|0.0|1.0|-0.4|0.3|-0.8|0.5"});
  CHECK(parsed.ok);
  const auto& morph = parsed.options.hero_morph;
  CHECK(morph.override_nose_shape && morph.nose_shape_target == "UH_CHM_06a_0");
  CHECK(morph.nose_shape_weight == 1.0F);
  CHECK(morph.override_bridge_depth && morph.bridge_depth_weight < -0.59F &&
        morph.bridge_depth_weight > -0.61F);
  CHECK(morph.override_bridge_width && morph.bridge_width_weight > 0.79F &&
        morph.bridge_width_weight < 0.81F);
  CHECK(morph.override_nose_height && morph.nose_height_weight == 0.0F);
  CHECK(morph.override_nose_depth && morph.nose_depth_weight == 1.0F);
  CHECK(morph.override_tip_width && morph.tip_width_weight < -0.39F &&
        morph.tip_width_weight > -0.41F);
  CHECK(morph.override_nose_size && morph.nose_size_weight > 0.29F &&
        morph.nose_size_weight < 0.31F);
  CHECK(morph.override_tip_depth && morph.tip_depth_weight < -0.79F &&
        morph.tip_depth_weight > -0.81F);
  CHECK(morph.override_nostril_width && morph.nostril_width_weight > 0.49F &&
        morph.nostril_width_weight < 0.51F);
  const auto none = parse(
      {"--area", "test", "--player", "p.utc", "--hero-morph",
       "-|-|-|-|-2|-2|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|none|0|-|-|-|-|-|-|-|-"});
  CHECK(none.ok && none.options.hero_morph.override_nose_shape &&
        none.options.hero_morph.nose_shape_target.empty());
}

void test_mouth_hero_morph_spec_parses() {
  const auto parsed = parse(
      {"--area", "test", "--player", "p.utc", "--hero-morph",
       "-|-|-|-|-2|-2|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|1.0|-0.8|0.6|-0.4"});
  CHECK(parsed.ok);
  const auto& morph = parsed.options.hero_morph;
  CHECK(morph.override_mouth_height && morph.mouth_height_weight == 1.0F);
  CHECK(morph.override_lip_size && morph.lip_size_weight < -0.79F &&
        morph.lip_size_weight > -0.81F);
  CHECK(morph.override_mouth_width && morph.mouth_width_weight > 0.59F &&
        morph.mouth_width_weight < 0.61F);
  CHECK(morph.override_overbite_underbite && morph.overbite_underbite_weight < -0.39F &&
        morph.overbite_underbite_weight > -0.41F);
}

void test_jaw_hero_morph_spec_parses() {
  const auto parsed = parse(
      {"--area", "test", "--player", "p.utc", "--hero-morph",
       "-|-|-|-|-2|-2|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|0.8|-0.6|0.4|0.7|0.5|-0.3|0.9|0.2|-0.5|0.1|-0.8"});
  CHECK(parsed.ok);
  const auto& m = parsed.options.hero_morph;
  CHECK(m.override_cheekbone_depth && m.cheekbone_depth_weight > 0.79F &&
        m.cheekbone_depth_weight < 0.81F);
  CHECK(m.override_cheekbone_width && m.cheekbone_width_weight < -0.59F &&
        m.cheekbone_width_weight > -0.61F);
  CHECK(m.override_cheek_shallow_full && m.cheek_shallow_full_weight > 0.39F &&
        m.cheek_shallow_full_weight < 0.41F);
  CHECK(m.override_cheekbone_height && m.cheekbone_height_weight > 0.69F &&
        m.cheekbone_height_weight < 0.71F);
  CHECK(m.override_cheek_width && m.cheek_width_weight > 0.49F &&
        m.cheek_width_weight < 0.51F);
  CHECK(m.override_brow_depth && m.brow_depth_weight < -0.29F &&
        m.brow_depth_weight > -0.31F);
  CHECK(m.override_brow_height && m.brow_height_weight > 0.89F &&
        m.brow_height_weight < 0.91F);
  CHECK(m.override_chin_height && m.chin_height_weight > 0.19F &&
        m.chin_height_weight < 0.21F);
  CHECK(m.override_chin_depth && m.chin_depth_weight < -0.49F &&
        m.chin_depth_weight > -0.51F);
  CHECK(m.override_chin_width && m.chin_width_weight > 0.09F &&
        m.chin_width_weight < 0.11F);
  CHECK(m.override_jaw_width && m.jaw_width_weight < -0.79F &&
        m.jaw_width_weight > -0.81F);
}

void test_neck_hero_morph_spec_parses() {
  const auto parsed = parse(
      {"--area", "test", "--player", "p.utc", "--hero-morph",
       "-|-|-|-|-2|-2|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|0.5|-0.3|0.7"});
  CHECK(parsed.ok);
  const auto& m = parsed.options.hero_morph;
  CHECK(m.override_ear_height && m.ear_height_weight > 0.49F && m.ear_height_weight < 0.51F);
  CHECK(m.override_ear_size && m.ear_size_weight < -0.29F && m.ear_size_weight > -0.31F);
  CHECK(m.override_neck_thickness && m.neck_thickness_weight > 0.69F &&
        m.neck_thickness_weight < 0.71F);
}

void test_hero_morph_spec_removes_beard_and_rejects_out_of_range() {
  const auto parsed = parse({"--area", "test", "--player", "p.utc",
                             "--hero-morph", "-|none|-|-|-1|0"});
  CHECK(parsed.ok);
  CHECK(parsed.options.hero_morph.override_beard);
  CHECK(parsed.options.hero_morph.beard_mesh.empty());
  CHECK(parsed.options.hero_morph.eyebrows == -1);
  CHECK(!parse({"--area", "test", "--player", "p.utc",
                "--hero-morph", "-|-|-|-|4|0"})
             .ok);
  CHECK(!parse({"--area", "test", "--player", "p.utc",
                "--hero-morph", "-|-|-|-|-2|16"})
             .ok);
}

}  // namespace

int main() {
  return dao::test::run("viewer-options", [] {
    test_default_hero_morph_spec_is_accepted();
    test_explicit_hero_morph_spec_parses();
    test_skin_hero_morph_spec_parses();
    test_eye_hero_morph_spec_parses();
    test_nose_hero_morph_spec_parses();
    test_mouth_hero_morph_spec_parses();
    test_jaw_hero_morph_spec_parses();
    test_neck_hero_morph_spec_parses();
    test_hero_morph_spec_removes_beard_and_rejects_out_of_range();
  });
}
