#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/world/mesh.hpp"
#include "dao/world/model.hpp"

using dao::world::Mesh;
using dao::world::MeshChunk;
using dao::world::MeshVertexElement;
using dao::world::ModelError;
using dao::world::ModelHierarchy;
using dao::world::ModelSubmesh;
using dao::world::build_render_model;
using dao::world::parse_mmh;
using dao::world::parse_skeleton;
using dao::world::read_skin_data;

namespace {

using Bytes = std::vector<std::byte>;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

void set_u32(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void set_u16(Bytes& data, std::size_t offset, std::uint16_t value) {
  for (std::size_t index = 0; index < 2; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void set_ascii(Bytes& data, std::size_t offset, std::string_view text) {
  for (std::size_t index = 0; index < text.size(); ++index) {
    data[offset + index] = static_cast<std::byte>(static_cast<unsigned char>(text[index]));
  }
}

void set_u32be(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * (3 - index))) & 0xFF);
  }
}

[[nodiscard]] std::uint32_t tag(std::string_view text) {
  std::uint32_t value = 0;
  for (std::size_t index = 0; index < 4; ++index) {
    const auto character = index < text.size() ? static_cast<unsigned char>(text[index]) : ' ';
    value = (value << 8) | character;
  }
  return value;
}

void put_utf16(Bytes& data, std::size_t offset, std::string_view text) {
  set_u32(data, offset, static_cast<std::uint32_t>(text.size()));
  for (std::size_t index = 0; index < text.size(); ++index) {
    set_u16(data, offset + 4 + index * 2, static_cast<std::uint16_t>(text[index]));
  }
}

MeshVertexElement element(std::uint32_t usage, std::string_view usage_name, std::uint16_t type,
                          std::string_view type_name, std::uint32_t offset,
                          std::uint8_t components, std::uint8_t storage) {
  MeshVertexElement result;
  result.usage = usage;
  result.usage_name = std::string(usage_name);
  result.type = type;
  result.type_name = std::string(type_name);
  result.offset = offset;
  result.components = components;
  result.storage = storage;
  return result;
}

[[nodiscard]] MeshChunk render_chunk() {
  MeshChunk chunk;
  chunk.name = "t0";
  chunk.vertex_stride = 20;
  chunk.vertex_count = 3;
  chunk.index_count = 3;
  chunk.vertex_offset = 0;
  chunk.index_start = 0;
  chunk.vertex_count_alt = 3;
  chunk.index_width = 1;
  chunk.declaration = {
      element(0, "position", 16, "float16_4", 0, 4, 8),
      element(5, "texcoord", 15, "float16_2", 8, 2, 4),
      element(3, "normal", 16, "float16_4", 12, 4, 8),
  };
  Bytes vertices(60, std::byte{0});
  // Three vertices: pos(0,0,0) uv(0,0) n(0,0,1) | pos(1,0,0) uv(1,0) | pos(0,1,0) uv(0,1).
  const std::uint16_t half_zero = 0x0000;
  const std::uint16_t half_one = 0x3C00;
  // v0
  set_u16(vertices, 0, half_zero);    // px
  set_u16(vertices, 2, half_zero);    // py
  set_u16(vertices, 4, half_zero);    // pz
  set_u16(vertices, 6, half_one);     // pw
  set_u16(vertices, 8, half_zero);    // u
  set_u16(vertices, 10, half_zero);   // v
  set_u16(vertices, 12, half_zero);   // nx
  set_u16(vertices, 14, half_zero);   // ny
  set_u16(vertices, 16, half_one);    // nz
  set_u16(vertices, 18, half_zero);   // nw
  // v1
  set_u16(vertices, 20, half_one);
  set_u16(vertices, 22, half_zero);
  set_u16(vertices, 24, half_zero);
  set_u16(vertices, 26, half_one);
  set_u16(vertices, 28, half_one);
  set_u16(vertices, 30, half_zero);
  set_u16(vertices, 32, half_zero);
  set_u16(vertices, 34, half_zero);
  set_u16(vertices, 36, half_one);
  set_u16(vertices, 38, half_zero);
  // v2
  set_u16(vertices, 40, half_zero);
  set_u16(vertices, 42, half_one);
  set_u16(vertices, 44, half_zero);
  set_u16(vertices, 46, half_one);
  set_u16(vertices, 48, half_zero);
  set_u16(vertices, 50, half_one);
  set_u16(vertices, 52, half_zero);
  set_u16(vertices, 54, half_zero);
  set_u16(vertices, 56, half_one);
  set_u16(vertices, 58, half_zero);
  chunk.vertices = vertices;
  chunk.indices = Bytes{std::byte{0}, std::byte{0}, std::byte{1}, std::byte{0},
                        std::byte{2}, std::byte{0}};
  return chunk;
}

