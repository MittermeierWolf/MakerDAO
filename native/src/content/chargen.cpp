#include "dao/content/chargen.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <stdexcept>
#include <utility>

#include "dao/gff4/gff4.hpp"
#include "dao/xml/xml.hpp"

namespace dao::content {
namespace {

constexpr std::uint32_t kColumnList = 10002;
constexpr std::uint32_t kRowList = 10003;
constexpr std::uint32_t kRowId = 10005;
constexpr std::uint32_t kRowLabel = 10006;

std::string sanitize(std::string text) {
  const auto end = text.find('\0');
  if (end != std::string::npos) {
    text.resize(end);
  }
  while (!text.empty() &&
         (text.back() == '\r' || text.back() == '\n' || text.back() == ' ')) {
    text.pop_back();
  }
  std::size_t start = 0;
  while (start < text.size() && (text[start] == '\r' || text[start] == '\n' || text[start] == ' ')) {
    ++start;
  }
  if (start != 0) {
    text.erase(0, start);
  }
  return text;
}

std::string clean_string(std::string value) {
  while (!value.empty() &&
         (value.back() == '\0' || value.back() == '\r' || value.back() == '\n' ||
          value.back() == ' ')) {
    value.pop_back();
  }
  std::size_t start = 0;
  while (start < value.size() &&
         (value[start] == '\0' || value[start] == '\r' || value[start] == '\n' ||
          value[start] == ' ')) {
    ++start;
  }
  return value.substr(start);
}

struct Cell {
  enum class Kind { none, integer, number, text };
  Kind kind = Kind::none;
  std::int64_t integer = 0;
  double number = 0.0;
  std::string text;

  [[nodiscard]] bool is_number() const {
    return kind == Kind::integer || kind == Kind::number;
  }
  [[nodiscard]] std::int64_t as_int() const {
    if (kind == Kind::integer) {
      return integer;
    }
    if (kind == Kind::number) {
      return static_cast<std::int64_t>(number);
    }
    return 0;
  }
  [[nodiscard]] double as_double() const {
    if (kind == Kind::number) {
      return number;
    }
    if (kind == Kind::integer) {
      return static_cast<double>(integer);
    }
    return 0.0;
  }
  [[nodiscard]] bool as_bool() const { return as_int() != 0; }
  [[nodiscard]] std::string as_string() const {
    if (kind == Kind::text) {
      return sanitize(text);
    }
    if (kind == Kind::integer) {
      return std::to_string(integer);
    }
    return {};
  }
};

Cell cell_from(const gff4::FieldValue4* field) {
  Cell cell;
  if (field == nullptr) {
    return cell;
  }
  const auto& value = field->value;
  switch (value.kind) {
    case gff4::ValueKind::integer:
      cell.kind = Cell::Kind::integer;
      cell.integer = value.integer;
      break;
    case gff4::ValueKind::number:
      cell.kind = Cell::Kind::number;
      cell.number = value.number;
      break;
    case gff4::ValueKind::text:
      cell.kind = Cell::Kind::text;
      cell.text = value.text;
      break;
    default:
      break;
  }
  return cell;
}

class GdaTable {
 public:
  std::vector<std::uint32_t> columns;
  std::vector<std::vector<Cell>> rows;
  std::vector<int> row_ids;

