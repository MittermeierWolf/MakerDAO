#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

namespace dao {

/// Raised when a read would leave the bounds of the buffer.
class ByteRangeError : public std::out_of_range {
 public:
  ByteRangeError(std::size_t offset, std::size_t count, std::size_t size)
      : std::out_of_range("read of " + std::to_string(count) + " byte(s) at offset " +
                          std::to_string(offset) + " exceeds a " + std::to_string(size) +
                          "-byte buffer") {}
};

/// Bounds-checked little-endian reader over a borrowed byte buffer.
class ByteReader {
 public:
  explicit ByteReader(std::span<const std::byte> data) noexcept : data_(data) {}

  [[nodiscard]] std::size_t size() const noexcept { return data_.size(); }

  [[nodiscard]] std::uint8_t u8(std::size_t offset) const {
    require(offset, 1);
    return std::to_integer<std::uint8_t>(data_[offset]);
  }

  [[nodiscard]] std::uint16_t u16le(std::size_t offset) const {
    require(offset, 2);
    return static_cast<std::uint16_t>(
        std::to_integer<std::uint16_t>(data_[offset]) |
        (static_cast<std::uint16_t>(std::to_integer<std::uint16_t>(data_[offset + 1])) << 8));
  }

  [[nodiscard]] std::uint32_t u32le(std::size_t offset) const {
    require(offset, 4);
    return static_cast<std::uint32_t>(
        std::to_integer<std::uint32_t>(data_[offset]) |
        (std::to_integer<std::uint32_t>(data_[offset + 1]) << 8) |
        (std::to_integer<std::uint32_t>(data_[offset + 2]) << 16) |
        (std::to_integer<std::uint32_t>(data_[offset + 3]) << 24));
  }

  [[nodiscard]] std::span<const std::byte> bytes(std::size_t offset, std::size_t count) const {
    require(offset, count);
    return data_.subspan(offset, count);
  }

 private:
  void require(std::size_t offset, std::size_t count) const {
    if (offset > data_.size() || count > data_.size() - offset) {
      throw ByteRangeError(offset, count, data_.size());
    }
  }

  std::span<const std::byte> data_;
};

}  // namespace dao
