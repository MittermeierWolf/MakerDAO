#!/usr/bin/env python3
"""Compare native ``dao-anim`` digests with the Python animation oracle.

Validation harness, not runtime. Each side decodes every ``.ani`` clip (GFF4
``ANI V0.1``) and computes an FNV-1a 64 digest over the clip name, length,
channels and every decoded keyframe; this script compares the digests keyed by
``(container, entry)``.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_animation.py "<root>" [--limit N]
"""

from __future__ import annotations

import argparse
import logging
import subprocess
import sys
from pathlib import Path

from dao_port.animation import UnsupportedAnimation, read_ani_bytes
from dao_port.resource_manager import ResourceManager


def python_digests(root: Path, limit: int | None) -> tuple[dict[tuple[str, str], int], int, int, int]:
    manager = ResourceManager(root, use_cache=True)
    digests: dict[tuple[str, str], int] = {}
    skipped = 0
    unsupported = 0
    errors = 0
    for name in manager.list_extension(".ani"):
        resolution = manager.resolve(name)
        winner = resolution.winner
        if winner is None:
            continue
        if winner.version == "V2.2":
            skipped += 1
            continue
        try:
            animation = read_ani_bytes(manager.read_resolution(resolution))
        except UnsupportedAnimation:
            unsupported += 1
            continue
        except Exception:  # noqa: BLE001 - report as a mismatch count
            errors += 1
            continue
        digests[(winner.container, winner.name)] = animation.digest
        if limit is not None and len(digests) >= limit:
            break
    return digests, skipped, unsupported, errors


def native_digests(root: Path, tool: Path, limit: int | None) -> dict[tuple[str, str], int]:
    command = [str(tool), str(root), "--scan", "-v"]
    if limit is not None:
        command += ["--limit", str(limit)]
    result = subprocess.run(command, check=False, capture_output=True, text=True)
    if result.returncode != 0 and "errors\t0" not in result.stderr:
        raise SystemExit(f"dao-anim scan failed:\n{result.stderr.strip()[:2000]}")
    digests: dict[tuple[str, str], int] = {}
    for line in result.stdout.splitlines():
        parts = line.split("\t")
        if len(parts) != 5:
            continue
        container, entry, _name, _channels, digest = parts
        digests[(container, entry)] = int(digest, 16)
    return digests


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument(
        "--native", type=Path, default=Path("native/build/dao-anim"), help="native animation tool"
    )
    parser.add_argument("--limit", type=int, default=200, help="compare at most this many clips")
    args = parser.parse_args(argv)
    root = args.root.resolve()
    logging.disable(logging.CRITICAL)

    expected, skipped, unsupported, errors = python_digests(root, args.limit)
    actual = native_digests(root, args.native, args.limit)

    checks = 0
    failures = 0
    for key, digest in expected.items():
        checks += 1
        if key not in actual:
            failures += 1
            print(f"MISSING\t{key[0]}\t{key[1]}", file=sys.stderr)
            continue
        if actual[key] != digest:
            failures += 1
            print(
                f"DIFF\t{key[0]}\t{key[1]}\tpython={digest:016x}\tnative={actual[key]:016x}",
                file=sys.stderr,
            )

    print(f"animations\t{len(expected)}", file=sys.stderr)
    print(f"checks\t{checks}", file=sys.stderr)
    print(f"skipped_v22\t{skipped}", file=sys.stderr)
    print(f"unsupported_64\t{unsupported}", file=sys.stderr)
    print(f"python_errors\t{errors}", file=sys.stderr)
    print(f"failures\t{failures}", file=sys.stderr)
    return 0 if failures == 0 and errors == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