[[nodiscard]] Mesh render_mesh() {
  Mesh mesh;
  mesh.name = "model";
  mesh.chunks.push_back(render_chunk());
  return mesh;
}

[[nodiscard]] ModelHierarchy hierarchy(std::string material = "Prop") {
  ModelHierarchy result;
  result.name = "model.mmh";
  result.mesh_name = "model.msh";
  result.submeshes.push_back(ModelSubmesh{"t0", "t0", std::move(material), "", {}});
  return result;
}

void test_build_render_model_decodes_vertices() {
  const auto model = build_render_model(render_mesh(), hierarchy());
  CHECK(model.name == "model");
  CHECK(model.vertex_count() == 3);
  CHECK(model.triangle_count() == 1);
  CHECK(model.submeshes.size() == 1);
  const auto& submesh = model.submeshes[0];
  CHECK(submesh.name == "t0");
  CHECK(submesh.material == "Prop");
  CHECK(submesh.indices == std::vector<std::uint32_t>({0, 1, 2}));
  CHECK(submesh.vertices.size() == 3);
  const auto& v0 = submesh.vertices[0];
  const auto& v1 = submesh.vertices[1];
  const auto& v2 = submesh.vertices[2];
  CHECK(v0.px == 0.0F && v0.py == 0.0F && v0.pz == 0.0F);
  CHECK(v1.px == 1.0F && v1.py == 0.0F && v1.pz == 0.0F);
  CHECK(v2.px == 0.0F && v2.py == 1.0F && v2.pz == 0.0F);
  CHECK(v0.nx == 0.0F && v0.ny == 0.0F && v0.nz == 1.0F);
  CHECK(v0.u == 0.0F && v0.v == 0.0F);
  CHECK(model.digest != 0);
}

void test_build_render_model_binds_material_case_insensitive() {
  const auto model = build_render_model(render_mesh(), hierarchy("Diffuse.mat"));
  CHECK(model.submeshes[0].material == "Diffuse.mat");
}

void test_build_render_model_missing_material_is_empty() {
  ModelHierarchy empty;
  empty.name = "m";
  empty.mesh_name = "m.msh";
  const auto model = build_render_model(render_mesh(), empty);
  CHECK(model.submeshes[0].material.empty());
}

/// Minimal MMH with name/mesh_name/bone_count and no node tree.
[[nodiscard]] Bytes minimal_mmh(std::string_view file_type = "MMH ", std::string_view version = "V0.1") {
  constexpr std::size_t kHeaderSize = 0x1C;
  constexpr std::size_t kFieldSize = 12;
  const std::size_t fields_base = kHeaderSize + 16;  // one template
  const std::size_t data_offset = (fields_base + 3 * kFieldSize + 15) & ~std::size_t{15};

  const std::string name_text = "model.mmh\x00";
  const std::string mesh_text = "model.msh\x00";
  const std::size_t name_at = 0x10;
  const std::size_t mesh_at = 0x30;

  Bytes out(data_offset + 0x80, std::byte{0});
  set_ascii(out, 0, "GFF ");
  set_ascii(out, 4, "V4.0");
  set_ascii(out, 8, "PC  ");
  set_ascii(out, 12, file_type);
  set_ascii(out, 16, version);
  set_u32(out, 0x14, 1);
  set_u32(out, 0x18, static_cast<std::uint32_t>(data_offset));

  set_u32be(out, kHeaderSize, tag("mdlh"));
  set_u32(out, kHeaderSize + 4, 3);
  set_u32(out, kHeaderSize + 8, static_cast<std::uint32_t>(fields_base));
  set_u32(out, kHeaderSize + 12, 12);
  const struct {
    std::uint32_t label;
    std::uint16_t type;
    std::uint32_t offset;
  } fields[3] = {{6000, 14, 0}, {6005, 14, 4}, {6256, 4, 8}};
  for (std::size_t index = 0; index < 3; ++index) {
    const auto base = fields_base + index * kFieldSize;
    set_u32(out, base, fields[index].label);
    set_u32(out, base + 4, fields[index].type);
    set_u32(out, base + 8, fields[index].offset);
  }

  set_u32(out, data_offset, static_cast<std::uint32_t>(name_at));
  set_u32(out, data_offset + 4, static_cast<std::uint32_t>(mesh_at));
  set_u32(out, data_offset + 8, 0);
  put_utf16(out, data_offset + name_at, name_text);
  put_utf16(out, data_offset + mesh_at, mesh_text);
  return out;
}

