#pragma once
// Dialogue session wiring for the area viewer (extracted from the dialogue
// lambda wiring in run_area_view): talk-table loading, reply / line finish /
// automatic-line draining, conversation start/close and opening-talk queue.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/audio.hpp"
#include "viewer/actors.hpp"
#include "viewer/dialogue.hpp"
#include "viewer/cut_binding.hpp"

#include <functional>

namespace dao::viewer {

struct DialogueSessionState {
  const std::filesystem::path& root;
  TalkTexts& talk_texts;
  bool& talk_texts_loaded;
  Dialogue& dialogue;
  std::map<std::string, std::string>& dialogue_name_cache;
  bool& dialogue_cut_active;
  bool& dialogue_cut_ended;
  bool& dialogue_camera_active;
  std::optional<dao::world::CutScene>& cut_scene_data;
  double& cut_time;
  double& cut_play_time;
  double& dialogue_cut_duration;
  bool& dialogue_line_finished;
  bool& dialogue_line_has_vo;
  bool& dialogue_callback_pending;
  double& dialogue_reveal_at;
  double& dialogue_ui_time;
  std::map<const ActorBody*, CutPoseState>& cut_pose_states;
  std::map<const ActorBody*, CutLinePoseState>& cut_line_pose_states;
  std::shared_ptr<dao::content::PlotState>& plot_state;
  const dao::content::PlotFlagQuery& plot_flag_lookup;
  int& talk_start_node;
  ResourceManager& manager;
  const std::string& player_template;
  const std::vector<const AreaObject*>& creatures;
  double& player_x;
  double& player_y;
  std::vector<std::pair<std::string, std::string>>& pending_opening_talks;
  bool& suppress_player_body;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  std::unique_ptr<VoiceAudioOutput>& cut_audio;
#endif
  int subtitles_level = 0;
  std::function<void()> end_dialogue_cut;
  std::function<void()> maybe_start_dialogue_cut;
  std::function<void()> reset_cut_lookat;
};

[[nodiscard]] const TalkTexts& session_load_texts(DialogueSessionState& state);
[[nodiscard]] bool session_has_replies(DialogueSessionState& state);
void session_finish_line(DialogueSessionState& state);
void session_skip_dialogue_cut(DialogueSessionState& state);
[[nodiscard]] bool session_start_line_presentation(DialogueSessionState& state);
void session_close_conversation(DialogueSessionState& state);
[[nodiscard]] bool session_line_auto_continues(DialogueSessionState& state);
void session_drain_automatic_lines(DialogueSessionState& state);
void session_start_talk_after_begin(DialogueSessionState& state);
[[nodiscard]] bool session_start_talk_with(DialogueSessionState& state, const AreaObject& object,
                                           const std::string& conversation_override);
void session_start_talk(DialogueSessionState& state);
[[nodiscard]] bool session_start_next_opening_talk(DialogueSessionState& state);

}  // namespace dao::viewer
