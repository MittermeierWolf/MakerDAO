#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <memory>

#include "dao/content/ncs.hpp"
#include "dao/content/plot_table.hpp"

namespace dao::content {

/// Raised when a script asks for something the runtime cannot answer.
class ScriptVmError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Raised when a script calls an engine routine the VM does not implement.
class UnimplementedRoutine : public ScriptVmError {
 public:
  UnimplementedRoutine(std::uint16_t routine, std::string_view where);

  [[nodiscard]] std::uint16_t routine() const { return routine_; }

 private:
  std::uint16_t routine_ = 0;
};

/// ``OBJECT_TYPE_*`` from ``script.ldf``; only what the area data can answer.
inline constexpr std::uint32_t kObjectTypeInvalid = 0;
inline constexpr std::uint32_t kObjectTypeArea = 8;
inline constexpr std::uint32_t kObjectTypeCreature = 32;
inline constexpr std::uint32_t kObjectTypeTrigger = 128;
inline constexpr std::uint32_t kObjectTypePlaceable = 512;
inline constexpr std::uint32_t kObjectTypeWaypoint = 4096;
inline constexpr std::uint32_t kObjectTypeSound = 16384;

struct ObjectRef {
  std::string tag;
  std::string kind;

  [[nodiscard]] bool operator==(const ObjectRef& other) const {
    return tag == other.tag && kind == other.kind;
  }
};

struct GameEvent {
  std::string kind;
  ObjectRef creator;
  std::optional<std::int32_t> type_id;
  /// Objects the event carries, in the order the engine passes them. Index 0 is the
  /// creator; the runtime fills only what it knows and answers ``GetEventObject`` with
  /// an invalid reference for the rest rather than inventing one.
  std::vector<ObjectRef> objects;
  /// Engine event payload maps (CScriptEvent::SetInteger / SetString slots).
  std::map<std::int32_t, std::int32_t> integers;
  std::map<std::int32_t, std::string> strings;
};

enum class ValueKind : std::uint8_t { integer, floating, text, object, event, array };

struct Value {
  ValueKind kind = ValueKind::integer;
  std::int64_t integer = 0;
  double floating = 0.0;
  std::string text;
  ObjectRef object;
  GameEvent event;
  std::shared_ptr<std::vector<Value>> array;

  [[nodiscard]] bool truthy() const;
  [[nodiscard]] bool same_as(const Value& other) const;
};

[[nodiscard]] Value make_int(std::int64_t value);
[[nodiscard]] Value make_text(std::string value);
[[nodiscard]] Value make_object(ObjectRef value);
[[nodiscard]] Value make_event(GameEvent value);
[[nodiscard]] Value make_array(std::vector<Value> items);

/// What the runtime knows about one game object.
struct ObjectState {
  std::string tag;
  std::string kind = "invalid";
  bool active = true;
  std::array<double, 3> position{0.0, 0.0, 0.0};
  std::int32_t group_id = -1;
  std::int32_t team_id = -1;
  /// ``GetHealth() <= 0`` from the engine; the VM carries an explicit living flag.
  bool alive = true;
  /// ``Conversation`` resRef from the object template (``HasConversation``).
  std::string conversation;
  /// Creature tags in ``perceivedIds`` (``IsPerceiving``, nearest perceived filter).
  std::set<std::string> perceived;
  std::map<std::string, std::string> variables;

  [[nodiscard]] std::uint32_t type_id() const;
};

/// A local variable's stored value: the game's VarTable holds ints and strings.
struct VariableValue {
  bool is_text = false;
  std::int64_t integer = 0;
  std::string text;

  static VariableValue from_int(std::int64_t value);
  static VariableValue from_text(std::string value);