  [[nodiscard]] const Cell* get(int row, std::uint32_t column) const {
    if (row < 0 || static_cast<std::size_t>(row) >= rows.size()) {
      return nullptr;
    }
    for (std::size_t i = 0; i < columns.size(); ++i) {
      if (columns[i] == column && i < rows[static_cast<std::size_t>(row)].size()) {
        return &rows[static_cast<std::size_t>(row)][i];
      }
    }
    return nullptr;
  }
  [[nodiscard]] Cell value(int row, std::uint32_t column) const {
    if (const auto* cell = get(row, column); cell != nullptr) {
      return *cell;
    }
    return {};
  }
};

GdaTable read_table(const ResourceManager& manager, std::string_view name) {
  const auto resolution = manager.resolve(name);
  if (resolution.missing()) {
    throw ChargenDataError("character generation resource not found: '" + std::string(name) + "'");
  }
  gff4::GFF4File document;
  try {
    document = gff4::parse_gff4(manager.read_resolution(resolution), resolution.winner->name,
                                1'000'000);
  } catch (const std::exception& error) {
    throw ChargenDataError("cannot parse '" + std::string(name) + "': " + error.what());
  }
  if (!document.top_level) {
    throw ChargenDataError(std::string(name) + " has no top-level struct");
  }
  const auto* column_list = document.top_level->get(kColumnList);
  const auto* row_list = document.top_level->get(kRowList);
  if (column_list == nullptr || column_list->value.kind != gff4::ValueKind::list ||
      row_list == nullptr || row_list->value.kind != gff4::ValueKind::list) {
    throw ChargenDataError(std::string(name) + " is not a GDA table");
  }
  GdaTable table;
  for (const auto& column : column_list->value.list) {
    if (column.kind == gff4::ValueKind::struct_value && column.structure) {
      std::uint32_t hash = 0;
      if (const auto* field = column.structure->get(10001)) {
        if (field->value.kind == gff4::ValueKind::integer) {
          hash = static_cast<std::uint32_t>(field->value.integer);
        }
      }
      table.columns.push_back(hash);
    }
  }
  for (const auto& row : row_list->value.list) {
    if (row.kind != gff4::ValueKind::struct_value || !row.structure) {
      continue;
    }
    std::vector<Cell> cells;
    cells.reserve(table.columns.size());
    for (std::size_t i = 0; i < table.columns.size(); ++i) {
      cells.push_back(cell_from(row.structure->get(static_cast<std::uint32_t>(10005 + i))));
    }
    table.row_ids.push_back(static_cast<int>(cells.empty() ? 0 : cells[0].as_int()));
    table.rows.push_back(std::move(cells));
  }
  return table;
}

std::string localize(const ChargenStringLookup& lookup, std::uint32_t strref,
                     std::string_view fallback = {}) {
  if (strref != 0 && lookup) {
    std::string value = clean_string(lookup(strref, fallback));
    if (!value.empty()) {
      return value;
    }
  }
  return clean_string(std::string(fallback));
}

std::uint32_t column(const char* name) { return chargen_column_hash(name); }

std::string row_label(const GdaTable& table, std::size_t row) {
  if (row < table.rows.size() && table.rows[row].size() > 1) {
    return table.rows[row][1].as_string();
  }
  return {};
}

}  // namespace

std::uint32_t chargen_column_hash(std::string_view name) {
  // crc32 of the UTF-16LE lower-cased column name, as used by the engine's
  // _2DA lookup (the Python oracle builds the same hash with zlib.crc32).
  std::uint32_t crc = 0xffffffffu;
  for (char ch : name) {
    const unsigned char lower =
        static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(ch)));
    const std::uint16_t unit = lower;
    for (int byte = 0; byte < 2; ++byte) {
      const std::uint8_t data = static_cast<std::uint8_t>((unit >> (byte * 8)) & 0xffu);
      crc ^= data;
      for (int bit = 0; bit < 8; ++bit) {
        const std::uint32_t mask = -(crc & 1u);
        crc = (crc >> 1) ^ (0xedb88320u & mask);
      }
    }
  }
  return ~crc;
}

bool ChargenBackground::valid_for(int race, int class_id) const noexcept {
  const bool race_ok = (race == 1 && valid_race_dwarf) || (race == 2 && valid_race_elf) ||
                       (race == 3 && valid_race_human);
  const bool class_ok = (class_id == 1 && valid_class_warrior) ||
                        (class_id == 2 && valid_class_mage) || (class_id == 3 && valid_class_rogue);
  return race_ok && class_ok;
}

const ChargenRace& ChargenData::race(int id) const {
  for (const auto& item : races) {
    if (item.id == id) {
      return item;
    }
  }
  throw ChargenDataError("unknown race id " + std::to_string(id));
}

const ChargenClass& ChargenData::class_info(int id) const {
  for (const auto& item : classes) {
    if (item.id == id) {
      return item;
    }
  }
  throw ChargenDataError("unknown class id " + std::to_string(id));
}

const ChargenGender& ChargenData::gender(int id) const {
  for (const auto& item : genders) {
    if (item.id == id) {
      return item;
    }
  }
  throw ChargenDataError("unknown gender id " + std::to_string(id));
}

