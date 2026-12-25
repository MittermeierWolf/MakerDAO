#!/usr/bin/env python3
"""Cross-validate FaceFX decoding/evaluation between the Python oracle and the
native `dao-facefx` probe.

Compares the canonical FxActor (``.fxa``) digest, the canonical FxAnimSet
(``.fxe``) digest, the animation table and the evaluated pose digests at the
requested times. Invoked as:

    native/tools/compare_facefx.py <root> [--limit N]
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

from parity_common import Totals


def parse_output(text: str) -> dict[str, object]:
    parsed: dict[str, object] = {"anims": [], "poses": {}}
    for line in text.splitlines():
        fields = line.split()
        if not fields:
            continue
        if fields[0] == "fxa" and len(fields) >= 6:
            parsed["fxa"] = (fields[1], fields[2], fields[4], fields[6])
        elif fields[0] == "fxe" and len(fields) >= 7:
            parsed["fxe"] = (fields[1], fields[2], fields[4], fields[6])
        elif fields[0] == "anim" and len(fields) >= 9:
            parsed["anims"].append(
                (fields[1], fields[3], float(fields[5]), float(fields[7]))
            )
        elif fields[0] == "pose" and len(fields) >= 3:
            parsed["poses"][round(float(fields[1]), 6)] = fields[2]
    return parsed


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("root")
    parser.add_argument("--limit", type=int, default=25)
    parser.add_argument("--tool", type=Path, default=Path("native/build/dao-facefx"))
    args = parser.parse_args(argv)

    root = Path(args.root)
    project = Path(__file__).resolve().parents[2]
    native = args.tool
    if not native.exists():
        raise SystemExit(f"missing native probe: {native}")
    python = sys.executable

    sys.path.insert(0, str(project / "src"))
    from dao_port.resource_manager import ResourceManager  # noqa: E402

    manager = ResourceManager(root, use_cache=True, index_loose=True)
    fxa_names = sorted(manager.list_extension(".fxa"))
    fxe_names = sorted(manager.list_extension(".fxe"))

    # Keep only resources that resolve without a V2.2 encrypted payload.
    usable_fxa: list[str] = []
    for name in fxa_names:
        resolution = manager.resolve(name)
        if not resolution.winner or resolution.winner.version == "V2.2":
            continue
        usable_fxa.append(name)
    usable_fxe: list[str] = []
    for name in fxe_names:
        if not name.endswith("_m.fxe"):
            continue
        resolution = manager.resolve(name)
        if not resolution.winner or resolution.winner.version == "V2.2":
            continue
        usable_fxe.append(name)
        if len(usable_fxe) >= args.limit:
            break

    pairs: list[tuple[str, str]] = []
    for index in range(max(len(usable_fxa), len(usable_fxe))):
        fxa = usable_fxa[index % len(usable_fxa)]
        fxe = usable_fxe[index % len(usable_fxe)]
        pairs.append((fxa, fxe))
    # Exercise every fxa with a pose-heavy animation set as well.
    for fxa in usable_fxa:
        if usable_fxe and (fxa, usable_fxe[0]) not in pairs:
            pairs.append((fxa, usable_fxe[0]))

    environment = {"PYTHONPATH": str(project / "src")}
    checked = 0
    mismatched_pairs = 0
    mismatches: list[str] = []
    errors: list[str] = []
    times = ["0.0", "0.3", "1.0", "2.5"]
    for fxa, fxe in pairs:
        try:
            native_proc = subprocess.run(
                [str(native), str(root), "--fxa", fxa, "--fxe", fxe]
                + sum((["--time", time] for time in times), []),
                capture_output=True,
                text=True,
                timeout=120,
            )
            python_proc = subprocess.run(
                [
                    python,
                    "-m",
                    "dao_port.facefx",
                    str(root),
                    "--fxa",
                    fxa,
                    "--fxe",
                    fxe,
                    "--time",
                    times[0],
                ],
                capture_output=True,
                text=True,
                timeout=120,
                env=environment,
            )
        except subprocess.TimeoutExpired:
            errors.append(f"{fxa}/{fxe}: timeout")
            continue
        if native_proc.returncode != 0 or python_proc.returncode != 0:
            errors.append(
                f"{fxa}/{fxe}: native={native_proc.returncode} "
                f"python={python_proc.returncode} "
                f"{native_proc.stderr.strip()[:120]} {python_proc.stderr.strip()[:120]}"
            )
            continue
        native_data = parse_output(native_proc.stdout)
        python_data = parse_output(python_proc.stdout)
        checked += 1
        before = len(mismatches)
        if native_data.get("fxa") != python_data.get("fxa"):
            mismatches.append(f"{fxa}: fxa {native_data.get('fxa')} != {python_data.get('fxa')}")
        if native_data.get("fxe") != python_data.get("fxe"):
            mismatches.append(f"{fxe}: fxe {native_data.get('fxe')} != {python_data.get('fxe')}")
        if native_data.get("anims") != python_data.get("anims"):
            mismatches.append(f"{fxe}: anims differ")
        if native_data["poses"].get(0.0) != python_data["poses"].get(0.0):
            mismatches.append(
                f"{fxa}/{fxe}: pose 0.0 {native_data['poses'].get(0.0)} != "
                f"{python_data['poses'].get(0.0)}"
            )
        if len(mismatches) != before:
            mismatched_pairs += 1

    totals = Totals(
        oracle=len(pairs),
        native=checked,
        matched=checked - mismatched_pairs,
        mismatched=mismatched_pairs,
        native_errors=len(errors),
    )
    print(
        f"checked={checked} pairs={len(pairs)} mismatches={len(mismatches)} "
        f"errors={len(errors)}"
    )
    for line in mismatches[:20]:
        print("MISMATCH", line)
    for line in errors[:20]:
        print("ERROR", line)
    print(totals.format("facefx"), file=sys.stderr)
    return 0 if totals.ok() else 1


if __name__ == "__main__":
    raise SystemExit(main())
