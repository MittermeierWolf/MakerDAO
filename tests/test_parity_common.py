"""Guardrails for the Python/native parity accounting and manifest."""

from __future__ import annotations

import json
import re
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
TOOLS = REPO_ROOT / "native" / "tools"
sys.path.insert(0, str(TOOLS))

from parity_common import Totals, compare_keyed, compare_sequences, parse_total  # noqa: E402


def test_totals_reject_count_mismatch_even_with_zero_mismatches() -> None:
    totals = Totals(oracle=2, native=1, matched=1)
    assert not totals.ok()
    totals = Totals(oracle=1, native=1, matched=1)
    assert totals.ok()


def test_compare_keyed_flags_missing_and_extra_rows() -> None:
    totals = compare_keyed(
        "synthetic",
        {"a": 1, "b": 2},
        {"a": 1, "c": 3},
        detail_stream=sys.stderr,
    )
    assert totals.oracle == 2
    assert totals.native == 2
    assert totals.matched == 1
    assert totals.only_oracle == 1
    assert totals.only_native == 1
    assert not totals.ok()


def test_compare_sequences_flags_order_and_missing_line() -> None:
    totals = compare_sequences(
        "ordered",
        ["one", "two", "three"],
        ["one", "three", "two"],
        detail_stream=sys.stderr,
    )
    assert totals.oracle == totals.native == 3
    assert totals.matched == 3
    assert not totals.ok()
    missing = compare_sequences("missing", ["one", "two"], ["one"], detail_stream=sys.stderr)
    assert missing.oracle == 2
    assert missing.native == 1
    assert not missing.ok()


def test_parse_total_round_trip() -> None:
    totals = Totals(oracle=4, native=4, matched=4)
    parsed = parse_total(totals.format("sample"))
    assert parsed["name"] == "sample"
    assert parsed["oracle"] == 4 and parsed["native"] == 4


def test_manifest_covers_every_compare_script() -> None:
    comparisons = {path.name for path in TOOLS.glob("compare_*.py")}
    manifest = json.loads((REPO_ROOT / "native" / "parity_manifest.json").read_text())
    assert manifest["schema"] == 1
    entries = manifest["checks"]
    names = [entry["name"] for entry in entries]
    assert len(names) == len(set(names)) == len(comparisons)
    assert {entry["oracle"] for entry in entries} == {name for name in comparisons}
    for entry in entries:
        for key in (
            "name",
            "reader",
            "mode",
            "oracle",
            "native",
            "sample",
            "digest",
            "counts",
            "order",
            "timeout",
        ):
            assert key in entry, f"{entry['name']}: missing {key}"
        assert entry["mode"] in {"harness", "paired"}
        if entry["mode"] == "harness":
            assert entry.get("command")
            source = (TOOLS / entry["oracle"]).read_text()
            assert "parity_common" in source
        else:
            assert entry.get("args")


def test_no_broad_exception_swallowing_in_compare_scripts() -> None:
    bad = re.compile(r"except\s*(Exception|BaseException)\b|\bexcept\s*:")
    for path in sorted(TOOLS.glob("compare_*.py")):
        source = path.read_text()
        assert not bad.search(source), f"{path.name} has a broad exception handler"


def test_parity_runner_lists_checks() -> None:
    completed = subprocess.run(
        [sys.executable, str(TOOLS / "parity.py"), "--list"],
        cwd=REPO_ROOT,
        capture_output=True,
        text=True,
        check=True,
    )
    lines = completed.stdout.strip().splitlines()
    assert len(lines) == 48
    assert any(line.startswith("gff3_hash\t") for line in lines)
