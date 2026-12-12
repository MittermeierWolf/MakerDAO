#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace dao::audio {

/// Decode raw MS-IMA ADPCM blocks into signed 16-bit samples (interleaved).
///
/// A block is 36 bytes per channel: a 4-byte header (16-bit predictor, 8-bit step
/// index, 1 reserved byte) followed by nibbles, low nibble first. Only whole blocks
/// are decoded, which matches the banks' own ``length`` field: it counts
/// ``blocks * 64`` samples for a mono block, so the trailing 0-32 bytes of a
/// payload are not samples.
class AdpcmError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

inline constexpr std::size_t kAdpcmBlockSizePerChannel = 36;
inline constexpr std::size_t kAdpcmHeaderSizePerChannel = 4;

[[nodiscard]] std::vector<std::int16_t> decode_ima_adpcm(std::span<const std::byte> payload,
                                                        int channels,
                                                        std::size_t max_samples = 0);

}  // namespace dao::audio
