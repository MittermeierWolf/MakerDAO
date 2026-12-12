"""Index files that ship loose on disk instead of inside a container.

Most of Dragon Age's content lives inside ERF/RIM archives, which
:class:`dao_port.resource_manager.ResourceManager` already indexes. Media does not:
every ``.fsb``, ``.bik`` and ``.fev`` is a plain file under ``modules/``,
``packages/`` or ``Addins/``, so a container-only index reports zero of them
(measured: 2,449 ``.fsb`` on disk, 0 in the container index).

The index is built lazily, once, by walking the installation read-only. Lookups are
case-insensitive per path component, matching how the engine resolves names.
"""

from __future__ import annotations

import logging
import os
from dataclasses import dataclass
from pathlib import Path

logger = logging.getLogger(__name__)


@dataclass(frozen=True)
class LooseFile:
    relative: str
    size: int


class LooseFileIndex:
    """Read-only index of the installation's loose files."""

    def __init__(self, root: str | os.PathLike[str], *, extensions: set[str] | None = None):
        self.root = Path(root)
        if not self.root.is_dir():
            raise FileNotFoundError(f"install root not found: {str(self.root)!r}")
        self._extensions = {ext.lower().lstrip(".") for ext in extensions} if extensions else None
        self._by_relative: dict[str, LooseFile] = {}
        self._by_basename: dict[str, list[LooseFile]] = {}
        self._scan()

    def _scan(self) -> None:
        for directory, _dirnames, filenames in os.walk(self.root):
            for filename in filenames:
                if self._extensions is not None:
                    suffix = filename.rsplit(".", 1)[-1].lower() if "." in filename else ""
                    if suffix not in self._extensions:
                        continue
                absolute = Path(directory) / filename
                try:
                    size = absolute.stat().st_size
                except OSError:  # unreadable entry: keep the name, drop the size
                    size = 0
                relative = str(absolute.relative_to(self.root)).replace(os.sep, "/")
                entry = LooseFile(relative=relative, size=size)
                self._by_relative[relative.lower()] = entry
                self._by_basename.setdefault(filename.lower(), []).append(entry)
        logger.debug(
            "loose index: %d files under %s", len(self._by_relative), self.root
        )

    @property
    def file_count(self) -> int:
        return len(self._by_relative)

    def find(self, name: str) -> LooseFile | None:
        """Resolve ``name`` case-insensitively.

        A path is matched component-wise first; a bare file name falls back to the
        basename index, choosing the shortest path and logging when several files
        share it (the engine's own layering decides which one wins, and this index
        does not model that).
        """
        key = name.replace(os.sep, "/").strip("/").lower()
        direct = self._by_relative.get(key)
        if direct is not None:
            return direct

        basename = key.rsplit("/", 1)[-1]
        candidates = self._by_basename.get(basename, [])
        if not candidates:
            return None
        if len(candidates) > 1:
            ordered = sorted(candidates, key=lambda entry: (len(entry.relative), entry.relative))
            logger.debug(
                "loose name %r is ambiguous (%d candidates), using %s",
                name,
                len(candidates),
                ordered[0].relative,
            )
            return ordered[0]
        return candidates[0]

    def read(self, name: str) -> bytes:
        entry = self.find(name)
        if entry is None:
            raise FileNotFoundError(f"loose file not found: {name}")
        return (self.root / entry.relative).read_bytes()

    def names(self, extension: str) -> list[str]:
        suffix = "." + extension.lower().lstrip(".")
        return sorted(
            entry.relative
            for entry in self._by_relative.values()
            if entry.relative.lower().endswith(suffix)
        )


def main(argv: list[str] | None = None) -> int:
    import argparse

    parser = argparse.ArgumentParser(description="Index loose files in the installation")
    parser.add_argument("root")
    parser.add_argument("--extension", action="append", default=None)
    args = parser.parse_args(argv)

    index = LooseFileIndex(args.root, extensions=set(args.extension) if args.extension else None)
    print(f"files {index.file_count}")
    if args.extension:
        for extension in args.extension:
            print(f"  .{extension.lstrip('.')} {len(index.names(extension))}")
    return 0


if __name__ == "__main__":  # pragma: no cover - CLI entry point
    raise SystemExit(main())
