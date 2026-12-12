"""Read FMOD sample banks (``.fsb``) shipped loose in the installation.

Dragon Age stores voice and sound effects as FMOD sample banks next to the module,
not inside an ERF (``modules/single player/audio/**``, ``packages/core/audio/**``,
``Addins/*/module/audio/**``), so they are reachable only through the loose-file
index. This module decodes the FSB4 header and per-sample table; it never decodes
or writes audio payloads.

Format facts were taken from xoreos ``src/sound/fmodsamplebank.cpp`` (GPLv3,
commit 6774724) and reimplemented here for the oracle; see ``THIRD_PARTY.md``.

Layout (all offsets from the start of the payload)::

    'FSB4'                      tag, big-endian literal
    u32 le  sampleCount
    u32 le  sampleInfoSize      size of the per-sample table
    u32 le  sampleDataSize
    u32 le  version
    u32 le  headerFlags         bit 1 = "simple info" (later samples repeat the first)
    24 bytes unknown
    --- offset 0x30 ---
    per-sample records, then the audio data

A full record is 80 bytes: ``u16 infoSize``, a 30-byte ASCII name, ``u32 length``,
``u32 size``, ``u32 loopStart``, ``u32 loopEnd``, ``u32 flags``, ``i32 frequency``,
``u16 volume``, ``i16 pan``, ``u16 priority``, ``u16 channels``, ``f32 minDistance``,
``f32 maxDistance``, ``i32 varianceFrequency``, ``u16 varianceVolume``,
``i16 variancePan``; anything past 80 bytes is skipped.
"""

from __future__ import annotations

import argparse
import logging
import struct
from dataclasses import dataclass

FSB_TAG = b"FSB4"
HEADER_SIZE = 48
SAMPLE_RECORD_SIZE = 80
HEADER_FLAG_SIMPLE_INFO = 0x0000_0002
SAMPLE_FLAG_MP3 = 0x0000_0200
SAMPLE_FLAG_IMA_ADPCM = 0x0040_0000

#: FNV-1a 64 offset basis and prime, matching the project's digests.
FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
_FNV_OFFSET = FNV_OFFSET
_FNV_PRIME = FNV_PRIME

logger = logging.getLogger(__name__)


class FsbError(ValueError):
    """Raised when a sample bank cannot be read safely."""


@dataclass(frozen=True)
class FsbSample:
    name: str
    length: int
    size: int
    flags: int
    frequency: int
    channels: int
    offset: int
    loop_start: int = 0
    loop_end: int = 0
    volume: int = 0
    pan: int = 0
    priority: int = 0
    min_distance: float = 0.0
    max_distance: float = 0.0
    variance_frequency: int = 0
    variance_volume: int = 0
    variance_pan: int = 0

    @property
    def codec(self) -> str:
        """Name the sample codec from the sample flags."""
        if self.flags & SAMPLE_FLAG_MP3:
            return "mp3"
        if self.flags & SAMPLE_FLAG_IMA_ADPCM:
            return "ima_adpcm"
        return f"unknown_0x{self.flags & 0xFFFFFFFF:08x}"


@dataclass(frozen=True)
class FsbBank:
    sample_count: int
    version: int
    flags: int
    samples: tuple[FsbSample, ...]

    @property
    def total_bytes(self) -> int:
        return sum(sample.size for sample in self.samples)


