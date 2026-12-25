#include <cstddef>
#include <cstdint>
#include <span>

#include "dao/content/ncs.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  const auto bytes = std::span<const std::byte>(
      reinterpret_cast<const std::byte*>(data), size);
  try {
    (void)dao::content::read_ncs_bytes(bytes, "<fuzz>");
  } catch (const dao::content::NcsError&) {
  }
  return 0;
}
