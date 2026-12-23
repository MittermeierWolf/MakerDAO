#include "dao/content/savegame.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <system_error>
#include <utility>

#include "dao/gff4/gff4.hpp"
#include "dao/xml/xml.hpp"

namespace dao::content {
namespace {

// GFF4 labels (DAODecomp include/Gff4/FieldIds.h).
constexpr std::uint32_t kAreaList = 16001;
constexpr std::uint32_t kPlayerChar = 16002;
constexpr std::uint32_t kPartyList = 16003;
constexpr std::uint32_t kSaveVersion = 16004;
constexpr std::uint32_t kGameState = 16005;
constexpr std::uint32_t kCampaign = 16000;

constexpr std::uint32_t kSaveBuildNumber = 16770;
constexpr std::uint32_t kSaveVersionInternal = 16771;
constexpr std::uint32_t kSaveCheatUsed = 16007;

constexpr std::uint32_t kObjectTemplateResRef = 3;
constexpr std::uint32_t kObjectPosition = 4;
constexpr std::uint32_t kObjectOrientation = 5;
constexpr std::uint32_t kObjectId = 23;
constexpr std::uint32_t kObjectActive = 16201;
constexpr std::uint32_t kObjectPlot = 16250;
constexpr std::uint32_t kObjectName = 16255;
constexpr std::uint32_t kObjectRank = 16612;
constexpr std::uint32_t kPlayerCharChar = 16208;
constexpr std::uint32_t kPlayerAppearance = 16320;
constexpr std::uint32_t kPlayerSoundSet = 16951;
constexpr std::uint32_t kPlayerMapZoom = 16295;
constexpr std::uint32_t kPlayerMapLegend = 16296;
constexpr std::uint32_t kPlayerTimePlayed = 16298;

constexpr std::uint32_t kAppearanceType = 16321;
constexpr std::uint32_t kAppearanceGender = 16322;
constexpr std::uint32_t kAppearanceMorphName = 16328;

constexpr std::uint32_t kPartyMoney = 16212;
constexpr std::uint32_t kPartySelectedCharacter = 16270;
constexpr std::uint32_t kPartyLeader = 16278;
constexpr std::uint32_t kPartyPlotManager = 16400;
constexpr std::uint32_t kPlotList = 16401;
constexpr std::uint32_t kPlotGuid = 16402;
constexpr std::uint32_t kPlotFlags1 = 16403;
constexpr std::uint32_t kPlotFlags2 = 16404;
constexpr std::uint32_t kPlotFlags3 = 16405;
constexpr std::uint32_t kPlotFlags4 = 16406;
constexpr std::uint32_t kJournalUnreadCodexList = 16521;

constexpr std::uint32_t kCampaignResource = 16014;

constexpr std::uint32_t kAreaTemplateResRef = 1;
constexpr std::uint32_t kAreaObjectId = 23;
constexpr std::uint32_t kAreaPlaceables = 16010;
constexpr std::uint32_t kAreaCreatures = 16011;
constexpr std::uint32_t kAreaTriggers = 16012;
constexpr std::uint32_t kAreaWaypoints = 16015;
constexpr std::uint32_t kAreaMap = 16016;
constexpr std::uint32_t kAreaRoomsViewed = 16018;
constexpr std::uint32_t kAreaSounds = 16019;
constexpr std::uint32_t kAreaMinCreatureImportance = 16020;

constexpr std::uint32_t kPlaceableState = 16100;
constexpr std::uint32_t kPlaceableUsable = 16102;

constexpr std::uint32_t kCreatureHealth = 16251;
constexpr std::uint32_t kCreatureMaxHealth = 16252;
constexpr std::uint32_t kCreatureGroup = 16451;
constexpr std::uint32_t kCreatureTeam = 16453;

constexpr std::uint32_t kWaypointMapNote = 16710;
constexpr std::uint32_t kWaypointMapNoteEnabled = 16711;
constexpr std::uint32_t kWaypointMapNoteType = 16713;

constexpr std::uint32_t kMetaDescription = 16511;
constexpr std::uint32_t kMetaAreaName = 16800;
constexpr std::uint32_t kMetaTimePlayed = 16801;
constexpr std::uint32_t kMetaLevel = 16802;
constexpr std::uint32_t kMetaClass = 16803;
constexpr std::uint32_t kMetaGender = 16804;
constexpr std::uint32_t kMetaRace = 16805;
constexpr std::uint32_t kMetaBackground = 16806;
constexpr std::uint32_t kMetaName = 16807;
constexpr std::uint32_t kMetaSaveName = 16808;
constexpr std::uint32_t kMetaModuleList = 16809;
constexpr std::uint32_t kMetaModuleOverrideList = 16810;

constexpr std::uint32_t kProfileBuildNumber = 26000;
constexpr std::uint32_t kProfileInitialBuildNumber = 26001;
constexpr std::uint32_t kProfileLastUsed = 26002;
constexpr std::uint32_t kProfileAddins = 26100;
constexpr std::uint32_t kProfileOffers = 26101;
constexpr std::uint32_t kProfileContentName = 26102;
constexpr std::uint32_t kProfileContentShown = 26103;
constexpr std::uint32_t kProfileContentEnabled = 26104;

std::string clean(std::string text) {
  std::string result;
  result.reserve(text.size());
  for (const char character : text) {
    if (character != '\0') {
      result.push_back(character);
    }
  }
  while (!result.empty() && (result.back() == ' ' || result.back() == '\t' ||
                             result.back() == '\r' || result.back() == '\n')) {
    result.pop_back();
  }
  return result;
}

std::vector<std::byte> read_file(const std::filesystem::path& path, const char* what) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw SaveGameError(std::string("cannot open ") + what + " " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto end = stream.tellg();
  if (end < 0) {
    throw SaveGameError(std::string("cannot size ") + what + " " + path.string());
  }
  std::vector<std::byte> data(static_cast<std::size_t>(end));
  stream.seekg(0, std::ios::beg);
  if (!data.empty()) {
    stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!stream) {
      throw SaveGameError(std::string("short read for ") + what + " " + path.string());
    }
  }
  return data;
}

const gff4::FieldValue4* field(const gff4::Struct4* structure, std::uint32_t label) {
  return structure != nullptr ? structure->get(label) : nullptr;
}

const gff4::Struct4* as_struct(const gff4::FieldValue4* value) {
  if (value == nullptr) {
    return nullptr;
  }
  if (value->value.kind == gff4::ValueKind::struct_value && value->value.structure) {
    return value->value.structure.get();
  }
  return nullptr;
}

const gff4::Struct4* field_struct(const gff4::Struct4* structure, std::uint32_t label) {
  return as_struct(field(structure, label));
}

/// Structs from a struct list or a generic list (indexed fields).
std::vector<const gff4::Struct4*> struct_elements(const gff4::FieldValue4* value) {
  std::vector<const gff4::Struct4*> elements;
  if (value == nullptr) {
    return elements;
  }
  const gff4::Value4& payload = value->value;
  if (payload.kind == gff4::ValueKind::list) {
    for (const auto& item : payload.list) {
      if (item.kind == gff4::ValueKind::struct_value && item.structure) {
        elements.push_back(item.structure.get());
      }
    }
  } else if (payload.kind == gff4::ValueKind::struct_value && payload.structure) {
    if (payload.structure->template_index == -1) {
      for (const auto& item : payload.structure->fields) {
        if (item.value.kind == gff4::ValueKind::struct_value && item.value.structure) {
          elements.push_back(item.value.structure.get());
        }
      }
    } else {
      elements.push_back(payload.structure.get());
    }
  }
  return elements;
}

std::int64_t integer(const gff4::FieldValue4* value, std::int64_t fallback = 0) {
  if (value == nullptr) {
    return fallback;
  }
  if (value->value.kind == gff4::ValueKind::integer) {
    return value->value.integer;
  }
  if (value->value.kind == gff4::ValueKind::number) {
    return static_cast<std::int64_t>(value->value.number);
  }
  return fallback;
}

std::int64_t integer(const gff4::Struct4* structure, std::uint32_t label,
                     std::int64_t fallback = 0) {
  return integer(field(structure, label), fallback);
}

std::string text(const gff4::FieldValue4* value) {
  if (value != nullptr && value->value.kind == gff4::ValueKind::text) {
    return clean(value->value.text);
  }
  return {};
}

std::string text(const gff4::Struct4* structure, std::uint32_t label) {
  return text(field(structure, label));
}

std::pair<std::uint32_t, std::string> tlk(const gff4::FieldValue4* value) {
  if (value != nullptr && value->value.kind == gff4::ValueKind::tlk) {
    return {value->value.strref, clean(value->value.text)};
  }
  return {0, {}};
}

std::vector<double> numbers(const gff4::FieldValue4* value) {
  if (value != nullptr && value->value.kind == gff4::ValueKind::numbers) {
    return value->value.numbers;
  }
  return {};
}

std::array<double, 3> vector3(const gff4::Struct4* structure, std::uint32_t label) {
  std::array<double, 3> out = {0.0, 0.0, 0.0};
  const auto values = numbers(field(structure, label));
  for (std::size_t index = 0; index < out.size() && index < values.size(); ++index) {
    out[index] = values[index];
  }
  return out;
}

std::array<double, 4> vector4(const gff4::Struct4* structure, std::uint32_t label) {
  std::array<double, 4> out = {0.0, 0.0, 0.0, 1.0};
  const auto values = numbers(field(structure, label));
  for (std::size_t index = 0; index < out.size() && index < values.size(); ++index) {
    out[index] = values[index];
  }
  return out;
}

std::vector<std::int32_t> int_list(const gff4::Struct4* structure, std::uint32_t label) {
  std::vector<std::int32_t> out;
  const auto* value = field(structure, label);
  if (value == nullptr) {
    return out;
  }
  if (value->value.kind == gff4::ValueKind::list) {
    for (const auto& item : value->value.list) {
      if (item.kind == gff4::ValueKind::integer) {
        out.push_back(static_cast<std::int32_t>(item.integer));
      } else if (item.kind == gff4::ValueKind::number) {
        out.push_back(static_cast<std::int32_t>(item.number));
      }
    }
  } else if (value->value.kind == gff4::ValueKind::numbers) {
    for (const double number : value->value.numbers) {
      out.push_back(static_cast<std::int32_t>(number));
    }
  }
  return out;
}

std::vector<std::string> string_list(const gff4::Struct4* structure, std::uint32_t label) {
  std::vector<std::string> out;
  const auto* value = field(structure, label);
  if (value == nullptr || value->value.kind != gff4::ValueKind::list) {
    return out;
  }
  for (const auto& item : value->value.list) {
    if (item.kind == gff4::ValueKind::text) {
      out.push_back(clean(item.text));
    }
  }
  return out;
}

std::string format_floats3(const std::array<double, 3>& values) {
  std::string out;
  for (std::size_t index = 0; index < values.size(); ++index) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.6f", values[index]);
    if (index != 0) {
      out.push_back(',');
    }
    out += buffer;
  }
  return out;
}

