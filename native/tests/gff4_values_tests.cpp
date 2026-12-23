#include <bit>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/gff4/gff4.hpp"

using dao::gff4::FieldValue4;
using dao::gff4::GFF4Error;
using dao::gff4::LabelSet;
using dao::gff4::Struct4;
using dao::gff4::Value4;
using dao::gff4::ValueKind;
using dao::gff4::locate_list;
using dao::gff4::parse_gff4;
using dao::gff4::parse_gff4_selected;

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

void set_u64(Bytes& data, std::size_t offset, std::uint64_t value) {
  for (std::size_t index = 0; index < 8; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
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

  void put_u64(std::size_t offset, std::uint64_t value) {
    ensure(offset + 8);
    set_u64(data_, offset, value);
  }

  void put_i64(std::size_t offset, std::int64_t value) {
    put_u64(offset, static_cast<std::uint64_t>(value));
  }

  void put_f32(std::size_t offset, float value) {
    put_u32(offset, std::bit_cast<std::uint32_t>(value));
  }

  void put_f64(std::size_t offset, double value) {
    put_u64(offset, std::bit_cast<std::uint64_t>(value));
  }

  void put_utf16(std::size_t offset, std::u16string_view text) {
    put_u32(offset, static_cast<std::uint32_t>(text.size()));
    for (std::size_t index = 0; index < text.size(); ++index) {
      put_u16(offset + 4 + index * 2, text[index]);
    }
  }

  void put_ascii_string(std::size_t offset, std::string_view text) {
    put_u32(offset, static_cast<std::uint32_t>(text.size()));
    for (std::size_t index = 0; index < text.size(); ++index) {
      put_u8(offset + 4 + index, static_cast<std::uint8_t>(text[index]));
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
    set_ascii(out, 12, "TEST");
    set_ascii(out, 16, "V4.0");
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
        const auto type_and_flags =
            static_cast<std::uint32_t>(field.type) | (static_cast<std::uint32_t>(field.flags) << 16);
        set_u32(out, field_base + 4, type_and_flags);
        set_u32(out, field_base + 8, field.offset);
        ++cursor;
      }
    }
    for (std::size_t index = 0; index < data_.size(); ++index) {
      out[data_offset + index] = data_[index];
    }
    return out;
  }

 private:
  std::vector<TemplateSpec> templates_;
  Bytes data_;
};

const FieldValue4& field_of(const Struct4& structure, std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr) {
    throw std::runtime_error("missing field " + std::to_string(label));
  }
  return *field;
}

void check_integer(const FieldValue4& field, std::int64_t expected) {
  CHECK(field.value.kind == ValueKind::integer);
  CHECK(field.value.integer == expected);
}

void check_integer(const Value4& value, std::int64_t expected) {
  CHECK(value.kind == ValueKind::integer);
  CHECK(value.integer == expected);
}

void check_number(const FieldValue4& field, double expected) {
  CHECK(field.value.kind == ValueKind::number);
  CHECK(field.value.number == expected);
}

void check_text(const FieldValue4& field, std::string_view expected) {
  CHECK(field.value.kind == ValueKind::text);
  CHECK(field.value.text == expected);
}

void check_text(const Value4& value, std::string_view expected) {
  CHECK(value.kind == ValueKind::text);
  CHECK(value.text == expected);
}

