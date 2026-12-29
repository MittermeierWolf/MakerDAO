#include "dao/world/animation.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "dao/gff4/gff4.hpp"
#include "dao/hash/fnv1a.hpp"

namespace dao::world {

namespace {

// GFF4 field labels used by ANI V0.1.
constexpr std::uint32_t kAnimChannels = 0xFA5;
constexpr std::uint32_t kAnimName = 0xFA6;
constexpr std::uint32_t kAnimLength = 0xFA9;
constexpr std::uint32_t kAnimAdditive = 0xFAB;
constexpr std::uint32_t kChannelName = 0xFA0;
constexpr std::uint32_t kChannelKind = 0xFA1;
constexpr std::uint32_t kChannelTrack = 0xFA4;
constexpr std::uint32_t kFrameTime = 0xFC3;
constexpr std::uint32_t kFrameValue = 0xFC4;
constexpr std::uint32_t kAnimEventTime = 4016;
constexpr std::uint32_t kAnimEventId = 4017;
constexpr std::uint32_t kAnimEventTarget = 4018;
constexpr std::uint32_t kAnimEventString = 4019;
constexpr std::uint32_t kAnimEventList = 4020;

// sqrt(2) as a double literal so compile-time folding matches Python's
// runtime math.sqrt(2.0) exactly.
const double kSqrt2 = 1.4142135623730951;

[[nodiscard]] std::string strip_null(std::string text) {
  while (!text.empty() && text.back() == '\0') {
    text.pop_back();
  }
  return text;
}

[[nodiscard]] std::string lower(std::string_view text) {
  std::string result(text);
  for (char& ch : result) {
    if (ch >= 'A' && ch <= 'Z') {
      ch = static_cast<char>(ch - 'A' + 'a');
    }
  }
  return result;
}

void digest_u16(hash::Fnv1a64& digest, std::uint16_t value) {
  const std::byte bytes[2] = {static_cast<std::byte>(value & 0xFF),
                              static_cast<std::byte>((value >> 8) & 0xFF)};
  digest.add(std::span<const std::byte>(bytes, 2));
}

}  // namespace

// Insert the rebuilt (positive) dropped component at `index` and renormalise.
std::array<double, 4> rebuild_quat(int index, const std::array<double, 3>& ratios) {
  double remainder = 1.0;
  for (const double ratio : ratios) {
    remainder -= ratio * ratio;
  }
  const double dropped = remainder > 0.0 ? std::sqrt(remainder) : 0.0;
  std::array<double, 4> components{0.0, 0.0, 0.0, 0.0};
  int stored = 0;
  for (int slot = 0; slot < 4; ++slot) {
    components[slot] = (slot == index) ? dropped : ratios[stored++];
  }
  double length_sq = 0.0;
  for (const double component : components) {
    length_sq += component * component;
  }
  const double length = std::sqrt(length_sq);
  if (std::abs(length - 1.0) > 1e-6 && length > 0.0) {
    for (double& component : components) {
      component /= length;
    }
  }
  return components;
}

std::array<double, 4> decode_quat32(std::uint32_t value) {
  // Three 10-bit offset-binary fields, high to low (bits 22/12/2), scaled by
  // sqrt(2); the low two bits name the dropped component, rebuilt positive.
  const double scale = kSqrt2 * 511.0;
  const std::array<double, 3> ratios{
      (static_cast<double>((value >> 22) & 0x3FF) - 512.0) / scale,
      (static_cast<double>((value >> 12) & 0x3FF) - 512.0) / scale,
      (static_cast<double>((value >> 2) & 0x3FF) - 512.0) / scale};
  return rebuild_quat(static_cast<int>(value & 0x3), ratios);
}

std::array<double, 4> decode_quat64(std::uint64_t word) {
  // 21/21/20-bit fields, high to low (bits 43/22/2), same offset-binary scheme.
  const std::array<double, 3> ratios{
      (static_cast<double>((word >> 43) & 0x1FFFFF) - 1048576.0) / (kSqrt2 * 1048575.0),
      (static_cast<double>((word >> 22) & 0x1FFFFF) - 1048576.0) / (kSqrt2 * 1048575.0),
      (static_cast<double>((word >> 2) & 0xFFFFF) - 524288.0) / (kSqrt2 * 524287.0)};
  return rebuild_quat(static_cast<int>(word & 0x3), ratios);
}

std::array<double, 4> decode_quat48(int first, int second, int third) {
  // Three 16-bit parts; the dropped place is in the low bits of the first two.
  const double step = 2.0 / (kSqrt2 * 65535.0);
  const std::array<double, 3> ratios{
      (static_cast<double>(first & 0xFFFE) - 32767.5) * step,
      (static_cast<double>(second & 0xFFFE) - 32767.5) * step,
      (static_cast<double>(third) - 32767.5) * step};
  const int place = ((first & 1) << 1) | (second & 1);
  return rebuild_quat(place, ratios);
}

AnimationEvents parse_evt(std::span<const std::byte> data, std::string source) {
  const auto document = gff4::parse_gff4(data, source);
  if (!document.top_level) {
    throw AnimationError("missing .evt top-level struct");
  }
  const auto* list_field = document.top_level->get(kAnimEventList);
  if (list_field == nullptr || list_field->value.kind != gff4::ValueKind::list) {
    throw AnimationError("not a readable .evt document");
  }
  AnimationEvents result;
  for (const auto& entry : list_field->value.list) {
    if (entry.kind != gff4::ValueKind::struct_value || !entry.structure) {
      continue;
    }
    const auto& fields = *entry.structure;
    AnimEvent event;
    if (const auto* time_field = fields.get(kAnimEventTime); time_field != nullptr) {
      event.time = time_field->value.number;
    }
    if (const auto* id_field = fields.get(kAnimEventId); id_field != nullptr) {
      event.id = static_cast<std::int32_t>(id_field->value.integer);
    }
    if (const auto* target_field = fields.get(kAnimEventTarget); target_field != nullptr) {
      event.target = static_cast<std::int32_t>(target_field->value.integer);
    }
    if (const auto* value_field = fields.get(kAnimEventString); value_field != nullptr) {
      event.value = strip_null(value_field->value.text);
    }
    result.events.push_back(std::move(event));
  }
  hash::Fnv1a64 digest;
  digest.u32(static_cast<std::uint32_t>(result.events.size()));
  for (const auto& event : result.events) {
    digest.f64(event.time);
    digest.u32(static_cast<std::uint32_t>(event.id));
    digest.u32(static_cast<std::uint32_t>(event.target));
    digest.str(event.value);
  }
  result.digest = digest.value();
  return result;
}

double attack_impact_time(const AnimationEvents& events) {
  for (const auto& event : events.events) {
    if (event.id == 1) {
      return event.time;
    }
  }
  return -1.0;
}

Animation parse_ani(std::span<const std::byte> data, std::string source) {
  const auto document = gff4::parse_gff4(data, source);
  if (!document.top_level) {
    throw AnimationError("missing .ani top-level struct");
  }
  const auto& top = *document.top_level;
  const auto* length_field = top.get(kAnimLength);
  const auto* channels_field = top.get(kAnimChannels);
  if (length_field == nullptr || channels_field == nullptr) {
    throw AnimationError("not a readable .ani document");
  }
  Animation animation;
  animation.length = length_field->value.number;
  if (const auto* additive_field = top.get(kAnimAdditive); additive_field != nullptr) {
    animation.additive = additive_field->value.integer != 0;
  }
  if (const auto* name_field = top.get(kAnimName); name_field != nullptr) {
    animation.name = strip_null(name_field->value.text);
  }
  for (const auto& channel_value : channels_field->value.list) {
    if (channel_value.kind != gff4::ValueKind::struct_value || !channel_value.structure) {
      continue;
    }
    const auto& channel_struct = *channel_value.structure;
    AnimChannel channel;
    if (const auto* name_field = channel_struct.get(kChannelName); name_field != nullptr) {
      channel.name = strip_null(name_field->value.text);
    }
    const auto* kind_field = channel_struct.get(kChannelKind);
    const std::int64_t kind_value = kind_field != nullptr ? kind_field->value.integer : 0;
    int rotation_bits = 0;
    if (kind_value == 2) {
      channel.rotation = true;
      rotation_bits = 32;
    } else if (kind_value == 3) {
      channel.rotation = true;
      rotation_bits = 48;
    } else if (kind_value == 4) {
      channel.rotation = true;
      rotation_bits = 64;
    } else if (kind_value == 6) {
      channel.rotation = false;
    } else {
      throw UnsupportedAnimation(channel.name + ": unknown channel kind " +
                                 std::to_string(kind_value));
    }
    const auto* track_field = channel_struct.get(kChannelTrack);
    if (track_field == nullptr || track_field->value.kind != gff4::ValueKind::struct_value ||
        !track_field->value.structure || track_field->value.structure->fields.empty()) {
      throw AnimationError("channel track is missing");
    }
    const auto& list_struct = *track_field->value.structure->fields.front().value.structure;
    const auto* frames_field = list_struct.get(kChannelTrack);
    if (frames_field == nullptr || frames_field->value.kind != gff4::ValueKind::list) {
      throw AnimationError("channel frame list is malformed");
    }
    for (const auto& frame_value : frames_field->value.list) {
      if (frame_value.kind != gff4::ValueKind::struct_value || !frame_value.structure) {
        continue;
      }
      const auto& frame = *frame_value.structure;
      AnimKeyframe keyframe;
      const auto* time_field = frame.get(kFrameTime);
      if (time_field == nullptr) {
        throw AnimationError("frame has no time");
      }
      keyframe.raw_time = static_cast<std::uint16_t>(time_field->value.integer);
      keyframe.time = static_cast<double>(keyframe.raw_time) / 65535.0 * animation.length;
      if (channel.rotation) {
        const auto* value_field = frame.get(kFrameValue);
        if (value_field == nullptr) {
          throw AnimationError("rotation frame has no value");
        }
        if (rotation_bits == 64) {
          keyframe.value = decode_quat64(static_cast<std::uint64_t>(value_field->value.integer));
        } else if (rotation_bits == 48) {
          const auto* second = frame.get(kFrameValue + 1);
          const auto* third = frame.get(kFrameValue + 2);
          if (second == nullptr || third == nullptr) {
            throw AnimationError("48-bit rotation frame has too few values");
          }
          keyframe.value = decode_quat48(static_cast<int>(value_field->value.integer),
                                         static_cast<int>(second->value.integer),
                                         static_cast<int>(third->value.integer));
        } else {
          keyframe.value = decode_quat32(static_cast<std::uint32_t>(value_field->value.integer));
        }
      } else {
        for (int component = 0; component < 3; ++component) {
          const auto* value_field = frame.get(kFrameValue + static_cast<std::uint32_t>(component));
          if (value_field == nullptr) {
            throw AnimationError("translation frame has no value");
          }
          keyframe.value[component] = value_field->value.number;
        }
      }
      channel.keyframes.push_back(keyframe);
    }
    animation.channels.push_back(std::move(channel));
  }

  hash::Fnv1a64 digest;
  digest.str(animation.name);
  digest.f64(animation.length);
  digest.u32(static_cast<std::uint32_t>(animation.channels.size()));
  for (const auto& channel : animation.channels) {
    digest.str(channel.name);
    digest.str(channel.rotation ? "rotation" : "translation");
    digest.u32(static_cast<std::uint32_t>(channel.keyframes.size()));
    const std::size_t components = channel.rotation ? 4 : 3;
    for (const auto& keyframe : channel.keyframes) {
      digest_u16(digest, keyframe.raw_time);
      for (std::size_t component = 0; component < components; ++component) {
        digest.f64(keyframe.value[component]);
      }
    }
  }
  animation.digest = digest.value();
  return animation;
}

Animation read_ani(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw AnimationError("cannot open .ani file: " + path.string());
  }
  const std::vector<char> buffer((std::istreambuf_iterator<char>(stream)),
                                 std::istreambuf_iterator<char>());
  std::vector<std::byte> bytes(buffer.size());
  if (!buffer.empty()) {
    std::memcpy(bytes.data(), buffer.data(), buffer.size());
  }
  return parse_ani(bytes, path.string());
}

