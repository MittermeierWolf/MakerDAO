"""Decode the IMA ADPCM samples of an FMOD sample bank.

Roughly 17% of the banks' samples use IMA ADPCM (the rest are MP3); the payload is
raw MS-IMA blocks, 36 bytes per channel: a 4-byte block header (signed 16-bit
predictor, 8-bit step index, 8-bit reserved) followed by nibbles, low nibble first.

The per-sample ``length`` field of the bank is the ground truth used here: it equals
``blocks * 64`` samples for a mono block, i.e. only whole blocks are counted, and
the trailing bytes (0–32, always a multiple of 4) are not samples. The decoder
therefore returns exactly ``length`` samples whenever whole blocks are decoded, and
the sweep in ``docs/native/phase-40-audio-fsb.md`` checks that on every ADPCM
sample in the installation.

No audio is written by this module; it only turns block bytes into int16 samples.
"""

from __future__ import annotations

import argparse
import array
import logging
import struct
from dataclasses import dataclass

logger = logging.getLogger(__name__)

#: Standard IMA step table and index adjustment (as in the IMA/DVI specification).
STEP_TABLE = (
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55,
    60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411,
    1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500,
    20350, 22385, 24623, 27086, 29794, 32767,
)
INDEX_TABLE = (-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8)

#: A mono block is 36 bytes: 4 header bytes and 32 nibble bytes (64 samples).
BLOCK_SIZE_PER_CHANNEL = 36
HEADER_SIZE_PER_CHANNEL = 4


class AdpcmError(ValueError):
    """Raised when an ADPCM payload cannot be decoded."""


@dataclass(frozen=True)
class AdpcmBlockStats:
    blocks: int
    samples: int
    trailing_bytes: int


def decode_ima_adpcm(
    payload: bytes | bytearray | memoryview,
    channels: int,
    *,
    block_size: int | None = None,
    max_samples: int | None = None,
) -> array.array:
    """Decode raw MS-IMA blocks into signed 16-bit samples (interleaved).

    Whole blocks only: a partial trailing block is reported by
    :func:`block_stats` and left out, matching the bank's own ``length`` field.
    ``max_samples`` stops early, which is useful for previews.
    """
    if channels < 1 or channels > 8:
        raise AdpcmError(f"unsupported channel count {channels}")
    block = block_size if block_size is not None else BLOCK_SIZE_PER_CHANNEL * channels
    if block < HEADER_SIZE_PER_CHANNEL * channels:
        raise AdpcmError("block size smaller than its headers")

    view = memoryview(payload)
    usable = len(view) // block * block
    # Each data byte carries two samples, and the samples of every channel are
    # emitted, so the count does not divide by the channel number.
    samples_per_block = (block - HEADER_SIZE_PER_CHANNEL * channels) * 2
    total = usable // block * samples_per_block
    if max_samples is not None:
        total = min(total, max_samples)

    out = array.array("h", bytes(total * 2))
    position = 0
    steps = STEP_TABLE
    adjusts = INDEX_TABLE

    for start in range(0, usable, block):
        predictors = [0] * channels
        indexes = [0] * channels
        for channel in range(channels):
            header = start + channel * HEADER_SIZE_PER_CHANNEL
            predictors[channel] = struct.unpack_from("<h", view, header)[0]
            step_index = view[header + 2]
            indexes[channel] = 88 if step_index > 88 else step_index

        cursor = start + HEADER_SIZE_PER_CHANNEL * channels
        remaining = block - HEADER_SIZE_PER_CHANNEL * channels
        channel = 0
        while remaining > 0:
            group = 4 if remaining >= 4 else remaining
            predictor = predictors[channel]
            index = indexes[channel]
            write = position
            for byte_index in range(group):
                packed = view[cursor + byte_index]
                # Two nibbles per byte, low first; unrolled to keep the hot loop tight.
                nibble = packed & 0x0F
                step = steps[index]
                difference = step >> 3
                if nibble & 0x01:
                    difference += step >> 2
                if nibble & 0x02:
                    difference += step >> 1
                if nibble & 0x04:
                    difference += step
                if nibble & 0x08:
                    predictor -= difference
                else:
                    predictor += difference
                if predictor > 32767:
                    predictor = 32767
                elif predictor < -32768:
                    predictor = -32768
                index += adjusts[nibble]
                if index < 0:
                    index = 0
                elif index > 88:
                    index = 88
                if write < total:
                    out[write] = predictor
                    write += 1

                nibble = packed >> 4
                step = steps[index]
                difference = step >> 3
                if nibble & 0x01:
                    difference += step >> 2
                if nibble & 0x02:
                    difference += step >> 1
                if nibble & 0x04:
                    difference += step
                if nibble & 0x08:
                    predictor -= difference
                else:
                    predictor += difference
                if predictor > 32767:
                    predictor = 32767
                elif predictor < -32768:
                    predictor = -32768
                index += adjusts[nibble]
                if index < 0:
                    index = 0
                elif index > 88:
                    index = 88
                if write < total:
                    out[write] = predictor
                    write += 1
            position = write
            predictors[channel] = predictor
            indexes[channel] = index
            cursor += group
            remaining -= group
            channel += 1
            if channel >= channels:
                channel = 0
        if position >= total:
            break

    if position < total:
        logger.debug("decoded %d of %d requested samples", position, total)
        del out[position:]
    return out