  /// ``GetLocalInt`` semantics: text that does not parse as a number reads as 0.
  [[nodiscard]] std::int64_t as_int() const;
  /// The textual form. An int-stored variable reads back as its decimal digits, which
  /// is what the oracle's ``str(stored)`` produces — returning empty here made
  /// ``GetLocalString`` disagree with the oracle on every integer variable.
  [[nodiscard]] std::string as_text() const;
};

/// The parts of the game the runtime has to own to answer engine calls.
struct GameState {
  std::string hero_tag;
  std::set<std::string> followers;
  /// Character-creator attribute totals for the hero (properties.gda ids
  /// 1..6). ``GetCreatureProperty`` reads these for the hero object; other
  /// creatures are not populated yet and read 0.
  std::map<std::int32_t, double> hero_properties;
  /// Ability ids the hero knows (HasAbility/AddAbility/RemoveAbility); seeded
  /// from the character creator's race/class starting and purchased abilities.
  std::set<std::int32_t> hero_abilities;
  /// Ability id -> abi_base AbilityType (1 talent, 2 spell, 3 skill); used by
  /// save serialization to place abilities in the right save list.
  std::map<std::int32_t, std::int32_t> hero_ability_types;
  /// Retail difficulty.gda row (0 Casual, 1 Normal, 2 Hardcore, 3 Nightmare),
  /// returned by GetGameDifficulty() (routine 15) and set from chargen/options.
  int game_difficulty = 1;
  /// ``CCParty::PartyApprovalList``: enabled followers carry an approval rating
  /// (-100..100, party-member table only) and optional TLK description strref
  /// (SetFollowerApprovalDescription). Presence in this map == approval enabled.
  std::map<std::string, std::int32_t> follower_approval;
  std::map<std::string, std::uint32_t> follower_approval_description;
  /// Localized text carried alongside the description strref (loaded saves keep
  /// the TlkString text); script SetFollowerApprovalDescription clears it.
  std::map<std::string, std::string> follower_approval_description_text;
  /// ``CCParty::dogName``: copied from the dog creature's display name when it
  /// joins and written by script ``SetName`` / the dog-name popup.
  std::string dog_name;
  std::map<std::string, std::set<std::int32_t>> modal_abilities;
  std::string module;
  /// ``DialogIsAmbient`` state of the running conversation.
  bool conversation_ambient = false;
  /// ``GetConversationEntryParameter``; conversation entry parameter id.
  std::int32_t conversation_parameter = 0;
  /// Group hostility pairs normalised as (max(groupA, groupB), min(...)).
  std::set<std::pair<std::int32_t, std::int32_t>> group_hostility;
  /// Real plot table and persisted flag words (phase 45). Null keeps a fresh
  /// runtime tableless: every plot flag reads unset and writes are refused.
  std::shared_ptr<PlotState> plots;
  /// Module-object locals; cut end scripts read CUTSCENE_SET_PLOT* from here.
  std::map<std::string, VariableValue> module_variables;

