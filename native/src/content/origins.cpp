#include "dao/content/origins.hpp"

#include <algorithm>
#include <map>
#include <utility>

#include "dao/content/campaign.hpp"

namespace dao::content {
namespace {

constexpr std::uint32_t kColumnList = 10002;
constexpr std::uint32_t kRowList = 10003;
constexpr std::uint32_t kRowId = 10005;
constexpr std::uint32_t kRowLabel = 10006;
constexpr std::uint32_t kDefaultArea = 10007;
constexpr std::uint32_t kDefaultWaypoint = 10008;
constexpr std::uint32_t kDefaultTemplate = 10009;
constexpr std::uint32_t kNameDwarf = 10007;
constexpr std::uint32_t kNameElf = 10008;
constexpr std::uint32_t kNameHuman = 10009;
constexpr std::uint32_t kMaxGdaElements = 1'000'000;

[[nodiscard]] std::string strip_nul(std::string text) {
  const auto end = text.find('\0');
  if (end != std::string::npos) {
    text.resize(end);
  }
  return text;
}

[[nodiscard]] const std::vector<const gff4::Struct4*> row_structs(const gff4::GFF4File& document,
                                                                  std::string_view source) {
  if (!document.top_level) {
    throw OriginDataError(std::string(source) + " has no top-level struct");
  }
  if (const auto* columns = document.top_level->get(kColumnList);
      columns == nullptr || columns->value.kind != gff4::ValueKind::list) {
    throw OriginDataError(std::string(source) + " has no column list");
  }
  const auto* rows = document.top_level->get(kRowList);
  if (rows == nullptr || rows->value.kind != gff4::ValueKind::list) {
    throw OriginDataError(std::string(source) + " has no row list");
  }
  std::vector<const gff4::Struct4*> result;
  result.reserve(rows->value.list.size());
  for (const auto& row : rows->value.list) {
    if (row.kind == gff4::ValueKind::struct_value && row.structure) {
      result.push_back(row.structure.get());
    }
  }
  return result;
}

[[nodiscard]] std::int64_t integer_or_zero(const gff4::Struct4& row, std::uint32_t label) {
  const auto* field = row.get(label);
  if (field == nullptr) {
    return 0;
  }
  if (field->value.kind == gff4::ValueKind::integer) {
    return field->value.integer;
  }
  if (field->value.kind == gff4::ValueKind::number) {
    return static_cast<std::int64_t>(field->value.number);
  }
  return 0;
}

[[nodiscard]] std::string text_or_empty(const gff4::Struct4& row, std::uint32_t label) {
  const auto* field = row.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::text) {
    return {};
  }
  return strip_nul(field->value.text);
}

[[nodiscard]] gff4::GFF4File read_gda(const ResourceManager& manager, std::string_view name) {
  const auto resolution = manager.resolve(name);
  if (resolution.missing()) {
    throw OriginDataError("resource not found: '" + std::string(name) + "'");
  }
  if (resolution.winner->version && *resolution.winner->version == "V2.2") {
    throw OriginDataError("protected V2.2 resource not readable: '" + std::string(name) + "'");
  }
  try {
    return gff4::parse_gff4(manager.read_resolution(resolution), resolution.winner->name,
                            kMaxGdaElements);
  } catch (const std::exception& error) {
    throw OriginDataError("cannot parse '" + std::string(name) + "': " + error.what());
  }
}

[[nodiscard]] std::vector<BackgroundRow> read_background_defaults(const ResourceManager& manager) {
  return parse_background_defaults(read_gda(manager, "background_defaults.gda"));
}

[[nodiscard]] std::vector<BackgroundNameRow> read_background_names(const ResourceManager& manager) {
  return parse_background_names(read_gda(manager, "background_names.gda"));
}

[[nodiscard]] dao::xml::Node read_morph_config(const ResourceManager& manager) {
  const auto resolution = manager.resolve("chargenmorphcfg.xml");
  if (resolution.missing()) {
    throw OriginDataError("resource not found: 'chargenmorphcfg.xml'");
  }
  try {
    return dao::xml::parse(manager.read_resolution(resolution));
  } catch (const std::exception& error) {
    throw OriginDataError(std::string("cannot parse 'chargenmorphcfg.xml': ") + error.what());
  }
}

[[nodiscard]] const BackgroundNameRow* find_name_row(std::span<const BackgroundNameRow> rows,
                                                     int background) {
  for (const auto& row : rows) {
    if (row.id == background) {
      return &row;
    }
  }
  return nullptr;
}

}  // namespace

