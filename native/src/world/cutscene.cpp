#include "dao/world/cutscene.hpp"

#include <array>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>

#include "dao/gff4/gff4.hpp"
#include "dao/hash/fnv1a.hpp"

namespace dao::world {

namespace {

constexpr std::uint32_t kArea = 0xBC2;
constexpr std::uint32_t kDuration = 0x1388;
constexpr std::uint32_t kEndScript = 0x1389;
constexpr std::uint32_t kCub = 0x138F;
constexpr std::uint32_t kAnimatic = 0x1390;
constexpr std::uint32_t kCurves = 0x1393;
constexpr std::uint32_t kLodPos = 0x1396;
constexpr std::uint32_t kLodOri = 0x1397;
constexpr std::uint32_t kFps = 0x1398;
constexpr std::uint32_t kStage = 0x1399;
constexpr std::uint32_t kPlayUntilVo = 0x139A;
constexpr std::uint32_t kAreaRequired = 0x139B;
constexpr std::uint32_t kShadowRadius = 0x139C;
constexpr std::uint32_t kHenchmanTag = 0x13BA;
constexpr std::uint32_t kResources = 0x13EC;
constexpr std::uint32_t kActors = 0x1450;

constexpr std::uint32_t kActorTag = 0x2;
constexpr std::uint32_t kActorIndex = 0x1451;
constexpr std::uint32_t kActorTemplate = 0x1452;
constexpr std::uint32_t kActorTracks = 0x1456;
constexpr std::uint32_t kActorCreature = 0x1458;
constexpr std::uint32_t kActorPose = 0x145B;
constexpr std::uint32_t kActorPoseSpeed = 0x145C;
constexpr std::uint32_t kActorPoseHumanoid = 0x145D;
constexpr std::uint32_t kActorOriginPos = 0x145E;
constexpr std::uint32_t kActorOriginOri = 0x145F;
constexpr std::uint32_t kActorMappingTag = 0x1460;
constexpr std::uint32_t kActorTransitionDelay = 0x1462;
constexpr std::uint32_t kActorPreviousPose = 0x1463;
constexpr std::uint32_t kActorMappingRequired = 0x1464;
constexpr std::uint32_t kActorFinalPos = 0x1465;
constexpr std::uint32_t kActorFinalOri = 0x1466;
constexpr std::uint32_t kActorModelScale = 0x146A;

constexpr std::uint32_t kTrackType = 0x14B4;
constexpr std::uint32_t kTrackStart = 0x14B5;
constexpr std::uint32_t kTrackEnd = 0x14B6;
constexpr std::uint32_t kTrackCurves = 0x14B7;
constexpr std::uint32_t kTrackPriority = 0x14B8;
constexpr std::uint32_t kTrackName = 0x1591;
constexpr std::uint32_t kTrackParams = 0x1592;

constexpr std::uint32_t kParamName = 0x1593;
constexpr std::uint32_t kParamValue = 0x1594;
constexpr std::uint32_t kParamCurve = 0x1595;
constexpr std::uint32_t kParamVector = 0x1596;

constexpr std::uint32_t kTrackTarget = 0x1;
constexpr std::uint32_t kTrackLocstring = 0x16;
constexpr std::uint32_t kTrackClip = 0x1518;
constexpr std::uint32_t kTrackBlendtree = 0x1519;
constexpr std::uint32_t kTrackSpeed = 0x151A;
constexpr std::uint32_t kTrackOffset = 0x151B;
constexpr std::uint32_t kTrackPlayGad = 0x151D;
constexpr std::uint32_t kTrackLinkToMovement = 0x151F;
constexpr std::uint32_t kTrackBlendGad = 0x1522;
constexpr std::uint32_t kTrackExtendGad = 0x1523;
constexpr std::uint32_t kTrackApplyFutureGads = 0x1525;
constexpr std::uint32_t kTrackGadPosition = 0x1520;
constexpr std::uint32_t kTrackGadRotation = 0x1521;
constexpr std::uint32_t kTrackShakeType = 0x15e0;
constexpr std::uint32_t kTrackShakeSeed = 0x15e3;
constexpr std::uint32_t kTrackShakeFrequency = 0x15e4;
constexpr std::uint32_t kTrackShakeNoiseType = 0x15e5;
constexpr std::uint32_t kTrackShakeCorrelated = 0x15e6;
constexpr std::uint32_t kTrackShakeRoughness = 0x15e7;
constexpr std::uint32_t kTrackShakeRampIn = 0x15e8;
constexpr std::uint32_t kTrackShakeRampOut = 0x15e9;
constexpr std::uint32_t kTrackLookAt = 0x15CC;
constexpr std::uint32_t kTrackCameraDefault = 0x15C2;
constexpr std::uint32_t kTrackCameraHenchman = 0x15C3;
constexpr std::uint32_t kTrackActiveCamera = 0x15EA;
constexpr std::uint32_t kTrackLipsyncSet = 0x15BA;
constexpr std::uint32_t kTrackVoBank = 0x15BB;
constexpr std::uint32_t kTrackFaHeadMove = 0x15BC;
constexpr std::uint32_t kTrackNoVoIngame = 0x15BD;
constexpr std::uint32_t kTrackHeadtrackTarget = 0x15F4;
constexpr std::uint32_t kTrackHeadtrackSpeed = 0x15F5;
constexpr std::uint32_t kTrackHeadtrackRealignStart = 0x15FC;
constexpr std::uint32_t kTrackHeadtrackRealignCont = 0x15FD;
constexpr std::uint32_t kTrackLinkActorTarget = 0x15FE;
constexpr std::uint32_t kTrackLinkActorNode = 0x15FF;
constexpr std::uint32_t kTrackSound = 0x1626;
constexpr std::uint32_t kTrackVisible = 0x1630;
constexpr std::uint32_t kTrackPlayMovie = 0x166C;
constexpr std::uint32_t kTrackDrawWeaponMain = 0x1662;
constexpr std::uint32_t kTrackDrawWeaponOff = 0x1663;
constexpr std::uint32_t kTrackGore = 0x1676;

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

[[nodiscard]] int int_or(const gff4::Struct4& structure, std::uint32_t label, int fallback) {
  return structure.get(label) != nullptr ? int_of(structure, label) : fallback;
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

[[nodiscard]] double double_or(const gff4::Struct4& structure, std::uint32_t label,
                               double fallback) {
  return structure.get(label) != nullptr ? double_of(structure, label) : fallback;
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

[[nodiscard]] NamedParam param_of(const gff4::Struct4& structure) {
  NamedParam param;
  param.name = text_of(structure, kParamName);
  param.value = double_of(structure, kParamValue);
  param.curve_index = int_or(structure, kParamCurve, -1);
  param.vector_index = int_or(structure, kParamVector, -1);
  return param;
}

[[nodiscard]] std::vector<NamedParam> params_from(const gff4::Struct4& structure,
                                                  std::uint32_t label) {
  std::vector<NamedParam> params;
  const auto* field = structure.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::list) {
    return params;
  }
  for (const auto& item : field->value.list) {
    if (const auto* param = as_struct(item); param != nullptr) {
      params.push_back(param_of(*param));
    }
  }
  return params;
}

[[nodiscard]] std::vector<double> floats_from(const gff4::Struct4& structure,
                                              std::uint32_t label) {
  std::vector<double> values;
  const auto* field = structure.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::list) {
    return values;
  }
  for (const auto& item : field->value.list) {
    values.push_back(item.number);
  }
  return values;
}

[[nodiscard]] int locstring_strref(const gff4::Struct4& structure, std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr) {
    return 0;
  }
  if (field->value.kind == gff4::ValueKind::tlk) {
    return static_cast<int>(field->value.strref);
  }
  return 0;
}

}  // namespace