std::string format_floats4(const std::array<double, 4>& values) {
  std::string out;
  for (std::size_t index = 0; index < values.size(); ++index) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.6f", values[index]);
    if (index != 0) {
      out.push_back(',');
    }
    out += buffer;
  }
  return out;
}

std::string format_double(double value) {
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%.6f", value);
  return buffer;
}

std::string join_fields(const std::vector<std::string>& columns) {
  std::string line;
  for (std::size_t index = 0; index < columns.size(); ++index) {
    if (index != 0) {
      line.push_back('\t');
    }
    line += columns[index];
  }
  return line;
}

template <typename T>
std::string join_ints(const std::vector<T>& values) {
  std::string out;
  for (std::size_t index = 0; index < values.size(); ++index) {
    if (index != 0) {
      out.push_back(',');
    }
    out += std::to_string(values[index]);
  }
  return out;
}

std::string lower_ascii(std::string text) {
  for (char& character : text) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  return text;
}

SavedPlayer parse_player(const gff4::Struct4& root) {
  const auto* player_section = field_struct(&root, kPlayerChar);
  const auto* player_struct = field_struct(player_section, kPlayerCharChar);
  if (player_struct == nullptr) {
    throw SaveGameError("save has no player character struct");
  }
  const auto [name_strref, name] = tlk(field(player_struct, kObjectName));
  const auto* appearance = field_struct(player_struct, kPlayerAppearance);
  SavedPlayer player;
  player.template_resref = text(player_struct, kObjectTemplateResRef);
  player.position = vector3(player_struct, kObjectPosition);
  player.orientation = vector4(player_struct, kObjectOrientation);
  player.object_id = static_cast<std::int32_t>(integer(player_struct, kObjectId));
  player.name = name;
  player.name_strref = name_strref;
  player.active = integer(player_struct, kObjectActive) != 0;
  player.appearance_type = static_cast<std::int32_t>(integer(appearance, kAppearanceType));
  player.appearance_gender = static_cast<std::int32_t>(integer(appearance, kAppearanceGender));
  player.appearance_morph_name = text(appearance, kAppearanceMorphName);
  player.sound_set = text(player_struct, kPlayerSoundSet);
  const auto* zoom = field(player_section, kPlayerMapZoom);
  if (zoom != nullptr && zoom->value.kind == gff4::ValueKind::number) {
    player.map_zoom = zoom->value.number;
  }
  player.map_legend = static_cast<std::int32_t>(integer(player_section, kPlayerMapLegend));
  player.time_played = static_cast<std::int32_t>(integer(player_section, kPlayerTimePlayed));
  return player;
}

