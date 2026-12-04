#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dao::render {

/// The four supported pixel formats observed in the retail installation.
enum class DDSFormat : std::uint8_t {
  dxt1 = 0,
  dxt3 = 1,
  dxt5 = 2,
  uncompressed = 3,
};

[[nodiscard]] std::string_view to_string(DDSFormat format) noexcept;

/// Parsed 128-byte DDS header (4-byte magic + 124-byte DDS_HEADER).
struct DDSHeader {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint32_t mipmap_count = 0;
  DDSFormat format = DDSFormat::dxt1;
  std::string fourcc;
  std::uint32_t bit_count = 0;
  std::uint32_t red_mask = 0;
  std::uint32_t green_mask = 0;
  std::uint32_t blue_mask = 0;
  std::uint32_t alpha_mask = 0;
  std::uint32_t pitch_or_linear_size = 0;
};

/// One decoded ``.dds`` payload. ``data`` is the pixel bytes after the header.
struct DDS {
  DDSHeader header;
  std::vector<std::byte> data;
  std::uint64_t digest = 0;
};

class DDSError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Decode one in-memory ``.dds`` payload and its top mip level.
[[nodiscard]] DDS parse_dds(std::span<const std::byte> data, std::string source = {});

/// Read one ``.dds`` file from disk.
[[nodiscard]] DDS read_dds(const std::filesystem::path& path);

/// Decode the top mip level to tightly packed 8-bit RGBA (row-major,
/// top-left origin). Only level 0 is decoded.
[[nodiscard]] std::vector<std::uint8_t> decode_rgba8(const DDS& texture);

}  // namespace dao::render
