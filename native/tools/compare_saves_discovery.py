#!/usr/bin/env python3
"""Compare native ``dao-saves`` with the Python save-slot discovery oracle."""

from __future__ import annotations

import argparse
import logging
import subprocess
from pathlib import Path

from dao_port.savegame import discover_save_slots, discovery_canonical_lines
from dao_port.resource_manager import ResourceManager  # noqa: F401  (keeps import parity)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("documents", type=Path)
    parser.add_argument("--tool", type=Path, default=Path("native/build/dao-saves"))
    args = parser.parse_args()
    logging.getLogger("dao_port.resource_manager").setLevel(logging.ERROR)
    slots = discover_save_slots(args.documents)
    python_lines = discovery_canonical_lines(slots)
    result = subprocess.run(
        [str(args.tool), str(args.documents)], check=False, capture_output=True, text=True
    )
    if result.returncode != 0:
        print(f"native tool failed: {result.stderr.strip()[:1000]}")
        return 1
    native_lines = result.stdout.splitlines()
    only_python = set(python_lines) - set(native_lines)
    only_native = set(native_lines) - set(python_lines)
    print(f"python_lines\t{len(python_lines)}")
    print(f"native_lines\t{len(native_lines)}")
    print(f"slots\t{len(slots)}")
    print(f"native_summary\t{result.stderr.strip()}")
    print(f"only_python\t{len(only_python)}")
    print(f"only_native\t{len(only_native)}")
    for line in sorted(only_python)[:5]:
        print(f"  python only: {line[:240]}")
    for line in sorted(only_native)[:5]:
        print(f"  native only: {line[:240]}")
    ok = (
        python_lines == native_lines
        and f"slots {len(slots)}" in result.stderr.splitlines()
    )
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
