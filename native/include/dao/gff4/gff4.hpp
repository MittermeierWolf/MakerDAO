#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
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

}  // namespace dao::gff4
