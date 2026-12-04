#include "dao/render/dds.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "dao/hash/fnv1a.hpp"

namespace dao::render {
namespace {

constexpr std::size_t kHeaderSize = 128;  // 4-byte magic + 124-byte DDS_HEADER

constexpr std::uint32_t kDdpfAlphaPixels = 0x1;
constexpr std::uint32_t kDdpfAlpha = 0x2;
constexpr std::uint32_t kDdpfFourCC = 0x4;
constexpr std::uint32_t kDdpfRgb = 0x40;
constexpr std::uint32_t kDdpfLuminance = 0x20000;

constexpr std::array<std::byte, 4> kDxt1 = {std::byte{'D'}, std::byte{'X'}, std::byte{'T'},
                                            std::byte{'1'}};
constexpr std::array<std::byte, 4> kDxt3 = {std::byte{'D'}, std::byte{'X'}, std::byte{'T'},
                                            std::byte{'3'}};
constexpr std::array<std::byte, 4> kDxt5 = {std::byte{'D'}, std::byte{'X'}, std::byte{'T'},
                                            std::byte{'5'}};

[[nodiscard]] std::uint32_t u32le(std::span<const std::byte> data, std::size_t offset) {
  std::uint32_t value = 0;
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}

[[nodiscard]] std::uint16_t u16le(std::span<const std::byte> data, std::size_t offset) {
  std::uint16_t value = 0;
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}

[[nodiscard]] bool fourcc_is(std::span<const std::byte> data, std::size_t offset,
                             const std::array<std::byte, 4>& fourcc) {
  return std::equal(fourcc.begin(), fourcc.end(), data.begin() + static_cast<std::ptrdiff_t>(offset));
}

[[nodiscard]] std::size_t surface_size(const DDSHeader& header) {
  if (header.format != DDSFormat::uncompressed) {
    const std::size_t block_bytes = header.format == DDSFormat::dxt1 ? 8 : 16;
    const std::size_t blocks_x = (static_cast<std::size_t>(header.width) + 3) / 4;
    const std::size_t blocks_y = (static_cast<std::size_t>(header.height) + 3) / 4;
    return blocks_x * blocks_y * block_bytes;
  }
  return static_cast<std::size_t>(header.width) * header.height * (header.bit_count / 8);
}

struct Rgba {
  std::uint8_t r, g, b, a;
};

[[nodiscard]] Rgba rgb565(std::uint16_t value) {
  const std::uint8_t r5 = (value >> 11) & 0x1F;
  const std::uint8_t g6 = (value >> 5) & 0x3F;
  const std::uint8_t b5 = value & 0x1F;
  return Rgba{static_cast<std::uint8_t>((r5 << 3) | (r5 >> 2)),
              static_cast<std::uint8_t>((g6 << 2) | (g6 >> 4)),
              static_cast<std::uint8_t>((b5 << 3) | (b5 >> 2)), 255};
}

[[nodiscard]] std::array<Rgba, 16> dxt1_color_block(std::span<const std::byte> block) {
  const std::uint16_t color0 = u16le(block, 0);
  const std::uint16_t color1 = u16le(block, 2);
  const Rgba c0 = rgb565(color0);
  const Rgba c1 = rgb565(color1);
  std::array<Rgba, 4> palette{};
  if (color0 > color1) {
    palette[0] = Rgba{c0.r, c0.g, c0.b, 255};
    palette[1] = Rgba{c1.r, c1.g, c1.b, 255};
    palette[2] = Rgba{static_cast<std::uint8_t>((2 * c0.r + c1.r) / 3),
                      static_cast<std::uint8_t>((2 * c0.g + c1.g) / 3),
                      static_cast<std::uint8_t>((2 * c0.b + c1.b) / 3), 255};
    palette[3] = Rgba{static_cast<std::uint8_t>((c0.r + 2 * c1.r) / 3),
                      static_cast<std::uint8_t>((c0.g + 2 * c1.g) / 3),
                      static_cast<std::uint8_t>((c0.b + 2 * c1.b) / 3), 255};
  } else {
    palette[0] = Rgba{c0.r, c0.g, c0.b, 255};
    palette[1] = Rgba{c1.r, c1.g, c1.b, 255};
    palette[2] = Rgba{static_cast<std::uint8_t>((c0.r + c1.r) / 2),
                      static_cast<std::uint8_t>((c0.g + c1.g) / 2),
                      static_cast<std::uint8_t>((c0.b + c1.b) / 2), 255};
    palette[3] = Rgba{0, 0, 0, 0};
  }
  const std::uint32_t bits = u32le(block, 4);
  std::array<Rgba, 16> pixels{};
  for (std::size_t index = 0; index < 16; ++index) {
    pixels[index] = palette[(bits >> (2 * index)) & 0x3];
  }
  return pixels;
}

[[nodiscard]] std::array<std::uint8_t, 16> dxt3_alpha(std::span<const std::byte> block) {
  std::array<std::uint8_t, 16> alphas{};
  for (std::size_t row = 0; row < 4; ++row) {
    const std::uint16_t value = u16le(block, row * 2);
    for (std::size_t col = 0; col < 4; ++col) {
      const std::uint8_t nibble = (value >> (4 * col)) & 0xF;
      alphas[row * 4 + col] = static_cast<std::uint8_t>((nibble << 4) | nibble);
    }
  }
  return alphas;
}

[[nodiscard]] std::array<std::uint8_t, 16> dxt5_alpha(std::span<const std::byte> block) {
  const std::uint8_t a0 = std::to_integer<std::uint8_t>(block[0]);
  const std::uint8_t a1 = std::to_integer<std::uint8_t>(block[1]);
  std::array<std::uint8_t, 8> table{};
  if (a0 > a1) {
    table = {
        a0, a1,
        static_cast<std::uint8_t>((6 * a0 + a1) / 7),
        static_cast<std::uint8_t>((5 * a0 + 2 * a1) / 7),
        static_cast<std::uint8_t>((4 * a0 + 3 * a1) / 7),
        static_cast<std::uint8_t>((3 * a0 + 4 * a1) / 7),
        static_cast<std::uint8_t>((2 * a0 + 5 * a1) / 7),
        static_cast<std::uint8_t>((a0 + 6 * a1) / 7),
    };
  } else {
    table = {
        a0, a1,
        static_cast<std::uint8_t>((4 * a0 + a1) / 5),
        static_cast<std::uint8_t>((3 * a0 + 2 * a1) / 5),
        static_cast<std::uint8_t>((2 * a0 + 3 * a1) / 5),
        static_cast<std::uint8_t>((a0 + 4 * a1) / 5),
        0, 255,
    };
  }
  std::uint64_t indices = 0;
  std::memcpy(&indices, block.data() + 2, sizeof(indices));
  std::array<std::uint8_t, 16> alphas{};
  for (std::size_t index = 0; index < 16; ++index) {
    alphas[index] = table[(indices >> (3 * index)) & 0x7];
  }
  return alphas;
}

[[nodiscard]] std::vector<std::uint8_t> decode_blocked(const DDSHeader& header,
                                                       std::span<const std::byte> data) {
  std::vector<std::uint8_t> out(static_cast<std::size_t>(header.width) * header.height * 4, 0);
  const std::size_t blocks_x = (static_cast<std::size_t>(header.width) + 3) / 4;
  const std::size_t blocks_y = (static_cast<std::size_t>(header.height) + 3) / 4;
  const std::size_t block_bytes = header.format == DDSFormat::dxt1 ? 8 : 16;
  for (std::size_t by = 0; by < blocks_y; ++by) {
    for (std::size_t bx = 0; bx < blocks_x; ++bx) {
      const std::size_t base = (by * blocks_x + bx) * block_bytes;
      const auto block = data.subspan(base, block_bytes);
      std::array<Rgba, 16> colors = dxt1_color_block(
          header.format == DDSFormat::dxt1 ? block : block.subspan(8));
      std::array<std::uint8_t, 16> alphas{};
      if (header.format == DDSFormat::dxt3) {
        alphas = dxt3_alpha(block);
      } else if (header.format == DDSFormat::dxt5) {
        alphas = dxt5_alpha(block);
      } else {
        alphas.fill(255);
      }
      for (std::size_t py = 0; py < 4; ++py) {
        for (std::size_t px = 0; px < 4; ++px) {
          const std::size_t x = bx * 4 + px;
          const std::size_t y = by * 4 + py;
          if (x >= header.width || y >= header.height) {
            continue;
          }
          const Rgba color = colors[py * 4 + px];
          const std::size_t offset = (y * header.width + x) * 4;
          out[offset + 0] = color.r;
          out[offset + 1] = color.g;
          out[offset + 2] = color.b;
          out[offset + 3] = header.format == DDSFormat::dxt1 ? color.a : alphas[py * 4 + px];
        }
      }
    }
  }
  return out;
}

[[nodiscard]] std::size_t channel_shift(std::uint32_t mask) {
  std::size_t shift = 0;
  std::uint32_t value = mask;
  while (value != 0 && (value & 1) == 0) {
    value >>= 1;
    ++shift;
  }
  return shift;
}

[[nodiscard]] std::uint32_t channel_width(std::uint32_t mask) {
  if (mask == 0) {
    return 0;
  }
  return 32 - static_cast<std::uint32_t>(std::countl_zero(mask)) -
         static_cast<std::uint32_t>(channel_shift(mask));
}

[[nodiscard]] std::uint8_t expand_channel(std::uint32_t value, std::uint32_t width) {
  if (width >= 8) {
    return static_cast<std::uint8_t>(width > 8 ? (value >> (width - 8)) : value);
  }
  return static_cast<std::uint8_t>((value << (8 - width)) | (value >> std::max(0u, 2 * width - 8)));
}

[[nodiscard]] std::vector<std::uint8_t> decode_uncompressed(const DDSHeader& header,
                                                            std::span<const std::byte> data) {
  const std::size_t bytes_per_pixel = header.bit_count / 8;
  if (bytes_per_pixel == 0) {
    throw DDSError("DDS payload has a zero bit count");
  }
  if (data.size() < static_cast<std::size_t>(header.width) * header.height * bytes_per_pixel) {
    throw DDSError("DDS payload is truncated");
  }
  std::vector<std::uint8_t> out(static_cast<std::size_t>(header.width) * header.height * 4, 0);
  const std::size_t r_shift = channel_shift(header.red_mask);
  const std::size_t g_shift = channel_shift(header.green_mask);
  const std::size_t b_shift = channel_shift(header.blue_mask);
  const std::size_t a_shift = channel_shift(header.alpha_mask);
  const std::uint32_t r_width = channel_width(header.red_mask);
  const std::uint32_t g_width = channel_width(header.green_mask);
  const std::uint32_t b_width = channel_width(header.blue_mask);
  const std::uint32_t a_width = channel_width(header.alpha_mask);
  for (std::size_t index = 0; index < static_cast<std::size_t>(header.width) * header.height;
       ++index) {
    const std::size_t base = index * bytes_per_pixel;
    std::uint32_t packed = 0;
    std::memcpy(&packed, data.data() + base, bytes_per_pixel);
    std::uint8_t r, g, b, a;
    if (header.red_mask != 0 || header.green_mask != 0 || header.blue_mask != 0) {
      r = r_width ? expand_channel((packed >> r_shift) & (header.red_mask >> r_shift), r_width) : 0;
      g = g_width ? expand_channel((packed >> g_shift) & (header.green_mask >> g_shift), g_width) : 0;
      b = b_width ? expand_channel((packed >> b_shift) & (header.blue_mask >> b_shift), b_width) : 0;
    } else {
      const std::uint8_t lum = expand_channel(packed & ((1u << header.bit_count) - 1),
                                              header.bit_count);
      r = g = b = lum;
    }
    a = a_width ? expand_channel((packed >> a_shift) & (header.alpha_mask >> a_shift), a_width) : 255;
    const std::size_t offset = index * 4;
    out[offset + 0] = r;
    out[offset + 1] = g;
    out[offset + 2] = b;
    out[offset + 3] = a;
  }
  return out;
}

[[nodiscard]] std::vector<std::byte> read_file(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw DDSError("cannot open " + path.string());
  }
  input.seekg(0, std::ios::end);
  const auto size = input.tellg();
  if (size < 0) {
    throw DDSError("cannot size " + path.string());
  }
  input.seekg(0, std::ios::beg);
  std::vector<std::byte> data(static_cast<std::size_t>(size));
  input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
  if (!input) {
    throw DDSError("cannot read " + path.string());
  }
  return data;
}

}  // namespace

