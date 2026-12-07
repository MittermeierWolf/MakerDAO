#include "dao/world/cutscene.hpp"

#include <fstream>
#include <iterator>
#include <utility>

#include "dao/gff4/gff4.hpp"
#include "dao/hash/fnv1a.hpp"

namespace dao::world {

namespace {

constexpr std::uint32_t kTag = 0x1389;
constexpr std::uint32_t kCub = 0x138F;
constexpr std::uint32_t kDuration = 0x1388;
constexpr std::uint32_t kFlag = 0x1398;
constexpr std::uint32_t kCurves = 0x1393;
constexpr std::uint32_t kActors = 0x1450;

constexpr std::uint32_t kActorTag = 0x2;
constexpr std::uint32_t kActorIndex = 0x1451;
constexpr std::uint32_t kActorTemplate = 0x1452;
constexpr std::uint32_t kActorTracks = 0x1456;

constexpr std::uint32_t kTrackType = 0x14B4;
constexpr std::uint32_t kTrackStart = 0x14B5;
constexpr std::uint32_t kTrackEnd = 0x14B6;
constexpr std::uint32_t kTrackCurves = 0x14B7;
constexpr std::uint32_t kTrackName = 0x1591;

constexpr std::uint32_t kCurveValue = 0x14E6;
constexpr std::uint32_t kCurvePoints = 0x14E7;
constexpr std::uint32_t kCurveTangents = 0x14E8;
constexpr std::uint32_t kVertA = 5370;
constexpr std::uint32_t kVertB = 5371;
constexpr std::uint32_t kTangentKind = 5380;
constexpr std::uint32_t kTangentIn = 5381;
constexpr std::uint32_t kTangentOut = 5382;

[[nodiscard]] std::string strip_nulls(std::string text) {
  while (!text.empty() && text.back() == '\0') {
    text.pop_back();
  }
  return text;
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

[[nodiscard]] const gff4::Struct4* as_struct(const gff4::Value4& value) {
  if (value.kind != gff4::ValueKind::struct_value || !value.structure) {
    return nullptr;
  }
  return value.structure.get();
}

[[nodiscard]] const gff4::Struct4* child_struct(const gff4::Struct4& structure,
                                                std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr) {
    return nullptr;
  }
  return as_struct(field->value);
}

[[nodiscard]] CurvePoint point_of(const gff4::Struct4& structure) {
  return CurvePoint{double_of(structure, kVertA), double_of(structure, kVertB)};
}

[[nodiscard]] CurveTangent tangent_of(const gff4::Struct4& structure) {
  CurveTangent tangent;
  tangent.kind = int_of(structure, kTangentKind);
  if (const auto* in = child_struct(structure, kTangentIn); in != nullptr) {
    const CurvePoint point = point_of(*in);
    tangent.in_a = point.a;
    tangent.in_b = point.b;
  }
  if (const auto* out = child_struct(structure, kTangentOut); out != nullptr) {
    const CurvePoint point = point_of(*out);
    tangent.out_a = point.a;
    tangent.out_b = point.b;
  }
  return tangent;
}

[[nodiscard]] CurveKey curve_of(const gff4::Struct4& structure) {
  CurveKey curve;
  curve.value = double_of(structure, kCurveValue);
  if (const auto* points = structure.get(kCurvePoints);
      points != nullptr && points->value.kind == gff4::ValueKind::list) {
    for (const auto& item : points->value.list) {
      if (const auto* point = as_struct(item); point != nullptr) {
        curve.points.push_back(point_of(*point));
      }
    }
  }
  if (const auto* tangents = structure.get(kCurveTangents);
      tangents != nullptr && tangents->value.kind == gff4::ValueKind::list) {
    for (const auto& item : tangents->value.list) {
      if (const auto* tangent = as_struct(item); tangent != nullptr) {
        curve.tangents.push_back(tangent_of(*tangent));
      }
    }
  }
  return curve;
}

void digest_curve(hash::Fnv1a64& digest, const CurveKey& curve) {
  const auto put_int = [&digest](int value) { digest.u32(static_cast<std::uint32_t>(value)); };
  digest.f64(curve.value);
  put_int(static_cast<int>(curve.points.size()));
  for (const auto& point : curve.points) {
    digest.f64(point.a);
    digest.f64(point.b);
  }
  put_int(static_cast<int>(curve.tangents.size()));
  for (const auto& tangent : curve.tangents) {
    put_int(tangent.kind);
    digest.f64(tangent.in_a);
    digest.f64(tangent.in_b);
    digest.f64(tangent.out_a);
    digest.f64(tangent.out_b);
  }
}

[[nodiscard]] std::vector<CurveKey> curves_from(const gff4::Struct4& structure,
                                                std::uint32_t label) {
  std::vector<CurveKey> curves;
  const auto* field = structure.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::list) {
    return curves;
  }
  for (const auto& item : field->value.list) {
    if (const auto* curve = as_struct(item); curve != nullptr) {
      curves.push_back(curve_of(*curve));
    }
  }
  return curves;
}

}  // namespace

