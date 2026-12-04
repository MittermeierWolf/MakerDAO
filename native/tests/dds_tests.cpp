#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/render/dds.hpp"

using dao::render::DDSError;
using dao::render::parse_dds;

namespace {

using Bytes = std::vector<std::byte>;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

void set_u32(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void set_u16(Bytes& data, std::size_t offset, std::uint16_t value) {
  for (std::size_t index = 0; index < 2; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void set_ascii(Bytes& data, std::size_t offset, std::string_view text) {
  for (std::size_t index = 0; index < text.size(); ++index) {
    data[offset + index] = static_cast<std::byte>(static_cast<unsigned char>(text[index]));
  }
}

[[nodiscard]] Bytes dds(std::uint32_t width, std::uint32_t height, std::string_view fourcc,
                        std::uint32_t bit_count, std::uint32_t r, std::uint32_t g,
                        std::uint32_t b, std::uint32_t a, const Bytes& pixels) {
  Bytes out(128, std::byte{0});
  set_ascii(out, 0, "DDS ");
  set_u32(out, 4, 124);
  set_u32(out, 8, 0x1007);
  set_u32(out, 12, height);
  set_u32(out, 16, width);
  set_u32(out, 20, static_cast<std::uint32_t>(pixels.size()));
  set_u32(out, 28, 0);
  set_u32(out, 76, 32);
  set_u32(out, 80, fourcc.empty() ? 0x41 : 0x4);
  if (!fourcc.empty()) {
    set_ascii(out, 84, fourcc);
  }
  set_u32(out, 88, bit_count);
  set_u32(out, 92, r);
  set_u32(out, 96, g);
  set_u32(out, 100, b);
  set_u32(out, 104, a);
  out.insert(out.end(), pixels.begin(), pixels.end());
  return out;
}

[[nodiscard]] Bytes dxt1_block(std::uint16_t color0, std::uint16_t color1, std::uint32_t indices) {
  Bytes block(8, std::byte{0});
  set_u16(block, 0, color0);
  set_u16(block, 2, color1);
  set_u32(block, 4, indices);
  return block;
}

void test_decodes_dxt1_opaque() {
  const auto payload = dds(4, 4, "DXT1", 0, 0, 0, 0, 0, dxt1_block(0xF800, 0x07E0, 0));
  const auto texture = parse_dds(payload);
  CHECK(texture.header.format == dao::render::DDSFormat::dxt1);
  CHECK(texture.header.width == 4);
  CHECK(texture.header.height == 4);
  const auto rgba = dao::render::decode_rgba8(texture);
  CHECK(rgba.size() == 64);
  CHECK(rgba[0] == 255 && rgba[1] == 0 && rgba[2] == 0 && rgba[3] == 255);
}

void test_decodes_dxt1_transparent() {
  const auto payload = dds(4, 4, "DXT1", 0, 0, 0, 0, 0, dxt1_block(0, 0xFFFF, 3));
  const auto rgba = dao::render::decode_rgba8(parse_dds(payload));
  CHECK(rgba[0] == 0 && rgba[1] == 0 && rgba[2] == 0 && rgba[3] == 0);
}

void test_decodes_dxt5_alpha() {
  Bytes block(16, std::byte{0});
  block[0] = std::byte{0};
  block[1] = std::byte{255};
  const auto color = dxt1_block(0xF800, 0x07E0, 0);
  std::memcpy(block.data() + 8, color.data(), color.size());
  const auto rgba = dao::render::decode_rgba8(parse_dds(dds(4, 4, "DXT5", 0, 0, 0, 0, 0, block)));
  CHECK(rgba[0] == 255 && rgba[1] == 0 && rgba[2] == 0 && rgba[3] == 0);
}

void test_decodes_uncompressed_argb4444() {
  Bytes pixel(2, std::byte{0});
  set_u16(pixel, 0, 0x1234);
  const auto rgba = dao::render::decode_rgba8(
      parse_dds(dds(1, 1, "", 16, 0x0F00, 0x00F0, 0x000F, 0xF000, pixel)));
  CHECK(rgba[0] == 0x22 && rgba[1] == 0x33 && rgba[2] == 0x44 && rgba[3] == 0x11);
}

void test_decodes_uncompressed_argb8888() {
  Bytes pixel(4, std::byte{0});
  set_u32(pixel, 0, 0xAABBCCDD);
  const auto rgba = dao::render::decode_rgba8(
      parse_dds(dds(1, 1, "", 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000, pixel)));
  CHECK(rgba[0] == 0xBB && rgba[1] == 0xCC && rgba[2] == 0xDD && rgba[3] == 0xAA);
}

void test_rejects_non_dds() {
  Bytes payload(128, std::byte{0});
  bool threw = false;
  try {
    (void)parse_dds(payload);
  } catch (const DDSError&) {
    threw = true;
  }
  CHECK(threw);
}

void test_rejects_truncated() {
  const auto full = dds(4, 4, "DXT1", 0, 0, 0, 0, 0, dxt1_block(0xF800, 0x07E0, 0));
  Bytes payload(full.begin(), full.end() - 4);
  bool threw = false;
  try {
    (void)parse_dds(payload);
  } catch (const DDSError&) {
    threw = true;
  }
  CHECK(threw);
}

void test_digest_is_deterministic() {
  const auto payload = dds(4, 4, "DXT1", 0, 0, 0, 0, 0, dxt1_block(0xF800, 0x07E0, 0));
  CHECK(parse_dds(payload).digest == parse_dds(payload).digest);
}

}  // namespace

int main() {
  const std::pair<std::string_view, void (*)()> tests[] = {
      {"decodes_dxt1_opaque", test_decodes_dxt1_opaque},
      {"decodes_dxt1_transparent", test_decodes_dxt1_transparent},
      {"decodes_dxt5_alpha", test_decodes_dxt5_alpha},
      {"decodes_uncompressed_argb4444", test_decodes_uncompressed_argb4444},
      {"decodes_uncompressed_argb8888", test_decodes_uncompressed_argb8888},
      {"rejects_non_dds", test_rejects_non_dds},
      {"rejects_truncated", test_rejects_truncated},
      {"digest_is_deterministic", test_digest_is_deterministic},
  };
  int failures = 0;
  for (const auto& [name, function] : tests) {
    try {
      function();
      std::cout << "ok   " << name << '\n';
    } catch (const std::exception& error) {
      ++failures;
      std::cerr << "FAIL " << name << ": " << error.what() << '\n';
    }
  }
  if (failures != 0) {
    std::cerr << failures << " test(s) failed\n";
    return 1;
  }
  std::cout << "all " << std::size(tests) << " tests passed\n";
  return 0;
}
