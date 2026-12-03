#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "dao/content/campaign.hpp"

namespace {

namespace fs = std::filesystem;
using dao::content::CampaignConfig;
using dao::content::CampaignError;
using dao::content::CampaignVariable;
using dao::content::RimNode;
using dao::gff4::Value4;
using dao::gff4::ValueKind;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

RimNode node(std::string tag, std::string area, std::optional<std::string> environment = {},
             std::optional<std::string> rim = {}, std::vector<RimNode> children = {}) {
  RimNode result;
  result.tag = std::move(tag);
  result.area = std::move(area);
  result.environment = std::move(environment);
  result.rim = std::move(rim);
  result.children = std::move(children);
  return result;
}

Value4 integer_value(std::int64_t value) {
  Value4 result;
  result.kind = ValueKind::integer;
  result.integer = value;
  return result;
}

CampaignConfig sample_config() {
  CampaignConfig config;
  config.path = fs::path("modules") / "single player" / "singleplayer.cif";
  config.entry_area = "default_start_area";
  config.entry_area_list = "start_list";
  config.entry_script = "sp_module";
  config.entry_client_script = "";
  config.entry_position = std::array<double, 3>{1.0, 2.5, -3.25};
  config.entry_orientation = std::array<double, 3>{0.0, 1.0, 0.5};
  config.display_names = {{"en-us", "Campaign"}, {"fr-fr", ""}};
  config.descriptions = {{"en-us", "Description"}};
  config.packages = {"package_a", "package_b"};

  CampaignVariable first;
  first.name = "AREA_COUNTER";
  first.type = dao::content::kVarTypeInt;
  first.value = integer_value(7);
  CampaignVariable second;
  second.name = "START_STATE";
  second.type = dao::content::kVarTypeString;
  config.variables = {first, second};

  auto leaf = node("Redcliffe", "arl100ar_redcliffe_village", "lak100d",
                   "al_arl01al_redcliffe_villag");
  auto other = node("Store", "arl170ar_general_store", "lak101d",
                    "al_arl01al_redcliffe_villag");
  config.rim_root = node("Single Player", "", {}, {}, {leaf, other});
  return config;
}

void test_summary_counts() {
  const auto config = sample_config();
  const auto summary = dao::content::summarize(config);
  CHECK(summary.entry_area == "default_start_area");
  CHECK(summary.entry_script == "sp_module");
  CHECK(summary.display_name_en_us == "Campaign");
  CHECK(summary.variables == 2);
  CHECK(summary.rim_nodes == 3);
  CHECK(summary.areas == 2);
  CHECK(summary.environments == 2);
  CHECK(summary.layout_rims == 1);
  CHECK(summary.packages.size() == 2);
}

void test_area_walk_and_map() {
  auto config = sample_config();
  auto duplicate = node("Duplicate", "arl100ar_redcliffe_village", "other", "other_rim");
  config.rim_root->children.push_back(duplicate);

  std::vector<std::string> tags;
  config.rim_root->walk(
      [&tags](const RimNode& value) { tags.push_back(value.tag); });
  CHECK(tags.size() == 4);
  CHECK(tags[0] == "Single Player");
  CHECK(tags[3] == "Duplicate");

  const auto map = config.area_map();
  CHECK(map.size() == 2);
  CHECK(map.at("arl100ar_redcliffe_village")->environment == "other");
  CHECK(map.at("arl170ar_general_store")->environment == "lak101d");
}

void test_variable_map_last_wins() {
  auto config = sample_config();
  CampaignVariable duplicate;
  duplicate.name = "AREA_COUNTER";
  duplicate.type = dao::content::kVarTypeFloat;
  duplicate.value = integer_value(9);
  config.variables.push_back(duplicate);

  const auto map = config.variable_map();
  CHECK(map.size() == 2);
  CHECK(map.at("AREA_COUNTER")->type == dao::content::kVarTypeFloat);
}

void test_variable_kinds() {
  CampaignVariable variable;
  variable.type = dao::content::kVarTypeInt;
  CHECK(variable.kind() == "int");
  variable.type = dao::content::kVarTypeFloat;
  CHECK(variable.kind() == "float");
  variable.type = dao::content::kVarTypeString;
  CHECK(variable.kind() == "string");
  variable.type = dao::content::kVarTypeVoid;
  CHECK(variable.kind() == "void");
  variable.type = dao::content::kVarTypeResource;
  CHECK(variable.kind() == "resource");
  variable.type = 99;
  CHECK(variable.kind() == "unknown_99");
}

void test_summary_json() {
  const auto config = sample_config();
  const auto text = dao::content::summary_json(dao::content::summarize(config), false);
  CHECK(text ==
        "{\"entry_area\":\"default_start_area\",\"entry_script\":\"sp_module\","
        "\"display_name_en_us\":\"Campaign\",\"variables\":2,\"rim_nodes\":3,"
        "\"areas\":2,\"environments\":2,\"layout_rims\":1,"
        "\"packages\":[\"package_a\",\"package_b\"]}");
}

void test_campaign_json_shape() {
  const auto config = sample_config();
  const auto text = dao::content::campaign_json(config, false);
  CHECK(text.find("\"path\":\"modules/single player/singleplayer.cif\"") !=
        std::string::npos);
  CHECK(text.find("\"entry_position\":[1.0,2.5,-3.25]") != std::string::npos);
  CHECK(text.find("\"entry_orientation\":[0.0,1.0,0.5]") != std::string::npos);
  CHECK(text.find("\"variables\":[{\"name\":\"AREA_COUNTER\",\"type\":\"int\","
                  "\"value\":7}") != std::string::npos);
  CHECK(text.find("\"rim_root\":{\"tag\":\"Single Player\",\"area\":\"\","
                  "\"environment\":null,\"rim\":null,\"children\":[") !=
        std::string::npos);
}

void test_validation_json() {
  dao::content::AreaValidation validation;
  validation.areas = 3;
  validation.missing_environment = {"den404d"};
  validation.missing_layout = {"al_char_stage"};
  validation.case_matches = {{"environment", "Den201d", "/root/den201d/den201d.rim"}};
  const auto text = dao::content::validation_json(validation, false);
  CHECK(text ==
        "{\"areas\":3,\"missing_environment\":[\"den404d\"],"
        "\"missing_layout\":[\"al_char_stage\"],\"case_matches\":[{\"kind\":"
        "\"environment\",\"reference\":\"Den201d\",\"path\":"
        "\"/root/den201d/den201d.rim\"}]}");
}

void test_resolve_path_ci() {
  const auto base = fs::temp_directory_path() / "dao-campaign-tests";
  std::error_code error;
  fs::remove_all(base, error);
  fs::create_directories(base / "PACKAGES" / "Core" / "env" / "Den201d");
  {
    std::ofstream stream(base / "PACKAGES" / "Core" / "env" / "Den201d" / "Den201d.rim");
    stream << "stub";
  }

  const std::vector<std::string> parts = {"packages", "core", "env", "den201d",
                                          "den201d.rim"};
  const auto resolved = dao::content::resolve_path_ci(base, parts);
  CHECK(resolved.has_value());
  CHECK(resolved->filename().string() == "Den201d.rim");
  CHECK(resolved->parent_path().filename().string() == "Den201d");
  CHECK(resolved->parent_path().parent_path().filename().string() == "env");

  const std::vector<std::string> missing = {"packages", "core", "env", "nope"};
  CHECK(!dao::content::resolve_path_ci(base, missing).has_value());

  fs::remove_all(base, error);
}

void test_locate_area_files() {
  const auto base = fs::temp_directory_path() / "dao-campaign-locate";
  std::error_code error;
  fs::remove_all(base, error);
  fs::create_directories(base / "packages" / "core" / "env" / "lak100d");
  fs::create_directories(base / "modules" / "single player" / "data");
  {
    std::ofstream stream(base / "packages" / "core" / "env" / "lak100d" / "lak100d.rim");
    stream << "stub";
  }
  {
    std::ofstream stream(base / "modules" / "single player" / "data" /
                         "al_arl01al_redcliffe_villag.rim");
    stream << "stub";
  }

  auto config = sample_config();
  config.path = base / "modules" / "single player" / "singleplayer.cif";

  const auto located =
      dao::content::locate_area_files(base, config, "arl100ar_redcliffe_village");
  CHECK(located.area == "arl100ar_redcliffe_village");
  CHECK(located.environment == "lak100d");
  CHECK(located.layout_rim == "al_arl01al_redcliffe_villag");
  CHECK(located.environment_rim.has_value());
  CHECK(located.environment_rim->filename().string() == "lak100d.rim");
  CHECK(located.layout_rim_path.has_value());
  CHECK(located.layout_rim_path->filename().string() ==
        "al_arl01al_redcliffe_villag.rim");

  bool rejected = false;
  try {
    static_cast<void>(dao::content::locate_area_files(base, config, "no_such_area"));
  } catch (const CampaignError& failure) {
    rejected = std::string(failure.what()) ==
               "area not present in the campaign: 'no_such_area'";
  }
  CHECK(rejected);

  fs::remove_all(base, error);
}

void test_validate_areas() {
  const auto base = fs::temp_directory_path() / "dao-campaign-validate";
  std::error_code error;
  fs::remove_all(base, error);
  fs::create_directories(base / "packages" / "core" / "env" / "den201d");
  fs::create_directories(base / "modules" / "single player" / "data");
  {
    std::ofstream stream(base / "packages" / "core" / "env" / "den201d" / "den201d.rim");
    stream << "stub";
  }
  {
    std::ofstream stream(base / "modules" / "single player" / "data" / "present_rim.rim");
    stream << "stub";
  }

  auto config = sample_config();
  config.path = base / "modules" / "single player" / "singleplayer.cif";
  config.rim_root =
      node("Root", "", {}, {},
           {node("Den", "area_den", "Den201d", "present_rim"),
            node("Missing", "area_missing", "den404d", "al_char_stage")});

  const auto validation = dao::content::validate_areas(base, config);
  CHECK(validation.areas == 2);
  CHECK(validation.missing_environment.size() == 1);
  CHECK(validation.missing_environment[0] == "den404d");
  CHECK(validation.missing_layout.size() == 1);
  CHECK(validation.missing_layout[0] == "al_char_stage");
  CHECK(validation.case_matches.size() == 1);
  CHECK(validation.case_matches[0].kind == "environment");
  CHECK(validation.case_matches[0].reference == "Den201d");

  fs::remove_all(base, error);
}

}  // namespace

int main() {
  try {
    test_summary_counts();
    test_area_walk_and_map();
    test_variable_map_last_wins();
    test_variable_kinds();
    test_summary_json();
    test_campaign_json_shape();
    test_validation_json();
    test_resolve_path_ci();
    test_locate_area_files();
    test_validate_areas();
    std::cout << "campaign tests passed\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "campaign tests failed: " << exception.what() << '\n';
    return 1;
  }
}
