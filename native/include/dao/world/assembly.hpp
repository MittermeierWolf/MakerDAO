#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/world/animation.hpp"
#include "dao/world/cub.hpp"
#include "dao/world/cutscene.hpp"

namespace dao::world {

/// Summary of a resolved ``.ani`` clip (digest of the decoded animation).
struct ClipSummary {
  std::string file;
  double length = 0.0;
  std::size_t channels = 0;
  std::uint64_t digest = 0;
};

/// One blend-tree node with its resolved clip (if any).
struct AssembledNode {
  std::string name;
  std::string clip;
  double weight = 0.0;
  std::array<int, 4> links{-1, -1, -1, -1};
  bool has_summary = false;
  ClipSummary summary;
  bool has_animation = false;
  Animation animation;
};

/// A playable cutscene: stage + actors + blend tree with resolved clips.
struct CutScenePlan {
  std::string tag;
  double duration = 0.0;
  std::string cub_file;
  std::string cub_name;
  std::vector<AssembledNode> nodes;
  std::vector<CutActor> actors;
  std::vector<std::string> missing;
  std::uint64_t digest = 0;
};

class AssemblyError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Resolve ``.cut`` → ``.cub`` → every ``.ani`` and build the plan.
[[nodiscard]] CutScenePlan assemble_cutscene(const std::filesystem::path& root,
                                             std::string_view cut_name);

/// FNV-1a 64 over the canonical plan encoding shared with Python.
[[nodiscard]] std::uint64_t digest_plan(const CutScenePlan& plan);

/// FNV-1a 64 over the channel samples at ``t`` (shared with Python).
[[nodiscard]] std::uint64_t digest_samples(const CutScenePlan& plan, double t);

}  // namespace dao::world
