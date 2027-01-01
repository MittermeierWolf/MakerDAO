#include "dao/content/script_vm.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <span>
#include <cstdlib>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dao::content {
namespace {

constexpr std::uint16_t kGetCurrentEvent = 108;
constexpr std::uint16_t kGetCurrentScriptName = 145;
constexpr std::uint16_t kGetCurrentScriptResource = 308;
constexpr std::uint16_t kGetEventCreator = 109;
constexpr std::uint16_t kGetEventType = 111;
constexpr std::uint16_t kIsFollower = 129;
constexpr std::uint16_t kGetObjectActive = 141;
constexpr std::uint16_t kGetStringLength = 96;
constexpr std::uint16_t kStringToInt = 51;
constexpr std::uint16_t kGetEventInteger = 113;
constexpr std::uint16_t kIsStringEmpty = 104;
constexpr std::uint16_t kGetEventString = 119;
constexpr std::uint16_t kSetMusicIntensity = 486;
constexpr std::uint16_t kGetEventObject = 117;
constexpr std::uint16_t kGetModule = 224;
constexpr std::uint16_t kGetHero = 502;
constexpr std::uint16_t kGetPartyLeader = 624;
constexpr std::uint16_t kGetArea = 223;
constexpr std::uint16_t kIsHero = 500;
constexpr std::uint16_t kIsModalAbilityActive = 726;
constexpr std::uint16_t kSendGameEventRunDatabase = 175;
constexpr std::uint16_t kFindSubString = 103;
constexpr std::uint16_t kSubString = 102;
constexpr std::uint16_t kGetObjectByTag = 211;
constexpr std::uint16_t kIsObjectValid = 206;
constexpr std::uint16_t kGetObjectType = 207;
constexpr std::uint16_t kGetTag = 209;
constexpr std::uint16_t kGetLocalResource = 736;
constexpr std::uint16_t kGetLocalInt = 63;
constexpr std::uint16_t kGetLocalFloat = 66;
constexpr std::uint16_t kSetLocalFloat = 67;
/// ``object GetParty(object oCreature)``: the party member that creature belongs to.
constexpr std::uint16_t kGetParty = 83;
/// ``void HandleEvent(event evEvent, resource rScriptName)``.
constexpr std::uint16_t kIntToHexString = 57;
constexpr std::uint16_t kIsImmortal = 219;
constexpr std::uint16_t kIsPlot = 217;
constexpr std::uint16_t kPlaySoundSet = 479;
constexpr std::uint16_t kGetPackageAi = 318;
constexpr std::uint16_t kLogStoryEvent = 837;
constexpr std::uint16_t kCommandJumpToObject = 580;
constexpr std::uint16_t kHandleEvent = 121;
constexpr std::uint16_t kGetLocalObject = 72;
constexpr std::uint16_t kSetLocalObject = 73;
constexpr std::uint16_t kGetCanDiePermanently = 184;
constexpr std::uint16_t kClearPerceptionList = 446;
constexpr std::uint16_t kHasAbility = 252;
constexpr std::uint16_t kAddAbility = 253;
constexpr std::uint16_t kRemoveAbility = 254;
constexpr std::uint16_t kGetCreatureRank = 183;
constexpr std::uint16_t kSpawnBodyBag = 672;
constexpr std::uint16_t kSetBodybagDecayDelay = 698;
constexpr std::uint16_t kGetCreatureBodyBag = 827;
constexpr std::uint16_t kClearThreatTable = 202;
/// ``int DoAreaTransition(string sArea, string sWaypointTag)``.
constexpr std::uint16_t kDoAreaTransition = 745;
constexpr std::uint16_t kGetLocalString = 69;
constexpr std::uint16_t kSetLocalInt = 64;
constexpr std::uint16_t kSetLocalString = 70;
/// ``object GetMainControlled()``: the hero in this single-character runtime.
constexpr std::uint16_t kGetMainControlled = 168;
constexpr std::uint16_t kToString = 149;
constexpr std::uint16_t kIntToString = 50;
constexpr std::uint16_t kFloatToInt = 49;
/// ``int GetPlaceableAction(object)``: 15 is PLACEABLE_ACTION_AREA_TRANSITION.
constexpr std::uint16_t kGetPlaceableAction = 152;
constexpr std::uint16_t kSetPlaceableActionResult = 151;
constexpr std::uint16_t kSetLoadHint = 322;
constexpr std::uint16_t kSetWorldMapLocationStatus = 753;
constexpr std::uint16_t kGetPlotEntryName = 665;
constexpr std::uint16_t kGetPlotResRef = 742;
constexpr std::uint16_t kGetPartyPlotFlag = 660;
constexpr std::uint16_t kSetPartyPlotFlag = 661;
constexpr std::uint16_t kGetPlotFlagName = 743;
constexpr std::uint16_t kGetPlotRewardId = 181;
constexpr std::uint16_t kGetPlotGuid = 853;
constexpr std::uint16_t kGetM2daRows = 11;
constexpr std::uint16_t kGetM2daRowIdFromRowIndex = 856;
constexpr std::uint16_t kGetM2daInt = 667;
constexpr std::uint16_t kGetM2daFloat = 138;
constexpr std::uint16_t kGetM2daString = 9;
constexpr std::uint16_t kGetStringByStringId = 179;
constexpr std::uint16_t kLogTrace = 143;
constexpr std::uint16_t kGetGameMode = 529;
constexpr std::uint16_t kGetGameDifficulty = 15;
constexpr std::uint16_t kGetCreatureProperty = 738;
constexpr std::uint16_t kEvent = 106;
constexpr std::uint16_t kSetEventString = 120;
constexpr std::uint16_t kSignalEvent = 105;
constexpr std::uint16_t kRandom = 25;
constexpr std::uint16_t kGetArraySize = 708;
constexpr std::uint16_t kSetObjectActive = 140;
constexpr std::uint16_t kApplyEffectVisualEffect = 635;
constexpr std::uint16_t kDisplayStatusMessage = 747;
constexpr std::uint16_t kDisplayFloatyMessage = 744;
constexpr std::uint16_t kDisplayPortraitMessage = 770;
constexpr std::uint16_t kIsDead = 237;
constexpr std::uint16_t kIsObjectHostile = 468;
constexpr std::uint16_t kIsControlled = 714;
constexpr std::uint16_t kGetAppearanceType = 150;
constexpr std::uint16_t kGetStealthEnabled = 759;
constexpr std::uint16_t kGetDebugHelpersEnabled = 331;
constexpr std::uint16_t kUtGetNearestObjectByTag = 360;
constexpr std::uint16_t kGetNearestObjectsByTag = 435;
constexpr std::uint16_t kGetPartyList = 504;
constexpr std::uint16_t kGetPartyPoolList = 395;
constexpr std::uint16_t kSetPlotGiver = 751;
constexpr std::uint16_t kDoAutoSave = 513;
constexpr std::uint16_t kClearAllCommands = 538;
constexpr std::uint16_t kGetCommandType = 541;
constexpr std::uint16_t kGetCommandInt = 544;
constexpr std::uint16_t kSetCommandInt = 545;
constexpr std::uint16_t kGetCommandFloat = 546;
constexpr std::uint16_t kSetCommandObject = 551;
constexpr std::uint16_t kGetCommandObject = 550;
constexpr std::uint16_t kGetCurrentCommand = 539;
constexpr std::uint16_t kGetLocation = 457;
constexpr std::uint16_t kCommandWait = 578;
constexpr std::uint16_t kCommandMoveToLocation = 559;
constexpr std::uint16_t kRevealCurrentMap = 332;
constexpr std::uint16_t kBeginConversation = 440;
constexpr std::uint16_t kSetObjectInteractive = 676;
constexpr std::uint16_t kWarning = 674;
constexpr std::uint16_t kRandomFloat = 767;
constexpr std::uint16_t kGetCombatState = 526;
constexpr std::uint16_t kGetCommandQueueSize = 724;
constexpr std::uint16_t kGetCommandByIndex = 536;
constexpr std::uint16_t kSetCommandFloat = 547;
constexpr std::uint16_t kAddCommand = 533;
constexpr std::uint16_t kRemoveCommandByIndex = 534;
constexpr std::uint16_t kRemoveCommand = 535;
constexpr std::uint16_t kClearCurrentCommand = 540;
constexpr std::uint16_t kSetAiLevel = 222;
constexpr std::uint16_t kHasDeathEffect = 326;
constexpr std::uint16_t kResourceToString = 732;
constexpr std::uint16_t kFabs = 27;
constexpr std::uint16_t kEffect = 19;
constexpr std::uint16_t kGetLowResTimer = 176;
constexpr std::uint16_t kAbs = 26;
constexpr std::uint16_t kSetEffectInteger = 684;
constexpr std::uint16_t kSetEffectCreator = 613;
constexpr std::uint16_t kGetTeam = 808;
constexpr std::uint16_t kGetTeamId = 807;
constexpr std::uint16_t kGetGroupHostility = 466;
constexpr std::uint16_t kSetGroupHostility = 467;
constexpr std::uint16_t kIsPerceiving = 170;
constexpr std::uint16_t kDialogIsAmbient = 344;
constexpr std::uint16_t kGetPCSpeaker = 438;
constexpr std::uint16_t kGetConversationEntryParameter = 443;
constexpr std::uint16_t kHasConversation = 444;
constexpr std::uint16_t kCommandStartConversation = 579;
constexpr std::uint16_t kGetNearestObjects = 433;
constexpr std::uint16_t kGetNearestObjectsByGroup = 436;
constexpr std::uint16_t kGetNearestObjectsByHostility = 127;
constexpr std::uint16_t kClearAmbientDialogs = 626;
constexpr std::uint16_t kSetCreatureProperty = 740;
constexpr std::uint16_t kSetCreatureGoreLevel = 720;
constexpr std::uint16_t kSetPlaceableState = 287;
constexpr std::uint16_t kShowPopup = 323;
constexpr std::uint16_t kSetName = 276;
constexpr std::uint16_t kGetEffects = 712;
constexpr std::uint16_t kRemoveEffectsByParameters = 593;
constexpr std::uint16_t kRemoveAllEffects = 594;
constexpr std::uint16_t kRemoveEffect = 598;
constexpr std::uint16_t kTakeScreenshot = 599;
constexpr std::uint16_t kUnlockAchievementByID = 616;
constexpr std::uint16_t kGetHasAchievementByID = 603;
constexpr std::uint16_t kCommandMoveToObject = 560;
constexpr std::uint16_t kCommandPlayAnimation = 569;
constexpr std::uint16_t kGetFollowerState = 399;
constexpr std::uint16_t kSetFollowerState = 706;
constexpr std::uint16_t kGetFollowerSubState = 400;
constexpr std::uint16_t kSetFollowerSubState = 144;
constexpr std::uint16_t kIsFollowerLocked = 146;
constexpr std::uint16_t kSetFollowerLocked = 147;
constexpr std::uint16_t kGetFollowPartyLeader = 768;
constexpr std::uint16_t kSetFollowPartyLeader = 769;
constexpr std::uint16_t kGetAutoLevelUp = 384;
constexpr std::uint16_t kSetAutoLevelUp = 385;
constexpr std::uint16_t kAdjustFollowerApproval = 324;
constexpr std::uint16_t kGetFollowerApproval = 622;
constexpr std::uint16_t kSetFollowerApprovalEnabled = 382;
constexpr std::uint16_t kSetFollowerApprovalDescription = 829;
constexpr std::uint16_t kGetGroupId = 469;
constexpr std::uint16_t kSetGroupId = 470;
constexpr std::uint16_t kSetEventScript = 122;
constexpr std::uint16_t kEndHeartbeat = 343;
constexpr std::uint16_t kIsPartyPerceivingHostiles = 165;
constexpr std::uint16_t kSetTeamId = 806;
constexpr std::uint16_t kSetCreatureRank = 766;
constexpr std::uint16_t kEngineSetImmortal = 220;
constexpr std::uint16_t kSetPlot = 218;
constexpr std::uint16_t kInitHeartbeat = 342;
constexpr std::uint16_t kGetEffectType = 604;
constexpr std::uint16_t kEngineApplyEffectOnObject = 597;
constexpr std::uint16_t kAddCreatureMoney = 406;
constexpr std::uint16_t kCreateItemOnObject = 212;
constexpr std::uint16_t kGetBaseItemType = 135;
constexpr std::uint16_t kGetM2daResource = 13;
constexpr std::uint16_t kSetEventInteger = 114;
constexpr std::uint16_t kStringLeft = 100;
constexpr std::uint16_t kStringRight = 99;
constexpr std::uint16_t kLoadCutscene = 647;
constexpr std::uint16_t kPreloadCharGen = 390;
constexpr std::uint16_t kReadIniEntry = 809;
constexpr std::uint16_t kSetStoryPlot = 750;
constexpr std::uint16_t kSetWorldMapPrimary = 755;
constexpr std::uint16_t kGetItemInEquipSlot = 401;
constexpr std::uint16_t kGetItemPossessedBy = 675;
constexpr std::uint16_t kEquipItem = 392;
constexpr std::uint16_t kGetEffectInteger = 683;
constexpr std::uint16_t kSetPlaceableHealth = 234;
constexpr std::uint16_t kGetMaxHealth = 235;
constexpr std::uint16_t kPrintResource = 733;
constexpr std::uint16_t kIsPerceivingHostiles = 164;
constexpr std::uint16_t kDestroyObject = 214;
constexpr std::uint16_t kSetTrainingMode = 842;

/// Declared-``void`` commands leave no value on the stack; pushing one shifted every
/// later SP-relative local access (found on the real area-transition placeable script).
[[nodiscard]] bool routine_is_void(std::uint16_t routine) {
  switch (routine) {
    case kSetLocalInt:
    case kSetLocalString:
    case kSetLocalFloat:
    case kSetLocalObject:
    case kClearPerceptionList:
    case kSpawnBodyBag:
    case kSetBodybagDecayDelay:
    case kClearThreatTable:
    case kHandleEvent:
    case kSetPartyPlotFlag:
    case kSendGameEventRunDatabase:
    case kSetMusicIntensity:
    case kSetLoadHint:
    case kSetWorldMapLocationStatus:
    case kSetPlaceableActionResult:
    case kLogTrace:
    case kSignalEvent:
    case kSetObjectActive:
    case kApplyEffectVisualEffect:
    case kDisplayStatusMessage:
    case kDisplayFloatyMessage:
    case kDisplayPortraitMessage:
    case kDoAutoSave:
    case kRevealCurrentMap:
    case kSetObjectInteractive:
    case kWarning:
    case kSetAiLevel:
    case kSetCreatureProperty:
    case kLoadCutscene:
    case kPreloadCharGen:
    case kSetStoryPlot:
    case kSetWorldMapPrimary:
    case kSetPlaceableHealth:
    case kPrintResource:
    case kDestroyObject:
    case kSetTrainingMode:
    case kShowPopup:
    case kSetPlaceableState:
    case kSetName:
    case kLogStoryEvent:
    case kPlaySoundSet:
    case kSetCommandInt:
    case kRemoveCommandByIndex:
    case kRemoveCommand:
    case kClearCurrentCommand:
    case kRemoveEffectsByParameters:
    case kRemoveAllEffects:
    case kRemoveEffect:
    case kTakeScreenshot:
    case kUnlockAchievementByID:
    case kSetCreatureGoreLevel:
    case kSetPlotGiver:
    case kSetFollowerState:
    case kSetFollowerSubState:
    case kSetFollowerLocked:
    case kSetFollowPartyLeader:
    case kSetAutoLevelUp:
    case kAdjustFollowerApproval:
    case kSetFollowerApprovalEnabled:
    case kSetFollowerApprovalDescription:
    case kSetGroupId:
    case kSetGroupHostility:
    case kSetEventScript:
    case kEndHeartbeat:
    case kSetTeamId:
    case kSetCreatureRank:
    case kEngineSetImmortal:
    case kSetPlot:
    case kInitHeartbeat:
    case kEngineApplyEffectOnObject:
    case kAddCreatureMoney:
      return true;
    default:
      return false;
  }
}

[[nodiscard]] std::string lower_ascii(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

[[nodiscard]] bool is_none_text(const std::string& text) {
  const auto trimmed = lower_ascii(text);
  return trimmed.empty() || trimmed == "none";
}

constexpr std::uint8_t kOpCpdownsp = 0x01;
constexpr std::uint8_t kOpRsadd = 0x02;
constexpr std::uint8_t kOpCptopsp = 0x03;
constexpr std::uint8_t kOpConst = 0x04;
constexpr std::uint8_t kOpAction = 0x05;
constexpr std::uint8_t kOpReadarray = 0x32;
constexpr std::uint8_t kOpWritearray = 0x30;
constexpr std::uint8_t kOpMovsp = 0x1B;
constexpr std::uint8_t kOpJmp = 0x1D;
constexpr std::uint8_t kOpJsr = 0x1E;
constexpr std::uint8_t kOpJz = 0x1F;
constexpr std::uint8_t kOpRetn = 0x20;
constexpr std::uint8_t kOpDestruct = 0x21;
constexpr std::uint8_t kOpNot = 0x22;
constexpr std::uint8_t kOpJnz = 0x25;
constexpr std::uint8_t kOpEq = 0x0B;
constexpr std::uint8_t kOpNeq = 0x0C;
constexpr std::uint8_t kOpDecsp = 0x23;
constexpr std::uint8_t kOpIncsp = 0x24;
constexpr std::uint8_t kOpCpdownbp = 0x26;
constexpr std::uint8_t kOpCptopbp = 0x27;
constexpr std::uint8_t kOpDecbp = 0x28;
constexpr std::uint8_t kOpIncbp = 0x29;
constexpr std::uint8_t kOpSavebp = 0x2A;
constexpr std::uint8_t kOpRestorebp = 0x2B;
constexpr std::uint8_t kOpComp = 0x1A;

constexpr std::uint8_t kTypeInt = 0x03;
constexpr std::uint8_t kTypeFloat = 0x04;
constexpr std::uint8_t kTypeString = 0x05;
constexpr std::uint8_t kTypeObject = 0x06;
constexpr std::uint8_t kTypeResource = 0x60;

[[nodiscard]] std::int32_t read_i32(std::span<const std::byte> data, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t index = 0; index < 4; ++index) {
    value = (value << 8) | std::to_integer<std::uint8_t>(data[offset + index]);
  }
  return static_cast<std::int32_t>(value);
}

[[nodiscard]] std::int16_t read_i16(std::span<const std::byte> data, std::size_t offset) {
  const auto value = static_cast<std::uint16_t>(
      (static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[offset])) << 8) |
      static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[offset + 1])));
  return static_cast<std::int16_t>(value);
}

