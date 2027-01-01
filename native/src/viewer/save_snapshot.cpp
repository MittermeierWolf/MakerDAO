#include "viewer/save_snapshot.hpp"
#include "dao/content/script_vm.hpp"

namespace dao::viewer {

namespace {

void sync_party_approvals(dao::content::SaveGame& save,
                          const dao::content::GameState* script_state) {
  if (script_state == nullptr) {
    return;
  }
  save.party_approvals.clear();
  const auto object_id_for = [&](const std::string& tag) -> std::uint32_t {
    const std::string wanted = lower_text(tag);
    if (wanted.empty()) {
      return 0;
    }
    for (const auto& follower : save.party_followers) {
      if (lower_text(follower.tag) == wanted ||
          lower_text(follower.template_resref) == wanted) {
        return static_cast<std::uint32_t>(follower.object_id);
      }
    }
    for (const auto& area : save.areas) {
      for (const auto& creature : area.creatures) {
        if (lower_text(creature.tag) == wanted &&
            creature.object_id != 0) {
          return static_cast<std::uint32_t>(creature.object_id);
        }
      }
    }
    return 0;
  };
  for (const auto& [tag, rating] : script_state->follower_approval) {
    const std::uint32_t object_id = object_id_for(tag);
    if (object_id == 0) {
      continue;
    }
    dao::content::SavedApproval entry;
    entry.object_id = object_id;
    entry.approval = rating;
    if (const auto found = script_state->follower_approval_description.find(tag);
        found != script_state->follower_approval_description.end()) {
      entry.description_strref = found->second;
    }
    if (const auto text = script_state->follower_approval_description_text.find(tag);
        text != script_state->follower_approval_description_text.end()) {
      entry.description = text->second;
    }
    save.party_approvals.push_back(std::move(entry));
  }
  std::set<std::uint32_t> written;
  for (const auto& entry : save.party_approvals) {
    written.insert(entry.object_id);
  }
  for (const auto& follower : save.party_followers) {
    if (follower.object_id == 0) {
      continue;
    }
    const auto object_id = static_cast<std::uint32_t>(follower.object_id);
    if (written.count(object_id) != 0) {
      continue;
    }
    const auto lower = [](std::string value) {
      for (char& character : value) {
        character = static_cast<char>(
            std::tolower(static_cast<unsigned char>(character)));
      }
      return value;
    };
    const std::string probe = lower(follower.template_resref.empty() ? follower.tag
                                                                     : follower.template_resref);
    const std::string tag_lower = lower(follower.tag);
    if (!dao::content::is_companion_approval_id(probe)) {
      continue;
    }
    const bool is_dog = probe == "gen00fl_dog" || tag_lower == "gen00fl_dog";
    dao::content::SavedApproval entry;
    entry.object_id = object_id;
    entry.approval = is_dog ? 100 : 0;
    entry.description_strref = is_dog ? 371489u : 371487u;
    save.party_approvals.push_back(std::move(entry));
    written.insert(object_id);
  }
}

void sync_party_followers(dao::content::SaveGame& save,
                          const std::shared_ptr<dao::content::PlotState>& plot_state) {
  save.party_followers.clear();
  if (!plot_state || plot_state->followers.empty() || save.areas.empty()) {
    return;
  }
  const auto& creatures = save.areas.front().creatures;
  for (const auto& follower_id : plot_state->followers) {
    const std::string wanted = lower_text(follower_id);
    if (wanted.empty()) {
      continue;
    }
    const dao::content::SavedCreature* source = nullptr;
    for (const auto& saved : creatures) {
      if (lower_text(saved.tag) == wanted || lower_text(saved.template_resref) == wanted) {
        source = &saved;
        break;
      }
    }
    if (source == nullptr) {
      continue;
    }
    dao::content::SavedCreature entry = *source;
    if (entry.tag.empty()) {
      entry.tag = follower_id;
    }
    if (entry.template_resref.empty()) {
      entry.template_resref = follower_id;
    }
    entry.position = {0.0, 0.0, 0.0};
    entry.orientation = {0.0, 0.0, 0.0, 1.0};
    entry.health = 0;
    entry.max_health = 0;
    entry.active = true;
    save.party_followers.push_back(std::move(entry));
  }
}

void sync_triggers(dao::content::SaveGame& save, const std::vector<AreaObject>& area_objects) {
  if (save.areas.empty()) {
    return;
  }
  auto& triggers = save.areas.front().triggers;
  triggers.clear();
  for (const auto& object : area_objects) {
    if (object.kind != "trigger") {
      continue;
    }
    dao::content::SavedTrigger trigger;
    trigger.tag = object.tag.value_or("");
    trigger.template_resref = object.template_resref.value_or("");
    trigger.position = object.position;
    trigger.orientation = object.orientation;
    trigger.active = object.active.value_or(true);
    triggers.push_back(std::move(trigger));
  }
  save.areas.front().trigger_count = triggers.size();
}

}  // namespace

std::optional<dao::content::SaveGame> build_save_snapshot(SaveSnapshotInput& input) {
  const std::vector<AreaObject>& area_objects = *input.area_objects;
  const std::string& area_name = *input.area_name;
  const std::optional<dao::content::SaveGame>& loaded_save = *input.loaded_save;
  const std::string& player_template = *input.player_template;
  const std::string& hero_gender = *input.hero_gender;
  const std::string& hero_race = *input.hero_race;
  const std::string& hero_class = *input.hero_class;
  const std::shared_ptr<dao::content::PlotTable>& plot_table = *input.plot_table;
  const std::shared_ptr<dao::content::PlotState>& plot_state = *input.plot_state;
  const std::vector<DoorBody>& doors = *input.doors;
  const std::string& current_character_name = *input.character_name;
  const std::string& current_area_display_name = *input.area_display_name;
  const std::string& save_name = *input.save_name;
  const double player_x = input.player_x;
  const double player_y = input.player_y;
  const double player_z = input.player_z;
  const double player_yaw = input.player_yaw;
  const std::int32_t current_time_played = input.time_played;
  dao::content::SaveGame save_game;
  const std::string template_lower = lower_text(player_template);
  std::string gender = hero_gender;
  if (gender.empty()) {
    gender = (template_lower.find("_f") != std::string::npos ||
              template_lower.find("female") != std::string::npos)
                 ? "female"
                 : "male";
  }
  std::string race = hero_race;
  if (race.empty()) {
    race = template_lower.find("dwarf") != std::string::npos
               ? "dwarf"
               : (template_lower.find("elf") != std::string::npos ? "elf" : "human");
  }
  const bool female = gender == "female";
  const std::int32_t race_id = race == "dwarf" ? 1 : (race == "elf" ? 2 : 3);
  const std::int32_t gender_id = female ? 2 : 1;
  const std::int32_t class_id = hero_class == "mage" ? 3 : (hero_class == "rogue" ? 2 : 1);
  if (loaded_save) {
    save_game = *loaded_save;
  } else {
    // Brand-new session: there is no base save to patch, so build the
    // complete model from the live area, player and plot state.
    save_game.version_build = 13263;
    save_game.version_internal = 1;
    save_game.cheat_used = false;
    save_game.campaign_resource = "single player";
    save_game.party_leader_id = 130;
    save_game.selected_character_id = 130;
    save_game.money = 0;
    save_game.player.template_resref = "default_player";
    save_game.player.object_id = 130;
    save_game.player.name = current_character_name;
    save_game.player.name_strref = 0;
    save_game.player.active = true;
    save_game.player.appearance_type = 0;
    save_game.player.appearance_gender = gender_id;
    save_game.player.sound_set =
        input.hero_sound_set != nullptr && !input.hero_sound_set->empty()
            ? *input.hero_sound_set
            : std::string("ss_pc_") + (female ? "f" : "m") + race + "_wise";
    if (input.hero_morph_blob != nullptr && !input.hero_morph_blob->empty()) {
      save_game.player.morph_blob.assign(input.hero_morph_blob->begin(),
                                         input.hero_morph_blob->end());
    }
    save_game.player.map_zoom = 1.0;
    save_game.player.map_legend = 0;
    if (input.script_state != nullptr) {
      for (const auto& [property_id, value] : input.script_state->hero_properties) {
        dao::content::SavedStatProperty property;
        property.index = property_id;
        property.base = value;
        property.modifier = 0.0;
        property.has_current = false;
        save_game.player.stats.push_back(property);
      }
      for (const std::int32_t ability_id : input.script_state->hero_abilities) {
        int type = 3;
        if (const auto found = input.script_state->hero_ability_types.find(ability_id);
            found != input.script_state->hero_ability_types.end()) {
          type = found->second;
        }
        if (type == 1) {
          save_game.player.talents.push_back(ability_id);
        } else if (type == 2) {
          save_game.player.spells.push_back(ability_id);
        } else {
          save_game.player.skills.push_back(ability_id);
        }
      }
    }
    dao::content::SavedArea saved_area;
    saved_area.resref = area_name;
    saved_area.object_id = 7;
    saved_area.min_creature_importance = 1;
    for (std::size_t index = 0; index < area_objects.size(); ++index) {
      const auto& object = area_objects[index];
      if (!object.template_resref.has_value()) {
        continue;
      }
      const std::int32_t object_id = static_cast<std::int32_t>(1000 + index);
      if (object.kind == "creature") {
        dao::content::SavedCreature saved;
        saved.template_resref = *object.template_resref;
        saved.position = object.position;
        saved.orientation = object.orientation;
        saved.object_id = object_id;
        saved.active = object.active.value_or(true);
        saved.tag = object.tag.value_or("");
        saved.plot = false;
        saved.health = 0;
        saved.max_health = 0;
        saved.rank = 0;
        saved.group_id = static_cast<std::int32_t>(object.group.value_or(0));
        saved.team_id = 0;
        saved_area.creatures.push_back(std::move(saved));
      } else if (object.kind == "placeable") {
        dao::content::SavedPlaceable saved;
        saved.template_resref = *object.template_resref;
        saved.position = object.position;
        saved.orientation = object.orientation;
        saved.object_id = object_id;
        saved.state = static_cast<std::int32_t>(object.initial_state.value_or(0));
        saved.usable = true;
        saved.active = object.active.value_or(true);
        saved.tag = object.tag.value_or("");
        saved.plot = false;
        saved_area.placeables.push_back(std::move(saved));
      } else if (object.kind == "waypoint") {
        dao::content::SavedWaypoint saved;
        saved.tag = object.tag.value_or("");
        saved.position = object.position;
        saved.orientation = object.orientation;
        saved.object_id = object_id;
        saved.active = true;
        saved.map_note = false;
        saved.map_note_enabled = false;
        saved.map_note_type = 0;
        saved_area.waypoints.push_back(std::move(saved));
      }
    }
    save_game.areas.push_back(std::move(saved_area));
    for (const auto& [key, definition] : plot_table->entries) {
      dao::content::SavedPlotFlag saved;
      saved.guid = !definition.guid.empty() ? definition.guid : key;
      const auto found = plot_state->words.find(key);
      if (found != plot_state->words.end()) {
        saved.words = found->second;
      } else {
        saved.words = definition.flags_words;
      }
      save_game.plot_flags.push_back(std::move(saved));
    }
  }
  auto convert_journal = [](const std::vector<dao::content::JournalEntry>& entries,
                            bool completed) {
    std::vector<dao::content::SavedJournalEntry> result;
    result.reserve(entries.size());
    for (const auto& entry : entries) {
      dao::content::SavedJournalEntry item;
      item.resref = entry.resref;
      item.title = entry.title;
      item.title_strref = entry.title_strref;
      item.text = entry.text;
      item.text_strref = entry.text_strref;
      item.parent_plot = entry.parent_plot;
      item.area_tag = entry.area_tag;
      item.offer_id = entry.offer_id;
      item.completed = completed || entry.completed;
      item.group_name = entry.group_name;
      item.updated = entry.updated;
      result.push_back(std::move(item));
    }
    return result;
  };
  save_game.journal_active = convert_journal(plot_state->journal.active, false);
  save_game.journal_completed = convert_journal(plot_state->journal.completed, true);
  save_game.journal_story_plot = plot_state->journal.active_plot.empty()
                                     ? plot_state->journal.story_plot
                                     : plot_state->journal.active_plot;
  save_game.journal_story_text = plot_state->journal.story_text;
  save_game.journal_story_text_strref = plot_state->journal.story_text_strref;
  {
    const auto runtime_unread = plot_state->journal.unread_codex();
    std::map<std::string, std::string> runtime_by_lower;
    for (const auto& name : runtime_unread) {
      runtime_by_lower[lower_text(name)] = name;
    }
    std::vector<std::string> merged;
    if (loaded_save) {
      for (const auto& name : loaded_save->unread_codex) {
        const auto found = runtime_by_lower.find(lower_text(name));
        if (found != runtime_by_lower.end()) {
          merged.push_back(name);
          runtime_by_lower.erase(found);
        }
      }
    }
    std::vector<std::string> remaining;
    for (const auto& [key, name] : runtime_by_lower) {
      remaining.push_back(name);
    }
    std::sort(remaining.begin(), remaining.end());
    merged.insert(merged.end(), remaining.begin(), remaining.end());
    save_game.unread_codex = std::move(merged);
  }
  {
    std::vector<dao::content::SavedJournalDestination> merged;
    std::set<std::string> remaining_tags;
    for (const auto& [tag, plots] : plot_state->journal.destinations) {
      if (!plots.empty()) {
        remaining_tags.insert(tag);
      }
    }
    if (loaded_save) {
      for (const auto& saved : loaded_save->journal_destinations) {
        const std::string key = lower_text(saved.tag);
        const auto runtime = plot_state->journal.destinations.find(key);
        if (runtime == plot_state->journal.destinations.end()) {
          continue;
        }
        const auto& runtime_plots = runtime->second;
        dao::content::SavedJournalDestination entry;
        entry.tag = saved.tag;
        std::set<std::string> remaining_plots = runtime_plots;
        for (const auto& plot : saved.plots) {
          if (remaining_plots.erase(lower_text(plot)) != 0) {
            entry.plots.push_back(plot);
          }
        }
        entry.plots.insert(entry.plots.end(), remaining_plots.begin(), remaining_plots.end());
        merged.push_back(std::move(entry));
        remaining_tags.erase(key);
      }
    }
    for (const auto& tag : remaining_tags) {
      dao::content::SavedJournalDestination entry;
      entry.tag = tag;
      const auto& plots = plot_state->journal.destinations.at(tag);
      entry.plots.assign(plots.begin(), plots.end());
      merged.push_back(std::move(entry));
    }
    save_game.journal_destinations = std::move(merged);
  }
  save_game.journal_conversations.clear();
  for (const auto& conversation : plot_state->journal.conversations) {
    dao::content::SavedConversation saved;
    saved.lines.reserve(conversation.lines.size());
    for (const auto& line : conversation.lines) {
      saved.lines.push_back(dao::content::SavedConversationLine{
          static_cast<std::int32_t>(line.speaker), static_cast<std::int32_t>(line.line),
          line.is_player ? 1 : 0});
    }
    save_game.journal_conversations.push_back(std::move(saved));
  }
  if (!loaded_save) {
    save_game.journal_orphans.clear();
    save_game.plot_groups.clear();
  }
  save_game.player.position = {player_x, player_y, player_z};
  save_game.player.orientation = {0.0, 0.0, std::sin(player_yaw * 0.5), std::cos(player_yaw * 0.5)};
  save_game.player.active = true;
  save_game.player.time_played = static_cast<std::int32_t>(current_time_played);
  if (save_game.player.name.empty()) {
    save_game.player.name = current_character_name;
  }
  if (save_game.player.sound_set.empty()) {
    save_game.player.sound_set =
        input.hero_sound_set != nullptr && !input.hero_sound_set->empty()
            ? *input.hero_sound_set
            : std::string("ss_pc_") + (female ? "f" : "m") + race + "_wise";
  }
  for (auto& entry : save_game.plot_flags) {
    const auto found = plot_state->words.find(lower_text(entry.guid));
    if (found != plot_state->words.end()) {
      entry.words = found->second;
    }
  }
  if (!save_game.areas.empty()) {
    auto& placeables = save_game.areas.front().placeables;
    for (const auto& door : doors) {
      if (door.object_index >= area_objects.size()) {
        continue;
      }
      const auto& object = area_objects[door.object_index];
      if (!object.template_resref) {
        continue;
      }
      const std::string wanted = lower_text(*object.template_resref);
      for (auto& saved : placeables) {
        if (lower_text(saved.template_resref) != wanted) {
          continue;
        }
        const double dx = saved.position[0] - object.position[0];
        const double dy = saved.position[1] - object.position[1];
        const double dz = saved.position[2] - object.position[2];
        if (dx * dx + dy * dy + dz * dz > 0.02 * 0.02) {
          continue;
        }
        const std::int32_t previous = saved.state;
        saved.state = door.locked ? 1 : (door.open ? 2 : 0);
        saved.usable = door.useable;
        saved.active = true;
        if (!door.useable && previous >= 3) {
          saved.state = previous;
        }
        break;
      }
    }
    // Persist runtime object moves (cutscene FinalPos/FinalOri, script
    // moves) that changed area rows compared with the loaded save.
    for (auto& saved : save_game.areas.front().creatures) {
      if (saved.tag.empty()) {
        continue;
      }
      const std::string wanted_tag = lower_text(saved.tag);
      for (const auto& object : area_objects) {
        if (object.kind != "creature" || !object.tag.has_value() ||
            lower_text(*object.tag) != wanted_tag) {
          continue;
        }
        saved.position = object.position;
        saved.orientation = object.orientation;
        break;
      }
    }
    for (auto& saved : placeables) {
      if (saved.tag.empty()) {
        continue;
      }
      const std::string wanted_tag = lower_text(saved.tag);
      for (const auto& object : area_objects) {
        if (object.kind != "placeable" || !object.tag.has_value() ||
            lower_text(*object.tag) != wanted_tag) {
          continue;
        }
        saved.position = object.position;
        saved.orientation = object.orientation;
        break;
      }
    }
  }
  sync_party_followers(save_game, plot_state);
  sync_party_approvals(save_game, input.script_state);
  sync_triggers(save_game, area_objects);
  if (input.hero_portrait != nullptr) {
    save_game.player.portrait = *input.hero_portrait;
  }
  // Metadata (.met): preserve existing story/module text when overwriting
  // a discovered save; a brand-new session derives its identity from the
  // origin/hero inputs and the current area.
  dao::content::SaveMetadata metadata;
  if (loaded_save && loaded_save->metadata) {
    metadata = *loaded_save->metadata;
  } else {
    metadata.level = 1;
    metadata.class_id = class_id;
    metadata.gender = gender_id;
    metadata.race = race_id;
    metadata.background = input.hero_background != nullptr && *input.hero_background > 0
                              ? *input.hero_background
                              : 5;
    metadata.name = current_character_name;
    metadata.module_list = "single player;";
    metadata.module_override_list = "SP;";
  }
  metadata.area_name = current_area_display_name;
  metadata.time_played = current_time_played;
  if (metadata.name.empty()) {
    metadata.name = current_character_name;
  }
  metadata.save_name = save_name;
  if (metadata.module_list.empty()) {
    metadata.module_list = "single player;";
  }
  if (metadata.module_override_list.empty()) {
    metadata.module_override_list = "SP;";
  }
  save_game.metadata = metadata;
  return save_game;
}

void write_runtime_save_out(RuntimeSaveOutInput& input) {
  const std::optional<dao::content::SaveGame>& loaded_save = *input.loaded_save;
  const std::vector<AreaObject>& area_objects = *input.area_objects;
  const std::vector<DoorBody>& doors = *input.doors;
  const std::shared_ptr<dao::content::PlotState>& plot_state = *input.plot_state;
  const std::string& save_out_path = *input.save_out_path;
  const std::string& save_slot = *input.save_slot;
  const std::string& load_save_path = *input.load_save_path;
  const double player_x = input.player_x;
  const double player_y = input.player_y;
  const double player_z = input.player_z;
  const double player_yaw = input.player_yaw;
  // First runtime save writer: patch the loaded base save with the
  // current player pose, persisted plot words and door states.  `.met`
  // is copied by write_save; unsupported string changes stay untouched.
  auto saved_game = *loaded_save;
  saved_game.player.position = {player_x, player_y, player_z};
  saved_game.player.orientation = {0.0, 0.0, std::sin(player_yaw * 0.5),
                                   std::cos(player_yaw * 0.5)};
  sync_party_followers(saved_game, plot_state);
  sync_party_approvals(saved_game, input.script_state);
  sync_triggers(saved_game, area_objects);
  for (auto& entry : saved_game.plot_flags) {
    const auto found = plot_state->words.find(lower_text(entry.guid));
    if (found != plot_state->words.end()) {
      entry.words = found->second;
    }
  }
  if (!saved_game.areas.empty()) {
    auto& placeables = saved_game.areas.front().placeables;
    for (const auto& door : doors) {
      if (door.object_index >= area_objects.size()) {
        continue;
      }
      const auto& object = area_objects[door.object_index];
      if (!object.template_resref) {
        continue;
      }
      const std::string wanted = lower_text(*object.template_resref);
      for (auto& saved : placeables) {
        if (lower_text(saved.template_resref) != wanted) {
          continue;
        }
        const double dx = saved.position[0] - object.position[0];
        const double dy = saved.position[1] - object.position[1];
        const double dz = saved.position[2] - object.position[2];
        if (dx * dx + dy * dy + dz * dz > 0.02 * 0.02) {
          continue;
        }
        const std::int32_t previous = saved.state;
        saved.state = door.locked ? 1 : (door.open ? 2 : 0);
        saved.usable = door.useable;
        saved.active = true;
        if (!door.useable && previous >= 3) {
          saved.state = previous;
        }
        break;
      }
    }
    // Persist runtime object moves (cutscene FinalPos/FinalOri, script
    // moves) that changed area rows compared with the loaded save.
    for (auto& saved : saved_game.areas.front().creatures) {
      if (saved.tag.empty()) {
        continue;
      }
      const std::string wanted_tag = lower_text(saved.tag);
      for (const auto& object : area_objects) {
        if (object.kind != "creature" || !object.tag.has_value() ||
            lower_text(*object.tag) != wanted_tag) {
          continue;
        }
        saved.position = object.position;
        saved.orientation = object.orientation;
        break;
      }
    }
    for (auto& saved : placeables) {
      if (saved.tag.empty()) {
        continue;
      }
      const std::string wanted_tag = lower_text(saved.tag);
      for (const auto& object : area_objects) {
        if (object.kind != "placeable" || !object.tag.has_value() ||
            lower_text(*object.tag) != wanted_tag) {
          continue;
        }
        saved.position = object.position;
        saved.orientation = object.orientation;
        break;
      }
    }
  }
  try {
    std::filesystem::path output_path = save_out_path;
    bool portable_slot = false;
    if (!save_slot.empty()) {
      const auto slash = save_slot.find('/');
      if (slash == std::string::npos || slash == 0 || slash + 1 >= save_slot.size()) {
        std::cerr << "dao-area-view: --save-slot expects <character>/<slot>\n";
      } else {
        const auto documents_root =
            input.documents_root != nullptr && !input.documents_root->empty()
                ? std::filesystem::path(*input.documents_root)
                : dao::content::portable_documents_root();
        output_path = dao::content::portable_save_path(save_slot.substr(0, slash),
                                                       save_slot.substr(slash + 1), documents_root);
        std::error_code error;
        std::filesystem::create_directories(output_path.parent_path(), error);
        portable_slot = true;
      }
    }
    if (!output_path.empty()) {
      const auto written = dao::content::write_save(load_save_path, output_path, saved_game);
      if (portable_slot) {
        const bool xml_copied = dao::content::copy_character_xml_for(load_save_path, output_path);
        std::printf("save-out: wrote %zu bytes to %s (character XML %s)\n", written,
                    output_path.string().c_str(), xml_copied ? "copied" : "not present");
      } else {
        std::printf("save-out: wrote %zu bytes to %s\n", written, output_path.string().c_str());
      }
    }
  } catch (const std::exception& error) {
    std::cerr << "dao-area-view: cannot write save " << save_out_path << ": " << error.what()
              << '\n';
  }
  std::fflush(stdout);
}

}  // namespace dao::viewer