void test_reads_minimal_mmh() {
  const auto hierarchy = parse_mmh(minimal_mmh());
  CHECK(hierarchy.name == "model.mmh");
  CHECK(hierarchy.mesh_name == "model.msh");
  CHECK(hierarchy.bone_count == 0);
  CHECK(hierarchy.submeshes.empty());
  CHECK(hierarchy.digest != 0);
}

void test_rejects_non_mmh() {
  bool threw = false;
  try {
    (void)parse_mmh(minimal_mmh("CIF "));
  } catch (const ModelError&) {
    threw = true;
  }
  CHECK(threw);
}

void test_rejects_wrong_version() {
  bool threw = false;
  try {
    (void)parse_mmh(minimal_mmh("MMH ", "V9.9"));
  } catch (const ModelError&) {
    threw = true;
  }
  CHECK(threw);
}

/// A skinned chunk: position/texcoord/normal plus blend_weight + blend_indices.
[[nodiscard]] MeshChunk skinned_chunk() {
  MeshChunk chunk;
  chunk.name = "t0";
  chunk.vertex_stride = 36;
  chunk.vertex_count = 3;
  chunk.index_count = 3;
  chunk.vertex_offset = 0;
  chunk.index_start = 0;
  chunk.vertex_count_alt = 3;
  chunk.index_width = 1;
  chunk.declaration = {
      element(0, "position", 16, "float16_4", 0, 4, 8),
      element(5, "texcoord", 15, "float16_2", 8, 2, 4),
      element(3, "normal", 16, "float16_4", 12, 4, 8),
      element(1, "blend_weight", 16, "float16_4", 20, 4, 8),
      element(2, "blend_indices", 7, "short4", 28, 4, 8),
  };
  Bytes vertices(36 * 3, std::byte{0});
  const std::uint16_t h0 = 0x0000;    // 0.0
  const std::uint16_t h1 = 0x3C00;    // 1.0
  const std::uint16_t h05 = 0x3800;   // 0.5
  const auto put_weights = [&](std::size_t base, const std::array<std::uint16_t, 4>& w) {
    for (std::size_t i = 0; i < 4; ++i) {
      set_u16(vertices, base + 20 + i * 2, w[i]);
    }
  };
  const auto put_indices = [&](std::size_t base, const std::array<std::int16_t, 4>& idx) {
    for (std::size_t i = 0; i < 4; ++i) {
      set_u16(vertices, base + 28 + i * 2, static_cast<std::uint16_t>(idx[i]));
    }
  };
  put_weights(0, {h1, h0, h0, h0});
  put_indices(0, {0, 0, 0, 0});
  put_weights(36, {h05, h05, h0, h0});
  put_indices(36, {1, 2, 0, 0});
  put_weights(72, {h0, h0, h0, h0});
  put_indices(72, {0, 0, 0, 0});
  chunk.vertices = vertices;
  chunk.indices = Bytes{std::byte{0}, std::byte{0}, std::byte{1}, std::byte{0},
                        std::byte{2}, std::byte{0}};
  return chunk;
}

void test_reads_skin_data() {
  Mesh mesh;
  mesh.name = "model";
  mesh.chunks.push_back(skinned_chunk());
  const auto skin = read_skin_data(mesh);
  CHECK(skin.chunks.size() == 1);
  CHECK(skin.vertex_count() == 3);
  const auto& v0 = skin.chunks[0].vertices[0];
  const auto& v1 = skin.chunks[0].vertices[1];
  CHECK(v0.weights[0] == 1.0F && v0.weights[1] == 0.0F);
  CHECK(v0.indices[0] == 0 && v0.indices[1] == 0);
  CHECK(v1.weights[0] == 0.5F && v1.weights[1] == 0.5F);
  CHECK(v1.indices[0] == 1 && v1.indices[1] == 2);
  CHECK(skin.digest != 0);
}

void test_parse_skeleton_empty_hierarchy() {
  const auto skeleton = parse_skeleton(minimal_mmh());
  CHECK(skeleton.bone_count == 0);
  CHECK(skeleton.nodes.empty());
  CHECK(skeleton.digest != 0);
}

}  // namespace

int main() {
  const std::pair<std::string_view, void (*)()> tests[] = {
      {"build_render_model_decodes_vertices", test_build_render_model_decodes_vertices},
      {"build_render_model_binds_material_case_insensitive",
       test_build_render_model_binds_material_case_insensitive},
      {"build_render_model_missing_material_is_empty",
       test_build_render_model_missing_material_is_empty},
      {"reads_minimal_mmh", test_reads_minimal_mmh},
      {"rejects_non_mmh", test_rejects_non_mmh},
      {"rejects_wrong_version", test_rejects_wrong_version},
      {"reads_skin_data", test_reads_skin_data},
      {"parse_skeleton_empty_hierarchy", test_parse_skeleton_empty_hierarchy},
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
