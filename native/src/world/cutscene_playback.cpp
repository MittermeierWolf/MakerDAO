#include "dao/world/cutscene_playback.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <exception>
#include <limits>
#include <sstream>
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
constexpr int kActionOrientationFollowsCurve = 39;
constexpr int kActionFrameBufferEffect = 19;
constexpr int kActionSpeakLine = 23;
constexpr int kActionHeadtracking = 28;
constexpr int kActionChangeVisibility = 32;
constexpr int kActionJumpToCamera = 24;
constexpr int kActionJumpToPlace = 25;
constexpr int kActionSnapToWalkmesh = 38;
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

Vec3 sub3(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }

Vec4 quat_conjugate(const Vec4& q) { return {-q[0], -q[1], -q[2], q[3]}; }

Vec3 snap_to_walkmesh(const GroundHeightQuery& ground_height, const Vec3& position) {
  if (!ground_height) {
    return position;
  }
  auto height = ground_height(position[0], position[1], position[2] + 2.0);
  if (!height) {
    height = ground_height(position[0], position[1], position[2] + 100000.0);
  }
  if (!height) {
    return position;
  }
  return {position[0], position[1], *height};
}

Vec4 axis_angle_radians(const Vec3& axis, double radians) {
  const double half = radians * 0.5;
  const double s = std::sin(half);
  return {axis[0] * s, axis[1] * s, axis[2] * s, std::cos(half)};
}

Vec3 stage_place_position(const Stage* stage, const std::string& tag) {
  const StagePlace* place = stage != nullptr ? stage->find_place(tag) : nullptr;
  return place != nullptr ? place->position : Vec3{0.0, 0.0, 0.0};
}

const CutActor* find_actor_jumped_to_place(const CutScene& scene, const std::string& tag,
                                           double time) {
  double best = 0.0;
  const CutActor* result = nullptr;
  for (const auto& actor : scene.actors) {
    for (const auto& track : actor.tracks) {
      if (track.type_id == kActionJumpToPlace && track.target == tag &&
          time >= track.start && track.end >= best) {
        best = track.end;
        result = &actor;
      }
    }
  }
  return result;
}

double ground_delta(const Stage* stage, const StagePlacement& placement,
                    const std::string& tag, const GroundHeightQuery& ground_height) {
  if (!ground_height) {
    return 0.0;
  }
  const Vec3 local = stage_place_position(stage, tag);
  const Vec3 world = add3(placement.position, quat_rotate(placement.orientation, local));
  const Vec3 snapped = snap_to_walkmesh(ground_height, world);
  return snapped[2] - world[2];
}

struct CameraLookResult {
  Vec3 position{0.0, 0.0, 0.0};
  Vec4 orientation{0.0, 0.0, 0.0, 1.0};
  bool modified = false;
};

