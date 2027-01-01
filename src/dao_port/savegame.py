"""Read Dragon Age: Origins save-game files (GFF V4) without modifying them.

A save is a raw GFF4 file ``GFF V4.0``/``PC  ``/``SAVE``/``V1.1`` (not an ERF
container), accompanied by ``<save>.met`` with file type ``SVMT``/``V1.1``.
Facts and field labels come from DAODecomp ``src/Save/SaveGame.cpp`` and
``include/Gff4/FieldIds.h``; the reader only extracts gameplay data, never
writes to a save directory.

Real saves used to ground the layout live in the user's Documents folder
(``Characters/Aedan/Saves/*`` and ``Characters/Hero/Saves/*``); the files
themselves are never copied into this repository.
"""

from __future__ import annotations

import argparse
import struct
from dataclasses import dataclass, field
from pathlib import Path
from xml.etree import ElementTree

from . import gff4
from .gff4 import GFF4Error

# GFF4 labels (DAODecomp include/Gff4/FieldIds.h).
AREA_LIST = 16001
PLAYER_CHAR = 16002
PARTY_LIST = 16003
SAVE_VERSION = 16004
GAME_STATE = 16005
ADDINS_LIST = 16006
STORY_SO_FAR = 16008

SAVE_BUILD_NUMBER = 16770
SAVE_VERSION_INTERNAL = 16771
SAVE_CHEAT_USED = 16007

# Saved player (field 16208 SavegamePlayerCharChar, template CRP1).
OBJECT_TEMPLATE_RESREF = 3
OBJECT_POSITION = 4
OBJECT_ORIENTATION = 5
OBJECT_ID = 23
OBJECT_ACTIVE = 16201
OBJECT_EVENT_SCRIPT = 16221
OBJECT_TAG = 16222
OBJECT_IMMORTAL = 16220
OBJECT_PLOT = 16250
OBJECT_NAME = 16255
OBJECT_RANK = 16612
PLAYER_CHAR_CHAR = 16208
PLAYER_CHAR_MORPH = 16950
PLAYER_APPEARANCE = 16320
PLAYER_SOUND_SET = 16951
PLAYER_MAP_ZOOM = 16295
PLAYER_MAP_LEGEND = 16296
PLAYER_TIME_PLAYED = 16298

APPEARANCE_TYPE = 16321
APPEARANCE_GENDER = 16322
APPEARANCE_MORPH_NAME = 16328

# Party / plot manager.
PARTY_MONEY = 16212
PARTY_POOL_MEMBERS = 16204
PARTY_SELECTED_CHARACTER = 16270
PARTY_LEADER = 16278
PARTY_PLOT_MANAGER = 16400
# SavegamePartyApprovalList (16275): companions with approval enabled.
PARTY_APPROVAL_LIST = 16275
PARTY_APPROVAL_ID = 16276
PARTY_APPROVAL_LEVEL = 16277
PARTY_APPROVAL_DESC = 16297
PLOT_LIST = 16401
PLOT_GUID = 16402
PLOT_FLAGS_1 = 16403
PLOT_FLAGS_2 = 16404
PLOT_FLAGS_3 = 16405
PLOT_FLAGS_4 = 16406
JOURNAL_UNREAD_CODEX_LIST = 16521
CAMPAIGN_JOURNAL = 16504
JOURNAL_ACTIVE_LIST = 16505
JOURNAL_COMPLETE_LIST = 16506
JOURNAL_TITLE = 16507
JOURNAL_TEXT = 16508
JOURNAL_PARENT_PLOT = 16509
JOURNAL_RESREF = 16510
JOURNAL_STORY_PLOT = 16510
JOURNAL_STORY_TEXT = 16511
JOURNAL_AREA_TAG = 16512
JOURNAL_QUEST_COMPLETED = 16523
JOURNAL_QUEST_GROUP = 16524
JOURNAL_QUEST_UPDATED = 16540
JOURNAL_OFFER_ID = 16541
JOURNAL_DESTINATION_LIST = 16513
JOURNAL_DESTINATION_TAG = 16514
JOURNAL_DESTINATION_PLOTS = 16515
JOURNAL_CONVERSATION_LIST = 16516
JOURNAL_CONVERSATION_LINES = 16517
CONVERSATION_LINE_FIRST = 16518
CONVERSATION_LINE_SECOND = 16519
CONVERSATION_LINE_FLAG = 16520
JOURNAL_ORPHAN_LIST = 16522
JOURNAL_GROUP_LIST = 16525
JOURNAL_GROUP_NAME = 16526
JOURNAL_GROUP_FLAG1 = 16527
JOURNAL_GROUP_FLAG2 = 16528
JOURNAL_GROUP_TYPE = 16529

# Campaign / version.
CAMPAIGN_RESOURCE = 16014
SAVEGAME_PLOT_MANAGER = 16400

# Area save (generic root element template ARE1).
AREA_TEMPLATE_RESREF = 1
AREA_OBJECT_ID = 23
AREA_PLACEABLES = 16010
AREA_CREATURES = 16011
AREA_TRIGGERS = 16012
AREA_WAYPOINTS = 16015
AREA_MAP = 16016
AREA_ROOMS_VIEWED = 16018
AREA_SOUNDS = 16019
AREA_MIN_CREATURE_IMPORTANCE = 16020

PLACEABLE_STATE = 16100
PLACEABLE_USABLE = 16102
TRIGGER_TYPE = 16112

# Real saves keep creature stats in 16209 (generic struct) whose 16350
# property list holds DPLT entries keyed by 16353 property index; health is
# property 7 with 16300 base, 16301 modifier and 16302 current.  16251/16252
# remain the from-scratch template labels.
CREATURE_STATS = 16209
PLAYER_SPELL_LIST = 16305
PLAYER_TALENT_LIST = 16306
PLAYER_SKILL_LIST = 16307
PLAYER_PORTRAIT_PITCH = 16332
PLAYER_PORTRAIT_YAW = 16333
PLAYER_PORTRAIT_BACKGROUND = 16334
PLAYER_PORTRAIT_EXPRESSION = 16335
PLAYER_PORTRAIT_DISTANCE = 16336
PLAYER_PORTRAIT_HORIZONTAL = 16337
PLAYER_PORTRAIT_VERTICAL = 16338
CREATURE_STAT_PROPERTY_LIST = 16350
CREATURE_STAT_PROPERTY_INDEX = 16353
CREATURE_STAT_PROPERTY_BASE = 16300
CREATURE_STAT_PROPERTY_MODIFIER = 16301
CREATURE_STAT_PROPERTY_CURRENT = 16302
CREATURE_STAT_PROPERTY_REGEN = 16303
CREATURE_STAT_PROPERTY_COMREGEN = 16304
CREATURE_HEALTH = 16251
CREATURE_MAX_HEALTH = 16252
CREATURE_HEALTH_PROPERTY_INDEX = 7
CREATURE_CONSTITUTION_PROPERTY_INDEX = 6
CREATURE_GROUP = 16451
CREATURE_TEAM = 16453
GROUP_HOSTILITY_LIST = 16450
GROUP_HOSTILITY_GROUP = 16451
GROUP_HOSTILITY_HOSTILES = 16452

WAYPOINT_MAP_NOTE = 16710
WAYPOINT_MAP_NOTE_ENABLED = 16711
WAYPOINT_MAP_NOTE_TEXT = 16712
WAYPOINT_MAP_NOTE_TYPE = 16713
WAYPOINT_MAP_NOTE_LOC_TEXT = 16714

# Metadata (.met, SVMT V1.1).
META_DESCRIPTION = 16511
META_AREA_NAME = 16800
META_TIME_PLAYED = 16801
META_LEVEL = 16802
META_CLASS = 16803
META_GENDER = 16804
META_RACE = 16805
META_BACKGROUND = 16806
META_NAME = 16807
META_SAVE_NAME = 16808
META_MODULE_LIST = 16809
META_MODULE_OVERRIDE_LIST = 16810

# Profile settings (Profile.dap, PSAV V1.0).
PROFILE_BUILD_NUMBER = 26000
PROFILE_INITIAL_BUILD_NUMBER = 26001
PROFILE_LAST_USED = 26002
PROFILE_PROFILES = 26003
PROFILE_ADDINS = 26100
PROFILE_OFFERS = 26101


class SaveGameError(ValueError):
    """Raised when a save file is malformed or not a DAO save."""


def _clean(text: str) -> str:
    return text.replace("\x00", "").rstrip(" \t\r\n")


def _field(struct: gff4.Struct | None, label: int) -> gff4.FieldValue | None:
    return None if struct is None else struct.get(label)


def _as_struct(value: object) -> gff4.Struct | None:
    if isinstance(value, gff4.Struct):
        return value
    if isinstance(value, gff4.FieldValue):
        return _as_struct(value.value)
    inner = getattr(value, "structure", None)
    if isinstance(inner, gff4.Struct):
        return inner
    return None


def _struct_elements(field_value: gff4.FieldValue | None) -> list[gff4.Struct]:
    """Structs from either a struct list or a generic list."""
    if field_value is None:
        return []
    value = field_value.value
    out: list[gff4.Struct] = []
    if isinstance(value, list):
        for item in value:
            struct = _as_struct(item)
            if struct is not None:
                out.append(struct)
    else:
        struct = _as_struct(value)
        if struct is not None:
            if struct.template_index == -1:
                # Generic list: each indexed field holds one element struct.
                for entry in struct.fields:
                    item = _as_struct(entry.value)
                    if item is not None:
                        out.append(item)
            else:
                out.append(struct)
    return out


def _int(struct: gff4.Struct | None, label: int, default: int = 0) -> int:
    value = _field(struct, label)
    if value is None:
        return default
    raw = value.value
    if isinstance(raw, bool):
        return int(raw)
    if isinstance(raw, int):
        return raw
    if isinstance(raw, float):
        return int(raw)
    return default


def _text(struct: gff4.Struct | None, label: int, default: str = "") -> str:
    value = _field(struct, label)
    if value is None:
        return default
    raw = value.value
    return _clean(raw) if isinstance(raw, str) else default


def _signed32(value: int) -> int:
    value &= 0xFFFFFFFF
    return value - 0x100000000 if value >= 0x80000000 else value


def _tlk(struct: gff4.Struct | None, label: int) -> tuple[int, str]:
    value = _field(struct, label)
    if value is None:
        return 0, ""
    raw = value.value
    if isinstance(raw, dict):
        return int(raw.get("strref", 0) or 0), _clean(str(raw.get("text", "") or ""))
    return 0, ""


def _float_scalar(struct: gff4.Struct | None, label: int, default: float = 0.0) -> float:
    value = _field(struct, label)
    if value is None:
        return default
    raw = value.value
    if isinstance(raw, (int, float)) and not isinstance(raw, bool):
        return float(raw)
    return default


def _floats(struct: gff4.Struct | None, label: int, default: tuple[float, ...]) -> tuple[float, ...]:
    value = _field(struct, label)
    if value is None or not isinstance(value.value, list):
        return default
    return tuple(float(entry) for entry in value.value)


def _ints(struct: gff4.Struct | None, label: int) -> tuple[int, ...]:
    value = _field(struct, label)
    if value is None or not isinstance(value.value, list):
        return ()
    return tuple(int(entry) for entry in value.value)


