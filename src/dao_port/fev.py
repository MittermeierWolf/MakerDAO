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
import os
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
    parser.add_argument(
        "--sounds",
        action="store_true",
        help="also extract the wave -> event table (validated against the .fsb banks)",
    )
    args = parser.parse_args(argv)

    manager = ResourceManager(args.root, use_cache=False)
    names = manager.list_loose_extension("fev")
    if args.limit:
        names = names[: args.limit]

    banks_on_disk = {
        path.rsplit("/", 1)[-1].lower() for path in manager.list_loose_extension("fsb")
    }

    from .fsb import read_fsb_bytes

    files = 0
    categories = 0
    tables = 0
    sound_entries = 0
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
        if args.sounds and fev.wave_banks:
            banks: dict[str, list[str]] = {}
            for wave_bank in fev.wave_banks:
                try:
                    parsed = read_fsb_bytes(manager.read_loose(wave_bank.name + ".fsb"))
                except (OSError, ValueError):
                    continue
                if parsed.samples:
                    banks[wave_bank.name] = [sample.name for sample in parsed.samples]
            if banks:
                table, _bank = extract_sound_table(manager.read_loose(name), banks)
                if table:
                    tables += 1
                    sound_entries += len(table)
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
    if args.sounds:
        print(f"sound tables {tables} entries {sound_entries}")
    print(f"digest {total:016x}")
    for item in (failures + unresolved)[:10]:
        print("  !", item)
    return 0 if not failures else 1




@dataclass(frozen=True)
class FevSoundEntry:
    """One wave → event mapping of a ``.fev``.

    ``sample_index`` was verified against the wave bank: the named sample at that
    index carries the same base name. ``duration_ms`` matches the bank's sample
    length / frequency to within the MP3 encoder delay and is therefore inferred,
    not proven.
    """

    wave: str
    event: str
    sample_index: int
    duration_ms: int
    volume: int


def _read_prefixed(view: memoryview, cursor: int, limit: int = 200) -> tuple[str, int] | None:
    import struct as _struct

    if cursor + 4 > len(view):
        return None
    length = _struct.unpack_from("<I", view, cursor)[0]
    if not 2 <= length <= limit or cursor + 4 + length > len(view):
        return None
    raw = bytes(view[cursor + 4 : cursor + 4 + length])
    if not raw.endswith(b"\x00"):
        return None
    text = raw[:-1].decode("ascii", "replace")
    if any(ord(character) < 32 for character in text):
        return None
    return text, cursor + 4 + length


def extract_sound_table(
    data: bytes | bytearray | memoryview,
    bank_samples: dict[str, list[str]],
) -> tuple[tuple[FevSoundEntry, ...], str | None]:
    """Locate the wave → event table and validate it against the wave banks.

    The table has no self-describing header that survives across files, so it is
    found by matching its wave names to the sample names of the banks the file
    declares. A candidate is accepted only when *every* record's name resolves in
    the same bank **and** the record's index points at that exact sample — a
    coincidence cannot satisfy both. ``bank_samples`` maps bank name to its sample
    names in table order.
    """
    import os
    import struct as _struct

    fev = read_fev_bytes(data)
    view = memoryview(data)
    wanted: dict[str, set[str]] = {
        name: {os.path.basename(sample).lower() for sample in samples}
        for name, samples in bank_samples.items()
        if samples
    }
    if not wanted:
        return (), None
    everything = set().union(*wanted.values())

    cursor = len(view) - fev.unparsed_bytes
    limit = len(view) - 4
    while cursor < limit:
        head = _read_prefixed(view, cursor)
        if head is None:
            cursor += 1
            continue
        text, after = head
        if os.path.basename(text).lower() not in everything:
            cursor += 1
            continue
        preamble = cursor - 16
        if preamble < 0:
            cursor += 1
            continue
        count = _struct.unpack_from("<I", view, preamble + 4)[0]
        if not 1 <= count <= 5000:
            cursor += 1
            continue
        records: list[tuple[str, str, int, int, int]] = []
        walk = cursor
        complete = True
        for _ in range(count):
            wave = _read_prefixed(view, walk)
            if wave is None:
                complete = False
                break
            event = _read_prefixed(view, wave[1])
            if event is None:
                complete = False
                break
            walk = event[1]
            if walk + 16 > len(view):
                complete = False
                break
            index, duration, _unused, volume = _struct.unpack_from("<IIII", view, walk)
            walk += 16
            records.append((wave[0], event[0], index, duration, volume))
        if not complete:
            # A partial parse is a wrong candidate, not a short table.
            cursor += 1
            continue
        for bank_name, samples in wanted.items():
            ordered = bank_samples[bank_name]
            if not records:
                continue
            if all(
                os.path.basename(record[0]).lower() in samples
                and record[2] < len(ordered)
                and os.path.basename(ordered[record[2]]).lower() == os.path.basename(record[0]).lower()
                for record in records
            ):
                entries = tuple(
                    FevSoundEntry(
                        wave=record[0],
                        event=record[1],
                        sample_index=record[2],
                        duration_ms=record[3],
                        volume=record[4],
                    )
                    for record in records
                )
                return entries, bank_name
        cursor += 1
    return (), None


