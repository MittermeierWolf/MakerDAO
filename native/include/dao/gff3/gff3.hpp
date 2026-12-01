#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace dao::gff3 {

/// BioWare GFF V3.2 field types, as stored in the field table.
enum class FieldType : std::uint32_t {
  byte = 0,
  char8 = 1,
  word = 2,
  int16 = 3,
  dword = 4,
  int32 = 5,
  dword64 = 6,
  int64 = 7,
  float32 = 8,
  float64 = 9,
  string = 10,
  resref = 11,
  locstring = 12,
  void_value = 13,
  struct_value = 14,
  list = 15,
};

[[nodiscard]] std::string_view to_string(FieldType type) noexcept;

struct Struct3;

using StructPtr = std::shared_ptr<Struct3>;

/// A `CEXOLOCSTRING`: a talk-table reference plus per-language strings.
struct LocString {
  std::uint32_t total_size = 0;
  std::uint32_t string_ref = 0;
  std::map<std::uint32_t, std::string> strings;
};

/// The raw offset stored for a `void` field.
struct VoidValue {
  std::uint32_t offset = 0;
};

/// A decoded field value. Integers (including 64-bit) are held as `int64_t`,
/// both float widths as `double`, text as raw latin-1 bytes in `std::string`.
struct Value {
  using Storage = std::variant<std::monostate, std::int64_t, double, std::string, LocString,
                               VoidValue, std::vector<StructPtr>, StructPtr>;

  Storage storage;
};

struct Field3 {
  FieldType type = FieldType::byte;
  std::string label;
  Value value;
};

struct Struct3 {
  std::uint32_t type_id = 0;
  std::uint32_t index = 0;
  std::vector<Field3> fields;

  /// Last field with `label`, matching the Python dict semantics, or nullptr.
  [[nodiscard]] const Field3* find(std::string_view label) const;
  [[nodiscard]] bool has(std::string_view label) const { return find(label) != nullptr; }
};

struct GFF3Header {
  std::string file_type;
  std::string version;
  std::uint32_t struct_offset = 0;
  std::uint32_t struct_count = 0;
  std::uint32_t field_offset = 0;
  std::uint32_t field_count = 0;
  std::uint32_t label_offset = 0;
  std::uint32_t label_count = 0;
  std::uint32_t field_data_offset = 0;
  std::uint32_t field_data_count = 0;
  std::uint32_t field_indices_offset = 0;
  std::uint32_t field_indices_count = 0;
  std::uint32_t list_indices_offset = 0;
  std::uint32_t list_indices_count = 0;
};

struct GFF3File {
  std::string source;
  GFF3Header header;
  StructPtr root;
  std::uint32_t struct_count = 0;
};

class GFF3Error : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Parse a GFF V3.2 payload already in memory. Payloads are read eagerly.
[[nodiscard]] GFF3File parse_gff3(std::span<const std::byte> data, std::string source = {});

/// Read and parse one GFF V3.2 file from disk.
[[nodiscard]] GFF3File read_gff3(const std::filesystem::path& path);

}  // namespace dao::gff3
