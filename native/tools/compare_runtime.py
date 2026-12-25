#!/usr/bin/env python3
"""Compare ``dao-runtime`` with the Python runtime shell.

Validation harness, not runtime. The script runs a fixed set of runtime
scenarios in-process with ``dao_port.runtime`` and through
``native/build/dao-runtime``, then compares the parsed JSON. Stage timings are
dropped because they are wall-clock measurements, and ``NaN`` compares equal to
``NaN``.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_runtime.py "<root>"
"""

from __future__ import annotations

import argparse
import json
import logging
import math
import subprocess
import sys
from pathlib import Path

from parity_common import Totals

from dao_port.area_objects import to_dict as objects_to_dict
from dao_port.area_scene import to_dict as scene_to_dict
from dao_port.area_templates import resolve_area_object_templates
from dao_port.runtime import Runtime, RuntimeConfig


def same(left: object, right: object) -> bool:
    if isinstance(left, float) and isinstance(right, float):
        if math.isnan(left) or math.isnan(right):
            return math.isnan(left) and math.isnan(right)
        return left == right
    if isinstance(left, dict) and isinstance(right, dict):
        return left.keys() == right.keys() and all(
            same(left[key], right[key]) for key in left
        )
    if isinstance(left, list) and isinstance(right, list):
        return len(left) == len(right) and all(
            same(expected, actual) for expected, actual in zip(left, right)
        )
    return left == right


def python_report(
    root: Path,
    areas: list[str],
    *,
    campaign: bool = False,
    cif: Path | None = None,
    language: str | None = None,
    addins: tuple[str, ...] = (),
    navigation: bool = True,
    collision: bool = True,
    rooms: bool = False,
    objects: bool = False,
    templates: bool = False,
    template_references: bool = False,
    resolve_locstrings: bool = False,
    offers: tuple[str, ...] = (),
) -> dict[str, object]:
    runtime = Runtime(
        RuntimeConfig(root=root, language=language, addins=addins, use_cache=True)
    )
    if campaign or cif is not None:
        runtime.load_campaign(cif)
    talk_tables = runtime.load_talk_tables(offers) if resolve_locstrings else None

    payload: dict[str, object] = {"runtime": runtime.describe(), "areas": []}
    for target in areas:
        loader = (
            runtime.load_area_by_name if runtime.campaign is not None else runtime.load_area
        )
        scene = loader(
            target,
            include_navigation=navigation,
            include_collision=collision,
        )
        entry = scene_to_dict(scene, rooms)
        if objects or templates:
            area_objects = runtime.load_area_objects(target)
            if objects:
                entry["objects"] = objects_to_dict(area_objects)
            if templates:
                entry["object_templates"] = resolve_area_object_templates(
                    area_objects, runtime.resources
                ).to_dict(talk_tables, references=template_references)
        payload["areas"].append(entry)
    payload["runtime"] = runtime.describe()
    return payload


def native_arguments(
    root: Path,
    areas: list[str],
    *,
    campaign: bool = False,
    cif: Path | None = None,
    language: str | None = None,
    addins: tuple[str, ...] = (),
    navigation: bool = True,
    collision: bool = True,
    rooms: bool = False,
    objects: bool = False,
    templates: bool = False,
    template_references: bool = False,
    resolve_locstrings: bool = False,
    offers: tuple[str, ...] = (),
) -> list[str]:
    arguments = [str(root)]
    for area in areas:
        arguments.extend(["--area", area])
    if campaign:
        arguments.append("--campaign")
    if cif is not None:
        arguments.extend(["--cif", str(cif)])
    if language is not None:
        arguments.extend(["--language", language])
    for addin in addins:
        arguments.extend(["--addin", addin])
    if not navigation:
        arguments.append("--no-navigation")
    if not collision:
        arguments.append("--no-collision")
    if rooms:
        arguments.append("--rooms")
    if objects:
        arguments.append("--objects")
    if templates:
        arguments.append("--templates")
    if template_references:
        arguments.append("--template-references")
    if resolve_locstrings:
        arguments.append("--resolve-locstrings")
    for offer in offers:
        arguments.extend(["--offer", offer])
    return arguments


