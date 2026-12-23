#include "dao/gff4/gff4.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/bytes.hpp"

namespace dao::gff4 {
namespace {

constexpr std::size_t kHeaderSize = 0x1C;
constexpr std::size_t kTemplateSize = 16;
constexpr std::size_t kFieldSize = 12;
constexpr std::uint32_t kNoOffset = 0xFFFFFFFFU;

[[nodiscard]] std::string ascii_copy(std::span<const std::byte> data) {
  std::string out;
  out.reserve(data.size());
  for (const auto value : data) {
    out.push_back(std::to_integer<char>(value));
  }
  return out;
}

[[nodiscard]] std::uint32_t read_u32be(std::span<const std::byte> data, std::size_t offset) {
  return (static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[offset])) << 24) |
         (static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[offset + 1])) << 16) |
         (static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[offset + 2])) << 8) |
         static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[offset + 3]));
}

struct HeaderAndTemplates {
  GFF4Header header;
  std::vector<StructTemplate> templates;
};

[[nodiscard]] HeaderAndTemplates parse(std::span<const std::byte> data) {
  if (data.size() < kHeaderSize) {
    throw GFF4Error("file is shorter than a GFF4 header");
  }
  const ByteReader reader(data);
  if (std::string_view(reinterpret_cast<const char*>(data.data()), 4) != "GFF ") {
    throw GFF4Error("missing GFF signature");
  }
  const auto signature = ascii_copy(data.subspan(4, 4));
  if (signature != "V4.0" && signature != "V4.1") {
    throw GFF4Error("unsupported GFF version: " + signature);
  }
  if (signature == "V4.1") {
    throw GFF4Error("GFF V4.1 shared strings are not supported yet");
  }

  HeaderAndTemplates result;
  result.header.signature = signature;
  result.header.platform = ascii_copy(data.subspan(8, 4));
  result.header.file_type = ascii_copy(data.subspan(12, 4));
  result.header.type_version = ascii_copy(data.subspan(16, 4));
  result.header.struct_count = reader.u32le(0x14);
  result.header.data_offset = reader.u32le(0x18);

  if (result.header.struct_count == 0) {
    throw GFF4Error("GFF4 declares no struct templates");
  }
  if (result.header.data_offset < kHeaderSize || result.header.data_offset > data.size()) {
    throw GFF4Error("data offset 0x" + std::to_string(result.header.data_offset) +
                    " is outside the file");
  }

  const auto end =
      static_cast<std::uint64_t>(kHeaderSize) + result.header.struct_count * kTemplateSize;
  if (end > data.size()) {
    throw GFF4Error("struct template array exceeds file size");
  }

  result.templates.reserve(result.header.struct_count);
  for (std::uint32_t index = 0; index < result.header.struct_count; ++index) {
    const auto base = kHeaderSize + static_cast<std::size_t>(index) * kTemplateSize;
    StructTemplate structure;
    structure.index = index;
    structure.label = read_u32be(data, base);
    const auto field_count = reader.u32le(base + 4);
    const auto field_offset = reader.u32le(base + 8);
    structure.size = reader.u32le(base + 12);

    if (field_count != 0 && field_offset == kNoOffset) {
      throw GFF4Error("template " + std::to_string(index) + " has fields but no field offset");
    }
    if (field_count != 0) {
      const auto field_end =
          static_cast<std::uint64_t>(field_offset) + static_cast<std::uint64_t>(field_count) * kFieldSize;
      if (field_end > data.size()) {
        throw GFF4Error("field declarations of template " + std::to_string(index) +
                        " exceed file size");
      }
      structure.fields.reserve(field_count);
      for (std::uint32_t position = 0; position < field_count; ++position) {
        const auto field_base = static_cast<std::size_t>(field_offset) + position * kFieldSize;
        const auto type_and_flags = reader.u32le(field_base + 4);
        FieldDeclaration field;
        field.label = reader.u32le(field_base);
        field.type = static_cast<std::uint16_t>(type_and_flags & 0xFFFFU);
        field.flags = static_cast<std::uint16_t>((type_and_flags >> 16) & 0xFFFFU);
        field.offset = reader.u32le(field_base + 8);
        structure.fields.push_back(field);
      }
    }
    result.templates.push_back(std::move(structure));
  }
  return result;
}

