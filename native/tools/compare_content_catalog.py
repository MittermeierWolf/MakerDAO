#!/usr/bin/env python3
"""Emit the same manifest lines as ``dao-content-catalog``.

Validation harness, not runtime. It loads the Addins/Offers manifests with the
Python oracle and prints one tab-separated line per item in dependency order.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_content_catalog.py <root> \
        > /tmp/python.tsv
    native/build/dao-content-catalog <root> > /tmp/native.tsv
    diff /tmp/native.tsv /tmp/python.tsv
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

from dao_port.content_catalog import load_catalog


def optional_text(value: str | None) -> str:
    return "<null>" if value is None else value


def optional_integer(value: int | None) -> str:
    return "<null>" if value is None else str(value)


def optional_boolean(value: bool | None) -> str:
    if value is None:
        return "<null>"
    return "1" if value else "0"


def escaped_text(value: str | None) -> str:
    if value is None:
        return "<null>"
    return value.replace("\\", "\\\\").replace("\r", "\\r").replace("\n", "\\n").replace("\t", "\\t")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    args = parser.parse_args(argv)
    root = args.root.resolve()

    catalog = load_catalog(root)
    for item in catalog.dependency_order():
        manifest = Path(item.manifest).relative_to(root).as_posix()
        columns = [
            item.kind,
            item.uid,
            item.name,
            optional_text(item.extended_module_uid),
            optional_integer(item.priority),
            optional_boolean(item.enabled),
            optional_integer(item.state),
            optional_boolean(item.requires_authorization),
            optional_integer(item.presentation),
            optional_integer(item.format),
            optional_boolean(item.bioware),
            optional_text(item.title),
            "|".join(item.dependencies),
            manifest,
            escaped_text(item.description),
            escaped_text(item.publisher),
            escaped_text(item.release_date),
            escaped_text(item.file_size),
            escaped_text(item.version),
            escaped_text(item.game_version),
            escaped_text(item.image),
        ]
        sys.stdout.write("\t".join(columns) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
