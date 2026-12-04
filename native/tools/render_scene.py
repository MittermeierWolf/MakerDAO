#!/usr/bin/env python3
"""Headless render verification for the first rendered scene.

Renders one model through ``dao-view --offscreen`` (software z-buffer, SDL
surface in memory, no window/display) and compares the output image byte-for-
byte against a saved reference render. Exits 0 only when the render succeeds,
the image is non-empty and it matches the reference.

This is the acceptance check for the "first rendered scene" milestone: the
renderer is deterministic, so a fresh render of the same model must reproduce
the committed reference.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/render_scene.py "<root>"
    PYTHONPATH=src .venv/bin/python native/tools/render_scene.py "<root>" --model w_gax_ga01a_0
"""

from __future__ import annotations

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

DEFAULT_MODEL = "plc_dwarfcrown"
DEFAULT_REFERENCE = Path("native/tests/data/plc_dwarfcrown_256.bmp")
DEFAULT_NATIVE = Path("native/build/dao-view")
WIDTH = 256
HEIGHT = 256


def render(root: Path, model: str, native: Path, width: int, height: int) -> Path:
    with tempfile.NamedTemporaryFile(suffix=".bmp", delete=False) as handle:
        output = Path(handle.name)
    result = subprocess.run(
        [
            str(native),
            str(root),
            "--model",
            model,
            "--offscreen",
            str(output),
            "--width",
            str(width),
            "--height",
            str(height),
        ],
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode != 0:
        raise SystemExit(
            f"dao-view failed (exit {result.returncode}):\n"
            f"stdout: {result.stdout.strip()}\nstderr: {result.stderr.strip()}"
        )
    return output


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument("--model", default=DEFAULT_MODEL, help="model base name")
    parser.add_argument(
        "--reference",
        type=Path,
        default=DEFAULT_REFERENCE,
        help="saved reference render",
    )
    parser.add_argument("--native", type=Path, default=DEFAULT_NATIVE, help="dao-view binary")
    parser.add_argument("--width", type=int, default=WIDTH)
    parser.add_argument("--height", type=int, default=HEIGHT)
    args = parser.parse_args(argv)

    root = args.root.resolve()
    reference = args.reference
    if not reference.is_file():
        raise SystemExit(f"reference render not found: {reference}")
    expected = reference.read_bytes()

    output = render(root, args.model, args.native, args.width, args.height)
    actual = output.read_bytes()
    output.unlink(missing_ok=True)

    if len(actual) == 0:
        raise SystemExit("render produced an empty image")

    if actual == expected:
        print(
            f"match\t{args.model}\t{args.width}x{args.height}\t{len(actual)} bytes\t"
            f"reference={reference}"
        )
        return 0
    print(
        f"DIFF\t{args.model}\trender={len(actual)} bytes\treference={len(expected)} bytes",
        file=sys.stderr,
    )
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
