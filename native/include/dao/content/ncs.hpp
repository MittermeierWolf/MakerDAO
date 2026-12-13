#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dao::content {

/// Raised when a payload is not a well-formed compiled script.
class NcsError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

inline constexpr std::string_view kNcsHeader = "NCS V1.0";
inline constexpr std::size_t kNcsHeaderSize = 13;
inline constexpr std::uint8_t kNcsStoreStateAll = 0x42;

/// NWScript value type bytes carried by every instruction after its opcode.
inline constexpr std::uint8_t kNcsTypeInt = 0x03;
inline constexpr std::uint8_t kNcsTypeFloat = 0x04;
inline constexpr std::uint8_t kNcsTypeString = 0x05;
inline constexpr std::uint8_t kNcsTypeObject = 0x06;
inline constexpr std::uint8_t kNcsTypeResource = 0x60;

inline constexpr std::uint8_t kNcsOpcodeConst = 0x04;
inline constexpr std::uint8_t kNcsOpcodeAction = 0x05;

/// One instruction of the compiled stream. ``size`` counts the opcode byte and the
/// type byte, so a fixed-width instruction is 2 + its extra operand bytes.
struct NcsInstruction {
  std::size_t offset = 0;
  std::uint8_t opcode = 0;
  std::uint8_t type = 0;
  std::uint32_t size = 2;
  std::optional<std::uint16_t> action_id;
  std::uint8_t arguments = 0;
  std::optional<std::string> text;
};

struct NcsScript {
  std::string path;
  std::uint32_t length = 0;
  std::vector<NcsInstruction> instructions;
  std::vector<std::string> strings;
};

/// Extra operand bytes behind the opcode/type pair; ``const`` and ``action`` are
/// variable and handled by the walk itself.
[[nodiscard]] std::uint32_t ncs_extra_operands(std::uint8_t opcode);

/// Walk a compiled script, rejecting any payload that does not parse cleanly.
[[nodiscard]] NcsScript read_ncs_bytes(std::span<const std::byte> data,
                                       std::string path = "<memory>");

/// FNV-1a 64 over the instruction stream and the strings, in order. Byte-identical
/// to the Python oracle's ``script_digest``.
[[nodiscard]] std::uint64_t script_digest(const NcsScript& script);

}  // namespace dao::content
