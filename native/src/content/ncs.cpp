#include "dao/content/ncs.hpp"

#include <array>
#include <cstddef>
#include <string_view>
#include <cstdint>
#include <string>
#include <utility>

#include "dao/hash/fnv1a.hpp"

namespace dao::content {
namespace {

struct OpcodeInfo {
  std::uint8_t code;
  std::uint32_t extra;
  std::string_view name;
};

/// The opcode set the walk accepts, with the operand bytes behind the opcode/type
/// pair. An opcode outside this table is a malformed script, not a longer
/// instruction: every one of the 253 scripts in ``designerscripts.rim`` walks to its
/// declared length with exactly these widths.
constexpr std::array<OpcodeInfo, 51> kOpcodes{{
    {0x00, 0, "nop"},
    {0x01, 6, "cpdownsp"},
    {0x02, 0, "rsadd"},
    {0x03, 6, "cptopsp"},
    {0x04, 0, "const"},
    {0x05, 0, "action"},
    {0x06, 0, "logand"},
    {0x07, 0, "logor"},
    {0x08, 0, "incor"},
    {0x09, 0, "excor"},
    {0x0A, 0, "booland"},
    {0x0B, 0, "eq"},
    {0x0C, 0, "neq"},
    {0x0D, 0, "geq"},
    {0x0E, 0, "gt"},
    {0x0F, 0, "lt"},
    {0x10, 0, "leq"},
    {0x11, 0, "shleft"},
    {0x12, 0, "shright"},
    {0x13, 0, "ushright"},
    {0x14, 0, "add"},
    {0x15, 0, "sub"},
    {0x16, 0, "mul"},
    {0x17, 0, "div"},
    {0x18, 0, "mod"},
    {0x19, 0, "neg"},
    {0x1A, 0, "comp"},
    {0x1B, 4, "movsp"},
    {0x1C, 0, "storestateall"},
    {0x1D, 4, "jmp"},
    {0x1E, 4, "jsr"},
    {0x1F, 4, "jz"},
    {0x20, 0, "retn"},
    {0x21, 0, "destruct"},
    {0x22, 0, "not"},
    {0x23, 4, "decsp"},
    {0x24, 4, "incsp"},
    {0x25, 4, "jnz"},
    {0x26, 6, "cpdownbp"},
    {0x27, 6, "cptopbp"},
    {0x28, 4, "decbp"},
    {0x29, 4, "incbp"},
    {0x2A, 0, "savebp"},
    {0x2B, 0, "restorebp"},
    {0x2C, 8, "storestate"},
    {0x2D, 0, "nop2"},
    {0x2E, 0, "op2e"},
    {0x30, 6, "writearray"},
    {0x32, 6, "readarray"},
    {0x37, 6, "getref"},
    {0x39, 6, "getrefarray"},
}};

[[nodiscard]] const OpcodeInfo* find_opcode(std::uint8_t code) {
  for (const auto& info : kOpcodes) {
    if (info.code == code) {
      return &info;
    }
  }
  return nullptr;
}

[[nodiscard]] std::uint16_t read_u16(std::span<const std::byte> data, std::size_t offset) {
  return static_cast<std::uint16_t>(
      (static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[offset])) << 8) |
      static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[offset + 1])));
}

[[nodiscard]] std::uint32_t read_u32(std::span<const std::byte> data, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t index = 0; index < 4; ++index) {
    value = (value << 8) | std::to_integer<std::uint8_t>(data[offset + index]);
  }
  return value;
}

}  // namespace

std::uint32_t ncs_extra_operands(std::uint8_t opcode) {
  const auto* info = find_opcode(opcode);
  return info == nullptr ? 0 : info->extra;
}