CameraLookResult apply_camera_look_at(const CutScene& scene, const Stage* stage,
                                      const StagePlacement& placement,
                                      const CutTrack& track, const StageCamera& rig,
                                      const Vec3& world_pos, const Vec4& world_ori,
                                      const GroundHeightQuery& ground_height,
                                      const ActorHeightQuery& actor_height) {
  CameraLookResult result;
  result.position = world_pos;
  result.orientation = world_ori;
  const auto height_of = [&actor_height](const CutActor& actor) {
    return actor_height ? actor_height(actor) : 1.75;
  };
  const int look_type = rig.looking_at_type;
  const double start = track.start;
  if (look_type == 2) {
    const CutActor* target = find_actor_jumped_to_place(scene, rig.looking_at_primary, start);
    const CutActor* source = find_actor_jumped_to_place(scene, rig.looking_from, start);
    if (target == nullptr || source == nullptr) {
      return result;
    }
    const double target_ground =
        ground_delta(stage, placement, rig.looking_at_primary, ground_height);
    const double source_ground =
        ground_delta(stage, placement, rig.looking_from, ground_height);
    const Vec3 target_place = stage_place_position(stage, rig.looking_at_primary);
    const Vec3 source_place = stage_place_position(stage, rig.looking_from);
    const Vec3 target_world =
        add3(placement.position, quat_rotate(placement.orientation, target_place));
    const Vec3 source_world =
        add3(placement.position, quat_rotate(placement.orientation, source_place));
    double dz = world_pos[2] - source_world[2];
    const Vec3 to_target = sub3(target_world, world_pos);
    const double ratio = height_of(*source) / 1.75;
    const double product = dz * ratio;
    dz = (product - dz) + source_ground;
    const Vec3 y_axis = quat_rotate(world_ori, Vec3{0.0, 1.0, 0.0});
    const double denominator =
        y_axis[0] * y_axis[0] + y_axis[1] * y_axis[1] + y_axis[2] * y_axis[2];
    Vec3 projected{0.0, 0.0, 0.0};
    if (denominator != 0.0) {
      const double factor =
          (to_target[0] * y_axis[0] + to_target[1] * y_axis[1] + to_target[2] * y_axis[2]) /
          denominator;
      projected = {y_axis[0] * factor, y_axis[1] * factor, y_axis[2] * factor};
    }
    const double target_offset = height_of(*target) - 1.75 + target_ground;
    const double delta = target_offset - dz;
    const double distance = std::hypot(projected[0], projected[1]);
    double angle = 0.0;
    if (distance > 0.0) {
      angle = std::atan(delta / distance);
    } else if (delta > 0.0) {
      angle = 3.14159265358979323846 * 0.5;
    } else if (delta < 0.0) {
      angle = -3.14159265358979323846 * 0.5;
    }
    const Vec3 x_axis = quat_rotate(world_ori, Vec3{1.0, 0.0, 0.0});
    const Vec4 pitch = axis_angle_radians(x_axis, angle);
    result.orientation = quat_mul(pitch, world_ori);
    result.position = {world_pos[0], world_pos[1], world_pos[2] + dz};
    result.modified = true;
    return result;
  }
  if (look_type == 1 || look_type == 3) {
    double total = 0.0;
    int count = 0;
    const std::string& primary = rig.looking_at_primary;
    const CutActor* primary_actor = find_actor_jumped_to_place(scene, primary, start);
    if (primary_actor != nullptr) {
      total = ground_delta(stage, placement, primary, ground_height) + total;
      if (look_type == 1) {
        total = height_of(*primary_actor) - 1.75 + total;
      }
      count = 1;
    }
    std::stringstream tokens(rig.looking_at_secondary);
    std::string secondary;
    while (tokens >> secondary) {
      const CutActor* found = find_actor_jumped_to_place(scene, secondary, start);
      if (found != nullptr) {
        total = ground_delta(stage, placement, secondary, ground_height) + total;
        if (look_type == 1) {
          total = height_of(*found) - 1.75 + total;
        }
        ++count;
      }
    }
    if (count == 0) {
      return result;
    }
    result.position = {world_pos[0], world_pos[1], world_pos[2] + total / count};
    result.modified = true;
    return result;
  }
  return result;
}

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

const StageCamera* stage_camera_rig(const CutScene& scene, const Stage* stage,
                                    const CutTrack& track) {
  if (stage == nullptr) {
    return nullptr;
  }
  if (track.camera_henchman != 0) {
    std::string name;
    const std::string wanted = lower_ascii(scene.henchman_tag);
    if (!wanted.empty()) {
      for (const auto& other : scene.actors) {
        const std::string tag = lower_ascii(other.tag);
        const auto colon = tag.find(':');
        const std::string suffix = colon == std::string::npos ? tag : tag.substr(colon + 1);
        if (tag == wanted || suffix == wanted) {
          for (const auto& other_track : other.tracks) {
            if (other_track.type_id == kActionJumpToPlace) {
              const StagePlace* place = stage->find_place(other_track.target);
              if (place != nullptr) {
                name = place->default_camera;
              }
              break;
            }
          }
          break;
        }
      }
    }
    return name.empty() ? nullptr : stage->find_camera(name);
  }
  if (track.camera_default != 0) {
    const StagePlace* place = stage->find_place(track.target);
    if (place == nullptr || place->default_camera.empty()) {
      return nullptr;
    }
    return stage->find_camera(place->default_camera);
  }
  return stage->find_camera(track.target);
}

Vec4 look_at_orientation(const Vec3& position, const Vec3& target) {
  const double dx = target[0] - position[0];
  const double dy = target[1] - position[1];
  const double angle = std::atan2(-dx, dy) * (180.0 / 3.14159) * 0.017453279346227646;
  const double half = angle * 0.5;
  return {0.0, 0.0, std::sin(half), std::cos(half)};
}

struct PlacementSample {
  Vec3 position{0.0, 0.0, 0.0};
  Vec4 orientation{0.0, 0.0, 0.0, 1.0};
  const CutTrack* placement_track = nullptr;
};