  [[nodiscard]] bool modal_active(const std::string& tag, std::int32_t ability) const;
  [[nodiscard]] bool group_hostile(std::int32_t group_a, std::int32_t group_b) const;
  bool set_group_hostility(std::int32_t group_a, std::int32_t group_b, bool hostile);
  [[nodiscard]] bool plot_flag(const std::string& guid, std::int32_t flag) const;
  [[nodiscard]] bool set_plot_flag(const std::string& guid, std::int32_t flag, bool value,
                                   bool call_script = true);
};

/// Story companions whose ApprovalBar is enabled at recruitment
/// (CCParty::SetApprovalEnabled): `gen00fl_*` henchmen. Summoned followers
/// (bear_black, skeleton_normal, wolf) are not approval-enabled.
[[nodiscard]] bool is_companion_approval_id(const std::string& id);

/// Seeds the retail initial approval when a save/runtime follower has no
/// approval-table entry yet (old port saves, script SetFollowerState): Dog
/// starts at +100 with LOC_APPROVAL_HIGHEST 371489 "Friendly"; other henchmen
/// start at 0 with LOC_APPROVAL_NEUTRAL 371487 "Neutral". Existing entries
/// (real save data or script calls) are never overwritten.
void ensure_default_follower_approval(GameState& state, const std::string& tag,
                                      const std::string& template_resref = {});


struct Decision {
  std::size_t offset = 0;
  Value left;
  std::string op;
  Value right;
  bool taken = false;
};

/// One ``SendGameEventRunDatabase`` call the script made. The routine is
/// ``void SendGameEventRunDatabase(int nEventId, object oidObject, object oidTarget,
/// int nParam1, int nParam2, string sParam1, string sParam2, string sType)``.
struct DispatchedEvent {
  std::int32_t event_id = 0;
  std::string object_tag;
  std::string target_tag;
  std::int32_t param1 = 0;
  std::int32_t param2 = 0;
  std::string string1;
  std::string string2;
  std::string event_type;
};

/// ``DoAreaTransition(sArea, sWaypointTag)`` the script asked for. The VM records the
/// request instead of performing it: loading another area belongs to the host.
struct AreaTransitionRequest {
  std::string area;
  std::string waypoint;
};

/// ``BeginConversation(oInitiator, oTarget, rDialogFile)`` request. The host
/// starts the conversation; the VM records it for area load scripts.
struct ConversationRequest {
  std::string initiator;
  std::string target;
  std::string dialog;
};

/// ``ShowPopup(nMessageStrRef, nPopupType, oOwner, bShowInputField,
/// nDefaultInputStrRef)`` request. The host renders the popup and returns the
/// result through EVENT_TYPE_POPUP_RESULT (76).
struct PopupRequest {
  std::int32_t message_strref = 0;
  std::int32_t popup_type = 0;
  ObjectRef owner;
  std::int32_t show_input_field = 0;
  std::int32_t default_input_strref = 0;
};

/// Engine command data carried by the script-visible ``command`` value. Slots
/// follow the command builder's argument indices.
struct ScriptCommand {
  std::int32_t type = 0;
  std::map<std::int32_t, std::int64_t> integers;
  std::map<std::int32_t, double> floats;
  std::map<std::int32_t, ObjectRef> objects;
};

/// ``AddCommand(oObject, cCommand, bAddToFront, bStatic, nOverride)`` request.
struct CommandAddRequest {
  ObjectRef object;
  ScriptCommand command;
  std::int32_t add_to_front = 0;
  std::int32_t is_static = 0;
  std::int32_t override_behavior = -1;
};

/// ``ClearAllCommands(oObject, nHardClear)`` request.
struct CommandClearRequest {
  ObjectRef object;
  std::int32_t hard_clear = 1;
};

/// ``SetPlaceableState(oPlaceable, nState)`` request.
struct PlaceableStateRequest {
  ObjectRef placeable;
  std::int32_t state = 0;
};

/// ``SetPlaceableActionResult(oPlaceable, nAction, bSuccess, bVariation)``.
struct PlaceableActionResultRequest {
  ObjectRef placeable;
  std::int32_t action_id = 0;
  bool update_state = false;
  bool variation = false;
};

/// ``DestroyObject(oObject)`` request; triggers use it to remove one-shot gates.
struct DestroyObjectRequest {
  ObjectRef object;
};

/// ``SetName(oObject, sName)`` request (the dog-name party field).
struct SetNameRequest {
  ObjectRef object;
  std::string name;
};

/// ``SetObjectActive(oObject, nActive, nAnimation, nVFX)`` request.
struct ObjectActiveRequest {
  ObjectRef object;
  std::int32_t active = 0;
  std::int32_t animation = 0;
  std::int32_t vfx = 0;
};

/// ``SignalEvent(oObject, evEvent, bProcessImmediate)`` request. The host
/// delivers the event to the target object's event script / global rules.
struct SignalEventRequest {
  ObjectRef object;
  GameEvent event;
  std::int32_t process_immediate = 0;
};

/// ``HandleEvent(evEvent, rScriptName)``: deliver an event to the named script
/// in the context of the running object (OBJECT_SELF).
struct HandleEventRequest {
  ObjectRef self;
  GameEvent event;
  std::string script;
};

/// ``LoadCutscene(rCutscene, oPlayer, bPlayImmediately, ...)`` request. The host
/// starts the cut pass; arrays are not modelled yet.
struct CutRequest {
  std::string cutscene;
  std::string player;
  std::int32_t immediate = 0;
};

struct ExecutionResult {
  std::size_t instructions = 0;
  std::vector<Decision> decisions;
  std::vector<std::pair<std::string, std::string>> writes;
  std::vector<DispatchedEvent> dispatched;
  std::vector<AreaTransitionRequest> transitions;
  std::vector<ConversationRequest> conversations;
  std::vector<CutRequest> cut_requests;
  std::vector<PopupRequest> popups;
  std::vector<CommandAddRequest> command_requests;
  std::vector<CommandClearRequest> command_clear_requests;
  std::vector<PlaceableStateRequest> placeable_states;
  std::vector<PlaceableActionResultRequest> placeable_action_results;
  std::vector<DestroyObjectRequest> destroy_objects;
  std::vector<SetNameRequest> set_names;
  std::vector<ObjectActiveRequest> object_active_requests;
  std::vector<SignalEventRequest> signals;
  std::vector<HandleEventRequest> handle_events;
  std::string halted = "end";
  std::size_t stopped_at = 0;
};

/// Request sink captured by the host while plot/dialogue scripts run. Scripts do
/// not perform GUI, door, activation, or command-queue work themselves.
struct ScriptRequestQueue {
  std::vector<PopupRequest> popups;
  std::vector<CommandAddRequest> command_requests;
  std::vector<CommandClearRequest> command_clear_requests;
  std::vector<PlaceableStateRequest> placeable_states;
  std::vector<PlaceableActionResultRequest> placeable_action_results;
  std::vector<DestroyObjectRequest> destroy_objects;
  std::vector<SetNameRequest> set_names;
  std::vector<ObjectActiveRequest> object_active_requests;
  std::vector<SignalEventRequest> signals;
  std::vector<HandleEventRequest> handle_events;

