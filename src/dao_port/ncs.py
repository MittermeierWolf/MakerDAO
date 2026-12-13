"""NWScript bytecode (``.ncs``) reader: opcode walk, actions and strings.

Layout, verified against the retail files:

* 8-byte header ``NCS V1.0``,
* opcode ``0x42`` (``storestateall``) followed by a big-endian ``u32`` giving the
  program length,
* the instruction stream.

Every instruction is one opcode byte plus a fixed operand block, except ``action``
(``0x05``), whose three bytes are the total instruction size, the engine action id
and the argument count, followed by that many variable-length arguments, and
``const`` (``0x04``), whose value depends on the type byte.

The walk is only accepted when it consumes exactly the declared program length: a
partial parse is a wrong table, not a short script.

STATUS — **not yet complete**. The header, the opcode list, the per-instruction type
byte and the fixed operand sizes are established and tested, but the retail script
``gen00tr_talk.ncs`` stops walking at offset 165, right after the ``action`` at 158.
The bytes there are ``05 00 00 6f 01 01 01 | ff ff ff f8 00 04``: reading the
``action`` as type + u16 routine + u8 argc + one sized argument (7 bytes) leaves
0xFF where an opcode must be, while 5 bytes (type + u16 + u8, no arguments) lands
exactly on a ``cpdownsp`` whose operands (u32 −8, u16 4) decode cleanly. So the
argument-count byte at 162 is not being interpreted the way this reader assumes;
that single byte is the open question. Nothing downstream should rely on this
module until it walks a retail script end to end.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field

NCS_HEADER = b"NCS V1.0"
STORE_STATE_ALL = 0x42

#: Extra operand bytes per opcode, on top of the one opcode byte and the one type
#: byte **every** instruction carries (xoreos reads ``opcode`` then ``type`` before
#: dispatching). ``const`` and ``action`` are variable and handled separately.
EXTRA_OPERANDS: dict[int, int] = {
    0x01: 6,  # cpdownsp: u32 offset + u16 size
    0x03: 6,  # cptopsp
    0x0B: 0,  # eq (type byte only; the comparison is typed by it)
    0x0C: 0,  # neq
    0x1B: 4,  # movsp: u32 offset
    0x1D: 4,  # jmp
    0x1E: 4,  # jsr
    0x1F: 4,  # jz
    0x23: 4,  # decsp
    0x24: 4,  # incsp
    0x25: 4,  # jnz
    0x26: 6,  # cpdownbp
    0x27: 6,  # cptopbp
    0x28: 4,  # decbp
    0x29: 4,  # incbp
    0x2C: 8,  # storestate: u32 size + u32 offset
    0x30: 6,  # writearray
    0x32: 6,  # readarray
    0x37: 6,  # getref
    0x39: 6,  # getrefarray
}

OPCODE_NAMES = {
    0x00: "nop",
    0x01: "cpdownsp",
    0x02: "rsadd",
    0x03: "cptopsp",
    0x04: "const",
    0x05: "action",
    0x06: "logand",
    0x07: "logor",
    0x08: "incor",
    0x09: "excor",
    0x0A: "booland",
    0x0B: "eq",
    0x0C: "neq",
    0x0D: "geq",
    0x0E: "gt",
    0x0F: "lt",
    0x10: "leq",
    0x11: "shleft",
    0x12: "shright",
    0x13: "ushright",
    0x14: "add",
    0x15: "sub",
    0x16: "mul",
    0x17: "div",
    0x18: "mod",
    0x19: "neg",
    0x1A: "comp",
    0x1B: "movsp",
    0x1C: "storestateall",
    0x1D: "jmp",
    0x1E: "jsr",
    0x1F: "jz",
    0x20: "retn",
    0x21: "destruct",
    0x22: "not",
    0x23: "decsp",
    0x24: "incsp",
    0x25: "jnz",
    0x26: "cpdownbp",
    0x27: "cptopbp",
    0x28: "decbp",
    0x29: "incbp",
    0x2A: "savebp",
    0x2B: "restorebp",
    0x2C: "storestate",
    0x2D: "nop2",
    0x30: "writearray",
    0x32: "readarray",
    0x37: "getref",
    0x39: "getrefarray",
}

#: Instruction type codes (xoreos ``InstructionType``): 0 none, 1 direct, 3 int,
#: 4 float, 5 string, 6 object, 96 resource, 16-19 the engine's own types.
TYPE_INT = 0x03
TYPE_FLOAT = 0x04
TYPE_STRING = 0x05
TYPE_OBJECT = 0x06
TYPE_RESOURCE = 0x60

#: ``const`` type bytes that carry a string (u16 length + bytes).
CONST_STRING_TYPES = frozenset({TYPE_STRING, TYPE_RESOURCE})

#: ``const`` payloads of a fixed four bytes.
CONST_FIXED_TYPES = frozenset({TYPE_INT, TYPE_FLOAT, TYPE_OBJECT})


class NcsError(ValueError):
    """Raised when a payload is not a well-formed script."""


@dataclass
class NcsInstruction:
    offset: int
    opcode: int
    size: int
    action_id: int | None = None
    arguments: int = 0
    text: str | None = None

    @property
    def name(self) -> str:
        return OPCODE_NAMES.get(self.opcode, f"op_{self.opcode:02x}")


@dataclass
class NcsScript:
    path: str
    length: int
    instructions: list[NcsInstruction] = field(default_factory=list)
    strings: list[str] = field(default_factory=list)

    @property
    def opcodes(self) -> dict[str, int]:
        counts: dict[str, int] = {}
        for instruction in self.instructions:
            counts[instruction.name] = counts.get(instruction.name, 0) + 1
        return counts

    @property
    def actions(self) -> dict[int, int]:
        counts: dict[int, int] = {}
        for instruction in self.instructions:
            if instruction.action_id is not None:
                counts[instruction.action_id] = counts.get(instruction.action_id, 0) + 1
        return counts


def _read_action(data: bytes, offset: int, script: NcsScript) -> int:
    """Parse an ``action`` body after its type byte; returns the total size.

    Layout: ``u16`` routine, ``u8`` argument count, then per argument a ``u8`` size
    followed by that many bytes. There is **no** declared instruction size — the
    argument count is what bounds the instruction.
    """
    if offset + 3 > len(data):
        raise NcsError(f"truncated action header at {offset}")
    action_id = struct.unpack_from(">H", data, offset)[0]
    argument_count = data[offset + 2]
    cursor = offset + 3
    for _ in range(argument_count):
        if cursor >= len(data):
            raise NcsError(f"truncated action argument at {cursor}")
        argument_size = data[cursor]
        cursor += 1 + argument_size
        if cursor > len(data):
            raise NcsError(f"action argument overruns at {cursor}")
    script.instructions[-1].action_id = action_id
    script.instructions[-1].arguments = argument_count
    return 2 + 3 + (cursor - (offset + 3))


def _read_const(data: bytes, type_byte: int, offset: int, script: NcsScript) -> int:
    """Consume a ``const`` payload; returns the payload size after the type byte."""
    if type_byte in CONST_STRING_TYPES:
        if offset + 2 > len(data):
            raise NcsError(f"truncated const string header at {offset}")
        text_length = struct.unpack_from(">H", data, offset)[0]
        start = offset + 2
        if start + text_length > len(data):
            raise NcsError(f"const string overruns at {start}")
        script.strings.append(data[start:start + text_length].decode("latin-1"))
        return 2 + text_length
    if type_byte in CONST_FIXED_TYPES:
        if offset + 4 > len(data):
            raise NcsError(f"truncated const value at {offset}")
        return 4
    raise NcsError(f"const with unknown type 0x{type_byte:02x} at {offset}")


def read_ncs_bytes(data: bytes, path: str = "<memory>") -> NcsScript:
    """Walk a compiled script, rejecting any payload that does not parse cleanly."""
    if len(data) < 13:
        raise NcsError(f"short NCS header: {len(data)} bytes")
    if data[:8] != NCS_HEADER:
        raise NcsError(f"bad NCS signature: {data[:8]!r}")
    if data[8] != STORE_STATE_ALL:
        raise NcsError(f"expected 0x42 after the header, got 0x{data[8]:02x}")
    # The declared length is the size of the *whole* file, header included: on
    # ``gen00tr_talk.ncs`` it reads 9106 for a 9106-byte payload, so the program
    # itself is 9093 bytes.
    length = struct.unpack_from(">I", data, 9)[0]
    if length > len(data):
        raise NcsError(f"declared length {length} exceeds the payload ({len(data)})")

    script = NcsScript(path=path, length=length)
    offset = 13
    end = length
    while offset < end:
        opcode = data[offset]
        if opcode not in OPCODE_NAMES:
            raise NcsError(f"unknown opcode 0x{opcode:02x} at {offset}")
        if offset + 1 >= end:
            raise NcsError(f"instruction at {offset} has no type byte")
        type_byte = data[offset + 1]
        instruction = NcsInstruction(offset=offset, opcode=opcode, size=2)
        script.instructions.append(instruction)
        if opcode == 0x05:
            instruction.size = _read_action(data, offset + 2, script)
        elif opcode == 0x04:
            instruction.size = 2 + _read_const(data, type_byte, offset + 2, script)
        else:
            instruction.size = 2 + EXTRA_OPERANDS.get(opcode, 0)
        offset += instruction.size
    if offset != end:
        raise NcsError(f"walk ended at {offset}, declared end {end}")
    return script


def script_digest(script: NcsScript) -> int:
    """FNV-1a 64 over the instruction stream and the strings, in order."""
    value = 0xCBF29CE484222325

    def mix(number: int) -> None:
        nonlocal value
        for shift in range(0, 64, 8):
            value ^= (number >> shift) & 0xFF
            value = (value * 1099511628211) & 0xFFFFFFFFFFFFFFFF

    mix(script.length)
    mix(len(script.instructions))
    for instruction in script.instructions:
        mix(instruction.opcode)
        mix(instruction.size)
        mix(instruction.action_id if instruction.action_id is not None else 0xFF)
        mix(instruction.arguments)
    mix(len(script.strings))
    for text in script.strings:
        encoded = text.encode("latin-1")
        mix(len(encoded))
        for byte in encoded:
            mix(byte)
    return value


def main(argv: list[str] | None = None) -> int:
    import argparse
    import json
    from pathlib import Path

    parser = argparse.ArgumentParser(description="Walk a compiled NWScript file")
    parser.add_argument("path", type=Path)
    parser.add_argument("--pretty", action="store_true")
    args = parser.parse_args(argv)

    script = read_ncs_bytes(args.path.read_bytes(), str(args.path))
    payload = {
        "path": script.path,
        "length": script.length,
        "instructions": len(script.instructions),
        "opcodes": dict(sorted(script.opcodes.items())),
        "actions": {str(key): value for key, value in sorted(script.actions.items())},
        "strings": script.strings,
        "digest": f"{script_digest(script):016x}",
    }
    print(json.dumps(payload, indent=2 if args.pretty else None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
