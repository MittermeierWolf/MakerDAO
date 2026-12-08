#!/usr/bin/env python3
"""Wrap a Scaleform ``.gfx`` payload as a standalone SWF (debug/oracle only).

The ``CFX`` container stores a headerless SWF body. This writes
``FWS`` + version + length + body so external tools (e.g. FFDec) can open it.
Nothing produced here ships with the port; it is a development aid.

Usage:

    PYTHONPATH=src .venv/bin/python native/tools/extract_gfx.py "<root>" mainmenu.gfx mainmenu.swf
"""

from __future__ import annotations

import argparse
import struct
import sys
import zlib
from pathlib import Path

from dao_port.resource_manager import ResourceManager


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("gfx")
    parser.add_argument("out", type=Path)
    args = parser.parse_args()

    manager = ResourceManager(args.root, use_cache=True)
    resolution = manager.resolve(args.gfx)
    if not resolution.winner:
        print(f"not found: {args.gfx}", file=sys.stderr)
        return 2
    data = manager.read_resolution(resolution)
    if data[:3] != b"CFX":
        print("not a CFX payload", file=sys.stderr)
        return 2
    version = data[3]
    body = zlib.decompress(data[8:])
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with open(args.out, "wb") as handle:
        handle.write(b"FWS" + bytes([version]) + struct.pack("<I", 8 + len(body)) + body)
    print(f"{args.gfx}: swf version {version}, {8 + len(body)} bytes -> {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
