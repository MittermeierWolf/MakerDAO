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

using dao::world::Mesh;
using dao::world::MeshError;
using dao::world::parse_msh;

namespace {

using Bytes = std::vector<std::byte>;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

void set_u8(Bytes& data, std::size_t offset, std::uint8_t value) {
  data[offset] = static_cast<std::byte>(value);
}

void set_u16(Bytes& data, std::size_t offset, std::uint16_t value) {
  for (std::size_t index = 0; index < 2; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void set_u32(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void set_u32be(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * (3 - index))) & 0xFF);
  }
}

void set_ascii(Bytes& data, std::size_t offset, std::string_view text) {
  for (std::size_t index = 0; index < text.size(); ++index) {
    data[offset + index] = static_cast<std::byte>(static_cast<unsigned char>(text[index]));
  }
}

struct FieldSpec {
  std::uint32_t label;
  std::uint16_t type;
  std::uint16_t flags;
  std::uint32_t offset;
};

struct TemplateSpec {
  std::uint32_t label;
  std::uint32_t size;
  std::vector<FieldSpec> fields;
};

/// Minimal GFF4 payload builder. Offsets inside the data section are relative
/// to the data offset, matching the format.
class Builder {
 public:
  std::size_t add_template(std::uint32_t label, std::uint32_t size) {
    templates_.push_back({label, size, {}});
    return templates_.size() - 1;
  }

  void add_field(std::size_t template_index, std::uint32_t label, std::uint16_t type,
                 std::uint16_t flags, std::uint32_t offset) {
    templates_[template_index].fields.push_back({label, type, flags, offset});
  }

  Bytes& data() { return data_; }

  void ensure(std::size_t size) {
    if (data_.size() < size) {
      data_.resize(size, std::byte{0});
    }
  }

  void put_u8(std::size_t offset, std::uint8_t value) {
    ensure(offset + 1);
    set_u8(data_, offset, value);
  }

  void put_u16(std::size_t offset, std::uint16_t value) {
    ensure(offset + 2);
    set_u16(data_, offset, value);
  }

  void put_u32(std::size_t offset, std::uint32_t value) {
    ensure(offset + 4);
    set_u32(data_, offset, value);
  }

  void put_i32(std::size_t offset, std::int32_t value) {
    put_u32(offset, static_cast<std::uint32_t>(value));
  }

  void put_f32(std::size_t offset, float value) {
    put_u32(offset, std::bit_cast<std::uint32_t>(value));
  }

  void put_utf16(std::size_t offset, std::u16string_view text) {
    put_u32(offset, static_cast<std::uint32_t>(text.size()));
    for (std::size_t index = 0; index < text.size(); ++index) {
      put_u16(offset + 4 + index * 2, text[index]);
    }
  }

  [[nodiscard]] Bytes build() {
    constexpr std::size_t kHeaderSize = 0x1C;
    constexpr std::size_t kTemplateSize = 16;
    constexpr std::size_t kFieldSize = 12;

    std::size_t field_total = 0;
    for (const auto& structure : templates_) {
      field_total += structure.fields.size();
    }
    const std::size_t fields_base = kHeaderSize + templates_.size() * kTemplateSize;
    const std::size_t data_offset = fields_base + field_total * kFieldSize;

    Bytes out(data_offset + data_.size(), std::byte{0});
    set_ascii(out, 0, "GFF ");
    set_ascii(out, 4, "V4.0");
    set_ascii(out, 8, "PC  ");
    set_ascii(out, 12, "MESH");
    set_ascii(out, 16, "V0.1");
    set_u32(out, 0x14, static_cast<std::uint32_t>(templates_.size()));
    set_u32(out, 0x18, static_cast<std::uint32_t>(data_offset));

    std::size_t cursor = 0;
    for (std::size_t index = 0; index < templates_.size(); ++index) {
      const auto base = kHeaderSize + index * kTemplateSize;
      const auto& structure = templates_[index];
      set_u32be(out, base, structure.label);
      set_u32(out, base + 4, static_cast<std::uint32_t>(structure.fields.size()));
      const auto field_offset =
          structure.fields.empty()
              ? 0xFFFFFFFFU
              : static_cast<std::uint32_t>(fields_base + cursor * kFieldSize);
      set_u32(out, base + 8, field_offset);
      set_u32(out, base + 12, structure.size);
      for (const auto& field : structure.fields) {
        const auto field_base = fields_base + cursor * kFieldSize;
        set_u32(out, field_base, field.label);
        set_u32(out, field_base + 4,
                (static_cast<std::uint32_t>(field.flags) << 16) | field.type);
        set_u32(out, field_base + 8, field.offset);
        ++cursor;
      }
    }
    std::memcpy(out.data() + data_offset, data_.data(), data_.size());
    return out;
  }

