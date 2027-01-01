#include "dao/world/model.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/gff4/gff4.hpp"
#include "dao/hash/fnv1a.hpp"

namespace dao::world {
namespace {

constexpr std::uint32_t kName = 6000;     // top-level name and mshh group name
constexpr std::uint32_t kMeshName = 6005;
constexpr std::uint32_t kBoneCount = 6256;
constexpr std::uint32_t kFacialBlueprint = 6248;
constexpr std::uint32_t kMaterial = 6001;
constexpr std::uint32_t kSuffix = 6004;
constexpr std::uint32_t kSubmesh = 6006;  // sub-mesh name, matches a chunk name
constexpr std::uint32_t kBonePalette = 6255;
constexpr std::uint32_t kCastRuntimeShadow = 6176;
constexpr std::uint32_t kCastBakedShadow = 6177;
constexpr std::uint32_t kReceiveBakedShadow = 6301;
constexpr std::uint32_t kReceiveRuntimeShadow = 6304;
constexpr std::uint32_t kNodeBone = 6254;
constexpr std::uint32_t kNodeChildren = 6999;
constexpr std::uint32_t kTrslValue = 6047;
constexpr std::uint32_t kRotaValue = 6048;

[[nodiscard]] const gff4::Value4* value_of(const gff4::Struct4& structure,
                                           std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr || field->value.kind == gff4::ValueKind::none) {
    return nullptr;
  }
  return &field->value;
}

[[nodiscard]] std::string text_of(const gff4::Value4* value) {
  if (value == nullptr || value->kind != gff4::ValueKind::text) {
    return {};
  }
  std::string result = value->text;
  while (!result.empty() && result.back() == '\0') {
    result.pop_back();
  }
  return result;
}

[[nodiscard]] std::uint32_t require_u32(const gff4::Struct4& structure, std::uint32_t label,
                                        std::string_view context) {
  const auto* value = value_of(structure, label);
  if (value == nullptr || value->kind != gff4::ValueKind::integer) {
    throw ModelError(std::string(context) + " is missing integer field " + std::to_string(label));
  }
  return static_cast<std::uint32_t>(value->integer);
}

[[nodiscard]] std::string require_text(const gff4::Struct4& structure, std::uint32_t label,
                                       std::string_view context) {
  const auto* value = value_of(structure, label);
  if (value == nullptr || value->kind != gff4::ValueKind::text) {
    throw ModelError(std::string(context) + " is missing string field " + std::to_string(label));
  }
  return text_of(value);
}

void collect_mshh(const gff4::Value4& value, std::vector<const gff4::Struct4*>& out) {
  if (value.kind == gff4::ValueKind::struct_value && value.structure) {
    const auto& structure = *value.structure;
    if (structure.label_tag && *structure.label_tag == "mshh") {
      out.push_back(&structure);
    }
    for (const auto& field : structure.fields) {
      collect_mshh(field.value, out);
    }
  } else if (value.kind == gff4::ValueKind::list) {
    for (const auto& item : value.list) {
      collect_mshh(item, out);
    }
  }
}

[[nodiscard]] std::string optional_text(const gff4::Struct4& structure, std::uint32_t label) {
  return text_of(value_of(structure, label));
}

[[nodiscard]] std::int32_t integer_of(const gff4::Struct4& structure, std::uint32_t label,
                                      std::int32_t fallback) {
  const auto* value = value_of(structure, label);
  if (value == nullptr || value->kind != gff4::ValueKind::integer) {
    return fallback;
  }
  return static_cast<std::int32_t>(value->integer);
}

/// Find a direct child struct of a node's generic child list by label tag.
[[nodiscard]] const gff4::Struct4* child_struct(const gff4::Struct4& node, std::string_view tag) {
  const auto* children = value_of(node, kNodeChildren);
  if (children == nullptr || children->kind != gff4::ValueKind::struct_value ||
      !children->structure) {
    return nullptr;
  }
  for (const auto& field : children->structure->fields) {
    const auto& value = field.value;
    if (value.kind == gff4::ValueKind::struct_value && value.structure &&
        value.structure->label_tag && *value.structure->label_tag == tag) {
      return value.structure.get();
    }
  }
  return nullptr;
}

[[nodiscard]] std::array<float, 3> vector3_of(const gff4::Struct4& structure,
                                              std::uint32_t label) {
  const auto* value = value_of(structure, label);
  if (value == nullptr || value->kind != gff4::ValueKind::numbers || value->numbers.size() < 3) {
    return {};
  }
  return {static_cast<float>(value->numbers[0]), static_cast<float>(value->numbers[1]),
          static_cast<float>(value->numbers[2])};
}

[[nodiscard]] std::array<float, 4> vector4_of(const gff4::Struct4& structure,
                                              std::uint32_t label) {
  const auto* value = value_of(structure, label);
  if (value == nullptr || value->kind != gff4::ValueKind::numbers || value->numbers.size() < 4) {
    return {};
  }
  return {static_cast<float>(value->numbers[0]), static_cast<float>(value->numbers[1]),
          static_cast<float>(value->numbers[2]), static_cast<float>(value->numbers[3])};
}

void collect_nodes(const gff4::Value4& value, std::int32_t parent_index,
                   std::vector<SkeletonNode>& out) {
  if (value.kind == gff4::ValueKind::struct_value && value.structure) {
    const auto& structure = *value.structure;
    if (structure.label_tag && *structure.label_tag == "node") {
      SkeletonNode node;
      node.name = optional_text(structure, kName);
      node.bone_index = integer_of(structure, kNodeBone, -1);
      node.parent_index = parent_index;
      if (const auto* trsl = child_struct(structure, "trsl")) {
        node.translation = vector3_of(*trsl, kTrslValue);
      }
      if (const auto* rota = child_struct(structure, "rota")) {
        node.rotation = vector4_of(*rota, kRotaValue);
      }
      const std::int32_t index = static_cast<std::int32_t>(out.size());
      out.push_back(std::move(node));
      if (const auto* children = value_of(structure, kNodeChildren);
          children != nullptr && children->kind == gff4::ValueKind::struct_value &&
          children->structure) {
        for (const auto& field : children->structure->fields) {
          collect_nodes(field.value, index, out);
        }
      }
    } else {
      for (const auto& field : structure.fields) {
        collect_nodes(field.value, parent_index, out);
      }
    }
  } else if (value.kind == gff4::ValueKind::list) {
    for (const auto& item : value.list) {
      collect_nodes(item, parent_index, out);
    }
  }
}

[[nodiscard]] std::string lower(std::string_view text) {
  std::string result(text);
  std::transform(result.begin(), result.end(), result.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return result;
}

[[nodiscard]] float half_to_float(std::uint16_t half) {
  const std::uint32_t sign = (half >> 15) & 0x1;
  const std::uint32_t exponent = (half >> 10) & 0x1F;
  const std::uint32_t mantissa = half & 0x3FF;
  std::uint32_t bits = 0;
  if (exponent == 0) {
    if (mantissa == 0) {
      bits = sign << 31;
    } else {
      int exponent_value = -14;
      std::uint32_t normalized = mantissa;
      while ((normalized & 0x400) == 0) {
        normalized <<= 1;
        --exponent_value;
      }
      normalized &= 0x3FF;
      bits = (sign << 31) | (static_cast<std::uint32_t>(exponent_value + 127) << 23) |
             (normalized << 13);
    }
  } else if (exponent == 31) {
    bits = (sign << 31) | (0xFFu << 23) | (mantissa << 13);
  } else {
    bits = (sign << 31) | ((exponent - 15 + 127) << 23) | (mantissa << 13);
  }
  return std::bit_cast<float>(bits);
}

struct DecodedElement {
  std::array<float, 4> values{};
  std::uint8_t count = 0;
};

[[nodiscard]] std::uint16_t u16le_at(std::span<const std::byte> data, std::size_t offset) {
  std::uint16_t value = 0;
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}

[[nodiscard]] std::uint32_t u32le_at(std::span<const std::byte> data, std::size_t offset) {
  std::uint32_t value = 0;
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}

[[nodiscard]] float f32le_at(std::span<const std::byte> data, std::size_t offset) {
  float value = 0;
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}

[[nodiscard]] DecodedElement decode_element(std::span<const std::byte> vertex,
                                            const MeshVertexElement& element) {
  DecodedElement result;
  const std::size_t offset = element.offset;
  const std::uint16_t type = element.type;
  switch (type) {
    case 4: {  // D3DCOLOR packed 0xAARRGGBB stored little-endian as BGRA
      const std::uint32_t packed = u32le_at(vertex, offset);
      result.values = {static_cast<float>((packed >> 16) & 0xFF),
                       static_cast<float>((packed >> 8) & 0xFF),
                       static_cast<float>(packed & 0xFF),
                       static_cast<float>((packed >> 24) & 0xFF)};
      result.count = 4;
      break;
    }
    case 0:
    case 1:
    case 2:
    case 3: {  // float1/2/3/4
      result.count = element.components;
      for (std::uint8_t i = 0; i < result.count; ++i) {
        result.values[i] = f32le_at(vertex, offset + static_cast<std::size_t>(i) * 4);
      }
      break;
    }
    case 15:
    case 16: {  // float16_2 / float16_4
      result.count = element.components;
      for (std::uint8_t i = 0; i < result.count; ++i) {
        result.values[i] =
            half_to_float(u16le_at(vertex, offset + static_cast<std::size_t>(i) * 2));
      }
      break;
    }
    case 5:
    case 8: {  // ubyte4 / ubyte4n
      result.count = element.components;
      for (std::uint8_t i = 0; i < result.count; ++i) {
        const auto byte =
            std::to_integer<unsigned int>(vertex[offset + static_cast<std::size_t>(i)]);
        result.values[i] = element.normalized ? static_cast<float>(byte) / 255.0F
                                              : static_cast<float>(byte);
      }
      break;
    }
    case 6:
    case 7:
    case 9:
    case 10: {  // short2/4, short2n/4n
      result.count = element.components;
      for (std::uint8_t i = 0; i < result.count; ++i) {
        std::int16_t value = 0;
        std::memcpy(&value, vertex.data() + offset + static_cast<std::size_t>(i) * 2,
                    sizeof(value));
        result.values[i] = element.normalized ? static_cast<float>(value) / 32767.0F
                                              : static_cast<float>(value);
      }
      break;
    }
    case 11:
    case 12: {  // ushort2n/4n
      result.count = element.components;
      for (std::uint8_t i = 0; i < result.count; ++i) {
        const std::uint16_t value =
            u16le_at(vertex, offset + static_cast<std::size_t>(i) * 2);
        result.values[i] = static_cast<float>(value) / 65535.0F;
      }
      break;
    }
    case 13: {  // udec3: three 10-bit unsigned
      const std::uint32_t packed = u32le_at(vertex, offset);
      result.values = {static_cast<float>(packed & 0x3FF),
                       static_cast<float>((packed >> 10) & 0x3FF),
                       static_cast<float>((packed >> 20) & 0x3FF), 0.0F};
      result.count = 3;
      break;
    }
    case 14: {  // dec3n: three 10-bit signed normalized
      const std::uint32_t packed = u32le_at(vertex, offset);
      std::array<std::int32_t, 3> signed_values = {
          static_cast<std::int32_t>(packed & 0x3FF),
          static_cast<std::int32_t>((packed >> 10) & 0x3FF),
          static_cast<std::int32_t>((packed >> 20) & 0x3FF)};
      for (std::size_t i = 0; i < 3; ++i) {
        result.values[i] = signed_values[i] >= 512
                               ? static_cast<float>(signed_values[i] - 1024) / 511.0F
                               : static_cast<float>(signed_values[i]) / 511.0F;
      }
      result.count = 3;
      break;
    }
    default:
      throw ModelError("unsupported vertex declaration type " + std::to_string(type));
  }
  return result;
}

[[nodiscard]] float component(const DecodedElement& element, std::size_t index) {
  return index < element.count ? element.values[index] : 0.0F;
}

[[nodiscard]] RenderSubmesh assemble_chunk(const MeshChunk& chunk, std::string material) {
  std::optional<std::size_t> position_index;
  std::optional<std::size_t> normal_index;
  std::optional<std::size_t> texcoord_index;
  std::optional<std::size_t> lightmap_index;
  std::size_t texcoord_ordinal = 0;
  for (std::size_t index = 0; index < chunk.declaration.size(); ++index) {
    const auto& element = chunk.declaration[index];
    if (element.usage == 0 && !position_index) {
      position_index = index;
    } else if (element.usage == 3 && !normal_index) {
      normal_index = index;
    } else if (element.usage == 5) {
      if (texcoord_ordinal == 0) {
        texcoord_index = index;
      } else if (texcoord_ordinal == 1) {
        lightmap_index = index;
      }
      ++texcoord_ordinal;
    }
  }

  RenderSubmesh submesh;
  submesh.name = chunk.name;
  submesh.material = std::move(material);
  submesh.vertices.reserve(chunk.vertex_count);
  for (std::uint32_t vertex_index = 0; vertex_index < chunk.vertex_count; ++vertex_index) {
    const std::span<const std::byte> vertex(
        chunk.vertices.data() + static_cast<std::size_t>(vertex_index) * chunk.vertex_stride,
        chunk.vertex_stride);
    RenderVertex render_vertex;
    if (position_index) {
      const auto position = decode_element(vertex, chunk.declaration[*position_index]);
      render_vertex.px = component(position, 0);
      render_vertex.py = component(position, 1);
      render_vertex.pz = component(position, 2);
    }
    if (normal_index) {
      const auto normal = decode_element(vertex, chunk.declaration[*normal_index]);
      render_vertex.nx = component(normal, 0);
      render_vertex.ny = component(normal, 1);
      render_vertex.nz = component(normal, 2);
    }
    if (texcoord_index) {
      const auto texcoord = decode_element(vertex, chunk.declaration[*texcoord_index]);
      render_vertex.u = component(texcoord, 0);
      render_vertex.v = component(texcoord, 1);
    }
    if (lightmap_index) {
      const auto texcoord = decode_element(vertex, chunk.declaration[*lightmap_index]);
      render_vertex.u2 = component(texcoord, 0);
      render_vertex.v2 = component(texcoord, 1);
    }
    submesh.vertices.push_back(render_vertex);
  }
  submesh.indices = chunk.decode_indices();
  return submesh;
}

[[nodiscard]] std::vector<std::byte> read_file(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw ModelError("cannot open " + path.string());
  }
  input.seekg(0, std::ios::end);
  const auto size = input.tellg();
  if (size < 0) {
    throw ModelError("cannot size " + path.string());
  }
  input.seekg(0, std::ios::beg);
  std::vector<std::byte> data(static_cast<std::size_t>(size));
  input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
  if (!input) {
    throw ModelError("cannot read " + path.string());
  }
  return data;
}

}  // namespace

