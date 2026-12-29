#include "dao/world/appearance.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "dao/gff4/gff4.hpp"

namespace dao::world {
namespace {

constexpr std::uint32_t kRowListField = 10003;
constexpr std::uint32_t kRowIdField = 10005;
constexpr std::uint32_t kRowNameField = 10006;
constexpr std::uint32_t kRowModelField = 10010;
constexpr std::uint32_t kRowHeadField = 10050;
constexpr std::uint32_t kRowAnimWalkSpeedField = 10030;
constexpr std::uint32_t kRowAnimRunSpeedField = 10031;
constexpr std::uint32_t kRowAnimCombatStrafeSpeedField = 10032;
constexpr std::uint32_t kRowAnimCombatSpeedField = 10033;
constexpr std::uint32_t kRowGameWalkSpeedField = 10034;
constexpr std::uint32_t kRowGameRunSpeedField = 10035;
constexpr std::uint32_t kRowGameCombatStrafeSpeedField = 10036;
constexpr std::uint32_t kRowGameCombatSpeedField = 10037;
constexpr std::uint32_t kRowHeightMaleField = 10038;
constexpr std::uint32_t kRowHeightFemaleField = 10039;
constexpr std::uint32_t kRowRadiusField = 10066;

[[nodiscard]] std::string clean(std::string text) {
  while (!text.empty() && (text.back() == '\0' || text.back() == '\r')) {
    text.pop_back();
  }
  return text;
}

[[nodiscard]] std::string text_field(const gff4::Struct4& row, std::uint32_t label) {
  const auto* field = row.get(label);
  if (field == nullptr) {
    return {};
  }
  if (field->value.kind == gff4::ValueKind::text) {
    return clean(field->value.text);
  }
  return {};
}

[[nodiscard]] std::optional<std::uint32_t> int_field(const gff4::Struct4& row,
                                                     std::uint32_t label) {
  const auto* field = row.get(label);
  if (field == nullptr) {
    return std::nullopt;
  }
  if (field->value.kind == gff4::ValueKind::integer) {
    return static_cast<std::uint32_t>(field->value.integer);
  }
  return std::nullopt;
}

[[nodiscard]] double number_field(const gff4::Struct4& row, std::uint32_t label) {
  const auto* field = row.get(label);
  if (field == nullptr) {
    return 0.0;
  }
  if (field->value.kind == gff4::ValueKind::number) {
    return field->value.number;
  }
  if (field->value.kind == gff4::ValueKind::integer) {
    return static_cast<double>(field->value.integer);
  }
  return 0.0;
}

}  // namespace

std::vector<std::string> Appearance::mesh_names() const {
  std::vector<std::string> names;
  names.reserve(4);
  for (int index = 0; index < 4; ++index) {
    names.push_back(model + "_" + std::to_string(index) + ".mmh");
  }
  return names;
}

AppearanceTable::AppearanceTable(std::vector<Appearance> rows)
    : rows_(std::move(rows)) {
  std::sort(rows_.begin(), rows_.end(),
            [](const Appearance& left, const Appearance& right) {
              return left.type_id < right.type_id;
            });
}

AppearanceTable AppearanceTable::parse(std::span<const std::byte> data,
                                       std::string_view source) {
  gff4::GFF4File document;
  try {
    document = gff4::parse_gff4(data, std::string(source));
  } catch (const std::exception& error) {
    throw AppearanceError(std::string("apr_base.gda: ") + error.what());
  }
  if (!document.top_level) {
    throw AppearanceError("apr_base.gda has no top-level struct");
  }
  const auto* rows = document.top_level->get(kRowListField);
  if (rows == nullptr || rows->value.kind != gff4::ValueKind::list) {
    throw AppearanceError("apr_base.gda has no row list");
  }

  std::vector<Appearance> parsed;
  for (const auto& entry : rows->value.list) {
    if (entry.kind != gff4::ValueKind::struct_value || !entry.structure) {
      continue;
    }
    const auto id = int_field(*entry.structure, kRowIdField);
    if (!id) {
      continue;
    }
    parsed.push_back(Appearance{
        *id,
        text_field(*entry.structure, kRowNameField),
        text_field(*entry.structure, kRowModelField),
        text_field(*entry.structure, kRowHeadField),
        number_field(*entry.structure, kRowAnimWalkSpeedField),
        number_field(*entry.structure, kRowAnimRunSpeedField),
        number_field(*entry.structure, kRowAnimCombatStrafeSpeedField),
        number_field(*entry.structure, kRowAnimCombatSpeedField),
        number_field(*entry.structure, kRowGameWalkSpeedField),
        number_field(*entry.structure, kRowGameRunSpeedField),
        number_field(*entry.structure, kRowGameCombatStrafeSpeedField),
        number_field(*entry.structure, kRowGameCombatSpeedField),
        number_field(*entry.structure, kRowHeightMaleField),
        number_field(*entry.structure, kRowHeightFemaleField),
        number_field(*entry.structure, kRowRadiusField),
        text_field(*entry.structure, 10019),
        text_field(*entry.structure, 10020),
        text_field(*entry.structure, 10021), text_field(*entry.structure, 10022),
        text_field(*entry.structure, 10023), text_field(*entry.structure, 10024)});
  }
  return AppearanceTable(std::move(parsed));
}

const Appearance* AppearanceTable::lookup(std::uint32_t type_id) const noexcept {
  const auto found = std::lower_bound(rows_.begin(), rows_.end(), type_id,
                                      [](const Appearance& row, std::uint32_t key) {
                                        return row.type_id < key;
                                      });
  if (found == rows_.end() || found->type_id != type_id) {
    return nullptr;
  }
  return &*found;
}

}  // namespace dao::world