void test_scalar_values() {
  Builder builder;
  const auto root = builder.add_template(0x54455354U, 0x200);
  builder.add_field(root, 1, 4, 0, 0);    // uint32
  builder.add_field(root, 2, 5, 0, 4);    // sint32
  builder.add_field(root, 3, 8, 0, 8);    // float32
  builder.add_field(root, 4, 9, 0, 16);   // float64
  builder.add_field(root, 5, 10, 0, 24);  // vector3f
  builder.add_field(root, 6, 14, 0, 36);        // string (relative pointer)
  builder.add_field(root, 7, 20, 0, 40);       // ascii string (inline)
  builder.add_field(root, 8, 17, 0, 48);       // talk string
  builder.add_field(root, 9, 0, 0, 64);        // uint8
  builder.add_field(root, 10, 1, 0, 65);       // sint8
  builder.add_field(root, 11, 2, 0, 66);       // uint16
  builder.add_field(root, 12, 3, 0, 68);       // sint16
  builder.add_field(root, 13, 6, 0, 72);       // uint64
  builder.add_field(root, 14, 7, 0, 80);       // sint64
  builder.add_field(root, 15, 18, 0, 88);      // nds_fixed
  builder.add_field(root, 16, 12, 0, 96);      // vector4f
  builder.add_field(root, 17, 13, 0, 112);     // quaternionf
  builder.add_field(root, 18, 15, 0, 128);     // color4f
  builder.add_field(root, 19, 16, 0, 144);     // matrix4x4f

  builder.put_u32(0, 0x11223344U);
  builder.put_i32(4, -5);
  builder.put_f32(8, 1.5F);
  builder.put_f64(16, 2.25);
  builder.put_f32(24, 1.0F);
  builder.put_f32(28, 2.0F);
  builder.put_f32(32, 3.0F);
  builder.put_u32(36, 0x400);
  builder.put_utf16(0x400, u"h\u00e9llo");
  builder.put_ascii_string(40, "abc");
  builder.put_u32(48, 42);
  builder.put_u32(52, 0x420);
  builder.put_utf16(0x420, u"talk");
  builder.put_u8(64, 200);
  builder.put_u8(65, static_cast<std::uint8_t>(-3));
  builder.put_u16(66, 50000);
  builder.put_u16(68, static_cast<std::uint16_t>(-2000));
  builder.put_u64(72, 0xFFFFFFFFFFFFFFFFULL);
  builder.put_i64(80, -1234567890123LL);
  builder.put_i32(88, 0x00018000);
  for (int index = 0; index < 4; ++index) {
    builder.put_f32(96 + index * 4, static_cast<float>(index + 1));
    builder.put_f32(112 + index * 4, static_cast<float>(index + 5));
    builder.put_f32(128 + index * 4, static_cast<float>(index + 9));
  }
  for (int index = 0; index < 16; ++index) {
    builder.put_f32(144 + index * 4, static_cast<float>(index));
  }

  const auto data = builder.build();
  const auto file = parse_gff4(data, "scalars");
  const auto& top = *file.top_level;

  check_integer(field_of(top, 1), 0x11223344);
  check_integer(field_of(top, 2), -5);
  check_number(field_of(top, 3), 1.5);
  check_number(field_of(top, 4), 2.25);
  CHECK(field_of(top, 5).value.kind == ValueKind::numbers);
  CHECK(field_of(top, 5).value.numbers == std::vector<double>({1.0, 2.0, 3.0}));
  check_text(field_of(top, 6), "h\xC3\xA9llo");
  check_text(field_of(top, 7), "abc");
  CHECK(field_of(top, 8).value.kind == ValueKind::tlk);
  CHECK(field_of(top, 8).value.strref == 42);
  CHECK(field_of(top, 8).value.text == "talk");
  check_integer(field_of(top, 9), 200);
  check_integer(field_of(top, 10), -3);
  check_integer(field_of(top, 11), 50000);
  check_integer(field_of(top, 12), -2000);
  check_integer(field_of(top, 13), -1);
  check_integer(field_of(top, 14), -1234567890123LL);
  check_number(field_of(top, 15), 1.5);
  CHECK(field_of(top, 16).value.numbers == std::vector<double>({1.0, 2.0, 3.0, 4.0}));
  CHECK(field_of(top, 17).value.numbers == std::vector<double>({5.0, 6.0, 7.0, 8.0}));
  CHECK(field_of(top, 18).value.numbers == std::vector<double>({9.0, 10.0, 11.0, 12.0}));
  CHECK(field_of(top, 19).value.numbers.size() == 16);
  CHECK(field_of(top, 19).value.numbers[15] == 15.0);
}

void test_struct_reference_and_list() {
  Builder builder;
  const auto root = builder.add_template(0x524F4F54U, 0x40);
  const auto child = builder.add_template(0x43484C44U, 0x20);
  builder.add_field(root, 100, static_cast<std::uint16_t>(child), 0x6000, 0);
  builder.add_field(root, 101, static_cast<std::uint16_t>(child), 0xC000, 4);
  builder.add_field(child, 4, 10, 0, 0);
  builder.add_field(child, 5, 4, 0, 12);

  builder.put_u32(0, 0x40);
  builder.put_u32(4, 0x100);
  builder.put_f32(0x40, 1.0F);
  builder.put_f32(0x44, 2.0F);
  builder.put_f32(0x48, 3.0F);
  builder.put_u32(0x4C, 7);
  builder.put_u32(0x100, 2);
  builder.put_f32(0x104, 4.0F);
  builder.put_f32(0x108, 5.0F);
  builder.put_f32(0x10C, 6.0F);
  builder.put_u32(0x110, 8);
  builder.put_f32(0x124, 7.0F);
  builder.put_f32(0x128, 8.0F);
  builder.put_f32(0x12C, 9.0F);
  builder.put_u32(0x130, 9);

  const auto data = builder.build();
  const auto file = parse_gff4(data, "structs");
  const auto& top = *file.top_level;

  const auto& single = field_of(top, 100);
  CHECK(single.value.kind == ValueKind::struct_value);
  CHECK(single.value.structure->template_index == static_cast<std::int32_t>(child));
  CHECK(single.value.structure->position == file.header.data_offset + 0x40);
  check_integer(field_of(*single.value.structure, 5), 7);

  const auto& list = field_of(top, 101);
  CHECK(list.value.kind == ValueKind::list);
  CHECK(list.value.list.size() == 2);
  CHECK(list.value.list[0].kind == ValueKind::struct_value);
  CHECK(list.value.list[1].kind == ValueKind::struct_value);
  check_integer(field_of(*list.value.list[0].structure, 5), 8);
  check_integer(field_of(*list.value.list[1].structure, 5), 9);
}

