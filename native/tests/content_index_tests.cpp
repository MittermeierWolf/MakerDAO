#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/content/catalog.hpp"
#include "dao/content/resource_index.hpp"
#include "test_support.hpp"

namespace fs = std::filesystem;

namespace {

using Bytes = std::vector<std::byte>;

void put_u16(Bytes& data, std::size_t offset, std::uint16_t value) {
  data[offset] = static_cast<std::byte>(value & 0xFF);
  data[offset + 1] = static_cast<std::byte>((value >> 8) & 0xFF);
}

void put_u32(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void put_utf16le(Bytes& data, std::size_t offset, std::size_t max_bytes, std::string_view text) {
  for (std::size_t index = 0; index < text.size() && (index + 1) * 2 <= max_bytes; ++index) {
    put_u16(data, offset + index * 2,
            static_cast<std::uint16_t>(static_cast<unsigned char>(text[index])));
  }
}

/// Build a minimal ERF V2.0 container whose entry table is the whole file.
Bytes build_erf(const std::vector<std::string>& names) {
  constexpr std::uint32_t kStart = 0x20;
  constexpr std::uint32_t kEntrySize = 72;
  constexpr std::uint32_t kNameSize = 64;
  Bytes data(kStart + names.size() * kEntrySize, std::byte{0});
  put_utf16le(data, 0, 16, "ERF V2.0");
  put_u32(data, 0x10, static_cast<std::uint32_t>(names.size()));
  for (std::size_t index = 0; index < names.size(); ++index) {
    const auto start = kStart + static_cast<std::uint32_t>(index) * kEntrySize;
    put_utf16le(data, start, kNameSize, names[index]);
    put_u32(data, start + kNameSize, 0);
    put_u32(data, start + kNameSize + 4, 0);
  }
  return data;
}

void write_bytes(const fs::path& path, const Bytes& data) {
  fs::create_directories(path.parent_path());
  std::ofstream stream(path, std::ios::binary);
  stream.write(reinterpret_cast<const char*>(data.data()),
               static_cast<std::streamsize>(data.size()));
}

void write_text(const fs::path& path, std::string_view text) {
  fs::create_directories(path.parent_path());
  std::ofstream stream(path, std::ios::binary);
  stream.write(text.data(), static_cast<std::streamsize>(text.size()));
}

struct TempRoot {
  fs::path path;

  TempRoot() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    path = fs::temp_directory_path() / ("dao-index-test-" + std::to_string(stamp));
    fs::remove_all(path);
    fs::create_directories(path);
  }

  ~TempRoot() {
    std::error_code error;
    fs::remove_all(path, error);
  }
};

void test_catalog() {
  TempRoot root;
  write_text(root.path / "Addins" / "example" / "manifest.xml",
             R"(<?xml version="1.0"?>
<Manifest Type="AddIn"><AddInsList>
  <AddInItem UID="DAO_TEST" Name="DAO_TEST" ExtendedModuleUID="Single Player"
             Priority="100" Enabled="1" State="2" BioWare="1"
             RequiresAuthorization="1" Format="1">
    <Title DefaultText="Example content" />
    <Description DefaultText="Fallback description"><en-us><![CDATA[English description]]></en-us></Description>
    <Publisher DefaultText="Electronic Arts" />
    <ReleaseDate>03/11/2009</ReleaseDate>
    <Size>330</Size>
    <Version>1.0</Version>
    <GameVersion>1.03</GameVersion>
    <Image>example_module</Image>
  </AddInItem>
</AddInsList></Manifest>)");
  write_text(root.path / "Offers" / "dlc" / "manifest.xml",
             R"(<Manifest Type="Offer"><OfferList>
  <OfferItem UID="DLC" Name="DLC" ExtendedModuleUID="DAO_TEST" Priority="200"
             Presentation="4" />
</OfferList></Manifest>)");

  auto catalog = dao::content::load_catalog(root.path);
  CHECK(catalog.items.size() == 2);
  CHECK(catalog.items[0].kind == "addin");
  CHECK(catalog.items[0].uid == "DAO_TEST");
  CHECK(catalog.items[0].priority.has_value());
  CHECK(*catalog.items[0].priority == 100);
  CHECK(catalog.items[0].enabled.has_value());
  CHECK(*catalog.items[0].enabled);
  CHECK(catalog.items[0].state.has_value());
  CHECK(*catalog.items[0].state == 2);
  CHECK(catalog.items[0].bioware.has_value());
  CHECK(*catalog.items[0].bioware);
  CHECK(catalog.items[0].title.has_value());
  CHECK(*catalog.items[0].title == "Example content");
  CHECK(catalog.items[0].description.has_value());
  CHECK(*catalog.items[0].description == "English description");
  CHECK(catalog.items[0].publisher.has_value());
  CHECK(*catalog.items[0].publisher == "Electronic Arts");
  CHECK(catalog.items[0].release_date.has_value());
  CHECK(*catalog.items[0].release_date == "03/11/2009");
  CHECK(catalog.items[0].file_size.has_value());
  CHECK(*catalog.items[0].file_size == "330");
  CHECK(catalog.items[0].version.has_value());
  CHECK(*catalog.items[0].version == "1.0");
  CHECK(catalog.items[0].game_version.has_value());
  CHECK(*catalog.items[0].game_version == "1.03");
  CHECK(catalog.items[0].image.has_value());
  CHECK(*catalog.items[0].image == "example_module");
  CHECK(catalog.items[0].dependencies.size() == 1);
  CHECK(catalog.items[0].dependencies[0] == "Single Player");
  CHECK(catalog.items[1].kind == "offer");
  CHECK(catalog.items[1].presentation.has_value());
  CHECK(*catalog.items[1].presentation == 4);

  auto ordered = catalog.dependency_order();
  CHECK(ordered.size() == 2);
  CHECK(ordered[0]->uid == "DAO_TEST");
  CHECK(ordered[1]->uid == "DLC");
  CHECK(catalog.enabled_items().size() == 1);

  bool errors = false;
  for (const auto& diagnostic : catalog.diagnostics) {
    if (diagnostic.severity == "error") {
      errors = true;
    }
  }
  CHECK(!errors);
}

void test_language_and_layer() {
  CHECK(dao::content::detect_language("Addins/x/module/audio/vo/en-us/a.erf") ==
        std::optional<std::string>("en-us"));
  CHECK(dao::content::detect_language("packages/core/audio/vo/de-de/a.erf") ==
        std::optional<std::string>("de-de"));
  CHECK(dao::content::detect_language("packages/core/data/a.erf") == std::nullopt);
  CHECK(dao::content::detect_language("Addins/x/loc/fr-fr/a.rim") ==
        std::optional<std::string>("fr-fr"));

  CHECK((dao::content::layer_for("packages/core/data/a.erf") ==
         std::pair<std::string, int>("packages", 100)));
  CHECK((dao::content::layer_for("modules/single player/data/a.rim") ==
         std::pair<std::string, int>("modules", 200)));
  CHECK((dao::content::layer_for("modules/single player/patch/a.rim") ==
         std::pair<std::string, int>("modules_patch", 250)));
  CHECK((dao::content::layer_for("packages/core/patch/a.erf") ==
         std::pair<std::string, int>("packages_patch", 150)));
  CHECK((dao::content::layer_for("Addins/example/data/a.erf") ==
         std::pair<std::string, int>("addins", 300)));
  CHECK(
      (dao::content::layer_for("override/a.rim") == std::pair<std::string, int>("override", 400)));
  CHECK((dao::content::layer_for("loose/a.rim") == std::pair<std::string, int>("other", 0)));
}

void test_index() {
  TempRoot root;
  write_text(root.path / "Addins" / "example" / "manifest.xml",
             R"(<Manifest Type="AddIn"><AddInsList>
  <AddInItem UID="DAO_TEST" Name="DAO_TEST" ExtendedModuleUID="Single Player"
             Priority="100" Enabled="1" />
</AddInsList></Manifest>)");
  write_text(root.path / "Addins" / "disabled" / "manifest.xml",
             R"(<Manifest Type="AddIn"><AddInsList>
  <AddInItem UID="DAO_OFF" Name="DAO_OFF" Priority="500" Enabled="0" />
</AddInsList></Manifest>)");

  write_bytes(root.path / "Addins" / "example" / "data" / "one.erf", build_erf({"shared.gda"}));
  write_bytes(root.path / "Addins" / "disabled" / "data" / "two.erf", build_erf({"shared.gda"}));
  write_bytes(root.path / "packages" / "core" / "data" / "three.erf",
              build_erf({"shared.gda", "other.gda"}));
  write_bytes(root.path / "packages" / "core" / "audio" / "vo" / "de-de" / "voice.erf",
              build_erf({"voice.gda"}));

  const auto index = dao::content::build_index(root.path);

  const auto shared = index.find("shared.gda");
  CHECK(shared != index.end());
  CHECK(shared->second.size() == 3);
  CHECK(shared->second[0].layer == "addins");
  CHECK(shared->second[0].container == "Addins/disabled/data/two.erf");
  CHECK(shared->second[0].content_uid == std::optional<std::string>("DAO_OFF"));
  CHECK(shared->second[1].container == "Addins/example/data/one.erf");
  CHECK(shared->second[1].content_uid == std::optional<std::string>("DAO_TEST"));
  CHECK(shared->second[1].manifest_priority.has_value());
  CHECK(*shared->second[1].manifest_priority == 100);
  CHECK(shared->second[1].content_enabled.has_value());
  CHECK(*shared->second[1].content_enabled);
  CHECK(shared->second[1].extends_module == std::optional<std::string>("Single Player"));
  CHECK(shared->second[2].layer == "packages");
  CHECK(!shared->second[2].content_uid.has_value());
  CHECK(shared->second[2].version == std::optional<std::string>("V2.0"));

  const auto voice = index.find("voice.gda");
  CHECK(voice != index.end());
  CHECK(voice->second.size() == 1);
  CHECK(voice->second[0].language == std::optional<std::string>("de-de"));

  // Disabled content is dropped by default and restored on request.
  const auto resolved = dao::content::resolve_candidates(shared->second);
  CHECK(resolved.size() == 2);
  CHECK(resolved[0].container == "Addins/example/data/one.erf");
  CHECK(resolved[1].layer == "packages");
  CHECK(dao::content::resolve_candidates(shared->second, std::nullopt, true).size() == 3);

  // Language selection drops localized candidates from other languages.
  const std::vector<dao::content::ResourceCandidate> localized = {
      [] {
        dao::content::ResourceCandidate candidate;
        candidate.container = "neutral.erf";
        return candidate;
      }(),
      [] {
        dao::content::ResourceCandidate candidate;
        candidate.container = "english.erf";
        candidate.language = "en-us";
        return candidate;
      }(),
      [] {
        dao::content::ResourceCandidate candidate;
        candidate.container = "german.erf";
        candidate.language = "de-de";
        return candidate;
      }(),
  };
  const auto selected = dao::content::select_for_language(localized, "EN-US");
  CHECK(selected.size() == 2);
  CHECK(selected[0].container == "neutral.erf");
  CHECK(selected[1].container == "english.erf");

  // Manifest priority orders candidates within the same layer.
  dao::content::ResourceCandidate low;
  low.layer = "addins";
  low.precedence = 300;
  low.manifest_priority = 100;
  low.container = "Addins/low/a.erf";
  dao::content::ResourceCandidate high;
  high.layer = "addins";
  high.precedence = 300;
  high.manifest_priority = 595;
  high.container = "Addins/high/a.erf";
  const auto by_priority = dao::content::resolve_candidates({low, high});
  CHECK(by_priority[0].container == "Addins/high/a.erf");
  CHECK(by_priority[1].container == "Addins/low/a.erf");
}

}  // namespace

int main() {
  return dao::test::run("content_index", [] {
    test_catalog();
    test_language_and_layer();
    test_index();
  });
}
