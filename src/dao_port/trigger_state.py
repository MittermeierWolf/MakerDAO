"""What a trigger would decide when the player walks into it.

A trigger is three pieces: the ARE row (position, template resref), the ``.utt``
template (its variable table and ``EventScript``) and the compiled script. This
module joins them far enough to answer the gameplay question — *given the variables
the object actually carries, what does the script read, and with which values?*

It is deliberately not a script VM. Argument recovery is a **proximity** heuristic
over the linear instruction stream: for a call, the constant operands pushed since
the previous call or branch are taken as its arguments. That is enough to name the
variables a trigger reads and the values it will see, and it says nothing about
branches inside the script — those need real execution, which this module does not
pretend to do.
"""

from __future__ import annotations

from dataclasses import dataclass, field

from .ncs import NcsScript

#: ``VarTable`` entry types: 1 int, 2 float, 3 string.
VAR_INT = 1
VAR_FLOAT = 2
VAR_STRING = 3

#: Script routines worth reporting by name here.
GET_LOCAL_INT = 63
GET_LOCAL_STRING = 69
SET_LOCAL_INT = 64
SET_LOCAL_STRING = 70


class TriggerStateError(ValueError):
    """Raised when a trigger cannot be resolved."""


@dataclass(frozen=True)
class ScriptVariable:
    name: str
    kind: int
    value: int | float | str


@dataclass
class LocalRead:
    """One ``GetLocal*`` call site and the value the object would answer with."""

    routine: int
    name: str | None
    variable: ScriptVariable | None
    offset: int

    @property
    def answered(self) -> int | float | str:
        """The value the script receives: the stored one, or the typed default."""
        if self.variable is not None:
            return self.variable.value
        return "" if self.routine == GET_LOCAL_STRING else 0

    @property
    def declared(self) -> bool:
        return self.variable is not None


@dataclass
class TriggerReport:
    tag: str
    template: str
    event_script: str
    variables: dict[str, ScriptVariable] = field(default_factory=dict)
    reads: list[LocalRead] = field(default_factory=list)
    writes: list[LocalRead] = field(default_factory=list)

    @property
    def undeclared_reads(self) -> list[LocalRead]:
        return [read for read in self.reads if not read.declared]


def _plain(value: object) -> object:
    return getattr(value, "value", value)


def read_var_table(entries: object) -> dict[str, ScriptVariable]:
    """Read a GFF3 ``VarTable`` into name-keyed variables.

    The entries carry ``Name``, ``Type`` (1 int, 2 float, 3 string) and ``Value``;
    BioWare's own toolset annotations survive in the names, e.g.
    ``CUT (was talk_trig_disabled)``.
    """
    variables: dict[str, ScriptVariable] = {}
    for entry in entries or []:
        fields = getattr(entry, "fields", None)
        if not fields:
            continue
        name = str(_plain(fields["Name"].value) if "Name" in fields else "").strip()
        if not name:
            continue
        kind = int(_plain(fields["Type"].value)) if "Type" in fields else VAR_INT
        raw = _plain(fields["Value"].value) if "Value" in fields else ""
        if kind == VAR_INT:
            try:
                value: int | float | str = int(str(raw).strip() or 0)
            except ValueError:
                value = 0
        elif kind == VAR_FLOAT:
            try:
                value = float(str(raw).strip() or 0.0)
            except ValueError:
                value = 0.0
        else:
            value = str(raw)
        variables[name] = ScriptVariable(name=name, kind=kind, value=value)
    return variables


def local_accesses(script: NcsScript) -> list[LocalRead]:
    """Recover ``GetLocal*``/``SetLocal*`` call sites with their variable names.

    The name comes from the nearest string constant pushed before the call, which is
    how the compiler lays these out; a call with no string before it reports ``None``
    rather than inventing a name.
    """
    accesses: list[LocalRead] = []
    pending: list[str] = []
    for instruction in script.instructions:
        if instruction.opcode == 0x04 and instruction.text is not None:
            pending.append(instruction.text)
        elif instruction.opcode == 0x05:
            routine = instruction.action_id
            if routine in (GET_LOCAL_INT, GET_LOCAL_STRING, SET_LOCAL_INT, SET_LOCAL_STRING):
                name = pending[-1] if pending else None
                accesses.append(LocalRead(routine=routine, name=name, variable=None,
                                          offset=instruction.offset))
            pending.clear()
        elif instruction.opcode in (0x1D, 0x1E, 0x1F, 0x25, 0x20):
            # A jump or return ends the straight-line run that pushed the arguments.
            pending.clear()
    return accesses


