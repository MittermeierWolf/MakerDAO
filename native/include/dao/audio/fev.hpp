#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace dao::audio {

/// One wave bank entry of a ``.fev``.
struct FevWaveBank {
  std::string name;
  std::uint32_t max_streams = 0;
  std::uint32_t streaming_type = 0;
};

/// A node of the ``.fev`` category tree.
struct FevCategory {
  std::string name;
  float volume = 0.0F;
  float pitch = 0.0F;
  std::vector<FevCategory> children;
};

/// Verified part of an event file: header, wave banks and category tree.
///
/// The event section after the category tree is deliberately not decoded; see
/// ``src/dao_port/fev.py`` for the measurement that ruled out the FEV1 layout.
struct FevFile {
  std::string bank_name;
  std::vector<FevWaveBank> wave_banks;
  FevCategory category;
  std::size_t unparsed_bytes = 0;

  [[nodiscard]] std::size_t category_count() const;
};

class FevError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

[[nodiscard]] FevFile read_fev(std::span<const std::byte> data);

/// Canonical projection shared with the Python oracle's digest.
[[nodiscard]] std::vector<std::byte> canonical_bytes(const FevFile& file);

[[nodiscard]] std::uint64_t fev_digest(const FevFile& file);

}  // namespace dao::audio