[[nodiscard]] double read_f32(std::span<const std::byte> data, std::size_t offset) {
  const auto bits = static_cast<std::uint32_t>(read_i32(data, offset));
  float value = 0.0F;
  static_assert(sizeof(value) == sizeof(bits));
  std::memcpy(&value, &bits, sizeof(value));
  return static_cast<double>(value);
}

[[nodiscard]] std::uint16_t read_u16(std::span<const std::byte> data, std::size_t offset) {
  return static_cast<std::uint16_t>(
      (static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[offset])) << 8) |
      static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[offset + 1])));
}

[[nodiscard]] bool as_bool(const Value& value) { return value.truthy(); }

[[nodiscard]] std::int64_t as_int(const Value& value) {
  switch (value.kind) {
    case ValueKind::floating:
      return static_cast<std::int64_t>(value.floating);
    case ValueKind::text:
      return 0;
    default:
      return value.integer;
  }
}

[[nodiscard]] double as_double(const Value& value) {
  if (value.kind == ValueKind::floating) {
    return value.floating;
  }
  return static_cast<double>(value.integer);
}

[[nodiscard]] bool any_float(const Value& left, const Value& right) {
  return left.kind == ValueKind::floating || right.kind == ValueKind::floating;
}

}  // namespace

UnimplementedRoutine::UnimplementedRoutine(std::uint16_t routine, std::string_view where)
    : ScriptVmError("unimplemented engine function routine " + std::to_string(routine) +
                    std::string(where)),
      routine_(routine) {}

bool Value::truthy() const {
  switch (kind) {
    case ValueKind::integer:
      return integer != 0;
    case ValueKind::floating:
      return floating != 0.0;
    case ValueKind::text:
      return !text.empty();
    case ValueKind::object:
    case ValueKind::event:
      // Python's ``bool(data)`` on a dataclass instance is always true; mirror it.
      return true;
    case ValueKind::array:
      return array != nullptr && !array->empty();
  }
  return false;
}

bool Value::same_as(const Value& other) const {
  if (kind != other.kind) {
    return false;
  }
  switch (kind) {
    case ValueKind::integer:
      return integer == other.integer;
    case ValueKind::floating:
      return floating == other.floating;
    case ValueKind::text:
      return text == other.text;
    case ValueKind::object:
      return object == other.object;
    case ValueKind::event:
      return event.kind == other.event.kind && event.creator == other.event.creator &&
             event.type_id == other.event.type_id;
    case ValueKind::array: {
      const std::size_t size = array != nullptr ? array->size() : 0;
      const std::size_t other_size = other.array != nullptr ? other.array->size() : 0;
      if (size != other_size) {
        return false;
      }
      for (std::size_t index = 0; index < size; ++index) {
        if (!(*array)[index].same_as((*other.array)[index])) {
          return false;
        }
      }
      return true;
    }
  }
  return false;
}

Value make_int(std::int64_t value) {
  Value result;
  result.kind = ValueKind::integer;
  result.integer = value;
  return result;
}

Value make_text(std::string value) {
  Value result;
  result.kind = ValueKind::text;
  result.text = std::move(value);
  return result;
}

Value make_object(ObjectRef value) {
  Value result;
  result.kind = ValueKind::object;
  result.object = std::move(value);
  return result;
}

Value make_event(GameEvent value) {
  Value result;
  result.kind = ValueKind::event;
  result.event = std::move(value);
  return result;
}

Value make_array(std::vector<Value> items) {
  Value result;
  result.kind = ValueKind::array;
  result.array = std::make_shared<std::vector<Value>>(std::move(items));
  return result;
}

std::uint32_t ObjectState::type_id() const {
  if (kind == "invalid") {
    return kObjectTypeInvalid;
  }
  if (kind == "area") {
    return kObjectTypeArea;
  }
  if (kind == "creature") {
    return kObjectTypeCreature;
  }
  if (kind == "trigger") {
    return kObjectTypeTrigger;
  }
  if (kind == "placeable") {
    return kObjectTypePlaceable;
  }
  if (kind == "waypoint") {
    return kObjectTypeWaypoint;
  }
  if (kind == "sound") {
    return kObjectTypeSound;
  }
  return kObjectTypeInvalid;
}

bool GameState::modal_active(const std::string& tag, std::int32_t ability) const {
  const auto entry = modal_abilities.find(tag);
  if (entry == modal_abilities.end()) {
    return false;
  }
  return entry->second.count(ability) != 0;
}

bool GameState::group_hostile(std::int32_t group_a, std::int32_t group_b) const {
  if (group_a == group_b) {
    return false;
  }
  const auto high = std::max(group_a, group_b);
  const auto low = std::min(group_a, group_b);
  return group_hostility.count({high, low}) != 0;
}

bool GameState::set_group_hostility(std::int32_t group_a, std::int32_t group_b, bool hostile) {
  if (group_a == group_b) {
    return false;
  }
  const auto high = std::max(group_a, group_b);
  const auto low = std::min(group_a, group_b);
  if (hostile) {
    group_hostility.insert({high, low});
  } else {
    group_hostility.erase({high, low});
  }
  return true;
}

bool GameState::plot_flag(const std::string& guid, std::int32_t flag) const {
  return plots && plots->get_flag(guid, flag);
}

bool GameState::set_plot_flag(const std::string& guid, std::int32_t flag, bool value,
                              bool call_script) {
  return plots && plots->set_flag(guid, flag, value, call_script);
}

void ScriptRequestQueue::append(const ExecutionResult& result) {
  popups.insert(popups.end(), result.popups.begin(), result.popups.end());
  command_requests.insert(command_requests.end(), result.command_requests.begin(),
                          result.command_requests.end());
  command_clear_requests.insert(command_clear_requests.end(),
                                result.command_clear_requests.begin(),
                                result.command_clear_requests.end());
  placeable_states.insert(placeable_states.end(), result.placeable_states.begin(),
                          result.placeable_states.end());
  placeable_action_results.insert(placeable_action_results.end(),
                                  result.placeable_action_results.begin(),
                                  result.placeable_action_results.end());
  destroy_objects.insert(destroy_objects.end(), result.destroy_objects.begin(),
                         result.destroy_objects.end());
  set_names.insert(set_names.end(), result.set_names.begin(), result.set_names.end());
  object_active_requests.insert(object_active_requests.end(),
                                result.object_active_requests.begin(),
                                result.object_active_requests.end());
  signals.insert(signals.end(), result.signals.begin(), result.signals.end());
  handle_events.insert(handle_events.end(), result.handle_events.begin(),
                       result.handle_events.end());
}

void ScriptRequestQueue::append(ScriptRequestQueue&& other) {
  auto move_into = [](auto& target, auto& source) {
    target.insert(target.end(), std::make_move_iterator(source.begin()),
                  std::make_move_iterator(source.end()));
    source.clear();
  };
  move_into(popups, other.popups);
  move_into(command_requests, other.command_requests);
  move_into(command_clear_requests, other.command_clear_requests);
  move_into(placeable_states, other.placeable_states);
  move_into(placeable_action_results, other.placeable_action_results);
  move_into(destroy_objects, other.destroy_objects);
  move_into(set_names, other.set_names);
  move_into(object_active_requests, other.object_active_requests);
  move_into(signals, other.signals);
  move_into(handle_events, other.handle_events);
}

bool ScriptRequestQueue::empty() const {
  return popups.empty() && command_requests.empty() && command_clear_requests.empty() &&
         placeable_states.empty() && placeable_action_results.empty() &&
         destroy_objects.empty() && set_names.empty() && object_active_requests.empty() &&
         signals.empty() && handle_events.empty();
}

VariableValue VariableValue::from_int(std::int64_t value) {
  VariableValue variable;
  variable.integer = value;
  return variable;
}

VariableValue VariableValue::from_text(std::string value) {
  VariableValue variable;
  variable.is_text = true;
  variable.text = std::move(value);
  return variable;
}

std::int64_t VariableValue::as_int() const {
  if (!is_text) {
    return integer;
  }
  try {
    std::size_t consumed = 0;
    const auto parsed = std::stoll(text, &consumed);
    if (consumed != text.size()) {
      return 0;
    }
    return parsed;
  } catch (const std::exception&) {
    return 0;
  }
}

std::string VariableValue::as_text() const { return is_text ? text : std::to_string(integer); }

Machine::Machine(const NcsScript& script, std::map<std::string, VariableValue> variables,
                 std::size_t max_instructions)
    : script_(script), variables_(std::move(variables)), max_instructions_(max_instructions) {
  for (const auto& instruction : script_.instructions) {
    instructions_[instruction.offset] = &instruction;
  }
}

void Machine::set_event(GameEvent event) { event_ = std::move(event); }

