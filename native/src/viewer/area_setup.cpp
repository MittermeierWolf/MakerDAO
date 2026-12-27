#include "viewer/area_setup.hpp"

namespace dao::viewer {

bool resolve_cut_player_female(const ResourceManager& manager,
                               const std::vector<std::pair<std::string, std::string>>& cut_roles,
                               const std::string& player_template) {
  bool cut_player_female = false;
  {
    std::string player_entry;
    for (const auto& role : cut_roles) {
      if (lower_text(role.first) == "player") {
        player_entry = role.second;
      }
    }
    if (player_entry.empty()) {
      player_entry = player_template;
    }
    if (!player_entry.empty()) {
      std::string entry = player_entry;
      if (entry.size() < 4 || entry.substr(entry.size() - 4) != ".utc") {
        entry += ".utc";
      }
      const auto resolution = manager.resolve(entry);
      if (!resolution.missing()) {
        try {
          const auto document =
              dao::gff3::parse_gff3(manager.read_resolution(resolution), resolution.winner->name);
          if (document.root) {
            cut_player_female = dao::world::gender_code(*document.root) == "hf";
          }
        } catch (const std::exception&) {
        }
      }
    }
  }
  return cut_player_female;
}

CutPlaybackResult load_cut_playback(CutPlaybackState& state) {
  auto& manager = state.manager;
  auto& limit = state.limit;
  const bool limit_given = state.limit_given;
  const auto& cut_name = state.cut_name;
  const auto& area_name = state.area_name;
  const auto cut_time = state.cut_time;
  const auto& conversation_turn_offset = state.conversation_turn_offset;
  auto& cut_scene_data = state.cut_scene_data;
  auto& active_cut_name = state.active_cut_name;
  auto& cut_has_stage = state.cut_has_stage;
  auto& cut_stage_data = state.cut_stage_data;
  auto& cut_stage_placement = state.cut_stage_placement;
  auto& cut_sample = state.cut_sample;
  auto& cut_actor_heights = state.cut_actor_heights;
  auto& cut_cub_nodes = state.cut_cub_nodes;
  auto& cut_actor_by_tag = state.cut_actor_by_tag;
  auto& cut_actor_by_suffix = state.cut_actor_by_suffix;
  if (!limit_given) {
    limit = 1000000;
  }
  std::string cut_entry = cut_name;
  if (cut_entry.size() < 4 || cut_entry.substr(cut_entry.size() - 4) != ".cut") {
    cut_entry += ".cut";
  }
  const auto cut_resolution = manager.resolve(cut_entry);
  if (cut_resolution.missing()) {
    std::cerr << "dao-area-view: cutscene not found: " << cut_entry << '\n';
    return {false, 1};
  }
  if (cut_resolution.winner->version && *cut_resolution.winner->version == "V2.2") {
    std::cerr << "dao-area-view: cutscene is in protected V2.2 content\n";
    return {false, 1};
  }
  const auto cut_bytes = manager.read_resolution(cut_resolution);
  cut_scene_data.reset();
  cut_stage_data.reset();
  cut_has_stage = false;
  cut_sample.reset();
  cut_cub_nodes.clear();
  cut_actor_by_tag.clear();
  cut_actor_by_suffix.clear();
  cut_actor_heights.clear();
  cut_scene_data = dao::world::parse_cut(cut_bytes, cut_resolution.winner->name);
  active_cut_name = cut_entry;
  const auto& scene = *cut_scene_data;
  dao::world::Stage stage;
  cut_has_stage = dao::world::load_stage(manager, scene.stage, stage);
  if (cut_has_stage) {
    cut_stage_data = std::move(stage);
  }
  std::string cut_area = scene.area.empty() ? area_name : scene.area;
  if (cut_area.size() < 4 || cut_area.substr(cut_area.size() - 4) != ".are") {
    cut_area += ".are";
  }
  cut_stage_placement = dao::world::stage_world_placement(manager, cut_area, scene.stage);
  cut_sample =
      dao::world::sample_playback(scene, cut_time, cut_has_stage ? &*cut_stage_data : nullptr,
                                  cut_stage_placement, {}, {}, conversation_turn_offset);
  cut_actor_heights.assign(cut_sample->actors.size(), 1.75);
  if (!scene.cub.empty()) {
    std::string cub_entry = scene.cub;
    if (cub_entry.size() < 4 || cub_entry.substr(cub_entry.size() - 4) != ".cub") {
      cub_entry += ".cub";
    }
    const auto cub_resolution = manager.resolve(cub_entry);
    if (!cub_resolution.missing()) {
      const auto tree = dao::world::parse_cub(manager.read_resolution(cub_resolution),
                                              cub_resolution.winner->name);
      for (const auto& node : tree.nodes) {
        cut_cub_nodes.emplace(lower_text(node.name), node);
      }
    }
  }
  for (std::size_t index = 0; index < cut_sample->actors.size(); ++index) {
    const auto& actor = cut_sample->actors[index];
    cut_actor_by_tag[lower_text(actor.tag)].push_back(index);
    const auto colon = actor.tag.find(':');
    if (colon != std::string::npos) {
      cut_actor_by_suffix[lower_text(actor.tag.substr(colon + 1))].push_back(index);
    }
  }
  std::cout << "cutscene " << cut_entry << " t=" << cut_time << " area=" << scene.area
            << " stage=" << scene.stage << " camera=" << cut_sample->camera_index
            << " fov=" << cut_sample->camera_fov << " actors=" << cut_sample->actors.size() << '\n';
  return {true, 0};
}

AreaEnvironmentResult load_area_environment(const ResourceManager& manager,
                                            const dao::content::Resolution& area_resolution) {
  AreaEnvironmentResult result;
  auto& area_env = result.area_env;
  auto& navigation = result.navigation;
  // The ARE names its environment (``Layout``); it drives both the room
  // geometry and the navigation grid lookup.
  try {
    const auto document = dao::gff3::parse_gff3(manager.read_resolution(area_resolution),
                                                area_resolution.winner->name);
    if (document.root) {
      if (const auto* layout = document.root->find("Layout")) {
        if (const auto* text = std::get_if<std::string>(&layout->value.storage)) {
          area_env = *text;
          while (!area_env.empty() && (area_env.back() == '\0' || area_env.back() == ' ')) {
            area_env.pop_back();
          }
        }
      }
    }
  } catch (const std::exception&) {
    area_env.clear();
  }
  if (const auto layout_path = find_area_layout(manager.root(), area_env)) {
    try {
      std::ifstream input(*layout_path, std::ios::binary);
      std::vector<char> bytes((std::istreambuf_iterator<char>(input)),
                              std::istreambuf_iterator<char>());
      navigation = dao::world::NavGrid::parse_from_arl(
          std::as_bytes(std::span(bytes.data(), bytes.size())), *layout_path);
    } catch (const std::exception&) {
      navigation.reset();
    }
  }
  return result;
}

std::vector<std::pair<std::string, std::string>> build_active_party(
    const ResourceManager& manager, const std::vector<std::string>& party_templates,
    bool cut_requested) {
  std::vector<std::pair<std::string, std::string>> active_party;
  std::map<std::string, std::string> template_tag_cache;
  {
    const auto template_tag = [&](const std::string& utc) -> std::string {
      const auto cached = template_tag_cache.find(utc);
      if (cached != template_tag_cache.end()) {
        return cached->second;
      }
      std::string tag;
      const auto res = manager.resolve(utc + ".utc");
      if (!res.missing() && !(res.winner->version && *res.winner->version == "V2.2")) {
        try {
          const auto doc = dao::gff3::parse_gff3(manager.read_resolution(res), res.winner->name);
          if (doc.root != nullptr) {
            const auto* tag_field = doc.root->find("Tag");
            if (tag_field != nullptr) {
              if (const auto* text = std::get_if<std::string>(&tag_field->value.storage)) {
                tag = *text;
                const auto nul = tag.find('\0');
                if (nul != std::string::npos) {
                  tag.resize(nul);
                }
              }
            }
          }
        } catch (const std::exception&) {
          tag.clear();
        }
      }
      template_tag_cache.emplace(utc, lower_text(tag));
      return template_tag_cache[utc];
    };
    for (const auto& utc : party_templates) {
      const std::string tag = template_tag(utc);
      active_party.emplace_back(tag.empty() ? lower_text(utc) : tag, utc);
    }
    if (cut_requested && !active_party.empty()) {
      std::cout << "cut party " << active_party.size() << " member(s):";
      for (std::size_t i = 0; i < active_party.size(); ++i) {
        std::cout << " [" << i << "] " << active_party[i].first << '=' << active_party[i].second;
      }
      std::cout << '\n';
    }
  }
  return active_party;
}

}  // namespace dao::viewer
