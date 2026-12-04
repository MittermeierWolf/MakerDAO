#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/world/material.hpp"

using dao::world::MaterialError;
using dao::world::parse_mao;

namespace {

using Bytes = std::vector<std::byte>;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

constexpr std::string_view kSample =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<MaterialObject Name=\"PLC_DwarfCrown\">\n"
    "\t<Material Name=\"Prop.mat\"></Material>\n"
    "\t<DefaultSemantic Name=\"Default\"></DefaultSemantic>\n"
    "\t<Texture Name=\"mml_tDiffuse\" ResName=\"pn_crown_01d.dds\"></Texture>\n"
    "\t<Texture Name=\"mml_tNormalMap\" ResName=\"pn_crown_01n.dds\"></Texture>\n"
    "\t<Float Name=\"mml_fSpecularReflectionMult\" value=\"0.50\"></Float>\n"
    "</MaterialObject>";

[[nodiscard]] Bytes bytes_of(std::string_view text) {
  return Bytes(reinterpret_cast<const std::byte*>(text.data()),
               reinterpret_cast<const std::byte*>(text.data() + text.size()));
}

void test_reads_material_object() {
  const auto material = parse_mao(bytes_of(kSample));
  CHECK(material.name == "PLC_DwarfCrown");
  CHECK(material.materials == std::vector<std::string>({"Prop.mat"}));
  CHECK(material.semantics == std::vector<std::string>({"Default"}));
  CHECK(material.textures.size() == 2);
  CHECK(material.textures[0].name == "mml_tDiffuse");
  CHECK(material.textures[0].resname == "pn_crown_01d.dds");
  CHECK(material.textures[1].name == "mml_tNormalMap");
  CHECK(material.params.size() == 1);
  CHECK(material.params[0].tag == "Float");
  CHECK(material.params[0].value == "0.50");
  const auto* diffuse = material.diffuse_resname();
  CHECK(diffuse != nullptr && *diffuse == "pn_crown_01d.dds");
  CHECK(material.texture("mml_tNormalMap") != nullptr);
  CHECK(material.texture("missing") == nullptr);
  CHECK(material.digest != 0);
}

void test_digest_is_deterministic() {
  CHECK(parse_mao(bytes_of(kSample)).digest == parse_mao(bytes_of(kSample)).digest);
}

void test_rejects_non_material() {
  const std::string_view payload = "<NotAMaterial Name='x'></NotAMaterial>";
  bool threw = false;
  try {
    (void)parse_mao(bytes_of(payload));
  } catch (const MaterialError&) {
    threw = true;
  }
  CHECK(threw);
}

void test_rejects_malformed_xml() {
  const std::string_view payload = "<MaterialObject Name='x'><unclosed></MaterialObject>";
  bool threw = false;
  try {
    (void)parse_mao(bytes_of(payload));
  } catch (const MaterialError&) {
    threw = true;
  }
  CHECK(threw);
}

}  // namespace

int main() {
  const std::pair<std::string_view, void (*)()> tests[] = {
      {"reads_material_object", test_reads_material_object},
      {"digest_is_deterministic", test_digest_is_deterministic},
      {"rejects_non_material", test_rejects_non_material},
      {"rejects_malformed_xml", test_rejects_malformed_xml},
  };
  int failures = 0;
  for (const auto& [name, function] : tests) {
    try {
      function();
      std::cout << "ok   " << name << '\n';
    } catch (const std::exception& error) {
      ++failures;
      std::cerr << "FAIL " << name << ": " << error.what() << '\n';
    }
  }
  if (failures != 0) {
    std::cerr << failures << " test(s) failed\n";
    return 1;
  }
  std::cout << "all " << std::size(tests) << " tests passed\n";
  return 0;
}
