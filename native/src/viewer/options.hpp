#pragma once
#include "dao/content/savegame.hpp"
// CLI options for the area viewer.
#include <map>
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/appearance.hpp"
#include "dao/world/party_formation.hpp"

namespace dao::viewer {

struct ViewerOptions {
  std::string area_name;
  // ``--load-save <savegame.das>`` seeds the run from a real DAO save: area,
  // player position/orientation/placeholder template, plot words and door states.
  std::string character_folder;
  std::string load_save_path;
  std::string save_out_path;
  std::string save_slot;
  // ``--session-state <file>`` carries new-game plot words and module locals
  // between the separate intro-cut and gameplay viewer passes.
  std::string session_state_path;
  // ``--documents <dir>`` overrides the portable Documents root used for
  // in-game save slots; dao-game forwards its --documents/DAO_DOCUMENTS choice.
  std::string documents_root;
  // ``--waypoint <tag>`` places the player on that ARE waypoint; area transitions
  // pass the destination waypoint from the script's DoAreaTransition call.
  std::string spawn_waypoint;
  // ``--use <tag>`` runs that placeable's USE event script and exits; if the script
  // asks for a transition the host reloads the destination (headless verification).
  std::string use_object_tag;
  std::string output;
  int limit = 40;
  bool limit_given = false;
  int width = 1024;
  int height = 768;
  float distance = 6.0F;
  bool distance_given = false;
  int supersample = 1;
  std::string tag_filter;
  std::vector<std::array<double, 2>> floor_probes;
  int walk_test_steps = 0;
  std::optional<std::array<double, 4>> path_query;
  // Accumulated across the area's rooms and placements; a run normally visits one.
  bool render_props = false;
  bool render_rooms = false;
  /// Whether the caller chose the scene layers explicitly; interactive play
  /// defaults to rooms + props so the area is not just floating actors.
  bool scene_flags_explicit = false;
  bool eye_view = false;
  float room_radius = 0.0F;
  std::array<double, 3> look_at{0.0, 0.0, 0.0};
  bool has_look_at = false;
  double yaw_override = 0.6;
  bool has_yaw = false;
  double pitch_override = 0.35;
  bool has_pitch = false;
  std::vector<std::string> exclude_models;
  bool debug_ids = false;
  bool use_vulkan = false;
  bool present_to_window = false;
  // Debug-only controls. ``--debug`` unlocks the N noclip toggle; ``--debug-noclip``
  // also starts in noclip. Normal play never exposes the toggle.
  bool debug_options = false;
  bool debug_noclip = false;
  bool fly_camera = true;
  double tile_shrink = 1.0;
  bool show_markers = false;
  int dump_every = 0;
  bool walk_camera = false;
  bool interactive = false;
  int frames = 0;
  int fps_arg = -1;
  bool auto_forward = false;
  double room_scale = 1.0;
  std::vector<std::int64_t> exclude_flags;
  std::string anim_name;
  double anim_time = 0.0;
  bool idle = false;
  // ``--cut <name.cut> --cut-time T`` renders one cutscene frame: the authored
  // camera, the cut actors that map to area creatures, and their active clips.
  std::string cut_name;
  double cut_time = 0.0;
  // Conversation::cameraTurnOffset handed into the cut (degrees, scaled by
  // (1 - t/3) on the active camera while t <= 3 and handed back with shake).
  std::array<double, 3> conversation_turn_offset{0.0, 0.0, 0.0};
  bool cut_requested = false;
  bool cut_once = false;
  // Launch ``LoadCutscene`` requests made by module-start / area-load / script
  // events inside the interactive gameplay pass (play once, run the cut's
  // EndScript, then resume gameplay) instead of logging them only. The
  // new-game flow uses this to avoid a separate area load per intro cut.
  bool play_cut_requests = false;
  // Extra startup cut(s) queued after script LoadCutscene requests (deduped
  // case-insensitively); dao-game passes an origin intro cut whose area script
  // may not issue LoadCutscene itself (e.g. Magi).
  std::vector<std::string> queued_startup_cuts;
  bool cut_hud_requested = false;
  std::string apply_cut_final_name;
  std::vector<std::string> opening_talk_tags;
  std::vector<std::pair<std::string, int>> plot_overrides;
  // ``--script-var NAME=VALUE`` seeds module-object locals read by cut end / area
  // scripts (cut callers pass plot/voice parameters through GetModule() locals).
  std::vector<std::pair<std::string, std::string>> script_variables;
  int cut_frames = 1;
  double cut_fps = 10.0;
  bool cut_subtitles = false;
  // ClientOptions.GameOptions.SubtitlesLevel (CClientOptions registers default 0):
  // 0 = No Subtitles, 1 = Conversations Only, 2 = Conversations and Ambient Dialogues.
  int subtitles_level = 0;
  // ``--cut-role <tag|role>=<utc>`` spawns a cut role actor (e.g. PLAYER) from
  // that creature template; repeatable.
  std::vector<std::pair<std::string, std::string>> cut_roles;
  // ``--party`` active party in engine slot order (``CCParty::activePartyIds``):
  // slot 0 is the leader/PLAYER template, slots 1.. are companions used for
  // ``HENCH:<resname>`` (scans from slot 1 by creature tag) and
  // ``HENCHMAN <n>`` (slot n).  ``--player`` overrides the slot-0 template.
  // Followers use the same order for party walk-formation slots 0..10.
  std::vector<std::string> party_templates;
  // ``--party-slot <tag>=<slot>`` pins one companion to an explicit walk-formation
  // row (0..10) instead of deriving it from ``--party``/follower order.
  std::vector<std::pair<std::string, int>> party_slot_overrides;
  // ``--formation-side 0|1`` mirrors CCParty::formationSide (default 1; 0 swaps
  // the left/right rows). ``--formation-style`` selects PartyFollow's walk,
  // arrival, tight1, tight2 or tight3 table (walk is the default).
  int formation_side = 1;
  dao::world::PartyFormationTable formation_table = dao::world::PartyFormationTable::walk;
  // ``--controlled <tag|slot0..3>`` starts with that active-party member
  // selected (0/absent = the hero). F1..F4 switch at runtime.
  std::string controlled_start;
  // ``--attack <tag>`` issues one attack order at startup (headless combat
  // exercise); right-clicking a hostile creature does the same interactively.
  std::string attack_target;
  // ``--owner <tag|utc>`` resolves the conversation owner explicitly (tag of
  // an area creature, else a .utc template); empty keeps the nearest-creature
  // fallback when the conversation owner is not available.
  std::string requested_owner;
  // ``--player <utc>`` spawns the origin's creature as the visible walking body
  // (``player_placeholder_human_m`` etc); empty keeps the old camera-only view.
  std::string player_template;
  // ``--player-morph <mop|mor>`` overrides the template's head recipe; the
  // character-creator presets (``HM_CPS_P01.mop`` etc) carry their own hair,
  // face textures and facial-hair weights.
  std::string player_morph;
  // Hero generation flags for dialogue line plot conditions
  // (gen00pt_class_race_gend: GEN_GENDER_FEMALE=259, GEN_GENDER_MALE=260,
  // GEN_RACE_DWARF=261, GEN_RACE_ELF=262, GEN_RACE_HUMAN=263,
  // GEN_CLASS_MAGE=256, GEN_CLASS_ROGUE=257, GEN_CLASS_WARRIOR=258). Empty
  // gender/race are inferred from the --player template name; class defaults
  // to warrior. ``--hero-*`` overrides them for testing other characters.
  std::string hero_gender;
  std::string hero_race;
  std::string hero_class = "warrior";
  // ``--hero-name <name>`` carries the character-creator name into the
  // new-game display/save metadata (when no save is being loaded).
  std::string hero_name;
  // ``--hero-background <1..5>`` (backgrounds.gda id) carried into new-game
  // save metadata; 0 leaves the legacy default.
  int hero_background = 0;
  // ``--hero-property <id>=<total>`` carries character-creator attribute
  // totals (properties.gda ids 1..6) into the new-game script runtime.
  std::map<int, double> hero_properties;
  // ``--hero-ability <id>`` carries the chargen-granted and purchased
  // abilities into the new-game script runtime (HasAbility etc).
  std::vector<int> hero_abilities;
  // ``--hero-ability <id>:<type>`` optional type sidecar (1 talent, 2 spell,
  // 3 skill); also accepts the older bare ``--hero-ability <id>``.
  std::map<int, int> hero_ability_types;
  // ``--hero-sound-set <res>`` carries the Appearance Voice choice into the
  // new-game save player sound set (e.g. ss_pc_mhuman_cocky).
  std::string hero_sound_set;
  // ``--hero-portrait pitch,yaw,distance,horizontal,vertical,background,expression``
  // carries the Appearance Portrait slider settings into the new-game save and
  // the in-game HUD head portrait.
  dao::content::SavedPortrait hero_portrait;
  // ``--hero-difficulty <0..3>`` retail difficulty.gda row for the new game.
  int hero_difficulty = 1;
  // ``--hero-morph <hair|beard|hairtint|browtint|eyebrows|stubble>`` carries
  // the Appearance Hair-group overrides resolved from chargenmorphcfg.xml.
  HeadMorphOverrides hero_morph;
  // Port chargen appearance envelope "DMORPH1|<preset>|<hero-morph spec>"
  // stored in save field 16950 and applied on reload.
  std::string hero_morph_blob;
  // ``--talk`` starts the conversation with the nearest creature that has one, and
  // ``--talk-advance N`` steps through N lines; both exist so a conversation can be
  // verified in a still frame without a keyboard.
  bool talk_requested = false;
  int talk_advance = 0;
  int talk_start_node = 0;
  // Overlay typeface: empty means "find a system font"; ``--no-font`` keeps the bitmap font.
  std::string font_path;
  bool font_disabled = false;
  bool no_hud = std::getenv("DAO_NO_HUD") != nullptr;
};

struct OptionParseResult {
  bool ok = true;
  int status = 0;
  std::string error;
  ViewerOptions options;
};

OptionParseResult parse_viewer_options(int argc, char** argv);

/// Parse one `--hero-morph` spec (6 hair tokens, or 18 tokens with the 12
/// Skin-group fields) into `morph`. Returns false on malformed/out-of-range
/// tokens (callers print their own diagnostic).
[[nodiscard]] bool parse_hero_morph_spec(std::string_view spec, HeadMorphOverrides& morph);

}  // namespace dao::viewer