const ModelSubmesh* ModelHierarchy::submesh_for(std::string_view chunk_name) const noexcept {
  const std::string wanted = lower(chunk_name);
  for (const auto& submesh : submeshes) {
    if (lower(submesh.name) == wanted) {
      return &submesh;
    }
  }
  return nullptr;
}

const std::string* ModelHierarchy::material_for(std::string_view chunk_name) const noexcept {
  const auto* submesh = submesh_for(chunk_name);
  return submesh == nullptr ? nullptr : &submesh->material;
}

const std::vector<std::uint32_t>* ModelHierarchy::palette_for(
    std::string_view chunk_name) const noexcept {
  const auto* submesh = submesh_for(chunk_name);
  return submesh == nullptr ? nullptr : &submesh->bone_palette;
}

ModelHierarchy parse_mmh(std::span<const std::byte> data, std::string source) {
  gff4::GFF4File document;
  try {
    document = gff4::parse_gff4(data, std::move(source), 1'000'000);
  } catch (const gff4::GFF4Error& error) {
    throw ModelError(std::string("not a readable MMH payload: ") + error.what());
  }
  const auto file_type = [&document] {
    std::string result = document.header.file_type;
    while (!result.empty() && result.back() == ' ') {
      result.pop_back();
    }
    return result;
  }();
  if (file_type != "MMH") {
    throw ModelError("not an MMH payload: '" + document.header.file_type + "'");
  }
  if (document.header.type_version != "V0.1") {
    throw ModelError("unsupported MMH version: '" + document.header.type_version + "'");
  }
  if (!document.top_level) {
    throw ModelError("model hierarchy has no top-level struct");
  }
  const auto& top = *document.top_level;

  ModelHierarchy hierarchy;
  hierarchy.name = require_text(top, kName, "model");
  hierarchy.mesh_name = require_text(top, kMeshName, "model");
  hierarchy.bone_count = require_u32(top, kBoneCount, "model");
  hierarchy.facial_blueprint = optional_text(top, kFacialBlueprint);

  std::vector<const gff4::Struct4*> mshh_nodes;
  for (const auto& field : top.fields) {
    collect_mshh(field.value, mshh_nodes);
  }
  for (const auto* node : mshh_nodes) {
    ModelSubmesh submesh;
    submesh.name = optional_text(*node, kSubmesh);
    submesh.group = optional_text(*node, kName);
    submesh.material = optional_text(*node, kMaterial);
    submesh.suffix = optional_text(*node, kSuffix);
    submesh.cast_runtime_shadow = integer_of(*node, kCastRuntimeShadow, 0) != 0;
    submesh.cast_baked_shadow = integer_of(*node, kCastBakedShadow, 0) != 0;
    submesh.receive_runtime_shadow = integer_of(*node, kReceiveRuntimeShadow, 0) != 0;
    submesh.receive_baked_shadow = integer_of(*node, kReceiveBakedShadow, 0) != 0;
    if (const auto* trsl = child_struct(*node, "trsl")) {
      const auto value = vector4_of(*trsl, kTrslValue);
      submesh.translation = {value[0], value[1], value[2]};
    }
    if (const auto* rota = child_struct(*node, "rota")) {
      submesh.rotation = vector4_of(*rota, kRotaValue);
    }
    if (const auto* palette = value_of(*node, kBonePalette);
        palette != nullptr && palette->kind == gff4::ValueKind::list) {
      submesh.bone_palette.reserve(palette->list.size());
      for (const auto& item : palette->list) {
        submesh.bone_palette.push_back(static_cast<std::uint32_t>(item.integer));
      }
    }
    hierarchy.submeshes.push_back(std::move(submesh));
  }

  hash::Fnv1a64 digest;
  digest.str(hierarchy.name);
  digest.str(hierarchy.mesh_name);
  digest.u32(hierarchy.bone_count);
  digest.u32(static_cast<std::uint32_t>(hierarchy.submeshes.size()));
  for (const auto& submesh : hierarchy.submeshes) {
    digest.str(submesh.name);
    digest.str(submesh.group);
    digest.str(submesh.material);
    digest.str(submesh.suffix);
    digest.u32(static_cast<std::uint32_t>(submesh.bone_palette.size()));
    for (const auto bone : submesh.bone_palette) {
      digest.u32(bone);
    }
    digest.u32((submesh.cast_runtime_shadow ? 1U : 0U) |
               (submesh.cast_baked_shadow ? 2U : 0U) |
               (submesh.receive_runtime_shadow ? 4U : 0U) |
               (submesh.receive_baked_shadow ? 8U : 0U));
  }
  hierarchy.digest = digest.value();
  return hierarchy;
}

