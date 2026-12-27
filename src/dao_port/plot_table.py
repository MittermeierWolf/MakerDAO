"""Read the game's plot resources (``.plo``, GFF V4 ``PLTS``) and track plot flags.

The engine loads every ``.plo`` in the resource manager and keeps a table keyed
by plot GUID (``PlotManager::LoadPlotResources``).  A plot's 128 persisted flag
bits are four little-endian 32-bit words (``PlotFlags1..4``; GUID key is the
plot GUID, fields 13011..13014).  Flags above 127 are answered by the plot's
script rather than stored bits (``PlotManager::GetPlotFlag``): this runtime
does not execute plot scripts yet, so a host may register computed flag values
explicitly; without one they read false.

Facts were read from DAODecomp ``src/Game/PlotManager.cpp`` and the shipped
``designerplots.erf`` PLTS files; the data is read only and never modified.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Callable

from . import gff4
from .gff4 import GFF4Error

# GFF4 labels from DAODecomp include/Gff4/FieldIds.h (Plots/PlotManager).
PLOT_PLOTS = 13016
PLOT_ENTRY_TYPE = 13022
PLOT_FLAG_ID = 13001
PLOT_FLAG_NAME = 13002
PLOT_FLAG_REWARD = 13003
PLOT_FLAG_JOURNAL = 13004
PLOT_FLAG_ENDS_PLOT = 13005
PLOT_FLAG_MULTI_REWARD = 13006
PLOT_GUID = 13007
PLOT_NAME = 13008
PLOT_SCRIPT = 13009
PLOT_PRIORITY = 13010
PLOT_FLAGS_1 = 13011
PLOT_FLAGS_2 = 13012
PLOT_FLAGS_3 = 13013
PLOT_FLAGS_4 = 13014
PLOT_JOURNAL_IMAGE = 13015
PLOT_PARENT = 13017
PLOT_FLAG_AREA_LOCATION_TAG = 13018
PLOT_ASSIST_LIST = 13019
PLOT_ASSIST_TAG = 13020
PLOT_ASSIST_ADVANCES = 13021
PLOT_ALLOW_PAUSING = 13023
PLOT_FLAG_OFFER_ID = 13024
PLOT_PARENT_GUID = 13025


@dataclass(frozen=True)
class PlotAssist:
    tag: str
    advances_plot: bool


@dataclass(frozen=True)
class PlotFlag:
    flag_id: int
    name: str
    reward_id: int
    journal_strref: int
    journal_text: str
    ends_plot: bool
    multi_reward: bool
    area_location_tag: str
    offer_id: str
    assists: tuple[PlotAssist, ...] = ()


@dataclass(frozen=True)
class PlotDefinition:
    guid: str
    resref: str
    name_strref: int
    name_text: str
    script: str
    priority: int
    entry_type: int
    allow_pausing: bool
    flags_words: tuple[int, int, int, int]
    flags: tuple[PlotFlag, ...]
    journal_image: str = ""
    parent_plot: str = ""
    parent_plot_guid: str = ""

    def flag(self, flag_id: int) -> PlotFlag | None:
        for entry in self.flags:
            if entry.flag_id == flag_id:
                return entry
        return None


def _clean(text: str) -> str:
    """Strip NUL padding and trailing whitespace (the engine stores C strings)."""
    return text.replace("\x00", "").rstrip(" \t\r\n")


def _value(field_value: gff4.FieldValue | None, default: Any = None) -> Any:
    return default if field_value is None else field_value.value


def _int(field_value: gff4.FieldValue | None, default: int = 0) -> int:
    value = _value(field_value, default)
    if isinstance(value, bool):
        return int(value)
    if isinstance(value, int):
        return value
    if isinstance(value, float):
        return int(value)
    return default


def _text(field_value: gff4.FieldValue | None, default: str = "") -> str:
    value = _value(field_value, default)
    return _clean(value) if isinstance(value, str) else default


def _tlk(field_value: gff4.FieldValue | None) -> tuple[int, str]:
    value = _value(field_value)
    if isinstance(value, dict):
        strref = int(value.get("strref", 0) or 0)
        text = value.get("text", "")
        return strref, _clean(text) if isinstance(text, str) else ""
    return 0, ""


def _struct_list(field_value: gff4.FieldValue | None) -> tuple[gff4.Struct, ...]:
    value = _value(field_value)
    if not isinstance(value, list):
        return ()
    out: list[gff4.Struct] = []
    for item in value:
        if isinstance(item, gff4.Struct):
            out.append(item)
        elif hasattr(item, "structure") and isinstance(item.structure, gff4.Struct):
            out.append(item.structure)
    return tuple(out)


def _read_assists(struct: gff4.Struct) -> tuple[PlotAssist, ...]:
    assists: list[PlotAssist] = []
    for entry in _struct_list(struct.get(PLOT_ASSIST_LIST)):
        assists.append(
            PlotAssist(
                tag=_text(entry.get(PLOT_ASSIST_TAG)),
                advances_plot=_int(entry.get(PLOT_ASSIST_ADVANCES)) != 0,
            )
        )
    return tuple(assists)


def _read_flag(struct: gff4.Struct) -> PlotFlag:
    strref, text = _tlk(struct.get(PLOT_FLAG_JOURNAL))
    return PlotFlag(
        flag_id=_int(struct.get(PLOT_FLAG_ID), -1),
        name=_text(struct.get(PLOT_FLAG_NAME)),
        reward_id=_int(struct.get(PLOT_FLAG_REWARD)),
        journal_strref=strref,
        journal_text=text,
        ends_plot=_int(struct.get(PLOT_FLAG_ENDS_PLOT)) != 0,
        multi_reward=_int(struct.get(PLOT_FLAG_MULTI_REWARD)) != 0,
        area_location_tag=_text(struct.get(PLOT_FLAG_AREA_LOCATION_TAG)),
        offer_id=_text(struct.get(PLOT_FLAG_OFFER_ID)),
        assists=_read_assists(struct),
    )


def parse_plot_bytes(data: bytes, source: str = "<memory>") -> tuple[PlotDefinition, ...]:
    """Decode one PLTS ``.plo`` payload into its (possibly several) plots."""
    document = gff4.read_gff4_bytes(data)
    if document.header.file_type.strip() != "PLTS":
        raise GFF4Error(f"{source}: not a PLTS plot resource")
    plots: list[PlotDefinition] = []
    for plot in _struct_list(document.top_level.get(PLOT_PLOTS)):
        flags = tuple(_read_flag(flag) for flag in _struct_list(plot.get(13000)))
        strref, text = _tlk(plot.get(PLOT_NAME))
        plots.append(
            PlotDefinition(
                guid=_text(plot.get(PLOT_GUID)),
                resref=_clean(str(_value(plot.get(3), ""))),
                name_strref=strref,
                name_text=text,
                script=_text(plot.get(PLOT_SCRIPT)),
                priority=_int(plot.get(PLOT_PRIORITY)),
                entry_type=_int(plot.get(PLOT_ENTRY_TYPE)),
                allow_pausing=_int(plot.get(PLOT_ALLOW_PAUSING)) != 0,
                flags_words=(
                    _int(plot.get(PLOT_FLAGS_1)) & 0xFFFFFFFF,
                    _int(plot.get(PLOT_FLAGS_2)) & 0xFFFFFFFF,
                    _int(plot.get(PLOT_FLAGS_3)) & 0xFFFFFFFF,
                    _int(plot.get(PLOT_FLAGS_4)) & 0xFFFFFFFF,
                ),
                flags=flags,
                journal_image=_text(plot.get(PLOT_JOURNAL_IMAGE)),
                parent_plot=_text(plot.get(PLOT_PARENT)),
                parent_plot_guid=_text(plot.get(PLOT_PARENT_GUID)),
            )
        )
    return tuple(plots)


PLOT_TYPE_ROW_LIST = 10003
PLOT_TYPE_ID = 10005
PLOT_TYPE_NAME = 10006
PLOT_TYPE_CODEX = 10008
PLOT_TYPE_TUTORIAL = 10009


@dataclass(frozen=True)
class PlotType:
    """One ``plottypes.gda`` row (entry type classification)."""

    type_id: int
    name: str
    is_codex: bool = False
    is_tutorial: bool = False


class PlotTypeTable:
    """Parsed ``plottypes.gda`` row classification table."""

    def __init__(self) -> None:
        self.rows: dict[int, PlotType] = {}

    @classmethod
    def from_bytes(cls, data: bytes) -> "PlotTypeTable":
        table = cls()
        document = gff4.read_gff4_bytes(data)
        if document.top_level is None:
            return table
        rows = document.top_level.get(PLOT_TYPE_ROW_LIST)
        if rows is None or not isinstance(rows.value, list):
            return table
        for row in rows.value:
            type_id = _int(row.get(PLOT_TYPE_ID))
            table.rows[type_id] = PlotType(
                type_id=type_id,
                name=_text(row.get(PLOT_TYPE_NAME)),
                is_codex=_int(row.get(PLOT_TYPE_CODEX)) != 0,
                is_tutorial=_int(row.get(PLOT_TYPE_TUTORIAL)) != 0,
            )
        return table

    @classmethod
    def load(cls, manager: Any, name: str = "plottypes.gda") -> "PlotTypeTable":
        table = cls()
        try:
            resolution = manager.resolve(name)
            if resolution.missing:
                return table
            return cls.from_bytes(manager.read_resolution(resolution))
        except Exception:
            return table

    def codex(self, entry_type: int) -> bool:
        row = self.rows.get(entry_type)
        return bool(row and row.is_codex)

    def tutorial(self, entry_type: int) -> bool:
        row = self.rows.get(entry_type)
        return bool(row and row.is_tutorial)


@dataclass
class JournalEntry:
    resref: str
    title: str = ""
    title_strref: int = 0
    text: str = ""
    text_strref: int = 0
    parent_plot: str = ""
    area_tag: str = ""
    offer_id: str = ""
    group_name: str = ""
    completed: bool = False
    updated: bool = False


@dataclass
class CodexEntry:
    resref: str
    entry_type: int = 0
    flag: int = 0
    text: str = ""
    text_strref: int = 0
    updated: bool = False
    unread: bool = False


@dataclass
class JournalConversationLine:
    """One spoken line of the conversation-history record (save 16516 CLIN)."""

    speaker: int = 0
    line: int = 0
    is_player: bool = False


@dataclass
class JournalConversation:
    lines: list[JournalConversationLine] = field(default_factory=list)


@dataclass
class JournalState:
    """Journal/codex side effects of PlotManager::SetPlotFlag / SetStoryPlot."""

    active: list[JournalEntry] = field(default_factory=list)
    completed: list[JournalEntry] = field(default_factory=list)
    codex: list[CodexEntry] = field(default_factory=list)
    conversations: list[JournalConversation] = field(default_factory=list)
    destinations: dict[str, set[str]] = field(default_factory=dict)
    plot_groups: set[str] = field(default_factory=set)
    flag_text_lookup: Callable[[int], bool] | None = None
    story_plot: str = ""
    story_text: str = ""
    story_text_strref: int = 0
    active_plot: str = ""

    def set_active_plot(self, resref: str) -> None:
        self.active_plot = resref

    def mark_all_quests_read(self) -> None:
        for entry in self.active:
            entry.updated = False

    def mark_all_codex_read(self) -> None:
        for entry in self.codex:
            entry.updated = False
            entry.unread = False

    def mark_codex_read(self, resref: str) -> None:
        wanted = resref.lower()
        for entry in self.codex:
            if entry.resref.lower() == wanted:
                entry.updated = False
                entry.unread = False

    def begin_conversation_record(self) -> None:
        """Journal::BeginConversationRecord: newest first, keep at most 25."""
        self.conversations.insert(0, JournalConversation())
        del self.conversations[25:]

    def add_conversation_line(self, speaker_name_strref: int, line_strref: int) -> None:
        if self.conversations:
            self.conversations[0].lines.append(
                JournalConversationLine(speaker_name_strref, line_strref, False)
            )

    def add_player_conversation_line(self, line_strref: int) -> None:
        if self.conversations:
            self.conversations[0].lines.append(
                JournalConversationLine(0, line_strref, True)
            )

    def _find_entry(self, entries: list[JournalEntry], resref: str) -> JournalEntry | None:
        wanted = resref.lower()
        for entry in entries:
            if entry.resref.lower() == wanted:
                return entry
        return None

    def set_story_plot(self, resref: str) -> None:
        self.story_plot = resref

    def apply_flag(self, definition: PlotDefinition, flag: PlotFlag, old: bool, value: bool,
                   plot_types: PlotTypeTable) -> None:
        if self.flag_text_lookup is None:
            has_text = flag.journal_strref != 0 or bool(flag.journal_text)
        else:
            has_text = bool(flag.journal_text) or (
                flag.journal_strref != 0
                and self.flag_text_lookup(flag.journal_strref)
            )
        if not value:
            return
        for assist in flag.assists:
            guids = self.destinations.setdefault(assist.tag.lower(), set())
            if assist.advances_plot:
                guids.add(definition.guid.lower())
            else:
                guids.discard(definition.guid.lower())
        if definition.entry_type == 2 and definition.resref.lower() == self.story_plot.lower():
            self.story_text = flag.journal_text
            self.story_text_strref = flag.journal_strref
        if value == old:
            return
        if definition.entry_type == 1:
            text = flag.journal_text
            ends = flag.ends_plot
            if ends:
                entry = self._find_entry(self.active, definition.resref)
                if entry is None:
                    entry = JournalEntry(resref=definition.resref)
                else:
                    self.active.remove(entry)
                entry.title = definition.name_text or definition.resref
                entry.title_strref = definition.name_strref
                entry.text = text
                entry.text_strref = flag.journal_strref
                entry.parent_plot = definition.parent_plot
                entry.area_tag = flag.area_location_tag
                entry.offer_id = flag.offer_id
                entry.completed = True
                existing = self._find_entry(self.completed, definition.resref)
                if existing is None:
                    self.completed.append(entry)
                else:
                    existing.__dict__.update(entry.__dict__)
                return
            if has_text:
                entry = self._find_entry(self.active, definition.resref)
                newly_added = entry is None
                if newly_added:
                    entry = JournalEntry(resref=definition.resref)
                    self.active.append(entry)
                entry.title = definition.name_text or definition.resref
                entry.title_strref = definition.name_strref
                entry.text = text
                entry.text_strref = flag.journal_strref
                entry.parent_plot = definition.parent_plot
                entry.area_tag = flag.area_location_tag
                entry.offer_id = flag.offer_id
                entry.group_name = definition.parent_plot
                entry.completed = False
                entry.updated = True
                # Journal::UpdateEntry auto-activates the first added quest
                # when no active plot is selected yet.
                if newly_added and not self.active_plot:
                    self.active_plot = definition.resref
        elif plot_types.codex(definition.entry_type) and has_text:
            wanted = definition.resref.lower()
            entry = next((item for item in self.codex if item.resref.lower() == wanted), None)
            if entry is None:
                entry = CodexEntry(resref=definition.resref)
                self.codex.append(entry)
            entry.entry_type = definition.entry_type
            entry.flag = flag.flag_id
            entry.text = flag.journal_text
            entry.text_strref = flag.journal_strref
            entry.updated = True
            entry.unread = not plot_types.tutorial(definition.entry_type)

    def unread_codex(self) -> list[str]:
        return sorted({entry.resref for entry in self.codex if entry.unread})


class PlotTable:
    """Installation plot definitions, keyed by lowercase GUID and resref."""

    def __init__(self) -> None:
        self.entries: dict[str, PlotDefinition] = {}
        self.by_resref: dict[str, str] = {}
        self.plot_types = PlotTypeTable()
        self.parsed_resources = 0
        self.skipped_resources = 0
        self.skipped_protected = 0
        self.failed_resources = 0

    @classmethod
    def load(cls, manager: Any) -> "PlotTable":
        """Load all ``.plo`` resources through a ResourceManager (read-only)."""
        table = cls()
        for name in manager.list_extension("plo"):
            resolution = manager.resolve(name)
            if resolution.missing:
                table.skipped_resources += 1
                continue
            try:
                payload = manager.read_resolution(resolution)
                definitions = parse_plot_bytes(payload, name)
            except (GFF4Error, ValueError, KeyError):
                winner = resolution.winner
                if winner is not None and winner.version == "V2.2":
                    table.skipped_protected += 1
                else:
                    table.failed_resources += 1
                continue
            table.parsed_resources += 1
            for definition in definitions:
                key = definition.guid.lower()
                if not key:
                    continue
                # PlotManager::LoadPlotResources: a duplicate GUID is only replaced
                # when the resource name is that plot's own template resref.
                existing = table.entries.get(key)
                if existing is not None and f"{definition.resref}.plo".lower() != name.lower():
                    continue
                table.entries[key] = definition
                table.by_resref[definition.resref.lower()] = key
        table.plot_types = PlotTypeTable.load(manager)
        return table

    def find_guid(self, guid: str) -> PlotDefinition | None:
        return self.entries.get(guid.lower())

    def find_resref(self, resref: str) -> PlotDefinition | None:
        key = self.by_resref.get(resref.lower())
        return self.entries.get(key) if key is not None else None

    def canonical_lines(self) -> list[str]:
        """Deterministic text projection shared with the native comparator."""
        lines: list[str] = []
        for key in sorted(self.entries):
            entry = self.entries[key]
            flag_parts = []
            for flag in entry.flags:
                assists = ";".join(
                    f"{assist.tag}:{int(assist.advances_plot)}" for assist in flag.assists
                )
                flag_parts.append(
                    "|".join(
                        [
                            str(flag.flag_id),
                            flag.name,
                            str(flag.reward_id),
                            str(flag.journal_strref),
                            str(int(flag.ends_plot)),
                            str(int(flag.multi_reward)),
                            flag.area_location_tag,
                            flag.offer_id,
                            assists,
                        ]
                    )
                )
            lines.append(
                "\t".join(
                    [
                        entry.guid,
                        entry.resref,
                        str(entry.name_strref),
                        entry.script,
                        str(entry.priority),
                        str(entry.entry_type),
                        str(int(entry.allow_pausing)),
                        ",".join(str(word) for word in entry.flags_words),
                        str(entry.journal_image),
                        entry.parent_plot,
                        entry.parent_plot_guid,
                        "||".join(flag_parts),
                    ]
                )
            )
        return lines


@dataclass
class PlotState:
    """Mutable plot flag words for one running game and/or save."""

    table: PlotTable
    words: dict[str, list[int]] = field(default_factory=dict)
    #: Host-computed answers for script-driven flags (>127), e.g. the character
    #: creation plot script; not persisted in a save.
    computed: dict[str, set[int]] = field(default_factory=dict)
    journal: JournalState = field(default_factory=JournalState)
    #: Active party ids known to the running game (hero handled separately by
    #: script_vm); the viewer carries this across trigger/plot/area scripts.
    followers: set[str] = field(default_factory=set)

    def __post_init__(self) -> None:
        for key, definition in self.table.entries.items():
            self.words.setdefault(key, list(definition.flags_words))

    def _check(self, guid: str) -> tuple[str, PlotDefinition] | None:
        key = guid.lower()
        definition = self.table.entries.get(key)
        return (key, definition) if definition is not None else None

    @staticmethod
    def stored_bit(words: list[int] | tuple[int, ...], flag: int) -> bool:
        if flag < 0 or (flag >> 5) > 3:
            return False
        return bool(words[flag >> 5] & (1 << (flag & 31)))

    @staticmethod
    def set_stored_bit(words: list[int], flag: int, value: bool) -> None:
        if flag < 0 or (flag >> 5) > 3:
            return
        bit = 1 << (flag & 31)
        if value:
            words[flag >> 5] |= bit
        else:
            words[flag >> 5] &= ~bit & 0xFFFFFFFF

    def get_flag(self, guid: str, flag: int) -> bool:
        found = self._check(guid)
        if found is None:
            return False
        key, _definition = found
        if flag > 127:
            return flag in self.computed.get(key, set())
        return self.stored_bit(self.words.get(key, [0, 0, 0, 0]), flag)

    def set_flag(self, guid: str, flag: int, value: bool) -> bool:
        """Set one declared persisted plot flag; returns whether it was declared."""
        found = self._check(guid)
        if found is None:
            return False
        key, definition = found
        declared = definition.flag(flag)
        if declared is None:
            return False
        if flag > 127:
            # Engine runs the plot script for high flags; this runtime records the
            # host-computed value only for read queries, never as stored words.
            return False
        words = self.words.setdefault(key, [0, 0, 0, 0])
        old = self.stored_bit(words, flag)
        self.set_stored_bit(words, flag, value)
        self.journal.apply_flag(definition, declared, old, value, self.table.plot_types)
        return True

    def seed_dlc_offer_startup(self) -> bool:
        """Apply the starting DLC offer quest present in an original new save.

        The Stone Prisoner offer graph defines ``shl000pt_main`` with flag
        ``SHL_INSTALLED`` (flag 8, journal strref 404370); the original
        new-game AutoSave has that bit set and lists Sulcher's Pass in the
        Premium Content group as an active quest.
        """
        definition = self.table.find_resref("shl000pt_main")
        if definition is None:
            return False
        if any(entry.resref.lower() == "shl000pt_main"
               for entry in self.journal.active + self.journal.completed):
            return False
        flag = next((item for item in definition.flags if item.name == "SHL_INSTALLED"), None)
        if flag is None:
            return False
        return self.set_flag(definition.guid, flag.flag_id, True)

    def set_story_plot(self, guid: str) -> bool:
        found = self._check(guid)
        if found is None:
            return False
        self.journal.set_story_plot(found[1].resref)
        return True

    def set_computed(self, guid: str, flag: int, value: bool) -> None:
        key = guid.lower()
        flags = self.computed.setdefault(key, set())
        if value:
            flags.add(flag)
        else:
            flags.discard(flag)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Dump the plot table of a DAO installation")
    parser.add_argument("root", type=Path)
    parser.add_argument("--limit", type=int, default=0)
    args = parser.parse_args(argv)
    from .resource_manager import ResourceManager

    manager = ResourceManager(args.root, use_cache=False)
    table = PlotTable.load(manager)
    lines = table.canonical_lines()
    for line in lines[: args.limit] if args.limit else lines:
        print(line)
    print(
        f"plots {len(table.entries)} resources {table.parsed_resources} "
        f"skipped {table.skipped_resources} protected {table.skipped_protected} "
        f"failed {table.failed_resources}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
