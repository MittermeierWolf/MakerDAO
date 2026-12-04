#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/world/area_templates.hpp"

namespace {

using Bytes = std::vector<std::byte>;
namespace fs = std::filesystem;
using dao::content::ResourceCandidate;
using dao::world::AreaObject;
using dao::world::AreaObjects;
using dao::world::AreaTemplateError;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                  \
    }                                                                                           \
  } while (false)

void put_u32(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (index * 8)) & 0xFF);
  }
}

void append_u32(Bytes& data, std::uint32_t value) {
  const auto offset = data.size();
  data.resize(offset + 4);
  put_u32(data, offset, value);
}

void append_text(Bytes& data, std::string_view value) {
  for (const auto character : value) {
    data.push_back(static_cast<std::byte>(static_cast<unsigned char>(character)));
  }
}

void put_text(Bytes& data, std::size_t offset, std::size_t capacity, std::string_view value) {
  const auto length = std::min(capacity, value.size());
  for (std::size_t index = 0; index < length; ++index) {
    data[offset + index] = static_cast<std::byte>(static_cast<unsigned char>(value[index]));
  }
}

Bytes build_template(std::string_view file_type = "UTC") {
  constexpr std::size_t kHeaderSize = 56;
  constexpr std::size_t kStructOffset = kHeaderSize;
  constexpr std::size_t kFieldOffset = kStructOffset + 12;
  constexpr std::size_t kLabelOffset = kFieldOffset + 3 * 12;
  constexpr std::size_t kFieldDataOffset = kLabelOffset + 3 * 16;

  Bytes field_data;
  const auto resref_offset = static_cast<std::uint32_t>(field_data.size());
  field_data.push_back(std::byte{15});
  append_text(field_data, "sample_creature");
  const auto tag_offset = static_cast<std::uint32_t>(field_data.size());
  append_u32(field_data, 10);
  append_text(field_data, "sample_tag");
  const auto loc_name_offset = static_cast<std::uint32_t>(field_data.size());
  append_u32(field_data, 0);  // total size
  append_u32(field_data, 1234);
  append_u32(field_data, 0);  // inline string count

  const auto field_indices_offset = kFieldDataOffset + field_data.size();
  const auto list_indices_offset = field_indices_offset + 3 * 4;
  Bytes data(list_indices_offset, std::byte{0});
  put_text(data, 0, 4, std::string(file_type) + " ");
  put_text(data, 4, 4, "V3.2");
  put_u32(data, 8, kStructOffset);
  put_u32(data, 12, 1);
  put_u32(data, 16, kFieldOffset);
  put_u32(data, 20, 3);
  put_u32(data, 24, kLabelOffset);
  put_u32(data, 28, 3);
  put_u32(data, 32, kFieldDataOffset);
  put_u32(data, 36, static_cast<std::uint32_t>(field_data.size()));
  put_u32(data, 40, static_cast<std::uint32_t>(field_indices_offset));
  put_u32(data, 44, 3 * 4);
  put_u32(data, 48, static_cast<std::uint32_t>(list_indices_offset));
  put_u32(data, 52, 0);

  put_u32(data, kStructOffset, 0xFFFFFFFF);
  put_u32(data, kStructOffset + 4, 0);
  put_u32(data, kStructOffset + 8, 3);

  const std::uint32_t fields[] = {11, 0, resref_offset, 10, 1, tag_offset, 12, 2,
                                  loc_name_offset};
  for (std::size_t index = 0; index < 9; ++index) {
    put_u32(data, kFieldOffset + index * 4, fields[index]);
  }
  const std::string_view labels[] = {"TemplateResRef", "Tag", "LocName"};
  for (std::size_t index = 0; index < 3; ++index) {
    put_text(data, kLabelOffset + index * 16, 16, labels[index]);
  }
  for (std::uint32_t index = 0; index < 3; ++index) {
    put_u32(data, field_indices_offset + index * 4, index);
  }
  std::copy(field_data.begin(), field_data.end(), data.begin() + kFieldDataOffset);
  return data;
}

