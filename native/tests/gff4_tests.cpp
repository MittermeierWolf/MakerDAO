#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/gff4/gff4.hpp"

using dao::gff4::GFF4Error;
using dao::gff4::parse_gff4_structure;

namespace {

using Bytes = std::vector<std::byte>;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

void put_u32le(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void put_u32be(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * (3 - index))) & 0xFF);
  }
}

void put_ascii(Bytes& data, std::size_t offset, std::size_t size, std::string_view text) {
  const auto count = std::min(text.size(), size);
  for (std::size_t index = 0; index < count; ++index) {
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

Bytes build(const std::string& version, const std::string& platform,
            const std::string& file_type, const std::string& type_version,
            const std::vector<TemplateSpec>& templates, std::optional<std::uint32_t> data_offset) {
  constexpr std::size_t kHeaderSize = 0x1C;
  constexpr std::size_t kTemplateSize = 16;
  constexpr std::size_t kFieldSize = 12;

  std::size_t field_total = 0;
  for (const auto& template_spec : templates) {
    field_total += template_spec.fields.size();
  }
  const auto fields_base = kHeaderSize + templates.size() * kTemplateSize;
  const auto total = fields_base + field_total * kFieldSize;

  Bytes data(total, std::byte{0});
  put_ascii(data, 0, 4, "GFF ");
  put_ascii(data, 4, 4, version);
  put_ascii(data, 8, 4, platform);
  put_ascii(data, 12, 4, file_type);
  put_ascii(data, 16, 4, type_version);
  put_u32le(data, 0x14, static_cast<std::uint32_t>(templates.size()));
  put_u32le(data, 0x18, data_offset.value_or(static_cast<std::uint32_t>(total)));

  std::size_t field_cursor = 0;
  for (std::size_t index = 0; index < templates.size(); ++index) {
    const auto base = kHeaderSize + index * kTemplateSize;
    const auto& template_spec = templates[index];
    put_u32be(data, base, template_spec.label);
    put_u32le(data, base + 4, static_cast<std::uint32_t>(template_spec.fields.size()));
    const auto field_offset =
        template_spec.fields.empty()
            ? 0xFFFFFFFFU
            : static_cast<std::uint32_t>(fields_base + field_cursor * kFieldSize);
    put_u32le(data, base + 8, field_offset);
    put_u32le(data, base + 12, template_spec.size);

    for (const auto& field : template_spec.fields) {
      const auto field_base = fields_base + field_cursor * kFieldSize;
      put_u32le(data, field_base, field.label);
      const auto type_and_flags = static_cast<std::uint32_t>(field.type) |
                                  (static_cast<std::uint32_t>(field.flags) << 16);
      put_u32le(data, field_base + 4, type_and_flags);
      put_u32le(data, field_base + 8, field.offset);
      ++field_cursor;
    }
  }
  return data;
}

void test_header_and_templates() {
  const auto data = build("V4.0", "PC  ", "CIF ", "V4.0",
                          {{0x43494620U,
                            0x40,
                            {{17100, 65535, 0, 0}, {0x44415441U, 5, 0x8000, 8}}}},
                          std::nullopt);

  const auto file = parse_gff4_structure(data, "synthetic.cif");
  CHECK(file.header.signature == "V4.0");
  CHECK(file.header.platform == "PC  ");
  CHECK(file.header.file_type == "CIF ");
  CHECK(file.header.type_version == "V4.0");
  CHECK(file.header.struct_count == 1);
  CHECK(file.templates.size() == 1);

  const auto& structure = file.templates[0];
  CHECK(structure.index == 0);
  CHECK(structure.label == 0x43494620U);
  CHECK(structure.tag().has_value());
  CHECK(*structure.tag() == "CIF ");
  CHECK(structure.size == 0x40);
  CHECK(structure.fields.size() == 2);

  const auto& generic = structure.fields[0];
  CHECK(generic.label == 17100);
  CHECK(generic.type == 65535);
  CHECK(generic.flags == 0);
  CHECK(!generic.is_list());
  CHECK(!generic.is_struct());
  CHECK(!generic.is_reference());

  const auto& list = structure.fields[1];
  CHECK(list.label == 0x44415441U);
  CHECK(list.type == 5);
  CHECK(list.is_list());
  CHECK(!list.is_struct());
  CHECK(list.offset == 8);
  CHECK(list.tag().has_value());
  CHECK(*list.tag() == "DATA");
}

void test_flags_and_known_labels() {
  const auto data = build("V4.0", "PC  ", "CIF ", "V4.0",
                          {{0x11111111U,
                            0x10,
                            {{17000, 4, 0x4000, 0}, {17001, 4, 0x2000, 4}, {17002, 4, 0x6000, 8}}}},
                          std::nullopt);

  const auto file = parse_gff4_structure(data);
  CHECK(!file.templates[0].tag().has_value());
  const auto& fields = file.templates[0].fields;
  CHECK(fields[0].is_struct());
  CHECK(!fields[0].is_reference());
  CHECK(fields[1].is_reference());
  CHECK(!fields[1].is_list());
  CHECK(fields[2].is_struct());
  CHECK(fields[2].is_reference());

  CHECK(dao::gff4::known_field_label(17000).has_value());
  CHECK(*dao::gff4::known_field_label(17000) == "ScriptVarTable");
  CHECK(!dao::gff4::known_field_label(999999).has_value());
}

void test_v41_is_rejected() {
  const auto data = build("V4.1", "PC  ", "CIF ", "V4.0", {{1, 4, {}}}, std::nullopt);
  try {
    (void)parse_gff4_structure(data);
  } catch (const GFF4Error& error) {
    CHECK(std::string_view(error.what()).find("V4.1") != std::string_view::npos);
    return;
  }
  throw std::runtime_error("expected GFF4Error");
}

void test_missing_signature() {
  auto data = build("V4.0", "PC  ", "CIF ", "V4.0", {{1, 4, {}}}, std::nullopt);
  put_ascii(data, 0, 4, "GFFX");
  try {
    (void)parse_gff4_structure(data);
  } catch (const GFF4Error& error) {
    CHECK(std::string_view(error.what()).find("signature") != std::string_view::npos);
    return;
  }
  throw std::runtime_error("expected GFF4Error");
}

void test_no_templates_is_rejected() {
  const auto data = build("V4.0", "PC  ", "CIF ", "V4.0", {}, 0x1C);
  try {
    (void)parse_gff4_structure(data);
  } catch (const GFF4Error& error) {
    CHECK(std::string_view(error.what()).find("no struct templates") != std::string_view::npos);
    return;
  }
  throw std::runtime_error("expected GFF4Error");
}

void test_field_array_beyond_file() {
  auto data = build("V4.0", "PC  ", "CIF ", "V4.0", {{1, 4, {{2, 4, 0, 0}}}}, std::nullopt);
  // Point the only template's field array past the end of the buffer.
  put_u32le(data, 0x1C + 8, 0xFFFF0000U);
  try {
    (void)parse_gff4_structure(data);
  } catch (const GFF4Error& error) {
    CHECK(std::string_view(error.what()).find("exceed file size") != std::string_view::npos);
    return;
  }
  throw std::runtime_error("expected GFF4Error");
}

}  // namespace

int main() {
  const std::pair<std::string_view, void (*)()> tests[] = {
      {"header_and_templates", test_header_and_templates},
      {"flags_and_known_labels", test_flags_and_known_labels},
      {"v41_is_rejected", test_v41_is_rejected},
      {"missing_signature", test_missing_signature},
      {"no_templates_is_rejected", test_no_templates_is_rejected},
      {"field_array_beyond_file", test_field_array_beyond_file},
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