SavedArea parse_area(const gff4::Struct4& root) {
  SavedArea area;
  area.resref = text(&root, kAreaTemplateResRef);
  area.object_id = static_cast<std::int32_t>(integer(&root, kAreaObjectId));
  for (const auto* entry : struct_elements(field(&root, kAreaPlaceables))) {
    SavedPlaceable placeable;
    placeable.template_resref = text(entry, kObjectTemplateResRef);
    placeable.position = vector3(entry, kObjectPosition);
    placeable.orientation = vector4(entry, kObjectOrientation);
    placeable.object_id = static_cast<std::int32_t>(integer(entry, kObjectId));
    placeable.state = static_cast<std::int32_t>(integer(entry, kPlaceableState));
    placeable.usable = integer(entry, kPlaceableUsable) != 0;
    placeable.active = integer(entry, kObjectActive) != 0;
    placeable.tag = text(entry, 16222);
    placeable.plot = integer(entry, kObjectPlot) != 0;
    area.placeables.push_back(std::move(placeable));
  }
  for (const auto* entry : struct_elements(field(&root, kAreaCreatures))) {
    SavedCreature creature;
    creature.template_resref = text(entry, kObjectTemplateResRef);
    creature.position = vector3(entry, kObjectPosition);
    creature.orientation = vector4(entry, kObjectOrientation);
    creature.object_id = static_cast<std::int32_t>(integer(entry, kObjectId));
    creature.active = integer(entry, kObjectActive) != 0;
    creature.tag = text(entry, 16222);
    creature.plot = integer(entry, kObjectPlot) != 0;
    creature.health = static_cast<std::int32_t>(integer(entry, kCreatureHealth));
    creature.max_health = static_cast<std::int32_t>(integer(entry, kCreatureMaxHealth));
    creature.rank = static_cast<std::int32_t>(integer(entry, kObjectRank));
    creature.group_id = static_cast<std::int32_t>(integer(entry, kCreatureGroup));
    creature.team_id = static_cast<std::int32_t>(integer(entry, kCreatureTeam));
    area.creatures.push_back(std::move(creature));
  }
  for (const auto* entry : struct_elements(field(&root, kAreaWaypoints))) {
    SavedWaypoint waypoint;
    waypoint.tag = text(entry, 16222);
    waypoint.position = vector3(entry, kObjectPosition);
    waypoint.orientation = vector4(entry, kObjectOrientation);
    waypoint.object_id = static_cast<std::int32_t>(integer(entry, kObjectId));
    waypoint.active = integer(entry, kObjectActive) != 0;
    waypoint.map_note = integer(entry, kWaypointMapNote) != 0;
    waypoint.map_note_enabled = integer(entry, kWaypointMapNoteEnabled) != 0;
    waypoint.map_note_type = static_cast<std::int32_t>(integer(entry, kWaypointMapNoteType));
    area.waypoints.push_back(std::move(waypoint));
  }
  const auto* triggers = field(&root, kAreaTriggers);
  if (triggers != nullptr) {
    if (triggers->value.kind == gff4::ValueKind::list) {
      area.trigger_count = triggers->value.list.size();
    } else if (triggers->value.kind == gff4::ValueKind::struct_value &&
               triggers->value.structure) {
      area.trigger_count = triggers->value.structure->template_index == -1
                               ? triggers->value.structure->fields.size()
                               : 1;
    }
  }
  area.sound_count = struct_elements(field(&root, kAreaSounds)).size();
  area.area_map = int_list(&root, kAreaMap);
  area.rooms_viewed = int_list(&root, kAreaRoomsViewed);
  area.min_creature_importance =
      static_cast<std::int32_t>(integer(&root, kAreaMinCreatureImportance));
  return area;
}

}  // namespace

SaveMetadata SaveMetadata::parse_bytes(std::span<const std::byte> data, std::string source) {
  const auto document = gff4::parse_gff4(data, source, 5'000'000);
  if (!document.top_level) {
    throw SaveGameError(source + ": save metadata has no top-level struct");
  }
  const auto& root = *document.top_level;
  const auto file_type = clean(document.header.file_type);
  if (file_type != "SVMT") {
    throw SaveGameError(source + ": not a SVMT save metadata file");
  }
  SaveMetadata metadata;
  metadata.description = text(&root, kMetaDescription);
  metadata.area_name = text(&root, kMetaAreaName);
  metadata.time_played = integer(&root, kMetaTimePlayed);
  metadata.level = static_cast<std::int32_t>(integer(&root, kMetaLevel));
  metadata.class_id = static_cast<std::int32_t>(integer(&root, kMetaClass));
  metadata.gender = static_cast<std::int32_t>(integer(&root, kMetaGender));
  metadata.race = static_cast<std::int32_t>(integer(&root, kMetaRace));
  metadata.background = static_cast<std::int32_t>(integer(&root, kMetaBackground));
  metadata.name = text(&root, kMetaName);
  metadata.save_name = text(&root, kMetaSaveName);
  metadata.module_list = text(&root, kMetaModuleList);
  metadata.module_override_list = text(&root, kMetaModuleOverrideList);
  return metadata;
}

