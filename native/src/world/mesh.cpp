#include "dao/world/mesh.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/gff4/gff4.hpp"

namespace dao::world {
namespace {

constexpr std::uint32_t kMeshName = 2;
constexpr std::uint32_t kMeshChunks = 8021;
constexpr std::uint32_t kMeshVertexData = 8022;
constexpr std::uint32_t kMeshIndexData = 8023;
constexpr std::uint32_t kMeshFlags = 8032;
constexpr std::uint32_t kMeshFlagByte = 8033;

constexpr std::uint32_t kChunkName = 2;
constexpr std::uint32_t kChunkVertexStride = 8000;
constexpr std::uint32_t kChunkVertexCount = 8001;
constexpr std::uint32_t kChunkIndexCount = 8002;
constexpr std::uint32_t kChunkVertexOffset = 8006;
constexpr std::uint32_t kChunkVertexCountAlt = 8008;
constexpr std::uint32_t kChunkIndexStart = 8009;
constexpr std::uint32_t kChunkBounds = 8020;
constexpr std::uint32_t kChunkDeclaration = 8025;
constexpr std::uint32_t kChunkIndexWidth = 8034;

constexpr std::uint32_t kBoundsMinimum = 8017;
constexpr std::uint32_t kBoundsMaximum = 8018;
constexpr std::uint32_t kBoundsSphere = 8019;

constexpr std::uint32_t kDeclStream = 8026;
constexpr std::uint32_t kDeclOffset = 8027;
constexpr std::uint32_t kDeclType = 8028;
constexpr std::uint32_t kDeclUsage = 8029;
constexpr std::uint32_t kDeclMethod = 8030;
constexpr std::uint32_t kDeclUsageIndex = 8031;

constexpr std::uint32_t kNoOffset = 0xFFFFFFFFU;

struct DeclDescriptor {
  std::string_view name;
  std::uint8_t components;
  std::uint8_t storage;
  bool normalized;
};

[[nodiscard]] std::optional<DeclDescriptor> declaration_type(std::uint16_t type) {
  switch (type) {
    case 0: return DeclDescriptor{"float1", 1, 4, false};
    case 1: return DeclDescriptor{"float2", 2, 8, false};
    case 2: return DeclDescriptor{"float3", 3, 12, false};
    case 3: return DeclDescriptor{"float4", 4, 16, false};
    case 4: return DeclDescriptor{"d3dcolor", 4, 4, false};
    case 5: return DeclDescriptor{"ubyte4", 4, 4, false};
    case 6: return DeclDescriptor{"short2", 2, 4, false};
    case 7: return DeclDescriptor{"short4", 4, 8, false};
    case 8: return DeclDescriptor{"ubyte4n", 4, 4, true};
    case 9: return DeclDescriptor{"short2n", 2, 4, true};
    case 10: return DeclDescriptor{"short4n", 4, 8, true};
    case 11: return DeclDescriptor{"ushort2n", 2, 4, true};
    case 12: return DeclDescriptor{"ushort4n", 4, 8, true};
    case 13: return DeclDescriptor{"udec3", 3, 4, false};
    case 14: return DeclDescriptor{"dec3n", 3, 4, true};
    case 15: return DeclDescriptor{"float16_2", 2, 4, false};
    case 16: return DeclDescriptor{"float16_4", 4, 8, false};
    default: return std::nullopt;
  }
}

[[nodiscard]] std::string_view declaration_usage(std::uint32_t usage) {
  switch (usage) {
    case 0: return "position";
    case 1: return "blend_weight";
    case 2: return "blend_indices";
    case 3: return "normal";
    case 4: return "point_size";
    case 5: return "texcoord";
    case 6: return "tangent";
    case 7: return "binormal";
    case 8: return "tessfactor";
    case 9: return "position_transformed";
    case 10: return "color";
    case 11: return "fog";
    case 12: return "depth";
    case 13: return "sample";
    default: return {};
  }
}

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
    throw MeshError(std::string(context) + " is missing integer field " +
                    std::to_string(label));
  }
  return static_cast<std::uint32_t>(value->integer);
}

[[nodiscard]] std::array<float, 4> require_vector4(const gff4::Struct4& structure,
                                                   std::uint32_t label,
                                                   std::string_view context) {
  const auto* value = value_of(structure, label);
  if (value == nullptr || value->kind != gff4::ValueKind::numbers ||
      value->numbers.size() != 4) {
    throw MeshError(std::string(context) + " is missing vector4 field " +
                    std::to_string(label));
  }
  return {static_cast<float>(value->numbers[0]), static_cast<float>(value->numbers[1]),
          static_cast<float>(value->numbers[2]), static_cast<float>(value->numbers[3])};
}