[[nodiscard]] std::string origin_race_token(int race) {
  switch (race) {
    case 1:
      return "dwarf";
    case 2:
      return "elf";
    case 3:
      return "human";
    default:
      return {};
  }
}

[[nodiscard]] std::vector<BackgroundRow> parse_background_defaults(const gff4::GFF4File& document) {
  constexpr std::string_view source = "background_defaults.gda";
  std::vector<BackgroundRow> result;
  for (const auto* structure : row_structs(document, source)) {
    const auto id = integer_or_zero(*structure, kRowId);
    if (id <= 0) {
      continue;
    }
    if (id > 9999) {
      throw OriginDataError("background_defaults.gda row id out of range: " + std::to_string(id));
    }
    BackgroundRow row;
    row.id = static_cast<int>(id);
    row.race = row.id / 1000;
    row.class_id = (row.id / 100) % 10;
    row.background = row.id % 100;
    if (row.race < 1 || row.race > 3 || row.class_id < 1 || row.class_id > 3 ||
        row.background < 1 || row.background > 5) {
      throw OriginDataError("background_defaults.gda has invalid id " + std::to_string(row.id));
    }
    row.label = text_or_empty(*structure, kRowLabel);
    row.area = text_or_empty(*structure, kDefaultArea);
    row.waypoint = text_or_empty(*structure, kDefaultWaypoint);
    row.default_template = text_or_empty(*structure, kDefaultTemplate);
    row.default_name_male = static_cast<std::uint32_t>(
        std::max<std::int64_t>(0, integer_or_zero(*structure, 10010)));
    row.default_name_female = static_cast<std::uint32_t>(
        std::max<std::int64_t>(0, integer_or_zero(*structure, 10011)));
    row.surname =
        static_cast<std::uint32_t>(std::max<std::int64_t>(0, integer_or_zero(*structure, 10012)));
    result.push_back(std::move(row));
  }
  if (result.empty()) {
    throw OriginDataError("background_defaults.gda has no rows");
  }
  return result;
}

[[nodiscard]] std::vector<BackgroundNameRow> parse_background_names(
    const gff4::GFF4File& document) {
  constexpr std::string_view source = "background_names.gda";
  std::vector<BackgroundNameRow> result;
  for (const auto* structure : row_structs(document, source)) {
    const auto id = integer_or_zero(*structure, kRowId);
    if (id <= 0) {
      continue;
    }
    BackgroundNameRow row;
    row.id = static_cast<int>(id);
    row.label = text_or_empty(*structure, kRowLabel);
    row.dwarf = static_cast<std::uint32_t>(
        std::max<std::int64_t>(0, integer_or_zero(*structure, kNameDwarf)));
    row.elf = static_cast<std::uint32_t>(
        std::max<std::int64_t>(0, integer_or_zero(*structure, kNameElf)));
    row.human = static_cast<std::uint32_t>(
        std::max<std::int64_t>(0, integer_or_zero(*structure, kNameHuman)));
    result.push_back(std::move(row));
  }
  if (result.empty()) {
    throw OriginDataError("background_names.gda has no rows");
  }
  return result;
}

[[nodiscard]] std::optional<BackgroundRow> choose_background_row(
    std::span<const BackgroundRow> rows, int race, int background) {
  const BackgroundRow* best = nullptr;
  for (const auto& row : rows) {
    if (row.race != race || row.background != background) {
      continue;
    }
    if (best == nullptr || row.id < best->id) {
      best = &row;
    }
  }
  if (best == nullptr) {
    return std::nullopt;
  }
  return *best;
}

[[nodiscard]] std::string chargen_outfit_template(const ResourceManager& manager, int race,
                                                  int class_id, int background) {
  if (race < 1 || race > 3 || class_id < 1 || class_id > 3 || background < 1 ||
      background > 5) {
    return {};
  }
  const int wanted = race * 1000 + class_id * 100 + background;
  std::vector<BackgroundRow> rows;
  try {
    rows = read_background_defaults(manager);
  } catch (const std::exception&) {
    return {};
  }
  for (const auto& row : rows) {
    if (row.id != wanted || row.default_template.empty()) {
      continue;
    }
    if (manager.resolve(row.default_template).missing()) {
      return {};
    }
    return row.default_template;
  }
  return {};
}

