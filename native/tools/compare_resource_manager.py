#!/usr/bin/env python3
"""Emit the same resource manager lines as ``dao-resource-manager``.

Validation harness, not runtime. Names are resolved through the Python
``ResourceManager`` with the same scope/language/priority policy and printed as
``R``/``C``/``B``/``E``/``L``/``N`` records, so a plain ``diff`` against the
native tool catches policy or ordering differences.

Usage (from the repository root):

    PYTHONPATH=src .venv/bin/python native/tools/compare_resource_manager.py \
        "<root>" --resolve 01_fire.dds > /tmp/res_python.tsv
    native/build/dao-resource-manager "<root>" --resolve 01_fire.dds \
        > /tmp/res_native.tsv
    diff /tmp/res_native.tsv /tmp/res_python.tsv
"""

from __future__ import annotations

import argparse
import logging
import sys
from pathlib import Path

from dao_port.mod_stack import load_mo2_instance, load_modlist_profile
from dao_port.resource_manager import ResourceManager, ResourceManagerError


def optional_text(value: str | None) -> str:
    return "-" if value is None else value


def optional_boolean(value: bool | None) -> str:
    return "-" if value is None else ("1" if value else "0")


def optional_integer(value: int | None) -> str:
    return "-" if value is None else str(value)


def emit_resolution(manager: ResourceManager, name: str, read: bool) -> None:
    resolution = manager.resolve(name)
    winner = resolution.winner
    if winner is None:
        print(f"R\t{name}\t-\t-\t-\t-\t-\t-\t-\t0\t0\t0")
    else:
        print(
            "R\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}".format(
                name,
                winner.container,
                winner.name,
                winner.layer,
                winner.precedence,
                optional_text(winner.language),
                optional_boolean(winner.content_enabled),
                optional_integer(winner.manifest_priority),
                len(resolution.candidates),
                1 if resolution.ambiguous else 0,
                1 if resolution.tied else 0,
            )
        )
    for candidate in resolution.candidates:
        print(
            "C\t{}\t{}\t{}\t{}\t{}\t{}\t{}".format(
                name,
                candidate.container,
                candidate.name,
                candidate.layer,
                candidate.precedence,
                optional_text(candidate.language),
                optional_boolean(candidate.content_enabled),
            )
        )
    if read:
        try:
            payload = manager.read_resolution(resolution)
        except (ResourceManagerError, OSError):
            print(f"E\t{name}")
        else:
            print(f"B\t{name}\t{len(payload)}")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Python oracle for dao-resource-manager")
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument("--resolve", action="append", default=[], help="resource name")
    parser.add_argument("--read", action="store_true", help="read the winning payload size")
    parser.add_argument("--list-ext", help="list names with this extension")
    parser.add_argument("--language", help="language tag")
    parser.add_argument("--addin", action="append", default=None, help="active addin")
    parser.add_argument("--include-disabled", action="store_true")
    parser.add_argument("--max-entries", type=int, default=100_000)
    parser.add_argument("--mo2-instance", type=Path)
    parser.add_argument("--profile")
    parser.add_argument("--mods", type=Path)
    parser.add_argument("--modlist", type=Path)
    parser.add_argument("--overwrite", type=Path)
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.WARNING)

    mod_profile = None
    if args.mo2_instance:
        if args.mods or args.modlist:
            parser.error("--mo2-instance cannot be combined with --mods/--modlist")
        mod_profile = load_mo2_instance(args.mo2_instance, args.profile)
    elif args.mods or args.modlist:
        if not (args.mods and args.modlist):
            parser.error("--mods and --modlist must be used together")
        mod_profile = load_modlist_profile(args.mods, args.modlist, args.overwrite)
    elif args.profile or args.overwrite:
        parser.error("--profile/--overwrite require --mo2-instance or --mods/--modlist")

    manager = ResourceManager(
        args.root,
        language=args.language,
        include_disabled=args.include_disabled,
        active_addins=args.addin,
        max_entries=args.max_entries,
        use_cache=False,
        mod_profile=mod_profile,
    )

    if args.list_ext:
        names = manager.list_extension(args.list_ext)
        print(f"L\t{args.list_ext}\t{len(names)}")
        for name in names:
            print(f"N\t{name}")

    for name in args.resolve:
        try:
            emit_resolution(manager, name, args.read)
        except (ResourceManagerError, OSError) as error:
            print(f"{name}: {error}", file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