Bytes build_erf_v20(std::string_view resource_name, const Bytes& payload) {
  Bytes data;
  for (const char character : std::string_view("ERF V2.0")) {
    data.push_back(static_cast<std::byte>(static_cast<unsigned char>(character)));
    data.push_back(std::byte{0});
  }
  data.resize(0x20, std::byte{0});
  put_u32(data, 0x10, 1);
  const auto entry_offset = data.size();
  data.resize(entry_offset + 72, std::byte{0});
  for (std::size_t index = 0; index < resource_name.size() && index < 32; ++index) {
    data[entry_offset + index * 2] =
        static_cast<std::byte>(static_cast<unsigned char>(resource_name[index]));
  }
  put_u32(data, entry_offset + 64, static_cast<std::uint32_t>(data.size()));
  put_u32(data, entry_offset + 68, static_cast<std::uint32_t>(payload.size()));
  data.insert(data.end(), payload.begin(), payload.end());
  return data;
}

ResourceCandidate candidate(std::string name, std::string container, std::string version,
                            std::uint32_t stored_bytes) {
  ResourceCandidate value;
  value.name = std::move(name);
  value.container = std::move(container);
  value.version = std::move(version);
  value.stored_bytes = stored_bytes;
  value.layer = "packages";
  value.precedence = 100;
  return value;
}

void test_extracts_template_fields() {
  const auto bytes = build_template();
  const auto value = dao::world::read_area_template_bytes(bytes, {}, "sample.utc");
  CHECK(value.file_type == "UTC");
  CHECK(value.version == "V3.2");
  CHECK(value.struct_count == 1);
  CHECK(value.template_resref.value() == "sample_creature");
  CHECK(value.tag.value() == "sample_tag");
  CHECK(value.loc_name.has_value());
  CHECK(value.loc_name->string_ref == 1234);
  CHECK(value.loc_name->strings.empty());
  CHECK(!value.description.has_value());
  CHECK(!value.conversation.has_value());
}

void test_template_tree_digest_is_stable() {
  const auto value = dao::world::read_area_template_bytes(build_template(), {}, "sample.utc");
  CHECK(dao::world::template_digest(value) == 0xBFCAF05AA82C2FF0ULL);
}

void test_rejects_mismatched_resource_type() {
  bool rejected = false;
  try {
    static_cast<void>(dao::world::read_area_template_bytes(build_template(), {}, "sample.utp"));
  } catch (const AreaTemplateError& error) {
    rejected = std::string_view(error.what()).find("type mismatch") != std::string_view::npos;
  }
  CHECK(rejected);
}

void test_rejects_non_template_gff3() {
  bool rejected = false;
  try {
    static_cast<void>(dao::world::read_area_template_bytes(build_template("ARE")));
  } catch (const AreaTemplateError& error) {
    rejected = std::string_view(error.what()).find("unsupported area template type") !=
               std::string_view::npos;
  }
  CHECK(rejected);
}

