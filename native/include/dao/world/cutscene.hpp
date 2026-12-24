#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace dao::gff4 {
struct Struct4;
}

namespace dao::world {

/// A ``VERT`` control point (``5370``/``5371``), exposed raw.
struct CurvePoint {
  double a = 0.0;
  double b = 0.0;
};

/// A ``TRAN`` tangent (``5380`` kind, ``5381`` in, ``5382`` out), exposed raw.
struct CurveTangent {
  int kind = 0;
  double in_a = 0.0;
  double in_b = 0.0;
  double out_a = 0.0;
  double out_b = 0.0;
};

/// One spline chunk of a curve (``0x14e6`` base value + keys + segments).
struct CurveKey {
  double value = 0.0;
  std::vector<CurvePoint> points;
  std::vector<CurveTangent> tangents;
};

/// One named frame-buffer effect parameter (``0x1592`` element).
struct NamedParam {
  std::string name;
  double value = 0.0;
  int curve_index = -1;
  int vector_index = -1;
};

/// One action/track of a cutscene actor (``0x1456`` slot).
/// Mirrors ``dao_port.cutscene.CutTrack``.
struct CutTrack {
  int type_id = 0;
  double start = 0.0;
  double end = 0.0;
  std::string name;
  std::vector<CurveKey> curves;
  int priority = 0;
  std::vector<NamedParam> params;
  // ActionPlayAnimation (type 4)
  std::string clip;
  std::string blendtree;
  double speed = 0.0;
  double offset = 0.0;
  int play_gad = 0;
  double link_to_movement = 0.0;
  int blend_gad = 0;
  int extend_gad = 0;
  int apply_future_gads = 0;
  // ActionPlayAnimation GAD root-motion keys: flat floats
  // positions (time,x,y,z) * N, rotations (time,x,y,z,w) * N.
  std::vector<double> gad_positions;
  std::vector<double> gad_rotations;
  // ActionShake (20)
  int shake_type = 0;
  int noise_seed = 0;
  double noise_frequency = 0.0;
  int noise_type = 0;
  int noise_correlated = 0;
  double noise_roughness = 0.0;
  double ramp_in = 0.0;
  double ramp_out = 0.0;
  // ActionJumpToCamera / ActionJumpToPlace (types 24, 25)
  std::string target;
  std::string look_at;
  int camera_default = 0;
  int camera_henchman = 0;
  // ActionMakeActiveCamera (type 11)
  int active_camera = -1;
  // ActionSpeakLine / ActionAnimateFace
  int strref = 0;
  std::string lipsync_set;
  std::string vo_bank;
  int fa_head_move = 0;
  int no_vo_in_game = 0;
  // ActionSound / ActionPlayMovie / ActionChangeVisibility / ActionHeadtracking /
  // Link / DrawWeapon
  std::string sound;
  std::string movie;
  int visible = 0;
  int headtrack_target = -1;
  double headtrack_speed = 1.0;
  int headtrack_realign_start = 0;
  int headtrack_realign_cont = 0;
  int link_actor_target = -1;
  int link_actor_node = -1;
  int draw_weapon_main = 0;
  int draw_weapon_off = 0;
  double gore = 0.0;
};

/// One actor of a cutscene stage (``0x1450`` element).
struct CutActor {
  std::string tag;
  std::string template_name;
  int index = 0;
  std::vector<CutTrack> tracks;
  std::string mapping_tag;
  std::array<double, 3> origin_pos{0.0, 0.0, 0.0};
  std::array<double, 4> origin_ori{0.0, 0.0, 0.0, 1.0};
  std::array<double, 3> final_pos{0.0, 0.0, 0.0};
  std::array<double, 4> final_ori{0.0, 0.0, 0.0, 1.0};
  std::string creature;
  int pose = -1;
  double pose_speed = 0.0;
  int pose_humanoid = 0;
  int previous_pose = -1;
  double transition_delay = 0.0;
  int mapping_required = 0;
  double model_scale = 1.0;
};

/// A cutscene stage (``CUT V1.0``). Mirrors ``dao_port.cutscene.CutScene``.
struct CutScene {
  std::string end_script;
  std::string cub;
  double duration = 0.0;
  int fps = 0;
  std::vector<CurveKey> curves;
  std::vector<CutActor> actors;
  std::string area;
  std::string stage;
  std::string animatic;
  std::array<double, 3> lod_origin_pos{0.0, 0.0, 0.0};
  std::array<double, 4> lod_origin_ori{0.0, 0.0, 0.0, 1.0};
  int play_until_vo = 0;
  int area_required = 255;
  double shadow_radius = 0.0;
  std::string henchman_tag;
  std::vector<std::string> resources;
  std::uint64_t digest = 0;
};

class CutSceneError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Parse a ``.cut`` payload: stage, actors and their typed action tracks.
[[nodiscard]] CutScene parse_cut(std::span<const std::byte> data, std::string source = {});
/// Decode a cut scene from an embedded ``CUT `` struct inside a ``.dlg`` line.
[[nodiscard]] CutScene parse_cut_structure(const gff4::Struct4& top,
                                           std::string source = {});

[[nodiscard]] CutScene read_cut(const std::filesystem::path& path);

/// FNV-1a 64 over the canonical little-endian encoding shared with Python.
[[nodiscard]] std::uint64_t digest_cut(const CutScene& scene);

}  // namespace dao::world
