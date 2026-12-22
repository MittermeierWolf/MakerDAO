#include "dao/world/body_parts.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

#include "dao/gff4/gff4.hpp"

namespace dao::world {
namespace {

constexpr std::uint32_t kRowListField = 10003;
constexpr std::uint32_t kRowIdField = 10005;
constexpr std::uint32_t kRowLabelField = 10006;
constexpr std::uint32_t kRowSlotField = 10007;
constexpr std::uint32_t kRowCodeField = 10008;
constexpr std::uint32_t kRowSuffixField = 10009;

constexpr const char* kQualityOrder[] = {"light", "medium", "heavy", "massive", "mage"};

/// A worn piece hides the nude parts of the slots it covers.
[[nodiscard]] std::vector<std::string> coverage_of(std::string_view slot) {
  if (slot == "rob") {
    return {"arm", "glv", "boo"};
  }
  if (slot == "arm") {
    return {"arm"};
  }
  if (slot == "cth") {
    return {"arm", "glv"};
  }
  return {};
}
constexpr int kMeshVariants[] = {0, 2, 3};

[[nodiscard]] std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
    return static_cast<char>(std::tolower(character));
  });
  return value;
}

[[nodiscard]] std::string clean(std::string text) {
  while (!text.empty() && (text.back() == '\0' || text.back() == '\r')) {
    text.pop_back();
  }
  return text;
}

[[nodiscard]] std::string text_field(const gff4::Struct4& row, std::uint32_t label) {
  const auto* field = row.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::text) {
    return {};
  }
  return clean(field->value.text);
}

[[nodiscard]] std::string slot_family(std::string_view slot) {
  if (slot == "bot") {
    return "boots";
  }
  if (slot == "glv") {
    return "gloves";
  }
  if (slot == "chs" || slot == "cht") {
    return "armor";
  }
  if (slot == "hlm" || slot == "hel") {
    return "helmet";
  }
  return {};
}

[[nodiscard]] std::string quality_word(std::string_view quality) {
  if (quality == "lgt") {
    return "light";
  }
  if (quality == "med") {
    return "medium";
  }
  if (quality == "hvy") {
    return "heavy";
  }
  if (quality == "mas") {
    return "massive";
  }
  return {};
}

[[nodiscard]] std::vector<std::string> split(std::string_view text, char separator) {
  std::vector<std::string> parts;
  std::string current;
  for (const char character : text) {
    if (character == separator) {
      parts.push_back(current);
      current.clear();
    } else {
      current += character;
    }
  }
  parts.push_back(current);
  return parts;
}

[[nodiscard]] std::vector<std::string> resolve_meshes(
    const Variation& variation, std::string_view gender,
    const content::ResourceManager& manager) {
  std::vector<std::string> meshes;
  for (const auto& name : variation.mesh_names(gender)) {
    const auto resolution = manager.resolve_variant(name, std::nullopt, "low");
    if (resolution.winner) {
      meshes.push_back(resolution.winner->name);
    }
  }
  return meshes;
}

[[nodiscard]] std::optional<Part> resolve_part(const std::string& item, int variation_id,
                                               std::string_view gender,
                                               const content::ResourceManager& manager,
                                               VariationTables& tables) {
  for (const auto& table_name : table_candidates(item)) {
    const VariationRow* table = nullptr;
    try {
      table = &tables.table(table_name);
    } catch (const BodyPartsError&) {
      continue;
    }
    const auto found = table->find(variation_id);
    if (found == table->end() || found->second.slot.empty()) {
      continue;
    }
    auto meshes = resolve_meshes(found->second, gender, manager);
    if (meshes.empty()) {
      continue;
    }
    return Part{item, table_name, found->second, std::move(meshes)};
  }
  return std::nullopt;
}

}  // namespace

std::string Variation::mesh_base(std::string_view gender) const {
  return std::string(gender) + "_" + slot + "_" + code + suffix;
}

std::vector<std::string> Variation::mesh_names(std::string_view gender) const {
  std::vector<std::string> names;
  const auto base = mesh_base(gender);
  for (const int variant : kMeshVariants) {
    names.push_back(base + "_" + std::to_string(variant) + ".mmh");
  }
  return names;
}

VariationTables::VariationTables(const content::ResourceManager& manager)
    : manager_(manager) {}

