#!/usr/bin/env python3
"""Compare native ``dao-save`` with the Python savegame oracle (read-only).

Usage:
    PYTHONPATH=src .venv/bin/python native/tools/compare_savegame.py SAVE.das [...]
"""

from __future__ import annotations

import argparse
import subprocess
import tempfile
from pathlib import Path

from dao_port.savegame import patch_save_bytes, read_save


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("saves", nargs="+", type=Path)
    parser.add_argument("--tool", type=Path, default=Path("native/build/dao-save"))
    args = parser.parse_args()
    mismatches = 0
    checked = 0
    for path in args.saves:
        checked += 1
        save = read_save(path)
        python_lines = save.canonical_lines()
        result = subprocess.run(
            [str(args.tool), str(path)], check=False, capture_output=True, text=True
        )
        if result.returncode != 0:
            print(f"FAIL {path}: native error {result.stderr.strip()[:500]}")
            mismatches += 1
            continue
        native_lines = result.stdout.splitlines()
        python_set = set(python_lines)
        native_set = set(native_lines)
        only_python = python_set - native_set
        only_native = native_set - python_set
        ok = (
            len(python_lines) == len(native_lines)
            and not only_python
            and not only_native
        )
        # Patch writer: an unchanged model must reproduce the base bytes in both
        # implementations (templates, strings, untouched structures preserved).
        base = path.read_bytes()
        python_patch = patch_save_bytes(base, save)
        patch_ok = python_patch == base
        with tempfile.TemporaryDirectory() as temp_dir:
            out_path = Path(temp_dir) / "patched.das"
            patch_result = subprocess.run(
                [str(args.tool), str(path), "--patch-out", str(out_path)],
                check=False,
                capture_output=True,
                text=True,
            )
            if patch_result.returncode != 0 or not out_path.exists():
                patch_ok = False
                print(f"FAIL {path}: native patch writer error {patch_result.stderr.strip()[:300]}")
            else:
                native_patch = out_path.read_bytes()
                if native_patch != python_patch:
                    patch_ok = False
                if native_patch != base:
                    patch_ok = False
        if not ok:
            mismatches += 1
            print(
                f"FAIL {path}: python={len(python_lines)} native={len(native_lines)} "
                f"only_python={len(only_python)} only_native={len(only_native)}"
            )
            for line in sorted(only_python)[:3]:
                print(f"  python only: {line[:220]}")
            for line in sorted(only_native)[:3]:
                print(f"  native only: {line[:220]}")
        elif not patch_ok:
            mismatches += 1
            print(f"FAIL {path}: patch writer is not byte-identical to base")
        else:
            print(f"OK {path}: {len(python_lines)} canonical lines + byte-identical patch")
    print(f"checked\t{checked}")
    print(f"mismatches\t{mismatches}")
    return 0 if mismatches == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
