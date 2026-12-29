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

/// One wave -> event mapping of a ``.fev``. ``sample_index`` is verified against
/// the wave bank; ``duration_ms`` agrees with the bank's sample length within the
/// MP3 encoder delay and is therefore inferred metadata, not a proven field.
struct FevSoundEntry {
  std::string wave;
  std::string event;
  std::uint32_t sample_index = 0;
  std::uint32_t duration_ms = 0;
  std::uint32_t volume = 0;
};

/// One wave reference of a compiled event (from the decoded event table).
struct FevEventWave {
  std::string wave;
  std::string bank;
  std::uint32_t sample_index = 0;
  std::uint32_t duration_ms = 0;
  std::uint32_t volume = 100;
};

/// One event path and its wave references.
struct FevEventRecord {
  std::string path;
  std::uint32_t flags = 0;
  std::vector<FevEventWave> waves;
};

/// Decode the verified event -> wave table at the tail of a ``.fev``.
///
/// The event hierarchy itself remains opaque; its trailing event records are
/// validated against the declared wave banks' sample tables (bank declared by
/// the file, sample index pointing at the matching sample name). Returns the
/// events in file order.
[[nodiscard]] std::vector<FevEventRecord> extract_event_table(
    std::span<const std::byte> data,
    const std::vector<std::pair<std::string, std::vector<std::string>>>& banks);

/// Canonical projection of the decoded event table, shared with Python.
[[nodiscard]] std::vector<std::byte> event_table_bytes(
    const std::vector<FevEventRecord>& events);

class FevError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

[[nodiscard]] FevFile read_fev(std::span<const std::byte> data);

/// Canonical projection shared with the Python oracle's digest.
[[nodiscard]] std::vector<std::byte> canonical_bytes(const FevFile& file);

[[nodiscard]] std::uint64_t fev_digest(const FevFile& file);

/// Locate the wave -> event table and validate it against the wave banks.
///
/// The table has no self-describing header that survives across files, so it is
/// found by matching its wave names to the banks' sample names. A candidate is
/// accepted only when every record names a sample of the SAME bank and its index
/// points at that exact sample. ``banks`` keeps the declaration order; the first
/// bank that validates wins. Returns an empty vector when nothing validates.
[[nodiscard]] std::pair<std::vector<FevSoundEntry>, std::string> extract_sound_table(
    std::span<const std::byte> data,
    const std::vector<std::pair<std::string, std::vector<std::string>>>& banks);

/// Canonical projection of an extracted table, shared with the Python oracle.
[[nodiscard]] std::vector<std::byte> sound_table_bytes(
    const std::vector<FevSoundEntry>& entries, const std::string& bank_name);

}  // namespace dao::audio
