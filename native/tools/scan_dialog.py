"""Sweep every ``.dlg`` in an install through the Python oracle.

Reports aggregate counts and checks structural invariants (name matches file
stem, all roots/links index a real line).  When the native reader lands this
becomes the Python side of ``compare_dialog.py``.
"""

from __future__ import annotations

import argparse
import hashlib
from pathlib import Path

from dao_port.dialog import canonical, digest, read_dlg_bytes
from dao_port.resource_manager import ResourceManager


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument("--limit", type=int, default=0)
    args = parser.parse_args()

    manager = ResourceManager(args.root, use_cache=True)
    names = list(manager.list_extension(".dlg"))
    if args.limit:
        names = names[: args.limit]

    files = 0
    errors = 0
    total_lines = 0
    staged_files = 0
    staged_lines = 0
    imap_lines = 0
    root_errors = 0
    link_errors = 0
    name_mismatch = 0
    skipped_v22 = 0
    aggregate = hashlib.sha256()

    for name in names:
        resolution = manager.resolve(name)
        if not resolution.winner:
            continue
        if resolution.winner.version == "V2.2":
            skipped_v22 += 1
            continue
        try:
            dialog = read_dlg_bytes(manager.read_resolution(resolution))
        except Exception as error:  # noqa: BLE001 - report and continue
            errors += 1
            print(f"error {name}: {error}")
            continue
        files += 1
        total_lines += len(dialog.lines)
        stem = Path(name).stem.lower()
        if dialog.name.lower() != stem:
            name_mismatch += 1
        count = len(dialog.lines)
        for root in dialog.roots:
            if not 0 <= root < count:
                root_errors += 1
        staged_here = False
        for line in dialog.lines:
            if line.has_stage:
                staged_lines += 1
                staged_here = True
            if line.imap_count:
                imap_lines += 1
            for link in line.links:
                if not 0 <= link < count:
                    link_errors += 1
        if staged_here:
            staged_files += 1
        aggregate.update(digest(dialog).to_bytes(8, "big"))
        aggregate.update(b"\n")

    print(f"files {files}  errors {errors}  skipped_v22 {skipped_v22}  lines {total_lines}")
    print(
        f"staged_files {staged_files}  staged_lines {staged_lines}  "
        f"imap_lines {imap_lines}"
    )
    print(
        f"name_mismatch {name_mismatch}  root_out_of_range {root_errors}  "
        f"link_out_of_range {link_errors}"
    )
    print(f"aggregate_sha256 {aggregate.hexdigest()}")
    return 1 if (errors or root_errors or link_errors) else 0


if __name__ == "__main__":
    raise SystemExit(main())