SaveGame parse_save_bytes(std::span<const std::byte> data, std::optional<SaveMetadata> metadata,
                          std::string source) {
  const auto document = gff4::parse_gff4(data, source, 5'000'000);
  if (!document.top_level) {
    throw SaveGameError(source + ": save has no top-level struct");
  }
  if (clean(document.header.file_type) != "SAVE") {
    throw SaveGameError(source + ": not a SAVE file");
  }
  if (clean(document.header.signature) != "V4.0" || document.header.platform != "PC  ") {
    throw SaveGameError(source + ": unsupported save header");
  }
  const auto& root = *document.top_level;
  SaveGame save;
  const auto* version = field_struct(&root, kSaveVersion);
  const auto* campaign = field_struct(&root, kCampaign);
  const auto* party = field_struct(&root, kPartyList);
  const auto* plot_manager = field_struct(party, kPartyPlotManager);
  save.version_build = static_cast<std::int32_t>(integer(version, kSaveBuildNumber));
  save.version_internal = static_cast<std::int32_t>(integer(version, kSaveVersionInternal));
  save.cheat_used = integer(version, kSaveCheatUsed) != 0;
  save.campaign_resource = text(campaign, kCampaignResource);
  save.party_leader_id = static_cast<std::int32_t>(integer(party, kPartyLeader));
  save.selected_character_id =
      static_cast<std::int32_t>(integer(party, kPartySelectedCharacter));
  save.money = static_cast<std::int32_t>(integer(party, kPartyMoney));
  for (const auto* entry : struct_elements(field(plot_manager, kPlotList))) {
    SavedPlotFlag plot;
    plot.guid = text(entry, kPlotGuid);
    plot.words = {
        static_cast<std::uint32_t>(integer(entry, kPlotFlags1)),
        static_cast<std::uint32_t>(integer(entry, kPlotFlags2)),
        static_cast<std::uint32_t>(integer(entry, kPlotFlags3)),
        static_cast<std::uint32_t>(integer(entry, kPlotFlags4)),
    };
    save.plot_flags.push_back(std::move(plot));
  }
  save.unread_codex = string_list(plot_manager, kJournalUnreadCodexList);
  for (const auto* entry : struct_elements(field(&root, kAreaList))) {
    save.areas.push_back(parse_area(*entry));
  }
  save.player = parse_player(root);
  save.metadata = std::move(metadata);
  save.extra_area_count = save.areas.empty() ? 0 : save.areas.size() - 1;
  return save;
}

SaveGame read_save(const std::filesystem::path& save_path,
                   const std::optional<std::filesystem::path>& metadata_path) {
  const auto data = read_file(save_path, "save");
  std::optional<SaveMetadata> metadata;
  std::optional<std::filesystem::path> meta_path = metadata_path;
  if (!meta_path.has_value()) {
    const std::filesystem::path sibling = save_path.string() + ".met";
    std::error_code error;
    if (std::filesystem::exists(sibling, error)) {
      meta_path = sibling;
    }
  }
  if (meta_path.has_value()) {
    metadata = SaveMetadata::parse_bytes(read_file(*meta_path, "save metadata"),
                                         meta_path->string());
  }
  return parse_save_bytes(data, std::move(metadata), save_path.string());
}

namespace {

struct PatchContext {
  const gff4::GFF4File& document;
  std::vector<std::byte>& buffer;

  const gff4::FieldDeclaration* declaration(const gff4::Struct4& target, std::uint32_t label) {
    if (target.template_index < 0) {
      return nullptr;
    }
    const auto& tmpl = document.template_by_index(target.template_index);
    for (const auto& field : tmpl.fields) {
      if (field.label == label) {
        return &field;
      }
    }
    return nullptr;
  }

  void put_int(const gff4::Struct4& target, std::uint32_t label, std::int64_t value) {
    const auto* decl = declaration(target, label);
    if (decl == nullptr) {
      return;
    }
    const std::size_t offset = static_cast<std::size_t>(target.position) + decl->offset;
    const std::size_t size = decl->type == 0 || decl->type == 1   ? 1
                             : decl->type == 2 || decl->type == 3 ? 2
                             : decl->type == 4 || decl->type == 5 || decl->type == 8
                                 ? 4
                             : decl->type == 6 || decl->type == 7 ? 8
                                                                 : 0;
    if (size == 0 || offset + size > buffer.size()) {
      return;
    }
    std::uint64_t raw = 0;
    if (decl->type == 8) {
      const float as_float = static_cast<float>(value);
      raw = std::bit_cast<std::uint32_t>(as_float);
    } else if (decl->type == 1 || decl->type == 3 || decl->type == 5 || decl->type == 7) {
      const std::int64_t signed_value = value;
      raw = std::bit_cast<std::uint64_t>(signed_value);
    } else {
      raw = static_cast<std::uint64_t>(value);
    }
    for (std::size_t index = 0; index < size; ++index) {
      buffer[offset + index] =
          static_cast<std::byte>((raw >> (8 * index)) & 0xFFU);
    }
  }