void test_binds_area_objects_and_deduplicates_resources() {
  const auto root = fs::temp_directory_path() / "dao-area-template-bindings-tests";
  std::error_code error;
  fs::remove_all(root, error);
  fs::create_directories(root / "packages" / "core" / "data");
  const auto payload = build_template();
  const fs::path container = "packages/core/data/templates.erf";
  const auto container_bytes = build_erf_v20("sample_creature.utc", payload);
  {
    std::ofstream stream(root / container, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(container_bytes.data()),
                 static_cast<std::streamsize>(container_bytes.size()));
  }

  std::map<std::string, std::vector<ResourceCandidate>> index;
  index["sample_creature.utc"].push_back(candidate(
      "sample_creature.utc", container.generic_string(), "V2.0",
      static_cast<std::uint32_t>(payload.size())));
  index["protected.utc"].push_back(
      candidate("protected.utc", "Addins/test/data/a.erf", "V2.2", 40));
  dao::content::ResourceManager manager(root, index);

  AreaObjects area;
  AreaObject creature;
  creature.kind = "creature";
  creature.template_resref = "sample_creature";
  area.objects.push_back(creature);
  area.objects.push_back(creature);
  AreaObject protected_creature;
  protected_creature.kind = "creature";
  protected_creature.template_resref = "protected";
  area.objects.push_back(protected_creature);
  AreaObject trigger;
  trigger.kind = "trigger";
  area.objects.push_back(trigger);
  AreaObject waypoint;
  waypoint.kind = "waypoint";
  waypoint.template_resref = "waypoint_ref";
  area.objects.push_back(waypoint);

  const auto result = dao::world::resolve_area_object_templates(area, manager);
  CHECK(result.bindings.size() == 5);
  CHECK(result.templates.size() == 1);
  CHECK(result.bindings[0].status == "resolved");
  CHECK(result.bindings[0].template_index == 0);
  CHECK(result.bindings[1].status == "resolved");
  CHECK(result.bindings[1].template_index == 0);
  CHECK(result.bindings[2].status == "protected_v22");
  CHECK(result.bindings[3].status == "missing_resref");
  CHECK(result.bindings[4].status == "unsupported_kind");
  CHECK(result.counts.at("resolved") == 2);
  CHECK(result.counts.at("protected_v22") == 1);
  CHECK(result.templates[0].value.tag.value() == "sample_tag");

  fs::remove_all(root, error);
}

void test_resolves_template_references() {
  const auto root = fs::temp_directory_path() / "dao-area-template-reference-tests";
  std::error_code error;
  fs::remove_all(root, error);
  fs::create_directories(root);

  std::map<std::string, std::vector<ResourceCandidate>> index;
  index["sample_dialog.dlg"].push_back(
      candidate("sample_dialog.dlg", "packages/core/data/dialogs.erf", "V2.0", 1));
  index["creature_core.ncs"].push_back(
      candidate("creature_core.ncs", "packages/core/data/scripts.erf", "V2.0", 1));
  index["protected_script.ncs"].push_back(
      candidate("protected_script.ncs", "Addins/dlc/data/scripts.erf", "V2.2", 1));
  dao::content::ResourceManager manager(root, index);

  dao::world::AreaTemplate value;
  value.dialog_resref = "sample_dialog";
  value.event_script = "creature_core";
  value.conversation = "missing_dialog";

  const auto references = dao::world::resolve_template_references(manager, value);
  CHECK(references.size() == 3);
  const auto find_reference = [&references](std::string_view field)
      -> const dao::world::TemplateReferenceResolution& {
    const auto found = std::find_if(references.begin(), references.end(),
                                    [field](const auto& reference) {
                                      return reference.field == field;
                                    });
    CHECK(found != references.end());
    return *found;
  };

  const auto& dialog = find_reference("dialog_resref");
  CHECK(dialog.status == "resolved");
  CHECK(dialog.resource_name.value() == "sample_dialog.dlg");
  CHECK(dialog.extension == ".dlg");
  const auto& script = find_reference("event_script");
  CHECK(script.status == "resolved");
  CHECK(script.resource_name.value() == "creature_core.ncs");
  CHECK(script.extension == ".ncs");
  const auto& missing = find_reference("conversation");
  CHECK(missing.status == "not_found");
  CHECK(missing.resource_name.value() == "missing_dialog.dlg");

  dao::world::AreaTemplate protected_value;
  protected_value.event_script = "protected_script";
  const auto protected_references =
      dao::world::resolve_template_references(manager, protected_value);
  CHECK(protected_references.size() == 1);
  CHECK(protected_references[0].status == "protected_v22");

  fs::remove_all(root, error);
}

}  // namespace

int main() {
  try {
    test_extracts_template_fields();
    test_template_tree_digest_is_stable();
    test_rejects_mismatched_resource_type();
    test_rejects_non_template_gff3();
    test_binds_area_objects_and_deduplicates_resources();
    test_resolves_template_references();
    std::cout << "area template tests passed\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "area template tests failed: " << error.what() << '\n';
    return 1;
  }
}
