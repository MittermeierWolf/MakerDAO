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
  /// Morph-baked face textures referenced by DrawItems (stable addresses;
  /// shared so identical face settings reuse one baked texture and its GPU
  /// upload across body rebuilds).
  std::vector<std::shared_ptr<dao::render::Texture>> morph_textures;
  std::array<double, 3> position{0.0, 0.0, 0.0};
  std::array<double, 4> orientation{0.0, 0.0, 0.0, 1.0};
  /// Skeleton shared by the assembled body parts and the three out-of-combat
  /// clips: idle while standing, walk or jog while the capsule moves.
  bool has_skeleton = false;
  dao::world::Skeleton skeleton;
  std::optional<dao::world::Animation> idle_clip;
  std::optional<dao::world::Animation> walk_clip;
  std::optional<dao::world::Animation> jog_clip;
  /// Combat-ready stance clips from the equipped weapon set / combat movement
  /// tree (``pause``, ``walkf``/``runf``) with the weapon held in the hand
  /// sockets; used while the controlled character is in combat.
  std::optional<dao::world::Animation> ready_clip;
  std::optional<dao::world::Animation> combat_walk_clip;
  std::optional<dao::world::Animation> combat_run_clip;
  /// Combat movement directional strafe clips from `combat_movement.anb`
  /// (`walkfl`, `walkfr`, `walkb`, `walkbl`, `walkbr`); `walkf` is
  /// `combat_walk_clip`.
  std::optional<dao::world::Animation> combat_strafe_forward_left_clip;
  std::optional<dao::world::Animation> combat_strafe_forward_right_clip;
  std::optional<dao::world::Animation> combat_strafe_backward_clip;
  std::optional<dao::world::Animation> combat_strafe_backward_left_clip;
  std::optional<dao::world::Animation> combat_strafe_backward_right_clip;
  /// Set while a movement command is strafing around a locked combat target
  /// (`MovementAnimController::data.strafing`): angle between movement
  /// direction and facing (degrees) and which side of the facing is the
  /// strafe to (cross.z > 0 -> right).
  bool combat_strafing = false;
  double combat_strafe_angle = 0.0;
  bool combat_strafe_right = false;
  /// Upper-body damage reaction clip (`mh_o.rct_odmg_v1.ani`) from the
  /// appearance overlay tree's `bdmg` node.
  std::optional<dao::world::Animation> hit_clip;
  std::string overlay_tree;
  bool combat_stance = false;
  double combat_walk_animation_rate = 1.0;
  double combat_jog_animation_rate = 1.0;
  /// `apr_base` 10066 personal-space radius (0.35 m for humans).
  double personal_space = 0.35;
  /// Combat animation tree selected from the equipped weapon set (OW/WS/TW/DW
  /// or an appearance tree) and the exploration ``die`` fallback tree.
  std::string combat_tree;
  std::string die_tree;
  /// One-shot attack animation clip currently overlaying locomotion.
  const dao::world::Animation* action_clip = nullptr;
  double action_time = 0.0;
  double action_rate = 1.0;
  bool action_looping = false;
  bool action_finished = false;
  /// Partial-channel action (hit reaction) merged onto locomotion.
  bool action_overlay = false;
  /// Full-body draw/sheath clips drop movement in the original
  /// (`CCCreature::DropWalk` from `PlayAnimation`); input translation is
  /// suppressed until the action clears.
  bool action_locks_movement = false;
  /// Model-space skeleton node world matrices from the last posed frame, used
  /// to place equipped weapons on the Prop01/Prop02 nodes.
  std::vector<dao::render::Mat4> node_worlds;
  std::vector<dao::render::Mat4> palette;
  std::vector<dao::physics::Pose> previous_local;
  std::map<const dao::world::Animation*, std::vector<std::int32_t>> clip_channel_maps;
  std::vector<dao::physics::Pose> pose_scratch;
  std::vector<dao::physics::Pose> seam_scratch;
  std::vector<dao::physics::Pose> action_base_scratch;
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
  double transition_duration = kTransitionSeconds;
  /// From ``apr_base.gda`` (Game_*Speed / Anim_*Speed): movement in m/s and the
  /// playback rate that keeps the feet from sliding against it.
  double walk_speed = 1.54;
  double jog_speed = 6.0;
  double walk_animation_rate = 1.0;
  double jog_animation_rate = 1.0;
  /// `apr_base` combat movement: `Game_CombatSpeed` (forward, 4.66 m/s for
  /// humans) and `Game_CombatStrafeSpeed` (move-target/strafe, 3.5 m/s).
  double combat_speed = 0.0;
  double combat_strafe_speed = 0.0;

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

  /// Play a one-shot action clip (attack) over locomotion. When finished the
  /// body returns to idle/walk/jog with a crossfade from the last action pose.
  void play_action_clip(const dao::world::Animation* next_clip, double rate = 1.0,
                        bool looping = false, bool hide_on_finish = false,
                        bool overlay = false) {
    static_cast<void>(hide_on_finish);
    if (next_clip == nullptr) {
      return;
    }
    action_clip = next_clip;
    action_rate = rate;
    action_looping = looping;
    action_time = 0.0;
    action_finished = false;
    action_overlay = overlay;
    action_locks_movement = false;
    if (!previous_local.empty()) {
      transition_remaining = transition_duration = kTransitionSeconds;
    }
  }

  [[nodiscard]] bool action_playing() const noexcept { return action_clip != nullptr; }

  /// Cancel the current action clip with a smooth blend from its last pose
  /// into locomotion (movement-interrupted attack swing / command clear).
  void cancel_action(double blend_seconds = kTransitionSeconds) {
    if (action_clip == nullptr) {
      return;
    }
    action_clip = nullptr;
    action_finished = false;
    action_looping = false;
    action_overlay = false;
    action_locks_movement = false;
    transition_duration = std::max(kTransitionSeconds, blend_seconds);
    transition_remaining = std::max(transition_remaining, blend_seconds);
  }

  [[nodiscard]] Mat4 placement_world() const {
    return Mat4::multiply(y_up_to_z_up(), dao::render::placement_matrix(position, orientation));
  }

  /// Model-space node matrix by skeleton node name from the last posed frame.
  [[nodiscard]] const Mat4* node_world(const std::string& node_name) const {
    if (!has_skeleton || node_worlds.size() != skeleton.nodes.size()) {
      return nullptr;
    }
    const std::string wanted = lower_text(node_name);
    for (std::size_t index = 0; index < skeleton.nodes.size(); ++index) {
      if (lower_text(skeleton.nodes[index].name) == wanted) {
        return &node_worlds[index];
      }
    }
    return nullptr;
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
    const dao::world::Animation* strafe_secondary = nullptr;
    double strafe_secondary_weight = 0.0;
    if (combat_stance) {
      if (moving) {
        bool strafe_selected = false;
        if (combat_strafing) {
          // MovementAnimController::UpdateStrafeWeights: blend the straight
          // (walkf/walkb) clip with walkf[lr]/walkb[lr] by straightShare.
          const bool backward = combat_strafe_angle > 90.0;
          const std::optional<dao::world::Animation>* straight_clip =
              backward ? &combat_strafe_backward_clip : &combat_walk_clip;
          const std::optional<dao::world::Animation>* side_clip = nullptr;
          if (!backward) {
            side_clip = combat_strafe_right ? &combat_strafe_forward_right_clip
                                            : &combat_strafe_forward_left_clip;
          } else {
            side_clip = combat_strafe_right ? &combat_strafe_backward_right_clip
                                            : &combat_strafe_backward_left_clip;
          }
          double straight_share = 1.0;
          if (combat_strafe_angle < 1.0 || combat_strafe_angle > 179.0) {
            straight_share = 1.0;
          } else if (!backward) {
            straight_share = std::clamp((90.0 - combat_strafe_angle) / 90.0, 0.0, 1.0);
          } else {
            straight_share = std::clamp((combat_strafe_angle - 90.0) / 90.0, 0.0, 1.0);
          }
          if (straight_clip->has_value()) {
            clip = &**straight_clip;
          }
          if (side_clip != nullptr && side_clip->has_value() && straight_share < 0.999) {
            if (clip == nullptr) {
              clip = &**side_clip;
            } else {
              strafe_secondary = &**side_clip;
              strafe_secondary_weight = 1.0 - straight_share;
            }
          }
          strafe_selected = clip != nullptr;
        }
        if (!strafe_selected) {
          if (jogging && combat_run_clip.has_value()) {
            clip = &*combat_run_clip;
          } else if (combat_walk_clip.has_value()) {
            clip = &*combat_walk_clip;
          }
        }
      }
      if (clip == nullptr && ready_clip.has_value()) {
        clip = &*ready_clip;
      }
    }
    if (clip == nullptr && !combat_stance) {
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
    } else if (clip == nullptr && combat_stance) {
      if (idle_clip.has_value()) {
        clip = &*idle_clip;
      }
    }
    const auto is_combat_strafe_clip = [&](const dao::world::Animation* candidate) {
      if (candidate == nullptr) {
        return false;
      }
      const std::optional<dao::world::Animation>* strafe_slots[] = {
          &combat_walk_clip,
          &combat_strafe_forward_left_clip,
          &combat_strafe_forward_right_clip,
          &combat_strafe_backward_clip,
          &combat_strafe_backward_left_clip,
          &combat_strafe_backward_right_clip,
      };
      for (const auto* slot : strafe_slots) {
        if (slot->has_value() && candidate == &**slot) {
          return true;
        }
      }
      return false;
    };
    if (clip == nullptr && action_clip == nullptr) {
      return;
    }
    if (!animation_started) {
      animation_started = true;
      active_clip = clip;
      animation_time = 0.0;
      if (clip == nullptr) {
        clip = action_clip;
        active_clip = nullptr;
      }
    } else if (action_clip == nullptr && clip != active_clip && clip != nullptr) {
      // All directional combat strafe clips share one gait cycle; keep the
      // cycle phase when the strafe sector changes instead of restarting.
      const bool same_strafe_cycle = combat_stance && combat_strafing &&
                                     is_combat_strafe_clip(active_clip) &&
                                     is_combat_strafe_clip(clip);
      active_clip = clip;
      if (!same_strafe_cycle) {
        animation_time = 0.0;
        if (!previous_local.empty()) {
          transition_remaining = transition_duration = kTransitionSeconds;
        }
      }
    }
    const dao::world::Animation* play = clip;
    double play_time = animation_time;
    bool from_action = false;
    if (action_clip != nullptr) {
      from_action = true;
      play = action_clip;
      if (play->length > 0.0) {
        action_time += dt * action_rate;
        if (action_time >= play->length) {
          if (action_looping) {
            action_time = std::fmod(action_time, play->length);
          } else {
            action_time = play->length;
            action_finished = true;
          }
        }
      }
      play_time = action_time;
      if (action_finished) {
        action_clip = nullptr;
        action_finished = false;
        action_overlay = false;
        if (!previous_local.empty()) {
          transition_remaining = transition_duration = kTransitionSeconds;
        }
        from_action = false;
        play = clip;
        play_time = animation_time;
        if (play == nullptr) {
          return;
        }
      }
    }
    if (play == nullptr) {
      return;
    }
    const bool overlay_active = action_clip != nullptr && action_overlay;
    if ((!from_action || overlay_active) && play->length > 0.0) {
      const dao::world::Animation* base_play = overlay_active ? clip : play;
      if (base_play == nullptr) {
        return;
      }
      double playback_rate = 1.0;
      if (combat_stance) {
        if (combat_strafing) {
          playback_rate = combat_walk_animation_rate;
        } else if (combat_run_clip.has_value() && base_play == &*combat_run_clip) {
          playback_rate = combat_jog_animation_rate;
        } else if (combat_walk_clip.has_value() && base_play == &*combat_walk_clip) {
          playback_rate = combat_walk_animation_rate;
        }
      } else if (jog_clip.has_value() && base_play == &*jog_clip) {
        playback_rate = jog_animation_rate;
      } else if (walk_clip.has_value() && base_play == &*walk_clip) {
        playback_rate = walk_animation_rate;
      }
      animation_time += dt * playback_rate;
      animation_time = std::fmod(animation_time, base_play->length);
      if (animation_time < 0.0) {
        animation_time += base_play->length;
      }
      if (!from_action) {
        play_time = animation_time;
      }
    }
    if (overlay_active && clip != nullptr) {
      // Partial-channel action (bdmg hit reaction) layered over the
      // locomotion pose so only head/chest/face move.
      const auto& base_nodes = channel_nodes_for(*clip);
      dao::world::sample_poses_into(*clip, skeleton, animation_time, base_nodes,
                                    action_base_scratch);
      if (clip->length > 2.0 * kLoopFadeSeconds &&
          animation_time > clip->length - kLoopFadeSeconds) {
        const double blend =
            smoothstep((animation_time - (clip->length - kLoopFadeSeconds)) /
                       kLoopFadeSeconds);
        dao::world::sample_poses_into(*clip, skeleton, 0.0, base_nodes, seam_scratch);
        auto blended = dao::world::blend_poses(action_base_scratch, seam_scratch, blend);
        action_base_scratch.swap(blended);
      }
      const auto& action_nodes = channel_nodes_for(*play);
      dao::world::sample_overlay_poses_into(*play, skeleton, play_time, action_nodes,
                                            action_base_scratch, pose_scratch);
    } else {
      const auto& nodes_for = channel_nodes_for(*play);
      dao::world::sample_poses_into(*play, skeleton, play_time, nodes_for, pose_scratch);
      if (!from_action && play->length > 2.0 * kLoopFadeSeconds &&
          play_time > play->length - kLoopFadeSeconds) {
        const double blend =
            smoothstep((play_time - (play->length - kLoopFadeSeconds)) / kLoopFadeSeconds);
        dao::world::sample_poses_into(*play, skeleton, 0.0, nodes_for, seam_scratch);
        auto blended = dao::world::blend_poses(pose_scratch, seam_scratch, blend);
        pose_scratch.swap(blended);
      }
      if (strafe_secondary != nullptr && !from_action) {
        const double secondary_time =
            strafe_secondary->length > 0.0
                ? std::fmod(play_time, strafe_secondary->length)
                : 0.0;
        const auto& secondary_nodes = channel_nodes_for(*strafe_secondary);
        dao::world::sample_poses_into(*strafe_secondary, skeleton, secondary_time,
                                      secondary_nodes, seam_scratch);
        auto blended =
            dao::world::blend_poses(pose_scratch, seam_scratch, strafe_secondary_weight);
        pose_scratch.swap(blended);
      }
    }
    if (transition_remaining > 0.0 && previous_local.size() == pose_scratch.size()) {
      const double alpha =
          transition_duration > 0.0 ? 1.0 - transition_remaining / transition_duration : 1.0;
      auto blended = dao::world::blend_poses(previous_local, pose_scratch, smoothstep(alpha));
      pose_scratch.swap(blended);
      transition_remaining = std::max(0.0, transition_remaining - dt);
    }
    previous_local = pose_scratch;
    dao::world::node_world_poses_into(skeleton, pose_scratch, world_scratch);
    node_worlds.resize(world_scratch.size());
    for (std::size_t index = 0; index < world_scratch.size(); ++index) {
      const auto& pose = world_scratch[index];
      auto& matrix = node_worlds[index];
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
    const Mat4 world = placement_world();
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
      item.world = world;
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
                       std::string_view head_morph_override = {},
                       const HeadMorphOverrides* morph_overrides = nullptr,
                       const HeadMorph* saved_morph = nullptr,
                       std::string_view equipment_template = {});

/// Load the shared humanoid standing idle clip (``mh_m.p.ani``) into a player
/// body built for a menu preview; returns true when the clip is available.
[[nodiscard]] bool load_player_idle_clip(const ResourceManager& manager, PlayerBody& body);

/// Load the retail portrait expression clip (``default.hm_exp.ani`` male,
/// ``default.hf_exp.ani`` female; anim_base ids 0x2a5/0x2a6).
[[nodiscard]] bool load_portrait_expression_clip(const ResourceManager& manager, bool female,
                                                 dao::world::Animation& out);

/// Sample a whole-body clip into a per-bone skinning palette at ``time``
/// (same matrix layout as PlayerBody::palette; model space).
[[nodiscard]] std::vector<dao::render::Mat4> clip_skin_palette(
    const dao::world::Skeleton& skeleton, const dao::world::Animation& animation, double time);

}  // namespace dao::viewer