ModelHierarchy read_mmh(const std::filesystem::path& path) {
  const auto data = read_file(path);
  return parse_mmh(data, path.string());
}

Skeleton parse_skeleton(std::span<const std::byte> data, std::string source) {
  gff4::GFF4File document;
  try {
    document = gff4::parse_gff4(data, std::move(source), 1'000'000);
  } catch (const gff4::GFF4Error& error) {
    throw ModelError(std::string("not a readable MMH payload: ") + error.what());
  }
  const auto file_type = [&document] {
    std::string result = document.header.file_type;
    while (!result.empty() && result.back() == ' ') {
      result.pop_back();
    }
    return result;
  }();
  if (file_type != "MMH") {
    throw ModelError("not an MMH payload: '" + document.header.file_type + "'");
  }
  if (document.header.type_version != "V0.1") {
    throw ModelError("unsupported MMH version: '" + document.header.type_version + "'");
  }
  if (!document.top_level) {
    throw ModelError("model hierarchy has no top-level struct");
  }

  Skeleton skeleton;
  skeleton.bone_count = require_u32(*document.top_level, kBoneCount, "model");
  gff4::Value4 top_value;
  top_value.kind = gff4::ValueKind::struct_value;
  top_value.structure = document.top_level;
  collect_nodes(top_value, -1, skeleton.nodes);

  hash::Fnv1a64 digest;
  digest.u32(skeleton.bone_count);
  digest.u32(static_cast<std::uint32_t>(skeleton.nodes.size()));
  for (const auto& node : skeleton.nodes) {
    digest.str(node.name);
    digest.u32(std::bit_cast<std::uint32_t>(node.bone_index));
    digest.u32(std::bit_cast<std::uint32_t>(node.parent_index));
    for (const float value : node.translation) {
      digest.u32(std::bit_cast<std::uint32_t>(value));
    }
    for (const float value : node.rotation) {
      digest.u32(std::bit_cast<std::uint32_t>(value));
    }
  }
  skeleton.digest = digest.value();
  return skeleton;
}