[[nodiscard]] std::vector<MeshVertexElement> decode_declaration(
    const gff4::Struct4& chunk, std::string_view context) {
  const auto* raw = value_of(chunk, kChunkDeclaration);
  if (raw == nullptr || raw->kind != gff4::ValueKind::list) {
    throw MeshError(std::string(context) + " has no vertex declaration");
  }
  std::vector<MeshVertexElement> elements;
  for (const auto& item : raw->list) {
    if (item.kind != gff4::ValueKind::struct_value || !item.structure) {
      throw MeshError(std::string(context) + " has a non-struct declaration entry");
    }
    const auto& entry = *item.structure;
    const auto type = require_u32(entry, kDeclType, context);
    if (type == kNoOffset) {
      continue;
    }
    const auto descriptor = declaration_type(static_cast<std::uint16_t>(type));
    if (!descriptor) {
      throw MeshError(std::string(context) + " uses unsupported declaration type " +
                      std::to_string(type));
    }
    const auto usage = require_u32(entry, kDeclUsage, context);
    MeshVertexElement element;
    element.usage = usage;
    element.usage_name = std::string(declaration_usage(usage));
    if (element.usage_name.empty()) {
      element.usage_name = "usage_" + std::to_string(usage);
    }
    element.type = static_cast<std::uint16_t>(type);
    element.type_name = std::string(descriptor->name);
    element.offset = require_u32(entry, kDeclOffset, context);
    element.stream = require_u32(entry, kDeclStream, context);
    element.method = require_u32(entry, kDeclMethod, context);
    element.usage_index = require_u32(entry, kDeclUsageIndex, context);
    element.components = descriptor->components;
    element.storage = descriptor->storage;
    element.normalized = descriptor->normalized;
    elements.push_back(std::move(element));
  }
  if (elements.empty()) {
    throw MeshError(std::string(context) + " has an empty vertex declaration");
  }
  return elements;
}

[[nodiscard]] std::optional<MeshBounds> decode_bounds(const gff4::Struct4& chunk,
                                                      std::string_view context) {
  const auto* raw = value_of(chunk, kChunkBounds);
  if (raw == nullptr || raw->kind != gff4::ValueKind::struct_value || !raw->structure) {
    return std::nullopt;
  }
  const auto minimum = require_vector4(*raw->structure, kBoundsMinimum, context);
  const auto maximum = require_vector4(*raw->structure, kBoundsMaximum, context);
  const auto sphere = require_vector4(*raw->structure, kBoundsSphere, context);
  MeshBounds bounds;
  bounds.minimum = {minimum[0], minimum[1], minimum[2]};
  bounds.maximum = {maximum[0], maximum[1], maximum[2]};
  bounds.sphere_center = {sphere[0], sphere[1], sphere[2]};
  bounds.sphere_radius = sphere[3];
  return bounds;
}

[[nodiscard]] std::vector<std::byte> copy_raw_list(std::span<const std::byte> data,
                                                   const gff4::RawList& raw,
                                                   std::string_view context) {
  if (raw.element_size != 1) {
    throw MeshError(std::string(context) + " is not a byte list");
  }
  const auto count = static_cast<std::size_t>(raw.count);
  if (raw.offset > data.size() || count > data.size() - raw.offset) {
    throw MeshError(std::string(context) + " exceeds the payload");
  }
  return std::vector<std::byte>(data.begin() + static_cast<std::ptrdiff_t>(raw.offset),
                                data.begin() +
                                    static_cast<std::ptrdiff_t>(raw.offset + count));
}

void append_u8(std::vector<std::byte>& out, std::uint8_t value) {
  out.push_back(static_cast<std::byte>(value));
}

void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) {
    out.push_back(static_cast<std::byte>((value >> shift) & 0xFFU));
  }
}

void append_f32(std::vector<std::byte>& out, float value) {
  std::uint32_t bits = 0;
  static_assert(sizeof(bits) == sizeof(value));
  std::memcpy(&bits, &value, sizeof(bits));
  append_u32(out, bits);
}

void append_bytes(std::vector<std::byte>& out, std::span<const std::byte> bytes) {
  out.insert(out.end(), bytes.begin(), bytes.end());
}

void append_text(std::vector<std::byte>& out, std::string_view text) {
  append_u32(out, static_cast<std::uint32_t>(text.size()));
  append_bytes(out, std::span<const std::byte>(
                        reinterpret_cast<const std::byte*>(text.data()), text.size()));
}

