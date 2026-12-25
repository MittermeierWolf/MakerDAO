#include <cstddef>
#include <cstdint>
#include <span>

#include "dao/physics/phy_scene.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  const auto bytes = std::span<const std::byte>(
      reinterpret_cast<const std::byte*>(data), size);
  try {
    (void)dao::physics::parse_phy(bytes, "<fuzz>");
  } catch (const dao::physics::PhySceneError&) {
  }
  try {
    (void)dao::physics::parse_mesh_blob(bytes);
  } catch (const dao::physics::PhySceneError&) {
  }
  return 0;
}
