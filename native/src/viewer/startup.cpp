#include "viewer/startup.hpp"

#include <cstdio>

#include "dao/platform/platform.hpp"
#include "dao/world/script_runner.hpp"
#include "viewer/dialogue.hpp"
#include "viewer/session_state.hpp"

namespace dao::viewer {

std::filesystem::path menu_art_directory() {
  if (const char* configured = std::getenv("DAO_MENU_DIR");
      configured != nullptr && *configured != '\0') {
    return std::filesystem::path(configured);
  }
  const auto exe = dao::platform::executable_path();
  if (!exe.empty()) {
    const auto candidate = exe.parent_path() / "menu";
    if (std::filesystem::is_regular_file(candidate / "pause_chrome.rgba")) {
      return candidate;
    }
  }
  const auto cwd = std::filesystem::current_path();
  for (const auto& candidate :
       {cwd / "native" / "build" / "menu", cwd / "menu", cwd / "build" / "menu"}) {
    if (std::filesystem::is_regular_file(candidate / "pause_chrome.rgba")) {
      return candidate;
    }
  }
  return exe.empty() ? std::filesystem::path("menu") : exe.parent_path() / "menu";
}

std::string character_folder_from_save_path(const std::filesystem::path& path) {
  const auto parts = path.lexically_normal();
  bool next = false;
  for (const auto& part : parts) {
    if (next) {
      return part.string();
    }
    if (part == "Characters") {
      next = true;
    }
  }
  return "Hero";
}

RunPrepareResult prepare_viewer_run(RunPrepareState& state) {
  auto& options = state.options;
  auto& loaded_save = state.loaded_save;
  auto& loaded_yaw = state.loaded_yaw;
  auto& area_name = options.area_name;
  auto& load_save_path = options.load_save_path;
  auto& has_look_at = options.has_look_at;
  auto& look_at = options.look_at;
  auto& player_template = options.player_template;
  auto& render_rooms = options.render_rooms;
  auto& floor_probes = options.floor_probes;
  auto& walk_test_steps = options.walk_test_steps;
  auto& path_query = options.path_query;
  auto& cut_subtitles = options.cut_subtitles;
  auto& subtitles_level = options.subtitles_level;
  auto& cut_requested = options.cut_requested;
  auto& scene_flags_explicit = options.scene_flags_explicit;
  auto& render_props = options.render_props;
  auto& no_hud = options.no_hud;
  auto& interactive = options.interactive;
  auto& output = options.output;
  auto& use_object_tag = options.use_object_tag;
  if (!load_save_path.empty()) {
    try {
      loaded_save = dao::content::read_save(load_save_path);
    } catch (const std::exception& error) {
      std::cerr << "dao-area-view: cannot read save " << load_save_path << ": " << error.what()
                << '\n';
      return {false, 1};
    }
    const auto& save = *loaded_save;
    const auto& save_area = save.area();
    if (area_name.empty()) {
      area_name = save_area.resref;
    }
    if (!has_look_at) {
      look_at = save.player.position;
      has_look_at = true;
    }
    const double qx = save.player.orientation[0];
    const double qy = save.player.orientation[1];
    const double qz = save.player.orientation[2];
    const double qw = save.player.orientation[3];
    loaded_yaw = std::atan2(2.0 * (qw * qz + qx * qy), 1.0 - 2.0 * (qy * qy + qz * qz));
    if (player_template.empty()) {
      const std::string sound = lower_text(save.player.sound_set);
      std::string race;
      if (sound.find("dwarf") != std::string::npos) {
        race = "dwarf";
      } else if (sound.find("elf") != std::string::npos) {
        race = "elf";
      } else {
        race = "human";
      }
      const bool female =
          sound.find("female") != std::string::npos ||
          (sound.size() > 6 && sound.compare(0, 6, "ss_pc_") == 0 && sound[6] == 'f');
      const std::string candidate = "player_placeholder_" + race + (female ? "_f" : "_m");
      player_template = candidate;
    }
    std::printf(
        "save: build=%d area=%s player='%s' pos=(%.4f, %.4f, %.4f) plots=%zu "
        "placeables=%zu creatures=%zu\n",
        save.version_build, save_area.resref.c_str(), save.player.name.c_str(),
        save.player.position[0], save.player.position[1], save.player.position[2],
        save.plot_flags.size(), save_area.placeables.size(), save_area.creatures.size());
    std::fflush(stdout);
  }
  // A floor query needs the placed models, which are only walked when room
  // geometry is enabled.
  if (!floor_probes.empty() || walk_test_steps > 0 || path_query) {
    render_rooms = true;
  }
  if (cut_subtitles && subtitles_level == 0) {
    subtitles_level = 1;
  }
  cut_subtitles = subtitles_level >= 1;
  if (cut_requested) {
    // A cutscene frame is the scene itself: rooms and props on unless the
    // caller chose layers explicitly; no HUD in a still cutscene render.
    if (!scene_flags_explicit) {
      render_rooms = true;
      render_props = true;
    }
    if (!no_hud) {
      no_hud = true;
    }
  }
  // Interactive play is the game: show the room geometry and props unless the
  // caller picked the layers explicitly (or asked for actors only).
  if (interactive && !scene_flags_explicit) {
    render_rooms = true;
    render_props = true;
  }
  if (area_name.empty() || (output.empty() && !interactive && floor_probes.empty() &&
                            walk_test_steps <= 0 && !path_query && use_object_tag.empty())) {
    std::cerr << "dao-area-view: --area and (--offscreen, --interactive, --use or --floor) "
                 "are required\n";
    return {false, 2};
  }
  return {true, 0};
}

void seed_dlc_offer_startup(const dao::content::PlotTable& plot_table,
                            dao::content::PlotState& plot_state) {
  const auto* definition = plot_table.find_resref("shl000pt_main");
  if (definition == nullptr) {
    return;
  }
  auto has_entry = [&plot_state, definition]() {
    for (const auto* entries : {&plot_state.journal.active, &plot_state.journal.completed}) {
      for (const auto& entry : *entries) {
        if (lower_text(entry.resref) == lower_text(definition->resref)) {
          return true;
        }
      }
    }
    return false;
  };
  if (has_entry()) {
    return;
  }
  const dao::content::PlotFlagDefinition* installed = nullptr;
  for (const auto& flag : definition->flags) {
    if (flag.name == "SHL_INSTALLED") {
      installed = &flag;
      break;
    }
  }
  if (installed == nullptr) {
    return;
  }
  (void)plot_state.set_flag(definition->guid, installed->flag_id, true, /*call_script=*/false);
}

void seed_area_starter_journal(const dao::content::PlotTable& plot_table,
                               dao::content::PlotState& plot_state, const std::string& area_name) {
  if (lower_text(area_name) != "bhn100ar_castle_cousland") {
    return;
  }
  static const std::pair<const char*, std::int32_t> kStarterCodexFlags[] = {{"cod_hst_highever", 0},
                                                                            {"cod_hst_highever", 3},
                                                                            {"cod_cha_howe", 0},
                                                                            {"cod_cha_howe", 2},
                                                                            {"cod_cha_duncan", 0}};
  for (const auto& [resref, flag] : kStarterCodexFlags) {
    const auto* definition = plot_table.find_resref(resref);
    if (definition == nullptr || plot_state.get_flag(definition->guid, flag)) {
      continue;
    }
    (void)plot_state.set_flag(definition->guid, flag, true, /*call_script=*/false);
  }
  // Father's Task is written straight into the active journal list instead of
  // pre-setting its plot flag: the opening conversation checks/updates that
  // flag itself, and pre-setting it would alter its branching.
  const auto* father = plot_table.find_resref("bhn100pt_father");
  bool has_father_entry = false;
  for (const auto& entry : plot_state.journal.active) {
    if (lower_text(entry.resref) == "bhn100pt_father") {
      has_father_entry = true;
      break;
    }
  }
  if (father != nullptr && !has_father_entry) {
    dao::content::JournalEntry entry;
    entry.resref = father->resref;
    entry.title = father->name_text.empty() ? father->resref : father->name_text;
    entry.title_strref = father->name_strref;
    entry.parent_plot = father->parent_plot;
    entry.group_name = father->parent_plot;
    for (const auto& flag : father->flags) {
      if (flag.flag_id == 0) {
        entry.text = flag.journal_text;
        entry.text_strref = flag.journal_strref;
        break;
      }
    }
    entry.completed = false;
    entry.updated = true;
    plot_state.journal.active.push_back(std::move(entry));
  }
}

PlotSetupResult setup_plot_state(PlotSetupState& state) {
  const auto& manager = state.manager;
  const auto& player_template = state.player_template;
  const auto& hero_gender = state.hero_gender;
  const auto& hero_race = state.hero_race;
  const auto& hero_class = state.hero_class;
  const auto& loaded_save = state.loaded_save;
  const auto& plot_overrides = state.plot_overrides;
  const auto* session = state.session_state;
  // Real plot table scoped to the Origins campaign (standalone addins such as
  // Awakening ship their own designerplots; loading them here inflated every
  // codex category in the journal). Protected V2.2 payloads still stay opaque.
  static const std::set<std::string> kStandaloneCampaignAddins = {
      "dao_prc_ep_1", "dao_prc_drk", "dao_prc_gib", "dao_prc_lel", "dao_prc_str"};
  auto plot_table = std::make_shared<dao::content::PlotTable>(
      dao::content::PlotTable::load(manager, &kStandaloneCampaignAddins));
  auto plot_state = std::make_shared<dao::content::PlotState>(plot_table);
  // PlotManager::Load adds every group-type plot to the journal at startup and
  // then the empty group (used for root/standalone quests).
  plot_state->journal.plot_groups.clear();
  for (const auto& [guid, definition] : plot_table->entries) {
    (void)guid;
    if (definition.entry_type == 14) {
      plot_state->journal.plot_groups.insert(lower_text(definition.resref));
    }
  }
  plot_state->journal.plot_groups.insert("");
  // The talk tables define which plot-flag strrefs carry actual journal text;
  // many declared flags point at empty table slots and must not create quests.
  auto journal_texts = std::make_shared<std::optional<TalkTexts>>();
  plot_state->journal.flag_text_lookup = [journal_texts, &manager](std::uint32_t strref) {
    if (!journal_texts->has_value()) {
      *journal_texts = load_talk_tables(manager.root());
    }
    const auto found = (*journal_texts)->find(strref);
    return found != (*journal_texts)->end() && !clean_display_text(found->second).empty();
  };
  if (state.module_variables != nullptr) {
    const std::string module_name =
        state.module_name != nullptr ? *state.module_name : std::string();
    auto* variables = state.module_variables;
    const auto* manager_ptr = &manager;
    auto* script_objects = state.script_objects;
    auto* script_state = state.script_state;
    auto* script_requests = state.script_requests;
    std::weak_ptr<dao::content::PlotState> weak_state = plot_state;
    plot_state->plot_script_hook = [weak_state, manager_ptr, module_name, variables, script_objects,
                                    script_state, script_requests](
                                       const dao::content::PlotDefinition& definition,
                                       std::int32_t flag, bool value, bool old_value) {
      const auto state_ptr = weak_state.lock();
      if (!state_ptr) {
        return;
      }
      thread_local int depth = 0;
      if (depth >= 32) {
        std::printf("plot script: %s recursion limit at flag %d\n", definition.resref.c_str(),
                    flag);
        return;
      }
      ++depth;
      std::vector<dao::content::ObjectState> area_objects;
      if (script_objects != nullptr) {
        area_objects = *script_objects;
      }
      const auto report = dao::world::run_plot_flag_script(
          *manager_ptr, definition.script, module_name, "PLAYER", state_ptr, *variables, definition,
          flag, value, old_value, std::move(area_objects), script_state);
      if (script_objects != nullptr && !report.objects.empty()) {
        *script_objects = report.objects;
      }
      if (script_requests != nullptr) {
        script_requests->append(report.result);
      }
      for (const auto& dispatched : report.result.dispatched) {
        if (dispatched.event_id == 27) {
          bool self_flag_event = false;
          if (lower_text(dispatched.string1) == lower_text(definition.resref) ||
              lower_text(dispatched.string1) == lower_text(definition.guid)) {
            for (const auto& declared_flag : definition.flags) {
              if (declared_flag.flag_id == flag &&
                  lower_text(declared_flag.name) == lower_text(dispatched.string2) &&
                  (dispatched.param2 != 0) == value) {
                self_flag_event = true;
                break;
              }
            }
          }
          if (self_flag_event) {
            std::printf("plot event: %s %s -> %d (current flag, stored by outer set)\n",
                        dispatched.string1.c_str(), dispatched.string2.c_str(),
                        dispatched.param2);
            continue;
          }
          if (dao::world::apply_plot_flag_event(*state_ptr, dispatched)) {
            std::printf("plot event: %s %s -> %d\n", dispatched.string1.c_str(),
                        dispatched.string2.c_str(), dispatched.param2);
          } else {
            std::printf("plot event: unresolved %s %s (%s)\n", dispatched.string1.c_str(),
                        dispatched.string2.c_str(), dispatched.event_type.c_str());
          }
        }
      }
      --depth;
      if (report.error.empty()) {
        std::printf("plot script: %s[%d]=%d instructions %zu halted %s writes %zu\n",
                    definition.resref.c_str(), flag, value ? 1 : 0, report.result.instructions,
                    report.result.halted.c_str(), report.result.writes.size());
      } else {
        std::printf("plot script: %s[%d] error %s\n", definition.resref.c_str(), flag,
                    report.error.c_str());
      }
    };
  }
  {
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
    const std::string gen_guid = "64f06db1ed4b49f18df326a0b1c2d06c";
    plot_state->set_computed(gen_guid, gender == "female" ? 259 : 260, true);
    plot_state->set_computed(gen_guid, race == "dwarf" ? 261 : (race == "elf" ? 262 : 263), true);
    plot_state->set_computed(
        gen_guid, hero_class == "mage" ? 256 : (hero_class == "rogue" ? 257 : 258), true);
  }
  if (loaded_save) {
    for (const auto& saved_plot : loaded_save->plot_flags) {
      plot_state->words[lower_text(saved_plot.guid)] = saved_plot.words;
    }
    for (const auto& saved_follower : loaded_save->party_followers) {
      const std::string follower_id =
          !saved_follower.tag.empty() ? saved_follower.tag : saved_follower.template_resref;
      if (!follower_id.empty()) {
        plot_state->followers.insert(lower_text(follower_id));
      }
    }
    if (state.script_state != nullptr) {
      const auto tag_for_object = [&](std::uint32_t object_id) -> std::string {
        for (const auto& saved_follower : loaded_save->party_followers) {
          if (static_cast<std::uint32_t>(saved_follower.object_id) != object_id) {
            continue;
          }
          const std::string id = !saved_follower.tag.empty() ? saved_follower.tag
                                                              : saved_follower.template_resref;
          if (!id.empty()) {
            return lower_text(id);
          }
        }
        for (const auto& area : loaded_save->areas) {
          for (const auto& creature : area.creatures) {
            if (static_cast<std::uint32_t>(creature.object_id) == object_id &&
                !creature.tag.empty()) {
              return lower_text(creature.tag);
            }
          }
        }
        return {};
      };
      for (const auto& approval : loaded_save->party_approvals) {
        const std::string tag = tag_for_object(approval.object_id);
        if (tag.empty()) {
          continue;
        }
        state.script_state->follower_approval[tag] = approval.approval;
        if (approval.description_strref != 0 || !approval.description.empty()) {
          state.script_state->follower_approval_description[tag] =
              approval.description_strref;
          if (!approval.description.empty()) {
            state.script_state->follower_approval_description_text[tag] =
                approval.description;
          }
        }
      }
      // Old port-created saves predate the approval list; seed the retail
      // initial values for companion followers so their ApprovalBar matches
      // the original game (Dog +100 Friendly; other henchmen 0 Neutral).
      for (const auto& saved_follower : loaded_save->party_followers) {
        const std::string follower_id =
            !saved_follower.tag.empty() ? saved_follower.tag : saved_follower.template_resref;
        if (!follower_id.empty()) {
          ensure_default_follower_approval(*state.script_state, follower_id,
                                           saved_follower.template_resref);
        }
      }
    }
    auto restore_journal = [&plot_state](
                               const std::vector<dao::content::SavedJournalEntry>& entries,
                               std::vector<dao::content::JournalEntry>& target, bool completed) {
      for (const auto& saved : entries) {
        dao::content::JournalEntry entry;
        entry.resref = saved.resref;
        entry.title = saved.title;
        entry.title_strref = saved.title_strref;
        entry.text = saved.text;
        entry.text_strref = saved.text_strref;
        entry.parent_plot = saved.parent_plot;
        entry.area_tag = saved.area_tag;
        entry.offer_id = saved.offer_id;
        entry.group_name = saved.group_name;
        entry.completed = completed || saved.completed;
        entry.updated = saved.updated;
        target.push_back(std::move(entry));
      }
    };
    restore_journal(loaded_save->journal_active, plot_state->journal.active, false);
    restore_journal(loaded_save->journal_completed, plot_state->journal.completed, true);
    plot_state->journal.story_plot = loaded_save->journal_story_plot;
    plot_state->journal.active_plot = loaded_save->journal_story_plot;
    plot_state->journal.story_text = loaded_save->journal_story_text;
    plot_state->journal.story_text_strref = loaded_save->journal_story_text_strref;
    for (const auto& codex_name : loaded_save->unread_codex) {
      dao::content::CodexEntry entry;
      entry.resref = codex_name;
      entry.updated = true;
      entry.unread = true;
      plot_state->journal.codex.push_back(std::move(entry));
    }
    for (const auto& destination : loaded_save->journal_destinations) {
      auto& plots = plot_state->journal.destinations[lower_text(destination.tag)];
      for (const auto& plot : destination.plots) {
        plots.insert(lower_text(plot));
      }
    }
    for (const auto& group : loaded_save->plot_groups) {
      plot_state->journal.plot_groups.insert(lower_text(group.name));
    }
    for (const auto& saved_conversation : loaded_save->journal_conversations) {
      dao::content::JournalConversation conversation;
      for (const auto& saved_line : saved_conversation.lines) {
        conversation.lines.push_back(dao::content::JournalConversationLine{
            static_cast<std::uint32_t>(saved_line.first),
            static_cast<std::uint32_t>(saved_line.second), saved_line.flag != 0});
      }
      plot_state->journal.conversations.push_back(std::move(conversation));
    }
    // Saves written before the journal save model existed have plot words but
    // no journal entries/unread list. Replaying every set word would resurrect
    // module-randomized side quests that were never accepted (e.g. the
    // Chanter's Board lite_* flags), so those saves keep the words and get
    // only the area starter unlocks below.
  }
  if (session != nullptr && session->found) {
    // Replaying the persisted words through set_flag rebuilds active/completed
    // quests, codex entries and plot destinations from the plot definitions,
    // without re-running plot scripts (call_script = false).
    for (const auto& [guid, words] : session->plot_words) {
      for (std::int32_t flag = 0; flag < 128; ++flag) {
        if (!dao::content::PlotState::stored_bit(words, flag)) {
          continue;
        }
        (void)plot_state->set_flag(guid, flag, true, /*call_script=*/false);
      }
    }
    plot_state->journal.active_plot = session->active_plot;
    for (const auto& resref : session->read_quests) {
      const std::string wanted = lower_text(resref);
      for (auto& entry : plot_state->journal.active) {
        if (lower_text(entry.resref) == wanted) {
          entry.updated = false;
        }
      }
    }
    for (const auto& resref : session->read_codex) {
      plot_state->journal.mark_codex_read(resref);
    }
    plot_state->journal.conversations = session->conversations;
  }
  // The starting tutorial codex entries in Controls (Exploration 284, Journal
  // 290, Plot Helpers 297 in the original new game's numbering) are granted by
  // the tutorial UI at the beginning of the campaign rather than by a saved
  // plot word (the real new-game AutoSave leaves their flag words zero while
  // the Codex already lists them). Seed their flag 0 so they are discovered.
  for (const char* name : {"tut_explore", "tut_journal", "tut_plot_map"}) {
    const auto* definition = plot_table->find_resref(name);
    if (definition == nullptr || plot_state->get_flag(definition->guid, 0)) {
      continue;
    }
    (void)plot_state->set_flag(definition->guid, 0, true, /*call_script=*/false);
  }
  // DLC offer startup: an original new game has the Stone Prisoner offer
  // active from the start (Sulcher's Pass in the Premium Content group).
  seed_dlc_offer_startup(*plot_table, *plot_state);
  // Human Noble starts in Castle Cousland with the opening journal state
  // already present in the original (see phase 73): active Father's Task and
  // unread codex Highever, Arl Rendon Howe and Duncan. Seed it at area entry
  // so the journal stays faithful even if the opening talk is skipped early
  // and older saves whose words predate the dialogue actions are migrated.
  if (state.area_name != nullptr) {
    seed_area_starter_journal(*plot_table, *plot_state, *state.area_name);
  }
  for (const auto& [guid, flag] : plot_overrides) {
    const bool applied = plot_state->set_flag(guid, flag, true);
    std::printf("plot override: %s[%d] = 1%s\n", guid.c_str(), flag,
                applied ? "" : " (undeclared/persisted flag not written)");
  }
  const dao::content::PlotFlagQuery plot_flag_lookup =
      [plot_state](const std::string& guid, int flag) { return plot_state->get_flag(guid, flag); };
  PlotSetupResult result;
  result.plot_table = plot_table;
  result.plot_state = plot_state;
  result.plot_flag_lookup = plot_flag_lookup;
  return result;
}

ViewerResources load_viewer_resources(ResourcesSetupState& state) {
  const auto& manager = state.manager;
  const auto& font_path = state.font_path;
  const bool font_disabled = state.font_disabled;
  const int height = state.height;
  ViewerResources result;
  auto& look_at_resources = result.look_at_resources;
  auto& hud_face = result.hud_face;
  auto& overlay_face = result.overlay_face;
  auto& hover_face = result.hover_face;
  try {
    look_at_resources = load_look_at_resources(manager);
  } catch (const std::exception& error) {
    std::cerr << "lookat: failed to load look_at.gda/anim_base.gda: " << error.what() << '\n';
  }
  if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
    std::cerr << "lookat resources " << (look_at_resources ? "loaded" : "unavailable");
    if (look_at_resources) {
      for (int part = 0; part < 3; ++part) {
        const auto& config = look_at_resources->parts[part];
        std::cerr << " part" << part << " clips=" << (config.has_clips ? 1 : 0)
                  << " sweep=" << config.sweep_length << " maxyaw=" << config.max_allowed_yaw
                  << " maxpitch=" << config.max_allowed_pitch;
      }
    }
    std::cerr << '\n';
  }