  void put_floats(const gff4::Struct4& target, std::uint32_t label,
                  const std::vector<double>& values, std::size_t max_count) {
    const auto* decl = declaration(target, label);
    if (decl == nullptr) {
      return;
    }
    if (decl->type != 10 && decl->type != 12 && decl->type != 13 && decl->type != 15 &&
        decl->type != 16) {
      return;
    }
    const std::size_t offset = static_cast<std::size_t>(target.position) + decl->offset;
    for (std::size_t index = 0; index < values.size() && index < max_count; ++index) {
      const float value = static_cast<float>(values[index]);
      const std::uint32_t raw = std::bit_cast<std::uint32_t>(value);
      if (offset + index * 4 + 4 > buffer.size()) {
        break;
      }
      for (std::size_t byte = 0; byte < 4; ++byte) {
        buffer[offset + index * 4 + byte] =
            static_cast<std::byte>((raw >> (8 * byte)) & 0xFFU);
      }
    }
  }
};

}  // namespace

std::vector<std::byte> patch_save_bytes(std::span<const std::byte> base, const SaveGame& save) {
  const auto document = gff4::parse_gff4(base, "save-base", 5'000'000);
  std::vector<std::byte> buffer(base.begin(), base.end());
  if (!document.top_level) {
    return buffer;
  }
  PatchContext context{document, buffer};
  const auto& root = *document.top_level;

  const auto* player_section = field_struct(&root, kPlayerChar);
  const auto* player_struct = field_struct(player_section, kPlayerCharChar);
  if (player_struct != nullptr) {
    context.put_floats(*player_struct, kObjectPosition,
                       {save.player.position[0], save.player.position[1],
                        save.player.position[2]},
                       3);
    context.put_floats(*player_struct, kObjectOrientation,
                       {save.player.orientation[0], save.player.orientation[1],
                        save.player.orientation[2], save.player.orientation[3]},
                       4);
    context.put_int(*player_struct, kObjectActive, save.player.active ? 1 : 0);
    if (const auto* appearance = field_struct(player_struct, kPlayerAppearance);
        appearance != nullptr) {
      context.put_int(*appearance, kAppearanceType, save.player.appearance_type);
      context.put_int(*appearance, kAppearanceGender, save.player.appearance_gender);
    }
  }

  const auto* party = field_struct(&root, kPartyList);
  if (party != nullptr) {
    context.put_int(*party, kPartyLeader, save.party_leader_id);
    context.put_int(*party, kPartySelectedCharacter, save.selected_character_id);
    context.put_int(*party, kPartyMoney, save.money);
    if (const auto* plot_manager = field_struct(party, kPartyPlotManager);
        plot_manager != nullptr) {
      std::map<std::string, const gff4::Struct4*> raw_plots;
      for (const auto* entry : struct_elements(field(plot_manager, kPlotList))) {
        raw_plots[lower_ascii(text(entry, kPlotGuid))] = entry;
      }
      for (const auto& saved_plot : save.plot_flags) {
        const auto found = raw_plots.find(lower_ascii(saved_plot.guid));
        if (found == raw_plots.end()) {
          continue;
        }
        context.put_int(*found->second, kPlotFlags1, saved_plot.words[0]);
        context.put_int(*found->second, kPlotFlags2, saved_plot.words[1]);
        context.put_int(*found->second, kPlotFlags3, saved_plot.words[2]);
        context.put_int(*found->second, kPlotFlags4, saved_plot.words[3]);
      }
    }
  }

  std::vector<const gff4::Struct4*> raw_areas;
  if (const auto* area_field = field(&root, kAreaList); area_field != nullptr) {
    if (area_field->value.kind == gff4::ValueKind::struct_value &&
        area_field->value.structure) {
      const auto& outer = area_field->value.structure;
      if (outer->template_index == -1) {
        for (const auto& entry : outer->fields) {
          if (entry.value.kind == gff4::ValueKind::struct_value &&
              entry.value.structure) {
            raw_areas.push_back(entry.value.structure.get());
          }
        }
      }
    } else if (area_field->value.kind == gff4::ValueKind::list) {
      for (const auto& entry : area_field->value.list) {
        if (entry.kind == gff4::ValueKind::struct_value && entry.structure) {
          raw_areas.push_back(entry.structure.get());
        }
      }
    }
  }
  for (std::size_t area_index = 0;
       area_index < raw_areas.size() && area_index < save.areas.size(); ++area_index) {
    const auto& raw_area = *raw_areas[area_index];
    const auto& saved_area = save.areas[area_index];
    const auto raw_placeables = struct_elements(field(&raw_area, kAreaPlaceables));
    for (std::size_t index = 0;
         index < raw_placeables.size() && index < saved_area.placeables.size(); ++index) {
      const auto& raw = *raw_placeables[index];
      const auto& saved = saved_area.placeables[index];
      context.put_int(raw, kPlaceableState, saved.state);
      context.put_int(raw, kPlaceableUsable, saved.usable ? 1 : 0);
      context.put_int(raw, kObjectActive, saved.active ? 1 : 0);
      context.put_int(raw, kObjectPlot, saved.plot ? 1 : 0);
    }
    const auto raw_creatures = struct_elements(field(&raw_area, kAreaCreatures));
    for (std::size_t index = 0;
         index < raw_creatures.size() && index < saved_area.creatures.size(); ++index) {
      const auto& raw = *raw_creatures[index];
      const auto& saved = saved_area.creatures[index];
      context.put_floats(
          raw, kObjectPosition,
          {saved.position[0], saved.position[1], saved.position[2]}, 3);
      context.put_floats(
          raw, kObjectOrientation,
          {saved.orientation[0], saved.orientation[1], saved.orientation[2],
           saved.orientation[3]},
          4);
      context.put_int(raw, kObjectActive, saved.active ? 1 : 0);
      context.put_int(raw, kObjectPlot, saved.plot ? 1 : 0);
      context.put_int(raw, kCreatureHealth, saved.health);
      context.put_int(raw, kCreatureMaxHealth, saved.max_health);
      context.put_int(raw, kObjectRank, saved.rank);
      context.put_int(raw, kCreatureGroup, saved.group_id);
      context.put_int(raw, kCreatureTeam, saved.team_id);
    }
  }
  return buffer;
}

