"""Safe inventory of Dragon Age Origins resource container headers.

This tool reads only bounded headers. It does not extract, decode, execute, or
copy resource payloads.
"""

from __future__ import annotations

import argparse
import json
import struct
from dataclasses import asdict, dataclass
from pathlib import Path


KNOWN_SUFFIXES = {".erf", ".rim"}
HEADER_SIZE = 32


@dataclass(frozen=True)
class ResourceHeader:
    path: str
    bytes: int
    suffix: str
    signature: str | None
    version: str | None
    signature_bytes: str
    header_words_le: tuple[int, ...]
    recognized: bool
    note: str


def inspect_header(path: Path, root: Path | None = None) -> ResourceHeader:
    data = path.read_bytes()[:HEADER_SIZE]
    signature = None
    version = None
    if data.startswith(b"ERF V2.") and len(data) >= 8:
        signature = data[:8].decode("ascii")
        version = signature[4:]
    if len(data) >= 16:
        if signature is None:
            try:
                signature = data[:16].decode("utf-16le").rstrip("\x00")
            except UnicodeDecodeError:
                signature = None
    words = tuple(struct.unpack("<I", data[offset : offset + 4])[0] for offset in range(16, len(data) - 3, 4))
    relative = str(path.relative_to(root)) if root else str(path)
    recognized = version is not None or (signature is not None and signature.startswith("ERF V2."))
    if version is None and recognized:
        version = signature.removeprefix("ERF ")
    return ResourceHeader(
        path=relative,
        bytes=path.stat().st_size,
        suffix=path.suffix.lower(),
        signature=signature,
        version=version,
        signature_bytes=data[:16].hex(" "),
        header_words_le=words,
        recognized=recognized,
        note="ERF V2.x header observed; field semantics remain under investigation."
        if recognized
        else "Unknown header; payload was not inspected.",
    )


def inventory(root: str | Path) -> list[ResourceHeader]:
    root_path = Path(root).expanduser().resolve()
    results: list[ResourceHeader] = []
    if not root_path.is_dir():
        return results
    for path in sorted(root_path.rglob("*")):
        if path.is_file() and (path.suffix.lower() in KNOWN_SUFFIXES or path.name.lower().endswith(".gpu.rim")):
            results.append(inspect_header(path, root_path))
    return results


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Inventory ERF/RIM resource headers")
    parser.add_argument("root", type=Path, help="installation root")
    parser.add_argument("--pretty", action="store_true", help="pretty-print JSON")
    args = parser.parse_args(argv)
    rows = inventory(args.root)
    payload = {
        "root": str(args.root.expanduser().resolve()),
        "counts": {
            "files": len(rows),
            "recognized_erf_v2": sum(row.recognized for row in rows),
            "unknown_headers": sum(not row.recognized for row in rows),
        },
        "resources": [asdict(row) for row in rows],
    }
    print(json.dumps(payload, ensure_ascii=False, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
