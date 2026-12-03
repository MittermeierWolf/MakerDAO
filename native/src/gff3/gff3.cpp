#include "dao/gff3/gff3.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/bytes.hpp"

namespace dao::gff3 {
namespace {

constexpr std::size_t kHeaderSize = 56;
constexpr std::size_t kStructSize = 12;
constexpr std::size_t kFieldSize = 12;
constexpr std::size_t kLabelSize = 16;
constexpr std::uint32_t kMaxDepth = 64;

struct StructEntry {
  std::uint32_t type_id = 0;
  std::uint32_t data_offset = 0;
  std::uint32_t field_count = 0;
};

struct FieldEntry {
  std::uint32_t type_id = 0;
  std::uint32_t label_id = 0;
  std::uint32_t value = 0;
};

[[nodiscard]] std::string latin1(std::span<const std::byte> bytes) {
  std::string out;
  out.reserve(bytes.size());
  for (const auto value : bytes) {
    out.push_back(std::to_integer<char>(value));
  }
  return out;
}

[[nodiscard]] std::string decode_fixed(std::span<const std::byte> data, std::size_t offset,
                                       std::size_t size) {
  std::string out;
  if (offset >= data.size()) {
    return out;
  }
  const auto limit = std::min(size, data.size() - offset);
  for (std::size_t index = 0; index < limit; ++index) {
    const auto character = std::to_integer<char>(data[offset + index]);
    if (character == '\0') {
      break;
    }
    out.push_back(character);
  }
  return out;
}

[[nodiscard]] std::string rstrip(std::string value) {
  while (!value.empty()) {
    const auto character = static_cast<unsigned char>(value.back());
    if (character != ' ' && character != '\t' && character != '\r' && character != '\n') {
      break;
    }
    value.pop_back();
  }
  return value;
}

[[nodiscard]] std::uint64_t read_u64(std::span<const std::byte> data, std::size_t offset) {
  std::uint64_t value = 0;
  for (std::size_t index = 0; index < 8; ++index) {
    value |= static_cast<std::uint64_t>(std::to_integer<unsigned char>(data[offset + index]))
             << (8 * index);
  }
  return value;
}

class Reader {
 public:
  explicit Reader(std::span<const std::byte> data) : data_(data), bytes_(data) {
    header_ = read_header();
    load_tables();
  }

  [[nodiscard]] const GFF3Header& header() const noexcept { return header_; }
  [[nodiscard]] std::uint32_t struct_count() const noexcept {
    return static_cast<std::uint32_t>(structs_.size());
  }
  [[nodiscard]] StructPtr root() { return struct_at(0, 0); }

 private:
  [[nodiscard]] GFF3Header read_header() const {
    if (data_.size() < kHeaderSize) {
      throw GFF3Error("payload is smaller than the GFF3 header");
    }
    GFF3Header header;
    header.file_type = rstrip(decode_fixed(data_, 0, 4));
    header.version = rstrip(decode_fixed(data_, 4, 4));
    const auto word = [this](std::size_t offset) { return bytes_.u32le(offset); };
    header.struct_offset = word(8);
    header.struct_count = word(12);
    header.field_offset = word(16);
    header.field_count = word(20);
    header.label_offset = word(24);
    header.label_count = word(28);
    header.field_data_offset = word(32);
    header.field_data_count = word(36);
    header.field_indices_offset = word(40);
    header.field_indices_count = word(44);
    header.list_indices_offset = word(48);
    header.list_indices_count = word(52);

    if (!header.version.starts_with("V3.")) {
      throw GFF3Error("unsupported GFF3 version: " + header.version);
    }

    const std::array<std::uint32_t, 6> offsets = {
        header.struct_offset,       header.field_offset,
        header.label_offset,        header.field_data_offset,
        header.field_indices_offset, header.list_indices_offset};
    const std::array<std::string_view, 6> names = {
        "struct", "field", "label", "field data", "field index", "list index"};
    for (std::size_t index = 0; index < offsets.size(); ++index) {
      if (offsets[index] < kHeaderSize || offsets[index] > data_.size()) {
        throw GFF3Error(std::string(names[index]) + " table offset is outside the payload");
      }
      if (index > 0 && offsets[index] < offsets[index - 1]) {
        throw GFF3Error("GFF3 tables are not in the expected order");
      }
    }
    return header;
  }

