#!/usr/bin/env python3
"""Compare Python and native resource resolution over an MO2-style fixture.

Creates a temporary base installation and a portable MO2 instance with two
enabled mods, one disabled mod, an overwrite folder, a loose override file, a
shadowed base container and a mod addin, then runs both
``compare_resource_manager.py`` and ``dao-resource-manager`` against the same
queries and compares the exact line streams.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

from parity_common import Totals, compare_sequences

TOOLS = Path(__file__).resolve().parent
ORACLE = TOOLS / "compare_resource_manager.py"
REPO_ROOT = TOOLS.parents[1]


def _erf(path: Path, entries: dict[str, bytes]) -> None:
    names = list(entries)
    table_size = 0x20 + 72 * len(names)
    header = "ERF V2.0".encode("utf-16le")
    header += len(names).to_bytes(4, "little") + (0x20).to_bytes(4, "little") + bytes(8)
    table = b""
    payload = b""
    for name in names:
        data = entries[name]
        table += name.encode("utf-16le").ljust(64, b"\x00")
        table += (table_size + len(payload)).to_bytes(4, "little")
        table += len(data).to_bytes(4, "little")
        payload += data
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(header + table + payload)


def build_fixture(root: Path) -> tuple[Path, Path]:
    game = root / "game"
    _erf(
        game / "packages/core/data/base.erf",
        {"shared.utc": b"base-shared", "only_base.utc": b"base"},
    )
    (game / "packages/core/override").mkdir(parents=True)
    (game / "packages/core/override/base_loose.utc").write_bytes(b"base-loose")

    instance = root / "mo2"
    (instance / "profiles/Default").mkdir(parents=True)
    (instance / "profiles/Default/modlist.txt").write_text(
        "+TopMod\n+LowMod\n-DisabledMod\n", encoding="utf-8"
    )
    (instance / "ModOrganizer.ini").write_text(
        "[General]\nselected_profile=Default\n", encoding="utf-8"
    )
    mods = instance / "mods"
    for mod in ("TopMod", "LowMod", "DisabledMod"):
        (mods / mod / "packages/core/override").mkdir(parents=True)
    (mods / "TopMod/packages/core/override/shared.utc").write_bytes(b"top-loose")
    (mods / "TopMod/packages/core/override/prio.utc").write_bytes(b"top-prio!")
    (mods / "LowMod/packages/core/override/shared.utc").write_bytes(b"low")
    (mods / "LowMod/packages/core/override/prio.utc").write_bytes(b"low-prio")
    (mods / "LowMod/packages/core/override/sub").mkdir()
    (mods / "LowMod/packages/core/override/sub/prio.utc").write_bytes(b"low-sub")
    (mods / "DisabledMod/packages/core/override/disabled.utc").write_bytes(b"off")
    (mods / "TopMod/packages/core/override/overwrite.utc").write_bytes(b"top-ow")
    (mods / "TopMod/Addins/mymod").mkdir(parents=True)
    (mods / "TopMod/Addins/mymod/manifest.xml").write_text(
        '<Manifest Type="AddIn"><AddInsList>'
        '<AddInItem UID="MOD_UID" Name="MOD_UID" Priority="50" Enabled="0"/>'
        "</AddInsList></Manifest>",
        encoding="utf-8",
    )
    _erf(
        mods / "TopMod/Addins/mymod/data/mymod.erf",
        {"mod.gda": b"mod-payload"},
    )
    (instance / "overwrite/packages/core/override").mkdir(parents=True)
    (instance / "overwrite/packages/core/override/overwrite.utc").write_bytes(b"overwrite!")
    (instance / "overwrite/packages/core/override/shared.utc").write_bytes(b"overwrite-shared")
    _erf(
        mods / "TopMod/packages/core/data/base.erf",
        {"top_shadowed.gda": b"x"},
    )
    return game, instance


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument(
        "--native", type=Path, default=REPO_ROOT / "native/build/dao-resource-manager"
    )
    args = parser.parse_args(argv)

    with tempfile.TemporaryDirectory(prefix="dao-modstack-parity-") as temporary:
        root = Path(temporary)
        game, instance = build_fixture(root)
        queries = [
            "--mo2-instance",
            str(instance),
            "--resolve",
            "shared.utc",
            "--resolve",
            "prio.utc",
            "--resolve",
            "disabled.utc",
            "--resolve",
            "only_base.utc",
            "--resolve",
            "top_shadowed.gda",
            "--resolve",
            "base_loose.utc",
            "--resolve",
            "mod.gda",
            "--resolve",
            "missing.utc",
            "--read",
            "--list-ext",
            "utc",
        ]
        oracle = subprocess.run(
            [sys.executable, str(ORACLE), str(game), *queries],
            capture_output=True,
            text=True,
            cwd=REPO_ROOT,
        )
        native = subprocess.run(
            [str(args.native), str(game), *queries],
            capture_output=True,
            text=True,
            cwd=REPO_ROOT,
        )
        if oracle.returncode != 0 or native.returncode != 0:
            print(oracle.stderr, file=sys.stderr)
            print(native.stderr, file=sys.stderr)
            totals = Totals(
                oracle=0,
                native=0,
                oracle_errors=0 if oracle.returncode == 0 else 1,
                native_errors=0 if native.returncode == 0 else 1,
            )
            print(totals.format("mod_stack"), file=sys.stderr)
            return 1
        totals = compare_sequences(
            "mod_stack", oracle.stdout.splitlines(), native.stdout.splitlines()
        )
        if not totals.ok():
            print(oracle.stderr, file=sys.stderr)
            print(native.stderr, file=sys.stderr)
        return 0 if totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
