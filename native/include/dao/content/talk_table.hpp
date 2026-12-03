#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dao::content {

/// Raised when a payload is not a readable ``TLK V0.2`` talk table.
class TalkTableError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Talk-table GFF4 labels. Every shipped talk table has one top-level string
/// list (19001) of ``STRN`` structs with an id (19002) and text (19003).
inline constexpr std::uint32_t kTalkStringList = 19001;
inline constexpr std::uint32_t kTalkStringId = 19002;
inline constexpr std::uint32_t kTalkStringText = 19003;

/// ``0xFFFFFFFF`` is the "no string" reference, not an error.
inline constexpr std::uint32_t kMissingStringRef = 0xFFFFFFFF;

/// A single talk table can hold more than 100.000 strings; the shipped
/// ``singleplayer_en-us.tlk`` has 194.753. The reader raises the generic GFF4
/// element limit to this value.
inline constexpr std::uint32_t kTalkMaxElements = 10'000'000;

/// One ``STRN`` entry. Text is kept exactly as stored, including embedded and
/// trailing NULs.
struct TalkEntry {
  std::uint32_t string_id = 0;
  std::string text;
};

/// A talk table read from one file, keeping entry order.
struct TalkTable {
  std::filesystem::path path;
  std::vector<TalkEntry> entries;

  /// Id to text, later entries winning on a duplicate id.
  [[nodiscard]] std::map<std::uint32_t, std::string> text_map() const;

  /// Text of ``string_id``, or nullopt when absent. Duplicates resolve to the
  /// last occurrence, like ``text_map``.
  [[nodiscard]] std::optional<std::string> lookup(std::uint32_t string_id) const;

  [[nodiscard]] std::size_t unique_ids() const;
  [[nodiscard]] std::vector<std::uint32_t> duplicate_ids() const;
};

/// Read one in-memory ``TLK V0.2`` payload.
[[nodiscard]] TalkTable read_talk_table_bytes(std::span<const std::byte> data,
                                              std::filesystem::path path = {});

/// Read one talk table from disk without modifying it.
[[nodiscard]] TalkTable read_talk_table(const std::filesystem::path& path);

/// FNV-1a 64 of ``(id, utf8 text)`` for every entry in file order. The id is a
/// little-endian ``u32``; text is a little-endian ``u32`` byte length followed
/// by UTF-8 bytes. Mirrors ``TalkTable::digest`` in the Python oracle.
[[nodiscard]] std::uint64_t digest(const TalkTable& table);

}  // namespace dao::content
