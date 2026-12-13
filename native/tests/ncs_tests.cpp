// The C++ NCS walker, pinned to the same digest the Python oracle produces.

#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/content/ncs.hpp"

namespace {

using Bytes = std::vector<std::byte>;
using dao::content::NcsError;
using dao::content::read_ncs_bytes;
using dao::content::script_digest;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

Bytes from_hex(std::string_view text) {
  Bytes bytes;
  bytes.reserve(text.size() / 2);
  auto value_of = [](char digit) -> int {
    if (digit >= '0' && digit <= '9') {
      return digit - '0';
    }
    if (digit >= 'a' && digit <= 'f') {
      return digit - 'a' + 10;
    }
    if (digit >= 'A' && digit <= 'F') {
      return digit - 'A' + 10;
    }
    throw std::runtime_error("bad hex digit");
  };
  for (std::size_t index = 0; index + 1 < text.size(); index += 2) {
    bytes.push_back(static_cast<std::byte>((value_of(text[index]) << 4) | value_of(text[index + 1])));
  }
  return bytes;
}

// const string "hi"; action 63 with no arguments; retn.
constexpr std::string_view kSynthetic =
    "4e43532056312e30420000001a0405000268690503003f002000";

void test_synthetic_script_walks_and_hashes() {
  const auto script = read_ncs_bytes(from_hex(kSynthetic), "synthetic.ncs");
  CHECK(script.length == 26);
  CHECK(script.instructions.size() == 3);
  CHECK(script.strings.size() == 1);
  CHECK(script.strings[0] == "hi");
  CHECK(script.instructions[0].opcode == 0x04);
  CHECK(script.instructions[0].text.has_value());
  CHECK(script.instructions[1].opcode == 0x05);
  CHECK(script.instructions[1].action_id.has_value());
  CHECK(*script.instructions[1].action_id == 63);
  CHECK(script.instructions[1].arguments == 0);
  CHECK(script.instructions[2].opcode == 0x20);
  // Same value the Python oracle produces for these bytes.
  CHECK(script_digest(script) == 0x0C8AF765A972E9C1ULL);
}

void test_bad_signature_is_rejected() {
  auto bytes = from_hex(kSynthetic);
  bytes[0] = std::byte{'X'};
  bool thrown = false;
  try {
    (void)read_ncs_bytes(bytes, "bad.ncs");
  } catch (const NcsError&) {
    thrown = true;
  }
  CHECK(thrown);
}

void test_declared_length_beyond_the_payload_is_rejected() {
  auto bytes = from_hex(kSynthetic);
  // The declared length counts the whole file, header included; push it past the end.
  bytes[12] = std::byte{0xFF};
  bool thrown = false;
  try {
    (void)read_ncs_bytes(bytes, "short.ncs");
  } catch (const NcsError&) {
    thrown = true;
  }
  CHECK(thrown);
}

void test_unknown_opcode_is_rejected() {
  auto bytes = from_hex(kSynthetic);
  bytes[13] = std::byte{0x7F};
  bool thrown = false;
  try {
    (void)read_ncs_bytes(bytes, "unknown.ncs");
  } catch (const NcsError&) {
    thrown = true;
  }
  CHECK(thrown);
}

}  // namespace

int main() {
  try {
    test_synthetic_script_walks_and_hashes();
    test_bad_signature_is_rejected();
    test_declared_length_beyond_the_payload_is_rejected();
    test_unknown_opcode_is_rejected();
    std::cout << "ncs: 4 checks passed\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "ncs: " << error.what() << "\n";
    return 1;
  }
}