namespace {

[[nodiscard]] std::array<double, 4> interpolate(const AnimKeyframe& first,
                                                const AnimKeyframe& second, double alpha,
                                                bool rotation) {
  if (rotation) {
    double dot = 0.0;
    for (int component = 0; component < 4; ++component) {
      dot += first.value[component] * second.value[component];
    }
    const double sign = dot < 0.0 ? -1.0 : 1.0;
    std::array<double, 4> blended{};
    double norm = 0.0;
    for (int component = 0; component < 4; ++component) {
      const double target = sign * second.value[component];
      blended[component] = first.value[component] + (target - first.value[component]) * alpha;
      norm += blended[component] * blended[component];
    }
    norm = std::sqrt(norm);
    if (norm > 0.0) {
      for (double& component : blended) {
        component /= norm;
      }
      return blended;
    }
    return first.value;
  }
  std::array<double, 4> blended{};
  for (int component = 0; component < 3; ++component) {
    blended[component] = first.value[component] +
                         (second.value[component] - first.value[component]) * alpha;
  }
  return blended;
}

}  // namespace

std::array<double, 4> sample_channel(const AnimChannel& channel, double t) {
  const auto& keyframes = channel.keyframes;
  if (keyframes.empty()) {
    throw AnimationError("channel has no keyframes");
  }
  if (t <= keyframes.front().time) {
    return keyframes.front().value;
  }
  if (t >= keyframes.back().time) {
    return keyframes.back().value;
  }
  for (std::size_t index = 0; index + 1 < keyframes.size(); ++index) {
    const auto& first = keyframes[index];
    const auto& second = keyframes[index + 1];
    if (first.time <= t && t <= second.time) {
      const double span = second.time - first.time;
      const double alpha = span <= 0.0 ? 0.0 : (t - first.time) / span;
      return interpolate(first, second, alpha, channel.rotation);
    }
  }
  return keyframes.back().value;
}

