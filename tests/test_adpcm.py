"""Tests for the IMA ADPCM decoder, using blocks with hand-derivable output."""

from __future__ import annotations

import struct

import pytest

from dao_port.adpcm import AdpcmError, block_stats, decode_ima_adpcm


def mono_block(predictor: int, index: int, data: bytes) -> bytes:
    assert len(data) <= 32
    return struct.pack("<hBB", predictor, index, 0) + data.ljust(32, b"\x00")


def test_zero_nibbles_hold_the_predictor():
    pcm = decode_ima_adpcm(mono_block(0, 0, b"\x00" * 32), 1)
    assert len(pcm) == 64
    assert all(value == 0 for value in pcm)


def test_low_nibble_one_ascends_by_one():
    # Index table step for nibble 1 is -1, so the index pins at 0 and the step stays
    # 7: every sample adds 7>>3=0 plus 7>>2=1.
    pcm = decode_ima_adpcm(mono_block(0, 0, b"\x11" * 32), 1)
    assert list(pcm[:6]) == [1, 2, 3, 4, 5, 6]


def test_high_nibble_subtracts():
    data = bytearray(32)
    data[6] = 0x91  # samples 12 and 13
    pcm = decode_ima_adpcm(mono_block(0, 0, bytes(data)), 1)
    assert list(pcm[10:15]) == [0, 0, 1, 0, 0]


def test_predictor_seed_is_used():
    pcm = decode_ima_adpcm(mono_block(1000, 10, b"\x00" * 32), 1)
    assert pcm[0] > 1000


def test_stereo_block_interleaves_four_byte_groups():
    block = bytearray(72)
    block[0:4] = struct.pack("<hBB", 100, 0, 0)
    block[4:8] = struct.pack("<hBB", -100, 0, 0)
    for group in range(8):
        block[8 + group * 8 : 8 + group * 8 + 4] = b"\x11" * 4
        block[8 + group * 8 + 4 : 8 + group * 8 + 8] = b"\x11" * 4
    pcm = decode_ima_adpcm(bytes(block), 2)
    assert len(pcm) == 128
    assert pcm[0] > 100
    assert -100 < pcm[8] < 0


def test_block_stats_report_trailing_bytes():
    stats = block_stats(b"\x00" * (36 * 3 + 8), 1, 0)
    assert (stats.blocks, stats.samples, stats.trailing_bytes) == (3, 192, 8)


def test_rejects_impossible_channel_count():
    with pytest.raises(AdpcmError, match="channel count"):
        decode_ima_adpcm(b"\x00" * 72, 0)


def test_max_samples_truncates_output():
    pcm = decode_ima_adpcm(mono_block(0, 0, b"\x11" * 32), 1, max_samples=10)
    assert len(pcm) == 10
    assert list(pcm[:3]) == [1, 2, 3]