const ChargenBackground& ChargenData::background(int id) const {
  for (const auto& item : backgrounds) {
    if (item.id == id) {
      return item;
    }
  }
  throw ChargenDataError("unknown background id " + std::to_string(id));
}

namespace {
const ChargenHeadPresetSet* named_resource_set_for(const std::vector<ChargenHeadPresetSet>& sets,
                                                   int race_id, int gender_id) {
  const std::string race_token = origin_race_token(race_id);
  if (race_token.empty()) {
    return nullptr;
  }
  const std::string section = race_token + (gender_id == 2 ? "_female" : "_male");
  for (const auto& set : sets) {
    if (set.section == section) {
      return &set;
    }
  }
  return nullptr;
}
}  // namespace

const ChargenHeadPresetSet* ChargenData::head_presets_for(int race_id, int gender_id) const {
  return named_resource_set_for(head_presets, race_id, gender_id);
}

const ChargenHeadPresetSet* ChargenData::hair_presets_for(int race_id, int gender_id) const {
  return named_resource_set_for(hair_presets, race_id, gender_id);
}

const ChargenHeadPresetSet* ChargenData::beard_presets_for(int race_id, int gender_id) const {
  return named_resource_set_for(beard_presets, race_id, gender_id);
}

std::vector<ChargenTattooEntry> ChargenData::tattoos_for(int race_id, int background_id) const {
  std::vector<ChargenTattooEntry> list;
  list.push_back({"", 0});
  auto add_mask = [&list](std::string mask, int channel) {
    list.push_back({std::move(mask), channel});
  };
  if (race_id == 3 || (race_id == 2 && background_id != 1)) {
    for (const char* mask : {"UH_PCT_H01_0T", "UH_PCT_H02_0T"}) {
      for (int channel = 0; channel < 4; ++channel) {
        add_mask(mask, channel);
      }
    }
  }
  if (race_id == 2 && (background_id == 1 || background_id == 6)) {
    for (const char* mask : {"UH_TAT_ED1_0T", "UH_TAT_ED2_0T", "UH_TAT_ED3_0T", "UH_TAT_ED4_0T"}) {
      for (int channel = 0; channel < 4; ++channel) {
        add_mask(mask, channel);
      }
    }
  }
  if (race_id == 1) {
    if (background_id == 5 || background_id == 6) {
      for (int channel = 0; channel < 4; ++channel) {
        add_mask("UH_PCT_DN1_0T", channel);
      }
    }
    if (background_id == 2 || background_id == 6) {
      add_mask("UH_PMT_001_0T", 3);
      for (int channel = 0; channel < 4; ++channel) {
        add_mask("UH_PCT_DC1_0T", channel);
      }
    }
  }
  if (list.size() == 1) {
    for (const auto& mask : tattoos) {
      for (int channel = 0; channel < 4; ++channel) {
        add_mask(mask, channel);
      }
    }
  }
  return list;
}

std::vector<const ChargenSoundSet*> ChargenData::sound_sets_for(int race_id,
                                                                 int gender_id) const {
  std::vector<const ChargenSoundSet*> result;
  for (const auto& row : sound_sets) {
    if (row.race == race_id && row.gender == gender_id && !row.sound_set.empty()) {
      result.push_back(&row);
    }
  }
  return result;
}

const ChargenDefaultNames* ChargenData::default_names_for(int race_id, int background_id) const {
  // background_defaults.gda ids encode race (thousands) and background
  // (units); class digits (hundreds) differ only in the start template, so
  // pick the lowest row id for that race/background pair.
  const BackgroundRow* best = nullptr;
  for (const auto& row : background_defaults) {
    if (row.race != race_id || row.background != background_id) {
      continue;
    }
    if (best == nullptr || row.id < best->id) {
      best = &row;
    }
  }
  if (best == nullptr) {
    return nullptr;
  }
  for (const auto& names : default_names) {
    if (names.row_id == best->id) {
      return &names;
    }
  }
  return nullptr;
}

const ChargenGuiType* ChargenData::gui_type(int id) const {
  for (const auto& item : gui_types) {
    if (item.id == id) {
      return &item;
    }
  }
  return nullptr;
}