def _fnv1a64(payload: bytes) -> int:
    digest = 0xCBF29CE484222325
    for byte in payload:
        digest ^= byte
        digest = (digest * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return digest


def _fmt_floats(values: tuple[float, ...]) -> str:
    return ",".join(f"{value:.6f}" for value in values)


@dataclass(frozen=True)
class SaveMetadata:
    description: str = ""
    area_name: str = ""
    time_played: int = 0
    level: int = 0
    class_id: int = 0
    gender: int = 0
    race: int = 0
    background: int = 0
    name: str = ""
    save_name: str = ""
    module_list: str = ""
    module_override_list: str = ""

    @classmethod
    def parse_bytes(cls, data: bytes, source: str = "<memory>") -> "SaveMetadata":
        document = gff4.read_gff4_bytes(data)
        if document.header.file_type.strip() != "SVMT":
            raise SaveGameError(f"{source}: not a SVMT save metadata file")
        return cls.parse_struct(document.top_level, source)

    @classmethod
    def parse_struct(
        cls, struct: gff4.Struct, source: str = "<memory>"
    ) -> "SaveMetadata":
        return cls(
            description=_text(struct, META_DESCRIPTION),
            area_name=_text(struct, META_AREA_NAME),
            time_played=_int(struct, META_TIME_PLAYED),
            level=_int(struct, META_LEVEL),
            class_id=_int(struct, META_CLASS),
            gender=_int(struct, META_GENDER),
            race=_int(struct, META_RACE),
            background=_int(struct, META_BACKGROUND),
            name=_text(struct, META_NAME),
            save_name=_text(struct, META_SAVE_NAME),
            module_list=_text(struct, META_MODULE_LIST),
            module_override_list=_text(struct, META_MODULE_OVERRIDE_LIST),
        )


@dataclass(frozen=True)
class SavedStatProperty:
    index: int
    base: float = 0.0
    modifier: float = 0.0
    has_current: bool = False
    current: float = 0.0


@dataclass(frozen=True)
class SavedPortrait:
    pitch: float = -7.5
    yaw: float = 23.5
    background: float = 1.0
    expression: float = 0.0
    distance: float = 0.675000011920929
    horizontal: float = 0.007000000216066837
    vertical: float = 0.03799999877810478

    def is_default(self) -> bool:
        return (
            self.pitch == -7.5
            and self.yaw == 23.5
            and self.background == 1.0
            and self.expression == 0.0
            and self.distance == 0.675000011920929
            and self.horizontal == 0.007000000216066837
            and self.vertical == 0.03799999877810478
        )


@dataclass(frozen=True)
class SavedPlayer:
    template_resref: str
    position: tuple[float, float, float]
    orientation: tuple[float, float, float, float]
    object_id: int
    name: str
    name_strref: int
    active: bool
    appearance_type: int = 0
    appearance_gender: int = 0
    appearance_morph_name: str = ""
    sound_set: str = ""
    map_zoom: float = 0.0
    map_legend: int = 0
    time_played: int = 0
    stats: tuple[SavedStatProperty, ...] = ()
    spells: tuple[int, ...] = ()
    talents: tuple[int, ...] = ()
    skills: tuple[int, ...] = ()
    portrait: SavedPortrait = field(default_factory=SavedPortrait)
    morph_blob: bytes = b""


@dataclass(frozen=True)
class SavedPlotFlag:
    guid: str
    words: tuple[int, int, int, int]

    @property
    def any_set(self) -> bool:
        return any(self.words)


@dataclass(frozen=True)
class SavedPlaceable:
    template_resref: str
    position: tuple[float, float, float]
    orientation: tuple[float, float, float, float]
    object_id: int
    state: int
    usable: bool
    active: bool
    tag: str
    plot: bool


@dataclass(frozen=True)
class SavedCreature:
    template_resref: str
    position: tuple[float, float, float]
    orientation: tuple[float, float, float, float]
    object_id: int
    active: bool
    tag: str
    plot: bool
    health: int
    max_health: int
    rank: int
    group_id: int
    team_id: int


@dataclass(frozen=True)
class SavedApproval:
    object_id: int
    approval: int
    description: str = ""
    description_strref: int = 0


@dataclass(frozen=True)
class SavedWaypoint:
    tag: str
    position: tuple[float, float, float]
    orientation: tuple[float, float, float, float]
    object_id: int
    active: bool
    map_note: bool
    map_note_enabled: bool
    map_note_type: int


@dataclass(frozen=True)
class SavedTrigger:
    tag: str
    template_resref: str
    position: tuple[float, float, float]
    orientation: tuple[float, float, float, float]
    object_id: int
    active: bool
    event_script: str = ""
    trigger_type: int = 0


@dataclass(frozen=True)
class SavedArea:
    resref: str
    object_id: int
    placeables: tuple[SavedPlaceable, ...] = ()
    creatures: tuple[SavedCreature, ...] = ()
    waypoints: tuple[SavedWaypoint, ...] = ()
    triggers: tuple[SavedTrigger, ...] = ()
    trigger_count: int = 0
    sound_count: int = 0
    area_map: tuple[int, ...] = ()
    rooms_viewed: tuple[int, ...] = ()
    min_creature_importance: int = 0


@dataclass(frozen=True)
class SavedJournalEntry:
    resref: str
    title: str
    title_strref: int
    text: str
    text_strref: int
    parent_plot: str
    area_tag: str
    offer_id: str
    completed: bool
    group_name: str
    updated: bool


@dataclass(frozen=True)
class SavedJournalDestination:
    tag: str
    plots: tuple[str, ...]


@dataclass(frozen=True)
class SavedConversationLine:
    first: int
    second: int
    flag: int


@dataclass(frozen=True)
class SavedConversation:
    lines: tuple[SavedConversationLine, ...]


@dataclass(frozen=True)
class SavedPlotGroup:
    name: str
    flag1: int
    flag2: int
    group_type: int


@dataclass(frozen=True)
class SavedGroupHostility:
    group_id: int
    hostiles: tuple[int, ...]


@dataclass(frozen=True)
class SaveGame:
    version_build: int
    version_internal: int
    cheat_used: bool
    campaign_resource: str
    areas: tuple[SavedArea, ...]
    player: SavedPlayer
    party_leader_id: int
    selected_character_id: int
    money: int
    plot_flags: tuple[SavedPlotFlag, ...]
    unread_codex: tuple[str, ...]
    party_followers: tuple[SavedCreature, ...] = ()
    party_approvals: tuple[SavedApproval, ...] = ()
    metadata: SaveMetadata | None = None
    extra_area_count: int = 0
    journal_active: tuple[SavedJournalEntry, ...] = ()
    journal_completed: tuple[SavedJournalEntry, ...] = ()
    journal_story_plot: str = ""
    journal_story_text: str = ""
    journal_story_text_strref: int = 0
    journal_destinations: tuple[SavedJournalDestination, ...] = ()
    journal_conversations: tuple[SavedConversation, ...] = ()
    journal_orphans: tuple[SavedJournalEntry, ...] = ()
    plot_groups: tuple[SavedPlotGroup, ...] = ()
    group_hostilities: tuple[SavedGroupHostility, ...] = ()

    @property
    def area(self) -> SavedArea:
        if not self.areas:
            raise SaveGameError("save has no area")
        return self.areas[0]

    def plot_words(self, guid: str) -> tuple[int, int, int, int]:
        key = guid.lower()
        for entry in self.plot_flags:
            if entry.guid.lower() == key:
                return entry.words
        return (0, 0, 0, 0)

    def canonical_lines(self) -> list[str]:
        """Deterministic projection shared with the native reader/comparator."""
        lines: list[str] = [
            "\t".join(
                [
                    "VERSION",
                    str(self.version_build),
                    str(self.version_internal),
                    "1" if self.cheat_used else "0",
                ]
            ),
            "\t".join(["CAMPAIGN", self.campaign_resource]),
            *(
                "\t".join(
                    [
                        "HOSTILITY",
                        str(hostility.group_id),
                        ",".join(str(group) for group in hostility.hostiles),
                    ]
                )
                for hostility in self.group_hostilities
            ),
            "\t".join(
                [
                    "PARTY",
                    str(self.party_leader_id),
                    str(self.selected_character_id),
                    str(self.money),
                    str(len(self.plot_flags)),
                    str(len(self.unread_codex)),
                    str(self.extra_area_count),
                ]
            ),
            "\t".join(
                [
                    "PLAYER",
                    self.player.template_resref,
                    _fmt_floats(self.player.position),
                    _fmt_floats(self.player.orientation),
                    str(self.player.object_id),
                    self.player.name,
                    str(self.player.name_strref),
                    "1" if self.player.active else "0",
                    str(self.player.appearance_type),
                    str(self.player.appearance_gender),
                    self.player.appearance_morph_name,
                    self.player.sound_set,
                    f"{self.player.map_zoom:.6f}",
                    str(self.player.map_legend),
                    str(self.player.time_played),
                ]
            ),
        ]
        for follower in self.party_followers:
            lines.append(
                "\t".join(
                    [
                        "FOLLOWER",
                        follower.template_resref,
                        _fmt_floats(follower.position),
                        _fmt_floats(follower.orientation),
                        str(follower.object_id),
                        "1" if follower.active else "0",
                        follower.tag,
                        "1" if follower.plot else "0",
                        str(follower.health),
                        str(follower.max_health),
                        str(follower.rank),
                        str(follower.group_id),
                        str(follower.team_id),
                    ]
                )
            )
        for approval in self.party_approvals:
            lines.append(
                "\t".join(
                    [
                        "APPROVAL",
                        str(approval.object_id),
                        str(approval.approval),
                        str(approval.description_strref),
                        approval.description,
                    ]
                )
            )
        if self.metadata is not None:
            meta = self.metadata
            lines.append(
                "\t".join(
                    [
                        "META",
                        meta.description,
                        meta.area_name,
                        str(meta.time_played),
                        str(meta.level),
                        str(meta.class_id),
                        str(meta.gender),
                        str(meta.race),
                        str(meta.background),
                        meta.name,
                        meta.save_name,
                        meta.module_list,
                        meta.module_override_list,
                    ]
                )
            )
        for entry in sorted(self.plot_flags, key=lambda item: item.guid.lower()):
            lines.append(
                "\t".join(
                    [
                        "PLOT",
                        entry.guid,
                        str(entry.words[0]),
                        str(entry.words[1]),
                        str(entry.words[2]),
                        str(entry.words[3]),
                    ]
                )
            )
        for codex in sorted(self.unread_codex):
            lines.append(f"CODEX\t{codex}")
        for completed, entries in ((0, self.journal_active), (1, self.journal_completed)):
            for entry in entries:
                lines.append(
                    "\t".join(
                        [
                            "JOURNAL",
                            str(completed),
                            entry.resref,
                            str(entry.title_strref),
                            entry.title,
                            str(entry.text_strref),
                            entry.text,
                            entry.parent_plot,
                            entry.area_tag,
                            entry.offer_id,
                            entry.group_name,
                            "1" if entry.updated else "0",
                        ]
                    )
                )
        if self.journal_story_plot or self.journal_story_text:
            lines.append(
                "\t".join(
                    [
                        "STORY",
                        self.journal_story_plot,
                        str(self.journal_story_text_strref),
                        self.journal_story_text,
                    ]
                )
            )
        for destination in self.journal_destinations:
            lines.append(
                "\t".join(["DEST", destination.tag, ",".join(destination.plots)])
            )
        for index, conversation in enumerate(self.journal_conversations):
            for line in conversation.lines:
                lines.append(
                    "\t".join(
                        [
                            "CONV",
                            str(index),
                            str(line.first),
                            str(line.second),
                            str(line.flag),
                        ]
                    )
                )
        for entry in self.journal_orphans:
            lines.append(
                "\t".join(
                    [
                        "ORPHAN",
                        entry.resref,
                        str(entry.title_strref),
                        entry.title,
                        str(entry.text_strref),
                        entry.text,
                        entry.parent_plot,
                        entry.area_tag,
                        entry.offer_id,
                        entry.group_name,
                        "1" if entry.updated else "0",
                    ]
                )
            )
        for group in self.plot_groups:
            lines.append(
                "\t".join(
                    [
                        "GROUP",
                        group.name,
                        str(group.flag1),
                        str(group.flag2),
                        str(group.group_type),
                    ]
                )
            )
        for area in self.areas:
            lines.append(
                "\t".join(
                    [
                        "AREA",
                        area.resref,
                        str(area.object_id),
                        str(len(area.placeables)),
                        str(len(area.creatures)),
                        str(len(area.waypoints)),
                        str(area.trigger_count),
                        str(area.sound_count),
                        str(area.min_creature_importance),
                        ",".join(str(bit) for bit in area.area_map),
                        ",".join(str(room) for room in area.rooms_viewed),
                    ]
                )
            )
            for placeable in area.placeables:
                lines.append(
                    "\t".join(
                        [
                            "PLACEABLE",
                            placeable.template_resref,
                            _fmt_floats(placeable.position),
                            _fmt_floats(placeable.orientation),
                            str(placeable.object_id),
                            str(placeable.state),
                            "1" if placeable.usable else "0",
                            "1" if placeable.active else "0",
                            placeable.tag,
                            "1" if placeable.plot else "0",
                        ]
                    )
                )
            for creature in area.creatures:
                lines.append(
                    "\t".join(
                        [
                            "CREATURE",
                            creature.template_resref,
                            _fmt_floats(creature.position),
                            _fmt_floats(creature.orientation),
                            str(creature.object_id),
                            "1" if creature.active else "0",
                            creature.tag,
                            "1" if creature.plot else "0",
                            str(creature.health),
                            str(creature.max_health),
                            str(creature.rank),
                            str(creature.group_id),
                            str(creature.team_id),
                        ]
                    )
                )
            for waypoint in area.waypoints:
                lines.append(
                    "\t".join(
                        [
                            "WAYPOINT",
                            waypoint.tag,
                            _fmt_floats(waypoint.position),
                            _fmt_floats(waypoint.orientation),
                            str(waypoint.object_id),
                            "1" if waypoint.active else "0",
                            "1" if waypoint.map_note else "0",
                            "1" if waypoint.map_note_enabled else "0",
                            str(waypoint.map_note_type),
                        ]
                    )
                )
            for trigger in area.triggers:
                lines.append(
                    "\t".join(
                        [
                            "TRIGGER",
                            trigger.tag,
                            trigger.template_resref,
                            _fmt_floats(trigger.position),
                            _fmt_floats(trigger.orientation),
                            str(trigger.object_id),
                            "1" if trigger.active else "0",
                            trigger.event_script,
                            str(trigger.trigger_type),
                        ]
                    )
                )
        if self.player.stats:
            encoded = ";".join(
                f"{stat.index}={stat.base:.6f}/{stat.modifier:.6f}"
                + (f"/{stat.current:.6f}" if stat.has_current else "")
                for stat in self.player.stats
            )
            lines.append("\t".join(["PLAYERSTAT", encoded]))
        if self.player.spells or self.player.talents or self.player.skills:
            lines.append(
                "\t".join(
                    [
                        "PLAYERABILITY",
                        ",".join(str(v) for v in self.player.spells),
                        ",".join(str(v) for v in self.player.talents),
                        ",".join(str(v) for v in self.player.skills),
                    ]
                )
            )
        if not self.player.portrait.is_default():
            portrait = self.player.portrait
            lines.append(
                "\t".join(
                    [
                        "PLAYERPORTRAIT",
                        f"{portrait.pitch:.6f}",
                        f"{portrait.yaw:.6f}",
                        f"{portrait.background:.6f}",
                        f"{portrait.expression:.6f}",
                        f"{portrait.distance:.6f}",
                        f"{portrait.horizontal:.6f}",
                        f"{portrait.vertical:.6f}",
                    ]
                )
            )
        if self.player.morph_blob:
            blob = self.player.morph_blob
            lines.append(
                "\t".join(["PLAYERMORPH", f"{len(blob)}:{_fnv1a64(blob):016x}"])
            )
        return lines


def _parse_stat_properties(stats: gff4.Struct | None) -> tuple[SavedStatProperty, ...]:
    if stats is None:
        return ()
    out: list[SavedStatProperty] = []
    for item in _struct_elements(_field(stats, CREATURE_STAT_PROPERTY_LIST)):
        index = _int(item, CREATURE_STAT_PROPERTY_INDEX, -1)
        if index < 0:
            continue
        has_current = _field(item, CREATURE_STAT_PROPERTY_CURRENT) is not None
        out.append(
            SavedStatProperty(
                index=index,
                base=_float_scalar(item, CREATURE_STAT_PROPERTY_BASE),
                modifier=_float_scalar(item, CREATURE_STAT_PROPERTY_MODIFIER),
                has_current=has_current,
                current=_float_scalar(item, CREATURE_STAT_PROPERTY_CURRENT) if has_current else 0.0,
            )
        )
    return tuple(out)


def _parse_player(root: gff4.Struct) -> SavedPlayer:
    player_section = _as_struct(_field(root, PLAYER_CHAR))
    player_struct = _as_struct(_field(player_section, PLAYER_CHAR_CHAR))
    if player_struct is None:
        raise SaveGameError("save has no player character struct")
    name_strref, name = _tlk(player_struct, OBJECT_NAME)
    appearance = _as_struct(_field(player_struct, PLAYER_APPEARANCE))
    return SavedPlayer(
        template_resref=_text(player_struct, OBJECT_TEMPLATE_RESREF),
        position=_floats(player_struct, OBJECT_POSITION, (0.0, 0.0, 0.0))[:3],
        orientation=_floats(player_struct, OBJECT_ORIENTATION, (0.0, 0.0, 0.0, 1.0))[:4],
        object_id=_int(player_struct, OBJECT_ID),
        name=name,
        name_strref=name_strref,
        active=_int(player_struct, OBJECT_ACTIVE) != 0,
        appearance_type=_int(appearance, APPEARANCE_TYPE),
        appearance_gender=_int(appearance, APPEARANCE_GENDER),
        appearance_morph_name=_text(appearance, APPEARANCE_MORPH_NAME),
        sound_set=_text(player_struct, PLAYER_SOUND_SET),
        map_zoom=float(_field(player_section, PLAYER_MAP_ZOOM).value) if _field(player_section, PLAYER_MAP_ZOOM) else 0.0,
        map_legend=_int(player_section, PLAYER_MAP_LEGEND),
        time_played=_int(player_section, PLAYER_TIME_PLAYED),
        stats=_parse_stat_properties(_as_struct(_field(player_struct, CREATURE_STATS))),
        spells=_ints(_as_struct(_field(player_struct, CREATURE_STATS)), PLAYER_SPELL_LIST)
        or _ints(player_struct, PLAYER_SPELL_LIST),
        talents=_ints(_as_struct(_field(player_struct, CREATURE_STATS)), PLAYER_TALENT_LIST)
        or _ints(player_struct, PLAYER_TALENT_LIST),
        skills=_ints(_as_struct(_field(player_struct, CREATURE_STATS)), PLAYER_SKILL_LIST)
        or _ints(player_struct, PLAYER_SKILL_LIST),
        morph_blob=bytes(_ints(player_struct, PLAYER_CHAR_MORPH)),
        portrait=SavedPortrait(
            pitch=_float_scalar(player_struct, PLAYER_PORTRAIT_PITCH, -7.5),
            yaw=_float_scalar(player_struct, PLAYER_PORTRAIT_YAW, 23.5),
            background=_float_scalar(player_struct, PLAYER_PORTRAIT_BACKGROUND, 1.0),
            expression=_float_scalar(player_struct, PLAYER_PORTRAIT_EXPRESSION, 0.0),
            distance=_float_scalar(player_struct, PLAYER_PORTRAIT_DISTANCE, 0.675),
            horizontal=_float_scalar(player_struct, PLAYER_PORTRAIT_HORIZONTAL, 0.007),
            vertical=_float_scalar(player_struct, PLAYER_PORTRAIT_VERTICAL, 0.038),
        ),
    )


def _string_list(struct: gff4.Struct | None, label: int) -> tuple[str, ...]:
    value = _field(struct, label)
    if value is None or not isinstance(value.value, list):
        return ()
    return tuple(_clean(item) for item in value.value if isinstance(item, str))


def _parse_creature_health(struct: gff4.Struct) -> tuple[int, int]:
    stats = _as_struct(_field(struct, CREATURE_STATS))
    if stats is not None:
        properties: dict[int, tuple[float, float, float | None]] = {}
        for item in _struct_elements(_field(stats, CREATURE_STAT_PROPERTY_LIST)):
            index = _int(item, CREATURE_STAT_PROPERTY_INDEX, -1)
            base = _float_scalar(item, CREATURE_STAT_PROPERTY_BASE)
            modifier = _float_scalar(item, CREATURE_STAT_PROPERTY_MODIFIER)
            current_field = _field(item, CREATURE_STAT_PROPERTY_CURRENT)
            current = (
                _float_scalar(item, CREATURE_STAT_PROPERTY_CURRENT)
                if current_field is not None
                else None
            )
            properties[index] = (base, modifier, current)
        if CREATURE_HEALTH_PROPERTY_INDEX in properties:
            base, modifier, current = properties[CREATURE_HEALTH_PROPERTY_INDEX]
            constitution_base, constitution_modifier, _ = properties.get(
                CREATURE_CONSTITUTION_PROPERTY_INDEX, (0.0, 0.0, None)
            )
            derived = max(constitution_base + constitution_modifier - 10.0, 0.0) * 5.0
            max_health = base + modifier + derived
            return int(max_health if current is None else current), int(max_health)
    return _int(struct, CREATURE_HEALTH), _int(struct, CREATURE_MAX_HEALTH)


def _parse_creature_entry(entry: gff4.Struct) -> SavedCreature:
    health, max_health = _parse_creature_health(entry)
    return SavedCreature(
        template_resref=_text(entry, OBJECT_TEMPLATE_RESREF),
        position=_floats(entry, OBJECT_POSITION, (0.0, 0.0, 0.0))[:3],
        orientation=_floats(entry, OBJECT_ORIENTATION, (0.0, 0.0, 0.0, 1.0))[:4],
        object_id=_int(entry, OBJECT_ID),
        active=_int(entry, OBJECT_ACTIVE) != 0,
        tag=_text(entry, OBJECT_TAG),
        plot=_int(entry, OBJECT_PLOT) != 0,
        health=health,
        max_health=max_health,
        rank=_int(entry, OBJECT_RANK),
        group_id=_int(entry, CREATURE_GROUP),
        team_id=_int(entry, CREATURE_TEAM),
    )


def _parse_area(struct: gff4.Struct) -> SavedArea:
    placeables = []
    for entry in _struct_elements(_field(struct, AREA_PLACEABLES)):
        placeables.append(
            SavedPlaceable(
                template_resref=_text(entry, OBJECT_TEMPLATE_RESREF),
                position=_floats(entry, OBJECT_POSITION, (0.0, 0.0, 0.0))[:3],
                orientation=_floats(entry, OBJECT_ORIENTATION, (0.0, 0.0, 0.0, 1.0))[:4],
                object_id=_int(entry, OBJECT_ID),
                state=_int(entry, PLACEABLE_STATE),
                usable=_int(entry, PLACEABLE_USABLE) != 0,
                active=_int(entry, OBJECT_ACTIVE) != 0,
                tag=_text(entry, OBJECT_TAG),
                plot=_int(entry, OBJECT_PLOT) != 0,
            )
        )
    creatures = [
        _parse_creature_entry(entry)
        for entry in _struct_elements(_field(struct, AREA_CREATURES))
    ]
    waypoints = []
    for entry in _struct_elements(_field(struct, AREA_WAYPOINTS)):
        waypoints.append(
            SavedWaypoint(
                tag=_text(entry, OBJECT_TAG),
                position=_floats(entry, OBJECT_POSITION, (0.0, 0.0, 0.0))[:3],
                orientation=_floats(entry, OBJECT_ORIENTATION, (0.0, 0.0, 0.0, 1.0))[:4],
                object_id=_int(entry, OBJECT_ID),
                active=_int(entry, OBJECT_ACTIVE) != 0,
                map_note=_int(entry, WAYPOINT_MAP_NOTE) != 0,
                map_note_enabled=_int(entry, WAYPOINT_MAP_NOTE_ENABLED) != 0,
                map_note_type=_int(entry, WAYPOINT_MAP_NOTE_TYPE),
            )
        )
    triggers: list[SavedTrigger] = []
    for entry in _struct_elements(_field(struct, AREA_TRIGGERS)):
        triggers.append(
            SavedTrigger(
                tag=_text(entry, OBJECT_TAG),
                template_resref=_text(entry, OBJECT_TEMPLATE_RESREF),
                position=_floats(entry, OBJECT_POSITION, (0.0, 0.0, 0.0))[:3],
                orientation=_floats(entry, OBJECT_ORIENTATION, (0.0, 0.0, 0.0, 1.0))[:4],
                object_id=_int(entry, OBJECT_ID),
                active=_int(entry, OBJECT_ACTIVE) != 0,
                event_script=_text(entry, OBJECT_EVENT_SCRIPT),
                trigger_type=_int(entry, TRIGGER_TYPE),
            )
        )
    triggers_field = _field(struct, AREA_TRIGGERS)
    trigger_count = len(triggers)
    if not triggers and triggers_field is not None:
        trigger_struct = _as_struct(triggers_field.value)
        if trigger_struct is not None and trigger_struct.template_index == -1:
            trigger_count = len(trigger_struct.fields)
        elif isinstance(triggers_field.value, list):
            trigger_count = len(triggers_field.value)
        elif trigger_struct is not None:
            trigger_count = 1
    return SavedArea(
        resref=_text(struct, AREA_TEMPLATE_RESREF),
        object_id=_int(struct, AREA_OBJECT_ID),
        placeables=tuple(placeables),
        creatures=tuple(creatures),
        waypoints=tuple(waypoints),
        triggers=tuple(triggers),
        trigger_count=trigger_count,
        sound_count=len(_struct_elements(_field(struct, AREA_SOUNDS))),
        area_map=_ints(struct, AREA_MAP),
        rooms_viewed=_ints(struct, AREA_ROOMS_VIEWED),
        min_creature_importance=_int(struct, AREA_MIN_CREATURE_IMPORTANCE),
    )


def parse_save_bytes(
    data: bytes, metadata: SaveMetadata | None = None, source: str = "<memory>"
) -> SaveGame:
    document = gff4.read_gff4_bytes(data, max_elements=5_000_000)
    header = document.header
    if header.file_type.strip() != "SAVE":
        raise SaveGameError(f"{source}: not a SAVE file ({header.file_type!r})")
    if header.signature != "V4.0" or header.platform != "PC  ":
        raise SaveGameError(f"{source}: unsupported save header")
    root = document.top_level
    version = _as_struct(_field(root, SAVE_VERSION))
    campaign = _as_struct(_field(root, 16000))
    party = _as_struct(_field(root, PARTY_LIST))
    plot_manager = _as_struct(_field(party, PARTY_PLOT_MANAGER))
    plots: list[SavedPlotFlag] = []
    for entry in _struct_elements(_field(plot_manager, PLOT_LIST)):
        plots.append(
            SavedPlotFlag(
                guid=_text(entry, PLOT_GUID),
                words=(
                    _int(entry, PLOT_FLAGS_1) & 0xFFFFFFFF,
                    _int(entry, PLOT_FLAGS_2) & 0xFFFFFFFF,
                    _int(entry, PLOT_FLAGS_3) & 0xFFFFFFFF,
                    _int(entry, PLOT_FLAGS_4) & 0xFFFFFFFF,
                ),
            )
        )
    unread_field = _field(plot_manager, JOURNAL_UNREAD_CODEX_LIST)
    unread: list[str] = []
    if unread_field is not None and isinstance(unread_field.value, list):
        unread = [_clean(entry) for entry in unread_field.value if isinstance(entry, str)]
    journal = _as_struct(_field(campaign, CAMPAIGN_JOURNAL))
    def parse_journal(entries: list[gff4.Struct]) -> tuple[SavedJournalEntry, ...]:
        out: list[SavedJournalEntry] = []
        for entry in entries:
            title_strref, title = _tlk(entry, JOURNAL_TITLE)
            text_strref, text = _tlk(entry, JOURNAL_TEXT)
            out.append(
                SavedJournalEntry(
                    resref=_text(entry, JOURNAL_RESREF),
                    title=title,
                    title_strref=title_strref,
                    text=text,
                    text_strref=text_strref,
                    parent_plot=_text(entry, JOURNAL_PARENT_PLOT),
                    area_tag=_text(entry, JOURNAL_AREA_TAG),
                    offer_id=_text(entry, JOURNAL_OFFER_ID),
                    completed=_int(entry, JOURNAL_QUEST_COMPLETED) != 0,
                    group_name=_text(entry, JOURNAL_QUEST_GROUP),
                    updated=_int(entry, JOURNAL_QUEST_UPDATED) != 0,
                )
            )
        return tuple(out)
    journal_active = parse_journal(_struct_elements(_field(journal, JOURNAL_ACTIVE_LIST)))
    journal_completed = parse_journal(_struct_elements(_field(journal, JOURNAL_COMPLETE_LIST)))
    story_plot = _text(journal, JOURNAL_STORY_PLOT)
    story_strref, story_text = _tlk(journal, JOURNAL_STORY_TEXT)
    journal_orphans = parse_journal(_struct_elements(_field(journal, JOURNAL_ORPHAN_LIST)))
    journal_destinations = tuple(
        SavedJournalDestination(
            tag=_text(entry, JOURNAL_DESTINATION_TAG),
            plots=_string_list(entry, JOURNAL_DESTINATION_PLOTS),
        )
        for entry in _struct_elements(_field(journal, JOURNAL_DESTINATION_LIST))
    )
    journal_conversations = tuple(
        SavedConversation(
            lines=tuple(
                SavedConversationLine(
                    first=_int(line, CONVERSATION_LINE_FIRST),
                    second=_int(line, CONVERSATION_LINE_SECOND),
                    flag=_int(line, CONVERSATION_LINE_FLAG),
                )
                for line in _struct_elements(_field(entry, JOURNAL_CONVERSATION_LINES))
            )
        )
        for entry in _struct_elements(_field(journal, JOURNAL_CONVERSATION_LIST))
    )
    plot_groups = tuple(
        SavedPlotGroup(
            name=_text(group, JOURNAL_GROUP_NAME),
            flag1=_int(group, JOURNAL_GROUP_FLAG1),
            flag2=_int(group, JOURNAL_GROUP_FLAG2),
            group_type=_int(group, JOURNAL_GROUP_TYPE),
        )
        for group in _struct_elements(_field(journal, JOURNAL_GROUP_LIST))
    )
    group_hostilities = tuple(
        SavedGroupHostility(
            group_id=_signed32(_int(entry, GROUP_HOSTILITY_GROUP)),
            hostiles=_ints(entry, GROUP_HOSTILITY_HOSTILES),
        )
        for entry in _struct_elements(_field(campaign, GROUP_HOSTILITY_LIST))
    )
    areas_structs = _struct_elements(_field(root, AREA_LIST))
    areas = tuple(_parse_area(entry) for entry in areas_structs)
    approvals: list[SavedApproval] = []
    for entry in _struct_elements(_field(party, PARTY_APPROVAL_LIST)):
        description_strref, description = _tlk(entry, PARTY_APPROVAL_DESC)
        approvals.append(
            SavedApproval(
                object_id=_int(entry, PARTY_APPROVAL_ID),
                approval=_int(entry, PARTY_APPROVAL_LEVEL),
                description=description,
                description_strref=description_strref,
            )
        )
    return SaveGame(
        version_build=_int(version, SAVE_BUILD_NUMBER),
        version_internal=_int(version, SAVE_VERSION_INTERNAL),
        cheat_used=_int(version, SAVE_CHEAT_USED) != 0,
        campaign_resource=_text(campaign, CAMPAIGN_RESOURCE),
        areas=areas,
        player=_parse_player(root),
        party_leader_id=_int(party, PARTY_LEADER),
        selected_character_id=_int(party, PARTY_SELECTED_CHARACTER),
        money=_int(party, PARTY_MONEY),
        plot_flags=tuple(plots),
        unread_codex=tuple(unread),
        party_followers=tuple(
            _parse_creature_entry(entry)
            for entry in _struct_elements(_field(party, PARTY_POOL_MEMBERS))
        ),
        party_approvals=tuple(approvals),
        metadata=metadata,
        extra_area_count=max(0, len(areas) - 1),
        journal_active=journal_active,
        journal_completed=journal_completed,
        journal_story_plot=story_plot,
        journal_story_text=story_text,
        journal_story_text_strref=story_strref,
        journal_destinations=journal_destinations,
        journal_conversations=journal_conversations,
        journal_orphans=journal_orphans,
        plot_groups=plot_groups,
        group_hostilities=group_hostilities,
    )


def read_save(path: str | Path, metadata_path: str | Path | None = None) -> SaveGame:
    save_path = Path(path)
    data = save_path.read_bytes()
    meta: SaveMetadata | None = None
    if metadata_path is not None:
        meta_path = Path(metadata_path)
    else:
        candidate = Path(str(save_path) + ".met")
        meta_path = candidate if candidate.exists() else None
    if meta_path is not None:
        meta = SaveMetadata.parse_bytes(meta_path.read_bytes(), str(meta_path))
    return parse_save_bytes(data, meta, str(save_path))


@dataclass(frozen=True)
class ProfileAddin:
    name: str
    shown: bool = False
    enabled: bool = False


@dataclass(frozen=True)
class ProfileData:
    build_number: int = 0
    initial_build_number: int = 0
    last_used_profile: str = ""
    addin_count: int = 0
    offer_count: int = 0
    addins: tuple[ProfileAddin, ...] = field(default=())


def read_profile(path: str | Path) -> ProfileData:
    document = gff4.read_gff4_bytes(Path(path).read_bytes())
    if document.header.file_type.strip() != "PSAV":
        raise SaveGameError("not a PSAV profile file")
    root = document.top_level
    addins: list[ProfileAddin] = []
    for entry in _struct_elements(_field(root, PROFILE_ADDINS)):
        addins.append(
            ProfileAddin(
                name=_text(entry, 26102),
                shown=_int(entry, 26103) != 0,
                enabled=_int(entry, 26104) != 0,
            )
        )
    offers_field = _field(root, PROFILE_OFFERS)
    offer_count = 0
    if offers_field is not None:
        offer_struct = _as_struct(offers_field.value)
        if isinstance(offers_field.value, list):
            offer_count = len(offers_field.value)
        elif offer_struct is not None and offer_struct.template_index == -1:
            offer_count = len(offer_struct.fields)
    return ProfileData(
        build_number=_int(root, PROFILE_BUILD_NUMBER),
        initial_build_number=_int(root, PROFILE_INITIAL_BUILD_NUMBER),
        last_used_profile=_text(root, PROFILE_LAST_USED),
        addin_count=len(addins),
        offer_count=offer_count,
        addins=tuple(addins),
    )


@dataclass
class _GffTemplate:
    """Small GFF4 template definition used by the from-scratch save writer."""

    label: int = 0
    fields: list[tuple[int, object, int]] = field(default_factory=list)
    index: int = -1
    size: int = 0
    compiled: list[tuple[int, int, int, int, int, "_GffTemplate | None"]] = field(
        default_factory=list
    )
    #: Deferred templates are assigned the next template index after the
    #: depth-first schema walk, keeping new additions at the end for the
    #: native writer's fixed template table.
    defer: bool = False

    def add(self, label: int, type_spec: object, flags: int = 0) -> "_GffTemplate":
        self.fields.append((label, type_spec, flags))
        return self


def _compile_gff4_schema(root: _GffTemplate) -> list[_GffTemplate]:
    templates: list[_GffTemplate] = []
    lookup: dict[int, int] = {}
    deferred: list[_GffTemplate] = []
    deferred_ids: set[int] = set()

    def register(template: _GffTemplate, force: bool = False) -> int:
        key = id(template)
        if key in lookup:
            return lookup[key]
        if template.defer and not force:
            if key not in deferred_ids:
                deferred_ids.add(key)
                deferred.append(template)
            return -1
        index = len(templates)
        lookup[key] = index
        template.index = index
        templates.append(template)
        for _, type_spec, _ in template.fields:
            if isinstance(type_spec, _GffTemplate):
                register(type_spec)
        return index

    register(root)
    if templates[0] is not root:
        raise SaveGameError("root template must be template 0")
    for template in deferred:
        register(template, True)

    sizes: dict[int, int] = {}

    def compute_size(template: _GffTemplate) -> int:
        key = id(template)
        if key in sizes:
            return sizes[key]
        offset = 0
        for _, type_spec, flags in template.fields:
            if isinstance(type_spec, _GffTemplate):
                field_size = 4 if (flags & gff4.FLAG_LIST) else compute_size(type_spec)
            elif type_spec == 17:
                field_size = 8
            elif type_spec == 14:
                field_size = 4
            else:
                field_size = gff4.TYPE_SIZES[int(type_spec)]
            align = min(4, field_size)
            offset = (offset + align - 1) // align * align + field_size
        sizes[key] = (offset + 3) // 4 * 4
        template.size = sizes[key]
        return template.size

    for template in templates:
        compute_size(template)

    for template in templates:
        offset = 0
        compiled: list[tuple[int, int, int, int, int, "_GffTemplate | None"]] = []
        for label, type_spec, flags in template.fields:
            child: _GffTemplate | None = None
            if isinstance(type_spec, _GffTemplate):
                child = type_spec
                code = child.index
                field_size = 4 if (flags & gff4.FLAG_LIST) else child.size
            elif type_spec == 17:
                code = 17
                field_size = 8
            elif type_spec == 14:
                code = 14
                field_size = 4
            else:
                code = int(type_spec)
                field_size = gff4.TYPE_SIZES[code]
            align = min(4, field_size)
            offset = (offset + align - 1) // align * align
            compiled.append((label, code, flags, offset, field_size, child))
            offset += field_size
        template.compiled = compiled
    return templates


def _encode_gff4(
    root: _GffTemplate,
    root_values: dict[int, object],
    file_type: str,
    type_version: str = "V1.1",
) -> bytes:
    """Serialize a schema and values into a GFF V4.0 payload.

    This is the inverse of the subset of GFF4 used by SAVE and SVMT: inline
    structs, inline struct lists, pointer strings and the fixed tlkString
    (string-ref + pointer to a length-prefixed UTF-16 string) used by save
    files.  Layout is deterministic and mirrored by ``savegame.cpp``.
    """

    templates = _compile_gff4_schema(root)
    template_count = len(templates)
    field_count = sum(len(template.compiled) for template in templates)
    field_offset = 0x1C + 16 * template_count
    data_offset = (field_offset + 12 * field_count + 3) // 4 * 4
    if len(file_type) != 4 or len(type_version) != 4:
        raise SaveGameError("GFF4 file/type version must be four ASCII characters")

    header = bytearray(
        b"GFF " + b"V4.0" + b"PC  " + file_type.encode("ascii") + type_version.encode("ascii")
    )
    header += struct.pack("<II", template_count, data_offset)
    template_table = bytearray()
    declaration_table = bytearray()
    next_field_offset = field_offset
    for template in templates:
        has_fields = bool(template.compiled)
        template_table += struct.pack(">I", template.label)
        template_table += struct.pack(
            "<III",
            len(template.compiled),
            next_field_offset if has_fields else 0xFFFFFFFF,
            template.size,
        )
        if has_fields:
            next_field_offset += 12 * len(template.compiled)
    for template in templates:
        for label, code, flags, offset, _, _ in template.compiled:
            declaration_table += struct.pack("<III", label, (flags << 16) | code, offset)

    data = bytearray(templates[0].size)
    cursor = len(data)

    def ensure(end: int) -> None:
        nonlocal cursor
        if end > len(data):
            data.extend(b"\x00" * (end - len(data)))
        if end > cursor:
            cursor = end

    def alloc(size: int) -> int:
        nonlocal cursor
        cursor = (cursor + 3) // 4 * 4
        start = cursor
        ensure(start + size)
        return start

    def add_string(text: str) -> int:
        if not text:
            return 0xFFFFFFFF
        encoded = text.encode("utf-16-le")
        units = len(encoded) // 2
        start = alloc(4 + len(encoded))
        struct.pack_into("<I", data, start, units)
        data[start + 4 : start + 4 + len(encoded)] = encoded
        return start

    def write_struct(template_index: int, base: int, values: dict[int, object]) -> None:
        template = templates[template_index]
        for label, code, flags, offset, _, child in template.compiled:
            absolute = base + offset
            if child is not None:
                if flags & gff4.FLAG_LIST:
                    entries = values.get(label) or []
                    if not entries:
                        ensure(absolute + 4)
                        struct.pack_into("<I", data, absolute, 0xFFFFFFFF)
                        continue
                    block = alloc(4 + len(entries) * child.size)
                    ensure(absolute + 4)
                    struct.pack_into("<I", data, absolute, block)
                    struct.pack_into("<I", data, block, len(entries))
                    for index, entry in enumerate(entries):
                        write_struct(child.index, block + 4 + index * child.size, entry)
                else:
                    write_struct(child.index, absolute, values.get(label) or {})
                continue
            if (flags & gff4.FLAG_LIST) and code != 14:
                entries = list(values.get(label) or [])
                if not entries:
                    ensure(absolute + 4)
                    struct.pack_into("<I", data, absolute, 0xFFFFFFFF)
                    continue
                formats = {0: ("<B", 1), 1: ("<b", 1), 2: ("<H", 2), 3: ("<h", 2),
                           4: ("<I", 4), 5: ("<i", 4), 6: ("<Q", 8), 7: ("<q", 8),
                           8: ("<f", 4)}
                fmt, width = formats.get(code, ("<I", 4))
                block = alloc(4 + len(entries) * width)
                ensure(absolute + 4)
                struct.pack_into("<I", data, absolute, block)
                struct.pack_into("<I", data, block, len(entries))
                for index, entry in enumerate(entries):
                    struct.pack_into(fmt, data, block + 4 + index * width, int(entry))
                continue
            if code == 14:
                if flags & gff4.FLAG_LIST:
                    entries = list(values.get(label) or [])
                    if not entries:
                        ensure(absolute + 4)
                        struct.pack_into("<I", data, absolute, 0xFFFFFFFF)
                        continue
                    block = alloc(4 + 4 * len(entries))
                    ensure(absolute + 4)
                    struct.pack_into("<I", data, absolute, block)
                    struct.pack_into("<I", data, block, len(entries))
                    for index, entry in enumerate(entries):
                        struct.pack_into("<I", data, block + 4 + index * 4, add_string(str(entry or "")))
                    continue
                pointer = add_string(str(values.get(label, "") or ""))
                ensure(absolute + 4)
                struct.pack_into("<I", data, absolute, pointer)
                continue
            if code == 17:
                raw = values.get(label)
                if isinstance(raw, tuple):
                    strref, text = raw
                elif isinstance(raw, dict):
                    strref, text = raw.get("strref", 0), raw.get("text", "")
                else:
                    strref, text = 0, str(raw or "")
                pointer = add_string(str(text or ""))
                ensure(absolute + 8)
                struct.pack_into("<II", data, absolute, int(strref or 0), pointer)
                continue
            value = values.get(label, 0)
            if code == 0:
                ensure(absolute + 1)
                struct.pack_into("<B", data, absolute, int(value) & 0xFF)
            elif code == 2:
                ensure(absolute + 2)
                struct.pack_into("<H", data, absolute, int(value) & 0xFFFF)
            elif code == 4:
                ensure(absolute + 4)
                struct.pack_into("<I", data, absolute, int(value) & 0xFFFFFFFF)
            elif code == 5:
                ensure(absolute + 4)
                struct.pack_into("<i", data, absolute, int(value))
            elif code == 8:
                ensure(absolute + 4)
                struct.pack_into("<f", data, absolute, float(value))
            elif code == 10:
                values3 = list(value)
                ensure(absolute + 12)
                struct.pack_into("<3f", data, absolute, *[float(x) for x in values3[:3]])
            elif code == 13:
                values4 = list(value)
                ensure(absolute + 16)
                struct.pack_into("<4f", data, absolute, *[float(x) for x in values4[:4]])
            else:
                raise SaveGameError(f"unsupported save scalar type {code}")

    write_struct(0, 0, root_values)
    padding = data_offset - (field_offset + 12 * field_count)
    return bytes(header + template_table + declaration_table + b"\x00" * padding + data)


def _save_schema(include_morph: bool = False) -> tuple[_GffTemplate, dict[str, _GffTemplate]]:
    version = _GffTemplate().add(SAVE_CHEAT_USED, 0).add(SAVE_BUILD_NUMBER, 5).add(
        SAVE_VERSION_INTERNAL, 5
    )
    journal_entry = (
        _GffTemplate()
        .add(JOURNAL_TITLE, 17)
        .add(JOURNAL_TEXT, 17)
        .add(JOURNAL_PARENT_PLOT, 14)
        .add(JOURNAL_RESREF, 14)
        .add(JOURNAL_AREA_TAG, 14)
        .add(JOURNAL_QUEST_COMPLETED, 0)
        .add(JOURNAL_QUEST_GROUP, 14)
        .add(JOURNAL_QUEST_UPDATED, 0)
        .add(JOURNAL_OFFER_ID, 14)
    )
    destination = (
        _GffTemplate()
        .add(JOURNAL_DESTINATION_TAG, 14)
        .add(JOURNAL_DESTINATION_PLOTS, 14, gff4.FLAG_LIST)
    )
    conversation_line = (
        _GffTemplate()
        .add(CONVERSATION_LINE_FIRST, 4)
        .add(CONVERSATION_LINE_SECOND, 4)
        .add(CONVERSATION_LINE_FLAG, 0)
    )
    conversation = _GffTemplate().add(
        JOURNAL_CONVERSATION_LINES,
        conversation_line,
        gff4.FLAG_LIST | gff4.FLAG_STRUCT,
    )
    plot_group = (
        _GffTemplate()
        .add(JOURNAL_GROUP_NAME, 14)
        .add(JOURNAL_GROUP_FLAG1, 0)
        .add(JOURNAL_GROUP_FLAG2, 0)
        .add(JOURNAL_GROUP_TYPE, 2)
    )
    group_hostility = (
        _GffTemplate(defer=True)
        .add(GROUP_HOSTILITY_GROUP, 4)
        .add(GROUP_HOSTILITY_HOSTILES, 4, gff4.FLAG_LIST)
    )
    journal = (
        _GffTemplate()
        .add(JOURNAL_ACTIVE_LIST, journal_entry, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
        .add(JOURNAL_COMPLETE_LIST, journal_entry, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
        .add(JOURNAL_STORY_PLOT, 14)
        .add(JOURNAL_STORY_TEXT, 17)
        .add(JOURNAL_DESTINATION_LIST, destination, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
        .add(JOURNAL_CONVERSATION_LIST, conversation, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
        .add(JOURNAL_ORPHAN_LIST, journal_entry, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
        .add(JOURNAL_GROUP_LIST, plot_group, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
    )
    campaign = (
        _GffTemplate()
        .add(CAMPAIGN_RESOURCE, 14)
        .add(CAMPAIGN_JOURNAL, journal, gff4.FLAG_STRUCT)
        .add(GROUP_HOSTILITY_LIST, group_hostility, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
    )

    creature_stat = (
        _GffTemplate()
        .add(CREATURE_STAT_PROPERTY_INDEX, 2)
        .add(CREATURE_STAT_PROPERTY_BASE, 8)
        .add(CREATURE_STAT_PROPERTY_MODIFIER, 8)
        .add(CREATURE_STAT_PROPERTY_CURRENT, 8)
        .add(CREATURE_STAT_PROPERTY_REGEN, 5)
        .add(CREATURE_STAT_PROPERTY_COMREGEN, 5)
    )
    creature_stats = (
        _GffTemplate()
        .add(CREATURE_STAT_PROPERTY_LIST, creature_stat, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
        .add(PLAYER_SPELL_LIST, 4, gff4.FLAG_LIST)
        .add(PLAYER_TALENT_LIST, 4, gff4.FLAG_LIST)
        .add(PLAYER_SKILL_LIST, 4, gff4.FLAG_LIST)
    )
    appearance = (
        _GffTemplate()
        .add(APPEARANCE_TYPE, 5)
        .add(APPEARANCE_GENDER, 0)
        .add(APPEARANCE_MORPH_NAME, 14)
    )
    player = (
        _GffTemplate()
        .add(OBJECT_TEMPLATE_RESREF, 14)
        .add(OBJECT_POSITION, 10)
        .add(OBJECT_ORIENTATION, 13)
        .add(OBJECT_ID, 5)
        .add(OBJECT_NAME, 17)
        .add(OBJECT_ACTIVE, 0)
        .add(PLAYER_APPEARANCE, appearance, gff4.FLAG_STRUCT)
        .add(PLAYER_SOUND_SET, 14)
        .add(OBJECT_PLOT, 0)
        .add(CREATURE_STATS, creature_stats, gff4.FLAG_STRUCT)
        .add(PLAYER_PORTRAIT_PITCH, 8)
        .add(PLAYER_PORTRAIT_YAW, 8)
        .add(PLAYER_PORTRAIT_BACKGROUND, 8)
        .add(PLAYER_PORTRAIT_EXPRESSION, 8)
        .add(PLAYER_PORTRAIT_DISTANCE, 8)
        .add(PLAYER_PORTRAIT_HORIZONTAL, 8)
        .add(PLAYER_PORTRAIT_VERTICAL, 8)
    )
    if include_morph:
        player.add(PLAYER_CHAR_MORPH, 0, gff4.FLAG_LIST)
    player_section = (
        _GffTemplate()
        .add(PLAYER_CHAR_CHAR, player, gff4.FLAG_STRUCT)
        .add(PLAYER_MAP_ZOOM, 8)
        .add(PLAYER_MAP_LEGEND, 0)
        .add(PLAYER_TIME_PLAYED, 5)
    )

    plot_entry = (
        _GffTemplate()
        .add(PLOT_GUID, 14)
        .add(PLOT_FLAGS_1, 4)
        .add(PLOT_FLAGS_2, 4)
        .add(PLOT_FLAGS_3, 4)
        .add(PLOT_FLAGS_4, 4)
    )
    plot_manager = (
        _GffTemplate()
        .add(PLOT_LIST, plot_entry, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
        .add(JOURNAL_UNREAD_CODEX_LIST, 14, gff4.FLAG_LIST)
    )

    placeable = (
        _GffTemplate()
        .add(OBJECT_TEMPLATE_RESREF, 14)
        .add(OBJECT_POSITION, 10)
        .add(OBJECT_ORIENTATION, 13)
        .add(OBJECT_ID, 5)
        .add(PLACEABLE_STATE, 5)
        .add(PLACEABLE_USABLE, 0)
        .add(OBJECT_ACTIVE, 0)
        .add(OBJECT_TAG, 14)
        .add(OBJECT_PLOT, 0)
    )
    creature = (
        _GffTemplate()
        .add(OBJECT_TEMPLATE_RESREF, 14)
        .add(OBJECT_POSITION, 10)
        .add(OBJECT_ORIENTATION, 13)
        .add(OBJECT_ID, 5)
        .add(OBJECT_ACTIVE, 0)
        .add(OBJECT_TAG, 14)
        .add(OBJECT_PLOT, 0)
        .add(CREATURE_STATS, creature_stats, gff4.FLAG_STRUCT)
        .add(OBJECT_RANK, 4)
        .add(CREATURE_GROUP, 4)
        .add(CREATURE_TEAM, 5)
    )
    approval = (
        _GffTemplate()
        .add(PARTY_APPROVAL_ID, 4)
        .add(PARTY_APPROVAL_LEVEL, 5)
        .add(PARTY_APPROVAL_DESC, 17)
    )
    party = (
        _GffTemplate()
        .add(PARTY_LEADER, 4)
        .add(PARTY_SELECTED_CHARACTER, 4)
        .add(PARTY_MONEY, 5)
        .add(PARTY_POOL_MEMBERS, creature, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
        .add(PARTY_PLOT_MANAGER, plot_manager, gff4.FLAG_STRUCT)
        .add(PARTY_APPROVAL_LIST, approval, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
    )
    waypoint = (
        _GffTemplate()
        .add(OBJECT_POSITION, 10)
        .add(OBJECT_ORIENTATION, 13)
        .add(OBJECT_ID, 5)
        .add(OBJECT_ACTIVE, 0)
        .add(OBJECT_TAG, 14)
        .add(WAYPOINT_MAP_NOTE, 0)
        .add(WAYPOINT_MAP_NOTE_ENABLED, 0)
        .add(WAYPOINT_MAP_NOTE_TYPE, 4)
    )
    trigger = (
        _GffTemplate()
        .add(OBJECT_ID, 5)
        .add(OBJECT_TAG, 14)
        .add(OBJECT_POSITION, 10)
        .add(OBJECT_ORIENTATION, 13)
        .add(OBJECT_TEMPLATE_RESREF, 14)
        .add(OBJECT_ACTIVE, 0)
        .add(OBJECT_EVENT_SCRIPT, 14)
        .add(TRIGGER_TYPE, 5)
    )
    area = (
        _GffTemplate()
        .add(AREA_TEMPLATE_RESREF, 14)
        .add(AREA_OBJECT_ID, 4)
        .add(AREA_PLACEABLES, placeable, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
        .add(AREA_CREATURES, creature, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
        .add(AREA_WAYPOINTS, waypoint, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
        .add(AREA_MIN_CREATURE_IMPORTANCE, 5)
        .add(AREA_TRIGGERS, trigger, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
    )

    root = (
        _GffTemplate()
        .add(16000, campaign, gff4.FLAG_STRUCT)
        .add(AREA_LIST, area, gff4.FLAG_LIST | gff4.FLAG_STRUCT)
        .add(PLAYER_CHAR, player_section, gff4.FLAG_STRUCT)
        .add(PARTY_LIST, party, gff4.FLAG_STRUCT)
        .add(SAVE_VERSION, version, gff4.FLAG_STRUCT)
    )
    schemas = {
        "version": version,
        "campaign": campaign,
        "journal_entry": journal_entry,
        "journal": journal,
        "destination": destination,
        "conversation_line": conversation_line,
        "conversation": conversation,
        "plot_group": plot_group,
        "group_hostility": group_hostility,
        "creature_stat": creature_stat,
        "creature_stats": creature_stats,
        "appearance": appearance,
        "player": player,
        "player_section": player_section,
        "plot_entry": plot_entry,
        "plot_manager": plot_manager,
        "approval": approval,
        "party": party,
        "placeable": placeable,
        "creature": creature,
        "waypoint": waypoint,
        "area": area,
    }
    return root, schemas


def _metadata_schema() -> _GffTemplate:
    return (
        _GffTemplate()
        .add(META_DESCRIPTION, 14)
        .add(META_AREA_NAME, 14)
        .add(META_TIME_PLAYED, 5)
        .add(META_LEVEL, 5)
        .add(META_CLASS, 5)
        .add(META_GENDER, 5)
        .add(META_RACE, 5)
        .add(META_BACKGROUND, 5)
        .add(META_NAME, 14)
        .add(META_SAVE_NAME, 14)
        .add(META_MODULE_LIST, 14)
        .add(META_MODULE_OVERRIDE_LIST, 14)
    )


def build_metadata_bytes(metadata: SaveMetadata) -> bytes:
    """Serialize a fresh SVMT `.met` metadata file (same schema as retail)."""

    values = {
        META_DESCRIPTION: metadata.description,
        META_AREA_NAME: metadata.area_name,
        META_TIME_PLAYED: metadata.time_played,
        META_LEVEL: metadata.level,
        META_CLASS: metadata.class_id,
        META_GENDER: metadata.gender,
        META_RACE: metadata.race,
        META_BACKGROUND: metadata.background,
        META_NAME: metadata.name,
        META_SAVE_NAME: metadata.save_name,
        META_MODULE_LIST: metadata.module_list,
        META_MODULE_OVERRIDE_LIST: metadata.module_override_list,
    }
    return _encode_gff4(_metadata_schema(), values, "SVMT", "V1.1")


def build_save_bytes(save: SaveGame) -> bytes:
    """Serialize a complete SAVE V1.1 GFF4 from the model, without a base save.

    Used for a New Game session that has no loaded save to patch.  The layout
    uses the same root field ids and nested field types as retail saves, but
    only carries the gameplay fields this runtime understands; engine-only
    campaign/world/journal blocks are omitted.
    """

    root, _ = _save_schema(bool(save.player.morph_blob))
    player = save.player

    def _creature_values(item: SavedCreature) -> dict[int, object]:
        return {
            OBJECT_TEMPLATE_RESREF: item.template_resref,
            OBJECT_POSITION: list(item.position),
            OBJECT_ORIENTATION: list(item.orientation),
            OBJECT_ID: item.object_id,
            OBJECT_ACTIVE: 1 if item.active else 0,
            OBJECT_TAG: item.tag,
            OBJECT_PLOT: 1 if item.plot else 0,
            CREATURE_STATS: {
                CREATURE_STAT_PROPERTY_LIST: (
                    [
                        {
                            CREATURE_STAT_PROPERTY_INDEX: CREATURE_HEALTH_PROPERTY_INDEX,
                            CREATURE_STAT_PROPERTY_BASE: float(item.max_health),
                            CREATURE_STAT_PROPERTY_MODIFIER: 0.0,
                            CREATURE_STAT_PROPERTY_CURRENT: float(item.health),
                            CREATURE_STAT_PROPERTY_REGEN: 0,
                            CREATURE_STAT_PROPERTY_COMREGEN: 0,
                        }
                    ]
                    if item.health or item.max_health
                    else []
                )
            },
            OBJECT_RANK: item.rank,
            CREATURE_GROUP: item.group_id,
            CREATURE_TEAM: item.team_id,
        }

    areas: list[dict[int, object]] = []
    for area in save.areas:
        placeables = []
        for item in area.placeables:
            placeables.append(
                {
                    OBJECT_TEMPLATE_RESREF: item.template_resref,
                    OBJECT_POSITION: list(item.position),
                    OBJECT_ORIENTATION: list(item.orientation),
                    OBJECT_ID: item.object_id,
                    PLACEABLE_STATE: item.state,
                    PLACEABLE_USABLE: 1 if item.usable else 0,
                    OBJECT_ACTIVE: 1 if item.active else 0,
                    OBJECT_TAG: item.tag,
                    OBJECT_PLOT: 1 if item.plot else 0,
                }
            )
        creatures = [_creature_values(item) for item in area.creatures]
        waypoints = []
        for item in area.waypoints:
            waypoints.append(
                {
                    OBJECT_POSITION: list(item.position),
                    OBJECT_ORIENTATION: list(item.orientation),
                    OBJECT_ID: item.object_id,
                    OBJECT_ACTIVE: 1 if item.active else 0,
                    OBJECT_TAG: item.tag,
                    WAYPOINT_MAP_NOTE: 1 if item.map_note else 0,
                    WAYPOINT_MAP_NOTE_ENABLED: 1 if item.map_note_enabled else 0,
                    WAYPOINT_MAP_NOTE_TYPE: item.map_note_type,
                }
            )
        triggers = []
        for item in area.triggers:
            triggers.append(
                {
                    OBJECT_ID: item.object_id,
                    OBJECT_TAG: item.tag,
                    OBJECT_POSITION: list(item.position),
                    OBJECT_ORIENTATION: list(item.orientation),
                    OBJECT_TEMPLATE_RESREF: item.template_resref,
                    OBJECT_ACTIVE: 1 if item.active else 0,
                    OBJECT_EVENT_SCRIPT: item.event_script,
                    TRIGGER_TYPE: item.trigger_type,
                }
            )
        areas.append(
            {
                AREA_TEMPLATE_RESREF: area.resref,
                AREA_OBJECT_ID: area.object_id,
                AREA_PLACEABLES: placeables,
                AREA_CREATURES: creatures,
                AREA_WAYPOINTS: waypoints,
                AREA_MIN_CREATURE_IMPORTANCE: area.min_creature_importance,
                AREA_TRIGGERS: triggers,
            }
        )

    plots = sorted(save.plot_flags, key=lambda item: item.guid.lower())
    plot_values = [
        {
            PLOT_GUID: item.guid,
            PLOT_FLAGS_1: item.words[0] & 0xFFFFFFFF,
            PLOT_FLAGS_2: item.words[1] & 0xFFFFFFFF,
            PLOT_FLAGS_3: item.words[2] & 0xFFFFFFFF,
            PLOT_FLAGS_4: item.words[3] & 0xFFFFFFFF,
        }
        for item in plots
    ]
    def _journal_values(entries: tuple[SavedJournalEntry, ...]) -> list[dict[int, object]]:
        out: list[dict[int, object]] = []
        for entry in entries:
            out.append(
                {
                    JOURNAL_TITLE: (entry.title_strref, entry.title),
                    JOURNAL_TEXT: (entry.text_strref, entry.text),
                    JOURNAL_PARENT_PLOT: entry.parent_plot,
                    JOURNAL_RESREF: entry.resref,
                    JOURNAL_AREA_TAG: entry.area_tag,
                    JOURNAL_QUEST_COMPLETED: 1 if entry.completed else 0,
                    JOURNAL_QUEST_GROUP: entry.group_name,
                    JOURNAL_QUEST_UPDATED: 1 if entry.updated else 0,
                    JOURNAL_OFFER_ID: entry.offer_id,
                }
            )
        return out

    destination_values = [
        {
            JOURNAL_DESTINATION_TAG: item.tag,
            JOURNAL_DESTINATION_PLOTS: list(item.plots),
        }
        for item in save.journal_destinations
    ]
    conversation_values = [
        {
            JOURNAL_CONVERSATION_LINES: [
                {
                    CONVERSATION_LINE_FIRST: line.first,
                    CONVERSATION_LINE_SECOND: line.second,
                    CONVERSATION_LINE_FLAG: line.flag,
                }
                for line in item.lines
            ]
        }
        for item in save.journal_conversations
    ]
    group_values = [
        {
            JOURNAL_GROUP_NAME: item.name,
            JOURNAL_GROUP_FLAG1: item.flag1,
            JOURNAL_GROUP_FLAG2: item.flag2,
            JOURNAL_GROUP_TYPE: item.group_type,
        }
        for item in save.plot_groups
    ]
    hostility_values = [
        {
            GROUP_HOSTILITY_GROUP: item.group_id,
            GROUP_HOSTILITY_HOSTILES: list(item.hostiles),
        }
        for item in save.group_hostilities
    ]
    values = {
        16000: {
            CAMPAIGN_RESOURCE: save.campaign_resource,
            CAMPAIGN_JOURNAL: {
                JOURNAL_ACTIVE_LIST: _journal_values(save.journal_active),
                JOURNAL_COMPLETE_LIST: _journal_values(save.journal_completed),
                JOURNAL_STORY_PLOT: save.journal_story_plot,
                JOURNAL_STORY_TEXT: (save.journal_story_text_strref, save.journal_story_text),
                JOURNAL_DESTINATION_LIST: destination_values,
                JOURNAL_CONVERSATION_LIST: conversation_values,
                JOURNAL_ORPHAN_LIST: _journal_values(save.journal_orphans),
                JOURNAL_GROUP_LIST: group_values,
            },
            GROUP_HOSTILITY_LIST: hostility_values,
        },
        AREA_LIST: areas,
        PLAYER_CHAR: {
            PLAYER_CHAR_CHAR: {
                OBJECT_TEMPLATE_RESREF: player.template_resref,
                OBJECT_POSITION: list(player.position),
                OBJECT_ORIENTATION: list(player.orientation),
                OBJECT_ID: player.object_id,
                OBJECT_NAME: (player.name_strref, player.name),
                OBJECT_ACTIVE: 1 if player.active else 0,
                PLAYER_APPEARANCE: {
                    APPEARANCE_TYPE: player.appearance_type,
                    APPEARANCE_GENDER: player.appearance_gender,
                    APPEARANCE_MORPH_NAME: player.appearance_morph_name,
                },
                PLAYER_SOUND_SET: player.sound_set,
                OBJECT_PLOT: 0,
                CREATURE_STATS: {
                    CREATURE_STAT_PROPERTY_LIST: [
                        {
                            CREATURE_STAT_PROPERTY_INDEX: item.index,
                            CREATURE_STAT_PROPERTY_BASE: item.base,
                            CREATURE_STAT_PROPERTY_MODIFIER: item.modifier,
                            CREATURE_STAT_PROPERTY_CURRENT: (
                                item.current if item.has_current else item.base + item.modifier
                            ),
                            CREATURE_STAT_PROPERTY_REGEN: 0,
                            CREATURE_STAT_PROPERTY_COMREGEN: 0,
                        }
                        for item in player.stats
                    ],
                    PLAYER_SPELL_LIST: list(player.spells),
                    PLAYER_TALENT_LIST: list(player.talents),
                    PLAYER_SKILL_LIST: list(player.skills),
                },
                PLAYER_PORTRAIT_PITCH: player.portrait.pitch,
                PLAYER_PORTRAIT_YAW: player.portrait.yaw,
                PLAYER_PORTRAIT_BACKGROUND: player.portrait.background,
                PLAYER_PORTRAIT_EXPRESSION: player.portrait.expression,
                PLAYER_PORTRAIT_DISTANCE: player.portrait.distance,
                PLAYER_PORTRAIT_HORIZONTAL: player.portrait.horizontal,
                PLAYER_PORTRAIT_VERTICAL: player.portrait.vertical,
                **(
                    {PLAYER_CHAR_MORPH: list(player.morph_blob)}
                    if player.morph_blob
                    else {}
                ),
            },
            PLAYER_MAP_ZOOM: player.map_zoom,
            PLAYER_MAP_LEGEND: player.map_legend,
            PLAYER_TIME_PLAYED: player.time_played,
        },
        PARTY_LIST: {
            PARTY_LEADER: save.party_leader_id,
            PARTY_SELECTED_CHARACTER: save.selected_character_id,
            PARTY_MONEY: save.money,
            PARTY_POOL_MEMBERS: [_creature_values(item) for item in save.party_followers],
            PARTY_PLOT_MANAGER: {
                PLOT_LIST: plot_values,
                JOURNAL_UNREAD_CODEX_LIST: list(save.unread_codex),
            },
            PARTY_APPROVAL_LIST: [
                {
                    PARTY_APPROVAL_ID: item.object_id,
                    PARTY_APPROVAL_LEVEL: item.approval,
                    PARTY_APPROVAL_DESC: (item.description_strref, item.description),
                }
                for item in save.party_approvals
            ],
        },
        SAVE_VERSION: {
            SAVE_CHEAT_USED: 1 if save.cheat_used else 0,
            SAVE_BUILD_NUMBER: save.version_build,
            SAVE_VERSION_INTERNAL: save.version_internal,
        },
    }
    return _encode_gff4(root, values, "SAVE", "V1.1")


def patch_save_bytes(base: bytes, save: SaveGame) -> bytes:
    """Patch gameplay values into an existing GFF4 save byte buffer.

    This is the first save writer: it keeps the original save's templates,
    untouched campaign/world/journal data and layout, updating only the player
    pose/active state, plot flag words, placeable states and creature
    pose/active/combat fields.  A model read unchanged from the same base
    round-trips byte-for-byte.  Changing string lengths (names, tags) or adding
    plot entries is not supported yet.
    """
    document = gff4.read_gff4_bytes(base, max_elements=5_000_000)
    buffer = bytearray(base)

    def put_int(target: gff4.Struct, label: int, value: int) -> None:
        template = document.templates[target.template_index]
        declaration = next((f for f in template.fields if f.label == label), None)
        if declaration is None:
            return
        offset = target.position + declaration.offset
        code = declaration.type
        if code == 0:
            struct.pack_into("<B", buffer, offset, value & 0xFF)
        elif code == 1:
            struct.pack_into("<b", buffer, offset, value)
        elif code == 2:
            struct.pack_into("<H", buffer, offset, value & 0xFFFF)
        elif code == 3:
            struct.pack_into("<h", buffer, offset, value)
        elif code == 4:
            struct.pack_into("<I", buffer, offset, value & 0xFFFFFFFF)
        elif code == 5:
            struct.pack_into("<i", buffer, offset, value)
        elif code == 6:
            struct.pack_into("<Q", buffer, offset, value & 0xFFFFFFFFFFFFFFFF)
        elif code == 7:
            struct.pack_into("<q", buffer, offset, value)
        elif code == 8:
            struct.pack_into("<f", buffer, offset, float(value))

    def put_float(target: gff4.Struct, label: int, value: float) -> None:
        template = document.templates[target.template_index]
        declaration = next((f for f in template.fields if f.label == label), None)
        if declaration is None or declaration.type != 8:
            return
        struct.pack_into("<f", buffer, target.position + declaration.offset, float(value))

    def patch_creature_health(raw: gff4.Struct, saved: SavedCreature) -> None:
        stats = _as_struct(raw.get(CREATURE_STATS))
        if stats is None:
            return
        for item in _struct_elements(stats.get(CREATURE_STAT_PROPERTY_LIST)):
            if _int(item, CREATURE_STAT_PROPERTY_INDEX, -1) != CREATURE_HEALTH_PROPERTY_INDEX:
                continue
            base = _float_scalar(item, CREATURE_STAT_PROPERTY_BASE)
            modifier = _float_scalar(item, CREATURE_STAT_PROPERTY_MODIFIER)
            parsed_health, parsed_max = _parse_creature_health(raw)
            if saved.health != parsed_health:
                put_float(item, CREATURE_STAT_PROPERTY_CURRENT, float(saved.health))
            if saved.max_health != parsed_max:
                derived = parsed_max - base - modifier
                put_float(
                    item,
                    CREATURE_STAT_PROPERTY_BASE,
                    float(saved.max_health - modifier - derived),
                )
            return

    def put_floats(target: gff4.Struct, label: int, values: tuple[float, ...]) -> None:
        template = document.templates[target.template_index]
        declaration = next((f for f in template.fields if f.label == label), None)
        if declaration is None or declaration.type not in (10, 12, 13, 15, 16):
            return
        offset = target.position + declaration.offset
        for index, entry in enumerate(values):
            if declaration.type == 10 and index >= 3:
                break
            if declaration.type in (12, 13, 15) and index >= 4:
                break
            if declaration.type == 16 and index >= 16:
                break
            struct.pack_into("<f", buffer, offset + index * 4, float(entry))

    base_save = parse_save_bytes(base, save.metadata)
    followers_changed = save.party_followers != base_save.party_followers
    approvals_changed = save.party_approvals != base_save.party_approvals
    group_hostility_changed = save.group_hostilities != base_save.group_hostilities
    journal_changed = (
        save.journal_active,
        save.journal_completed,
        save.journal_story_plot,
        save.journal_story_text,
        save.journal_story_text_strref,
        save.unread_codex,
        save.journal_destinations,
        save.journal_conversations,
        save.journal_orphans,
        save.plot_groups,
    ) != (
        base_save.journal_active,
        base_save.journal_completed,
        base_save.journal_story_plot,
        base_save.journal_story_text,
        base_save.journal_story_text_strref,
        base_save.unread_codex,
        base_save.journal_destinations,
        base_save.journal_conversations,
        base_save.journal_orphans,
        base_save.plot_groups,
    )
    data_offset = document.header.data_offset

    def append_blob(blob: bytes) -> int:
        start = len(buffer)
        buffer.extend(blob)
        return start - data_offset

    def append_string(value: str) -> int:
        if not value:
            return 0xFFFFFFFF
        encoded = value.encode("utf-16-le")
        return append_blob(struct.pack("<I", len(encoded) // 2) + encoded)

    def field_offset(target: gff4.Struct, label: int) -> tuple[int, gff4.FieldDeclaration] | None:
        if not 0 <= target.template_index < len(document.templates):
            return None
        template = document.templates[target.template_index]
        declaration = next((item for item in template.fields if item.label == label), None)
        if declaration is None:
            return None
        return target.position + declaration.offset, declaration

    def write_pointer(target: gff4.Struct, label: int, relative: int) -> None:
        located = field_offset(target, label)
        if located is None:
            return
        offset, _ = located
        struct.pack_into("<I", buffer, offset, relative & 0xFFFFFFFF)

    def write_string(target: gff4.Struct, label: int, value: str) -> None:
        write_pointer(target, label, append_string(value))

    def write_tlk(target: gff4.Struct, label: int, strref: int, text: str) -> None:
        located = field_offset(target, label)
        if located is None:
            return
        offset, _ = located
        pointer = append_string(text)
        struct.pack_into("<II", buffer, offset, int(strref) & 0xFFFFFFFF, pointer & 0xFFFFFFFF)

    def encode_scalar(declaration: gff4.FieldDeclaration, value: object) -> bytes:
        if declaration.type == 0:
            return struct.pack("<B", int(value or 0) & 0xFF)
        if declaration.type == 1:
            return struct.pack("<b", int(value or 0))
        if declaration.type == 2:
            return struct.pack("<H", int(value or 0) & 0xFFFF)
        if declaration.type == 3:
            return struct.pack("<h", int(value or 0))
        if declaration.type == 4:
            return struct.pack("<I", int(value or 0) & 0xFFFFFFFF)
        if declaration.type == 5:
            return struct.pack("<i", int(value or 0))
        if declaration.type == 6:
            return struct.pack("<Q", int(value or 0) & 0xFFFFFFFFFFFFFFFF)
        if declaration.type == 7:
            return struct.pack("<q", int(value or 0))
        if declaration.type == 8:
            return struct.pack("<f", float(value or 0.0))
        return b"\x00" * gff4.TYPE_SIZES.get(declaration.type, 0)

    def write_journal_list(journal: gff4.Struct, label: int,
                           entries: tuple[SavedJournalEntry, ...]) -> None:
        located = field_offset(journal, label)
        if located is None:
            return
        offset, declaration = located
        if not entries:
            struct.pack_into("<I", buffer, offset, 0xFFFFFFFF)
            return
        entry_template = document.templates[declaration.type]
        block = bytearray(4 + len(entries) * entry_template.size)
        struct.pack_into("<I", block, 0, len(entries))
        scalar_values = {
            JOURNAL_QUEST_COMPLETED: lambda item: 1 if item.completed else 0,
            JOURNAL_QUEST_UPDATED: lambda item: 1 if item.updated else 0,
        }
        for index, entry in enumerate(entries):
            base = 4 + index * entry_template.size
            for field_decl in entry_template.fields:
                target = base + field_decl.offset
                if field_decl.type == 14:
                    values = {
                        JOURNAL_PARENT_PLOT: entry.parent_plot,
                        JOURNAL_RESREF: entry.resref,
                        JOURNAL_AREA_TAG: entry.area_tag,
                        JOURNAL_QUEST_GROUP: entry.group_name,
                        JOURNAL_OFFER_ID: entry.offer_id,
                    }
                    pointer = append_string(values.get(field_decl.label, ""))
                    struct.pack_into("<I", block, target, pointer & 0xFFFFFFFF)
                elif field_decl.type == 17:
                    if field_decl.label == JOURNAL_TITLE:
                        strref, text = entry.title_strref, entry.title
                    else:
                        strref, text = entry.text_strref, entry.text
                    struct.pack_into(
                        "<II", block, target, int(strref) & 0xFFFFFFFF,
                        append_string(text) & 0xFFFFFFFF,
                    )
                else:
                    value = scalar_values.get(field_decl.label, lambda _item: 0)(entry)
                    raw = encode_scalar(field_decl, value)
                    block[target : target + len(raw)] = raw
        struct.pack_into("<I", buffer, offset, append_blob(bytes(block)) & 0xFFFFFFFF)

    def write_string_list(target: gff4.Struct, label: int, values: tuple[str, ...]) -> None:
        located = field_offset(target, label)
        if located is None:
            return
        offset, _ = located
        if not values:
            struct.pack_into("<I", buffer, offset, 0xFFFFFFFF)
            return
        block = bytearray(4 + len(values) * 4)
        struct.pack_into("<I", block, 0, len(values))
        for index, value in enumerate(values):
            struct.pack_into("<I", block, 4 + index * 4, append_string(value) & 0xFFFFFFFF)
        struct.pack_into("<I", buffer, offset, append_blob(bytes(block)) & 0xFFFFFFFF)

    def put_u32_block(block: bytearray, offset: int, value: int) -> None:
        struct.pack_into("<I", block, offset, value & 0xFFFFFFFF)

    def encode_structured_fields(
        template,
        values: dict[int, object],
        block: bytearray,
        base: int,
    ) -> None:
        for field_decl in template.fields:
            at = base + field_decl.offset
            label = field_decl.label
            if field_decl.is_list and field_decl.is_struct:
                entries = list(values.get(label) or [])
                if not entries:
                    put_u32_block(block, at, 0xFFFFFFFF)
                    continue
                child_template = document.templates[field_decl.type]
                nested = bytearray(4 + len(entries) * child_template.size)
                put_u32_block(nested, 0, len(entries))
                for index, entry in enumerate(entries):
                    encode_structured_fields(
                        child_template,
                        entry,
                         nested,
                        4 + index * child_template.size,
                    )
                put_u32_block(block, at, append_blob(bytes(nested)))
            elif field_decl.is_struct:
                encode_structured_fields(
                    document.templates[field_decl.type],
                    values.get(label) or {},
                    block,
                    at,
                )
            elif field_decl.type in (10, 12, 13, 15, 16):
                count = {10: 3, 12: 4, 13: 4, 15: 4, 16: 16}[field_decl.type]
                components = list(values.get(label) or [])
                for index in range(count):
                    value = float(components[index]) if index < len(components) else 0.0
                    struct.pack_into("<f", block, at + index * 4, value)
            elif field_decl.is_list and field_decl.type != 14:
                entries = list(values.get(label) or [])
                if not entries:
                    put_u32_block(block, at, 0xFFFFFFFF)
                else:
                    widths = {0: 1, 1: 1, 2: 2, 3: 2, 4: 4, 5: 4, 6: 8, 7: 8, 8: 4}
                    width = widths.get(field_decl.type, 4)
                    nested = bytearray(4 + len(entries) * width)
                    put_u32_block(nested, 0, len(entries))
                    for index, entry in enumerate(entries):
                        raw = encode_scalar(field_decl, entry)
                        nested[4 + index * width : 4 + (index + 1) * width] = raw
                    put_u32_block(block, at, append_blob(bytes(nested)))
            elif field_decl.type == 14:
                if field_decl.is_list:
                    entries = list(values.get(label) or [])
                    if not entries:
                        put_u32_block(block, at, 0xFFFFFFFF)
                    else:
                        nested = bytearray(4 + len(entries) * 4)
                        put_u32_block(nested, 0, len(entries))
                        for index, entry in enumerate(entries):
                            put_u32_block(
                                nested, 4 + index * 4, append_string(str(entry or ""))
                            )
                        put_u32_block(block, at, append_blob(bytes(nested)))
                else:
                    put_u32_block(
                        block, at, append_string(str(values.get(label, "") or ""))
                    )
            elif field_decl.type == 17:
                raw = values.get(label)
                strref, text = raw if isinstance(raw, tuple) else (0, str(raw or ""))
                put_u32_block(block, at, int(strref or 0))
                put_u32_block(block, at + 4, append_string(str(text or "")))
            else:
                raw_value = encode_scalar(field_decl, values.get(label, 0))
                block[at : at + len(raw_value)] = raw_value

    def write_structured_list(
        target: gff4.Struct, label: int, items: list[dict[int, object]]
    ) -> None:
        located = field_offset(target, label)
        if located is None:
            return
        offset, declaration = located
        if not items:
            struct.pack_into("<I", buffer, offset, 0xFFFFFFFF)
            return
        child_template = document.templates[declaration.type]
        block = bytearray(4 + len(items) * child_template.size)
        put_u32_block(block, 0, len(items))
        for index, item in enumerate(items):
            encode_structured_fields(
                child_template, item, block, 4 + index * child_template.size
            )
        struct.pack_into("<I", buffer, offset, append_blob(bytes(block)))

    def write_int_list(target: gff4.Struct, label: int, values: list[int]) -> None:
        located = field_offset(target, label)
        if located is None:
            return
        offset, _ = located
        if not values:
            struct.pack_into("<I", buffer, offset, 0xFFFFFFFF)
            return
        block = bytearray(4 + len(values) * 4)
        put_u32_block(block, 0, len(values))
        for index, value in enumerate(values):
            put_u32_block(block, 4 + index * 4, int(value))
        struct.pack_into("<I", buffer, offset, append_blob(bytes(block)))


    def follower_values(item: SavedCreature) -> dict[int, object]:
        return {
            OBJECT_TEMPLATE_RESREF: item.template_resref,
            OBJECT_POSITION: list(item.position),
            OBJECT_ORIENTATION: list(item.orientation),
            OBJECT_ID: item.object_id,
            OBJECT_ACTIVE: 1 if item.active else 0,
            OBJECT_TAG: item.tag,
            OBJECT_PLOT: 1 if item.plot else 0,
            CREATURE_STATS: {
                CREATURE_STAT_PROPERTY_LIST: (
                    [
                        {
                            CREATURE_STAT_PROPERTY_INDEX: CREATURE_HEALTH_PROPERTY_INDEX,
                            CREATURE_STAT_PROPERTY_BASE: float(item.max_health),
                            CREATURE_STAT_PROPERTY_MODIFIER: 0.0,
                            CREATURE_STAT_PROPERTY_CURRENT: float(item.health),
                            CREATURE_STAT_PROPERTY_REGEN: 0,
                            CREATURE_STAT_PROPERTY_COMREGEN: 0,
                        }
                    ]
                    if item.health or item.max_health
                    else []
                )
            },
            OBJECT_RANK: item.rank,
            CREATURE_GROUP: item.group_id,
            CREATURE_TEAM: item.team_id,
        }

    root = document.top_level
    player_section = _as_struct(root.get(PLAYER_CHAR))
    player_struct = _as_struct(player_section.get(PLAYER_CHAR_CHAR)) if player_section else None
    if player_struct is not None:
        put_floats(player_struct, OBJECT_POSITION, tuple(save.player.position))
        for label, value in (
            (PLAYER_PORTRAIT_PITCH, save.player.portrait.pitch),
            (PLAYER_PORTRAIT_YAW, save.player.portrait.yaw),
            (PLAYER_PORTRAIT_BACKGROUND, save.player.portrait.background),
            (PLAYER_PORTRAIT_EXPRESSION, save.player.portrait.expression),
            (PLAYER_PORTRAIT_DISTANCE, save.player.portrait.distance),
            (PLAYER_PORTRAIT_HORIZONTAL, save.player.portrait.horizontal),
            (PLAYER_PORTRAIT_VERTICAL, save.player.portrait.vertical),
        ):
            put_float(player_struct, label, value)
        # Player stats / ability lists may change after loading an existing save.
        if player_struct is not None:
            stats_struct = _as_struct(player_struct.get(CREATURE_STATS))
            if stats_struct is not None:
                if save.player.stats != base_save.player.stats:
                    write_structured_list(
                        stats_struct,
                        CREATURE_STAT_PROPERTY_LIST,
                        [
                            {
                                CREATURE_STAT_PROPERTY_INDEX: item.index,
                                CREATURE_STAT_PROPERTY_BASE: item.base,
                                CREATURE_STAT_PROPERTY_MODIFIER: item.modifier,
                                CREATURE_STAT_PROPERTY_CURRENT: (
                                    item.current if item.has_current else item.base + item.modifier
                                ),
                                CREATURE_STAT_PROPERTY_REGEN: 0,
                                CREATURE_STAT_PROPERTY_COMREGEN: 0,
                            }
                            for item in save.player.stats
                        ],
                    )
                for label, values, old_values in (
                    (PLAYER_SPELL_LIST, save.player.spells, base_save.player.spells),
                    (PLAYER_TALENT_LIST, save.player.talents, base_save.player.talents),
                    (PLAYER_SKILL_LIST, save.player.skills, base_save.player.skills),
                ):
                    if values == old_values:
                        continue
                    target = (
                        stats_struct
                        if field_offset(stats_struct, label) is not None
                        else player_struct
                    )
                    write_int_list(target, label, list(values))
        put_floats(player_struct, OBJECT_ORIENTATION, tuple(save.player.orientation))
        put_int(player_struct, OBJECT_ACTIVE, 1 if save.player.active else 0)
        appearance = _as_struct(player_struct.get(PLAYER_APPEARANCE))
        if appearance is not None:
            put_int(appearance, APPEARANCE_TYPE, save.player.appearance_type)
            put_int(appearance, APPEARANCE_GENDER, save.player.appearance_gender)

    party = _as_struct(root.get(PARTY_LIST))
    if party is not None:
        put_int(party, PARTY_LEADER, save.party_leader_id)
        put_int(party, PARTY_SELECTED_CHARACTER, save.selected_character_id)
        put_int(party, PARTY_MONEY, save.money)
        if followers_changed:
            write_structured_list(
                party,
                PARTY_POOL_MEMBERS,
                [follower_values(item) for item in save.party_followers],
            )
        if approvals_changed:
            write_structured_list(
                party,
                PARTY_APPROVAL_LIST,
                [
                    {
                        PARTY_APPROVAL_ID: item.object_id,
                        PARTY_APPROVAL_LEVEL: item.approval,
                        PARTY_APPROVAL_DESC: (item.description_strref, item.description),
                    }
                    for item in save.party_approvals
                ],
            )
        plot_manager = _as_struct(party.get(PARTY_PLOT_MANAGER))
        if plot_manager is not None:
            raw_plots = _struct_elements(plot_manager.get(PLOT_LIST))
            by_guid: dict[str, gff4.Struct] = {}
            for entry in raw_plots:
                by_guid[_text(entry, PLOT_GUID).lower()] = entry
            for saved_plot in save.plot_flags:
                entry = by_guid.get(saved_plot.guid.lower())
                if entry is None:
                    continue
                for label, word in zip(
                    (PLOT_FLAGS_1, PLOT_FLAGS_2, PLOT_FLAGS_3, PLOT_FLAGS_4),
                    saved_plot.words,
                ):
                    put_int(entry, label, word)

    raw_areas: list[gff4.Struct] = []
    area_field = root.get(AREA_LIST)
    if area_field is not None:
        outer = _as_struct(area_field)
        if outer is not None and outer.template_index == -1:
            for entry in outer.fields:
                inner = _as_struct(entry)
                if inner is not None:
                    raw_areas.append(inner)
        elif isinstance(area_field.value, list):
            for entry in area_field.value:
                inner = _as_struct(entry)
                if inner is not None:
                    raw_areas.append(inner)
    for raw_area, saved_area in zip(raw_areas, save.areas):
        raw_placeables = _struct_elements(raw_area.get(AREA_PLACEABLES))
        for raw, saved in zip(raw_placeables, saved_area.placeables):
            put_int(raw, PLACEABLE_STATE, saved.state)
            put_int(raw, PLACEABLE_USABLE, 1 if saved.usable else 0)
            put_int(raw, OBJECT_ACTIVE, 1 if saved.active else 0)
            put_int(raw, OBJECT_PLOT, 1 if saved.plot else 0)
        raw_creatures = _struct_elements(raw_area.get(AREA_CREATURES))
        for raw, saved in zip(raw_creatures, saved_area.creatures):
            put_floats(raw, OBJECT_POSITION, tuple(saved.position))
            put_floats(raw, OBJECT_ORIENTATION, tuple(saved.orientation))
            put_int(raw, OBJECT_ACTIVE, 1 if saved.active else 0)
            put_int(raw, OBJECT_PLOT, 1 if saved.plot else 0)
            patch_creature_health(raw, saved)
            put_int(raw, OBJECT_RANK, saved.rank)
            put_int(raw, CREATURE_GROUP, saved.group_id)
            put_int(raw, CREATURE_TEAM, saved.team_id)
        raw_triggers = _struct_elements(raw_area.get(AREA_TRIGGERS))
        for raw, saved in zip(raw_triggers, saved_area.triggers):
            put_int(raw, OBJECT_ACTIVE, 1 if saved.active else 0)
    if journal_changed:
        campaign = _as_struct(root.get(16000))
        journal = _as_struct(campaign.get(CAMPAIGN_JOURNAL)) if campaign is not None else None
        if journal is not None:
            write_journal_list(journal, JOURNAL_ACTIVE_LIST, save.journal_active)
            write_journal_list(journal, JOURNAL_COMPLETE_LIST, save.journal_completed)
            write_string(journal, JOURNAL_STORY_PLOT, save.journal_story_plot)
            write_tlk(
                journal,
                JOURNAL_STORY_TEXT,
                save.journal_story_text_strref,
                save.journal_story_text,
            )
        plot_manager = _as_struct(party.get(PARTY_PLOT_MANAGER)) if party is not None else None
        if plot_manager is not None:
            write_string_list(plot_manager, JOURNAL_UNREAD_CODEX_LIST, save.unread_codex)
        if journal is not None:
            write_structured_list(
                journal,
                JOURNAL_DESTINATION_LIST,
                [
                    {
                        JOURNAL_DESTINATION_TAG: destination.tag,
                        JOURNAL_DESTINATION_PLOTS: list(destination.plots),
                    }
                    for destination in save.journal_destinations
                ],
            )
            write_structured_list(
                journal,
                JOURNAL_CONVERSATION_LIST,
                [
                    {
                        JOURNAL_CONVERSATION_LINES: [
                            {
                                CONVERSATION_LINE_FIRST: line.first,
                                CONVERSATION_LINE_SECOND: line.second,
                                CONVERSATION_LINE_FLAG: line.flag,
                            }
                            for line in conversation.lines
                        ]
                    }
                    for conversation in save.journal_conversations
                ],
            )
            write_journal_list(journal, JOURNAL_ORPHAN_LIST, save.journal_orphans)
            write_structured_list(
                journal,
                JOURNAL_GROUP_LIST,
                [
                    {
                        JOURNAL_GROUP_NAME: group.name,
                        JOURNAL_GROUP_FLAG1: group.flag1,
                        JOURNAL_GROUP_FLAG2: group.flag2,
                        JOURNAL_GROUP_TYPE: group.group_type,
                    }
                    for group in save.plot_groups
                ],
            )
    if group_hostility_changed:
        campaign = _as_struct(root.get(16000))
        if campaign is not None:
            write_structured_list(
                campaign,
                GROUP_HOSTILITY_LIST,
                [
                    {
                        GROUP_HOSTILITY_GROUP: row.group_id,
                        GROUP_HOSTILITY_HOSTILES: list(row.hostiles),
                    }
                    for row in save.group_hostilities
                ],
            )
    return bytes(buffer)


def write_save(base_path: str | Path, output_path: str | Path, save: SaveGame) -> int:
    """Write ``save`` patched onto the ``base_path`` save to ``output_path``.

    The sibling ``.met`` is copied unchanged when present.  Returns the number
    of bytes written to the ``.das`` file.  Older base saves without a party
    pool member field (16204) fall back to a from-scratch save when followers
    changed, because the fixed-layout patch cannot add a field declaration.
    """
    base = Path(base_path)
    output = Path(output_path)
    raw_base = base.read_bytes()
    base_save = parse_save_bytes(raw_base)
    data: bytes
    followers_changed = save.party_followers != base_save.party_followers
    approvals_changed = save.party_approvals != base_save.party_approvals
    triggers_changed = bool(save.areas) and (
        save.areas[0].triggers != base_save.areas[0].triggers
        if base_save.areas
        else bool(save.areas[0].triggers)
    )
    rebuild = False
    if followers_changed or approvals_changed:
        document = gff4.read_gff4_bytes(raw_base, max_elements=5_000_000)
        root = document.top_level
        party = _as_struct(_field(root, PARTY_LIST)) if root is not None else None
        party_fields: set[int] = set()
        if party is not None and 0 <= party.template_index < len(document.templates):
            template = document.templates[party.template_index]
            party_fields = {field.label for field in template.fields}
        if (followers_changed and PARTY_POOL_MEMBERS not in party_fields) or (
            approvals_changed and PARTY_APPROVAL_LIST not in party_fields
        ):
            rebuild = True
    if triggers_changed and not rebuild:
        base_triggers = base_save.areas[0].triggers if base_save.areas else ()
        new_triggers = save.areas[0].triggers
        if not base_triggers or len(base_triggers) != len(new_triggers):
            rebuild = True
    data = build_save_bytes(save) if rebuild else patch_save_bytes(raw_base, save)
    output.write_bytes(data)
    meta = Path(str(base) + ".met")
    if meta.exists():
        Path(str(output) + ".met").write_bytes(meta.read_bytes())
    return len(data)


@dataclass(frozen=True)
class CharacterXml:
    name: str = ""
    folder: str = ""
    portrait: str = ""
    avatar: str = ""
    race: int = 0
    class_id: int = 0
    gender: int = 0
    area: str = ""
    origin: int = 0
    sound_set: str = ""
    money: int = 0
    current_health: int = 0
    max_health: int = 0
    current_stamina: int = 0
    max_stamina: int = 0
    level: int = 0
    xp: int = 0
    xp_needed: int = 0
    platform: str = ""
    tint: int = 0

    @classmethod
    def parse_text(cls, text: str) -> "CharacterXml":
        root = ElementTree.fromstring(text)
        if root.tag != "PlayerCharacter":
            raise SaveGameError("character XML root is not PlayerCharacter")

        def attr(name: str, default: str = "") -> str:
            return root.attrib.get(name, default)

        def int_attr(name: str) -> int:
            try:
                return int(attr(name, "0") or "0")
            except ValueError:
                return 0

        return cls(
            name=attr("Name"),
            folder=attr("Folder"),
            portrait=attr("Portrait"),
            avatar=attr("Avatar"),
            race=int_attr("Race"),
            class_id=int_attr("Class"),
            gender=int_attr("Gender"),
            area=attr("Area"),
            origin=int_attr("Origin"),
            sound_set=attr("SoundSet"),
            money=int_attr("Money"),
            current_health=int_attr("CurrentHealth"),
            max_health=int_attr("MaxHealth"),
            current_stamina=int_attr("CurrentStamina"),
            max_stamina=int_attr("MaxStamina"),
            level=int_attr("Level"),
            xp=int_attr("XP"),
            xp_needed=int_attr("XPNeeded"),
            platform=attr("Platform"),
            tint=int_attr("Tint"),
        )


@dataclass(frozen=True)
class SaveSlotInfo:
    character_folder: str
    save_folder: str
    save_path: Path
    metadata_path: Path | None
    has_character_xml: bool
    character: CharacterXml | None
    metadata: SaveMetadata | None


def parse_character_xml(path: str | Path) -> CharacterXml:
    return CharacterXml.parse_text(Path(path).read_text(encoding="utf-8", errors="replace"))


def discover_save_slots(documents: str | Path) -> list[SaveSlotInfo]:
    """Discover Characters/<folder>/Saves/<slot>/savegame.das (.met).

    Read-only; character XML is optional (Aedan has one, Hero does not).  Order
    is deterministic: character folder name, then save folder name.
    """
    base = Path(documents)
    characters = base / "Characters"
    slots: list[SaveSlotInfo] = []
    if not characters.is_dir():
        return slots
    for character_dir in sorted(p for p in characters.iterdir() if p.is_dir()):
        xml_path = character_dir / f"{character_dir.name}.xml"
        if not xml_path.is_file():
            candidates = sorted(character_dir.glob("*.xml"))
            xml_path = candidates[0] if candidates else xml_path
        character: CharacterXml | None = None
        if xml_path.is_file():
            try:
                character = parse_character_xml(xml_path)
            except (SaveGameError, ElementTree.ParseError, OSError):
                character = None
        saves_dir = character_dir / "Saves"
        if not saves_dir.is_dir():
            continue
        for save_dir in sorted(p for p in saves_dir.iterdir() if p.is_dir()):
            save_path = save_dir / "savegame.das"
            if not save_path.is_file():
                continue
            meta_path = Path(str(save_path) + ".met")
            metadata: SaveMetadata | None = None
            if meta_path.is_file():
                try:
                    metadata = SaveMetadata.parse_bytes(meta_path.read_bytes(), str(meta_path))
                except (GFF4Error, SaveGameError, ValueError):
                    metadata = None
            slots.append(
                SaveSlotInfo(
                    character_folder=character_dir.name,
                    save_folder=save_dir.name,
                    save_path=save_path,
                    metadata_path=meta_path if meta_path.is_file() else None,
                    has_character_xml=xml_path.is_file() and character is not None,
                    character=character,
                    metadata=metadata,
                )
            )
    return slots


def portable_documents_root() -> Path:
    """Default portable Documents root, stored next to the reimplementation.

    ``DAO_SAVES`` overrides the whole Documents-shaped root.  Otherwise walk up
    from this source file to the repository root (the directory holding
    ``PROJECT_STATE.md``) and use ``<root>/saves``; fall back to a ``saves``
    directory beside this module.  This layout matches the Documents tree
    (``Characters/<name>/...`` and ``Settings/Profile.dap``) and stays inside
    the project for portable runs.  It is intentionally gitignored.
    """
    import os

    override = os.environ.get("DAO_SAVES", "").strip()
    if override:
        return Path(override)
    here = Path(__file__).resolve()
    for parent in here.parents:
        if (parent / "PROJECT_STATE.md").is_file():
            return parent / "saves"
    return here.parent / "saves"


def portable_save_path(
    character: str, slot: str, documents: str | Path | None = None
) -> Path:
    """Path of one portable save slot under a Documents-shaped root."""
    root = Path(documents) if documents is not None else portable_documents_root()
    return root / "Characters" / character / "Saves" / slot / "savegame.das"


def copy_character_xml_for(base_save: str | Path, target_save: str | Path) -> bool:
    """Copy a character XML next to a portable save when the base has one."""
    base = Path(base_save)
    target = Path(target_save)
    # .../Characters/<name>/Saves/<slot>/savegame.das
    try:
        characters_index = base.parts.index("Characters")
    except ValueError:
        return False
    if characters_index + 1 >= len(base.parts):
        return False
    character = base.parts[characters_index + 1]
    character_dir = Path(*base.parts[: characters_index + 2])
    xml_path = character_dir / f"{character}.xml"
    if not xml_path.is_file():
        candidates = sorted(character_dir.glob("*.xml"))
        if not candidates:
            return False
        xml_path = candidates[0]
    # target is <root>/Characters/<name>/Saves/<slot>/savegame.das
    parts = target.parts
    target_character_dir = Path(*parts[: parts.index("Characters") + 2]) if "Characters" in parts else target.parent
    target_character_dir.mkdir(parents=True, exist_ok=True)
    destination = target_character_dir / f"{character}.xml"
    if not destination.is_file():
        destination.write_bytes(xml_path.read_bytes())
    return True


def discovery_canonical_lines(slots: list[SaveSlotInfo]) -> list[str]:
    """Deterministic projection for the Python/native discovery comparator."""
    lines: list[str] = []
    by_character: dict[str, list[SaveSlotInfo]] = {}
    for slot in slots:
        by_character.setdefault(slot.character_folder, []).append(slot)
    for folder in sorted(by_character):
        entries = by_character[folder]
        xml = entries[0].character
        has_xml = entries[0].has_character_xml and xml is not None
        fallback_name = next(
            (entry.metadata.name for entry in entries if entry.metadata and entry.metadata.name),
            "",
        )
        lines.append(
            "\t".join(
                [
                    "CHARACTER",
                    folder,
                    "1" if has_xml else "0",
                    xml.name if has_xml and xml else fallback_name,
                    str(xml.race if has_xml and xml else 0),
                    str(xml.class_id if has_xml and xml else 0),
                    str(xml.gender if has_xml and xml else 0),
                    str(xml.origin if has_xml and xml else 0),
                    xml.area if has_xml and xml else "",
                    xml.sound_set if has_xml and xml else "",
                    str(xml.level if has_xml and xml else 0),
                    str(xml.xp if has_xml and xml else 0),
                    str(xml.xp_needed if has_xml and xml else 0),
                    xml.platform if has_xml and xml else "",
                ]
            )
        )
        for slot in entries:
            metadata = slot.metadata
            lines.append(
                "\t".join(
                    [
                        "SLOT",
                        folder,
                        slot.save_folder,
                        "1" if has_xml else "0",
                        "1" if slot.metadata_path is not None else "0",
                        metadata.area_name if metadata else "",
                        metadata.name if metadata else "",
                        str(metadata.time_played if metadata else 0),
                        str(metadata.level if metadata else 0),
                        str(metadata.class_id if metadata else 0),
                        str(metadata.gender if metadata else 0),
                        str(metadata.race if metadata else 0),
                        str(metadata.background if metadata else 0),
                        metadata.save_name if metadata else "",
                    ]
                )
            )
    return lines


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Decode a DAO savegame .das (read-only)")
    parser.add_argument("save", type=Path)
    parser.add_argument("--met", type=Path, default=None)
    parser.add_argument("--limit", type=int, default=0)
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args(argv)
    save = read_save(args.save, args.met)
    if args.summary:
        area = save.area
        print(
            f"build={save.version_build} area={area.resref} "
            f"player={save.player.name!r} pos=({save.player.position[0]:.4f},"
            f"{save.player.position[1]:.4f},{save.player.position[2]:.4f}) "
            f"placeables={len(area.placeables)} creatures={len(area.creatures)} "
            f"waypoints={len(area.waypoints)} plots={len(save.plot_flags)} "
            f"nonzero_plots={sum(1 for p in save.plot_flags if p.any_set)}"
        )
        if save.metadata:
            print(
                f"meta: name={save.metadata.name!r} area={save.metadata.area_name!r} "
                f"level={save.metadata.level} gender={save.metadata.gender} "
                f"race={save.metadata.race} class={save.metadata.class_id} "
                f"background={save.metadata.background}"
            )
        return 0
    lines = save.canonical_lines()
    for line in lines[: args.limit] if args.limit else lines:
        print(line)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())