std::uint64_t digest_cut(const CutScene& scene) {
  hash::Fnv1a64 digest;
  const auto put_int = [&digest](int value) { digest.u32(static_cast<std::uint32_t>(value)); };
  const auto put_vec = [&digest, &put_int](const auto& values) {
    put_int(static_cast<int>(values.size()));
    for (const double value : values) {
      digest.f64(value);
    }
  };
  digest.str(scene.end_script);
  digest.str(scene.cub);
  digest.f64(scene.duration);
  put_int(scene.fps);
  digest.str(scene.area);
  digest.str(scene.stage);
  digest.str(scene.animatic);
  put_vec(scene.lod_origin_pos);
  put_vec(scene.lod_origin_ori);
  put_int(scene.play_until_vo);
  put_int(scene.area_required);
  digest.f64(scene.shadow_radius);
  digest.str(scene.henchman_tag);
  put_int(static_cast<int>(scene.resources.size()));
  for (const auto& resource : scene.resources) {
    digest.str(resource);
  }
  put_int(static_cast<int>(scene.curves.size()));
  for (const auto& curve : scene.curves) {
    digest_curve(digest, curve);
  }
  put_int(static_cast<int>(scene.actors.size()));
  for (const auto& actor : scene.actors) {
    digest.str(actor.tag);
    digest.str(actor.template_name);
    put_int(actor.index);
    digest.str(actor.mapping_tag);
    put_vec(actor.origin_pos);
    put_vec(actor.origin_ori);
    put_vec(actor.final_pos);
    put_vec(actor.final_ori);
    digest.str(actor.creature);
    put_int(actor.pose);
    digest.f64(actor.pose_speed);
    put_int(actor.pose_humanoid);
    put_int(actor.previous_pose);
    digest.f64(actor.transition_delay);
    put_int(actor.mapping_required);
    digest.f64(actor.model_scale);
    put_int(static_cast<int>(actor.tracks.size()));
    for (const auto& track : actor.tracks) {
      put_int(track.type_id);
      digest.f64(track.start);
      digest.f64(track.end);
      put_int(track.priority);
      digest.str(track.name);
      digest.str(track.clip);
      digest.str(track.blendtree);
      digest.f64(track.speed);
      digest.f64(track.offset);
      put_int(track.play_gad);
      digest.f64(track.link_to_movement);
      put_int(track.blend_gad);
      put_int(track.extend_gad);
      put_int(track.apply_future_gads);
      put_int(static_cast<int>(track.gad_positions.size()));
      for (const double value : track.gad_positions) {
        digest.f64(value);
      }
      put_int(static_cast<int>(track.gad_rotations.size()));
      for (const double value : track.gad_rotations) {
        digest.f64(value);
      }
      put_int(track.shake_type);
      put_int(track.noise_seed);
      digest.f64(track.noise_frequency);
      put_int(track.noise_type);
      put_int(track.noise_correlated);
      digest.f64(track.noise_roughness);
      digest.f64(track.ramp_in);
      digest.f64(track.ramp_out);
      digest.str(track.target);
      digest.str(track.look_at);
      put_int(track.camera_default);
      put_int(track.camera_henchman);
      put_int(track.active_camera);
      put_int(track.strref);
      digest.str(track.lipsync_set);
      digest.str(track.vo_bank);
      digest.str(track.sound);
      digest.str(track.movie);
      put_int(track.visible);
      put_int(track.headtrack_target);
      digest.f64(track.headtrack_speed);
      put_int(track.headtrack_realign_start);
      put_int(track.headtrack_realign_cont);
      put_int(track.link_actor_target);
      put_int(track.link_actor_node);
      put_int(track.draw_weapon_main);
      put_int(track.draw_weapon_off);
      digest.f64(track.gore);
      put_int(static_cast<int>(track.params.size()));
      for (const auto& param : track.params) {
        digest.str(param.name);
        digest.f64(param.value);
        put_int(param.curve_index);
        put_int(param.vector_index);
      }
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
  return parse_cut_structure(*document.top_level);
}

CutScene parse_cut_structure(const gff4::Struct4& top, std::string source) {
  (void)source;
  CutScene scene;
  scene.end_script = text_of(top, kEndScript);
  scene.cub = text_of(top, kCub);
  scene.duration = double_of(top, kDuration);
  scene.fps = int_of(top, kFps);
  scene.area = text_of(top, kArea);
  scene.stage = text_of(top, kStage);
  scene.animatic = text_of(top, kAnimatic);
  scene.lod_origin_pos = vec_of(top, kLodPos, std::array<double, 3>{0.0, 0.0, 0.0});
  scene.lod_origin_ori = vec_of(top, kLodOri, std::array<double, 4>{0.0, 0.0, 0.0, 1.0});
  scene.play_until_vo = int_of(top, kPlayUntilVo);
  scene.area_required = int_or(top, kAreaRequired, 255);
  scene.shadow_radius = double_of(top, kShadowRadius);
  scene.henchman_tag = text_of(top, kHenchmanTag);
  scene.resources = strings_of(top, kResources);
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
      actor.mapping_tag = text_of(*actor_struct, kActorMappingTag);
      actor.origin_pos =
          vec_of(*actor_struct, kActorOriginPos, std::array<double, 3>{0.0, 0.0, 0.0});
      actor.origin_ori =
          vec_of(*actor_struct, kActorOriginOri, std::array<double, 4>{0.0, 0.0, 0.0, 1.0});
      actor.final_pos =
          vec_of(*actor_struct, kActorFinalPos, std::array<double, 3>{0.0, 0.0, 0.0});
      actor.final_ori =
          vec_of(*actor_struct, kActorFinalOri, std::array<double, 4>{0.0, 0.0, 0.0, 1.0});
      actor.creature = text_of(*actor_struct, kActorCreature);
      actor.pose = int_or(*actor_struct, kActorPose, -1);
      actor.pose_speed = double_of(*actor_struct, kActorPoseSpeed);
      actor.pose_humanoid = int_of(*actor_struct, kActorPoseHumanoid);
      actor.previous_pose = int_or(*actor_struct, kActorPreviousPose, -1);
      actor.transition_delay = double_of(*actor_struct, kActorTransitionDelay);
      actor.mapping_required = int_of(*actor_struct, kActorMappingRequired);
      actor.model_scale = double_or(*actor_struct, kActorModelScale, 1.0);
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
          track.priority = int_of(*track_struct, kTrackPriority);
          track.name = text_of(*track_struct, kTrackName);
          track.clip = text_of(*track_struct, kTrackClip);
          track.blendtree = text_of(*track_struct, kTrackBlendtree);
          track.speed = double_of(*track_struct, kTrackSpeed);
          track.offset = double_of(*track_struct, kTrackOffset);
          track.play_gad = int_of(*track_struct, kTrackPlayGad);
          track.link_to_movement = double_of(*track_struct, kTrackLinkToMovement);
          track.blend_gad = int_of(*track_struct, kTrackBlendGad);
          track.extend_gad = int_of(*track_struct, kTrackExtendGad);
          track.apply_future_gads = int_of(*track_struct, kTrackApplyFutureGads);
          track.gad_positions = floats_from(*track_struct, kTrackGadPosition);
          track.gad_rotations = floats_from(*track_struct, kTrackGadRotation);
          track.shake_type = int_of(*track_struct, kTrackShakeType);
          track.noise_seed = int_of(*track_struct, kTrackShakeSeed);
          track.noise_frequency = double_of(*track_struct, kTrackShakeFrequency);
          track.noise_type = int_of(*track_struct, kTrackShakeNoiseType);
          track.noise_correlated = int_of(*track_struct, kTrackShakeCorrelated);
          track.noise_roughness = double_of(*track_struct, kTrackShakeRoughness);
          track.ramp_in = double_of(*track_struct, kTrackShakeRampIn);
          track.ramp_out = double_of(*track_struct, kTrackShakeRampOut);
          track.target = text_of(*track_struct, kTrackTarget);
          track.look_at = text_of(*track_struct, kTrackLookAt);
          track.camera_default = int_of(*track_struct, kTrackCameraDefault);
          track.camera_henchman = int_of(*track_struct, kTrackCameraHenchman);
          track.active_camera = int_or(*track_struct, kTrackActiveCamera, -1);
          track.strref = locstring_strref(*track_struct, kTrackLocstring);
          track.lipsync_set = text_of(*track_struct, kTrackLipsyncSet);
          track.vo_bank = text_of(*track_struct, kTrackVoBank);
          track.fa_head_move = int_of(*track_struct, kTrackFaHeadMove);
          track.no_vo_in_game = int_of(*track_struct, kTrackNoVoIngame);
          track.sound = text_of(*track_struct, kTrackSound);
          track.movie = text_of(*track_struct, kTrackPlayMovie);
          track.visible = int_of(*track_struct, kTrackVisible);
          track.headtrack_target = int_or(*track_struct, kTrackHeadtrackTarget, -1);
          track.headtrack_speed = double_or(*track_struct, kTrackHeadtrackSpeed, 1.0);
          track.headtrack_realign_start = int_of(*track_struct, kTrackHeadtrackRealignStart);
          track.headtrack_realign_cont = int_of(*track_struct, kTrackHeadtrackRealignCont);
          track.link_actor_target = int_or(*track_struct, kTrackLinkActorTarget, -1);
          track.link_actor_node = int_or(*track_struct, kTrackLinkActorNode, -1);
          track.draw_weapon_main = int_of(*track_struct, kTrackDrawWeaponMain);
          track.draw_weapon_off = int_of(*track_struct, kTrackDrawWeaponOff);
          track.gore = double_of(*track_struct, kTrackGore);
          track.params = params_from(*track_struct, kTrackParams);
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
