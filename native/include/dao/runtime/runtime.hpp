#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/campaign.hpp"
#include "dao/content/resource_manager.hpp"
#include "dao/content/talk_table_set.hpp"
#include "dao/world/area_objects.hpp"
#include "dao/world/area_templates.hpp"
#include "dao/world/area_scene.hpp"

namespace dao::runtime {

/// Raised when the runtime cannot be configured for an installation.
class RuntimeSetupError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct RuntimeConfig {
  std::filesystem::path root;
  std::optional<std::string> language;
  std::vector<std::string> addins;
  bool include_disabled = false;
  std::size_t max_triangles = 4'000'000;
  bool use_cache = true;
  std::optional<std::filesystem::path> cache_dir;
  /// Command-line detail level; not part of the serialized runtime config.
  bool verbose = false;
};

/// Own the installation root, the resource manager, the campaign and the area
/// loader. The index is built once and shared with area collision. This layer
/// still has no window, renderer or game loop; it only ties the readers
/// together and records how long each stage takes.
class Runtime {
 public:
  explicit Runtime(RuntimeConfig config);

  [[nodiscard]] const RuntimeConfig& config() const noexcept { return config_; }
  [[nodiscard]] const std::map<std::string, double>& timings() const noexcept {
    return timings_;
  }
  [[nodiscard]] const std::optional<content::CampaignConfig>& campaign() const noexcept {
    return campaign_;
  }

  /// Return the resource manager, building the index on first use.
  content::ResourceManager& resources();

  [[nodiscard]] std::filesystem::path campaign_path() const;

  /// Read the campaign module config, defaulting to ``singleplayer.cif``.
  const content::CampaignConfig& load_campaign(
      std::optional<std::filesystem::path> cif = std::nullopt);

  /// Resolve one campaign area to its environment and layout files.
  [[nodiscard]] content::AreaPath area_path(std::string_view area) const;

  /// Return the environment directory of one campaign area.
  [[nodiscard]] std::filesystem::path area_environment(std::string_view area) const;

  /// Read the placed objects of one area from its layout RIM.
  world::AreaObjects load_area_objects(std::string_view area);

  /// Resolve direct `.utc`/`.utp`/`.utt` templates for one area's objects.
  world::AreaTemplateBindings load_area_object_templates(const world::AreaObjects& area);

  /// Select exact-language talk tables for the campaign and enabled content.
  content::TalkTableSet load_talk_tables(
      const std::vector<std::string>& active_offers = {});

  /// Load an area by campaign area name, not by environment name.
  world::AreaScene load_area_by_name(std::string_view area, bool include_navigation = true,
                                     bool include_collision = true);

  /// Load one area, reusing the resource index when collision is needed.
  world::AreaScene load_area(const std::filesystem::path& target,
                             bool include_navigation = true,
                             bool include_collision = true);

  [[nodiscard]] std::string describe_json(bool pretty) const;

 private:
  RuntimeConfig config_;
  std::optional<content::ResourceManager> resources_;
  std::optional<content::CampaignConfig> campaign_;
  std::map<std::string, double> timings_;
};

/// JSON shapes shared with ``dao_port.area_scene.to_dict``.
[[nodiscard]] std::string area_scene_json(const world::AreaScene& scene,
                                          bool include_rooms, bool pretty);

/// JSON shape shared with ``dao_port.area_objects.to_dict`` (metadata only).
[[nodiscard]] std::string area_objects_json(const world::AreaObjects& area, bool pretty);

/// JSON shape for opt-in per-object template bindings and their unique catalog.
[[nodiscard]] std::string area_template_bindings_json(
    const world::AreaTemplateBindings& bindings, bool pretty,
    const content::TalkTableSet* talk_tables = nullptr, bool include_references = false);

/// One element of the runtime ``areas`` array: the area scene object, with an
/// optional ``objects`` member read from the layout RIM.
[[nodiscard]] std::string area_entry_json(const world::AreaScene& scene,
                                          const world::AreaObjects* objects,
                                          bool include_rooms, bool pretty,
                                          const world::AreaTemplateBindings* templates = nullptr,
                                          const content::TalkTableSet* talk_tables = nullptr,
                                          bool include_references = false);

}  // namespace dao::runtime
