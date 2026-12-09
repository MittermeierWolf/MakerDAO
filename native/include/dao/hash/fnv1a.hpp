#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace dao::hash {

/// FNV-1a 64-bit, used to compare decoded trees between the C++ core and the
/// Python oracle. The canonical encoding is defined by the callers.
class Fnv1a64 {
 public:
  static constexpr std::uint64_t kOffset = 14695981039346656037ULL;
  static constexpr std::uint64_t kPrime = 1099511628211ULL;

  void add(std::span<const std::byte> bytes) {
    for (const auto value : bytes) {
      hash_ ^= std::to_integer<unsigned char>(value);
      hash_ *= kPrime;
    }
  }

  void add(std::string_view text) {
    add(std::span<const std::byte>(reinterpret_cast<const std::byte*>(text.data()), text.size()));
  }

  void u32(std::uint32_t value) {
    std::byte bytes[4];
    for (std::size_t index = 0; index < 4; ++index) {
      bytes[index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
    }
    add(bytes);
  }

  void u8(std::uint8_t value) {
    const std::byte byte = static_cast<std::byte>(value);
    add(std::span<const std::byte>(&byte, 1));
  }

  void u64(std::uint64_t value) {
    std::byte bytes[8];
    for (std::size_t index = 0; index < 8; ++index) {
      bytes[index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
    }
    add(bytes);
  }

  void i64(std::int64_t value) { u64(std::bit_cast<std::uint64_t>(value)); }
  void f32(float value) { u32(std::bit_cast<std::uint32_t>(value)); }
  void f64(double value) { u64(std::bit_cast<std::uint64_t>(value)); }

  void str(std::string_view text) {
    u32(static_cast<std::uint32_t>(text.size()));
    add(text);
  }

  [[nodiscard]] std::uint64_t value() const { return hash_; }

 private:
  std::uint64_t hash_ = kOffset;
};

}  // namespace dao::hash
