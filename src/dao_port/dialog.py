"""Reader for Dragon Age ``.dlg`` conversation trees (GFF V4.0, type ``DLG``).

The Python side is the oracle; a C++ mirror lives in ``native/src/dialog`` and is
validated byte-for-byte through the canonical serialisation below.  Only the
structural graph is decoded here.  Per-line staging (``.dlb``/``.stg``/``CURV``)
is exposed as references but its animation curves and the ``IMAP`` script
conditions are *not* interpreted yet.

Observed layout (see ``docs/reverse-engineering/phase-23-dialog.md``), all
labels are GFF4 field ids taken from the top-level struct:

* ``0x2ee4`` ``str``  -- conversation name (e.g. ``alistair_main``).
* ``0x2ee0`` ``list`` -- start-line indices (roots of the graph).
* ``0x2ee2`` ``list`` -- the lines themselves, one struct per line.  The Python
  GFF4 reader models a homogeneous struct list as a ``Struct`` whose fields are
  keyed by element index, so the elements are ``value.fields``.
* ``0x2ee3`` ``struct`` -- shared speaker-reference template (not needed here).

Every line struct carries: ``0x2faa`` speaker, ``0x2fab`` listener, ``0x2fa9``
talk string (``{"strref", "text"}``), ``0x3070`` list of linked line indices,
five flag ints (``0x2fad 0x2fae 0x2fb7 0x2fb8 0x2fb9``), an optional stage
struct ``0x2fb3`` (``0x0`` -> ``0x138f`` ``.dlb``, ``0x1399`` ``.stg``,
``0x1450`` actor list) and an ``IMAP`` script map ``0x30d4``.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path

from .gff4 import FieldValue, Struct, read_gff4_bytes

FNV_OFFSET_BASIS = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
MASK64 = 0xFFFFFFFFFFFFFFFF

# Frame labels.
_L_NAME = 0x2EE4
_L_ROOTS = 0x2EE0
_L_LINES = 0x2EE2

# Line labels.
_L_SPEAKER = 0x2FAA
_L_LISTENER = 0x2FAB
_L_TALK = 0x2FA9
_L_LINKS = 0x3070
_L_FLAGS = (0x2FAD, 0x2FAE, 0x2FB7, 0x2FB8, 0x2FB9)
_L_STAGE = 0x2FB3
_L_CUT_RESREF = 12210
_L_STAGE_NAME = 12100
_L_STAGE_AT_CURRENT = 12104
_L_COND = 12208
_L_ACTION = 12209
_L_END = 12003
_L_NO_VO = 12216
_L_SKIP = 12214
_L_IMAP = 0x30D4

# Line condition/action and conversation-end structs share these fields
# (12208/12209 and top-level 12003).
_C_PLOT_GUID = 12300
_C_PLOT_FLAG = 12301
_C_PLOT_TEST = 12302
_C_SCRIPT = 12303
_C_SCRIPT_PARAMETER = 12304

# Stage labels.
_S_INNER = 0x0
_S_SOUND = 0x138F  # .dlb
_S_STAGE = 0x1399  # .stg
_S_ACTORS = 0x1450


@dataclass(frozen=True)
class DialogLine:
    """One node of the conversation graph."""

    speaker: str
    listener: str
    strref: int
    text: str
    links: tuple[int, ...]
    flags: tuple[int, int, int, int, int]
    has_stage: bool
    sound: str
    stage: str
    actor_count: int
    imap_count: int
    cut_kind: str = ""  # "" | "embedded" | "resref"
    cut_resref: str = ""
    stage_name: str = ""  # line field 12100: ARE stage tag for the cut scene
    stage_at_current_location: bool = False  # line field 12104
    condition_plot_guid: str = ""  # line field 12208 / 12300
    condition_plot_flag: int = 0  # line field 12208 / 12301
    condition_plot_test: bool = True  # line field 12208 / 12302 (defaults true)
    condition_script: str = ""  # line field 12208 / 12303
    no_vo_in_game: bool = False  # line field 12216
    skip: bool = False  # line field 12214
    # Line action slot (12209): Conversation::RunLineAction applies the plot
    # flag / script when the line is played (DAODecomp CConversation.cpp:1355).
    action_plot_guid: str = ""
    action_plot_flag: int = -1
    action_plot_test: bool = True
    action_script: str = ""
    action_script_parameter: int = 0
    kind: str = "NTRY"  # node template label: NTRY (spoken line) or RPLY (reply)
    # Embedded ``CUT `` struct (line field 12211 wrapper → field 0), when
    # present. Excluded from equality/repr and the canonical digest; callers
    # that inspect line cuts can pass it to ``cutscene.read_cut_structure``.
    cut_struct: Struct | None = field(default=None, compare=False, repr=False)


@dataclass(frozen=True)
class DialogFile:
    name: str
    roots: tuple[int, ...]
    lines: tuple[DialogLine, ...]
    # Conversation-end action (12003): Conversation::~Conversation runs it
    # (DAODecomp CConversation.cpp:932).
    end_plot_guid: str = ""
    end_plot_flag: int = -1
    end_plot_test: bool = True
    end_script: str = ""
    end_script_parameter: int = 0


def _elements(field: FieldValue | None) -> list[object]:
    """Return list elements regardless of the reader's representation.

    The Python GFF4 reader stores a homogeneous list as a ``Struct`` whose
    fields are keyed by element index; other list payloads arrive as a plain
    tuple.  Both shapes collapse to a flat list of element values here.
    """

    if field is None:
        return []
    value = field.value
    if isinstance(value, Struct):
        return [item.value for item in value.fields]
    if isinstance(value, (tuple, list)):
        return list(value)
    return []


def _text(field: FieldValue | None) -> str:
    if field is None or not isinstance(field.value, str):
        return ""
    return field.value.rstrip("\x00")


def _int(field: FieldValue | None, default: int = 0) -> int:
    if field is None:
        return default
    value = field.value
    return int(value) if isinstance(value, int) else default


def _stage(line: Struct) -> tuple[bool, str, str, int]:
    field = line.get(_L_STAGE)
    if field is None or not isinstance(field.value, Struct):
        return False, "", "", 0
    inner_field = field.value.get(_S_INNER)
    if inner_field is None or not isinstance(inner_field.value, Struct):
        return False, "", "", 0
    inner = inner_field.value
    sound = _text(inner.get(_S_SOUND))
    stage = _text(inner.get(_S_STAGE))
    actors = _elements(inner.get(_S_ACTORS))
    return True, sound, stage, len(actors)


def _read_line(line: Struct, kind: str | None = None) -> DialogLine:
    talk_field = line.get(_L_TALK)
    strref = 0
    text = ""
    if talk_field is not None and isinstance(talk_field.value, dict):
        strref = int(talk_field.value.get("strref", 0))
        text = str(talk_field.value.get("text", ""))
    links = tuple(int(item) for item in _elements(line.get(_L_LINKS)) if isinstance(item, int))
    flags = (
        _int(line.get(0x2FAD)),
        _int(line.get(0x2FAE)),
        _int(line.get(0x2FB7)),
        _int(line.get(0x2FB8)),
        _int(line.get(0x2FB9)),
    )
    has_stage, sound, stage, actor_count = _stage(line)
    cut_kind = ""
    cut_resref = ""
    cut_struct: Struct | None = None
    field = line.get(_L_STAGE)
    inner_field = field.value.get(_S_INNER) if field is not None and isinstance(field.value, Struct) else None
    if inner_field is not None and isinstance(inner_field.value, Struct):
        inner = inner_field.value
        if inner.label_tag == "CUTR":
            cut_kind = "resref"
            cut_resref = _text(inner.get(_L_CUT_RESREF))
        elif inner.label_tag == "CUT ":
            cut_kind = "embedded"
            cut_struct = inner
    imap_count = len(_elements(line.get(_L_IMAP)))
    condition_plot_guid = ""
    condition_plot_flag = 0
    condition_plot_test = True
    condition_script = ""
    condition_script_parameter = 0

    def read_action_slot(slot_field: object) -> tuple[str, int, bool, str, int]:
        if slot_field is None or not isinstance(slot_field.value, Struct):
            return "", -1, True, "", 0
        slot = slot_field.value
        return (
            _text(slot.get(_C_PLOT_GUID)),
            _int(slot.get(_C_PLOT_FLAG), -1),
            _int(slot.get(_C_PLOT_TEST), 1) != 0,
            _text(slot.get(_C_SCRIPT)),
            _int(slot.get(_C_SCRIPT_PARAMETER), 0),
        )

    if line.get(_L_COND) is not None:
        (
            condition_plot_guid,
            condition_plot_flag,
            condition_plot_test,
            condition_script,
            condition_script_parameter,
        ) = read_action_slot(line.get(_L_COND))
    else:
        condition_plot_guid = ""
        condition_plot_flag = 0
        condition_plot_test = True
        condition_script = ""
        condition_script_parameter = 0
    (
        action_plot_guid,
        action_plot_flag,
        action_plot_test,
        action_script,
        action_script_parameter,
    ) = read_action_slot(line.get(_L_ACTION))
    return DialogLine(
        speaker=_text(line.get(_L_SPEAKER)),
        listener=_text(line.get(_L_LISTENER)),
        strref=strref,
        text=text,
        links=links,
        flags=flags,
        has_stage=has_stage,
        sound=sound,
        stage=stage,
        actor_count=actor_count,
        imap_count=imap_count,
        cut_kind=cut_kind,
        cut_resref=cut_resref,
        stage_name=_text(line.get(_L_STAGE_NAME)),
        stage_at_current_location=_int(line.get(_L_STAGE_AT_CURRENT)) != 0,
        condition_plot_guid=condition_plot_guid,
        condition_plot_flag=condition_plot_flag,
        condition_plot_test=condition_plot_test,
        condition_script=condition_script,
        action_plot_guid=action_plot_guid,
        action_plot_flag=action_plot_flag,
        action_plot_test=action_plot_test,
        action_script=action_script,
        action_script_parameter=action_script_parameter,
        no_vo_in_game=_int(line.get(_L_NO_VO)) != 0,
        skip=_int(line.get(_L_SKIP)) != 0,
        kind=(kind or line.label_tag or "NTRY").strip("\x00") or "NTRY",
        cut_struct=cut_struct,
    )


def read_dlg_bytes(data: bytes) -> DialogFile:
    """Decode a ``.dlg`` payload into a :class:`DialogFile`."""

    document = read_gff4_bytes(data)
    top = document.top_level
    name = _text(top.get(_L_NAME))
    roots = tuple(int(item) for item in _elements(top.get(_L_ROOTS)) if isinstance(item, int))
    line_elements = _elements(top.get(_L_LINES))
    lines = tuple(
        _read_line(
            element,
            kind=(
                document.template_by_index(element.template_index).label_tag
                if 0 <= element.template_index < len(document.templates)
                else None
            ),
        )
        if isinstance(element, Struct)
        else None
        for element in line_elements
        if isinstance(element, Struct)
    )
    end_plot_guid = ""
    end_plot_flag = -1
    end_plot_test = True
    end_script = ""
    end_script_parameter = 0
    end_field = top.get(_L_END)
    if end_field is not None and isinstance(end_field.value, Struct):
        end = end_field.value
        end_plot_guid = _text(end.get(_C_PLOT_GUID))
        end_plot_flag = _int(end.get(_C_PLOT_FLAG), -1)
        end_plot_test = _int(end.get(_C_PLOT_TEST), 1) != 0
        end_script = _text(end.get(_C_SCRIPT))
        end_script_parameter = _int(end.get(_C_SCRIPT_PARAMETER), 0)
    return DialogFile(
        name=name,
        roots=roots,
        lines=lines,
        end_plot_guid=end_plot_guid,
        end_plot_flag=end_plot_flag,
        end_plot_test=end_plot_test,
        end_script=end_script,
        end_script_parameter=end_script_parameter,
    )


def read_dlg_file(path: Path) -> DialogFile:
    return read_dlg_bytes(Path(path).read_bytes())


def canonical(dialog: DialogFile) -> str:
    """Byte-stable text form shared with the C++ reader.

    Free text (the talk-string body) is deliberately excluded so the digest does
    not depend on string encoding; ``strref`` already identifies the line.  The
    C++ implementation must build this identical string.
    """

    parts: list[str] = [
        dialog.name,
        ",".join(str(root) for root in dialog.roots),
        dialog.end_plot_guid,
        str(dialog.end_plot_flag),
        "1" if dialog.end_plot_test else "0",
        dialog.end_script,
        str(dialog.end_script_parameter),
    ]
    for line in dialog.lines:
        parts.append(
            "|".join(
                (
                    line.speaker,
                    line.listener,
                    str(line.strref),
                    ",".join(str(link) for link in line.links),
                    ",".join(str(flag) for flag in line.flags),
                    "1" if line.has_stage else "0",
                    line.sound,
                    line.stage,
                    str(line.actor_count),
                    str(line.imap_count),
                    line.cut_kind,
                    line.cut_resref,
                    line.stage_name,
                    "1" if line.stage_at_current_location else "0",
                    line.condition_plot_guid,
                    str(line.condition_plot_flag),
                    "1" if line.condition_plot_test else "0",
                    line.condition_script,
                    line.action_plot_guid,
                    str(line.action_plot_flag),
                    "1" if line.action_plot_test else "0",
                    line.action_script,
                    str(line.action_script_parameter),
                    "1" if line.no_vo_in_game else "0",
                    "1" if line.skip else "0",
                    line.kind,
                )
            )
        )
    return "\x1f".join(parts)


def fnv1a64(data: bytes) -> int:
    digest = FNV_OFFSET_BASIS
    for byte in data:
        digest ^= byte
        digest = (digest * FNV_PRIME) & MASK64
    return digest


def digest(dialog: DialogFile) -> int:
    return fnv1a64(canonical(dialog).encode("utf-8"))
