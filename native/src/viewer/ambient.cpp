// Ambient animation pattern resolution implementation.
#include "viewer/ambient.hpp"
#include "viewer/look_at.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dao::viewer {

AmbientAnimations::AmbientAnimations(const ResourceManager& manager) {
  if (std::getenv("DAO_TRACE_VIEWER") != nullptr) {
    std::printf("viewer-trace: after ambient setup\n");
    std::fflush(stdout);
  }
      const auto value_double = [](const dao::gff4::Value4& v) -> double {
        if (v.kind == dao::gff4::ValueKind::number) return v.number;
        if (v.kind == dao::gff4::ValueKind::integer) return static_cast<double>(v.integer);
        if (v.kind == dao::gff4::ValueKind::numbers && !v.numbers.empty()) {
          return v.numbers.front();
        }
        return 0.0;
      };
      const auto trim_text = [](std::string text) {
        const auto nul = text.find('\0');
        if (nul != std::string::npos) text.resize(nul);
        while (!text.empty() && (text.back() == '\0' || text.back() == ' ')) {
          text.pop_back();
        }
        return text;
      };
      std::vector<std::byte> pattern_bytes;
      if (la_read_payload_non_v22(manager, "ambient_anim_patterns.gda", pattern_bytes)) {
        try {
          const auto document =
              dao::gff4::parse_gff4(pattern_bytes, "ambient_anim_patterns.gda", 1'000'000);
          if (document.top_level) {
            if (const auto* rows_field = document.top_level->get(10003);
                rows_field != nullptr && rows_field->value.kind == dao::gff4::ValueKind::list) {
              for (const auto& row_value : rows_field->value.list) {
                if (row_value.kind != dao::gff4::ValueKind::struct_value || !row_value.structure) {
                  continue;
                }
                const auto& row = *row_value.structure;
                const auto* id_field = row.get(10005);
                if (id_field == nullptr ||
                    id_field->value.kind != dao::gff4::ValueKind::integer) {
                  continue;
                }
                AmbientPatternRow entry;
                if (const auto* type_field = row.get(10007);
                    type_field != nullptr &&
                    type_field->value.kind == dao::gff4::ValueKind::integer) {
                  entry.type = static_cast<int>(type_field->value.integer);
                }
                const auto* count_field = row.get(10008);
                const int count =
                    count_field != nullptr &&
                            count_field->value.kind == dao::gff4::ValueKind::integer
                        ? static_cast<int>(count_field->value.integer)
                        : 0;
                for (int offset = 0; offset < 13; ++offset) {
                  const auto* value_field = row.get(static_cast<std::uint32_t>(10009 + offset));
                  if (value_field == nullptr) {
                    break;
                  }
                  if (offset >= count) {
                    break;
                  }
                  entry.values.push_back(value_double(value_field->value));
                }
                ambient_patterns_.emplace(static_cast<int>(id_field->value.integer),
                                         std::move(entry));
              }
            }
          }
        } catch (const std::exception&) {
          ambient_patterns_.clear();
        }
      }
      std::vector<std::byte> anim_bytes;
      if (la_read_payload_non_v22(manager, "anim_base.gda", anim_bytes)) {
        try {
          const auto document = dao::gff4::parse_gff4(anim_bytes, "anim_base.gda", 1'000'000);
          if (document.top_level) {
            if (const auto* rows_field = document.top_level->get(10003);
                rows_field != nullptr && rows_field->value.kind == dao::gff4::ValueKind::list) {
              for (const auto& row_value : rows_field->value.list) {
                if (row_value.kind != dao::gff4::ValueKind::struct_value || !row_value.structure) {
                  continue;
                }
                const auto& row = *row_value.structure;
                const auto* id_field = row.get(10005);
                if (id_field == nullptr ||
                    id_field->value.kind != dao::gff4::ValueKind::integer) {
                  continue;
                }
                AmbientAnimRow entry;
                if (const auto* type_field = row.get(10008);
                    type_field != nullptr &&
                    type_field->value.kind == dao::gff4::ValueKind::integer) {
                  entry.type = static_cast<int>(type_field->value.integer);
                }
                if (const auto* tree_field = row.get(10009);
                    tree_field != nullptr &&
                    tree_field->value.kind == dao::gff4::ValueKind::text) {
                  entry.tree = trim_text(tree_field->value.text);
                }
                if (const auto* next_field = row.get(10012);
                    next_field != nullptr &&
                    next_field->value.kind == dao::gff4::ValueKind::integer) {
                  entry.next = static_cast<int>(next_field->value.integer);
                }
                ambient_anims_.emplace(static_cast<int>(id_field->value.integer), std::move(entry));
              }
            }
          }
        } catch (const std::exception&) {
          ambient_anims_.clear();
        }
      }
      std::vector<std::byte> humanoid_bytes;
      if (la_read_payload_non_v22(manager, "humanoid.anb", humanoid_bytes)) {
        try {
          const auto tree = dao::world::parse_cub(humanoid_bytes, "humanoid.anb");
          for (const auto& node : tree.nodes) {
            if (!node.name.empty() && !node.clip.empty()) {
              humanoid_clips_[lower_text(node.name)] = node.clip;
            }
          }
        } catch (const std::exception&) {
          humanoid_clips_.clear();
        }
      }
}