  void load_tables() {
    const auto check_gap = [](std::string_view name, std::uint64_t gap, std::size_t size) {
      if (gap % size != 0) {
        throw GFF3Error(std::string(name) + " table has a partial entry");
      }
    };

    const auto struct_gap = static_cast<std::uint64_t>(header_.field_offset) - header_.struct_offset;
    const auto field_gap = static_cast<std::uint64_t>(header_.label_offset) - header_.field_offset;
    const auto label_gap = static_cast<std::uint64_t>(header_.field_data_offset) - header_.label_offset;
    const auto field_index_gap =
        static_cast<std::uint64_t>(header_.list_indices_offset) - header_.field_indices_offset;
    const auto list_index_gap =
        static_cast<std::uint64_t>(data_.size()) - header_.list_indices_offset;

    check_gap("struct", struct_gap, kStructSize);
    check_gap("field", field_gap, kFieldSize);
    check_gap("label", label_gap, kLabelSize);
    check_gap("field index", field_index_gap, 4);
    check_gap("list index", list_index_gap, 4);

    const auto struct_entries = struct_gap / kStructSize;
    const auto field_entries = field_gap / kFieldSize;
    const auto label_entries = label_gap / kLabelSize;
    const auto field_index_entries = field_index_gap / 4;
    const auto list_index_entries = list_index_gap / 4;

    field_data_end_ = header_.field_indices_offset;

    if (header_.struct_count != struct_entries) {
      throw GFF3Error("struct count " + std::to_string(header_.struct_count) +
                      " does not match the table layout (" + std::to_string(struct_entries) + ")");
    }
    if (header_.field_count != field_entries) {
      throw GFF3Error("field count " + std::to_string(header_.field_count) +
                      " does not match the table layout (" + std::to_string(field_entries) + ")");
    }
    if (header_.label_count != label_entries) {
      throw GFF3Error("label count " + std::to_string(header_.label_count) +
                      " does not match the table layout (" + std::to_string(label_entries) + ")");
    }

    structs_.resize(struct_entries);
    for (std::size_t index = 0; index < struct_entries; ++index) {
      const auto base = static_cast<std::size_t>(header_.struct_offset) + kStructSize * index;
      structs_[index] = StructEntry{bytes_.u32le(base), bytes_.u32le(base + 4),
                                    bytes_.u32le(base + 8)};
    }

    fields_.resize(field_entries);
    for (std::size_t index = 0; index < field_entries; ++index) {
      const auto base = static_cast<std::size_t>(header_.field_offset) + kFieldSize * index;
      fields_[index] = FieldEntry{bytes_.u32le(base), bytes_.u32le(base + 4),
                                  bytes_.u32le(base + 8)};
    }

    labels_.resize(label_entries);
    for (std::size_t index = 0; index < label_entries; ++index) {
      const auto base = static_cast<std::size_t>(header_.label_offset) + kLabelSize * index;
      labels_[index] = decode_fixed(data_, base, kLabelSize);
    }

    field_indices_.resize(field_index_entries);
    for (std::size_t index = 0; index < field_index_entries; ++index) {
      field_indices_[index] =
          bytes_.u32le(static_cast<std::size_t>(header_.field_indices_offset) + 4 * index);
    }

    list_indices_.resize(list_index_entries);
    for (std::size_t index = 0; index < list_index_entries; ++index) {
      list_indices_[index] =
          bytes_.u32le(static_cast<std::size_t>(header_.list_indices_offset) + 4 * index);
    }
  }