void Machine::set_objects(std::map<std::string, ObjectState> objects) {
  objects_ = std::move(objects);
  object_list_.clear();
  object_list_.reserve(objects_.size());
  for (const auto& [tag, object] : objects_) {
    (void)tag;
    object_list_.push_back(object);
  }
}

void Machine::set_object_list(std::vector<ObjectState> objects) {
  object_list_ = std::move(objects);
  objects_.clear();
  for (const auto& object : object_list_) {
    if (!object.tag.empty()) {
      objects_.try_emplace(object.tag, object);
    }
  }
}

void Machine::set_state(GameState state) { state_ = std::move(state); }

void Machine::set_self(ObjectRef self) { self_ref_ = std::move(self); }

std::vector<ObjectState> Machine::updated_object_list() const {
  std::vector<ObjectState> list = object_list_;
  for (auto& object : list) {
    const auto found = objects_.find(object.tag);
    if (found == objects_.end()) {
      continue;
    }
    object.active = found->second.active;
    object.team_id = found->second.team_id;
    object.group_id = found->second.group_id;
    object.variables = found->second.variables;
  }
  if (!self_ref_.tag.empty()) {
    const std::string self_tag = lower_ascii(self_ref_.tag);
    for (auto& object : list) {
      if (lower_ascii(object.tag) != self_tag) {
        continue;
      }
      for (const auto& [name, value] : variables_) {
        object.variables[name] = value.as_text();
      }
      break;
    }
  }
  return list;
}

std::size_t Machine::stack_depth() const { return sp_ > 0 ? static_cast<std::size_t>(sp_) : 0; }

Value Machine::top() const {
  if (sp_ <= 0 || stack_.empty()) {
    return make_int(0);
  }
  return stack_[static_cast<std::size_t>(sp_ - 1)];
}

void Machine::push(Value value) {
  if (sp_ >= 0 && static_cast<std::size_t>(sp_) < stack_.size()) {
    stack_[static_cast<std::size_t>(sp_)] = std::move(value);
  } else {
    stack_.push_back(std::move(value));
  }
  ++sp_;
}

Value Machine::pop() {
  if (sp_ <= 0) {
    return make_int(0);
  }
  --sp_;
  return stack_[static_cast<std::size_t>(sp_)];
}

Value Machine::default_for(std::uint16_t routine) const {
  if (routine == kGetLocalString || routine == kGetLocalResource) {
    return make_text("");
  }
  if (routine == kGetLocalFloat) {
    Value value;
    value.kind = ValueKind::floating;
    value.floating = 0.0;
    return value;
  }
  return make_int(0);
}

Value Machine::read_local(std::uint16_t routine, const std::string& name,
                          const Value* target) const {
  auto numeric_int = [](const VariableValue& variable) { return make_int(variable.as_int()); };
  if (target != nullptr && target->kind == ValueKind::object) {
    const ObjectRef& ref = target->object;
    if (ref.kind == "module" && !ref.tag.empty() && ref.tag == state_.module) {
      const auto entry = state_.module_variables.find(name);
      if (entry == state_.module_variables.end()) {
        return default_for(routine);
      }
      if (routine == kGetLocalString || routine == kGetLocalResource) {
        return make_text(entry->second.as_text());
      }
      if (routine == kGetLocalFloat) {
        Value value;
        value.kind = ValueKind::floating;
        try {
          value.floating = std::stod(entry->second.as_text());
        } catch (const std::exception&) {
          value.floating = 0.0;
        }
        return value;
      }
      return make_int(entry->second.as_int());
    }
    if (!ref.tag.empty() && ref.tag != self_ref_.tag) {
      const auto object = objects_.find(ref.tag);
      if (object == objects_.end()) {
        return default_for(routine);
      }
      const auto entry = object->second.variables.find(name);
      if (entry == object->second.variables.end()) {
        return default_for(routine);
      }
      if (routine == kGetLocalString || routine == kGetLocalResource) {
        return make_text(entry->second);
      }
      if (routine == kGetLocalFloat) {
        Value value;
        value.kind = ValueKind::floating;
        try {
          value.floating = std::stod(entry->second);
        } catch (const std::exception&) {
          value.floating = 0.0;
        }
        return value;
      }
      try {
        std::size_t consumed = 0;
        const auto parsed = std::stoll(entry->second, &consumed);
        return make_int(consumed == 0 ? 0 : parsed);
      } catch (const std::exception&) {
        return make_int(0);
      }
    }
  }
  const auto entry = variables_.find(name);
  if (entry == variables_.end()) {
    return default_for(routine);
  }
  if (routine == kGetLocalString || routine == kGetLocalResource) {
    return make_text(entry->second.as_text());
  }
  if (routine == kGetLocalFloat) {
    Value value;
    value.kind = ValueKind::floating;
    try {
      value.floating = std::stod(entry->second.as_text());
    } catch (const std::exception&) {
      value.floating = 0.0;
    }
    return value;
  }
  return numeric_int(entry->second);
}

const ObjectState* Machine::object_state(const Value& value) const {
  if (value.kind == ValueKind::object) {
    const auto entry = objects_.find(value.object.tag);
    if (entry != objects_.end()) {
      return &entry->second;
    }
    // A reference the runtime has not registered still answers for tag/type, the same
    // way the oracle does: the tag is what the script asked about.
    return nullptr;
  }
  return nullptr;
}

const ObjectState* Machine::object_state_by_tag(const std::string& tag) const {
  if (tag.empty()) {
    return nullptr;
  }
  const auto entry = objects_.find(tag);
  if (entry != objects_.end()) {
    return &entry->second;
  }
  for (const auto& object : object_list_) {
    if (object.tag == tag) {
      return &object;
    }
  }
  return nullptr;
}

bool Machine::hostile_objects(const ObjectState& source, const ObjectState& target) const {
  if (source.kind != "creature" || target.kind != "creature") {
    return false;
  }
  return state_.group_hostile(source.group_id, target.group_id);
}

bool Machine::perceives_hostiles(const ObjectState* state) const {
  if (state == nullptr || state->kind != "creature") {
    return false;
  }
  for (const auto& tag : state->perceived) {
    const ObjectState* other = object_state_by_tag(tag);
    if (other != nullptr && hostile_objects(*state, *other)) {
      return true;
    }
  }
  return false;
}

void Machine::set_object_field(const Value& target, const std::string& attribute,
                               std::int32_t value) {
  if (target.kind != ValueKind::object || target.object.tag.empty()) {
    return;
  }
  const std::string& tag = target.object.tag;
  auto entry = objects_.find(tag);
  if (entry == objects_.end()) {
    return;
  }
  for (auto& object : object_list_) {
    if (object.tag == tag) {
      if (attribute == "team_id") {
        object.team_id = value;
      } else if (attribute == "group_id") {
        object.group_id = value;
      }
      break;
    }
  }
  if (attribute == "team_id") {
    entry->second.team_id = value;
  } else if (attribute == "group_id") {
    entry->second.group_id = value;
  }
}

Value Machine::nearest_objects(std::uint16_t routine, const std::vector<Value>& arguments) const {
  const std::size_t argc = arguments.size();
  auto int_arg = [&arguments, argc](std::size_t index, std::int32_t fallback) -> std::int32_t {
    if (index >= argc) {
      return fallback;
    }
    const Value& value = arguments[index];
    if (value.kind == ValueKind::integer || value.kind == ValueKind::floating) {
      return static_cast<std::int32_t>(as_int(value));
    }
    return fallback;
  };

  std::string tag;
  enum class Layout { Tag, Group, Hostility, All } layout = Layout::All;
  if (routine == kGetNearestObjectsByTag) {
    layout = Layout::Tag;
    if (argc > 1 && arguments[1].kind == ValueKind::text) {
      tag = arguments[1].text;
    } else {
      for (const auto& item : arguments) {
        if (item.kind == ValueKind::text && !item.text.empty()) {
          tag = item.text;
          break;
        }
      }
    }
  } else if (routine == kGetNearestObjectsByGroup) {
    layout = Layout::Group;
  } else if (routine == kGetNearestObjectsByHostility) {
    layout = Layout::Hostility;
  }

  std::int32_t type_mask = -1;
  std::int32_t count = 1;
  std::int32_t living = 0;
  std::int32_t perceived = 0;
  std::int32_t group_filter = -1;
  std::int32_t hostility_filter = 0;
  bool include_source = false;
  if (layout == Layout::Tag) {
    if (argc >= 3) {
      type_mask = int_arg(2, -1);
      count = int_arg(3, 0);
      living = int_arg(4, 0);
      perceived = int_arg(5, 0);
      include_source = argc > 6 && int_arg(6, 0) != 0;
    }
  } else if (layout == Layout::Group || layout == Layout::Hostility) {
    if (layout == Layout::Group) {
      group_filter = int_arg(1, -1);
    } else {
      hostility_filter = int_arg(1, 0);
    }
    type_mask = int_arg(2, -1);
    count = int_arg(3, 0);
    living = int_arg(4, 0);
    perceived = int_arg(5, 0);
    include_source = argc > 6 && int_arg(6, 0) != 0;
  } else {
    type_mask = int_arg(1, -1);
    count = int_arg(2, 0);
    living = int_arg(3, 0);
    perceived = int_arg(4, 0);
    include_source = argc > 5 && int_arg(5, 0) != 0;
  }
  if (count <= 0) {
    count = 1;
  }

  std::string source_tag;
  if (argc > 0 && arguments[0].kind == ValueKind::object) {
    source_tag = arguments[0].object.tag;
  }
  const ObjectState* source_state = object_state_by_tag(source_tag);
  std::array<double, 3> origin{0.0, 0.0, 0.0};
  if (source_state != nullptr) {
    origin = source_state->position;
  }
  const std::string wanted = lower_ascii(tag);
  struct Candidate {
    double distance = 0.0;
    std::size_t order = 0;
    const ObjectState* object = nullptr;
  };
  std::vector<Candidate> candidates;
  std::size_t order = 0;
  for (const auto& object : object_list_) {
    ++order;
    if (object.tag.empty()) {
      continue;
    }
    if (!wanted.empty() && lower_ascii(object.tag) != wanted) {
      continue;
    }
    if (wanted.empty() && !object.active) {
      continue;
    }
    if (type_mask != -1 && (static_cast<std::uint32_t>(type_mask) & object.type_id()) == 0) {
      continue;
    }
    if (group_filter != -1 && object.group_id != group_filter) {
      continue;
    }
    if (!include_source && !source_tag.empty() && object.tag == source_tag) {
      continue;
    }
    if (hostility_filter != 0 &&
        (source_state == nullptr || !hostile_objects(*source_state, object))) {
      continue;
    }
    if (living != 0 && !object.alive) {
      continue;
    }
    if (perceived != 0) {
      if (source_state == nullptr || source_state->kind != "creature" ||
          source_state->perceived.count(object.tag) == 0) {
        continue;
      }
    }
    const double dx = object.position[0] - origin[0];
    const double dy = object.position[1] - origin[1];
    const double dz = object.position[2] - origin[2];
    candidates.push_back(Candidate{dx * dx + dy * dy + dz * dz, order, &object});
  }
  std::stable_sort(candidates.begin(), candidates.end(),
                   [](const Candidate& left, const Candidate& right) {
                     if (left.distance != right.distance) {
                       return left.distance < right.distance;
                     }
                     return left.order < right.order;
                   });
  std::vector<Value> items;
  const auto limit = static_cast<std::size_t>(count);
  for (std::size_t index = 0; index < candidates.size() && index < limit; ++index) {
    items.push_back(
        make_object(ObjectRef{candidates[index].object->tag, candidates[index].object->kind}));
  }
  return make_array(std::move(items));
}

void Machine::constant(std::span<const std::byte> data, std::size_t start) {
  const auto kind = std::to_integer<std::uint8_t>(data[start + 1]);
  if (kind == kTypeInt) {
    push(make_int(read_i32(data, start + 2)));
  } else if (kind == kTypeFloat) {
    Value value;
    value.kind = ValueKind::floating;
    value.floating = read_f32(data, start + 2);
    push(std::move(value));
  } else if (kind == kTypeString || kind == kTypeResource) {
    const auto length = read_u16(data, start + 2);
    std::string text(length, '\0');
    for (std::size_t index = 0; index < length; ++index) {
      text[index] = static_cast<char>(std::to_integer<std::uint8_t>(data[start + 4 + index]));
    }
    push(make_text(std::move(text)));
  } else if (kind == kTypeObject) {
    const auto id = read_i32(data, start + 2);
    if (id == 0 && !self_ref_.tag.empty()) {
      push(make_object(self_ref_));
    } else if (id == 0 || id == 1) {
      // 0 with no self or 1 (OBJECT_INVALID) is an invalid reference.
      push(make_object(ObjectRef{}));
    } else {
      push(make_object(ObjectRef{"#id" + std::to_string(id), "unknown"}));
    }
  } else {
    throw ScriptVmError("const with unknown type 0x" + std::to_string(kind) + " at " +
                        std::to_string(start));
  }
}

