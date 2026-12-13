"""Who a trigger talks to: the speaker creature and its conversation.

The chain the data supports, each step a resource the engine names:

* the trigger's ``TRIG_TALK_SPEAKER`` local variable holds a **creature tag**,
* the creature's ``.utc`` carries ``DialogResRef`` (plus ``Plot``, ``TeamId``,
  ``IsPlotGiver``),
* that resref is a ``.dlg``, whose nodes carry talk-table ``strref`` values.

This module reads those three and resolves the opening lines through the talk
table, so the question "what does walking into this trigger actually say?" has an
answer made of shipped text rather than inference.

It does not evaluate the dialogue's conditions — the ``.dlg`` carries scripts of its
own, and those are a separate piece of engine state.
"""

from __future__ import annotations

from dataclasses import dataclass, field

UNDECODED = "<undecoded>"


class SpeakerError(ValueError):
    """Raised when a creature or its conversation cannot be resolved."""


@dataclass
class Creature:
    tag: str
    plot: int | None = None
    team: int | None = None
    is_plot_giver: bool | None = None
    is_selectable: bool | None = None
    dialog_resref: str = ""
    first_name_strref: int | None = None
    container: str = ""

    @property
    def has_conversation(self) -> bool:
        return bool(self.dialog_resref)


@dataclass
class ConversationLine:
    index: int
    speaker: str
    strref: int
    text: str
    links: tuple[int, ...] = ()


@dataclass
class Conversation:
    resref: str
    container: str
    roots: tuple[int, ...] = ()
    total_lines: int = 0
    opening: list[ConversationLine] = field(default_factory=list)


def _plain(value: object) -> object:
    return getattr(value, "value", value)


def _text(field: object) -> str:
    value = _plain(field)
    return value.strip() if isinstance(value, str) else ""


def _int(field: object, default: int | None = None) -> int | None:
    value = _plain(field)
    if isinstance(value, bool):
        return int(value)
    if isinstance(value, int):
        return value
    return default


def _loc_strref(field: object) -> int | None:
    """First string reference of a ``CEXOLOCSTRING`` field."""
    value = _plain(field)
    strings = getattr(value, "strings", None)
    if isinstance(strings, dict) and strings:
        return min(strings)
    string_ref = getattr(value, "string_ref", None)
    return string_ref if isinstance(string_ref, int) and string_ref else None


def read_creature(manager, tag: str) -> Creature:
    """Read one ``.utc`` by tag, with the fields the trigger path needs."""
    from .gff3 import read_gff3_bytes

    resolution = manager.resolve(tag + ".utc")
    if resolution.winner is None:
        raise SpeakerError(f"creature {tag!r} has no .utc")
    document = read_gff3_bytes(manager.read_resolution(resolution))
    root = document.root
    fields = root.fields
    creature = Creature(tag=_text(fields["Tag"].value) if "Tag" in fields else tag,
                        container=str(resolution.winner.container))
    if "Plot" in fields:
        creature.plot = _int(fields["Plot"].value)
    if "TeamId" in fields:
        creature.team = _int(fields["TeamId"].value)
    if "IsPlotGiver" in fields:
        creature.is_plot_giver = bool(_int(fields["IsPlotGiver"].value, 0))
    if "IsSelectable" in fields:
        creature.is_selectable = bool(_int(fields["IsSelectable"].value, 0))
    if "DialogResRef" in fields:
        creature.dialog_resref = _text(fields["DialogResRef"].value)
    if "FirstName" in fields:
        creature.first_name_strref = _loc_strref(fields["FirstName"].value)
    return creature


def find_talk_table(manager) -> str | None:
    """Locate the English talk table.

    DAO ships the talk tables **loose** — ``packages/core/data/talktables/core_en-us.tlk``
    — so the resource index never lists them (zero ``.tlk`` names in 225k). The base
    table is the one a conversation's ``strref`` values point into; the ``_ep1`` and
    Addins tables are add-ons with their own id spaces.
    """
    root = manager.root() if callable(manager.root) else manager.root
    base = root / "packages" / "core" / "data" / "talktables" / "core_en-us.tlk"
    if base.exists():
        return str(base)
    for candidate in sorted((root / "packages").glob("*/data/talktables/*_en-us.tlk")):
        return str(candidate)
    return None


def read_conversation(manager, resref: str, opening: int = 8) -> Conversation:
    """Read a ``.dlg`` and resolve its root lines through the talk table."""
    from .dialog import read_dlg_bytes
    from .talk_table import read_talk_table_any

    resolution = manager.resolve(resref + ".dlg")
    if resolution.winner is None:
        raise SpeakerError(f"conversation {resref!r} has no .dlg")
    dialog = read_dlg_bytes(manager.read_resolution(resolution))

    texts: dict[int, str] = {}
    talk_path = find_talk_table(manager)
    if talk_path is not None:
        texts = read_talk_table_any(talk_path).text_map()

    conversation = Conversation(resref=resref, container=str(resolution.winner.container),
                                roots=dialog.roots, total_lines=len(dialog.lines))
    for index in dialog.roots[:opening]:
        if index >= len(dialog.lines):
            continue
        line = dialog.lines[index]
        conversation.opening.append(
            ConversationLine(index=index, speaker=line.speaker, strref=line.strref,
                             text=texts.get(line.strref, UNDECODED), links=line.links))
    return conversation


def speaker_report(manager, tag: str, opening: int = 8) -> tuple[Creature, Conversation | None]:
    creature = read_creature(manager, tag)
    if not creature.has_conversation:
        return creature, None
    return creature, read_conversation(manager, creature.dialog_resref, opening)


def main(argv: list[str] | None = None) -> int:
    import argparse
    import json

    from .resource_manager import ResourceManager

    parser = argparse.ArgumentParser(description="Resolve a creature's conversation")
    parser.add_argument("root", help="installation root")
    parser.add_argument("tag", help="creature tag, e.g. urn110cr_genitivi")
    parser.add_argument("--lines", type=int, default=8, help="opening lines to resolve")
    parser.add_argument("--pretty", action="store_true")
    args = parser.parse_args(argv)

    creature, conversation = speaker_report(ResourceManager(args.root, use_cache=False),
                                            args.tag, args.lines)
    payload: dict[str, object] = {
        "tag": creature.tag,
        "container": creature.container,
        "plot": creature.plot,
        "team": creature.team,
        "is_plot_giver": creature.is_plot_giver,
        "dialog": creature.dialog_resref,
    }
    if conversation is not None:
        payload["conversation"] = {
            "resref": conversation.resref,
            "container": conversation.container,
            "lines": conversation.total_lines,
            "roots": list(conversation.roots),
            "opening": [
                {"index": line.index, "speaker": line.speaker, "strref": line.strref,
                 "text": line.text, "links": list(line.links)}
                for line in conversation.opening
            ],
        }
    print(json.dumps(payload, indent=2 if args.pretty else None, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
