#include <cstddef>
#include <cstdint>
#include <span>

#include "dao/world/mesh.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  const auto bytes = std::span<const std::byte>(
      reinterpret_cast<const std::byte*>(data), size);
  try {
    (void)dao::world::parse_msh(bytes, "<fuzz>");
  } catch (const dao::world::MeshError&) {
  }
  return 0;
}