void Machine::arithmetic(std::uint8_t opcode) {
  // ``neg`` is unary: it pops one cell. Treating it as binary consumed an extra stack
  // cell (the frame's low local) on every neg.
  if (opcode == 0x19) {
    const Value value = pop();
    if (value.kind != ValueKind::integer && value.kind != ValueKind::floating) {
      throw ScriptVmError("arithmetic opcode 25 at offset " + std::to_string(pc_) +
                          ": operand is not numeric");
    }
    if (value.kind == ValueKind::floating) {
      Value result;
      result.kind = ValueKind::floating;
      result.floating = -value.floating;
      push(std::move(result));
    } else {
      push(make_int(-value.integer));
    }
    return;
  }
  const Value right = pop();
  const Value left = pop();
  // ``add`` on two strings is concatenation — the language allows it, so it is not an
  // operand fault. Everything else must be numeric: a shipped script does negate a
  // string, and inventing 0 there would hide the fault.
  if (opcode == 0x14 && left.kind == ValueKind::text && right.kind == ValueKind::text) {
    push(make_text(left.text + right.text));
    return;
  }
  if ((left.kind != ValueKind::integer && left.kind != ValueKind::floating) ||
      (right.kind != ValueKind::integer && right.kind != ValueKind::floating)) {
    throw ScriptVmError("arithmetic opcode " + std::to_string(opcode) + " at offset " +
                        std::to_string(pc_) + ": operand is not numeric");
  }
  const bool floating = any_float(left, right);
  if (floating) {
    const double a = as_double(left);
    const double b = as_double(right);
    double value = 0.0;
    switch (opcode) {
      case 0x14:
        value = a + b;
        break;
      case 0x15:
        value = a - b;
        break;
      case 0x16:
        value = a * b;
        break;
      case 0x17:
        value = b != 0.0 ? a / b : 0.0;
        break;
      case 0x18:
        value = b != 0.0 ? std::fmod(a, b) : 0.0;
        break;
      default:
        value = -a;
        break;
    }
    Value result;
    result.kind = ValueKind::floating;
    result.floating = value;
    push(std::move(result));
    return;
  }
  const std::int64_t a = as_int(left);
  const std::int64_t b = as_int(right);
  std::int64_t value = 0;
  switch (opcode) {
    case 0x14:
      value = a + b;
      break;
    case 0x15:
      value = a - b;
      break;
    case 0x16:
      value = a * b;
      break;
    // Python's ``a / b`` on ints truncates toward negative infinity; use integer
    // division and keep the sign behaviour explicit.
    case 0x17:
      value = b != 0 ? a / b : 0;
      break;
    case 0x18:
      value = b != 0 ? a % b : 0;
      break;
    default:
      value = -a;
      break;
  }
  push(make_int(value));
}

void Machine::compare(std::uint8_t opcode, std::size_t offset) {
  const Value right = pop();
  const Value left = pop();
  const bool floating = any_float(left, right);
  bool result = false;
  std::string op;
  if (floating) {
    const double a = as_double(left);
    const double b = as_double(right);
    switch (opcode) {
      case 0x0D:
        op = ">=";
        result = a >= b;
        break;
      case 0x0E:
        op = ">";
        result = a > b;
        break;
      case 0x0F:
        op = "<";
        result = a < b;
        break;
      default:
        op = "<=";
        result = a <= b;
        break;
    }
  } else {
    const std::int64_t a = as_int(left);
    const std::int64_t b = as_int(right);
    switch (opcode) {
      case 0x0D:
        op = ">=";
        result = a >= b;
        break;
      case 0x0E:
        op = ">";
        result = a > b;
        break;
      case 0x0F:
        op = "<";
        result = a < b;
        break;
      default:
        op = "<=";
        result = a <= b;
        break;
    }
  }
  Decision decision;
  decision.offset = offset;
  decision.left = left;
  decision.op = op;
  decision.right = right;
  decision.taken = result;
  result_.decisions.push_back(std::move(decision));
  push(make_int(result ? 1 : 0));
}

void Machine::logical(std::uint8_t opcode) {
  const Value right = pop();
  const Value left = pop();
  const auto a = as_int(left);
  const auto b = as_int(right);
  std::int64_t value = 0;
  switch (opcode) {
    case 0x06:
      value = (as_bool(left) && as_bool(right)) ? 1 : 0;
      break;
    case 0x07:
      value = (as_bool(left) || as_bool(right)) ? 1 : 0;
      break;
    case 0x08:
      value = a | b;
      break;
    case 0x09:
      value = a ^ b;
      break;
    default:
      value = a & b;
      break;
  }
  push(make_int(value));
}

