#include "dao/content/talk_table.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "dao/gff4/gff4.hpp"
#include "dao/hash/fnv1a.hpp"

namespace dao::content {
namespace {

using gff4::FieldValue4;
using gff4::Struct4;
using gff4::ValueKind;

[[nodiscard]] std::string_view text_or_empty(const FieldValue4* field) {
  if (field == nullptr || field->value.kind != ValueKind::text) {
    return {};
  }
  return field->value.text;
}

[[nodiscard]] std::vector<std::byte> read_file_bytes(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw TalkTableError("cannot open " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto end = stream.tellg();
  if (end < 0) {
    throw TalkTableError("cannot determine the size of " + path.string());
  }
  std::vector<std::byte> data(static_cast<std::size_t>(end));
  stream.seekg(0, std::ios::beg);
  if (!data.empty()) {
    stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!stream) {
      throw TalkTableError("short read for " + path.string());
    }
  }
  return data;
}

}  // namespace

std::map<std::uint32_t, std::string> TalkTable::text_map() const {
  std::map<std::uint32_t, std::string> texts;
  for (const auto& entry : entries) {
    texts[entry.string_id] = entry.text;
  }
  return texts;
}

std::optional<std::string> TalkTable::lookup(std::uint32_t string_id) const {
  for (auto iterator = entries.rbegin(); iterator != entries.rend(); ++iterator) {
    if (iterator->string_id == string_id) {
      return iterator->text;
    }
  }
  return std::nullopt;
}

std::size_t TalkTable::unique_ids() const {
  std::vector<std::uint32_t> ids;
  ids.reserve(entries.size());
  for (const auto& entry : entries) {
    ids.push_back(entry.string_id);
  }
  std::sort(ids.begin(), ids.end());
  return static_cast<std::size_t>(std::unique(ids.begin(), ids.end()) - ids.begin());
}

std::vector<std::uint32_t> TalkTable::duplicate_ids() const {
  std::map<std::uint32_t, std::size_t> counts;
  for (const auto& entry : entries) {
    ++counts[entry.string_id];
  }
  std::vector<std::uint32_t> duplicates;
  for (const auto& [string_id, count] : counts) {
    if (count > 1) {
      duplicates.push_back(string_id);
    }
  }
  return duplicates;
}

TalkTable read_talk_table_bytes(std::span<const std::byte> data, std::filesystem::path path) {
  gff4::GFF4File document;
  try {
    document = gff4::parse_gff4(data, path.string(), kTalkMaxElements);
  } catch (const gff4::GFF4Error& error) {
    throw TalkTableError(std::string("cannot read talk table: ") + error.what());
  }
  if (document.header.file_type != "TLK ") {
    throw TalkTableError("payload is not a talk table: '" + document.header.file_type + "'");
  }
  if (document.header.type_version != "V0.2") {
    throw TalkTableError("unsupported talk table version: '" +
                         document.header.type_version + "'");
  }
  if (!document.top_level) {
    throw TalkTableError("talk table has no top-level struct");
  }

  const auto* list = document.top_level->get(kTalkStringList);
  if (list == nullptr || !list->is_list || list->value.kind != ValueKind::list) {
    throw TalkTableError("talk table has no string list (label 19001)");
  }

  TalkTable table;
  table.path = std::move(path);
  table.entries.reserve(list->value.list.size());
  std::size_t position = 0;
  for (const auto& item : list->value.list) {
    if (item.kind != ValueKind::struct_value || !item.structure) {
      throw TalkTableError("string list element " + std::to_string(position) +
                           " is not a struct");
    }
    const auto* id = item.structure->get(kTalkStringId);
    if (id == nullptr || id->value.kind != ValueKind::integer) {
      throw TalkTableError("string list element " + std::to_string(position) +
                           " has no numeric id");
    }
    TalkEntry entry;
    entry.string_id = static_cast<std::uint32_t>(id->value.integer);
    entry.text = text_or_empty(item.structure->get(kTalkStringText));
    table.entries.push_back(std::move(entry));
    ++position;
  }
  return table;
}

TalkTable read_talk_table(const std::filesystem::path& path) {
  const auto data = read_file_bytes(path);
  return read_talk_table_bytes(data, path);
}

std::uint64_t digest(const TalkTable& table) {
  hash::Fnv1a64 hasher;
  for (const auto& entry : table.entries) {
    hasher.u32(entry.string_id);
    hasher.str(entry.text);
  }
  return hasher.value();
}

}  // namespace dao::content
