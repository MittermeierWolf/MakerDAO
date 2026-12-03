#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dao::gff4 {

/// Field-type identifiers used by GFF V4.
enum class FieldType : std::uint16_t {
  uint8 = 0,
  sint8 = 1,
  uint16 = 2,
  sint16 = 3,
  uint32 = 4,
  sint32 = 5,
  uint64 = 6,
  sint64 = 7,
  float32 = 8,
  float64 = 9,
  vector3f = 10,
  vector4f = 12,
  quaternionf = 13,
  string = 14,
  color4f = 15,
  matrix4x4f = 16,
  tlkstring = 17,
  nds_fixed = 18,
  ascii_string = 20,
  struct_value = 65534,
  generic = 65535,
};

inline constexpr std::uint16_t kFlagList = 0x8000;
inline constexpr std::uint16_t kFlagStruct = 0x4000;
inline constexpr std::uint16_t kFlagReference = 0x2000;

[[nodiscard]] std::string_view to_string(FieldType type) noexcept;
[[nodiscard]] std::string_view type_name(std::uint16_t type) noexcept;
[[nodiscard]] std::string type_name_string(std::uint16_t type);

/// The four-byte ASCII tag hidden in a numeric label, when printable.
[[nodiscard]] std::optional<std::string> label_tag(std::uint32_t label);

/// Human-readable name for a handful of known CIF/area labels.
[[nodiscard]] std::optional<std::string_view> known_field_label(std::uint32_t label) noexcept;

struct FieldDeclaration {
  std::uint32_t label = 0;
  std::uint16_t type = 0;
  std::uint16_t flags = 0;
  std::uint32_t offset = 0;

  [[nodiscard]] bool is_list() const noexcept { return (flags & kFlagList) != 0; }
  [[nodiscard]] bool is_struct() const noexcept { return (flags & kFlagStruct) != 0; }
  [[nodiscard]] bool is_reference() const noexcept { return (flags & kFlagReference) != 0; }
  [[nodiscard]] std::string_view type_name() const noexcept {
    return is_struct() ? std::string_view("struct") : dao::gff4::type_name(type);
  }
  [[nodiscard]] std::optional<std::string> tag() const { return label_tag(label); }
};

struct StructTemplate {
  std::uint32_t index = 0;
  std::uint32_t label = 0;
  std::uint32_t size = 0;
  std::vector<FieldDeclaration> fields;

  [[nodiscard]] std::optional<std::string> tag() const { return label_tag(label); }
};

struct GFF4Header {
  std::string signature;
  std::string platform;
  std::string file_type;
  std::string type_version;
  std::uint32_t struct_count = 0;
  std::uint32_t data_offset = 0;
};

struct GFF4Structure {
  std::string source;
  GFF4Header header;
  std::vector<StructTemplate> templates;
};

class GFF4Error : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Parse the header and struct templates of a GFF V4.0 payload. No values are
/// decoded, so this is safe for very large area layouts.
[[nodiscard]] GFF4Structure parse_gff4_structure(std::span<const std::byte> data,
                                                 std::string source = {});

/// Read the header and struct templates of a GFF V4.0 file from disk.
[[nodiscard]] GFF4Structure read_gff4_structure(const std::filesystem::path& path);

/// A decoded GFF4 value. The Python oracle models the same union as ``None``,
/// ``int``, ``float``, ``str``, ``dict`` (talk string), ``list`` and
/// ``Struct``; the C++ type keeps an explicit discriminant so serialization
/// and digests stay unambiguous.
enum class ValueKind : std::uint8_t {
  none,
  integer,
  number,
  text,
  tlk,
  numbers,
  struct_value,
  list,
};

struct Struct4;
using Struct4Ptr = std::shared_ptr<Struct4>;

struct Value4 {
  ValueKind kind = ValueKind::none;
  std::int64_t integer = 0;
  double number = 0.0;
  std::string text;
  std::uint32_t strref = 0;
  std::vector<double> numbers;
  Struct4Ptr structure;
  std::vector<Value4> list;

  [[nodiscard]] bool is_none() const noexcept { return kind == ValueKind::none; }
};

struct FieldValue4 {
  std::uint32_t label = 0;
  std::uint16_t type = 0;
  std::string type_name;
  bool is_list = false;
  Value4 value;
  std::optional<std::string> label_tag;
  std::optional<std::string_view> label_name;
};

struct Struct4 {
  std::int32_t template_index = -1;
  std::uint32_t label = 0;
  std::uint32_t position = 0;
  std::vector<FieldValue4> fields;
  std::optional<std::string> label_tag;

  [[nodiscard]] const FieldValue4* get(std::uint32_t field_label) const noexcept;
};

struct GFF4File {
  std::string source;
  GFF4Header header;
  std::vector<StructTemplate> templates;
  Struct4Ptr top_level;

  [[nodiscard]] const StructTemplate& template_by_index(std::int32_t index) const;
};

using LabelSet = std::set<std::uint32_t>;

/// Decode every value reachable from the top-level struct. This can be
/// expensive for area layouts with very large lists; prefer
/// ``parse_gff4_selected`` when only part of the tree is needed.
[[nodiscard]] GFF4File parse_gff4(std::span<const std::byte> data, std::string source = {},
                                  std::uint32_t max_elements = 100'000);

/// Decode selected values. ``include`` limits the top-level struct to the given
/// labels (nested structs keep all their fields) and ``skip`` removes labels at
/// any depth, mirroring the Python oracle. ``max_elements`` raises the list
/// safety limit for legitimate very large lists such as talk tables.
[[nodiscard]] GFF4File parse_gff4_selected(std::span<const std::byte> data,
                                           const LabelSet* include = nullptr,
                                           const LabelSet& skip = {},
                                           std::string source = {},
                                           std::uint32_t max_elements = 100'000);

[[nodiscard]] GFF4File read_gff4(const std::filesystem::path& path);
[[nodiscard]] GFF4File read_gff4_selected(const std::filesystem::path& path,
                                          const LabelSet* include = nullptr,
                                          const LabelSet& skip = {});

/// Location of one homogeneous list block inside a GFF4 payload, without
/// decoding its elements. Mirrors ``gff4.locate_list`` in the Python oracle.
struct RawList {
  std::uint32_t label = 0;
  std::uint16_t element_type = 0;
  std::size_t element_size = 0;
  std::uint32_t count = 0;
  std::size_t offset = 0;
  bool is_struct = false;
  bool is_reference = false;
};

/// Locate one list field of `structure` without decoding it. Returns
/// ``std::nullopt`` when the field is absent, is not a list, or has no data.
[[nodiscard]] std::optional<RawList> locate_list(std::span<const std::byte> data,
                                                 const GFF4File& document,
                                                 const Struct4& structure,
                                                 std::uint32_t label,
                                                 std::uint32_t max_elements = 10'000'000);

}  // namespace dao::gff4