std::size_t write_save(const std::filesystem::path& base_path,
                       const std::filesystem::path& output_path, const SaveGame& save) {
  const auto base = read_file(base_path, "save base");
  const auto patched = patch_save_bytes(base, save);
  std::ofstream stream(output_path, std::ios::binary | std::ios::trunc);
  if (!stream) {
    throw SaveGameError("cannot write save " + output_path.string());
  }
  if (!patched.empty()) {
    stream.write(reinterpret_cast<const char*>(patched.data()),
                 static_cast<std::streamsize>(patched.size()));
  }
  if (!stream) {
    throw SaveGameError("short write for save " + output_path.string());
  }
  const std::filesystem::path meta = base_path.string() + ".met";
  std::error_code error;
  if (std::filesystem::exists(meta, error)) {
    const auto meta_bytes = read_file(meta, "save metadata");
    const std::filesystem::path output_meta = output_path.string() + ".met";
    std::ofstream meta_stream(output_meta, std::ios::binary | std::ios::trunc);
    if (!meta_stream) {
      throw SaveGameError("cannot write save metadata " + output_meta.string());
    }
    if (!meta_bytes.empty()) {
      meta_stream.write(reinterpret_cast<const char*>(meta_bytes.data()),
                        static_cast<std::streamsize>(meta_bytes.size()));
    }
  }
  return patched.size();
}

const SavedArea& SaveGame::area() const {
  if (areas.empty()) {
    throw SaveGameError("save has no area");
  }
  return areas.front();
}

std::array<std::uint32_t, 4> SaveGame::plot_words(std::string_view guid) const {
  const std::string key = lower_ascii(std::string(guid));
  for (const auto& entry : plot_flags) {
    if (lower_ascii(entry.guid) == key) {
      return entry.words;
    }
  }
  return {0, 0, 0, 0};
}

std::vector<std::string> SaveGame::canonical_lines() const {
  std::vector<std::string> lines;
  lines.push_back(join_fields(
      {"VERSION", std::to_string(version_build), std::to_string(version_internal),
       cheat_used ? "1" : "0"}));
  lines.push_back(join_fields({"CAMPAIGN", campaign_resource}));
  lines.push_back(join_fields({"PARTY", std::to_string(party_leader_id),
                               std::to_string(selected_character_id), std::to_string(money),
                               std::to_string(plot_flags.size()),
                               std::to_string(unread_codex.size()),
                               std::to_string(extra_area_count)}));
  lines.push_back(join_fields(
      {"PLAYER", player.template_resref, format_floats3(player.position),
       format_floats4(player.orientation), std::to_string(player.object_id), player.name,
       std::to_string(player.name_strref), player.active ? "1" : "0",
       std::to_string(player.appearance_type), std::to_string(player.appearance_gender),
       player.appearance_morph_name, player.sound_set, format_double(player.map_zoom),
       std::to_string(player.map_legend), std::to_string(player.time_played)}));
  if (metadata.has_value()) {
    const auto& meta = *metadata;
    lines.push_back(join_fields(
        {"META", meta.description, meta.area_name, std::to_string(meta.time_played),
         std::to_string(meta.level), std::to_string(meta.class_id),
         std::to_string(meta.gender), std::to_string(meta.race),
         std::to_string(meta.background), meta.name, meta.save_name, meta.module_list,
         meta.module_override_list}));
  }
  std::vector<const SavedPlotFlag*> sorted_plots;
  sorted_plots.reserve(plot_flags.size());
  for (const auto& entry : plot_flags) {
    sorted_plots.push_back(&entry);
  }
  std::sort(sorted_plots.begin(), sorted_plots.end(),
            [](const SavedPlotFlag* left, const SavedPlotFlag* right) {
              return lower_ascii(left->guid) < lower_ascii(right->guid);
            });
  for (const auto* entry : sorted_plots) {
    lines.push_back(join_fields({"PLOT", entry->guid, std::to_string(entry->words[0]),
                                 std::to_string(entry->words[1]),
                                 std::to_string(entry->words[2]),
                                 std::to_string(entry->words[3])}));
  }
  std::vector<std::string> sorted_codex = unread_codex;
  std::sort(sorted_codex.begin(), sorted_codex.end());
  for (const auto& entry : sorted_codex) {
    lines.push_back(join_fields({"CODEX", entry}));
  }
  for (const auto& area : areas) {
    lines.push_back(join_fields(
        {"AREA", area.resref, std::to_string(area.object_id),
         std::to_string(area.placeables.size()), std::to_string(area.creatures.size()),
         std::to_string(area.waypoints.size()), std::to_string(area.trigger_count),
         std::to_string(area.sound_count), std::to_string(area.min_creature_importance),
         join_ints(area.area_map), join_ints(area.rooms_viewed)}));
    for (const auto& placeable : area.placeables) {
      lines.push_back(join_fields(
          {"PLACEABLE", placeable.template_resref, format_floats3(placeable.position),
           format_floats4(placeable.orientation), std::to_string(placeable.object_id),
           std::to_string(placeable.state), placeable.usable ? "1" : "0",
           placeable.active ? "1" : "0", placeable.tag, placeable.plot ? "1" : "0"}));
    }
    for (const auto& creature : area.creatures) {
      lines.push_back(join_fields(
          {"CREATURE", creature.template_resref, format_floats3(creature.position),
           format_floats4(creature.orientation), std::to_string(creature.object_id),
           creature.active ? "1" : "0", creature.tag, creature.plot ? "1" : "0",
           std::to_string(creature.health), std::to_string(creature.max_health),
           std::to_string(creature.rank), std::to_string(creature.group_id),
           std::to_string(creature.team_id)}));
    }
    for (const auto& waypoint : area.waypoints) {
      lines.push_back(join_fields(
          {"WAYPOINT", waypoint.tag, format_floats3(waypoint.position),
           format_floats4(waypoint.orientation), std::to_string(waypoint.object_id),
           waypoint.active ? "1" : "0", waypoint.map_note ? "1" : "0",
           waypoint.map_note_enabled ? "1" : "0", std::to_string(waypoint.map_note_type)}));
    }
  }
  return lines;
}