  [[nodiscard]] std::span<const std::byte> field_data(std::uint32_t offset) const {
    const auto start = static_cast<std::uint64_t>(header_.field_data_offset) + offset;
    if (start >= field_data_end_ || start >= data_.size()) {
      throw GFF3Error("field data offset " + std::to_string(offset) + " is outside the blob");
    }
    return data_.subspan(static_cast<std::size_t>(start),
                         static_cast<std::size_t>(field_data_end_ - start));
  }

  [[nodiscard]] std::string read_string(std::uint32_t offset) const {
    const auto chunk = field_data(offset);
    if (chunk.size() < 4) {
      throw GFF3Error("string length prefix is truncated");
    }
    const auto size = static_cast<std::size_t>(
        std::to_integer<std::uint32_t>(chunk[0]) |
        (std::to_integer<std::uint32_t>(chunk[1]) << 8) |
        (std::to_integer<std::uint32_t>(chunk[2]) << 16) |
        (std::to_integer<std::uint32_t>(chunk[3]) << 24));
    if (4 + size > chunk.size()) {
      throw GFF3Error("string text is truncated");
    }
    return latin1(chunk.subspan(4, size));
  }

  [[nodiscard]] std::string read_resref(std::uint32_t offset) const {
    const auto chunk = field_data(offset);
    if (chunk.empty()) {
      throw GFF3Error("resref length prefix is truncated");
    }
    const auto size = static_cast<std::size_t>(std::to_integer<unsigned char>(chunk[0]));
    if (1 + size > chunk.size()) {
      throw GFF3Error("resref text is truncated");
    }
    return latin1(chunk.subspan(1, size));
  }

