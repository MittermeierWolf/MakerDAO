#include "viewer/dialogue_session_ops.hpp"

namespace dao::viewer {

const TalkTexts& session_load_texts(DialogueSessionState& state) {
  const auto& root = state.root;
  auto& talk_texts = state.talk_texts;
  auto& talk_texts_loaded = state.talk_texts_loaded;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
#endif
  if (!talk_texts_loaded) {
    std::printf("talk: loading talk tables\n");
    std::fflush(stdout);
    talk_texts = load_talk_tables(root);
    talk_texts_loaded = true;
    std::printf("talk: %zu strings\n", talk_texts.size());
    std::fflush(stdout);
  }
  return talk_texts;
}

bool session_has_replies(DialogueSessionState& state) {
  auto& dialogue = state.dialogue;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
#endif
  if (!dialogue.active()) {
    return false;
  }
  const std::size_t choice_count = dialogue.session->choices().size();
  if (choice_count == 0) {
    return false;
  }
  if (choice_count == 1) {
    const auto texts = dialogue.session->choice_texts();
    return !texts.empty() && !texts[0].empty() && texts[0] != "(continue)";
  }
  return true;
}

void session_finish_line(DialogueSessionState& state) {
  auto& dialogue = state.dialogue;
  auto& dialogue_line_finished = state.dialogue_line_finished;
  auto& dialogue_callback_pending = state.dialogue_callback_pending;
  auto& dialogue_reveal_at = state.dialogue_reveal_at;
  auto& dialogue_ui_time = state.dialogue_ui_time;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
#endif
  auto dialogue_has_replies = [&state]() { return session_has_replies(state); };
  if (!dialogue.active() || dialogue_line_finished) {
    return;
  }
  dialogue_line_finished = true;
  if (dialogue_callback_pending && dialogue_has_replies()) {
    dialogue_reveal_at = dialogue_ui_time + 5.0;
    if (std::getenv("DAO_DLG_SUB_DEBUG") != nullptr) {
      std::printf("dialog subtitle: line finished with replies; reveal scheduled +5.0s\n");
      std::fflush(stdout);
    }
  } else {
    dialogue_callback_pending = false;
  }
}

void session_skip_dialogue_cut(DialogueSessionState& state) {
  auto& dialogue_cut_active = state.dialogue_cut_active;
  auto& dialogue_cut_ended = state.dialogue_cut_ended;
  auto& cut_scene_data = state.cut_scene_data;
  auto& cut_time = state.cut_time;
  auto& cut_play_time = state.cut_play_time;
  auto& dialogue_cut_duration = state.dialogue_cut_duration;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  auto& cut_audio = state.cut_audio;
#endif
  auto finish_dialogue_line = [&state]() { session_finish_line(state); };
  if (!dialogue_cut_active || !cut_scene_data.has_value() || dialogue_cut_ended) {
    return;
  }
  cut_play_time = dialogue_cut_duration;
  cut_time = cut_play_time;
  dialogue_cut_ended = true;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  if (cut_audio) {
    cut_audio->stop();
  }
#endif
  finish_dialogue_line();
}

bool session_start_line_presentation(DialogueSessionState& state) {
  auto& dialogue = state.dialogue;
  auto& dialogue_cut_active = state.dialogue_cut_active;
  auto& dialogue_camera_active = state.dialogue_camera_active;
  auto& dialogue_line_finished = state.dialogue_line_finished;
  auto& dialogue_line_has_vo = state.dialogue_line_has_vo;
  auto& dialogue_callback_pending = state.dialogue_callback_pending;
  auto& dialogue_reveal_at = state.dialogue_reveal_at;
  auto& cut_line_pose_states = state.cut_line_pose_states;
  auto& suppress_player_body = state.suppress_player_body;
  const int subtitles_level = state.subtitles_level;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
#endif
  auto end_dialogue_cut = [&state]() { state.end_dialogue_cut(); };
  auto maybe_start_dialogue_cut = [&state]() { state.maybe_start_dialogue_cut(); };
  auto finish_dialogue_line = [&state]() { session_finish_line(state); };
  if (dialogue_cut_active) {
    end_dialogue_cut();
  }
  dialogue_camera_active = false;
  if (!dialogue.active()) {
    return false;
  }
  dialogue_line_has_vo = false;
  dialogue_line_finished = false;
  dialogue_callback_pending = false;
  dialogue_reveal_at = -1.0;
  cut_line_pose_states.clear();
  maybe_start_dialogue_cut();
  if (!dialogue_cut_active) {
    // No attached cut: GameModeDialog::PlaceDialogueCamera frames the
    // speaking participant and the controlled player until the conversation
    // ends, so walking never resumes between dialogue lines.
    dialogue_camera_active = true;
    suppress_player_body = false;
    std::printf("dialog camera: %s node %u (no line cut)\n", dialogue.title.c_str(),
                dialogue.session->node());
    std::fflush(stdout);
  }
  if (subtitles_level <= 0 && dialogue_line_has_vo) {
    dialogue_callback_pending = true;
    if (std::getenv("DAO_DLG_SUB_DEBUG") != nullptr) {
      std::printf("dialog subtitle: SubtitlesLevel 0 + HasVO -> line hidden while speaking\n");
      std::fflush(stdout);
    }
  }
  if (!dialogue_cut_active) {
    finish_dialogue_line();
  }
  return true;
}

void session_close_conversation(DialogueSessionState& state) {
  auto& dialogue = state.dialogue;
  auto& dialogue_cut_active = state.dialogue_cut_active;
  auto& dialogue_cut_ended = state.dialogue_cut_ended;
  auto& dialogue_camera_active = state.dialogue_camera_active;
  auto& dialogue_line_finished = state.dialogue_line_finished;
  auto& dialogue_line_has_vo = state.dialogue_line_has_vo;
  auto& dialogue_callback_pending = state.dialogue_callback_pending;
  auto& dialogue_reveal_at = state.dialogue_reveal_at;
  auto& cut_pose_states = state.cut_pose_states;
  auto& cut_line_pose_states = state.cut_line_pose_states;
  auto& suppress_player_body = state.suppress_player_body;
  auto end_dialogue_cut = [&state]() { state.end_dialogue_cut(); };
  auto reset_cut_lookat = [&state]() { state.reset_cut_lookat(); };
  if (dialogue_cut_active) {
    end_dialogue_cut();
  }
  if (dialogue.open && dialogue.plot_state != nullptr) {
    apply_dialog_plot_action(dialogue, dialogue.file.end_plot_guid, dialogue.file.end_plot_flag,
                             dialogue.file.end_plot_test, dialogue.file.end_script, "end action");
  }
  for (const auto& conversation : dialogue.queued_conversations) {
    const std::string tag =
        !conversation.target.empty() ? conversation.target : conversation.initiator;
    if (!tag.empty()) {
      state.pending_opening_talks.emplace_back(tag, conversation.dialog);
    }
  }
  dialogue.queued_conversations.clear();
  dialogue_camera_active = false;
  dialogue_cut_ended = false;
  suppress_player_body = false;
  dialogue_line_has_vo = false;
  dialogue_line_finished = false;
  dialogue_callback_pending = false;
  dialogue_reveal_at = -1.0;
  dialogue.session.reset();
  dialogue.open = false;
  dialogue.last_action_node = -1;
  cut_pose_states.clear();
  cut_line_pose_states.clear();
  reset_cut_lookat();
}

bool session_line_auto_continues(DialogueSessionState& state) {
  auto& dialogue = state.dialogue;
  auto& dialogue_cut_active = state.dialogue_cut_active;
  auto& dialogue_cut_ended = state.dialogue_cut_ended;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
#endif
  if (!dialogue.active()) {
    return false;
  }
  if (dialogue_cut_active && !dialogue_cut_ended) {
    return false;
  }
  const std::uint32_t node = dialogue.session->node();
  const bool no_vo_wait = node < dialogue.file.lines.size() &&
                          dialogue.file.lines[node].no_vo_in_game && !dialogue_cut_active;
  if (no_vo_wait) {
    return false;
  }
  const auto& choices = dialogue.session->choices();
  if (choices.size() > 1) {
    return false;
  }
  if (choices.size() == 1) {
    const auto texts = dialogue.session->choice_texts();
    if (!texts.empty() && !texts[0].empty() && texts[0] != "(continue)") {
      return false;
    }
  }
  return true;
}

void session_drain_automatic_lines(DialogueSessionState& state) {
  auto& dialogue = state.dialogue;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
#endif
  auto start_current_line_presentation = [&state]() {
    return session_start_line_presentation(state);
  };
  auto close_conversation = [&state]() { session_close_conversation(state); };
  auto current_line_auto_continues = [&state]() { return session_line_auto_continues(state); };
  for (int guard = 0; guard < 64 && dialogue.active() && current_line_auto_continues(); ++guard) {
    const bool continued = dialogue.session->advance();
    if (!continued || !dialogue.session->active()) {
      close_conversation();
      return;
    }
    report_line(dialogue);
    start_current_line_presentation();
  }
}

void session_start_talk_after_begin(DialogueSessionState& state) {
  auto& dialogue = state.dialogue;
  auto& dialogue_name_cache = state.dialogue_name_cache;
  auto& cut_pose_states = state.cut_pose_states;
  auto& cut_line_pose_states = state.cut_line_pose_states;
  auto& plot_state = state.plot_state;
  const auto& plot_flag_lookup = state.plot_flag_lookup;
  auto& talk_start_node = state.talk_start_node;
  auto& manager = state.manager;
  const auto& player_template = state.player_template;
  const auto& creatures = state.creatures;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
#endif
  auto load_texts = [&state]() -> const TalkTexts& { return session_load_texts(state); };
  auto start_current_line_presentation = [&state]() {
    return session_start_line_presentation(state);
  };
  auto drain_automatic_lines = [&state]() { session_drain_automatic_lines(state); };
  cut_pose_states.clear();
  cut_line_pose_states.clear();
  dialogue.plot_state = plot_state.get();
  dialogue.script_plots = plot_state;
  const TalkTexts& texts = load_texts();
  // Journal::BeginConversationRecord on every GameModeDialog conversation start.
  plot_state->journal.begin_conversation_record();
  int requested_start_node = talk_start_node;
  if (requested_start_node == 0) {
    if (const char* start_node_env = std::getenv("DAO_TALK_NODE"); start_node_env != nullptr) {
      requested_start_node = std::atoi(start_node_env);
    }
  }
  if (requested_start_node > 0 && dialogue.session != nullptr &&
      static_cast<std::size_t>(requested_start_node) < dialogue.file.lines.size()) {
    dialogue.session = std::make_unique<dao::content::DialogSession>(
        dialogue.file, texts, static_cast<std::uint32_t>(requested_start_node), dialogue.owner_tag,
        plot_flag_lookup,
        [&dialogue](std::uint32_t played_node) { apply_dialog_line_node(dialogue, played_node); },
        [&dialogue](std::string_view raw) {
          return resolve_dialogue_name_tokens(raw, dialogue.script_state);
        });
  }
  // CCObject::nameAttribute comes from the placed creature's template LocName
  // (string ref into the merged talk table). Resolve it for the owner and for
  // every explicit speaker tag a line names, so stdout shows display names
  // (e.g. "Arl Howe") rather than internal tags/resrefs.
  dialogue.speaker_names.clear();
  dialogue.speaker_name_strrefs.clear();
  if (!dialogue.owner_tag.empty()) {
    if (!dialogue.owner_name.empty()) {
      dialogue.speaker_names[lower_text(dialogue.owner_tag)] = dialogue.owner_name;
    }
    if (dialogue.owner_name_strref != 0) {
      dialogue.speaker_name_strrefs[lower_text(dialogue.owner_tag)] = dialogue.owner_name_strref;
    }
  }
  if (!player_template.empty()) {
    const std::string player_name =
        resolve_template_display_name(manager, texts, player_template, dialogue_name_cache);
    if (!player_name.empty()) {
      dialogue.speaker_names["player"] = player_name;
    }
  }
  for (const auto& line : dialogue.file.lines) {
    const std::string raw = clean_display_text(line.speaker);
    const std::string key = lower_text(raw);
    if (key.empty() || key == "owner" || key == "player" ||
        dialogue.speaker_names.count(key) != 0) {
      continue;
    }
    std::string template_resref = raw;
    bool found_object = false;
    for (const auto* object : creatures) {
      if (lower_text(object->tag.value_or("")) != key) {
        continue;
      }
      found_object = true;
      if (object->template_resref.has_value()) {
        template_resref = *object->template_resref;
      }
      break;
    }
    const std::string name =
        resolve_template_display_name(manager, texts, template_resref, dialogue_name_cache);
    if (!name.empty()) {
      dialogue.speaker_names[key] = name;
    } else if (!found_object) {
      // GameModeDialog ShowLine: a speaker object that does not exist is labelled
      // "Missing - <tag>" rather than silently borrowing another name.
      dialogue.speaker_names[key] = "Missing - " + raw;
    }
    const std::uint32_t name_ref = resolve_template_name_strref(manager, template_resref);
    if (name_ref != 0) {
      dialogue.speaker_name_strrefs[key] = name_ref;
    }
  }
  std::printf("talk: %s (%zu nodes)\n", dialogue.title.c_str(), dialogue.file.lines.size());
  std::fflush(stdout);
  report_line(dialogue);
  start_current_line_presentation();
  drain_automatic_lines();
}

bool session_start_talk_with(DialogueSessionState& state, const AreaObject& object,
                             const std::string& conversation_override) {
  auto& dialogue = state.dialogue;
  const auto& plot_flag_lookup = state.plot_flag_lookup;
  auto& manager = state.manager;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
#endif
  auto load_texts = [&state]() -> const TalkTexts& { return session_load_texts(state); };
  auto start_talk_after_begin = [&state]() { session_start_talk_after_begin(state); };
  std::string reason;
  if (!begin_dialogue(manager, load_texts(), object, dialogue, reason, plot_flag_lookup,
                      conversation_override)) {
    std::printf("talk: %s (%s)\n", object.tag.value_or("?").c_str(),
                reason.empty() ? "no conversation" : reason.c_str());
    std::fflush(stdout);
    return false;
  }
  start_talk_after_begin();
  return true;
}

void session_start_talk(DialogueSessionState& state) {
  auto& dialogue = state.dialogue;
  const auto& plot_flag_lookup = state.plot_flag_lookup;
  auto& manager = state.manager;
  const auto& creatures = state.creatures;
  auto& player_x = state.player_x;
  auto& player_y = state.player_y;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
#endif
  auto load_texts = [&state]() -> const TalkTexts& { return session_load_texts(state); };
  auto start_talk_after_begin = [&state]() { session_start_talk_after_begin(state); };
  const AreaObject* chosen = nullptr;
  if (begin_nearest_dialogue(manager, load_texts(), creatures, player_x, player_y, dialogue,
                             &chosen, plot_flag_lookup)) {
    start_talk_after_begin();
  }
}

bool session_start_next_opening_talk(DialogueSessionState& state) {
  const auto& creatures = state.creatures;
  auto& pending_opening_talks = state.pending_opening_talks;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
#endif
  auto start_talk_with = [&state](const AreaObject& object, const std::string& conv = {}) {
    return session_start_talk_with(state, object, conv);
  };
  while (!pending_opening_talks.empty()) {
    const auto pending = pending_opening_talks.front();
    pending_opening_talks.erase(pending_opening_talks.begin());
    const std::string& tag = pending.first;
    const std::string& dialog_override = pending.second;
    const AreaObject* opening_object = nullptr;
    for (const auto* candidate : creatures) {
      if (candidate != nullptr && candidate->tag.has_value() &&
          lower_text(*candidate->tag) == lower_text(tag)) {
        opening_object = candidate;
        break;
      }
    }
    if (opening_object != nullptr) {
      std::printf("opening talk: auto-starting %s%s%s\n", tag.c_str(),
                  dialog_override.empty() ? "" : " dialog=", dialog_override.c_str());
      std::fflush(stdout);
      start_talk_with(*opening_object, dialog_override);
      return true;
    }
    std::printf("opening talk: no creature tagged %s\n", tag.c_str());
    std::fflush(stdout);
  }
  return false;
}

}  // namespace dao::viewer
