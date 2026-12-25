#include "dao/content/container.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <zlib.h>

#include "dao/bytes.hpp"

namespace dao::content {
namespace {

constexpr std::size_t kHeaderProbe = 0x38;
constexpr std::size_t kBaseHeader = 0x20;

struct SignatureInfo {
  std::string text;
  std::string version_text;
  bool recognized = false;
};

void append_utf8(std::string& out, char32_t code_point) {
  if (code_point <= 0x7F) {
    out.push_back(static_cast<char>(code_point));
  } else if (code_point <= 0x7FF) {
    out.push_back(static_cast<char>(0xC0 | (code_point >> 6)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else if (code_point <= 0xFFFF) {
    out.push_back(static_cast<char>(0xE0 | (code_point >> 12)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (code_point >> 18)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  }
}

[[nodiscard]] std::string decode_utf16le(std::span<const std::byte> bytes) {
  std::string out;
  std::size_t index = 0;
  while (index + 1 < bytes.size()) {
    const auto unit = static_cast<char32_t>(
        std::to_integer<std::uint16_t>(bytes[index]) |
        (static_cast<std::uint16_t>(std::to_integer<std::uint16_t>(bytes[index + 1])) << 8));
    index += 2;
    if (unit == 0) {
      break;
    }
    if (unit >= 0xD800 && unit <= 0xDBFF) {
      if (index + 1 >= bytes.size()) {
        append_utf8(out, 0xFFFD);
        break;
      }
      const auto low = static_cast<char32_t>(
          std::to_integer<std::uint16_t>(bytes[index]) |
          (static_cast<std::uint16_t>(std::to_integer<std::uint16_t>(bytes[index + 1])) << 8));
      index += 2;
      if (low >= 0xDC00 && low <= 0xDFFF) {
        append_utf8(out, 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00));
      } else {
        append_utf8(out, 0xFFFD);
      }
    } else if (unit >= 0xDC00 && unit <= 0xDFFF) {
      append_utf8(out, 0xFFFD);
    } else {
      append_utf8(out, unit);
    }
  }
  return out;
}

[[nodiscard]] std::string decode_ascii(std::span<const std::byte> bytes) {
  std::string out;
  for (const auto value : bytes) {
    const auto character = std::to_integer<char>(value);
    if (character == '\0') {
      break;
    }
    out.push_back(character);
  }
  return out;
}

[[nodiscard]] bool is_space(unsigned char character) {
  return character == ' ' || character == '\t' || character == '\r' || character == '\n' ||
         character == '\f' || character == '\v';
}

[[nodiscard]] std::string trim(std::string value) {
  const auto not_space = [](unsigned char character) { return !is_space(character); };
  value.erase(value.begin(), std::find_if(value.begin(), value.end(), not_space));
  value.erase(std::find_if(value.rbegin(), value.rend(), not_space).base(), value.end());
  return value;
}

[[nodiscard]] std::string to_hex(std::span<const std::byte> bytes) {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string out;
  out.reserve(bytes.size() * 2);
  for (const auto value : bytes) {
    const auto byte = std::to_integer<unsigned char>(value);
    out.push_back(kDigits[byte >> 4]);
    out.push_back(kDigits[byte & 0x0F]);
  }
  return out;
}

[[nodiscard]] SignatureInfo inspect_signature(std::span<const std::byte> head) {
  SignatureInfo info;
  if (head.size() >= 8 && std::memcmp(head.data(), "ERF V2.", 7) == 0) {
    info.text.assign(reinterpret_cast<const char*>(head.data()), 8);
  } else if (head.size() >= 16) {
    info.text = decode_utf16le(head.first(16));
  }
  info.recognized = info.text.starts_with("ERF ");
  if (info.recognized) {
    info.version_text = info.text.substr(4);
  }
  return info;
}

[[nodiscard]] ContainerVersion version_from(std::string_view text) {
  if (text == "V2.0") {
    return ContainerVersion::v20;
  }
  if (text == "V2.1") {
    return ContainerVersion::v21;
  }
  if (text == "V2.2") {
    return ContainerVersion::v22;
  }
  return ContainerVersion::unknown;
}

struct Layout {
  std::uint32_t table_start;
  std::uint16_t entry_size;
  std::uint16_t name_size;
  std::uint8_t fields;
  bool utf16_names;
};

[[nodiscard]] std::optional<Layout> layout_for(ContainerVersion version) {
  switch (version) {
    case ContainerVersion::v20:
      return Layout{0x20, 72, 64, 2, true};
    case ContainerVersion::v21:
      return Layout{0x20, 44, 32, 3, false};
    case ContainerVersion::v22:
      return Layout{0x38, 76, 64, 3, true};
    case ContainerVersion::unknown:
      return std::nullopt;
  }
  return std::nullopt;
}

struct HeaderInfo {
  SignatureInfo signature;
  ContainerVersion version = ContainerVersion::unknown;
  std::optional<Layout> layout;
  std::uint32_t entry_count = 0;
  std::uint64_t table_end = 0;
  bool supported = false;
};

[[nodiscard]] HeaderInfo inspect_header(std::span<const std::byte> head,
                                        std::uint64_t file_size,
                                        const ContainerOptions& options) {
  if (head.size() < kBaseHeader) {
    throw ContainerError("container header is smaller than 32 bytes");
  }

  HeaderInfo info;
  info.signature = inspect_signature(head);
  info.version = version_from(info.signature.version_text);
  info.layout = layout_for(info.version);
  info.supported = info.signature.recognized && info.layout.has_value();
  if (!info.supported) {
    return info;
  }

  const ByteReader reader(head);
  info.entry_count = reader.u32le(0x10);
  if (info.entry_count > options.max_entries) {
    throw ContainerError("entry count " + std::to_string(info.entry_count) +
                         " exceeds the inspection limit of " +
                         std::to_string(options.max_entries));
  }
  info.table_end = static_cast<std::uint64_t>(info.layout->table_start) +
                   static_cast<std::uint64_t>(info.entry_count) * info.layout->entry_size;
  if (info.table_end > file_size) {
    throw ContainerError("entry table ends at " + std::to_string(info.table_end) +
                         " but the file has " + std::to_string(file_size) + " byte(s)");
  }
  return info;
}

[[nodiscard]] std::vector<std::byte> read_prefix(std::ifstream& stream, std::uint64_t count) {
  std::vector<std::byte> buffer(static_cast<std::size_t>(count));
  stream.seekg(0, std::ios::beg);
  if (buffer.empty()) {
    return buffer;
  }
  stream.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
  if (!stream) {
    throw ContainerError("failed to read " + std::to_string(buffer.size()) + " byte(s)");
  }
  return buffer;
}

}  // namespace

std::string_view to_string(ContainerVersion version) noexcept {
  switch (version) {
    case ContainerVersion::v20:
      return "V2.0";
    case ContainerVersion::v21:
      return "V2.1";
    case ContainerVersion::v22:
      return "V2.2";
    case ContainerVersion::unknown:
      return "unknown";
  }
  return "unknown";
}

Container parse_container(std::span<const std::byte> data,
                          std::string source,
                          std::uint64_t file_size,
                          const ContainerOptions& options) {
  if (file_size == 0) {
    file_size = data.size();
  }

  const auto info = inspect_header(data, file_size, options);
  Container container;
  container.source = std::move(source);
  container.file_size = file_size;
  container.signature = info.signature.text;
  container.version = info.version;
  container.recognized = info.signature.recognized;
  container.supported = info.supported;
  if (!info.supported) {
    return container;
  }

  if (data.size() < info.table_end) {
    throw ContainerError("buffer has " + std::to_string(data.size()) +
                         " byte(s) but the entry table ends at " +
                         std::to_string(info.table_end));
  }

  const ByteReader reader(data);
  const auto& layout = *info.layout;
  container.entry_count = info.entry_count;
  container.entry_size = layout.entry_size;
  container.table_end = info.table_end;

  if (info.version == ContainerVersion::v22) {
    container.flags = reader.u32le(0x20);
    container.module_id = reader.u32le(0x24);
    container.password_digest_hex = to_hex(data.subspan(0x28, 16));
  }

  container.entries.reserve(info.entry_count);
  for (std::uint32_t index = 0; index < info.entry_count; ++index) {
    const auto entry_start = static_cast<std::size_t>(layout.table_start) +
                             static_cast<std::size_t>(index) * layout.entry_size;
    const auto name_bytes = data.subspan(entry_start, layout.name_size);
    ContainerEntry entry;
    entry.name = trim(layout.utf16_names ? decode_utf16le(name_bytes) : decode_ascii(name_bytes));
    const auto fields_start = entry_start + layout.name_size;
    entry.offset = reader.u32le(fields_start);
    entry.stored_bytes = reader.u32le(fields_start + 4);
    if (layout.fields == 3) {
      entry.unpacked_bytes = reader.u32le(fields_start + 8);
    }
    container.entries.push_back(std::move(entry));
  }
  return container;
}

namespace {

[[nodiscard]] bool equals_ignore_case(std::string_view left, std::string_view right) {
  if (left.size() != right.size()) {
    return false;
  }
  for (std::size_t index = 0; index < left.size(); ++index) {
    const auto a = static_cast<unsigned char>(left[index]);
    const auto b = static_cast<unsigned char>(right[index]);
    if (std::tolower(a) != std::tolower(b)) {
      return false;
    }
  }
  return true;
}

}  // namespace

const ContainerEntry* find_entry(const Container& container, std::string_view name) {
  for (const auto& entry : container.entries) {
    if (equals_ignore_case(entry.name, name)) {
      return &entry;
    }
  }
  return nullptr;
}

namespace {

struct CachedContainer {
  std::uint64_t file_size = 0;
  std::filesystem::file_time_type write_time{};
  std::uint32_t max_entries = 0;
  std::shared_ptr<const Container> container;
};

std::mutex container_cache_mutex;
std::map<std::string, CachedContainer> container_cache;

/// Parsed entry tables are immutable for a given file version; reading them
/// repeatedly (one texture or mesh after another) otherwise re-reads and
/// re-decodes the whole table on every resource lookup. Key the cache by path
/// plus size/mtime so a rewritten file still invalidates it.
std::shared_ptr<const Container> cached_container(const std::filesystem::path& path,
                                                  const ContainerOptions& options) {
  std::error_code error;
  const auto size = std::filesystem::file_size(path, error);
  const bool have_size = !error;
  const auto write_time =
      have_size ? std::filesystem::last_write_time(path, error)
                : std::filesystem::file_time_type{};
  const bool have_time = !error;
  const std::string key = path.string() + "|" + std::to_string(options.max_entries);
  if (have_size && have_time) {
    std::lock_guard<std::mutex> lock(container_cache_mutex);
    const auto found = container_cache.find(key);
    if (found != container_cache.end() && found->second.file_size == size &&
        found->second.write_time == write_time &&
        found->second.max_entries == options.max_entries && found->second.container) {
      return found->second.container;
    }
  }
  auto parsed = std::make_shared<Container>(read_container(path, options));
  if (have_size && have_time) {
    std::lock_guard<std::mutex> lock(container_cache_mutex);
    if (container_cache.size() >= 256) {
      container_cache.erase(container_cache.begin());
    }
    container_cache[key] = CachedContainer{size, write_time, options.max_entries,
                                            std::move(parsed)};
    return container_cache[key].container;
  }
  return parsed;
}

std::vector<std::byte> read_stored_entry_bytes(const std::filesystem::path& path,
                                               const Container& container,
                                               const ContainerEntry& entry,
                                               std::uint64_t max_bytes) {
  if (entry.stored_bytes > max_bytes) {
    throw ContainerError("entry " + entry.name + " has " + std::to_string(entry.stored_bytes) +
                         " byte(s), above the " + std::to_string(max_bytes) + "-byte limit");
  }
  if (static_cast<std::uint64_t>(entry.offset) + entry.stored_bytes > container.file_size) {
    throw ContainerError("entry " + entry.name + " is outside " + path.string());
  }
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw ContainerError("cannot open " + path.string());
  }
  stream.seekg(static_cast<std::streamoff>(entry.offset), std::ios::beg);
  std::vector<std::byte> payload(entry.stored_bytes);
  if (!payload.empty()) {
    stream.read(reinterpret_cast<char*>(payload.data()),
                static_cast<std::streamsize>(payload.size()));
    if (!stream) {
      throw ContainerError("short read for entry " + entry.name + " in " + path.string());
    }
  }
  return payload;
}

}  // namespace

std::vector<std::byte> read_entry_bytes(const std::filesystem::path& path, std::string_view name,
                                        std::uint64_t max_bytes) {
  const auto container = cached_container(path, ContainerOptions{});
  if (!container->supported) {
    throw ContainerError("unsupported container table in " + path.string());
  }
  const auto* entry = find_entry(*container, name);
  if (entry == nullptr) {
    throw ContainerError("entry not found: " + std::string(name) + " in " + path.string());
  }
  return read_stored_entry_bytes(path, *container, *entry, max_bytes);
}

std::vector<std::byte> inflate_zlib(std::span<const std::byte> compressed,
                                    std::size_t expected_size) {
  if (compressed.empty()) {
    throw ContainerError("zlib stream is empty");
  }
  z_stream stream{};
  if (inflateInit(&stream) != Z_OK) {
    throw ContainerError("zlib inflateInit failed");
  }
  struct Guard {
    z_stream* stream;
    ~Guard() { inflateEnd(stream); }
  } guard{&stream};

  stream.next_in = reinterpret_cast<Bytef*>(const_cast<std::byte*>(compressed.data()));
  stream.avail_in = static_cast<uInt>(compressed.size());

  std::vector<std::byte> out(expected_size > 0
                                 ? expected_size
                                 : std::max<std::size_t>(4096, compressed.size() * 4));
  std::size_t produced = 0;
  for (;;) {
    if (produced == out.size()) {
      out.resize(out.size() * 2);
    }
    const auto capacity = out.size() - produced;
    stream.next_out = reinterpret_cast<Bytef*>(out.data() + produced);
    stream.avail_out = static_cast<uInt>(std::min<std::size_t>(capacity, std::numeric_limits<uInt>::max()));
    const auto before = stream.avail_out;
    const int status = inflate(&stream, Z_NO_FLUSH);
    produced += static_cast<std::size_t>(before - stream.avail_out);
    if (status == Z_STREAM_END) {
      break;
    }
    if (status != Z_OK) {
      throw ContainerError(std::string("zlib inflate failed: ") +
                           (stream.msg != nullptr ? stream.msg : "unknown error"));
    }
    if (stream.avail_in == 0 && stream.avail_out != 0) {
      throw ContainerError("zlib stream ended before the terminator");
    }
  }
  out.resize(produced);
  return out;
}

std::vector<std::byte> read_entry_payload(const std::filesystem::path& path,
                                          std::string_view name, std::uint64_t max_bytes) {
  const auto container = cached_container(path, ContainerOptions{});
  if (!container->supported) {
    throw ContainerError("unsupported container table in " + path.string());
  }
  const auto* entry = find_entry(*container, name);
  if (entry == nullptr) {
    throw ContainerError("entry not found: " + std::string(name) + " in " + path.string());
  }
  auto stored = read_stored_entry_bytes(path, *container, *entry, max_bytes);
  const bool has_unpacked = entry->unpacked_bytes.has_value();
  const bool is_zlib = stored.size() >= 2 &&
                       std::to_integer<unsigned char>(stored[0]) == 0x78 &&
                       (std::to_integer<unsigned char>(stored[1]) == 0x01 ||
                        std::to_integer<unsigned char>(stored[1]) == 0x9C ||
                        std::to_integer<unsigned char>(stored[1]) == 0xDA);
  if (has_unpacked && *entry->unpacked_bytes != entry->stored_bytes && is_zlib) {
    return inflate_zlib(stored, *entry->unpacked_bytes);
  }
  return stored;
}

Container read_container(const std::filesystem::path& path, const ContainerOptions& options) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw ContainerError("cannot open " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto end = stream.tellg();
  if (end < 0) {
    throw ContainerError("cannot determine the size of " + path.string());
  }
  const auto file_size = static_cast<std::uint64_t>(end);

  const auto probe_size = std::min<std::uint64_t>(file_size, kHeaderProbe);
  const auto head = read_prefix(stream, probe_size);
  const auto info = inspect_header(head, file_size, options);
  if (!info.supported) {
    return parse_container(head, path.string(), file_size, options);
  }

  const auto table = read_prefix(stream, info.table_end);
  return parse_container(table, path.string(), file_size, options);
}

}  // namespace dao::content