const ChargenAbility* ChargenData::ability(int id) const {
  for (const auto& item : abilities) {
    if (item.id == id) {
      return &item;
    }
  }
  return nullptr;
}

ChargenData load_chargen_data(const ResourceManager& manager, const ChargenStringLookup& lookup) {
  ChargenData data;

  // gender.gda: ID, Name (strref), GenderName, Playable, Icon.
  {
    const auto table = read_table(manager, "gender.gda");
    for (std::size_t r = 0; r < table.rows.size(); ++r) {
      const int id = table.row_ids[r];
      if (id <= 0) {
        continue;
      }
      ChargenGender row;
      row.id = id;
      row.label = table.value(static_cast<int>(r), column("GenderName")).as_string();
      row.name = localize(lookup, static_cast<std::uint32_t>(
                                      table.value(static_cast<int>(r), column("Name")).as_int()),
                          row.label);
      row.icon = table.value(static_cast<int>(r), column("Icon")).as_string();
      row.playable = table.value(static_cast<int>(r), column("Playable")).as_bool();
      if (!row.playable) {
        continue;
      }
      data.genders.push_back(std::move(row));
    }
  }

  // raceicons.gda: ID, Male, Female (column names are the gender labels).
  std::vector<ChargenRace> races;
  {
    const auto table = read_table(manager, "raceicons.gda");
    for (std::size_t r = 0; r < table.rows.size(); ++r) {
      const int id = table.row_ids[r];
      if (id <= 0) {
        continue;
      }
      ChargenRace row;
      row.id = id;
      row.icon_male = table.value(static_cast<int>(r), chargen_column_hash("Male")).as_string();
      row.icon_female = table.value(static_cast<int>(r), chargen_column_hash("Female")).as_string();
      races.push_back(row);
    }
  }

  // race_base.gda.
  {
    const auto table = read_table(manager, "race_base.gda");
    std::vector<ChargenRace> loaded;
    for (std::size_t r = 0; r < table.rows.size(); ++r) {
      const int id = table.row_ids[r];
      if (id <= 0) {
        continue;
      }
      if (!table.value(static_cast<int>(r), column("PlayerRace")).as_bool()) {
        continue;
      }
      auto found = std::find_if(races.begin(), races.end(),
                                [id](const ChargenRace& race) { return race.id == id; });
      ChargenRace row = found != races.end() ? *found : ChargenRace{};
      row.id = id;
      row.label = row_label(table, r);
      const auto name_ref = static_cast<std::uint32_t>(
          table.value(static_cast<int>(r), column("Name")).as_int());
      const auto desc_ref = static_cast<std::uint32_t>(
          table.value(static_cast<int>(r), column("Description")).as_int());
      row.name = localize(lookup, name_ref, row.label);
      row.description = localize(lookup, desc_ref);
      row.appearance = static_cast<int>(
          table.value(static_cast<int>(r), column("Appearance")).as_int());
      row.adjust.strength = table.value(static_cast<int>(r), column("StrAdjust")).as_double();
      row.adjust.dexterity = table.value(static_cast<int>(r), column("DexAdjust")).as_double();
      row.adjust.willpower = table.value(static_cast<int>(r), column("WillAdjust")).as_double();
      row.adjust.magic = table.value(static_cast<int>(r), column("MagAdjust")).as_double();
      row.adjust.cunning = table.value(static_cast<int>(r), column("IntAdjust")).as_double();
      row.adjust.constitution = table.value(static_cast<int>(r), column("ConAdjust")).as_double();
      row.ability1 = static_cast<int>(table.value(static_cast<int>(r), column("Ability1")).as_int());
      row.ability2 = static_cast<int>(table.value(static_cast<int>(r), column("Ability2")).as_int());
      row.playable = true;
      loaded.push_back(std::move(row));
    }
    // RaceGenderScene walks race rows backwards, so human, elf, dwarf.
    std::reverse(loaded.begin(), loaded.end());
    data.races = std::move(loaded);
  }

  // cla_data.gda.
  {
    const auto table = read_table(manager, "cla_data.gda");
    for (std::size_t r = 0; r < table.rows.size(); ++r) {
      const int id = table.row_ids[r];
      if (id <= 0) {
        continue;
      }
      if (!table.value(static_cast<int>(r), column("PlayerClass")).as_bool()) {
        continue;
      }
      const int base_class_value =
          static_cast<int>(table.value(static_cast<int>(r), column("BaseClass")).as_int());
      if (base_class_value != 0) {
        continue;
      }
      ChargenClass row;
      row.id = id;
      row.label = row_label(table, r);
      row.display_name = localize(
          lookup, static_cast<std::uint32_t>(
                      table.value(static_cast<int>(r), column("NameStrRef")).as_int()),
          row.label);
      row.description = localize(
          lookup, static_cast<std::uint32_t>(
                      table.value(static_cast<int>(r), column("DescStrRef")).as_int()));
      row.icon = table.value(static_cast<int>(r), column("Icon")).as_string();
      row.chargen_label =
          table.value(static_cast<int>(r), column("CharGenLabel")).as_string();
      row.chargen_label = localize(lookup, 0, row.chargen_label);
      row.adjust.strength = table.value(static_cast<int>(r), column("StrAdjust")).as_double();
      row.adjust.dexterity = table.value(static_cast<int>(r), column("DexAdjust")).as_double();
      row.adjust.willpower = table.value(static_cast<int>(r), column("WillAdjust")).as_double();
      row.adjust.magic = table.value(static_cast<int>(r), column("MagAdjust")).as_double();
      row.adjust.cunning = table.value(static_cast<int>(r), column("IntAdjust")).as_double();
      row.adjust.constitution = table.value(static_cast<int>(r), column("ConAdjust")).as_double();
      row.base_health = table.value(static_cast<int>(r), column("BaseHealth")).as_double();
      row.base_stamina = table.value(static_cast<int>(r), column("BaseManaStamina")).as_double();
      row.base_attack = table.value(static_cast<int>(r), column("BaseAttack")).as_double();
      row.base_defense = table.value(static_cast<int>(r), column("BaseDefense")).as_double();
      row.starting_ability1 =
          static_cast<int>(table.value(static_cast<int>(r), column("StartingAbility1")).as_int());
      row.starting_ability2 =
          static_cast<int>(table.value(static_cast<int>(r), column("StartingAbility2")).as_int());
      row.uses_mana = table.value(static_cast<int>(r), column("bUsesMana")).as_bool();
      row.player_class = true;
      row.base_class = base_class_value;
      data.classes.push_back(std::move(row));
    }
  }

  // backgrounds.gda plus per-race names, descriptions and icons.
  {
    const auto table = read_table(manager, "backgrounds.gda");
    for (std::size_t r = 0; r < table.rows.size(); ++r) {
      const int id = table.row_ids[r];
      if (id <= 0) {
        continue;
      }
      ChargenBackground row;
      row.id = id;
      row.label = row_label(table, r);
      row.valid_race_elf = table.value(static_cast<int>(r), column("Elf")).as_bool();
      row.valid_race_human = table.value(static_cast<int>(r), column("Human")).as_bool();
      row.valid_race_dwarf = table.value(static_cast<int>(r), column("Dwarf")).as_bool();
      row.valid_class_warrior = table.value(static_cast<int>(r), column("Warrior")).as_bool();
      row.valid_class_rogue = table.value(static_cast<int>(r), column("Rogue")).as_bool();
      row.valid_class_mage = table.value(static_cast<int>(r), column("Mage")).as_bool();
      const auto generic_name = static_cast<std::uint32_t>(
          table.value(static_cast<int>(r), column("NameStrRef")).as_int());
      for (int race = 1; race <= 3; ++race) {
        row.name_strref[race] = generic_name;
      }
      data.backgrounds.push_back(std::move(row));
    }
    auto fill_per_race = [&](const char* table_name, bool is_icon) {
      const auto per_race = read_table(manager, table_name);
      for (std::size_t r = 0; r < per_race.rows.size(); ++r) {
        const int id = per_race.row_ids[r];
        auto found = std::find_if(data.backgrounds.begin(), data.backgrounds.end(),
                                  [id](const ChargenBackground& bg) { return bg.id == id; });
        if (found == data.backgrounds.end()) {
          continue;
        }
        for (int race = 1; race <= 3; ++race) {
          const char* column_name = race == 1 ? "Dwarf" : (race == 2 ? "Elf" : "Human");
          if (is_icon) {
            found->icon[race] = per_race.value(static_cast<int>(r),
                                               chargen_column_hash(column_name)).as_string();
          } else if (std::string_view(table_name) == "background_names.gda") {
            found->name_strref[race] = static_cast<std::uint32_t>(
                per_race.value(static_cast<int>(r), chargen_column_hash(column_name)).as_int());
          } else {
            found->description_strref[race] = static_cast<std::uint32_t>(
                per_race.value(static_cast<int>(r), chargen_column_hash(column_name)).as_int());
          }
        }
      }
    };
    fill_per_race("background_names.gda", false);
    fill_per_race("background_desc.gda", false);
    fill_per_race("background_icons.gda", true);
    for (auto& bg : data.backgrounds) {
      // background_icons.gda leaves the per-race icon blank for origins that
      // are not valid for that race (e.g. Dalish/Commoner/City in the Human
      // column). The RaceGender screen now keeps every origin slot visible
      // (greyed when unavailable), so fall back to the icon the origin does
      // define in another race column instead of drawing a blank square.
      std::string fallback_icon;
      for (int race = 1; race <= 3; ++race) {
        if (!bg.icon[race].empty()) {
          fallback_icon = bg.icon[race];
          break;
        }
      }
      for (int race = 1; race <= 3; ++race) {
        if (bg.icon[race].empty()) {
          bg.icon[race] = fallback_icon;
        }
      }
    }
    for (auto& bg : data.backgrounds) {
      for (int race = 1; race <= 3; ++race) {
        bg.name[race] = localize(lookup, bg.name_strref[race], bg.label);
        bg.description[race] = localize(lookup, bg.description_strref[race]);
      }
    }
  }

  // properties.gda attribute rows 1..6 (Strength, Dexterity, Willpower,
  // Magic, Cunning, Constitution).
  {
    const auto table = read_table(manager, "properties.gda");
    for (std::size_t r = 0; r < table.rows.size(); ++r) {
      const int id = table.row_ids[r];
      if (id < 1 || id > 6) {
        continue;
      }
      ChargenAttribute row;
      row.id = id;
      row.label = row_label(table, r);
      // properties.gda: NameStrRef / DescStrRef column hashes (the same ones
      // the Scaleform scene reads via TABLE_PROPERTIES).
      row.name = localize(
          lookup,
          static_cast<std::uint32_t>(
              table.value(static_cast<int>(r), 2972972793u).as_int()),
          row.label);
      row.description = localize(
          lookup,
          static_cast<std::uint32_t>(
              table.value(static_cast<int>(r), 898872317u).as_int()));
      data.attributes.push_back(std::move(row));
    }
    std::sort(data.attributes.begin(), data.attributes.end(),
              [](const ChargenAttribute& a, const ChargenAttribute& b) {
                return a.id < b.id;
              });
  }

  // difficulty.gda.
  {
    const auto table = read_table(manager, "difficulty.gda");
    for (std::size_t r = 0; r < table.rows.size(); ++r) {
      const int id = table.row_ids[r];
      ChargenDifficulty row;
      row.id = id;
      row.label = row_label(table, r);
      row.name = localize(
          lookup,
          static_cast<std::uint32_t>(
              table.value(static_cast<int>(r), 0x406341beu).as_int()),
          row.label);
      row.description = localize(
          lookup,
          static_cast<std::uint32_t>(
              table.value(static_cast<int>(r), column("DescStrRef")).as_int()));
      data.difficulties.push_back(std::move(row));
    }
  }

  // playersoundsets.gda.
  {
    const auto table = read_table(manager, "playersoundsets.gda");
    for (std::size_t r = 0; r < table.rows.size(); ++r) {
      const int id = table.row_ids[r];
      if (id <= 0) {
        continue;
      }
      ChargenSoundSet row;
      row.id = id;
      row.label = row_label(table, r);
      row.gender = static_cast<int>(
          table.value(static_cast<int>(r), column("Gender")).as_int());
      row.race = static_cast<int>(
          table.value(static_cast<int>(r), column("Race")).as_int());
      row.name_strref = static_cast<std::uint32_t>(
          table.value(static_cast<int>(r), column("StrIdName")).as_int());
      row.name = localize(lookup, row.name_strref, row.label);
      row.sound_set = table.value(static_cast<int>(r), column("SoundSet")).as_string();
      data.sound_sets.push_back(std::move(row));
    }
  }

  // guitypes.gda.
  {
    const auto table = read_table(manager, "guitypes.gda");
    for (std::size_t r = 0; r < table.rows.size(); ++r) {
      const int id = table.row_ids[r];
      if (id <= 0) {
        continue;
      }
      ChargenGuiType row;
      row.id = id;
      row.label = row_label(table, r);
      const auto strref =
          static_cast<std::uint32_t>(table.value(static_cast<int>(r), column("StringId")).as_int());
      row.name = localize(lookup, strref, row.label);
      row.progress_bar = table.value(static_cast<int>(r), column("ProgressBar")).as_bool();
      row.required_ability =
          static_cast<int>(table.value(static_cast<int>(r), column("Ability")).as_int());
      row.orphanage = table.value(static_cast<int>(r), column("Orphanage")).as_bool();
      data.gui_types.push_back(std::move(row));
    }
  }

  // abi_base.gda.
  {
    const auto table = read_table(manager, "abi_base.gda");
    for (std::size_t r = 0; r < table.rows.size(); ++r) {
      const int id = table.row_ids[r];
      if (id <= 0) {
        continue;
      }
      const int gui_type = static_cast<int>(
          table.value(static_cast<int>(r), column("GUIType")).as_int());
      const int use_type =
          static_cast<int>(table.value(static_cast<int>(r), column("UseType")).as_int());
      if (gui_type == 0 || use_type == 0) {
        continue;
      }
      ChargenAbility row;
      row.id = id;
      row.label = row_label(table, r);
      row.icon = table.value(static_cast<int>(r), column("Icon")).as_string();
      row.name_strref = static_cast<std::uint32_t>(
          table.value(static_cast<int>(r), column("NameStrRef")).as_int());
      row.description_strref = static_cast<std::uint32_t>(
          table.value(static_cast<int>(r), column("DescStrRef")).as_int());
      row.tooltip_strref = static_cast<std::uint32_t>(
          table.value(static_cast<int>(r), column("TooltipStrRef")).as_int());
      row.name = localize(lookup, row.name_strref, row.label);
      row.description = localize(lookup, row.description_strref);
      row.tooltip = localize(lookup, row.tooltip_strref);
      row.ability_type = static_cast<int>(
          table.value(static_cast<int>(r), column("AbilityType")).as_int());
      row.use_type = use_type;
      row.gui_type = gui_type;
      row.prereq_ability = static_cast<int>(
          table.value(static_cast<int>(r), column("PrereqAbility")).as_int());
      row.prereq_level =
          static_cast<int>(table.value(static_cast<int>(r), column("PrereqLevel")).as_int());
      row.prereq_attribute = static_cast<int>(
          table.value(static_cast<int>(r), column("PrereqAttribute")).as_int());
      row.prereq_attribute_value = static_cast<int>(
          table.value(static_cast<int>(r), 0x7cfe85d1u).as_int());
      row.show_in_chargen =
          (table.value(static_cast<int>(r), column("ShowInCharGen")).as_int() & 1) != 0;
      row.cooldown = table.value(static_cast<int>(r), column("Cooldown")).as_double();
      row.cost = table.value(static_cast<int>(r), column("Cost")).as_double();
      row.cost_upkeep = table.value(static_cast<int>(r), column("CostUpkeep")).as_double();
      data.abilities.push_back(std::move(row));
    }
    // Keep the table row order: the engine's ability-chain builder walks the
    // GDA rows in file order, so row order is the ordering oracle.
  }

  // background_defaults.gda, parsed by the origin loader (keeps id decoding
  // and the extra default-name/surname strrefs in one place).
  {
    const auto resolution = manager.resolve("background_defaults.gda");
    if (resolution.missing()) {
      throw ChargenDataError("resource not found: 'background_defaults.gda'");
    }
    try {
      const auto document = gff4::parse_gff4(manager.read_resolution(resolution),
                                             resolution.winner->name, 1'000'000);
      data.background_defaults = parse_background_defaults(document);
    } catch (const std::exception& error) {
      throw ChargenDataError(std::string("cannot parse 'background_defaults.gda': ") +
                             error.what());
    }
    for (const auto& row : data.background_defaults) {
      ChargenDefaultNames names;
      names.row_id = row.id;
      names.given_male = localize(lookup, row.default_name_male, "Aedan");
      names.given_female = localize(lookup, row.default_name_female, "Elissa");
      names.surname = localize(lookup, row.surname);
      data.default_names.push_back(std::move(names));
    }
  }

  // chargenmorphcfg.xml <heads> sections: shipped character-creator head
  // presets per race/gender (resources in order, e.g. HM_CPS_P01.mop..).
  {
    const auto resolution = manager.resolve("chargenmorphcfg.xml");
    if (!resolution.missing()) {
      try {
        const auto root = dao::xml::parse(manager.read_resolution(resolution));
        auto parse_sections = [&](const char* tag, std::vector<ChargenHeadPresetSet>& out,
                                  bool keep_empty) {
          const auto* node = root.child(tag);
          if (node == nullptr) {
            return;
          }
          for (const auto& section : node->children) {
            ChargenHeadPresetSet set;
            set.section = section.name;
            for (const auto& resource : section.children) {
              if (resource.name != "resource") {
                continue;
              }
              if (const auto* name = resource.attribute("name"); name != nullptr) {
                if (keep_empty || !name->empty()) {
                  set.presets.push_back(*name);
                }
              }
            }
            out.push_back(std::move(set));
          }
        };
        auto parse_names = [&](const char* tag, std::vector<std::string>& out) {
          const auto* node = root.child(tag);
          if (node == nullptr) {
            return;
          }
          for (const auto& resource : node->children) {
            if (resource.name != "resource") {
              continue;
            }
            if (const auto* name = resource.attribute("name"); name != nullptr && !name->empty()) {
              out.push_back(*name);
            }
          }
        };
        parse_sections("heads", data.head_presets, false);
        parse_sections("hairs", data.hair_presets, false);
        parse_sections("beards", data.beard_presets, true);
        parse_names("hair_colors", data.hair_colors);
        parse_names("brow_stubble_colors", data.brow_stubble_colors);
        parse_names("skin_colors", data.skin_colors);
        parse_names("eyes_colors", data.eye_colors);
        parse_names("skins", data.skin_complexions);
        parse_names("eyes_makeup_colors", data.eye_makeup_colors);
        parse_names("blush_makeup_colors", data.blush_makeup_colors);
        parse_names("lip_makeup_colors", data.lip_makeup_colors);
        parse_names("tattoo_colors", data.tattoo_colors);
        parse_names("tattoos", data.tattoos);
      } catch (const std::exception&) {
        // Missing/unreadable morph config leaves the preset list empty; the
        // UI falls back to the origin seed's preset.
      }
    }
  }

  // UI strings (TLK strrefs used by the Scaleform scenes).
  {
    const ChargenStringLookup& fn = lookup;
    data.strings.header_chargen = localize(fn, 330699, "Character Generation");
    data.strings.header_appearance = localize(fn, 330700, "Appearance and Voice");
    data.strings.header_attributes = localize(fn, 330701, "Attributes");
    data.strings.header_skills = localize(fn, 330702, "Skills");
    data.strings.header_spells = localize(fn, 330703, "Spells");
    data.strings.header_talents = localize(fn, 330704, "Talents");
    data.strings.points_to_spend = localize(fn, 330705, "Points to spend");
    data.strings.previous = localize(fn, 330709, "Previous");
    data.strings.next = localize(fn, 330708, "Next");
    data.strings.play = localize(fn, 330710, "Play");
    data.strings.clear = localize(fn, 330707, "Clear");
    data.strings.quick_play = localize(fn, 395083, "Quick Play");
    data.strings.ok = localize(fn, 325483, "OK");
    data.strings.cancel = localize(fn, 325484, "Cancel");
    data.strings.difficulty_prompt = localize(fn, 398115, "Please select a difficulty level.");
    data.strings.name = localize(fn, 325558, "Name");
    data.strings.modifier = localize(fn, 336193, "Modifier");
    data.strings.requires_label = localize(fn, 336186, "Requires");
  }

  return data;
}

}  // namespace dao::content
