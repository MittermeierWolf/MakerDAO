#pragma once
// player viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/scene.hpp"
#include "viewer/actors.hpp"
#include "viewer/appearance.hpp"
#include "viewer/material.hpp"
#include "viewer/room.hpp"
#include "viewer/lighting.hpp"

namespace dao::viewer {
    /// The visible player body: the origin's creature template assembled like any
/// placed actor, kept in model space (Y-up bind pose) and moved by the walking
/// capsule every frame. Each frame the stored model vertices are transformed by
/// the current placement into ``live`` meshes and drawn with their own
/// materials, independent of the static scene.
struct PlayerBody {
  bool active = false;
  std::string template_resref;
  std::string tag = "player";
  Accumulator geometry;
  std::vector<dao::render::MeshData> live;
  std::vector<dao::render::DrawItem> items;
  /// Stable material names referenced by DrawItem::debug_name (the portrait
  /// head-part filter reads them).
  std::vector<std::string> material_names;
  /// Morph-baked face textures referenced by DrawItems (stable addresses).
  std::vector<std::unique_ptr<dao::render::Texture>> morph_textures;
  std::array<double, 3> position{0.0, 0.0, 0.0};
  std::array<double, 4> orientation{0.0, 0.0, 0.0, 1.0};
  /// Skeleton shared by the assembled body parts and the three out-of-combat
  /// clips: idle while standing, walk or jog while the capsule moves.
  bool has_skeleton = false;
  dao::world::Skeleton skeleton;
  std::optional<dao::world::Animation> idle_clip;
  std::optional<dao::world::Animation> walk_clip;
  std::optional<dao::world::Animation> jog_clip;
  std::vector<dao::render::Mat4> palette;
  std::vector<dao::physics::Pose> previous_local;
  std::map<const dao::world::Animation*, std::vector<std::int32_t>> clip_channel_maps;
  std::vector<dao::physics::Pose> pose_scratch;
  std::vector<dao::physics::Pose> seam_scratch;
  std::vector<dao::physics::Pose> world_scratch;
  std::vector<dao::physics::Pose> skin_scratch;
  const std::vector<std::int32_t>& channel_nodes_for(const dao::world::Animation& animation) {
    auto it = clip_channel_maps.find(&animation);
    if (it == clip_channel_maps.end()) {
      it = clip_channel_maps
               .emplace(&animation, dao::world::bind_channel_nodes(animation, skeleton))
               .first;
    }
    return it->second;
  }
  const dao::world::Animation* active_clip = nullptr;
  double animation_time = 0.0;
  bool animation_started = false;
  double transition_remaining = 0.0;
  /// From ``apr_base.gda`` (Game_*Speed / Anim_*Speed): movement in m/s and the
  /// playback rate that keeps the feet from sliding against it.
  double walk_speed = 1.54;
  double jog_speed = 6.0;
  double walk_animation_rate = 1.0;
  double jog_animation_rate = 1.0;

  static constexpr double kTransitionSeconds = 0.22;
  static constexpr double kLoopFadeSeconds = 0.2;

  void set_pose(const std::array<double, 3>& at_position,
                const std::array<double, 4>& at_orientation) {
    position = at_position;
    orientation = at_orientation;
  }

  static double smoothstep(double alpha) {
    const double value = std::clamp(alpha, 0.0, 1.0);
    return value * value * (3.0 - 2.0 * value);
  }