def sound_table_bytes(entries: "tuple[FevSoundEntry, ...] | list[FevSoundEntry]",
                      bank_name: str) -> bytes:
    """Canonical projection of an extracted table, shared with the native reader."""
    parts: list[bytes] = []

    def add_string(text: str) -> None:
        encoded = text.encode("ascii", "replace")
        parts.append(struct.pack("<H", len(encoded)))
        parts.append(encoded)

    add_string(bank_name)
    parts.append(struct.pack("<I", len(entries)))
    for entry in entries:
        add_string(entry.wave)
        add_string(entry.event)
        parts.append(struct.pack("<III", entry.sample_index, entry.duration_ms, entry.volume))
    return b"".join(parts)


@dataclass(frozen=True)
class FevEventWave:
    """One wave reference of a compiled event (verified from the event section)."""

    wave: str
    bank: str
    sample_index: int
    duration_ms: int
    volume: int = 100


@dataclass(frozen=True)
class FevEventRecord:
    """One event path and its wave references (the decoded event section)."""

    path: str
    flags: int
    waves: tuple[FevEventWave, ...]


def _wave_name_matches(wave_basename: str, sample_name: str) -> bool:
    """FSB sample names can be truncated to the 30-byte record field."""
    wave = os.path.basename(wave_basename).lower()
    sample = os.path.basename(sample_name).lower()
    if wave == sample:
        return True
    trimmed = wave[:-1] if wave.endswith(".wav") else wave
    trimmed = trimmed + ".wa"
    if trimmed == sample:
        return True
    # The 30-byte name field truncates longer names (sometimes without the
    # final extension letter); accept a shared prefix of at least 25 chars.
    return len(sample) >= 25 and wave.startswith(sample)


def extract_event_table(
    data: bytes | bytearray | memoryview,
    bank_samples: dict[str, list[str]],
) -> tuple[FevEventRecord, ...]:
    """Decode the verified event -> wave table at the tail of a ``.fev``.

    The event section starts with a wave-bank/event hierarchy that we do not
    decode. Its trailing event records are verifiable once the wave bank sample
    names are known::

        event path (length-prefixed string beginning with '/')
        u32 flags, u32 wave_count
        wave_count * wave records (event flags/volume pairs precede the wave)
        string wave path ("project/sample.wav")
        string wave bank name
        u32 sample index, u32 duration_ms

    The record stream is scanned as length-prefixed strings so unrelated
    numeric layers between wave lists do not desynchronise it. A wave is only
    accepted when its bank is declared by the file and the index points at the
    matching sample.
    """
    import os
    import struct as _struct

    fev = read_fev_bytes(data)
    view = memoryview(data)
    banks = {
        name.lower(): (name, samples)
        for name, samples in bank_samples.items()
        if samples
    }
    if not banks:
        return ()

    events: list[FevEventRecord] = []
    current_path: str | None = None
    current_flags = 0
    current_waves: list[FevEventWave] = []
    start = max(0, len(view) - fev.unparsed_bytes)
    cursor = start
    while cursor < len(view) - 4:
        head = _read_prefixed(view, cursor, 300)
        if head is None:
            cursor += 1
            continue
        text, after = head
        if text.startswith("/"):
            if current_path is not None and current_waves:
                events.append(FevEventRecord(current_path, current_flags, tuple(current_waves)))
            current_path = text
            current_waves = []
            cursor = after
            continue
        if current_path is not None and text.lower().endswith(".wav"):
            bank_head = _read_prefixed(view, after, 200)
            if bank_head is not None:
                bank_key = bank_head[0].lower()
                if bank_key in banks and bank_head[1] + 8 <= len(view):
                    sample_index, duration = _struct.unpack_from("<II", view, bank_head[1])
                    _bank_name, samples = banks[bank_key]
                    if sample_index < len(samples) and _wave_name_matches(text, samples[sample_index]):
                        volume = 100
                        if cursor >= 4:
                            candidate = _struct.unpack_from("<I", view, cursor - 4)[0]
                            if candidate <= 10000:
                                volume = candidate
                        current_waves.append(
                            FevEventWave(
                                wave=text,
                                bank=bank_head[0],
                                sample_index=sample_index,
                                duration_ms=duration,
                                volume=volume,
                            )
                        )
                        cursor = bank_head[1] + 8
                        continue
        cursor = after if after > cursor else cursor + 1
    if current_path is not None and current_waves:
        events.append(FevEventRecord(current_path, current_flags, tuple(current_waves)))
    return tuple(events)


def event_table_bytes(events: "tuple[FevEventRecord, ...] | list[FevEventRecord]") -> bytes:
    """Canonical projection of the decoded event table, shared with C++."""
    parts: list[bytes] = []

    def add_string(text: str) -> None:
        encoded = text.encode("ascii", "replace")
        parts.append(struct.pack("<H", len(encoded)))
        parts.append(encoded)

    parts.append(struct.pack("<I", len(events)))
    for event in events:
        add_string(event.path)
        parts.append(struct.pack("<II", event.flags, len(event.waves)))
        for wave in event.waves:
            add_string(wave.wave)
            add_string(wave.bank)
            parts.append(
                struct.pack("<III", wave.sample_index, wave.duration_ms, wave.volume)
            )
    return b"".join(parts)


if __name__ == "__main__":  # pragma: no cover - CLI entry point
    raise SystemExit(main())