SCENARIOS = (
    {
        "name": "describe-only",
        "areas": ["arena"],
        "navigation": False,
        "collision": False,
    },
    {
        "name": "navigation-rooms",
        "areas": ["lak100d"],
        "rooms": True,
        "collision": False,
    },
    {
        "name": "campaign-objects",
        "areas": ["arl100ar_redcliffe_village"],
        "campaign": True,
        "rooms": True,
        "objects": True,
        "collision": False,
    },
    {
        "name": "campaign-templates",
        "areas": ["arl100ar_redcliffe_village"],
        "campaign": True,
        "rooms": False,
        "objects": True,
        "templates": True,
        "collision": False,
    },
    {
        "name": "campaign-references",
        "areas": ["arl100ar_redcliffe_village"],
        "campaign": True,
        "rooms": False,
        "objects": True,
        "templates": True,
        "template_references": True,
        "collision": False,
    },
    {
        "name": "campaign-locstrings",
        "areas": ["arl100ar_redcliffe_village"],
        "campaign": True,
        "rooms": False,
        "objects": True,
        "templates": True,
        "resolve_locstrings": True,
        "language": "en-us",
        "offers": ("dao_prc_ocp_1",),
        "collision": False,
    },
    {
        "name": "collision",
        "areas": ["brc000d"],
        "rooms": True,
    },
    {
        "name": "language-addin",
        "areas": ["brc000d"],
        "language": "en-us",
        "addins": ("dao_prc_ep_1",),
        "navigation": False,
        "collision": False,
    },
)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument(
        "--native",
        type=Path,
        default=Path("native/build/dao-runtime"),
        help="native runtime tool",
    )
    parser.add_argument(
        "--scenario",
        action="append",
        choices=[scenario["name"] for scenario in SCENARIOS],
        help="run only the named scenario (repeatable)",
    )
    args = parser.parse_args(argv)
    root = args.root.resolve()
    logging.disable(logging.CRITICAL)

    selected = [
        scenario
        for scenario in SCENARIOS
        if not args.scenario or scenario["name"] in args.scenario
    ]

    checks = 0
    failures = 0
    native_errors = 0
    for scenario in selected:
        options = {
            key: value
            for key, value in scenario.items()
            if key not in ("name", "areas")
        }
        areas = list(scenario["areas"])

        expected = python_report(root, areas, **options)
        expected["runtime"].pop("timings", None)

        command = [
            str(args.native),
            *native_arguments(root, areas, **options),
        ]
        result = subprocess.run(command, check=False, capture_output=True, text=True)
        checks += 1
        if result.returncode != 0:
            failures += 1
            native_errors += 1
            print(f"{scenario['name']}\tFAIL (exit {result.returncode})")
            print(result.stderr.strip()[:800], file=sys.stderr)
            continue
        try:
            actual = json.loads(result.stdout)
        except json.JSONDecodeError as error:
            failures += 1
            native_errors += 1
            print(f"{scenario['name']}\tFAIL (invalid JSON: {error})")
            continue
        actual["runtime"].pop("timings", None)

        if same(expected, actual):
            print(f"{scenario['name']}\tok")
        else:
            failures += 1
            print(f"{scenario['name']}\tFAIL")
            if not same(expected["runtime"], actual["runtime"]):
                print("  runtime block differs", file=sys.stderr)
                for key in expected["runtime"]:
                    if not same(expected["runtime"].get(key), actual["runtime"].get(key)):
                        print(f"    {key}:", file=sys.stderr)
                        print(f"      python: {expected['runtime'].get(key)!r}"[:400],
                              file=sys.stderr)
                        print(f"      native: {actual['runtime'].get(key)!r}"[:400],
                              file=sys.stderr)
            for index, (left, right) in enumerate(
                zip(expected["areas"], actual["areas"])
            ):
                if same(left, right):
                    continue
                print(f"  area {index} differs", file=sys.stderr)
                for key in left:
                    if not same(left.get(key), right.get(key)):
                        print(f"    {key}:", file=sys.stderr)
                        print(f"      python: {left.get(key)!r}"[:400], file=sys.stderr)
                        print(f"      native: {right.get(key)!r}"[:400], file=sys.stderr)
                        break

    totals = Totals(
        oracle=len(selected),
        native=len(selected) - native_errors,
        matched=len(selected) - failures,
        mismatched=failures - native_errors,
        native_errors=native_errors,
    )
    print(f"scenarios\t{len(selected)}", file=sys.stderr)
    print(f"checks\t{checks}", file=sys.stderr)
    print(f"failures\t{failures}", file=sys.stderr)
    print(totals.format("runtime"), file=sys.stderr)
    return 0 if totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