  /// Sample the current clip into the per-bone skinning palette. The vertices
  /// stay in bind pose; the renderer blends the palette on CPU (software) or in
  /// the vertex shader (Vulkan), so animation uploads only the bone matrices.
  /// Clip changes crossfade from the last pose and the end of each clip fades
  /// into its first frame, so the idle loop and walk/jog/idle transitions do not pop.
  void advance_animation(double dt, bool moving, bool jogging) {
    if (!active || !has_skeleton) {
      return;
    }
    const dao::world::Animation* clip = nullptr;
    if (moving) {
      if (jogging && jog_clip.has_value()) {
        clip = &*jog_clip;
      } else if (walk_clip.has_value()) {
        clip = &*walk_clip;
      }
    }
    if (clip == nullptr && idle_clip.has_value()) {
      clip = &*idle_clip;
    }
    if (clip == nullptr) {
      return;
    }
    if (!animation_started) {
      animation_started = true;
      active_clip = clip;
      animation_time = 0.0;
    } else if (clip != active_clip) {
      active_clip = clip;
      animation_time = 0.0;
      if (!previous_local.empty()) {
        transition_remaining = kTransitionSeconds;
      }
    }
    if (clip->length > 0.0) {
      double playback_rate = 1.0;
      if (jog_clip.has_value() && clip == &*jog_clip) {
        playback_rate = jog_animation_rate;
      } else if (walk_clip.has_value() && clip == &*walk_clip) {
        playback_rate = walk_animation_rate;
      }
      animation_time += dt * playback_rate;
      animation_time = std::fmod(animation_time, clip->length);
      if (animation_time < 0.0) {
        animation_time += clip->length;
      }
    }
    const auto& nodes_for = channel_nodes_for(*clip);
    dao::world::sample_poses_into(*clip, skeleton, animation_time, nodes_for, pose_scratch);
    if (clip->length > 2.0 * kLoopFadeSeconds &&
        animation_time > clip->length - kLoopFadeSeconds) {
      const double blend =
          smoothstep((animation_time - (clip->length - kLoopFadeSeconds)) / kLoopFadeSeconds);
      dao::world::sample_poses_into(*clip, skeleton, 0.0, nodes_for, seam_scratch);
      auto blended = dao::world::blend_poses(pose_scratch, seam_scratch, blend);
      pose_scratch.swap(blended);
    }
    if (transition_remaining > 0.0 && previous_local.size() == pose_scratch.size()) {
      const double alpha = 1.0 - transition_remaining / kTransitionSeconds;
      auto blended = dao::world::blend_poses(previous_local, pose_scratch, smoothstep(alpha));
      pose_scratch.swap(blended);
      transition_remaining = std::max(0.0, transition_remaining - dt);
    }
    previous_local = pose_scratch;
    dao::world::node_world_poses_into(skeleton, pose_scratch, world_scratch);
    dao::world::skin_matrices_into(skeleton, world_scratch, skin_scratch);
    const auto& matrices = skin_scratch;
    palette.resize(matrices.size());
    for (std::size_t index = 0; index < matrices.size(); ++index) {
      const auto& pose = matrices[index];
      auto& matrix = palette[index];
      matrix = Mat4{};
      matrix.m[0] = static_cast<float>(pose[0]);
      matrix.m[4] = static_cast<float>(pose[1]);
      matrix.m[8] = static_cast<float>(pose[2]);
      matrix.m[12] = static_cast<float>(pose[9]);
      matrix.m[1] = static_cast<float>(pose[3]);
      matrix.m[5] = static_cast<float>(pose[4]);
      matrix.m[9] = static_cast<float>(pose[5]);
      matrix.m[13] = static_cast<float>(pose[10]);
      matrix.m[2] = static_cast<float>(pose[6]);
      matrix.m[6] = static_cast<float>(pose[7]);
      matrix.m[10] = static_cast<float>(pose[8]);
      matrix.m[14] = static_cast<float>(pose[11]);
    }
  }

  /// Draw the creature at its current pose. The mesh keeps bind-pose model
  /// vertices and is uploaded once; placement lives in the draw transform, the
  /// rotation-only matrix feeds shading normals and ``palette`` carries the
  /// current animation pose.
  void draw(dao::render::Backend& backend, const Mat4& view_projection,
            const std::array<double, 3>& eye_render = {0.0, 0.0, 0.0}) {
    if (!active || live.size() != geometry.batches.size()) {
      return;
    }
    const Mat4 world = Mat4::multiply(y_up_to_z_up(),
                                      dao::render::placement_matrix(position, orientation));
    const Mat4 combined = Mat4::multiply(view_projection, world);
    Mat4 normal_matrix = world;
    normal_matrix.m[12] = 0.0F;
    normal_matrix.m[13] = 0.0F;
    normal_matrix.m[14] = 0.0F;
    const auto character_lighting = sample_character_lighting(
        world, {world.m[12], world.m[13], world.m[14]}, position);
    const std::array<float, 3> eye_area{static_cast<float>(eye_render[0]),
                                        static_cast<float>(-eye_render[2]),
                                        static_cast<float>(eye_render[1])};
    for (std::size_t index = 0; index < geometry.batches.size(); ++index) {
      auto item = items[index];
      item.mesh = &live[index];
      item.transform = combined;
      item.normals = normal_matrix;
      apply_character_lighting(item, character_lighting);
      if (item.world_lit) {
        apply_scene_fog(item);
      }
      item.view_position[0] = eye_area[0];
      item.view_position[1] = eye_area[1];
      item.view_position[2] = eye_area[2];
      item.view_position[3] = 1.0F;
      if (!palette.empty()) {
        item.palette = palette.data();
        item.palette_size = palette.size();
      }
      backend.draw(item);
    }
  }
};

/// Assemble one creature template (``.utc``) into the player's model-space
/// batches. Returns false and fills ``error`` when the template, appearance or
/// meshes cannot be read.
bool build_player_body(PlayerBody& body, const ResourceManager& manager,
                       const AppearanceTable& appearances, VariationTables& tables,
                       std::string_view template_name, std::string& error,
                       std::string_view head_morph_override = {});

}  // namespace dao::viewer
