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

#include "dao/gff3/gff3.hpp"

namespace dao::world {

class AreaTemplateError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// One decoded GFF3 object template. `root` retains every field so type-specific
/// consumers can add facts without losing unknown data.
struct AreaTemplate {
  std::filesystem::path source;
  std::string resource_name;
  std::string file_type;
  std::string version;
  std::uint32_t struct_count = 0;
  dao::gff3::StructPtr root;
  std::optional<std::string> template_resref;
  std::optional<std::string> tag;
  std::optional<dao::gff3::LocString> loc_name;
  std::optional<dao::gff3::LocString> description;
  std::optional<std::string> conversation;
  std::optional<std::string> dialog_resref;
  std::optional<std::string> event_script;
};

/// Parse one in-memory `.utc`, `.utp`, `.utt`, or `.utm` payload.
[[nodiscard]] AreaTemplate read_area_template_bytes(std::span<const std::byte> data,
                                                    std::filesystem::path source = {},
                                                    std::string resource_name = {});

/// FNV-1a 64 of the complete GFF3 tree, using the canonical encoding shared
/// with `dao-area-scan` and the Python validation oracle.
[[nodiscard]] std::uint64_t template_digest(const AreaTemplate& value);

}  // namespace dao::world