std::string channel_node_name(std::string_view channel_name) {
  for (const std::string_view suffix : {"_rotation", "_translation"}) {
    if (channel_name.size() >= suffix.size() &&
        channel_name.substr(channel_name.size() - suffix.size()) == suffix) {
      return std::string(channel_name.substr(0, channel_name.size() - suffix.size()));
    }
  }
  return std::string(channel_name);
}

namespace {

[[nodiscard]] std::array<double, 4> rotation_quat(const physics::Pose& pose) {
  const double m00 = pose[0], m01 = pose[1], m02 = pose[2];
  const double m10 = pose[3], m11 = pose[4], m12 = pose[5];
  const double m20 = pose[6], m21 = pose[7], m22 = pose[8];
  const double trace = m00 + m11 + m22;
  std::array<double, 4> quat{};
  if (trace > 0.0) {
    const double s = std::sqrt(trace + 1.0) * 2.0;
    quat = {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25 * s};
  } else if (m00 > m11 && m00 > m22) {
    const double s = std::sqrt(1.0 + m00 - m11 - m22) * 2.0;
    quat = {0.25 * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
  } else if (m11 > m22) {
    const double s = std::sqrt(1.0 + m11 - m00 - m22) * 2.0;
    quat = {(m01 + m10) / s, 0.25 * s, (m12 + m21) / s, (m02 - m20) / s};
  } else {
    const double s = std::sqrt(1.0 + m22 - m00 - m11) * 2.0;
    quat = {(m02 + m20) / s, (m12 + m21) / s, 0.25 * s, (m10 - m01) / s};
  }
  const double length = std::sqrt(quat[0] * quat[0] + quat[1] * quat[1] +
                                  quat[2] * quat[2] + quat[3] * quat[3]);
  if (length > 0.0) {
    for (double& component : quat) {
      component /= length;
    }
  }
  return quat;
}

[[nodiscard]] std::array<double, 4> slerp_quat(std::array<double, 4> first,
                                              std::array<double, 4> second, double alpha) {
  double dot = first[0] * second[0] + first[1] * second[1] + first[2] * second[2] +
               first[3] * second[3];
  if (dot < 0.0) {
    for (double& component : second) {
      component = -component;
    }
    dot = -dot;
  }
  if (dot > 0.9995) {
    std::array<double, 4> result{};
    for (int index = 0; index < 4; ++index) {
      result[index] = first[index] + alpha * (second[index] - first[index]);
    }
    const double length = std::sqrt(result[0] * result[0] + result[1] * result[1] +
                                    result[2] * result[2] + result[3] * result[3]);
    if (length > 0.0) {
      for (double& component : result) {
        component /= length;
      }
    }
    return result;
  }
  const double theta = std::acos(dot);
  const double sine = std::sin(theta);
  const double weight_first = std::sin((1.0 - alpha) * theta) / sine;
  const double weight_second = std::sin(alpha * theta) / sine;
  return {weight_first * first[0] + weight_second * second[0],
          weight_first * first[1] + weight_second * second[1],
          weight_first * first[2] + weight_second * second[2],
          weight_first * first[3] + weight_second * second[3]};
}

}  // namespace

std::vector<physics::Pose> blend_poses(std::span<const physics::Pose> first,
                                       std::span<const physics::Pose> second, double alpha) {
  if (alpha <= 0.0 || first.size() != second.size()) {
    return std::vector<physics::Pose>(first.begin(), first.end());
  }
  if (alpha >= 1.0) {
    return std::vector<physics::Pose>(second.begin(), second.end());
  }
  std::vector<physics::Pose> result;
  result.reserve(first.size());
  for (std::size_t index = 0; index < first.size(); ++index) {
    const auto rotation = slerp_quat(rotation_quat(first[index]), rotation_quat(second[index]),
                                     alpha);
    const std::array<double, 3> position{
        first[index][9] + alpha * (second[index][9] - first[index][9]),
        first[index][10] + alpha * (second[index][10] - first[index][10]),
        first[index][11] + alpha * (second[index][11] - first[index][11])};
    result.push_back(physics::pose_from(&position, &rotation));
  }
  return result;
}

std::vector<std::int32_t> bind_channel_nodes(const Animation& animation,
                                             const Skeleton& skeleton) {
  // ASCII case-insensitive views without the suffix; compare lengths first so
  // the O(channels * nodes) scan costs a few byte compares instead of two
  // std::string allocations per pair.
  const auto lower_char = [](char ch) {
    return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch;
  };
  const auto iequal = [&](std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
      return false;
    }
    for (std::size_t index = 0; index < a.size(); ++index) {
      if (lower_char(a[index]) != lower_char(b[index])) {
        return false;
      }
    }
    return true;
  };
  const auto node_view = [](std::string_view channel_name) -> std::string_view {
    for (std::string_view suffix : {"_rotation", "_translation"}) {
      if (channel_name.size() >= suffix.size() &&
          channel_name.substr(channel_name.size() - suffix.size()) == suffix) {
        return channel_name.substr(0, channel_name.size() - suffix.size());
      }
    }
    return channel_name;
  };
  std::vector<std::int32_t> nodes(animation.channels.size(), -1);
  for (std::size_t channel_index = 0; channel_index < animation.channels.size(); ++channel_index) {
    const std::string_view wanted = node_view(animation.channels[channel_index].name);
    for (std::size_t index = 0; index < skeleton.nodes.size(); ++index) {
      if (iequal(wanted, skeleton.nodes[index].name)) {
        nodes[channel_index] = static_cast<std::int32_t>(index);
        break;
      }
    }
  }
  return nodes;
}

