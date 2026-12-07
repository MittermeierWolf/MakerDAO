#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace dao::world {

/// One animated track of a cutscene actor (``0x1456`` slot).
struct CutTrack {
  int type_id = 0;
  double start = 0.0;
  double end = 0.0;
  int keys = 0;
  std::string name;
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
  int curve_count = 0;
  std::vector<CutActor> actors;
  std::uint64_t digest = 0;
};

class CutSceneError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Parse a ``.cut`` payload. Camera curve payloads and keyframe values are not
/// decoded in this slice; only the stage/actor/track structure is modelled.
[[nodiscard]] CutScene parse_cut(std::span<const std::byte> data, std::string source = {});

[[nodiscard]] CutScene read_cut(const std::filesystem::path& path);

/// FNV-1a 64 over the canonical little-endian encoding shared with Python.
[[nodiscard]] std::uint64_t digest_cut(const CutScene& scene);

}  // namespace dao::world