def block_stats(payload: bytes | bytearray | memoryview, channels: int, expected_samples: int) -> AdpcmBlockStats:
    """Describe how a payload divides into blocks against its declared length."""
    block = BLOCK_SIZE_PER_CHANNEL * channels
    blocks, trailing = divmod(len(payload), block)
    samples_per_block = (block - HEADER_SIZE_PER_CHANNEL * channels) * 2
    return AdpcmBlockStats(
        blocks=blocks,
        samples=blocks * samples_per_block,
        trailing_bytes=trailing,
    )


def write_wav(path: str, pcm: array.array, channels: int, rate: int) -> None:
    """Write interleaved signed 16-bit PCM as a plain RIFF/WAVE file."""
    import wave

    with wave.open(path, "wb") as handle:
        handle.setnchannels(max(1, channels))
        handle.setsampwidth(2)
        handle.setframerate(rate)
        handle.writeframes(pcm.tobytes())


def main(argv: list[str] | None = None) -> int:
    from .fsb import read_fsb_bytes
    from .resource_manager import ResourceManager

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", help="installation root (opened read-only)")
    parser.add_argument("--limit", type=int, default=0, help="stop after N samples")
    parser.add_argument("--export", nargs=3, metavar=("BANK", "SAMPLE", "OUT"),
                        help="write one decoded sample to a WAV file instead of scanning")
    args = parser.parse_args(argv)

    if args.export:
        bank_name, sample_name, output = args.export
        manager = ResourceManager(args.root, use_cache=False)
        data = manager.read_loose(bank_name)
        bank = read_fsb_bytes(data)
        chosen = None
        for index, sample in enumerate(bank.samples):
            if str(index) == sample_name or sample.name == sample_name:
                chosen = sample
                break
        if chosen is None:
            print(f"sample {sample_name!r} not found in {bank_name}")
            return 1
        if chosen.codec != "ima_adpcm":
            print(f"sample {chosen.name} is {chosen.codec}; only ima_adpcm is decoded")
            return 1
        payload = data[chosen.offset : chosen.offset + chosen.size]
        pcm = decode_ima_adpcm(payload, chosen.channels)
        write_wav(output, pcm, chosen.channels, chosen.frequency)
        frames = len(pcm) // max(1, chosen.channels)
        print(f"wrote {output}: {frames} frames, {chosen.channels} ch, {chosen.frequency} Hz")
        return 0

    manager = ResourceManager(args.root, use_cache=False)
    checked = 0
    mismatched: list[str] = []
    total_samples = 0
    trailing = 0

    for name in manager.list_loose_extension("fsb"):
        data = manager.read_loose(name)
        bank = read_fsb_bytes(data)
        for sample in bank.samples:
            if sample.codec != "ima_adpcm":
                continue
            payload = data[sample.offset : sample.offset + sample.size]
            stats = block_stats(payload, sample.channels, sample.length)
            decoded = decode_ima_adpcm(payload, sample.channels)
            # The bank's ``length`` counts FRAMES (samples per channel), not the
            # interleaved sample count.
            frames = len(decoded) // max(1, sample.channels)
            if frames != sample.length:
                mismatched.append(
                    f"{name}:{sample.name} decoded {frames} frames declared {sample.length}"
                )
            total_samples += len(decoded)
            trailing += stats.trailing_bytes
            checked += 1
            if args.limit and checked >= args.limit:
                break
        if args.limit and checked >= args.limit:
            break

    print(f"samples {checked} decoded {total_samples} trailing bytes {trailing} "
          f"mismatched {len(mismatched)}")
    for item in mismatched[:10]:
        print("  !", item)
    return 0 if not mismatched else 1


if __name__ == "__main__":  # pragma: no cover - CLI entry point
    raise SystemExit(main())
