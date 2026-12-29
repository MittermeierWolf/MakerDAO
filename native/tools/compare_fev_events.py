#!/usr/bin/env python3
"""Emit the decoded ``.fev`` event -> wave lines matching ``dao-fev-scan --events``.

Validation harness, not runtime. Reuses the paired fev_scan implementation with
the event-table columns enabled. Usage:

    PYTHONPATH=src .venv/bin/python native/tools/compare_fev_events.py <root> \
        [--limit N]
"""

from __future__ import annotations

import sys

from compare_fev_scan import main as scan_main


def main() -> int:
    return scan_main([*sys.argv[1:], "--events"])


if __name__ == "__main__":
    raise SystemExit(main())
