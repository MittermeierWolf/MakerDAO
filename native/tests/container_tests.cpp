#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <zlib.h>

#include "dao/content/container.hpp"

namespace fs = std::filesystem;
using dao::content::ContainerError;
using dao::content::ContainerVersion;
using dao::content::parse_container;
using dao::content::read_container;

namespace {

using Bytes = std::vector<std::byte>;

struct EntrySpec {
  std::string name;
  std::uint32_t offset = 0;
  std::uint32_t stored = 0;
  std::optional<std::uint32_t> unpacked;
};

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

void put_u16(Bytes& data, std::size_t offset, std::uint16_t value) {
  data[offset] = static_cast<std::byte>(value & 0xFF);
  data[offset + 1] = static_cast<std::byte>((value >> 8) & 0xFF);
}

void put_u32(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void put_utf16le(Bytes& data, std::size_t offset, std::size_t max_bytes, std::string_view text) {
  for (std::size_t index = 0; index < text.size() && (index + 1) * 2 <= max_bytes; ++index) {
    put_u16(data, offset + index * 2, static_cast<std::uint16_t>(
                                         static_cast<unsigned char>(text[index])));
  }
}

void put_ascii(Bytes& data, std::size_t offset, std::size_t max_bytes, std::string_view text) {
  const auto count = std::min(text.size(), max_bytes);
  for (std::size_t index = 0; index < count; ++index) {
    data[offset + index] = static_cast<std::byte>(static_cast<unsigned char>(text[index]));
  }
}

struct LayoutSpec {
  std::uint32_t start;
  std::uint16_t entry_size;
  std::uint16_t name_size;
  std::uint8_t fields;
  bool utf16;
};

LayoutSpec layout_for(ContainerVersion version) {
  switch (version) {
    case ContainerVersion::v20:
      return {0x20, 72, 64, 2, true};
    case ContainerVersion::v21:
      return {0x20, 44, 32, 3, false};
    case ContainerVersion::v22:
      return {0x38, 76, 64, 3, true};
    case ContainerVersion::unknown:
      break;
  }
  throw std::runtime_error("unsupported test version");
}

Bytes build_container(ContainerVersion version,
                      const std::vector<EntrySpec>& entries,
                      bool utf16_signature = true) {
  const auto layout = layout_for(version);
  const auto total = layout.start + entries.size() * layout.entry_size;
  Bytes data(total, std::byte{0});
  const std::string signature = "ERF " + std::string(dao::content::to_string(version));
  if (utf16_signature) {
    put_utf16le(data, 0, 16, signature);
  } else {
    put_ascii(data, 0, 16, signature);
  }
  put_u32(data, 0x10, static_cast<std::uint32_t>(entries.size()));
  if (version == ContainerVersion::v22) {
    put_u32(data, 0x20, 0x12345678);
    put_u32(data, 0x24, 42);
    for (std::size_t index = 0; index < 16; ++index) {
      data[0x28 + index] = std::byte{0xAB};
    }
  }
  for (std::size_t index = 0; index < entries.size(); ++index) {
    const auto start = layout.start + index * layout.entry_size;
    if (layout.utf16) {
      put_utf16le(data, start, layout.name_size, entries[index].name);
    } else {
      put_ascii(data, start, layout.name_size, entries[index].name);
    }
    const auto fields = start + layout.name_size;
    put_u32(data, fields, entries[index].offset);
    put_u32(data, fields + 4, entries[index].stored);
    if (layout.fields == 3) {
      put_u32(data, fields + 8, entries[index].unpacked.value_or(0));
    }
  }
  return data;
}

template <typename Function>
void check_throws(Function&& function, std::string_view expected) {
  try {
    function();
  } catch (const ContainerError& error) {
    CHECK(std::string_view(error.what()).find(expected) != std::string_view::npos);
    return;
  }
  throw std::runtime_error("expected ContainerError");
}

void test_v20_utf16_signature() {
  const auto data = build_container(
      ContainerVersion::v20,
      {{"sample.gda", 0x100, 4, std::nullopt}, {"other.gda", 0x104, 5, std::nullopt}});
  const auto container = parse_container(data, "synthetic.erf");

  CHECK(container.recognized);
  CHECK(container.supported);
  CHECK(container.version == ContainerVersion::v20);
  CHECK(container.signature == "ERF V2.0");
  CHECK(container.entry_count == 2);
  CHECK(container.entry_size == 72);
  CHECK(container.table_end == 0x20 + 2 * 72);
  CHECK(container.entries.size() == 2);
  CHECK(container.entries[0].name == "sample.gda");
  CHECK(container.entries[0].offset == 0x100);
  CHECK(container.entries[0].stored_bytes == 4);
  CHECK(!container.entries[0].unpacked_bytes.has_value());
  CHECK(container.entries[1].name == "other.gda");
}

void test_v21_ascii_signature_and_unpacked_size() {
  const auto data = build_container(ContainerVersion::v21, {{"a.gda", 0x100, 4, 9}}, false);
  const auto container = parse_container(data);

  CHECK(container.recognized);
  CHECK(container.supported);
  CHECK(container.version == ContainerVersion::v21);
  CHECK(container.signature == "ERF V2.1");
  CHECK(container.entry_size == 44);
  CHECK(container.entries.size() == 1);
  CHECK(container.entries[0].name == "a.gda");
  CHECK(container.entries[0].unpacked_bytes == 9);
}

void test_v22_header_fields() {
  const auto data = build_container(ContainerVersion::v22, {{"packed.bin", 0x200, 10, 99}});
  const auto container = parse_container(data);

  CHECK(container.recognized);
  CHECK(container.supported);
  CHECK(container.version == ContainerVersion::v22);
  CHECK(container.entry_size == 76);
  CHECK(container.table_end == 0x38 + 76);
  CHECK(container.flags == 0x12345678);
  CHECK(container.module_id == 42);
  CHECK(container.password_digest_hex == "abababababababababababababababab");
  CHECK(container.entries[0].name == "packed.bin");
  CHECK(container.entries[0].unpacked_bytes == 99);
}

void test_unknown_signature_is_not_recognized() {
  Bytes data(64, std::byte{0});
  put_ascii(data, 0, 16, "RIM V2.0");

  const auto container = parse_container(data);

  CHECK(!container.recognized);
  CHECK(!container.supported);
  CHECK(container.version == ContainerVersion::unknown);
  CHECK(container.entries.empty());
}

void test_recognized_but_unsupported_version() {
  Bytes data(64, std::byte{0});
  put_utf16le(data, 0, 16, "ERF V3.0");
  put_u32(data, 0x10, 0);

  const auto container = parse_container(data);

  CHECK(container.recognized);
  CHECK(!container.supported);
  CHECK(container.version == ContainerVersion::unknown);
  CHECK(container.entries.empty());
}

void test_entry_limit_is_enforced() {
  const auto data = build_container(
      ContainerVersion::v20,
      {{"a.gda", 0x100, 4, std::nullopt}, {"b.gda", 0x104, 4, std::nullopt}});

  check_throws(
      [&] { (void)parse_container(data, "", 0, {.max_entries = 1}); },
      "exceeds the inspection limit");
}

void test_table_beyond_file_is_rejected() {
  const auto data = build_container(ContainerVersion::v20, {{"a.gda", 0x100, 4, std::nullopt}});

  check_throws([&] { (void)parse_container(data, "", 0x20); }, "entry table ends");
}

void test_names_are_trimmed() {
  const auto data = build_container(ContainerVersion::v20, {{"  padded.gda  ", 0x100, 4, std::nullopt}});
  const auto container = parse_container(data);

  CHECK(container.entries[0].name == "padded.gda");
}

void test_read_container_from_disk() {
  const auto data = build_container(ContainerVersion::v20, {{"disk.gda", 0x100, 4, std::nullopt}});
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto path = fs::temp_directory_path() / ("dao-container-test-" + std::to_string(stamp) + ".erf");
  {
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  }

  const auto container = read_container(path);
  fs::remove(path);

  CHECK(container.file_size == data.size());
  CHECK(container.entries.size() == 1);
  CHECK(container.entries[0].name == "disk.gda");
  CHECK(container.entries[0].offset == 0x100);
}

void test_inflate_zlib_round_trip() {
  const std::string text = "the quick brown fox jumps over the lazy dog, twice.";
  auto bound = compressBound(static_cast<uLong>(text.size()));
  std::vector<std::byte> compressed(static_cast<std::size_t>(bound));
  const auto status =
      compress2(reinterpret_cast<Bytef*>(compressed.data()), &bound,
                reinterpret_cast<const Bytef*>(text.data()), static_cast<uLong>(text.size()),
                Z_BEST_COMPRESSION);
  CHECK(status == Z_OK);
  compressed.resize(static_cast<std::size_t>(bound));
  CHECK(compressed.size() >= 2);
  CHECK(std::to_integer<unsigned char>(compressed[0]) == 0x78);

  const auto restored = dao::content::inflate_zlib(compressed, text.size());
  CHECK(std::string(reinterpret_cast<const char*>(restored.data()), restored.size()) == text);
}

}  // namespace

int main() {
  const std::pair<std::string_view, void (*)()> tests[] = {
      {"v20_utf16_signature", test_v20_utf16_signature},
      {"v21_ascii_signature_and_unpacked_size", test_v21_ascii_signature_and_unpacked_size},
      {"v22_header_fields", test_v22_header_fields},
      {"unknown_signature_is_not_recognized", test_unknown_signature_is_not_recognized},
      {"recognized_but_unsupported_version", test_recognized_but_unsupported_version},
      {"entry_limit_is_enforced", test_entry_limit_is_enforced},
      {"table_beyond_file_is_rejected", test_table_beyond_file_is_rejected},
      {"names_are_trimmed", test_names_are_trimmed},
      {"read_container_from_disk", test_read_container_from_disk},
      {"inflate_zlib_round_trip", test_inflate_zlib_round_trip},
  };

  int failures = 0;
  for (const auto& [name, function] : tests) {
    try {
      function();
      std::cout << "ok   " << name << '\n';
    } catch (const std::exception& error) {
      ++failures;
      std::cerr << "FAIL " << name << ": " << error.what() << '\n';
    }
  }
  if (failures != 0) {
    std::cerr << failures << " test(s) failed\n";
    return 1;
  }
  std::cout << "all " << std::size(tests) << " tests passed\n";
  return 0;
}