std::pair<std::string, double> AmbientAnimations::idle_for(std::string_view tag) const {
      // Default standing behaviour when no AMBIENT_ANIM_PATTERN resolves:
      // anim_base row 1 ("pause", mh_m.p.ani), the male/female standing idle
      // loop. Do not substitute the cs_crowd clips here: their loops include a
      // foot-shift/step motion that the shipped area data does not ask for.
      std::uint64_t hash = 1469598103934665603ULL;
      for (const char character : tag) {
        hash ^= static_cast<std::uint8_t>(character);
        hash *= 1099511628211ULL;
      }
      const double phase = static_cast<double>((hash >> 8) % 6000ULL) / 1000.0;
      return {std::string("mh_m.p.ani"), phase};
    
}

std::string AmbientAnimations::clip_for_anim_id(int id, int* out_next) const {
  int current = id;
  for (int depth = 0; depth < 8 && current > 0; ++depth) {
    const auto anim_it = ambient_anims_.find(current);
    if (anim_it == ambient_anims_.end()) {
      break;
    }
    if (!anim_it->second.tree.empty()) {
      const auto clip_it = humanoid_clips_.find(lower_text(anim_it->second.tree));
      if (clip_it != humanoid_clips_.end() && !clip_it->second.empty()) {
        if (out_next != nullptr) {
          *out_next = anim_it->second.next;
        }
        return clip_it->second;
      }
    }
    if (anim_it->second.next <= 0 || anim_it->second.next == current) {
      break;
    }
    current = anim_it->second.next;
  }
  return {};
}

std::pair<std::string, double> AmbientAnimations::ambient_for(std::string_view tag, int pattern,
                                                              std::string_view model,
                                                              const ResourceManager* manager) const {
      const auto phase = idle_for(tag).second;
      if (pattern > 0) {
        const auto pattern_it = ambient_patterns_.find(pattern);
        if (pattern_it != ambient_patterns_.end()) {
          std::vector<int> ids;
          for (const double raw : pattern_it->second.values) {
            const int id = static_cast<int>(std::floor(raw + 0.0001));
            if (id > 0) {
              ids.push_back(id);
            }
          }
          const auto clip_for = [&](int id) -> std::string {
            const auto anim_it = ambient_anims_.find(id);
            if (anim_it == ambient_anims_.end() || anim_it->second.tree.empty()) {
              return {};
            }
            const auto clip_it = humanoid_clips_.find(lower_text(anim_it->second.tree));
            return clip_it != humanoid_clips_.end() ? clip_it->second : std::string();
          };
          for (const int start : ids) {
            int current = start;
            for (int depth = 0; depth < 8; ++depth) {
              const auto anim_it = ambient_anims_.find(current);
              if (anim_it == ambient_anims_.end()) {
                break;
              }
              if (anim_it->second.type == 5) {
                const std::string clip = clip_for(current);
                if (!clip.empty()) {
                  return {clip, phase};
                }
                break;
              }
              if (anim_it->second.next <= 0 || anim_it->second.next == current) {
                break;
              }
              current = anim_it->second.next;
            }
          }
          for (const int id : ids) {
            const std::string clip = clip_for(id);
            if (!clip.empty()) {
              return {clip, phase};
            }
          }
        }
      }
      // Non-humanoid models (e.g. c_rata) must not sample the humanoid
      // mh_m.p.ani fallback: shared node names retarget the humanoid root
      // rotation and tip the rat upright. Try the model-derived pause clip.
      if (manager != nullptr && !model.empty()) {
        std::string base = lower_text(std::string(model));
        const auto nul = base.find('\0');
        if (nul != std::string::npos) base.resize(nul);
        std::vector<std::string> candidates;
        candidates.push_back(base);
        if (base.size() > 1) candidates.push_back(base.substr(0, base.size() - 1));
        if (base.size() > 2) candidates.push_back(base.substr(0, base.size() - 2));
        for (const auto& candidate : candidates) {
          if (!candidate.empty() && !manager->resolve(candidate + ".pause.ani").missing()) {
            return {candidate + ".pause.ani", phase};
          }
        }
      }
      return idle_for(tag);
    
}

}  // namespace dao::viewer