std::uint64_t digest_cut(const CutScene& scene) {
  hash::Fnv1a64 digest;
  const auto put_int = [&digest](int value) { digest.u32(static_cast<std::uint32_t>(value)); };
  digest.str(scene.tag);
  digest.str(scene.cub);
  digest.f64(scene.duration);
  put_int(scene.flag);
  put_int(static_cast<int>(scene.curves.size()));
  for (const auto& curve : scene.curves) {
    digest_curve(digest, curve);
  }
  put_int(static_cast<int>(scene.actors.size()));
  for (const auto& actor : scene.actors) {
    digest.str(actor.tag);
    digest.str(actor.template_name);
    put_int(actor.index);
    put_int(static_cast<int>(actor.tracks.size()));
    for (const auto& track : actor.tracks) {
      put_int(track.type_id);
      digest.f64(track.start);
      digest.f64(track.end);
      digest.str(track.name);
      put_int(static_cast<int>(track.curves.size()));
      for (const auto& curve : track.curves) {
        digest_curve(digest, curve);
      }
    }
  }
  return digest.value();
}

CutScene parse_cut(std::span<const std::byte> data, std::string source) {
  auto document = gff4::parse_gff4(data, std::move(source));
  if (!document.top_level) {
    throw CutSceneError("missing .cut top-level struct");
  }
  const auto& top = *document.top_level;
  CutScene scene;
  scene.tag = text_of(top, kTag);
  scene.cub = text_of(top, kCub);
  scene.duration = double_of(top, kDuration);
  scene.flag = int_of(top, kFlag);
  scene.curves = curves_from(top, kCurves);

  const auto* actors = top.get(kActors);
  if (actors != nullptr && actors->value.kind == gff4::ValueKind::list) {
    for (const auto& actor_value : actors->value.list) {
      const auto* actor_struct = as_struct(actor_value);
      if (actor_struct == nullptr) {
        continue;
      }
      CutActor actor;
      actor.tag = text_of(*actor_struct, kActorTag);
      actor.template_name = text_of(*actor_struct, kActorTemplate);
      actor.index = int_of(*actor_struct, kActorIndex);
      const auto* tracks = actor_struct->get(kActorTracks);
      if (tracks != nullptr && tracks->value.kind == gff4::ValueKind::struct_value &&
          tracks->value.structure) {
        for (const auto& slot : tracks->value.structure->fields) {
          const auto* track_struct = as_struct(slot.value);
          if (track_struct == nullptr) {
            continue;
          }
          CutTrack track;
          track.type_id = int_of(*track_struct, kTrackType);
          track.start = double_of(*track_struct, kTrackStart);
          track.end = double_of(*track_struct, kTrackEnd);
          track.name = text_of(*track_struct, kTrackName);
          track.curves = curves_from(*track_struct, kTrackCurves);
          actor.tracks.push_back(std::move(track));
        }
      }
      scene.actors.push_back(std::move(actor));
    }
  }

  scene.digest = digest_cut(scene);
  return scene;
}

CutScene read_cut(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw CutSceneError("cannot open .cut file: " + path.string());
  }
  const std::vector<char> bytes{std::istreambuf_iterator<char>(stream),
                                std::istreambuf_iterator<char>()};
  return parse_cut(std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes.data()),
                                              bytes.size()),
                   path.string());
}

}  // namespace dao::world