 private:
  std::vector<TemplateSpec> templates_;
  Bytes data_;
};

[[nodiscard]] std::uint32_t tag(std::string_view text) {
  std::uint32_t value = 0;
  for (std::size_t index = 0; index < 4; ++index) {
    const auto character = index < text.size() ? static_cast<unsigned char>(text[index]) : ' ';
    value = (value << 8) | character;
  }
  return value;
}

/// One chunk with three half4 positions and three 16-bit indices.
[[nodiscard]] Bytes mesh_sample() {
  Builder builder;
  const auto root = builder.add_template(tag("MESH"), 0x20);
  const auto chunk = builder.add_template(tag("chnk"), 0x60);
  const auto bounds = builder.add_template(tag("bnds"), 0x30);
  const auto declaration = builder.add_template(tag("decl"), 0x18);

  builder.add_field(root, 2, 14, 0, 0x00);
  builder.add_field(root, 8021, static_cast<std::uint16_t>(chunk), 0xE000, 0x04);
  builder.add_field(root, 8022, 0, 0x8000, 0x08);
  builder.add_field(root, 8023, 0, 0x8000, 0x0C);
  builder.add_field(root, 8032, 4, 0, 0x10);
  builder.add_field(root, 8033, 0, 0, 0x14);

  builder.add_field(chunk, 2, 14, 0, 0x00);
  builder.add_field(chunk, 8000, 4, 0, 0x04);
  builder.add_field(chunk, 8001, 4, 0, 0x08);
  builder.add_field(chunk, 8002, 4, 0, 0x0C);
  builder.add_field(chunk, 8006, 4, 0, 0x10);
  builder.add_field(chunk, 8008, 4, 0, 0x14);
  builder.add_field(chunk, 8009, 4, 0, 0x18);
  builder.add_field(chunk, 8020, static_cast<std::uint16_t>(bounds), 0x4000, 0x1C);
  builder.add_field(chunk, 8025, static_cast<std::uint16_t>(declaration), 0xC000, 0x4C);
  builder.add_field(chunk, 8034, 4, 0, 0x50);

  builder.add_field(bounds, 8017, 12, 0, 0x00);
  builder.add_field(bounds, 8018, 12, 0, 0x10);
  builder.add_field(bounds, 8019, 12, 0, 0x20);

  builder.add_field(declaration, 8026, 5, 0, 0x00);
  builder.add_field(declaration, 8027, 5, 0, 0x04);
  builder.add_field(declaration, 8028, 4, 0, 0x08);
  builder.add_field(declaration, 8029, 4, 0, 0x0C);
  builder.add_field(declaration, 8030, 4, 0, 0x10);
  builder.add_field(declaration, 8031, 4, 0, 0x14);

  // Root struct.
  builder.put_u32(0x00, 0x180);  // mesh name
  builder.put_u32(0x04, 0x40);   // chunk list block
  builder.put_u32(0x08, 0x140);  // vertex byte list block
  builder.put_u32(0x0C, 0x160);  // index byte list block
  builder.put_u32(0x10, 0);      // flags
  builder.put_u8(0x14, 0);       // flag byte
  // Chunk list: count then one relative element pointer.
  builder.put_u32(0x40, 1);
  builder.put_u32(0x44, 0x60);
  // Chunk struct.
  builder.put_u32(0x60, 0x1A0);  // chunk name
  builder.put_u32(0x64, 8);      // stride
  builder.put_u32(0x68, 3);      // vertex count
  builder.put_u32(0x6C, 3);      // index count
  builder.put_u32(0x70, 0);      // vertex offset
  builder.put_u32(0x74, 3);      // vertex count alt
  builder.put_u32(0x78, 0);      // index start
  // Bounds: min, max, sphere.
  builder.put_f32(0x7C, 0.0F);
  builder.put_f32(0x80, 0.0F);
  builder.put_f32(0x84, 0.0F);
  builder.put_f32(0x88, 1.0F);
  builder.put_f32(0x8C, 1.0F);
  builder.put_f32(0x90, 1.0F);
  builder.put_f32(0x94, 0.0F);
  builder.put_f32(0x98, 1.0F);
  builder.put_f32(0x9C, 0.5F);
  builder.put_f32(0xA0, 0.5F);
  builder.put_f32(0xA4, 0.0F);
  builder.put_f32(0xA8, 0.70710678F);
  // Declaration list: relative pointer to a count block at 0x100.
  builder.put_u32(0xAC, 0x100);
  builder.put_u32(0xB0, 1);  // index width (16 bit)
  builder.put_u32(0x100, 2);
  builder.put_i32(0x104, 0);         // stream
  builder.put_i32(0x108, 0);         // offset
  builder.put_u32(0x10C, 16);        // float16_4
  builder.put_u32(0x110, 0);         // position
  builder.put_u32(0x114, 0);         // method
  builder.put_u32(0x118, 0);         // usage index
  builder.put_i32(0x11C, -1);        // terminator
  builder.put_i32(0x120, 0);
  builder.put_u32(0x124, 0xFFFFFFFFU);
  builder.put_u32(0x128, 0xFFFFFFFFU);
  builder.put_u32(0x12C, 0);
  builder.put_u32(0x130, 0);
  // Vertex buffer: three half4 positions.
  builder.put_u32(0x140, 24);
  const std::uint16_t positions[12] = {
      0x0000, 0x0000, 0x0000, 0x3C00,  // (0, 0, 0, 1)
      0x3C00, 0x0000, 0x0000, 0x3C00,  // (1, 0, 0, 1)
      0x0000, 0x3C00, 0x0000, 0x3C00,  // (0, 1, 0, 1)
  };
  for (std::size_t index = 0; index < 12; ++index) {
    builder.put_u16(0x144 + index * 2, positions[index]);
  }
  // Index buffer: byte count then three 16-bit indices.
  builder.put_u32(0x160, 6);
  builder.put_u16(0x164, 0);
  builder.put_u16(0x166, 1);
  builder.put_u16(0x168, 2);
  // Strings.
  builder.put_utf16(0x180, u"test\0");
  builder.put_utf16(0x1A0, u"chunk\0");

  return builder.build();
}

