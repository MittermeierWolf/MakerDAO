#include <cstddef>
#include <cstdint>
#include <span>

#include "dao/physics/opf_scene.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  const auto bytes = std::span<const std::byte>(
      reinterpret_cast<const std::byte*>(data), size);
  try {
    (void)dao::physics::parse_opf_document(bytes);
  } catch (const dao::physics::OpfSceneError&) {
  }
  try {
    (void)dao::physics::parse_physics_scene(bytes, "<fuzz>");
  } catch (const dao::physics::OpfSceneError&) {
  }
  try {
    (void)dao::physics::parse_collision_scene(bytes, "<fuzz>");
  } catch (const dao::physics::OpfSceneError&) {
  }
  return 0;
}
