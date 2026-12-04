#include "dao/content/talk_table_set.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/content/catalog.hpp"

namespace dao::content {
namespace {

namespace fs = std::filesystem;

[[nodiscard]] std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return value;
}

[[nodiscard]] std::string relative_label(const fs::path& path, const fs::path& root) {
  std::error_code error;
  const auto relative = fs::relative(path, root, error);
  return error ? path.generic_string() : relative.generic_string();
}

void collect_table_paths(const std::vector<fs::path>& directories, std::string_view language,
                         std::vector<fs::path>& base, std::vector<fs::path>& f_variant) {
  const auto locale_suffix = "_" + std::string(language);
  const auto female_suffix = locale_suffix + "_f";
  std::set<fs::path> base_set;
  std::set<fs::path> female_set;
  for (const auto& directory : directories) {
    std::error_code error;
    if (!fs::is_directory(directory, error)) {
      continue;
    }
    for (fs::directory_iterator iterator(directory, error);
         !error && iterator != fs::directory_iterator(); iterator.increment(error)) {
      if (!iterator->is_regular_file(error) || lower_ascii(iterator->path().extension().string()) !=
                                                   ".tlk") {
        continue;
      }
      const auto stem = lower_ascii(iterator->path().stem().string());
      if (stem.ends_with(female_suffix)) {
        female_set.insert(iterator->path());
      } else if (stem.ends_with(locale_suffix)) {
        base_set.insert(iterator->path());
      }
    }
  }
  base.assign(base_set.begin(), base_set.end());
  f_variant.assign(female_set.begin(), female_set.end());
}

[[nodiscard]] std::vector<fs::path> collect_directories(
    const fs::path& root, const CampaignConfig& campaign,
    const std::optional<std::set<std::string>>& active_addins, bool include_disabled,
    const std::set<std::string>& active_offers) {
  std::set<fs::path> directories;
  std::set<std::string> packages{"core"};
  packages.insert(campaign.packages.begin(), campaign.packages.end());
  for (const auto& package : packages) {
    directories.insert(root / "packages" / package / "data" / "talktables");
  }
  directories.insert(campaign.module_directory() / "data" / "talktables");

  const auto catalog = load_catalog(root);
  std::set<std::string> seen_addins;
  for (const auto& item : catalog.items) {
    if (item.kind != "addin") {
      continue;
    }
    const auto folder = lower_ascii(fs::path(item.manifest).parent_path().filename().string());
    seen_addins.insert(folder);
    if (active_addins && active_addins->count(folder) == 0) {
      continue;
    }
    if (!include_disabled && item.enabled && !*item.enabled) {
      continue;
    }
    const auto actual_folder = fs::path(item.manifest).parent_path().filename();
    const auto addin = root / "Addins" / actual_folder;
    directories.insert(addin / "core" / "data" / "talktables");
    directories.insert(addin / "module" / "data" / "talktables");
  }
  if (active_addins) {
    for (const auto& name : *active_addins) {
      const auto lowered = lower_ascii(name);
      if (seen_addins.contains(lowered)) {
        continue;
      }
      const auto addin = root / "Addins" / lowered;
      directories.insert(addin / "core" / "data" / "talktables");
      directories.insert(addin / "module" / "data" / "talktables");
    }
  }

  for (const auto& offer : active_offers) {
    const auto path = root / "Offers" / lower_ascii(offer);
    directories.insert(path / "core" / "data" / "talktables");
    directories.insert(path / "module" / "data" / "talktables");
  }
  return {directories.begin(), directories.end()};
}

}  // namespace

TalkTableSelection select_talk_table_paths(
    const fs::path& root, const CampaignConfig& campaign, std::string_view language,
    const std::optional<std::set<std::string>>& active_addins, bool include_disabled,
    const std::set<std::string>& active_offers) {
  const auto selected_language = lower_ascii(std::string(language));
  if (selected_language.empty()) {
    throw TalkTableSetError("a language tag is required to select talk tables");
  }
  const auto resolved_root = fs::weakly_canonical(root);
  std::optional<std::set<std::string>> normalized_addins;
  if (active_addins) {
    normalized_addins.emplace();
    for (const auto& addin : *active_addins) {
      normalized_addins->insert(lower_ascii(addin));
    }
  }
  std::set<std::string> normalized_offers;
  for (const auto& offer : active_offers) {
    normalized_offers.insert(lower_ascii(offer));
  }
  TalkTableSelection result;
  result.language = selected_language;
  result.directories = collect_directories(resolved_root, campaign, normalized_addins,
                                           include_disabled, normalized_offers);
  collect_table_paths(result.directories, result.language, result.base_paths,
                      result.f_variant_paths);
  return result;
}

