#pragma once
// Cutscene lookup helpers shared by the viewer shell.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/dialogue.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace dao::viewer {

std::string cut_weapon_table(std::string_view item_tag);
[[nodiscard]] std::string resolve_cut_node_name(const ResourceManager& manager, std::map<int, std::string>& cut_weapon_part_names, int node_id);
[[nodiscard]] std::string resolve_cut_line_text(const std::filesystem::path& root, TalkTexts& cut_texts, bool& cut_texts_loaded, int strref);
[[nodiscard]] bool resolve_voice_sample_in_bank(const std::filesystem::path& root, std::map<std::string, std::set<std::string>>& cut_voice_bank_samples, const std::string& project, const std::string& group);
[[nodiscard]] const dao::world::FxActorBlueprint* resolve_face_blueprint(const ResourceManager& manager, std::map<std::string, dao::world::FxActorBlueprint>& cut_face_blueprints, const std::string& requested);
[[nodiscard]] const dao::world::FxAnimSet* resolve_face_set(const ResourceManager& manager, std::map<std::string, dao::world::FxAnimSet>& cut_face_sets, const std::string& requested);

}  // namespace dao::viewer
