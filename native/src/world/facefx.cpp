#include "dao/world/facefx.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

namespace dao::world {
namespace {

class Reader {
 public:
  explicit Reader(std::span<const std::byte> data) : data_(data) {}

  std::size_t position() const { return pos_; }
  std::size_t size() const { return data_.size(); }

  void need(std::size_t count) const {
    if (pos_ + count > data_.size()) {
      throw FaceFxError("truncated FaceFX archive at " + std::to_string(pos_) +
                        ": need " + std::to_string(count) + ", have " +
                        std::to_string(data_.size() - pos_));
    }
  }

  std::uint8_t u8() {
    need(1);
    return static_cast<std::uint8_t>(data_[pos_++]);
  }

  std::uint16_t u16() {
    need(2);
    std::uint16_t value = 0;
    std::memcpy(&value, data_.data() + pos_, 2);
    pos_ += 2;
    return value;
  }

  std::uint32_t u32() {
    need(4);
    std::uint32_t value = 0;
    std::memcpy(&value, data_.data() + pos_, 4);
    pos_ += 4;
    return value;
  }

  double f32() {
    need(4);
    float value = 0.0F;
    std::memcpy(&value, data_.data() + pos_, 4);
    pos_ += 4;
    return static_cast<double>(value);
  }

  std::string string() {
    const std::uint32_t length = u32();
    if (length > data_.size() - pos_) {
      throw FaceFxError("string length " + std::to_string(length) +
                        " runs past archive end at " + std::to_string(pos_));
    }
    std::string text(reinterpret_cast<const char*>(data_.data() + pos_), length);
    pos_ += length;
    return text;
  }

  std::array<double, 3> vec3() { return {f32(), f32(), f32()}; }
  FxQuat quat() {
    FxQuat value;
    value.w = f32();
    value.x = f32();
    value.y = f32();
    value.z = f32();
    return value;
  }

  std::string fxname() {
    const std::uint32_t index = u32();
    return index < names_.size() ? names_[index] : std::string();
  }

  FxBone read_bone() {
    FxBone bone;
    bone.name = fxname();
    bone.position = vec3();
    bone.rotation = quat();
    bone.scale = vec3();
    return bone;
  }

  FxAnim read_anim() {
    FxAnim anim;
    anim.name = fxname();
    const std::uint32_t anim_version = class_version("FxAnim");
    if (anim_version < 4) {
      u32();
    }
    const std::uint32_t curve_count = u32();
    anim.curves.resize(curve_count);
    for (std::uint32_t index = 0; index < curve_count; ++index) {
      anim.curves[index].name = fxname();
      anim.curves[index].interpolation_type = u32();
    }
    if (anim_version >= 6) {
      const std::uint32_t total = u32();
      if (total > 0) {
        need(static_cast<std::size_t>(total) * 16);
        std::vector<float> floats(static_cast<std::size_t>(total) * 4);
        std::memcpy(floats.data(), data_.data() + pos_, floats.size() * 4);
        pos_ += floats.size() * 4;
        const std::uint32_t count = u32();
        if (count != curve_count) {
          throw FaceFxError("FxAnim " + anim.name + ": " + std::to_string(count) +
                            " key counts for " + std::to_string(curve_count) + " curves");
        }
        need(static_cast<std::size_t>(count) * 4);
        std::vector<std::uint32_t> key_counts(count);
        std::memcpy(key_counts.data(), data_.data() + pos_, key_counts.size() * 4);
        pos_ += key_counts.size() * 4;
        std::size_t cursor = 0;
        for (std::uint32_t index = 0; index < curve_count; ++index) {
          const std::uint32_t keys = key_counts[index];
          auto& curve = anim.curves[index];
          curve.keys.resize(keys);
          for (std::uint32_t key = 0; key < keys; ++key) {
            curve.keys[key].time = static_cast<double>(floats[cursor]);
            curve.keys[key].value = static_cast<double>(floats[cursor + 1]);
            curve.keys[key].in_slope = static_cast<double>(floats[cursor + 2]);
            curve.keys[key].out_slope = static_cast<double>(floats[cursor + 3]);
            cursor += 4;
          }
        }
      }
    }
    if (anim_version < 5) {
      u16();
      u32();
    }
    anim.fade_in_time = f32();
    anim.fade_out_time = f32();
    if (anim_version >= 2) {
      const std::uint32_t value_count = u32();
      anim.values.reserve(value_count);
      for (std::uint32_t index = 0; index < value_count; ++index) {
        std::string name = fxname();
        anim.values.emplace_back(std::move(name), f32());
      }
    }
    if (anim_version >= 1) {
      anim.audio_asset_path = string();
      anim.audio_asset_name = string();
    }
    if (anim_version >= 3) {
      anim.audio_asset_index = u32();
    }
    bool have_key = false;
    double minimum = 0.0;
    double maximum = 0.0;
    for (const auto& curve : anim.curves) {
      for (const auto& key : curve.keys) {
        if (!have_key) {
          minimum = maximum = key.time;
          have_key = true;
        } else {
          minimum = std::min(minimum, key.time);
          maximum = std::max(maximum, key.time);
        }
      }
    }
    anim.start_time = have_key ? minimum : 0.0;
    anim.end_time = have_key ? maximum : 1.0;
    return anim;
  }

