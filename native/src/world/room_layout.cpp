#include "dao/world/room_layout.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/content/container.hpp"
#include "dao/gff4/gff4.hpp"

namespace dao::world {
namespace {

constexpr std::uint32_t kRoomPosition = 4;
constexpr std::uint32_t kRoomOrientation = 5;
/// ``EnvRoomDynShadowDirection`` (xyz vector).
constexpr std::uint32_t kRoomDynShadowDirection = 3054;
/// ``EnvRoomDynShadowEnabled`` (byte).
constexpr std::uint32_t kRoomDynShadowEnabled = 3055;
/// ``DynamicShadowVectorGame`` (xyzw: xyz focus point, w == 1 selects
/// "direction from the player towards the focus point").
constexpr std::uint32_t kRoomDynamicShadowVector = 3107;
constexpr std::uint32_t kRoomModelList = 3050;
constexpr std::uint32_t kRoomFogColor = 3165;
constexpr std::uint32_t kRoomFogMaxDistance = 3166;
constexpr std::uint32_t kRoomFogMaxIntensity = 3167;
constexpr std::uint32_t kRoomFogEnabled = 3168;
constexpr std::uint32_t kRoomFogMinDistance = 3169;
constexpr std::uint32_t kRoomScatterPrototype = 3373;
constexpr std::uint32_t kRoomScatterMsiData = 3374;

constexpr std::uint32_t kModelPosition = 4;
constexpr std::uint32_t kModelOrientation = 5;
constexpr std::uint32_t kModelScale = 3059;
constexpr std::uint32_t kModelId = 3061;
constexpr std::uint32_t kModelName = 3062;
constexpr std::uint32_t kModelFile = 3063;
constexpr std::uint32_t kModelInstanceId = 3320;
constexpr std::uint32_t kModelBoundsCenter = 3321;
constexpr std::uint32_t kModelBoundsRadius = 3322;
constexpr std::uint32_t kModelLightmapAtlasList = 3326;
constexpr std::uint32_t kLightmapSuffix = 3235;
constexpr std::uint32_t kLightmapAtlas = 3323;
constexpr std::uint32_t kLightmapRect = 3324;
constexpr std::uint32_t kModelDefaultAnimation = 3504;
constexpr std::uint32_t kModelBlendTree = 3505;

[[nodiscard]] gff4::LabelSet room_metadata_labels() {
  return {kRoomPosition,       kRoomOrientation,      kRoomModelList,
          kRoomFogColor,       kRoomFogMaxDistance,   kRoomFogMaxIntensity,
          kRoomFogEnabled,     kRoomFogMinDistance,   kRoomScatterPrototype,
          kRoomScatterMsiData, kRoomDynShadowEnabled, kRoomDynShadowDirection,
          kRoomDynamicShadowVector};
}

[[nodiscard]] bool has_extension(std::string_view name, std::string_view extension) {
  if (name.size() < extension.size()) {
    return false;
  }
  const auto suffix = name.substr(name.size() - extension.size());
  return std::equal(suffix.begin(), suffix.end(), extension.begin(), extension.end(),
                    [](char left, char right) {
                      return std::tolower(static_cast<unsigned char>(left)) ==
                             std::tolower(static_cast<unsigned char>(right));
                    });
}

[[nodiscard]] const gff4::Value4* field_value(const gff4::Struct4& structure,
                                              std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr || field->value.kind == gff4::ValueKind::none) {
    return nullptr;
  }
  return &field->value;
}

[[nodiscard]] std::string text_of(const gff4::Value4* value) {
  if (value == nullptr || value->kind != gff4::ValueKind::text) {
    return {};
  }
  std::string result = value->text;
  while (!result.empty() && result.back() == '\0') {
    result.pop_back();
  }
  return result;
}

template <std::size_t Count>
[[nodiscard]] std::optional<std::array<double, Count>> fixed_of(const gff4::Value4* value) {
  if (value == nullptr || value->kind != gff4::ValueKind::numbers ||
      value->numbers.size() < Count) {
    return std::nullopt;
  }
  std::array<double, Count> result{};
  std::copy_n(value->numbers.begin(), Count, result.begin());
  return result;
}

[[nodiscard]] std::optional<std::int64_t> integer_of(const gff4::Value4* value) {
  if (value == nullptr) {
    return std::nullopt;
  }
  if (value->kind == gff4::ValueKind::integer) {
    return value->integer;
  }
  if (value->kind == gff4::ValueKind::number) {
    return static_cast<std::int64_t>(value->number);
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<double> number_of(const gff4::Value4* value) {
  if (value == nullptr) {
    return std::nullopt;
  }
  if (value->kind == gff4::ValueKind::number) {
    return value->number;
  }
  if (value->kind == gff4::ValueKind::integer) {
    return static_cast<double>(value->integer);
  }
  return std::nullopt;
}

[[nodiscard]] RoomModel read_model(const gff4::Struct4& structure) {
  RoomModel model;
  model.model_id = integer_of(field_value(structure, kModelId));
  model.name = text_of(field_value(structure, kModelName));
  model.file = text_of(field_value(structure, kModelFile));
  model.scale = number_of(field_value(structure, kModelScale));
  model.position = fixed_of<3>(field_value(structure, kModelPosition));
  model.orientation = fixed_of<4>(field_value(structure, kModelOrientation));
  model.bounds_center = fixed_of<3>(field_value(structure, kModelBoundsCenter));
  model.bounds_radius = number_of(field_value(structure, kModelBoundsRadius));
  model.instance_id = text_of(field_value(structure, kModelInstanceId));
  model.default_animation = text_of(field_value(structure, kModelDefaultAnimation));
  model.blend_tree = text_of(field_value(structure, kModelBlendTree));
  if (const auto* flag = field_value(structure, 3109); flag != nullptr) {
    if (flag->kind == gff4::ValueKind::integer) {
      model.flag = flag->integer;
    } else if (flag->kind == gff4::ValueKind::number) {
      model.flag = static_cast<std::int64_t>(flag->number);
    }
  }
  if (const auto* atlases = field_value(structure, kModelLightmapAtlasList);
      atlases != nullptr && atlases->kind == gff4::ValueKind::list) {
    for (const auto& item : atlases->list) {
      if (item.kind != gff4::ValueKind::struct_value || !item.structure) {
        continue;
      }
      RoomLightmapAtlas entry;
      entry.suffix = text_of(field_value(*item.structure, kLightmapSuffix));
      entry.atlas = text_of(field_value(*item.structure, kLightmapAtlas));
      if (const auto rect = fixed_of<4>(field_value(*item.structure, kLightmapRect))) {
        entry.rectangle = {static_cast<float>((*rect)[0]), static_cast<float>((*rect)[1]),
                           static_cast<float>((*rect)[2]), static_cast<float>((*rect)[3])};
      }
      if (!entry.suffix.empty() || !entry.atlas.empty()) {
        model.lightmaps.push_back(std::move(entry));
      }
    }
  }
  return model;
}

[[nodiscard]] FogInfo read_fog(const gff4::Struct4& structure) {
  FogInfo fog;
  if (const auto enabled = integer_of(field_value(structure, kRoomFogEnabled))) {
    fog.enabled = *enabled != 0;
  }
  fog.color = fixed_of<3>(field_value(structure, kRoomFogColor));
  fog.min_distance = number_of(field_value(structure, kRoomFogMinDistance));
  fog.max_distance = number_of(field_value(structure, kRoomFogMaxDistance));
  fog.max_intensity = number_of(field_value(structure, kRoomFogMaxIntensity));
  return fog;
}

}  // namespace

std::vector<std::string> list_room_layouts(const std::filesystem::path& container) {
  const auto parsed = content::read_container(container);
  if (!parsed.supported) {
    throw RoomLayoutError("unsupported container table: " + container.string());
  }
  std::vector<std::string> names;
  for (const auto& entry : parsed.entries) {
    if (has_extension(entry.name, ".rml")) {
      names.push_back(entry.name);
    }
  }
  return names;
}

RoomLayout parse_room_layout(std::span<const std::byte> data, std::string entry) {
  gff4::GFF4File document;
  const auto include = room_metadata_labels();
  try {
    document = gff4::parse_gff4_selected(data, &include, {}, entry);
  } catch (const gff4::GFF4Error& error) {
    throw RoomLayoutError(std::string("not a readable RML payload: ") + error.what());
  }
  if (document.header.file_type != "RML ") {
    throw RoomLayoutError("not an RML payload: '" + document.header.file_type + "'");
  }

  const auto& top = *document.top_level;
  RoomLayout layout;
  layout.entry = std::move(entry);
  layout.position = fixed_of<3>(field_value(top, kRoomPosition));
  layout.orientation = fixed_of<4>(field_value(top, kRoomOrientation));
  if (const auto enabled = integer_of(field_value(top, kRoomDynShadowEnabled))) {
    layout.dyn_shadow_enabled = *enabled != 0;
  }
  layout.dyn_shadow_direction = fixed_of<3>(field_value(top, kRoomDynShadowDirection));
  layout.dyn_shadow_dynamic_vector = fixed_of<4>(field_value(top, kRoomDynamicShadowVector));
  layout.fog = read_fog(top);
  layout.scatter_prototype = text_of(field_value(top, kRoomScatterPrototype));
  layout.scatter_msi_data = text_of(field_value(top, kRoomScatterMsiData));

  if (const auto* models = field_value(top, kRoomModelList);
      models != nullptr && models->kind == gff4::ValueKind::list) {
    layout.models.reserve(models->list.size());
    for (const auto& item : models->list) {
      if (item.kind == gff4::ValueKind::struct_value && item.structure) {
        layout.models.push_back(read_model(*item.structure));
      }
    }
  }
  return layout;
}

RoomLayout read_room_layout(const std::filesystem::path& container, std::string_view entry) {
  std::vector<std::byte> data;
  try {
    data = content::read_entry_payload(container, entry);
  } catch (const std::exception& error) {
    throw RoomLayoutError(std::string("cannot read .rml entry: ") + error.what());
  }
  auto layout = parse_room_layout(data, std::string(entry));
  layout.container = container.string();
  return layout;
}

}  // namespace dao::world