void sample_poses_into(const Animation& animation, const Skeleton& skeleton, double t,
                       std::span<const std::int32_t> channel_nodes,
                       std::vector<physics::Pose>& out) {
  const auto& nodes = skeleton.nodes;
  const std::size_t node_count = nodes.size();
  // Scratch arrays live on the calling thread so repeated samples do not
  // allocate 3.3 KB per node per frame; out is resized in place instead of
  // returned fresh.
  thread_local std::vector<std::array<double, 4>> translations;
  thread_local std::vector<std::array<double, 4>> rotations;
  translations.resize(node_count);
  rotations.resize(node_count);
  for (std::size_t index = 0; index < node_count; ++index) {
    translations[index] = {nodes[index].translation[0], nodes[index].translation[1],
                           nodes[index].translation[2], 1.0};
    rotations[index] = {nodes[index].rotation[0], nodes[index].rotation[1], nodes[index].rotation[2],
                        nodes[index].rotation[3]};
  }
  const std::size_t channel_count =
      std::min(animation.channels.size(), channel_nodes.size());
  for (std::size_t channel_index = 0; channel_index < channel_count; ++channel_index) {
    const std::int32_t target = channel_nodes[channel_index];
    if (target < 0) {
      continue;
    }
    const auto index = static_cast<std::size_t>(target);
    if (index >= node_count) {
      continue;
    }
    const auto& channel = animation.channels[channel_index];
    const auto value = sample_channel(channel, t);
    if (channel.rotation) {
      rotations[index] = value;
    } else {
      // Translation channels are offsets from the bind translation: the
      // humanoid root sits about a metre above the feet in bind, so replacing
      // its translation drops the whole body through the floor.
      translations[index] = {nodes[index].translation[0] + value[0],
                             nodes[index].translation[1] + value[1],
                             nodes[index].translation[2] + value[2], 1.0};
    }
  }
  out.resize(node_count);
  for (std::size_t index = 0; index < node_count; ++index) {
    const std::array<double, 3> position{translations[index][0], translations[index][1],
                                         translations[index][2]};
    const std::array<double, 4> orientation{rotations[index][0], rotations[index][1],
                                            rotations[index][2], rotations[index][3]};
    out[index] = physics::pose_from(&position, &orientation);
  }
}

