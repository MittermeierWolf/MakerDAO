#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/gff4/gff4.hpp"
#include "dao/xml/xml.hpp"

namespace dao::content {

/// Raised when the shipped origin/background tables are missing or malformed.
class OriginDataError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// One row of ``background_defaults.gda``. The four-digit ``id`` encodes
/// race (thousands), class (hundreds) and background (units), as observed in
/// the shipped table: 1 dwarf / 2 elf / 3 human; 1 warrior / 2 mage / 3 rogue;
/// 1 Dalish / 2 Commoner / 3 City / 4 Magi / 5 Noble.
struct BackgroundRow {
  int id = 0;
  int race = 0;
  int class_id = 0;
  int background = 0;
  std::string label;
  std::string area;
  std::string waypoint;
  std::string default_template;
  /// Default given-name strrefs for male / female, and the surname strref
  /// (columns 10010..10012 of the table).
  std::uint32_t default_name_male = 0;
  std::uint32_t default_name_female = 0;
  std::uint32_t surname = 0;
};

/// One row of ``background_names.gda``: the localized name strref per race.
struct BackgroundNameRow {
  int id = 0;
  std::string label;
  std::uint32_t dwarf = 0;
  std::uint32_t elf = 0;
  std::uint32_t human = 0;
};

/// Human-readable race token used by the placeholder templates and
/// ``chargenmorphcfg.xml`` sections (``dwarf``, ``elf``, ``human``).
[[nodiscard]] std::string origin_race_token(int race);

/// Parse the rows of ``background_defaults.gda`` from an already decoded GFF4.
[[nodiscard]] std::vector<BackgroundRow> parse_background_defaults(const gff4::GFF4File& document);

/// Parse the rows of ``background_names.gda`` from an already decoded GFF4.
[[nodiscard]] std::vector<BackgroundNameRow> parse_background_names(const gff4::GFF4File& document);

/// Pick the default row for one origin (lowest id, i.e. the warrior default,
/// or the single mage row).
[[nodiscard]] std::optional<BackgroundRow> choose_background_row(
    std::span<const BackgroundRow> rows, int race, int background);

/// Exact ``background_defaults.gda`` default template for one race/class/background
/// (e.g. human noble rogue -> ``default_hm_noble_r.utc``, human/elf mage ->
/// ``default_mage.utc``). Used as the chargen preview's outfit source while the
/// selected race/gender body comes from the placeholder template. Returns an
/// empty string when the combination has no row or the resource is missing.
[[nodiscard]] std::string chargen_outfit_template(const ResourceManager& manager, int race,
                                                  int class_id, int background);

/// Name strref for one race, or zero when the table leaves that race empty.
[[nodiscard]] std::uint32_t background_name_strref(const BackgroundNameRow& row, int race);

/// First ``<resource name="..."/>`` under ``<heads>/<section>`` in
/// ``chargenmorphcfg.xml``, e.g. ``human_male`` -> ``HM_CPS_P01.mop``.
[[nodiscard]] std::string first_head_preset(const xml::Node& root, std::string_view section);

/// One origin requested by the game shell: race/background plus the English
/// label used if the talk table cannot resolve the localized name.
struct OriginLoadRequest {
  int race = 0;
  int background = 0;
  std::string fallback_name;
};

/// One origin resolved from the shipped data tables.
struct OriginChoice {
  int row_id = 0;
  int race = 0;
  int background = 0;
  std::string name;
  std::string area;
  std::string waypoint;
  /// ``background_defaults.gda`` TEMPLATE (``default_*.utc``). Kept as data
  /// evidence; the visible body uses the designer placeholder below because
  /// the chargen preload templates share the generic Appearance_Type 2.
  std::string gda_template;
  /// ``player_placeholder_<race>_m.utc``, validated against the index.
  std::string player;
  /// First character-creator head preset for the origin's race/gender.
  std::string player_morph;
};

/// Resolve a strref with an English fallback (the shell's talk-table lookup).
using OriginStringLookup =
    std::function<std::string(std::uint32_t strref, std::string_view fallback)>;

/// Load the origin menu choices from ``background_defaults.gda`` /
/// ``background_names.gda`` (``2da.erf``), verify every area against
/// ``singleplayer.cif``, derive the placeholder template from the race, and
/// read the default head preset from ``chargenmorphcfg.xml``.
[[nodiscard]] std::vector<OriginChoice> load_origin_choices(
    const std::filesystem::path& root, const ResourceManager& manager,
    std::span<const OriginLoadRequest> requests, const OriginStringLookup& lookup);

}  // namespace dao::content
