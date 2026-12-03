#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "dao/content/talk_table.hpp"

namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<std::byte>;
using dao::content::TalkEntry;
using dao::content::TalkTable;
using dao::content::TalkTableError;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

void set_u32le(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void set_u32be(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * (3 - index))) & 0xFF);
  }
}

void set_text(Bytes& data, std::size_t offset, std::string_view text) {
  for (std::size_t index = 0; index < text.size(); ++index) {
    data[offset + index] = static_cast<std::byte>(text[index]);
  }
}

std::uint32_t tag_value(std::string_view tag) {
  std::uint32_t value = 0;
  for (std::size_t index = 0; index < 4; ++index) {
    value = (value << 8) | static_cast<unsigned char>(index < tag.size() ? tag[index] : ' ');
  }
  return value;
}

void write_string(Bytes& data, std::size_t offset, std::string_view text) {
  set_u32le(data, offset, static_cast<std::uint32_t>(text.size()));
  for (std::size_t index = 0; index < text.size(); ++index) {
    const auto unit = static_cast<std::uint16_t>(static_cast<unsigned char>(text[index]));
    data[offset + 4 + index * 2] = static_cast<std::byte>(unit & 0xFF);
    data[offset + 4 + index * 2 + 1] = static_cast<std::byte>((unit >> 8) & 0xFF);
  }
}

/// Build a minimal ``TLK V0.2`` payload. ``extra_entries`` adds duplicated ids
/// so the reader's last-wins text map can be checked.
Bytes build_talk_table(std::string_view file_type, std::string_view version,
                       std::vector<TalkEntry> extra_entries = {}) {
  constexpr std::size_t kDataOffset = 0x60;
  const std::size_t count = 2 + extra_entries.size();
  const std::size_t entries_start = kDataOffset + 0x14;
  const std::size_t strings_start = entries_start + count * 8;
  Bytes data(strings_start + count * 0x10);

  set_text(data, 0, "GFF ");
  set_text(data, 4, "V4.0");
  set_text(data, 8, "PC  ");
  set_text(data, 12, file_type);
  set_text(data, 16, version);
  set_u32le(data, 20, 2);
  set_u32le(data, 24, static_cast<std::uint32_t>(kDataOffset));

  set_u32be(data, 0x1C, tag_value("TLK "));
  set_u32le(data, 0x20, 1);
  set_u32le(data, 0x24, 0x3C);
  set_u32le(data, 0x28, 4);
  set_u32be(data, 0x2C, tag_value("STRN"));
  set_u32le(data, 0x30, 2);
  set_u32le(data, 0x34, 0x48);
  set_u32le(data, 0x38, 8);

  set_u32le(data, 0x3C, 19001);
  set_u32le(data, 0x40, (0xC000U << 16) | 1);
  set_u32le(data, 0x44, 0);
  set_u32le(data, 0x48, 19002);
  set_u32le(data, 0x4C, 4);
  set_u32le(data, 0x50, 0);
  set_u32le(data, 0x54, 19003);
  set_u32le(data, 0x58, 14);
  set_u32le(data, 0x5C, 4);

  set_u32le(data, kDataOffset, 0x10);
  set_u32le(data, kDataOffset + 0x10, static_cast<std::uint32_t>(count));

  struct SampleEntry {
    std::uint32_t id;
    std::string text;
  };
  std::vector<SampleEntry> entries = {{10, "Hello"}, {20, "World"}};
  for (const auto& extra : extra_entries) {
    entries.push_back({extra.string_id, extra.text});
  }

  for (std::size_t index = 0; index < entries.size(); ++index) {
    const std::size_t element = entries_start + index * 8;
    const std::size_t string_offset = strings_start + index * 0x10;
    set_u32le(data, element, entries[index].id);
    const auto relative = static_cast<std::uint32_t>(string_offset - kDataOffset);
    set_u32le(data, element + 4, relative);
    write_string(data, string_offset, entries[index].text);
  }
  return data;
}

void test_reads_entries_in_order() {
  const auto data = build_talk_table("TLK ", "V0.2");
  const auto table = dao::content::read_talk_table_bytes(data, fs::path("sample.tlk"));
  CHECK(table.entries.size() == 2);
  CHECK(table.entries[0].string_id == 10);
  CHECK(table.entries[0].text == "Hello");
  CHECK(table.entries[1].string_id == 20);
  CHECK(table.entries[1].text == "World");
  CHECK(table.path == fs::path("sample.tlk"));
}

void test_digest_matches_oracle() {
  const auto data = build_talk_table("TLK ", "V0.2");
  const auto table = dao::content::read_talk_table_bytes(data);
  CHECK(dao::content::digest(table) == 0x7E52D0A5C7105459ULL);
}

void test_lookup_and_last_wins() {
  const auto data =
      build_talk_table("TLK ", "V0.2", {{10, "Again"}, {30, ""}});
  const auto table = dao::content::read_talk_table_bytes(data);
  CHECK(table.entries.size() == 4);
  CHECK(table.lookup(10).value() == "Again");
  CHECK(table.lookup(20).value() == "World");
  CHECK(table.lookup(30).value() == "");
  CHECK(!table.lookup(40).has_value());

  const auto texts = table.text_map();
  CHECK(texts.size() == 3);
  CHECK(texts.at(10) == "Again");
  CHECK(table.unique_ids() == 3);
  const auto duplicates = table.duplicate_ids();
  CHECK(duplicates.size() == 1);
  CHECK(duplicates[0] == 10);
}

void test_rejects_other_types_and_versions() {
  bool rejected = false;
  try {
    static_cast<void>(dao::content::read_talk_table_bytes(build_talk_table("CIF ", "V0.2")));
  } catch (const TalkTableError& error) {
    rejected = std::string(error.what()).find("not a talk table") != std::string::npos;
  }
  CHECK(rejected);

  rejected = false;
  try {
    static_cast<void>(dao::content::read_talk_table_bytes(build_talk_table("TLK ", "V0.1")));
  } catch (const TalkTableError& error) {
    rejected = std::string(error.what()).find("unsupported talk table version") !=
               std::string::npos;
  }
  CHECK(rejected);
}

void test_reads_from_disk() {
  const auto base = fs::temp_directory_path() / "dao-talk-table-tests";
  std::error_code error;
  fs::remove_all(base, error);
  fs::create_directories(base);
  const auto path = base / "sample.tlk";
  {
    const auto data = build_talk_table("TLK ", "V0.2");
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(data.data()),
                 static_cast<std::streamsize>(data.size()));
  }
  const auto table = dao::content::read_talk_table(path);
  CHECK(table.entries.size() == 2);
  CHECK(table.lookup(20).value() == "World");
  fs::remove_all(base, error);
}

}  // namespace

int main() {
  try {
    test_reads_entries_in_order();
    test_digest_matches_oracle();
    test_lookup_and_last_wins();
    test_rejects_other_types_and_versions();
    test_reads_from_disk();
    std::cout << "talk table tests passed\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "talk table tests failed: " << exception.what() << '\n';
    return 1;
  }
}
