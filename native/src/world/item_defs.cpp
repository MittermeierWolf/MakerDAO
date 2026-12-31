#include "dao/world/item_defs.hpp"

#include <algorithm>
#include <cstddef>

#include "dao/gff4/gff4.hpp"

namespace dao::world {
namespace {

constexpr std::uint32_t kRowListField = 10003;
constexpr std::uint32_t kRowIdField = 10005;
constexpr std::uint32_t kRowNameField = 10006;
constexpr std::uint32_t kRowNameStrRefField = 10007;
constexpr std::uint32_t kReqProp1Field = 10049;
constexpr std::uint32_t kReqProp1ValueField = 10050;
constexpr std::uint32_t kReqProp2Field = 10051;
constexpr std::uint32_t kReqProp2ValueField = 10052;
constexpr std::uint32_t kIsHeavyField = 10057;
constexpr std::uint32_t kShowMaterialField = 10058;
constexpr std::uint32_t kEquippableSlotsField = 10011;
constexpr std::uint32_t kMainSheathedField = 10012;
constexpr std::uint32_t kOffSheathedField = 10013;
constexpr std::uint32_t kMainDrawnField = 10014;
constexpr std::uint32_t kOffDrawnField = 10015;
constexpr std::uint32_t kAttachOffsetField = 10017;
constexpr std::uint32_t kAnimTreeField = 10026;
constexpr std::uint32_t kAnimOverlayField = 10027;
constexpr std::uint32_t kCategoryField = 10034;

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

[[nodiscard]] std::optional<int> int_field(const gff4::Struct4& row, std::uint32_t label) {
  const auto* field = row.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::integer) {
    return std::nullopt;
  }
  return static_cast<int>(field->value.integer);
}

[[nodiscard]] std::optional<double> number_field(const gff4::Struct4& row,
                                            std::uint32_t label) {
  const auto* field = row.get(label);
  if (field == nullptr) {
    return std::nullopt;
  }
  if (field->value.kind == gff4::ValueKind::number) {
    return field->value.number;
  }
  if (field->value.kind == gff4::ValueKind::integer) {
    return static_cast<double>(field->value.integer);
  }
  return std::nullopt;
}

[[nodiscard]] float float_field(const gff4::Struct4& row, std::uint32_t label) {
  const auto* field = row.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::number) {
    return 0.0F;
  }
  return static_cast<float>(field->value.number);
}

}  // namespace

ItemDefs::ItemDefs(std::vector<ItemDefRow> rows) : rows_(std::move(rows)) {
  std::sort(rows_.begin(), rows_.end(),
            [](const ItemDefRow& left, const ItemDefRow& right) {
              return left.base_item < right.base_item;
            });
}

ItemDefs ItemDefs::parse(std::span<const std::byte> data, std::string_view source) {
  gff4::GFF4File document;
  try {
    document = gff4::parse_gff4(data, std::string(source));
  } catch (const std::exception& error) {
    throw ItemDefsError(std::string("bitm_base.gda: ") + error.what());
  }
  if (!document.top_level) {
    throw ItemDefsError("bitm_base.gda has no top-level struct");
  }
  const auto* rows = document.top_level->get(kRowListField);
  if (rows == nullptr || rows->value.kind != gff4::ValueKind::list) {
    throw ItemDefsError("bitm_base.gda has no row list");
  }
  std::vector<ItemDefRow> parsed;
  for (const auto& entry : rows->value.list) {
    if (entry.kind != gff4::ValueKind::struct_value || !entry.structure) {
      continue;
    }
    const auto base_item = int_field(*entry.structure, kRowIdField);
    if (!base_item) {
      continue;
    }
    parsed.push_back(ItemDefRow{
        .base_item = *base_item,
        .name = text_field(*entry.structure, kRowNameField),
        .name_strref = int_field(*entry.structure, kRowNameStrRefField).value_or(0),
        .req_prop1 = int_field(*entry.structure, kReqProp1Field).value_or(0),
        .req_prop1_value = number_field(*entry.structure, kReqProp1ValueField).value_or(0.0),
        .req_prop2 = int_field(*entry.structure, kReqProp2Field).value_or(0),
        .req_prop2_value = number_field(*entry.structure, kReqProp2ValueField).value_or(0.0),
        .is_heavy = int_field(*entry.structure, kIsHeavyField).value_or(0) != 0,
        .show_material = int_field(*entry.structure, kShowMaterialField).value_or(0) != 0,
        .equippable_slots = int_field(*entry.structure, kEquippableSlotsField).value_or(0),
        .main_sheathed = int_field(*entry.structure, kMainSheathedField).value_or(0),
        .off_sheathed = int_field(*entry.structure, kOffSheathedField).value_or(0),
        .main_drawn = int_field(*entry.structure, kMainDrawnField).value_or(0),
        .off_drawn = int_field(*entry.structure, kOffDrawnField).value_or(0),
        .attach_offset = float_field(*entry.structure, kAttachOffsetField),
        .anim_tree = text_field(*entry.structure, kAnimTreeField),
        .anim_overlay = text_field(*entry.structure, kAnimOverlayField),
        .category = text_field(*entry.structure, kCategoryField)});
  }
  return ItemDefs(std::move(parsed));
}

const ItemDefRow* ItemDefs::lookup(int base_item) const noexcept {
  const auto found = std::lower_bound(
      rows_.begin(), rows_.end(), base_item, [](const ItemDefRow& row, int key) {
        return row.base_item < key;
      });
  if (found == rows_.end() || found->base_item != base_item) {
    return nullptr;
  }
  return &*found;
}

bool load_item_defs(const content::ResourceManager& manager, ItemDefs& out) {
  const auto resolution = manager.resolve("bitm_base.gda");
  if (resolution.missing()) {
    return false;
  }
  try {
    out = ItemDefs::parse(manager.read_resolution(resolution), resolution.winner->name);
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

}  // namespace dao::world
