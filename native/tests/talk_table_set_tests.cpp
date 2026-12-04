#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "dao/content/talk_table_set.hpp"

namespace {

namespace fs = std::filesystem;
using dao::content::CampaignConfig;
using dao::content::TalkEntry;
using dao::content::TalkTable;
using dao::content::TalkTableSet;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                  \
    }                                                                                           \
  } while (false)

fs::path make_root(std::string_view name) {
  const auto root = fs::temp_directory_path() / std::string(name);
  std::error_code error;
  fs::remove_all(root, error);
  fs::create_directories(root);
  return fs::canonical(root);
}

void write_text(const fs::path& path, std::string_view value) {
  fs::create_directories(path.parent_path());
  std::ofstream stream(path, std::ios::binary);
  stream.write(value.data(), static_cast<std::streamsize>(value.size()));
}

void test_merges_identical_values_and_keeps_f_variant_separate() {
  const auto root = make_root("dao-talk-table-set-merge-tests");
  TalkTable base_core;
  base_core.path = root / "packages/core/data/talktables/core_en-us.tlk";
  base_core.entries = {{100, "same"}, {200, "base"}, {300, "conflict-a"}};
  TalkTable base_module;
  base_module.path = root / "modules/single player/data/talktables/singleplayer_en-us.tlk";
  base_module.entries = {{100, "same"}, {300, "conflict-b"}};
  TalkTable female;
  female.path = root / "modules/single player/data/talktables/singleplayer_en-us_f.tlk";
  female.entries = {{200, "female"}, {400, "only-female"}};

  TalkTableSet tables(root, "en-us", {base_core, base_module}, {female});

  const auto identical = tables.resolve(100);
  CHECK(identical.status == "resolved");
  CHECK(identical.base_text.value() == "same");
  CHECK(identical.base_sources.size() == 2);
  const auto variant = tables.resolve(200);
  CHECK(variant.status == "f_variant_available");
  CHECK(variant.base_text.value() == "base");
  CHECK(variant.f_variant_text.value() == "female");
  const auto conflict = tables.resolve(300);
  CHECK(conflict.status == "conflict");
  CHECK(conflict.base_conflict);
  CHECK(!conflict.base_text.has_value());
  const auto female_only = tables.resolve(400);
  CHECK(female_only.status == "f_variant_only");
  CHECK(female_only.f_variant_text.value() == "only-female");
  CHECK(tables.resolve(500).status == "not_found");
  CHECK(tables.resolve(dao::content::kMissingStringRef).status == "no_string_ref");

  std::error_code error;
  fs::remove_all(root, error);
}

void test_selects_module_packages_enabled_addins_and_explicit_offers() {
  const auto root = make_root("dao-talk-table-set-path-tests");
  const std::vector<fs::path> directories = {
      root / "packages/core/data/talktables",
      root / "packages/core_ep1/data/talktables",
      root / "modules/selected/data/talktables",
      root / "Addins/enabled/core/data/talktables",
      root / "Addins/enabled/module/data/talktables",
      root / "Addins/disabled/core/data/talktables",
      root / "Addins/disabled/module/data/talktables",
      root / "Offers/bonus/module/data/talktables",
  };
  for (const auto& directory : directories) {
    write_text(directory / "table_en-us.tlk", "");
    write_text(directory / "table_en-us_f.tlk", "");
  }
  write_text(root / "Addins/enabled/manifest.xml",
             "<Manifest><AddInItem UID=\"ENABLED\" Enabled=\"1\"/></Manifest>");
  write_text(root / "Addins/disabled/manifest.xml",
             "<Manifest><AddInItem UID=\"DISABLED\" Enabled=\"0\"/></Manifest>");
  write_text(root / "Offers/bonus/manifest.xml",
             "<Manifest Type=\"Offer\"><OfferItem UID=\"BONUS\"/></Manifest>");

  CampaignConfig campaign;
  campaign.path = root / "modules/selected/module.cif";
  campaign.packages = {"core_ep1"};
  const auto normal = dao::content::select_talk_table_paths(root, campaign, "EN-US");
  CHECK(normal.language == "en-us");
  CHECK(normal.base_paths.size() == 5);
  CHECK(normal.f_variant_paths.size() == 5);
  CHECK(std::none_of(normal.base_paths.begin(), normal.base_paths.end(), [](const fs::path& path) {
    return path.generic_string().find("Addins/disabled") != std::string::npos;
  }));
  CHECK(std::none_of(normal.base_paths.begin(), normal.base_paths.end(), [](const fs::path& path) {
    return path.generic_string().find("Offers/bonus") != std::string::npos;
  }));

  const auto with_offer =
      dao::content::select_talk_table_paths(root, campaign, "en-us", std::nullopt, false,
                                            {"bonus"});
  CHECK(with_offer.base_paths.size() == 6);
  const auto with_disabled =
      dao::content::select_talk_table_paths(root, campaign, "en-us", std::nullopt, true);
  CHECK(with_disabled.base_paths.size() == 7);

  std::error_code error;
  fs::remove_all(root, error);
}

}  // namespace

int main() {
  try {
    test_merges_identical_values_and_keeps_f_variant_separate();
    test_selects_module_packages_enabled_addins_and_explicit_offers();
    std::cout << "talk table set tests passed\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "talk table set tests failed: " << error.what() << '\n';
    return 1;
  }
}
