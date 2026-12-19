#include "dao/world/cutscene_playback.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <exception>
#include <limits>
#include <utility>

#include "dao/content/resource_manager.hpp"
#include "dao/hash/fnv1a.hpp"
#include "dao/world/area_objects.hpp"

namespace dao::world {
namespace {

constexpr int kActionAnimation = 4;
constexpr int kActionActiveCamera = 11;
constexpr int kActionCameraFov = 13;
constexpr int kActionMoveSpline = 17;
constexpr int kActionRotate = 18;
constexpr int kActionFrameBufferEffect = 19;
constexpr int kActionSpeakLine = 23;
constexpr int kActionChangeVisibility = 32;
constexpr int kActionJumpToCamera = 24;
constexpr int kActionJumpToPlace = 25;
constexpr double kTimeEpsilon = 0.0001;

using Vec3 = std::array<double, 3>;
using Vec4 = std::array<double, 4>;

Vec4 quat_mul(const Vec4& a, const Vec4& b) {
  return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
          a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
          a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
          a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}

Vec3 quat_rotate(const Vec4& q, const Vec3& v) {
  const double x = q[0];
  const double y = q[1];
  const double z = q[2];
  const double w = q[3];
  double cx = y * v[2] - z * v[1];
  double cy = z * v[0] - x * v[2];
  double cz = x * v[1] - y * v[0];
  cx += w * v[0];
  cy += w * v[1];
  cz += w * v[2];
  return {v[0] + 2.0 * (y * cz - z * cy), v[1] + 2.0 * (z * cx - x * cz),
          v[2] + 2.0 * (x * cy - y * cx)};
}

Vec4 axis_angle(const Vec3& axis, double degrees) {
  const double half = degrees * (3.14159265358979323846 / 360.0);
  const double s = std::sin(half);
  return {axis[0] * s, axis[1] * s, axis[2] * s, std::cos(half)};
}

Vec4 quat_slerp(const Vec4& a, const Vec4& b_in, double t) {
  Vec4 b = b_in;
  double dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
  if (dot < 0.0) {
    for (double& component : b) {
      component = -component;
    }
    dot = -dot;
  }
  if (dot > 0.9995) {
    Vec4 blended{};
    double norm = 0.0;
    for (int i = 0; i < 4; ++i) {
      blended[i] = (1.0 - t) * a[i] + t * b[i];
      norm += blended[i] * blended[i];
    }
    norm = std::sqrt(norm);
    if (norm > 1e-12) {
      for (double& component : blended) {
        component /= norm;
      }
      return blended;
    }
    return {0.0, 0.0, 0.0, 1.0};
  }
  dot = std::clamp(dot, -1.0, 1.0);
  const double theta = std::acos(dot);
  const double sin_theta = std::sin(theta);
  const double weight_a = std::sin((1.0 - t) * theta) / sin_theta;
  const double weight_b = std::sin(t * theta) / sin_theta;
  return {weight_a * a[0] + weight_b * b[0], weight_a * a[1] + weight_b * b[1],
          weight_a * a[2] + weight_b * b[2], weight_a * a[3] + weight_b * b[3]};
}

Vec3 sample_vector_keys(const std::vector<double>& flat, double t) {
  const std::size_t count = flat.size() / 4;
  if (count == 0) {
    return {0.0, 0.0, 0.0};
  }
  const auto value_of = [&flat](std::size_t index) {
    const std::size_t base = index * 4;
    return Vec3{flat[base + 1], flat[base + 2], flat[base + 3]};
  };
  if (t < flat[0] || count == 1) {
    return value_of(0);
  }
  for (std::size_t index = 1; index < count; ++index) {
    const double current_time = flat[index * 4];
    if (current_time > t) {
      const double prev_time = flat[(index - 1) * 4];
      const double span = current_time - prev_time;
      const double alpha = span <= 0.0 ? 0.0 : (t - prev_time) / span;
      const Vec3 first = value_of(index - 1);
      const Vec3 second = value_of(index);
      return {first[0] + (second[0] - first[0]) * alpha,
              first[1] + (second[1] - first[1]) * alpha,
              first[2] + (second[2] - first[2]) * alpha};
    }
  }
  return value_of(count - 1);
}

Vec4 sample_rotation_keys(const std::vector<double>& flat, double t) {
  const std::size_t count = flat.size() / 5;
  if (count == 0) {
    return {0.0, 0.0, 0.0, 1.0};
  }
  const auto value_of = [&flat](std::size_t index) {
    const std::size_t base = index * 5;
    return Vec4{flat[base + 1], flat[base + 2], flat[base + 3], flat[base + 4]};
  };
  if (t < flat[0] || count == 1) {
    return value_of(0);
  }
  for (std::size_t index = 1; index < count; ++index) {
    const double current_time = flat[index * 5];
    if (current_time > t) {
      const double prev_time = flat[(index - 1) * 5];
      const double span = current_time - prev_time;
      const double alpha = span <= 0.0 ? 0.0 : (t - prev_time) / span;
      return quat_slerp(value_of(index - 1), value_of(index), alpha);
    }
  }
  return value_of(count - 1);
}

Vec4 yaw_pitch_roll(double yaw, double pitch, double roll) {
  const Vec4 qz = axis_angle({0.0, 0.0, 1.0}, yaw);
  const Vec4 qx = axis_angle({1.0, 0.0, 0.0}, pitch);
  const Vec4 qy = axis_angle({0.0, 1.0, 0.0}, roll);
  return quat_mul(quat_mul(qz, qx), qy);
}

Vec3 add3(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }

bool active_at(const CutTrack& track, double t) {
  return track.start <= t + kTimeEpsilon && track.end >= t - kTimeEpsilon;
}

double curve_or(const CutTrack& track, std::size_t index, double t, double fallback) {
  if (index >= track.curves.size()) {
    return fallback;
  }
  return static_cast<double>(curve_value_at(track.curves[index], t));
}

std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

std::pair<Vec3, Vec4> actor_placement(const CutActor& actor, const Stage* stage, double t) {
  const CutTrack* jump = nullptr;
  const CutTrack* jump_camera = nullptr;
  for (const auto& track : actor.tracks) {
    if (track.type_id == kActionJumpToPlace && active_at(track, t)) {
      jump = &track;
    }
    if (track.type_id == kActionJumpToCamera && active_at(track, t)) {
      jump_camera = &track;
    }
  }
  Vec3 pos{actor.origin_pos[0], actor.origin_pos[1], actor.origin_pos[2]};
  Vec4 ori{actor.origin_ori[0], actor.origin_ori[1], actor.origin_ori[2], actor.origin_ori[3]};
  if (jump != nullptr) {
    const StagePlace* place = stage != nullptr ? stage->find_place(jump->target) : nullptr;
    if (place != nullptr) {
      pos = place->position;
      ori = place->orientation;
    }
  } else if (jump_camera != nullptr) {
    const StageCamera* camera =
        stage != nullptr ? stage->find_camera(jump_camera->target) : nullptr;
    if (camera != nullptr) {
      pos = camera->position;
      ori = camera->orientation;
    }
  }
  if (jump == nullptr && jump_camera == nullptr) {
    for (const auto& track : actor.tracks) {
      if (track.type_id == kActionMoveSpline && active_at(track, t)) {
        const Vec3 offset{curve_or(track, 0, t, 0.0), curve_or(track, 1, t, 0.0),
                          curve_or(track, 2, t, 0.0)};
        pos = add3(Vec3{actor.origin_pos[0], actor.origin_pos[1], actor.origin_pos[2]},
                   quat_rotate(ori, offset));
      }
    }
    for (const auto& track : actor.tracks) {
      if (track.type_id == kActionRotate && active_at(track, t)) {
        const double yaw = curve_or(track, 0, t, 0.0);
        const double pitch = curve_or(track, 1, t, 0.0);
        const double roll = curve_or(track, 2, t, 0.0);
        ori = quat_mul(ori, yaw_pitch_roll(yaw, pitch, roll));
      }
    }
  }
  return {pos, ori};
}

struct ExtendedGad {
  double weight = -1.0;
  Vec3 offset{0.0, 0.0, 0.0};
  Vec4 rotation{0.0, 0.0, 0.0, 1.0};
  bool flag = false;
};

std::pair<Vec3, Vec4> apply_gad(const CutActor& actor, double t, Vec3 pos, Vec4 ori) {
  const auto has_gad = [](const CutTrack& track) {
    return track.type_id == kActionAnimation && track.play_gad != 0 &&
           track.gad_positions.size() >= 4 && track.gad_rotations.size() >= 5;
  };
  std::vector<ExtendedGad> extended;
  const auto extended_orientation = [&extended]() {
    Vec4 result{0.0, 0.0, 0.0, 1.0};
    for (const auto& record : extended) {
      if (record.flag && record.weight < 0.0) {
        result = quat_mul(record.rotation, result);
      }
    }
    return result;
  };
  const auto add_extended = [&](const CutTrack& track) {
    const std::size_t p = track.gad_positions.size();
    const std::size_t r = track.gad_rotations.size();
    Vec3 offset{track.gad_positions[p - 3], track.gad_positions[p - 2],
                track.gad_positions[p - 1]};
    const Vec4 rotation{track.gad_rotations[r - 4], track.gad_rotations[r - 3],
                        track.gad_rotations[r - 2], track.gad_rotations[r - 1]};
    offset = quat_rotate(extended_orientation(), offset);
    double weight = -1.0;
    if (track.blend_gad != 0) {
      weight = std::clamp(curve_or(track, 0, t, 100.0) / 100.0, 0.0, 1.0);
    }
    extended.push_back(ExtendedGad{weight, offset, rotation, track.apply_future_gads != 0});
  };
  std::vector<std::pair<double, std::size_t>> ended;
  for (std::size_t index = 0; index < actor.tracks.size(); ++index) {
    const auto& track = actor.tracks[index];
    if (has_gad(track) && t > track.end + kTimeEpsilon && track.extend_gad != 0) {
      ended.emplace_back(track.end, index);
    }
  }
  std::sort(ended.begin(), ended.end());
  for (const auto& entry : ended) {
    add_extended(actor.tracks[entry.second]);
  }
  struct BlendGadSample {
    double weight;
    Vec3 offset;
    Vec4 rotation;
  };
  std::vector<BlendGadSample> blends;
  for (const auto& track : actor.tracks) {
    if (!has_gad(track) || !active_at(track, t)) {
      continue;
    }
    const double duration = track.end - track.start;
    const double local = t - track.start;
    if (track.extend_gad != 0 && local > duration - 1e-5) {
      add_extended(track);
      continue;
    }
    Vec3 offset = sample_vector_keys(track.gad_positions, local);
    const Vec4 rotation = sample_rotation_keys(track.gad_rotations, local);
    offset = quat_rotate(extended_orientation(), offset);
    if (track.blend_gad != 0) {
      const double weight = std::clamp(curve_or(track, 0, t, 100.0) / 100.0, 0.0, 1.0);
      blends.push_back(BlendGadSample{weight, offset, rotation});
    } else {
      pos = add3(pos, offset);
      ori = quat_mul(ori, rotation);
    }
  }
  for (const auto& record : extended) {
    pos = add3(pos, record.offset);
    ori = quat_mul(record.rotation, ori);
  }
  double total_weight = 0.0;
  for (const auto& blend : blends) {
    total_weight += blend.weight;
  }
  if (total_weight > 1e-6) {
    for (const auto& blend : blends) {
      const double share = blend.weight / total_weight;
      pos = add3(pos, Vec3{blend.offset[0] * share, blend.offset[1] * share,
                           blend.offset[2] * share});
      const Vec4 q = quat_slerp(Vec4{0.0, 0.0, 0.0, 1.0}, blend.rotation, share);
      ori = quat_mul(q, ori);
    }
  }
  return {pos, ori};
}

std::vector<ClipSample> actor_clips(const CutActor& actor, double t) {
  std::vector<ClipSample> clips;
  for (std::size_t track_index = 0; track_index < actor.tracks.size(); ++track_index) {
    const auto& track = actor.tracks[track_index];
    if (track.type_id != kActionAnimation || !active_at(track, t) || track.clip.empty()) {
      continue;
    }
    double local = t - track.start;
    const double duration = track.end - track.start;
    const double last = duration - 0.001;
    if (last < local) {
      local = last;
    }
    if (local < 0.0) {
      local = 0.0;
    }
    const double clip_time = track.speed * local + track.offset;
    double weight = curve_or(track, 0, t, 100.0) / 100.0;
    weight = std::max(0.0, std::min(1.0, weight));
    clips.push_back(ClipSample{static_cast<int>(track_index), track.clip, clip_time, weight});
  }
  return clips;
}

std::int64_t quantize(double value) {
  const double scaled = value * 100000.0;
  if (scaled >= 0.0) {
    return static_cast<std::int64_t>(std::floor(scaled + 0.5));
  }
  return -static_cast<std::int64_t>(std::floor(-scaled + 0.5));
}

}  // namespace

StagePlacement stage_world_placement(dao::content::ResourceManager& manager,
                                     const std::string& area_name,
                                     const std::string& stage_name) {
  StagePlacement placement;
  if (area_name.empty()) {
    return placement;
  }
  std::string name = lower_ascii(area_name);
  if (name.size() < 4 || name.substr(name.size() - 4) != ".are") {
    name += ".are";
  }
  const auto resolution = manager.resolve(name);
  if (!resolution.winner) {
    return placement;
  }
  AreaObjects objects;
  try {
    objects = parse_area_objects(manager.read_resolution(resolution));
  } catch (const std::exception&) {
    return placement;
  }
  std::string wanted = lower_ascii(stage_name);
  if (wanted.size() >= 4 && wanted.substr(wanted.size() - 4) == ".stg") {
    wanted.resize(wanted.size() - 4);
  }
  if (wanted.empty()) {
    return placement;
  }
  for (const auto& item : objects.objects) {
    if (item.kind != "stage") {
      continue;
    }
    const std::string templ = item.template_resref ? lower_ascii(*item.template_resref) : "";
    const std::string tag = item.tag ? lower_ascii(*item.tag) : "";
    if (templ == wanted || tag == wanted) {
      placement.position = item.position;
      placement.orientation = item.orientation;
      placement.name = stage_name.empty() ? templ : stage_name;
      return placement;
    }
  }
  return placement;
}

bool load_stage(dao::content::ResourceManager& manager, const std::string& stage_name,
                Stage& stage) {
  if (stage_name.empty()) {
    return false;
  }
  std::string name = lower_ascii(stage_name);
  if (name.size() < 4 || name.substr(name.size() - 4) != ".stg") {
    name += ".stg";
  }
  const auto resolution = manager.resolve(name);
  if (!resolution.winner) {
    return false;
  }
  const auto bytes = manager.read_resolution(resolution);
  stage = parse_stage(bytes, resolution.winner->name);
  return true;
}

PlaybackSample sample_playback(const CutScene& scene, double t, const Stage* stage,
                               const StagePlacement& placement) {
  int camera_id = -1;
  for (const auto& actor : scene.actors) {
    for (const auto& track : actor.tracks) {
      if (track.type_id == kActionActiveCamera && track.active_camera >= 0 &&
          track.start <= t + kTimeEpsilon) {
        camera_id = track.active_camera;
      }
    }
  }
  PlaybackSample result;
  result.time = t;
  result.camera_index = camera_id;
  bool camera_found = false;
  for (const auto& actor : scene.actors) {
    bool visible = true;
    double best_visible_time = -std::numeric_limits<double>::infinity();
    for (const auto& track : actor.tracks) {
      if (track.type_id == kActionChangeVisibility && track.start <= t + kTimeEpsilon &&
          track.start >= best_visible_time) {
        best_visible_time = track.start;
        visible = track.visible != 0;
      }
    }
    int speak_strref = 0;
    std::string speak_lipsync;
    std::string speak_vo;
    for (const auto& track : actor.tracks) {
      if (track.type_id == kActionSpeakLine && active_at(track, t)) {
        speak_strref = track.strref;
        speak_lipsync = track.lipsync_set;
        speak_vo = track.vo_bank;
      }
    }
    auto [local_pos, local_ori] = actor_placement(actor, stage, t);
    const auto [gad_pos, gad_ori] = apply_gad(actor, t, local_pos, local_ori);
    local_pos = gad_pos;
    local_ori = gad_ori;
    const Vec3 world_pos = add3(placement.position, quat_rotate(placement.orientation, local_pos));
    const Vec4 world_ori = quat_mul(placement.orientation, local_ori);
    ActorSample out;
    out.index = actor.index;
    out.tag = actor.tag;
    out.position = world_pos;
    out.orientation = world_ori;
    out.clips = actor_clips(actor, t);
    if (actor.pose >= 0) {
      out.pose_clip = "pose_" + std::to_string(actor.pose);
      out.pose_speed = actor.pose_speed;
      out.previous_pose = actor.previous_pose;
      out.transition_delay = actor.transition_delay;
    }
    out.visible = visible;
    out.speak_strref = speak_strref;
    out.speak_lipsync_set = speak_lipsync;
    out.speak_vo_bank = speak_vo;
    result.actors.push_back(std::move(out));
    if (!camera_found && camera_id >= 0 && actor.index == camera_id) {
      camera_found = true;
      result.camera_position = world_pos;
      result.camera_orientation = world_ori;
      result.camera_fov = 45.0;
      for (const auto& track : actor.tracks) {
        if (track.type_id == kActionCameraFov && active_at(track, t)) {
          result.camera_fov = curve_or(track, 0, t, 45.0);
        }
      }
      for (const auto& track : actor.tracks) {
        if (track.type_id == kActionJumpToCamera && active_at(track, t)) {
          const StageCamera* rig = stage != nullptr ? stage->find_camera(track.target) : nullptr;
          if (rig != nullptr) {
            result.camera_fov = rig->fov;
          }
        }
      }
    }
  }
  // Screen frame-buffer effects: enabled for the master actor or the active
  // camera actor.  ``da_colorfade`` lerps StartColour -> EndColour over
  // clamp(tLocal / TimeToFade) with tLocal measured from the track start.
  for (const auto& actor : scene.actors) {
    const bool eligible =
        lower_ascii(actor.tag) == "master" || (camera_id >= 0 && actor.index == camera_id);
    if (!eligible) {
      continue;
    }
    for (const auto& track : actor.tracks) {
      if (track.type_id != kActionFrameBufferEffect ||
          lower_ascii(track.name) != "da_colorfade" || !active_at(track, t)) {
        continue;
      }
      double start[4] = {0.0, 0.0, 0.0, 0.0};
      double end[4] = {0.0, 0.0, 0.0, 0.0};
      double time_to_fade = 0.0;
      for (const auto& param : track.params) {
        double value = param.value;
        if (param.curve_index >= 0 &&
            static_cast<std::size_t>(param.curve_index) < track.curves.size()) {
          value = static_cast<double>(curve_value_at(track.curves[param.curve_index], t));
        }
        if (param.name == "StartColour" && param.vector_index >= 0 && param.vector_index < 4) {
          start[param.vector_index] = value;
        } else if (param.name == "EndColour" && param.vector_index >= 0 &&
                   param.vector_index < 4) {
          end[param.vector_index] = value;
        } else if (param.name == "TimeToFade") {
          time_to_fade = value;
        }
      }
      const double local = t - track.start;
      const double fraction =
          time_to_fade <= 1e-6 ? 1.0 : std::max(0.0, std::min(1.0, local / time_to_fade));
      result.fade_active = true;
      for (int channel = 0; channel < 4; ++channel) {
        result.fade_colour[channel] =
            start[channel] + (end[channel] - start[channel]) * fraction;
      }
    }
  }
  result.digest = digest_playback(result);
  return result;
}

std::uint64_t digest_playback(const PlaybackSample& sample) {
  hash::Fnv1a64 digest;
  const auto put_int = [&digest](int value) { digest.u32(static_cast<std::uint32_t>(value)); };
  const auto put_i64 = [&digest, &put_int](std::int64_t value) {
    const auto bits = static_cast<std::uint64_t>(value);
    put_int(static_cast<int>(bits & 0xFFFFFFFFULL));
    put_int(static_cast<int>(bits >> 32));
  };
  const auto put_quant = [&put_i64](double value) { put_i64(quantize(value)); };
  put_int(sample.camera_index);
  for (const double value : sample.camera_position) {
    put_quant(value);
  }
  for (const double value : sample.camera_orientation) {
    put_quant(value);
  }
  put_quant(sample.camera_fov);
  put_int(sample.fade_active ? 1 : 0);
  for (const double value : sample.fade_colour) {
    put_quant(value);
  }
  put_int(static_cast<int>(sample.actors.size()));
  for (const auto& actor : sample.actors) {
    put_int(actor.index);
    digest.str(actor.tag);
    for (const double value : actor.position) {
      put_quant(value);
    }
    for (const double value : actor.orientation) {
      put_quant(value);
    }
    put_int(static_cast<int>(actor.clips.size()));
    for (const auto& clip : actor.clips) {
      put_int(clip.track_index);
      digest.str(clip.clip);
      put_quant(clip.clip_time);
      put_quant(clip.weight);
    }
    digest.str(actor.pose_clip);
    put_quant(actor.pose_speed);
    put_int(actor.previous_pose);
    put_quant(actor.transition_delay);
    put_int(actor.visible ? 1 : 0);
    put_int(actor.speak_strref);
    digest.str(actor.speak_lipsync_set);
    digest.str(actor.speak_vo_bank);
  }
  return digest.value();
}

}  // namespace dao::world