  [[nodiscard]] LocString read_locstring(std::uint32_t offset) const {
    const auto chunk = field_data(offset);
    if (chunk.size() < 12) {
      throw GFF3Error("locstring header is truncated");
    }
    LocString result;
    result.total_size = static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(chunk[0]) |
                                                   (std::to_integer<std::uint32_t>(chunk[1]) << 8) |
                                                   (std::to_integer<std::uint32_t>(chunk[2]) << 16) |
                                                   (std::to_integer<std::uint32_t>(chunk[3]) << 24));
    result.string_ref = static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(chunk[4]) |
                                                   (std::to_integer<std::uint32_t>(chunk[5]) << 8) |
                                                   (std::to_integer<std::uint32_t>(chunk[6]) << 16) |
                                                   (std::to_integer<std::uint32_t>(chunk[7]) << 24));
    const auto count = static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(chunk[8]) |
                                                  (std::to_integer<std::uint32_t>(chunk[9]) << 8) |
                                                  (std::to_integer<std::uint32_t>(chunk[10]) << 16) |
                                                  (std::to_integer<std::uint32_t>(chunk[11]) << 24));
    std::size_t position = 12;
    for (std::uint32_t index = 0; index < count; ++index) {
      if (position + 8 > chunk.size()) {
        throw GFF3Error("locstring entry is truncated");
      }
      const auto language = static_cast<std::uint32_t>(
          std::to_integer<std::uint32_t>(chunk[position]) |
          (std::to_integer<std::uint32_t>(chunk[position + 1]) << 8) |
          (std::to_integer<std::uint32_t>(chunk[position + 2]) << 16) |
          (std::to_integer<std::uint32_t>(chunk[position + 3]) << 24));
      const auto length = static_cast<std::size_t>(
          std::to_integer<std::uint32_t>(chunk[position + 4]) |
          (std::to_integer<std::uint32_t>(chunk[position + 5]) << 8) |
          (std::to_integer<std::uint32_t>(chunk[position + 6]) << 16) |
          (std::to_integer<std::uint32_t>(chunk[position + 7]) << 24));
      position += 8;
      if (position + length > chunk.size()) {
        throw GFF3Error("locstring text is truncated");
      }
      result.strings[language] = latin1(chunk.subspan(position, length));
      position += length;
    }
    return result;
  }

  [[nodiscard]] StructPtr struct_at(std::uint32_t index, std::uint32_t depth) {
    if (depth > kMaxDepth) {
      throw GFF3Error("struct nesting is too deep");
    }
    const auto cached = cache_.find(index);
    if (cached != cache_.end()) {
      return cached->second;
    }
    if (index >= structs_.size()) {
      throw GFF3Error("struct index " + std::to_string(index) + " is out of range");
    }
    const auto& entry = structs_[index];

    auto result = std::make_shared<Struct3>();
    result->type_id = entry.type_id;
    result->index = index;
    cache_[index] = result;

    // GFF3 overloads Struct.DataOrDataOffset: a single-field struct stores
    // the field-table index directly; multi-field structs store a byte offset
    // into the field-indices array. Empty structs have no fields to resolve.
    if (entry.field_count == 1) {
      auto field = read_field(entry.data_offset, depth + 1);
      result->fields.push_back(std::move(field));
    } else if (entry.field_count > 1) {
      if (entry.data_offset % 4 != 0) {
        throw GFF3Error("struct " + std::to_string(index) + " field offset " +
                        std::to_string(entry.data_offset) + " is not aligned");
      }
      const auto start = static_cast<std::uint64_t>(entry.data_offset) / 4;
      const auto end = start + entry.field_count;
      if (end > field_indices_.size()) {
        throw GFF3Error("field index is out of range");
      }
      for (auto position = start; position < end; ++position) {
        auto field = read_field(field_indices_[static_cast<std::size_t>(position)], depth + 1);
        const auto existing = std::find_if(
            result->fields.begin(), result->fields.end(),
            [&field](const Field3& candidate) { return candidate.label == field.label; });
        if (existing != result->fields.end()) {
          *existing = std::move(field);
        } else {
          result->fields.push_back(std::move(field));
        }
      }
    }
    return result;
  }

  [[nodiscard]] Field3 read_field(std::uint32_t index, std::uint32_t depth) {
    if (index >= fields_.size()) {
      throw GFF3Error("field " + std::to_string(index) + " is out of range");
    }
    const auto& entry = fields_[index];
    if (entry.label_id >= labels_.size()) {
      throw GFF3Error("label " + std::to_string(entry.label_id) + " is out of range");
    }
    Field3 field;
    field.type = static_cast<FieldType>(entry.type_id);
    field.label = labels_[entry.label_id];
    const auto value = entry.value;

    switch (field.type) {
      case FieldType::byte:
        field.value.storage = static_cast<std::int64_t>(value & 0xFFU);
        break;
      case FieldType::char8:
        field.value.storage = static_cast<std::int64_t>(static_cast<std::int8_t>(value & 0xFFU));
        break;
      case FieldType::word:
        field.value.storage = static_cast<std::int64_t>(value & 0xFFFFU);
        break;
      case FieldType::int16:
        field.value.storage =
            static_cast<std::int64_t>(static_cast<std::int16_t>(value & 0xFFFFU));
        break;
      case FieldType::dword:
        field.value.storage = static_cast<std::int64_t>(value);
        break;
      case FieldType::int32:
        field.value.storage = static_cast<std::int64_t>(static_cast<std::int32_t>(value));
        break;
      case FieldType::float32:
        field.value.storage = static_cast<double>(std::bit_cast<float>(value));
        break;
      case FieldType::dword64: {
        const auto chunk = field_data(value);
        if (chunk.size() < 8) {
          throw GFF3Error("dword64 value is truncated");
        }
        field.value.storage = static_cast<std::int64_t>(read_u64(chunk, 0));
        break;
      }
      case FieldType::int64: {
        const auto chunk = field_data(value);
        if (chunk.size() < 8) {
          throw GFF3Error("int64 value is truncated");
        }
        field.value.storage = std::bit_cast<std::int64_t>(read_u64(chunk, 0));
        break;
      }
      case FieldType::float64: {
        const auto chunk = field_data(value);
        if (chunk.size() < 8) {
          throw GFF3Error("double value is truncated");
        }
        field.value.storage = std::bit_cast<double>(read_u64(chunk, 0));
        break;
      }
      case FieldType::string:
        field.value.storage = read_string(value);
        break;
      case FieldType::resref:
        field.value.storage = read_resref(value);
        break;
      case FieldType::locstring:
        field.value.storage = read_locstring(value);
        break;
      case FieldType::void_value:
        field.value.storage = VoidValue{value};
        break;
      case FieldType::struct_value:
        field.value.storage = struct_at(value, depth);
        break;
      case FieldType::list:
        field.value.storage = read_list(value, depth);
        break;
    }
    return field;
  }

  [[nodiscard]] std::vector<StructPtr> read_list(std::uint32_t offset, std::uint32_t depth) {
    if (offset % 4 != 0) {
      throw GFF3Error("list offset " + std::to_string(offset) + " is not aligned");
    }
    const auto start = static_cast<std::uint64_t>(offset) / 4;
    if (start >= list_indices_.size()) {
      throw GFF3Error("list offset " + std::to_string(offset) + " is out of range");
    }
    const auto count = list_indices_[static_cast<std::size_t>(start)];
    if (start + 1 + count > list_indices_.size()) {
      throw GFF3Error("list is truncated");
    }
    std::vector<StructPtr> entries;
    entries.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
      entries.push_back(
          struct_at(list_indices_[static_cast<std::size_t>(start + 1 + index)], depth));
    }
    return entries;
  }

  std::span<const std::byte> data_;
  ByteReader bytes_;
  GFF3Header header_;
  std::vector<StructEntry> structs_;
  std::vector<FieldEntry> fields_;
  std::vector<std::string> labels_;
  std::vector<std::uint32_t> field_indices_;
  std::vector<std::uint32_t> list_indices_;
  std::uint32_t field_data_end_ = 0;
  std::map<std::uint32_t, StructPtr> cache_;
};

}  // namespace

