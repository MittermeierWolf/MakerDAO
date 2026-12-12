"""Read FMOD event files (``.fev``) shipped with the game's audio.

A ``.fev`` says which wave banks (``.fsb``) a module uses and groups the events the
engine can trigger. The files are loose on disk, so they are reached through
:mod:`dao_port.loose_files`, not the container index.

**Verified scope.** This reader decodes the header, the wave-bank table and the
category tree. Those parts are byte-exact and every bank name resolves to a real
``.fsb`` (sweep numbers in ``docs/native/phase-40-audio-fsb.md``).

**Not decoded.** The event section after the category tree does *not* follow the
FEV1 layout of xoreos ``src/sound/fmodeventfile.cpp``: parsing it that way runs past
the end of every file by 2–6 bytes and the first divergence is an event whose mode
word reads as zero. The tail plainly holds wave-name ↔ event-name pairs
(``416700_m.wav`` ↔ ``kcc000_dog`` in ``kcc000_dog.fev``), so the mapping is
recoverable — it needs its own derivation instead of an inherited layout.
``unparsed_bytes`` records how much of each file is left after the category tree.

Layout, verified part (little-endian except where noted)::

    'FEV1'                  tag, big-endian literal
    12 bytes                unknown
    string  bankName        u32 length + ASCII, NUL padded inside the length
    u32     numWaveBanks
    per bank: u32 maxStreams, u32 streamingType, string name
    category tree:          string name, f32 volume, f32 pitch, 8 bytes unknown,
                            u32 numSubCategories, then the sub-categories
"""

from __future__ import annotations

import argparse
import logging
import struct
from dataclasses import dataclass

FEV_MAGIC = b"FEV1"
FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3

logger = logging.getLogger(__name__)


class FevError(ValueError):
    """Raised when an event file cannot be read safely."""


@dataclass(frozen=True)
class FevWaveBank:
    name: str
    max_streams: int
    streaming_type: int


@dataclass(frozen=True)
class FevCategory:
    name: str
    volume: float
    pitch: float
    children: tuple["FevCategory", ...] = ()


@dataclass(frozen=True)
class FevFile:
    bank_name: str
    wave_banks: tuple[FevWaveBank, ...]
    categories: tuple[FevCategory, ...]
    unparsed_bytes: int = 0

    @property
    def wave_bank_names(self) -> list[str]:
        return [bank.name for bank in self.wave_banks]

    def all_categories(self) -> list[FevCategory]:
        found: list[FevCategory] = []

        def visit(category: FevCategory) -> None:
            found.append(category)
            for child in category.children:
                visit(child)

        for category in self.categories:
            visit(category)
        return found


class _Reader:
    def __init__(self, data: bytes | bytearray | memoryview) -> None:
        self.view = memoryview(data)
        self.cursor = 0

    def need(self, count: int) -> None:
        if self.cursor + count > len(self.view):
            raise FevError(
                f"truncated at {self.cursor}: need {count} bytes, have {len(self.view) - self.cursor}"
            )

    def skip(self, count: int) -> None:
        self.need(count)
        self.cursor += count

    def u32(self) -> int:
        self.need(4)
        value = struct.unpack_from("<I", self.view, self.cursor)[0]
        self.cursor += 4
        return value

    def f32(self) -> float:
        self.need(4)
        value = struct.unpack_from("<f", self.view, self.cursor)[0]
        self.cursor += 4
        return value

    def string(self) -> str:
        length = self.u32()
        if length > 4096:
            raise FevError(f"implausible string length {length} at {self.cursor - 4}")
        self.need(length)
        raw = bytes(self.view[self.cursor : self.cursor + length])
        self.cursor += length
        return raw.split(b"\x00", 1)[0].decode("ascii", "replace")


def _read_category(reader: _Reader) -> FevCategory:
    name = reader.string()
    volume = reader.f32()
    pitch = reader.f32()
    reader.skip(8)
    children = tuple(_read_category(reader) for _ in range(reader.u32()))
    return FevCategory(name=name, volume=volume, pitch=pitch, children=children)


