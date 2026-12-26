#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace dao::content {

/// Metadata from one ``AddInItem`` or ``OfferItem`` element.
struct ContentItem {
  std::string kind;  ///< "addin" or "offer"
  std::string manifest;
  std::string uid;
  std::string name;
  std::optional<std::string> extended_module_uid;
  std::optional<std::int64_t> priority;
  std::optional<bool> enabled;
  std::optional<std::int64_t> state;
  std::optional<bool> requires_authorization;
  std::optional<std::int64_t> presentation;
  std::optional<std::int64_t> format;
  std::optional<bool> bioware;
  std::optional<std::string> title;
  std::optional<std::string> description;
  std::optional<std::string> publisher;
  std::optional<std::string> release_date;
  std::optional<std::string> file_size;
  std::optional<std::string> version;
  std::optional<std::string> game_version;
  std::optional<std::string> image;
  std::vector<std::string> dependencies;

  /// ``uid`` when present, otherwise ``name``, otherwise ``manifest``.
  [[nodiscard]] std::string effective_id() const;
};

struct CatalogDiagnostic {
  std::string severity;
  std::string message;
  std::optional<std::string> manifest;
  std::optional<std::string> uid;
};

/// Manifest metadata for the shipped Addins and Offers directories.
struct ContentCatalog {
  std::string root;
  std::vector<ContentItem> items;
  std::vector<CatalogDiagnostic> diagnostics;

  /// Items explicitly marked ``Enabled=1``. ``State`` stays opaque.
  [[nodiscard]] std::vector<const ContentItem*> enabled_items() const;

  /// Items ordered by descending priority, then kind and id.
  [[nodiscard]] std::vector<const ContentItem*> ordered_items(bool enabled_only = false) const;

  /// Stable dependency-first order. May append cycle diagnostics.
  [[nodiscard]] std::vector<const ContentItem*> dependency_order(bool enabled_only = false);
};

/// Parse one manifest document. ``manifest`` is stored verbatim.
void parse_manifest(const std::filesystem::path& manifest, ContentCatalog& catalog);

/// Load every ``Addins/*/manifest.xml`` and ``Offers/*/manifest.xml``.
[[nodiscard]] ContentCatalog load_catalog(const std::filesystem::path& root);

}  // namespace dao::content
