// The runtime VM, pinned hermetically: no install, no game data. Each payload is a
// hand-assembled script whose bytes and outcome the Python oracle produces too.

#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/ncs.hpp"
#include "dao/content/script_vm.hpp"

namespace {

using Bytes = std::vector<std::byte>;
using dao::content::ExecutionResult;
using dao::content::GameEvent;
using dao::content::GameState;
using dao::content::Machine;
using dao::content::make_int;
using dao::content::make_text;
using dao::content::ObjectRef;
using dao::content::ObjectState;
using dao::content::ScriptVmError;
using dao::content::Value;
using dao::content::ValueKind;
using dao::content::VariableValue;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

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
    bytes.push_back(static_cast<std::byte>((value_of(text[index]) << 4) | value_of(text[index + 1])));
  }
  return bytes;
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
constexpr std::string_view kStringConcat =
    "4e43532056312e30420000001b0405000161040500016214052000";

// cpdownsp with a destination that is not a live slot; retn
constexpr std::string_view kCpdownspOutside =
    "4e43532056312e30420000001701030000000000042000";

// GetCurrentEvent; GetEventType argc 1; const int 8; eq; retn
constexpr std::string_view kEventGuard =
    "4e43532056312e3042000000210503006c000503006f010403000000080b032000";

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

}  // namespace

int main() {
  try {
    test_local_read_uses_the_last_argument_as_the_name();
    test_writing_a_local_then_reading_it_back();
    test_adding_two_strings_concatenates();
    test_writing_outside_the_live_stack_is_an_error();
    test_the_event_type_guard_records_its_decision();
    test_game_state_answers_object_and_party_questions();
    std::cout << "script-vm: 6 checks passed\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "script-vm: " << error.what() << "\n";
    return 1;
  }
}
