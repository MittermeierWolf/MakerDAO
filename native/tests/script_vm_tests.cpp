// The runtime VM, pinned hermetically: no install, no game data. Each payload is a
// hand-assembled script whose bytes and outcome the Python oracle produces too.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/ncs.hpp"
#include "dao/content/script_vm.hpp"
#include "test_support.hpp"

namespace {

using Bytes = std::vector<std::byte>;
using dao::content::ExecutionResult;
using dao::content::GameEvent;
using dao::content::GameState;
using dao::content::Machine;
using dao::content::make_int;
using dao::content::make_text;
using dao::content::CommandAddRequest;
using dao::content::CommandClearRequest;
using dao::content::ObjectActiveRequest;
using dao::content::ObjectRef;
using dao::content::ObjectState;
using dao::content::PlaceableStateRequest;
using dao::content::PopupRequest;
using dao::content::ScriptCommand;
using dao::content::ScriptVmError;
using dao::content::SetNameRequest;
using dao::content::SignalEventRequest;
using dao::content::Value;
using dao::content::ValueKind;
using dao::content::VariableValue;

Bytes from_hex(std::string_view text) {
  auto value_of = [](char digit) -> int {
    if (digit >= '0' && digit <= '9') {
      return digit - '0';
    }
    if (digit >= 'a' && digit <= 'f') {
      return digit - 'a' + 10;
    }
    if (digit >= 'A' && digit <= 'F') {
      return digit - 'A' + 10;
    }
    throw std::runtime_error("bad hex digit");
  };
  Bytes bytes;
  bytes.reserve(text.size() / 2);
  for (std::size_t index = 0; index + 1 < text.size(); index += 2) {
    bytes.push_back(
        static_cast<std::byte>((value_of(text[index]) << 4) | value_of(text[index + 1])));
  }
  return bytes;
}

void put_u16(Bytes& out, std::uint16_t value) {
  out.push_back(static_cast<std::byte>((value >> 8) & 0xFF));
  out.push_back(static_cast<std::byte>(value & 0xFF));
}

void put_u32(Bytes& out, std::uint32_t value) {
  out.push_back(static_cast<std::byte>((value >> 24) & 0xFF));
  out.push_back(static_cast<std::byte>((value >> 16) & 0xFF));
  out.push_back(static_cast<std::byte>((value >> 8) & 0xFF));
  out.push_back(static_cast<std::byte>(value & 0xFF));
}

Bytes make_ncs(const Bytes& body) {
  Bytes out;
  for (char character : std::string("NCS V1.0")) {
    out.push_back(static_cast<std::byte>(character));
  }
  out.push_back(std::byte{0x42});
  put_u32(out, static_cast<std::uint32_t>(dao::content::kNcsHeaderSize + body.size()));
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

void emit_const_int(Bytes& out, std::int32_t value) {
  out.push_back(std::byte{0x04});
  out.push_back(std::byte{0x03});
  put_u32(out, static_cast<std::uint32_t>(value));
}

void emit_const_object(Bytes& out, std::uint32_t id) {
  out.push_back(std::byte{0x04});
  out.push_back(std::byte{0x06});
  put_u32(out, id);
}

void emit_const_string(Bytes& out, std::string_view text) {
  out.push_back(std::byte{0x04});
  out.push_back(std::byte{0x05});
  put_u16(out, static_cast<std::uint16_t>(text.size()));
  for (char character : text) {
    out.push_back(static_cast<std::byte>(character));
  }
}

void emit_const_float(Bytes& out, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  out.push_back(std::byte{0x04});
  out.push_back(std::byte{0x04});
  put_u32(out, bits);
}

void emit_action(Bytes& out, std::uint16_t routine, std::uint8_t argc) {
  out.push_back(std::byte{0x05});
  out.push_back(std::byte{0x03});
  put_u16(out, routine);
  out.push_back(static_cast<std::byte>(argc));
}

void emit_retn(Bytes& out) {
  out.push_back(std::byte{0x20});
  out.push_back(std::byte{0x00});
}

// const string "X"; const object 0; action GetLocalInt argc 2; retn
constexpr std::string_view kLocalRead =
    "4e43532056312e30420000001f04050001580406000000000503003f022000";

// const int 7; const string "XY"; const object 0; action SetLocalInt argc 3;
// const string "XY"; const object 0; action GetLocalInt argc 2; retn
constexpr std::string_view kLocalWriteRead =
    "4e43532056312e30420000003704030000000704050002585904060000000005030040030405"
    "000258590406000000000503003f022000";

// const string "a"; const string "b"; add (string); retn
constexpr std::string_view kStringConcat = "4e43532056312e30420000001b0405000161040500016214052000";

// cpdownsp with a destination that is not a live slot; retn
constexpr std::string_view kCpdownspOutside = "4e43532056312e30420000001701030000000000042000";

// GetCurrentEvent; GetEventType argc 1; const int 8; eq; retn
constexpr std::string_view kEventGuard =
    "4e43532056312e3042000000210503006c000503006f010403000000080b032000";

// const int 2; GetCurrentEvent; action GetEventInteger argc 2; retn
constexpr std::string_view kEventIntegerRead =
    "4e43532056312e30420000001f0403000000020500006c0005000071022000";

// const int 0; GetCurrentEvent; action GetEventString argc 2; retn
constexpr std::string_view kEventStringRead =
    "4e43532056312e30420000001f0403000000000500006c0005000077022000";

void test_local_read_uses_the_last_argument_as_the_name() {
  const auto bytes = from_hex(kLocalRead);
  const auto script = dao::content::read_ncs_bytes(bytes, "local_read.ncs");
  Machine machine(script, {{"X", VariableValue::from_int(5)}});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(result.instructions == 4);
  CHECK(result.decisions.empty());
  CHECK(machine.stack_depth() == 1);
  CHECK(machine.top().kind == ValueKind::integer);
  CHECK(machine.top().integer == 5);
}

void test_writing_a_local_then_reading_it_back() {
  const auto bytes = from_hex(kLocalWriteRead);
  const auto script = dao::content::read_ncs_bytes(bytes, "local_write_read.ncs");
  Machine machine(script, {{"XY", VariableValue::from_int(0)}});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(result.instructions == 8);
  CHECK(result.writes.size() == 1);
  CHECK(result.writes[0].first == "SetLocalInt");
  CHECK(result.writes[0].second == "XY");
  CHECK(machine.top().kind == ValueKind::integer);
  CHECK(machine.top().integer == 7);
}

void test_adding_two_strings_concatenates() {
  const auto bytes = from_hex(kStringConcat);
  const auto script = dao::content::read_ncs_bytes(bytes, "string_concat.ncs");
  Machine machine(script, {});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(machine.top().kind == ValueKind::text);
  CHECK(machine.top().text == "ab");
}

void test_writing_outside_the_live_stack_is_an_error() {
  const auto bytes = from_hex(kCpdownspOutside);
  const auto script = dao::content::read_ncs_bytes(bytes, "cpdownsp.ncs");
  Machine machine(script, {});
  bool thrown = false;
  try {
    (void)machine.run(bytes);
  } catch (const ScriptVmError&) {
    thrown = true;
  }
  CHECK(thrown);
}

void test_the_event_type_guard_records_its_decision() {
  const auto bytes = from_hex(kEventGuard);
  const auto script = dao::content::read_ncs_bytes(bytes, "event_guard.ncs");
  Machine machine(script, {});
  GameEvent event;
  event.kind = "trigger_enter";
  event.creator = ObjectRef{"urn200tr_genitivi_intro", "trigger"};
  event.type_id = 8;
  machine.set_event(event);
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(result.instructions == 5);
  CHECK(result.decisions.size() == 1);
  CHECK(result.decisions[0].op == "==");
  CHECK(result.decisions[0].left.integer == 8);
  CHECK(result.decisions[0].right.integer == 8);
  CHECK(result.decisions[0].taken);
  CHECK(machine.top().integer == 1);
}

void test_event_integer_and_string_payload_maps() {
  GameEvent event;
  event.kind = "plot_flag";
  event.type_id = 27;
  event.integers[2] = 77;
  event.strings[0] = "plot-guid";

  const auto int_bytes = from_hex(kEventIntegerRead);
  const auto int_script = dao::content::read_ncs_bytes(int_bytes, "event_int.ncs");
  Machine int_machine(int_script, {});
  int_machine.set_event(event);
  const auto int_result = int_machine.run(int_bytes);
  CHECK(int_result.halted == "retn");
  CHECK(int_machine.top().kind == ValueKind::integer);
  CHECK(int_machine.top().integer == 77);

  const auto str_bytes = from_hex(kEventStringRead);
  const auto str_script = dao::content::read_ncs_bytes(str_bytes, "event_str.ncs");
  Machine str_machine(str_script, {});
  str_machine.set_event(event);
  const auto str_result = str_machine.run(str_bytes);
  CHECK(str_result.halted == "retn");
  CHECK(str_machine.top().kind == ValueKind::text);
  CHECK(str_machine.top().text == "plot-guid");
}

void test_game_state_answers_object_and_party_questions() {
  const auto bytes = from_hex(kEventGuard);
  const auto script = dao::content::read_ncs_bytes(bytes, "state.ncs");
  Machine machine(script, {});
  ObjectState trigger;
  trigger.tag = "urn200tr_genitivi_intro";
  trigger.kind = "trigger";
  machine.set_objects({{trigger.tag, trigger}});
  GameState state;
  state.hero_tag = "hero";
  state.followers = {"alistair"};
  state.module = "urn200ar_ruined_temple";
  state.modal_abilities["hero"] = {7};
  machine.set_state(state);
  // The VM answers from the state it was given, not from a guess.
  CHECK(machine.state().followers.count("alistair") == 1);
  CHECK(machine.state().modal_active("hero", 7));
  CHECK(!machine.state().modal_active("hero", 8));
}

// Follower approval: SetFollowerApprovalEnabled(obj,1), two
// AdjustFollowerApproval calls (30 then 80 -> clamp 100),
// SetFollowerApprovalDescription(obj,371241), GetFollowerApproval -> 100.
constexpr std::string_view kApprovalMainScript =
    "4e43532056312e30420000009504030000000104050008666f6c6c6f776572050000d3010500017e0204030000001e04"
    "050008666f6c6c6f776572050000d301050001440204030000005004050008666f6c6c6f776572050000d30105000144"
    "0204030005aa2904050008666f6c6c6f776572050000d3010500033d0204050008666f6c6c6f776572050000d3010500"
    "026e012000";
constexpr std::string_view kApprovalLowerScript =
    "4e43532056312e3042000000410403ffffff0604050008666f6c6c6f776572050000d301050001440204050008666f6c"
    "6c6f776572050000d3010500026e012000";
constexpr std::string_view kApprovalDisableScript =
    "4e43532056312e30420000004104030000000004050008666f6c6c6f776572050000d3010500017e0204050008666f6c"
    "6c6f776572050000d3010500026e012000";

void test_follower_approval_routines() {
  ObjectState follower;
  follower.tag = "follower";
  follower.kind = "creature";
  auto run = [&](std::string_view hex, GameState& state, std::int64_t& top) {
    const auto bytes = from_hex(hex);
    const auto script = dao::content::read_ncs_bytes(bytes, "approval.ncs");
    Machine machine(script, {});
    machine.set_state(state);
    machine.set_objects({{follower.tag, follower}});
    const auto result = machine.run(bytes);
    CHECK(result.halted == "retn");
    CHECK(machine.top().kind == ValueKind::integer);
    top = machine.top().integer;
    state = machine.state();
  };
  GameState state;
  std::int64_t top = 0;
  run(kApprovalMainScript, state, top);
  CHECK(state.follower_approval.count("follower") == 1);
  CHECK(state.follower_approval["follower"] == 100);
  CHECK(state.follower_approval_description["follower"] == 371241u);
  CHECK(top == 100);
  run(kApprovalLowerScript, state, top);
  CHECK(state.follower_approval["follower"] == -100);
  CHECK(top == -100);
  run(kApprovalDisableScript, state, top);
  CHECK(state.follower_approval.count("follower") == 0);
  CHECK(state.follower_approval_description.count("follower") == 0);
  CHECK(top == 0);

  // Missing approval entries in old port saves: companion defaults.
  GameState defaults;
  ensure_default_follower_approval(defaults, "gen00fl_dog", "gen00fl_dog");
  CHECK(defaults.follower_approval["gen00fl_dog"] == 100);
  CHECK(defaults.follower_approval_description["gen00fl_dog"] == 371489u);
  ensure_default_follower_approval(defaults, "gen00fl_alistair", "gen00fl_alistair");
  CHECK(defaults.follower_approval["gen00fl_alistair"] == 0);
  CHECK(defaults.follower_approval_description["gen00fl_alistair"] == 371487u);
  ensure_default_follower_approval(defaults, "bear_black", "bear_black");
  CHECK(defaults.follower_approval.count("bear_black") == 0);
  defaults.follower_approval["gen00fl_dog"] = 12;
  ensure_default_follower_approval(defaults, "gen00fl_dog", "gen00fl_dog");
  CHECK(defaults.follower_approval["gen00fl_dog"] == 12);
}

// SubString("hello world", 6, 5) -> "world"; arguments push in reverse order.
constexpr std::string_view kSubString =
    "4e43532056312e30420000002f0403000000050403000000060405000b68656c6c6f20776f726c64"
    "05030066032000";

// FindSubString("hello world", "world", 0) -> 6
constexpr std::string_view kFindSubString =
    "4e43532056312e30420000003204030000000004050005776f726c640405000b68656c6c6f20776f72"
    "6c6405030067032000";

// GetObjectByTag("hero", 0) -> the registered object
constexpr std::string_view kObjectByTag =
    "4e43532056312e304200000022040300000000040500046865726f050300d3022000";

// SendGameEventRunDatabase(5, "hero", OBJECT_INVALID, 1, 2, "a", "b", "xE")
constexpr std::string_view kGameEvent =
    "4e43532056312e304200000044040500027845040500016204050001610403000000020403000000"
    "01040600000000040500046865726f040300000005050300af082000";

void test_substring_and_findsubstring_are_exact() {
  const auto substring_bytes = from_hex(kSubString);
  const auto substring_script = dao::content::read_ncs_bytes(substring_bytes, "substring.ncs");
  Machine substring_machine(substring_script, {});
  const auto substring_result = substring_machine.run(substring_bytes);
  CHECK(substring_result.halted == "retn");
  CHECK(substring_machine.top().kind == ValueKind::text);
  CHECK(substring_machine.top().text == "world");

  const auto find_bytes = from_hex(kFindSubString);
  const auto find_script = dao::content::read_ncs_bytes(find_bytes, "findsubstring.ncs");
  Machine find_machine(find_script, {});
  const auto find_result = find_machine.run(find_bytes);
  CHECK(find_result.halted == "retn");
  CHECK(find_machine.top().integer == 6);
}

void test_get_object_by_tag_answers_from_the_registry() {
  const auto bytes = from_hex(kObjectByTag);
  const auto script = dao::content::read_ncs_bytes(bytes, "object_by_tag.ncs");
  Machine machine(script, {});
  ObjectState hero;
  hero.tag = "hero";
  hero.kind = "creature";
  machine.set_objects({{hero.tag, hero}});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(machine.top().kind == ValueKind::object);
  CHECK(machine.top().object.tag == "hero");
  CHECK(machine.top().object.kind == "creature");
}

void test_send_game_event_records_the_call() {
  const auto bytes = from_hex(kGameEvent);
  const auto script = dao::content::read_ncs_bytes(bytes, "game_event.ncs");
  Machine machine(script, {});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(result.dispatched.size() == 1);
  const auto& event = result.dispatched[0];
  CHECK(event.event_id == 5);
  CHECK(event.param1 == 1);
  CHECK(event.param2 == 2);
  CHECK(event.string1 == "a");
  CHECK(event.string2 == "b");
  CHECK(event.event_type == "xE");
  // The object argument arrived as a plain id, which names no tag: recorded empty
  // rather than invented.
  CHECK(event.object_tag.empty());
}

// const string "PLOT"; GetModule; GetLocalString argc 2; retn
constexpr std::string_view kModuleLocalRead =
    "4e43532056312e30420000002104050004504c4f54050000e00005000045022000";

// const int 0; const string "father"; GetArea; UT_GetNearestObjectByTag argc 3; retn
constexpr std::string_view kNearestObjectByTag =
    "4e43532056312e30420000002904030000000004050006666174686572050000df0005000168032000";

// const string "VALUE"; const string "PLOT"; GetModule; SetLocalString argc 3; retn
constexpr std::string_view kModuleLocalWrite =
    "4e43532056312e30420000002a0405000556414c554504050004504c4f54050000e00005000046032000";

void test_module_locals_and_conversation_requests() {
  const auto bytes = from_hex(kModuleLocalRead);
  const auto script = dao::content::read_ncs_bytes(bytes, "module_local.ncs");
  Machine machine(script, {});
  GameState state;
  state.module = "area";
  state.module_variables["PLOT"] = VariableValue::from_text("GUID");
  machine.set_state(state);
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(machine.top().kind == ValueKind::text);
  CHECK(machine.top().text == "GUID");

  const auto write_bytes = from_hex(kModuleLocalWrite);
  const auto write_script = dao::content::read_ncs_bytes(write_bytes, "module_write.ncs");
  Machine write_machine(write_script, {});
  GameState write_state;
  write_state.module = "area";
  write_machine.set_state(write_state);
  const auto write_result = write_machine.run(write_bytes);
  CHECK(write_result.halted == "retn");
  CHECK(write_result.writes.size() == 1);
  CHECK(write_machine.state().module_variables.at("PLOT").as_text() == "VALUE");

  const auto nearest_bytes = from_hex(kNearestObjectByTag);
  const auto nearest_script = dao::content::read_ncs_bytes(nearest_bytes, "nearest.ncs");
  Machine nearest_machine(nearest_script, {});
  GameState nearest_state;
  nearest_state.module = "area";
  nearest_machine.set_state(nearest_state);
  ObjectState father;
  father.tag = "father";
  father.kind = "creature";
  nearest_machine.set_objects({{father.tag, father}});
  const auto nearest_result = nearest_machine.run(nearest_bytes);
  CHECK(nearest_result.halted == "retn");
  CHECK(nearest_machine.top().kind == ValueKind::object);
  CHECK(nearest_machine.top().object.tag == "father");
}

// const int 2; const string "abcd"; StringLeft argc 2; retn
constexpr std::string_view kStringLeftScript =
    "4e43532056312e304200000022040300000002040500046162636405000064022000";

// const string "intro.cut"; LoadCutscene argc 1; retn
constexpr std::string_view kLoadCutsceneScript =
    "4e43532056312e30420000002104050009696e74726f2e63757405000287012000";

void test_string_left_and_load_cutscene_requests() {
  const auto left_bytes = from_hex(kStringLeftScript);
  const auto left_script = dao::content::read_ncs_bytes(left_bytes, "string_left.ncs");
  Machine left_machine(left_script, {});
  left_machine.set_state(GameState{});
  const auto left_result = left_machine.run(left_bytes);
  CHECK(left_result.halted == "retn");
  CHECK(left_machine.top().kind == ValueKind::text);
  CHECK(left_machine.top().text == "ab");

  const auto cut_bytes = from_hex(kLoadCutsceneScript);
  const auto cut_script = dao::content::read_ncs_bytes(cut_bytes, "load_cut.ncs");
  Machine cut_machine(cut_script, {});
  cut_machine.set_state(GameState{});
  const auto cut_result = cut_machine.run(cut_bytes);
  CHECK(cut_result.halted == "retn");
  CHECK(cut_result.cut_requests.size() == 1);
  CHECK(cut_result.cut_requests.front().cutscene == "intro.cut");
}

// GetArraySize(GetNearestObjectsByTag("father")) == 1; readarray reads index 0 of the array.
constexpr std::string_view kReadArrayScript =
    "4e43532056312e30420000003c020604050006666174686572050001b3010101fffffff800041b00fffffffc"
    "0403000000003201fffffff800042000";

// GetArraySize(GetPartyList()) for hero PLAYER and follower "follower" == 2.
constexpr std::string_view kPartyListSizeScript =
    "4e43532056312e304200000019050001f800050002c4012000";

void test_arrays_read_indices_and_party_list() {
  const auto read_bytes = from_hex(kReadArrayScript);
  const auto read_script = dao::content::read_ncs_bytes(read_bytes, "readarray.ncs");
  Machine read_machine(read_script, {});
  GameState read_state;
  read_state.module = "area";
  read_state.hero_tag = "PLAYER";
  read_machine.set_state(read_state);
  ObjectState father;
  father.tag = "father";
  father.kind = "creature";
  read_machine.set_objects({{father.tag, father}});
  const auto read_result = read_machine.run(read_bytes);
  CHECK(read_result.halted == "retn");
  CHECK(read_machine.top().kind == ValueKind::object);
  CHECK(read_machine.top().object.tag == "father");

  const auto party_bytes = from_hex(kPartyListSizeScript);
  const auto party_script = dao::content::read_ncs_bytes(party_bytes, "party_list.ncs");
  Machine party_machine(party_script, {});
  GameState party_state;
  party_state.module = "area";
  party_state.hero_tag = "PLAYER";
  party_state.followers.insert("follower");
  party_machine.set_state(party_state);
  const auto party_result = party_machine.run(party_bytes);
  CHECK(party_result.halted == "retn");
  CHECK(party_machine.top().kind == ValueKind::integer);
  CHECK(party_machine.top().integer == 2);
}

// GetNearestObjectsByTag(GetArea, "GUARD", -1, 2, -1, 0, 0) with two guards.
constexpr std::string_view kNearestObjectsSortedScript =
    "4e43532056312e3042000000400403000000000403000000000403ffffffff040300000002"
    "0403ffffffff040500054755415244050000df00050001b3072000";

// GetTeam(1) returns an object array, not an integer.
constexpr std::string_view kGetTeamScript = "4e43532056312e30420000001a04030000000105000328012000";

// GetTeam(2, OBJECT_TYPE_CREATURE), SetTeamId+GetTeamId, group hostility,
// perception and alive/dead state.
constexpr std::string_view kTeamQueryScript =
    "4e43532056312e30420000002004030000002004030000000205000328022000";
constexpr std::string_view kTeamSetAndReadScript =
    "4e43532056312e3042000000330403000000050405000163050000d301050003260204050001"
    "63050000d30105000327012000";
constexpr std::string_view kGroupHostilityScript =
    "4e43532056312e304200000037040300000001040300000002040300000001050001d30304"
    "0300000002040300000001050001d2022000";
constexpr std::string_view kIsPerceivingScript =
    "4e43532056312e3042000000280405000162050000d3010405000161050000d301050000aa"
    "022000";
constexpr std::string_view kIsPerceivingHostilesScript =
    "4e43532056312e30420000001e0405000161050000d301050000a4012000";
constexpr std::string_view kIsDeadScript =
    "4e43532056312e30420000001e0405000163050000d301050000ed012000";
constexpr std::string_view kNearestLivingScript =
    "4e43532056312e304200000040040300000000040300000000040300000001040300000005"
    "0403ffffffff040500054755415244050000df00050001b3072000";
constexpr std::string_view kNearestPerceivedScript =
    "4e43532056312e30420000003f040300000000040300000001040300000000040300000005"
    "0403000000200405000473656572050000d301050001b1062000";
constexpr std::string_view kDialogIsAmbientScript = "4e43532056312e30420000001405000158002000";
constexpr std::string_view kGetPcSpeakerScript = "4e43532056312e304200000014050001b6002000";
constexpr std::string_view kHasConversationScript =
    "4e43532056312e304200000021040500046865726f050000d301050001bc012000";
constexpr std::string_view kCommandStartConversationScript =
    "4e43532056312e30420000002b040500076e70632e646c67040500036e7063050000d30105"
    "000243022000";
constexpr std::string_view kClearAmbientDialogsScript =
    "4e43532056312e304200000020040500036e7063050000d30105000272012000";

// const int 5; incsp int -4; retn => 6
constexpr std::string_view kIncspScript = "4e43532056312e30420000001b0403000000052403fffffffc2000";

void test_nearest_objects_sort_by_distance_and_get_team_is_an_array() {
  const auto bytes = from_hex(kNearestObjectsSortedScript);
  const auto script = dao::content::read_ncs_bytes(bytes, "nearest_sorted.ncs");
  Machine machine(script, {});
  GameState state;
  state.module = "area";
  ObjectState source;
  source.tag = "area";
  source.kind = "area";
  ObjectState far;
  far.tag = "guard";
  far.kind = "creature";
  far.position = {5.0, 0.0, 0.0};
  ObjectState near;
  near.tag = "Guard";
  near.kind = "creature";
  near.position = {1.0, 0.0, 0.0};
  machine.set_object_list({source, far, near});
  machine.set_state(state);
  machine.set_self(ObjectRef{"area", "area"});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(machine.top().kind == ValueKind::array);
  CHECK(machine.top().array != nullptr);
  CHECK(machine.top().array->size() == 2);
  CHECK((*machine.top().array)[0].object.tag == "Guard");
  CHECK((*machine.top().array)[1].object.tag == "guard");

  const auto team_bytes = from_hex(kGetTeamScript);
  const auto team_script = dao::content::read_ncs_bytes(team_bytes, "get_team.ncs");
  Machine team_machine(team_script, {});
  team_machine.set_state(state);
  const auto team_result = team_machine.run(team_bytes);
  CHECK(team_result.halted == "retn");
  CHECK(team_machine.top().kind == ValueKind::array);
  CHECK(team_machine.top().array != nullptr);
  CHECK(team_machine.top().array->empty());

  const auto inc_bytes = from_hex(kIncspScript);
  const auto inc_script = dao::content::read_ncs_bytes(inc_bytes, "incsp.ncs");
  Machine inc_machine(inc_script, {});
  const auto inc_result = inc_machine.run(inc_bytes);
  CHECK(inc_result.halted == "retn");
  CHECK(inc_machine.top().kind == ValueKind::integer);
  CHECK(inc_machine.top().integer == 6);
}

void test_team_group_perception_and_living_state() {
  GameState state;
  state.module = "area";
  ObjectState a;
  a.tag = "a";
  a.kind = "creature";
  a.team_id = 2;
  a.group_id = 1;
  a.perceived = {"b", "p"};
  ObjectState b;
  b.tag = "b";
  b.kind = "creature";
  b.team_id = 2;
  b.group_id = 2;
  b.position = {3.0, 0.0, 0.0};
  ObjectState c;
  c.tag = "c";
  c.kind = "creature";
  c.team_id = 3;
  c.group_id = 1;
  c.position = {1.0, 0.0, 0.0};
  ObjectState p;
  p.tag = "p";
  p.kind = "placeable";
  p.team_id = 2;

  auto make_machine = [&](std::string_view hex, const std::string& name) {
    const auto bytes = from_hex(hex);
    const auto script = dao::content::read_ncs_bytes(bytes, name);
    Machine machine(script, {});
    machine.set_object_list({a, b, c, p});
    machine.set_state(state);
    const auto result = machine.run(bytes);
    CHECK(result.halted == "retn");
    return machine;
  };

  auto team_machine = make_machine(kTeamQueryScript, "team_query.ncs");
  CHECK(team_machine.top().kind == ValueKind::array);
  CHECK(team_machine.top().array != nullptr);
  CHECK(team_machine.top().array->size() == 2);
  CHECK((*team_machine.top().array)[0].object.tag == "a");
  CHECK((*team_machine.top().array)[1].object.tag == "b");

  auto set_machine = make_machine(kTeamSetAndReadScript, "team_set.ncs");
  CHECK(set_machine.top().kind == ValueKind::integer);
  CHECK(set_machine.top().integer == 5);

  auto hostility_machine = make_machine(kGroupHostilityScript, "hostility.ncs");
  CHECK(hostility_machine.top().integer == 1);
  CHECK(hostility_machine.state().group_hostile(1, 2));
  CHECK(hostility_machine.state().group_hostile(2, 1));

  auto perceive_machine = make_machine(kIsPerceivingScript, "perceive.ncs");
  CHECK(perceive_machine.top().integer == 1);
  // The machine owns a copy of GameState; persist the hostility pair for later runs.
  state.group_hostility = hostility_machine.state().group_hostility;
  auto hostiles_machine = make_machine(kIsPerceivingHostilesScript, "hostiles.ncs");
  CHECK(hostiles_machine.top().integer == 1);

  c.alive = false;
  auto dead_machine = make_machine(kIsDeadScript, "dead.ncs");
  CHECK(dead_machine.top().integer == 1);
}

void test_nearest_filters_and_dialogue_state() {
  GameState state;
  state.module = "area";
  state.hero_tag = "hero";
  state.conversation_ambient = true;
  state.conversation_parameter = 7;

  ObjectState area;
  area.tag = "area";
  area.kind = "area";
  ObjectState dead;
  dead.tag = "Guard";
  dead.kind = "creature";
  dead.alive = false;
  dead.position = {1.0, 0.0, 0.0};
  ObjectState alive;
  alive.tag = "guard";
  alive.kind = "creature";
  alive.position = {5.0, 0.0, 0.0};

  auto run = [&](std::string_view hex, const std::string& name, std::vector<ObjectState> objects,
                 ExecutionResult* out = nullptr) {
    const auto bytes = from_hex(hex);
    const auto script = dao::content::read_ncs_bytes(bytes, name);
    Machine machine(script, {});
    machine.set_object_list(std::move(objects));
    machine.set_state(state);
    const auto result = machine.run(bytes);
    CHECK(result.halted == "retn");
    if (out != nullptr) {
      *out = result;
    }
    return machine;
  };

  auto living_machine = run(kNearestLivingScript, "nearest_living.ncs", {area, dead, alive});
  CHECK(living_machine.top().kind == ValueKind::array);
  CHECK(living_machine.top().array != nullptr);
  CHECK(living_machine.top().array->size() == 1);
  CHECK((*living_machine.top().array)[0].object.tag == "guard");

  ObjectState seer;
  seer.tag = "seer";
  seer.kind = "creature";
  seer.position = {0.0, 0.0, 0.0};
  seer.perceived = {"near_guard"};
  ObjectState near_guard;
  near_guard.tag = "near_guard";
  near_guard.kind = "creature";
  near_guard.position = {1.0, 0.0, 0.0};
  ObjectState far_guard;
  far_guard.tag = "far_guard";
  far_guard.kind = "creature";
  far_guard.position = {5.0, 0.0, 0.0};
  auto perceive_machine =
      run(kNearestPerceivedScript, "nearest_perceived.ncs", {seer, near_guard, far_guard});
  CHECK(perceive_machine.top().kind == ValueKind::array);
  CHECK(perceive_machine.top().array != nullptr);
  CHECK(perceive_machine.top().array->size() == 1);
  CHECK((*perceive_machine.top().array)[0].object.tag == "near_guard");

  ObjectState hero;
  hero.tag = "hero";
  hero.kind = "creature";
  hero.conversation = "hero.dlg";
  ObjectState npc;
  npc.tag = "npc";
  npc.kind = "creature";
  auto ambient_machine = run(kDialogIsAmbientScript, "ambient.ncs", {hero, npc});
  CHECK(ambient_machine.top().integer == 1);
  auto speaker_machine = run(kGetPcSpeakerScript, "speaker.ncs", {hero, npc});
  CHECK(speaker_machine.top().kind == ValueKind::object);
  CHECK(speaker_machine.top().object.tag == "hero");
  auto has_conversation_machine = run(kHasConversationScript, "has_conv.ncs", {hero, npc});
  CHECK(has_conversation_machine.top().integer == 1);

  ExecutionResult conversation_result;
  auto start_machine =
      run(kCommandStartConversationScript, "start_conv.ncs", {hero, npc}, &conversation_result);
  CHECK(start_machine.top().integer == 0);
  CHECK(conversation_result.dispatched.size() == 1);
  CHECK(conversation_result.dispatched[0].event_type == "command_start_conversation");
  CHECK(conversation_result.dispatched[0].target_tag == "npc");
  CHECK(conversation_result.dispatched[0].string1 == "npc.dlg");

  ExecutionResult clear_result;
  auto clear_machine =
      run(kClearAmbientDialogsScript, "clear_ambient.ncs", {hero, npc}, &clear_result);
  CHECK(clear_machine.top().integer == 1);
  CHECK(clear_result.dispatched.size() == 1);
  CHECK(clear_result.dispatched[0].event_type == "clear_ambient_dialogs");
  CHECK(clear_result.dispatched[0].object_tag == "npc");
  CHECK(clear_result.dispatched[0].param1 == 0);
  CHECK(clear_result.dispatched[0].param2 == 1);
}

// write array index 0 with GetArea, then read it back.
constexpr std::string_view kWritearrayScript =
    "4e43532056312e30420000004e0206040500054755415244050001b3010101fffffff800041b00fffffffc"
    "040300000000050000df003001fffffff400040403000000003201fffffff800042000";

// UT_GetNearestObjectByTag(GetArea, "GUARD", 0) picks the nearer guard.
constexpr std::string_view kUtNearestDistanceScript =
    "4e43532056312e304200000028040300000000040500054755415244050000df0005000168032000";

void test_writearray_and_ut_nearest_distance() {
  ObjectState source;
  source.tag = "area";
  source.kind = "area";
  ObjectState near;
  near.tag = "Guard";
  near.kind = "creature";
  near.position = {1.0, 0.0, 0.0};
  ObjectState far;
  far.tag = "guard";
  far.kind = "creature";
  far.position = {5.0, 0.0, 0.0};

  const auto bytes = from_hex(kWritearrayScript);
  const auto script = dao::content::read_ncs_bytes(bytes, "writearray.ncs");
  Machine machine(script, {});
  GameState state;
  state.module = "area";
  machine.set_state(state);
  machine.set_object_list({source, far, near});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(machine.top().kind == ValueKind::object);
  CHECK(machine.top().object.tag == "area");

  const auto ut_bytes = from_hex(kUtNearestDistanceScript);
  const auto ut_script = dao::content::read_ncs_bytes(ut_bytes, "ut_nearest.ncs");
  Machine ut_machine(ut_script, {});
  ut_machine.set_state(state);
  ut_machine.set_object_list({source, far, near});
  const auto ut_result = ut_machine.run(ut_bytes);
  CHECK(ut_result.halted == "retn");
  CHECK(ut_machine.top().kind == ValueKind::object);
  CHECK(ut_machine.top().object.tag == "Guard");
}

void test_unary_neg_pops_one_operand() {
  // const int 5; neg; retn
  const auto bytes = from_hex("4e43532056312e30420000001704030000000519002000");
  const auto script = dao::content::read_ncs_bytes(bytes, "neg.ncs");
  Machine machine(script, {});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(machine.stack_depth() == 1);
  CHECK(machine.top().kind == ValueKind::integer);
  CHECK(machine.top().integer == -5);
}

void test_do_area_transition_records_area_then_waypoint() {
  // const string "wp"; const string "ar"; action DoAreaTransition argc 2; retn
  const auto bytes = from_hex("4e43532056312e304200000020040500027770040500026172050302e9022000");
  const auto script = dao::content::read_ncs_bytes(bytes, "transition.ncs");
  Machine machine(script, {});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(result.transitions.size() == 1);
  CHECK(result.transitions[0].area == "ar");
  CHECK(result.transitions[0].waypoint == "wp");
  CHECK(machine.top().kind == ValueKind::integer);
  CHECK(machine.top().integer == 1);
}

void test_show_popup_captures_the_dog_name_prompt() {
  Bytes body;
  emit_const_int(body, 0);
  emit_const_int(body, 1);
  emit_const_object(body, 0);  // OBJECT_SELF, gen00fl_dog below
  emit_const_int(body, 2);
  emit_const_int(body, 362390);
  emit_action(body, 323, 5);
  emit_retn(body);
  const auto bytes = make_ncs(body);
  const auto script = dao::content::read_ncs_bytes(bytes, "popup.ncs");
  Machine machine(script, {});
  machine.set_self(ObjectRef{"gen00fl_dog", "creature"});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(machine.stack_depth() == 0);
  CHECK(result.popups.size() == 1);
  CHECK(result.popups.front().message_strref == 362390);
  CHECK(result.popups.front().popup_type == 2);
  CHECK(result.popups.front().owner.tag == "gen00fl_dog");
  CHECK(result.popups.front().show_input_field == 1);
  CHECK(result.popups.front().default_input_strref == 0);
}

void test_command_move_to_object_and_add_command_are_recorded() {
  Bytes body;
  emit_const_int(body, -1);
  emit_const_int(body, 0);
  emit_const_int(body, 0);
  emit_const_float(body, 0.0F);
  emit_const_int(body, 0);
  emit_const_float(body, 0.0F);
  emit_const_int(body, 1);
  emit_const_string(body, "waypoint");
  emit_action(body, 211, 1);
  emit_action(body, 560, 5);
  emit_const_string(body, "servant");
  emit_action(body, 211, 1);
  emit_action(body, 533, 5);
  emit_retn(body);
  const auto bytes = make_ncs(body);
  const auto script = dao::content::read_ncs_bytes(bytes, "command_add.ncs");
  Machine machine(script, {});
  ObjectState servant;
  servant.tag = "servant";
  servant.kind = "creature";
  ObjectState waypoint;
  waypoint.tag = "waypoint";
  waypoint.kind = "waypoint";
  machine.set_objects({{servant.tag, servant}, {waypoint.tag, waypoint}});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(machine.stack_depth() == 1);
  CHECK(machine.top().kind == ValueKind::integer);
  CHECK(machine.top().integer == 1);
  CHECK(result.command_requests.size() == 1);
  const auto& request = result.command_requests.front();
  CHECK(request.object.tag == "servant");
  CHECK(request.command.type == 21);
  CHECK(request.command.objects.at(0).tag == "waypoint");
  CHECK(request.command.integers.at(0) == 1);
  CHECK(request.add_to_front == 0);
  CHECK(request.is_static == 0);
  CHECK(request.override_behavior == -1);
}

void test_clear_and_set_command_float_leave_return_values() {
  Bytes clear_body;
  emit_const_int(clear_body, 1);
  emit_const_string(clear_body, "servant");
  emit_action(clear_body, 211, 1);
  emit_action(clear_body, 538, 2);
  emit_retn(clear_body);
  const auto clear_bytes = make_ncs(clear_body);
  const auto clear_script = dao::content::read_ncs_bytes(clear_bytes, "command_clear.ncs");
  Machine clear_machine(clear_script, {});
  ObjectState servant;
  servant.tag = "servant";
  servant.kind = "creature";
  clear_machine.set_objects({{servant.tag, servant}});
  const auto clear_result = clear_machine.run(clear_bytes);
  CHECK(clear_result.halted == "retn");
  CHECK(clear_machine.stack_depth() == 1);
  CHECK(clear_machine.top().integer == 1);
  CHECK(clear_result.command_clear_requests.size() == 1);
  CHECK(clear_result.command_clear_requests.front().object.tag == "servant");
  CHECK(clear_result.command_clear_requests.front().hard_clear == 1);

  Bytes float_body;
  emit_const_int(float_body, 0);
  emit_const_float(float_body, 0.75F);
  emit_const_float(float_body, 1.5F);
  emit_action(float_body, 578, 1);
  emit_action(float_body, 547, 3);
  emit_retn(float_body);
  const auto float_bytes = make_ncs(float_body);
  const auto float_script = dao::content::read_ncs_bytes(float_bytes, "command_float.ncs");
  Machine float_machine(float_script, {});
  const auto float_result = float_machine.run(float_bytes);
  CHECK(float_result.halted == "retn");
  CHECK(float_machine.stack_depth() == 1);
  CHECK(float_machine.top().kind == ValueKind::integer);
  CHECK(float_machine.top().integer != 0);
}

void test_placeable_state_and_set_name_record_requests_without_stack_values() {
  Bytes body;
  emit_const_int(body, 1);
  emit_const_string(body, "door");
  emit_action(body, 211, 1);
  emit_action(body, 287, 2);
  emit_const_string(body, "Barky");
  emit_const_string(body, "dog");
  emit_action(body, 211, 1);
  emit_action(body, 276, 2);
  emit_retn(body);
  const auto bytes = make_ncs(body);
  const auto script = dao::content::read_ncs_bytes(bytes, "placeable_name.ncs");
  Machine machine(script, {});
  ObjectState door;
  door.tag = "door";
  door.kind = "placeable";
  ObjectState dog;
  dog.tag = "dog";
  dog.kind = "creature";
  machine.set_objects({{door.tag, door}, {dog.tag, dog}});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(machine.stack_depth() == 0);
  CHECK(result.placeable_states.size() == 1);
  CHECK(result.placeable_states.front().placeable.tag == "door");
  CHECK(result.placeable_states.front().state == 1);
  CHECK(result.set_names.size() == 1);
  CHECK(result.set_names.front().object.tag == "dog");
  CHECK(result.set_names.front().name == "Barky");
}

void test_set_object_active_signal_and_effects_queries() {
  Bytes body;
  emit_const_int(body, 0);
  emit_const_int(body, 0);
  emit_const_int(body, 1);
  emit_const_string(body, "rat");
  emit_action(body, 211, 1);
  emit_action(body, 140, 4);
  emit_const_string(body, "rat");
  emit_action(body, 211, 1);
  emit_action(body, 141, 1);
  emit_const_int(body, 0);
  emit_const_int(body, 1058);
  emit_action(body, 106, 1);
  emit_const_string(body, "rat");
  emit_action(body, 211, 1);
  emit_action(body, 105, 3);
  emit_retn(body);
  const auto bytes = make_ncs(body);
  const auto script = dao::content::read_ncs_bytes(bytes, "active_signal.ncs");
  Machine machine(script, {});
  ObjectState rat;
  rat.tag = "rat";
  rat.kind = "creature";
  rat.active = false;
  machine.set_objects({{rat.tag, rat}});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(machine.stack_depth() == 1);
  CHECK(machine.top().kind == ValueKind::integer);
  CHECK(machine.top().integer == 1);
  CHECK(result.object_active_requests.size() == 1);
  CHECK(result.object_active_requests.front().object.tag == "rat");
  CHECK(result.object_active_requests.front().active == 1);
  CHECK(result.signals.size() == 1);
  CHECK(result.signals.front().object.tag == "rat");
  CHECK(result.signals.front().event.type_id.has_value());
  CHECK(result.signals.front().event.type_id.value() == 1058);
  CHECK(result.signals.front().process_immediate == 0);

  Bytes effects_body;
  emit_const_int(effects_body, -1);
  emit_const_int(effects_body, 0);
  emit_const_object(effects_body, 1);
  emit_const_int(effects_body, 0);
  emit_const_int(effects_body, 0);
  emit_const_object(effects_body, 0);
  emit_action(effects_body, 712, 6);
  emit_action(effects_body, 708, 1);
  emit_retn(effects_body);
  const auto effects_bytes = make_ncs(effects_body);
  const auto effects_script = dao::content::read_ncs_bytes(effects_bytes, "effects.ncs");
  Machine effects_machine(effects_script, {});
  effects_machine.set_self(ObjectRef{"dog", "creature"});
  const auto effects_result = effects_machine.run(effects_bytes);
  CHECK(effects_result.halted == "retn");
  CHECK(effects_machine.stack_depth() == 1);
  CHECK(effects_machine.top().kind == ValueKind::integer);
  CHECK(effects_machine.top().integer == 0);

  Bytes remove_body;
  emit_const_object(remove_body, 0);
  emit_const_int(remove_body, 0);
  emit_const_int(remove_body, 1016);
  emit_const_object(remove_body, 0);
  emit_action(remove_body, 593, 4);
  emit_retn(remove_body);
  const auto remove_bytes = make_ncs(remove_body);
  const auto remove_script = dao::content::read_ncs_bytes(remove_bytes, "remove_effects.ncs");
  Machine remove_machine(remove_script, {});
  remove_machine.set_self(ObjectRef{"dog", "creature"});
  const auto remove_result = remove_machine.run(remove_bytes);
  CHECK(remove_result.halted == "retn");
  CHECK(remove_machine.stack_depth() == 0);
}

void test_request_queue_appends_all_request_kinds() {
  ExecutionResult result;
  result.popups.push_back(PopupRequest{362390, 2, ObjectRef{"dog", "creature"}, 1, 0});
  result.placeable_states.push_back(PlaceableStateRequest{ObjectRef{"door", "placeable"}, 1});
  result.destroy_objects.push_back(
      dao::content::DestroyObjectRequest{ObjectRef{"gate", "trigger"}});
  result.set_names.push_back(SetNameRequest{ObjectRef{"dog", "creature"}, "Barky"});
  result.object_active_requests.push_back(ObjectActiveRequest{ObjectRef{"rat", "creature"}, 1, 0, 0});
  SignalEventRequest signal;
  signal.object = ObjectRef{"rat", "creature"};
  signal.event.kind = "script";
  signal.event.type_id = 1058;
  result.signals.push_back(signal);
  result.command_requests.push_back(CommandAddRequest{ObjectRef{"servant", "creature"}, ScriptCommand{21}, 0, 0, -1});
  result.command_clear_requests.push_back(CommandClearRequest{ObjectRef{"servant", "creature"}, 1});
  dao::content::ScriptRequestQueue queue;
  queue.append(result);
  CHECK(queue.popups.size() == 1);
  CHECK(queue.placeable_states.size() == 1);
  CHECK(queue.destroy_objects.size() == 1);
  CHECK(queue.set_names.size() == 1);
  CHECK(queue.object_active_requests.size() == 1);
  CHECK(queue.signals.size() == 1);
  CHECK(queue.command_requests.size() == 1);
  CHECK(queue.command_clear_requests.size() == 1);
  CHECK(!queue.empty());
}

void test_placeable_action_reads_object_self_variables() {
  // const object 0; action GetPlaceableAction argc 1; retn
  const auto bytes = from_hex("4e43532056312e30420000001a04060000000005030098012000");
  const auto script = dao::content::read_ncs_bytes(bytes, "placeable_action.ncs");
  Machine machine(script, {});
  ObjectState state;
  state.tag = "door";
  state.kind = "placeable";
  state.variables["PLC_AT_DEST_AREA_TAG"] = "dest_area";
  state.variables["PLC_AT_DEST_TAG"] = "dest_wp";
  machine.set_objects({{state.tag, state}});
  machine.set_self(ObjectRef{"door", "placeable"});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(machine.top().kind == ValueKind::integer);
  CHECK(machine.top().integer == 15);
}

void test_event_integer_mutation_and_placeable_action_result() {
  Bytes body;
  // NCS pushes arguments in reverse parameter order: the top of stack is
  // parameter 0. SetEventInteger(ev, 0, 25) therefore pushes 25, 0, ev.
  emit_const_int(body, 25);
  emit_const_int(body, 0);
  emit_const_int(body, 1019);
  emit_action(body, 106, 1);  // Event(1019)
  emit_action(body, 114, 3);  // SetEventInteger(ev, 0, 25)
  // SetPlaceableActionResult(self, 3, 1, 0) pushes 0, 1, 3, self.
  emit_const_int(body, 0);
  emit_const_int(body, 1);
  emit_const_int(body, 3);
  emit_const_object(body, 0);
  emit_action(body, 151, 4);
  emit_retn(body);
  const auto bytes = make_ncs(body);
  const auto script = dao::content::read_ncs_bytes(bytes, "event_mutation.ncs");
  Machine machine(script, {});
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  CHECK(machine.top().kind == ValueKind::event);
  CHECK(machine.top().event.type_id.value_or(0) == 1019);
  CHECK(machine.top().event.integers.at(0) == 25);
  CHECK(result.placeable_action_results.size() == 1);
  if (!result.placeable_action_results.empty()) {
    const auto& request = result.placeable_action_results.front();
    CHECK(request.action_id == 3);
    CHECK(request.update_state);
    CHECK(!request.variation);
  }
}

void test_hero_properties_and_abilities() {
  GameState state;
  state.hero_tag = "hero";
  state.hero_properties[1] = 20.0;
  state.hero_abilities = {4001, 4022};
  const auto run = [&](const Bytes& body, GameState& target) {
    const auto bytes = make_ncs(body);
    const auto script = dao::content::read_ncs_bytes(bytes, "chargen_hero.ncs");
    Machine machine(script, {});
    machine.set_state(target);
    const auto result = machine.run(bytes);
    CHECK(result.halted == "retn");
    return machine.top();
  };

  // GetGameDifficulty() returns GameState::game_difficulty (default 1 Normal).
  Bytes get_difficulty;
  emit_action(get_difficulty, 15, 0);
  emit_retn(get_difficulty);
  CHECK(run(get_difficulty, state).integer == 1);
  state.game_difficulty = 2;
  CHECK(run(get_difficulty, state).integer == 2);

  // GetCreatureProperty(GetHero(), PROPERTY_ATTRIBUTE_STRENGTH):
  // the property is pushed before the object (parameter pop order).
  Bytes get_property;
  emit_const_int(get_property, 1);
  emit_action(get_property, 502, 0);  // GetHero
  emit_action(get_property, 738, 2);
  emit_retn(get_property);
  const auto strength = run(get_property, state);
  CHECK(strength.kind == ValueKind::floating);
  CHECK(strength.floating == 20.0);
  // An unknown property still returns float 0.
  Bytes unknown_property;
  emit_const_int(unknown_property, 9);
  emit_action(unknown_property, 502, 0);
  emit_action(unknown_property, 738, 2);
  emit_retn(unknown_property);
  CHECK(run(unknown_property, state).floating == 0.0);

  // HasAbility(GetHero(), 4001) == 1, unknown ability == 0.
  Bytes has_ability;
  emit_const_int(has_ability, 4001);
  emit_action(has_ability, 502, 0);
  emit_action(has_ability, 252, 2);
  emit_retn(has_ability);
  CHECK(run(has_ability, state).integer == 1);
  Bytes has_unknown;
  emit_const_int(has_unknown, 999);
  emit_action(has_unknown, 502, 0);
  emit_action(has_unknown, 252, 2);
  emit_retn(has_unknown);
  CHECK(run(has_unknown, state).integer == 0);

  // AddAbility(GetHero(), 100100), then HasAbility == 1; RemoveAbility -> 0.
  Bytes add_ability;
  emit_const_int(add_ability, 100100);
  emit_action(add_ability, 502, 0);
  emit_action(add_ability, 253, 2);
  emit_const_int(add_ability, 100100);
  emit_action(add_ability, 502, 0);
  emit_action(add_ability, 252, 2);
  emit_retn(add_ability);
  CHECK(run(add_ability, state).integer == 1);
  Bytes remove_ability;
  emit_const_int(remove_ability, 100100);
  emit_action(remove_ability, 502, 0);
  emit_action(remove_ability, 254, 2);
  emit_const_int(remove_ability, 100100);
  emit_action(remove_ability, 502, 0);
  emit_action(remove_ability, 252, 2);
  emit_retn(remove_ability);
  CHECK(run(remove_ability, state).integer == 0);

  // SetCreatureProperty(GetHero(), 2, 14) updates the hero's map, then
  // GetCreatureProperty reads it back as 14.
  Bytes set_property;
  emit_const_int(set_property, 14);
  emit_const_int(set_property, 2);
  emit_action(set_property, 502, 0);
  emit_action(set_property, 740, 3);
  emit_const_int(set_property, 2);
  emit_action(set_property, 502, 0);
  emit_action(set_property, 738, 2);
  emit_retn(set_property);
  CHECK(run(set_property, state).floating == 14.0);
}

}  // namespace

int main() {
  return dao::test::run("script_vm", [] {
    test_local_read_uses_the_last_argument_as_the_name();
    test_writing_a_local_then_reading_it_back();
    test_adding_two_strings_concatenates();
    test_writing_outside_the_live_stack_is_an_error();
    test_the_event_type_guard_records_its_decision();
    test_event_integer_and_string_payload_maps();
    test_game_state_answers_object_and_party_questions();
    test_follower_approval_routines();
    test_substring_and_findsubstring_are_exact();
    test_get_object_by_tag_answers_from_the_registry();
    test_send_game_event_records_the_call();
    test_module_locals_and_conversation_requests();
    test_string_left_and_load_cutscene_requests();
    test_arrays_read_indices_and_party_list();
    test_nearest_objects_sort_by_distance_and_get_team_is_an_array();
    test_team_group_perception_and_living_state();
    test_nearest_filters_and_dialogue_state();
    test_writearray_and_ut_nearest_distance();
    test_unary_neg_pops_one_operand();
    test_do_area_transition_records_area_then_waypoint();
    test_show_popup_captures_the_dog_name_prompt();
    test_command_move_to_object_and_add_command_are_recorded();
    test_clear_and_set_command_float_leave_return_values();
    test_placeable_state_and_set_name_record_requests_without_stack_values();
    test_set_object_active_signal_and_effects_queries();
    test_request_queue_appends_all_request_kinds();
    test_placeable_action_reads_object_self_variables();
    test_event_integer_mutation_and_placeable_action_result();
    test_hero_properties_and_abilities();
  });
}
