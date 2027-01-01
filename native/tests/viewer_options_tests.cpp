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
    test_hero_morph_spec_removes_beard_and_rejects_out_of_range();
  });
}
