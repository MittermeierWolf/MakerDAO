#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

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

/// One spline chunk of a curve (``0x14e6`` value + points + tangents).
struct CurveKey {
  double value = 0.0;
  std::vector<CurvePoint> points;
  std::vector<CurveTangent> tangents;
};

/// One animated track of a cutscene actor (``0x1456`` slot).
struct CutTrack {
  int type_id = 0;
  double start = 0.0;
  double end = 0.0;
  std::string name;
  std::vector<CurveKey> curves;
};

/// One actor of a cutscene stage (``0x1450`` element).
struct CutActor {
  std::string tag;
  std::string template_name;
  int index = 0;
  std::vector<CutTrack> tracks;
};

/// A cutscene stage (``CUT V1.0``). Mirrors ``dao_port.cutscene``.
struct CutScene {
  std::string tag;
  std::string cub;
  double duration = 0.0;
  int flag = 0;
  std::vector<CurveKey> curves;
  std::vector<CutActor> actors;
  std::uint64_t digest = 0;
};

class CutSceneError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Parse a ``.cut`` payload: stage, camera curves, actors and their animated
/// tracks. Curve values are exposed raw (points/tangents), not interpolated.
[[nodiscard]] CutScene parse_cut(std::span<const std::byte> data, std::string source = {});

[[nodiscard]] CutScene read_cut(const std::filesystem::path& path);

/// FNV-1a 64 over the canonical little-endian encoding shared with Python.
[[nodiscard]] std::uint64_t digest_cut(const CutScene& scene);

}  // namespace dao::world