CharacterXml CharacterXml::parse_text(std::string_view text) {
  const auto root = dao::xml::parse(text);
  if (root.name != "PlayerCharacter") {
    throw SaveGameError("character XML root is not PlayerCharacter");
  }
  const auto attribute = [&](std::string_view name) -> std::string {
    const auto* value = root.attribute(name);
    return value != nullptr ? *value : std::string();
  };
  const auto int_attribute = [&](std::string_view name) -> std::int32_t {
    const std::string value = attribute(name);
    if (value.empty()) {
      return 0;
    }
    try {
      return static_cast<std::int32_t>(std::stoll(value));
    } catch (const std::exception&) {
      return 0;
    }
  };
  CharacterXml character;
  character.name = attribute("Name");
  character.folder = attribute("Folder");
  character.portrait = attribute("Portrait");
  character.avatar = attribute("Avatar");
  character.race = int_attribute("Race");
  character.class_id = int_attribute("Class");
  character.gender = int_attribute("Gender");
  character.area = attribute("Area");
  character.origin = int_attribute("Origin");
  character.sound_set = attribute("SoundSet");
  character.money = int_attribute("Money");
  character.current_health = int_attribute("CurrentHealth");
  character.max_health = int_attribute("MaxHealth");
  character.current_stamina = int_attribute("CurrentStamina");
  character.max_stamina = int_attribute("MaxStamina");
  character.level = int_attribute("Level");
  character.xp = int_attribute("XP");
  character.xp_needed = int_attribute("XPNeeded");
  character.platform = attribute("Platform");
  character.tint = int_attribute("Tint");
  return character;
}

std::vector<SaveSlotInfo> discover_save_slots(const std::filesystem::path& documents) {
  std::vector<SaveSlotInfo> slots;
  const std::filesystem::path characters = documents / "Characters";
  std::error_code error;
  if (!std::filesystem::is_directory(characters, error)) {
    return slots;
  }
  std::vector<std::filesystem::path> character_dirs;
  for (const auto& entry : std::filesystem::directory_iterator(characters, error)) {
    if (entry.is_directory(error)) {
      character_dirs.push_back(entry.path());
    }
  }
  std::sort(character_dirs.begin(), character_dirs.end());
  for (const auto& character_dir : character_dirs) {
    const std::string folder = character_dir.filename().string();
    std::filesystem::path xml_path = character_dir / (folder + ".xml");
    if (!std::filesystem::is_regular_file(xml_path, error)) {
      std::vector<std::filesystem::path> xml_candidates;
      for (const auto& entry : std::filesystem::directory_iterator(character_dir, error)) {
        if (entry.is_regular_file(error) && entry.path().extension() == ".xml") {
          xml_candidates.push_back(entry.path());
        }
      }
      std::sort(xml_candidates.begin(), xml_candidates.end());
      xml_path = xml_candidates.empty() ? std::filesystem::path() : xml_candidates.front();
    }
    std::optional<CharacterXml> character;
    if (!xml_path.empty() && std::filesystem::is_regular_file(xml_path, error)) {
      try {
        const auto bytes = read_file(xml_path, "character XML");
        std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        character = CharacterXml::parse_text(text);
      } catch (const std::exception&) {
        character.reset();
      }
    }
    const std::filesystem::path saves_dir = character_dir / "Saves";
    if (!std::filesystem::is_directory(saves_dir, error)) {
      continue;
    }
    std::vector<std::filesystem::path> save_dirs;
    for (const auto& entry : std::filesystem::directory_iterator(saves_dir, error)) {
      if (entry.is_directory(error)) {
        save_dirs.push_back(entry.path());
      }
    }
    std::sort(save_dirs.begin(), save_dirs.end());
    for (const auto& save_dir : save_dirs) {
      const auto save_path = save_dir / "savegame.das";
      if (!std::filesystem::is_regular_file(save_path, error)) {
        continue;
      }
      SaveSlotInfo slot;
      slot.character_folder = folder;
      slot.save_folder = save_dir.filename().string();
      slot.save_path = save_path;
      slot.has_character_xml =
          character.has_value() && !xml_path.empty() &&
          std::filesystem::is_regular_file(xml_path, error);
      slot.character = character;
      const auto meta_path = std::filesystem::path(save_path.string() + ".met");
      if (std::filesystem::is_regular_file(meta_path, error)) {
        slot.metadata_path = meta_path.string();
        try {
          slot.metadata =
              SaveMetadata::parse_bytes(read_file(meta_path, "save metadata"),
                                       meta_path.string());
        } catch (const std::exception&) {
          slot.metadata.reset();
        }
      }
      slots.push_back(std::move(slot));
    }
  }
  return slots;
}

std::filesystem::path portable_documents_root() {
  if (const char* override_path = std::getenv("DAO_SAVES");
      override_path != nullptr && *override_path != '\0') {
    return std::filesystem::path(override_path);
  }
  std::error_code error;
  std::filesystem::path self = std::filesystem::read_symlink("/proc/self/exe", error);
  if (error) {
    self = std::filesystem::current_path(error);
  }
  if (!self.empty()) {
    std::filesystem::path parent = self.parent_path();
    for (int depth = 0; depth < 8 && !parent.empty(); ++depth) {
      if (std::filesystem::is_regular_file(parent / "PROJECT_STATE.md", error)) {
        return parent / "saves";
      }
      const auto next = parent.parent_path();
      if (next == parent) {
        break;
      }
      parent = next;
    }
    return self.parent_path() / "saves";
  }
  return std::filesystem::path("saves");
}

std::filesystem::path portable_save_path(std::string_view character, std::string_view slot,
                                         const std::filesystem::path& documents) {
  return documents / "Characters" / std::string(character) / "Saves" / std::string(slot) /
         "savegame.das";
}

