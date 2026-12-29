#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/gff3/gff3.hpp"
#include "dao/world/area_objects.hpp"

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
  std::optional<std::string> sound_set;
  std::optional<std::string> event_script;
  /// Creature rank row in ``creatureranks.gda`` (the UTC ``Rank`` field). The
  /// floaty name colour and whether the health bar is shown come from this.
  std::optional<std::int32_t> rank;
  /// Creature ``GroupId`` / ``TeamId`` template fields that seed the script VM object state.
  std::optional<std::int32_t> group_id;
  std::optional<std::int32_t> team_id;
  /// UTC template health derived from ``PropertyList`` index 7 (default base 1
  /// from ``properties.gda`` plus the Constitution Formula_Health bonus).
  std::optional<std::int32_t> health;
  std::optional<std::int32_t> max_health;
};

/// Existence lookup for one conversation or script resref. The target payload
/// is not read and no execution semantics are implied.
struct TemplateReferenceResolution {
  std::string field;  ///< conversation, dialog_resref or event_script
  std::optional<std::string> resref;
  std::string extension;  ///< observed target suffix (.dlg or .ncs)
  std::optional<std::string> resource_name;
  std::string status;  ///< resolved, not_found, protected_v22 or missing_resref
  std::optional<std::string> container;
  bool ambiguous = false;
  bool tied = false;
};

/// One resource template read for an area. The manager's resolution remains
/// heuristic; ambiguity and ties are preserved for callers.
struct ResolvedAreaTemplate {
  std::string resource_name;
  std::string container;
  bool ambiguous = false;
  bool tied = false;
  AreaTemplate value;
  std::vector<TemplateReferenceResolution> references;
};

/// Result for one placed object. `status` is one of resolved, not_found,
/// protected_v22, invalid, missing_resref, or unsupported_kind.
struct AreaObjectTemplateBinding {
  std::size_t object_index = 0;
  std::string kind;
  std::optional<std::string> template_resref;
  std::optional<std::string> resource_name;
  std::string status;
  std::optional<std::string> container;
  bool ambiguous = false;
  bool tied = false;
  std::optional<std::size_t> template_index;
};

/// Per-object bindings plus a de-duplicated template catalog.
struct AreaTemplateBindings {
  std::vector<AreaObjectTemplateBinding> bindings;
  std::vector<ResolvedAreaTemplate> templates;
  std::map<std::string, std::size_t> counts;
};

/// Parse one in-memory `.utc`, `.utp`, `.utt`, or `.utm` payload.
[[nodiscard]] AreaTemplate read_area_template_bytes(std::span<const std::byte> data,
                                                    std::filesystem::path source = {},
                                                    std::string resource_name = {});

/// Resolve the direct template for each area object kind supported by this
/// layer (creature/UTC, placeable/UTP, trigger/UTT). Other kinds remain explicit.
[[nodiscard]] AreaTemplateBindings resolve_area_object_templates(const AreaObjects& area,
                                                                 content::ResourceManager& manager);

/// Apply template-derived runtime script state to placed objects: template
/// ``Conversation``/``DialogResRef``, ``GroupId`` and ``TeamId``. Returns the
/// number of objects updated from a resolved template.
std::size_t apply_area_template_script_metadata(AreaObjects& area,
                                                content::ResourceManager& manager);

/// Look up a template's conversation/script targets without reading them.
[[nodiscard]] std::vector<TemplateReferenceResolution> resolve_template_references(
    content::ResourceManager& manager, const AreaTemplate& value);

/// FNV-1a 64 of the complete GFF3 tree, using the canonical encoding shared
/// with `dao-area-scan` and the Python validation oracle.
[[nodiscard]] std::uint64_t template_digest(const AreaTemplate& value);

}  // namespace dao::world