constexpr std::size_t kGenericSize = 8;
// A struct field adds one level and a generic element adds two. The deepest
// value in the retail installation is 37 (model hierarchies in
// ``packages/core/data/modelhierarchies.erf``); the limit is a guard against
// cyclic references, not a format limit.
constexpr int kMaxDepth = 64;

[[nodiscard]] std::string hex_offset(std::size_t value) {
  std::ostringstream stream;
  stream << "0x" << std::hex << std::uppercase << value;
  return stream.str();
}

void append_utf8(std::string& out, std::uint32_t code_point) {
  if (code_point <= 0x7F) {
    out.push_back(static_cast<char>(code_point));
  } else if (code_point <= 0x7FF) {
    out.push_back(static_cast<char>(0xC0 | (code_point >> 6)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else if (code_point <= 0xFFFF) {
    out.push_back(static_cast<char>(0xE0 | (code_point >> 12)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (code_point >> 18)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  }
}

[[nodiscard]] std::string utf16le_to_utf8(std::span<const std::byte> bytes) {
  const auto unit_at = [&bytes](std::size_t index) {
    return static_cast<std::uint16_t>(
        std::to_integer<std::uint16_t>(bytes[index * 2]) |
        (static_cast<std::uint16_t>(std::to_integer<std::uint16_t>(bytes[index * 2 + 1])) << 8));
  };
  const std::size_t count = bytes.size() / 2;
  std::string out;
  out.reserve(count);
  for (std::size_t index = 0; index < count; ++index) {
    const auto unit = unit_at(index);
    std::uint32_t code_point = 0;
    if (unit >= 0xD800 && unit <= 0xDBFF) {
      if (index + 1 < count) {
        const auto low = unit_at(index + 1);
        if (low >= 0xDC00 && low <= 0xDFFF) {
          code_point = 0x10000 + ((static_cast<std::uint32_t>(unit) - 0xD800) << 10) +
                       (static_cast<std::uint32_t>(low) - 0xDC00);
          ++index;
        } else {
          code_point = 0xFFFD;
        }
      } else {
        code_point = 0xFFFD;
      }
    } else if (unit >= 0xDC00 && unit <= 0xDFFF) {
      code_point = 0xFFFD;
    } else {
      code_point = unit;
    }
    append_utf8(out, code_point);
  }
  return out;
}

[[nodiscard]] std::string ascii_replace(std::span<const std::byte> bytes) {
  std::string out;
  out.reserve(bytes.size());
  for (const auto value : bytes) {
    const auto character = std::to_integer<unsigned char>(value);
    if (character < 0x80) {
      out.push_back(static_cast<char>(character));
    } else {
      out.append("\xEF\xBF\xBD");
    }
  }
  return out;
}

[[nodiscard]] std::optional<std::size_t> type_size(std::uint16_t type) noexcept {
  switch (type) {
    case 0:
    case 1:
      return 1;
    case 2:
    case 3:
      return 2;
    case 4:
    case 5:
    case 8:
    case 18:
      return 4;
    case 6:
    case 7:
    case 9:
      return 8;
    case 10:
      return 12;
    case 12:
    case 13:
    case 15:
      return 16;
    case 16:
      return 64;
    default:
      return std::nullopt;
  }
}

class Reader {
 public:
  Reader(std::span<const std::byte> data, const GFF4Header& header,
         const std::vector<StructTemplate>& templates, std::uint32_t max_elements)
      : data_(data),
        reader_(data),
        header_(header),
        templates_(templates),
        max_elements_(max_elements) {}

  [[nodiscard]] Struct4Ptr struct_at(std::int32_t template_index, std::size_t position, int depth,
                                     const LabelSet* include, const LabelSet& skip) const {
    if (depth > kMaxDepth) {
      throw GFF4Error("struct nesting exceeds the depth limit");
    }
    const auto& structure = template_at(template_index);
    auto result = std::make_shared<Struct4>();
    result->template_index = template_index;
    result->label = structure.label;
    result->label_tag = label_tag(structure.label);
    result->position = static_cast<std::uint32_t>(position);
    result->fields.reserve(structure.fields.size());
    for (const auto& field : structure.fields) {
      if (include != nullptr && include->find(field.label) == include->end()) {
        continue;
      }
      if (skip.find(field.label) != skip.end()) {
        continue;
      }
      const auto absolute = position + field.offset;
      FieldValue4 value;
      value.label = field.label;
      value.label_tag = label_tag(field.label);
      value.label_name = known_field_label(field.label);
      value.type = field.type;
      if (field.type == static_cast<std::uint16_t>(FieldType::generic)) {
        value.type_name = "generic";
        value.is_list = field.is_list();
        value.value = generic_struct(field, absolute, depth + 1, skip);
      } else if (field.is_struct()) {
        value.type_name = "struct";
        value.is_list = field.is_list();
        value.value = struct_field(field, absolute, depth + 1, skip);
      } else {
        value.type_name = type_name_string(field.type);
        auto decoded = scalar_field(field, absolute);
        value.value = std::move(decoded.first);
        value.is_list = decoded.second;
      }
      result->fields.push_back(std::move(value));
    }
    return result;
  }

 private:
  [[nodiscard]] const StructTemplate& template_at(std::int32_t index) const {
    if (index < 0 || static_cast<std::size_t>(index) >= templates_.size()) {
      throw GFF4Error("struct template index out of range: " + std::to_string(index));
    }
    return templates_[static_cast<std::size_t>(index)];
  }

  [[nodiscard]] std::size_t data_offset() const noexcept {
    return static_cast<std::size_t>(header_.data_offset);
  }

  void require(std::size_t position, std::size_t count, std::string_view what) const {
    if (position > data_.size() || count > data_.size() - position) {
      throw GFF4Error(std::string(what) + " at " + hex_offset(position) + " exceeds file size");
    }
  }

  [[nodiscard]] std::uint64_t read_le(std::size_t position, std::size_t size) const {
    require(position, size, "integer");
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < size; ++index) {
      value |= static_cast<std::uint64_t>(std::to_integer<unsigned char>(data_[position + index]))
               << (8 * index);
    }
    return value;
  }

  [[nodiscard]] std::optional<std::size_t> resolve(std::size_t position,
                                                   bool is_reference) const {
    if (!is_reference) {
      return position;
    }
    const auto relative = reader_.u32le(position);
    if (relative == kNoOffset) {
      return std::nullopt;
    }
    return data_offset() + relative;
  }

  [[nodiscard]] std::string read_string(std::size_t position) const {
    const auto length = reader_.u32le(position);
    const std::size_t start = position + 4;
    const auto byte_count = static_cast<std::size_t>(length) * 2;
    require(start, byte_count, "string");
    return utf16le_to_utf8(data_.subspan(start, byte_count));
  }

  [[nodiscard]] std::string read_ascii(std::size_t position) const {
    const auto length = reader_.u32le(position);
    const std::size_t start = position + 4;
    require(start, length, "ASCII string");
    return ascii_replace(data_.subspan(start, length));
  }

  [[nodiscard]] Value4 scalar(const FieldDeclaration& field, std::size_t position,
                              bool direct) const {
    switch (field.type) {
      case static_cast<std::uint16_t>(FieldType::string): {
        Value4 value;
        value.kind = ValueKind::text;
        if (direct) {
          value.text = read_string(position);
        } else {
          const auto relative = reader_.u32le(position);
          if (relative != kNoOffset) {
            value.text = read_string(data_offset() + relative);
          }
        }
        return value;
      }
      case static_cast<std::uint16_t>(FieldType::ascii_string): {
        Value4 value;
        value.kind = ValueKind::text;
        value.text = read_ascii(position);
        return value;
      }
      case static_cast<std::uint16_t>(FieldType::tlkstring): {
        Value4 value;
        value.kind = ValueKind::tlk;
        value.strref = reader_.u32le(position);
        // Fixed tlkString fields are 8 bytes: talk-table id followed by a
        // data-relative pointer to the UTF-16 string (0xFFFFFFFF means none).
        const auto relative = reader_.u32le(position + 4);
        if (relative != 0 && relative != 0xFFFFFFFFu) {
          value.text = read_string(data_offset() + relative);
        }
        return value;
      }
      default:
        break;
    }

    const auto size = type_size(field.type);
    if (!size) {
      throw GFF4Error("unsupported scalar type " + std::to_string(field.type) + " (" +
                      type_name_string(field.type) + ")");
    }

    if (field.type == static_cast<std::uint16_t>(FieldType::nds_fixed)) {
      const auto raw = static_cast<std::uint32_t>(read_le(position, *size));
      Value4 value;
      value.kind = ValueKind::number;
      value.number = static_cast<double>(static_cast<std::int32_t>(raw)) / 65536.0;
      return value;
    }

    if (field.type == static_cast<std::uint16_t>(FieldType::float32)) {
      Value4 value;
      value.kind = ValueKind::number;
      value.number = static_cast<double>(std::bit_cast<float>(static_cast<std::uint32_t>(
          read_le(position, *size))));
      return value;
    }

    if (field.type == static_cast<std::uint16_t>(FieldType::float64)) {
      Value4 value;
      value.kind = ValueKind::number;
      value.number = std::bit_cast<double>(read_le(position, *size));
      return value;
    }

    if (field.type == static_cast<std::uint16_t>(FieldType::vector3f) ||
        field.type == static_cast<std::uint16_t>(FieldType::vector4f) ||
        field.type == static_cast<std::uint16_t>(FieldType::quaternionf) ||
        field.type == static_cast<std::uint16_t>(FieldType::color4f) ||
        field.type == static_cast<std::uint16_t>(FieldType::matrix4x4f)) {
      Value4 value;
      value.kind = ValueKind::numbers;
      const std::size_t count = *size / 4;
      value.numbers.reserve(count);
      for (std::size_t index = 0; index < count; ++index) {
        const auto raw = static_cast<std::uint32_t>(read_le(position + index * 4, 4));
        value.numbers.push_back(static_cast<double>(std::bit_cast<float>(raw)));
      }
      return value;
    }

    const auto raw = read_le(position, *size);
    Value4 value;
    value.kind = ValueKind::integer;
    switch (field.type) {
      case static_cast<std::uint16_t>(FieldType::sint8):
      case static_cast<std::uint16_t>(FieldType::sint16):
      case static_cast<std::uint16_t>(FieldType::sint32): {
        const auto shift = static_cast<unsigned>(64 - (*size) * 8);
        value.integer = static_cast<std::int64_t>(raw << shift) >> shift;
        break;
      }
      case static_cast<std::uint16_t>(FieldType::sint64):
        value.integer = std::bit_cast<std::int64_t>(raw);
        break;
      case static_cast<std::uint16_t>(FieldType::uint64):
        value.integer = std::bit_cast<std::int64_t>(raw);
        break;
      default:
        value.integer = static_cast<std::int64_t>(raw);
        break;
    }
    return value;
  }

  [[nodiscard]] Value4 struct_field(const FieldDeclaration& field, std::size_t absolute, int depth,
                                    const LabelSet& skip) const {
    const auto template_index = static_cast<std::int32_t>(field.type);
    if (field.is_list()) {
      Value4 list;
      list.kind = ValueKind::list;
      const auto position = resolve(absolute, field.is_reference());
      if (!position) {
        return list;
      }
      std::size_t block = 0;
      if (field.is_reference()) {
        // A reference list points directly at the count-prefixed block; each
        // element is itself a relative pointer. Generic reference lists use
        // the same single indirection.
        block = *position;
      } else {
        // An inline list stores a relative pointer to the count-prefixed
        // block, whose elements follow in place.
        const auto relative = reader_.u32le(*position);
        if (relative == kNoOffset) {
          return list;
        }
        block = data_offset() + relative;
      }
      const auto count = reader_.u32le(block);
      if (count > max_elements_) {
        throw GFF4Error("list with " + std::to_string(count) + " elements exceeds the element limit");
      }
      const std::size_t start = block + 4;
      const auto& structure = template_at(template_index);
      const std::size_t element_size = field.is_reference() ? 4 : structure.size;
      list.list.reserve(count);
      for (std::uint32_t index = 0; index < count; ++index) {
        const std::size_t element = start + static_cast<std::size_t>(index) * element_size;
        const auto target = resolve(element, field.is_reference());
        if (!target) {
          list.list.emplace_back();
        } else {
          Value4 item;
          item.kind = ValueKind::struct_value;
          item.structure = struct_at(template_index, *target, depth, nullptr, skip);
          list.list.push_back(std::move(item));
        }
      }
      return list;
    }
    const auto target = resolve(absolute, field.is_reference());
    if (!target) {
      return Value4{};
    }
    Value4 item;
    item.kind = ValueKind::struct_value;
    item.structure = struct_at(template_index, *target, depth, nullptr, skip);
    return item;
  }

  [[nodiscard]] std::pair<Value4, bool> scalar_field(const FieldDeclaration& field,
                                                     std::size_t absolute) const {
    if (field.is_list()) {
      Value4 list;
      list.kind = ValueKind::list;
      const auto position = resolve(absolute, field.is_reference());
      if (!position) {
        return {std::move(list), true};
      }
      std::size_t block = 0;
      if (field.is_reference()) {
        block = *position;
      } else {
        const auto relative = reader_.u32le(*position);
        if (relative == kNoOffset) {
          return {std::move(list), true};
        }
        block = data_offset() + relative;
      }
      const auto count = reader_.u32le(block);
      if (count > max_elements_) {
        throw GFF4Error("list with " + std::to_string(count) + " elements exceeds the element limit");
      }
      std::size_t size = 0;
      if (field.type == static_cast<std::uint16_t>(FieldType::string)) {
        size = 4;
      } else if (field.type == static_cast<std::uint16_t>(FieldType::tlkstring) ||
                 field.type == static_cast<std::uint16_t>(FieldType::ascii_string)) {
        throw GFF4Error("unsupported list element type " + std::to_string(field.type) + " (" +
                        type_name_string(field.type) + ")");
      } else {
        const auto resolved = type_size(field.type);
        if (!resolved) {
          throw GFF4Error("unsupported list element type " + std::to_string(field.type) + " (" +
                          type_name_string(field.type) + ")");
        }
        size = *resolved;
      }
      const std::size_t start = block + 4;
      require(start, static_cast<std::size_t>(count) * size, "list data");
      list.list.reserve(count);
      for (std::uint32_t index = 0; index < count; ++index) {
        list.list.push_back(scalar(field, start + static_cast<std::size_t>(index) * size, false));
      }
      return {std::move(list), true};
    }
    const auto position = resolve(absolute, field.is_reference());
    if (!position) {
      return {Value4{}, false};
    }
    return {scalar(field, *position, false), false};
  }

  [[nodiscard]] Value4 generic_struct(const FieldDeclaration& field, std::size_t absolute, int depth,
                                      const LabelSet& skip) const {
    if (depth > kMaxDepth) {
      throw GFF4Error("generic nesting exceeds the depth limit");
    }
    auto result = std::make_shared<Struct4>();
    result->template_index = -1;
    result->label = 0;
    result->label_tag = std::nullopt;
    result->position = 0;
    std::size_t start = absolute;
    std::uint32_t count = 1;
    if (field.is_list()) {
      const auto position = resolve(absolute, true);
      if (!position) {
        Value4 value;
        value.kind = ValueKind::struct_value;
        value.structure = result;
        return value;
      }
      count = reader_.u32le(*position);
      if (count > max_elements_) {
        throw GFF4Error("generic list with " + std::to_string(count) +
                        " elements exceeds the element limit");
      }
      start = *position + 4;
    }
    result->fields.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
      const std::size_t element = start + static_cast<std::size_t>(index) * kGenericSize;
      const auto type_and_flags = reader_.u32le(element);
      const auto element_type = static_cast<std::uint16_t>(type_and_flags & 0xFFFFU);
      const auto element_flags = static_cast<std::uint16_t>((type_and_flags >> 16) & 0xFFFFU);
      std::size_t data_position = element + 4;
      FieldValue4 value;
      value.label = index;
      value.label_tag = std::nullopt;
      value.type = element_type;
      value.is_list = (element_flags & kFlagList) != 0;
      if (field.is_reference()) {
        const auto relative = reader_.u32le(data_position);
        if (relative == kNoOffset) {
          value.type_name = type_name_string(element_type);
          result->fields.push_back(std::move(value));
          continue;
        }
        data_position = data_offset() + relative;
      }
      FieldDeclaration declaration;
      declaration.label = index;
      declaration.type = element_type;
      declaration.flags = element_flags;
      declaration.offset = 0;
      if (declaration.is_struct()) {
        value.type_name = "struct";
        value.value = struct_field(declaration, data_position, depth + 1, skip);
      } else {
        value.type_name = type_name_string(element_type);
        value.value = scalar(declaration, data_position, true);
      }
      result->fields.push_back(std::move(value));
    }
    Value4 value;
    value.kind = ValueKind::struct_value;
    value.structure = result;
    return value;
  }

  std::span<const std::byte> data_;
  ByteReader reader_;
  const GFF4Header& header_;
  const std::vector<StructTemplate>& templates_;
  std::uint32_t max_elements_ = 100'000;
};

[[nodiscard]] std::vector<std::byte> read_file_bytes(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw GFF4Error("cannot open " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto end = stream.tellg();
  if (end < 0) {
    throw GFF4Error("cannot determine the size of " + path.string());
  }
  std::vector<std::byte> data(static_cast<std::size_t>(end));
  stream.seekg(0, std::ios::beg);
  if (!data.empty()) {
    stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!stream) {
      throw GFF4Error("short read for " + path.string());
    }
  }
  return data;
}

}  // namespace

std::string_view to_string(FieldType type) noexcept {
  switch (type) {
    case FieldType::uint8:
      return "uint8";
    case FieldType::sint8:
      return "sint8";
    case FieldType::uint16:
      return "uint16";
    case FieldType::sint16:
      return "sint16";
    case FieldType::uint32:
      return "uint32";
    case FieldType::sint32:
      return "sint32";
    case FieldType::uint64:
      return "uint64";
    case FieldType::sint64:
      return "sint64";
    case FieldType::float32:
      return "float32";
    case FieldType::float64:
      return "float64";
    case FieldType::vector3f:
      return "vector3f";
    case FieldType::vector4f:
      return "vector4f";
    case FieldType::quaternionf:
      return "quaternionf";
    case FieldType::string:
      return "string";
    case FieldType::color4f:
      return "color4f";
    case FieldType::matrix4x4f:
      return "matrix4x4f";
    case FieldType::tlkstring:
      return "tlkstring";
    case FieldType::nds_fixed:
      return "nds_fixed";
    case FieldType::ascii_string:
      return "ascii_string";
    case FieldType::struct_value:
      return "struct";
    case FieldType::generic:
      return "generic";
  }
  return "unknown";
}

std::string_view type_name(std::uint16_t type) noexcept {
  return to_string(static_cast<FieldType>(type));
}

std::string type_name_string(std::uint16_t type) {
  const auto name = type_name(type);
  if (name == "unknown") {
    return "unknown_" + std::to_string(type);
  }
  return std::string(name);
}

std::optional<std::string> label_tag(std::uint32_t label) {
  std::string tag;
  tag.reserve(4);
  for (int shift = 24; shift >= 0; shift -= 8) {
    const auto character = static_cast<unsigned char>((label >> shift) & 0xFFU);
    if (character < 32 || character >= 127) {
      return std::nullopt;
    }
    tag.push_back(static_cast<char>(character));
  }
  return tag;
}

std::optional<std::string_view> known_field_label(std::uint32_t label) noexcept {
  switch (label) {
    case 3290:
      return "RimTreeRootNode";
    case 3291:
      return "RimTreeRimList";
    case 3292:
      return "RimTreeChildList";
    case 3293:
      return "RimTreeNodeTag";
    case 3294:
      return "RimTreeNodeResRef";
    case 17000:
      return "ScriptVarTable";
    case 17001:
      return "ScriptVarTableName";
    case 17002:
      return "ScriptVarTableType";
    case 17003:
      return "ScriptVarTableValue";
    case 17100:
      return "CampaignCIFEntryAreaList";
    case 17101:
      return "CampaignCIFEntryArea";
    case 17102:
      return "CampaignCIFEntryPosition";
    case 17103:
      return "CampaignCIFEntryOrientation";
    case 17104:
      return "CampaignCIFEntryScript";
    case 17105:
      return "CampaignCIFEntryClientScript";
    case 17106:
      return "CampaignCIFDisplayNameENUS";
    case 17107:
      return "CampaignCIFDisplayNameFRFR";
    case 17108:
      return "CampaignCIFDisplayNameDEDE";
    case 17109:
      return "CampaignCIFDisplayNamePLPL";
    case 17110:
      return "CampaignCIFDisplayNameRURU";
    case 17111:
      return "CampaignCIFDisplayNameITIT";
    case 17112:
      return "CampaignCIFDisplayNameESES";
    case 17113:
      return "CampaignCIFDisplayNameHUHU";
    case 17114:
      return "CampaignCIFDisplayNameCSCZ";
    case 17115:
      return "CampaignCIFDescriptionENUS";
    case 17116:
      return "CampaignCIFDescriptionFRFR";
    case 17117:
      return "CampaignCIFDescriptionDEDE";
    case 17118:
      return "CampaignCIFDescriptionPLPL";
    case 17119:
      return "CampaignCIFDescriptionRURU";
    case 17120:
      return "CampaignCIFDescriptionITIT";
    case 17121:
      return "CampaignCIFDescriptionESES";
    case 17122:
      return "CampaignCIFDescriptionHUHU";
    case 17123:
      return "CampaignCIFDescriptionCSCZ";
    case 17124:
      return "CampaignCIFPackagesList";
    default:
      return std::nullopt;
  }
}

GFF4Structure parse_gff4_structure(std::span<const std::byte> data, std::string source) {
  auto parsed = parse(data);
  GFF4Structure result;
  result.source = std::move(source);
  result.header = std::move(parsed.header);
  result.templates = std::move(parsed.templates);
  return result;
}

GFF4Structure read_gff4_structure(const std::filesystem::path& path) {
  const auto data = read_file_bytes(path);
  return parse_gff4_structure(data, path.string());
}

const FieldValue4* Struct4::get(std::uint32_t field_label) const noexcept {
  for (const auto& field : fields) {
    if (field.label == field_label) {
      return &field;
    }
  }
  return nullptr;
}

const StructTemplate& GFF4File::template_by_index(std::int32_t index) const {
  if (index < 0 || static_cast<std::size_t>(index) >= templates.size()) {
    throw GFF4Error("struct template index out of range: " + std::to_string(index));
  }
  return templates[static_cast<std::size_t>(index)];
}

std::optional<RawList> locate_list(std::span<const std::byte> data, const GFF4File& document,
                                   const Struct4& structure, std::uint32_t label,
                                   std::uint32_t max_elements) {
  if (structure.template_index < 0) {
    return std::nullopt;
  }
  const auto& structure_template = document.template_by_index(structure.template_index);
  const FieldDeclaration* field = nullptr;
  for (const auto& candidate : structure_template.fields) {
    if (candidate.label == label) {
      field = &candidate;
      break;
    }
  }
  if (field == nullptr || !field->is_list()) {
    return std::nullopt;
  }

  const ByteReader reader(data);
  const std::size_t absolute = static_cast<std::size_t>(structure.position) + field->offset;
  // Both inline and reference lists store a relative pointer to a
  // count-prefixed block at the field position. They differ only in how the
  // elements inside the block are encoded (inline vs relative pointers).
  const auto relative = reader.u32le(absolute);
  if (relative == kNoOffset) {
    return std::nullopt;
  }
  const std::size_t block = static_cast<std::size_t>(document.header.data_offset) + relative;
  const auto count = reader.u32le(block);
  if (count > max_elements) {
    throw GFF4Error("list with " + std::to_string(count) + " elements exceeds the caller limit");
  }

  std::size_t element_size = 0;
  if (field->type == static_cast<std::uint16_t>(FieldType::generic)) {
    element_size = kGenericSize;
  } else if (field->is_struct()) {
    element_size = field->is_reference()
                       ? 4
                       : document.template_by_index(static_cast<std::int32_t>(field->type)).size;
  } else if (field->type == static_cast<std::uint16_t>(FieldType::string)) {
    element_size = 4;
  } else {
    const auto resolved = type_size(field->type);
    if (!resolved) {
      throw GFF4Error("unsupported list element type " + std::to_string(field->type) + " (" +
                      type_name_string(field->type) + ")");
    }
    element_size = *resolved;
  }

  const std::size_t start = block + 4;
  if (start > data.size() || count > (data.size() - start) / element_size) {
    throw GFF4Error("list data exceeds file size");
  }
  RawList result;
  result.label = label;
  result.element_type = field->type;
  result.element_size = element_size;
  result.count = count;
  result.offset = start;
  result.is_struct = field->is_struct();
  result.is_reference = field->is_reference();
  return result;
}

GFF4File parse_gff4_selected(std::span<const std::byte> data, const LabelSet* include,
                             const LabelSet& skip, std::string source,
                             std::uint32_t max_elements) {
  auto parsed = parse(data);
  GFF4File result;
  result.source = std::move(source);
  result.header = std::move(parsed.header);
  result.templates = std::move(parsed.templates);
  const Reader reader(data, result.header, result.templates, max_elements);
  result.top_level = reader.struct_at(0, result.header.data_offset, 0, include, skip);
  return result;
}

GFF4File parse_gff4(std::span<const std::byte> data, std::string source,
                    std::uint32_t max_elements) {
  return parse_gff4_selected(data, nullptr, {}, std::move(source), max_elements);
}

GFF4File read_gff4(const std::filesystem::path& path) {
  const auto data = read_file_bytes(path);
  return parse_gff4(data, path.string());
}

GFF4File read_gff4_selected(const std::filesystem::path& path, const LabelSet* include,
                            const LabelSet& skip) {
  const auto data = read_file_bytes(path);
  return parse_gff4_selected(data, include, skip, path.string());
}

}  // namespace dao::gff4
