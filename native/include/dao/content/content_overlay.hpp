#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/mod_stack.hpp"

namespace dao::content {

/// One layer of the merged, read-only virtual file system.
struct OverlayLayer {
  /// "base", "mod" or "overwrite".
  std::string kind;
  /// "base", the mod name or "overwrite".
  std::string name;
  std::filesystem::path root;
  /// Ascending priority; a higher value shadows lower layers.
  int priority = 0;
};

/// A virtual path's winning physical file and its layer.
struct OverlayFile {
  std::string relative;
  std::filesystem::path physical;
  std::string layer_kind;
  std::string layer_name;
  int priority = 0;
};

/// True for ``.erf``/``.rim`` paths (including ``*.gpu.rim``).
[[nodiscard]] bool has_container_suffix(std::string_view relative);

/// True when a directory component of the path is ``override``.
[[nodiscard]] bool is_loose_override_path(std::string_view relative);

/// MO2-style overlay: base installation, enabled mods by priority, overwrite.
///
/// Files are merged at case-insensitive relative paths; a higher priority
/// layer replaces the lower layer's file and within one layer the first path
/// in byte order wins a case collision. Nothing is written.
class ContentOverlay {
 public:
  explicit ContentOverlay(std::vector<OverlayLayer> layers);

  static ContentOverlay base(const std::filesystem::path& root);

  static ContentOverlay from_profile(const std::filesystem::path& base_root,
                                     const ModProfile& profile);

  [[nodiscard]] const std::vector<OverlayLayer>& layers() const noexcept { return layers_; }
  [[nodiscard]] const std::map<std::string, OverlayFile>& files() const noexcept { return files_; }
  [[nodiscard]] const std::vector<std::string>& warnings() const noexcept { return warnings_; }

  [[nodiscard]] std::optional<OverlayFile> find(std::string_view relative) const;

 private:
  void scan_layer(const OverlayLayer& layer);

  std::vector<OverlayLayer> layers_;
  std::map<std::string, OverlayFile> files_;
  std::vector<std::string> warnings_;
};

}  // namespace dao::content