PlacementSample actor_placement(const CutScene& scene, const CutActor& actor,
                                const Stage* stage, double t) {
  const CutTrack* placement_track = nullptr;
  for (const auto& track : actor.tracks) {
    if ((track.type_id == kActionJumpToPlace || track.type_id == kActionJumpToCamera) &&
        active_at(track, t)) {
      placement_track = &track;
    }
  }
  Vec3 pos{actor.origin_pos[0], actor.origin_pos[1], actor.origin_pos[2]};
  Vec4 ori{actor.origin_ori[0], actor.origin_ori[1], actor.origin_ori[2], actor.origin_ori[3]};
  if (placement_track != nullptr) {
    if (placement_track->type_id == kActionJumpToPlace) {
      const StagePlace* place =
          stage != nullptr ? stage->find_place(placement_track->target) : nullptr;
      if (place != nullptr) {
        pos = place->position;
        ori = place->orientation;
        if (!placement_track->look_at.empty() && stage != nullptr) {
          const StagePlace* look = stage->find_place(placement_track->look_at);
          if (look != nullptr) {
            ori = look_at_orientation(pos, look->position);
          }
        }
      } else {
        pos = {0.0, 0.0, 0.0};
        ori = {0.0, 0.0, 0.0, 1.0};
      }
    } else {
      const StageCamera* rig = stage_camera_rig(scene, stage, *placement_track);
      if (rig != nullptr) {
        pos = rig->position;
        ori = rig->orientation;
      } else {
        pos = {0.0, 0.0, 0.0};
        ori = {0.0, 0.0, 0.0, 1.0};
      }
    }
  } else {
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
  // ActionMoveSpline records travelSlope = SlopeAt(curve 0..2) and
  // ActionOrientationFollowsCurve (category 13) turns the stage-local
  // orientation to ToAngle(travelSlope).
  Vec3 travel_slope{0.0, 0.0, 0.0};
  for (const auto& track : actor.tracks) {
    if (track.type_id != kActionMoveSpline || track.start > t + kTimeEpsilon) {
      continue;
    }
    if (!active_at(track, t) && track.end >= t) {
      continue;
    }
    const double sample_time = std::min(std::max(t, track.start), track.end);
    Vec3 slope{0.0, 0.0, 0.0};
    for (std::size_t i = 0; i < 3 && i < track.curves.size(); ++i) {
      slope[i] = static_cast<double>(curve_slope_at(track.curves[i], sample_time));
    }
    travel_slope = slope;
  }
  for (const auto& track : actor.tracks) {
    if (track.type_id == kActionOrientationFollowsCurve && active_at(track, t)) {
      const double angle = std::atan2(-travel_slope[0], travel_slope[1]) * (180.0 / 3.14159);
      ori = yaw_pitch_roll(angle, 0.0, 0.0);
    }
  }
  PlacementSample result;
  result.position = pos;
  result.orientation = ori;
  result.placement_track = placement_track;
  return result;
}

struct MsvcRand {
  std::uint32_t state = 1;

  void srand(unsigned int seed) { state = seed; }
  int rand() {
    state = state * 214013U + 2531011U;
    return static_cast<int>((state >> 16) & 0x7FFFU);
  }
  std::vector<double> fill(int count) {
    std::vector<double> values(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
      values[static_cast<std::size_t>(i)] = static_cast<double>(rand()) / (32767.0 * 0.5) - 1.0;
    }
    return values;
  }
};

double shake_cosine(double a, double b, double x) {
  const double radians = x * 3.14159265;
  const double f = (1.0 - std::cos(radians)) * 0.5;
  return f * b + a * (1.0 - f);
}

std::vector<double> shake_gaussian_smooth(int count, int width, const std::vector<double>& noise) {
  std::vector<double> out(static_cast<std::size_t>(count), 0.0);
  const double window_radius = width * 0.01;
  const int sample_count = width * 2;
  for (int i = 0; i < count; ++i) {
    const int window_end = i + width * 2;
    double total = 0.0;
    int j = i;
    int k = width;
    while (j < window_end) {
      const double offset = k * 0.01;
      const double normalized = offset / window_radius;
      const double weight = std::exp(-(normalized * normalized));
      total += weight * noise[static_cast<std::size_t>(j)];
      --k;
      ++j;
    }
    out[static_cast<std::size_t>(i)] = total / sample_count;
  }
  return out;
}

std::vector<double> shake_make_octave_noise(unsigned int seed, double frequency, bool correlated,
                                            double persistence, int octaves, double duration,
                                            int count) {
  MsvcRand rng;
  rng.srand(seed);
  std::vector<unsigned int> seeds(static_cast<std::size_t>(octaves + 1));
  for (int i = 0; i <= octaves; ++i) {
    seeds[static_cast<std::size_t>(i)] = static_cast<unsigned int>(rng.rand());
  }
  std::vector<double> table(static_cast<std::size_t>(count), 0.0);
  for (int k = 0; k <= octaves; ++k) {
    rng.srand(seeds[static_cast<std::size_t>(k)]);
    const double freq = frequency * std::pow(2.0, k);
    const double amp = std::pow(persistence, k);
    const double step = 1.0 / freq;
    const int n = static_cast<int>(duration / step) + 2;
    auto out = rng.fill(n);
    if (correlated) {
      const auto copy = out;
      for (int j = 1; j < n - 1; ++j) {
        out[static_cast<std::size_t>(j)] = copy[static_cast<std::size_t>(j - 1)] * 0.25 +
                                           copy[static_cast<std::size_t>(j)] * 0.5 +
                                           copy[static_cast<std::size_t>(j + 1)] * 0.25;
      }
      out[0] = copy[0] * 0.75 + copy[1] * 0.25;
      out[static_cast<std::size_t>(n - 1)] =
          copy[static_cast<std::size_t>(n - 2)] * 0.25 + copy[static_cast<std::size_t>(n - 1)] * 0.75;
    }
    for (int j = 0; j < count; ++j) {
      const double t = j * 0.01;
      int idx = static_cast<int>(t / step);
      if (idx + 1 >= n) {
        idx = std::max(0, n - 2);
      }
      table[static_cast<std::size_t>(j)] +=
          amp * shake_cosine(out[static_cast<std::size_t>(idx)],
                             out[static_cast<std::size_t>(idx + 1)], (t - idx * step) / step);
    }
  }
  return table;
}

std::vector<double> shake_make_noise(const CutTrack& track) {
  const double duration = track.end - track.start;
  const int n = 1 - static_cast<int>(duration / -0.01);
  const bool correlated = track.noise_correlated != 0;
  std::vector<double> out;
  if (track.noise_type == 1) {
    out = shake_make_octave_noise(static_cast<unsigned int>(track.noise_seed), track.noise_frequency,
                                  correlated, 0.0, 0, duration, n);
  } else if (track.noise_type == 2) {
    const double samples_per_cycle = 1.0 / (track.noise_frequency * 0.01);
    int octaves = static_cast<int>(std::log(samples_per_cycle) / std::log(2.0)) + 1;
    octaves = std::min(100, std::max(3, octaves));
    out = shake_make_octave_noise(static_cast<unsigned int>(track.noise_seed), track.noise_frequency,
                                  correlated, track.noise_roughness, octaves, duration, n);
  } else {
    MsvcRand rng;
    rng.srand(static_cast<unsigned int>(track.noise_seed));
    if (!correlated) {
      out = rng.fill(n);
    } else {
      int width = static_cast<int>(1.0 / (track.noise_frequency * 0.01));
      if (width <= 1) {
        width = 1;
      }
      const auto noise = rng.fill(n + width * 2);
      out = shake_gaussian_smooth(n, width, noise);
    }
  }
  if (track.ramp_in > 0.001) {
    for (int i = 0; i < n; ++i) {
      const double time = i * 0.01;
      if (time < track.ramp_in) {
        out[static_cast<std::size_t>(i)] *= time / track.ramp_in;
      } else {
        break;
      }
    }
  }
  if (track.ramp_out > 0.001) {
    for (int i = n - 1; i >= 0; --i) {
      const double time = i * 0.01;
      if (time > duration - track.ramp_out) {
        out[static_cast<std::size_t>(i)] *= (duration - time) / track.ramp_out;
      } else {
        break;
      }
    }
  }
  return out;
}

std::optional<Vec3> shake_delta(const CutTrack& track, double t) {
  if (track.type_id != 20 || (track.shake_type != 1 && track.shake_type != 2) ||
      !active_at(track, t) || track.curves.size() < 3) {
    return std::nullopt;
  }
  const auto base = shake_make_noise(track);
  if (base.empty()) {
    return std::nullopt;
  }
  std::vector<double> tables[3];
  for (int curve_index = 0; curve_index < 3; ++curve_index) {
    const auto& curve = track.curves[static_cast<std::size_t>(curve_index)];
    tables[curve_index].resize(base.size());
    for (std::size_t j = 0; j < base.size(); ++j) {
      tables[curve_index][j] =
          base[j] * static_cast<double>(curve_value_at(curve, static_cast<double>(j) * 0.01));
    }
  }
  const int count = static_cast<int>(base.size());
  int index = static_cast<int>((t - track.start) / 0.01);
  index = std::max(0, std::min(count - 1, index));
  return Vec3{tables[0][static_cast<std::size_t>(index)],
              tables[1][static_cast<std::size_t>(index)],
              tables[2][static_cast<std::size_t>(index)]};
}

std::pair<Vec3, Vec4> apply_shake(const CutActor& actor, double t, Vec3 pos, Vec4 ori,
                                  const Vec4& stage_orientation) {
  for (const auto& track : actor.tracks) {
    if (track.type_id != 20 || (track.shake_type != 1 && track.shake_type != 2)) {
      continue;
    }
    const auto delta = shake_delta(track, t);
    if (!delta) {
      continue;
    }
    if (track.shake_type == 1) {
      ori = quat_mul(ori, yaw_pitch_roll((*delta)[0], (*delta)[1], (*delta)[2]));
    } else {
      pos = add3(pos, quat_rotate(stage_orientation, *delta));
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

bool clip_is_additive_name(const std::string& clip) {
  const std::string lowered = lower_ascii(clip);
  return lowered.find(".f_") != std::string::npos ||
         lowered.rfind("mh_o.", 0) == 0;
}

std::vector<const CutTrack*> animation_tracks(const CutActor& actor) {
  std::vector<const CutTrack*> tracks;
  for (const auto& track : actor.tracks) {
    if (track.type_id == kActionAnimation && !track.clip.empty()) {
      tracks.push_back(&track);
    }
  }
  return tracks;
}

bool clip_record_removed(const CutTrack& track, double t,
                         const std::vector<const CutTrack*>& tracks) {
  for (const CutTrack* other : tracks) {
    if (other == &track) {
      continue;
    }
    if (clip_is_additive_name(other->clip)) {
      continue;
    }
    if (other->start <= t + kTimeEpsilon && other->end > track.end) {
      return true;
    }
  }
  return false;
}

std::vector<ClipSample> actor_clips(const CutActor& actor, double t) {
  std::vector<ClipSample> clips;
  const std::vector<const CutTrack*> tracks = animation_tracks(actor);
  for (std::size_t track_index = 0; track_index < actor.tracks.size(); ++track_index) {
    const auto& track = actor.tracks[track_index];
    if (track.type_id != kActionAnimation || track.clip.empty()) {
      continue;
    }
    // ActionPlayAnimation::Update runs while start <= t <= stop, but its clip
    // record remains in the actor's animation tree afterwards:
    // - zero-duration (Start == Stop) base tracks are seeded at tLocal = 0 and
    //   hold frame 0 (offset) until a later non-additive action removes them;
    // - finite tracks hold the last clamped sample (Stop - 0.001) until a later
    //   non-additive action removes them (RemoveAnimationsNotCovering).
    const bool zero_duration = track.end == track.start;
    if (t + kTimeEpsilon < track.start) {
      continue;
    }
    double local = 0.0;
    double weight_time = track.start;
    if (zero_duration) {
      if (t > track.start + kTimeEpsilon &&
          clip_record_removed(track, t, tracks)) {
        continue;
      }
      local = 0.0;
      weight_time = track.start;
    } else if (track.start <= t + kTimeEpsilon && track.end >= t - kTimeEpsilon) {
      local = t - track.start;
      const double duration = track.end - track.start;
      const double last = duration - 0.001;
      if (last < local) {
        local = last;
      }
      if (local < 0.0) {
        local = 0.0;
      }
      weight_time = t;
    } else {
      if (clip_record_removed(track, t, tracks)) {
        continue;
      }
      local = track.end - track.start - 0.001;
      if (local < 0.0) {
        local = 0.0;
      }
      weight_time = track.end;
    }
    const double clip_time = track.speed * local + track.offset;
    double weight = curve_or(track, 0, weight_time, 100.0) / 100.0;
    weight = std::max(0.0, std::min(1.0, weight));
    if (weight <= 0.0) {
      continue;
    }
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
                               const StagePlacement& placement,
                               const GroundHeightQuery& ground_height,
                               const ActorHeightQuery& actor_height,
                               const std::array<double, 3>& conversation_turn_offset) {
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
  Vec3 conversation_out{0.0, 0.0, 0.0};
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
    std::optional<HeadtrackSample> headtrack;
    for (const auto& track : actor.tracks) {
      if (track.type_id == kActionHeadtracking && active_at(track, t)) {
        HeadtrackSample value;
        value.target_actor_id = track.headtrack_target;
        value.turn_speed = track.headtrack_speed;
        value.realign_start = track.headtrack_realign_start != 0;
        value.realign_cont = track.headtrack_realign_cont != 0;
        headtrack = value;
      }
    }
    const PlacementSample placed = actor_placement(scene, actor, stage, t);
    Vec3 local_pos = placed.position;
    Vec4 local_ori = placed.orientation;
    Vec3 world_pos = add3(placement.position, quat_rotate(placement.orientation, local_pos));
    Vec4 world_ori = quat_mul(placement.orientation, local_ori);
    if (placed.placement_track != nullptr &&
        placed.placement_track->type_id == kActionJumpToPlace && ground_height) {
      const Vec3 snapped = snap_to_walkmesh(ground_height, world_pos);
      if (snapped != world_pos) {
        local_pos = quat_rotate(quat_conjugate(placement.orientation),
                                sub3(snapped, placement.position));
        world_pos = snapped;
      }
    }
    if (placed.placement_track != nullptr &&
        placed.placement_track->type_id == kActionJumpToCamera) {
      const StageCamera* rig = stage_camera_rig(scene, stage, *placed.placement_track);
      if (rig != nullptr) {
        const CameraLookResult look = apply_camera_look_at(
            scene, stage, placement, *placed.placement_track, *rig, world_pos, world_ori,
            ground_height, actor_height);
        if (look.modified) {
          world_pos = look.position;
          world_ori = look.orientation;
          local_pos = quat_rotate(quat_conjugate(placement.orientation),
                                  sub3(world_pos, placement.position));
          local_ori = quat_mul(quat_conjugate(placement.orientation), world_ori);
        }
      }
    }
    const auto [gad_pos, gad_ori] = apply_gad(actor, t, local_pos, local_ori);
    world_pos = add3(placement.position, quat_rotate(placement.orientation, gad_pos));
    world_ori = quat_mul(placement.orientation, gad_ori);
    bool snap_active = false;
    for (const auto& track : actor.tracks) {
      if (track.type_id == kActionSnapToWalkmesh && active_at(track, t)) {
        snap_active = true;
        break;
      }
    }
    if (snap_active && ground_height) {
      world_pos = snap_to_walkmesh(ground_height, world_pos);
    }
    // Category 50 boundary: active camera actor applies the previous
    // conversation turn offset scaled by (1 - t/3) while t <= 3, then active
    // shake type-1 deltas are added to the conversation handoff offset.
    if (camera_id >= 0 && actor.index == camera_id) {
      conversation_out = Vec3{0.0, 0.0, 0.0};
      if (t <= 3.0) {
        const double scale = 1.0 - t / 3.0;
        const Vec3 offset{conversation_turn_offset[0] * scale,
                          conversation_turn_offset[1] * scale,
                          conversation_turn_offset[2] * scale};
        conversation_out = offset;
        if (offset[0] != 0.0 || offset[1] != 0.0 || offset[2] != 0.0) {
          world_ori = quat_mul(
              world_ori, yaw_pitch_roll(offset[0], offset[1], offset[2]));
        }
      }
      for (const auto& track : actor.tracks) {
        if (track.type_id == 20 && track.shake_type == 1) {
          const auto delta = shake_delta(track, t);
          if (delta) {
            conversation_out = add3(conversation_out, *delta);
          }
        }
      }
    }
    const auto [shake_pos, shake_ori] =
        apply_shake(actor, t, world_pos, world_ori, placement.orientation);
    world_pos = shake_pos;
    world_ori = shake_ori;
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
    out.headtrack = headtrack;
    result.actors.push_back(std::move(out));
    result.conversation_camera_turn_offset = conversation_out;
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
          const StageCamera* rig = stage_camera_rig(scene, stage, track);
          result.camera_fov = rig != nullptr ? rig->fov : 60.0;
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
  for (const double value : sample.conversation_camera_turn_offset) {
    put_quant(value);
  }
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
    put_int(actor.headtrack.has_value() ? 1 : 0);
    if (actor.headtrack) {
      put_int(actor.headtrack->target_actor_id);
      put_quant(actor.headtrack->turn_speed);
      put_int(actor.headtrack->realign_start ? 1 : 0);
      put_int(actor.headtrack->realign_cont ? 1 : 0);
    }
  }
  return digest.value();
}

}  // namespace dao::world
