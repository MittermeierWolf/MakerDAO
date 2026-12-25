#!/usr/bin/env python3
"""Cross-check the C++ script.ldf reader against the Python oracle.

Both shipped definition files are extracted, handed to ``native/build/dao-script-ldf``
and compared on declaration count and the FNV-1a 64 digest over the parsed facts, so
formatting differences in the source cannot mask a disagreement.

Usage:
    python native/tools/compare_script_ldf.py <install-root>
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

from parity_common import Totals

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "src"))

from dao_port.resource_manager import ResourceManager  # noqa: E402
from dao_port.script_ldf import ldf_digest, parse_script_ldf  # noqa: E402

SCRATCH = REPO_ROOT / "native/build/scratch/script-ldf"
NAMES = ("script.ldf", "cscript.ldf")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Compare the native script.ldf reader")
    parser.add_argument("root", help="installation root")
    parser.add_argument("--tool", default=str(REPO_ROOT / "native/build/dao-script-ldf"))
    args = parser.parse_args(argv)

    tool = Path(args.tool)
    if not tool.exists():
        print(f"missing tool: {tool} (build dao-script-ldf)", file=sys.stderr)
        return 2

    manager = ResourceManager(args.root, use_cache=False)
    SCRATCH.mkdir(parents=True, exist_ok=True)

    compared = 0
    mismatched = 0
    failed = 0
    expected_files = 0
    for name in NAMES:
        resolution = manager.resolve(name)
        if resolution.winner is None:
            print(f"SKIP {name}: not present")
            continue
        expected_files += 1
        payload = manager.read_resolution(resolution)
        path = SCRATCH / name
        path.write_bytes(payload)
        actions = parse_script_ldf(payload)
        expected = {"actions": len(actions), "digest": f"{ldf_digest(actions):016x}"}
        completed = subprocess.run([str(tool), str(path)], capture_output=True, text=True)
        if completed.returncode != 0:
            failed += 1
            print(f"FAIL {name}: {completed.stderr.strip()}")
            continue
        native = json.loads(completed.stdout)
        got = {"actions": native["actions"], "digest": native["digest"]}
        compared += 1
        if got != expected:
            mismatched += 1
            print(f"DIFF {name}: native {got} python {expected}")
        else:
            print(f"OK {name}: actions {got['actions']} digest {got['digest']}")
    totals = Totals(
        oracle=expected_files,
        native=compared,
        matched=compared - mismatched,
        mismatched=mismatched,
        native_errors=failed,
    )
    print(f"files {compared} mismatched {mismatched}")
    print(totals.format("script_ldf"), file=sys.stderr)
    return 0 if totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