void test_scalar_lists() {
  Builder builder;
  const auto root = builder.add_template(0x4C495354U, 0x20);
  builder.add_field(root, 200, 4, 0x8000, 0);
  builder.add_field(root, 201, 14, 0x8000, 4);

  builder.put_u32(0, 0x100);
  builder.put_u32(0x100, 3);
  builder.put_u32(0x104, 10);
  builder.put_u32(0x108, 20);
  builder.put_u32(0x10C, 30);

  builder.put_u32(4, 0x200);
  builder.put_u32(0x200, 2);
  builder.put_u32(0x204, 0x300);
  builder.put_u32(0x208, 0x310);
  builder.put_utf16(0x300, u"one");
  builder.put_utf16(0x310, u"two");

  const auto data = builder.build();
  const auto file = parse_gff4(data, "lists");
  const auto& top = *file.top_level;

  const auto& numbers = field_of(top, 200);
  CHECK(numbers.is_list);
  CHECK(numbers.value.kind == ValueKind::list);
  CHECK(numbers.value.list.size() == 3);
  check_integer(numbers.value.list[0], 10);
  check_integer(numbers.value.list[2], 30);

  const auto& strings = field_of(top, 201);
  CHECK(strings.is_list);
  CHECK(strings.value.list.size() == 2);
  check_text(strings.value.list[0], "one");
  check_text(strings.value.list[1], "two");
}

void test_generic_fields() {
  Builder builder;
  const auto root = builder.add_template(0x47454E52U, 0x40);
  builder.add_field(root, 300, 65535, 0, 0);
  builder.add_field(root, 301, 65535, 0x8000, 8);
  builder.add_field(root, 302, 65535, 0x2000, 12);

  builder.put_u32(0, 4);
  builder.put_u32(4, 0xCAFEBABEU);

  builder.put_u32(8, 0x100);
  builder.put_u32(0x100, 2);
  builder.put_u32(0x104, 4);
  builder.put_u32(0x108, 0x11);
  builder.put_u32(0x10C, 20);
  builder.put_ascii_string(0x110, "xy");

  builder.put_u32(12, 4);
  builder.put_u32(16, 0x200);
  builder.put_u32(0x200, 0x1234);

  const auto data = builder.build();
  const auto file = parse_gff4(data, "generic");
  const auto& top = *file.top_level;

  const auto& inline_value = field_of(top, 300);
  CHECK(inline_value.type_name == "generic");
  CHECK(inline_value.value.kind == ValueKind::struct_value);
  CHECK(inline_value.value.structure->template_index == -1);
  check_integer(field_of(*inline_value.value.structure, 0), 0xCAFEBABE);

  const auto& list = field_of(top, 301);
  CHECK(list.value.kind == ValueKind::struct_value);
  CHECK(list.value.structure->fields.size() == 2);
  check_integer(list.value.structure->fields[0], 0x11);
  check_text(list.value.structure->fields[1], "xy");

  const auto& reference = field_of(top, 302);
  CHECK(reference.value.kind == ValueKind::struct_value);
  check_integer(field_of(*reference.value.structure, 0), 0x1234);
}

void test_include_and_skip() {
  Builder builder;
  const auto root = builder.add_template(0x494E4355U, 0x20);
  const auto child = builder.add_template(0x43484C44U, 0x10);
  builder.add_field(root, 1, 4, 0, 0);
  builder.add_field(root, 2, 4, 0, 4);
  builder.add_field(root, 3, 4, 0, 8);
  builder.add_field(root, 4, static_cast<std::uint16_t>(child), 0x6000, 12);
  builder.add_field(child, 5, 4, 0, 0);
  builder.add_field(child, 6, 4, 0, 4);

  builder.put_u32(0, 10);
  builder.put_u32(4, 20);
  builder.put_u32(8, 30);
  builder.put_u32(12, 0x20);
  builder.put_u32(0x20, 50);
  builder.put_u32(0x24, 60);

  const auto data = builder.build();
  const LabelSet include{1, 4};
  const LabelSet skip{6};
  const auto file = parse_gff4_selected(data, &include, skip, "selected");
  const auto& top = *file.top_level;
  CHECK(top.fields.size() == 2);
  CHECK(top.fields[0].label == 1);
  CHECK(top.fields[1].label == 4);
  const auto& nested = field_of(top, 4);
  CHECK(nested.value.kind == ValueKind::struct_value);
  CHECK(nested.value.structure->fields.size() == 1);
  CHECK(nested.value.structure->fields[0].label == 5);

  const auto full = parse_gff4(data, "full");
  CHECK(full.top_level->fields.size() == 4);
}