  void open_archive() {
    if (data_.size() < 4) {
      throw FaceFxError("short FaceFX archive");
    }
    const char tag0 = static_cast<char>(data_[0]);
    const char tag1 = static_cast<char>(data_[1]);
    const char tag2 = static_cast<char>(data_[2]);
    const char tag3 = static_cast<char>(data_[3]);
    const bool bio = tag0 == 'B' && tag1 == 'I' && tag2 == 'O' && tag3 == 'E';
    const bool face = tag0 == 'F' && tag1 == 'A' && tag2 == 'C' && tag3 == 'E';
    if (!bio && !face) {
      throw FaceFxError("not a FaceFX archive");
    }
    pos_ = 4;
    version_ = u32();
    if (version_ < 1700) {
      throw FaceFxError("unsupported FaceFX archive version " + std::to_string(version_));
    }
    std::uint32_t length = u32();
    need(length);
    pos_ += length;
    length = u32();
    need(length);
    pos_ += length;
    u32();
    const std::uint16_t directory_version = u16();
    if (directory_version < 1) {
      throw FaceFxError("unsupported FaceFX directory version " +
                        std::to_string(directory_version));
    }
    const std::uint32_t bucket_count = u32();
    for (std::uint32_t bucket = 0; bucket < bucket_count; ++bucket) {
      u32();
      const std::uint32_t entries = u32();
      for (std::uint32_t entry = 0; entry < entries; ++entry) {
        std::string name = string();
        class_versions_[name] = u16();
      }
    }
    const std::uint32_t name_count = u32();
    names_.reserve(name_count);
    for (std::uint32_t index = 0; index < name_count; ++index) {
      names_.push_back(string());
    }
    u32();
  }

  std::uint32_t class_version(const std::string& name) const {
    const auto found = class_versions_.find(name);
    return found == class_versions_.end() ? 0u : found->second;
  }