def read_fsb_bytes(data: bytes | bytearray | memoryview) -> FsbBank:
    """Decode an FSB4 payload. Raises :class:`FsbError` on anything unexpected."""
    view = memoryview(data)
    if len(view) < HEADER_SIZE:
        raise FsbError(f"short FSB header: {len(view)} bytes")
    if bytes(view[:4]) != FSB_TAG:
        raise FsbError(f"not an FSB4 bank: {bytes(view[:4])!r}")

    sample_count, info_size, data_size = struct.unpack_from("<III", view, 4)
    version, flags = struct.unpack_from("<II", view, 16)

    table_end = HEADER_SIZE + info_size
    if table_end > len(view):
        raise FsbError(
            f"sample table runs past the payload: {table_end} > {len(view)}"
        )
    declared_data = HEADER_SIZE + info_size + data_size
    if declared_data > len(view):
        logger.debug(
            "sample data size %d exceeds payload: %d > %d", data_size, declared_data, len(view)
        )

    simple_info = bool(flags & HEADER_FLAG_SIMPLE_INFO)
    samples: list[FsbSample] = []
    cursor = HEADER_SIZE
    data_offset = table_end

    for index in range(sample_count):
        if simple_info and index > 0 and samples:
            if cursor + 8 > len(view):
                raise FsbError(f"truncated simple sample record at {cursor}")
            length, size = struct.unpack_from("<II", view, cursor)
            cursor += 8
            previous = samples[-1]
            sample = FsbSample(
                name="",
                length=length,
                size=size,
                flags=previous.flags,
                frequency=previous.frequency,
                channels=previous.channels,
                offset=data_offset,
                loop_start=previous.loop_start,
                loop_end=previous.loop_end,
                volume=previous.volume,
                pan=previous.pan,
                priority=previous.priority,
                min_distance=previous.min_distance,
                max_distance=previous.max_distance,
                variance_frequency=previous.variance_frequency,
                variance_volume=previous.variance_volume,
                variance_pan=previous.variance_pan,
            )
        else:
            if cursor + 2 > len(view):
                raise FsbError(f"truncated sample record at {cursor}")
            record_start = cursor
            record_size = struct.unpack_from("<H", view, cursor)[0]
            if record_size < SAMPLE_RECORD_SIZE:
                raise FsbError(
                    f"sample {index} declares a {record_size}-byte record, minimum is "
                    f"{SAMPLE_RECORD_SIZE}"
                )
            if record_start + record_size > len(view):
                raise FsbError(f"sample {index} record runs past the payload")
            base = cursor + 2
            raw_name = bytes(view[base : base + 30]).split(b"\x00", 1)[0]
            name = raw_name.decode("ascii", "replace")
            (
                length,
                size,
                loop_start,
                loop_end,
                sample_flags,
            ) = struct.unpack_from("<IIIII", view, base + 30)
            frequency = struct.unpack_from("<i", view, base + 50)[0]
            volume, pan, priority, channels = struct.unpack_from("<HhHH", view, base + 54)
            min_distance, max_distance = struct.unpack_from("<ff", view, base + 62)
            variance_frequency = struct.unpack_from("<i", view, base + 70)[0]
            variance_volume, variance_pan = struct.unpack_from("<Hh", view, base + 74)
            sample = FsbSample(
                name=name,
                length=length,
                size=size,
                flags=sample_flags,
                frequency=frequency,
                channels=channels,
                offset=data_offset,
                loop_start=loop_start,
                loop_end=loop_end,
                volume=volume,
                pan=pan,
                priority=priority,
                min_distance=min_distance,
                max_distance=max_distance,
                variance_frequency=variance_frequency,
                variance_volume=variance_volume,
                variance_pan=variance_pan,
            )
            # ``record_size`` covers the whole record, the 2-byte length included.
            cursor = record_start + record_size
        samples.append(sample)
        data_offset += sample.size

    return FsbBank(
        sample_count=sample_count,
        version=version,
        flags=flags,
        samples=tuple(samples),
    )


def canonical_bytes(bank: FsbBank) -> bytes:
    """Projection used for the cross-implementation digest."""
    parts: list[bytes] = [
        struct.pack("<III", bank.sample_count, bank.version, bank.flags),
    ]
    for sample in bank.samples:
        name = sample.name.encode("ascii", "replace")
        parts.append(struct.pack("<H", len(name)) + name)
        parts.append(
            struct.pack(
                "<IIIIiHII",
                sample.length,
                sample.size,
                sample.flags,
                sample.offset,
                sample.frequency,
                sample.channels,
                sample.loop_start,
                sample.loop_end,
            )
        )
    return b"".join(parts)


def fnv1a64(data: bytes) -> int:
    digest = _FNV_OFFSET
    for byte in data:
        digest = ((digest ^ byte) * _FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
    return digest


def bank_digest(bank: FsbBank) -> str:
    return f"{fnv1a64(canonical_bytes(bank)):016x}"


def main(argv: list[str] | None = None) -> int:
    from .resource_manager import ResourceManager

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", help="installation root (opened read-only)")
    parser.add_argument("--limit", type=int, default=0, help="stop after N banks")
    args = parser.parse_args(argv)

    manager = ResourceManager(args.root, use_cache=False)
    names = manager.list_loose_extension("fsb")
    if args.limit:
        names = names[: args.limit]

    banks = 0
    samples = 0
    codecs: dict[str, int] = {}
    failures: list[str] = []
    total_digest = _FNV_OFFSET

    for name in names:
        try:
            data = manager.read_loose(name)
            bank = read_fsb_bytes(data)
        except (FsbError, OSError, FileNotFoundError) as error:
            failures.append(f"{name}: {error}")
            continue
        banks += 1
        samples += bank.sample_count
        for sample in bank.samples:
            codecs[sample.codec] = codecs.get(sample.codec, 0) + 1
        for byte in canonical_bytes(bank):
            total_digest = ((total_digest ^ byte) * _FNV_PRIME) & 0xFFFFFFFFFFFFFFFF

    print(f"banks {banks} samples {samples} failed {len(failures)}")
    print("codecs", dict(sorted(codecs.items(), key=lambda item: -item[1])))
    print(f"digest {total_digest:016x}")
    for failure in failures[:10]:
        print("  !", failure)
    return 0 if not failures else 1


if __name__ == "__main__":  # pragma: no cover - CLI entry point
    raise SystemExit(main())