std::string_view to_string(FieldType type) noexcept {
  switch (type) {
    case FieldType::byte:
      return "byte";
    case FieldType::char8:
      return "char";
    case FieldType::word:
      return "word";
    case FieldType::int16:
      return "short";
    case FieldType::dword:
      return "dword";
    case FieldType::int32:
      return "int";
    case FieldType::dword64:
      return "dword64";
    case FieldType::int64:
      return "int64";
    case FieldType::float32:
      return "float";
    case FieldType::float64:
      return "double";
    case FieldType::string:
      return "string";
    case FieldType::resref:
      return "resref";
    case FieldType::locstring:
      return "locstring";
    case FieldType::void_value:
      return "void";
    case FieldType::struct_value:
      return "struct";
    case FieldType::list:
      return "list";
  }
  return "unknown";
}

const Field3* Struct3::find(std::string_view label) const {
  for (auto iterator = fields.rbegin(); iterator != fields.rend(); ++iterator) {
    if (iterator->label == label) {
      return &*iterator;
    }
  }
  return nullptr;
}

GFF3File parse_gff3(std::span<const std::byte> data, std::string source) {
  Reader reader(data);
  GFF3File file;
  file.source = std::move(source);
  file.header = reader.header();
  file.struct_count = reader.struct_count();
  file.root = reader.root();
  return file;
}

GFF3File read_gff3(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw GFF3Error("cannot open " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto end = stream.tellg();
  if (end < 0) {
    throw GFF3Error("cannot determine the size of " + path.string());
  }
  std::vector<std::byte> data(static_cast<std::size_t>(end));
  stream.seekg(0, std::ios::beg);
  if (!data.empty()) {
    stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!stream) {
      throw GFF3Error("short read for " + path.string());
    }
  }
  return parse_gff3(data, path.string());
}

}  // namespace dao::gff3