const VariationRow& VariationTables::table(std::string_view name) {
  const std::string key(name);
  const auto cached = tables_.find(key);
  if (cached != tables_.end()) {
    return cached->second;
  }

  const auto resolution = manager_.resolve(name);
  if (!resolution.winner) {
    throw BodyPartsError("variation table \"" + key + "\" was not found");
  }

  gff4::GFF4File document;
  try {
    document = gff4::parse_gff4(manager_.read_resolution(resolution), key);
  } catch (const std::exception& error) {
    throw BodyPartsError(error.what());
  }
  if (!document.top_level) {
    throw BodyPartsError("variation table has no top level");
  }
  const auto* rows = document.top_level->get(kRowListField);
  if (rows == nullptr || rows->value.kind != gff4::ValueKind::list) {
    throw BodyPartsError("variation table has no row list");
  }

  VariationRow parsed;
  for (const auto& entry : rows->value.list) {
    if (entry.kind != gff4::ValueKind::struct_value || !entry.structure) {
      continue;
    }
    const auto* id_field = entry.structure->get(kRowIdField);
    if (id_field == nullptr || id_field->value.kind != gff4::ValueKind::integer) {
      continue;
    }
    const auto variation_id = static_cast<int>(id_field->value.integer);
    parsed[variation_id] = Variation{variation_id,
                                     text_field(*entry.structure, kRowLabelField),
                                     text_field(*entry.structure, kRowSlotField),
                                     text_field(*entry.structure, kRowCodeField),
                                     text_field(*entry.structure, kRowSuffixField)};
  }
  return tables_.emplace(key, std::move(parsed)).first->second;
}

std::vector<std::string> table_candidates(std::string_view item_tag) {
  const auto parts = split(lower_ascii(std::string(item_tag)), '_');
  if (parts.size() < 4) {
    return {};
  }
  const std::string& kind = parts[2];
  if (kind == "cth") {
    return {"clothing_variation.gda"};
  }
  if (kind != "arm") {
    return {};
  }
  const auto family = slot_family(parts[3]);
  if (family.empty()) {
    return {};
  }
  std::vector<std::string> ordered;
  if (parts.size() > 4) {
    const auto quality = quality_word(parts[4]);
    if (!quality.empty()) {
      ordered.push_back(family + "_" + quality + "_variation.gda");
    }
  }
  for (const auto* word : kQualityOrder) {
    auto candidate = family + "_" + word + "_variation.gda";
    if (std::find(ordered.begin(), ordered.end(), candidate) == ordered.end()) {
      ordered.push_back(std::move(candidate));
    }
  }
  return ordered;
}

std::optional<Variation> decapitation_head(const Appearance& appearance) {
  std::string head = appearance.head;
  if (head.size() >= 4 && lower_ascii(head.substr(0, 4)) == "hed_") {
    head = head.substr(4);
  }
  if (head.size() < 4) {
    return std::nullopt;
  }
  Variation variation;
  variation.variation_id = 0;
  variation.label = "Head";
  variation.slot = "hed";
  variation.code = lower_ascii(head.substr(0, head.size() - 1));
  variation.suffix = lower_ascii(head.substr(head.size() - 1));
  return variation;
}

std::optional<std::pair<int, int>> item_variation(const gff3::GFF3File& document) {
  if (!document.root) {
    return std::nullopt;
  }
  const auto* base = document.root->find("BaseItem");
  const auto* variation = document.root->find("ModelVariation");
  if (base == nullptr || variation == nullptr) {
    return std::nullopt;
  }
  const auto* base_value = std::get_if<std::int64_t>(&base->value.storage);
  const auto* variation_value = std::get_if<std::int64_t>(&variation->value.storage);
  if (base_value == nullptr || variation_value == nullptr) {
    return std::nullopt;
  }
  return std::make_pair(static_cast<int>(*base_value), static_cast<int>(*variation_value));
}

std::vector<Part> assemble_equipment(const gff3::GFF3File& document, std::string_view gender,
                                     const content::ResourceManager& manager,
                                     VariationTables& tables) {
  std::vector<Part> parts;
  if (!document.root) {
    return parts;
  }
  const auto* equipment = document.root->find("Equip_ItemList");
  if (equipment == nullptr) {
    return parts;
  }
  const auto* slots = std::get_if<std::vector<gff3::StructPtr>>(&equipment->value.storage);
  if (slots == nullptr) {
    return parts;
  }
  for (const auto& slot : *slots) {
    if (!slot) {
      continue;
    }
    const auto* template_field = slot->find("TemplateResRef");
    if (template_field == nullptr) {
      continue;
    }
    const auto* text = std::get_if<std::string>(&template_field->value.storage);
    if (text == nullptr) {
      continue;
    }
    const std::string item = clean(*text);
    if (item.empty()) {
      continue;
    }
    const auto resolution = manager.resolve_variant(item + ".uti");
    if (!resolution.winner) {
      continue;
    }
    gff3::GFF3File item_document;
    try {
      item_document = gff3::parse_gff3(manager.read_resolution(resolution),
                                       resolution.winner->name);
    } catch (const std::exception&) {
      continue;
    }
    const auto parsed = item_variation(item_document);
    if (!parsed) {
      continue;
    }
    if (auto part = resolve_part(item, parsed->second, gender, manager, tables)) {
      parts.push_back(std::move(*part));
    }
  }
  return parts;
}