void test_reads_single_chunk_mesh() {
  const auto payload = mesh_sample();
  const auto mesh = parse_msh(payload);

  CHECK(mesh.name == "test");
  CHECK(mesh.chunks.size() == 1);
  const auto& chunk = mesh.chunks[0];
  CHECK(chunk.name == "chunk");
  CHECK(chunk.vertex_stride == 8);
  CHECK(chunk.vertex_count == 3);
  CHECK(chunk.index_count == 3);
  CHECK(chunk.index_width == 1);
  CHECK(chunk.declaration.size() == 1);
  CHECK(chunk.declaration[0].usage_name == "position");
  CHECK(chunk.declaration[0].type_name == "float16_4");
  CHECK(chunk.declaration[0].offset == 0);
  CHECK(chunk.bounds.has_value());
  CHECK(chunk.bounds->minimum[0] == 0.0F);
  CHECK(chunk.bounds->maximum[0] == 1.0F);
  CHECK(chunk.vertices.size() == 24);
  CHECK(chunk.indices.size() == 6);
  const auto indices = chunk.decode_indices();
  CHECK(indices == std::vector<std::uint32_t>({0, 1, 2}));
  CHECK(mesh.digest != 0);
}

void test_rejects_non_mesh_payload() {
  auto payload = mesh_sample();
  set_ascii(payload, 12, "CIF ");
  bool threw = false;
  try {
    parse_msh(payload);
  } catch (const MeshError&) {
    threw = true;
  }
  CHECK(threw);
}

void test_rejects_truncated_vertex_buffer() {
  auto payload = mesh_sample();
  // The chunk struct starts 0x60 bytes into the data section, and 8001 (vertex
  // count) sits at +0x08. The builder writes it at 0x68.
  const auto header = payload.size() - (0x1A0 + 12);  // locate data offset indirectly
  (void)header;
  // Simpler: overwrite the vertex count field via a rebuilt payload with a huge
  // count by locating the data offset from the header.
  const std::uint32_t data_offset =
      static_cast<std::uint32_t>(payload[0x18]) |
      (static_cast<std::uint32_t>(payload[0x19]) << 8) |
      (static_cast<std::uint32_t>(payload[0x1A]) << 16) |
      (static_cast<std::uint32_t>(payload[0x1B]) << 24);
  set_u32(payload, data_offset + 0x68, 9999);
  bool threw = false;
  try {
    parse_msh(payload);
  } catch (const MeshError&) {
    threw = true;
  }
  CHECK(threw);
}

}  // namespace

int main() {
  const std::pair<std::string_view, void (*)()> tests[] = {
      {"reads_single_chunk_mesh", test_reads_single_chunk_mesh},
      {"rejects_non_mesh_payload", test_rejects_non_mesh_payload},
      {"rejects_truncated_vertex_buffer", test_rejects_truncated_vertex_buffer},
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
