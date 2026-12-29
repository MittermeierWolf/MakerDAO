#pragma once
// Ambient idle/pattern animation resolution for placed area creatures.
#include "viewer/support.hpp"
#include "viewer/common.hpp"

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dao::viewer {

class AmbientAnimations {
 public:
  explicit AmbientAnimations(const ResourceManager& manager);

  [[nodiscard]] std::pair<std::string, double> idle_for(std::string_view tag) const;
  [[nodiscard]] std::pair<std::string, double> ambient_for(std::string_view tag, int pattern,
                                                          std::string_view model = {},
                                                          const ResourceManager* manager = nullptr) const;
  /// Resolve an ``anim_base.gda`` row id (following its next chain) to the
  /// humanoid.anb clip name, for scripted CommandPlayAnimation (569).
  [[nodiscard]] std::string clip_for_anim_id(int id, int* out_next = nullptr) const;

 private:
  struct AmbientPatternRow {
    int type = 0;
    std::vector<double> values;
  };
  struct AmbientAnimRow {
    int type = 0;
    int next = 0;
    std::string tree;
  };
  std::map<int, AmbientPatternRow> ambient_patterns_;
  std::map<int, AmbientAnimRow> ambient_anims_;
  std::map<std::string, std::string> humanoid_clips_;
};

}  // namespace dao::viewer
