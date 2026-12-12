// Unit tests for the IMA ADPCM decoder, using blocks whose expected output can be
// derived by hand from the step table.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "dao/audio/adpcm.hpp"

namespace {

int failures = 0;

void check(bool condition, const char* what) {
  if (!condition) {
    std::fprintf(stderr, "check failed: %s\n", what);
    ++failures;
  }
}

/// A mono block: 4-byte header (predictor, index, reserved) then nibble bytes.
std::vector<std::byte> mono_block(std::int16_t predictor, std::uint8_t index,
                                  const std::vector<std::uint8_t>& data) {
  std::vector<std::byte> block(36, std::byte{0});
  block[0] = static_cast<std::byte>(predictor & 0xFF);
  block[1] = static_cast<std::byte>((predictor >> 8) & 0xFF);
  block[2] = static_cast<std::byte>(index);
  block[3] = std::byte{0};
  for (std::size_t i = 0; i < data.size() && i < 32; ++i) {
    block[4 + i] = static_cast<std::byte>(data[i]);
  }
  return block;
}

void test_all_low_nibble_one_ascends() {
  // Every nibble is 1: from predictor 0 / index 0 the first step is 7>>3 = 0 plus
  // 7>>2 = 1, so samples are 1, 2, 3, ... and must be consecutive.
  const auto block = mono_block(0, 0, std::vector<std::uint8_t>(32, 0x11));
  const auto pcm = dao::audio::decode_ima_adpcm(block, 1);
  check(pcm.size() == 64, "one block yields 64 mono samples");
  for (std::size_t i = 0; i < pcm.size(); ++i) {
    if (pcm[i] != static_cast<std::int16_t>(i + 1)) {
      std::fprintf(stderr, "  sample %zu = %d, expected %zu\n", i, pcm[i], i + 1);
      check(false, "nibble 1 ascends by one");
      return;
    }
  }
}

void test_zero_nibbles_stay_flat() {
  const auto block = mono_block(0, 0, std::vector<std::uint8_t>(32, 0x00));
  const auto pcm = dao::audio::decode_ima_adpcm(block, 1);
  for (const auto value : pcm) {
    check(value == 0, "zero nibbles keep the predictor at zero");
  }
}

void test_high_nibble_subtracts() {
  // 0x91 at data byte 6 means samples 12 and 13 are +1 then -1.
  std::vector<std::uint8_t> data(32, 0x00);
  data[6] = 0x91;
  const auto block = mono_block(0, 0, data);
  const auto pcm = dao::audio::decode_ima_adpcm(block, 1);
  check(pcm.size() == 64, "block length");
  for (std::size_t i = 0; i < 12; ++i) {
    check(pcm[i] == 0, "leading zeros");
  }
  check(pcm[12] == 1, "low nibble 1 raises the predictor");
  // Nibble 9 subtracts step>>2 = 1 from 1, so it lands back on zero, not below it.
  check(pcm[13] == 0, "high nibble 9 lowers the predictor back to zero");
}

void test_predictor_seed_is_used() {
  const auto block = mono_block(1000, 10, std::vector<std::uint8_t>(32, 0x00));
  const auto pcm = dao::audio::decode_ima_adpcm(block, 1);
  // A zero nibble still adds step>>3, so the value drifts up from the seed.
  check(pcm[0] > 1000, "decoding starts from the block predictor");
}

void test_stereo_block_interleaves_groups() {
  // Two channels: headers for L and R, then 4 bytes L, 4 bytes R, alternating.
  std::vector<std::byte> block(72, std::byte{0});
  const std::int16_t left_seed = 100;
  const std::int16_t right_seed = -100;
  std::memcpy(&block[0], &left_seed, 2);
  std::memcpy(&block[4], &right_seed, 2);
  // Data is 4 bytes of the left channel, then 4 of the right, alternating.
  for (std::size_t group = 0; group < 8; ++group) {
    for (std::size_t byte = 0; byte < 4; ++byte) {
      block[8 + group * 8 + byte] = std::byte{0x11};
      block[8 + group * 8 + 4 + byte] = std::byte{0x11};
    }
  }
  const auto pcm = dao::audio::decode_ima_adpcm(block, 2);
  check(pcm.size() == 128, "stereo block yields 64 frames");
  // The first 8 samples per group belong to the left channel, then 8 to the right.
  check(pcm[0] > left_seed, "left channel ascends");
  check(pcm[8] > right_seed && pcm[8] < 0, "right channel ascends from its seed");
}

}  // namespace

int main() {
  test_all_low_nibble_one_ascends();
  test_zero_nibbles_stay_flat();
  test_high_nibble_subtracts();
  test_predictor_seed_is_used();
  test_stereo_block_interleaves_groups();
  if (failures != 0) {
    std::fprintf(stderr, "adpcm tests failed: %d\n", failures);
    return 1;
  }
  std::printf("adpcm tests passed\n");
  return 0;
}
