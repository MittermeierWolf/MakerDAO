#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "dao/world/curve.hpp"
#include "dao/world/cutscene.hpp"
#include "dao/world/stage.hpp"

namespace dao::content {
class ResourceManager;
}

namespace dao::world {

struct ClipSample {
  int track_index = 0;
  std::string clip;
  double clip_time = 0.0;
  double weight = 0.0;
};

struct HeadtrackSample {
  int target_actor_id = -1;
  double turn_speed = 1.0;
  bool realign_start = false;
  bool realign_cont = false;
};

struct ActorSample {
  int index = 0;
  std::string tag;
  std::array<double, 3> position{0.0, 0.0, 0.0};
  std::array<double, 4> orientation{0.0, 0.0, 0.0, 1.0};
  std::vector<ClipSample> clips;
  std::string pose_clip;
  double pose_speed = 0.0;
  int previous_pose = -1;
  double transition_delay = 0.0;
  bool visible = true;
  int speak_strref = 0;
  std::string speak_lipsync_set;
  std::string speak_vo_bank;
  std::optional<HeadtrackSample> headtrack;
};

struct PlaybackSample {
  double time = 0.0;
  int camera_index = -1;
  std::array<double, 3> camera_position{0.0, 0.0, 0.0};
  std::array<double, 4> camera_orientation{0.0, 0.0, 0.0, 1.0};
  double camera_fov = 45.0;
  std::vector<ActorSample> actors;
  bool fade_active = false;
  std::array<double, 4> fade_colour{0.0, 0.0, 0.0, 0.0};
  // Conversation::cameraTurnOffset handed off after the cut: the scaled
  // conversationTurnOffset input while t <= 3 plus active camera shake deltas.
  std::array<double, 3> conversation_camera_turn_offset{0.0, 0.0, 0.0};
  std::uint64_t digest = 0;
};

/// World placement of a cutscene stage: the ARE ``StageList`` object matching
/// the cut's ``.stg`` resref (or the identity when there is none).
struct StagePlacement {
  std::array<double, 3> position{0.0, 0.0, 0.0};
  std::array<double, 4> orientation{0.0, 0.0, 0.0, 1.0};
  std::string name;
};

[[nodiscard]] StagePlacement stage_world_placement(dao::content::ResourceManager& manager,
                                                    const std::string& area_name,
                                                    const std::string& stage_name);

/// Load the ``.stg`` template named by a cutscene (empty when absent).
[[nodiscard]] bool load_stage(dao::content::ResourceManager& manager,
                              const std::string& stage_name, Stage& stage);

/// Highest collision surface at ``(x, y)`` at or below ``ceiling`` (world
/// space); mirrors ``dao_port.collision_scene.height_at``.  An empty query
/// leaves walkmesh snapping inert (the engine's failed trace).
using GroundHeightQuery = std::function<std::optional<double>(double, double, double)>;

/// Actor height for the camera look-at amendments (``Actor::GetHeight``);
/// empty uses the engine fallback 1.75.
using ActorHeightQuery = std::function<double(const CutActor&)>;

/// Sample camera, actor transforms and active animation clips at ``t``.
/// ``ground_height`` drives ``Actor::SnapToWalkmesh`` (``JumpToPlace`` at
/// category 10 and ``ActionSnapToWalkmesh`` at category 30).
[[nodiscard]] PlaybackSample sample_playback(
    const CutScene& scene, double t, const Stage* stage = nullptr,
    const StagePlacement& placement = StagePlacement{},
    const GroundHeightQuery& ground_height = {},
    const ActorHeightQuery& actor_height = {},
    const std::array<double, 3>& conversation_turn_offset = {0.0, 0.0, 0.0});

/// FNV-1a 64 over the shared (1e-5 quantized) playback encoding.
[[nodiscard]] std::uint64_t digest_playback(const PlaybackSample& sample);

}  // namespace dao::world
