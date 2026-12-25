#!/usr/bin/env python3
"""Cross-check the C++ VM against the Python oracle on every shipped script.

For each ``.ncs`` in ``packages/core/data/designerscripts.rim`` both machines run with
the same (empty) variable table and no event. The comparison is behavioural: how many
instructions executed, why execution stopped, which comparisons were made with which
branch, and which local variables were written. A script that stops on an unimplemented
engine routine must stop on the **same routine id** on both sides — otherwise the two
VMs disagree about what the script means.

Usage:
    python native/tools/compare_script_run.py <install-root>
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "src"))

from parity_common import Totals  # noqa: E402
from dao_port.ncs import read_ncs_bytes  # noqa: E402
from dao_port.resource_container import list_entries, read_entry_payload  # noqa: E402
from dao_port.script_vm import Machine, ScriptVmError, UnimplementedRoutine  # noqa: E402

SCRIPTS_CONTAINER = Path("packages/core/data/designerscripts.rim")
SCRATCH = REPO_ROOT / "native/build/scratch/script-run"


def render(value: object) -> str:
    if isinstance(value, str):
        return f'"{value}"'
    if isinstance(value, bool):
        return "true" if value else "false"
    return str(value)


def python_run(payload: bytes, name: str) -> dict[str, object]:
    script = read_ncs_bytes(payload, name)
    machine = Machine(script, {})
    try:
        result = machine.run(payload)
        halted = result.halted
        routine = None
    except UnimplementedRoutine as error:
        halted = "unimplemented"
        routine = error.routine
        result = machine.result
    except ScriptVmError as error:
        halted = f"error at {machine.result.stopped_at}"
        routine = None
        result = machine.result
    return {
        "instructions": result.instructions,
        "halted": halted,
        "routine": routine,
        "decisions": [
            [decision.offset, render(decision.left.data), decision.operator,
             render(decision.right.data), decision.taken]
            for decision in result.decisions
        ],
        "writes": [list(write) for write in result.writes],
        "dispatched": [
            [event.event_id, event.object_tag, event.target_tag, event.param1,
             event.param2, event.string1, event.string2, event.event_type]
            for event in result.dispatched
        ],
    }


def native_run(tool: Path, path: Path) -> dict[str, object]:
    completed = subprocess.run([str(tool), str(path)], capture_output=True, text=True)
    if completed.returncode != 0:
        return {"instructions": None, "halted": f"tool failed: {completed.stderr.strip()}",
                "routine": None, "decisions": [], "writes": []}
    native = json.loads(completed.stdout)
    halted = native["halted"]
    if halted == "error":
        halted = f"error at {native['stopped_at']}"
    return {
        "instructions": native["instructions"],
        "halted": halted,
        "routine": native["routine"],
        "decisions": [
            [decision["offset"], decision["left"], decision["op"], decision["right"],
             decision["taken"]]
            for decision in native["decisions"]
        ],
        "writes": native["writes"],
        "dispatched": native["dispatched"],
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Compare the C++ VM with the Python oracle")
    parser.add_argument("root", help="installation root")
    parser.add_argument("--limit", type=int, default=0, help="stop after N scripts")
    parser.add_argument("--tool", default=str(REPO_ROOT / "native/build/dao-script-run"))
    args = parser.parse_args(argv)

    tool = Path(args.tool)
    if not tool.exists():
        print(f"missing tool: {tool} (build dao-script-run)", file=sys.stderr)
        return 2

    container = Path(args.root) / SCRIPTS_CONTAINER
    entries = [entry for entry in list_entries(container) if entry.name.lower().endswith(".ncs")]
    if args.limit:
        entries = entries[: args.limit]
    SCRATCH.mkdir(parents=True, exist_ok=True)

    compared = 0
    mismatched = 0
    native_failed = 0
    for entry in entries:
        payload = read_entry_payload(container, entry.name)
        path = SCRATCH / entry.name
        path.write_bytes(payload)
        expected = python_run(payload, entry.name)
        got = native_run(tool, path)
        compared += 1
        if got.get("instructions") is None:
            native_failed += 1
            continue
        # A stop on an unimplemented routine only agrees when the id agrees.
        if expected["halted"] == "unimplemented" or got["halted"] == "unimplemented":
            if expected["routine"] != got["routine"]:
                mismatched += 1
                print(f"DIFF {entry.name}: routine python {expected['routine']} "
                      f"native {got['routine']}")
            continue
        if (expected["instructions"], expected["halted"], expected["decisions"],
                expected["writes"], expected["dispatched"]) != (
                    got["instructions"], got["halted"], got["decisions"],
                    got["writes"], got["dispatched"]):
            mismatched += 1
            print(f"DIFF {entry.name}: python {expected} native {got}")
    totals = Totals(
        oracle=len(entries),
        native=compared - native_failed,
        matched=compared - native_failed - mismatched,
        mismatched=mismatched,
        native_errors=native_failed,
    )
    print(f"scripts {compared} mismatched {mismatched}")
    print(totals.format("script_run"), file=sys.stderr)
    return 0 if totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
