#!/usr/bin/env python3
"""Cross-check the C++ NCS walker against the Python oracle.

Every ``.ncs`` in ``packages/core/data/designerscripts.rim`` is written to a scratch
directory, handed to ``native/build/dao-ncs-scan``, and compared field by field with
``dao_port.ncs``: declared length, instruction count, string count, and the FNV-1a 64
digest. The invariant is exact equality — no tolerance, no sampling.

Usage:
    python native/tools/compare_ncs_scan.py <install-root>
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

from dao_port.ncs import read_ncs_bytes, script_digest  # noqa: E402
from dao_port.resource_container import list_entries, read_entry_payload  # noqa: E402

SCRIPTS_CONTAINER = Path("packages/core/data/designerscripts.rim")
SCRATCH = REPO_ROOT / "native/build/scratch/ncs-sweep"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Compare the native NCS walker with Python")
    parser.add_argument("root", help="installation root")
    parser.add_argument("--limit", type=int, default=0, help="stop after N scripts")
    parser.add_argument("--tool", default=str(REPO_ROOT / "native/build/dao-ncs-scan"))
    args = parser.parse_args(argv)

    root = Path(args.root)
    container = root / SCRIPTS_CONTAINER
    if not container.exists():
        print(f"missing container: {container}", file=sys.stderr)
        return 2
    tool = Path(args.tool)
    if not tool.exists():
        print(f"missing tool: {tool} (build dao-ncs-scan)", file=sys.stderr)
        return 2

    entries = [entry for entry in list_entries(container) if entry.name.lower().endswith(".ncs")]
    if args.limit:
        entries = entries[: args.limit]
    SCRATCH.mkdir(parents=True, exist_ok=True)

    compared = 0
    mismatched = 0
    failed = 0
    for entry in entries:
        payload = read_entry_payload(container, entry.name)
        path = SCRATCH / entry.name
        path.write_bytes(payload)
        script = read_ncs_bytes(payload, entry.name)
        expected = {
            "length": script.length,
            "instructions": len(script.instructions),
            "strings": len(script.strings),
            "digest": f"{script_digest(script):016x}",
        }
        completed = subprocess.run([str(tool), str(path)], capture_output=True, text=True)
        if completed.returncode != 0:
            failed += 1
            print(f"FAIL {entry.name}: {completed.stderr.strip()}")
            continue
        native = json.loads(completed.stdout)
        got = {key: native[key] for key in expected}
        compared += 1
        if got != expected:
            mismatched += 1
            print(f"DIFF {entry.name}: native {got} python {expected}")
    totals = Totals(
        oracle=len(entries),
        native=compared,
        matched=compared - mismatched,
        mismatched=mismatched,
        native_errors=failed,
    )
    print(f"scripts {compared + failed} compared {compared} failed {failed} mismatched {mismatched}")
    print(totals.format("ncs_scan"), file=sys.stderr)
    return 0 if totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
