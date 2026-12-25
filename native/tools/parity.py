#!/usr/bin/env python3
"""Run every reader parity check listed in ``native/parity_manifest.json``.

The runner executes each check as either:

* ``harness``: a self-comparing ``compare_*.py`` script that prints a ``TOTAL``
  line with oracle/native row counts and exits nonzero on any difference; or
* ``paired``: an oracle emitter script and the matching native executable; the
  runner compares their stdout line streams and prints the same ``TOTAL``
  accounting (oracle/native row counts, matched/mismatched, only-oracle/only-native).

Every check fails when the oracle and native total row counts differ, even if
all rows that happen to be shared have the same digest.  The per-reader
manifest records the command, sample, digest, count and ordering invariants.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

from parity_common import Totals, compare_sequences, parse_total

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS = REPO_ROOT / "native" / "tools"
MANIFEST = REPO_ROOT / "native" / "parity_manifest.json"


def load_manifest() -> dict[str, object]:
    data = json.loads(MANIFEST.read_text(encoding="utf-8"))
    if data.get("schema") != 1:
        raise SystemExit(f"unsupported parity manifest schema: {data.get('schema')!r}")
    checks = data.get("checks")
    if not isinstance(checks, list) or not checks:
        raise SystemExit("parity manifest has no checks")
    return data


def selected_checks(checks: list[dict[str, object]], only: list[str]) -> list[dict[str, object]]:
    if not only:
        return checks
    selected = [
        check
        for check in checks
        if any(
            check["name"] == wanted or str(check["name"]).startswith(wanted)
            for wanted in only
        )
    ]
    if not selected:
        raise SystemExit(f"no parity checks match: {', '.join(only)}")
    return selected


def expand(
    tokens: list[str],
    root: Path | None,
    native_dir: Path,
    saves: Path | None,
    documents: Path | None,
) -> list[str]:
    values = {
        "{root}": str(root) if root is not None else "",
        "{native_dir}": str(native_dir),
        "{saves}": str(saves) if saves is not None else "",
        "{documents}": str(documents) if documents is not None else "",
    }
    expanded: list[str] = []
    for token in tokens:
        value = token
        for key, replacement in values.items():
            value = value.replace(key, replacement)
        expanded.append(value)
    return expanded


def needs_root(check: dict[str, object]) -> bool:
    tokens: list[object] = []
    for key in ("args", "oracle_args", "native_args", "command"):
        value = check.get(key)
        if isinstance(value, list):
            tokens.extend(value)
    return any("{root}" in str(token) for token in tokens)


def print_failure_detail(stdout: str, stderr: str) -> None:
    for label, text in (("stderr", stderr), ("stdout", stdout)):
        lines = text.strip().splitlines()
        if not lines:
            continue
        print(f"  {label}:", file=sys.stderr)
        for line in lines[-20:]:
            print(f"    {line}", file=sys.stderr)


def parse_total_line(text: str) -> dict[str, object] | None:
    lines = [line for line in text.splitlines() if line.startswith("TOTAL\t")]
    if not lines:
        return None
    return parse_total(lines[-1])


def total_ok(fields: dict[str, object]) -> bool:
    def number(key: str) -> int:
        value = fields.get(key, 0)
        return value if isinstance(value, int) else 0

    return (
        number("oracle") == number("native")
        and number("mismatched") == 0
        and number("only_oracle") == 0
        and number("only_native") == 0
        and number("oracle_errors") == 0
        and number("native_errors") == 0
    )


def run_check(
    check: dict[str, object],
    *,
    root: Path | None,
    native_dir: Path,
    saves: Path | None,
    documents: Path | None,
    timeout: float | None,
    max_detail: int,
    verbose: bool,
) -> tuple[str, str]:
    name = str(check["name"])
    mode = check.get("mode")
    if not isinstance(mode, str):
        raise SystemExit(f"{name}: invalid mode {mode!r}")
    oracle_path = TOOLS / str(check["oracle"])
    if not oracle_path.exists():
        print(f"FAIL\t{name}\tmissing oracle script {oracle_path}", file=sys.stderr)
        return "FAIL", f"{name}: missing oracle {oracle_path}"
    effective_timeout = timeout if timeout is not None else float(check.get("timeout", 300))

    if mode == "harness":
        command = [
            sys.executable,
            str(oracle_path),
            *expand(
                list(check.get("command", [])),
                root,
                native_dir,
                saves,
                documents,
            ),
        ]
        try:
            completed = subprocess.run(
                command,
                cwd=REPO_ROOT,
                check=False,
                capture_output=True,
                text=True,
                timeout=effective_timeout,
            )
        except subprocess.TimeoutExpired:
            print(f"FAIL\t{name}\ttimeout after {effective_timeout:.0f}s", file=sys.stderr)
            return "FAIL", f"{name}: timeout"
        combined = completed.stdout + "\n" + completed.stderr
        fields = parse_total_line(combined)
        if verbose:
            if completed.stdout.strip():
                print(completed.stdout.rstrip(), file=sys.stderr)
            if completed.stderr.strip():
                print(completed.stderr.rstrip(), file=sys.stderr)
        if fields is None:
            print(f"FAIL\t{name}\tharness did not print a TOTAL line", file=sys.stderr)
            print_failure_detail(completed.stdout, completed.stderr)
            return "FAIL", f"{name}: no TOTAL line"
        print(
            Totals(
                oracle=int(fields.get("oracle", 0)),
                native=int(fields.get("native", 0)),
                matched=int(fields.get("matched", 0)),
                mismatched=int(fields.get("mismatched", 0)),
                only_oracle=int(fields.get("only_oracle", 0)),
                only_native=int(fields.get("only_native", 0)),
                oracle_errors=int(fields.get("oracle_errors", 0)),
                native_errors=int(fields.get("native_errors", 0)),
            ).format(name),
            file=sys.stderr,
        )
        if completed.returncode != 0 or not total_ok(fields):
            print(
                f"FAIL\t{name}\texit={completed.returncode} "
                f"oracle={fields.get('oracle')} native={fields.get('native')} "
                f"mismatched={fields.get('mismatched')} "
                f"only_oracle={fields.get('only_oracle')} "
                f"only_native={fields.get('only_native')}",
                file=sys.stderr,
            )
            print_failure_detail(completed.stdout, completed.stderr)
            return "FAIL", f"{name}: returncode={completed.returncode}"
        return "PASS", (
            f"{name}: oracle={fields.get('oracle')} native={fields.get('native')} "
            f"matched={fields.get('matched')} mismatched={fields.get('mismatched')}"
        )

    if mode == "paired":
        native_path = native_dir / str(check["native"])
        if not native_path.exists():
            print(f"FAIL\t{name}\tmissing native tool {native_path}", file=sys.stderr)
            return "FAIL", f"{name}: missing native {native_path}"
        oracle_tokens = check.get("oracle_args", check.get("args", []))
        native_tokens = check.get("native_args", check.get("args", []))
        oracle_command = [
            sys.executable,
            str(oracle_path),
            *expand(list(oracle_tokens), root, native_dir, saves, documents),
        ]
        native_command = [
            str(native_path),
            *expand(list(native_tokens), root, native_dir, saves, documents),
        ]
        try:
            oracle = subprocess.run(
                oracle_command,
                cwd=REPO_ROOT,
                check=False,
                capture_output=True,
                text=True,
                timeout=effective_timeout,
            )
            native = subprocess.run(
                native_command,
                cwd=REPO_ROOT,
                check=False,
                capture_output=True,
                text=True,
                timeout=effective_timeout,
            )
        except subprocess.TimeoutExpired:
            print(f"FAIL\t{name}\ttimeout after {effective_timeout:.0f}s", file=sys.stderr)
            return "FAIL", f"{name}: timeout"

        totals = compare_sequences(
            name,
            oracle.stdout.splitlines(),
            native.stdout.splitlines(),
            max_detail=max_detail,
        )
        if oracle.stderr.strip() and verbose:
            print(f"  oracle stderr: {oracle.stderr.strip()[:800]}", file=sys.stderr)
        if native.stderr.strip() and verbose:
            print(f"  native stderr: {native.stderr.strip()[:800]}", file=sys.stderr)
        # Many scanners deliberately exit nonzero when they skipped a counted
        # protected V2.2 payload (e.g. dao-area-scan errors 52).  The parity
        # gate is the row stream itself (and its count); a nonzero exit with
        # identical non-empty rows is reported as a note, while any row count
        # or content difference fails below.
        exit_note = ""
        if oracle.returncode != 0 or native.returncode != 0:
            exit_note = (
                f" [oracle_exit={oracle.returncode} native_exit={native.returncode}]"
            )
            print(
                f"NOTE\t{name}\toracle_exit={oracle.returncode} "
                f"native_exit={native.returncode}",
                file=sys.stderr,
            )
        if totals.oracle == 0 or totals.native == 0:
            print(
                f"FAIL\t{name}\tempty output (oracle={totals.oracle} native={totals.native})"
                f"{exit_note}",
                file=sys.stderr,
            )
            if oracle.stderr.strip():
                print(f"  oracle stderr: {oracle.stderr.strip()[:800]}", file=sys.stderr)
            if native.stderr.strip():
                print(f"  native stderr: {native.stderr.strip()[:800]}", file=sys.stderr)
            return "FAIL", f"{name}: empty output{exit_note}"
        if not totals.ok():
            print(
                f"FAIL\t{name}\toracle={totals.oracle} native={totals.native} "
                f"mismatched={totals.mismatched} only_oracle={totals.only_oracle} "
                f"only_native={totals.only_native}{exit_note}",
                file=sys.stderr,
            )
            return "FAIL", (
                f"{name}: oracle={totals.oracle} native={totals.native} "
                f"mismatched={totals.mismatched}{exit_note}"
            )
        return "PASS", (
            f"{name}: oracle={totals.oracle} native={totals.native} "
            f"matched={totals.matched} mismatched={totals.mismatched}{exit_note}"
        )

    raise SystemExit(f"{name}: unsupported mode {mode!r}")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, help="installation root (read-only)")
    parser.add_argument(
        "--native-dir",
        type=Path,
        default=REPO_ROOT / "native" / "build",
        help="directory containing the native tools",
    )
    parser.add_argument(
        "--only",
        action="append",
        default=[],
        help="run checks whose name matches this prefix (repeatable)",
    )
    parser.add_argument("--list", action="store_true", help="list manifest checks and exit")
    parser.add_argument("--skip-slow", action="store_true", help="skip checks marked slow")
    parser.add_argument("--saves", type=Path, help="save file for the savegame check")
    parser.add_argument("--documents", type=Path, help="Documents root for saves_discovery")
    parser.add_argument("--max-detail", type=int, default=10)
    parser.add_argument("--timeout", type=float, help="override per-check timeout in seconds")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args(argv)

    manifest = load_manifest()
    checks = selected_checks(manifest["checks"], args.only)  # type: ignore[arg-type]
    if args.list:
        for check in checks:
            print(
                f"{check['name']}\t{check['mode']}\t{check['native']}\t"
                f"{check['oracle']}\t{check['sample']}"
            )
        return 0

    root = args.root.expanduser().resolve() if args.root is not None else None
    native_dir = args.native_dir.expanduser().resolve()
    if any(needs_root(check) for check in checks) and root is None:
        parser.error("--root is required for selected checks")
    if root is not None and not root.is_dir():
        parser.error(f"installation root is not a directory: {root}")

    passed = failed = skipped = 0
    results: list[tuple[str, str, str]] = []
    for check in checks:
        name = str(check["name"])
        requirements = check.get("requires", [])
        missing_input = None
        if isinstance(requirements, list):
            if "saves" in requirements and args.saves is None:
                missing_input = "--saves"
            if "documents" in requirements and args.documents is None:
                missing_input = "--documents"
        if missing_input is not None:
            print(f"SKIP\t{name}\tneeds {missing_input}", file=sys.stderr)
            results.append((name, "SKIP", f"needs {missing_input}"))
            skipped += 1
            continue
        if check.get("slow") and args.skip_slow:
            print(f"SKIP\t{name}\tslow check", file=sys.stderr)
            results.append((name, "SKIP", "slow"))
            skipped += 1
            continue
        status, detail = run_check(
            check,
            root=root,
            native_dir=native_dir,
            saves=args.saves.expanduser().resolve() if args.saves is not None else None,
            documents=(
                args.documents.expanduser().resolve() if args.documents is not None else None
            ),
            timeout=args.timeout,
            max_detail=args.max_detail,
            verbose=args.verbose,
        )
        results.append((name, status, detail))
        if status == "PASS":
            passed += 1
            print(f"PASS\t{name}\t{detail}")
        else:
            failed += 1
            print(f"FAIL\t{name}\t{detail}")

    print(
        f"PARITY\tchecks={len(checks)} passed={passed} failed={failed} skipped={skipped}"
    )
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