TalkTableSet::TalkTableSet(fs::path root, std::string language,
                           std::vector<TalkTable> base_tables,
                           std::vector<TalkTable> f_variant_tables)
    : root_(fs::weakly_canonical(root)),
      language_(lower_ascii(std::move(language))),
      base_tables_(std::move(base_tables)),
      f_variant_tables_(std::move(f_variant_tables)),
      base_(merge(base_tables_)),
      f_variant_(merge(f_variant_tables_)) {}

std::map<std::uint32_t, TalkTableSet::MergedText> TalkTableSet::merge(
    const std::vector<TalkTable>& tables) const {
  std::map<std::uint32_t, MergedText> merged;
  for (const auto& table : tables) {
    const auto source = relative_label(table.path, root_);
    for (const auto& [string_id, text] : table.text_map()) {
      if (string_id == kMissingStringRef) {
        continue;
      }
      auto& entry = merged[string_id];
      if (!entry.text) {
        entry.text = text;
      } else if (*entry.text != text) {
        entry.conflict = true;
      }
      if (std::find(entry.sources.begin(), entry.sources.end(), source) == entry.sources.end()) {
        entry.sources.push_back(source);
      }
    }
  }
  for (auto& [string_id, entry] : merged) {
    static_cast<void>(string_id);
    std::sort(entry.sources.begin(), entry.sources.end());
    if (entry.conflict) {
      entry.text.reset();
    }
  }
  return merged;
}

TalkStringResolution TalkTableSet::resolve(std::uint32_t string_ref) const {
  TalkStringResolution result;
  result.string_ref = string_ref;
  if (string_ref == kMissingStringRef) {
    result.status = "no_string_ref";
    return result;
  }
  const auto base = base_.find(string_ref);
  const auto female = f_variant_.find(string_ref);
  if (base == base_.end() && female == f_variant_.end()) {
    result.status = "not_found";
    return result;
  }
  if (base != base_.end()) {
    result.base_text = base->second.text;
    result.base_sources = base->second.sources;
    result.base_conflict = base->second.conflict;
  }
  if (female != f_variant_.end()) {
    result.f_variant_text = female->second.text;
    result.f_variant_sources = female->second.sources;
    result.f_variant_conflict = female->second.conflict;
  }
  if (result.base_conflict || result.f_variant_conflict) {
    result.status = "conflict";
  } else if (!result.base_text && result.f_variant_text) {
    result.status = "f_variant_only";
  } else if (result.base_text && result.f_variant_text &&
             *result.base_text != *result.f_variant_text) {
    result.status = "f_variant_available";
  } else {
    result.status = "resolved";
  }
  return result;
}

TalkTableSet load_runtime_talk_tables(
    const fs::path& root, const CampaignConfig& campaign, std::string_view language,
    const std::optional<std::set<std::string>>& active_addins, bool include_disabled,
    const std::set<std::string>& active_offers) {
  const auto paths = select_talk_table_paths(root, campaign, language, active_addins,
                                             include_disabled, active_offers);
  std::vector<TalkTable> base_tables;
  std::vector<TalkTable> f_variant_tables;
  try {
    for (const auto& path : paths.base_paths) {
      base_tables.push_back(read_talk_table(path));
    }
    for (const auto& path : paths.f_variant_paths) {
      f_variant_tables.push_back(read_talk_table(path));
    }
  } catch (const std::exception& error) {
    throw TalkTableSetError(std::string("cannot load selected talk tables: ") + error.what());
  }
  return TalkTableSet(root, paths.language, std::move(base_tables),
                      std::move(f_variant_tables));
}

}  // namespace dao::content