std::vector<Part> assemble_body(const gff3::GFF3File& document, const Appearance& appearance,
                                std::string_view gender,
                                const content::ResourceManager& manager,
                                VariationTables& tables) {
  // Race and gender both live in the mesh prefix: ``hf`` is a human woman, ``ef`` an
  // elf woman. The ``.utc`` gender field only carries male/female, so using it alone
  // gave elves human clothing — the human collar tops at z 1.567 while the elf head
  // ends at 1.612, which is what made heads look like they had no neck.
  const auto race_letter = [&appearance]() -> char {
    const auto name = lower_ascii(appearance.name);
    if (name.rfind("elf", 0) == 0) {
      return 'e';
    }
    if (name.rfind("dwarf", 0) == 0) {
      return 'd';
    }
    if (name.rfind("qunari", 0) == 0) {
      return 'q';
    }
    return 'h';
  };
  const std::string prefix{race_letter(), lower_ascii(std::string(gender)).back()};
  auto parts = assemble_equipment(document, prefix, manager, tables);
  std::vector<std::string> covered;
  for (const auto& part : parts) {
    if (!part.meshes.empty()) {
      covered.push_back(part.variation.slot);
    }
  }

  // apr_base ``Head`` is ``HED_DCPa`` for living humanoids (the decapitation
  // stump) and a pre-baked creature head such as ``HED_DHLa`` for hurlocks.
  // Prefer the pre-baked ``cn_hed_<code>_0`` mesh when it resolves.
  {
    std::string head_ref = appearance.head;
    const auto nul = head_ref.find('\0');
    if (nul != std::string::npos) {
      head_ref.resize(nul);
    }
    if (head_ref.size() > 4 && lower_ascii(head_ref.substr(0, 4)) == "hed_" &&
        lower_ascii(head_ref.substr(4, 3)) != "dcp") {
      const std::string prebaked =
          "cn_hed_" + lower_ascii(head_ref.substr(4)) + "_0.mmh";
      if (manager.resolve(prebaked).winner.has_value()) {
        Variation variation;
        variation.label = "Head";
        variation.slot = "hed";
        parts.push_back(Part{"head:prebaked", "head", variation, {prebaked}});
        return parts;  // pre-baked head includes face, eyes and lashes
      }
    }
  }

  // apr_base 10050 (``*_hed_dcp_*``) is the decapitation stump, not a living
  // head: skip it. The living head is face + eyes + lashes, which every ``.mop``
  // preset references with a fixed name; only the hair varies per character.
  {
    const std::pair<std::string_view, std::string_view> wanted[] = {
        {"_uhm_basa_0.mmh", "head:face"},
        {"_uem_basa_0.mmh", "head:eyes"},
        {"_ulm_basa_0.mmh", "head:lashes"},
    };
    for (const auto& [suffix, item] : wanted) {
      const std::string mesh_name = prefix + std::string(suffix);
      if (!manager.resolve(mesh_name).winner.has_value()) {
        continue;
      }
      Variation variation;
      variation.label = std::string(item);
      variation.slot = "hed";
      parts.push_back(Part{std::string(item), "head", variation, {mesh_name}});
    }
  }

  try {
    const auto& naked = tables.table("naked_variation.gda");
    for (const auto& [id, variation] : naked) {
      static_cast<void>(id);
      if (std::find(covered.begin(), covered.end(), variation.slot) != covered.end()) {
        continue;
      }
      bool hidden_by_clothing = false;
      for (const auto& worn : covered) {
        const auto hides = coverage_of(worn);
        if (std::find(hides.begin(), hides.end(), variation.slot) != hides.end()) {
          hidden_by_clothing = true;
          break;
        }
      }
      if (hidden_by_clothing) {
        continue;
      }
      auto meshes = resolve_meshes(variation, prefix, manager);
      if (meshes.empty()) {
        continue;
      }
      parts.push_back(Part{"naked:" + variation.slot, "naked_variation.gda", variation,
                           std::move(meshes)});
    }
  } catch (const BodyPartsError&) {
    // No nude table: equipment and head still stand.
  }

  return parts;
}

std::string_view gender_code(const gff3::Struct3& root) {
  const auto* data = root.find("Appearance Data");
  if (data == nullptr) {
    return "hm";
  }
  const auto* structure = std::get_if<gff3::StructPtr>(&data->value.storage);
  if (structure == nullptr || !*structure) {
    return "hm";
  }
  const auto* gender = (*structure)->find("Gender");
  if (gender == nullptr) {
    return "hm";
  }
  const auto* value = std::get_if<std::int64_t>(&gender->value.storage);
  if (value == nullptr) {
    return "hm";
  }
  return *value == 2 ? "hf" : "hm";
}

}  // namespace dao::world
