#include <cstddef>
#include <cstdint>
#include <span>

#include "dao/render/dds.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  const auto bytes = std::span<const std::byte>(
      reinterpret_cast<const std::byte*>(data), size);
  try {
    (void)dao::render::parse_dds(bytes, "<fuzz>");
  } catch (const dao::render::DDSError&) {
  }
  return 0;
}
