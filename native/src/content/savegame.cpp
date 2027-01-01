#include "dao/content/savegame.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <map>
#include <string_view>
#include <system_error>
#include <utility>

#include "dao/gff4/gff4.hpp"
#include "dao/platform/platform.hpp"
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
constexpr std::uint32_t kObjectEventScript = 16221;
constexpr std::uint32_t kObjectTag = 16222;
constexpr std::uint32_t kObjectPlot = 16250;
constexpr std::uint32_t kObjectName = 16255;
constexpr std::uint32_t kObjectRank = 16612;
constexpr std::uint32_t kPlayerCharChar = 16208;
constexpr std::uint32_t kPlayerAppearance = 16320;
constexpr std::uint32_t kPlayerSoundSet = 16951;
constexpr std::uint32_t kPlayerMorph = 16950;
constexpr std::uint32_t kPlayerMapZoom = 16295;
constexpr std::uint32_t kPlayerMapLegend = 16296;
constexpr std::uint32_t kPlayerTimePlayed = 16298;

constexpr std::uint32_t kAppearanceType = 16321;
constexpr std::uint32_t kAppearanceGender = 16322;
constexpr std::uint32_t kAppearanceMorphName = 16328;

constexpr std::uint32_t kPartyMoney = 16212;
constexpr std::uint32_t kPartyPoolMembers = 16204;
constexpr std::uint32_t kPartySelectedCharacter = 16270;
constexpr std::uint32_t kPartyLeader = 16278;
constexpr std::uint32_t kPartyPlotManager = 16400;
constexpr std::uint32_t kPartyApprovalList = 16275;
constexpr std::uint32_t kPartyApprovalId = 16276;
constexpr std::uint32_t kPartyApprovalLevel = 16277;
constexpr std::uint32_t kPartyApprovalDesc = 16297;
constexpr std::uint32_t kPlotList = 16401;
constexpr std::uint32_t kPlotGuid = 16402;
constexpr std::uint32_t kPlotFlags1 = 16403;
constexpr std::uint32_t kPlotFlags2 = 16404;
constexpr std::uint32_t kPlotFlags3 = 16405;
constexpr std::uint32_t kPlotFlags4 = 16406;
constexpr std::uint32_t kJournalUnreadCodexList = 16521;
constexpr std::uint32_t kCampaignJournal = 16504;
constexpr std::uint32_t kJournalActiveList = 16505;
constexpr std::uint32_t kJournalCompleteList = 16506;
constexpr std::uint32_t kJournalTitle = 16507;
constexpr std::uint32_t kJournalText = 16508;
constexpr std::uint32_t kJournalParentPlot = 16509;
constexpr std::uint32_t kJournalResRef = 16510;
constexpr std::uint32_t kJournalStoryPlot = 16510;
constexpr std::uint32_t kJournalStoryText = 16511;
constexpr std::uint32_t kJournalAreaTag = 16512;
constexpr std::uint32_t kJournalQuestCompleted = 16523;
constexpr std::uint32_t kJournalQuestGroup = 16524;
constexpr std::uint32_t kJournalQuestUpdated = 16540;
constexpr std::uint32_t kJournalOfferId = 16541;
constexpr std::uint32_t kJournalDestinationList = 16513;
constexpr std::uint32_t kJournalDestinationTag = 16514;
constexpr std::uint32_t kJournalDestinationPlots = 16515;
constexpr std::uint32_t kJournalConversationList = 16516;
constexpr std::uint32_t kJournalConversationLines = 16517;
constexpr std::uint32_t kConversationLineFirst = 16518;
constexpr std::uint32_t kConversationLineSecond = 16519;
constexpr std::uint32_t kConversationLineFlag = 16520;
constexpr std::uint32_t kJournalOrphanList = 16522;
constexpr std::uint32_t kJournalGroupList = 16525;
constexpr std::uint32_t kJournalGroupName = 16526;
constexpr std::uint32_t kJournalGroupFlag1 = 16527;
constexpr std::uint32_t kJournalGroupFlag2 = 16528;
constexpr std::uint32_t kJournalGroupType = 16529;

constexpr std::uint32_t kCampaignResource = 16014;
constexpr std::uint32_t kCampaignGroupList = 16450;
constexpr std::uint32_t kCampaignGroupId = 16451;
constexpr std::uint32_t kCampaignGroupHostiles = 16452;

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
constexpr std::uint32_t kTriggerType = 16112;

constexpr std::uint32_t kCreatureStats = 16209;
constexpr std::uint32_t kPlayerSpellList = 16305;
constexpr std::uint32_t kPlayerTalentList = 16306;
constexpr std::uint32_t kPlayerSkillList = 16307;
constexpr std::uint32_t kPlayerPortraitPitch = 16332;
constexpr std::uint32_t kPlayerPortraitYaw = 16333;
constexpr std::uint32_t kPlayerPortraitBackground = 16334;
constexpr std::uint32_t kPlayerPortraitExpression = 16335;
constexpr std::uint32_t kPlayerPortraitDistance = 16336;
constexpr std::uint32_t kPlayerPortraitHorizontal = 16337;
constexpr std::uint32_t kPlayerPortraitVertical = 16338;
constexpr std::uint32_t kCreatureStatPropertyList = 16350;
constexpr std::uint32_t kCreatureStatPropertyBase = 16300;
constexpr std::uint32_t kCreatureStatPropertyModifier = 16301;
constexpr std::uint32_t kCreatureStatPropertyCurrent = 16302;
constexpr std::uint32_t kCreatureStatPropertyRegen = 16303;
constexpr std::uint32_t kCreatureStatPropertyComregen = 16304;
constexpr std::uint32_t kCreatureStatPropertyIndex = 16353;
constexpr std::int32_t kCreatureHealthPropertyIndex = 7;
constexpr std::int32_t kCreatureConstitutionPropertyIndex = 6;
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

