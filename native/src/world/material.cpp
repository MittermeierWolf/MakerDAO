#include "dao/world/material.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "dao/hash/fnv1a.hpp"
#include "dao/xml/xml.hpp"

namespace dao::world {
namespace {

[[nodiscard]] std::string attr_of(const xml::Node& node, std::string_view name) {
  const auto* value = node.attribute(name);
  return value == nullptr ? std::string{} : *value;
}

[[nodiscard]] bool is_param_tag(std::string_view tag) {
  return tag == "Float" || tag == "Int" || tag == "Vector2f" || tag == "Vector3f" ||
         tag == "Vector4f" || tag == "Matrix4x4f" || tag == "Vector4fArray" || tag == "Bool";
}

[[nodiscard]] std::vector<std::byte> read_file(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw MaterialError("cannot open " + path.string());
  }
  input.seekg(0, std::ios::end);
  const auto size = input.tellg();
  if (size < 0) {
    throw MaterialError("cannot size " + path.string());
  }
  input.seekg(0, std::ios::beg);
  std::vector<std::byte> data(static_cast<std::size_t>(size));
  input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
  if (!input) {
    throw MaterialError("cannot read " + path.string());
  }
  return data;
}

}  // namespace

const std::string* Material::texture(std::string_view texture_name) const noexcept {
  for (const auto& texture : textures) {
    if (texture.name == texture_name) {
      return &texture.resname;
    }
  }
  return nullptr;
}

const std::string* Material::diffuse_resname() const noexcept { return texture("mml_tDiffuse"); }

Material parse_mao(std::span<const std::byte> data, std::string source) {
  // Strip a leading UTF-8 BOM, which ElementTree tolerates and a handful of
  // shipped material libraries (e.g. ``arial12.mao``) carry.
  constexpr std::array<std::byte, 3> kBom = {std::byte{0xEF}, std::byte{0xBB}, std::byte{0xBF}};
  if (data.size() >= 3 && std::equal(kBom.begin(), kBom.end(), data.begin())) {
    data = data.subspan(3);
  }
  std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
  xml::Node root;
  try {
    root = xml::parse(text);
  } catch (const xml::XmlError& error) {
    throw MaterialError(std::string("not a readable MAO payload: ") + error.what());
  }
  if (root.name != "MaterialObject") {
    throw MaterialError("not a MAO payload: root element is '" + root.name + "'");
  }

  Material material;
  material.name = attr_of(root, "Name");
  for (const auto& child : root.children) {
    if (child.name == "Material") {
      material.materials.push_back(attr_of(child, "Name"));
    } else if (child.name == "DefaultSemantic") {
      material.semantics.push_back(attr_of(child, "Name"));
    } else if (child.name == "Texture") {
      material.textures.push_back(
          MaterialTexture{attr_of(child, "Name"), attr_of(child, "ResName")});
    } else if (is_param_tag(child.name)) {
      material.params.push_back(
          MaterialParam{child.name, attr_of(child, "Name"), attr_of(child, "value")});
    }
  }

  hash::Fnv1a64 digest;
  digest.str(material.name);
  digest.u32(static_cast<std::uint32_t>(material.materials.size()));
  for (const auto& name : material.materials) {
    digest.str(name);
  }
  digest.u32(static_cast<std::uint32_t>(material.semantics.size()));
  for (const auto& name : material.semantics) {
    digest.str(name);
  }
  digest.u32(static_cast<std::uint32_t>(material.textures.size()));
  for (const auto& texture : material.textures) {
    digest.str(texture.name);
    digest.str(texture.resname);
  }
  digest.u32(static_cast<std::uint32_t>(material.params.size()));
  for (const auto& param : material.params) {
    digest.str(param.tag);
    digest.str(param.name);
    digest.str(param.value);
  }
  material.digest = digest.value();
  static_cast<void>(source);
  return material;
}

Material read_mao(const std::filesystem::path& path) {
  const auto data = read_file(path);
  return parse_mao(data, path.string());
}

}  // namespace dao::world