def read_fev_bytes(data: bytes | bytearray | memoryview) -> FevFile:
    """Decode the verified part of a ``.fev`` payload."""
    reader = _Reader(data)
    if len(data) < 20:
        raise FevError(f"short FEV header: {len(data)} bytes")
    if bytes(reader.view[:4]) != FEV_MAGIC:
        raise FevError(f"not a FEV1 file: {bytes(reader.view[:4])!r}")
    reader.cursor = 4
    reader.skip(12)
    bank_name = reader.string()

    wave_banks: list[FevWaveBank] = []
    for _ in range(reader.u32()):
        max_streams = reader.u32()
        streaming_type = reader.u32()
        wave_banks.append(
            FevWaveBank(name=reader.string(), max_streams=max_streams, streaming_type=streaming_type)
        )

    root = _read_category(reader)
    return FevFile(
        bank_name=bank_name,
        wave_banks=tuple(wave_banks),
        categories=(root,),
        unparsed_bytes=len(reader.view) - reader.cursor,
    )


def canonical_bytes(fev: FevFile) -> bytes:
    """Projection used for the cross-implementation digest (verified fields only)."""
    parts: list[bytes] = []

    def add_string(text: str) -> None:
        encoded = text.encode("ascii", "replace")
        parts.append(struct.pack("<H", len(encoded)))
        parts.append(encoded)

    add_string(fev.bank_name)
    parts.append(struct.pack("<I", len(fev.wave_banks)))
    for bank in fev.wave_banks:
        add_string(bank.name)
        parts.append(struct.pack("<II", bank.max_streams, bank.streaming_type))

    def add_category(category: FevCategory) -> None:
        add_string(category.name)
        parts.append(struct.pack("<ffH", category.volume, category.pitch, len(category.children)))
        for child in category.children:
            add_category(child)

    for category in fev.categories:
        add_category(category)
    return b"".join(parts)


def fnv1a64(data: bytes) -> int:
    digest = FNV_OFFSET
    for byte in data:
        digest = ((digest ^ byte) * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
    return digest


def fev_digest(fev: FevFile) -> str:
    return f"{fnv1a64(canonical_bytes(fev)):016x}"


def main(argv: list[str] | None = None) -> int:
    from .resource_manager import ResourceManager

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", help="installation root (opened read-only)")
    parser.add_argument("--limit", type=int, default=0, help="stop after N files")
    args = parser.parse_args(argv)

    manager = ResourceManager(args.root, use_cache=False)
    names = manager.list_loose_extension("fev")
    if args.limit:
        names = names[: args.limit]

    banks_on_disk = {
        path.rsplit("/", 1)[-1].lower() for path in manager.list_loose_extension("fsb")
    }

    files = 0
    categories = 0
    resolved = 0
    unresolved: list[str] = []
    failures: list[str] = []
    total = FNV_OFFSET

    for name in names:
        try:
            fev = read_fev_bytes(manager.read_loose(name))
        except (FevError, OSError) as error:
            failures.append(f"{name}: {error}")
            continue
        files += 1
        categories += len(fev.all_categories())
        for bank in fev.wave_banks:
            if f"{bank.name.lower()}.fsb" in banks_on_disk:
                resolved += 1
            else:
                unresolved.append(f"{name}: {bank.name}")
        for byte in canonical_bytes(fev):
            total = ((total ^ byte) * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF

    print(
        f"files {files} categories {categories} wavebanks resolved {resolved} "
        f"unresolved {len(unresolved)} failed {len(failures)}"
    )
    print(f"digest {total:016x}")
    for item in (failures + unresolved)[:10]:
        print("  !", item)
    return 0 if not failures else 1


if __name__ == "__main__":  # pragma: no cover - CLI entry point
    raise SystemExit(main())
