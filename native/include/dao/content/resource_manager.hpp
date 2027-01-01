#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/content_overlay.hpp"
#include "dao/content/mod_stack.hpp"
#include "dao/content/resource_index.hpp"

namespace dao::content {

class ResourceManagerError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// One resource lookup: the kept candidates in precedence order, the
/// provisional winner and whether the decision is still ambiguous or tied.
struct Resolution {
  std::string name;
  std::optional<ResourceCandidate> winner;
  std::vector<ResourceCandidate> candidates;
  bool ambiguous = false;
  bool tied = false;

  [[nodiscard]] bool missing() const noexcept { return !winner.has_value(); }
};

struct ResourceManagerOptions {
  /// Lower-case language tag; null keeps every language.
  std::optional<std::string> language;
  bool include_disabled = false;
  /// Lower-case addin directory names. Null keeps every addin.
  std::optional<std::set<std::string>> active_addins;
  std::uint32_t max_entries = 100'000;
};

/// Resolve resource names and read the winning payload in memory.
///
/// The selection policy mirrors the Python oracle: active addin scope, layer
/// precedence, manifest priority, language, ``Enabled`` and a stable container
/// path order. It is still heuristic and leaves many names tied on the real
/// installation.
class ResourceManager {
 public:
  explicit ResourceManager(std::filesystem::path root, ResourceManagerOptions options = {});

  ResourceManager(std::filesystem::path root,
                  const std::map<std::string, std::vector<ResourceCandidate>>& index,
                  ResourceManagerOptions options = {});

  /// Build the index and resolve sources through an MO2-style mod profile.
  ResourceManager(std::filesystem::path root, const ModProfile& profile,
                  ResourceManagerOptions options = {});

  [[nodiscard]] const std::filesystem::path& root() const noexcept { return root_; }
  [[nodiscard]] const ResourceManagerOptions& options() const noexcept { return options_; }
  [[nodiscard]] std::size_t name_count() const noexcept { return index_.size(); }

  /// Normalized index of the manager, usable as a shared area collision index.
  [[nodiscard]] const std::map<std::string, std::vector<ResourceCandidate>>& index()
      const noexcept {
    return index_;
  }

  /// Return the kept candidates of one name in precedence order.
  [[nodiscard]] Resolution resolve(std::string_view name) const;

  /// Resolve a resource, preferring an explicitly requested gender/LOD variant.
  ///
  /// ``_ll``/``_lowlod`` are the low-LOD spellings and ``_m``/``_f`` the
  /// gendered ones; an explicit request must win over the generic asset, and
  /// the plain name is the last fallback.
  [[nodiscard]] Resolution resolve_variant(
      std::string_view name, std::optional<std::string_view> gender = std::nullopt,
      std::optional<std::string_view> lod = std::nullopt) const;

  /// Container path of the winning candidate.
  [[nodiscard]] std::filesystem::path path(std::string_view name) const;

  /// Stored bytes of the winning candidate, without writing or decoding.
  [[nodiscard]] std::vector<std::byte> read(std::string_view name) const;

  /// Stored bytes of an already resolved winner.
  [[nodiscard]] std::vector<std::byte> read_resolution(const Resolution& resolution) const;

  /// Sorted, de-duplicated entry names ending in ``extension`` that are in
  /// addin scope, regardless of ``Enabled`` or language.
  [[nodiscard]] std::vector<std::string> list_extension(std::string_view extension) const;

 private:
  void normalize(const std::map<std::string, std::vector<ResourceCandidate>>& index);
  [[nodiscard]] bool in_scope(const ResourceCandidate& candidate) const;
  [[nodiscard]] std::filesystem::path physical_path(const ResourceCandidate& candidate) const;

  std::filesystem::path root_;
  ResourceManagerOptions options_;
  std::map<std::string, std::vector<ResourceCandidate>> index_;
  std::shared_ptr<const ContentOverlay> overlay_;
};

/// Addin directory name of a container path (``Addins/<name>/...``), lowered,
/// or null when the path is not addin content.
[[nodiscard]] std::optional<std::string> addin_of(std::string_view container);

/// Ordered names to try for a resource: most specific variant first, plain last.
[[nodiscard]] std::vector<std::string> variant_candidates(
    std::string_view name, std::optional<std::string_view> gender = std::nullopt,
    std::optional<std::string_view> lod = std::nullopt);

}  // namespace dao::content
