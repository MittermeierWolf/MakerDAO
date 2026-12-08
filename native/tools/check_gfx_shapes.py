#!/usr/bin/env python3
"""Regression harness for the Scaleform shape decoder.

Parses every ``DefineShape``/``2``/``3``/``4`` in the 68 ``.gfx`` movies and
reports how many reach the ``End`` record, how many produce polygons, and how
many polygons are closed. Run it before/after any change to the shape parser.

Usage:

    PYTHONPATH=src .venv/bin/python native/tools/check_gfx_shapes.py "<root>"
    PYTHONPATH=src .venv/bin/python native/tools/check_gfx_shapes.py "<root>" --min-complete 0.9
"""

from __future__ import annotations

import argparse
import struct
import sys
import zlib
from collections import Counter
from pathlib import Path

from dao_port.gfx import GfxError, parse_shape
from dao_port.resource_manager import ResourceManager

SHAPE_CODES = {2: 1, 22: 2, 32: 3, 83: 4}


def _closed(points: list[tuple[float, float]]) -> bool:
    if len(points) < 3:
        return False
    dx = points[0][0] - points[-1][0]
    dy = points[0][1] - points[-1][1]
    return dx * dx + dy * dy < 400.0  # within 20 twips


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--limit", type=int, default=0, help="scan only the first N movies")
    parser.add_argument("--min-complete", type=float, default=None,
                        help="fail when the fraction of complete shapes is below this")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()

    manager = ResourceManager(args.root, use_cache=True)
    names = list(manager.list_extension(".gfx"))
    if args.limit:
        names = names[: args.limit]

    shapes = complete = with_polygons = closed = 0
    by_code: Counter[int] = Counter()
    errors: Counter[str] = Counter()
    worst: list[tuple[int, str]] = []

    for name in names:
        resolution = manager.resolve(name)
        if not resolution.winner:
            continue
        data = manager.read_resolution(resolution)
        body = zlib.decompress(data[8:]) if data[:3] == b"CFX" else data
        nbits = body[0] >> 3
        pos = (5 + 4 * nbits + 7) // 8 + 4
        incomplete_here = 0
        while pos + 2 <= len(body):
            header = struct.unpack_from("<H", body, pos)[0]
            pos += 2
            code = header >> 6
            length = header & 0x3F
            if length == 0x3F:
                length = struct.unpack_from("<I", body, pos)[0]
                pos += 4
            payload = body[pos:pos + length]
            pos += length
            if code in SHAPE_CODES:
                shapes += 1
                by_code[code] += 1
                try:
                    shape = parse_shape(payload, SHAPE_CODES[code], strict=True)
                except GfxError as error:
                    incomplete_here += 1
                    errors[str(error)[:40]] += 1
                    continue
                except Exception as error:  # noqa: BLE001 - classified for the report
                    incomplete_here += 1
                    errors[type(error).__name__] += 1
                    continue
                if shape.complete:
                    complete += 1
                if shape.polygons:
                    with_polygons += 1
                    if any(_closed(points) for _, _, points in shape.polygons):
                        closed += 1
            if code == 1:
                break
        if incomplete_here:
            worst.append((incomplete_here, name))

    ratio = complete / shapes if shapes else 0.0
    print(f"movies\t{len(names)}")
    print(f"shapes\t{shapes}")
    print(f"complete\t{complete}\t({ratio:.1%})")
    print(f"with_polygons\t{with_polygons}")
    print(f"closed\t{closed}")
    print("codes\t" + " ".join(f"{code}={count}" for code, count in by_code.most_common()))
    if errors:
        print("errors\t" + " | ".join(f"{text} x{count}" for text, count in errors.most_common(6)))
    for count, movie in sorted(worst, reverse=True)[:5]:
        print(f"worst\t{movie}\t{count} incomplete")
        if args.verbose:
            pass
    if args.min_complete is not None and ratio < args.min_complete:
        print(f"FAIL: complete ratio {ratio:.1%} < {args.min_complete:.1%}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
