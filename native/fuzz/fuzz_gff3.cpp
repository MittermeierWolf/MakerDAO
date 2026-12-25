#include <cstddef>
#include <cstdint>
#include <span>

#include "dao/gff3/gff3.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  const auto bytes = std::span<const std::byte>(
      reinterpret_cast<const std::byte*>(data), size);
  try {
    (void)dao::gff3::parse_gff3(bytes, "<fuzz>");
  } catch (const dao::gff3::GFF3Error&) {
  }
  return 0;
}
