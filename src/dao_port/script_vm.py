"""A small NWScript stack machine, enough to evaluate a script's own decisions.

Only what the data proves is implemented:

* the stack and the typed values (int, float, string, object),
* the arithmetic, comparison, logical and shift opcodes,
* the jumps, calls and returns,
* the stack-frame moves (``cptopsp``/``cpdownsp``/``movsp`` and the bp variants),
* and **two** engine functions: ``GetLocalInt``/``GetLocalString``, whose behaviour
  the ARE/``.utt`` variable tables demonstrate (absent variable answers the typed
  default).

Any other engine function raises :class:`UnimplementedRoutine`. That is deliberate:
inventing semantics for ``IsFollower`` or ``SendGameEventRunDatabase`` would produce a
confident-looking answer that is not evidence. The executor reports how far it got and
which routine stopped it, so the next function to implement is named by the run itself.

Branch labels are offsets relative to the instruction that jumps, which is what the
disassembly of the retail scripts shows.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field

from .ncs import NcsScript

TYPE_INT = 0x03
TYPE_FLOAT = 0x04
TYPE_STRING = 0x05
TYPE_OBJECT = 0x06

OP_RSADD = 0x02
OP_CONST = 0x04
OP_ACTION = 0x05
OP_CPDOWNSP = 0x01
OP_CPTOPSP = 0x03
OP_MOVSP = 0x1B
OP_JMP = 0x1D
OP_JSR = 0x1E
OP_JZ = 0x1F
OP_RETN = 0x20
OP_NOT = 0x22
OP_JNZ = 0x25
OP_EQ = 0x0B
OP_NEQ = 0x0C
OP_DESTRUCT = 0x21

#: Engine routines this machine implements, by id (see ``script.ldf``).
GET_LOCAL_INT = 63
GET_LOCAL_STRING = 69
SET_LOCAL_INT = 64
SET_LOCAL_STRING = 70

ROUTINE_NAMES = {
    GET_LOCAL_INT: "GetLocalInt",
    SET_LOCAL_INT: "SetLocalInt",
    GET_LOCAL_STRING: "GetLocalString",
    SET_LOCAL_STRING: "SetLocalString",
}


class ScriptVmError(RuntimeError):
    """Raised when a script cannot be executed by this machine."""


class UnimplementedRoutine(ScriptVmError):
    """Raised for an engine function whose semantics are not implemented."""

    def __init__(self, routine: int, detail: str = "") -> None:
        self.routine = routine
        name = ROUTINE_NAMES.get(routine, f"routine {routine}")
        super().__init__(f"unimplemented engine function {name}{detail}")


@dataclass(frozen=True)
class Value:
    kind: int
    data: int | float | str

    @property
    def truthy(self) -> bool:
        if self.kind == TYPE_STRING:
            return bool(self.data)
        return bool(self.data)


@dataclass
class Decision:
    """One comparison the script made, with the branch it took."""

    offset: int
    left: Value
    operator: str
    right: Value
    taken: bool = False


@dataclass
class ExecutionResult:
    instructions: int = 0
    decisions: list[Decision] = field(default_factory=list)
    writes: list[tuple[str, str]] = field(default_factory=list)
    halted: str = "end"
    stopped_at: int = 0


def _int(value: int) -> Value:
    return Value(TYPE_INT, int(value))


def _text(text: str) -> Value:
    return Value(TYPE_STRING, text)


class Machine:
    """Executes one script with a variable table standing in for the object."""

    def __init__(self, script: NcsScript, variables: dict[str, object],
                 max_instructions: int = 200_000) -> None:
        self.script = script
        self.data = b""  # filled by run() from the caller's payload
        self.variables = dict(variables)
        self.max_instructions = max_instructions
        self.stack: list[Value] = []
        self.result = ExecutionResult()
        self._instructions = {instruction.offset: instruction for instruction in script.instructions}

    # -- helpers ---------------------------------------------------------
    def _default_for(self, routine: int) -> Value:
        return _text("") if routine == GET_LOCAL_STRING else _int(0)

    def _read_local(self, routine: int, name: str) -> Value:
        if name not in self.variables:
            return self._default_for(routine)
        stored = self.variables[name]
        if routine == GET_LOCAL_STRING:
            if hasattr(stored, "value"):
                stored = stored.value
            return _text(str(stored))
        if hasattr(stored, "value"):
            stored = stored.value
        if isinstance(stored, str):
            try:
                return _int(int(stored))
            except ValueError:
                return _int(0)
        return _int(int(stored))

    def _call(self, routine: int, argc: int) -> Value:
        arguments = [self.stack.pop() for _ in range(argc)] if argc else []
        if routine in (GET_LOCAL_INT, GET_LOCAL_STRING):
            name = str(arguments[0].data) if arguments else ""
            return self._read_local(routine, name)
        if routine in (SET_LOCAL_INT, SET_LOCAL_STRING):
            name = str(arguments[0].data) if arguments else ""
            value = arguments[1] if len(arguments) > 1 else _int(0)
            self.variables[name] = value.data
            self.result.writes.append((ROUTINE_NAMES[routine], name))
            return _int(1)
        raise UnimplementedRoutine(routine, f" at offset {self.pc}")

    # -- execution -------------------------------------------------------
    def run(self, data: bytes) -> ExecutionResult:
        """Execute from the first instruction until ``retn`` at the top frame."""
        self.data = data
        self.pc = 13
        steps = 0
        while steps < self.max_instructions:
            instruction = self._instructions.get(self.pc)
            if instruction is None:
                self.result.halted = f"no instruction at {self.pc}"
                self.result.stopped_at = self.pc
                return self.result
            steps += 1
            self.result.instructions = steps
            self.result.stopped_at = self.pc
            opcode = instruction.opcode
            start = self.pc
            if opcode == OP_RSADD:
                # ``rsadd`` reserves one value of the type in its type byte: the
                # compiler's "declare this local as T" for the stack slot.
                self.stack.append(self._default_value(data[start + 1]))
            elif opcode == OP_CONST:
                self._const(data, start)
            elif opcode == OP_ACTION:
                routine = struct.unpack_from(">H", data, start + 2)[0]
                argc = data[start + 4]
                value = self._call(routine, argc)
                self.stack.append(value)
            elif opcode == OP_CPTOPSP:
                # Both operands are byte counts relative to the stack pointer, so a
                # 4-byte word is one slot: ``size`` is bytes, not slots.
                offset_bytes = struct.unpack_from(">i", data, start + 2)[0]
                size_bytes = struct.unpack_from(">h", data, start + 6)[0]
                words = size_bytes // 4
                base = len(self.stack) + offset_bytes // 4
                for index in range(words):
                    self.stack.append(self.stack[base + index])
            elif opcode == OP_CPDOWNSP:
                offset_bytes = struct.unpack_from(">i", data, start + 2)[0]
                size_bytes = struct.unpack_from(">h", data, start + 6)[0]
                words = size_bytes // 4
                source = len(self.stack) - words
                values = self.stack[source:source + words]
                destination = len(self.stack) + offset_bytes // 4
                for index, value in enumerate(values):
                    if 0 <= destination + index < len(self.stack):
                        self.stack[destination + index] = value
                del self.stack[source:]
            elif opcode == OP_MOVSP:
                delta = struct.unpack_from(">i", data, start + 2)[0]
                if delta < 0:
                    del self.stack[len(self.stack) + delta:]
                else:
                    self.stack.extend(_int(0) for _ in range(delta))
            elif opcode in (OP_JMP,):
                self.pc = start + struct.unpack_from(">i", data, start + 2)[0]
                continue
            elif opcode in (OP_JZ, OP_JNZ):
                target = start + struct.unpack_from(">i", data, start + 2)[0]
                value = self.stack.pop() if self.stack else _int(0)
                jump = (not value.truthy) if opcode == OP_JZ else value.truthy
                if jump:
                    self.pc = target
                    continue
            elif opcode == OP_JSR:
                target = start + struct.unpack_from(">i", data, start + 2)[0]
                self._returns = getattr(self, "_returns", [])
                self._returns.append(self.pc + 6)
                self.pc = target
                continue
            elif opcode == OP_RETN:
                if getattr(self, "_returns", None):
                    self.pc = self._returns.pop()
                    continue
                self.result.halted = "retn"
                self.result.stopped_at = start
                return self.result
            elif opcode in (OP_EQ, OP_NEQ):
                right = self.stack.pop() if self.stack else _int(0)
                left = self.stack.pop() if self.stack else _int(0)
                equal = (left.data == right.data)
                value = equal if opcode == OP_EQ else not equal
                self.result.decisions.append(
                    Decision(offset=start, left=left, operator="==" if opcode == OP_EQ else "!=",
                             right=right, taken=bool(value)))
                self.stack.append(_int(1 if value else 0))
            elif opcode == OP_NOT:
                value = self.stack.pop() if self.stack else _int(0)
                self.stack.append(_int(0 if value.truthy else 1))
            elif opcode == OP_DESTRUCT:
                pass
            elif opcode >= 0x14 and opcode <= 0x19:
                self._arithmetic(opcode)
            elif opcode >= 0x0D and opcode <= 0x10:
                self._compare(opcode)
            elif opcode in (0x06, 0x07, 0x08, 0x09, 0x0A):
                self._logical(opcode)
            elif opcode in (0x11, 0x12, 0x13):
                right = self.stack.pop() if self.stack else _int(0)
                left = self.stack.pop() if self.stack else _int(0)
                shift = int(right.data) & 0x1F
                value = {0x11: int(left.data) << shift,
                         0x12: int(left.data) >> shift,
                         0x13: (int(left.data) & 0xFFFFFFFF) >> shift}[opcode]
                self.stack.append(_int(value))
            elif opcode == 0x1A:  # comp: bitwise complement
                value = self.stack.pop() if self.stack else _int(0)
                self.stack.append(_int(~int(value.data)))
            elif opcode == 0x2A:  # savebp
                self._bps = getattr(self, "_bps", [])
                self._bps.append(getattr(self, "bp", 0))
            elif opcode == 0x2B:  # restorebp
                self._bps = getattr(self, "_bps", [])
                self.bp = self._bps.pop() if self._bps else 0
            elif opcode in (0x28, 0x29):  # decbp / incbp
                delta = struct.unpack_from(">i", data, start + 2)[0]
                self.bp = getattr(self, "bp", 0) + (-delta if opcode == 0x28 else delta)
            elif opcode in (0x26, 0x27):  # cpdownbp / cptopbp
                offset_bytes = struct.unpack_from(">i", data, start + 2)[0]
                size_bytes = struct.unpack_from(">h", data, start + 6)[0]
                words = size_bytes // 4
                base = getattr(self, "bp", 0) + offset_bytes // 4
                if opcode == 0x27:
                    for index in range(words):
                        self.stack.append(self.stack[base + index])
                else:
                    source = len(self.stack) - words
                    values = self.stack[source:source + words]
                    for index, value in enumerate(values):
                        if 0 <= base + index < len(self.stack):
                            self.stack[base + index] = value
                    del self.stack[source:]
            else:
                self.result.halted = f"unimplemented opcode 0x{opcode:02x}"
                return self.result
            self.pc = start + instruction.size
        self.result.halted = "instruction budget exhausted"
        return self.result

    # -- opcode groups ---------------------------------------------------
    @staticmethod
    def _default_value(kind: int) -> Value:
        if kind == TYPE_FLOAT:
            return Value(TYPE_FLOAT, 0.0)
        if kind in (TYPE_STRING, 0x60):
            return _text("")
        if kind == TYPE_OBJECT:
            return Value(TYPE_OBJECT, 0)
        return _int(0)

    def _const(self, data: bytes, start: int) -> None:
        # opcode at ``start``, type byte at ``start + 1``, payload at ``start + 2``.
        kind = data[start + 1]
        if kind == TYPE_INT:
            self.stack.append(_int(struct.unpack_from(">i", data, start + 2)[0]))
        elif kind == TYPE_FLOAT:
            self.stack.append(Value(TYPE_FLOAT, struct.unpack_from(">f", data, start + 2)[0]))
        elif kind in (TYPE_STRING, 0x60):
            length = struct.unpack_from(">H", data, start + 2)[0]
            self.stack.append(_text(data[start + 4:start + 4 + length].decode("latin-1")))
        elif kind == TYPE_OBJECT:
            self.stack.append(Value(TYPE_OBJECT, struct.unpack_from(">i", data, start + 2)[0]))
        else:
            raise ScriptVmError(f"const with unknown type 0x{kind:02x} at {start}")

    def _arithmetic(self, opcode: int) -> None:
        right = self.stack.pop() if self.stack else _int(0)
        left = self.stack.pop() if self.stack else _int(0)
        a, b = left.data, right.data
        if opcode == 0x14:
            value: int | float = a + b
        elif opcode == 0x15:
            value = a - b
        elif opcode == 0x16:
            value = a * b
        elif opcode == 0x17:
            value = a / b if b else 0
        elif opcode == 0x18:
            value = a % b if b else 0
        else:
            value = -a
        kind = TYPE_FLOAT if isinstance(value, float) else TYPE_INT
        self.stack.append(Value(kind, value))

    def _compare(self, opcode: int) -> None:
        right = self.stack.pop() if self.stack else _int(0)
        left = self.stack.pop() if self.stack else _int(0)
        a, b = left.data, right.data
        operators = {0x0D: ">=", 0x0E: ">", 0x0F: "<", 0x10: "<="}
        result = {0x0D: a >= b, 0x0E: a > b, 0x0F: a < b, 0x10: a <= b}[opcode]
        self.result.decisions.append(
            Decision(offset=self.pc, left=left, operator=operators[opcode], right=right,
                     taken=bool(result)))
        self.stack.append(_int(1 if result else 0))

    def _logical(self, opcode: int) -> None:
        right = self.stack.pop() if self.stack else _int(0)
        left = self.stack.pop() if self.stack else _int(0)
        a, b = int(left.data), int(right.data)
        value = {
            0x06: int(bool(a) and bool(b)),
            0x07: int(bool(a) or bool(b)),
            0x08: a | b,
            0x09: a ^ b,
            0x0A: a & b,
        }[opcode]
        self.stack.append(_int(value))
