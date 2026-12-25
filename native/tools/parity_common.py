#!/usr/bin/env python3
"""Shared accounting for Python/native parity comparison harnesses.

Every harness reports a single ``TOTAL`` line with the row counts on both
sides, the number of matched/mismatched rows, and the count of rows present on
only one side.  A harness fails when the totals differ even if every row that
was compared has the same digest.
"""

from __future__ import annotations

import sys
from collections import Counter
from collections.abc import Callable, Iterable, Mapping
from dataclasses import dataclass
from typing import Any, TextIO

TOTAL_PREFIX = "TOTAL\t"
DETAIL_LIMIT = 400


def clip(text: str, limit: int = DETAIL_LIMIT) -> str:
    if len(text) <= limit:
        return text
    return text[:limit] + f"... ({len(text) - limit} chars truncated)"


@dataclass
class Totals:
    oracle: int = 0
    native: int = 0
    matched: int = 0
    mismatched: int = 0
    only_oracle: int = 0
    only_native: int = 0
    oracle_errors: int = 0
    native_errors: int = 0

    def ok(self) -> bool:
        return (
            self.oracle == self.native
            and self.mismatched == 0
            and self.only_oracle == 0
            and self.only_native == 0
            and self.oracle_errors == 0
            and self.native_errors == 0
        )

    def format(self, name: str) -> str:
        return (
            f"{TOTAL_PREFIX}{name}\toracle={self.oracle}\tnative={self.native}"
            f"\tmatched={self.matched}\tmismatched={self.mismatched}"
            f"\tonly_oracle={self.only_oracle}\tonly_native={self.only_native}"
            f"\toracle_errors={self.oracle_errors}\tnative_errors={self.native_errors}"
        )

    def report(self, name: str, stream: TextIO = sys.stderr) -> int:
        print(self.format(name), file=stream)
        return 0 if self.ok() else 1


def compare_keyed(
    name: str,
    oracle: Mapping[Any, Any],
    native: Mapping[Any, Any],
    *,
    equal: Callable[[Any, Any], bool] | None = None,
    format_value: Callable[[Any], str] = repr,
    format_key: Callable[[Any], str] = lambda key: repr(key),
    max_detail: int = 10,
    detail_stream: TextIO = sys.stderr,
    oracle_errors: int = 0,
    native_errors: int = 0,
) -> Totals:
    """Compare two keyed result sets and print a standard TOTAL summary."""

    equals = equal or (lambda left, right: left == right)
    oracle_keys = set(oracle)
    native_keys = set(native)
    shared = sorted(oracle_keys & native_keys, key=format_key)
    only_oracle = sorted(oracle_keys - native_keys, key=format_key)
    only_native = sorted(native_keys - oracle_keys, key=format_key)

    mismatched_keys: list[Any] = []
    for key in shared:
        if not equals(oracle[key], native[key]):
            mismatched_keys.append(key)

    for key in only_oracle[:max_detail]:
        print(clip(f"MISSING\t{format_key(key)}\toracle={format_value(oracle[key])}"),
              file=detail_stream)
    for key in only_native[:max_detail]:
        print(clip(f"EXTRA\t{format_key(key)}\tnative={format_value(native[key])}"),
              file=detail_stream)
    for key in mismatched_keys[:max_detail]:
        print(
            clip(
                f"DIFF\t{format_key(key)}\toracle={format_value(oracle[key])}"
                f"\tnative={format_value(native[key])}"
            ),
            file=detail_stream,
        )

    totals = Totals(
        oracle=len(oracle),
        native=len(native),
        matched=len(shared) - len(mismatched_keys),
        mismatched=len(mismatched_keys),
        only_oracle=len(only_oracle),
        only_native=len(only_native),
        oracle_errors=oracle_errors,
        native_errors=native_errors,
    )
    print(totals.format(name), file=sys.stderr)
    return totals


def compare_sequences(
    name: str,
    oracle_lines: Iterable[str],
    native_lines: Iterable[str],
    *,
    max_detail: int = 10,
    detail_stream: TextIO = sys.stderr,
) -> Totals:
    """Compare ordered line streams and count equal, missing, extra and shifted rows."""

    oracle_list = list(oracle_lines)
    native_list = list(native_lines)
    oracle_counter = Counter(oracle_list)
    native_counter = Counter(native_list)
    only_oracle = list((oracle_counter - native_counter).elements())
    only_native = list((native_counter - oracle_counter).elements())
    matched = sum((oracle_counter & native_counter).values())
    positional = sum(
        1 for left, right in zip(oracle_list, native_list) if left != right
    ) + abs(len(oracle_list) - len(native_list))
    mismatched = positional if oracle_list != native_list else 0

    for line in only_oracle[:max_detail]:
        print(clip(f"MISSING\t{line}"), file=detail_stream)
    for line in only_native[:max_detail]:
        print(clip(f"EXTRA\t{line}"), file=detail_stream)
    if oracle_list != native_list and not only_oracle and not only_native:
        emitted = 0
        for index, (left, right) in enumerate(zip(oracle_list, native_list)):
            if left != right:
                print(clip(f"ORDER\tline {index + 1}\toracle={left}"),
                      file=detail_stream)
                print(clip(f"ORDER\tline {index + 1}\tnative={right}"),
                      file=detail_stream)
                emitted += 1
                if emitted >= max_detail:
                    break

    totals = Totals(
        oracle=len(oracle_list),
        native=len(native_list),
        matched=matched,
        mismatched=mismatched,
        only_oracle=len(only_oracle),
        only_native=len(only_native),
    )
    print(totals.format(name), file=sys.stderr)
    return totals


def parse_total(line: str) -> dict[str, object]:
    """Parse a harness TOTAL line (used by the parity runner)."""

    fields = line.rstrip("\n").split("\t")
    if not fields or fields[0] != "TOTAL" or len(fields) < 2:
        raise ValueError(f"not a TOTAL line: {line!r}")
    result: dict[str, object] = {"name": fields[1]}
    for field in fields[2:]:
        key, separator, value = field.partition("=")
        if not separator:
            raise ValueError(f"malformed TOTAL field: {field!r}")
        try:
            result[key] = int(value)
        except ValueError:
            result[key] = value
    return result


def add_oracle_rows(totals: Totals, rows: int) -> None:
    totals.oracle = rows


def add_native_rows(totals: Totals, rows: int) -> None:
    totals.native = rows


def print_summary(name: str, totals: Totals, stream: TextIO = sys.stderr) -> int:
    return totals.report(name, stream=stream)
