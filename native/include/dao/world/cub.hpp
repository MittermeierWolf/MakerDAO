#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace dao::world {

/// One node of a ``.cub`` blend tree.
struct CubNode {
  std::string name;
  std::string clip;
  double weight = 0.0;
  /// Legacy four-int view of GFF fields 0xfbb..0xfbe (flags, first child,
  /// child count, parent).  ``links[0]`` is the playback flags.
  std::array<int, 4> links{-1, -1, -1, -1};
  /// GFF 0xfbb ``AnimationTreeNodeFlags``; bit 0 = NoLoop, so looping clips
  /// have ``(playback_flags & 1) == 0`` (ModelAnimationTree::IsLooping).
  int playback_flags = 0;
};

/// A ``.cub`` blend tree (``ANBT V1.0``). Mirrors ``dao_port.cub``.
struct CubTree {
  std::string name;
  std::vector<CubNode> nodes;
  std::uint64_t digest = 0;
};

class CubTreeError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

[[nodiscard]] CubTree parse_cub(std::span<const std::byte> data, std::string source = {});

[[nodiscard]] CubTree read_cub(const std::filesystem::path& path);

[[nodiscard]] std::uint64_t digest_cub(const CubTree& tree);

}  // namespace dao::world
