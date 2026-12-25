#include <array>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <string>

#include "dao/world/curve.hpp"
#include "dao/world/cutscene_playback.hpp"

using namespace dao::world;

namespace {

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

#define CHECK_NEAR(a, b, tolerance) CHECK(std::fabs((a) - (b)) < (tolerance))

CurveKey constant_curve(double value) {
  CurveKey curve;
  curve.value = value;
  curve.points.push_back(CurvePoint{0.0, value});
  return curve;
}

CurveKey linear_curve(double t0, double v0, double t1, double v1) {
  CurveKey curve;
  curve.points.push_back(CurvePoint{t0, v0});
  curve.points.push_back(CurvePoint{t1, v1});
  curve.tangents.push_back(CurveTangent{1, 0.0, 0.0, 0.0, 0.0});
  return curve;
}

void test_curve_semantics() {
  CurveKey base;
  base.value = 7.0;
  CHECK(curve_value_at(base, 1.0) == 7.0F);

  const CurveKey linear = linear_curve(0.0, 0.0, 2.0, 10.0);
  CHECK_NEAR(curve_value_at(linear, -1.0), 0.0F, 1e-5F);
  CHECK_NEAR(curve_value_at(linear, 1.0), 5.0F, 1e-4F);
  CHECK_NEAR(curve_value_at(linear, 9.0), 10.0F, 1e-5F);

  CurveKey step = linear;
  step.tangents[0].kind = 2;
  CHECK(curve_value_at(step, 1.9) == 0.0F);
  CHECK(curve_value_at(step, 2.0) == 10.0F);

  CurveKey bezier;
  bezier.points.push_back(CurvePoint{0.0, 0.0});
  bezier.points.push_back(CurvePoint{2.0, 10.0});
  bezier.tangents.push_back(CurveTangent{0, 2.0 / 3.0, 0.0, 4.0 / 3.0, 10.0});
  CHECK_NEAR(curve_value_at(bezier, 1.0), 5.0F, 1e-3F);

  CHECK_NEAR(curve_slope_at(linear, 1.0), 5.0F, 1e-4F);
  CHECK(curve_slope_at(step, 1.0) == 0.0F);
  CHECK_NEAR(curve_slope_at(bezier, 1.0), 7.5F, 1e-2F);
}

void test_orientation_follows_curve() {
  CutScene scene;
  scene.duration = 4.0;
  scene.fps = 30;
  CutActor actor;
  actor.tag = "A";
  actor.index = 1;
  CutTrack move;
  move.type_id = 17;
  move.start = 0.0;
  move.end = 10.0;
  move.curves.push_back(linear_curve(0.0, 0.0, 10.0, 20.0));
  move.curves.push_back(constant_curve(0.0));
  move.curves.push_back(constant_curve(0.0));
  CutTrack follow;
  follow.type_id = 39;
  follow.start = 0.0;
  follow.end = 10.0;
  actor.tracks.push_back(move);
  actor.tracks.push_back(follow);
  scene.actors.push_back(actor);
  const PlaybackSample sampled = sample_playback(scene, 1.0, nullptr);
  const auto& orientation = sampled.actors[0].orientation;
  const double half = -90.0 * (3.14159265358979323846 / 360.0);
  CHECK_NEAR(orientation[0], 0.0, 1e-5);
  CHECK_NEAR(orientation[1], 0.0, 1e-5);
  CHECK_NEAR(orientation[2], std::sin(half), 1e-4);
  CHECK_NEAR(orientation[3], std::cos(half), 1e-4);
}

void test_playback_sampling() {
  CutScene scene;
  scene.duration = 4.0;
  scene.fps = 30;

  CutActor master;
  master.tag = "MASTER";
  CutTrack event;
  event.type_id = 11;
  event.active_camera = 3;
  master.tracks.push_back(event);
  scene.actors.push_back(master);

  CutActor camera;
  camera.tag = "Cam";
  camera.index = 3;
  CutTrack fov;
  fov.type_id = 13;
  fov.start = 0.0;
  fov.end = 1e10;
  fov.curves.push_back(constant_curve(45.0));
  camera.tracks.push_back(fov);
  scene.actors.push_back(camera);

  CutActor actor;
  actor.tag = "A";
  actor.index = 4;
  actor.origin_pos = {1.0, 2.0, 0.0};
  CutTrack clip;
  clip.type_id = 4;
  clip.start = 1.0;
  clip.end = 3.0;
  clip.clip = "mh.po_pose_a__1";
  clip.speed = 0.5;
  clip.offset = 0.25;
  clip.curves.push_back(linear_curve(1.0, 0.0, 3.0, 100.0));
  actor.tracks.push_back(clip);
  scene.actors.push_back(actor);

  const PlaybackSample sample = sample_playback(scene, 2.0);
  CHECK(sample.camera_index == 3);
  CHECK_NEAR(sample.camera_fov, 45.0, 1e-6);
  CHECK(sample.actors.size() == 3);
  const auto& clips = sample.actors[2].clips;
  CHECK(clips.size() == 1);
  CHECK(clips[0].clip == "mh.po_pose_a__1");
  CHECK_NEAR(clips[0].clip_time, 0.75, 1e-6);
  CHECK_NEAR(clips[0].weight, 0.5, 1e-6);
  const auto held = sample_playback(scene, 3.5).actors[2].clips;
  CHECK(held.size() == 1);
  CHECK(held[0].clip == "mh.po_pose_a__1");
  CHECK_NEAR(held[0].clip_time, 1.2495, 1e-6);
  CHECK_NEAR(held[0].weight, 1.0, 1e-6);
  CHECK(sample_playback(scene, 2.0).digest == sample.digest);
  CHECK(sample_playback(scene, 1.0).digest != sample.digest);
}

void test_conversation_camera_turn_offset_handoff() {
  CutScene scene;
  scene.duration = 4.0;
  CutActor master;
  master.tag = "MASTER";
  CutTrack active;
  active.type_id = 11;
  active.active_camera = 3;
  master.tracks.push_back(active);
  scene.actors.push_back(master);
  CutActor camera;
  camera.tag = "Camera";
  camera.index = 3;
  scene.actors.push_back(camera);

  const std::array<double, 3> input{30.0, 10.0, 0.0};
  const PlaybackSample mid =
      sample_playback(scene, 1.5, nullptr, StagePlacement{}, {}, {}, input);
  CHECK_NEAR(mid.conversation_camera_turn_offset[0], 15.0, 1e-6);
  CHECK_NEAR(mid.conversation_camera_turn_offset[1], 5.0, 1e-6);
  const std::array<double, 4> expected{0.04324621745963609, 0.0056934725397687356,
                                       0.13040196020729425, 0.9905012255519768};
  for (std::size_t index = 0; index < 4; ++index) {
    CHECK_NEAR(mid.camera_orientation[index], expected[index], 1e-4);
  }
  const PlaybackSample end =
      sample_playback(scene, 3.0, nullptr, StagePlacement{}, {}, {}, input);
  CHECK_NEAR(end.conversation_camera_turn_offset[0], 0.0, 1e-9);
  CHECK_NEAR(end.conversation_camera_turn_offset[1], 0.0, 1e-9);
  CHECK_NEAR(end.camera_orientation[3], 1.0, 1e-9);
  const PlaybackSample late =
      sample_playback(scene, 3.5, nullptr, StagePlacement{}, {}, {}, input);
  CHECK_NEAR(late.conversation_camera_turn_offset[0], 0.0, 1e-9);
}

void test_headtracking_sample() {
  CutScene scene;
  scene.duration = 4.0;
  CutActor actor;
  actor.tag = "OWNER";
  actor.index = 4;
  CutTrack tracking;
  tracking.type_id = 28;
  tracking.start = 1.0;
  tracking.end = 3.0;
  tracking.headtrack_target = 77;
  tracking.headtrack_speed = 0.5;
  tracking.headtrack_realign_start = 255;
  actor.tracks.push_back(tracking);
  scene.actors.push_back(actor);
  CHECK(!sample_playback(scene, 0.5).actors[0].headtrack.has_value());
  const auto active = sample_playback(scene, 1.5).actors[0].headtrack;
  CHECK(active.has_value());
  CHECK(active->target_actor_id == 77);
  CHECK_NEAR(active->turn_speed, 0.5, 1e-9);
  CHECK(active->realign_start);
  CHECK(!active->realign_cont);
  CHECK(!sample_playback(scene, 3.5).actors[0].headtrack.has_value());

  CutTrack defaults;
  defaults.type_id = 28;
  CHECK_NEAR(defaults.headtrack_speed, 1.0, 1e-9);
}

void test_jump_to_place_look_at_orientation() {
  CutScene scene;
  CutActor actor;
  actor.tag = "A";
  actor.index = 4;
  CutTrack jump;
  jump.type_id = 25;
  jump.start = 0.0;
  jump.end = 1e10;
  jump.target = "pc";
  jump.look_at = "look";
  actor.tracks.push_back(jump);
  scene.actors.push_back(actor);

  Stage stage;
  StagePlace pc;
  pc.tag = "pc";
  pc.position = {0.0, 0.0, 0.0};
  pc.orientation = {0.0, 0.0, 0.0, 1.0};
  stage.places.push_back(pc);
  StagePlace look;
  look.tag = "look";
  look.position = {1.0, 0.0, 0.0};
  look.orientation = {0.0, 0.0, 0.0, 1.0};
  stage.places.push_back(look);

  const PlaybackSample sample = sample_playback(scene, 0.0, &stage, StagePlacement{});
  CHECK(sample.actors.size() == 1);
  CHECK_NEAR(sample.actors[0].orientation[2], -std::sqrt(0.5), 1e-5);
  CHECK_NEAR(sample.actors[0].orientation[3], std::sqrt(0.5), 1e-5);
}

void test_jump_to_camera_default_and_unresolved() {
  CutScene scene;
  CutActor master;
  master.tag = "MASTER";
  CutTrack active;
  active.type_id = 11;
  active.active_camera = 7;
  master.tracks.push_back(active);
  scene.actors.push_back(master);

  CutActor camera;
  camera.tag = "Primary Camera";
  camera.index = 7;
  CutTrack fov;
  fov.type_id = 13;
  fov.start = 0.0;
  fov.end = 1e10;
  fov.curves.push_back(constant_curve(45.0));
  camera.tracks.push_back(fov);
  CutTrack jump;
  jump.type_id = 24;
  jump.start = 0.0;
  jump.end = 1e10;
  jump.target = "actor2";
  jump.camera_default = 255;
  camera.tracks.push_back(jump);
  scene.actors.push_back(camera);

  Stage stage;
  StagePlace place;
  place.tag = "actor2";
  place.position = {0.0, 0.0, 0.0};
  place.orientation = {0.0, 0.0, 0.0, 1.0};
  place.default_camera = "cam2_1_2";
  stage.places.push_back(place);
  StageCamera rig;
  rig.tag = "cam2_1_2";
  rig.position = {2.0, 3.0, 1.0};
  rig.orientation = {0.0, 0.0, 0.0, 1.0};
  rig.fov = 28.0;
  stage.cameras.push_back(rig);

  const PlaybackSample resolved = sample_playback(scene, 1.0, &stage, StagePlacement{});
  CHECK(resolved.camera_index == 7);
  CHECK_NEAR(resolved.camera_position[0], 2.0, 1e-6);
  CHECK_NEAR(resolved.camera_position[1], 3.0, 1e-6);
  CHECK_NEAR(resolved.camera_position[2], 1.0, 1e-6);
  CHECK_NEAR(resolved.camera_fov, 28.0, 1e-6);

  Stage empty;
  const PlaybackSample unresolved = sample_playback(scene, 1.0, &empty, StagePlacement{});
  CHECK_NEAR(unresolved.camera_position[0], 0.0, 1e-6);
  CHECK_NEAR(unresolved.camera_position[1], 0.0, 1e-6);
  CHECK_NEAR(unresolved.camera_position[2], 0.0, 1e-6);
  CHECK_NEAR(unresolved.camera_fov, 60.0, 1e-6);
}

void test_jump_to_camera_henchman_rig() {
  CutScene scene;
  scene.henchman_tag = "gen00fl_dog";
  CutActor master;
  master.tag = "MASTER";
  CutTrack active;
  active.type_id = 11;
  active.active_camera = 9;
  master.tracks.push_back(active);
  scene.actors.push_back(master);

  CutActor hench;
  hench.tag = "HENCH:gen00fl_dog";
  hench.index = 5;
  CutTrack place_jump;
  place_jump.type_id = 25;
  place_jump.start = 0.0;
  place_jump.end = 1e10;
  place_jump.target = "dog_spot";
  hench.tracks.push_back(place_jump);
  scene.actors.push_back(hench);

  CutActor camera;
  camera.tag = "Primary Camera";
  camera.index = 9;
  CutTrack jump;
  jump.type_id = 24;
  jump.start = 0.0;
  jump.end = 1e10;
  jump.camera_henchman = 255;
  camera.tracks.push_back(jump);
  scene.actors.push_back(camera);

  Stage stage;
  StagePlace place;
  place.tag = "dog_spot";
  place.position = {0.0, 0.0, 0.0};
  place.orientation = {0.0, 0.0, 0.0, 1.0};
  place.default_camera = "dog_cam";
  stage.places.push_back(place);
  StageCamera rig;
  rig.tag = "dog_cam";
  rig.position = {4.0, 5.0, 2.0};
  rig.orientation = {0.0, 0.0, 0.0, 1.0};
  rig.fov = 33.0;
  stage.cameras.push_back(rig);

  const PlaybackSample sample = sample_playback(scene, 0.0, &stage, StagePlacement{});
  CHECK_NEAR(sample.camera_position[0], 4.0, 1e-6);
  CHECK_NEAR(sample.camera_position[1], 5.0, 1e-6);
  CHECK_NEAR(sample.camera_position[2], 2.0, 1e-6);
  CHECK_NEAR(sample.camera_fov, 33.0, 1e-6);
}

void test_snap_to_walkmesh_and_jump_order() {
  CutScene scene;
  CutScene jump_scene;
  {
    CutActor actor;
    actor.tag = "A";
    actor.index = 1;
    actor.origin_pos = {1.0, 2.0, 10.0};
    CutTrack snap;
    snap.type_id = 38;
    snap.start = 0.0;
    snap.end = 1e10;
    actor.tracks.push_back(snap);
    CutActor with_snap = actor;
    CutActor without_snap = actor;
    without_snap.tracks.clear();
    scene.actors.push_back(with_snap);
    jump_scene.actors.push_back(without_snap);
  }
  int calls = 0;
  double first_ceiling = 0.0;
  GroundHeightQuery ground = [&](double x, double y, double ceiling) -> std::optional<double> {
    (void)x;
    (void)y;
    if (calls == 0) {
      first_ceiling = ceiling;
    }
    ++calls;
    return 5.0;
  };
  const PlaybackSample snapped = sample_playback(scene, 0.0, nullptr, StagePlacement{}, ground);
  CHECK_NEAR(snapped.actors[0].position[2], 5.0, 1e-6);
  CHECK_NEAR(first_ceiling, 12.0, 1e-6);
  const PlaybackSample unchanged = sample_playback(jump_scene, 0.0);
  CHECK_NEAR(unchanged.actors[0].position[2], 10.0, 1e-6);

  CutActor jump_actor;
  jump_actor.tag = "A";
  jump_actor.index = 2;
  CutTrack jump;
  jump.type_id = 25;
  jump.start = 0.0;
  jump.end = 1e10;
  jump.target = "p";
  jump_actor.tracks.push_back(jump);
  CutTrack gad;
  gad.type_id = 4;
  gad.start = 0.0;
  gad.end = 1e10;
  gad.clip = "walk";
  gad.play_gad = 1;
  gad.gad_positions = {0.0, 0.0, 0.0, 1.0};
  gad.gad_rotations = {0.0, 0.0, 0.0, 0.0, 1.0};
  jump_actor.tracks.push_back(gad);
  Stage stage;
  StagePlace place;
  place.tag = "p";
  place.position = {0.0, 0.0, 0.0};
  place.orientation = {0.0, 0.0, 0.0, 1.0};
  stage.places.push_back(place);

  CutScene cad;
  cad.actors.push_back(jump_actor);
  GroundHeightQuery flat = [](double, double, double) -> std::optional<double> { return 3.0; };
  const PlaybackSample after_gad = sample_playback(cad, 0.0, &stage, StagePlacement{}, flat);
  CHECK_NEAR(after_gad.actors[0].position[2], 4.0, 1e-6);

  CutActor grounded_actor = jump_actor;
  CutTrack snap;
  snap.type_id = 38;
  snap.start = 0.0;
  snap.end = 1e10;
  grounded_actor.tracks.push_back(snap);
  CutScene grounded_scene;
  grounded_scene.actors.push_back(grounded_actor);
  const PlaybackSample grounded =
      sample_playback(grounded_scene, 0.0, &stage, StagePlacement{}, flat);
  CHECK_NEAR(grounded.actors[0].position[2], 3.0, 1e-6);
}

void test_camera_look_at_amendments() {
  CutScene scene;
  CutActor master;
  master.tag = "MASTER";
  CutTrack active;
  active.type_id = 11;
  active.active_camera = 1;
  master.tracks.push_back(active);
  scene.actors.push_back(master);

  CutActor camera;
  camera.tag = "Primary Camera";
  camera.index = 1;
  CutTrack jump_cam;
  jump_cam.type_id = 24;
  jump_cam.start = 0.0;
  jump_cam.end = 1e10;
  jump_cam.target = "rig";
  camera.tracks.push_back(jump_cam);
  scene.actors.push_back(camera);

  auto add_jump_actor = [&scene](const char* tag, int index, const char* place) {
    CutActor actor;
    actor.tag = tag;
    actor.index = index;
    CutTrack jump;
    jump.type_id = 25;
    jump.start = 0.0;
    jump.end = 1e10;
    jump.target = place;
    actor.tracks.push_back(jump);
    scene.actors.push_back(actor);
  };
  add_jump_actor("PRI", 2, "tgt");
  add_jump_actor("SEC", 3, "src");

  Stage stage;
  StagePlace src;
  src.tag = "src";
  src.position = {0.0, 0.0, 0.0};
  src.orientation = {0.0, 0.0, 0.0, 1.0};
  stage.places.push_back(src);
  StagePlace tgt;
  tgt.tag = "tgt";
  tgt.position = {6.0, 0.0, 0.0};
  tgt.orientation = {0.0, 0.0, 0.0, 1.0};
  stage.places.push_back(tgt);

  StageCamera rig;
  rig.tag = "rig";
  rig.position = {0.0, 5.0, 2.0};
  rig.orientation = {0.0, 0.0, 0.0, 1.0};
  rig.fov = 30.0;
  rig.looking_at_type = 1;
  rig.looking_at_primary = "tgt";
  rig.looking_at_secondary = "src extra";
  rig.looking_from = "";
  stage.cameras.push_back(rig);
  GroundHeightQuery ground = [](double x, double, double) -> std::optional<double> {
    if (std::fabs(x - 6.0) < 1e-9) {
      return 7.0;
    }
    if (std::fabs(x) < 1e-9) {
      return 1.0;
    }
    return std::nullopt;
  };
  ActorHeightQuery height = [](const CutActor& actor) {
    if (actor.tag == "PRI") {
      return 2.75;
    }
    if (actor.tag == "SEC") {
      return 2.25;
    }
    return 1.75;
  };
  const PlaybackSample heighth = sample_playback(scene, 0.0, &stage, StagePlacement{}, ground, height);
  CHECK_NEAR(heighth.camera_position[2], 6.75, 1e-6);

  stage.cameras[0].looking_at_type = 3;
  stage.cameras[0].looking_at_secondary.clear();
  const PlaybackSample ground_only =
      sample_playback(scene, 0.0, &stage, StagePlacement{}, ground, height);
  CHECK_NEAR(ground_only.camera_position[2], 9.0, 1e-6);

  stage.cameras[0].looking_at_type = 2;
  stage.cameras[0].looking_from = "src";
  stage.cameras[0].looking_at_primary = "tgt";
  // SEC becomes the source (3.5 m) and PRI the target (1.75 m).
  CutScene pitch_scene = scene;
  pitch_scene.actors[3].tag = "SRC";
  pitch_scene.actors[2].tag = "TGT";
  ActorHeightQuery pitch_heights = [](const CutActor& actor) {
    return actor.tag == "SRC" ? 3.5 : 1.75;
  };
  const PlaybackSample pitch =
      sample_playback(pitch_scene, 0.0, &stage, StagePlacement{}, {}, pitch_heights);
  CHECK_NEAR(pitch.camera_position[2], 4.0, 1e-6);
  const double angle = std::atan(-0.4);
  CHECK_NEAR(pitch.camera_orientation[0], std::sin(angle * 0.5), 1e-5);
  CHECK_NEAR(pitch.camera_orientation[3], std::cos(angle * 0.5), 1e-5);
}

}  // namespace

int main() {
  try {
    test_curve_semantics();
    test_orientation_follows_curve();
    test_playback_sampling();
    test_conversation_camera_turn_offset_handoff();
    test_headtracking_sample();
    test_jump_to_place_look_at_orientation();
    test_jump_to_camera_default_and_unresolved();
    test_jump_to_camera_henchman_rig();
    test_snap_to_walkmesh_and_jump_order();
    test_camera_look_at_amendments();
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  std::cout << "cutscene playback tests passed\n";
  return 0;
}