void sample_overlay_poses_into(const Animation& animation, const Skeleton& skeleton, double t,
                               std::span<const std::int32_t> channel_nodes,
                               std::span<const physics::Pose> base,
                               std::vector<physics::Pose>& out) {
  if (base.size() != skeleton.nodes.size()) {
    out.assign(base.begin(), base.end());
    return;
  }
  out.resize(base.size());
  for (std::size_t index = 0; index < base.size(); ++index) {
    out[index] = base[index];
  }
  const std::size_t channel_count =
      std::min(animation.channels.size(), channel_nodes.size());
  for (std::size_t channel_index = 0; channel_index < channel_count; ++channel_index) {
    const std::int32_t target = channel_nodes[channel_index];
    if (target < 0 || static_cast<std::size_t>(target) >= out.size()) {
      continue;
    }
    const auto index = static_cast<std::size_t>(target);
    const auto& channel = animation.channels[channel_index];
    const auto value = sample_channel(channel, t);
    if (channel.rotation) {
      const std::array<double, 3> position{out[index][9], out[index][10], out[index][11]};
      out[index] = physics::pose_from(&position, &value);
    } else {
      out[index][9] += value[0];
      out[index][10] += value[1];
      out[index][11] += value[2];
    }
  }
}

std::vector<physics::Pose> sample_poses(const Animation& animation, const Skeleton& skeleton,
                                        double t) {
  const auto channel_nodes = bind_channel_nodes(animation, skeleton);
  std::vector<physics::Pose> poses;
  sample_poses_into(animation, skeleton, t, channel_nodes, poses);
  return poses;
}

}  // namespace dao::world
