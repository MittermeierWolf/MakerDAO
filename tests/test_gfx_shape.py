from __future__ import annotations

from dao_port.gfx import parse_shape


class _Bits:
    """Tiny MSB-first bit writer for building synthetic shape payloads."""

    def __init__(self) -> None:
        self.bits: list[str] = []

    def ub(self, value: int, count: int) -> "_Bits":
        for shift in range(count - 1, -1, -1):
            self.bits.append("1" if (value >> shift) & 1 else "0")
        return self

    def sb(self, value: int, count: int) -> "_Bits":
        return self.ub(value & ((1 << count) - 1), count)

    def bytes(self) -> bytes:
        text = "".join(self.bits)
        text += "0" * ((8 - len(text) % 8) % 8)
        return bytes(int(text[i:i + 8], 2) for i in range(0, len(text), 8))


def _square_payload() -> bytes:
    """Shape: green square from (0,0) to (4,4) twips, axis-aligned edges."""
    header = bytes([0x01, 0x00]) + b"\x00"          # id 1, zero RECT
    styles = bytes([0x01, 0x00, 0x00, 0xCC, 0x00, 0x00, 0x10])  # 1 fill, no lines
    bits = _Bits()
    # State: move to (0,0), fill style 1. Flags order: New,Line,Fill1,Fill0,Move.
    bits.ub(0, 1).ub(0, 1).ub(0, 1).ub(1, 1).ub(0, 1).ub(1, 1)
    bits.ub(2, 5).sb(0, 2).sb(0, 2).ub(1, 1)
    # Horizontal edge +4 (general=0, vertical=0).
    bits.ub(1, 1).ub(1, 1).ub(2, 4).ub(0, 1).ub(0, 1).sb(4, 4)
    # Vertical edge -4 (general=0, vertical=1).
    bits.ub(1, 1).ub(1, 1).ub(2, 4).ub(0, 1).ub(1, 1).sb(-4, 4)
    # Horizontal edge -4.
    bits.ub(1, 1).ub(1, 1).ub(2, 4).ub(0, 1).ub(0, 1).sb(-4, 4)
    # Vertical edge +4.
    bits.ub(1, 1).ub(1, 1).ub(2, 4).ub(0, 1).ub(1, 1).sb(4, 4)
    # End.
    bits.ub(0, 1).ub(0, 5)
    return header + styles + bits.bytes()


def test_axis_edges_omit_delta() -> None:
    shape = parse_shape(_square_payload(), 1, strict=True)
    assert shape.complete
    assert len(shape.polygons) == 1
    style, color, points = shape.polygons[0]
    assert style.bitmap is None
    assert color == (0, 204, 0, 255)
    assert {(float(x), float(y)) for x, y in points} == {
        (0.0, 0.0), (4.0, 0.0), (4.0, -4.0), (0.0, -4.0)
    }


def test_square_bounds_are_parsed() -> None:
    shape = parse_shape(_square_payload(), 1, strict=True)
    assert shape.bounds == (0.0, 0.0, 0.0, 0.0)
