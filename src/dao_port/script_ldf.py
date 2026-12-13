"""The engine's script language definition (``script.ldf``): action ids to names.

``script.ldf`` ships inside the game ("The list of actions and pre-defined
constants", BioWare 2007) and declares every engine action the way the compiler
sees it::

    int GetLocalInt( object oObject, string sVarName ) = 63;

That ``= 63`` is the routine id stored in the compiled ``.ncs`` by ``action``
instructions, so the file is the authoritative id-to-name table — no need to guess
from a decompilation or from the toolset's include files.
"""

from __future__ import annotations

import re
from dataclasses import dataclass

#: ``<type> <name>( <params> ) = <id>;`` — the return type may carry a ``*`` or a
#: ``const`` qualifier, and the parameter list may be empty.
ACTION_PATTERN = re.compile(
    r"^\s*(?P<type>[A-Za-z_][\w]*)\s+(?P<name>[A-Za-z_]\w*)\s*\((?P<params>[^)]*)\)\s*=\s*(?P<id>\d+)\s*;",
    re.MULTILINE,
)


#: ``<type> <NAME> = <int>;`` — the "pre-defined constants" half of the same file,
#: e.g. ``int EVENT_TYPE_AREALOAD_POSTLOADEXIT = 39;``.
CONSTANT_PATTERN = re.compile(
    r"^\s*(?P<type>[A-Za-z_]\w*)\s+(?P<name>[A-Za-z_]\w*)\s*=\s*(?P<value>-?\d+)\s*;",
    re.MULTILINE,
)


@dataclass(frozen=True)
class ScriptAction:
    action_id: int
    name: str
    return_type: str
    parameters: tuple[str, ...] = ()

    def signature(self) -> str:
        joined = ", ".join(self.parameters)
        return f"{self.return_type} {self.name}({joined})"


class ScriptLdfError(ValueError):
    """Raised when the definition file cannot be read."""


def parse_script_ldf(data: bytes | str) -> dict[int, ScriptAction]:
    """Map action id to its declaration; later declarations win."""
    text = data.decode("latin-1") if isinstance(data, bytes) else data
    actions: dict[int, ScriptAction] = {}
    for match in ACTION_PATTERN.finditer(text):
        parameters = tuple(
            part.strip() for part in match.group("params").split(",") if part.strip()
        )
        action_id = int(match.group("id"))
        actions[action_id] = ScriptAction(
            action_id=action_id,
            name=match.group("name"),
            return_type=match.group("type"),
            parameters=parameters,
        )
    if not actions:
        raise ScriptLdfError("no action declarations found")
    return actions


def ldf_digest(actions: dict[int, ScriptAction]) -> int:
    """FNV-1a 64 over the declarations in id order, so C++ and Python can agree.

    Only the parsed facts go in: id, name, return type, parameter list. Formatting and
    comments in the source file cannot change the value.
    """

    value = 0xCBF29CE484222325

    def mix(number: int) -> None:
        nonlocal value
        for shift in range(0, 64, 8):
            value ^= (number >> shift) & 0xFF
            value = (value * 1099511628211) & 0xFFFFFFFFFFFFFFFF

    def mix_text(text: str) -> None:
        encoded = text.encode("latin-1")
        mix(len(encoded))
        for byte in encoded:
            mix(byte)

    mix(len(actions))
    for action_id in sorted(actions):
        action = actions[action_id]
        mix(action_id)
        mix_text(action.name)
        mix_text(action.return_type)
        mix(len(action.parameters))
        for parameter in action.parameters:
            mix_text(parameter)
    return value


def merge_definitions(*tables: dict[int, ScriptAction]) -> dict[int, ScriptAction]:
    """Union of several ``script.ldf`` copies.

    The patch files are not a simple superset chain: measured on this install,
    ``patch002`` declares 657 actions and ``patch003`` only 653, with ``patch003``
    missing four that ``patch002`` has (443 ``GetConversationEntryParameter``, 860
    ``RequestTarget``, 861 ``SetPlotActionCooldown``, 862 ``IsPackageLoaded``). Taking
    "the newest patch wins" therefore loses declarations, so every copy is merged and
    later tables fill in what earlier ones lack.
    """
    merged: dict[int, ScriptAction] = {}
    for table in tables:
        for action_id, action in table.items():
            merged.setdefault(action_id, action)
    return merged


def parse_script_constants(data: bytes | str) -> dict[str, int]:
    """Named integer constants declared next to the actions.

    The same file also carries the engine's enumerations — the 117 ``EVENT_TYPE_*``
    values among them — as ``type NAME = value;``. That is the only place the numbers
    for things like "area post-load" exist outside the executable.
    """
    text = data.decode("latin-1") if isinstance(data, bytes) else data
    constants: dict[str, int] = {}
    for match in CONSTANT_PATTERN.finditer(text):
        constants[match.group("name")] = int(match.group("value"))
    if not constants:
        raise ScriptLdfError("no constant declarations found")
    return constants


def constant_name(constants: dict[str, int], value: int,
                  prefix: str | None = None) -> str | None:
    """A constant name with this value, optionally restricted to a prefix.

    Values collide across enumerations — ``8`` is both ``OBJECT_TYPE_AREA`` and
    ``EVENT_TYPE_ENTER`` — so a caller that knows which enumeration it means must say
    so, or the report names the wrong one.
    """
    fallback: str | None = None
    for name, number in constants.items():
        if number != value:
            continue
        if prefix is None:
            return name
        if name.startswith(prefix):
            return name
        fallback = fallback or name
    return fallback


def describe(actions: dict[int, ScriptAction], action_id: int) -> str:
    """Human-readable name for an id, or a marker when it is not declared."""
    action = actions.get(action_id)
    return action.signature() if action else f"action_{action_id}(?)"