bool copy_character_xml_for(const std::filesystem::path& base_save,
                            const std::filesystem::path& target_save) {
  std::vector<std::string> parts;
  for (const auto& part : base_save) {
    parts.push_back(part.string());
  }
  std::size_t index = parts.size();
  for (std::size_t i = 0; i < parts.size(); ++i) {
    if (parts[i] == "Characters") {
      index = i;
      break;
    }
  }
  if (index + 1 >= parts.size()) {
    return false;
  }
  const std::string character = parts[index + 1];
  std::filesystem::path character_dir;
  for (std::size_t i = 0; i <= index + 1; ++i) {
    character_dir /= parts[i];
  }
  std::filesystem::path xml_path = character_dir / (character + ".xml");
  std::error_code error;
  if (!std::filesystem::is_regular_file(xml_path, error)) {
    std::vector<std::filesystem::path> candidates;
    for (const auto& entry : std::filesystem::directory_iterator(character_dir, error)) {
      if (entry.is_regular_file(error) && entry.path().extension() == ".xml") {
        candidates.push_back(entry.path());
      }
    }
    if (candidates.empty()) {
      return false;
    }
    std::sort(candidates.begin(), candidates.end());
    xml_path = candidates.front();
  }
  std::vector<std::string> target_parts;
  for (const auto& part : target_save) {
    target_parts.push_back(part.string());
  }
  std::filesystem::path target_character_dir;
  std::size_t target_index = target_parts.size();
  for (std::size_t i = 0; i < target_parts.size(); ++i) {
    if (target_parts[i] == "Characters") {
      target_index = i;
      break;
    }
  }
  if (target_index + 1 < target_parts.size()) {
    for (std::size_t i = 0; i <= target_index + 1; ++i) {
      target_character_dir /= target_parts[i];
    }
  } else {
    target_character_dir = target_save.parent_path();
  }
  std::filesystem::create_directories(target_character_dir, error);
  const auto destination = target_character_dir / (character + ".xml");
  if (!std::filesystem::is_regular_file(destination, error)) {
    std::filesystem::copy_file(xml_path, destination,
                               std::filesystem::copy_options::overwrite_existing, error);
  }
  return std::filesystem::is_regular_file(destination, error);
}

std::vector<std::string> discovery_canonical_lines(const std::vector<SaveSlotInfo>& slots) {
  std::vector<std::string> lines;
  std::map<std::string, std::vector<const SaveSlotInfo*>> by_character;
  for (const auto& slot : slots) {
    by_character[slot.character_folder].push_back(&slot);
  }
  for (const auto& [folder, entries] : by_character) {
    const auto* xml = entries.front()->character ? &*entries.front()->character : nullptr;
    const bool has_xml = entries.front()->has_character_xml && xml != nullptr;
    std::string fallback_name;
    if (!has_xml) {
      for (const auto* entry : entries) {
        if (entry->metadata && !entry->metadata->name.empty()) {
          fallback_name = entry->metadata->name;
          break;
        }
      }
    }
    lines.push_back(join_fields(
        {"CHARACTER", folder, has_xml ? "1" : "0",
         has_xml && xml != nullptr ? xml->name : fallback_name,
         std::to_string(has_xml && xml != nullptr ? xml->race : 0),
         std::to_string(has_xml && xml != nullptr ? xml->class_id : 0),
         std::to_string(has_xml && xml != nullptr ? xml->gender : 0),
         std::to_string(has_xml && xml != nullptr ? xml->origin : 0),
         has_xml && xml != nullptr ? xml->area : std::string(),
         has_xml && xml != nullptr ? xml->sound_set : std::string(),
         std::to_string(has_xml && xml != nullptr ? xml->level : 0),
         std::to_string(has_xml && xml != nullptr ? xml->xp : 0),
         std::to_string(has_xml && xml != nullptr ? xml->xp_needed : 0),
         has_xml && xml != nullptr ? xml->platform : std::string()}));
    for (const auto* slot : entries) {
      const auto* metadata = slot->metadata ? &*slot->metadata : nullptr;
      lines.push_back(join_fields(
          {"SLOT", folder, slot->save_folder, has_xml ? "1" : "0",
           slot->metadata_path.has_value() ? "1" : "0",
           metadata != nullptr ? metadata->area_name : std::string(),
           metadata != nullptr ? metadata->name : std::string(),
           std::to_string(metadata != nullptr ? metadata->time_played : 0),
           std::to_string(metadata != nullptr ? metadata->level : 0),
           std::to_string(metadata != nullptr ? metadata->class_id : 0),
           std::to_string(metadata != nullptr ? metadata->gender : 0),
           std::to_string(metadata != nullptr ? metadata->race : 0),
           std::to_string(metadata != nullptr ? metadata->background : 0),
           metadata != nullptr ? metadata->save_name : std::string()}));
    }
  }
  return lines;
}

ProfileData read_profile(const std::filesystem::path& path) {
  const auto data = read_file(path, "profile");
  const auto document = gff4::parse_gff4(data, path.string(), 5'000'000);
  if (!document.top_level) {
    throw SaveGameError(path.string() + ": profile has no top-level struct");
  }
  if (clean(document.header.file_type) != "PSAV") {
    throw SaveGameError(path.string() + ": not a PSAV profile file");
  }
  const auto& root = *document.top_level;
  ProfileData profile;
  profile.build_number = static_cast<std::int32_t>(integer(&root, kProfileBuildNumber));
  profile.initial_build_number =
      static_cast<std::int32_t>(integer(&root, kProfileInitialBuildNumber));
  profile.last_used_profile = text(&root, kProfileLastUsed);
  for (const auto* entry : struct_elements(field(&root, kProfileAddins))) {
    ProfileAddin addin;
    addin.name = text(entry, kProfileContentName);
    addin.shown = integer(entry, kProfileContentShown) != 0;
    addin.enabled = integer(entry, kProfileContentEnabled) != 0;
    profile.addins.push_back(std::move(addin));
  }
  profile.addin_count = profile.addins.size();
  const auto* offers = field(&root, kProfileOffers);
  if (offers != nullptr) {
    if (offers->value.kind == gff4::ValueKind::list) {
      profile.offer_count = offers->value.list.size();
    } else if (offers->value.kind == gff4::ValueKind::struct_value &&
               offers->value.structure) {
      profile.offer_count = offers->value.structure->template_index == -1
                                ? offers->value.structure->fields.size()
                                : 1;
    }
  }
  return profile;
}

}  // namespace dao::content