Value Machine::call_routine(std::uint16_t routine, std::uint32_t argc) {
  std::vector<Value> arguments;
  arguments.reserve(argc);
  for (std::uint32_t index = 0; index < argc; ++index) {
    arguments.push_back(pop());
  }
  auto argument = [&arguments](std::size_t index) {
    return index < arguments.size() ? arguments[index] : make_int(0);
  };

  if (routine == kGetLocalInt || routine == kGetLocalString || routine == kGetLocalResource ||
      routine == kGetLocalFloat) {
    // ``arguments`` is in parameter order: the first parameter is popped first.
    // ``GetLocalInt(oObject, sVarName)`` therefore carries the name LAST — measured on
    // gen00tr_talk at 320, where the name is pushed before the object.
    if (arguments.empty()) {
      return default_for(routine);
    }
    const Value& last = arguments.back();
    const Value* target = arguments.size() > 1 ? &arguments[0] : nullptr;
    return read_local(routine, last.kind == ValueKind::text ? last.text : std::string(), target);
  }
  if (routine == kSetLocalInt || routine == kSetLocalString || routine == kSetLocalFloat) {
    // ``SetLocalInt(oObject, sVarName, nValue)``: the name sits just before the value.
    if (arguments.size() < 2) {
      return make_int(0);
    }
    const Value& name_value = arguments[arguments.size() - 2];
    const auto name = name_value.kind == ValueKind::text ? name_value.text : std::string();
    const Value value = arguments.back();
    const Value* raw_target = arguments.size() > 2 ? &arguments[0] : nullptr;
    std::map<std::string, std::string>* object_variables = nullptr;
    std::map<std::string, VariableValue>* variable_table = &variables_;
    if (raw_target != nullptr && raw_target->kind == ValueKind::object) {
      const ObjectRef& ref = raw_target->object;
      if (ref.kind == "module" && !ref.tag.empty() && ref.tag == state_.module) {
        variable_table = &state_.module_variables;
      } else if (!ref.tag.empty() && ref.tag != self_ref_.tag) {
        const auto object = objects_.find(ref.tag);
        if (object != objects_.end()) {
          object_variables = &object->second.variables;
          variable_table = nullptr;
        }
      }
    }
    std::string text;
    switch (value.kind) {
      case ValueKind::text:
        text = value.text;
        break;
      case ValueKind::integer:
        text = std::to_string(value.integer);
        break;
      case ValueKind::floating: {
        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "%g", value.floating);
        text = buffer;
        break;
      }
      case ValueKind::object:
        text = value.object.tag;
        break;
      case ValueKind::event:
        text = value.event.kind;
        break;
      case ValueKind::array:
        break;
    }
    if (object_variables != nullptr) {
      (*object_variables)[name] =
          routine == kSetLocalString
              ? text
              : (routine == kSetLocalFloat ? text : std::to_string(as_int(value)));
    } else if (routine == kSetLocalString) {
      (*variable_table)[name] = VariableValue::from_text(std::move(text));
    } else if (routine == kSetLocalFloat) {
      (*variable_table)[name] = VariableValue::from_text(std::move(text));
    } else {
      (*variable_table)[name] = VariableValue::from_int(as_int(value));
    }
    result_.writes.emplace_back(routine == kSetLocalString
                                    ? "SetLocalString"
                                    : (routine == kSetLocalFloat ? "SetLocalFloat" : "SetLocalInt"),
                                name);
    return make_int(1);
  }
  if (routine == kIsObjectValid || routine == kGetObjectType || routine == kGetTag ||
      routine == kGetObjectActive) {
    const Value target = argument(0);
    const ObjectState* state = object_state(target);
    const bool known = state != nullptr || target.kind == ValueKind::object;
    if (routine == kIsObjectValid) {
      return make_int(known && target.kind == ValueKind::object && !target.object.tag.empty() ? 1
                                                                                              : 0);
    }
    if (routine == kGetObjectType) {
      if (state != nullptr) {
        return make_int(state->type_id());
      }
      if (target.kind == ValueKind::object) {
        // An unregistered reference still names its kind.
        ObjectState probe;
        probe.kind = target.object.kind;
        probe.tag = target.object.tag;
        return make_int(probe.type_id());
      }
      return make_int(0);
    }
    if (routine == kGetTag) {
      if (state != nullptr) {
        return make_text(state->tag);
      }
      return make_text(target.kind == ValueKind::object ? target.object.tag : std::string());
    }
    if (state != nullptr) {
      return make_int(state->active ? 1 : 0);
    }
    return make_int(0);
  }
  if (routine == kIsFollower) {
    const ObjectState* state = object_state(argument(0));
    std::string tag =
        state != nullptr
            ? state->tag
            : (argument(0).kind == ValueKind::object ? argument(0).object.tag : std::string());
    return make_int(
        !tag.empty() && (tag == state_.hero_tag || state_.followers.count(tag) != 0) ? 1 : 0);
  }
  if (routine == kGetHero || routine == kGetPartyLeader) {
    if (state_.hero_tag.empty()) {
      return make_object(ObjectRef{});
    }
    return make_object(ObjectRef{state_.hero_tag, "creature"});
  }
  if (routine == kGetArea) {
    if (state_.module.empty()) {
      return make_object(ObjectRef{});
    }
    return make_object(ObjectRef{state_.module, "area"});
  }
  if (routine == kIsHero) {
    const ObjectState* state = object_state(argument(0));
    const std::string tag =
        state != nullptr
            ? state->tag
            : (argument(0).kind == ValueKind::object ? argument(0).object.tag : std::string());
    return make_int(!tag.empty() && tag == state_.hero_tag ? 1 : 0);
  }
  if (routine == kGetModule) {
    if (state_.module.empty()) {
      return make_object(ObjectRef{});
    }
    return make_object(ObjectRef{state_.module, "module"});
  }
  if (routine == kIsModalAbilityActive) {
    const ObjectState* state = object_state(argument(0));
    std::string tag =
        state != nullptr
            ? state->tag
            : (argument(0).kind == ValueKind::object ? argument(0).object.tag : std::string());
    const auto ability = static_cast<std::int32_t>(as_int(argument(1)));
    return make_int(state_.modal_active(tag, ability) ? 1 : 0);
  }
  if (routine == kSubString) {
    // string SubString(string sString, int nStart, int nCount)
    const std::string text = !arguments.empty() && arguments[0].kind == ValueKind::text
                                 ? arguments[0].text
                                 : std::string();
    const auto start = arguments.size() > 1 ? as_int(arguments[1]) : 0;
    const auto count = arguments.size() > 2 ? as_int(arguments[2]) : 0;
    const auto begin = start > 0 ? static_cast<std::size_t>(start) : 0;
    if (begin >= text.size() || count <= 0) {
      return make_text("");
    }
    return make_text(text.substr(begin, static_cast<std::size_t>(count)));
  }
  if (routine == kFindSubString) {
    // int FindSubString(string sString, string sSubString, int nStart = 0)
    const std::string haystack = !arguments.empty() && arguments[0].kind == ValueKind::text
                                     ? arguments[0].text
                                     : std::string();
    const std::string needle = arguments.size() > 1 && arguments[1].kind == ValueKind::text
                                   ? arguments[1].text
                                   : std::string();
    const auto start = arguments.size() > 2 ? as_int(arguments[2]) : 0;
    const auto position = haystack.find(needle, start > 0 ? static_cast<std::size_t>(start) : 0);
    return make_int(position == std::string::npos ? -1 : static_cast<std::int64_t>(position));
  }
  if (routine == kGetObjectByTag) {
    const std::string tag = !arguments.empty() && arguments[0].kind == ValueKind::text
                                ? arguments[0].text
                                : std::string();
    const auto entry = objects_.find(tag);
    if (entry == objects_.end()) {
      return make_object(ObjectRef{});
    }
    return make_object(ObjectRef{entry->second.tag, entry->second.kind});
  }
  if (routine == kSendGameEventRunDatabase) {
    auto int_of = [&arguments](std::size_t index) -> std::int32_t {
      if (index >= arguments.size()) {
        return 0;
      }
      const Value& value = arguments[index];
      if (value.kind == ValueKind::integer) {
        return static_cast<std::int32_t>(value.integer);
      }
      if (value.kind == ValueKind::floating) {
        return static_cast<std::int32_t>(value.floating);
      }
      return 0;
    };
    auto tag_of = [&arguments](std::size_t index) -> std::string {
      if (index >= arguments.size()) {
        return {};
      }
      const Value& value = arguments[index];
      return value.kind == ValueKind::object ? value.object.tag : std::string();
    };
    auto text_of = [&arguments](std::size_t index) -> std::string {
      if (index >= arguments.size()) {
        return {};
      }
      const Value& value = arguments[index];
      return value.kind == ValueKind::text ? value.text : std::string();
    };
    DispatchedEvent event;
    event.event_id = int_of(0);
    event.object_tag = tag_of(1);
    event.target_tag = tag_of(2);
    event.param1 = int_of(3);
    event.param2 = int_of(4);
    event.string1 = text_of(5);
    event.string2 = text_of(6);
    event.event_type = text_of(7);
    result_.dispatched.push_back(std::move(event));
    return make_int(1);
  }
  if (routine == kGetCurrentScriptName || routine == kGetCurrentScriptResource) {
    // CVirtualMachineCommands::GETCURRENTSCRIPTNAME (0x00654D40) pushes
    // scripts[nestingLevel].name; GETCURRENTSCRIPTRESOURCE appends .ncs.
    std::string base = script_.path;
    const auto slash = base.find_last_of("/\\");
    if (slash != std::string::npos) {
      base = base.substr(slash + 1);
    }
    if (base.size() > 4 && base.substr(base.size() - 4) == ".ncs") {
      base.resize(base.size() - 4);
    }
    if (routine == kGetCurrentScriptResource) {
      base += ".ncs";
    }
    return make_text(base);
  }
  if (routine == kGetCurrentEvent) {
    GameEvent event;
    if (event_.has_value()) {
      event = *event_;
    } else {
      event.kind = "none";
    }
    return make_event(std::move(event));
  }
  if (routine == kStringToInt) {
    // int StringToInt(string sNumber): leading integer, 0 when it is not a number.
    const std::string text = !arguments.empty() && arguments[0].kind == ValueKind::text
                                 ? arguments[0].text
                                 : std::string();
    try {
      std::size_t consumed = 0;
      const auto value = std::stoll(text, &consumed);
      return make_int(consumed == 0 ? 0 : value);
    } catch (const std::exception&) {
      return make_int(0);
    }
  }
  if (routine == kGetEventInteger) {
    const GameEvent* event = nullptr;
    if (!arguments.empty() && arguments[0].kind == ValueKind::event) {
      event = &arguments[0].event;
    } else if (event_) {
      event = &*event_;
    }
    const std::int32_t index =
        arguments.size() > 1 ? static_cast<std::int32_t>(as_int(arguments[1])) : 0;
    if (event != nullptr) {
      const auto found = event->integers.find(index);
      if (found != event->integers.end()) {
        return make_int(found->second);
      }
    }
    return make_int(0);
  }
  if (routine == kGetStringLength) {
    const std::string text = !arguments.empty() && arguments[0].kind == ValueKind::text
                                 ? arguments[0].text
                                 : std::string();
    return make_int(static_cast<std::int64_t>(text.size()));
  }
  if (routine == kIsStringEmpty) {
    const std::string text = !arguments.empty() && arguments[0].kind == ValueKind::text
                                 ? arguments[0].text
                                 : std::string();
    return make_int(text.empty() ? 1 : 0);
  }
  if (routine == kGetEventString) {
    const GameEvent* event = nullptr;
    if (!arguments.empty() && arguments[0].kind == ValueKind::event) {
      event = &arguments[0].event;
    } else if (event_) {
      event = &*event_;
    }
    const std::int32_t index =
        arguments.size() > 1 ? static_cast<std::int32_t>(as_int(arguments[1])) : 0;
    if (event != nullptr) {
      const auto found = event->strings.find(index);
      if (found != event->strings.end()) {
        return make_text(found->second);
      }
    }
    return make_text("");
  }
  if (routine == kSetMusicIntensity) {
    DispatchedEvent event;
    event.event_id = 0;
    event.param1 = static_cast<std::int32_t>(as_int(argument(0)));
    event.event_type = "music_intensity";
    result_.dispatched.push_back(std::move(event));
    return make_int(1);
  }
  if (routine == kGetEventObject) {
    const Value event_value = argument(0);
    const auto index = static_cast<std::int64_t>(as_int(argument(1)));
    if (event_value.kind != ValueKind::event) {
      return make_object(ObjectRef{});
    }
    const GameEvent& event = event_value.event;
    const std::vector<ObjectRef> objects =
        !event.objects.empty()
            ? event.objects
            : (event.creator.tag.empty() ? std::vector<ObjectRef>{}
                                         : std::vector<ObjectRef>{event.creator});
    if (index >= 0 && static_cast<std::size_t>(index) < objects.size()) {
      return make_object(objects[static_cast<std::size_t>(index)]);
    }
    return make_object(ObjectRef{});
  }
  if (routine == kGetEventCreator) {
    const Value event_value = argument(0);
    if (event_value.kind == ValueKind::event) {
      return make_object(event_value.event.creator);
    }
    return make_object(ObjectRef{});
  }
  if (routine == kGetEventType) {
    const Value event_value = argument(0);
    if (event_value.kind != ValueKind::event || !event_value.event.type_id.has_value()) {
      throw ScriptVmError("GetEventType at offset " + std::to_string(pc_) +
                          ": the event carries no numeric type");
    }
    return make_int(*event_value.event.type_id);
  }
  if (routine == kGetParty) {
    // Single-character party: the runtime has one actor, so the party of any creature is
    // that creature. A multi-member party needs save/party state the runtime does not
    // have yet, and returning an invented member would be worse than returning the one
    // that exists.
    const Value member = argument(0);
    return member.kind == ValueKind::object ? member : make_object(ObjectRef{});
  }
  if (routine == kDoAreaTransition) {
    // ``DoAreaTransition(sArea, sWaypointTag)`` — recorded for the host, which decides
    // whether it can load that area and where the player appears.
    AreaTransitionRequest request;
    if (arguments.size() >= 2) {
      const Value& area = arguments[arguments.size() - 2];
      const Value& waypoint = arguments.back();
      request.area = area.kind == ValueKind::text ? area.text : std::string();
      request.waypoint = waypoint.kind == ValueKind::text ? waypoint.text : std::string();
    }
    result_.transitions.push_back(request);
    return make_int(1);
  }
  if (routine == kHandleEvent) {
    // ``HandleEvent(evEvent, rScriptName)`` runs the named script on behalf of
    // OBJECT_SELF. Captured for the host so scripted event delegation (e.g.
    // creature_core -> rules_core) actually executes.
    HandleEventRequest request;
    request.self = self_ref_;
    if (arguments.size() > 0 && arguments[0].kind == ValueKind::event) {
      request.event = arguments[0].event;
    }
    if (arguments.size() > 1 && arguments[1].kind == ValueKind::text) {
      request.script = arguments[1].text;
    }
    result_.handle_events.push_back(std::move(request));
    return make_int(0);
  }
  if (routine == kGetMainControlled) {
    if (state_.hero_tag.empty()) {
      return make_object(ObjectRef{});
    }
    return make_object(ObjectRef{state_.hero_tag, "creature"});
  }
  if (routine == kIntToHexString) {
    char buffer[16] = {};
    std::snprintf(buffer, sizeof(buffer), "0x%08x",
                  static_cast<unsigned int>(static_cast<std::uint32_t>(as_int(argument(0)))));
    return make_text(buffer);
  }
  if (routine == kToString || routine == kIntToString || routine == kFloatToInt) {
    const Value value = argument(0);
    if (routine == kFloatToInt) {
      if (value.kind == ValueKind::floating) {
        return make_int(static_cast<std::int64_t>(value.floating));
      }
      if (value.kind == ValueKind::integer) {
        return make_int(value.integer);
      }
      return make_int(0);
    }
    if (routine == kIntToString) {
      if (value.kind == ValueKind::integer) {
        return make_text(std::to_string(value.integer));
      }
      if (value.kind == ValueKind::floating) {
        return make_text(std::to_string(static_cast<std::int64_t>(value.floating)));
      }
      if (value.kind == ValueKind::text) {
        return make_text(value.text);
      }
    }
    switch (value.kind) {
      case ValueKind::integer:
        return make_text(std::to_string(value.integer));
      case ValueKind::floating: {
        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "%g", value.floating);
        return make_text(buffer);
      }
      case ValueKind::text:
        return make_text(value.text);
      case ValueKind::object:
        return make_text(value.object.tag);
      case ValueKind::event:
        return make_text(value.event.kind);
      case ValueKind::array:
        break;
    }
    return make_text("");
  }
  if (routine == kGetPlaceableAction) {
    const Value target = argument(0);
    const ObjectState* state = object_state(target);
    auto variable = [&](const char* name) -> std::string {
      if (state != nullptr && !state->variables.empty()) {
        const auto entry = state->variables.find(name);
        if (entry != state->variables.end()) {
          return entry->second;
        }
      }
      if (target.kind == ValueKind::object && target.object.tag == self_ref_.tag) {
        const auto entry = variables_.find(name);
        if (entry != variables_.end()) {
          return entry->second.as_text();
        }
      }
      return {};
    };
    const std::string area = variable("PLC_AT_DEST_AREA_TAG");
    const std::string waypoint = variable("PLC_AT_DEST_TAG");
    if (!is_none_text(area) && !is_none_text(waypoint)) {
      return make_int(15);  // PLACEABLE_ACTION_AREA_TRANSITION
    }
    return make_int(0);
  }
  if (routine == kGetPartyPlotFlag) {
    const Value plot = argument(1);
    const std::string guid = plot.kind == ValueKind::text ? plot.text : std::string();
    return make_int(state_.plot_flag(guid, static_cast<std::int32_t>(as_int(argument(2)))) ? 1 : 0);
  }
  if (routine == kSetPartyPlotFlag) {
    const Value plot = argument(1);
    const std::string guid = plot.kind == ValueKind::text ? plot.text : std::string();
    if (!guid.empty()) {
      // SetPartyPlotFlag(oParty, strPlot, nFlag, nValue, nCallScript=false):
      // the default suppresses the plot script, which keeps mutually
      // notifying dog-party flags from recursing.
      const bool call_script = arguments.size() > 4 && as_int(argument(4)) != 0;
      (void)state_.set_plot_flag(guid, static_cast<std::int32_t>(as_int(argument(2))),
                                 as_int(argument(3)) != 0, call_script);
    }
    return make_int(0);
  }
  if (routine == kIsImmortal || routine == kIsPlot || routine == kGetPackageAi) {
    return make_int(0);
  }
  if (routine == kHasAbility || routine == kAddAbility || routine == kRemoveAbility) {
    const Value target = argument(0);
    const ObjectState* target_state = object_state(target);
    const std::string tag = target_state != nullptr
                                ? target_state->tag
                                : (target.kind == ValueKind::object ? target.object.tag
                                                                    : std::string());
    const bool is_hero = !tag.empty() && tag == state_.hero_tag;
    const auto ability = static_cast<std::int32_t>(as_int(argument(1)));
    if (routine == kHasAbility) {
      return make_int(is_hero && state_.hero_abilities.count(ability) != 0 ? 1 : 0);
    }
    if (is_hero && ability > 0) {
      if (routine == kAddAbility) {
        state_.hero_abilities.insert(ability);
      } else {
        state_.hero_abilities.erase(ability);
      }
    }
    return make_int(0);
  }
  if (routine == kGetCreatureRank) {
    return make_int(0);
  }
  if (routine == kGetCreatureBodyBag) {
    return make_object(ObjectRef{});
  }
  if (routine == kSpawnBodyBag || routine == kSetBodybagDecayDelay ||
      routine == kClearThreatTable) {
    return make_int(0);
  }
  if (routine == kLogStoryEvent) {
    const auto event_id = static_cast<std::int64_t>(as_int(argument(0)));
    std::printf("script: LogStoryEvent %lld\n", static_cast<long long>(event_id));
    return make_int(0);
  }
  if (routine == kPlaySoundSet) {
    DispatchedEvent event;
    event.event_id = 0;
    const Value object = argument(0);
    event.object_tag =
        object.kind == ValueKind::object ? object.object.tag : std::string();
    event.param1 = static_cast<std::int32_t>(as_int(argument(1)));
    event.event_type = "sound_set";
    result_.dispatched.push_back(std::move(event));
    return make_int(0);
  }
  if (routine == kGetPlotEntryName || routine == kGetPlotResRef || routine == kGetPlotFlagName ||
      routine == kGetPlotRewardId || routine == kGetPlotGuid) {
    const Value key = argument(0);
    const std::string text_key = key.kind == ValueKind::text ? key.text : std::string();
    const PlotDefinition* entry = nullptr;
    if (state_.plots) {
      entry = routine == kGetPlotGuid ? state_.plots->table().find_resref(text_key)
                                      : state_.plots->table().find_guid(text_key);
    }
    if (routine == kGetPlotEntryName) {
      return make_int(entry != nullptr ? static_cast<std::int64_t>(entry->name_strref) : 0);
    }
    if (routine == kGetPlotGuid) {
      return make_text(entry != nullptr ? entry->guid : std::string());
    }
    if (routine == kGetPlotResRef) {
      return make_text(entry != nullptr ? entry->resref : std::string());
    }
    const PlotFlagDefinition* declared = nullptr;
    if (entry != nullptr) {
      declared = entry->flag(static_cast<std::int32_t>(as_int(argument(1))));
    }
    if (routine == kGetPlotFlagName) {
      return make_text(declared != nullptr ? declared->name : std::string());
    }
    return make_int(declared != nullptr ? declared->reward_id : 0);
  }
  if (routine == kSetEventInteger) {
    Value value = arguments.empty() ? make_event(GameEvent{}) : arguments[0];
    if (value.kind == ValueKind::event) {
      const auto index = arguments.size() > 1
                             ? static_cast<std::int32_t>(as_int(arguments[1]))
                             : 0;
      value.event.integers[index] =
          arguments.size() > 2 ? static_cast<std::int32_t>(as_int(arguments[2])) : 0;
    }
    return value;
  }
  if (routine == kGetLocalObject) {
    return make_object(ObjectRef{});
  }
  if (routine == kGetCanDiePermanently) {
    return make_int(1);
  }
  if (routine == kSetLocalObject || routine == kClearPerceptionList) {
    return make_int(0);
  }
  if (routine == kSetEventString) {
    Value value = arguments.empty() ? make_event(GameEvent{}) : arguments[0];
    if (value.kind == ValueKind::event) {
      const auto index = arguments.size() > 1
                             ? static_cast<std::int32_t>(as_int(arguments[1]))
                             : 0;
      value.event.strings[index] =
          arguments.size() > 2 && arguments[2].kind == ValueKind::text
              ? arguments[2].text
              : std::string();
    }
    return value;
  }
  if (routine == kReadIniEntry) {
    // DragonAge.ini is a user-settings file outside the read-only install; keys read
    // empty when the file is absent, which is the fresh-install default.
    return make_text("");
  }
  if (routine == kStringLeft || routine == kStringRight) {
    const Value source = argument(0);
    const std::string text = source.kind == ValueKind::text ? source.text : std::string();
    const auto count = static_cast<std::int64_t>(as_int(argument(1)));
    if (count <= 0) {
      return make_text("");
    }
    const auto n = static_cast<std::size_t>(count);
    return make_text(routine == kStringLeft ? text.substr(0, n)
                                            : text.substr(text.size() > n ? text.size() - n : 0));
  }
  if (routine == kSetPlaceableState) {
    PlaceableStateRequest request;
    if (arguments.size() > 0 && arguments[0].kind == ValueKind::object) {
      request.placeable = arguments[0].object;
    }
    request.state = static_cast<std::int32_t>(as_int(argument(1)));
    result_.placeable_states.push_back(std::move(request));
    return make_int(0);
  }
  if (routine == kSetPlaceableActionResult) {
    PlaceableActionResultRequest request;
    if (arguments.size() > 0 && arguments[0].kind == ValueKind::object) {
      request.placeable = arguments[0].object;
    }
    request.action_id = static_cast<std::int32_t>(as_int(argument(1)));
    request.update_state = as_int(argument(2)) != 0;
    request.variation = as_int(argument(3)) != 0;
    result_.placeable_action_results.push_back(std::move(request));
    return make_int(0);
  }
  if (routine == kDestroyObject) {
    DestroyObjectRequest request;
    if (arguments.size() > 0 && arguments[0].kind == ValueKind::object) {
      request.object = arguments[0].object;
    }
    if (!request.object.tag.empty()) {
      const std::string tag = request.object.tag;
      const auto entry = objects_.find(tag);
      if (entry != objects_.end()) {
        entry->second.active = false;
      }
      for (auto& object : object_list_) {
        if (object.tag == tag) {
          object.active = false;
          break;
        }
      }
      result_.destroy_objects.push_back(std::move(request));
    }
    return make_int(0);
  }
  if (routine == kSetName) {
    SetNameRequest request;
    if (arguments.size() > 0 && arguments[0].kind == ValueKind::object) {
      request.object = arguments[0].object;
    }
    if (arguments.size() > 1 && arguments[1].kind == ValueKind::text) {
      request.name = arguments[1].text;
    }
    result_.set_names.push_back(std::move(request));
    return make_int(0);
  }
  if (routine == kSetObjectActive) {
    const Value target = argument(0);
    const auto active = static_cast<std::int32_t>(as_int(argument(1)));
    if (target.kind == ValueKind::object && !target.object.tag.empty()) {
      const std::string& tag = target.object.tag;
      const auto entry = objects_.find(tag);
      if (entry != objects_.end()) {
        entry->second.active = active != 0;
      }
      for (auto& object : object_list_) {
        if (object.tag == tag) {
          object.active = active != 0;
          break;
        }
      }
      ObjectActiveRequest request;
      request.object = target.object;
      request.active = active;
      request.animation = static_cast<std::int32_t>(as_int(argument(2)));
      request.vfx = static_cast<std::int32_t>(as_int(argument(3)));
      result_.object_active_requests.push_back(std::move(request));
    }
    return make_int(0);
  }
  if (routine == kSignalEvent) {
    SignalEventRequest request;
    if (arguments.size() > 0 && arguments[0].kind == ValueKind::object) {
      request.object = arguments[0].object;
    }
    if (arguments.size() > 1 && arguments[1].kind == ValueKind::event) {
      request.event = arguments[1].event;
    }
    request.process_immediate = static_cast<std::int32_t>(as_int(argument(2)));
    result_.signals.push_back(std::move(request));
    return make_int(0);
  }
  if (routine == kGetEffects) {
    return make_array({});
  }
  if (routine == kRemoveEffectsByParameters || routine == kRemoveAllEffects ||
      routine == kRemoveEffect || routine == kTakeScreenshot ||
      routine == kUnlockAchievementByID || routine == kSetCreatureGoreLevel ||
      routine == kSetPlotGiver) {
    return make_int(0);
  }
  if (routine == kGetHasAchievementByID) {
    return make_int(0);
  }
  if (routine == kShowPopup) {
    PopupRequest request;
    request.message_strref = static_cast<std::int32_t>(as_int(argument(0)));
    request.popup_type = static_cast<std::int32_t>(as_int(argument(1)));
    if (arguments.size() > 2 && arguments[2].kind == ValueKind::object) {
      request.owner = arguments[2].object;
    }
    request.show_input_field = static_cast<std::int32_t>(as_int(argument(3)));
    request.default_input_strref = static_cast<std::int32_t>(as_int(argument(4)));
    result_.popups.push_back(std::move(request));
    return make_int(0);
  }
  if (routine == kLoadCutscene) {
    CutRequest request;
    for (const auto& item : arguments) {
      if (request.cutscene.empty() && item.kind == ValueKind::text && !item.text.empty()) {
        request.cutscene = item.text;
      }
    }
    if (arguments.size() > 1 && arguments[1].kind == ValueKind::object) {
      request.player = arguments[1].object.tag;
    }
    if (arguments.size() > 2) {
      request.immediate = static_cast<std::int32_t>(as_int(arguments[2]));
    }
    if (!request.cutscene.empty()) {
      result_.cut_requests.push_back(std::move(request));
    }
    return make_int(0);
  }
  if (routine == kSetStoryPlot) {
    const Value plot = argument(0);
    const std::string guid = plot.kind == ValueKind::text ? plot.text : std::string();
    if (!guid.empty() && state_.plots) {
      (void)state_.plots->set_story_plot(guid);
    }
    return make_int(0);
  }
  if (routine == kPreloadCharGen || routine == kSetWorldMapPrimary ||
      routine == kSetPlaceableHealth || routine == kPrintResource || routine == kDestroyObject) {
    return make_int(0);
  }
  if (routine == kGetItemInEquipSlot || routine == kGetItemPossessedBy) {
    return make_object(ObjectRef{});
  }
  if (routine == kEquipItem || routine == kGetEffectInteger || routine == kGetMaxHealth) {
    return make_int(0);
  }
  if (routine == kUtGetNearestObjectByTag) {
    const Value tag_value = arguments.size() > 1 ? arguments[1] : Value{};
    const std::string tag = tag_value.kind == ValueKind::text ? tag_value.text : std::string();
    const int include_self = arguments.size() > 2 ? static_cast<int>(as_int(arguments[2])) : 0;
    const std::string source_tag = !arguments.empty() && arguments[0].kind == ValueKind::object
                                       ? arguments[0].object.tag
                                       : std::string();
    std::array<double, 3> origin{0.0, 0.0, 0.0};
    if (!source_tag.empty()) {
      const auto source = objects_.find(source_tag);
      if (source != objects_.end()) {
        origin = source->second.position;
      }
    }
    const std::string wanted = lower_ascii(tag);
    const ObjectState* best = nullptr;
    double best_distance = 0.0;
    for (const auto& object : object_list_) {
      if (object.tag.empty() || lower_ascii(object.tag) != wanted) {
        continue;
      }
      if (include_self == 0 && !source_tag.empty() && object.tag == source_tag) {
        continue;
      }
      const double dx = object.position[0] - origin[0];
      const double dy = object.position[1] - origin[1];
      const double dz = object.position[2] - origin[2];
      const double distance = dx * dx + dy * dy + dz * dz;
      if (best == nullptr || distance < best_distance) {
        best = &object;
        best_distance = distance;
      }
    }
    if (best == nullptr) {
      return make_object(ObjectRef{});
    }
    return make_object(ObjectRef{best->tag, best->kind});
  }
  if (routine == kGetNearestObjects || routine == kGetNearestObjectsByGroup ||
      routine == kGetNearestObjectsByHostility || routine == kGetNearestObjectsByTag) {
    return nearest_objects(routine, arguments);
  }
  if (routine == kGetPartyList || routine == kGetPartyPoolList) {
    std::vector<Value> items;
    if (!state_.hero_tag.empty()) {
      items.push_back(make_object(ObjectRef{state_.hero_tag, "creature"}));
    }
    for (const auto& follower : state_.followers) {
      if (!follower.empty() && follower != state_.hero_tag) {
        items.push_back(make_object(ObjectRef{follower, "creature"}));
      }
    }
    return make_array(std::move(items));
  }
  auto command_for = [&](const Value& value) -> ScriptCommand* {
    if (value.kind != ValueKind::integer) {
      return nullptr;
    }
    const auto found = command_table_.find(value.integer);
    return found == command_table_.end() ? nullptr : &found->second;
  };
  auto store_command = [&](ScriptCommand command) -> Value {
    const std::int64_t id = next_command_id_++;
    command_table_.emplace(id, std::move(command));
    return make_int(id);
  };
  if (routine == kCommandJumpToObject) {
    ScriptCommand command;
    command.type = 9;  // COMMAND_TYPE_JUMP_TO_OBJECT
    if (arguments.size() > 0 && arguments[0].kind == ValueKind::object) {
      command.objects[0] = arguments[0].object;
    }
    return store_command(std::move(command));
  }
  if (routine == kCommandMoveToLocation) {
    ScriptCommand command;
    command.type = 20;  // COMMAND_TYPE_MOVE_TO_LOCATION
    command.integers[0] = as_int(argument(1));
    command.integers[1] = as_int(argument(2));
    return store_command(std::move(command));
  }
  if (routine == kCommandMoveToObject) {
    ScriptCommand command;
    command.type = 21;  // COMMAND_TYPE_MOVE_TO_OBJECT
    if (arguments.size() > 0 && arguments[0].kind == ValueKind::object) {
      command.objects[0] = arguments[0].object;
    }
    command.integers[0] = as_int(argument(1));
    command.floats[0] = as_double(argument(2));
    command.integers[1] = as_int(argument(3));
    command.floats[1] = as_double(argument(4));
    return store_command(std::move(command));
  }
  if (routine == kCommandPlayAnimation) {
    ScriptCommand command;
    command.type = 14;  // COMMAND_TYPE_PLAY_ANIMATION
    command.integers[0] = as_int(argument(0));
    command.integers[1] = as_int(argument(1));
    command.integers[2] = as_int(argument(2));
    command.integers[3] = as_int(argument(3));
    return store_command(std::move(command));
  }
  if (routine == kCommandWait) {
    ScriptCommand command;
    command.type = 13;  // COMMAND_TYPE_WAIT
    command.floats[0] = as_double(argument(0));
    return store_command(std::move(command));
  }
  if (routine == kSetCommandFloat) {
    const Value command_value = argument(0);
    ScriptCommand* command = command_for(command_value);
    if (command != nullptr) {
      const auto index = static_cast<std::int32_t>(as_int(argument(2)));
      command->floats[index] = as_double(argument(1));
    }
    return command_value;
  }
  if (routine == kSetCommandInt) {
    const Value command_value = argument(0);
    ScriptCommand* command = command_for(command_value);
    if (command != nullptr) {
      const auto index = static_cast<std::int32_t>(as_int(argument(2)));
      command->integers[index] = as_int(argument(1));
    }
    return command_value;
  }
  if (routine == kSetCommandObject) {
    const Value command_value = argument(0);
    ScriptCommand* command = command_for(command_value);
    if (command != nullptr && arguments.size() > 1 && arguments[1].kind == ValueKind::object) {
      const auto index = static_cast<std::int32_t>(as_int(argument(2)));
      command->objects[index] = arguments[1].object;
    }
    return command_value;
  }
  if (routine == kGetCommandType) {
    ScriptCommand* command = command_for(argument(0));
    return make_int(command != nullptr ? command->type : 0);
  }
  if (routine == kGetCommandInt) {
    ScriptCommand* command = command_for(argument(0));
    if (command == nullptr) {
      return make_int(0);
    }
    const auto found = command->integers.find(static_cast<std::int32_t>(as_int(argument(1))));
    return make_int(found != command->integers.end() ? found->second : 0);
  }
  if (routine == kGetCommandFloat) {
    ScriptCommand* command = command_for(argument(0));
    Value value;
    value.kind = ValueKind::floating;
    if (command != nullptr) {
      const auto found = command->floats.find(static_cast<std::int32_t>(as_int(argument(1))));
      if (found != command->floats.end()) {
        value.floating = found->second;
      }
    }
    return value;
  }
  if (routine == kGetCommandObject) {
    ScriptCommand* command = command_for(argument(0));
    if (command != nullptr) {
      const auto found = command->objects.find(static_cast<std::int32_t>(as_int(argument(1))));
      if (found != command->objects.end()) {
        return make_object(found->second);
      }
    }
    return make_object(ObjectRef{});
  }
  if (routine == kAddCommand) {
    CommandAddRequest request;
    if (arguments.size() > 0 && arguments[0].kind == ValueKind::object) {
      request.object = arguments[0].object;
    }
    if (ScriptCommand* command = command_for(argument(1))) {
      request.command = *command;
    }
    request.add_to_front = static_cast<std::int32_t>(as_int(argument(2)));
    request.is_static = static_cast<std::int32_t>(as_int(argument(3)));
    request.override_behavior = static_cast<std::int32_t>(as_int(argument(4)));
    result_.command_requests.push_back(std::move(request));
    return make_int(1);
  }
  if (routine == kClearAllCommands) {
    CommandClearRequest request;
    if (arguments.size() > 0 && arguments[0].kind == ValueKind::object) {
      request.object = arguments[0].object;
    }
    request.hard_clear = static_cast<std::int32_t>(as_int(argument(1)));
    result_.command_clear_requests.push_back(std::move(request));
    return make_int(1);
  }
  if (routine == kBeginConversation) {
    auto tag_of = [&arguments](std::size_t index) -> std::string {
      if (index >= arguments.size() || arguments[index].kind != ValueKind::object) {
        return {};
      }
      return arguments[index].object.tag;
    };
    ConversationRequest request;
    request.initiator = tag_of(0);
    request.target = tag_of(1);
    if (arguments.size() > 2 && arguments[2].kind == ValueKind::text) {
      request.dialog = arguments[2].text;
    }
    result_.conversations.push_back(std::move(request));
    return make_int(1);
  }
  if (routine == kCommandStartConversation) {
    DispatchedEvent event;
    const std::string target = !arguments.empty() && arguments[0].kind == ValueKind::object
                                   ? arguments[0].object.tag
                                   : std::string();
    const std::string dialog = arguments.size() > 1 && arguments[1].kind == ValueKind::text
                                   ? arguments[1].text
                                   : std::string();
    event.event_type = "command_start_conversation";
    event.target_tag = target;
    event.string1 = dialog;
    result_.dispatched.push_back(std::move(event));
    return make_int(0);
  }
  if (routine == kDialogIsAmbient) {
    return make_int(state_.conversation_ambient ? 1 : 0);
  }
  if (routine == kGetPCSpeaker) {
    if (state_.hero_tag.empty()) {
      return make_object(ObjectRef{});
    }
    return make_object(ObjectRef{state_.hero_tag, "creature"});
  }
  if (routine == kGetConversationEntryParameter) {
    return make_int(state_.conversation_parameter);
  }
  if (routine == kHasConversation) {
    const ObjectState* state = object_state(argument(0));
    return make_int(state != nullptr && !state->conversation.empty() ? 1 : 0);
  }
  if (routine == kClearAmbientDialogs) {
    DispatchedEvent event;
    const std::string target = !arguments.empty() && arguments[0].kind == ValueKind::object
                                   ? arguments[0].object.tag
                                   : std::string();
    event.event_type = "clear_ambient_dialogs";
    event.object_tag = target;
    event.param1 = target.empty() ? 1 : 0;
    event.param2 = 1;
    result_.dispatched.push_back(std::move(event));
    return make_int(1);
  }
  if (routine == kRandomFloat) {
    random_state_ = (random_state_ * 1103515245ULL + 12345ULL) & 0x7FFFFFFFULL;
    Value value;
    value.kind = ValueKind::floating;
    value.floating = static_cast<double>(random_state_) / 2147483647.0;
    return value;
  }
  if (routine == kGetFollowerState) {
    const Value target = argument(0);
    const std::string tag = target.kind == ValueKind::object ? target.object.tag : std::string();
    return make_int(
        !tag.empty() && (tag == state_.hero_tag || state_.followers.count(tag) != 0) ? 1 : 0);
  }
  if (routine == kSetFollowerState) {
    const Value target = argument(0);
    const std::string tag = target.kind == ValueKind::object ? target.object.tag : std::string();
    const std::int64_t state_value = as_int(argument(1));
    if (!tag.empty()) {
      if (state_value == 1 || state_value == 7) {  // ACTIVE / LOCKEDACTIVE
        state_.followers.insert(tag);
        ensure_default_follower_approval(state_, tag);
      } else {
        state_.followers.erase(tag);
      }
    }
    return make_int(0);
  }
  if (routine == kGetFollowerApproval) {
    const Value target = argument(0);
    const std::string tag = target.kind == ValueKind::object ? target.object.tag : std::string();
    const auto found = state_.follower_approval.find(tag);
    return make_int(found == state_.follower_approval.end() ? 0 : found->second);
  }
  if (routine == kGetFollowerSubState || routine == kIsFollowerLocked ||
      routine == kGetAutoLevelUp) {
    return make_int(0);
  }
  if (routine == kGetFollowPartyLeader) {
    return make_int(1);
  }
  if (routine == kGetGroupId) {
    const ObjectState* state = object_state(argument(0));
    return make_int(state != nullptr ? state->group_id : -1);
  }
  if (routine == kSetGroupId) {
    const std::int32_t group = static_cast<std::int32_t>(as_int(argument(1)));
    set_object_field(argument(0), "group_id", group);
    return make_int(0);
  }
  if (routine == kGetGroupHostility) {
    const auto group_a = static_cast<std::int32_t>(as_int(argument(0)));
    const auto group_b = static_cast<std::int32_t>(as_int(argument(1)));
    return make_int(state_.group_hostile(group_a, group_b) ? 1 : 0);
  }
  if (routine == kSetGroupHostility) {
    const auto group_a = static_cast<std::int32_t>(as_int(argument(0)));
    const auto group_b = static_cast<std::int32_t>(as_int(argument(1)));
    const bool hostile = as_int(argument(2)) != 0;
    (void)state_.set_group_hostility(group_a, group_b, hostile);
    return make_int(0);
  }
  if (routine == kIsObjectHostile) {
    const ObjectState* source = object_state(argument(0));
    const ObjectState* target = object_state(argument(1));
    return make_int(
        source != nullptr && target != nullptr && hostile_objects(*source, *target) ? 1 : 0);
  }
  if (routine == kIsPerceiving) {
    const ObjectState* source = object_state(argument(0));
    const ObjectState* target = object_state(argument(1));
    if (source == nullptr || target == nullptr || source->kind != "creature") {
      return make_int(0);
    }
    return make_int(source->perceived.count(target->tag) != 0 ? 1 : 0);
  }
  if (routine == kIsPerceivingHostiles) {
    const ObjectState* target = object_state(argument(0));
    return make_int(perceives_hostiles(target) ? 1 : 0);
  }
  if (routine == kIsPartyPerceivingHostiles) {
    if (!state_.hero_tag.empty() && perceives_hostiles(object_state_by_tag(state_.hero_tag))) {
      return make_int(1);
    }
    for (const auto& follower : state_.followers) {
      if (!follower.empty() && perceives_hostiles(object_state_by_tag(follower))) {
        return make_int(1);
      }
    }
    return make_int(0);
  }
  if (routine == kIsDead) {
    const ObjectState* state = object_state(argument(0));
    return make_int(state != nullptr && !state->alive ? 1 : 0);
  }
  if (routine == kSetEventScript || routine == kEndHeartbeat || routine == kSetCreatureRank ||
      routine == kEngineSetImmortal || routine == kSetPlot || routine == kInitHeartbeat ||
      routine == kEngineApplyEffectOnObject || routine == kAddCreatureMoney ||
      routine == kGetEffectType || routine == kGetBaseItemType) {
    return make_int(0);
  }
  if (routine == kCreateItemOnObject) {
    return make_object(ObjectRef{});
  }
  if (routine == kGetM2daResource) {
    return make_text("");
  }
  if (routine == kAdjustFollowerApproval) {
    const Value target = argument(0);
    const std::string tag = target.kind == ValueKind::object ? target.object.tag : std::string();
    const std::int64_t delta = as_int(argument(1));
    const auto found = state_.follower_approval.find(tag);
    if (found != state_.follower_approval.end()) {
      const std::int64_t adjusted = std::clamp<std::int64_t>(
          static_cast<std::int64_t>(found->second) + delta, -100, 100);
      found->second = static_cast<std::int32_t>(adjusted);
    }
    return make_int(0);
  }
  if (routine == kSetFollowerApprovalEnabled) {
    const Value target = argument(0);
    const std::string tag = target.kind == ValueKind::object ? target.object.tag : std::string();
    if (!tag.empty()) {
      if (as_int(argument(1)) != 0) {
        if (state_.follower_approval.find(tag) == state_.follower_approval.end()) {
          state_.follower_approval.emplace(tag, 0);
        }
      } else {
        state_.follower_approval.erase(tag);
        state_.follower_approval_description.erase(tag);
      }
    }
    return make_int(0);
  }
  if (routine == kSetFollowerApprovalDescription) {
    const Value target = argument(0);
    const std::string tag = target.kind == ValueKind::object ? target.object.tag : std::string();
    if (state_.follower_approval.find(tag) != state_.follower_approval.end()) {
      const auto strref = static_cast<std::uint32_t>(as_int(argument(1)));
      if (const auto existing = state_.follower_approval_description.find(tag);
          existing == state_.follower_approval_description.end() ||
          existing->second != strref) {
        state_.follower_approval_description_text.erase(tag);
      }
      state_.follower_approval_description[tag] = strref;
    }
    return make_int(0);
  }
  if (routine == kSetFollowerSubState || routine == kSetFollowerLocked ||
      routine == kSetFollowPartyLeader || routine == kSetAutoLevelUp) {
    return make_int(0);
  }
  if (routine == kFabs) {
    Value value;
    value.kind = ValueKind::floating;
    value.floating = std::fabs(as_double(argument(0)));
    return value;
  }
  if (routine == kAbs) {
    return make_int(std::llabs(as_int(argument(0))));
  }
  if (routine == kSetEffectInteger || routine == kSetEffectCreator) {
    return !arguments.empty() ? arguments[0] : make_int(0);
  }
  if (routine == kResourceToString) {
    const Value value = argument(0);
    return make_text(value.kind == ValueKind::text ? value.text : std::string());
  }
  if (routine == kGetTeam) {
    if (arguments.empty() ||
        !(arguments[0].kind == ValueKind::integer || arguments[0].kind == ValueKind::floating)) {
      return make_array({});
    }
    const auto team = static_cast<std::int32_t>(as_int(arguments[0]));
    if (team == -1) {
      return make_array({});
    }
    std::int32_t team_type = 6;  // OBJECT_TYPE_CREATURE ordinal
    if (arguments.size() > 1 &&
        (arguments[1].kind == ValueKind::integer || arguments[1].kind == ValueKind::floating)) {
      const auto mask = as_int(arguments[1]);
      if (mask <= 0) {
        return make_array({});
      }
      std::int32_t bits = 0;
      for (auto value = static_cast<std::uint64_t>(mask); value != 0; value >>= 1) {
        ++bits;
      }
      team_type = bits > 0 ? bits : 1;  // floor(log2(mask)) + 1
    }
    if (team_type < 1 || team_type > 31) {
      return make_array({});
    }
    const auto wanted_type = static_cast<std::uint32_t>(1u << (team_type - 1));
    std::vector<Value> items;
    for (const auto& object : object_list_) {
      if (object.team_id == team && object.type_id() == wanted_type) {
        items.push_back(make_object(ObjectRef{object.tag, object.kind}));
      }
    }
    return make_array(std::move(items));
  }
  if (routine == kGetTeamId) {
    const ObjectState* state = object_state(argument(0));
    return make_int(state != nullptr ? state->team_id : -1);
  }
  if (routine == kSetTeamId) {
    const auto team = static_cast<std::int32_t>(as_int(argument(1)));
    set_object_field(argument(0), "team_id", team);
    return make_int(0);
  }
  if (routine == kEffect || routine == kGetLowResTimer || routine == kHasDeathEffect) {
    return make_int(0);
  }
  if (routine == kGetCommandType || routine == kGetCombatState || routine == kGetCommandQueueSize ||
      routine == kGetCommandByIndex || routine == kGetCurrentCommand || routine == kGetLocation ||
      routine == kCommandWait || routine == kCommandMoveToLocation || routine == kDoAutoSave ||
      routine == kClearAllCommands || routine == kRevealCurrentMap ||
      routine == kSetObjectInteractive || routine == kWarning || routine == kSetCommandFloat ||
      routine == kAddCommand || routine == kSetAiLevel ||
      routine == kSetCreatureGoreLevel || routine == kSetPlaceableState ||
      routine == kCommandMoveToObject || routine == kSetPlotGiver) {
    return make_int(0);
  }
  if (routine == kGetGameDifficulty) {
    return make_int(state_.game_difficulty);
  }
  if (routine == kGetArraySize) {
    const Value value = argument(0);
    const std::size_t size =
        value.kind == ValueKind::array && value.array != nullptr ? value.array->size() : 0;
    return make_int(static_cast<std::int64_t>(size));
  }
  if (routine == kGetM2daRows || routine == kGetM2daRowIdFromRowIndex || routine == kGetM2daInt ||
      routine == kGetGameMode || routine == kGetAppearanceType || routine == kGetStealthEnabled ||
      routine == kGetDebugHelpersEnabled || routine == kIsControlled) {
    if (routine == kIsControlled) {
      const ObjectState* state = object_state(argument(0));
      const std::string tag =
          state != nullptr
              ? state->tag
              : (argument(0).kind == ValueKind::object ? argument(0).object.tag : std::string());
      return make_int(!state_.hero_tag.empty() && tag == state_.hero_tag ? 1 : 0);
    }
    return make_int(0);
  }
  if (routine == kGetM2daString || routine == kGetStringByStringId) {
    return make_text("");
  }
  if (routine == kGetM2daFloat) {
    Value value;
    value.kind = ValueKind::floating;
    value.floating = 0.0;
    return value;
  }
  if (routine == kGetCreatureProperty) {
    const Value target = argument(0);
    const ObjectState* target_state = object_state(target);
    const std::string tag = target_state != nullptr
                                ? target_state->tag
                                : (target.kind == ValueKind::object ? target.object.tag
                                                                    : std::string());
    const bool is_hero = !tag.empty() && tag == state_.hero_tag;
    const auto property_id = static_cast<std::int32_t>(as_int(argument(1)));
    Value value;
    value.kind = ValueKind::floating;
    value.floating = 0.0;
    if (is_hero) {
      if (const auto found = state_.hero_properties.find(property_id);
          found != state_.hero_properties.end()) {
        value.floating = found->second;
      }
    }
    return value;
  }
  if (routine == kSetCreatureProperty) {
    const Value target = argument(0);
    const ObjectState* target_state = object_state(target);
    const std::string tag = target_state != nullptr
                                ? target_state->tag
                                : (target.kind == ValueKind::object ? target.object.tag
                                                                    : std::string());
    const auto property_id = static_cast<std::int32_t>(as_int(argument(1)));
    const double new_value = as_double(argument(2));
    if (!tag.empty() && tag == state_.hero_tag && property_id > 0) {
      state_.hero_properties[property_id] = new_value;
    }
    return make_int(0);
  }
  if (routine == kRandom) {
    // Fixed-seed LCG, identical in both VMs so repeatability is testable; the engine's
    // own generator is not reproduced.
    const auto limit = static_cast<std::int64_t>(as_int(argument(0)));
    random_state_ = (random_state_ * 1103515245ULL + 12345ULL) & 0x7FFFFFFFULL;
    return make_int(
        limit > 0 ? static_cast<std::int64_t>(random_state_ % static_cast<std::uint64_t>(limit))
                  : 0);
  }
  if (routine == kEvent) {
    GameEvent event;
    event.kind = "script";
    event.type_id = static_cast<std::int32_t>(as_int(argument(0)));
    return make_event(std::move(event));
  }
  if (routine == kLogTrace || routine == kSetLoadHint || routine == kSetPlaceableActionResult ||
      routine == kSetWorldMapLocationStatus || routine == kSignalEvent ||
      routine == kSetObjectActive || routine == kApplyEffectVisualEffect ||
      routine == kDisplayStatusMessage || routine == kDisplayFloatyMessage ||
      routine == kDisplayPortraitMessage || routine == kSetTrainingMode) {
    // Acknowledged, not simulated: these have no runtime counterpart yet, and their
    // declared-void result is never pushed.
    return make_int(0);
  }
  throw UnimplementedRoutine(routine, " at offset " + std::to_string(pc_));
}

