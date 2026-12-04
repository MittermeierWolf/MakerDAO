#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/campaign.hpp"
#include "dao/content/talk_table.hpp"

namespace dao::content {

class TalkTableSetError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Candidate values for one talk-string reference. No engine precedence is
/// assumed when multiple selected files provide different text.
struct TalkStringResolution {
  std::uint32_t string_ref = 0;
  std::string status;
  std::optional<std::string> base_text;
  std::optional<std::string> f_variant_text;
  std::vector<std::string> base_sources;
  std::vector<std::string> f_variant_sources;
  bool base_conflict = false;
  bool f_variant_conflict = false;
};

struct TalkTableSelection {
  std::string language;
  std::vector<std::filesystem::path> base_paths;
  std::vector<std::filesystem::path> f_variant_paths;
  std::vector<std::filesystem::path> directories;
};

/// Select tables from the campaign/package folders, enabled Addins, and
/// explicitly requested Offers. Table directory relationships are observed;
/// this selector is a documented port policy, not a proven engine search order.
[[nodiscard]] TalkTableSelection select_talk_table_paths(
    const std::filesystem::path& root, const CampaignConfig& campaign,
    std::string_view language,
    const std::optional<std::set<std::string>>& active_addins = std::nullopt,
    bool include_disabled = false, const std::set<std::string>& active_offers = {});

/// Merge exact-language base and `_f` variant tables while preserving sources
/// and detecting conflicting text. `_f` is reported separately, not selected.
class TalkTableSet {
 public:
  TalkTableSet(std::filesystem::path root, std::string language,
               std::vector<TalkTable> base_tables,
               std::vector<TalkTable> f_variant_tables = {});

  [[nodiscard]] const std::string& language() const noexcept { return language_; }
  [[nodiscard]] const std::vector<TalkTable>& base_tables() const noexcept {
    return base_tables_;
  }
  [[nodiscard]] const std::vector<TalkTable>& f_variant_tables() const noexcept {
    return f_variant_tables_;
  }
  [[nodiscard]] TalkStringResolution resolve(std::uint32_t string_ref) const;

 private:
  struct MergedText {
    std::optional<std::string> text;
    std::vector<std::string> sources;
    bool conflict = false;
  };

  [[nodiscard]] std::map<std::uint32_t, MergedText> merge(
      const std::vector<TalkTable>& tables) const;

  std::filesystem::path root_;
  std::string language_;
  std::vector<TalkTable> base_tables_;
  std::vector<TalkTable> f_variant_tables_;
  std::map<std::uint32_t, MergedText> base_;
  std::map<std::uint32_t, MergedText> f_variant_;
};

/// Load the selected table files. An absent language file is not replaced by a
/// different language; missing references remain observable in `resolve`.
[[nodiscard]] TalkTableSet load_runtime_talk_tables(
    const std::filesystem::path& root, const CampaignConfig& campaign,
    std::string_view language,
    const std::optional<std::set<std::string>>& active_addins = std::nullopt,
    bool include_disabled = false, const std::set<std::string>& active_offers = {});

}  // namespace dao::content
