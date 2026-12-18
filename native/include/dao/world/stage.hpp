#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dao::world {

/// One named placement of a cutscene stage (``PLAC``, stage-local).
struct StagePlace {
  std::string tag;
  std::array<double, 3> position{0.0, 0.0, 0.0};
  std::array<double, 4> orientation{0.0, 0.0, 0.0, 1.0};
  std::string default_camera;
};

/// One reusable camera rig of a cutscene stage (``CAMR``, stage-local).
struct StageCamera {
  std::string tag;
  std::array<double, 3> position{0.0, 0.0, 0.0};
  std::array<double, 4> orientation{0.0, 0.0, 0.0, 1.0};
  std::vector<std::string> places_in_shot;
  double fov = 0.0;
  std::string looking_from;
  std::string looking_at_primary;
  std::string looking_at_secondary;
  int looking_at_type = 0;
};

/// A cutscene stage (``STG V1.0``). Mirrors ``dao_port.stage.Stage``.
struct Stage {
  std::vector<StagePlace> places;
  std::vector<StageCamera> cameras;
  std::uint64_t digest = 0;

  [[nodiscard]] const StagePlace* find_place(std::string_view tag) const;
  [[nodiscard]] const StageCamera* find_camera(std::string_view tag) const;
};

class StageError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

[[nodiscard]] Stage parse_stage(std::span<const std::byte> data, std::string source = {});
[[nodiscard]] Stage read_stage(const std::filesystem::path& path);
[[nodiscard]] std::uint64_t digest_stage(const Stage& stage);

}  // namespace dao::world