std::string_view to_string(DDSFormat format) noexcept {
  switch (format) {
    case DDSFormat::dxt1:
      return "dxt1";
    case DDSFormat::dxt3:
      return "dxt3";
    case DDSFormat::dxt5:
      return "dxt5";
    case DDSFormat::uncompressed:
      return "uncompressed";
  }
  return "unknown";
}

std::vector<std::uint8_t> decode_rgba8(const DDS& texture) {
  const auto& header = texture.header;
  const std::size_t size = surface_size(header);
  if (texture.data.size() < size) {
    throw DDSError("DDS payload is truncated");
  }
  const auto span = std::span<const std::byte>(texture.data.data(), size);
  if (header.format == DDSFormat::dxt1) {
    return decode_blocked(header, span);
  }
  if (header.format == DDSFormat::dxt3 || header.format == DDSFormat::dxt5) {
    return decode_blocked(header, span);
  }
  return decode_uncompressed(header, span);
}

DDS parse_dds(std::span<const std::byte> data, std::string source) {
  static_cast<void>(source);
  if (data.size() < kHeaderSize || data[0] != std::byte{'D'} || data[1] != std::byte{'D'} ||
      data[2] != std::byte{'S'} || data[3] != std::byte{' '}) {
    throw DDSError("not a DDS payload (missing 'DDS ' magic)");
  }
  DDSHeader header;
  header.width = u32le(data, 16);
  header.height = u32le(data, 12);
  header.mipmap_count = u32le(data, 28);
  header.bit_count = u32le(data, 88);
  header.red_mask = u32le(data, 92);
  header.green_mask = u32le(data, 96);
  header.blue_mask = u32le(data, 100);
  header.alpha_mask = u32le(data, 104);
  header.pitch_or_linear_size = u32le(data, 20);
  const std::uint32_t pf_flags = u32le(data, 80);
  if (header.width == 0 || header.height == 0) {
    throw DDSError("DDS payload has a zero dimension");
  }
  if ((pf_flags & kDdpfFourCC) != 0) {
    if (fourcc_is(data, 84, kDxt1)) {
      header.format = DDSFormat::dxt1;
      header.fourcc = "DXT1";
    } else if (fourcc_is(data, 84, kDxt3)) {
      header.format = DDSFormat::dxt3;
      header.fourcc = "DXT3";
    } else if (fourcc_is(data, 84, kDxt5)) {
      header.format = DDSFormat::dxt5;
      header.fourcc = "DXT5";
    } else {
      throw DDSError("unsupported DDS fourcc");
    }
  } else if ((pf_flags & (kDdpfRgb | kDdpfLuminance | kDdpfAlpha | kDdpfAlphaPixels)) != 0) {
    header.format = DDSFormat::uncompressed;
  } else {
    throw DDSError("DDS payload has no readable pixel format");
  }

  DDS texture;
  texture.header = header;
  texture.data.assign(data.begin() + static_cast<std::ptrdiff_t>(kHeaderSize), data.end());
  const auto rgba = decode_rgba8(texture);

  hash::Fnv1a64 digest;
  digest.u32(header.width);
  digest.u32(header.height);
  digest.str(to_string(header.format));
  digest.u32(header.mipmap_count);
  digest.u32(header.bit_count);
  digest.u32(header.red_mask);
  digest.u32(header.green_mask);
  digest.u32(header.blue_mask);
  digest.u32(header.alpha_mask);
  digest.u32(static_cast<std::uint32_t>(rgba.size()));
  digest.add(std::span<const std::byte>(reinterpret_cast<const std::byte*>(rgba.data()),
                                        rgba.size()));
  texture.digest = digest.value();
  return texture;
}

DDS read_dds(const std::filesystem::path& path) {
  const auto data = read_file(path);
  return parse_dds(data, path.string());
}

}  // namespace dao::render