std::vector<std::uint8_t> byte_list(const gff4::Struct4* structure, std::uint32_t label) {
  std::vector<std::uint8_t> out;
  const auto* value = field(structure, label);
  if (value == nullptr) {
    return out;
  }
  if (value->value.kind == gff4::ValueKind::list) {
    out.reserve(value->value.list.size());
    for (const auto& item : value->value.list) {
      if (item.kind == gff4::ValueKind::integer) {
        out.push_back(static_cast<std::uint8_t>(item.integer & 0xFF));
      } else if (item.kind == gff4::ValueKind::number) {
        out.push_back(static_cast<std::uint8_t>(static_cast<int>(item.number) & 0xFF));
      }
    }
  } else if (value->value.kind == gff4::ValueKind::numbers) {
    out.reserve(value->value.numbers.size());
    for (const double number : value->value.numbers) {
      out.push_back(static_cast<std::uint8_t>(static_cast<int>(number) & 0xFF));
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

double real_number(const gff4::Struct4* structure, std::uint32_t label, double fallback = 0.0);

std::vector<SavedStatProperty> parse_stat_properties(const gff4::Struct4* stats) {
  std::vector<SavedStatProperty> out;
  if (stats == nullptr) {
    return out;
  }
  for (const auto* item : struct_elements(field(stats, kCreatureStatPropertyList))) {
    SavedStatProperty property;
    property.index = static_cast<std::int32_t>(integer(item, kCreatureStatPropertyIndex, -1));
    if (property.index < 0) {
      continue;
    }
    property.base = real_number(item, kCreatureStatPropertyBase);
    property.modifier = real_number(item, kCreatureStatPropertyModifier);
    property.has_current = field(item, kCreatureStatPropertyCurrent) != nullptr;
    if (property.has_current) {
      property.current = real_number(item, kCreatureStatPropertyCurrent);
    }
    out.push_back(property);
  }
  return out;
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
  if (const auto* stats_field = field(player_struct, kCreatureStats);
      stats_field != nullptr && stats_field->value.kind == gff4::ValueKind::struct_value &&
      stats_field->value.structure) {
    const auto* stats = stats_field->value.structure.get();
    player.stats = parse_stat_properties(stats);
    player.spells = int_list(stats, kPlayerSpellList);
    player.talents = int_list(stats, kPlayerTalentList);
    player.skills = int_list(stats, kPlayerSkillList);
  }
  if (player.spells.empty()) {
    player.spells = int_list(player_struct, kPlayerSpellList);
  }
  if (player.talents.empty()) {
    player.talents = int_list(player_struct, kPlayerTalentList);
  }
  if (player.skills.empty()) {
    player.skills = int_list(player_struct, kPlayerSkillList);
  }
  player.portrait.pitch = static_cast<float>(
      real_number(player_struct, kPlayerPortraitPitch, player.portrait.pitch));
  player.portrait.yaw = static_cast<float>(
      real_number(player_struct, kPlayerPortraitYaw, player.portrait.yaw));
  player.portrait.background = static_cast<float>(
      real_number(player_struct, kPlayerPortraitBackground, player.portrait.background));
  player.portrait.expression = static_cast<float>(
      real_number(player_struct, kPlayerPortraitExpression, player.portrait.expression));
  player.portrait.distance = static_cast<float>(
      real_number(player_struct, kPlayerPortraitDistance, player.portrait.distance));
  player.morph_blob = byte_list(player_struct, kPlayerMorph);
  player.portrait.horizontal = static_cast<float>(
      real_number(player_struct, kPlayerPortraitHorizontal, player.portrait.horizontal));
  player.portrait.vertical = static_cast<float>(
      real_number(player_struct, kPlayerPortraitVertical, player.portrait.vertical));
  return player;
}

double real_number(const gff4::Struct4* structure, std::uint32_t label, double fallback) {
  const auto* value = field(structure, label);
  if (value == nullptr) {
    return fallback;
  }
  if (value->value.kind == gff4::ValueKind::number) {
    return value->value.number;
  }
  if (value->value.kind == gff4::ValueKind::integer) {
    return static_cast<double>(value->value.integer);
  }
  return fallback;
}

std::pair<std::int32_t, std::int32_t> creature_health_from_stats(const gff4::Struct4* stats) {
  if (stats == nullptr) {
    return {0, 0};
  }
  std::map<std::int32_t, std::tuple<double, double, bool, double>> properties;
  for (const auto* item : struct_elements(field(stats, kCreatureStatPropertyList))) {
    const std::int32_t index =
        static_cast<std::int32_t>(integer(item, kCreatureStatPropertyIndex, -1));
    if (index < 0) {
      continue;
    }
    const double base = real_number(item, kCreatureStatPropertyBase);
    const double modifier = real_number(item, kCreatureStatPropertyModifier);
    const bool has_current = field(item, kCreatureStatPropertyCurrent) != nullptr;
    const double current =
        has_current ? real_number(item, kCreatureStatPropertyCurrent) : base + modifier;
    properties[index] = {base, modifier, has_current, current};
  }
  const auto health = properties.find(kCreatureHealthPropertyIndex);
  if (health == properties.end()) {
    return {0, 0};
  }
  const auto [base, modifier, has_current, current] = health->second;
  double constitution = 0.0;
  if (const auto attr = properties.find(kCreatureConstitutionPropertyIndex);
      attr != properties.end()) {
    constitution = std::get<0>(attr->second) + std::get<1>(attr->second);
  }
  const double derived = std::max(constitution - 10.0, 0.0) * 5.0;
  const double max_health = base + modifier + derived;
  return {static_cast<std::int32_t>(has_current ? current : max_health),
          static_cast<std::int32_t>(max_health)};
}

std::pair<std::int32_t, std::int32_t> parse_creature_health(const gff4::Struct4* entry) {
  const auto* stats_field = field(entry, kCreatureStats);
  if (stats_field != nullptr && stats_field->value.kind == gff4::ValueKind::struct_value &&
      stats_field->value.structure) {
    const auto values = creature_health_from_stats(stats_field->value.structure.get());
    if (values.second != 0 || values.first != 0) {
      return values;
    }
  }
  return {static_cast<std::int32_t>(integer(entry, kCreatureHealth)),
          static_cast<std::int32_t>(integer(entry, kCreatureMaxHealth))};
}

SavedCreature parse_creature_entry(const gff4::Struct4* entry) {
  SavedCreature creature;
  creature.template_resref = text(entry, kObjectTemplateResRef);
  creature.position = vector3(entry, kObjectPosition);
  creature.orientation = vector4(entry, kObjectOrientation);
  creature.object_id = static_cast<std::int32_t>(integer(entry, kObjectId));
  creature.active = integer(entry, kObjectActive) != 0;
  creature.tag = text(entry, 16222);
  creature.plot = integer(entry, kObjectPlot) != 0;
  const auto [health, max_health] = parse_creature_health(entry);
  creature.health = health;
  creature.max_health = max_health;
  creature.rank = static_cast<std::int32_t>(integer(entry, kObjectRank));
  creature.group_id = static_cast<std::int32_t>(integer(entry, kCreatureGroup));
  creature.team_id = static_cast<std::int32_t>(integer(entry, kCreatureTeam));
  return creature;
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
    area.creatures.push_back(parse_creature_entry(entry));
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
  for (const auto* entry : struct_elements(field(&root, kAreaTriggers))) {
    SavedTrigger trigger;
    trigger.object_id = static_cast<std::int32_t>(integer(entry, kObjectId));
    trigger.tag = text(entry, 16222);
    trigger.position = vector3(entry, kObjectPosition);
    trigger.orientation = vector4(entry, kObjectOrientation);
    trigger.template_resref = text(entry, kObjectTemplateResRef);
    trigger.active = integer(entry, kObjectActive) != 0;
    trigger.event_script = text(entry, 16221);
    trigger.trigger_type = static_cast<std::int32_t>(integer(entry, kTriggerType));
    area.triggers.push_back(std::move(trigger));
  }
  const auto* triggers = field(&root, kAreaTriggers);
  area.trigger_count = area.triggers.size();
  if (area.triggers.empty() && triggers != nullptr) {
    if (triggers->value.kind == gff4::ValueKind::list) {
      area.trigger_count = triggers->value.list.size();
    } else if (triggers->value.kind == gff4::ValueKind::struct_value && triggers->value.structure) {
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
  for (const auto* entry : struct_elements(field(campaign, kCampaignGroupList))) {
    SavedGroupHostility row;
    row.group_id = static_cast<std::int32_t>(integer(entry, kCampaignGroupId));
    row.hostiles = int_list(entry, kCampaignGroupHostiles);
    save.group_hostilities.push_back(std::move(row));
  }
  save.party_leader_id = static_cast<std::int32_t>(integer(party, kPartyLeader));
  save.selected_character_id = static_cast<std::int32_t>(integer(party, kPartySelectedCharacter));
  save.money = static_cast<std::int32_t>(integer(party, kPartyMoney));
  for (const auto* entry : struct_elements(field(party, kPartyPoolMembers))) {
    save.party_followers.push_back(parse_creature_entry(entry));
  }
  for (const auto* entry : struct_elements(field(party, kPartyApprovalList))) {
    SavedApproval approval;
    approval.object_id = static_cast<std::uint32_t>(integer(entry, kPartyApprovalId));
    approval.approval = static_cast<std::int32_t>(integer(entry, kPartyApprovalLevel));
    const auto [desc_ref, desc_text] = tlk(field(entry, kPartyApprovalDesc));
    approval.description_strref = desc_ref;
    approval.description = desc_text;
    save.party_approvals.push_back(std::move(approval));
  }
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
  const auto* journal = field_struct(campaign, kCampaignJournal);
  auto parse_journal_entries = [journal](std::uint32_t label) {
    std::vector<SavedJournalEntry> result;
    for (const auto* entry : struct_elements(field(journal, label))) {
      SavedJournalEntry item;
      const auto [title_ref, title_value] = tlk(field(entry, kJournalTitle));
      const auto [text_ref, text_value] = tlk(field(entry, kJournalText));
      item.resref = text(entry, kJournalResRef);
      item.title = title_value;
      item.title_strref = title_ref;
      item.text = text_value;
      item.text_strref = text_ref;
      item.parent_plot = text(entry, kJournalParentPlot);
      item.area_tag = text(entry, kJournalAreaTag);
      item.offer_id = text(entry, kJournalOfferId);
      item.completed = integer(entry, kJournalQuestCompleted) != 0;
      item.group_name = text(entry, kJournalQuestGroup);
      item.updated = integer(entry, kJournalQuestUpdated) != 0;
      result.push_back(std::move(item));
    }
    return result;
  };
  save.journal_active = parse_journal_entries(kJournalActiveList);
  save.journal_completed = parse_journal_entries(kJournalCompleteList);
  save.journal_story_plot = text(journal, kJournalStoryPlot);
  const auto [story_ref, story_text] = tlk(field(journal, kJournalStoryText));
  save.journal_story_text = story_text;
  save.journal_story_text_strref = story_ref;
  save.journal_orphans = parse_journal_entries(kJournalOrphanList);
  for (const auto* entry : struct_elements(field(journal, kJournalDestinationList))) {
    SavedJournalDestination destination;
    destination.tag = text(entry, kJournalDestinationTag);
    destination.plots = string_list(entry, kJournalDestinationPlots);
    save.journal_destinations.push_back(std::move(destination));
  }
  for (const auto* entry : struct_elements(field(journal, kJournalConversationList))) {
    SavedConversation conversation;
    for (const auto* line : struct_elements(field(entry, kJournalConversationLines))) {
      SavedConversationLine item;
      item.first = static_cast<std::int32_t>(integer(line, kConversationLineFirst));
      item.second = static_cast<std::int32_t>(integer(line, kConversationLineSecond));
      item.flag = static_cast<std::int32_t>(integer(line, kConversationLineFlag));
      conversation.lines.push_back(item);
    }
    save.journal_conversations.push_back(std::move(conversation));
  }
  for (const auto* group : struct_elements(field(journal, kJournalGroupList))) {
    SavedPlotGroup item;
    item.name = text(group, kJournalGroupName);
    item.flag1 = static_cast<std::int32_t>(integer(group, kJournalGroupFlag1));
    item.flag2 = static_cast<std::int32_t>(integer(group, kJournalGroupFlag2));
    item.group_type = static_cast<std::int32_t>(integer(group, kJournalGroupType));
    save.plot_groups.push_back(std::move(item));
  }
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
    metadata =
        SaveMetadata::parse_bytes(read_file(*meta_path, "save metadata"), meta_path->string());
  }
  return parse_save_bytes(data, std::move(metadata), save_path.string());
}

namespace {

// Small deterministic GFF4 encoder for fresh saves and metadata.  Mirrors the
// Python oracle's _encode_gff4: inline structs, inline struct lists, pointer
// strings (UTF-16LE with a unit count) and fixed tlkString (strref + pointer).
// The schema order below must stay identical to dao_port/savegame.py.
struct GffValue {
  enum class Kind { Scalar, Text, Struct, List } kind = Kind::Scalar;
  std::uint32_t label = 0;
  std::int64_t integer = 0;
  double number = 0.0;
  std::array<double, 4> components{0.0, 0.0, 0.0, 0.0};
  int component_count = 0;
  std::uint32_t strref = 0;
  std::string text;
  std::vector<GffValue> fields;
  std::vector<GffValue> items;

  [[nodiscard]] const GffValue* field(std::uint32_t wanted) const {
    for (const auto& entry : fields) {
      if (entry.label == wanted) {
        return &entry;
      }
    }
    return nullptr;
  }
};

GffValue gv_scalar(std::int64_t value) {
  GffValue out;
  out.kind = GffValue::Kind::Scalar;
  out.integer = value;
  return out;
}

GffValue gv_float(double value) {
  GffValue out;
  out.kind = GffValue::Kind::Scalar;
  out.number = value;
  return out;
}

GffValue gv_vector(std::initializer_list<double> values) {
  GffValue out;
  out.kind = GffValue::Kind::Scalar;
  int index = 0;
  for (const double value : values) {
    if (index < 4) {
      out.components[static_cast<std::size_t>(index)] = value;
    }
    ++index;
  }
  out.component_count = std::min(index, 4);
  return out;
}

GffValue gv_text(std::string text) {
  GffValue out;
  out.kind = GffValue::Kind::Text;
  out.text = std::move(text);
  return out;
}

GffValue gv_tlk(std::uint32_t strref, std::string text) {
  GffValue out;
  out.kind = GffValue::Kind::Text;
  out.strref = strref;
  out.text = std::move(text);
  return out;
}

GffValue gv_struct() {
  GffValue out;
  out.kind = GffValue::Kind::Struct;
  return out;
}

GffValue gv_list() {
  GffValue out;
  out.kind = GffValue::Kind::List;
  return out;
}

void gv_set(GffValue& parent, std::uint32_t label, GffValue value) {
  value.label = label;
  parent.fields.push_back(std::move(value));
}

struct RawGffField {
  std::uint32_t label = 0;
  std::uint16_t type = 0;
  std::uint16_t flags = 0;
  int child = -1;
};

struct CompiledGffField {
  std::uint32_t label = 0;
  std::uint16_t code = 0;
  std::uint16_t flags = 0;
  std::uint32_t offset = 0;
  std::uint32_t size = 0;
  int child = -1;
};

struct GffTemplateDef {
  std::uint32_t label = 0;
  std::uint32_t size = 0;
  std::vector<RawGffField> raw;
  std::vector<CompiledGffField> fields;
};

RawGffField raw_scalar(std::uint32_t label, std::uint16_t type, std::uint16_t flags = 0) {
  RawGffField field;
  field.label = label;
  field.type = type;
  field.flags = flags;
  return field;
}

RawGffField raw_child(std::uint32_t label, int child, std::uint16_t flags) {
  RawGffField field;
  field.label = label;
  field.flags = flags;
  field.child = child;
  return field;
}

std::uint32_t scalar_size(std::uint16_t type) {
  switch (type) {
    case 0:
    case 1:
      return 1;
    case 2:
    case 3:
      return 2;
    case 4:
    case 5:
    case 8:
      return 4;
    case 6:
    case 7:
    case 9:
      return 8;
    case 10:
      return 12;
    case 12:
    case 13:
    case 15:
      return 16;
    case 16:
      return 64;
    case 18:
      return 4;
    default:
      return 0;
  }
}

void compile_gff4_schema(std::vector<GffTemplateDef>& templates) {
  std::vector<std::int64_t> sizes(templates.size(), -1);
  std::function<std::uint32_t(int)> compute_size = [&](int index) -> std::uint32_t {
    if (sizes[static_cast<std::size_t>(index)] >= 0) {
      return static_cast<std::uint32_t>(sizes[static_cast<std::size_t>(index)]);
    }
    std::uint32_t offset = 0;
    for (const auto& field : templates[static_cast<std::size_t>(index)].raw) {
      std::uint32_t field_size = 0;
      if (field.child >= 0) {
        field_size = (field.flags & gff4::kFlagList) != 0 ? 4U : compute_size(field.child);
      } else if (field.type == 14) {
        field_size = 4;
      } else if (field.type == 17) {
        field_size = 8;
      } else {
        field_size = scalar_size(field.type);
        if (field_size == 0) {
          throw SaveGameError("unsupported save scalar type");
        }
      }
      const std::uint32_t align = std::min<std::uint32_t>(4, field_size);
      offset = (offset + align - 1) / align * align + field_size;
    }
    const std::uint32_t aligned = (offset + 3) / 4 * 4;
    templates[static_cast<std::size_t>(index)].size = aligned;
    sizes[static_cast<std::size_t>(index)] = aligned;
    return aligned;
  };
  for (std::size_t index = 0; index < templates.size(); ++index) {
    compute_size(static_cast<int>(index));
  }
  for (auto& template_def : templates) {
    std::uint32_t offset = 0;
    for (const auto& field : template_def.raw) {
      CompiledGffField compiled;
      compiled.label = field.label;
      compiled.flags = field.flags;
      compiled.child = field.child;
      std::uint32_t field_size = 0;
      if (field.child >= 0) {
        compiled.code = static_cast<std::uint16_t>(field.child);
        field_size = (field.flags & gff4::kFlagList) != 0
                         ? 4U
                         : templates[static_cast<std::size_t>(field.child)].size;
      } else if (field.type == 14) {
        compiled.code = 14;
        field_size = 4;
      } else if (field.type == 17) {
        compiled.code = 17;
        field_size = 8;
      } else {
        compiled.code = field.type;
        field_size = scalar_size(field.type);
      }
      const std::uint32_t align = std::min<std::uint32_t>(4, field_size);
      offset = (offset + align - 1) / align * align;
      compiled.offset = offset;
      compiled.size = field_size;
      template_def.fields.push_back(compiled);
      offset += field_size;
    }
  }
}

std::vector<std::uint16_t> utf8_to_utf16_units(std::string_view text) {
  std::vector<std::uint16_t> units;
  std::size_t index = 0;
  const auto take = [&](std::size_t at) -> std::uint32_t {
    return at < text.size() ? static_cast<unsigned char>(text[at]) : 0U;
  };
  while (index < text.size()) {
    const std::uint32_t first = take(index);
    std::uint32_t code_point = 0xFFFD;
    std::size_t length = 1;
    if (first < 0x80) {
      code_point = first;
    } else if ((first & 0xE0) == 0xC0 && index + 1 < text.size()) {
      code_point = ((first & 0x1F) << 6) | (take(index + 1) & 0x3F);
      length = 2;
      if (code_point < 0x80) {
        code_point = 0xFFFD;
      }
    } else if ((first & 0xF0) == 0xE0 && index + 2 < text.size()) {
      code_point =
          ((first & 0x0F) << 12) | ((take(index + 1) & 0x3F) << 6) | (take(index + 2) & 0x3F);
      length = 3;
      if (code_point < 0x800) {
        code_point = 0xFFFD;
      }
    } else if ((first & 0xF8) == 0xF0 && index + 3 < text.size()) {
      code_point = ((first & 0x07) << 18) | ((take(index + 1) & 0x3F) << 12) |
                   ((take(index + 2) & 0x3F) << 6) | (take(index + 3) & 0x3F);
      length = 4;
      if (code_point < 0x10000 || code_point > 0x10FFFF) {
        code_point = 0xFFFD;
      }
    }
    if (code_point <= 0xFFFF) {
      units.push_back(static_cast<std::uint16_t>(code_point));
    } else {
      const std::uint32_t residual = code_point - 0x10000;
      units.push_back(static_cast<std::uint16_t>(0xD800 + (residual >> 10)));
      units.push_back(static_cast<std::uint16_t>(0xDC00 + (residual & 0x3FF)));
    }
    index += length;
  }
  return units;
}

void write_le(std::vector<std::byte>& target, std::size_t at, const void* data, std::size_t size) {
  if (at + size > target.size()) {
    target.resize(at + size, std::byte{0});
  }
  std::memcpy(target.data() + at, data, size);
}

std::vector<std::byte> encode_gff4(std::vector<GffTemplateDef> templates,
                                   const GffValue& root_values, std::string_view file_type,
                                   std::string_view type_version = "V1.1") {
  compile_gff4_schema(templates);
  const std::uint32_t template_count = static_cast<std::uint32_t>(templates.size());
  std::uint32_t field_count = 0;
  for (const auto& template_def : templates) {
    field_count += static_cast<std::uint32_t>(template_def.fields.size());
  }
  const std::uint32_t field_offset = 0x1C + 16 * template_count;
  const std::uint32_t data_offset = (field_offset + 12 * field_count + 3) / 4 * 4;
  if (file_type.size() != 4 || type_version.size() != 4) {
    throw SaveGameError("GFF4 file/type version must be four ASCII characters");
  }

  std::vector<std::byte> output;
  output.reserve(data_offset + 1024);
  const auto append_bytes = [&](const void* data, std::size_t size) {
    const auto* begin = static_cast<const std::byte*>(data);
    output.insert(output.end(), begin, begin + size);
  };
  const auto append_u32 = [&](std::uint32_t value) {
    const std::byte bytes[4] = {
        static_cast<std::byte>(value & 0xFF), static_cast<std::byte>((value >> 8) & 0xFF),
        static_cast<std::byte>((value >> 16) & 0xFF), static_cast<std::byte>((value >> 24) & 0xFF)};
    append_bytes(bytes, 4);
  };
  const auto append_u32_be = [&](std::uint32_t value) {
    const std::byte bytes[4] = {
        static_cast<std::byte>((value >> 24) & 0xFF), static_cast<std::byte>((value >> 16) & 0xFF),
        static_cast<std::byte>((value >> 8) & 0xFF), static_cast<std::byte>(value & 0xFF)};
    append_bytes(bytes, 4);
  };
  append_bytes("GFF ", 4);
  append_bytes("V4.0", 4);
  append_bytes("PC  ", 4);
  append_bytes(file_type.data(), 4);
  append_bytes(type_version.data(), 4);
  append_u32(template_count);
  append_u32(data_offset);

  std::uint32_t next_field_offset = field_offset;
  for (const auto& template_def : templates) {
    append_u32_be(template_def.label);
    append_u32(static_cast<std::uint32_t>(template_def.fields.size()));
    append_u32(template_def.fields.empty() ? 0xFFFFFFFF : next_field_offset);
    append_u32(template_def.size);
    if (!template_def.fields.empty()) {
      next_field_offset += 12 * static_cast<std::uint32_t>(template_def.fields.size());
    }
  }
  for (const auto& template_def : templates) {
    for (const auto& field : template_def.fields) {
      append_u32(field.label);
      append_u32((static_cast<std::uint32_t>(field.flags) << 16) | field.code);
      append_u32(field.offset);
    }
  }
  while (output.size() < data_offset) {
    output.push_back(std::byte{0});
  }

  std::vector<std::byte> data(templates[0].size, std::byte{0});
  std::size_t cursor = data.size();
  const auto ensure = [&](std::size_t end) {
    if (end > data.size()) {
      data.resize(end, std::byte{0});
    }
    if (end > cursor) {
      cursor = end;
    }
  };
  const auto alloc = [&](std::size_t size) -> std::uint32_t {
    cursor = (cursor + 3) / 4 * 4;
    const std::size_t start = cursor;
    ensure(start + size);
    return static_cast<std::uint32_t>(start);
  };
  const auto put_u32 = [&](std::size_t at, std::uint32_t value) {
    const std::byte bytes[4] = {
        static_cast<std::byte>(value & 0xFF), static_cast<std::byte>((value >> 8) & 0xFF),
        static_cast<std::byte>((value >> 16) & 0xFF), static_cast<std::byte>((value >> 24) & 0xFF)};
    write_le(data, at, bytes, 4);
  };
  const auto add_string = [&](const std::string& text) -> std::uint32_t {
    if (text.empty()) {
      return 0xFFFFFFFF;
    }
    const auto units = utf8_to_utf16_units(text);
    const std::uint32_t start = alloc(4 + units.size() * 2);
    put_u32(start, static_cast<std::uint32_t>(units.size()));
    std::size_t at = start + 4;
    for (const std::uint16_t unit : units) {
      data[at++] = static_cast<std::byte>(unit & 0xFF);
      data[at++] = static_cast<std::byte>((unit >> 8) & 0xFF);
    }
    return start;
  };

  std::function<void(int, std::size_t, const GffValue&)> write_struct =
      [&](int template_index, std::size_t base, const GffValue& values) {
        const auto& template_def = templates[static_cast<std::size_t>(template_index)];
        for (const auto& field : template_def.fields) {
          const GffValue* value = values.field(field.label);
          const std::size_t absolute = base + field.offset;
          if (field.child >= 0) {
            if ((field.flags & gff4::kFlagList) != 0) {
              const auto& items = value != nullptr ? value->items : std::vector<GffValue>{};
              if (items.empty()) {
                put_u32(absolute, 0xFFFFFFFF);
                continue;
              }
              const auto& child_template = templates[static_cast<std::size_t>(field.child)];
              const std::uint32_t block =
                  alloc(4 + items.size() * static_cast<std::size_t>(child_template.size));
              put_u32(absolute, block);
              put_u32(block, static_cast<std::uint32_t>(items.size()));
              for (std::size_t index = 0; index < items.size(); ++index) {
                write_struct(field.child,
                             block + 4 + index * static_cast<std::size_t>(child_template.size),
                             items[index]);
              }
            } else {
              static const GffValue empty_struct = gv_struct();
              write_struct(field.child, absolute, value != nullptr ? *value : empty_struct);
            }
            continue;
          }
          if ((field.flags & gff4::kFlagList) != 0 && field.code != 14) {
            const auto& items = value != nullptr ? value->items : std::vector<GffValue>{};
            if (items.empty()) {
              put_u32(absolute, 0xFFFFFFFF);
              continue;
            }
            const std::uint32_t width = scalar_size(field.code);
            const std::uint32_t block = alloc(4 + items.size() * width);
            put_u32(absolute, block);
            put_u32(block, static_cast<std::uint32_t>(items.size()));
            for (std::size_t index = 0; index < items.size(); ++index) {
              const std::size_t at = block + 4 + index * width;
              if (field.code == 8) {
                const float converted = static_cast<float>(items[index].number);
                const auto raw = std::bit_cast<std::uint32_t>(converted);
                put_u32(at, raw);
              } else if (width == 1) {
                const std::byte byte = static_cast<std::byte>(items[index].integer & 0xFF);
                write_le(data, at, &byte, 1);
              } else if (width == 2) {
                const std::uint16_t word =
                    static_cast<std::uint16_t>(items[index].integer & 0xFFFF);
                const std::byte bytes[2] = {static_cast<std::byte>(word & 0xFF),
                                            static_cast<std::byte>((word >> 8) & 0xFF)};
                write_le(data, at, bytes, 2);
              } else {
                put_u32(at, static_cast<std::uint32_t>(items[index].integer));
              }
            }
            continue;
          }
          if (field.code == 14) {
            if ((field.flags & gff4::kFlagList) != 0) {
              const auto& items = value != nullptr ? value->items : std::vector<GffValue>{};
              if (items.empty()) {
                put_u32(absolute, 0xFFFFFFFF);
                continue;
              }
              const std::uint32_t block = alloc(4 + 4 * items.size());
              put_u32(absolute, block);
              put_u32(block, static_cast<std::uint32_t>(items.size()));
              for (std::size_t index = 0; index < items.size(); ++index) {
                put_u32(block + 4 + static_cast<std::uint32_t>(index * 4),
                        add_string(items[index].text));
              }
              continue;
            }
            const std::string text = value != nullptr ? value->text : std::string();
            put_u32(absolute, add_string(text));
            continue;
          }
          if (field.code == 17) {
            const std::uint32_t strref = value != nullptr ? value->strref : 0U;
            const std::string text = value != nullptr ? value->text : std::string();
            put_u32(absolute, strref);
            put_u32(absolute + 4, add_string(text));
            continue;
          }
          const double number = value != nullptr ? value->number : 0.0;
          const std::int64_t integer = value != nullptr ? value->integer : 0;
          switch (field.code) {
            case 0: {
              const std::byte byte = static_cast<std::byte>(integer & 0xFF);
              write_le(data, absolute, &byte, 1);
              break;
            }
            case 2: {
              const std::uint16_t word = static_cast<std::uint16_t>(integer & 0xFFFF);
              const std::byte bytes[2] = {static_cast<std::byte>(word & 0xFF),
                                          static_cast<std::byte>((word >> 8) & 0xFF)};
              write_le(data, absolute, bytes, 2);
              break;
            }
            case 4:
              put_u32(absolute, static_cast<std::uint32_t>(integer & 0xFFFFFFFF));
              break;
            case 5:
              put_u32(absolute, static_cast<std::uint32_t>(static_cast<std::int32_t>(integer)));
              break;
            case 8: {
              const float converted = static_cast<float>(number);
              write_le(data, absolute, &converted, sizeof(converted));
              break;
            }
            case 10:
            case 13: {
              const int count = field.code == 10 ? 3 : 4;
              for (int index = 0; index < count; ++index) {
                const float converted = static_cast<float>(
                    value != nullptr ? value->components[static_cast<std::size_t>(index)] : 0.0);
                write_le(data, absolute + static_cast<std::size_t>(index) * 4, &converted,
                         sizeof(converted));
              }
              break;
            }
            default:
              throw SaveGameError("unsupported save scalar type");
          }
        }
      };
  write_struct(0, 0, root_values);

  output.insert(output.end(), data.begin(), data.end());
  return output;
}

GffTemplateDef template_version() {
  GffTemplateDef def;
  def.raw.push_back(raw_scalar(kSaveCheatUsed, 0));
  def.raw.push_back(raw_scalar(kSaveBuildNumber, 5));
  def.raw.push_back(raw_scalar(kSaveVersionInternal, 5));
  return def;
}

std::vector<GffTemplateDef> save_templates(bool include_morph) {
  // Template order follows the Python oracle's depth-first schema compile.
  std::vector<GffTemplateDef> templates(24);
  templates[0].raw = {
      raw_child(kCampaign, 1, gff4::kFlagStruct),
      raw_child(kAreaList, 8, gff4::kFlagList | gff4::kFlagStruct),
      raw_child(kPlayerChar, 15, gff4::kFlagStruct),
      raw_child(kPartyList, 18, gff4::kFlagStruct),
      raw_child(kSaveVersion, 22, gff4::kFlagStruct),
  };
  templates[1].raw = {raw_scalar(kCampaignResource, 14),
                      raw_child(kCampaignJournal, 2, gff4::kFlagStruct),
                      raw_child(kCampaignGroupList, 23, gff4::kFlagList | gff4::kFlagStruct)};
  templates[2].raw = {
      raw_child(kJournalActiveList, 3, gff4::kFlagList | gff4::kFlagStruct),
      raw_child(kJournalCompleteList, 3, gff4::kFlagList | gff4::kFlagStruct),
      raw_scalar(kJournalStoryPlot, 14),
      raw_scalar(kJournalStoryText, 17),
      raw_child(kJournalDestinationList, 4, gff4::kFlagList | gff4::kFlagStruct),
      raw_child(kJournalConversationList, 5, gff4::kFlagList | gff4::kFlagStruct),
      raw_child(kJournalOrphanList, 3, gff4::kFlagList | gff4::kFlagStruct),
      raw_child(kJournalGroupList, 7, gff4::kFlagList | gff4::kFlagStruct),
  };
  templates[3].raw = {
      raw_scalar(kJournalTitle, 17),      raw_scalar(kJournalText, 17),
      raw_scalar(kJournalParentPlot, 14), raw_scalar(kJournalResRef, 14),
      raw_scalar(kJournalAreaTag, 14),    raw_scalar(kJournalQuestCompleted, 0),
      raw_scalar(kJournalQuestGroup, 14), raw_scalar(kJournalQuestUpdated, 0),
      raw_scalar(kJournalOfferId, 14),
  };
  templates[4].raw = {
      raw_scalar(kJournalDestinationTag, 14),
      raw_scalar(kJournalDestinationPlots, 14, gff4::kFlagList),
  };
  templates[5].raw = {
      raw_child(kJournalConversationLines, 6, gff4::kFlagList | gff4::kFlagStruct),
  };
  templates[6].raw = {
      raw_scalar(kConversationLineFirst, 4),
      raw_scalar(kConversationLineSecond, 4),
      raw_scalar(kConversationLineFlag, 0),
  };
  templates[7].raw = {
      raw_scalar(kJournalGroupName, 14),
      raw_scalar(kJournalGroupFlag1, 0),
      raw_scalar(kJournalGroupFlag2, 0),
      raw_scalar(kJournalGroupType, 2),
  };
  templates[8].raw = {
      raw_scalar(kAreaTemplateResRef, 14),
      raw_scalar(kAreaObjectId, 4),
      raw_child(kAreaPlaceables, 9, gff4::kFlagList | gff4::kFlagStruct),
      raw_child(kAreaCreatures, 10, gff4::kFlagList | gff4::kFlagStruct),
      raw_child(kAreaWaypoints, 13, gff4::kFlagList | gff4::kFlagStruct),
      raw_scalar(kAreaMinCreatureImportance, 5),
      raw_child(kAreaTriggers, 14, gff4::kFlagList | gff4::kFlagStruct),
  };
  templates[9].raw = {
      raw_scalar(kObjectTemplateResRef, 14),
      raw_scalar(kObjectPosition, 10),
      raw_scalar(kObjectOrientation, 13),
      raw_scalar(kObjectId, 5),
      raw_scalar(kPlaceableState, 5),
      raw_scalar(kPlaceableUsable, 0),
      raw_scalar(kObjectActive, 0),
      raw_scalar(kObjectTag, 14),
      raw_scalar(kObjectPlot, 0),
  };
  templates[10].raw = {
      raw_scalar(kObjectTemplateResRef, 14),
      raw_scalar(kObjectPosition, 10),
      raw_scalar(kObjectOrientation, 13),
      raw_scalar(kObjectId, 5),
      raw_scalar(kObjectActive, 0),
      raw_scalar(kObjectTag, 14),
      raw_scalar(kObjectPlot, 0),
      raw_child(kCreatureStats, 11, gff4::kFlagStruct),
      raw_scalar(kObjectRank, 4),
      raw_scalar(kCreatureGroup, 4),
      raw_scalar(kCreatureTeam, 5),
  };
  templates[11].raw = {
      raw_child(kCreatureStatPropertyList, 12, gff4::kFlagList | gff4::kFlagStruct),
      raw_scalar(kPlayerSpellList, 4, gff4::kFlagList),
      raw_scalar(kPlayerTalentList, 4, gff4::kFlagList),
      raw_scalar(kPlayerSkillList, 4, gff4::kFlagList),
  };
  templates[12].raw = {
      raw_scalar(kCreatureStatPropertyIndex, 2),    raw_scalar(kCreatureStatPropertyBase, 8),
      raw_scalar(kCreatureStatPropertyModifier, 8), raw_scalar(kCreatureStatPropertyCurrent, 8),
      raw_scalar(kCreatureStatPropertyRegen, 5),    raw_scalar(kCreatureStatPropertyComregen, 5),
  };
  templates[13].raw = {
      raw_scalar(kObjectPosition, 10),
      raw_scalar(kObjectOrientation, 13),
      raw_scalar(kObjectId, 5),
      raw_scalar(kObjectActive, 0),
      raw_scalar(kObjectTag, 14),
      raw_scalar(kWaypointMapNote, 0),
      raw_scalar(kWaypointMapNoteEnabled, 0),
      raw_scalar(kWaypointMapNoteType, 4),
  };
  templates[14].raw = {
      raw_scalar(kObjectId, 5),
      raw_scalar(kObjectTag, 14),
      raw_scalar(kObjectPosition, 10),
      raw_scalar(kObjectOrientation, 13),
      raw_scalar(kObjectTemplateResRef, 14),
      raw_scalar(kObjectActive, 0),
      raw_scalar(kObjectEventScript, 14),
      raw_scalar(kTriggerType, 5),
  };
  templates[15].raw = {
      raw_child(kPlayerCharChar, 16, gff4::kFlagStruct),
      raw_scalar(kPlayerMapZoom, 8),
      raw_scalar(kPlayerMapLegend, 0),
      raw_scalar(kPlayerTimePlayed, 5),
  };
  templates[16].raw = {
      raw_scalar(kObjectTemplateResRef, 14),
      raw_scalar(kObjectPosition, 10),
      raw_scalar(kObjectOrientation, 13),
      raw_scalar(kObjectId, 5),
      raw_scalar(kObjectName, 17),
      raw_scalar(kObjectActive, 0),
      raw_child(kPlayerAppearance, 17, gff4::kFlagStruct),
      raw_scalar(kPlayerSoundSet, 14),
      raw_scalar(kObjectPlot, 0),
      raw_child(kCreatureStats, 11, gff4::kFlagStruct),
      raw_scalar(kPlayerPortraitPitch, 8),
      raw_scalar(kPlayerPortraitYaw, 8),
      raw_scalar(kPlayerPortraitBackground, 8),
      raw_scalar(kPlayerPortraitExpression, 8),
      raw_scalar(kPlayerPortraitDistance, 8),
      raw_scalar(kPlayerPortraitHorizontal, 8),
      raw_scalar(kPlayerPortraitVertical, 8),
  };
  if (include_morph) {
    templates[16].raw.push_back(raw_scalar(kPlayerMorph, 0, gff4::kFlagList));
  }
  templates[17].raw = {
      raw_scalar(kAppearanceType, 5),
      raw_scalar(kAppearanceGender, 0),
      raw_scalar(kAppearanceMorphName, 14),
  };
  templates[18].raw = {
      raw_scalar(kPartyLeader, 4),
      raw_scalar(kPartySelectedCharacter, 4),
      raw_scalar(kPartyMoney, 5),
      raw_child(kPartyPoolMembers, 10, gff4::kFlagList | gff4::kFlagStruct),
      raw_child(kPartyPlotManager, 19, gff4::kFlagStruct),
      raw_child(kPartyApprovalList, 21, gff4::kFlagList | gff4::kFlagStruct),
  };
  templates[19].raw = {raw_child(kPlotList, 20, gff4::kFlagList | gff4::kFlagStruct),
                       raw_scalar(kJournalUnreadCodexList, 14, gff4::kFlagList)};
  templates[20].raw = {
      raw_scalar(kPlotGuid, 14),  raw_scalar(kPlotFlags1, 4), raw_scalar(kPlotFlags2, 4),
      raw_scalar(kPlotFlags3, 4), raw_scalar(kPlotFlags4, 4),
  };
  templates[21].raw = {
      raw_scalar(kPartyApprovalId, 4),
      raw_scalar(kPartyApprovalLevel, 5),
      raw_scalar(kPartyApprovalDesc, 17),
  };
  templates[22] = template_version();
  templates[23].raw = {
      raw_scalar(kCampaignGroupId, 4),
      raw_scalar(kCampaignGroupHostiles, 4, gff4::kFlagList),
  };
  return templates;
}
GffValue build_save_root_values(const SaveGame& save) {
  GffValue root = gv_struct();
  const auto build_creature_value = [](const SavedCreature& item) {
    GffValue entry = gv_struct();
    gv_set(entry, kObjectTemplateResRef, gv_text(item.template_resref));
    gv_set(entry, kObjectPosition,
           gv_vector({item.position[0], item.position[1], item.position[2]}));
    gv_set(entry, kObjectOrientation,
           gv_vector({item.orientation[0], item.orientation[1], item.orientation[2],
                      item.orientation[3]}));
    gv_set(entry, kObjectId, gv_scalar(item.object_id));
    gv_set(entry, kObjectActive, gv_scalar(item.active ? 1 : 0));
    gv_set(entry, kObjectTag, gv_text(item.tag));
    gv_set(entry, kObjectPlot, gv_scalar(item.plot ? 1 : 0));
    GffValue stats = gv_struct();
    GffValue properties = gv_list();
    if (item.health != 0 || item.max_health != 0) {
      GffValue property = gv_struct();
      gv_set(property, kCreatureStatPropertyIndex, gv_scalar(kCreatureHealthPropertyIndex));
      gv_set(property, kCreatureStatPropertyBase, gv_float(static_cast<double>(item.max_health)));
      gv_set(property, kCreatureStatPropertyModifier, gv_float(0.0));
      gv_set(property, kCreatureStatPropertyCurrent, gv_float(static_cast<double>(item.health)));
      gv_set(property, kCreatureStatPropertyRegen, gv_scalar(0));
      gv_set(property, kCreatureStatPropertyComregen, gv_scalar(0));
      properties.items.push_back(std::move(property));
    }
    gv_set(stats, kCreatureStatPropertyList, std::move(properties));
    gv_set(stats, kPlayerSpellList, gv_list());
    gv_set(stats, kPlayerTalentList, gv_list());
    gv_set(stats, kPlayerSkillList, gv_list());
    gv_set(entry, kCreatureStats, std::move(stats));
    gv_set(entry, kObjectRank, gv_scalar(item.rank));
    gv_set(entry, kCreatureGroup, gv_scalar(item.group_id));
    gv_set(entry, kCreatureTeam, gv_scalar(item.team_id));
    return entry;
  };
  {
    GffValue campaign = gv_struct();
    gv_set(campaign, kCampaignResource, gv_text(save.campaign_resource));
    GffValue journal = gv_struct();
    auto append_journal = [](GffValue& list, const SavedJournalEntry& entry) {
      GffValue item = gv_struct();
      gv_set(item, kJournalTitle, gv_tlk(entry.title_strref, entry.title));
      gv_set(item, kJournalText, gv_tlk(entry.text_strref, entry.text));
      gv_set(item, kJournalParentPlot, gv_text(entry.parent_plot));
      gv_set(item, kJournalResRef, gv_text(entry.resref));
      gv_set(item, kJournalAreaTag, gv_text(entry.area_tag));
      gv_set(item, kJournalQuestCompleted, gv_scalar(entry.completed ? 1 : 0));
      gv_set(item, kJournalQuestGroup, gv_text(entry.group_name));
      gv_set(item, kJournalQuestUpdated, gv_scalar(entry.updated ? 1 : 0));
      gv_set(item, kJournalOfferId, gv_text(entry.offer_id));
      list.items.push_back(std::move(item));
    };
    GffValue active = gv_list();
    for (const auto& entry : save.journal_active) {
      append_journal(active, entry);
    }
    GffValue completed = gv_list();
    for (const auto& entry : save.journal_completed) {
      append_journal(completed, entry);
    }
    gv_set(journal, kJournalActiveList, std::move(active));
    gv_set(journal, kJournalCompleteList, std::move(completed));
    gv_set(journal, kJournalStoryPlot, gv_text(save.journal_story_plot));
    gv_set(journal, kJournalStoryText,
           gv_tlk(save.journal_story_text_strref, save.journal_story_text));
    GffValue destinations = gv_list();
    for (const auto& destination : save.journal_destinations) {
      GffValue entry = gv_struct();
      gv_set(entry, kJournalDestinationTag, gv_text(destination.tag));
      GffValue plots = gv_list();
      for (const auto& plot : destination.plots) {
        plots.items.push_back(gv_text(plot));
      }
      gv_set(entry, kJournalDestinationPlots, std::move(plots));
      destinations.items.push_back(std::move(entry));
    }
    gv_set(journal, kJournalDestinationList, std::move(destinations));
    GffValue conversations = gv_list();
    for (const auto& conversation : save.journal_conversations) {
      GffValue entry = gv_struct();
      GffValue lines = gv_list();
      for (const auto& line : conversation.lines) {
        GffValue line_entry = gv_struct();
        gv_set(line_entry, kConversationLineFirst, gv_scalar(line.first));
        gv_set(line_entry, kConversationLineSecond, gv_scalar(line.second));
        gv_set(line_entry, kConversationLineFlag, gv_scalar(line.flag));
        lines.items.push_back(std::move(line_entry));
      }
      gv_set(entry, kJournalConversationLines, std::move(lines));
      conversations.items.push_back(std::move(entry));
    }
    gv_set(journal, kJournalConversationList, std::move(conversations));
    GffValue orphans = gv_list();
    for (const auto& entry : save.journal_orphans) {
      append_journal(orphans, entry);
    }
    gv_set(journal, kJournalOrphanList, std::move(orphans));
    GffValue groups = gv_list();
    for (const auto& group : save.plot_groups) {
      GffValue entry = gv_struct();
      gv_set(entry, kJournalGroupName, gv_text(group.name));
      gv_set(entry, kJournalGroupFlag1, gv_scalar(group.flag1));
      gv_set(entry, kJournalGroupFlag2, gv_scalar(group.flag2));
      gv_set(entry, kJournalGroupType, gv_scalar(group.group_type));
      groups.items.push_back(std::move(entry));
    }
    gv_set(journal, kJournalGroupList, std::move(groups));
    gv_set(campaign, kCampaignJournal, std::move(journal));
    GffValue hostility_rows = gv_list();
    for (const auto& row : save.group_hostilities) {
      GffValue entry = gv_struct();
      gv_set(entry, kCampaignGroupId, gv_scalar(row.group_id));
      GffValue hostiles = gv_list();
      for (const std::int32_t group : row.hostiles) {
        hostiles.items.push_back(gv_scalar(group));
      }
      gv_set(entry, kCampaignGroupHostiles, std::move(hostiles));
      hostility_rows.items.push_back(std::move(entry));
    }
    gv_set(campaign, kCampaignGroupList, std::move(hostility_rows));
    gv_set(root, kCampaign, std::move(campaign));
  }
  {
    GffValue areas = gv_list();
    for (const auto& area : save.areas) {
      GffValue saved_area = gv_struct();
      gv_set(saved_area, kAreaTemplateResRef, gv_text(area.resref));
      gv_set(saved_area, kAreaObjectId, gv_scalar(area.object_id));
      GffValue placeables = gv_list();
      for (const auto& item : area.placeables) {
        GffValue entry = gv_struct();
        gv_set(entry, kObjectTemplateResRef, gv_text(item.template_resref));
        gv_set(entry, kObjectPosition,
               gv_vector({item.position[0], item.position[1], item.position[2]}));
        gv_set(entry, kObjectOrientation,
               gv_vector({item.orientation[0], item.orientation[1], item.orientation[2],
                          item.orientation[3]}));
        gv_set(entry, kObjectId, gv_scalar(item.object_id));
        gv_set(entry, kPlaceableState, gv_scalar(item.state));
        gv_set(entry, kPlaceableUsable, gv_scalar(item.usable ? 1 : 0));
        gv_set(entry, kObjectActive, gv_scalar(item.active ? 1 : 0));
        gv_set(entry, kObjectTag, gv_text(item.tag));
        gv_set(entry, kObjectPlot, gv_scalar(item.plot ? 1 : 0));
        placeables.items.push_back(std::move(entry));
      }
      gv_set(saved_area, kAreaPlaceables, std::move(placeables));
      GffValue creatures = gv_list();
      for (const auto& item : area.creatures) {
        creatures.items.push_back(build_creature_value(item));
      }
      gv_set(saved_area, kAreaCreatures, std::move(creatures));
      GffValue waypoints = gv_list();
      for (const auto& item : area.waypoints) {
        GffValue entry = gv_struct();
        gv_set(entry, kObjectPosition,
               gv_vector({item.position[0], item.position[1], item.position[2]}));
        gv_set(entry, kObjectOrientation,
               gv_vector({item.orientation[0], item.orientation[1], item.orientation[2],
                          item.orientation[3]}));
        gv_set(entry, kObjectId, gv_scalar(item.object_id));
        gv_set(entry, kObjectActive, gv_scalar(item.active ? 1 : 0));
        gv_set(entry, kObjectTag, gv_text(item.tag));
        gv_set(entry, kWaypointMapNote, gv_scalar(item.map_note ? 1 : 0));
        gv_set(entry, kWaypointMapNoteEnabled, gv_scalar(item.map_note_enabled ? 1 : 0));
        gv_set(entry, kWaypointMapNoteType, gv_scalar(item.map_note_type));
        waypoints.items.push_back(std::move(entry));
      }
      gv_set(saved_area, kAreaWaypoints, std::move(waypoints));
      gv_set(saved_area, kAreaMinCreatureImportance, gv_scalar(area.min_creature_importance));
      GffValue triggers = gv_list();
      for (const auto& item : area.triggers) {
        GffValue entry = gv_struct();
        gv_set(entry, kObjectId, gv_scalar(item.object_id));
        gv_set(entry, kObjectTag, gv_text(item.tag));
        gv_set(entry, kObjectPosition,
               gv_vector({item.position[0], item.position[1], item.position[2]}));
        gv_set(entry, kObjectOrientation,
               gv_vector({item.orientation[0], item.orientation[1], item.orientation[2],
                          item.orientation[3]}));
        gv_set(entry, kObjectTemplateResRef, gv_text(item.template_resref));
        gv_set(entry, kObjectActive, gv_scalar(item.active ? 1 : 0));
        gv_set(entry, kObjectEventScript, gv_text(item.event_script));
        gv_set(entry, kTriggerType, gv_scalar(item.trigger_type));
        triggers.items.push_back(std::move(entry));
      }
      gv_set(saved_area, kAreaTriggers, std::move(triggers));
      areas.items.push_back(std::move(saved_area));
    }
    gv_set(root, kAreaList, std::move(areas));
  }
  {
    GffValue player_section = gv_struct();
    GffValue player = gv_struct();
    gv_set(player, kObjectTemplateResRef, gv_text(save.player.template_resref));
    gv_set(player, kObjectPosition,
           gv_vector({save.player.position[0], save.player.position[1], save.player.position[2]}));
    gv_set(player, kObjectOrientation,
           gv_vector({save.player.orientation[0], save.player.orientation[1],
                      save.player.orientation[2], save.player.orientation[3]}));
    gv_set(player, kObjectId, gv_scalar(save.player.object_id));
    gv_set(player, kObjectName, gv_tlk(save.player.name_strref, save.player.name));
    gv_set(player, kObjectActive, gv_scalar(save.player.active ? 1 : 0));
    GffValue appearance = gv_struct();
    gv_set(appearance, kAppearanceType, gv_scalar(save.player.appearance_type));
    gv_set(appearance, kAppearanceGender, gv_scalar(save.player.appearance_gender));
    gv_set(appearance, kAppearanceMorphName, gv_text(save.player.appearance_morph_name));
    gv_set(player, kPlayerAppearance, std::move(appearance));
    gv_set(player, kPlayerSoundSet, gv_text(save.player.sound_set));
    gv_set(player, kObjectPlot, gv_scalar(0));
    {
      GffValue stats = gv_struct();
      GffValue properties = gv_list();
      for (const auto& item : save.player.stats) {
        GffValue property = gv_struct();
        gv_set(property, kCreatureStatPropertyIndex, gv_scalar(item.index));
        gv_set(property, kCreatureStatPropertyBase, gv_float(item.base));
        gv_set(property, kCreatureStatPropertyModifier, gv_float(item.modifier));
        gv_set(property, kCreatureStatPropertyCurrent,
               gv_float(item.has_current ? item.current : item.base + item.modifier));
        gv_set(property, kCreatureStatPropertyRegen, gv_scalar(0));
        gv_set(property, kCreatureStatPropertyComregen, gv_scalar(0));
        properties.items.push_back(std::move(property));
      }
      gv_set(stats, kCreatureStatPropertyList, std::move(properties));
      auto int_items = [](const std::vector<std::int32_t>& values) {
        GffValue list = gv_list();
        for (const std::int32_t value : values) {
          list.items.push_back(gv_scalar(value));
        }
        return list;
      };
      gv_set(stats, kPlayerSpellList, int_items(save.player.spells));
      gv_set(stats, kPlayerTalentList, int_items(save.player.talents));
      gv_set(stats, kPlayerSkillList, int_items(save.player.skills));
      gv_set(player, kCreatureStats, std::move(stats));
    }
    {
      gv_set(player, kPlayerPortraitPitch, gv_float(save.player.portrait.pitch));
      gv_set(player, kPlayerPortraitYaw, gv_float(save.player.portrait.yaw));
      gv_set(player, kPlayerPortraitBackground, gv_float(save.player.portrait.background));
      gv_set(player, kPlayerPortraitExpression, gv_float(save.player.portrait.expression));
      gv_set(player, kPlayerPortraitDistance, gv_float(save.player.portrait.distance));
      gv_set(player, kPlayerPortraitHorizontal, gv_float(save.player.portrait.horizontal));
      gv_set(player, kPlayerPortraitVertical, gv_float(save.player.portrait.vertical));
    if (!save.player.morph_blob.empty()) {
      GffValue blob = gv_list();
      blob.items.reserve(save.player.morph_blob.size());
      for (const std::uint8_t byte : save.player.morph_blob) {
        blob.items.push_back(gv_scalar(byte));
      }
      gv_set(player, kPlayerMorph, std::move(blob));
    }
    }
    gv_set(player_section, kPlayerCharChar, std::move(player));
    gv_set(player_section, kPlayerMapZoom, gv_float(save.player.map_zoom));
    gv_set(player_section, kPlayerMapLegend, gv_scalar(save.player.map_legend));
    gv_set(player_section, kPlayerTimePlayed, gv_scalar(save.player.time_played));
    gv_set(root, kPlayerChar, std::move(player_section));
  }
  {
    GffValue party = gv_struct();
    gv_set(party, kPartyLeader, gv_scalar(save.party_leader_id));
    gv_set(party, kPartySelectedCharacter, gv_scalar(save.selected_character_id));
    gv_set(party, kPartyMoney, gv_scalar(save.money));
    GffValue followers = gv_list();
    for (const auto& item : save.party_followers) {
      followers.items.push_back(build_creature_value(item));
    }
    gv_set(party, kPartyPoolMembers, std::move(followers));
    GffValue approvals = gv_list();
    for (const auto& item : save.party_approvals) {
      GffValue entry = gv_struct();
      gv_set(entry, kPartyApprovalId, gv_scalar(item.object_id));
      gv_set(entry, kPartyApprovalLevel, gv_scalar(item.approval));
      gv_set(entry, kPartyApprovalDesc, gv_tlk(item.description_strref, item.description));
      approvals.items.push_back(std::move(entry));
    }
    gv_set(party, kPartyApprovalList, std::move(approvals));
    GffValue manager = gv_struct();
    GffValue plots = gv_list();
    std::vector<const SavedPlotFlag*> ordered;
    ordered.reserve(save.plot_flags.size());
    for (const auto& item : save.plot_flags) {
      ordered.push_back(&item);
    }
    const auto lower = [](std::string value) {
      for (char& character : value) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
      }
      return value;
    };
    std::sort(ordered.begin(), ordered.end(),
              [&](const SavedPlotFlag* left, const SavedPlotFlag* right) {
                const std::string left_key = lower(left->guid);
                const std::string right_key = lower(right->guid);
                if (left_key != right_key) {
                  return left_key < right_key;
                }
                return left < right;
              });
    for (const SavedPlotFlag* item : ordered) {
      GffValue entry = gv_struct();
      gv_set(entry, kPlotGuid, gv_text(item->guid));
      gv_set(entry, kPlotFlags1, gv_scalar(item->words[0] & 0xFFFFFFFF));
      gv_set(entry, kPlotFlags2, gv_scalar(item->words[1] & 0xFFFFFFFF));
      gv_set(entry, kPlotFlags3, gv_scalar(item->words[2] & 0xFFFFFFFF));
      gv_set(entry, kPlotFlags4, gv_scalar(item->words[3] & 0xFFFFFFFF));
      plots.items.push_back(std::move(entry));
    }
    gv_set(manager, kPlotList, std::move(plots));
    GffValue unread = gv_list();
    for (const auto& codex : save.unread_codex) {
      unread.items.push_back(gv_text(codex));
    }
    gv_set(manager, kJournalUnreadCodexList, std::move(unread));
    gv_set(party, kPartyPlotManager, std::move(manager));
    gv_set(root, kPartyList, std::move(party));
  }
  {
    GffValue version = gv_struct();
    gv_set(version, kSaveCheatUsed, gv_scalar(save.cheat_used ? 1 : 0));
    gv_set(version, kSaveBuildNumber, gv_scalar(save.version_build));
    gv_set(version, kSaveVersionInternal, gv_scalar(save.version_internal));
    gv_set(root, kSaveVersion, std::move(version));
  }
  return root;
}

}  // namespace

std::vector<std::byte> build_metadata_bytes(const SaveMetadata& metadata) {
  std::vector<GffTemplateDef> templates(1);
  templates[0].raw = {
      raw_scalar(kMetaDescription, 14), raw_scalar(kMetaAreaName, 14),
      raw_scalar(kMetaTimePlayed, 5),   raw_scalar(kMetaLevel, 5),
      raw_scalar(kMetaClass, 5),        raw_scalar(kMetaGender, 5),
      raw_scalar(kMetaRace, 5),         raw_scalar(kMetaBackground, 5),
      raw_scalar(kMetaName, 14),        raw_scalar(kMetaSaveName, 14),
      raw_scalar(kMetaModuleList, 14),  raw_scalar(kMetaModuleOverrideList, 14),
  };
  GffValue root = gv_struct();
  gv_set(root, kMetaDescription, gv_text(metadata.description));
  gv_set(root, kMetaAreaName, gv_text(metadata.area_name));
  gv_set(root, kMetaTimePlayed, gv_scalar(metadata.time_played));
  gv_set(root, kMetaLevel, gv_scalar(metadata.level));
  gv_set(root, kMetaClass, gv_scalar(metadata.class_id));
  gv_set(root, kMetaGender, gv_scalar(metadata.gender));
  gv_set(root, kMetaRace, gv_scalar(metadata.race));
  gv_set(root, kMetaBackground, gv_scalar(metadata.background));
  gv_set(root, kMetaName, gv_text(metadata.name));
  gv_set(root, kMetaSaveName, gv_text(metadata.save_name));
  gv_set(root, kMetaModuleList, gv_text(metadata.module_list));
  gv_set(root, kMetaModuleOverrideList, gv_text(metadata.module_override_list));
  return encode_gff4(std::move(templates), root, "SVMT", "V1.1");
}

std::vector<std::byte> build_save_bytes(const SaveGame& save) {
  return encode_gff4(save_templates(!save.player.morph_blob.empty()),
                     build_save_root_values(save), "SAVE", "V1.1");
}

std::size_t write_new_save(const std::filesystem::path& save_path,
                           const std::filesystem::path& metadata_path, const SaveGame& save,
                           const SaveMetadata& metadata) {
  const auto save_bytes = build_save_bytes(save);
  const auto metadata_bytes = build_metadata_bytes(metadata);
  std::error_code error;
  if (!save_path.parent_path().empty()) {
    std::filesystem::create_directories(save_path.parent_path(), error);
  }
  {
    std::ofstream save_handle(save_path, std::ios::binary | std::ios::trunc);
    if (!save_handle) {
      throw SaveGameError("cannot open save output: " + save_path.string());
    }
    save_handle.write(reinterpret_cast<const char*>(save_bytes.data()),
                      static_cast<std::streamsize>(save_bytes.size()));
  }
  {
    const std::filesystem::path meta_path =
        metadata_path.empty() ? std::filesystem::path(save_path.string() + ".met") : metadata_path;
    std::ofstream meta_handle(meta_path, std::ios::binary | std::ios::trunc);
    if (!meta_handle) {
      throw SaveGameError("cannot open metadata output: " + meta_path.string());
    }
    meta_handle.write(reinterpret_cast<const char*>(metadata_bytes.data()),
                      static_cast<std::streamsize>(metadata_bytes.size()));
  }
  return save_bytes.size();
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
    const std::size_t size = decl->type == 0 || decl->type == 1                      ? 1
                             : decl->type == 2 || decl->type == 3                    ? 2
                             : decl->type == 4 || decl->type == 5 || decl->type == 8 ? 4
                             : decl->type == 6 || decl->type == 7                    ? 8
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
      buffer[offset + index] = static_cast<std::byte>((raw >> (8 * index)) & 0xFFU);
    }
  }

  void put_float(const gff4::Struct4& target, std::uint32_t label, double value) {
    const auto* decl = declaration(target, label);
    if (decl == nullptr || decl->type != 8) {
      return;
    }
    const std::size_t offset = static_cast<std::size_t>(target.position) + decl->offset;
    if (offset + 4 > buffer.size()) {
      return;
    }
    const float as_float = static_cast<float>(value);
    const std::uint32_t raw = std::bit_cast<std::uint32_t>(as_float);
    for (std::size_t byte = 0; byte < 4; ++byte) {
      buffer[offset + byte] = static_cast<std::byte>((raw >> (8 * byte)) & 0xFFU);
    }
  }

  [[nodiscard]] bool has_field(const gff4::Struct4& target, std::uint32_t label) {
    return declaration(target, label) != nullptr;
  }

  void write_int_list(const gff4::Struct4& target, std::uint32_t label,
                      const std::vector<std::int32_t>& values) {
    const auto* decl = declaration(target, label);
    if (decl == nullptr || !decl->is_list()) {
      return;
    }
    std::uint32_t pointer = 0xFFFFFFFFU;
    if (!values.empty()) {
      std::vector<std::byte> block(4 + values.size() * 4, std::byte{0});
      put_u32_blob(block, 0, static_cast<std::uint32_t>(values.size()));
      for (std::size_t index = 0; index < values.size(); ++index) {
        put_u32_blob(block, 4 + index * 4, static_cast<std::uint32_t>(values[index]));
      }
      pointer = append_blob(block);
    }
    put_pointer_at(target, label, pointer);
  }

  static void put_float_at(std::vector<std::byte>& blob, std::size_t offset, double value) {
    const float converted = static_cast<float>(value);
    const std::uint32_t raw = std::bit_cast<std::uint32_t>(converted);
    put_u32_blob(blob, offset, raw);
  }

  void write_stat_list(const gff4::Struct4& target, std::uint32_t label,
                       const std::vector<SavedStatProperty>& entries) {
    const auto* decl = declaration(target, label);
    if (decl == nullptr) {
      return;
    }
    std::uint32_t pointer = 0xFFFFFFFFU;
    if (!entries.empty()) {
      const auto& entry_template = document.template_by_index(decl->type);
      std::vector<std::byte> block(4 + entries.size() * entry_template.size, std::byte{0});
      put_u32_blob(block, 0, static_cast<std::uint32_t>(entries.size()));
      for (std::size_t index = 0; index < entries.size(); ++index) {
        const auto& property = entries[index];
        const std::size_t base = 4 + index * entry_template.size;
        for (const auto& field_decl : entry_template.fields) {
          const std::size_t at = base + field_decl.offset;
          if (field_decl.label == kCreatureStatPropertyIndex) {
            put_scalar_blob(block, at, field_decl.type, property.index);
          } else if (field_decl.label == kCreatureStatPropertyBase) {
            put_float_at(block, at, property.base);
          } else if (field_decl.label == kCreatureStatPropertyModifier) {
            put_float_at(block, at, property.modifier);
          } else if (field_decl.label == kCreatureStatPropertyCurrent) {
            put_float_at(block, at,
                         property.has_current ? property.current
                                              : property.base + property.modifier);
          } else if (field_decl.label == kCreatureStatPropertyRegen ||
                     field_decl.label == kCreatureStatPropertyComregen) {
            put_scalar_blob(block, at, field_decl.type, 0);
          }
        }
      }
      pointer = append_blob(block);
    }
    put_pointer_at(target, label, pointer);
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
        buffer[offset + index * 4 + byte] = static_cast<std::byte>((raw >> (8 * byte)) & 0xFFU);
      }
    }
  }
  static void put_u32_blob(std::vector<std::byte>& blob, std::size_t offset, std::uint32_t value) {
    for (std::size_t index = 0; index < 4; ++index) {
      blob[offset + index] = std::byte{static_cast<unsigned char>((value >> (8 * index)) & 0xFFU)};
    }
  }

  std::uint32_t append_blob(const std::vector<std::byte>& blob) {
    const std::size_t start = buffer.size();
    buffer.insert(buffer.end(), blob.begin(), blob.end());
    return static_cast<std::uint32_t>(start - document.header.data_offset);
  }

  std::uint32_t append_string(const std::string& value) {
    if (value.empty()) {
      return 0xFFFFFFFFU;
    }
    const auto units = utf8_to_utf16_units(value);
    std::vector<std::byte> blob(4 + units.size() * 2, std::byte{0});
    put_u32_blob(blob, 0, static_cast<std::uint32_t>(units.size()));
    for (std::size_t index = 0; index < units.size(); ++index) {
      blob[4 + index * 2] = std::byte{static_cast<unsigned char>(units[index] & 0xFFU)};
      blob[4 + index * 2 + 1] = std::byte{static_cast<unsigned char>((units[index] >> 8) & 0xFFU)};
    }
    return append_blob(blob);
  }

  void put_pointer_at(const gff4::Struct4& target, std::uint32_t label, std::uint32_t value,
                      std::size_t extra = 0) {
    const auto* decl = declaration(target, label);
    if (decl == nullptr) {
      return;
    }
    const std::size_t offset = static_cast<std::size_t>(target.position) + decl->offset + extra;
    if (offset + 4 > buffer.size()) {
      return;
    }
    std::vector<std::byte> raw(4, std::byte{0});
    put_u32_blob(raw, 0, value);
    for (std::size_t index = 0; index < 4; ++index) {
      buffer[offset + index] = raw[index];
    }
  }

  void write_string_field(const gff4::Struct4& target, std::uint32_t label,
                          const std::string& value) {
    put_pointer_at(target, label, append_string(value));
  }

  void write_tlk_field(const gff4::Struct4& target, std::uint32_t label, std::uint32_t strref,
                       const std::string& text) {
    put_pointer_at(target, label, strref);
    put_pointer_at(target, label, append_string(text), 4);
  }

  void write_string_list(const gff4::Struct4& target, std::uint32_t label,
                         const std::vector<std::string>& values) {
    const auto* decl = declaration(target, label);
    if (decl == nullptr) {
      return;
    }
    std::uint32_t pointer = 0xFFFFFFFFU;
    if (!values.empty()) {
      std::vector<std::byte> block(4 + values.size() * 4, std::byte{0});
      put_u32_blob(block, 0, static_cast<std::uint32_t>(values.size()));
      for (std::size_t index = 0; index < values.size(); ++index) {
        put_u32_blob(block, 4 + index * 4, append_string(values[index]));
      }
      pointer = append_blob(block);
    }
    put_pointer_at(target, label, pointer);
  }

  void write_journal_list(const gff4::Struct4& target, std::uint32_t label,
                          const std::vector<SavedJournalEntry>& entries) {
    const auto* decl = declaration(target, label);
    if (decl == nullptr) {
      return;
    }
    std::uint32_t pointer = 0xFFFFFFFFU;
    if (!entries.empty()) {
      const auto& entry_template = document.template_by_index(decl->type);
      std::vector<std::byte> block(4 + entries.size() * entry_template.size, std::byte{0});
      put_u32_blob(block, 0, static_cast<std::uint32_t>(entries.size()));
      for (std::size_t index = 0; index < entries.size(); ++index) {
        const auto& entry = entries[index];
        const std::size_t base = 4 + index * entry_template.size;
        for (const auto& field_decl : entry_template.fields) {
          const std::size_t at = base + field_decl.offset;
          if (field_decl.type == 14) {
            std::string value;
            if (field_decl.label == kJournalParentPlot) {
              value = entry.parent_plot;
            } else if (field_decl.label == kJournalResRef) {
              value = entry.resref;
            } else if (field_decl.label == kJournalAreaTag) {
              value = entry.area_tag;
            } else if (field_decl.label == kJournalQuestGroup) {
              value = entry.group_name;
            } else if (field_decl.label == kJournalOfferId) {
              value = entry.offer_id;
            }
            put_u32_blob(block, at, append_string(value));
          } else if (field_decl.type == 17) {
            const std::uint32_t strref =
                field_decl.label == kJournalTitle ? entry.title_strref : entry.text_strref;
            const std::string& value = field_decl.label == kJournalTitle ? entry.title : entry.text;
            put_u32_blob(block, at, strref);
            put_u32_blob(block, at + 4, append_string(value));
          } else if (field_decl.type == 0 && field_decl.label == kJournalQuestCompleted &&
                     at < block.size()) {
            block[at] = std::byte{static_cast<unsigned char>(entry.completed ? 1 : 0)};
          } else if (field_decl.type == 0 && field_decl.label == kJournalQuestUpdated &&
                     at < block.size()) {
            block[at] = std::byte{static_cast<unsigned char>(entry.updated ? 1 : 0)};
          }
        }
      }
      pointer = append_blob(block);
    }
    put_pointer_at(target, label, pointer);
  }

  static void put_scalar_blob(std::vector<std::byte>& blob, std::size_t offset, std::uint16_t type,
                              std::int64_t value) {
    if (type == 0) {
      blob[offset] = std::byte{static_cast<unsigned char>(value & 0xFF)};
    } else if (type == 2) {
      blob[offset] = std::byte{static_cast<unsigned char>(value & 0xFF)};
      blob[offset + 1] = std::byte{static_cast<unsigned char>((value >> 8) & 0xFF)};
    } else if (type == 4 || type == 5) {
      put_u32_blob(blob, offset, static_cast<std::uint32_t>(value & 0xFFFFFFFF));
    }
  }

  std::uint32_t append_string_list(const std::vector<std::string>& values) {
    if (values.empty()) {
      return 0xFFFFFFFFU;
    }
    std::vector<std::byte> block(4 + values.size() * 4, std::byte{0});
    put_u32_blob(block, 0, static_cast<std::uint32_t>(values.size()));
    for (std::size_t index = 0; index < values.size(); ++index) {
      put_u32_blob(block, 4 + index * 4, append_string(values[index]));
    }
    return append_blob(block);
  }

  void write_destination_list(const gff4::Struct4& target, std::uint32_t label,
                              const std::vector<SavedJournalDestination>& entries) {
    const auto* decl = declaration(target, label);
    if (decl == nullptr) {
      return;
    }
    std::uint32_t pointer = 0xFFFFFFFFU;
    if (!entries.empty()) {
      const auto& entry_template = document.template_by_index(decl->type);
      std::vector<std::byte> block(4 + entries.size() * entry_template.size, std::byte{0});
      put_u32_blob(block, 0, static_cast<std::uint32_t>(entries.size()));
      for (std::size_t index = 0; index < entries.size(); ++index) {
        const auto& destination = entries[index];
        const std::size_t base = 4 + index * entry_template.size;
        for (const auto& field_decl : entry_template.fields) {
          const std::size_t at = base + field_decl.offset;
          if (field_decl.label == kJournalDestinationTag && field_decl.type == 14) {
            put_u32_blob(block, at, append_string(destination.tag));
          } else if (field_decl.label == kJournalDestinationPlots && field_decl.type == 14 &&
                     field_decl.is_list()) {
            put_u32_blob(block, at, append_string_list(destination.plots));
          }
        }
      }
      pointer = append_blob(block);
    }
    put_pointer_at(target, label, pointer);
  }

  void write_conversation_list(const gff4::Struct4& target, std::uint32_t label,
                               const std::vector<SavedConversation>& entries) {
    const auto* decl = declaration(target, label);
    if (decl == nullptr) {
      return;
    }
    std::uint32_t pointer = 0xFFFFFFFFU;
    if (!entries.empty()) {
      const auto& conversation_template = document.template_by_index(decl->type);
      std::vector<std::byte> block(4 + entries.size() * conversation_template.size, std::byte{0});
      put_u32_blob(block, 0, static_cast<std::uint32_t>(entries.size()));
      for (std::size_t index = 0; index < entries.size(); ++index) {
        const auto& conversation = entries[index];
        const std::size_t base = 4 + index * conversation_template.size;
        for (const auto& field_decl : conversation_template.fields) {
          const std::size_t at = base + field_decl.offset;
          if (field_decl.label == kJournalConversationLines && field_decl.is_list() &&
              field_decl.is_struct()) {
            if (conversation.lines.empty()) {
              put_u32_blob(block, at, 0xFFFFFFFFU);
              continue;
            }
            const auto& line_template = document.template_by_index(field_decl.type);
            std::vector<std::byte> lines_block(4 + conversation.lines.size() * line_template.size,
                                               std::byte{0});
            put_u32_blob(lines_block, 0, static_cast<std::uint32_t>(conversation.lines.size()));
            for (std::size_t line_index = 0; line_index < conversation.lines.size(); ++line_index) {
              const auto& line = conversation.lines[line_index];
              const std::size_t line_base = 4 + line_index * line_template.size;
              for (const auto& line_decl : line_template.fields) {
                std::int64_t value = 0;
                if (line_decl.label == kConversationLineFirst) {
                  value = line.first;
                } else if (line_decl.label == kConversationLineSecond) {
                  value = line.second;
                } else if (line_decl.label == kConversationLineFlag) {
                  value = line.flag;
                }
                put_scalar_blob(lines_block, line_base + line_decl.offset, line_decl.type, value);
              }
            }
            put_u32_blob(block, at, append_blob(lines_block));
          }
        }
      }
      pointer = append_blob(block);
    }
    put_pointer_at(target, label, pointer);
  }

  void write_approval_list(const gff4::Struct4& target, std::uint32_t label,
                           const std::vector<SavedApproval>& entries) {
    const auto* decl = declaration(target, label);
    if (decl == nullptr) {
      return;
    }
    std::uint32_t pointer = 0xFFFFFFFFU;
    if (!entries.empty()) {
      const auto& entry_template = document.template_by_index(decl->type);
      std::vector<std::byte> block(4 + entries.size() * entry_template.size, std::byte{0});
      put_u32_blob(block, 0, static_cast<std::uint32_t>(entries.size()));
      for (std::size_t index = 0; index < entries.size(); ++index) {
        const auto& entry = entries[index];
        const std::size_t base = 4 + index * entry_template.size;
        for (const auto& field_decl : entry_template.fields) {
          const std::size_t at = base + field_decl.offset;
          if (field_decl.type == 17) {
            put_u32_blob(block, at, entry.description_strref);
            put_u32_blob(block, at + 4, append_string(entry.description));
          } else if (field_decl.label == kPartyApprovalId) {
            put_u32_blob(block, at, entry.object_id);
          } else if (field_decl.label == kPartyApprovalLevel) {
            put_u32_blob(block, at, static_cast<std::uint32_t>(entry.approval));
          }
        }
      }
      pointer = append_blob(block);
    }
    put_pointer_at(target, label, pointer);
  }

  void write_creature_list(const gff4::Struct4& target, std::uint32_t label,
                           const std::vector<SavedCreature>& entries) {
    const auto* decl = declaration(target, label);
    if (decl == nullptr) {
      return;
    }
    std::uint32_t pointer = 0xFFFFFFFFU;
    if (!entries.empty()) {
      const auto& entry_template = document.template_by_index(decl->type);
      std::vector<std::byte> block(4 + entries.size() * entry_template.size, std::byte{0});
      put_u32_blob(block, 0, static_cast<std::uint32_t>(entries.size()));
      std::function<void(std::size_t, int, const SavedCreature&)> fill_struct =
          [&](std::size_t base, int template_index, const SavedCreature& entry) {
            const auto& tmpl = document.template_by_index(template_index);
            for (const auto& field_decl : tmpl.fields) {
              const std::size_t at = base + field_decl.offset;
              if (field_decl.is_struct()) {
                if (field_decl.is_list()) {
                  put_u32_blob(block, at, 0xFFFFFFFFU);
                } else {
                  fill_struct(at, field_decl.type, entry);
                }
                continue;
              }
              if (field_decl.is_list()) {
                put_u32_blob(block, at, 0xFFFFFFFFU);
                continue;
              }
              if (field_decl.type == 14) {
                if (field_decl.is_list()) {
                  put_u32_blob(block, at, 0xFFFFFFFFU);
                  continue;
                }
                std::string value;
                if (field_decl.label == kObjectTemplateResRef) {
                  value = entry.template_resref;
                } else if (field_decl.label == kObjectTag || field_decl.label == 16222) {
                  value = entry.tag;
                }
                put_u32_blob(block, at, append_string(value));
                continue;
              }
              if (field_decl.type == 10) {
                if (field_decl.label == kObjectPosition) {
                  for (std::size_t index = 0; index < 3; ++index) {
                    const float converted = static_cast<float>(entry.position[index]);
                    const auto raw = std::bit_cast<std::uint32_t>(converted);
                    std::vector<std::byte> bytes(4, std::byte{0});
                    put_u32_blob(bytes, 0, raw);
                    for (std::size_t byte = 0; byte < 4; ++byte) {
                      block[at + index * 4 + byte] = bytes[byte];
                    }
                  }
                }
                continue;
              }
              if (field_decl.type == 13) {
                if (field_decl.label == kObjectOrientation) {
                  for (std::size_t index = 0; index < 4; ++index) {
                    const float converted = static_cast<float>(entry.orientation[index]);
                    const auto raw = std::bit_cast<std::uint32_t>(converted);
                    std::vector<std::byte> bytes(4, std::byte{0});
                    put_u32_blob(bytes, 0, raw);
                    for (std::size_t byte = 0; byte < 4; ++byte) {
                      block[at + index * 4 + byte] = bytes[byte];
                    }
                  }
                }
                continue;
              }
              std::int64_t value = 0;
              if (field_decl.label == kObjectId) {
                value = entry.object_id;
              } else if (field_decl.label == kObjectActive) {
                value = entry.active ? 1 : 0;
              } else if (field_decl.label == kObjectPlot) {
                value = entry.plot ? 1 : 0;
              } else if (field_decl.label == kObjectRank) {
                value = entry.rank;
              } else if (field_decl.label == kCreatureGroup) {
                value = entry.group_id;
              } else if (field_decl.label == kCreatureTeam) {
                value = entry.team_id;
              }
              put_scalar_blob(block, at, field_decl.type, value);
            }
          };
      for (std::size_t index = 0; index < entries.size(); ++index) {
        fill_struct(4 + index * entry_template.size, decl->type, entries[index]);
      }
      pointer = append_blob(block);
    }
    put_pointer_at(target, label, pointer);
  }

  void write_group_list(const gff4::Struct4& target, std::uint32_t label,
                        const std::vector<SavedPlotGroup>& entries) {
    const auto* decl = declaration(target, label);
    if (decl == nullptr) {
      return;
    }
    std::uint32_t pointer = 0xFFFFFFFFU;
    if (!entries.empty()) {
      const auto& group_template = document.template_by_index(decl->type);
      std::vector<std::byte> block(4 + entries.size() * group_template.size, std::byte{0});
      put_u32_blob(block, 0, static_cast<std::uint32_t>(entries.size()));
      for (std::size_t index = 0; index < entries.size(); ++index) {
        const auto& group = entries[index];
        const std::size_t base = 4 + index * group_template.size;
        for (const auto& field_decl : group_template.fields) {
          const std::size_t at = base + field_decl.offset;
          if (field_decl.label == kJournalGroupName && field_decl.type == 14) {
            put_u32_blob(block, at, append_string(group.name));
          } else if (field_decl.label == kJournalGroupFlag1) {
            put_scalar_blob(block, at, field_decl.type, group.flag1);
          } else if (field_decl.label == kJournalGroupFlag2) {
            put_scalar_blob(block, at, field_decl.type, group.flag2);
          } else if (field_decl.label == kJournalGroupType) {
            put_scalar_blob(block, at, field_decl.type, group.group_type);
          }
        }
      }
      pointer = append_blob(block);
    }
    put_pointer_at(target, label, pointer);
  }

  void write_hostility_list(const gff4::Struct4& target, std::uint32_t label,
                            const std::vector<SavedGroupHostility>& entries) {
    const auto* decl = declaration(target, label);
    if (decl == nullptr) {
      return;
    }
    std::uint32_t pointer = 0xFFFFFFFFU;
    if (!entries.empty()) {
      const auto& row_template = document.template_by_index(decl->type);
      std::vector<std::byte> block(4 + entries.size() * row_template.size, std::byte{0});
      put_u32_blob(block, 0, static_cast<std::uint32_t>(entries.size()));
      for (std::size_t index = 0; index < entries.size(); ++index) {
        const auto& row = entries[index];
        const std::size_t base = 4 + index * row_template.size;
        for (const auto& field_decl : row_template.fields) {
          const std::size_t at = base + field_decl.offset;
          if (field_decl.label == kCampaignGroupId) {
            put_scalar_blob(block, at, field_decl.type, row.group_id);
          } else if (field_decl.label == kCampaignGroupHostiles) {
            std::vector<std::byte> nested(4 + row.hostiles.size() * 4, std::byte{0});
            put_u32_blob(nested, 0, static_cast<std::uint32_t>(row.hostiles.size()));
            for (std::size_t hostile = 0; hostile < row.hostiles.size(); ++hostile) {
              put_scalar_blob(nested, 4 + hostile * 4, field_decl.type, row.hostiles[hostile]);
            }
            put_u32_blob(block, at, row.hostiles.empty() ? 0xFFFFFFFFU : append_blob(nested));
          }
        }
      }
      pointer = append_blob(block);
    }
    put_pointer_at(target, label, pointer);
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
  const auto base_save = parse_save_bytes(base, save.metadata);

  const auto* player_section = field_struct(&root, kPlayerChar);
  const auto* player_struct = field_struct(player_section, kPlayerCharChar);
  if (player_struct != nullptr) {
    context.put_float(*player_struct, kPlayerPortraitPitch, save.player.portrait.pitch);
    context.put_float(*player_struct, kPlayerPortraitYaw, save.player.portrait.yaw);
    context.put_float(*player_struct, kPlayerPortraitBackground, save.player.portrait.background);
    context.put_float(*player_struct, kPlayerPortraitExpression, save.player.portrait.expression);
    context.put_float(*player_struct, kPlayerPortraitDistance, save.player.portrait.distance);
    context.put_float(*player_struct, kPlayerPortraitHorizontal, save.player.portrait.horizontal);
    context.put_float(*player_struct, kPlayerPortraitVertical, save.player.portrait.vertical);
    const auto* stats = field_struct(player_struct, kCreatureStats);
    if (stats != nullptr && save.player.stats != base_save.player.stats) {
      context.write_stat_list(*stats, kCreatureStatPropertyList, save.player.stats);
    }
    auto patch_ability_list = [&](std::uint32_t label, const std::vector<std::int32_t>& values,
                                  const std::vector<std::int32_t>& old_values) {
      if (values == old_values) {
        return;
      }
      const gff4::Struct4* target = player_struct;
      if (stats != nullptr && context.has_field(*stats, label)) {
        target = stats;
      }
      context.write_int_list(*target, label, values);
    };
    patch_ability_list(kPlayerSpellList, save.player.spells, base_save.player.spells);
    patch_ability_list(kPlayerTalentList, save.player.talents, base_save.player.talents);
    patch_ability_list(kPlayerSkillList, save.player.skills, base_save.player.skills);
    context.put_floats(*player_struct, kObjectPosition,
                       {save.player.position[0], save.player.position[1], save.player.position[2]},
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

  const bool followers_changed = save.party_followers != base_save.party_followers;
  const bool approvals_changed = save.party_approvals != base_save.party_approvals;
  const auto* party = field_struct(&root, kPartyList);
  if (party != nullptr) {
    context.put_int(*party, kPartyLeader, save.party_leader_id);
    context.put_int(*party, kPartySelectedCharacter, save.selected_character_id);
    context.put_int(*party, kPartyMoney, save.money);
    if (followers_changed) {
      context.write_creature_list(*party, kPartyPoolMembers, save.party_followers);
    }
    if (approvals_changed) {
      context.write_approval_list(*party, kPartyApprovalList, save.party_approvals);
    }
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
    if (area_field->value.kind == gff4::ValueKind::struct_value && area_field->value.structure) {
      const auto& outer = area_field->value.structure;
      if (outer->template_index == -1) {
        for (const auto& entry : outer->fields) {
          if (entry.value.kind == gff4::ValueKind::struct_value && entry.value.structure) {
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
  for (std::size_t area_index = 0; area_index < raw_areas.size() && area_index < save.areas.size();
       ++area_index) {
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
    auto patch_creature_health = [&context](const gff4::Struct4& raw, const SavedCreature& saved) {
      const auto* stats_field = field(&raw, kCreatureStats);
      if (stats_field == nullptr || stats_field->value.kind != gff4::ValueKind::struct_value ||
          !stats_field->value.structure) {
        return;
      }
      const auto* stats = stats_field->value.structure.get();
      const auto items = struct_elements(field(stats, kCreatureStatPropertyList));
      for (const auto* item : items) {
        if (integer(item, kCreatureStatPropertyIndex, -1) != kCreatureHealthPropertyIndex) {
          continue;
        }
        const auto [parsed_health, parsed_max] = creature_health_from_stats(stats);
        const double stat_base = real_number(item, kCreatureStatPropertyBase);
        const double stat_modifier = real_number(item, kCreatureStatPropertyModifier);
        if (saved.health != parsed_health) {
          context.put_float(*item, kCreatureStatPropertyCurrent, static_cast<double>(saved.health));
        }
        if (saved.max_health != parsed_max) {
          const double derived = static_cast<double>(parsed_max) - stat_base - stat_modifier;
          context.put_float(*item, kCreatureStatPropertyBase,
                            static_cast<double>(saved.max_health) - stat_modifier - derived);
        }
        return;
      }
    };
    const auto raw_creatures = struct_elements(field(&raw_area, kAreaCreatures));
    for (std::size_t index = 0; index < raw_creatures.size() && index < saved_area.creatures.size();
         ++index) {
      const auto& raw = *raw_creatures[index];
      const auto& saved = saved_area.creatures[index];
      context.put_floats(raw, kObjectPosition,
                         {saved.position[0], saved.position[1], saved.position[2]}, 3);
      context.put_floats(
          raw, kObjectOrientation,
          {saved.orientation[0], saved.orientation[1], saved.orientation[2], saved.orientation[3]},
          4);
      context.put_int(raw, kObjectActive, saved.active ? 1 : 0);
      context.put_int(raw, kObjectPlot, saved.plot ? 1 : 0);
      patch_creature_health(raw, saved);
      context.put_int(raw, kObjectRank, saved.rank);
      context.put_int(raw, kCreatureGroup, saved.group_id);
      context.put_int(raw, kCreatureTeam, saved.team_id);
    }
    const auto raw_triggers = struct_elements(field(&raw_area, kAreaTriggers));
    for (std::size_t index = 0; index < raw_triggers.size() && index < saved_area.triggers.size();
         ++index) {
      context.put_int(*raw_triggers[index], kObjectActive,
                      saved_area.triggers[index].active ? 1 : 0);
    }
  }
  const bool journal_changed =
      save.journal_active != base_save.journal_active ||
      save.journal_completed != base_save.journal_completed ||
      save.journal_story_plot != base_save.journal_story_plot ||
      save.journal_story_text != base_save.journal_story_text ||
      save.journal_story_text_strref != base_save.journal_story_text_strref ||
      save.unread_codex != base_save.unread_codex ||
      save.journal_destinations != base_save.journal_destinations ||
      save.journal_conversations != base_save.journal_conversations ||
      save.journal_orphans != base_save.journal_orphans ||
      save.plot_groups != base_save.plot_groups;
  if (journal_changed) {
    if (const auto* campaign = field_struct(&root, kCampaign); campaign != nullptr) {
      if (const auto* journal = field_struct(campaign, kCampaignJournal); journal != nullptr) {
        context.write_journal_list(*journal, kJournalActiveList, save.journal_active);
        context.write_journal_list(*journal, kJournalCompleteList, save.journal_completed);
        context.write_string_field(*journal, kJournalStoryPlot, save.journal_story_plot);
        context.write_tlk_field(*journal, kJournalStoryText, save.journal_story_text_strref,
                                save.journal_story_text);
      }
    }
    if (party != nullptr) {
      if (const auto* plot_manager = field_struct(party, kPartyPlotManager);
          plot_manager != nullptr) {
        context.write_string_list(*plot_manager, kJournalUnreadCodexList, save.unread_codex);
      }
    }
    if (const auto* campaign = field_struct(&root, kCampaign); campaign != nullptr) {
      if (const auto* journal = field_struct(campaign, kCampaignJournal); journal != nullptr) {
        context.write_destination_list(*journal, kJournalDestinationList,
                                       save.journal_destinations);
        context.write_conversation_list(*journal, kJournalConversationList,
                                        save.journal_conversations);
        context.write_journal_list(*journal, kJournalOrphanList, save.journal_orphans);
        context.write_group_list(*journal, kJournalGroupList, save.plot_groups);
      }
    }
  }
  if (save.group_hostilities != base_save.group_hostilities) {
    if (const auto* campaign = field_struct(&root, kCampaign); campaign != nullptr) {
      context.write_hostility_list(*campaign, kCampaignGroupList, save.group_hostilities);
    }
  }
  return buffer;
}

std::size_t write_save(const std::filesystem::path& base_path,
                       const std::filesystem::path& output_path, const SaveGame& save) {
  const auto base = read_file(base_path, "save base");
  bool rebuild = false;
  auto base_save = parse_save_bytes(base);
  const bool followers_changed = save.party_followers != base_save.party_followers;
  const bool approvals_changed = save.party_approvals != base_save.party_approvals;
  if (followers_changed || approvals_changed) {
    const auto document = gff4::parse_gff4(base, "save-base", 5'000'000);
    bool has_pool_field = false;
    bool has_approval_field = false;
    if (document.top_level) {
      if (const auto* party = field_struct(document.top_level.get(), kPartyList);
          party != nullptr && party->template_index >= 0 &&
          static_cast<std::size_t>(party->template_index) < document.templates.size()) {
        for (const auto& field_decl :
             document.templates[static_cast<std::size_t>(party->template_index)].fields) {
          if (field_decl.label == kPartyPoolMembers) {
            has_pool_field = true;
          }
          if (field_decl.label == kPartyApprovalList) {
            has_approval_field = true;
          }
        }
      }
    }
    rebuild = (followers_changed && !has_pool_field) ||
              (approvals_changed && !has_approval_field);
  }
  bool triggers_changed = false;
  if (!save.areas.empty()) {
    triggers_changed = base_save.areas.empty()
                           ? !save.areas[0].triggers.empty()
                           : save.areas[0].triggers != base_save.areas[0].triggers;
  }
  if (triggers_changed && !rebuild) {
    const auto& base_triggers =
        base_save.areas.empty() ? std::vector<SavedTrigger>{} : base_save.areas[0].triggers;
    if (base_triggers.empty() || base_triggers.size() != save.areas[0].triggers.size()) {
      rebuild = true;
    }
  }
  const auto patched = rebuild ? build_save_bytes(save) : patch_save_bytes(base, save);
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

std::uint64_t fnv1a64(const std::vector<std::uint8_t>& bytes) {
  std::uint64_t digest = 0xCBF29CE484222325ULL;
  for (const std::uint8_t byte : bytes) {
    digest ^= byte;
    digest *= 0x100000001B3ULL;
  }
  return digest;
}

std::vector<std::string> SaveGame::canonical_lines() const {
  std::vector<std::string> lines;
  lines.push_back(join_fields({"VERSION", std::to_string(version_build),
                               std::to_string(version_internal), cheat_used ? "1" : "0"}));
  lines.push_back(join_fields({"CAMPAIGN", campaign_resource}));
  for (const auto& hostility : group_hostilities) {
    lines.push_back(join_fields(
        {"HOSTILITY", std::to_string(hostility.group_id), join_ints(hostility.hostiles)}));
  }
  lines.push_back(
      join_fields({"PARTY", std::to_string(party_leader_id), std::to_string(selected_character_id),
                   std::to_string(money), std::to_string(plot_flags.size()),
                   std::to_string(unread_codex.size()), std::to_string(extra_area_count)}));
  lines.push_back(
      join_fields({"PLAYER", player.template_resref, format_floats3(player.position),
                   format_floats4(player.orientation), std::to_string(player.object_id),
                   player.name, std::to_string(player.name_strref), player.active ? "1" : "0",
                   std::to_string(player.appearance_type), std::to_string(player.appearance_gender),
                   player.appearance_morph_name, player.sound_set, format_double(player.map_zoom),
                   std::to_string(player.map_legend), std::to_string(player.time_played)}));
  for (const auto& follower : party_followers) {
    lines.push_back(
        join_fields({"FOLLOWER", follower.template_resref, format_floats3(follower.position),
                     format_floats4(follower.orientation), std::to_string(follower.object_id),
                     follower.active ? "1" : "0", follower.tag, follower.plot ? "1" : "0",
                     std::to_string(follower.health), std::to_string(follower.max_health),
                     std::to_string(follower.rank), std::to_string(follower.group_id),
                     std::to_string(follower.team_id)}));
  }
  for (const auto& approval : party_approvals) {
    lines.push_back(join_fields({"APPROVAL", std::to_string(approval.object_id),
                                 std::to_string(approval.approval),
                                 std::to_string(approval.description_strref),
                                 approval.description}));
  }
  if (metadata.has_value()) {
    const auto& meta = *metadata;
    lines.push_back(join_fields(
        {"META", meta.description, meta.area_name, std::to_string(meta.time_played),
         std::to_string(meta.level), std::to_string(meta.class_id), std::to_string(meta.gender),
         std::to_string(meta.race), std::to_string(meta.background), meta.name, meta.save_name,
         meta.module_list, meta.module_override_list}));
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
                                 std::to_string(entry->words[1]), std::to_string(entry->words[2]),
                                 std::to_string(entry->words[3])}));
  }
  std::vector<std::string> sorted_codex = unread_codex;
  std::sort(sorted_codex.begin(), sorted_codex.end());
  for (const auto& entry : sorted_codex) {
    lines.push_back(join_fields({"CODEX", entry}));
  }
  auto append_journal = [&lines](bool completed, const SavedJournalEntry& entry) {
    lines.push_back(join_fields(
        {"JOURNAL", completed ? "1" : "0", entry.resref, std::to_string(entry.title_strref),
         entry.title, std::to_string(entry.text_strref), entry.text, entry.parent_plot,
         entry.area_tag, entry.offer_id, entry.group_name, entry.updated ? "1" : "0"}));
  };
  for (const auto& entry : journal_active) {
    append_journal(false, entry);
  }
  for (const auto& entry : journal_completed) {
    append_journal(true, entry);
  }
  if (!journal_story_plot.empty() || !journal_story_text.empty()) {
    lines.push_back(join_fields({"STORY", journal_story_plot,
                                 std::to_string(journal_story_text_strref), journal_story_text}));
  }
  for (const auto& destination : journal_destinations) {
    std::string plots;
    for (std::size_t index = 0; index < destination.plots.size(); ++index) {
      if (index != 0) {
        plots.push_back(',');
      }
      plots += destination.plots[index];
    }
    lines.push_back(join_fields({"DEST", destination.tag, plots}));
  }
  for (std::size_t index = 0; index < journal_conversations.size(); ++index) {
    for (const auto& line : journal_conversations[index].lines) {
      lines.push_back(join_fields({"CONV", std::to_string(index), std::to_string(line.first),
                                   std::to_string(line.second), std::to_string(line.flag)}));
    }
  }
  for (const auto& entry : journal_orphans) {
    lines.push_back(
        join_fields({"ORPHAN", entry.resref, std::to_string(entry.title_strref), entry.title,
                     std::to_string(entry.text_strref), entry.text, entry.parent_plot,
                     entry.area_tag, entry.offer_id, entry.group_name, entry.updated ? "1" : "0"}));
  }
  for (const auto& group : plot_groups) {
    lines.push_back(join_fields({"GROUP", group.name, std::to_string(group.flag1),
                                 std::to_string(group.flag2), std::to_string(group.group_type)}));
  }
  for (const auto& area : areas) {
    lines.push_back(
        join_fields({"AREA", area.resref, std::to_string(area.object_id),
                     std::to_string(area.placeables.size()), std::to_string(area.creatures.size()),
                     std::to_string(area.waypoints.size()), std::to_string(area.trigger_count),
                     std::to_string(area.sound_count), std::to_string(area.min_creature_importance),
                     join_ints(area.area_map), join_ints(area.rooms_viewed)}));
    for (const auto& placeable : area.placeables) {
      lines.push_back(
          join_fields({"PLACEABLE", placeable.template_resref, format_floats3(placeable.position),
                       format_floats4(placeable.orientation), std::to_string(placeable.object_id),
                       std::to_string(placeable.state), placeable.usable ? "1" : "0",
                       placeable.active ? "1" : "0", placeable.tag, placeable.plot ? "1" : "0"}));
    }
    for (const auto& creature : area.creatures) {
      lines.push_back(
          join_fields({"CREATURE", creature.template_resref, format_floats3(creature.position),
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
    for (const auto& trigger : area.triggers) {
      lines.push_back(
          join_fields({"TRIGGER", trigger.tag, trigger.template_resref,
                       format_floats3(trigger.position), format_floats4(trigger.orientation),
                       std::to_string(trigger.object_id), trigger.active ? "1" : "0",
                       trigger.event_script, std::to_string(trigger.trigger_type)}));
    }
  }
  if (!player.stats.empty()) {
    std::string encoded;
    for (std::size_t index = 0; index < player.stats.size(); ++index) {
      if (index != 0) {
        encoded.push_back(';');
      }
      const auto& stat = player.stats[index];
      encoded += std::to_string(stat.index) + "=" + format_double(stat.base) + "/" +
                 format_double(stat.modifier);
      if (stat.has_current) {
        encoded += "/" + format_double(stat.current);
      }
    }
    lines.push_back(join_fields({"PLAYERSTAT", encoded}));
  }
  if (!player.spells.empty() || !player.talents.empty() || !player.skills.empty()) {
    lines.push_back(join_fields({"PLAYERABILITY", join_ints(player.spells),
                                 join_ints(player.talents), join_ints(player.skills)}));
  }
  if (!player.portrait.is_default()) {
    const auto& portrait = player.portrait;
    lines.push_back(join_fields({"PLAYERPORTRAIT", format_double(portrait.pitch),
                                 format_double(portrait.yaw),
                                 format_double(portrait.background),
                                 format_double(portrait.expression),
                                 format_double(portrait.distance),
                                 format_double(portrait.horizontal),
                                 format_double(portrait.vertical)}));
  }
  if (!player.morph_blob.empty()) {
    char digest[24];
    std::snprintf(digest, sizeof(digest), "%016llx",
                  static_cast<unsigned long long>(fnv1a64(player.morph_blob)));
    lines.push_back(join_fields({"PLAYERMORPH",
                                 std::to_string(player.morph_blob.size()) + ":" + digest}));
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
      slot.has_character_xml = character.has_value() && !xml_path.empty() &&
                               std::filesystem::is_regular_file(xml_path, error);
      slot.character = character;
      const auto meta_path = std::filesystem::path(save_path.string() + ".met");
      if (std::filesystem::is_regular_file(meta_path, error)) {
        slot.metadata_path = meta_path.string();
        try {
          slot.metadata =
              SaveMetadata::parse_bytes(read_file(meta_path, "save metadata"), meta_path.string());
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
  std::filesystem::path self = dao::platform::executable_path();
  if (self.empty()) {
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
    lines.push_back(join_fields({"CHARACTER", folder, has_xml ? "1" : "0",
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
      lines.push_back(join_fields({"SLOT", folder, slot->save_folder, has_xml ? "1" : "0",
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
    } else if (offers->value.kind == gff4::ValueKind::struct_value && offers->value.structure) {
      profile.offer_count = offers->value.structure->template_index == -1
                                ? offers->value.structure->fields.size()
                                : 1;
    }
  }
  return profile;
}

}  // namespace dao::content
