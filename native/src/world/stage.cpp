#include "dao/world/stage.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <utility>

#include "dao/gff4/gff4.hpp"
#include "dao/hash/fnv1a.hpp"

namespace dao::world {

namespace {

constexpr std::uint32_t kPlaces = 11000;
constexpr std::uint32_t kCameras = 11001;
constexpr std::uint32_t kTag = 1;
constexpr std::uint32_t kPosition = 4;
constexpr std::uint32_t kOrientation = 5;
constexpr std::uint32_t kPlacesInShot = 11002;
constexpr std::uint32_t kFov = 11003;
constexpr std::uint32_t kDefaultCamera = 11004;
constexpr std::uint32_t kLookingFrom = 11006;
constexpr std::uint32_t kLookingAtPrimary = 11007;
constexpr std::uint32_t kLookingAtSecondary = 11008;
constexpr std::uint32_t kLookingAtType = 11009;

[[nodiscard]] std::string strip_nulls(std::string text) {
  while (!text.empty() && text.back() == '\0') {
    text.pop_back();
  }
  return text;
}

[[nodiscard]] std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

[[nodiscard]] std::string text_of(const gff4::Struct4& structure, std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::text) {
    return {};
  }
  return strip_nulls(field->value.text);
}

[[nodiscard]] int int_of(const gff4::Struct4& structure, std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr) {
    return 0;
  }
  if (field->value.kind == gff4::ValueKind::integer) {
    return static_cast<int>(field->value.integer);
  }
  if (field->value.kind == gff4::ValueKind::number) {
    return static_cast<int>(field->value.number);
  }
  return 0;
}

[[nodiscard]] double double_of(const gff4::Struct4& structure, std::uint32_t label) {
  const auto* field = structure.get(label);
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

template <std::size_t N>
[[nodiscard]] std::array<double, N> vec_of(const gff4::Struct4& structure, std::uint32_t label,
                                           const std::array<double, N>& fallback) {
  const auto* field = structure.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::numbers ||
      field->value.numbers.size() != N) {
    return fallback;
  }
  std::array<double, N> result{};
  for (std::size_t index = 0; index < N; ++index) {
    result[index] = field->value.numbers[index];
  }
  return result;
}

[[nodiscard]] std::vector<std::string> strings_of(const gff4::Struct4& structure,
                                                  std::uint32_t label) {
  std::vector<std::string> result;
  const auto* field = structure.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::list) {
    return result;
  }
  for (const auto& item : field->value.list) {
    if (item.kind == gff4::ValueKind::text) {
      result.push_back(strip_nulls(item.text));
    }
  }
  return result;
}

[[nodiscard]] const gff4::Struct4* as_struct(const gff4::Value4& value) {
  if (value.kind != gff4::ValueKind::struct_value || !value.structure) {
    return nullptr;
  }
  return value.structure.get();
}

}  // namespace

const StagePlace* Stage::find_place(std::string_view tag) const {
  const auto wanted = lower_ascii(std::string(tag));
  for (const auto& place : places) {
    if (lower_ascii(place.tag) == wanted) {
      return &place;
    }
  }
  return nullptr;
}

const StageCamera* Stage::find_camera(std::string_view tag) const {
  const auto wanted = lower_ascii(std::string(tag));
  for (const auto& camera : cameras) {
    if (lower_ascii(camera.tag) == wanted) {
      return &camera;
    }
  }
  return nullptr;
}

std::uint64_t digest_stage(const Stage& stage) {
  hash::Fnv1a64 digest;
  const auto put_int = [&digest](int value) { digest.u32(static_cast<std::uint32_t>(value)); };
  const auto put_vec = [&digest, &put_int](const auto& values) {
    put_int(static_cast<int>(values.size()));
    for (const double value : values) {
      digest.f64(value);
    }
  };
  put_int(static_cast<int>(stage.places.size()));
  for (const auto& place : stage.places) {
    digest.str(place.tag);
    put_vec(place.position);
    put_vec(place.orientation);
    digest.str(place.default_camera);
  }
  put_int(static_cast<int>(stage.cameras.size()));
  for (const auto& camera : stage.cameras) {
    digest.str(camera.tag);
    put_vec(camera.position);
    put_vec(camera.orientation);
    put_int(static_cast<int>(camera.places_in_shot.size()));
    for (const auto& name : camera.places_in_shot) {
      digest.str(name);
    }
    digest.f64(camera.fov);
    digest.str(camera.looking_from);
    digest.str(camera.looking_at_primary);
    digest.str(camera.looking_at_secondary);
    put_int(camera.looking_at_type);
  }
  return digest.value();
}

Stage parse_stage(std::span<const std::byte> data, std::string source) {
  auto document = gff4::parse_gff4(data, std::move(source));
  if (!document.top_level) {
    throw StageError("missing .stg top-level struct");
  }
  const auto& top = *document.top_level;
  Stage stage;
  if (const auto* places = top.get(kPlaces);
      places != nullptr && places->value.kind == gff4::ValueKind::list) {
    for (const auto& item : places->value.list) {
      const auto* place_struct = as_struct(item);
      if (place_struct == nullptr) {
        continue;
      }
      StagePlace place;
      place.tag = text_of(*place_struct, kTag);
      place.position =
          vec_of(*place_struct, kPosition, std::array<double, 3>{0.0, 0.0, 0.0});
      place.orientation =
          vec_of(*place_struct, kOrientation, std::array<double, 4>{0.0, 0.0, 0.0, 1.0});
      place.default_camera = text_of(*place_struct, kDefaultCamera);
      stage.places.push_back(std::move(place));
    }
  }
  if (const auto* cameras = top.get(kCameras);
      cameras != nullptr && cameras->value.kind == gff4::ValueKind::list) {
    for (const auto& item : cameras->value.list) {
      const auto* camera_struct = as_struct(item);
      if (camera_struct == nullptr) {
        continue;
      }
      StageCamera camera;
      camera.tag = text_of(*camera_struct, kTag);
      camera.position =
          vec_of(*camera_struct, kPosition, std::array<double, 3>{0.0, 0.0, 0.0});
      camera.orientation =
          vec_of(*camera_struct, kOrientation, std::array<double, 4>{0.0, 0.0, 0.0, 1.0});
      camera.places_in_shot = strings_of(*camera_struct, kPlacesInShot);
      camera.fov = double_of(*camera_struct, kFov);
      camera.looking_from = text_of(*camera_struct, kLookingFrom);
      camera.looking_at_primary = text_of(*camera_struct, kLookingAtPrimary);
      camera.looking_at_secondary = text_of(*camera_struct, kLookingAtSecondary);
      camera.looking_at_type = int_of(*camera_struct, kLookingAtType);
      stage.cameras.push_back(std::move(camera));
    }
  }
  stage.digest = digest_stage(stage);
  return stage;
}

Stage read_stage(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw StageError("cannot open .stg file: " + path.string());
  }
  const std::vector<char> bytes{std::istreambuf_iterator<char>(stream),
                                std::istreambuf_iterator<char>()};
  return parse_stage(std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes.data()),
                                                bytes.size()),
                     path.string());
}

}  // namespace dao::world