 private:
  std::span<const std::byte> data_;
  std::size_t pos_ = 0;
  std::uint32_t version_ = 0;
  std::map<std::string, std::uint32_t> class_versions_;
  std::vector<std::string> names_;
};

double apply_link_fn(const FxGraphLink& link, double x) {
  const auto& params = link.params;
  switch (link.link_fn_type) {
    case 1:
      if (params.size() == 2) return x * params[0] + params[1];
      if (params.size() == 1) return params[0] * x;
      return x;
    case 9:
      return params.empty() ? 0.0 : params[0];
    case 5:
      return -x;
    case 6:
      return x != 0.0 ? 1.0 / x : 0.0;
    case 10:
      if (params.size() == 4) {
        if ((params[3] > 0.0 && params[1] < x) || (params[3] <= 0.0 && x < params[1])) {
          return (params[2] - params[1] * params[0]) + params[0] * x;
        }
        return params[2];
      }
      if (params.size() == 1) return x > 0.0 ? x * params[0] : 0.0;
      return x;
    case 7:
      return x <= 1.0 ? 1.0 : 1.0 / x;
    case 8:
      return params.empty() ? 1.0 : params[0];
    case 3:
      return x * x * x * (params.empty() ? 1.0 : params[0]);
    case 2: {
      const double sign = x < 0.0 ? -1.0 : 1.0;
      return x * x * sign * (params.empty() ? 1.0 : params[0]);
    }
    case 4: {
      if (x == 0.0) return 0.0;
      const double sign = x < 0.0 ? -1.0 : 1.0;
      return std::sqrt(std::fabs(x)) * sign * (params.empty() ? 1.0 : params[0]);
    }
    default:
      return 0.0;
  }
}

FxQuat slerp(const FxQuat& a, const FxQuat& b, double t) {
  const double cos_omega = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
  if (cos_omega > 0.55) {
    const double s = 1.0 - t;
    return {b.w * t + s * a.w, t * b.x + s * a.x, t * b.y + s * a.y, t * b.z + s * a.z};
  }
  const double omega = std::acos(std::clamp(cos_omega, -1.0, 1.0));
  const double sine = std::sin(omega);
  const double inv_sin = sine != 0.0 ? 1.0 / sine : 0.0;
  const double s0 = std::sin((1.0 - t) * omega) * inv_sin;
  const double s1 = std::sin(t * omega) * inv_sin;
  return {s1 * b.w + s0 * a.w, s1 * b.x + s0 * a.x, s1 * b.y + s0 * a.y, s1 * b.z + s0 * a.z};
}

FxQuat closest(const FxQuat& a, const FxQuat& b) {
  const double dx = a.x - b.x;
  const double dy = a.y - b.y;
  const double dz = a.z - b.z;
  const double dw = a.w - b.w;
  const double sx = a.x + b.x;
  const double sy = a.y + b.y;
  const double sz = a.z + b.z;
  const double sw = a.w + b.w;
  if (dx * dx + dy * dy + dz * dz + dw * dw > sx * sx + sy * sy + sz * sz + sw * sw) {
    return {-a.w, -a.x, -a.y, -a.z};
  }
  return a;
}

void put_str(std::vector<std::byte>& out, const std::string& text) {
  const std::uint32_t length = static_cast<std::uint32_t>(text.size());
  const auto* bytes = reinterpret_cast<const std::byte*>(&length);
  out.insert(out.end(), bytes, bytes + 4);
  const auto* text_bytes = reinterpret_cast<const std::byte*>(text.data());
  out.insert(out.end(), text_bytes, text_bytes + text.size());
}

void put_i32(std::vector<std::byte>& out, std::int32_t value) {
  const auto* bytes = reinterpret_cast<const std::byte*>(&value);
  out.insert(out.end(), bytes, bytes + 4);
}

void put_f32(std::vector<std::byte>& out, double value) {
  const float f = static_cast<float>(value);
  const auto* bytes = reinterpret_cast<const std::byte*>(&f);
  out.insert(out.end(), bytes, bytes + 4);
}

}  // namespace

FxQuat FxQuat::multiply(const FxQuat& o) const {
  return {w * o.w - x * o.x - y * o.y - z * o.z,
          w * o.x + x * o.w + y * o.z - z * o.y,
          w * o.y - x * o.z + y * o.w + z * o.x,
          w * o.z + x * o.y - y * o.x + z * o.w};
}

FxQuat FxQuat::normalized() const {
  double length = w * w + x * x + y * y + z * z;
  if (std::fabs(length - 1.0) < 1.1920929e-7) return *this;
  length = std::sqrt(length);
  if (length < 1.1920929e-7) return {1.0, 0.0, 0.0, 0.0};
  const double inv = 1.0 / length;
  return {w * inv, x * inv, y * inv, z * inv};
}

double FxAnimCurve::evaluate_at(double time) const {
  if (keys.empty()) return 0.0;
  if (time <= keys.front().time) return keys.front().value;
  if (time >= keys.back().time) return keys.back().value;
  if (keys.size() == 1) return keys.front().value;
  std::size_t index = 0;
  for (; index + 1 < keys.size(); ++index) {
    if (keys[index].time <= time && time < keys[index + 1].time) break;
  }
  if (index + 1 >= keys.size()) index = keys.size() - 2;
  const auto& a = keys[index];
  const auto& b = keys[index + 1];
  if (interpolation_type == 0) {
    const double dt = b.time - a.time;
    if (dt == 0.0) return a.value;
    const double t = (time - a.time) / dt;
    const double m0 = a.out_slope * dt;
    const double m1 = b.in_slope * dt;
    return t * (t * (t * ((a.value * 2.0 - b.value * 2.0) + m0 + m1) +
                     ((b.value * 3.0 - a.value * 3.0) - m0 * 2.0 - m1)) +
                m0) +
           a.value;
  }
  if (interpolation_type == 1) {
    const double dt = b.time - a.time;
    if (dt == 0.0) return a.value;
    const double t = (time - a.time) / dt;
    return t * (b.value - a.value) + a.value;
  }
  return a.value;
}

FxAnimSet read_fxe(std::span<const std::byte> data) {
  Reader reader(data);
  reader.open_archive();
  FxAnimSet set;
  set.name = reader.fxname();
  set.owning_actor = reader.fxname();
  set.group_name = reader.fxname();
  const std::uint32_t anim_count = reader.u32();
  set.anims.reserve(anim_count);
  for (std::uint32_t index = 0; index < anim_count; ++index) {
    set.anims.push_back(reader.read_anim());
  }
  return set;
}

FxActorBlueprint read_fxa(std::span<const std::byte> data) {
  Reader reader(data);
  reader.open_archive();
  FxActorBlueprint blueprint;
  blueprint.name = reader.fxname();
  const std::uint32_t actor_version = reader.class_version("FxActor");
  const std::uint32_t bone_count = reader.u32();
  blueprint.bones.reserve(bone_count);
  for (std::uint32_t index = 0; index < bone_count; ++index) {
    FxMasterBoneEntry entry;
    entry.bone = reader.read_bone();
    entry.inverse_rotation = reader.quat();
    entry.index = reader.u32();
    entry.default_weight = reader.f32();
    const std::uint32_t pose_count = reader.u32();
    entry.poses.reserve(pose_count);
    for (std::uint32_t pose = 0; pose < pose_count; ++pose) {
      FxMasterBonePose created;
      created.node_index = reader.u32();
      created.bone = reader.read_bone();
      entry.poses.push_back(std::move(created));
    }
    blueprint.bones.push_back(std::move(entry));
  }
  if (actor_version < 3) {
    throw FaceFxError("FxActor version " + std::to_string(actor_version) +
                      " (face graph form) not supported");
  }
  const std::uint32_t node_count = reader.u32();
  blueprint.graph.reserve(node_count);
  for (std::uint32_t index = 0; index < node_count; ++index) {
    FxGraphNode node;
    node.node_type = reader.u32();
    node.name = reader.fxname();
    node.minimum = reader.f32();
    node.one_over_minimum = reader.f32();
    node.maximum = reader.f32();
    node.one_over_maximum = reader.f32();
    node.operation = reader.u32();
    const std::uint32_t link_count = reader.u32();
    node.links.reserve(link_count);
    for (std::uint32_t link_index = 0; link_index < link_count; ++link_index) {
      FxGraphLink link;
      link.node_index = reader.u32();
      link.link_fn_type = reader.u32();
      const std::uint32_t param_count = reader.u32();
      link.params.reserve(param_count);
      for (std::uint32_t param = 0; param < param_count; ++param) {
        link.params.push_back(reader.f32());
      }
      node.links.push_back(std::move(link));
    }
    const std::uint32_t property_count = reader.u32();
    node.properties.reserve(property_count);
    for (std::uint32_t property_index = 0; property_index < property_count; ++property_index) {
      FxGraphProperty property;
      property.name = reader.fxname();
      property.property_type = reader.u32();
      property.integer_property = reader.u32();
      property.real_property = reader.f32();
      const std::uint32_t string_count = reader.u32();
      property.strings.reserve(string_count);
      for (std::uint32_t text = 0; text < string_count; ++text) {
        property.strings.push_back(reader.string());
      }
      node.properties.push_back(std::move(property));
    }
    blueprint.graph.push_back(std::move(node));
  }
  const std::uint32_t used = reader.u32();
  for (std::uint32_t bucket = 0; bucket < used; ++bucket) {
    reader.u32();
    const std::uint32_t length = reader.u32();
    for (std::uint32_t entry = 0; entry < length; ++entry) {
      reader.string();
      reader.u32();
    }
  }
  reader.fxname();
  const std::uint32_t default_anims = reader.u32();
  for (std::uint32_t index = 0; index < default_anims; ++index) {
    reader.read_anim();
  }
  const std::uint32_t group_count = reader.u32();
  for (std::uint32_t group = 0; group < group_count; ++group) {
    reader.fxname();
    const std::uint32_t anim_count = reader.u32();
    for (std::uint32_t index = 0; index < anim_count; ++index) {
      reader.read_anim();
    }
  }
  const std::uint32_t record_count = reader.u32();
  blueprint.phoneme_records.reserve(record_count);
  for (std::uint32_t index = 0; index < record_count; ++index) {
    FxPhonemeRecord record;
    record.phoneme = reader.u32();
    record.name = reader.fxname();
    record.weight = reader.f32();
    blueprint.phoneme_records.push_back(std::move(record));
  }
  const std::uint32_t phoneme_count = reader.u32();
  blueprint.phoneme_names.reserve(phoneme_count);
  for (std::uint32_t index = 0; index < phoneme_count; ++index) {
    blueprint.phoneme_names.push_back(reader.fxname());
  }
  return blueprint;
}

std::vector<double> evaluate_graph(const FxActorBlueprint& blueprint, const FxAnim* anim,
                                   double time) {
  const auto& graph = blueprint.graph;
  std::vector<double> track_values(graph.size(), 0.0);
  if (anim != nullptr) {
    std::map<std::string, std::size_t> by_name;
    for (std::size_t index = 0; index < graph.size(); ++index) {
      by_name.emplace(graph[index].name, index);
    }
    for (const auto& curve : anim->curves) {
      const auto found = by_name.find(curve.name);
      if (found != by_name.end()) {
        track_values[found->second] = curve.evaluate_at(time);
      }
    }
  }
  std::vector<double> final(graph.size(), 0.0);
  for (std::size_t index = 0; index < graph.size(); ++index) {
    const auto& node = graph[index];
    if (node.node_type == 1) {
      final[index] = 0.0;
      if (!node.links.empty()) {
        const auto& link = node.links[0];
        if (link.node_index < graph.size()) {
          final[index] = apply_link_fn(link, final[link.node_index]);
        }
      }
      continue;
    }
    if (node.node_type == 2) {
      final[index] = time;
      continue;
    }
    double value = 0.0;
    if (!node.links.empty()) {
      value = node.operation == 0 ? 0.0 : 1.0;
    }
    double attenuation = 0.0;
    for (const auto& link : node.links) {
      if (link.node_index >= graph.size()) continue;
      const auto& source = graph[link.node_index];
      if (link.link_fn_type != 9) {
        const double x = apply_link_fn(link, final[link.node_index]);
        if (node.operation == 0) {
          value = x + value;
        } else if (node.operation == 1) {
          value = x * value;
        }
      } else {
        const double a = source.one_over_maximum * final[link.node_index];
        const double b = -final[link.node_index] * source.one_over_minimum;
        const double weight = a >= b ? a : b;
        const double factor = link.params.empty() ? 0.0 : link.params[0];
        const double total = factor * weight + attenuation;
        attenuation = total >= 1.0 ? 1.0 : total;
      }
    }
    value = track_values[index] + value;
    value = (1.0 - attenuation) * value;
    if (value > node.maximum) value = node.maximum;
    if (value < node.minimum) value = node.minimum;
    final[index] = value;
  }
  return final;
}

std::map<std::string, FaceBonePose> evaluate_bone_poses(const FxActorBlueprint& blueprint,
                                                        const FxAnim* anim, double time) {
  const auto final = evaluate_graph(blueprint, anim, time);
  std::map<std::string, FaceBonePose> poses;
  for (std::size_t bone_index = 0; bone_index < blueprint.bones.size(); ++bone_index) {
    const auto& entry = blueprint.bones[bone_index];
    std::array<double, 3> position = entry.bone.position;
    std::array<double, 3> scale = entry.bone.scale;
    FxQuat rotation = entry.bone.rotation;
    FxQuat ref_rot = rotation;
    for (const auto& pose : entry.poses) {
      if (pose.node_index >= final.size()) continue;
      const double weight = final[pose.node_index];
      if (std::fabs(weight) < 1.1920929e-7) continue;
      for (std::size_t axis = 0; axis < 3; ++axis) {
        position[axis] += pose.bone.position[axis] * weight;
        scale[axis] += pose.bone.scale[axis] * weight;
      }
      ref_rot = closest(ref_rot, pose.bone.rotation);
      rotation = rotation.multiply(
          entry.inverse_rotation.multiply(slerp(ref_rot, pose.bone.rotation, weight)));
    }
    rotation = rotation.normalized();
    const FxQuat relative = rotation.multiply(entry.bone.rotation.inverse());
    const auto& reference = entry.bone;
    FaceBonePose out;
    out.name = FxActorBlueprint::strip_bone_name(entry.bone.name);
    out.rotation = {relative.x, relative.z, relative.y, -relative.w};
    out.translation = {(position[0] - reference.position[0]) / 100.0,
                       (position[2] - reference.position[2]) / 100.0,
                       (position[1] - reference.position[1]) / 100.0};
    out.scale = scale;
    poses[out.name] = std::move(out);
  }
  return poses;
}

std::vector<std::byte> canonical_fxe_bytes(const FxAnimSet& set) {
  std::vector<std::byte> out;
  put_str(out, set.name);
  put_str(out, set.owning_actor);
  put_str(out, set.group_name);
  put_i32(out, static_cast<std::int32_t>(set.anims.size()));
  for (const auto& anim : set.anims) {
    put_str(out, anim.name);
    put_i32(out, static_cast<std::int32_t>(anim.curves.size()));
    for (const auto& curve : anim.curves) {
      put_str(out, curve.name);
      put_i32(out, static_cast<std::int32_t>(curve.interpolation_type));
      put_i32(out, static_cast<std::int32_t>(curve.keys.size()));
      for (const auto& key : curve.keys) {
        put_f32(out, key.time);
        put_f32(out, key.value);
        put_f32(out, key.in_slope);
        put_f32(out, key.out_slope);
      }
    }
    put_i32(out, static_cast<std::int32_t>(anim.values.size()));
    for (const auto& [name, value] : anim.values) {
      put_str(out, name);
      put_f32(out, value);
    }
  }
  return out;
}

std::vector<std::byte> canonical_fxa_bytes(const FxActorBlueprint& blueprint) {
  std::vector<std::byte> out;
  put_str(out, blueprint.name);
  put_i32(out, static_cast<std::int32_t>(blueprint.bones.size()));
  for (const auto& entry : blueprint.bones) {
    put_str(out, entry.bone.name);
    for (double value : entry.bone.position) put_f32(out, value);
    for (double value : {entry.bone.rotation.w, entry.bone.rotation.x,
                         entry.bone.rotation.y, entry.bone.rotation.z})
      put_f32(out, value);
    for (double value : entry.bone.scale) put_f32(out, value);
    put_i32(out, static_cast<std::int32_t>(entry.poses.size()));
    for (const auto& pose : entry.poses) {
      put_i32(out, static_cast<std::int32_t>(pose.node_index));
      put_str(out, pose.bone.name);
      for (double value : pose.bone.position) put_f32(out, value);
    }
    put_i32(out, static_cast<std::int32_t>(entry.index));
    put_f32(out, entry.default_weight);
  }
  put_i32(out, static_cast<std::int32_t>(blueprint.graph.size()));
  for (const auto& node : blueprint.graph) {
    put_i32(out, static_cast<std::int32_t>(node.node_type));
    put_str(out, node.name);
    for (double value : {node.minimum, node.one_over_minimum, node.maximum,
                         node.one_over_maximum})
      put_f32(out, value);
    put_i32(out, static_cast<std::int32_t>(node.operation));
    put_i32(out, static_cast<std::int32_t>(node.links.size()));
    for (const auto& link : node.links) {
      put_i32(out, static_cast<std::int32_t>(link.node_index));
      put_i32(out, static_cast<std::int32_t>(link.link_fn_type));
      put_i32(out, static_cast<std::int32_t>(link.params.size()));
      for (double value : link.params) put_f32(out, value);
    }
    put_i32(out, static_cast<std::int32_t>(node.properties.size()));
    for (const auto& property : node.properties) {
      put_str(out, property.name);
      put_i32(out, static_cast<std::int32_t>(property.property_type));
      put_i32(out, static_cast<std::int32_t>(property.integer_property));
      put_f32(out, property.real_property);
      put_i32(out, static_cast<std::int32_t>(property.strings.size()));
      for (const auto& text : property.strings) put_str(out, text);
    }
  }
  put_i32(out, static_cast<std::int32_t>(blueprint.phoneme_records.size()));
  for (const auto& record : blueprint.phoneme_records) {
    put_i32(out, static_cast<std::int32_t>(record.phoneme));
    put_str(out, record.name);
    put_f32(out, record.weight);
  }
  put_i32(out, static_cast<std::int32_t>(blueprint.phoneme_names.size()));
  for (const auto& name : blueprint.phoneme_names) put_str(out, name);
  return out;
}

std::vector<std::byte> canonical_pose_bytes(
    const std::map<std::string, FaceBonePose>& poses) {
  std::vector<std::byte> out;
  for (const auto& [name, pose] : poses) {
    put_str(out, name);
    for (double value : pose.rotation) put_f32(out, value);
    for (double value : pose.translation) put_f32(out, value);
  }
  return out;
}

std::uint64_t fnv1a64(std::span<const std::byte> data) {
  std::uint64_t digest = 1469598103934665603ULL;
  for (const auto byte : data) {
    digest ^= static_cast<std::uint8_t>(byte);
    digest *= 1099511628211ULL;
  }
  return digest;
}

std::string digest_bytes(std::span<const std::byte> data) {
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%016llx",
                static_cast<unsigned long long>(fnv1a64(data)));
  return buffer;
}

}  // namespace dao::world
