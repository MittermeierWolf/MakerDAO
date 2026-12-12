#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace dao::audio {

/// A sample table entry of an FMOD sample bank (``.fsb``).
struct FsbSample {
  std::string name;
  std::uint32_t length = 0;
  std::uint32_t size = 0;
  std::uint32_t flags = 0;
  std::uint32_t offset = 0;
  std::int32_t frequency = 0;
  std::uint16_t channels = 0;
  std::uint32_t loop_start = 0;
  std::uint32_t loop_end = 0;
};

/// A decoded FSB4 bank. Audio payloads stay on disk; only the table is decoded.
struct FsbBank {
  std::uint32_t sample_count = 0;
  std::uint32_t version = 0;
  std::uint32_t flags = 0;
  std::vector<FsbSample> samples;
};

class FsbError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Decode the header and per-sample table of an ``FSB4`` payload.
[[nodiscard]] FsbBank read_fsb(std::span<const std::byte> data);

/// Canonical projection shared with the Python oracle's digest.
[[nodiscard]] std::vector<std::byte> canonical_bytes(const FsbBank& bank);

/// FNV-1a 64 over the canonical projection.
[[nodiscard]] std::uint64_t bank_digest(const FsbBank& bank);

/// ``mp3``, ``ima_adpcm`` or ``unknown_0x...`` from the sample flags.
[[nodiscard]] std::string sample_codec(const FsbSample& sample);

}  // namespace dao::audio