  // Overlay text: a real typeface sized to the frame, or the 5x7 bitmap font as fallback.
  // ~19 px at 1080p reads cleanly without swallowing the scene.
  load_viewer_fonts(manager, font_path, font_disabled, height, hud_face, overlay_face,
                    hover_face);
  return result;
}

void load_viewer_fonts(const ResourceManager& manager, const std::string& font_path,
                       bool font_disabled, int height,
                       std::unique_ptr<dao::ui::FontFace>& hud_face,
                       std::unique_ptr<dao::ui::FontFace>& overlay_face,
                       std::unique_ptr<dao::ui::FontFace>& hover_face) {
  if (font_disabled) {
    return;
  }
  const int font_pixels = std::clamp(height / 56, 11, 64);
  hud_face = font_path.empty() ? dao::ui::FontFace::load_default(font_pixels)
                               : dao::ui::FontFace::load(font_path, font_pixels);
  if (hud_face != nullptr) {
    std::printf("text: %d px face (%s)\n", font_pixels,
                font_path.empty() ? "system font" : font_path.c_str());
  } else {
    std::printf("text: no typeface available, using the 5x7 bitmap font\n");
  }
  // conversation.gfx / cutscene.gfx use Dragon Text 16 px on the 1024x768 stage;
  // floatylayer.gfx name_m uses 14 px. Scale the authored pixel sizes to the
  // requested frame height so the proportions stay the movie's.
  const int dialogue_px =
      std::max(8, static_cast<int>(std::lround(16.0 * static_cast<double>(height) / 768.0)));
  const int floaty_px =
      std::max(8, static_cast<int>(std::lround(14.0 * static_cast<double>(height) / 768.0)));
  overlay_face = load_ui_face(manager, font_path, "nogard_text.ttf", dialogue_px);
  hover_face = load_ui_face(manager, font_path, "nogard_text.ttf", floaty_px);
  if (overlay_face != nullptr) {
    std::printf("text: dialogue %d px face (Dragon Text), floaty %d px\n", dialogue_px,
                floaty_px);
  }
}

}  // namespace dao::viewer
