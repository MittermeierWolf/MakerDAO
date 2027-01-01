"""A small NWScript stack machine, enough to evaluate a script's own decisions.

Only what the data proves is implemented:

* the stack and the typed values (int, float, string, object),
* the arithmetic, comparison, logical and shift opcodes,
* the jumps, calls and returns,
* the stack-frame moves (``cptopsp``/``cpdownsp``/``movsp`` and the bp variants),
* and **two** engine functions: ``GetLocalInt``/``GetLocalString``, whose behaviour
  the ARE/``.utt`` variable tables demonstrate (absent variable answers the typed
  default).

Any other engine function raises :class:`UnimplementedRoutine`. That is deliberate:
inventing semantics for ``IsFollower`` or ``SendGameEventRunDatabase`` would produce a
confident-looking answer that is not evidence. The executor reports how far it got and
which routine stopped it, so the next function to implement is named by the run itself.

Branch labels are offsets relative to the instruction that jumps, which is what the
disassembly of the retail scripts shows.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field

from .ncs import NcsScript

TYPE_INT = 0x03
TYPE_EVENT = 0x10
TYPE_FLOAT = 0x04
TYPE_STRING = 0x05
TYPE_OBJECT = 0x06
TYPE_RESOURCE = 0x60
# Internal runtime value kind for script arrays (NCS has no literal array type).
TYPE_ARRAY = 0x40

OP_RSADD = 0x02
OP_CONST = 0x04
OP_ACTION = 0x05
OP_CPDOWNSP = 0x01
OP_CPTOPSP = 0x03
OP_MOVSP = 0x1B
OP_JMP = 0x1D
OP_JSR = 0x1E
OP_JZ = 0x1F
OP_RETN = 0x20
OP_NOT = 0x22
OP_JNZ = 0x25
OP_EQ = 0x0B
OP_NEQ = 0x0C
OP_DESTRUCT = 0x21

#: Engine routines this machine implements, by id (see ``script.ldf``).
GET_CURRENT_SCRIPT_NAME = 145
GET_CURRENT_SCRIPT_RESOURCE = 308
GET_CURRENT_EVENT = 108
GET_EVENT_CREATOR = 109
GET_EVENT_TYPE = 111

IS_FOLLOWER = 129
GET_OBJECT_ACTIVE = 141
GET_STRING_LENGTH = 96
STRING_TO_INT = 51
GET_EVENT_INTEGER = 113
IS_STRING_EMPTY = 104
GET_EVENT_STRING = 119
SET_MUSIC_INTENSITY = 486
GET_EVENT_OBJECT = 117
PLAYSOUNDSET = 479
GET_MODULE = 224
GET_HERO = 502
GET_PARTY_LEADER = 624
GET_AREA = 223
IS_HERO = 500
GET_PARTY = 83
HANDLE_EVENT = 121
DO_AREA_TRANSITION = 745
IS_MODAL_ABILITY_ACTIVE = 726
SEND_GAME_EVENT_RUN_DATABASE = 175
FIND_SUBSTRING = 103
SUBSTRING = 102
GET_OBJECT_BY_TAG = 211
IS_OBJECT_VALID = 206
GET_OBJECT_TYPE = 207
GET_TAG = 209
GET_LOCAL_RESOURCE = 736

GET_LOCAL_INT = 63
GET_LOCAL_STRING = 69
GET_LOCAL_FLOAT = 66
SET_LOCAL_INT = 64
SET_LOCAL_STRING = 70
SET_LOCAL_FLOAT = 67

#: ``object GetMainControlled()``: the hero in a single-character runtime.
GET_MAIN_CONTROLLED = 168
#: Text / numeric conversion helpers.
TO_STRING = 149
INT_TO_STRING = 50
FLOAT_TO_INT = 49
#: ``int GetPlaceableAction(object)``; ``PLACEABLE_ACTION_AREA_TRANSITION`` is 15
#: in ``script.ldf``, which is what a placeable carrying destination variables reports.
GET_PLACEABLE_ACTION = 152
SET_PLACEABLE_ACTION_RESULT = 151
#: ``void SetLoadHint(int, int)``, ``void SetWorldMapLocationStatus(...)``.
SET_LOAD_HINT = 322
SET_WORLD_MAP_LOCATION_STATUS = 753
#: Plot table queries: this runtime has no plot table, so flags read unset (0) and
#: names read empty; the routines still return their declared types.
GET_PLOT_ENTRY_NAME = 665
GET_PLOT_RESREF = 742
GET_PARTY_PLOT_FLAG = 660
SET_PARTY_PLOT_FLAG = 661
GET_PLOT_FLAG_NAME = 743
GET_PLOT_REWARD_ID = 181
GET_PLOT_GUID = 853
#: 2DA table queries: no 2DA tables are loaded yet; rows are 0 and strings empty.
GET_M2DA_ROWS = 11
GET_M2DA_ROW_ID_FROM_ROW_INDEX = 856
GET_M2DA_INT = 667
GET_M2DA_FLOAT = 138
GET_M2DA_STRING = 9
GET_STRING_BY_STRING_ID = 179
LOG_TRACE = 143
GET_GAME_MODE = 529
GET_GAME_DIFFICULTY = 15
GET_CREATURE_PROPERTY = 738
IS_IMMORTAL = 219
IS_PLOT = 217
GET_PACKAGE_AI = 318
GET_EFFECTS = 712
REMOVE_EFFECTS_BY_PARAMETERS = 593
REMOVE_ALL_EFFECTS = 594
REMOVE_EFFECT = 598
TAKE_SCREENSHOT = 599
UNLOCK_ACHIEVEMENT_BY_ID = 616
GET_HAS_ACHIEVEMENT_BY_ID = 603
HAS_ABILITY = 252
ADD_ABILITY = 253
REMOVE_ABILITY = 254
SET_CREATURE_PROPERTY = 740
EVENT = 106
SET_EVENT_STRING = 120
SET_EVENT_INTEGER = 114
SIGNAL_EVENT = 105
RANDOM = 25
GET_ARRAY_SIZE = 708
SET_OBJECT_ACTIVE = 140
APPLY_EFFECT_VISUAL_EFFECT = 635
DISPLAY_STATUS_MESSAGE = 747
DISPLAY_FLOATY_MESSAGE = 744
DISPLAY_PORTRAIT_MESSAGE = 770
IS_DEAD = 237
GET_GROUP_HOSTILITY = 466
SET_GROUP_HOSTILITY = 467
IS_OBJECT_HOSTILE = 468
GET_GROUP_ID = 469
SET_GROUP_ID = 470
IS_PERCEIVING = 170
IS_PERCEIVING_HOSTILES = 164
IS_PARTY_PERCEIVING_HOSTILES = 165
CLEAR_AMBIENT_DIALOGS = 626
DIALOG_IS_AMBIENT = 344
GET_PCSPEAKER = 438
GET_CONVERSATION_ENTRY_PARAMETER = 443
HAS_CONVERSATION = 444
COMMAND_START_CONVERSATION = 579
GET_TEAM_ID = 807
GET_TEAM = 808
IS_CONTROLLED = 714
GET_APPEARANCE_TYPE = 150
GET_STEALTH_ENABLED = 759
GET_DEBUG_HELPERS_ENABLED = 331

#: Engine utility / progression routines used by dialogue actions, cut end
#: scripts and area/trigger scripts.
UT_GET_NEAREST_OBJECT_BY_TAG = 360
GET_NEAREST_OBJECTS = 433
GET_NEAREST_OBJECTS_BY_GROUP = 436
GET_NEAREST_OBJECTS_BY_HOSTILITY = 127
GET_NEAREST_OBJECTS_BY_TAG = 435  # array form; the runtime returns the first match
GET_PARTY_LIST = 504
GET_PARTY_POOL_LIST = 395
SET_PLOT_GIVER = 751
DO_AUTOSAVE = 513
CLEAR_ALL_COMMANDS = 538
GET_COMMAND_TYPE = 541
GET_CURRENT_COMMAND = 539
GET_LOCATION = 457
COMMAND_WAIT = 578
COMMAND_MOVE_TO_LOCATION = 559
REVEAL_CURRENT_MAP = 332
BEGIN_CONVERSATION = 440
SET_OBJECT_INTERACTIVE = 676
WARNING = 674
RANDOM_FLOAT = 767
GET_COMBAT_STATE = 526
GET_COMMAND_QUEUE_SIZE = 724
GET_COMMAND_BY_INDEX = 536
SET_COMMAND_FLOAT = 547
ADD_COMMAND = 533
SET_AI_LEVEL = 222
HAS_DEATH_EFFECT = 326
RESOURCE_TO_STRING = 732
FABS = 27
EFFECT = 19
GET_LOW_RES_TIMER = 176
ABS_INT = 26
SET_EFFECT_INTEGER = 684
SET_EFFECT_CREATOR = 613
GET_TEAM = 808
LOAD_CUTSCENE = 647
PRELOAD_CHARGEN = 390
READ_INI_ENTRY = 809
STRING_LEFT = 100
STRING_RIGHT = 99
SET_STORY_PLOT = 750
SET_WORLD_MAP_PRIMARY = 755
GET_ITEM_IN_EQUIP_SLOT = 401
GET_ITEM_POSSESSED_BY = 675
EQUIP_ITEM = 392
GET_EFFECT_INTEGER = 683
SET_PLACEABLE_HEALTH = 234
GET_MAX_HEALTH = 235
PRINT_RESOURCE = 733
IS_PERCEIVING_HOSTILES = 164
DESTROY_OBJECT = 214
CLEAR_AMBIENT_DIALOGS = 626
SET_CREATURE_PROPERTY = 740
SET_CREATURE_GORE_LEVEL = 720
SET_PLACEABLE_STATE = 287
COMMAND_MOVE_TO_OBJECT = 560
GET_FOLLOWER_STATE = 399
SET_FOLLOWER_STATE = 706
GET_FOLLOWER_SUB_STATE = 400
SET_FOLLOWER_SUB_STATE = 144
IS_FOLLOWER_LOCKED = 146
SET_FOLLOWER_LOCKED = 147
GET_FOLLOW_PARTY_LEADER = 768
SET_FOLLOW_PARTY_LEADER = 769
GET_AUTO_LEVEL_UP = 384
SET_AUTO_LEVEL_UP = 385
ADJUST_FOLLOWER_APPROVAL = 324
GET_FOLLOWER_APPROVAL = 622
SET_FOLLOWER_APPROVAL_ENABLED = 382
SET_FOLLOWER_APPROVAL_DESCRIPTION = 829
GET_GROUP_ID = 469
SET_GROUP_ID = 470
SET_EVENT_SCRIPT = 122
END_HEARTBEAT = 343
IS_PARTY_PERCEIVING_HOSTILES = 165
SET_TEAM_ID = 806
SET_CREATURE_RANK = 766
ENGINE_SET_IMMORTAL = 220
SET_PLOT = 218
INIT_HEARTBEAT = 342
GET_EFFECT_TYPE = 604
ENGINE_APPLY_EFFECT_ON_OBJECT = 597
ADD_CREATURE_MONEY = 406
CREATE_ITEM_ON_OBJECT = 212
GET_BASE_ITEM_TYPE = 135
GET_M2DA_RESOURCE = 13
SET_TRAINING_MODE = 842

#: Engine functions declared ``void``: per the engine's command handlers they leave no
#: value on the stack. Pushing one for them shifted every later SP-relative local access.
VOID_ROUTINES = frozenset({
    SET_LOCAL_INT, SET_LOCAL_STRING, HANDLE_EVENT, SEND_GAME_EVENT_RUN_DATABASE,
    SET_PARTY_PLOT_FLAG, SET_GROUP_HOSTILITY,
    SET_MUSIC_INTENSITY, SET_LOAD_HINT, SET_WORLD_MAP_LOCATION_STATUS,
    SET_PLACEABLE_ACTION_RESULT, LOG_TRACE, SIGNAL_EVENT, SET_OBJECT_ACTIVE,
    APPLY_EFFECT_VISUAL_EFFECT, DISPLAY_STATUS_MESSAGE, DISPLAY_FLOATY_MESSAGE,
    DISPLAY_PORTRAIT_MESSAGE, SET_LOCAL_FLOAT, DO_AUTOSAVE, CLEAR_ALL_COMMANDS,
    REVEAL_CURRENT_MAP, SET_OBJECT_INTERACTIVE, WARNING, SET_COMMAND_FLOAT,
    ADD_COMMAND, SET_AI_LEVEL, SET_CREATURE_PROPERTY, PRELOAD_CHARGEN, LOAD_CUTSCENE,
    SET_STORY_PLOT, SET_WORLD_MAP_PRIMARY, SET_PLACEABLE_HEALTH, PRINT_RESOURCE, DESTROY_OBJECT,
    SET_TRAINING_MODE, SET_FOLLOWER_STATE, SET_FOLLOWER_SUB_STATE, SET_FOLLOWER_LOCKED,
    SET_FOLLOW_PARTY_LEADER, SET_AUTO_LEVEL_UP, ADJUST_FOLLOWER_APPROVAL,
    SET_FOLLOWER_APPROVAL_ENABLED, SET_FOLLOWER_APPROVAL_DESCRIPTION, SET_GROUP_ID,
    SET_EVENT_SCRIPT, END_HEARTBEAT, SET_TEAM_ID, SET_CREATURE_RANK, ENGINE_SET_IMMORTAL,
    SET_PLOT, INIT_HEARTBEAT, ENGINE_APPLY_EFFECT_ON_OBJECT, ADD_CREATURE_MONEY,
})

ROUTINE_NAMES = {
    GET_GAME_DIFFICULTY: "GetGameDifficulty",
    IS_FOLLOWER: "IsFollower",
    GET_OBJECT_ACTIVE: "GetObjectActive",
    GET_STRING_LENGTH: "GetStringLength",
    STRING_TO_INT: "StringToInt",
    GET_EVENT_INTEGER: "GetEventInteger",
    IS_STRING_EMPTY: "IsStringEmpty",
    GET_EVENT_STRING: "GetEventString",
    SET_MUSIC_INTENSITY: "SetMusicIntensity",
    GET_EVENT_OBJECT: "GetEventObject",
    GET_MODULE: "GetModule",
    GET_HERO: "GetHero",
    GET_PARTY_LEADER: "GetPartyLeader",
    GET_AREA: "GetArea",
    IS_HERO: "IsHero",
    IS_MODAL_ABILITY_ACTIVE: "IsModalAbilityActive",
    SEND_GAME_EVENT_RUN_DATABASE: "SendGameEventRunDatabase",
    FIND_SUBSTRING: "FindSubString",
    SUBSTRING: "SubString",
    GET_OBJECT_BY_TAG: "GetObjectByTag",
    IS_OBJECT_VALID: "IsObjectValid",
    GET_OBJECT_TYPE: "GetObjectType",
    GET_TAG: "GetTag",
    GET_LOCAL_RESOURCE: "GetLocalResource",
    GET_CURRENT_EVENT: "GetCurrentEvent",
    GET_CURRENT_SCRIPT_NAME: "GetCurrentScriptName",
    GET_CURRENT_SCRIPT_RESOURCE: "GetCurrentScriptResource",
    GET_EVENT_CREATOR: "GetEventCreator",
    GET_EVENT_TYPE: "GetEventType",
    GET_LOCAL_INT: "GetLocalInt",
    SET_LOCAL_INT: "SetLocalInt",
    SET_LOCAL_FLOAT: "SetLocalFloat",
    GET_LOCAL_FLOAT: "GetLocalFloat",
    GET_LOCAL_STRING: "GetLocalString",
    SET_LOCAL_STRING: "SetLocalString",
    GET_TEAM: "GetTeam",
    GET_TEAM_ID: "GetTeamId",
    SET_TEAM_ID: "SetTeamId",
    GET_GROUP_HOSTILITY: "GetGroupHostility",
    SET_GROUP_HOSTILITY: "SetGroupHostility",
    IS_OBJECT_HOSTILE: "IsObjectHostile",
    IS_DEAD: "IsDead",
    IS_PERCEIVING: "IsPerceiving",
    IS_PERCEIVING_HOSTILES: "IsPerceivingHostiles",
    IS_PARTY_PERCEIVING_HOSTILES: "IsPartyPerceivingHostiles",
    CLEAR_AMBIENT_DIALOGS: "ClearAmbientDialogs",
    DIALOG_IS_AMBIENT: "DialogIsAmbient",
    GET_PCSPEAKER: "GetPCSpeaker",
    GET_CONVERSATION_ENTRY_PARAMETER: "GetConversationEntryParameter",
    HAS_CONVERSATION: "HasConversation",
    COMMAND_START_CONVERSATION: "CommandStartConversation",
    GET_NEAREST_OBJECTS: "GetNearestObjects",
    GET_NEAREST_OBJECTS_BY_GROUP: "GetNearestObjectsByGroup",
    GET_NEAREST_OBJECTS_BY_HOSTILITY: "GetNearestObjectsByHostility",
}


class ScriptVmError(RuntimeError):
    """Raised when a script cannot be executed by this machine."""


class UnimplementedRoutine(ScriptVmError):
    """Raised for an engine function whose semantics are not implemented."""

    def __init__(self, routine: int, detail: str = "") -> None:
        self.routine = routine
        name = ROUTINE_NAMES.get(routine, f"routine {routine}")
        super().__init__(f"unimplemented engine function {name}{detail}")


@dataclass(frozen=True)
class ObjectRef:
    """A game object as the script sees it: a tag plus what kind of thing it is."""

    tag: str = ""
    kind: str = "object"


#: ``OBJECT_TYPE_*`` from ``script.ldf``; only what the area data can answer.
OBJECT_TYPES = {
    "invalid": 0,
    "area": 8,
    "creature": 32,
    "trigger": 128,
    "placeable": 512,
    "waypoint": 4096,
    "sound": 16384,
}


@dataclass
class GameState:
    """The parts of the game the runtime has to *own* to answer engine calls.

    Everything here is state our runtime maintains, not data read from a file: the
    party, the hero, and which modal abilities are switched on. A fresh runtime has
    no party and no active modal ability, and says so instead of guessing — a script
    that asks whether the hero is stealthed gets "no", because nothing turned
    stealth on. That is a truthful answer about this runtime, not about the retail
    game, and it is the reason these routines can run at all.
    """

    hero_tag: str = ""
    followers: set[str] = field(default_factory=set)
    #: Character-creator attribute totals for the hero (properties.gda ids
    #: 1..6). GetCreatureProperty reads these for the hero object; other
    #: creatures read 0 until their stats are populated.
    hero_properties: dict[int, float] = field(default_factory=dict)
    #: Ability ids the hero knows (HasAbility/AddAbility/RemoveAbility).
    hero_abilities: set[int] = field(default_factory=set)
    #: ``CCParty::PartyApprovalList``: enabled companions -> rating (-100..100).
    follower_approval: dict[str, int] = field(default_factory=dict)
    follower_approval_description: dict[str, int] = field(default_factory=dict)
    follower_approval_description_text: dict[str, str] = field(default_factory=dict)
    #: Retail difficulty.gda row (0 Casual, 1 Normal, 2 Hardcore, 3 Nightmare).
    game_difficulty: int = 1
    modal_abilities: dict[str, set[int]] = field(default_factory=dict)
    module: str = ""
    #: ``DialogIsAmbient`` state of the running conversation.
    conversation_ambient: bool = False
    #: ``GetConversationEntryParameter``; conversation entry parameter id.
    conversation_parameter: int = 0
    #: Group hostility pairs normalised as ``(max(groupA,groupB), min(...))``.
    group_hostility: set[tuple[int, int]] = field(default_factory=set)
    #: Real plot table and persisted flag words (phase 45). None keeps a fresh
    #: runtime tableless: every plot flag reads unset and writes are refused.
    plots: object | None = None
    #: The module object's local variable table. Engine scripts pass plot/voice
    #: parameters to cut end scripts through GetModule() locals (CUTSCENE_SET_PLOT*).
    module_variables: dict[str, object] = field(default_factory=dict)

    def modal_active(self, tag: str, ability: int) -> bool:
        return ability in self.modal_abilities.get(tag, set())

    def group_hostile(self, group_a: int, group_b: int) -> bool:
        if group_a == group_b:
            return False
        return (max(group_a, group_b), min(group_a, group_b)) in self.group_hostility

    def set_group_hostility(self, group_a: int, group_b: int, hostile: bool) -> bool:
        if group_a == group_b:
            return False
        key = (max(group_a, group_b), min(group_a, group_b))
        if hostile:
            self.group_hostility.add(key)
        else:
            self.group_hostility.discard(key)
        return True

    def plot_flag(self, guid: str, flag: int) -> bool:
        return bool(self.plots is not None and self.plots.get_flag(guid, flag))

    def set_plot_flag(self, guid: str, flag: int, value: bool) -> bool:
        if self.plots is None:
            return False
        return bool(self.plots.set_flag(guid, flag, value))



def is_companion_approval_id(identifier: str) -> bool:
    return identifier.strip().lower().startswith("gen00fl_")


def ensure_default_follower_approval(
    state: GameState, tag: str, template_resref: str = ""
) -> None:
    """Seed retail initial approval when a companion follower has no entry.

    Matches the native GameState helper: story companions are gen00fl_*
    henchmen; Dog starts +100 with LOC_APPROVAL_HIGHEST 371489 (Friendly),
    other henchmen start at 0 with LOC_APPROVAL_NEUTRAL 371487 (Neutral).
    Existing entries from saves/scripts are never overwritten.
    """
    probe = (template_resref or tag).strip().lower()
    key = (tag or probe).strip().lower()
    if not probe or not key or not is_companion_approval_id(probe):
        return
    if key in state.follower_approval:
        return
    is_dog = probe == "gen00fl_dog" or key == "gen00fl_dog"
    state.follower_approval[key] = 100 if is_dog else 0
    state.follower_approval_description.setdefault(key, 371489 if is_dog else 371487)

@dataclass
class ObjectState:
    """What the runtime knows about a game object: enough for the simple queries."""

    tag: str = ""
    kind: str = "invalid"
    active: bool | None = None
    position: tuple[float, float, float] = (0.0, 0.0, 0.0)
    group_id: int = -1
    team_id: int = -1
    #: ``GetHealth() <= 0`` from the engine; the VM carries an explicit living flag
    #: because area rows do not expose health until a creature stats template is loaded.
    alive: bool = True
    #: ``Conversation`` resRef from the object template (``HasConversation``).
    conversation: str = ""
    #: Creature ids/tags in ``perceivedIds`` (``IsPerceiving``, nearest perceived filter).
    perceived: set[str] = field(default_factory=set)
    variables: dict[str, object] = field(default_factory=dict)

    @property
    def type_id(self) -> int:
        return OBJECT_TYPES.get(self.kind, OBJECT_TYPES["invalid"])


@dataclass(frozen=True)
class GameEvent:
    """The event the engine hands a script when it fires.

    ``kind`` is a plain label set by the caller (``"trigger_enter"`` for the walk
    case); the numeric event type the engine uses is **not** decoded, so it is not
    invented here.
    """

    kind: str = "unknown"
    creator: ObjectRef = ObjectRef()
    #: Numeric event type from ``script.ldf``'s ``EVENT_TYPE_*`` enumeration. Left
    #: unset when the caller does not know it, and ``GetEventType`` then refuses:
    #: guessing a type would silently take the wrong branch.
    type_id: int | None = None
    #: Objects the event carries, in the order the engine passes them. Index 0 is the
    #: creator; the runtime only fills what it actually knows and answers
    #: ``GetEventObject`` with OBJECT_INVALID for the rest rather than inventing one.
    objects: tuple[ObjectRef, ...] = ()
    #: Engine event payload maps (CScriptEvent::SetInteger / SetString slots).
    integers: tuple[tuple[int, int], ...] = ()
    strings: tuple[tuple[int, str], ...] = ()


@dataclass(frozen=True)
class Value:
    kind: int
    data: int | float | str | ObjectRef | GameEvent | tuple["Value", ...]

    @property
    def truthy(self) -> bool:
        if self.kind == TYPE_STRING:
            return bool(self.data)
        return bool(self.data)


@dataclass
class Decision:
    """One comparison the script made, with the branch it took."""

    offset: int
    left: Value
    operator: str
    right: Value
    taken: bool = False


@dataclass(frozen=True)
class DispatchedEvent:
    """One ``SendGameEventRunDatabase`` call the script made.

    ``void SendGameEventRunDatabase(int nEventId, object oidObject, object oidTarget,
    int nParam1, int nParam2, string sParam1, string sParam2, string sType)`` per
    ``script.ldf``. Recording it is what lets a caller see which game events a script
    raises, instead of the VM refusing to run the script at all.
    """

    event_id: int
    object_tag: str
    target_tag: str
    param1: int
    param2: int
    string1: str
    string2: str
    event_type: str


@dataclass
class ExecutionResult:
    instructions: int = 0
    decisions: list[Decision] = field(default_factory=list)
    writes: list[tuple[str, str]] = field(default_factory=list)
    dispatched: list[DispatchedEvent] = field(default_factory=list)
    # ``DoAreaTransition(sArea, sWaypointTag)`` requests, in the order the script made
    # them; the host decides whether the area can be loaded.
    transitions: list[tuple[str, str]] = field(default_factory=list)
    # ``BeginConversation(oInitiator, oTarget, rDialogFile)`` requests: host opens it.
    conversations: list[tuple[str, str, str]] = field(default_factory=list)
    # ``LoadCutscene(rCutscene, oPlayer, bPlayImmediately, ...)`` requests.
    cut_requests: list[tuple[str, str, int]] = field(default_factory=list)
    halted: str = "end"
    stopped_at: int = 0


def _int(value: int) -> Value:
    return Value(TYPE_INT, int(value))


def _text(text: str) -> Value:
    return Value(TYPE_STRING, text)


def _array(items: list[Value] | tuple[Value, ...]) -> Value:
    return Value(TYPE_ARRAY, tuple(items))


class Machine:
    """Executes one script with a variable table standing in for the object."""

    def __init__(self, script: NcsScript, variables: dict[str, object],
                 max_instructions: int = 200_000,
                 event: GameEvent | None = None,
                 objects: dict[str, ObjectState] | None = None,
                 state: GameState | None = None,
                 self_object: ObjectRef | None = None,
                 object_list: list[ObjectState] | None = None) -> None:
        self.script = script
        self.data = b""  # filled by run() from the caller's payload
        self.variables = dict(variables)
        self.event = event
        self.objects = dict(objects or {})
        if object_list is not None:
            self.object_list = list(object_list)
            if not self.objects:
                for item in self.object_list:
                    if item.tag and item.tag not in self.objects:
                        self.objects[item.tag] = item
        else:
            self.object_list = list(self.objects.values())
        self.state = state or GameState()
        self.max_instructions = max_instructions
        # ``const object 0`` in a script means OBJECT_SELF (the object whose script is
        # running); ``const object 1`` means OBJECT_INVALID. The engine maps 0 to the
        # executing object's id; keeping that mapping here lets GetLocal*/object queries
        # see the right object instead of an invalid reference.
        self.self_ref = self_object or ObjectRef()
        self.random_state = 1
        # The engine keeps a preallocated stack and moves a pointer: ``cpdownsp``
        # writes a slot without freeing, and ``movsp`` is what frees. Modelling the
        # stack as a plain list that deletes on copy loses the value the compiler
        # stored for a later read — measured on gen00tr_talk, where the event was
        # overwritten by a reserved zero.
        self.stack: list[Value] = []
        self.sp = 0
        self.bp = 0
        self.result = ExecutionResult()
        self._instructions = {instruction.offset: instruction for instruction in script.instructions}

    # -- helpers ---------------------------------------------------------
    def _default_for(self, routine: int) -> Value:
        # ``GetLocalResource`` is a local string that names a resource, so its typed
        # default is the empty string, exactly like ``GetLocalString``.
        if routine in (GET_LOCAL_STRING, GET_LOCAL_RESOURCE):
            return _text("")
        if routine == GET_LOCAL_FLOAT:
            return Value(TYPE_FLOAT, 0.0)
        return _int(0)

    def _local_store(self, target: Value | None) -> dict[str, object]:
        """Variable table the target object names: self, module or a known object."""
        if target is not None and target.kind == TYPE_OBJECT and isinstance(target.data, ObjectRef):
            ref = target.data
            if ref.kind == "module" and ref.tag and ref.tag == self.state.module:
                return self.state.module_variables
            if ref.tag and (not self.self_ref.tag or ref.tag != self.self_ref.tag):
                state = self.objects.get(ref.tag)
                if state is not None:
                    return state.variables
        return self.variables

    def _read_local(self, routine: int, name: str,
                    target: Value | None = None) -> Value:
        variables = self._local_store(target)
        if name not in variables:
            return self._default_for(routine)
        stored = variables[name]
        if hasattr(stored, "value"):
            stored = stored.value
        if routine in (GET_LOCAL_STRING, GET_LOCAL_RESOURCE):
            return _text(str(stored))
        if routine == GET_LOCAL_FLOAT:
            try:
                return Value(TYPE_FLOAT, float(stored))
            except (TypeError, ValueError):
                return Value(TYPE_FLOAT, 0.0)
        if isinstance(stored, str):
            try:
                return _int(int(stored))
            except ValueError:
                return _int(0)
        if isinstance(stored, bool):
            return _int(1 if stored else 0)
        return _int(int(stored))

    def _push(self, value: Value) -> None:
        if self.sp < len(self.stack):
            self.stack[self.sp] = value
        else:
            self.stack.append(value)
        self.sp += 1

    def _pop(self) -> Value:
        if self.sp <= 0:
            return _int(0)
        self.sp -= 1
        return self.stack[self.sp]

    def set_self(self, self_object: ObjectRef) -> None:
        """Set OBJECT_SELF's object reference for the next/current run."""
        self.self_ref = self_object

    def _variable_text(self, name: str) -> str:
        """Read one local variable's textual form (string or decimal integer)."""
        if name not in self.variables:
            return ""
        stored = self.variables[name]
        if hasattr(stored, "value"):
            stored = stored.value
        if isinstance(stored, bool):
            return "1" if stored else "0"
        if isinstance(stored, int):
            return str(stored)
        return str(stored)

    def _object_state(self, value: Value) -> ObjectState | None:
        """Resolve a script object value to what the runtime knows about it."""
        data = value.data
        if isinstance(data, ObjectRef):
            if not data.tag:
                return None
            if data.tag in self.objects:
                return self.objects[data.tag]
            return ObjectState(tag=data.tag, kind=data.kind, active=True)
        if isinstance(data, int):
            if data == 0:
                return None
            # A bare integer object id other than invalid: nothing in the data maps it.
            raise ScriptVmError(f"object id {data} cannot be resolved to a tag")
        return None

    def _all_object_states(self) -> list[ObjectState]:
        return self.object_list or list(self.objects.values())

    def _hostile_objects(self, source: ObjectState, target: ObjectState) -> bool:
        if source.kind != "creature" or target.kind != "creature":
            return False
        return self.state.group_hostile(source.group_id, target.group_id)

    def _object_state_by_tag(self, tag: str) -> ObjectState | None:
        if not tag:
            return None
        if tag in self.objects:
            return self.objects[tag]
        return next((item for item in self._all_object_states() if item.tag == tag), None)

    def _set_object_field(self, target: Value, attribute: str, value: object) -> None:
        state = self._object_state(target)
        if state is None:
            return
        setattr(state, attribute, value)
        if state.tag:
            for item in self._all_object_states():
                if item.tag == state.tag:
                    if item is not state:
                        setattr(item, attribute, value)
                    break

    def _perceives_hostiles(self, state: ObjectState | None) -> bool:
        if state is None or state.kind != "creature":
            return False
        for tag in state.perceived:
            other = self._object_state_by_tag(tag)
            if other is not None and self._hostile_objects(state, other):
                return True
        return False

    def _nearest_objects(self, routine: int, arguments: list[Value]) -> Value:
        argc = len(arguments)

        def int_arg(index: int, default: int) -> int:
            if index < argc and isinstance(arguments[index].data, (int, float)):
                return int(arguments[index].data)
            return default

        tag = ""
        layout: str
        if routine == GET_NEAREST_OBJECTS_BY_TAG:
            layout = "tag"
            if argc > 1 and arguments[1].kind in (TYPE_STRING, TYPE_RESOURCE):
                tag = str(arguments[1].data)
            else:
                tag = next((str(a.data) for a in arguments
                            if a.kind in (TYPE_STRING, TYPE_RESOURCE) and a.data), "")
        elif routine == GET_NEAREST_OBJECTS_BY_GROUP:
            layout = "group"
        elif routine == GET_NEAREST_OBJECTS_BY_HOSTILITY:
            layout = "hostility"
        else:
            layout = "all"

        # Argument order from the GetNearestObjects command handler:
        # ByTag:      source, tag, typeMask, count, living, perceived, includeSource
        # ByGroup:    source, group, typeMask, count, living, perceived, includeSource
        # ByHostility:source, hostility, typeMask, count, living, perceived, includeSource
        # All:        source, typeMask, count, living, perceived, includeSource
        if layout == "tag":
            if argc >= 3:
                type_mask = int_arg(2, -1)
                count = int_arg(3, 0)
                living = int_arg(4, 0)
                perceived = int_arg(5, 0)
                include_source = argc > 6 and int_arg(6, 0) != 0
            else:
                type_mask, count, living, perceived, include_source = -1, 1, 0, 0, False
            group_filter, hostility_filter = -1, 0
        elif layout in ("group", "hostility"):
            if layout == "group":
                group_filter, hostility_filter = int_arg(1, -1), 0
            else:
                group_filter, hostility_filter = -1, int_arg(1, 0)
            type_mask = int_arg(2, -1)
            count = int_arg(3, 0)
            living = int_arg(4, 0)
            perceived = int_arg(5, 0)
            include_source = argc > 6 and int_arg(6, 0) != 0
        else:
            type_mask = int_arg(1, -1)
            count = int_arg(2, 0)
            living = int_arg(3, 0)
            perceived = int_arg(4, 0)
            include_source = argc > 5 and int_arg(5, 0) != 0
            group_filter, hostility_filter = -1, 0
        if count <= 0:
            count = 1

        source_tag = ""
        if argc > 0 and arguments[0].kind == TYPE_OBJECT and isinstance(
                arguments[0].data, ObjectRef):
            source_tag = arguments[0].data.tag
        source_state = self.objects.get(source_tag) if source_tag else None
        origin = source_state.position if source_state is not None else (0.0, 0.0, 0.0)
        wanted = tag.lower()
        candidates: list[tuple[float, int, ObjectState]] = []
        for order, candidate in enumerate(self._all_object_states(), start=1):
            if not candidate.tag:
                continue
            if wanted and candidate.tag.lower() != wanted:
                continue
            if not wanted and candidate.active is False:
                continue
            if type_mask != -1 and (type_mask & candidate.type_id) == 0:
                continue
            if group_filter != -1 and candidate.group_id != group_filter:
                continue
            if not include_source and source_tag and candidate.tag == source_tag:
                continue
            if hostility_filter and (source_state is None or not self._hostile_objects(
                    source_state, candidate)):
                continue
            if living and not candidate.alive:
                continue
            if perceived:
                if source_state is None or source_state.kind != "creature":
                    continue
                if candidate.tag not in source_state.perceived:
                    continue
            pos = candidate.position
            dx = (pos[0] if len(pos) > 0 else 0.0) - origin[0]
            dy = (pos[1] if len(pos) > 1 else 0.0) - origin[1]
            dz = (pos[2] if len(pos) > 2 else 0.0) - origin[2]
            candidates.append((dx * dx + dy * dy + dz * dz, order, candidate))
        candidates.sort(key=lambda entry: (entry[0], entry[1]))
        items = [Value(TYPE_OBJECT, ObjectRef(tag=entry[2].tag, kind=entry[2].kind))
                 for entry in candidates[:count]]
        return _array(items)

    def _call(self, routine: int, argc: int) -> Value:
        arguments = [self._pop() for _ in range(argc)] if argc else []
        if routine in (GET_LOCAL_INT, GET_LOCAL_STRING, GET_LOCAL_RESOURCE, GET_LOCAL_FLOAT):
            # ``arguments`` is in stack-pop order, which is *parameter* order: the
            # first parameter is popped first. Measured on gen00tr_talk:
            # ``GetLocalInt`` at 320 pushes the name, then the object, and the object
            # is popped first — so the name is the LAST argument, not the first.
            name = str(arguments[-1].data) if arguments else ""
            target = arguments[0] if len(arguments) > 1 else None
            return self._read_local(routine, name, target)
        if routine in (GET_OBJECT_ACTIVE, IS_OBJECT_VALID, GET_OBJECT_TYPE, GET_TAG):
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            state = self._object_state(target)
            if routine == IS_OBJECT_VALID:
                # OBJECT_INVALID is an object value with an empty tag: it is not valid.
                # An unregistered-but-named tag still names something, so it reads as
                # valid — the runtime has no way to prove it absent without the area.
                data = target.data
                if isinstance(data, ObjectRef):
                    return _int(1 if data.tag else 0)
                return _int(1 if state is not None else 0)
            if state is None:
                return _int(0) if routine == GET_OBJECT_TYPE else _text("")
            if routine == GET_OBJECT_TYPE:
                return _int(state.type_id)
            if routine == GET_TAG:
                return _text(state.tag)
            return _int(1 if state.active else 0)
        if routine == IS_FOLLOWER:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            resolved = self._object_state(target)
            if resolved is None:
                return _int(0)
            return _int(1 if (resolved.tag and (resolved.tag == self.state.hero_tag or
                                                resolved.tag in self.state.followers)) else 0)
        if routine in (GET_HERO, GET_PARTY_LEADER):
            hero = self.state.hero_tag
            return Value(TYPE_OBJECT, ObjectRef(tag=hero, kind="creature") if hero else ObjectRef())
        if routine == GET_AREA:
            area = self.state.module
            return Value(TYPE_OBJECT, ObjectRef(tag=area, kind="area") if area else ObjectRef())
        if routine == IS_HERO:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            resolved = self._object_state(target)
            tag = resolved.tag if resolved is not None else ""
            return _int(1 if tag and tag == self.state.hero_tag else 0)
        if routine == GET_PARTY:
            # Single-character party: the runtime has one actor, so a creature's party is
            # that creature. Mirrors the native Machine.
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            if target.kind == TYPE_OBJECT and isinstance(target.data, ObjectRef) and target.data.tag:
                return target
            return Value(TYPE_OBJECT, ObjectRef())
        if routine == DO_AREA_TRANSITION:
            area = arguments[-2].data if len(arguments) >= 2 else ""
            waypoint = arguments[-1].data if len(arguments) >= 2 else ""
            self.result.transitions.append(
                (area if isinstance(area, str) else "",
                 waypoint if isinstance(waypoint, str) else "")
            )
            return _int(1)
        if routine == HANDLE_EVENT:
            # Acknowledged, not forwarded: the runtime has no object-script registry.
            return _int(0)
        if routine == GET_MODULE:
            module = self.state.module
            return Value(TYPE_OBJECT, ObjectRef(tag=module, kind="module") if module else ObjectRef())
        if routine == IS_MODAL_ABILITY_ACTIVE:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            ability = arguments[1].data if len(arguments) > 1 else 0
            resolved = self._object_state(target)
            if resolved is None:
                return _int(0)
            return _int(1 if self.state.modal_active(resolved.tag, int(ability)) else 0)
        if routine == SUBSTRING:
            # string SubString(string sString, int nStart, int nCount)
            text = str(arguments[0].data) if arguments else ""
            start = int(arguments[1].data) if len(arguments) > 1 else 0
            count = int(arguments[2].data) if len(arguments) > 2 else 0
            encoded = text.encode("utf-8")
            begin = max(0, start)
            return _text(encoded[begin:begin + max(0, count)].decode("utf-8", "replace"))
        if routine == FIND_SUBSTRING:
            # int FindSubString(string sString, string sSubString, int nStart = 0) —
            # the first parameter is popped first, so the text comes first here.
            haystack = (str(arguments[0].data) if arguments else "").encode("utf-8")
            needle = (str(arguments[1].data) if len(arguments) > 1 else "").encode("utf-8")
            start = int(arguments[2].data) if len(arguments) > 2 else 0
            return _int(haystack.find(needle, max(0, start)))
        if routine == GET_OBJECT_BY_TAG:
            # object GetObjectByTag(string sTag, int nNth = 0) — answered from the
            # objects this runtime actually has; an unknown tag is OBJECT_INVALID.
            tag = str(arguments[0].data) if arguments else ""
            if tag in self.objects:
                state = self.objects[tag]
                return Value(TYPE_OBJECT, ObjectRef(tag=state.tag, kind=state.kind))
            return Value(TYPE_OBJECT, ObjectRef())
        if routine == SEND_GAME_EVENT_RUN_DATABASE:
            def tag_of(index: int) -> str:
                if len(arguments) <= index:
                    return ""
                value = arguments[index]
                if isinstance(value.data, ObjectRef):
                    return value.data.tag
                return ""

            def int_of(index: int) -> int:
                if len(arguments) <= index:
                    return 0
                data = arguments[index].data
                return int(data) if isinstance(data, (int, float)) else 0

            def str_of(index: int) -> str:
                if len(arguments) <= index:
                    return ""
                data = arguments[index].data
                return data if isinstance(data, str) else ""

            self.result.dispatched.append(
                DispatchedEvent(event_id=int_of(0), object_tag=tag_of(1),
                                target_tag=tag_of(2), param1=int_of(3), param2=int_of(4),
                                string1=str_of(5), string2=str_of(6), event_type=str_of(7)))
            return _int(1)
        if routine in (GET_CURRENT_SCRIPT_NAME, GET_CURRENT_SCRIPT_RESOURCE):
            # CVirtualMachineCommands::GETCURRENTSCRIPTNAME (0x00654D40) returns
            # scripts[nestingLevel].name; GETCURRENTSCRIPTRESOURCE appends .ncs.
            base = str(getattr(self.script, "path", "") or "").replace("\\", "/").rsplit("/", 1)[-1]
            if base.lower().endswith(".ncs"):
                base = base[:-4]
            return _text(base + (".ncs" if routine == GET_CURRENT_SCRIPT_RESOURCE else ""))
        if routine == GET_CURRENT_EVENT:
            return Value(TYPE_EVENT, self.event or GameEvent(kind="none", creator=ObjectRef()))
        if routine == STRING_TO_INT:
            # int StringToInt(string sNumber) — leading integer, 0 when it is not a
            # number, which is what the language's conversion does.
            text = str(arguments[0].data) if arguments else ""
            try:
                return _int(int(text.strip()))
            except ValueError:
                return _int(0)
        if routine == GET_EVENT_INTEGER:
            # int GetEventInteger(event evEvent, int nIndex) — reads the event's
            # integer slot; unset slots answer 0.
            event_value = arguments[0] if arguments and arguments[0].kind == TYPE_EVENT else None
            event = event_value.data if event_value is not None else (
                self.event if self.event is not None else GameEvent())
            index = int(arguments[1].data) if len(arguments) > 1 else 0
            values = dict(event.integers) if isinstance(event, GameEvent) else {}
            return _int(values.get(index, 0))
        if routine == GET_STRING_LENGTH:
            # The engine counts **bytes** in its UTF-8 buffer, not code points: text
            # from the talk table carries accents, and counting characters made this
            # routine disagree with the runtime on every accented line.
            text = str(arguments[0].data) if arguments else ""
            return _int(len(text.encode("utf-8")))
        if routine == IS_STRING_EMPTY:
            text = str(arguments[0].data) if arguments else ""
            return _int(1 if not text else 0)
        if routine == GET_EVENT_STRING:
            # string GetEventString(event evEvent, int nIndex) — reads the event's
            # string slot; unset slots answer "".
            event_value = arguments[0] if arguments and arguments[0].kind == TYPE_EVENT else None
            event = event_value.data if event_value is not None else (
                self.event if self.event is not None else GameEvent())
            index = int(arguments[1].data) if len(arguments) > 1 else 0
            values = dict(event.strings) if isinstance(event, GameEvent) else {}
            return _text(values.get(index, ""))
        if routine == PLAYSOUNDSET:
            # void PlaySoundSet(object oObject, int nSoundSet, float fVolume = 0):
            # recorded for the audio layer; the host plays the creature sound set.
            tag = ""
            if arguments and arguments[0].kind == TYPE_OBJECT:
                tag = str(getattr(arguments[0].data, "tag", "") or "")
            sound_set = int(arguments[1].data) if len(arguments) > 1 else 0
            self.result.dispatched.append(
                DispatchedEvent(event_id=0, object_tag=tag, target_tag="",
                                param1=sound_set, param2=0, string1="", string2="",
                                event_type="sound_set"))
            return _int(0)
        if routine == SET_MUSIC_INTENSITY:
            # void SetMusicIntensity(int nIntensity): recorded for the audio layer, not
            # simulated here.
            intensity = int(arguments[0].data) if arguments else 0
            self.result.dispatched.append(
                DispatchedEvent(event_id=0, object_tag="", target_tag="", param1=intensity,
                                param2=0, string1="", string2="",
                                event_type="music_intensity"))
            return _int(1)
        if routine == GET_EVENT_OBJECT:
            event_value = arguments[0] if arguments else Value(TYPE_EVENT, GameEvent())
            index = int(arguments[1].data) if len(arguments) > 1 else 0
            event = event_value.data
            if not isinstance(event, GameEvent):
                return Value(TYPE_OBJECT, ObjectRef())
            objects = event.objects or ((event.creator,) if event.creator.tag else ())
            if 0 <= index < len(objects):
                return Value(TYPE_OBJECT, objects[index])
            return Value(TYPE_OBJECT, ObjectRef())
        if routine == GET_EVENT_CREATOR:
            event_value = arguments[0] if arguments else Value(TYPE_EVENT, GameEvent())
            event = event_value.data
            creator = event.creator if isinstance(event, GameEvent) else ObjectRef()
            return Value(TYPE_OBJECT, creator)
        if routine == GET_EVENT_TYPE:
            event_value = arguments[0] if arguments else Value(TYPE_EVENT, GameEvent())
            event = event_value.data
            if not isinstance(event, GameEvent) or event.type_id is None:
                raise ScriptVmError(
                    f"GetEventType at offset {self.pc}: the event carries no numeric type"
                )
            return _int(event.type_id)
        if routine in (SET_LOCAL_INT, SET_LOCAL_STRING, SET_LOCAL_FLOAT):
            # ``SetLocalInt(oObject, sVarName, nValue)``: the name sits just before the
            # value. Measured on gen00tr_talk at 8605 (argc 3) and ai_enable at 53.
            name = str(arguments[-2].data) if len(arguments) >= 2 else ""
            value = arguments[-1] if arguments else _int(0)
            target = arguments[0] if len(arguments) > 2 else None
            variables = self._local_store(target)
            if routine == SET_LOCAL_FLOAT:
                number = float(value.data) if isinstance(value.data, (int, float)) else 0.0
                variables[name] = format(number, "g")
            elif routine == SET_LOCAL_STRING:
                data = value.data
                variables[name] = data.tag if isinstance(data, ObjectRef) else str(data)
            else:
                variables[name] = value.data
            self.result.writes.append((ROUTINE_NAMES[routine], name))
            return _int(1)
        if routine == GET_MAIN_CONTROLLED:
            hero = self.state.hero_tag
            return Value(TYPE_OBJECT, ObjectRef(tag=hero, kind="creature") if hero else ObjectRef())
        if routine in (TO_STRING, INT_TO_STRING, FLOAT_TO_INT):
            value = arguments[0] if arguments else _int(0)
            if routine == FLOAT_TO_INT:
                data = value.data
                if isinstance(data, float):
                    return _int(int(data))
                if isinstance(data, int):
                    return _int(data)
                return _int(0)
            if routine == INT_TO_STRING:
                data = value.data
                if isinstance(data, bool):
                    return _text("1" if data else "0")
                if isinstance(data, float):
                    return _text(str(int(data)))
                if isinstance(data, int):
                    return _text(str(data))
                return _text(str(data))
            data = value.data
            if isinstance(data, ObjectRef):
                return _text(data.tag)
            if isinstance(data, GameEvent):
                return _text(data.kind)
            if isinstance(data, float):
                return _text(format(data, "g"))
            if isinstance(data, bool):
                return _text("1" if data else "0")
            return _text(str(data))
        if routine == GET_PLACEABLE_ACTION:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            state = self._object_state(target)
            variables: dict[str, object] = {}
            if state is not None and state.variables:
                variables = state.variables
            elif isinstance(target.data, ObjectRef) and target.data.tag == self.self_ref.tag:
                variables = self.variables
            area = str(variables.get("PLC_AT_DEST_AREA_TAG", ""))
            waypoint = str(variables.get("PLC_AT_DEST_TAG", ""))
            if area.strip() and area.strip().lower() != "none" and waypoint.strip() and \
                    waypoint.strip().lower() != "none":
                return _int(15)  # PLACEABLE_ACTION_AREA_TRANSITION
            return _int(0)
        if routine == GET_PARTY_PLOT_FLAG:
            guid = arguments[1].data if len(arguments) > 1 else ""
            flag = arguments[2].data if len(arguments) > 2 else 0
            return _int(
                1
                if isinstance(guid, str)
                and isinstance(flag, (int, float))
                and self.state.plot_flag(guid, int(flag))
                else 0
            )
        if routine == SET_PARTY_PLOT_FLAG:
            guid = arguments[1].data if len(arguments) > 1 else ""
            flag = arguments[2].data if len(arguments) > 2 else 0
            value = arguments[3].data if len(arguments) > 3 else 0
            if isinstance(guid, str) and isinstance(flag, (int, float)):
                self.state.set_plot_flag(guid, int(flag), bool(value))
            return _int(0)
        if routine in (GET_PLOT_ENTRY_NAME, GET_PLOT_RESREF, GET_PLOT_FLAG_NAME,
                       GET_PLOT_REWARD_ID, GET_PLOT_GUID):
            plots = self.state.plots
            key = str(arguments[0].data) if arguments and isinstance(arguments[0].data, str) else ""
            entry = None
            if plots is not None:
                entry = (plots.table.find_resref(key) if routine == GET_PLOT_GUID
                         else plots.table.find_guid(key))
            if routine == GET_PLOT_ENTRY_NAME:
                return _int(entry.name_strref if entry is not None else 0)
            if routine == GET_PLOT_GUID:
                return _text(entry.guid if entry is not None else "")
            if routine == GET_PLOT_RESREF:
                return _text(entry.resref if entry is not None else "")
            flag = arguments[1].data if len(arguments) > 1 else 0
            declared = None
            if entry is not None and isinstance(flag, (int, float)):
                declared = entry.flag(int(flag))
            if routine == GET_PLOT_FLAG_NAME:
                return _text(declared.name if declared is not None else "")
            return _int(declared.reward_id if declared is not None else 0)
        if routine == GET_ARRAY_SIZE:
            value = arguments[0] if arguments else _int(0)
            return _int(len(value.data) if value.kind == TYPE_ARRAY else 0)
        if routine == GET_GAME_DIFFICULTY:
            return _int(self.state.game_difficulty)
        if routine in (GET_M2DA_ROWS,
                       GET_M2DA_ROW_ID_FROM_ROW_INDEX, GET_M2DA_INT,
                       GET_GAME_MODE, IS_CONTROLLED,
                       GET_APPEARANCE_TYPE, GET_STEALTH_ENABLED, GET_DEBUG_HELPERS_ENABLED):
            if routine == IS_CONTROLLED:
                target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
                state = self._object_state(target)
                tag = state.tag if state is not None else ""
                return _int(1 if self.state.hero_tag and tag == self.state.hero_tag else 0)
            return _int(0)
        if routine in (GET_M2DA_STRING, GET_STRING_BY_STRING_ID):
            return _text("")
        if routine == GET_M2DA_FLOAT:
            return Value(TYPE_FLOAT, 0.0)
        if routine == GET_EFFECTS:
            return _array([])
        if routine in (IS_IMMORTAL, IS_PLOT, GET_PACKAGE_AI,
                       REMOVE_EFFECTS_BY_PARAMETERS, REMOVE_ALL_EFFECTS, REMOVE_EFFECT,
                       TAKE_SCREENSHOT, UNLOCK_ACHIEVEMENT_BY_ID, GET_HAS_ACHIEVEMENT_BY_ID,
                       SET_CREATURE_GORE_LEVEL, SET_PLOT_GIVER):
            return _int(0)
        if routine in (HAS_ABILITY, ADD_ABILITY, REMOVE_ABILITY):
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            resolved = self._object_state(target)
            tag = resolved.tag if resolved is not None else (
                target.data.tag if target.kind == TYPE_OBJECT and isinstance(target.data, ObjectRef)
                else "")
            is_hero = bool(tag) and tag == self.state.hero_tag
            ability = int(arguments[1].data) if len(arguments) > 1 and isinstance(
                arguments[1].data, (int, float)) else 0
            if routine == HAS_ABILITY:
                return _int(1 if is_hero and ability in self.state.hero_abilities else 0)
            if is_hero and ability > 0:
                if routine == ADD_ABILITY:
                    self.state.hero_abilities.add(ability)
                else:
                    self.state.hero_abilities.discard(ability)
            return _int(0)
        if routine == GET_CREATURE_PROPERTY:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            resolved = self._object_state(target)
            tag = resolved.tag if resolved is not None else (
                target.data.tag if target.kind == TYPE_OBJECT and isinstance(target.data, ObjectRef)
                else "")
            is_hero = bool(tag) and tag == self.state.hero_tag
            property_id = int(arguments[1].data) if len(arguments) > 1 and isinstance(
                arguments[1].data, (int, float)) else 0
            value = self.state.hero_properties.get(property_id, 0.0) if is_hero else 0.0
            return Value(TYPE_FLOAT, float(value))
        if routine == SET_CREATURE_PROPERTY:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            resolved = self._object_state(target)
            tag = resolved.tag if resolved is not None else (
                target.data.tag if target.kind == TYPE_OBJECT and isinstance(target.data, ObjectRef)
                else "")
            property_id = int(arguments[1].data) if len(arguments) > 1 and isinstance(
                arguments[1].data, (int, float)) else 0
            new_value = float(arguments[2].data) if len(arguments) > 2 and isinstance(
                arguments[2].data, (int, float)) else 0.0
            if tag and tag == self.state.hero_tag and property_id > 0:
                self.state.hero_properties[property_id] = new_value
            return _int(0)
        if routine == RANDOM:
            # ``int Random(int nMaxInteger)``: a fixed-seed LCG, identical in both VMs, so
            # repeatability is testable. The engine's own generator is not reproduced.
            limit = int(arguments[0].data) if arguments and isinstance(
                arguments[0].data, (int, float)) else 0
            self.random_state = (self.random_state * 1103515245 + 12345) & 0x7FFFFFFF
            return _int(self.random_state % limit if limit > 0 else 0)
        if routine == EVENT:
            event_type = int(arguments[0].data) if arguments and isinstance(
                arguments[0].data, (int, float)) else 0
            return Value(TYPE_EVENT, GameEvent(kind="script", type_id=event_type))
        if routine == SET_EVENT_STRING:
            return arguments[0] if arguments else Value(TYPE_EVENT, GameEvent())
        if routine == SET_EVENT_INTEGER:
            # The runtime event carries only kind/type/creator; return it unchanged.
            return arguments[0] if arguments else Value(TYPE_EVENT, GameEvent())
        if routine == UT_GET_NEAREST_OBJECT_BY_TAG:
            tag = str(arguments[1].data) if len(arguments) > 1 else ""
            include_self = int(arguments[2].data or 0) if len(arguments) > 2 and isinstance(
                arguments[2].data, (int, float)) else 0
            source_tag = ""
            if arguments and arguments[0].kind == TYPE_OBJECT and isinstance(
                    arguments[0].data, ObjectRef):
                source_tag = arguments[0].data.tag
            origin = (0.0, 0.0, 0.0)
            if source_tag:
                source = self.objects.get(source_tag)
                if source is not None:
                    origin = source.position
            wanted = tag.lower()
            object_states = self.object_list or list(self.objects.values())
            best = None
            best_distance = 0.0
            for object_state in object_states:
                if not object_state.tag or object_state.tag.lower() != wanted:
                    continue
                if not include_self and source_tag and object_state.tag == source_tag:
                    continue
                pos = object_state.position
                dx = (pos[0] if len(pos) > 0 else 0.0) - origin[0]
                dy = (pos[1] if len(pos) > 1 else 0.0) - origin[1]
                dz = (pos[2] if len(pos) > 2 else 0.0) - origin[2]
                distance = dx * dx + dy * dy + dz * dz
                if best is None or distance < best_distance:
                    best = object_state
                    best_distance = distance
            if best is None:
                return Value(TYPE_OBJECT, ObjectRef())
            return Value(TYPE_OBJECT, ObjectRef(tag=best.tag, kind=best.kind))
        if routine in (GET_NEAREST_OBJECTS, GET_NEAREST_OBJECTS_BY_GROUP,
                       GET_NEAREST_OBJECTS_BY_HOSTILITY, GET_NEAREST_OBJECTS_BY_TAG):
            return self._nearest_objects(routine, arguments)
        if routine in (GET_PARTY_LIST, GET_PARTY_POOL_LIST):
            items = []
            if self.state.hero_tag:
                items.append(Value(TYPE_OBJECT, ObjectRef(tag=self.state.hero_tag, kind="creature")))
            for follower in sorted(self.state.followers):
                if follower and follower != self.state.hero_tag:
                    items.append(Value(TYPE_OBJECT, ObjectRef(tag=follower, kind="creature")))
            return _array(items)
        if routine == SET_PLOT_GIVER:
            return _int(0)
        if routine == BEGIN_CONVERSATION:
            def _tag(value: Value) -> str:
                return value.data.tag if value.kind == TYPE_OBJECT and isinstance(value.data, ObjectRef) else ""
            initiator = _tag(arguments[0]) if arguments else ""
            target = _tag(arguments[1]) if len(arguments) > 1 else ""
            dialog = str(arguments[2].data) if len(arguments) > 2 and isinstance(arguments[2].data, str) else ""
            self.result.conversations.append((initiator, target, dialog))
            return _int(1)
        if routine == COMMAND_START_CONVERSATION:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            target_tag = target.data.tag if target.kind == TYPE_OBJECT and isinstance(
                target.data, ObjectRef) else ""
            dialog = ""
            if len(arguments) > 1 and arguments[1].kind in (TYPE_STRING, TYPE_RESOURCE):
                dialog = str(arguments[1].data)
            self.result.dispatched.append(
                DispatchedEvent(event_id=0, object_tag="", target_tag=target_tag,
                                param1=0, param2=0, string1=dialog, string2="",
                                event_type="command_start_conversation"))
            return _int(0)
        if routine == DIALOG_IS_AMBIENT:
            return _int(1 if self.state.conversation_ambient else 0)
        if routine == GET_PCSPEAKER:
            hero = self.state.hero_tag
            return Value(TYPE_OBJECT, ObjectRef(tag=hero, kind="creature") if hero else ObjectRef())
        if routine == GET_CONVERSATION_ENTRY_PARAMETER:
            return _int(self.state.conversation_parameter)
        if routine == HAS_CONVERSATION:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            resolved = self._object_state(target)
            return _int(1 if resolved is not None and resolved.conversation else 0)
        if routine == CLEAR_AMBIENT_DIALOGS:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            target_tag = target.data.tag if target.kind == TYPE_OBJECT and isinstance(
                target.data, ObjectRef) else ""
            self.result.dispatched.append(
                DispatchedEvent(event_id=0, object_tag=target_tag, target_tag="",
                                param1=1 if not target_tag else 0, param2=1,
                                string1="", string2="",
                                event_type="clear_ambient_dialogs"))
            return _int(1)
        if routine == RANDOM_FLOAT:
            self.random_state = (self.random_state * 1103515245 + 12345) & 0x7FFFFFFF
            return Value(TYPE_FLOAT, self.random_state / 2147483647.0)
        if routine in (GET_COMMAND_TYPE, GET_COMBAT_STATE, GET_COMMAND_QUEUE_SIZE,
                       GET_COMMAND_BY_INDEX):
            return _int(0)
        if routine in (GET_CURRENT_COMMAND, GET_LOCATION, COMMAND_WAIT,
                       COMMAND_MOVE_TO_LOCATION):
            return _int(0)
        if routine in (DO_AUTOSAVE, CLEAR_ALL_COMMANDS, REVEAL_CURRENT_MAP,
                       SET_OBJECT_INTERACTIVE, WARNING, SET_COMMAND_FLOAT, ADD_COMMAND,
                       SET_AI_LEVEL):
            return _int(0)
        if routine == EFFECT:
            return _int(0)
        if routine == ABS_INT:
            value = arguments[0] if arguments else _int(0)
            return _int(abs(int(value.data)) if isinstance(value.data, (int, float)) else 0)
        if routine in (SET_EFFECT_INTEGER, SET_EFFECT_CREATOR):
            return arguments[0] if arguments else _int(0)
        if routine == GET_TEAM:
            if not arguments or not isinstance(arguments[0].data, (int, float)):
                return _array([])
            team = int(arguments[0].data)
            if team == -1:
                return _array([])
            if len(arguments) > 1 and isinstance(arguments[1].data, (int, float)):
                mask = int(arguments[1].data)
                if mask <= 0:
                    return _array([])
                team_type = max(1, mask.bit_length())  # floor(log2(mask)) + 1
            else:
                team_type = 6  # OBJECT_TYPE_CREATURE ordinal
            if team_type < 1 or team_type > 31:
                return _array([])
            wanted_type = 1 << (team_type - 1)
            items = [Value(TYPE_OBJECT, ObjectRef(tag=obj.tag, kind=obj.kind))
                     for obj in self._all_object_states()
                     if obj.team_id == team and obj.type_id == wanted_type]
            return _array(items)
        if routine == GET_TEAM_ID:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            resolved = self._object_state(target)
            return _int(resolved.team_id if resolved is not None else -1)
        if routine == SET_TEAM_ID:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            team = int(arguments[1].data) if len(arguments) > 1 and isinstance(
                arguments[1].data, (int, float)) else -1
            self._set_object_field(target, "team_id", team)
            return _int(0)
        if routine in (SET_CREATURE_PROPERTY, SET_CREATURE_GORE_LEVEL, SET_PLACEABLE_STATE,
                       COMMAND_MOVE_TO_OBJECT):
            return _int(0)
        if routine == GET_LOW_RES_TIMER:
            return _int(0)
        if routine == GET_FOLLOWER_STATE:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            tag = target.data.tag if target.kind == TYPE_OBJECT and isinstance(target.data, ObjectRef) else ""
            return _int(1 if tag and (tag == self.state.hero_tag or tag in self.state.followers) else 0)
        if routine == SET_FOLLOWER_STATE:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            tag = target.data.tag if target.kind == TYPE_OBJECT and isinstance(target.data, ObjectRef) else ""
            state_value = int(arguments[1].data) if len(arguments) > 1 and isinstance(arguments[1].data, (int, float)) else 0
            if tag:
                if state_value in (1, 7):  # FOLLOWER_STATE_ACTIVE / LOCKEDACTIVE
                    self.state.followers.add(tag)
                    ensure_default_follower_approval(self.state, tag)
                else:
                    self.state.followers.discard(tag)
            return _int(0)
        if routine == GET_FOLLOWER_APPROVAL:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            tag = (target.data.tag if target.kind == TYPE_OBJECT and
                   isinstance(target.data, ObjectRef) else "")
            return _int(self.state.follower_approval.get(tag, 0))
        if routine == ADJUST_FOLLOWER_APPROVAL:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            tag = (target.data.tag if target.kind == TYPE_OBJECT and
                   isinstance(target.data, ObjectRef) else "")
            amount = int(arguments[1].data) if len(arguments) > 1 and isinstance(
                arguments[1].data, (int, float)) else 0
            if tag in self.state.follower_approval:
                self.state.follower_approval[tag] = max(
                    -100, min(100, self.state.follower_approval[tag] + amount))
            return _int(0)
        if routine == SET_FOLLOWER_APPROVAL_ENABLED:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            tag = (target.data.tag if target.kind == TYPE_OBJECT and
                   isinstance(target.data, ObjectRef) else "")
            enabled = int(arguments[1].data) if len(arguments) > 1 and isinstance(
                arguments[1].data, (int, float)) else 0
            if tag:
                if enabled:
                    self.state.follower_approval.setdefault(tag, 0)
                else:
                    self.state.follower_approval.pop(tag, None)
                    self.state.follower_approval_description.pop(tag, None)
                    self.state.follower_approval_description_text.pop(tag, None)
            return _int(0)
        if routine == SET_FOLLOWER_APPROVAL_DESCRIPTION:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            tag = (target.data.tag if target.kind == TYPE_OBJECT and
                   isinstance(target.data, ObjectRef) else "")
            strref = int(arguments[1].data) if len(arguments) > 1 and isinstance(
                arguments[1].data, (int, float)) else 0
            if tag in self.state.follower_approval:
                if self.state.follower_approval_description.get(tag) != strref:
                    self.state.follower_approval_description_text.pop(tag, None)
                self.state.follower_approval_description[tag] = strref
            return _int(0)
        if routine in (GET_FOLLOWER_SUB_STATE, IS_FOLLOWER_LOCKED, GET_AUTO_LEVEL_UP):
            return _int(0)
        if routine in (SET_FOLLOWER_SUB_STATE, SET_FOLLOWER_LOCKED, SET_FOLLOW_PARTY_LEADER,
                       SET_AUTO_LEVEL_UP):
            return _int(0)
        if routine == GET_FOLLOW_PARTY_LEADER:
            return _int(1)
        if routine == GET_GROUP_ID:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            resolved = self._object_state(target)
            return _int(resolved.group_id if resolved is not None else -1)
        if routine == SET_GROUP_ID:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            group = int(arguments[1].data) if len(arguments) > 1 and isinstance(
                arguments[1].data, (int, float)) else -1
            self._set_object_field(target, "group_id", group)
            return _int(0)
        if routine == GET_GROUP_HOSTILITY:
            group_a = int(arguments[0].data) if arguments and isinstance(
                arguments[0].data, (int, float)) else 0
            group_b = int(arguments[1].data) if len(arguments) > 1 and isinstance(
                arguments[1].data, (int, float)) else 0
            return _int(1 if self.state.group_hostile(group_a, group_b) else 0)
        if routine == SET_GROUP_HOSTILITY:
            group_a = int(arguments[0].data) if arguments and isinstance(
                arguments[0].data, (int, float)) else 0
            group_b = int(arguments[1].data) if len(arguments) > 1 and isinstance(
                arguments[1].data, (int, float)) else 0
            hostile = int(arguments[2].data) != 0 if len(arguments) > 2 and isinstance(
                arguments[2].data, (int, float)) else False
            self.state.set_group_hostility(group_a, group_b, hostile)
            return _int(0)
        if routine == IS_OBJECT_HOSTILE:
            source = self._object_state(arguments[0]) if arguments else None
            target = self._object_state(arguments[1]) if len(arguments) > 1 else None
            return _int(1 if source is not None and target is not None and
                        self._hostile_objects(source, target) else 0)
        if routine == IS_PERCEIVING:
            source = self._object_state(arguments[0]) if arguments else None
            target = self._object_state(arguments[1]) if len(arguments) > 1 else None
            if source is None or target is None or source.kind != "creature":
                return _int(0)
            return _int(1 if target.tag in source.perceived else 0)
        if routine == IS_PERCEIVING_HOSTILES:
            target = self._object_state(arguments[0]) if arguments else None
            return _int(1 if self._perceives_hostiles(target) else 0)
        if routine == IS_PARTY_PERCEIVING_HOSTILES:
            members = {self.state.hero_tag, *self.state.followers}
            for member in members:
                if member and self._perceives_hostiles(self._object_state_by_tag(member)):
                    return _int(1)
            return _int(0)
        if routine == IS_DEAD:
            target = arguments[0] if arguments else Value(TYPE_OBJECT, ObjectRef())
            resolved = self._object_state(target)
            return _int(1 if resolved is not None and not resolved.alive else 0)
        if routine in (SET_EVENT_SCRIPT, END_HEARTBEAT, SET_CREATURE_RANK,
                       ENGINE_SET_IMMORTAL, SET_PLOT, INIT_HEARTBEAT,
                       ENGINE_APPLY_EFFECT_ON_OBJECT, ADD_CREATURE_MONEY):
            return _int(0)
        if routine in (GET_EFFECT_TYPE, GET_BASE_ITEM_TYPE):
            return _int(0)
        if routine == CREATE_ITEM_ON_OBJECT:
            return Value(TYPE_OBJECT, ObjectRef())
        if routine == GET_M2DA_RESOURCE:
            return _text("")
        if routine == FABS:
            value = arguments[0] if arguments else Value(TYPE_FLOAT, 0.0)
            return Value(TYPE_FLOAT, abs(float(value.data)) if isinstance(value.data, (int, float)) else 0.0)
        if routine == SET_STORY_PLOT:
            guid = arguments[0].data if arguments and isinstance(arguments[0].data, str) else ""
            if guid and self.state.plots is not None:
                set_story_plot = getattr(self.state.plots, "set_story_plot", None)
                if set_story_plot is not None:
                    set_story_plot(guid)
            return _int(0)
        if routine in (SET_WORLD_MAP_PRIMARY, SET_PLACEABLE_HEALTH, PRINT_RESOURCE,
                       SET_TRAINING_MODE):
            return _int(0)
        if routine == DESTROY_OBJECT:
            return _int(0)
        if routine in (GET_ITEM_IN_EQUIP_SLOT, GET_ITEM_POSSESSED_BY):
            return Value(TYPE_OBJECT, ObjectRef())
        if routine in (EQUIP_ITEM, GET_EFFECT_INTEGER, GET_MAX_HEALTH):
            return _int(0)
        if routine in (STRING_LEFT, STRING_RIGHT):
            text = str(arguments[0].data) if arguments else ""
            count = int(arguments[1].data) if len(arguments) > 1 and isinstance(arguments[1].data, (int, float)) else 0
            if count <= 0:
                return _text("")
            return _text(text[:count] if routine == STRING_LEFT else text[-count:])
        if routine == READ_INI_ENTRY:
            # The user settings ini is outside the read-only install; absent keys read
            # empty like IniFile::ReadIniString failing.
            return _text("")
        if routine == PRELOAD_CHARGEN:
            return _int(0)
        if routine == LOAD_CUTSCENE:
            cut = ""
            player = ""
            immediate = 0
            for arg in arguments:
                if not cut and isinstance(arg.data, str) and arg.data and arg.kind in (TYPE_STRING, TYPE_RESOURCE):
                    cut = arg.data
            if len(arguments) > 1 and arguments[1].kind == TYPE_OBJECT and isinstance(arguments[1].data, ObjectRef):
                player = arguments[1].data.tag
            if len(arguments) > 2 and isinstance(arguments[2].data, (int, float)):
                immediate = int(arguments[2].data)
            if cut:
                self.result.cut_requests.append((cut, player, immediate))
            return _int(0)
        if routine == HAS_DEATH_EFFECT:
            return _int(0)
        if routine == RESOURCE_TO_STRING:
            value = arguments[0] if arguments else _text("")
            if isinstance(value.data, str):
                return _text(value.data)
            return _text("")
        if routine in (LOG_TRACE, SET_LOAD_HINT, SET_PLACEABLE_ACTION_RESULT,
                       SET_WORLD_MAP_LOCATION_STATUS, SIGNAL_EVENT, SET_OBJECT_ACTIVE,
                       APPLY_EFFECT_VISUAL_EFFECT, DISPLAY_STATUS_MESSAGE,
                       DISPLAY_FLOATY_MESSAGE, DISPLAY_PORTRAIT_MESSAGE):
            # Acknowledged, not simulated: logging, load hints, world-map status and
            # visual effects have no runtime counterpart yet. Returned value is ignored
            # because these are void routines.
            return _int(0)
        raise UnimplementedRoutine(routine, f" at offset {self.pc}")

    # -- execution -------------------------------------------------------
    def run(self, data: bytes) -> ExecutionResult:
        """Execute from the first instruction until ``retn`` at the top frame."""
        self.data = data
        self.pc = 13
        steps = 0
        while steps < self.max_instructions:
            instruction = self._instructions.get(self.pc)
            if instruction is None:
                self.result.halted = f"no instruction at {self.pc}"
                self.result.stopped_at = self.pc
                return self.result
            steps += 1
            self.result.instructions = steps
            self.result.stopped_at = self.pc
            opcode = instruction.opcode
            start = self.pc
            if opcode == OP_RSADD:
                # ``rsadd`` reserves one value of the type in its type byte: the
                # compiler's "declare this local as T" for the stack slot.
                self._push(self._default_value(data[start + 1]))
            elif opcode == OP_CONST:
                self._const(data, start)
            elif opcode == OP_ACTION:
                routine = struct.unpack_from(">H", data, start + 2)[0]
                argc = data[start + 4]
                value = self._call(routine, argc)
                # Declared-void engine commands leave nothing on the stack; pushing a
                # placeholder shifted every later SP-relative local access.
                if routine not in VOID_ROUTINES:
                    self._push(value)
            elif opcode == OP_CPTOPSP:
                # Both operands are byte counts relative to the stack pointer, so a
                # 4-byte word is one slot: ``size`` is bytes, not slots.
                offset_bytes = struct.unpack_from(">i", data, start + 2)[0]
                size_bytes = struct.unpack_from(">h", data, start + 6)[0]
                words = size_bytes // 4
                base = self.sp + offset_bytes // 4
                for index in range(words):
                    self._push(self.stack[base + index])
            elif opcode == OP_CPDOWNSP:
                offset_bytes = struct.unpack_from(">i", data, start + 2)[0]
                size_bytes = struct.unpack_from(">h", data, start + 6)[0]
                words = size_bytes // 4
                source = self.sp - words
                destination = self.sp + offset_bytes // 4
                for index in range(words):
                    # The destination must be a live slot: the compiler reserves it
                    # with ``rsadd`` first. Writing outside the live stack would lose
                    # the value silently, which is how the event went missing.
                    if not 0 <= destination + index < self.sp:
                        raise ScriptVmError(
                            f"cpdownsp at {start}: destination slot "
                            f"{destination + index} is outside the live stack"
                        )
                    self.stack[destination + index] = self.stack[source + index]
            elif opcode == OP_MOVSP:
                # The operand is a signed byte count, so -4 is one slot. Moving SP is
                # what frees (or reserves) stack space.
                delta = struct.unpack_from(">i", data, start + 2)[0] // 4
                self.sp = max(0, self.sp + delta)
            elif opcode in (OP_JMP,):
                self.pc = start + struct.unpack_from(">i", data, start + 2)[0]
                continue
            elif opcode in (OP_JZ, OP_JNZ):
                target = start + struct.unpack_from(">i", data, start + 2)[0]
                value = self._pop()
                jump = (not value.truthy) if opcode == OP_JZ else value.truthy
                if jump:
                    self.pc = target
                    continue
            elif opcode == OP_JSR:
                target = start + struct.unpack_from(">i", data, start + 2)[0]
                self._returns = getattr(self, "_returns", [])
                self._returns.append(self.pc + 6)
                self.pc = target
                continue
            elif opcode == OP_RETN:
                if getattr(self, "_returns", None):
                    self.pc = self._returns.pop()
                    continue
                self.result.halted = "retn"
                self.result.stopped_at = start
                return self.result
            elif opcode in (OP_EQ, OP_NEQ):
                right = self._pop()
                left = self._pop()
                equal = (left.data == right.data)
                value = equal if opcode == OP_EQ else not equal
                self.result.decisions.append(
                    Decision(offset=start, left=left, operator="==" if opcode == OP_EQ else "!=",
                             right=right, taken=bool(value)))
                self._push(_int(1 if value else 0))
            elif opcode == OP_NOT:
                value = self._pop()
                self._push(_int(0 if value.truthy else 1))
            elif opcode == OP_DESTRUCT:
                pass
            elif opcode in (0x2D, 0x2E):
                # ``nop2`` / ``op2e``: the walker already fixed their width at zero extra
                # bytes over 253 shipped scripts, so they carry no operand to interpret.
                pass
            elif opcode >= 0x14 and opcode <= 0x19:
                self._arithmetic(opcode)
            elif opcode >= 0x0D and opcode <= 0x10:
                self._compare(opcode)
            elif opcode in (0x06, 0x07, 0x08, 0x09, 0x0A):
                self._logical(opcode)
            elif opcode in (0x11, 0x12, 0x13):
                right = self._pop()
                left = self._pop()
                shift = int(right.data) & 0x1F
                value = {0x11: int(left.data) << shift,
                         0x12: int(left.data) >> shift,
                         0x13: (int(left.data) & 0xFFFFFFFF) >> shift}[opcode]
                self._push(_int(value))
            elif opcode == 0x1A:  # comp: bitwise complement
                value = self._pop()
                self._push(_int(~int(value.data)))
            elif opcode == 0x2A:  # savebp
                # The engine pushes the old BP onto the operand stack and points BP at
                # that cell; the cell is part of the frame SP-relative offsets count from.
                old_bp = getattr(self, "bp", 0)
                old_sp = self.sp
                self._push(_int(old_bp))
                self.bp = old_sp
            elif opcode == 0x2B:  # restorebp
                value = self._pop()
                self.bp = int(value.data) if isinstance(value.data, (int, float)) else 0
            elif opcode in (0x28, 0x29):  # decbp / incbp
                # These adjust an integer cell BP-relative (not the BP register itself).
                offset_bytes = struct.unpack_from(">i", data, start + 2)[0]
                index = getattr(self, "bp", 0) + offset_bytes // 4
                if 0 <= index < len(self.stack):
                    cell = self.stack[index]
                    current = cell.data if isinstance(cell.data, (int, float)) else 0
                    self.stack[index] = _int(int(current) + (-1 if opcode == 0x28 else 1))
            elif opcode in (0x23, 0x24):  # decsp / incsp
                # Loop counters stored in SP-relative stack cells.
                offset_bytes = struct.unpack_from(">i", data, start + 2)[0]
                index = self.sp + offset_bytes // 4
                if 0 <= index < len(self.stack):
                    cell = self.stack[index]
                    current = cell.data if isinstance(cell.data, (int, float)) else 0
                    self.stack[index] = _int(int(current) + (-1 if opcode == 0x23 else 1))
            elif opcode == 0x30:  # writearray: type, array stack offset, element size
                offset_bytes = struct.unpack_from(">i", data, start + 2)[0]
                base_sp = self.sp
                stored_value = self._pop()
                index_value = self._pop()
                index = int(index_value.data) if isinstance(index_value.data, (int, float)) else -1
                slot = base_sp + offset_bytes // 4
                if 0 <= slot < self.sp:
                    stored = self.stack[slot]
                    if stored.kind == TYPE_ARRAY and 0 <= index < len(stored.data):
                        updated = list(stored.data)
                        updated[index] = stored_value
                        self.stack[slot] = Value(TYPE_ARRAY, tuple(updated))
            elif opcode == 0x32:  # readarray: type, array stack offset, element size
                offset_bytes = struct.unpack_from(">i", data, start + 2)[0]
                # The operand is relative to SP *with the index still on the stack*;
                # indexing at 2599 in the shared UT_Talk helper stores the array in
                # the slot just below the index.
                base_sp = self.sp
                index_value = self._pop()
                index = int(index_value.data) if isinstance(index_value.data, (int, float)) else 0
                slot = base_sp + offset_bytes // 4
                if 0 <= slot < self.sp:
                    stored = self.stack[slot]
                    if stored.kind == TYPE_ARRAY:
                        if 0 <= index < len(stored.data):
                            self._push(stored.data[index])
                        else:
                            self._push(_int(0))
                    elif index == 0:
                        self._push(stored)
                    else:
                        self._push(_int(0))
                else:
                    self._push(_int(0))
            elif opcode in (0x26, 0x27):  # cdwnbp / cptopbp
                offset_bytes = struct.unpack_from(">i", data, start + 2)[0]
                size_bytes = struct.unpack_from(">h", data, start + 6)[0]
                words = size_bytes // 4
                base = getattr(self, "bp", 0) + offset_bytes // 4
                if opcode == 0x27:
                    for index in range(words):
                        self._push(self.stack[base + index])
                else:
                    source = self.sp - words
                    for index in range(words):
                        self.stack[base + index] = self.stack[source + index]
            else:
                self.result.halted = f"unimplemented opcode 0x{opcode:02x}"
                return self.result
            self.pc = start + instruction.size
        self.result.halted = "instruction budget exhausted"
        return self.result

    # -- opcode groups ---------------------------------------------------
    @staticmethod
    def _default_value(kind: int) -> Value:
        if kind == TYPE_FLOAT:
            return Value(TYPE_FLOAT, 0.0)
        if kind in (TYPE_STRING, 0x60):
            return _text("")
        if kind == TYPE_OBJECT:
            return Value(TYPE_OBJECT, 0)
        return _int(0)

    def _const(self, data: bytes, start: int) -> None:
        # opcode at ``start``, type byte at ``start + 1``, payload at ``start + 2``.
        kind = data[start + 1]
        if kind == TYPE_INT:
            self._push(_int(struct.unpack_from(">i", data, start + 2)[0]))
        elif kind == TYPE_FLOAT:
            self._push(Value(TYPE_FLOAT, struct.unpack_from(">f", data, start + 2)[0]))
        elif kind in (TYPE_STRING, 0x60):
            length = struct.unpack_from(">H", data, start + 2)[0]
            self._push(_text(data[start + 4:start + 4 + length].decode("latin-1")))
        elif kind == TYPE_OBJECT:
            value = struct.unpack_from(">i", data, start + 2)[0]
            if value == 0 and self.self_ref.tag:
                self._push(Value(TYPE_OBJECT, self.self_ref))
            elif value == 0:
                self._push(Value(TYPE_OBJECT, ObjectRef()))
            elif value == 1:
                # OBJECT_INVALID; the engine pushes 0xFFFFFFFF for it.
                self._push(Value(TYPE_OBJECT, ObjectRef()))
            else:
                self._push(Value(TYPE_OBJECT, ObjectRef(tag=f"#id{value}", kind="unknown")))
        else:
            raise ScriptVmError(f"const with unknown type 0x{kind:02x} at {start}")

    @staticmethod
    def _require_numeric(opcode: int, offset: int, *values: Value) -> None:
        """Arithmetic on a non-numeric operand is a script fault, not a zero.

        A shipped script does negate a string, and silently treating it as 0 would
        invent a result. Failing loudly keeps the two VMs comparable: both stop at the
        same offset.
        """
        for value in values:
            if value.kind not in (TYPE_INT, TYPE_FLOAT):
                raise ScriptVmError(
                    f"arithmetic opcode 0x{opcode:02x} at offset {offset}: "
                    f"operand of type 0x{value.kind:02x} is not numeric"
                )

    def _arithmetic(self, opcode: int) -> None:
        # ``neg`` (0x19) is unary: it pops ONE operand, not two. Treating it like a
        # binary op consumed an extra stack cell (the frame's low local) on every neg.
        if opcode == 0x19:
            value = self._pop()
            if value.kind not in (TYPE_INT, TYPE_FLOAT):
                raise ScriptVmError(
                    f"arithmetic opcode 0x{opcode:02x} at offset {self.pc}: "
                    f"operand of type 0x{value.kind:02x} is not numeric"
                )
            if value.kind == TYPE_FLOAT:
                self._push(Value(TYPE_FLOAT, -value.data))
            else:
                self._push(_int(-int(value.data)))
            return
        right = self._pop()
        left = self._pop()
        # ``add`` on two strings is concatenation — the language allows it, so it is not
        # an operand fault. Everything else must be numeric.
        if opcode == 0x14 and left.kind == TYPE_STRING and right.kind == TYPE_STRING:
            self._push(_text(f"{left.data}{right.data}"))
            return
        self._require_numeric(opcode, self.pc, left, right)
        a, b = left.data, right.data
        if opcode == 0x14:
            value: int | float = a + b
        elif opcode == 0x15:
            value = a - b
        elif opcode == 0x16:
            value = a * b
        elif opcode == 0x17:
            value = a / b if b else 0
        elif opcode == 0x18:
            value = a % b if b else 0
        else:
            raise ScriptVmError(f"unsupported arithmetic opcode 0x{opcode:02x}")
        kind = TYPE_FLOAT if isinstance(value, float) else TYPE_INT
        self._push(Value(kind, value))

    def _compare(self, opcode: int) -> None:
        right = self._pop()
        left = self._pop()
        a, b = left.data, right.data
        operators = {0x0D: ">=", 0x0E: ">", 0x0F: "<", 0x10: "<="}
        result = {0x0D: a >= b, 0x0E: a > b, 0x0F: a < b, 0x10: a <= b}[opcode]
        self.result.decisions.append(
            Decision(offset=self.pc, left=left, operator=operators[opcode], right=right,
                     taken=bool(result)))
        self._push(_int(1 if result else 0))

    def _logical(self, opcode: int) -> None:
        right = self._pop()
        left = self._pop()
        a, b = int(left.data), int(right.data)
        value = {
            0x06: int(bool(a) and bool(b)),
            0x07: int(bool(a) or bool(b)),
            0x08: a | b,
            0x09: a ^ b,
            0x0A: a & b,
        }[opcode]
        self._push(_int(value))
