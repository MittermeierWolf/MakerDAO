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
  CHECK(sample_playback(scene, 3.5).actors[2].clips.empty());
  CHECK(sample_playback(scene, 2.0).digest == sample.digest);
  CHECK(sample_playback(scene, 1.0).digest != sample.digest);
}

}  // namespace

int main() {
  try {
    test_curve_semantics();
    test_playback_sampling();
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  std::cout << "cutscene playback tests passed\n";
  return 0;
}