Skeleton read_skeleton(const std::filesystem::path& path) {
  const auto data = read_file(path);
  return parse_skeleton(data, path.string());
}

std::size_t RenderModel::vertex_count() const noexcept {
  std::size_t count = 0;
  for (const auto& submesh : submeshes) {
    count += submesh.vertices.size();
  }
  return count;
}

std::size_t RenderModel::triangle_count() const noexcept {
  std::size_t count = 0;
  for (const auto& submesh : submeshes) {
    count += submesh.indices.size();
  }
  return count / 3;
}

RenderModel build_render_model(const Mesh& mesh, const ModelHierarchy& hierarchy) {
  RenderModel model;
  model.name = mesh.name;
  model.mesh_name = hierarchy.mesh_name;
  model.submeshes.reserve(mesh.chunks.size());
  for (const auto& chunk : mesh.chunks) {
    const auto* source = hierarchy.submesh_for(chunk.name);
    auto submesh = assemble_chunk(chunk, source == nullptr ? std::string{} : source->material);
    if (source != nullptr) {
      submesh.cast_runtime_shadow = source->cast_runtime_shadow;
      submesh.cast_baked_shadow = source->cast_baked_shadow;
      submesh.receive_runtime_shadow = source->receive_runtime_shadow;
      submesh.receive_baked_shadow = source->receive_baked_shadow;
    }
    model.submeshes.push_back(std::move(submesh));
  }

  hash::Fnv1a64 digest;
  digest.str(model.name);
  digest.str(model.mesh_name);
  digest.u32(static_cast<std::uint32_t>(model.submeshes.size()));
  for (const auto& submesh : model.submeshes) {
    digest.str(submesh.name);
    digest.str(submesh.material);
    digest.u32((submesh.cast_runtime_shadow ? 1U : 0U) |
               (submesh.cast_baked_shadow ? 2U : 0U) |
               (submesh.receive_runtime_shadow ? 4U : 0U) |
               (submesh.receive_baked_shadow ? 8U : 0U));
    digest.u32(static_cast<std::uint32_t>(submesh.vertices.size()));
    for (const auto& vertex : submesh.vertices) {
      const float values[10] = {vertex.px, vertex.py, vertex.pz, vertex.nx, vertex.ny,
                                vertex.nz, vertex.u,  vertex.v,  vertex.u2, vertex.v2};
      for (const float value : values) {
        digest.u32(std::bit_cast<std::uint32_t>(value));
      }
    }
    digest.u32(static_cast<std::uint32_t>(submesh.indices.size()));
    for (const auto index : submesh.indices) {
      digest.u32(index);
    }
  }
  model.digest = digest.value();
  return model;
}

