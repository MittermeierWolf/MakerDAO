#include "dao/audio/fsb.hpp"

#include <array>
#include <cstdio>
#include <cstring>
#include <string>

#include "dao/hash/fnv1a.hpp"

namespace dao::audio {
namespace {

constexpr std::uint32_t kHeaderSize = 48;
constexpr std::uint32_t kSampleRecordSize = 80;
constexpr std::uint32_t kHeaderFlagSimpleInfo = 0x0000'0002;
constexpr std::uint32_t kSampleFlagMp3 = 0x0000'0200;
constexpr std::uint32_t kSampleFlagImaAdpcm = 0x0040'0000;

[[nodiscard]] std::uint16_t read_u16(std::span<const std::byte> data, std::size_t offset) {
  if (offset + 2 > data.size()) {
    throw FsbError("truncated 16-bit field at " + std::to_string(offset));
  }
  return static_cast<std::uint16_t>(std::to_integer<unsigned char>(data[offset]) |
                                    (std::to_integer<unsigned char>(data[offset + 1]) << 8));
}

[[nodiscard]] std::uint32_t read_u32(std::span<const std::byte> data, std::size_t offset) {
  if (offset + 4 > data.size()) {
    throw FsbError("truncated 32-bit field at " + std::to_string(offset));
  }
  std::uint32_t value = 0;
  for (std::size_t index = 0; index < 4; ++index) {
    value |= static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[offset + index]))
             << (8 * index);
  }
  return value;
}

[[nodiscard]] std::int32_t read_i32(std::span<const std::byte> data, std::size_t offset) {
  return static_cast<std::int32_t>(read_u32(data, offset));
}

void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    out.push_back(static_cast<std::byte>((value >> (8 * index)) & 0xFF));
  }
}

void append_u16(std::vector<std::byte>& out, std::uint16_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFF));
  out.push_back(static_cast<std::byte>((value >> 8) & 0xFF));
}

}  // namespace

FsbBank read_fsb(std::span<const std::byte> data) {
  if (data.size() < kHeaderSize) {
    throw FsbError("short FSB header: " + std::to_string(data.size()) + " bytes");
  }
  const auto* head = reinterpret_cast<const char*>(data.data());
  if (std::string_view(head, 4) != "FSB4") {
    throw FsbError("not an FSB4 bank");
  }

  FsbBank bank;
  bank.sample_count = read_u32(data, 4);
  const std::uint32_t info_size = read_u32(data, 8);
  const std::uint32_t data_size = read_u32(data, 12);
  bank.version = read_u32(data, 16);
  bank.flags = read_u32(data, 20);

  const std::size_t table_end = kHeaderSize + info_size;
  if (table_end > data.size()) {
    throw FsbError("sample table runs past the payload");
  }
  if (kHeaderSize + info_size + data_size > data.size()) {
    // Some banks under-declare the data size; the table is authoritative.
  }

  const bool simple_info = (bank.flags & kHeaderFlagSimpleInfo) != 0;
  bank.samples.reserve(bank.sample_count);
  std::size_t cursor = kHeaderSize;
  std::uint32_t data_offset = table_end;

  for (std::uint32_t index = 0; index < bank.sample_count; ++index) {
    FsbSample sample;
    if (simple_info && index > 0 && !bank.samples.empty()) {
      sample = bank.samples.back();
      sample.name.clear();
      sample.length = read_u32(data, cursor);
      sample.size = read_u32(data, cursor + 4);
      cursor += 8;
    } else {
      const std::uint16_t record_size = read_u16(data, cursor);
      if (record_size < kSampleRecordSize) {
        throw FsbError("sample " + std::to_string(index) + " declares a " +
                       std::to_string(record_size) + "-byte record");
      }
      const std::size_t record_start = cursor;
      if (record_start + record_size > data.size()) {
        throw FsbError("sample " + std::to_string(index) + " record runs past the payload");
      }
      const std::size_t base = cursor + 2;
      const char* name = reinterpret_cast<const char*>(data.data() + base);
      sample.name.assign(name, strnlen(name, 30));
      sample.length = read_u32(data, base + 30);
      sample.size = read_u32(data, base + 34);
      sample.loop_start = read_u32(data, base + 38);
      sample.loop_end = read_u32(data, base + 42);
      sample.flags = read_u32(data, base + 46);
      sample.frequency = read_i32(data, base + 50);
      // volume @54, pan @56, priority @58, channels @60.
      sample.channels = read_u16(data, base + 60);
      // The record size covers the whole record, its 2-byte length included.
      cursor = record_start + record_size;
    }
    sample.offset = data_offset;
    data_offset += sample.size;
    bank.samples.push_back(std::move(sample));
  }
  return bank;
}

std::vector<std::byte> canonical_bytes(const FsbBank& bank) {
  std::vector<std::byte> out;
  out.reserve(16 + bank.samples.size() * 40);
  append_u32(out, bank.sample_count);
  append_u32(out, bank.version);
  append_u32(out, bank.flags);
  for (const auto& sample : bank.samples) {
    append_u16(out, static_cast<std::uint16_t>(sample.name.size()));
    out.insert(out.end(), reinterpret_cast<const std::byte*>(sample.name.data()),
               reinterpret_cast<const std::byte*>(sample.name.data()) + sample.name.size());
    append_u32(out, sample.length);
    append_u32(out, sample.size);
    append_u32(out, sample.flags);
    append_u32(out, sample.offset);
    append_u32(out, static_cast<std::uint32_t>(sample.frequency));
    append_u16(out, sample.channels);
    append_u32(out, sample.loop_start);
    append_u32(out, sample.loop_end);
  }
  return out;
}

std::uint64_t bank_digest(const FsbBank& bank) {
  dao::hash::Fnv1a64 hasher;
  const auto bytes = canonical_bytes(bank);
  hasher.add(bytes);
  return hasher.value();
}

std::string sample_codec(const FsbSample& sample) {
  if ((sample.flags & kSampleFlagMp3) != 0) {
    return "mp3";
  }
  if ((sample.flags & kSampleFlagImaAdpcm) != 0) {
    return "ima_adpcm";
  }
  std::array<char, 32> buffer{};
  std::snprintf(buffer.data(), buffer.size(), "unknown_0x%08x", sample.flags);
  return buffer.data();
}

}  // namespace dao::audio
