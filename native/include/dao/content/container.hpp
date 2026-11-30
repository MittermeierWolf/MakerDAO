#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dao::content {

/// ERF/RIM container versions observed in Dragon Age: Origins.
enum class ContainerVersion : std::uint8_t { v20, v21, v22, unknown };

[[nodiscard]] std::string_view to_string(ContainerVersion version) noexcept;

struct ContainerEntry {
  std::string name;
  std::uint32_t offset = 0;
  std::uint32_t stored_bytes = 0;
  std::optional<std::uint32_t> unpacked_bytes;
};

struct ContainerOptions {
  /// Refuse entry tables larger than this, mirroring the Python inspector.
  std::uint32_t max_entries = 100'000;
};

/// One parsed container. Payload bytes are never read here.
struct Container {
  std::string source;
  std::uint64_t file_size = 0;
  std::string signature;
  ContainerVersion version = ContainerVersion::unknown;
  bool recognized = false;
  bool supported = false;
  std::uint32_t entry_count = 0;
  std::uint16_t entry_size = 0;
  std::uint64_t table_end = 0;
  std::vector<ContainerEntry> entries;
  std::optional<std::uint32_t> flags;
  std::optional<std::uint32_t> module_id;
  std::string password_digest_hex;
};

class ContainerError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Parse a container from bytes already in memory.
///
/// `data` must contain at least the entry table. `file_size` is the size of the
/// real file when `data` is only a prefix; pass 0 to use `data.size()`.
[[nodiscard]] Container parse_container(std::span<const std::byte> data,
                                        std::string source = {},
                                        std::uint64_t file_size = 0,
                                        const ContainerOptions& options = {});

/// Read only the header and entry table of a container from disk.
[[nodiscard]] Container read_container(const std::filesystem::path& path,
                                       const ContainerOptions& options = {});

}  // namespace dao::content
