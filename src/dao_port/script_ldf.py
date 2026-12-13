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


def describe(actions: dict[int, ScriptAction], action_id: int) -> str:
    """Human-readable name for an id, or a marker when it is not declared."""
    action = actions.get(action_id)
    return action.signature() if action else f"action_{action_id}(?)"
