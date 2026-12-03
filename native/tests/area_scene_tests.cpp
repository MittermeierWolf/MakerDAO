#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/world/area_scene.hpp"

namespace fs = std::filesystem;

namespace {

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

dao::content::ResourceCandidate make_candidate(std::string name, std::string container,
                                               std::string layer, int precedence,
                                               std::optional<std::int64_t> priority = std::nullopt,
                                               std::optional<bool> enabled = true,
                                               std::optional<std::string> language = std::nullopt) {
  dao::content::ResourceCandidate candidate;
  candidate.name = std::move(name);
  candidate.container = std::move(container);
  candidate.layer = std::move(layer);
  candidate.precedence = precedence;
  candidate.manifest_priority = priority;
  candidate.content_enabled = enabled;
  candidate.language = std::move(language);
  return candidate;
}

void test_resolve_environment() {
  const fs::path root = "/games/dao";
  const auto named = dao::world::resolve_environment("arena", root);
  CHECK(named.directory == root / "packages" / "core" / "env" / "arena");
  CHECK(named.arl_path == root / "packages" / "core" / "env" / "arena.arl");

  const auto from_arl = dao::world::resolve_environment("/x/env/den510c.arl", root);
  CHECK(from_arl.directory == "/x/env/den510c");
  CHECK(from_arl.arl_path == "/x/env/den510c.arl");

  const auto from_opf = dao::world::resolve_environment("/x/env/den510c.opf", root);
  CHECK(from_opf.directory == "/x/env/den510c");
  CHECK(from_opf.arl_path == "/x/env/den510c.arl");

  bool rejected = false;
  try {
    static_cast<void>(dao::world::resolve_environment("arena", std::nullopt));
  } catch (const dao::world::AreaSceneError&) {
    rejected = true;
  }
  CHECK(rejected);

  rejected = false;
  try {
    static_cast<void>(dao::world::resolve_environment("/x/env/den510c.txt", root));
  } catch (const dao::world::AreaSceneError&) {
    rejected = true;
  }
  CHECK(rejected);
}

void test_addin_of() {
  CHECK(dao::content::addin_of("Addins/DAO_PRC_EP_1/core/env/x.rim") == "dao_prc_ep_1");
  CHECK(!dao::content::addin_of("packages/core/env/x.rim"));
  CHECK(!dao::content::addin_of("Addins"));
}

void test_resolution_precedence() {
  std::map<std::string, std::vector<dao::content::ResourceCandidate>> index;
  index["fire.dds"] = {
      make_candidate("fire.dds", "packages/core/data/a.rim", "packages", 100),
      make_candidate("fire.dds", "Addins/dao_prc_ep_1/core/data/b.rim", "addins", 300,
                     std::int64_t{10}),
      make_candidate("fire.dds", "override/c.rim", "override", 400),
  };

  dao::content::ResourceManager manager("/games/dao", index);
  const auto resolution = manager.resolve("FIRE.DDS");
  CHECK(resolution.winner.has_value());
  CHECK(resolution.winner->container == "override/c.rim");
  CHECK(resolution.candidates.size() == 3);
  CHECK(resolution.ambiguous);
  CHECK(!resolution.tied);
  CHECK(resolution.winner->layer == "override");
}

void test_addin_scope() {
  std::map<std::string, std::vector<dao::content::ResourceCandidate>> index;
  index["prop.utp"] = {
      make_candidate("prop.utp", "packages/core/data/a.rim", "packages", 100),
      make_candidate("prop.utp", "Addins/dao_prc_ep_1/core/data/b.rim", "addins", 300),
      make_candidate("prop.utp", "Addins/dao_prc_lel/core/data/c.rim", "addins", 300),
  };

  dao::content::ResourceManagerOptions options;
  options.active_addins = std::set<std::string>{"dao_prc_ep_1"};
  dao::content::ResourceManager manager("/games/dao", index, options);

  const auto resolution = manager.resolve("prop.utp");
  CHECK(resolution.winner.has_value());
  CHECK(resolution.winner->container == "Addins/dao_prc_ep_1/core/data/b.rim");
  CHECK(resolution.candidates.size() == 2);
  CHECK(!resolution.tied);

  dao::content::ResourceManagerOptions none;
  none.active_addins = std::set<std::string>{"not_installed"};
  dao::content::ResourceManager without("/games/dao", index, none);
  const auto fallback = without.resolve("prop.utp");
  CHECK(fallback.winner.has_value());
  CHECK(fallback.winner->container == "packages/core/data/a.rim");
  CHECK(fallback.candidates.size() == 1);
}

void test_language_and_disabled() {
  std::map<std::string, std::vector<dao::content::ResourceCandidate>> index;
  index["text.tlk"] = {
      make_candidate("text.tlk", "packages/core/data/a.rim", "packages", 100,
                     std::nullopt, true, std::string("fr")),
      make_candidate("text.tlk", "packages/core/data/b.rim", "packages", 100,
                     std::nullopt, true, std::nullopt),
      make_candidate("text.tlk", "modules/dao_main/data/c.rim", "modules", 200,
                     std::nullopt, false, std::nullopt),
  };

  dao::content::ResourceManagerOptions options;
  options.language = "en-us";
  dao::content::ResourceManager manager("/games/dao", index, options);
  const auto resolution = manager.resolve("text.tlk");
  CHECK(resolution.winner.has_value());
  CHECK(resolution.winner->container == "packages/core/data/b.rim");
  CHECK(resolution.candidates.size() == 1);

  dao::content::ResourceManagerOptions with_disabled;
  with_disabled.language = "en-us";
  with_disabled.include_disabled = true;
  dao::content::ResourceManager kept("/games/dao", index, with_disabled);
  const auto enabled = kept.resolve("text.tlk");
  CHECK(enabled.winner.has_value());
  CHECK(enabled.winner->container == "modules/dao_main/data/c.rim");
  CHECK(enabled.candidates.size() == 2);
}

void test_tie_and_missing() {
  std::map<std::string, std::vector<dao::content::ResourceCandidate>> index;
  index["same.dds"] = {
      make_candidate("same.dds", "packages/core/data/b.rim", "packages", 100),
      make_candidate("same.dds", "packages/core/data/a.rim", "packages", 100),
  };
  dao::content::ResourceManager manager("/games/dao", index);
  const auto resolution = manager.resolve("same.dds");
  CHECK(resolution.winner.has_value());
  CHECK(resolution.winner->container == "packages/core/data/a.rim");
  CHECK(resolution.tied);
  CHECK(resolution.ambiguous);

  const auto missing = manager.resolve("absent.dds");
  CHECK(missing.missing());
  CHECK(missing.candidates.empty());
  CHECK(!missing.ambiguous);
  CHECK(!missing.tied);

  bool rejected = false;
  try {
    static_cast<void>(manager.read("absent.dds"));
  } catch (const dao::content::ResourceManagerError&) {
    rejected = true;
  }
  CHECK(rejected);
}

void test_list_extension() {
  std::map<std::string, std::vector<dao::content::ResourceCandidate>> index;
  index["A.DDS"] = {make_candidate("A.DDS", "packages/core/data/a.rim", "packages", 100)};
  index["b.dds"] = {make_candidate("b.dds", "packages/core/data/a.rim", "packages", 100)};
  index["c.nss"] = {make_candidate("c.nss", "packages/core/data/a.rim", "packages", 100)};
  index["d.dds"] = {
      make_candidate("d.dds", "Addins/dao_prc_ep_1/core/data/b.rim", "addins", 300)};

  dao::content::ResourceManagerOptions options;
  options.active_addins = std::set<std::string>{"other"};
  dao::content::ResourceManager manager("/games/dao", index, options);
  const auto names = manager.list_extension("dds");
  CHECK(names.size() == 2);
  CHECK(names[0] == "A.DDS");
  CHECK(names[1] == "b.dds");

  const auto dotted = manager.list_extension(".dds");
  CHECK(dotted == names);
}

void test_area_scene_summary_helpers() {
  dao::world::AreaScene scene;
  dao::world::RoomLayout room;
  room.entry = "room.rml";
  room.models.resize(2);
  scene.rooms.push_back(room);
  CHECK(scene.room_count() == 1);
  CHECK(scene.model_instances() == 2);
  CHECK(!scene.navigation_cells().has_value());

  dao::world::NavigationGrid grid;
  grid.columns = 4;
  grid.rows = 3;
  scene.navigation = grid;
  CHECK(scene.navigation_cells() == std::int64_t{12});
}

}  // namespace

int main() {
  try {
    test_resolve_environment();
    test_addin_of();
    test_resolution_precedence();
    test_addin_scope();
    test_language_and_disabled();
    test_tie_and_missing();
    test_list_extension();
    test_area_scene_summary_helpers();
    std::cout << "area scene tests passed\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "area scene tests failed: " << exception.what() << '\n';
    return 1;
  }
}
