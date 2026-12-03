#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/world/area_templates.hpp"

namespace {

using Bytes = std::vector<std::byte>;
using dao::world::AreaTemplateError;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                  \
    }                                                                                           \
  } while (false)

void put_u32(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (index * 8)) & 0xFF);
  }
}

void append_u32(Bytes& data, std::uint32_t value) {
  const auto offset = data.size();
  data.resize(offset + 4);
  put_u32(data, offset, value);
}

void append_text(Bytes& data, std::string_view value) {
  for (const auto character : value) {
    data.push_back(static_cast<std::byte>(static_cast<unsigned char>(character)));
  }
}

void put_text(Bytes& data, std::size_t offset, std::size_t capacity, std::string_view value) {
  const auto length = std::min(capacity, value.size());
  for (std::size_t index = 0; index < length; ++index) {
    data[offset + index] = static_cast<std::byte>(static_cast<unsigned char>(value[index]));
  }
}

Bytes build_template(std::string_view file_type = "UTC") {
  constexpr std::size_t kHeaderSize = 56;
  constexpr std::size_t kStructOffset = kHeaderSize;
  constexpr std::size_t kFieldOffset = kStructOffset + 12;
  constexpr std::size_t kLabelOffset = kFieldOffset + 3 * 12;
  constexpr std::size_t kFieldDataOffset = kLabelOffset + 3 * 16;

  Bytes field_data;
  const auto resref_offset = static_cast<std::uint32_t>(field_data.size());
  field_data.push_back(std::byte{15});
  append_text(field_data, "sample_creature");
  const auto tag_offset = static_cast<std::uint32_t>(field_data.size());
  append_u32(field_data, 10);
  append_text(field_data, "sample_tag");
  const auto loc_name_offset = static_cast<std::uint32_t>(field_data.size());
  append_u32(field_data, 0);  // total size
  append_u32(field_data, 1234);
  append_u32(field_data, 0);  // inline string count

  const auto field_indices_offset = kFieldDataOffset + field_data.size();
  const auto list_indices_offset = field_indices_offset + 3 * 4;
  Bytes data(list_indices_offset, std::byte{0});
  put_text(data, 0, 4, std::string(file_type) + " ");
  put_text(data, 4, 4, "V3.2");
  put_u32(data, 8, kStructOffset);
  put_u32(data, 12, 1);
  put_u32(data, 16, kFieldOffset);
  put_u32(data, 20, 3);
  put_u32(data, 24, kLabelOffset);
  put_u32(data, 28, 3);
  put_u32(data, 32, kFieldDataOffset);
  put_u32(data, 36, static_cast<std::uint32_t>(field_data.size()));
  put_u32(data, 40, static_cast<std::uint32_t>(field_indices_offset));
  put_u32(data, 44, 3 * 4);
  put_u32(data, 48, static_cast<std::uint32_t>(list_indices_offset));
  put_u32(data, 52, 0);

  put_u32(data, kStructOffset, 0xFFFFFFFF);
  put_u32(data, kStructOffset + 4, 0);
  put_u32(data, kStructOffset + 8, 3);

  const std::uint32_t fields[] = {11, 0, resref_offset, 10, 1, tag_offset, 12, 2,
                                  loc_name_offset};
  for (std::size_t index = 0; index < 9; ++index) {
    put_u32(data, kFieldOffset + index * 4, fields[index]);
  }
  const std::string_view labels[] = {"TemplateResRef", "Tag", "LocName"};
  for (std::size_t index = 0; index < 3; ++index) {
    put_text(data, kLabelOffset + index * 16, 16, labels[index]);
  }
  for (std::uint32_t index = 0; index < 3; ++index) {
    put_u32(data, field_indices_offset + index * 4, index);
  }
  std::copy(field_data.begin(), field_data.end(), data.begin() + kFieldDataOffset);
  return data;
}

void test_extracts_template_fields() {
  const auto bytes = build_template();
  const auto value = dao::world::read_area_template_bytes(bytes, {}, "sample.utc");
  CHECK(value.file_type == "UTC");
  CHECK(value.version == "V3.2");
  CHECK(value.struct_count == 1);
  CHECK(value.template_resref.value() == "sample_creature");
  CHECK(value.tag.value() == "sample_tag");
  CHECK(value.loc_name.has_value());
  CHECK(value.loc_name->string_ref == 1234);
  CHECK(value.loc_name->strings.empty());
  CHECK(!value.description.has_value());
  CHECK(!value.conversation.has_value());
}

void test_template_tree_digest_is_stable() {
  const auto value = dao::world::read_area_template_bytes(build_template(), {}, "sample.utc");
  CHECK(dao::world::template_digest(value) == 0xBFCAF05AA82C2FF0ULL);
}

void test_rejects_mismatched_resource_type() {
  bool rejected = false;
  try {
    static_cast<void>(dao::world::read_area_template_bytes(build_template(), {}, "sample.utp"));
  } catch (const AreaTemplateError& error) {
    rejected = std::string_view(error.what()).find("type mismatch") != std::string_view::npos;
  }
  CHECK(rejected);
}

void test_rejects_non_template_gff3() {
  bool rejected = false;
  try {
    static_cast<void>(dao::world::read_area_template_bytes(build_template("ARE")));
  } catch (const AreaTemplateError& error) {
    rejected = std::string_view(error.what()).find("unsupported area template type") !=
               std::string_view::npos;
  }
  CHECK(rejected);
}

}  // namespace

int main() {
  try {
    test_extracts_template_fields();
    test_template_tree_digest_is_stable();
    test_rejects_mismatched_resource_type();
    test_rejects_non_template_gff3();
    std::cout << "area template tests passed\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "area template tests failed: " << error.what() << '\n';
    return 1;
  }
}