NcsScript read_ncs_bytes(std::span<const std::byte> data, std::string path) {
  if (data.size() < kNcsHeaderSize) {
    throw NcsError("short NCS header: " + std::to_string(data.size()) + " bytes");
  }
  for (std::size_t index = 0; index < kNcsHeader.size(); ++index) {
    if (data[index] != static_cast<std::byte>(kNcsHeader[index])) {
      throw NcsError("bad NCS signature");
    }
  }
  if (std::to_integer<std::uint8_t>(data[8]) != kNcsStoreStateAll) {
    throw NcsError("expected 0x42 after the header");
  }
  // The declared length is the size of the whole file, header included:
  // ``gen00tr_talk.ncs`` declares 9106 for a 9106-byte payload.
  const auto length = read_u32(data, 9);
  if (length > data.size()) {
    throw NcsError("declared length " + std::to_string(length) + " exceeds the payload (" +
                   std::to_string(data.size()) + ")");
  }

  NcsScript script;
  script.path = std::move(path);
  script.length = length;

  std::size_t offset = kNcsHeaderSize;
  const std::size_t end = length;
  while (offset < end) {
    const auto opcode = std::to_integer<std::uint8_t>(data[offset]);
    const auto* info = find_opcode(opcode);
    if (info == nullptr) {
      throw NcsError("unknown opcode at offset " + std::to_string(offset));
    }
    if (offset + 1 >= end) {
      throw NcsError("instruction at offset " + std::to_string(offset) + " has no type byte");
    }
    NcsInstruction instruction;
    instruction.offset = offset;
    instruction.opcode = opcode;
    instruction.type = std::to_integer<std::uint8_t>(data[offset + 1]);
    instruction.size = 2;
    script.instructions.push_back(instruction);

    if (opcode == kNcsOpcodeAction) {
      // u16 routine id + u8 argument count; the arguments were pushed by the
      // preceding instructions, this compiler does not inline them.
      if (offset + 5 > end) {
        throw NcsError("truncated action header at " + std::to_string(offset + 2));
      }
      script.instructions.back().action_id = read_u16(data, offset + 2);
      script.instructions.back().arguments = std::to_integer<std::uint8_t>(data[offset + 4]);
      script.instructions.back().size = 5;
    } else if (opcode == kNcsOpcodeConst) {
      const auto type_byte = script.instructions.back().type;
      const std::size_t body = offset + 2;
      if (type_byte == kNcsTypeString || type_byte == kNcsTypeResource) {
        if (body + 2 > end) {
          throw NcsError("truncated const string header at " + std::to_string(body));
        }
        const auto text_length = read_u16(data, body);
        const std::size_t start = body + 2;
        if (start + text_length > end) {
          throw NcsError("const string overruns at " + std::to_string(start));
        }
        std::string text(text_length, '\0');
        for (std::size_t index = 0; index < text_length; ++index) {
          text[index] = static_cast<char>(std::to_integer<std::uint8_t>(data[start + index]));
        }
        script.strings.push_back(text);
        script.instructions.back().text = text;
        script.instructions.back().size = static_cast<std::uint32_t>(2 + 2 + text_length);
      } else if (type_byte == kNcsTypeInt || type_byte == kNcsTypeFloat ||
                 type_byte == kNcsTypeObject) {
        if (body + 4 > end) {
          throw NcsError("truncated const value at " + std::to_string(body));
        }
        script.instructions.back().size = 2 + 4;
      } else {
        throw NcsError("const with unknown type at offset " + std::to_string(body));
      }
    } else {
      script.instructions.back().size = 2 + info->extra;
    }
    offset += script.instructions.back().size;
  }
  if (offset != end) {
    throw NcsError("walk ended at " + std::to_string(offset) + ", declared end " +
                   std::to_string(end));
  }
  return script;
}

std::uint64_t script_digest(const NcsScript& script) {
  hash::Fnv1a64 hasher;
  // ``u64`` writes eight little-endian bytes, which is exactly the Python oracle's
  // ``mix``: XOR the low byte, multiply, repeat.
  auto mix = [&hasher](std::uint64_t number) { hasher.u64(number); };

  mix(script.length);
  mix(script.instructions.size());
  for (const auto& instruction : script.instructions) {
    mix(instruction.opcode);
    mix(instruction.size);
    mix(instruction.action_id.has_value() ? *instruction.action_id : 0xFFu);
    mix(instruction.arguments);
  }
  mix(script.strings.size());
  for (const auto& text : script.strings) {
    mix(text.size());
    for (const char character : text) {
      mix(static_cast<std::uint8_t>(character));
    }
  }
  return hasher.value();
}

}  // namespace dao::content