ExecutionResult Machine::run(std::span<const std::byte> data) {
  pc_ = kNcsHeaderSize;
  std::size_t steps = 0;
  while (steps < max_instructions_) {
    const auto entry = instructions_.find(pc_);
    if (entry == instructions_.end()) {
      result_.halted = "no instruction at " + std::to_string(pc_);
      result_.stopped_at = pc_;
      return result_;
    }
    const NcsInstruction& instruction = *entry->second;
    ++steps;
    result_.instructions = steps;
    result_.stopped_at = pc_;
    const std::size_t start = pc_;
    const auto opcode = instruction.opcode;

    if (opcode == kOpCpdownsp) {
      const auto offset_bytes = read_i32(data, start + 2);
      const auto size_bytes = read_i16(data, start + 6);
      const std::int64_t words = size_bytes / 4;
      const std::int64_t source = sp_ - words;
      const std::int64_t destination = sp_ + offset_bytes / 4;
      for (std::int64_t index = 0; index < words; ++index) {
        if (destination + index < 0 || destination + index >= sp_) {
          throw ScriptVmError("cpdownsp at " + std::to_string(start) + ": destination slot " +
                              std::to_string(destination + index) + " is outside the live stack");
        }
        stack_[static_cast<std::size_t>(destination + index)] =
            stack_[static_cast<std::size_t>(source + index)];
      }
    } else if (opcode == kOpCptopsp) {
      const auto offset_bytes = read_i32(data, start + 2);
      const auto size_bytes = read_i16(data, start + 6);
      const std::int64_t words = size_bytes / 4;
      const std::int64_t base = sp_ + offset_bytes / 4;
      for (std::int64_t index = 0; index < words; ++index) {
        if (base + index < 0 || base + index >= static_cast<std::int64_t>(stack_.size())) {
          throw ScriptVmError("cptopsp at " + std::to_string(start) + ": source slot " +
                              std::to_string(base + index) + " is outside the stack");
        }
        push(stack_[static_cast<std::size_t>(base + index)]);
      }
      // Arrays are not modelled. Shipped scripts that read index 0 of the
      // GetNearestObjectsByTag match list are answered from the first matching object on the
      // array's stack slot; all other indices read as 0.
    } else if (opcode == kOpReadarray) {
      const auto offset_bytes = read_i32(data, start + 2);
      // The operand is relative to SP with the index still on the stack.
      const std::int64_t base_sp = sp_;
      const Value index_value = pop();
      const auto index =
          (index_value.kind == ValueKind::integer || index_value.kind == ValueKind::floating)
              ? as_int(index_value)
              : 0;
      const std::int64_t slot = base_sp + offset_bytes / 4;
      if (slot >= 0 && slot < sp_) {
        const Value& stored = stack_[static_cast<std::size_t>(slot)];
        if (stored.kind == ValueKind::array && stored.array != nullptr) {
          if (index >= 0 && static_cast<std::size_t>(index) < stored.array->size()) {
            push((*stored.array)[static_cast<std::size_t>(index)]);
          } else {
            push(make_int(0));
          }
        } else if (index == 0) {
          push(stored);
        } else {
          push(make_int(0));
        }
      } else {
        push(make_int(0));
      }
    } else if (opcode == kOpWritearray) {
      const auto offset_bytes = read_i32(data, start + 2);
      const auto element_bytes = read_i16(data, start + 6);
      if (element_bytes != 4) {
        // Only 4-byte script values exist in this VM; other widths are unsupported.
      }
      const std::int64_t base_sp = sp_;
      const Value stored_value = pop();
      const Value index_value = pop();
      const auto index =
          (index_value.kind == ValueKind::integer || index_value.kind == ValueKind::floating)
              ? as_int(index_value)
              : -1;
      const std::int64_t slot = base_sp + offset_bytes / 4;
      if (slot >= 0 && slot < sp_) {
        Value& array_value = stack_[static_cast<std::size_t>(slot)];
        if (array_value.kind == ValueKind::array && array_value.array != nullptr && index >= 0 &&
            static_cast<std::size_t>(index) < array_value.array->size()) {
          (*array_value.array)[static_cast<std::size_t>(index)] = stored_value;
        }
      }
    } else if (opcode == kOpRsadd) {
      const auto kind = std::to_integer<std::uint8_t>(data[start + 1]);
      if (kind == kTypeFloat) {
        Value value;
        value.kind = ValueKind::floating;
        push(std::move(value));
      } else if (kind == kTypeString || kind == kTypeResource) {
        push(make_text(""));
      } else if (kind == kTypeObject) {
        push(make_object(ObjectRef{}));
      } else {
        push(make_int(0));
      }
    } else if (opcode == kOpConst) {
      constant(data, start);
    } else if (opcode == kOpAction) {
      const auto routine = read_u16(data, start + 2);
      const auto argc = std::to_integer<std::uint8_t>(data[start + 4]);
      const Value value = call_routine(routine, argc);
      if (!routine_is_void(routine)) {
        push(value);
      }
    } else if (opcode == kOpMovsp) {
      const auto delta = read_i32(data, start + 2) / 4;
      sp_ = std::max<std::int64_t>(0, sp_ + delta);
    } else if (opcode == kOpJmp) {
      pc_ = static_cast<std::size_t>(static_cast<std::int64_t>(start) + read_i32(data, start + 2));
      continue;
    } else if (opcode == kOpJz || opcode == kOpJnz) {
      const auto target =
          static_cast<std::size_t>(static_cast<std::int64_t>(start) + read_i32(data, start + 2));
      const Value value = pop();
      const bool jump = opcode == kOpJz ? !value.truthy() : value.truthy();
      if (jump) {
        pc_ = target;
        continue;
      }
    } else if (opcode == kOpJsr) {
      const auto target =
          static_cast<std::size_t>(static_cast<std::int64_t>(start) + read_i32(data, start + 2));
      returns_.push_back(pc_ + 6);
      pc_ = target;
      continue;
    } else if (opcode == kOpRetn) {
      if (!returns_.empty()) {
        pc_ = returns_.back();
        returns_.pop_back();
        continue;
      }
      result_.halted = "retn";
      result_.stopped_at = start;
      return result_;
    } else if (opcode == kOpEq || opcode == kOpNeq) {
      const Value right = pop();
      const Value left = pop();
      const bool equal = left.same_as(right);
      const bool value = opcode == kOpEq ? equal : !equal;
      Decision decision;
      decision.offset = start;
      decision.left = left;
      decision.op = opcode == kOpEq ? "==" : "!=";
      decision.right = right;
      decision.taken = value;
      result_.decisions.push_back(std::move(decision));
      push(make_int(value ? 1 : 0));
    } else if (opcode == kOpNot) {
      push(make_int(pop().truthy() ? 0 : 1));
    } else if (opcode == 0x2D || opcode == 0x2E) {
      // ``nop2`` / ``op2e``: zero extra operand bytes, nothing to interpret.
    } else if (opcode == kOpDestruct) {
      // Nothing to release: values are held by value.
    } else if (opcode >= 0x14 && opcode <= 0x19) {
      arithmetic(opcode);
    } else if (opcode >= 0x0D && opcode <= 0x10) {
      compare(opcode, start);
    } else if (opcode == 0x06 || opcode == 0x07 || opcode == 0x08 || opcode == 0x09 ||
               opcode == 0x0A) {
      logical(opcode);
    } else if (opcode == 0x11 || opcode == 0x12 || opcode == 0x13) {
      const Value right = pop();
      const Value left = pop();
      const auto shift = as_int(right) & 0x1F;
      std::int64_t value = 0;
      if (opcode == 0x11) {
        value = as_int(left) << shift;
      } else if (opcode == 0x12) {
        value = as_int(left) >> shift;
      } else {
        value = static_cast<std::int64_t>(
            (static_cast<std::uint64_t>(as_int(left)) & 0xFFFFFFFFULL) >> shift);
      }
      push(make_int(value));
    } else if (opcode == kOpComp) {
      push(make_int(~as_int(pop())));
    } else if (opcode == kOpSavebp) {
      // Push the old BP onto the stack and point BP at that cell, as the engine does.
      const std::int64_t old_bp = bp_;
      const std::int64_t old_sp = sp_;
      push(make_int(old_bp));
      bp_ = old_sp;
    } else if (opcode == kOpRestorebp) {
      const Value value = pop();
      bp_ = (value.kind == ValueKind::integer || value.kind == ValueKind::floating)
                ? static_cast<std::int64_t>(value.kind == ValueKind::floating ? value.floating
                                                                              : value.integer)
                : 0;
    } else if (opcode == kOpDecbp || opcode == kOpIncbp) {
      // These adjust an integer cell BP-relative, not the BP register itself.
      const auto offset_bytes = read_i32(data, start + 2);
      const std::int64_t index = bp_ + offset_bytes / 4;
      if (index >= 0 && index < static_cast<std::int64_t>(stack_.size())) {
        auto& cell = stack_[static_cast<std::size_t>(index)];
        const std::int64_t current =
            (cell.kind == ValueKind::integer || cell.kind == ValueKind::floating)
                ? static_cast<std::int64_t>(cell.kind == ValueKind::floating ? cell.floating
                                                                             : cell.integer)
                : 0;
        cell = make_int(current + (opcode == kOpDecbp ? -1 : 1));
      }
    } else if (opcode == kOpDecsp || opcode == kOpIncsp) {
      // decsp/incsp: adjust one integer cell SP-relative (loop counters). Operand:
      // type byte + int32 offset.
      const auto offset_bytes = read_i32(data, start + 2);
      const std::int64_t index = sp_ + offset_bytes / 4;
      if (index >= 0 && index < static_cast<std::int64_t>(stack_.size())) {
        Value& cell = stack_[static_cast<std::size_t>(index)];
        const std::int64_t current = as_int(cell);
        cell = make_int(current + (opcode == kOpDecsp ? -1 : 1));
      }
    } else if (opcode == kOpCpdownbp || opcode == kOpCptopbp) {
      const auto offset_bytes = read_i32(data, start + 2);
      const auto size_bytes = read_i16(data, start + 6);
      const std::int64_t words = size_bytes / 4;
      const std::int64_t base = bp_ + offset_bytes / 4;
      if (opcode == kOpCptopbp) {
        for (std::int64_t index = 0; index < words; ++index) {
          if (base + index < 0 || base + index >= static_cast<std::int64_t>(stack_.size())) {
            throw ScriptVmError("cptopbp at " + std::to_string(start) + ": source slot " +
                                std::to_string(base + index) + " is outside the stack");
          }
          push(stack_[static_cast<std::size_t>(base + index)]);
        }
      } else {
        const std::int64_t source = sp_ - words;
        for (std::int64_t index = 0; index < words; ++index) {
          if (source + index < 0 || source + index >= static_cast<std::int64_t>(stack_.size())) {
            throw ScriptVmError("cpdownbp at " + std::to_string(start) + ": source slot " +
                                std::to_string(source + index) + " is outside the stack");
          }
          stack_[static_cast<std::size_t>(base + index)] =
              stack_[static_cast<std::size_t>(source + index)];
        }
      }
    } else {
      // Hex, matching the oracle: printing the decimal value under a "0x" prefix is
      // how 0x32 (50) came out as "0x50" and looked like a different instruction.
      {
        const char* digits = "0123456789abcdef";
        std::string hex = "unimplemented opcode 0x";
        hex.push_back(digits[(opcode >> 4) & 0x0F]);
        hex.push_back(digits[opcode & 0x0F]);
        result_.halted = hex;
      }
      return result_;
    }
    pc_ = start + instruction.size;
  }
  result_.halted = "instruction budget exhausted";
  return result_;
}


bool is_companion_approval_id(const std::string& id) {
  std::string lower = id;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return lower.rfind("gen00fl_", 0) == 0;
}

void ensure_default_follower_approval(GameState& state, const std::string& tag,
                                      const std::string& template_resref) {
  const auto lower = [](std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
  };
  const std::string probe = lower(template_resref.empty() ? tag : template_resref);
  std::string key = lower(tag.empty() ? probe : tag);
  if (probe.empty() || !is_companion_approval_id(probe) || key.empty()) {
    return;
  }
  if (state.follower_approval.find(key) != state.follower_approval.end()) {
    return;
  }
  const bool is_dog = probe == "gen00fl_dog" || key == "gen00fl_dog";
  state.follower_approval.emplace(key, is_dog ? 100 : 0);
  if (state.follower_approval_description.find(key) ==
      state.follower_approval_description.end()) {
    state.follower_approval_description.emplace(key, is_dog ? 371489u : 371487u);
  }
}

}  // namespace dao::content