RenderModel read_render_model(std::span<const std::byte> mmh_data,
                              std::span<const std::byte> msh_data) {
  const auto hierarchy = parse_mmh(mmh_data);
  const auto mesh = parse_msh(msh_data);
  return build_render_model(mesh, hierarchy);
}

std::size_t SkinData::vertex_count() const noexcept {
  std::size_t count = 0;
  for (const auto& chunk : chunks) {
    count += chunk.vertices.size();
  }
  return count;
}

SkinData read_skin_data(const Mesh& mesh) {
  SkinData skin;
  skin.chunks.reserve(mesh.chunks.size());
  for (const auto& chunk : mesh.chunks) {
    std::optional<std::size_t> weight_index;
    std::optional<std::size_t> index_index;
    for (std::size_t index = 0; index < chunk.declaration.size(); ++index) {
      const auto& element = chunk.declaration[index];
      if (element.usage == 1 && !weight_index) {
        weight_index = index;
      } else if (element.usage == 2 && !index_index) {
        index_index = index;
      }
    }

    SkinChunk skin_chunk;
    skin_chunk.name = chunk.name;
    skin_chunk.vertices.reserve(chunk.vertex_count);
    for (std::uint32_t vertex_index = 0; vertex_index < chunk.vertex_count; ++vertex_index) {
      const std::span<const std::byte> vertex(
          chunk.vertices.data() + static_cast<std::size_t>(vertex_index) * chunk.vertex_stride,
          chunk.vertex_stride);
      SkinVertex skin_vertex;
      if (weight_index) {
        const auto weights = decode_element(vertex, chunk.declaration[*weight_index]);
        skin_vertex.weights = {weights.values[0], weights.values[1], weights.values[2],
                               weights.values[3]};
      }
      if (index_index) {
        const auto indices = decode_element(vertex, chunk.declaration[*index_index]);
        skin_vertex.indices = {static_cast<std::int32_t>(indices.values[0]),
                               static_cast<std::int32_t>(indices.values[1]),
                               static_cast<std::int32_t>(indices.values[2]),
                               static_cast<std::int32_t>(indices.values[3])};
      }
      skin_chunk.vertices.push_back(skin_vertex);
    }
    skin.chunks.push_back(std::move(skin_chunk));
  }

  hash::Fnv1a64 digest;
  digest.u32(static_cast<std::uint32_t>(skin.chunks.size()));
  for (const auto& chunk : skin.chunks) {
    digest.str(chunk.name);
    digest.u32(static_cast<std::uint32_t>(chunk.vertices.size()));
    for (const auto& vertex : chunk.vertices) {
      for (const float weight : vertex.weights) {
        digest.u32(std::bit_cast<std::uint32_t>(weight));
      }
      for (const auto index : vertex.indices) {
        digest.u32(std::bit_cast<std::uint32_t>(index));
      }
    }
  }
  skin.digest = digest.value();
  return skin;
}

}  // namespace dao::world
