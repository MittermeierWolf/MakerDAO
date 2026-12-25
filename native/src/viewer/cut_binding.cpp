// Cutscene lookup helpers (weapon tables, line text, facial sets).
#include "viewer/cut_binding.hpp"
#include "viewer/look_at.hpp"
#include "viewer/dialogue.hpp"
#include "viewer/audio.hpp"

#include <map>
#include <set>
#include <string>

namespace dao::viewer {

std::string cut_weapon_table(std::string_view item_tag) {
  const std::string lowered = lower_text(std::string(item_tag));
  std::vector<std::string> parts;
  std::size_t begin = 0;
  while (begin <= lowered.size()) {
    const std::size_t dot = lowered.find('_', begin);
    if (dot == std::string::npos) {
      parts.push_back(lowered.substr(begin));
      break;
    }
    parts.push_back(lowered.substr(begin, dot - begin));
    begin = dot + 1;
  }
  if (parts.size() < 5) {
    return {};
  }
  const std::string& kind = parts[2];
  const std::string& family = parts[4];
  if (kind == "wep") {
    if (family == "lsw") return "longsword_variation.gda";
    if (family == "gsw") return "greatsword_variation.gda";
    if (family == "lbw") return "longbow_variation.gda";
    if (family == "sbw") return "shortbow_variation.gda";
    if (family == "cbw") return "crossbow_variation.gda";
    if (family == "mce" || family == "mac") return "mace_variation.gda";
    if (family == "mal") return "maul_variation.gda";
    if (family == "dgr") return "dagger_variation.gda";
    if (family == "axe") return "waraxe_variation.gda";
    if (family == "bax" || family == "gax") return "battleaxe_variation.gda";
    if (family == "stf") return "staff_variation.gda";
    if (family == "wnd") return "wand_variation.gda";
  } else if (kind == "arm" && parts[3] == "shd") {
    if (family == "lrg") return "lround_shield_variation.gda";
    if (family == "kit") return "kite_shield_variation.gda";
    if (family == "twr") return "tower_shield_variation.gda";
    if (family == "sml") return "sround_shield_variation.gda";
  }
  return {};
}

std::string resolve_cut_node_name(const ResourceManager& manager, std::map<int, std::string>& cut_weapon_part_names, int node_id) {

      if (cut_weapon_part_names.empty()) {
        const auto table = la_read_gda(manager, "weaponparts.gda");
        if (table.has_value()) {
          for (const auto& row : table->rows) {
            const auto* id_field = row->get(10005);
            const auto* name_field = la_gda_cell(*table, row, 0x90028895);
            if (id_field == nullptr ||
                id_field->value.kind != dao::gff4::ValueKind::integer ||
                name_field == nullptr ||
                name_field->value.kind != dao::gff4::ValueKind::text) {
              continue;
            }
            cut_weapon_part_names.emplace(static_cast<int>(id_field->value.integer),
                                         trim_nul(name_field->value.text));
          }
        }
      }
      const auto found = cut_weapon_part_names.find(node_id);
      return found != cut_weapon_part_names.end() ? found->second : std::string();
}

std::string resolve_cut_line_text(const std::filesystem::path& root, TalkTexts& cut_texts, bool& cut_texts_loaded, int strref) {

      if (strref == 0) {
        return {};
      }
      if (!cut_texts_loaded) {
        cut_texts = load_talk_tables(root);
        cut_texts_loaded = true;
      }
      const auto found = cut_texts.find(static_cast<std::uint32_t>(strref));
      std::string text = found != cut_texts.end() ? found->second : std::string();
      while (!text.empty() && (text.back() == '\0' || text.back() == '\n')) {
        text.pop_back();
      }
      return text;
}

bool resolve_voice_sample_in_bank(const std::filesystem::path& root, std::map<std::string, std::set<std::string>>& cut_voice_bank_samples, const std::string& project, const std::string& group) {

      const std::string key = lower_text(project);
      auto found = cut_voice_bank_samples.find(key);
      if (found == cut_voice_bank_samples.end()) {
        std::set<std::string> names;
        const auto path = find_voice_bank_path(root, project);
        if (!path.empty()) {
          const auto bytes = read_file_bytes(path);
          if (bytes.has_value()) {
            try {
              const auto bank = dao::audio::read_fsb(*bytes);
              for (const auto& sample : bank.samples) {
                names.insert(lower_text(sample.name));
              }
            } catch (const std::exception&) {
            }
          }
        }
        found = cut_voice_bank_samples.emplace(key, std::move(names)).first;
      }
      return found->second.count(lower_text(group) + ".wav") > 0;
}

const dao::world::FxActorBlueprint* resolve_face_blueprint(const ResourceManager& manager, std::map<std::string, dao::world::FxActorBlueprint>& cut_face_blueprints, const std::string& requested) {

      std::string key = lower_text(requested);
      if (key.size() < 4 || key.substr(key.size() - 4) != ".fxa") {
        key += ".fxa";
      }
      const auto cached = cut_face_blueprints.find(key);
      if (cached != cut_face_blueprints.end()) {
        return &cached->second;
      }
      const auto resolution = manager.resolve(key);
      if (resolution.missing()) {
        return nullptr;
      }
      try {
        auto blueprint = dao::world::read_fxa(manager.read_resolution(resolution));
        const auto [inserted, _] =
            cut_face_blueprints.emplace(key, std::move(blueprint));
        return &inserted->second;
      } catch (const std::exception&) {
        return nullptr;
      }
}

const dao::world::FxAnimSet* resolve_face_set(const ResourceManager& manager, std::map<std::string, dao::world::FxAnimSet>& cut_face_sets, const std::string& requested) {

      std::string key = lower_text(requested);
      if (key.size() < 4 || key.substr(key.size() - 4) != ".fxe") {
        key += ".fxe";
      }
      const auto cached = cut_face_sets.find(key);
      if (cached != cut_face_sets.end()) {
        return &cached->second;
      }
      const auto resolution = manager.resolve(key);
      if (resolution.missing()) {
        return nullptr;
      }
      try {
        auto set = dao::world::read_fxe(manager.read_resolution(resolution));
        const auto [inserted, _] = cut_face_sets.emplace(key, std::move(set));
        return &inserted->second;
      } catch (const std::exception&) {
        return nullptr;
      }
}

}  // namespace dao::viewer