[[nodiscard]] std::uint64_t fnv1a64(std::span<const std::byte> data) {
  std::uint64_t digest = 0xCBF29CE484222325ULL;
  for (const auto byte : data) {
    digest ^= static_cast<std::uint8_t>(byte);
    digest *= 0x100000001B3ULL;
  }
  return digest;
}

[[nodiscard]] std::uint64_t compute_digest(const Mesh& mesh) {
  std::vector<std::byte> stream;
  append_text(stream, mesh.name);
  append_u32(stream, mesh.flags);
  append_u8(stream, mesh.flag_byte);
  append_u32(stream, static_cast<std::uint32_t>(mesh.chunks.size()));
  for (const auto& chunk : mesh.chunks) {
    append_text(stream, chunk.name);
    append_u32(stream, chunk.vertex_stride);
    append_u32(stream, chunk.vertex_count);
    append_u32(stream, chunk.index_count);
    append_u32(stream, chunk.vertex_offset);
    append_u32(stream, chunk.index_start);
    append_u32(stream, chunk.index_width);
    append_u32(stream, static_cast<std::uint32_t>(chunk.declaration.size()));
    for (const auto& element : chunk.declaration) {
      append_u32(stream, element.usage);
      append_u32(stream, element.type);
      append_u32(stream, element.offset);
      append_u32(stream, element.stream);
      append_u32(stream, element.method);
      append_u32(stream, element.usage_index);
      append_u32(stream, element.components);
    }
    if (!chunk.bounds) {
      append_u8(stream, 0);
    } else {
      append_u8(stream, 1);
      for (const auto value : chunk.bounds->minimum) {
        append_f32(stream, value);
      }
      for (const auto value : chunk.bounds->maximum) {
        append_f32(stream, value);
      }
      for (const auto value : chunk.bounds->sphere_center) {
        append_f32(stream, value);
      }
      append_f32(stream, chunk.bounds->sphere_radius);
    }
    append_u32(stream, static_cast<std::uint32_t>(chunk.vertices.size()));
    append_bytes(stream, chunk.vertices);
    append_u32(stream, static_cast<std::uint32_t>(chunk.indices.size()));
    append_bytes(stream, chunk.indices);
  }
  return fnv1a64(stream);
}

[[nodiscard]] std::string trim(std::string_view text) {
  std::size_t begin = 0;
  while (begin < text.size() && (text[begin] == ' ' || text[begin] == '\0')) {
    ++begin;
  }
  std::size_t end = text.size();
  while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\0')) {
    --end;
  }
  return std::string(text.substr(begin, end - begin));
}

[[nodiscard]] std::vector<std::byte> read_file(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw MeshError("cannot open " + path.string());
  }
  input.seekg(0, std::ios::end);
  const auto size = input.tellg();
  if (size < 0) {
    throw MeshError("cannot size " + path.string());
  }
  input.seekg(0, std::ios::beg);
  std::vector<std::byte> data(static_cast<std::size_t>(size));
  input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
  if (!input) {
    throw MeshError("cannot read " + path.string());
  }
  return data;
}

}  // namespace

std::vector<std::uint32_t> MeshChunk::decode_indices() const {
  const std::size_t width = index_width == 1 ? 2 : 4;
  if (indices.size() != width * index_count) {
    throw MeshError("chunk " + name + " index buffer has " + std::to_string(indices.size()) +
                    " bytes, expected " + std::to_string(width * index_count));
  }
  std::vector<std::uint32_t> result(index_count);
  for (std::uint32_t index = 0; index < index_count; ++index) {
    const auto* bytes = indices.data() + static_cast<std::size_t>(index) * width;
    std::uint32_t value = 0;
    std::memcpy(&value, bytes, width);
    result[index] = value;
  }
  return result;
}

