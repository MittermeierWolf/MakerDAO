#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "dao/gff3/gff3.hpp"

using dao::gff3::Field3;
using dao::gff3::FieldType;
using dao::gff3::GFF3Error;
using dao::gff3::LocString;
using dao::gff3::Struct3;
using dao::gff3::parse_gff3;

namespace {

using Bytes = std::vector<std::byte>;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

void put_u32(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void put_ascii(Bytes& data, std::size_t offset, std::size_t max_bytes, std::string_view text) {
  const auto count = std::min(text.size(), max_bytes);
  for (std::size_t index = 0; index < count; ++index) {
    data[offset + index] = static_cast<std::byte>(static_cast<unsigned char>(text[index]));
  }
}

void append_u32(Bytes& data, std::uint32_t value) {
  const auto offset = data.size();
  data.resize(offset + 4);
  put_u32(data, offset, value);
}

void append_ascii(Bytes& data, std::string_view text) {
  for (const auto character : text) {
    data.push_back(static_cast<std::byte>(static_cast<unsigned char>(character)));
  }
}

struct FieldSpec {
  std::uint32_t type;
  std::uint32_t label;
  std::uint32_t value;
};

struct StructSpec {
  std::uint32_t type_id;
  std::uint32_t data_offset;
  std::uint32_t field_count;
};

Bytes build(const std::string& file_type, const std::string& version,
            const std::vector<std::string>& labels, const std::vector<FieldSpec>& fields,
            const std::vector<StructSpec>& structs, const Bytes& field_data,
            const std::vector<std::uint32_t>& field_indices,
            const std::vector<std::uint32_t>& list_indices) {
  const auto struct_offset = static_cast<std::uint32_t>(56);
  const auto field_offset = static_cast<std::uint32_t>(struct_offset + structs.size() * 12);
  const auto label_offset = static_cast<std::uint32_t>(field_offset + fields.size() * 12);
  const auto field_data_offset = static_cast<std::uint32_t>(label_offset + labels.size() * 16);
  const auto field_indices_offset =
      static_cast<std::uint32_t>(field_data_offset + field_data.size());
  const auto list_indices_offset =
      static_cast<std::uint32_t>(field_indices_offset + field_indices.size() * 4);
  const auto total =
      static_cast<std::size_t>(list_indices_offset) + list_indices.size() * 4;

  Bytes data(total, std::byte{0});
  put_ascii(data, 0, 4, file_type);
  put_ascii(data, 4, 4, version);
  put_u32(data, 8, struct_offset);
  put_u32(data, 12, static_cast<std::uint32_t>(structs.size()));
  put_u32(data, 16, field_offset);
  put_u32(data, 20, static_cast<std::uint32_t>(fields.size()));
  put_u32(data, 24, label_offset);
  put_u32(data, 28, static_cast<std::uint32_t>(labels.size()));
  put_u32(data, 32, field_data_offset);
  put_u32(data, 36, static_cast<std::uint32_t>(field_data.size()));
  put_u32(data, 40, field_indices_offset);
  put_u32(data, 44, static_cast<std::uint32_t>(field_indices.size()));
  put_u32(data, 48, list_indices_offset);
  put_u32(data, 52, static_cast<std::uint32_t>(list_indices.size()));

  for (std::size_t index = 0; index < structs.size(); ++index) {
    const auto base = static_cast<std::size_t>(struct_offset) + index * 12;
    put_u32(data, base, structs[index].type_id);
    put_u32(data, base + 4, structs[index].data_offset);
    put_u32(data, base + 8, structs[index].field_count);
  }
  for (std::size_t index = 0; index < fields.size(); ++index) {
    const auto base = static_cast<std::size_t>(field_offset) + index * 12;
    put_u32(data, base, fields[index].type);
    put_u32(data, base + 4, fields[index].label);
    put_u32(data, base + 8, fields[index].value);
  }
  for (std::size_t index = 0; index < labels.size(); ++index) {
    put_ascii(data, static_cast<std::size_t>(label_offset) + index * 16, 16, labels[index]);
  }
  for (std::size_t index = 0; index < field_data.size(); ++index) {
    data[field_data_offset + index] = field_data[index];
  }
  for (std::size_t index = 0; index < field_indices.size(); ++index) {
    put_u32(data, static_cast<std::size_t>(field_indices_offset) + index * 4, field_indices[index]);
  }
  for (std::size_t index = 0; index < list_indices.size(); ++index) {
    put_u32(data, static_cast<std::size_t>(list_indices_offset) + index * 4, list_indices[index]);
  }
  return data;
}

const Field3* find(const Struct3& value, std::string_view label) { return value.find(label); }

void test_simple_fields() {
  Bytes blob;
  append_u32(blob, 5);
  append_ascii(blob, "hello");
  blob.push_back(std::byte{3});
  append_ascii(blob, "abc");

  const auto data = build("ARE", "V3.2", {"Name", "Tag", "Count"},
                          {{10, 0, 0}, {11, 1, 9}, {5, 2, 7}}, {{0, 0, 3}}, blob, {0, 1, 2}, {});

  const auto file = parse_gff3(data, "synthetic.are");
  CHECK(file.header.file_type == "ARE");
  CHECK(file.header.version == "V3.2");
  CHECK(file.struct_count == 1);
  CHECK(file.root != nullptr);
  CHECK(file.root->type_id == 0);
  CHECK(file.root->fields.size() == 3);

  const auto* name = find(*file.root, "Name");
  CHECK(name != nullptr);
  CHECK(name->type == FieldType::string);
  CHECK(std::get<std::string>(name->value.storage) == "hello");

  const auto* tag = find(*file.root, "Tag");
  CHECK(tag != nullptr);
  CHECK(tag->type == FieldType::resref);
  CHECK(std::get<std::string>(tag->value.storage) == "abc");

  const auto* count = find(*file.root, "Count");
  CHECK(count != nullptr);
  CHECK(count->type == FieldType::int32);
  CHECK(std::get<std::int64_t>(count->value.storage) == 7);
}

void test_locstring() {
  Bytes blob;
  append_u32(blob, 99);  // total size
  append_u32(blob, 42);  // string ref
  append_u32(blob, 2);   // count
  append_u32(blob, 0);
  append_u32(blob, 5);
  append_ascii(blob, "hello");
  append_u32(blob, 1);
  append_u32(blob, 3);
  append_ascii(blob, "ola");

  const auto data = build("ARE", "V3.2", {"Desc"}, {{12, 0, 0}}, {{0, 0, 1}}, blob, {0}, {});

  const auto file = parse_gff3(data);
  const auto* desc = find(*file.root, "Desc");
  CHECK(desc != nullptr);
  CHECK(desc->type == FieldType::locstring);
  const auto& loc = std::get<LocString>(desc->value.storage);
  CHECK(loc.total_size == 99);
  CHECK(loc.string_ref == 42);
  CHECK(loc.strings.size() == 2);
  CHECK(loc.strings.at(0) == "hello");
  CHECK(loc.strings.at(1) == "ola");
}

void test_list_and_nested_struct() {
  const auto data = build("ARE", "V3.2", {"Items", "Value"}, {{15, 0, 0}, {5, 1, 42}},
                          {{0, 0, 1}, {1, 1, 1}}, {}, {}, {1, 1});

  const auto file = parse_gff3(data);
  const auto* items = find(*file.root, "Items");
  CHECK(items != nullptr);
  CHECK(items->type == FieldType::list);
  const auto& list = std::get<std::vector<dao::gff3::StructPtr>>(items->value.storage);
  CHECK(list.size() == 1);
  CHECK(list[0]->type_id == 1);
  const auto* value = find(*list[0], "Value");
  CHECK(value != nullptr);
  CHECK(std::get<std::int64_t>(value->value.storage) == 42);
}

void test_single_field_struct_uses_direct_field_table_index() {
  const auto data = build("UTC", "V3.2", {"Child", "Value"}, {{14, 0, 1}, {5, 1, 42}},
                          {{0, 0, 1}, {1, 1, 1}}, {}, {}, {});

  const auto file = parse_gff3(data, "single-field.utc");
  const auto* child = find(*file.root, "Child");
  CHECK(child != nullptr);
  const auto nested = std::get<dao::gff3::StructPtr>(child->value.storage);
  CHECK(nested != nullptr);
  const auto* value = find(*nested, "Value");
  CHECK(value != nullptr);
  CHECK(std::get<std::int64_t>(value->value.storage) == 42);
}

void test_single_field_struct_rejects_out_of_range_field_index() {
  const auto data = build("UTC", "V3.2", {"Value"}, {{5, 0, 42}}, {{0, 7, 1}}, {}, {}, {});
  try {
    static_cast<void>(parse_gff3(data));
  } catch (const GFF3Error& error) {
    CHECK(std::string_view(error.what()).find("field 7 is out of range") !=
          std::string_view::npos);
    return;
  }
  throw std::runtime_error("expected GFF3Error");
}

void test_duplicate_label_keeps_last_value() {
  const auto data = build("ARE", "V3.2", {"Flag"}, {{5, 0, 1}, {5, 0, 2}}, {{0, 0, 2}}, {}, {0, 1}, {});

  const auto file = parse_gff3(data);
  CHECK(file.root->fields.size() == 1);
  const auto* flag = find(*file.root, "Flag");
  CHECK(flag != nullptr);
  CHECK(std::get<std::int64_t>(flag->value.storage) == 2);
}

void test_unsupported_version() {
  const auto data = build("ARE", "V4.0", {"Count"}, {{5, 0, 1}}, {{0, 0, 1}}, {}, {0}, {});
  try {
    (void)parse_gff3(data);
  } catch (const GFF3Error& error) {
    CHECK(std::string_view(error.what()).find("unsupported GFF3 version") != std::string_view::npos);
    return;
  }
  throw std::runtime_error("expected GFF3Error");
}

void test_struct_count_mismatch() {
  auto data = build("ARE", "V3.2", {"Count"}, {{5, 0, 1}}, {{0, 0, 1}}, {}, {0}, {});
  put_u32(data, 12, 9);
  try {
    (void)parse_gff3(data);
  } catch (const GFF3Error& error) {
    CHECK(std::string_view(error.what()).find("struct count") != std::string_view::npos);
    return;
  }
  throw std::runtime_error("expected GFF3Error");
}

void test_truncated_string() {
  Bytes blob;
  append_u32(blob, 100);
  append_ascii(blob, "hi");
  const auto data = build("ARE", "V3.2", {"Name"}, {{10, 0, 0}}, {{0, 0, 1}}, blob, {0}, {});
  try {
    (void)parse_gff3(data);
  } catch (const GFF3Error& error) {
    CHECK(std::string_view(error.what()).find("truncated") != std::string_view::npos);
    return;
  }
  throw std::runtime_error("expected GFF3Error");
}

}  // namespace

int main() {
  const std::pair<std::string_view, void (*)()> tests[] = {
      {"simple_fields", test_simple_fields},
      {"locstring", test_locstring},
      {"list_and_nested_struct", test_list_and_nested_struct},
      {"single_field_struct_uses_direct_field_table_index",
       test_single_field_struct_uses_direct_field_table_index},
      {"single_field_struct_rejects_out_of_range_field_index",
       test_single_field_struct_rejects_out_of_range_field_index},
      {"duplicate_label_keeps_last_value", test_duplicate_label_keeps_last_value},
      {"unsupported_version", test_unsupported_version},
      {"struct_count_mismatch", test_struct_count_mismatch},
      {"truncated_string", test_truncated_string},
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
