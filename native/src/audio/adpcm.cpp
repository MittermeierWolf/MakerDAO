#include "dao/audio/adpcm.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace dao::audio {
namespace {

constexpr std::array<int, 89> kStepTable = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,
    25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,
    88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,   253,   279,
    307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,   876,   963,
    1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749,  3024,  3327,
    3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};

constexpr std::array<int, 16> kIndexTable = {-1, -1, -1, -1, 2, 4, 6, 8,
                                             -1, -1, -1, -1, 2, 4, 6, 8};

}  // namespace

std::vector<std::int16_t> decode_ima_adpcm(std::span<const std::byte> payload, int channels,
                                           std::size_t max_samples) {
  if (channels < 1 || channels > 8) {
    throw AdpcmError("unsupported channel count " + std::to_string(channels));
  }
  const std::size_t block = kAdpcmBlockSizePerChannel * static_cast<std::size_t>(channels);
  const std::size_t headers = kAdpcmHeaderSizePerChannel * static_cast<std::size_t>(channels);
  if (block <= headers) {
    throw AdpcmError("block size smaller than its headers");
  }

  const std::size_t usable = payload.size() / block * block;
  // Each data byte carries two samples and every channel's samples are emitted,
  // so the count does not divide by the channel number.
  const std::size_t samples_per_block = (block - headers) * 2;
  std::size_t total = usable / block * samples_per_block;
  if (max_samples != 0) {
    total = std::min(total, max_samples);
  }

  std::vector<std::int16_t> out;
  out.reserve(total);

  for (std::size_t start = 0; start < usable && out.size() < total; start += block) {
    std::vector<int> predictor(static_cast<std::size_t>(channels), 0);
    std::vector<int> index(static_cast<std::size_t>(channels), 0);
    for (int channel = 0; channel < channels; ++channel) {
      const std::size_t header = start + static_cast<std::size_t>(channel) * kAdpcmHeaderSizePerChannel;
      const auto low = std::to_integer<unsigned char>(payload[header]);
      const auto high = std::to_integer<unsigned char>(payload[header + 1]);
      predictor[static_cast<std::size_t>(channel)] =
          static_cast<std::int16_t>(static_cast<std::uint16_t>(low | (high << 8)));
      int step_index = std::to_integer<unsigned char>(payload[header + 2]);
      index[static_cast<std::size_t>(channel)] = std::clamp(step_index, 0, 88);
    }

    std::size_t cursor = start + headers;
    std::size_t remaining = block - headers;
    int channel = 0;
    while (remaining > 0) {
      const std::size_t group = std::min<std::size_t>(4, remaining);
      for (std::size_t byte_index = 0; byte_index < group; ++byte_index) {
        const auto packed = std::to_integer<unsigned char>(payload[cursor + byte_index]);
        const std::array<int, 2> nibbles = {packed & 0x0F, (packed >> 4) & 0x0F};
        for (const int nibble : nibbles) {
          const std::size_t slot = static_cast<std::size_t>(channel);
          const int step = kStepTable[static_cast<std::size_t>(index[slot])];
          int difference = step >> 3;
          if ((nibble & 0x01) != 0) {
            difference += step >> 2;
          }
          if ((nibble & 0x02) != 0) {
            difference += step >> 1;
          }
          if ((nibble & 0x04) != 0) {
            difference += step;
          }
          if ((nibble & 0x08) != 0) {
            predictor[slot] -= difference;
          } else {
            predictor[slot] += difference;
          }
          predictor[slot] = std::clamp(predictor[slot], -32768, 32767);
          index[slot] = std::clamp(index[slot] + kIndexTable[static_cast<std::size_t>(nibble)], 0, 88);
          if (out.size() < total) {
            out.push_back(static_cast<std::int16_t>(predictor[slot]));
          }
        }
      }
      cursor += group;
      remaining -= group;
      channel = (channel + 1) % channels;
    }
  }
  return out;
}

}  // namespace dao::audio