def build_report(tag: str, template: str, event_script: str,
                 variables: dict[str, ScriptVariable],
                 script: NcsScript | None) -> TriggerReport:
    report = TriggerReport(tag=tag, template=template, event_script=event_script,
                           variables=variables)
    if script is None:
        return report
    for access in local_accesses(script):
        resolved = LocalRead(routine=access.routine, name=access.name,
                             variable=variables.get(access.name or ""), offset=access.offset)
        if access.routine in (GET_LOCAL_INT, GET_LOCAL_STRING):
            report.reads.append(resolved)
        else:
            report.writes.append(resolved)
    return report


def _text_of(field: object) -> str:
    if field is None:
        return ""
    value = _plain(field)
    return value if isinstance(value, str) else ""


def find_trigger(are_root: object, tag: str) -> object:
    """Return the ``TriggerList`` entry whose tag matches, or raise."""
    for entry in list(are_root.get("TriggerList") or []):
        if str(_plain(entry.get("Tag") or "")).strip() == tag:
            return entry
    raise TriggerStateError(f"trigger {tag!r} not found in the area")


def trigger_report(manager, area_name: str, tag: str) -> TriggerReport:
    """Join ARE row, ``.utt`` template and compiled script for one trigger."""
    from .gff3 import read_gff3_bytes
    from .ncs import read_ncs_bytes

    area = read_gff3_bytes(manager.read_resolution(manager.resolve(area_name)))
    entry = find_trigger(area.root, tag)
    template_ref = _text_of(entry.fields.get("TemplateResRef").value) if entry.fields.get(
        "TemplateResRef") else ""
    if not template_ref:
        raise TriggerStateError(f"trigger {tag!r} has no TemplateResRef")

    template_doc = read_gff3_bytes(
        manager.read_resolution(manager.resolve(template_ref + ".utt")))
    variables = read_var_table(template_doc.root.get("VarTable"))
    # The ARE row may carry its own overrides; they win over the template defaults.
    for name, variable in read_var_table(entry.get("VarTable")).items():
        variables[name] = variable
    script_name = _text_of(template_doc.root.get("EventScript"))
    script = None
    if script_name:
        resolution = manager.resolve(script_name + ".ncs")
        if resolution.winner is not None:
            script = read_ncs_bytes(manager.read_resolution(resolution), script_name + ".ncs")
    return build_report(tag=tag, template=template_ref, event_script=script_name,
                        variables=variables, script=script)


def main(argv: list[str] | None = None) -> int:
    import argparse
    import json

    from .resource_manager import ResourceManager

    parser = argparse.ArgumentParser(description="What a trigger would read when crossed")
    parser.add_argument("root", help="installation root")
    parser.add_argument("area", help="area .are name, e.g. urn200ar_ruined_temple.are")
    parser.add_argument("tag", help="trigger tag, e.g. urn200tr_genitivi_intro")
    parser.add_argument("--pretty", action="store_true")
    args = parser.parse_args(argv)

    report = trigger_report(ResourceManager(args.root, use_cache=False), args.area, args.tag)
    payload = {
        "tag": report.tag,
        "template": report.template,
        "event_script": report.event_script,
        "variables": {
            name: {"kind": variable.kind, "value": variable.value}
            for name, variable in sorted(report.variables.items())
        },
        "reads": [
            {
                "offset": read.offset,
                "name": read.name,
                "declared": read.declared,
                "answered": read.answered,
            }
            for read in report.reads
        ],
        "writes": [
            {"offset": write.offset, "name": write.name, "declared": write.declared}
            for write in report.writes
        ],
        "undeclared_reads": len(report.undeclared_reads),
    }
    print(json.dumps(payload, indent=2 if args.pretty else None, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