  void append(const ExecutionResult& result);
  void append(ScriptRequestQueue&& other);
  [[nodiscard]] bool empty() const;
};

class Machine {
 public:
  Machine(const NcsScript& script, std::map<std::string, VariableValue> variables,
          std::size_t max_instructions = 200'000);

  void set_event(GameEvent event);
  void set_objects(std::map<std::string, ObjectState> objects);
  /// All placed objects in area order, including repeated tags.  Populates the
  /// tag map with the first occurrence and keeps positions for nearest searches.
  void set_object_list(std::vector<ObjectState> objects);
  void set_state(GameState state);
  /// Set the object whose script is running (OBJECT_SELF, encoded as const object 0).
  void set_self(ObjectRef self);

  /// Execute from the first instruction until ``retn`` at the top frame.
  [[nodiscard]] ExecutionResult run(std::span<const std::byte> data);

  /// Progress of the last ``run``, including when it raised part-way through.
  [[nodiscard]] const ExecutionResult& result() const { return result_; }

  [[nodiscard]] const GameState& state() const { return state_; }
  /// Area object rows after script mutations (variables, active flag, team/group).
  [[nodiscard]] std::vector<ObjectState> updated_object_list() const;

  /// Live stack depth and the value on top, for checking a script's result.
  [[nodiscard]] std::size_t stack_depth() const;
  [[nodiscard]] Value top() const;

 private:
  [[nodiscard]] Value default_for(std::uint16_t routine) const;
  [[nodiscard]] Value read_local(std::uint16_t routine, const std::string& name,
                                 const Value* target = nullptr) const;
  [[nodiscard]] const ObjectState* object_state(const Value& value) const;
  [[nodiscard]] const ObjectState* object_state_by_tag(const std::string& tag) const;
  [[nodiscard]] bool hostile_objects(const ObjectState& source, const ObjectState& target) const;
  [[nodiscard]] bool perceives_hostiles(const ObjectState* state) const;
  void set_object_field(const Value& target, const std::string& attribute, std::int32_t value);
  [[nodiscard]] Value nearest_objects(std::uint16_t routine,
                                      const std::vector<Value>& arguments) const;
  void push(Value value);
  [[nodiscard]] Value pop();
  [[nodiscard]] Value call_routine(std::uint16_t routine, std::uint32_t argc);
  void constant(std::span<const std::byte> data, std::size_t start);
  void arithmetic(std::uint8_t opcode);
  void compare(std::uint8_t opcode, std::size_t offset);
  void logical(std::uint8_t opcode);

  const NcsScript& script_;
  std::map<std::string, VariableValue> variables_;
  std::optional<GameEvent> event_;
  std::map<std::string, ObjectState> objects_;
  std::vector<ObjectState> object_list_;
  GameState state_;
  ObjectRef self_ref_;
  std::uint64_t random_state_ = 1;
  std::size_t max_instructions_ = 200'000;

  std::vector<Value> stack_;
  std::int64_t sp_ = 0;
  std::int64_t bp_ = 0;
  std::vector<std::size_t> returns_;
  std::size_t pc_ = 0;
  ExecutionResult result_;
  std::map<std::size_t, const NcsInstruction*> instructions_;
  std::map<std::int64_t, ScriptCommand> command_table_;
  std::int64_t next_command_id_ = 1;
};

}  // namespace dao::content
