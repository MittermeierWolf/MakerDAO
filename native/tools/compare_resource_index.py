#!/usr/bin/env python3
"""Emit the same candidate lines as ``dao-resource-index``.

Validation harness, not runtime. It builds the Python resource index over the
installation and prints one tab-separated line per candidate, ordered by name
and by the candidate precedence key.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_resource_index.py <root> \
        > /tmp/python.tsv
    native/build/dao-resource-index <root> > /tmp/native.tsv
    diff /tmp/native.tsv /tmp/python.tsv
"""

from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

from dao_port.resource_index import build_index


def optional_text(value: str | None) -> str:
    return "<null>" if value is None else value


def optional_integer(value: int | None) -> str:
    return "<null>" if value is None else str(value)


def optional_boolean(value: bool | None) -> str:
    if value is None:
        return "<null>"
    return "1" if value else "0"


def line_for(name: str, candidate) -> str:
    columns = [
        name,
        candidate.container,
        optional_text(candidate.version),
        str(candidate.offset),
        str(candidate.stored_bytes),
        optional_integer(candidate.unpacked_bytes),
        candidate.layer,
        str(candidate.precedence),
        optional_text(candidate.content_uid),
        optional_integer(candidate.manifest_priority),
        optional_boolean(candidate.content_enabled),
        optional_text(candidate.language),
        optional_text(candidate.content_module),
        optional_text(candidate.extends_module),
    ]
    return "\t".join(columns)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument(
        "--workers",
        type=int,
        default=min(8, os.cpu_count() or 1),
        help="parallel worker processes for the container sweep (1 = sequential)",
    )
    args = parser.parse_args(argv)
    root = args.root.resolve()

    index = build_index(root, workers=args.workers)
    for name in sorted(index):
        for candidate in index[name]:
            sys.stdout.write(line_for(name, candidate) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