Mesh parse_msh(std::span<const std::byte> data, std::string source) {
  gff4::GFF4File document;
  try {
    const gff4::LabelSet skip = {kMeshVertexData, kMeshIndexData};
    document = gff4::parse_gff4_selected(data, nullptr, skip, std::move(source), 10'000'000);
  } catch (const gff4::GFF4Error& error) {
    throw MeshError(std::string("not a readable MESH payload: ") + error.what());
  }

  if (trim(document.header.file_type) != "MESH") {
    throw MeshError("not a MESH payload: " + document.header.file_type);
  }
  if (trim(document.header.type_version) != "V0.1") {
    throw MeshError("unsupported MESH version: " + document.header.type_version);
  }
  if (!document.top_level) {
    throw MeshError("mesh has no top-level struct");
  }
  const auto& top = *document.top_level;

  Mesh mesh;
  mesh.name = text_of(value_of(top, kMeshName));
  if (const auto* flags = value_of(top, kMeshFlags);
      flags != nullptr && flags->kind == gff4::ValueKind::integer) {
    mesh.flags = static_cast<std::uint32_t>(flags->integer);
  }
  if (const auto* flag_byte = value_of(top, kMeshFlagByte);
      flag_byte != nullptr && flag_byte->kind == gff4::ValueKind::integer) {
    mesh.flag_byte = static_cast<std::uint8_t>(flag_byte->integer);
  }

  const auto vertex_list = gff4::locate_list(data, document, top, kMeshVertexData);
  const auto index_list = gff4::locate_list(data, document, top, kMeshIndexData);
  const auto vertex_data =
      vertex_list ? copy_raw_list(data, *vertex_list, "vertex buffer") : std::vector<std::byte>{};
  const auto index_data =
      index_list ? copy_raw_list(data, *index_list, "index buffer") : std::vector<std::byte>{};
  mesh.vertex_data_size = vertex_data.size();
  mesh.index_data_size = index_data.size();

  const auto* raw_chunks = value_of(top, kMeshChunks);
  if (raw_chunks == nullptr || raw_chunks->kind != gff4::ValueKind::list) {
    throw MeshError("mesh has no chunk list");
  }
  mesh.chunks.reserve(raw_chunks->list.size());
  for (std::size_t index = 0; index < raw_chunks->list.size(); ++index) {
    const auto& item = raw_chunks->list[index];
    if (item.kind != gff4::ValueKind::struct_value || !item.structure) {
      throw MeshError("mesh chunk " + std::to_string(index) + " is not a struct");
    }
    const auto& raw = *item.structure;
    const std::string context = "mesh chunk " + std::to_string(index);
    MeshChunk chunk;
    chunk.name = text_of(value_of(raw, kChunkName));
    chunk.vertex_stride = require_u32(raw, kChunkVertexStride, context);
    chunk.vertex_count = require_u32(raw, kChunkVertexCount, context);
    chunk.index_count = require_u32(raw, kChunkIndexCount, context);
    chunk.vertex_offset = require_u32(raw, kChunkVertexOffset, context);
    chunk.index_start = require_u32(raw, kChunkIndexStart, context);
    chunk.vertex_count_alt = require_u32(raw, kChunkVertexCountAlt, context);
    chunk.index_width = require_u32(raw, kChunkIndexWidth, context);
    chunk.declaration = decode_declaration(raw, context);
    chunk.bounds = decode_bounds(raw, context);

    if (chunk.vertex_stride == 0) {
      throw MeshError(context + " has a non-positive vertex stride");
    }
    if (chunk.index_width != 1 && chunk.index_width != 2) {
      throw MeshError(context + " has an unsupported index width " +
                      std::to_string(chunk.index_width));
    }
    const std::size_t required_vertex =
        static_cast<std::size_t>(chunk.vertex_offset) +
        static_cast<std::size_t>(chunk.vertex_stride) * chunk.vertex_count;
    if (required_vertex > vertex_data.size()) {
      throw MeshError(context + " needs " + std::to_string(required_vertex) +
                      " vertex bytes but the buffer has " +
                      std::to_string(vertex_data.size()));
    }
    const std::size_t width = chunk.index_width == 1 ? 2 : 4;
    const std::size_t required_index =
        (static_cast<std::size_t>(chunk.index_start) + chunk.index_count) * width;
    if (required_index > index_data.size()) {
      throw MeshError(context + " needs " + std::to_string(required_index) +
                      " index bytes but the buffer has " + std::to_string(index_data.size()));
    }
    chunk.vertices.assign(
        vertex_data.begin() + static_cast<std::ptrdiff_t>(chunk.vertex_offset),
        vertex_data.begin() + static_cast<std::ptrdiff_t>(required_vertex));
    const std::size_t index_begin = static_cast<std::size_t>(chunk.index_start) * width;
    chunk.indices.assign(index_data.begin() + static_cast<std::ptrdiff_t>(index_begin),
                         index_data.begin() + static_cast<std::ptrdiff_t>(required_index));
    mesh.chunks.push_back(std::move(chunk));
  }

  mesh.digest = compute_digest(mesh);
  return mesh;
}

Mesh read_msh(const std::filesystem::path& path) {
  const auto data = read_file(path);
  return parse_msh(data, path.string());
}

}  // namespace dao::world