void test_string_replacement() {
  Builder builder;
  const auto root = builder.add_template(0x53545200U, 0x20);
  builder.add_field(root, 1, 14, 0, 0);
  builder.add_field(root, 2, 20, 0, 4);

  builder.put_u32(0, 0x100);
  std::u16string text = u"A";
  text.push_back(static_cast<char16_t>(0xD83D));
  text.push_back(static_cast<char16_t>(0xDE00));
  text.push_back(static_cast<char16_t>(0xD800));
  text.push_back(u'B');
  builder.put_utf16(0x100, text);
  builder.put_u32(4, 4);
  builder.put_u8(8, static_cast<std::uint8_t>('A'));
  builder.put_u8(9, 0xFF);
  builder.put_u8(10, static_cast<std::uint8_t>(' '));
  builder.put_u8(11, static_cast<std::uint8_t>('B'));

  const auto data = builder.build();
  const auto file = parse_gff4(data, "replacement");
  const auto& top = *file.top_level;
  check_text(field_of(top, 1), "A\xF0\x9F\x98\x80\xEF\xBF\xBD" "B");
  check_text(field_of(top, 2), "A\xEF\xBF\xBD B");
}

void test_null_reference() {
  Builder builder;
  const auto root = builder.add_template(0x4E554C4CU, 0x20);
  builder.add_field(root, 1, 14, 0, 0);
  builder.put_u32(0, 0xFFFFFFFFU);

  const auto data = builder.build();
  const auto file = parse_gff4(data, "null");
  const auto& top = *file.top_level;
  check_text(field_of(top, 1), "");
}

void test_v41_rejected() {
  auto builder = Builder{};
  const auto root = builder.add_template(1, 0x10);
  builder.add_field(root, 1, 4, 0, 0);
  builder.put_u32(0, 1);
  auto data = builder.build();
  // Patch the version field to V4.1; parse_gff4 must reject it.
  set_ascii(data, 4, "V4.1");
  try {
    (void)parse_gff4(data);
  } catch (const GFF4Error& error) {
    CHECK(std::string_view(error.what()).find("V4.1") != std::string_view::npos);
    return;
  }
  throw std::runtime_error("expected GFF4Error");
}

void test_struct_reference_list() {
  Builder builder;
  const auto root = builder.add_template(0x524F4F54U, 0x20);
  const auto child = builder.add_template(0x4954454DU, 0x10);
  builder.add_field(root, 102, static_cast<std::uint16_t>(child), 0xE000, 0);
  builder.add_field(child, 6, 4, 0, 0);

  // Reference list: the field points at the count block and each element is a
  // relative pointer to an inline struct. This is the shipped .msh layout.
  builder.put_u32(0, 0x40);
  builder.put_u32(0x40, 2);
  builder.put_u32(0x44, 0x80);
  builder.put_u32(0x48, 0x90);
  builder.put_u32(0x80, 111);
  builder.put_u32(0x90, 222);

  const auto data = builder.build();
  const auto file = parse_gff4(data, "reference struct list");
  const auto& top = *file.top_level;

  const auto& list = field_of(top, 102);
  CHECK(list.is_list);
  CHECK(list.value.kind == ValueKind::list);
  CHECK(list.value.list.size() == 2);
  check_integer(field_of(*list.value.list[0].structure, 6), 111);
  check_integer(field_of(*list.value.list[1].structure, 6), 222);
  CHECK(list.value.list[0].structure->position == file.header.data_offset + 0x80);
  CHECK(list.value.list[1].structure->position == file.header.data_offset + 0x90);

  const auto located = locate_list(data, file, top, 102);
  CHECK(located.has_value());
  CHECK(located->count == 2);
  CHECK(located->is_struct);
  CHECK(located->is_reference);
  CHECK(located->element_size == 4);
  CHECK(located->offset == file.header.data_offset + 0x44);
}

}  // namespace

int main() {
  const std::pair<std::string_view, void (*)()> tests[] = {
      {"scalar_values", test_scalar_values},
      {"struct_reference_and_list", test_struct_reference_and_list},
      {"struct_reference_list", test_struct_reference_list},
      {"scalar_lists", test_scalar_lists},
      {"generic_fields", test_generic_fields},
      {"include_and_skip", test_include_and_skip},
      {"string_replacement", test_string_replacement},
      {"null_reference", test_null_reference},
      {"v41_rejected", test_v41_rejected},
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
