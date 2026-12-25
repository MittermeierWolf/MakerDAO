#include <cstddef>
#include <cstdint>
#include <span>

#include "dao/content/container.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  const auto bytes = std::span<const std::byte>(
      reinterpret_cast<const std::byte*>(data), size);
  try {
    (void)dao::content::parse_container(bytes, "<fuzz>");
  } catch (const dao::content::ContainerError&) {
  }
  return 0;
}