[[nodiscard]] std::uint32_t background_name_strref(const BackgroundNameRow& row, int race) {
  switch (race) {
    case 1:
      return row.dwarf;
    case 2:
      return row.elf;
    case 3:
      return row.human;
    default:
      return 0;
  }
}

[[nodiscard]] std::string first_head_preset(const xml::Node& root, std::string_view section) {
  const auto* heads = root.child("heads");
  if (heads == nullptr) {
    return {};
  }
  const auto* target = heads->child(section);
  if (target == nullptr) {
    return {};
  }
  for (const auto& child : target->children) {
    if (child.name != "resource") {
      continue;
    }
    if (const auto* name = child.attribute("name"); name != nullptr && !name->empty()) {
      return *name;
    }
  }
  return {};
}

[[nodiscard]] std::vector<OriginChoice> load_origin_choices(
    const std::filesystem::path& root, const ResourceManager& manager,
    std::span<const OriginLoadRequest> requests, const OriginStringLookup& lookup) {
  const auto defaults = read_background_defaults(manager);
  const auto names = read_background_names(manager);
  const auto morph_config = read_morph_config(manager);

  CampaignConfig campaign;
  try {
    campaign = read_campaign(root / "modules" / "single player" / "singleplayer.cif");
  } catch (const std::exception& error) {
    throw OriginDataError(std::string("cannot read singleplayer.cif for origin areas: ") +
                          error.what());
  }
  const auto areas = campaign.area_map();

  std::vector<OriginChoice> choices;
  choices.reserve(requests.size());
  for (const auto& request : requests) {
    const auto row = choose_background_row(defaults, request.race, request.background);
    if (!row) {
      throw OriginDataError("origin '" + request.fallback_name + "' (race " +
                            std::to_string(request.race) + ", background " +
                            std::to_string(request.background) +
                            ") is not in background_defaults.gda");
    }
    OriginChoice choice;
    choice.row_id = row->id;
    choice.race = row->race;
    choice.background = row->background;
    choice.area = row->area;
    choice.waypoint = row->waypoint;
    choice.gda_template = row->default_template;

    choice.name = request.fallback_name;
    if (const auto* name_row = find_name_row(names, row->background); name_row != nullptr) {
      const auto strref = background_name_strref(*name_row, row->race);
      if (strref != 0 && lookup) {
        std::string localized = lookup(strref, request.fallback_name);
        if (!localized.empty()) {
          choice.name = std::move(localized);
        }
      }
    }

    if (choice.area.empty()) {
      throw OriginDataError("origin '" + choice.name + "' row " + std::to_string(row->id) +
                            " has no StartArea in background_defaults.gda");
    }
    if (areas.find(choice.area) == areas.end()) {
      throw OriginDataError("origin '" + choice.name + "' area '" + choice.area +
                            "' is not in singleplayer.cif");
    }
    if (choice.gda_template.empty() || manager.resolve(choice.gda_template).missing()) {
      throw OriginDataError("origin '" + choice.name + "' default template '" +
                            choice.gda_template + "' is missing from the index");
    }

    const auto race_token = origin_race_token(row->race);
    if (race_token.empty()) {
      throw OriginDataError("origin '" + choice.name + "' has unknown race " +
                            std::to_string(row->race));
    }
    choice.player = "player_placeholder_" + race_token + "_m";
    if (manager.resolve(choice.player + ".utc").missing()) {
      throw OriginDataError("origin '" + choice.name + "' placeholder template '" + choice.player +
                            ".utc' is missing from the index");
    }
    choice.player_morph = first_head_preset(morph_config, race_token + "_male");
    if (choice.player_morph.empty()) {
      throw OriginDataError("chargenmorphcfg.xml has no head preset for '" + race_token +
                            "_male' (origin '" + choice.name + "')");
    }
    if (manager.resolve(choice.player_morph).missing()) {
      throw OriginDataError("origin '" + choice.name + "' head preset '" + choice.player_morph +
                            "' is missing from the index");
    }
    choices.push_back(std::move(choice));
  }
  return choices;
}

}  // namespace dao::content
