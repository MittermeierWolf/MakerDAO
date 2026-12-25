#include <cstddef>
#include <cstdint>
#include <span>

#include "dao/gff4/gff4.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  const auto bytes = std::span<const std::byte>(
      reinterpret_cast<const std::byte*>(data), size);
  try {
    (void)dao::gff4::parse_gff4_structure(bytes, "<fuzz>");
  } catch (const dao::gff4::GFF4Error&) {
    return 0;
  }
  try {
    (void)dao::gff4::parse_gff4(bytes, "<fuzz>");
  } catch (const dao::gff4::GFF4Error&) {
  }
  return 0;
}
