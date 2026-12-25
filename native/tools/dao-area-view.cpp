// Headless render of the placed creatures of one area, without textures.

// Headless render / interactive shell for one placed area of Dragon Age: Origins.
//
// Scene assembly, cut binding, dialogue UI, doors/triggers, the player body,
// HUD and input live in the extracted viewer modules; this tool parses the CLI,
// loads the area and orchestrates the viewer loop.

#include "viewer/viewer.hpp"

using namespace dao::viewer;

namespace dao::runtime {
namespace {

std::filesystem::path menu_art_directory() {
  if (const char* configured = std::getenv("DAO_MENU_DIR"); configured != nullptr &&
                                                               *configured != '\0') {
    return std::filesystem::path(configured);
  }
  std::error_code error;
  const auto exe = std::filesystem::read_symlink("/proc/self/exe", error);
  if (!error) {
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
  return exe.parent_path() / "menu";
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

struct LoadingHandoffAwaiter {
  LoadingHandoff* handoff;

  bool await_ready() const noexcept { return false; }
  void await_suspend(std::coroutine_handle<>) const noexcept {
    handoff->scene_ready.store(true, std::memory_order_release);
  }
  void await_resume() const noexcept {}
};

}  // namespace

AreaViewTask run_area_view(int argc, char** argv, SDL_Window* shared_window,
                           LoadingHandoff* handoff, dao::runtime::AreaTransitionOutcome* transition) {
#ifndef DAO_HAVE_SDL
  (void)shared_window;
#endif
  if (argc < 3) {
    std::cerr << "usage: dao-area-view <root> --area <name> [--limit N] [--offscreen out.bmp]"
                 " [--width W] [--height H]\n";
    co_return 2;
  }
  const fs::path root = argv[1];
  // An empty or wrong root used to surface as "area not found", which sent the
  // search in the wrong direction (a fish shell expands "$ROOT" before ``env``
  // sets it, so the binary receives an empty string).
  if (root.empty()) {
    std::cerr << "dao-area-view: no install root given; pass the Dragon Age install "
                 "directory as the first argument (fish: use `set ROOT /path`, not "
                 "`env ROOT=... cmd $ROOT`)\n";
    co_return 2;
  }
  if (!fs::is_directory(root)) {
    std::cerr << "dao-area-view: install root not found: " << root << '\n';
    co_return 2;
  }
  std::string area_name;
  // ``--load-save <savegame.das>`` seeds the run from a real DAO save: area,
  // player position/orientation/placeholder template, plot words and door states.
  std::string character_folder;
  std::string load_save_path;
  std::string save_out_path;
  std::string save_slot;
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
  CollisionSoup collision;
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
  bool cut_hud_requested = false;
  std::string apply_cut_final_name;
  std::vector<std::string> opening_talk_tags;
  std::vector<std::pair<std::string, int>> plot_overrides;
  int cut_frames = 1;
  double cut_fps = 10.0;
  bool cut_subtitles = false;
  // ClientOptions.GameOptions.SubtitlesLevel (CClientOptions registers default 0):
  // 0 = No Subtitles, 1 = Conversations Only, 2 = Conversations and Ambient Dialogues.
  int subtitles_level = 0;
  // ``--cut-role <tag|role>=<utc>`` spawns a cut role actor (e.g. PLAYER) from
  // that creature template; repeatable.
  std::vector<std::pair<std::string, std::string>> cut_roles;
  // ``--part:`` active party in engine slot order (``CCParty::activePartyIds``):
  // slot 0 is the leader/PLAYER template, slots 1.. are companions used for
  // ``HENCH:<resname>`` (scans from slot 1 by creature tag) and
  // ``HENCHMAN <n>`` (slot n).  ``--player`` overrides the slot-0 template.
  std::vector<std::string> party_templates;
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
  for (int index = 2; index < argc; ++index) {
    const std::string_view argument = argv[index];
    if (argument == "--area" && index + 1 < argc) {
      area_name = argv[++index];
    } else if (argument == "--load-save" && index + 1 < argc) {
      load_save_path = argv[++index];
    } else if (argument == "--character" && index + 1 < argc) {
      character_folder = argv[++index];
    } else if (argument == "--save-out" && index + 1 < argc) {
      save_out_path = argv[++index];
    } else if (argument == "--save-slot" && index + 1 < argc) {
      save_slot = argv[++index];
    } else if (argument == "--waypoint" && index + 1 < argc) {
      spawn_waypoint = argv[++index];
    } else if (argument == "--use" && index + 1 < argc) {
      use_object_tag = argv[++index];
    } else if (argument == "--props") {
      render_props = true;
      scene_flags_explicit = true;
    } else if (argument == "--rooms") {
      render_rooms = true;
      scene_flags_explicit = true;
    } else if (argument == "--creatures-only") {
      // Opt out of the interactive default (rooms + props): draw only the
      // placed actors, like the non-interactive --offscreen validation renders.
      scene_flags_explicit = true;
    } else if (argument == "--eye") {
      eye_view = true;
    } else if (argument == "--yaw" && index + 1 < argc) {
      yaw_override = std::stod(argv[++index]);
      has_yaw = true;
    } else if (argument == "--pitch" && index + 1 < argc) {
      pitch_override = std::stod(argv[++index]);
      has_pitch = true;
    } else if (argument == "--room-scale" && index + 1 < argc) {
      room_scale = std::stod(argv[++index]);
    } else if (argument == "--exclude-flag" && index + 1 < argc) {
      exclude_flags.push_back(std::stoll(argv[++index]));
    } else if (argument == "--interior") {
      // Exterior dressing that the room layouts also place indoors. No field in
      // the data says "interior": RML model rows only carry position, orientation,
      // scale, model id, two file names, a bounds sphere and a flag (``3109``,
      // values 0/2); ARL rooms only carry id, file and bounds; the ARE has no such
      // key either. ``3109 == 2`` selects FX, snow and wall hangings, so it reads
      // as an effect/shadow bit, not indoor/outdoor. Filtering by name is
      // therefore a heuristic and is labelled as one.
      for (const char* needle : {"snow", "icicle", "treeline", "fxe_", "snowpack"}) {
        exclude_models.emplace_back(needle);
      }
    } else if (argument == "--backend" && index + 1 < argc) {
      const std::string value = argv[++index];
      use_vulkan = value == "vulkan";
    } else if (argument == "--walk") {
      walk_camera = true;
      interactive = true;
    } else if (argument == "--fly") {
      fly_camera = true;
      interactive = true;
    } else if (argument == "--present") {
      present_to_window = true;
      use_vulkan = true;
    } else if (argument == "--debug") {
      debug_options = true;
    } else if (argument == "--debug-noclip") {
      debug_options = true;
      debug_noclip = true;
    } else if (argument == "--interactive") {
      interactive = true;
    } else if (argument == "--font" && index + 1 < argc) {
      font_path = argv[++index];
    } else if (argument == "--no-font") {
      font_disabled = true;
    } else if (argument == "--no-hud") {
      no_hud = true;
    } else if (argument == "--talk") {
      talk_requested = true;
    } else if (argument == "--talk-node" && index + 1 < argc) {
      talk_start_node = std::stoi(argv[++index]);
      talk_requested = true;
    } else if (argument == "--talk-advance" && index + 1 < argc) {
      talk_advance = std::stoi(argv[++index]);
      talk_requested = true;
    } else if (argument == "--markers") {
      show_markers = true;
    } else if (argument == "--tile-shrink" && index + 1 < argc) {
      tile_shrink = std::stod(argv[++index]);
    } else if (argument == "--dump-every" && index + 1 < argc) {
      dump_every = std::stoi(argv[++index]);
    } else if (argument == "--frames" && index + 1 < argc) {
      frames = std::stoi(argv[++index]);
    } else if (argument == "--fps" && index + 1 < argc) {
      fps_arg = std::stoi(argv[++index]);  // 0 = unlimited, default 60 (0 when presenting)
    } else if (argument == "--auto-forward") {
      auto_forward = true;
    } else if (argument == "--debug-ids") {
      debug_ids = true;
    } else if (argument == "--exclude" && index + 1 < argc) {
      exclude_models.emplace_back(argv[++index]);
    } else if (argument == "--at" && index + 3 < argc) {
      look_at = {std::stod(argv[++index]), std::stod(argv[++index]), std::stod(argv[++index])};
      has_look_at = true;
    } else if (argument == "--room-radius" && index + 1 < argc) {
      room_radius = std::stof(argv[++index]);
    } else if (argument == "--path" && index + 4 < argc) {
      path_query = {std::stod(argv[++index]), std::stod(argv[++index]), std::stod(argv[++index]),
                    std::stod(argv[++index])};
    } else if (argument == "--walk-test" && index + 1 < argc) {
      walk_test_steps = std::stoi(argv[++index]);
    } else if (argument == "--floor" && index + 2 < argc) {
      floor_probes.push_back({std::stod(argv[++index]), std::stod(argv[++index])});
    } else if (argument == "--tag" && index + 1 < argc) {
      tag_filter = argv[++index];
    } else if (argument == "--limit" && index + 1 < argc) {
      limit = std::stoi(argv[++index]);
      limit_given = true;
    } else if (argument == "--offscreen" && index + 1 < argc) {
      output = argv[++index];
    } else if (argument == "--width" && index + 1 < argc) {
      width = std::stoi(argv[++index]);
    } else if (argument == "--height" && index + 1 < argc) {
      height = std::stoi(argv[++index]);
    } else if (argument == "--distance" && index + 1 < argc) {
      distance = std::stof(argv[++index]);
      distance_given = true;
    } else if (argument == "--supersample" && index + 1 < argc) {
      supersample = std::max(1, std::stoi(argv[++index]));
    } else if (argument == "--idle") {
      idle = true;
    } else if (argument == "--player" && index + 1 < argc) {
      player_template = argv[++index];
    } else if (argument == "--player-morph" && index + 1 < argc) {
      player_morph = argv[++index];
    } else if (argument == "--hero-gender" && index + 1 < argc) {
      const std::string value = lower_text(argv[++index]);
      if (value == "m" || value == "male" || value == "1") {
        hero_gender = "male";
      } else if (value == "f" || value == "female" || value == "0") {
        hero_gender = "female";
      } else {
        std::cerr << "dao-area-view: --hero-gender expects male|female\n";
        co_return 2;
      }
    } else if (argument == "--hero-race" && index + 1 < argc) {
      const std::string value = lower_text(argv[++index]);
      if (value == "human" || value == "elf" || value == "dwarf") {
        hero_race = value;
      } else {
        std::cerr << "dao-area-view: --hero-race expects human|elf|dwarf\n";
        co_return 2;
      }
    } else if (argument == "--hero-class" && index + 1 < argc) {
      const std::string value = lower_text(argv[++index]);
      if (value == "warrior" || value == "rogue" || value == "mage") {
        hero_class = value;
      } else {
        std::cerr << "dao-area-view: --hero-class expects warrior|rogue|mage\n";
        co_return 2;
      }
    } else if (argument == "--anim" && index + 1 < argc) {
      anim_name = argv[++index];
    } else if (argument == "--time" && index + 1 < argc) {
      anim_time = std::stod(argv[++index]);
    } else if (argument == "--cut" && index + 1 < argc) {
      cut_name = argv[++index];
      cut_requested = true;
    } else if (argument == "--cut") {
      // handled above
    } else if (argument == "--cut-once") {
      cut_once = true;
    } else if (argument == "--cut-hud") {
      cut_hud_requested = true;
    } else if (argument == "--apply-cut-final" && index + 1 < argc) {
      apply_cut_final_name = argv[++index];
    } else if (argument == "--opening-talk" && index + 1 < argc) {
      opening_talk_tags.push_back(argv[++index]);
    } else if (argument == "--opening-talk-next" && index + 1 < argc) {
      opening_talk_tags.push_back(argv[++index]);
    } else if (argument == "--plot" && index + 2 < argc) {
      const std::string guid = argv[++index];
      const int flag = std::atoi(argv[++index]);
      plot_overrides.emplace_back(guid, flag);
    } else if (argument == "--cut-time" && index + 1 < argc) {
      cut_time = std::stod(argv[++index]);
    } else if (argument == "--cut-frames" && index + 1 < argc) {
      cut_frames = std::max(1, std::stoi(argv[++index]));
    } else if (argument == "--cut-fps" && index + 1 < argc) {
      cut_fps = std::max(0.001, std::stod(argv[++index]));
    } else if (argument == "--cut-subtitles") {
      cut_subtitles = true;
    } else if (argument == "--subtitles" && index + 1 < argc) {
      const std::string value = argv[++index];
      if (value == "0" || value == "none" || value == "no" || value == "off") {
        subtitles_level = 0;
      } else if (value == "1" || value == "conversations" || value == "conversation" ||
                 value == "dialog" || value == "on") {
        subtitles_level = 1;
      } else if (value == "2" || value == "all" || value == "ambient" || value == "full") {
        subtitles_level = 2;
      } else {
        std::cerr << "dao-area-view: --subtitles expects 0|1|2 "
                     "(none / conversations / conversations+ambient)\n";
        co_return 2;
      }
    } else if (argument == "--conversation-turn-offset" && index + 1 < argc) {
      const std::string text = argv[++index];
      if (std::sscanf(text.c_str(), "%lf,%lf,%lf", &conversation_turn_offset[0],
                      &conversation_turn_offset[1], &conversation_turn_offset[2]) != 3) {
        std::cerr << "dao-area-view: --conversation-turn-offset expects x,y,z\n";
        co_return 2;
      }
    } else if (argument == "--cut-role" && index + 1 < argc) {
      const std::string spec = argv[++index];
      const auto equals = spec.find('=');
      if (equals == std::string::npos || equals == 0 || equals + 1 >= spec.size()) {
        std::cerr << "dao-area-view: --cut-role expects <tag|role>=<utc>\n";
        co_return 2;
      }
      cut_roles.emplace_back(spec.substr(0, equals), spec.substr(equals + 1));
    } else if (argument == "--party") {
      if (index + 1 >= argc || std::string_view(argv[index + 1]).starts_with("--")) {
        std::cerr << "dao-area-view: --party expects a comma-separated active party in slot "
                     "order, e.g. --party player_placeholder_human_m,gen00fl_alistair,"
                     "gen00fl_dog (slot 0 is the leader; companions start at slot 1)\n";
        co_return 2;
      }
      std::string spec = argv[++index];
      std::size_t start = 0;
      while (start <= spec.size()) {
        const std::size_t comma = spec.find(',', start);
        std::string entry = spec.substr(start, comma == std::string::npos
                                                    ? std::string::npos
                                                    : comma - start);
        while (!entry.empty() && (entry.front() == ' ' || entry.front() == '\t')) {
          entry.erase(entry.begin());
        }
        while (!entry.empty() && (entry.back() == ' ' || entry.back() == '\t')) {
          entry.pop_back();
        }
        if (entry.size() > 4 && lower_text(entry.substr(entry.size() - 4)) == ".utc") {
          entry.resize(entry.size() - 4);
        }
        if (!entry.empty()) {
          party_templates.push_back(entry);
        }
        if (comma == std::string::npos) {
          break;
        }
        start = comma + 1;
      }
    } else if (argument == "--owner" && index + 1 < argc) {
      requested_owner = argv[++index];
      while (!requested_owner.empty() &&
             (requested_owner.back() == '\0' || requested_owner.back() == ' ')) {
        requested_owner.pop_back();
      }
      if (requested_owner.size() > 4 &&
          lower_text(requested_owner.substr(requested_owner.size() - 4)) == ".utc") {
        requested_owner.resize(requested_owner.size() - 4);
      }
    } else {
      std::cerr << "dao-area-view: unknown argument " << argument << '\n';
      co_return 2;
    }
  }
  std::optional<dao::content::SaveGame> loaded_save;
  std::optional<double> loaded_yaw;
  bool cut_hud_visible = cut_hud_requested || std::getenv("DAO_CUT_HUD") != nullptr;
  if (!load_save_path.empty()) {
    try {
      loaded_save = dao::content::read_save(load_save_path);
    } catch (const std::exception& error) {
      std::cerr << "dao-area-view: cannot read save " << load_save_path << ": " << error.what()
                << '\n';
      co_return 1;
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
    loaded_yaw = std::atan2(2.0 * (qw * qz + qx * qy),
                            1.0 - 2.0 * (qy * qy + qz * qz));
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
      const std::string candidate =
          "player_placeholder_" + race + (female ? "_f" : "_m");
      player_template = candidate;
    }
    std::printf("save: build=%d area=%s player='%s' pos=(%.4f, %.4f, %.4f) plots=%zu "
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
  if (area_name.empty() ||
      (output.empty() && !interactive && floor_probes.empty() && walk_test_steps <= 0 &&
       !path_query && use_object_tag.empty())) {
    std::cerr << "dao-area-view: --area and (--offscreen, --interactive, --use or --floor) "
                 "are required\n";
    co_return 2;
  }

  try {
    ResourceManager manager(root);
  // Real plot table (all .plo resources) with persisted flag words. The
  // character-creation plot (gen00pt_class_race_gend, GUID
  // 64F06DB1ED4B49F18DF326A0B1C2D06C) declares flags 256..263 above the 128
  // stored bits; the engine answers those by running its plot script. This
  // runtime does not run plot scripts yet, so the host supplies the computed
  // creation flags from the same hero gender/race/class inputs as before.
  auto plot_table = std::make_shared<dao::content::PlotTable>(
      dao::content::PlotTable::load(manager));
  auto plot_state = std::make_shared<dao::content::PlotState>(plot_table);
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
    plot_state->set_computed(gen_guid, race == "dwarf" ? 261 : (race == "elf" ? 262 : 263),
                             true);
    plot_state->set_computed(gen_guid,
                             hero_class == "mage" ? 256 : (hero_class == "rogue" ? 257 : 258),
                             true);
  }
  if (loaded_save) {
    for (const auto& saved_plot : loaded_save->plot_flags) {
      plot_state->words[lower_text(saved_plot.guid)] = saved_plot.words;
    }
  }
  for (const auto& [guid, flag] : plot_overrides) {
    const bool applied = plot_state->set_flag(guid, flag, true);
    std::printf("plot override: %s[%d] = 1%s\n", guid.c_str(), flag,
                applied ? "" : " (undeclared/persisted flag not written)");
  }
  const dao::content::PlotFlagQuery plot_flag_lookup =
      [plot_state](const std::string& guid, int flag) {
        return plot_state->get_flag(guid, flag);
      };
    std::optional<LookAtResources> look_at_resources;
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
    std::unique_ptr<dao::ui::FontFace> hud_face;
    std::unique_ptr<dao::ui::FontFace> overlay_face;
    std::unique_ptr<dao::ui::FontFace> hover_face;
    if (!font_disabled) {
      const int font_pixels = std::clamp(height / 56, 11, 30);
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
      overlay_face =
          load_ui_face(manager, font_path, "nogard_text.ttf", dialogue_px);
      hover_face = load_ui_face(manager, font_path, "nogard_text.ttf", floaty_px);
      if (overlay_face != nullptr) {
        std::printf("text: dialogue %d px face (Dragon Text), floaty %d px\n", dialogue_px,
                    floaty_px);
      }
    }
    const std::string area_entry =
        area_name.find('.') == std::string::npos ? area_name + ".are" : area_name;
    const auto area_resolution = manager.resolve(area_entry);
    if (area_resolution.missing()) {
      std::cerr << "dao-area-view: area not found: " << area_entry << '\n';
      co_return 1;
    }
    auto area = dao::world::read_area_objects_from_rim(
        manager.root() / area_resolution.winner->container, area_resolution.winner->name);
    if (loaded_save) {
      // Restore saved creature positions, orientations and active flags onto
      // the ARE creature rows.  Saved creatures are not necessarily in ARE
      // order and their saved Tag field is often empty; match by tag first
      // when present, else by template resref + exact position, else nearest
      // same-template row.
      const auto& saved_creatures = loaded_save->area().creatures;
      std::vector<bool> matched_saved(saved_creatures.size(), false);
      auto distance_sq = [](const std::array<double, 3>& a, const std::array<double, 3>& b) {
        const double dx = a[0] - b[0];
        const double dy = a[1] - b[1];
        const double dz = a[2] - b[2];
        return dx * dx + dy * dy + dz * dz;
      };
      std::size_t matched = 0;
      for (auto& object : area.objects) {
        if (object.kind != "creature" || !object.template_resref) {
          continue;
        }
        const std::string wanted_template = lower_text(*object.template_resref);
        const std::string wanted_tag = lower_text(object.tag.value_or(""));
        std::optional<std::size_t> best;
        double best_score = 1e30;
        for (std::size_t index = 0; index < saved_creatures.size(); ++index) {
          if (matched_saved[index]) {
            continue;
          }
          const auto& saved = saved_creatures[index];
          if (lower_text(saved.template_resref) != wanted_template) {
            continue;
          }
          const std::string saved_tag = lower_text(saved.tag);
          double score = distance_sq(saved.position, object.position);
          if (!wanted_tag.empty() && saved_tag == wanted_tag) {
            score = -1.0;  // exact tag match wins
          } else if (score <= 0.01 * 0.01) {
            score = 0.0;   // exact position match next
          } else {
            score += 1000.0;  // moved/ambiguous fallback: nearest same template
          }
          if (!best.has_value() || score < best_score) {
            best = index;
            best_score = score;
          }
        }
        if (!best.has_value()) {
          continue;
        }
        matched_saved[*best] = true;
        const auto& saved = saved_creatures[*best];
        object.position = saved.position;
        object.orientation = saved.orientation;
        object.active = saved.active;
        ++matched;
      }
      std::printf("save: applied %zu/%zu saved creatures to area rows\n", matched,
                  saved_creatures.size());
      std::fflush(stdout);
      if (std::getenv("DAO_TRACE_VIEWER") != nullptr) {
        std::printf("viewer-trace: after creature apply\n");
        std::fflush(stdout);
      }
    }

    if (!apply_cut_final_name.empty()) {
      // After a standalone cutscene the original moves bound creatures to the
      // cut actor's FinalPos/FinalOri (stage placement applied) rather than
      // leaving them at their pre-cutscene spawn rows.  New-game flow passes
      // this for the origin intro cut so the courtyard actors stay where the
      // cutscene left them, and new saves capture those positions.
      std::string entry = apply_cut_final_name;
      if (entry.find('.') == std::string::npos) {
        entry += ".cut";
      }
      const auto resolution = manager.resolve(entry);
      if (resolution.missing()) {
        std::cerr << "dao-area-view: cut not found for --apply-cut-final: " << entry << '\n';
        co_return 1;
      }
      try {
        const auto bytes = manager.read_resolution(resolution);
        const auto scene = dao::world::parse_cut(bytes, entry);
        std::string final_area = scene.area.empty() ? area_name : scene.area;
        if (final_area.size() < 4 || final_area.substr(final_area.size() - 4) != ".are") {
          final_area += ".are";
        }
        const auto placement =
            dao::world::stage_world_placement(manager, final_area, scene.stage);
        std::size_t applied = 0;
        for (const auto& actor : scene.actors) {
          const std::string target_tag =
              lower_text(actor.mapping_tag.empty() ? actor.tag : actor.mapping_tag);
          if (target_tag.empty()) {
            continue;
          }
          for (auto& object : area.objects) {
            if (object.kind != "creature" || !object.tag.has_value() ||
                lower_text(*object.tag) != target_tag) {
              continue;
            }
            const auto rotated = rotate_vector(placement.orientation, actor.final_pos);
            object.position = {placement.position[0] + rotated[0],
                               placement.position[1] + rotated[1],
                               placement.position[2] + rotated[2]};
            object.orientation =
                quat_mul_xyzw(placement.orientation, actor.final_ori);
            ++applied;
            std::printf("cut-final: %s -> %s pos=(%.2f, %.2f, %.2f)\n", actor.tag.c_str(),
                        target_tag.c_str(), object.position[0], object.position[1],
                        object.position[2]);
            break;
          }
        }
        std::printf("cut-final: applied %zu placements from %s\n", applied, entry.c_str());
        std::fflush(stdout);
      } catch (const std::exception& error) {
        std::cerr << "dao-area-view: cannot apply cut final transforms from " << entry << ": "
                  << error.what() << '\n';
        co_return 1;
      }
    }

    if (!use_object_tag.empty()) {
      const auto equal_tag = [](std::string a, std::string b) {
        std::transform(a.begin(), a.end(), a.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::transform(b.begin(), b.end(), b.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return a == b;
      };
      std::optional<std::size_t> index;
      for (std::size_t object_index = 0; object_index < area.objects.size(); ++object_index) {
        const auto& object = area.objects[object_index];
        if (object.tag.has_value() && equal_tag(*object.tag, use_object_tag)) {
          index = object_index;
          break;
        }
      }
      if (!index.has_value()) {
        std::cerr << "dao-area-view: object '" << use_object_tag << "' not found in area "
                  << area_name << '\n';
        co_return 1;
      }
      const auto requested =
          fire_placeable_use(manager, area, *index, area.tag.value_or(area_name),
                             player_template, plot_state);
      for (const auto& request : requested) {
        if (!request.area.empty() && request.area != "world_map" && transition != nullptr) {
          transition->requested = true;
          transition->area = request.area;
          transition->waypoint = request.waypoint;
          break;
        }
      }
      co_return 0;
    }

    const auto appearance_resolution = manager.resolve("apr_base.gda");
    if (appearance_resolution.missing()) {
      std::cerr << "dao-area-view: apr_base.gda not found\n";
      co_return 1;
    }
    const auto appearance_bytes = manager.read_resolution(appearance_resolution);
    const auto appearances = AppearanceTable::parse(appearance_bytes, "apr_base.gda");
    VariationTables tables(manager);

    // Ambient idle patterns: the ARE object's own VarTable carries
    // AMBIENT_ANIM_PATTERN (bhn100ar_castle_cousland: Duncan 19 arms_crossed,
    // father 34 hands_behind_back, Howe 11 arms_crossed, guards 24/28/29, ...),
    // overriding the shared .utc template which leaves it at 0. Pattern rows
    // live in ambient_anim_patterns.gda and resolve through anim_base.gda and
    // humanoid.anb below; 0 falls back to the base standing idle (mh_m.p.ani).
    std::map<std::string, dao::world::Animation> idle_cache;
    const auto idle_for = [&](std::string_view tag) -> std::pair<std::string, double> {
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
    };
    if (std::getenv("DAO_TRACE_VIEWER") != nullptr) {
      std::printf("viewer-trace: after ambient setup\n");
      std::fflush(stdout);
    }
    // Real ambient animation patterns: AMBIENT_ANIM_PATTERN in a creature
    // template's VarTable indexes ambient_anim_patterns.gda, whose anim ids
    // index anim_base.gda (type 5 = loop, tree name, next id); humanoid.anb
    // maps each tree name to its .ani clip. Patterns like `praying` (32) and
    // `sit_on_ground` (23) resolve through enter/loop chains.
    struct AmbientPatternRow {
      int type = 0;
      std::vector<double> values;
    };
    struct AmbientAnimRow {
      int type = 0;
      int next = 0;
      std::string tree;
    };
    std::map<int, AmbientPatternRow> ambient_patterns;
    std::map<int, AmbientAnimRow> ambient_anims;
    std::map<std::string, std::string> humanoid_clips;
    {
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
                ambient_patterns.emplace(static_cast<int>(id_field->value.integer),
                                         std::move(entry));
              }
            }
          }
        } catch (const std::exception&) {
          ambient_patterns.clear();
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
                ambient_anims.emplace(static_cast<int>(id_field->value.integer), std::move(entry));
              }
            }
          }
        } catch (const std::exception&) {
          ambient_anims.clear();
        }
      }
      std::vector<std::byte> humanoid_bytes;
      if (la_read_payload_non_v22(manager, "humanoid.anb", humanoid_bytes)) {
        try {
          const auto tree = dao::world::parse_cub(humanoid_bytes, "humanoid.anb");
          for (const auto& node : tree.nodes) {
            if (!node.name.empty() && !node.clip.empty()) {
              humanoid_clips[lower_text(node.name)] = node.clip;
            }
          }
        } catch (const std::exception&) {
          humanoid_clips.clear();
        }
      }
    }
    const auto ambient_for = [&](std::string_view tag, int pattern) -> std::pair<std::string, double> {
      const auto phase = idle_for(tag).second;
      if (pattern > 0) {
        const auto pattern_it = ambient_patterns.find(pattern);
        if (pattern_it != ambient_patterns.end()) {
          std::vector<int> ids;
          for (const double raw : pattern_it->second.values) {
            const int id = static_cast<int>(std::floor(raw + 0.0001));
            if (id > 0) {
              ids.push_back(id);
            }
          }
          const auto clip_for = [&](int id) -> std::string {
            const auto anim_it = ambient_anims.find(id);
            if (anim_it == ambient_anims.end() || anim_it->second.tree.empty()) {
              return {};
            }
            const auto clip_it = humanoid_clips.find(lower_text(anim_it->second.tree));
            return clip_it != humanoid_clips.end() ? clip_it->second : std::string();
          };
          for (const int start : ids) {
            int current = start;
            for (int depth = 0; depth < 8; ++depth) {
              const auto anim_it = ambient_anims.find(current);
              if (anim_it == ambient_anims.end()) {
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
      return idle_for(tag);
    };

    // Cutscene playback state for ``--cut``: parsed stage, sampled actors and
    // the cub node -> clip mapping used to pose matching area creatures.
    std::optional<dao::world::PlaybackSample> cut_sample;
    std::optional<dao::world::CutScene> cut_scene_data;
    std::string active_cut_name;
    std::optional<dao::world::Stage> cut_stage_data;
    dao::world::StagePlacement cut_stage_placement;
    bool cut_has_stage = false;
    std::map<std::string, dao::world::CubNode> cut_cub_nodes;
    std::map<int, std::string> cut_weapon_part_names;
    std::vector<DoorBody> cut_rigid_models;
    std::set<std::string> cut_bound_placeables;
    // Dialogue line cuts add their own cut-animated door bodies and hide the
    // matching ARE door bodies for the duration of the line cut.
    std::size_t dialogue_rigid_model_base = 0;
    std::vector<std::size_t> dialogue_hidden_door_indices;
    bool dialogue_rigid_models_added = false;
    // weaponparts.gda: row id -> skeletal attachment node code (Prop01 = right
    // hand, Prop02 = left hand; column 0x90028895 is read by
    // ActionLinkToActor and AnimBaseWield::AttachWeaponToNode).
    const auto cut_node_name = [&](int node_id) -> std::string {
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
    };
    std::map<std::string, std::vector<std::size_t>> cut_actor_by_tag;
    // Cut actor -> area creature alias established while resolving mapping tags
    // (OWNER is the nearest area creature; plain tags alias their area object).
    std::map<std::string, std::size_t> cut_object_alias;
    // Conditional party actors (HENCH/HENCHMAN) hidden until party selection.
    std::set<std::size_t> cut_hidden_slots;
    std::map<std::string, std::vector<std::size_t>> cut_actor_by_suffix;
    std::map<std::string, std::size_t> cut_actor_tag_cursor;
    std::map<std::string, std::size_t> cut_actor_suffix_cursor;
    std::map<std::string, dao::world::Animation> cut_animations;
    std::vector<double> cut_actor_heights;
    std::map<std::string, dao::world::FxActorBlueprint> cut_face_blueprints;
    std::map<std::string, dao::world::FxAnimSet> cut_face_sets;
    TalkTexts cut_texts;
    bool cut_texts_loaded = false;
    const auto cut_line_text = [&](int strref) -> std::string {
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
    };
    // Party-leader gender drives the `_f` voice/facial suffix (only used when
    // the sound event exists; the English face sets are almost all `_m`).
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
            const auto document = dao::gff3::parse_gff3(manager.read_resolution(resolution),
                                                       resolution.winner->name);
            if (document.root) {
              cut_player_female = dao::world::gender_code(*document.root) == "hf";
            }
          } catch (const std::exception&) {
          }
        }
      }
    }
    std::map<std::string, std::set<std::string>> cut_voice_bank_samples;
    const auto voice_sample_in_bank = [&](const std::string& project,
                                          const std::string& group) -> bool {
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
    };
    const auto find_cut_actor = [&](const std::string& object_tag)
        -> const dao::world::ActorSample* {
      if (!cut_sample.has_value()) {
        return nullptr;
      }
      const std::string wanted = lower_text(object_tag);
      const auto alias = cut_object_alias.find(wanted);
      if (alias != cut_object_alias.end() &&
          alias->second < cut_sample->actors.size()) {
        return &cut_sample->actors[alias->second];
      }
      const auto take_next =
          [&](const std::map<std::string, std::vector<std::size_t>>& table,
              std::map<std::string, std::size_t>& cursors) -> const dao::world::ActorSample* {
        const auto found = table.find(wanted);
        if (found == table.end() || found->second.empty()) {
          return nullptr;
        }
        std::size_t& cursor = cursors[wanted];
        while (cursor < found->second.size() &&
               cut_hidden_slots.count(found->second[cursor]) != 0) {
          ++cursor;
        }
        if (cursor >= found->second.size()) {
          return nullptr;
        }
        return &cut_sample->actors[found->second[cursor++]];
      };
      if (const auto* exact = take_next(cut_actor_by_tag, cut_actor_tag_cursor)) {
        return exact;
      }
      return take_next(cut_actor_by_suffix, cut_actor_suffix_cursor);
    };
    const auto face_blueprint_for =
        [&](const std::string& requested) -> const dao::world::FxActorBlueprint* {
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
    };
    const auto face_set_for = [&](const std::string& requested) -> const dao::world::FxAnimSet* {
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
    };
    // A SpeakLine/AnimateFace track's facial animation group and its negative
    // lead-in offset (``FxAnim.start_time`` -> startOffset in
    // FxActorInstance::Tick).  The voice starts when the curve clock reaches 0.
    const auto facial_group = [&](const dao::world::CutTrack& track)
        -> std::pair<std::string, double> {
      if (track.strref == 0 || (track.type_id == 23 && track.no_vo_in_game != 0)) {
        return {"", 0.0};
      }
      std::string suffix = "_m";
      if (track.type_id == 23 && cut_player_female &&
          voice_sample_in_bank(track.vo_bank, std::to_string(track.strref) + "_f")) {
        suffix = "_f";
      }
      std::string group = std::to_string(track.strref) + suffix;
      double offset = 0.0;
      if (const auto* set = face_set_for(group)) {
        for (const auto& candidate : set->anims) {
          if (candidate.name == group || set->group_name == group) {
            offset = candidate.start_time < 0.0 ? -candidate.start_time : 0.0;
            break;
          }
        }
      }
      return {group, offset};
    };
    // Evaluate the active facial animation of one cut actor at ``time``:
    // ActionSpeakLine (23) plays group ``<strref>_m`` with the voice and
    // ActionAnimateFace (44) plays ``<strref>_m`` silently; ``fa_head_move``
    // is the engine play level (bones with level >= playLevel only).
    const auto update_cut_face_pose = [&](ActorBody& body, const dao::world::CutActor& actor,
                                          double time) {
      body.face_pose.clear();
      body.face_level = 0;
      if (body.face_blueprint == nullptr || body.face_bindings.empty()) {
        return;
      }
      const dao::world::CutTrack* chosen = nullptr;
      for (const auto& track : actor.tracks) {
        if (track.type_id != 23 && track.type_id != 44) {
          continue;
        }
        if (time < track.start) {
          continue;
        }
        if (chosen == nullptr || track.start >= chosen->start) {
          chosen = &track;
        }
      }
      if (chosen == nullptr) {
        return;
      }
      const auto [group, offset] = facial_group(*chosen);
      if (group.empty()) {
        return;
      }
      const auto* set = face_set_for(group);
      if (set == nullptr) {
        return;
      }
      const dao::world::FxAnim* anim = nullptr;
      for (const auto& candidate : set->anims) {
        if (candidate.name == group || set->group_name == group) {
          anim = &candidate;
          break;
        }
      }
      if (anim == nullptr) {
        return;
      }
      double position = (time - chosen->start) - offset;
      if (position > anim->end_time) {
        position = anim->end_time;
      }
      body.face_level = chosen->fa_head_move;
      body.face_pose = dao::world::evaluate_bone_poses(*body.face_blueprint, anim, position);
    };
    if (cut_requested) {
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
        co_return 1;
      }
      if (cut_resolution.winner->version && *cut_resolution.winner->version == "V2.2") {
        std::cerr << "dao-area-view: cutscene is in protected V2.2 content\n";
        co_return 1;
      }
      const auto cut_bytes = manager.read_resolution(cut_resolution);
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
      cut_stage_placement =
          dao::world::stage_world_placement(manager, cut_area, scene.stage);
      cut_sample = dao::world::sample_playback(
          scene, cut_time, cut_has_stage ? &*cut_stage_data : nullptr, cut_stage_placement,
          {}, {}, conversation_turn_offset);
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
                << " fov=" << cut_sample->camera_fov << " actors=" << cut_sample->actors.size()
                << '\n';
    }
    // Roles named by the cut (PLAYER, HENCHMAN n, ...) have no area creature;
    // ``--cut-role <tag>=<utc>`` (or ``--player <utc>`` for PLAYER) supplies a
    // template and a synthetic creature is spawned with the cut actor's tag.
    std::vector<AreaObject> cut_role_objects;
    cut_role_objects.reserve(64);
    std::set<const AreaObject*> synthetic_cut_objects;
    // Synthetic role creatures preloaded from --cut-role for dialogue line cuts
    // (e.g. CamFollowSoldier/GatesSoldier in bhn100cs_intro). They stay hidden
    // until a cut actor binds them by tag, then hide again when the cut ends.
    std::set<std::string> preloaded_role_tags;
    // Walk mode keeps a hidden ActorBody for the cut-only ``PLAYER`` role so a
    // conversation's embedded cut scene can bind the player without rebuilding
    // the area. It is never drawn as an ambient NPC.
    AreaObject dialog_player_object;
    bool dialog_player_spawned = false;
    if (interactive && !player_template.empty() && !cut_requested) {
      dialog_player_object.kind = "creature";
      dialog_player_object.template_resref = player_template;
      if (dialog_player_object.template_resref->size() > 4 &&
          dialog_player_object.template_resref->substr(
              dialog_player_object.template_resref->size() - 4) == ".utc") {
        dialog_player_object.template_resref->resize(
            dialog_player_object.template_resref->size() - 4);
      }
      dialog_player_object.tag = "PLAYER";
      dialog_player_spawned = true;
    }
    std::vector<std::pair<std::string, std::string>> effective_roles = cut_roles;
    if (cut_requested && !player_template.empty()) {
      effective_roles.emplace_back("PLAYER", player_template);
    } else if (cut_requested && !party_templates.empty()) {
      effective_roles.emplace_back("PLAYER", party_templates.front());
    }
    // Resolve a cub node name (``pose_0``, ``transition_8_0``) to its parsed
    // .ani, caching animations for the lifetime of the render.
    const auto resolve_cut_clip_anim =
        [&](const std::string& node_name) -> const dao::world::Animation* {
      const auto node_it = cut_cub_nodes.find(lower_text(node_name));
      if (node_it == cut_cub_nodes.end() || node_it->second.clip.empty()) {
        return nullptr;
      }
      const std::string& clip_file = node_it->second.clip;
      auto anim_it = cut_animations.find(clip_file);
      if (anim_it == cut_animations.end()) {
        const auto clip_resolution = manager.resolve(clip_file);
        if (clip_resolution.missing()) {
          return nullptr;
        }
        try {
          anim_it = cut_animations
                        .emplace(clip_file,
                                 dao::world::parse_ani(
                                     manager.read_resolution(clip_resolution), clip_file))
                        .first;
        } catch (const std::exception&) {
          return nullptr;
        }
      }
      return &anim_it->second;
    };
    // Conversation participants carry their pose state (poseId, poseTime)
    // across line cuts (Cutscene::Actor::UpdatePoseTransition / Conversation::
    // Participant): a changed pose blends pose_<prev> at the continued time
    // through transition_<prev>_<new> and restarts the new pose at 0; an
    // unchanged pose keeps playing without resetting. Keyed by live body.
    struct CutPoseState {
      int pose_id = -1;
      double pose_time = 0.0;
      bool initialized = false;
    };
    struct CutLinePoseState {
      int prev_id = -1;
      double pose_time_in = 0.0;
      bool has_transition = false;
      double delay = 0.0;
      bool initialized = false;
    };
    std::map<const ActorBody*, CutPoseState> cut_pose_states;
    std::map<const ActorBody*, CutLinePoseState> cut_line_pose_states;
    // Rebuild a live body's clip layers from the sampled cut actor: each active
    // clip resolves through its cub node to a .ani and samples at clip time.
    const auto apply_cut_body_layers = [&](ActorBody& body,
                                           const dao::world::ActorSample& actor_sample,
                                           double time) {
      body.use_cut_layers = true;
      body.cut_layers.clear();
      const auto push_layer = [&](const std::string& node_name,
                                  const dao::world::Animation* anim, double sample_time,
                                  double weight) {
        if (anim != nullptr && weight > 0.0) {
          double layer_time = sample_time;
          const auto node_it = cut_cub_nodes.find(lower_text(node_name));
          const bool looping =
              node_it != cut_cub_nodes.end() &&
              (node_it->second.playback_flags & 1) == 0;
          if (anim->length > 0.0) {
            if (looping) {
              layer_time -= std::floor(layer_time / anim->length) * anim->length;
            } else if (layer_time > anim->length) {
              layer_time = anim->length;
            }
          }
          if (layer_time < 0.0) {
            layer_time = 0.0;
          }
          body.cut_layers.push_back(
              ActorBody::ClipLayer{anim, layer_time, weight});
        }
      };
      // Base idle pose (``pose_<N>``) with Actor::UpdatePose transitions.
      // previous pose until transitionDelay, ``transition_<prev>_<cur>`` clip
      // length blended over the next transitionLength seconds (0.5 s ramp),
      // then the current pose at (t - delay - transitionLength) * poseSpeed.
      const auto push_ambient_base_layer = [&]() {
        if (body.clip == nullptr) {
          return;
        }
        double ambient_time = body.ambient_base_time + time;
        if (body.clip->length > 0.0) {
          ambient_time -= std::floor(ambient_time / body.clip->length) * body.clip->length;
        }
        body.cut_layers.push_back(ActorBody::ClipLayer{body.clip, ambient_time, 1.0});
      };
      if (!actor_sample.pose_clip.empty()) {
        const int pose_id = std::atoi(actor_sample.pose_clip.c_str() + 5);
        const dao::world::Animation* current_pose_anim =
            resolve_cut_clip_anim(actor_sample.pose_clip);
        auto& participant_pose = cut_pose_states[&body];
        auto& line_pose = cut_line_pose_states[&body];
        if (!line_pose.initialized) {
          // Actor::UpdatePoseTransition at line-cut creation: previous pose
          // comes from the conversation participant when it already has one,
          // otherwise from the cut actor's previous_pose field; poseTimeIn is
          // the participant's continuing pose clock; a pose change resets the
          // participant's pose clock for the new pose.
          const int prev_from_participant =
              participant_pose.initialized ? participant_pose.pose_id : -1;
          line_pose.prev_id = prev_from_participant >= 0 ? prev_from_participant
                                                         : actor_sample.previous_pose;
          line_pose.pose_time_in =
              participant_pose.initialized ? participant_pose.pose_time : 0.0;
          line_pose.has_transition =
              line_pose.prev_id >= 0 && line_pose.prev_id != pose_id;
          line_pose.delay = line_pose.has_transition ? actor_sample.transition_delay : 0.0;
          line_pose.initialized = true;
          participant_pose.pose_id = pose_id;
          participant_pose.initialized = true;
          if (line_pose.has_transition) {
            participant_pose.pose_time = 0.0;
          }
          if (std::getenv("DAO_POSE_DEBUG") != nullptr) {
            std::fprintf(stderr,
                         "pose: %s prev=%d cur=%d time_in=%.3f delay=%.3f transition=%d\n",
                         body.source_tag.c_str(), line_pose.prev_id, pose_id,
                         line_pose.pose_time_in, line_pose.delay,
                         resolve_cut_clip_anim("transition_" + std::to_string(line_pose.prev_id) +
                                               "_" + std::to_string(pose_id)) != nullptr
                             ? 1
                             : 0);
          }
        }
        const int prev_id = line_pose.prev_id;
        const bool has_transition = line_pose.has_transition;
        const double delay = line_pose.delay;
        const double pose_time_in = line_pose.pose_time_in;
        const dao::world::Animation* prev_anim =
            has_transition ? resolve_cut_clip_anim("pose_" + std::to_string(prev_id)) : nullptr;
        const dao::world::Animation* trans_anim =
            has_transition
                ? resolve_cut_clip_anim("transition_" + std::to_string(prev_id) + "_" +
                                        std::to_string(pose_id))
                : nullptr;
        const double transition_length = trans_anim != nullptr ? trans_anim->length : 0.0;
        const std::string prev_node = "pose_" + std::to_string(prev_id);
        const std::string trans_node =
            "transition_" + std::to_string(prev_id) + "_" + std::to_string(pose_id);
        if (prev_anim != nullptr && time < delay) {
          push_layer(prev_node, prev_anim, time + pose_time_in, 1.0);
        } else if (trans_anim != nullptr && time < delay + transition_length) {
          const double clip_time = time - delay;
          if (clip_time <= 0.5) {
            const double blend = std::max(0.0, clip_time * 2.0);
            push_layer(prev_node, prev_anim, time + pose_time_in, 1.0);
            push_layer(trans_node, trans_anim, clip_time, blend);
          } else {
            push_layer(trans_node, trans_anim, clip_time, 1.0);
          }
        } else {
          if (current_pose_anim != nullptr) {
            const double pose_time =
                (has_transition ? 0.0 : pose_time_in) +
                std::max(0.0, time - delay - transition_length) * actor_sample.pose_speed;
            push_layer(actor_sample.pose_clip, current_pose_anim, pose_time, 1.0);
            participant_pose.pose_time = pose_time;
          } else {
            // A cut actor naming a pose node absent from its .cub/.dlb would
            // otherwise leave the mixer with no base layer and show bind pose.
            push_ambient_base_layer();
            if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
              std::fprintf(stderr, "cut pose clip missing: %s %s -> ambient fallback\n",
                           body.source_tag.c_str(), actor_sample.pose_clip.c_str());
            }
          }
        }
      } else {
        // Actor::UpdatePose returns immediately when !usesPose (cut actor
        // pose == -1: Actor ctor usesPose = pose != -1, UpdatePose line 3629).
        // The engine therefore leaves the mapped creature's existing
        // ambient blendtree playing instead of posing it; applying no base
        // layer in our layer mixer fell back to bind/A-pose. Carry the
        // ambient idle clip as the base layer for pose == -1 actors.
        auto& participant_pose = cut_pose_states[&body];
        if (participant_pose.initialized && participant_pose.pose_id != -1) {
          participant_pose.pose_time = 0.0;
        }
        participant_pose.pose_id = -1;
        participant_pose.initialized = true;
        push_ambient_base_layer();
        if (std::getenv("DAO_POSE_DEBUG") != nullptr) {
          std::fprintf(stderr, "pose: %s usesPose=0 ambient=%s time=%.3f\n",
                       body.source_tag.c_str(),
                       body.clip != nullptr ? body.clip->name.c_str() : "(none)", time);
        }
      }
      for (const auto& clip : actor_sample.clips) {
        if (clip.weight <= 0.0) {
          continue;
        }
        const auto node_it = cut_cub_nodes.find(lower_text(clip.clip));
        if (node_it == cut_cub_nodes.end() || node_it->second.clip.empty()) {
          continue;
        }
        const dao::world::Animation* clip_anim = resolve_cut_clip_anim(clip.clip);
        if (clip_anim != nullptr) {
          push_layer(clip.clip, clip_anim, clip.clip_time, clip.weight);
        }
      }
      if (const char* layer_tag = std::getenv("DAO_LAYER_DEBUG");
          layer_tag != nullptr && lower_text(body.source_tag) == lower_text(layer_tag)) {
        std::fprintf(stderr, "layers %s t=%.3f pose=%s nlayers=%zu:", body.source_tag.c_str(),
                     time, actor_sample.pose_clip.c_str(), body.cut_layers.size());
        for (const auto& layer : body.cut_layers) {
          std::fprintf(stderr, " [%s %.3f w=%.3f add=%d]", layer.animation->name.c_str(),
                       layer.time, layer.weight, layer.animation->additive ? 1 : 0);
        }
        std::fprintf(stderr, "\n");
      }
    };

    std::optional<dao::world::Animation> animation;
    if (!anim_name.empty()) {
      const auto anim_resolution = manager.resolve(anim_name);
      if (anim_resolution.missing()) {
        std::cerr << "dao-area-view: animation not found: " << anim_name << '\n';
        co_return 1;
      }
      animation = dao::world::parse_ani(
          dao::content::read_entry_payload(manager.root() / anim_resolution.winner->container,
                                           anim_resolution.winner->name),
          anim_name);
      std::cout << "animation " << animation->name << " t=" << anim_time << '/'
                << animation->length << '\n';
    }
    if (std::getenv("DAO_TRACE_VIEWER") != nullptr) {
      std::printf("viewer-trace: before layout\n");
      std::fflush(stdout);
    }
    // The ARE names its environment (``Layout``); it drives both the room
    // geometry and the navigation grid lookup.
    std::string area_env;
    try {
      const auto document = dao::gff3::parse_gff3(
          manager.read_resolution(area_resolution), area_resolution.winner->name);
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
    std::optional<dao::world::NavGrid> navigation;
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

    std::map<std::string, dao::world::Skeleton> skeletons;
    std::vector<std::unique_ptr<ActorBody>> animated_actors;
    MaterialCache actor_materials(manager);

    // Cut weapon models: Equip_ItemList entries in slots 3 (main) and 4
    // (offhand/shield) of the primary weapon set (``SetNumber`` absent/0)
    // resolve through their item tag's ``*_variation.gda`` row to
    // ``w_<slot>_<code><suffix>_0.mmh`` and attach to Prop01/Prop02.
    const auto cut_weapon_table = [](const std::string& item_tag) -> std::string {
      std::vector<std::string> parts;
      std::size_t begin = 0;
      const std::string lowered = lower_text(item_tag);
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
    };
    const auto spawn_cut_weapons = [&](int parent_slot, const std::string& utc_resref) {
      const auto utc_resolution = manager.resolve(utc_resref + ".utc");
      if (utc_resolution.missing() ||
          (utc_resolution.winner->version && *utc_resolution.winner->version == "V2.2")) {
        return;
      }
      dao::gff3::GFF3File utc_document;
      try {
        utc_document = dao::gff3::parse_gff3(manager.read_resolution(utc_resolution),
                                             utc_resolution.winner->name);
      } catch (const std::exception&) {
        return;
      }
      if (!utc_document.root) {
        return;
      }
      const auto* equipment = utc_document.root->find("Equip_ItemList");
      if (equipment == nullptr) {
        return;
      }
      const auto* slots = std::get_if<std::vector<dao::gff3::StructPtr>>(&equipment->value.storage);
      if (slots == nullptr) {
        return;
      }
      for (const auto& slot_struct : *slots) {
        if (!slot_struct) {
          continue;
        }
        const int inventory_slot = static_cast<int>(slot_struct->type_id);
        int weapon_slot = 0;
        if (inventory_slot == 0) {
          weapon_slot = 3;
        } else if (inventory_slot == 1 || inventory_slot == 2) {
          weapon_slot = 4;
        } else {
          continue;
        }
        if (const auto* set_field = slot_struct->find("SetNumber"); set_field != nullptr) {
          if (const auto* set_value = std::get_if<std::int64_t>(&set_field->value.storage);
              set_value != nullptr && *set_value == 1) {
            continue;
          }
        }
        const auto* res_field = slot_struct->find("TemplateResRef");
        if (res_field == nullptr) {
          continue;
        }
        const auto* res_text = std::get_if<std::string>(&res_field->value.storage);
        if (res_text == nullptr || res_text->empty()) {
          continue;
        }
        std::string item_resref = *res_text;
        const auto nul = item_resref.find('\0');
        if (nul != std::string::npos) {
          item_resref.resize(nul);
        }
        const std::string table_name = cut_weapon_table(item_resref);
        if (table_name.empty()) {
          continue;
        }
        const auto item_resolution = manager.resolve_variant(item_resref + ".uti");
        if (!item_resolution.winner) {
          continue;
        }
        dao::gff3::GFF3File item_document;
        try {
          item_document = dao::gff3::parse_gff3(manager.read_resolution(item_resolution),
                                               item_resolution.winner->name);
        } catch (const std::exception&) {
          continue;
        }
        const auto variation_pair = dao::world::item_variation(item_document);
        if (!variation_pair) {
          continue;
        }
        const dao::world::Variation* variation = nullptr;
        try {
          const auto& table = tables.table(table_name);
          const auto found = table.find(variation_pair->second);
          if (found != table.end()) {
            variation = &found->second;
          }
        } catch (const std::exception&) {
          continue;
        }
        if (variation == nullptr || variation->slot.empty()) {
          continue;
        }
        const std::string base = "w_" + lower_text(variation->slot) + "_" +
                                 lower_text(variation->code) + lower_text(variation->suffix);
        std::string weapon_mesh_name;
        for (const int variant : {0, 1, 2}) {
          const std::string candidate = base + "_" + std::to_string(variant) + ".mmh";
          if (!manager.resolve(candidate).missing()) {
            weapon_mesh_name = candidate;
            break;
          }
        }
        if (weapon_mesh_name.empty()) {
          continue;
        }
        const auto hierarchy_resolution = manager.resolve(weapon_mesh_name);
        const auto hierarchy_bytes = manager.read_resolution(hierarchy_resolution);
        try {
          auto hierarchy = dao::world::parse_mmh(hierarchy_bytes, weapon_mesh_name);
          const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
          if (mesh_resolution.missing()) {
            continue;
          }
          const auto mesh_bytes = manager.read_resolution(mesh_resolution);
          auto mesh = dao::world::parse_msh(mesh_bytes, hierarchy.mesh_name);
          auto model = dao::world::build_render_model(mesh, hierarchy);
          apply_submesh_node_transforms(model, hierarchy);
          auto weapon = std::make_unique<ActorBody>();
          weapon->geometry.begin_actor();
          weapon->geometry.append(model, Mat4{}, nullptr, &hierarchy);
          weapon->finalize(manager, actor_materials);
          if (!weapon->active) {
            continue;
          }
          weapon->cut_weapon_model = true;
          weapon->cut_weapon_parent_slot = parent_slot;
          weapon->cut_weapon_slot = weapon_slot;
          weapon->cut_weapon_node = weapon_slot == 3 ? "Prop01" : "Prop02";
          weapon->cut_actor_visible = false;
          std::cout << "cut weapon " << parent_slot << " slot=" << weapon_slot
                    << " item=" << item_resref << " mesh=" << weapon_mesh_name << '\n';
          animated_actors.push_back(std::move(weapon));
        } catch (const std::exception&) {
        }
      }
    };

    Accumulator accumulator;
    std::vector<const AreaObject*> creatures;
    for (const auto& object : area.objects) {
      if (object.kind == "creature" && object.template_resref) {
        creatures.push_back(&object);
      }
    }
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
        if (!res.missing() &&
            !(res.winner->version && *res.winner->version == "V2.2")) {
          try {
            const auto doc = dao::gff3::parse_gff3(manager.read_resolution(res),
                                                   res.winner->name);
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
          std::cout << " [" << i << "] " << active_party[i].first << '='
                    << active_party[i].second;
        }
        std::cout << '\n';
      }
    }
    if (cut_sample.has_value()) {
      cut_role_objects.reserve(cut_sample->actors.size());
      for (std::size_t slot = 0; slot < cut_sample->actors.size(); ++slot) {
        const auto& actor = cut_sample->actors[slot];
        const std::string actor_tag_trim =
            trim_nul(actor.tag);
        const std::string tag_lower = lower_text(actor_tag_trim);
        const auto colon = actor_tag_trim.find(':');
        const std::string suffix =
            colon == std::string::npos ? std::string() : actor_tag_trim.substr(colon + 1);
        const std::string prefix_lower =
            colon == std::string::npos ? tag_lower
                                       : lower_text(actor_tag_trim.substr(0, colon));
        std::string mapping_tag_lower;
        std::string explicit_template;
        std::string creature_resref;
        if (cut_scene_data.has_value() && slot < cut_scene_data->actors.size()) {
          const auto& scene_actor = cut_scene_data->actors[slot];
          mapping_tag_lower = lower_text(trim_nul(scene_actor.mapping_tag));
          explicit_template = trim_nul(scene_actor.template_name);
          creature_resref = trim_nul(scene_actor.creature);
          while (!creature_resref.empty() &&
                 (creature_resref.back() == '\0' || creature_resref.back() == ' ')) {
            creature_resref.pop_back();
          }
          if (creature_resref.size() > 4 &&
              lower_text(creature_resref.substr(creature_resref.size() - 4)) == ".utc") {
            creature_resref.resize(creature_resref.size() - 4);
          }
          if (creature_resref == "tools_null") {
            creature_resref.clear();
          }
          if (explicit_template == "tools_null") {
            explicit_template.clear();
          }
          while (!explicit_template.empty() &&
                 (explicit_template.back() == '\0' || explicit_template.back() == ' ')) {
            explicit_template.pop_back();
          }
          if (explicit_template.size() > 4 &&
              explicit_template.substr(explicit_template.size() - 4) == ".utc") {
            explicit_template.resize(explicit_template.size() - 4);
          }
          if (explicit_template == "tools_null") {
            explicit_template.clear();
          }
        }
        std::string template_resref;
        bool from_role = false;
        for (const auto& [role, utc] : effective_roles) {
          const std::string key = lower_text(role);
          if (key == tag_lower || key == prefix_lower) {
            template_resref = utc;
            from_role = true;
            break;
          }
        }
        const std::string role_lower = lower_text(template_resref);
        const bool role_is_placeholder =
            role_lower.rfind("player_placeholder", 0) == 0;
        const bool conditional_hench =
            mapping_tag_lower.rfind("hench:", 0) == 0 ||
            mapping_tag_lower.rfind("henchman ", 0) == 0 ||
            tag_lower.rfind("hench:", 0) == 0 || tag_lower.rfind("henchman ", 0) == 0;
        // OWNER resolves to the conversation owner, or nearest plain tag to
        // it. Without a conversation/--owner, bind OWNER to the nearest
        // active area creature at the actor's sampled world position.
        const bool owner_mapping = mapping_tag_lower == "owner" || tag_lower == "owner";
        const AreaObject* area_binding = nullptr;
        double binding_distance = 0.0;
        bool owner_explicit = false;
        bool from_party = false;
        std::string hench_resname;
        if (conditional_hench && template_resref.empty()) {
          // Party slots resolve like Conversation::ResolveObjectTag:
          // HENCH:<resname> scans activePartyIds from slot 1 by creature tag;
          // HENCHMAN <n> uses activePartyIds[n].  A placed area creature with
          // that tag is bound directly when the active party has no template.
          const auto starts_with = [](const std::string& text, const char* prefix) {
            return text.rfind(prefix, 0) == 0;
          };
          int henchman_slot = -1;
          if (starts_with(mapping_tag_lower, "hench:")) {
            hench_resname = mapping_tag_lower.substr(6);
          } else if (starts_with(tag_lower, "hench:")) {
            hench_resname = tag_lower.substr(6);
          } else if (starts_with(mapping_tag_lower, "henchman ")) {
            try {
              henchman_slot = std::stoi(mapping_tag_lower.substr(9));
            } catch (const std::exception&) {
              henchman_slot = -1;
            }
          } else if (starts_with(tag_lower, "henchman ")) {
            try {
              henchman_slot = std::stoi(tag_lower.substr(9));
            } catch (const std::exception&) {
              henchman_slot = -1;
            }
          }
          if (!hench_resname.empty()) {
            for (std::size_t member = 1; member < active_party.size(); ++member) {
              if (active_party[member].first == hench_resname ||
                  lower_text(active_party[member].second) == hench_resname) {
                template_resref = active_party[member].second;
                from_party = true;
                break;
              }
            }
          } else if (henchman_slot > 0 &&
                     static_cast<std::size_t>(henchman_slot) < active_party.size()) {
            template_resref = active_party[static_cast<std::size_t>(henchman_slot)].second;
            from_party = true;
          }
          if (template_resref.empty() && !hench_resname.empty()) {
            for (const auto& candidate : area.objects) {
              if (candidate.kind != "creature" || !candidate.template_resref ||
                  lower_text(candidate.tag.value_or("")) != hench_resname) {
                continue;
              }
              area_binding = &candidate;
              break;
            }
          }
          if (from_party) {
            std::cout << "cut party " << actor_tag_trim << " -> template="
                      << template_resref << '\n';
          }
          if (template_resref.empty() && area_binding == nullptr) {
            // No active party member and no placed creature for this slot.
            cut_hidden_slots.insert(slot);
          std::cout << "cut hide " << actor_tag_trim
                    << " (party companion; no active party supplied)\n";
          continue;
          }
        }
        if (owner_mapping) {
          if (!requested_owner.empty()) {
            owner_explicit = true;
            const std::string owner_lower = lower_text(requested_owner);
            for (const auto& candidate : area.objects) {
              if (candidate.kind != "creature" || !candidate.template_resref) {
                continue;
              }
              if (lower_text(candidate.tag.value_or("")) != owner_lower) {
                continue;
              }
              area_binding = &candidate;
              const double dx = actor.position[0] - candidate.position[0];
              const double dy = actor.position[1] - candidate.position[1];
              const double dz = actor.position[2] - candidate.position[2];
              binding_distance = std::sqrt(dx * dx + dy * dy + dz * dz);
              break;
            }
            if (area_binding == nullptr && template_resref.empty()) {
              const auto owner_res = manager.resolve(requested_owner + ".utc");
              if (!owner_res.missing() &&
                  !(owner_res.winner->version && *owner_res.winner->version == "V2.2")) {
                template_resref = requested_owner;
              } else {
                std::cerr << "dao-area-view: --owner " << requested_owner
                          << " matches no area creature tag or readable .utc; OWNER hidden\n";
                cut_hidden_slots.insert(slot);
                continue;
              }
            }
          } else {
            double best = 1.0e30;
            for (const auto& candidate : area.objects) {
              if (candidate.kind != "creature" || !candidate.template_resref) {
                continue;
              }
              if (candidate.active.has_value() && !*candidate.active) {
                continue;
              }
              const double dx = actor.position[0] - candidate.position[0];
              const double dy = actor.position[1] - candidate.position[1];
              const double dz = actor.position[2] - candidate.position[2];
              const double square = dx * dx + dy * dy + dz * dz;
              if (square < best) {
                best = square;
                area_binding = &candidate;
                binding_distance = std::sqrt(square);
              }
            }
            if (area_binding != nullptr && binding_distance > 8.0) {
              area_binding = nullptr;
            }
          }
        } else if (!mapping_tag_lower.empty() && mapping_tag_lower != "player" &&
                   mapping_tag_lower.rfind("hench", 0) != 0) {
          double best = 1.0e30;
          for (const auto& candidate : area.objects) {
            if (candidate.kind != "creature" || !candidate.template_resref) {
              continue;
            }
            if (candidate.active.has_value() && !*candidate.active) {
              continue;
            }
            if (lower_text(candidate.tag.value_or("")) != mapping_tag_lower) {
              continue;
            }
            const double dx = actor.position[0] - candidate.position[0];
            const double dy = actor.position[1] - candidate.position[1];
            const double dz = actor.position[2] - candidate.position[2];
            const double square = dx * dx + dy * dy + dz * dz;
            if (square < best) {
              best = square;
              area_binding = &candidate;
              binding_distance = std::sqrt(square);
            }
          }
        }
        if (area_binding != nullptr &&
            (role_lower.empty() || role_is_placeholder)) {
          const std::string object_tag = lower_text(area_binding->tag.value_or(""));
          if (!object_tag.empty()) {
            cut_object_alias[object_tag] = slot;
            std::cout << "cut map " << actor_tag_trim << " -> " << *area_binding->tag
                      << " (" << (owner_mapping
                                      ? (owner_explicit ? "explicit owner"
                                                        : "nearest owner")
                                      : "mapping tag")
                      << " " << binding_distance << " m)\n";
            continue;
          }
        }
        if (template_resref.empty()) {
          // The cut actor itself may name a creature template directly, or
          // carry a ``<role>:<template>`` tag (HENCH:gen00fl_dog, ...).
          bool model_spawned = false;
          if (!explicit_template.empty() && !manager.resolve(explicit_template + ".utc").missing()) {
            template_resref = explicit_template;
          } else if (!conditional_hench && !explicit_template.empty()) {
            // Actor::Bind modelResRef path: a non-empty CutsceneActorModelResRef
            // creates a standalone model node (VFX, props, doors) rather than a
            // creature. Render its bind/animated model as a cut actor body.
            const auto hierarchy_resolution = manager.resolve(explicit_template + ".mmh");
            if (!hierarchy_resolution.missing()) {
              try {
                const auto hierarchy_bytes = manager.read_resolution(hierarchy_resolution);
                auto hierarchy = dao::world::parse_mmh(hierarchy_bytes,
                                                       explicit_template + ".mmh");
                const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
                if (!mesh_resolution.missing()) {
                  const auto mesh_bytes = manager.read_resolution(mesh_resolution);
                  auto mesh = dao::world::parse_msh(mesh_bytes, hierarchy.mesh_name);
                  auto model = dao::world::build_render_model(mesh, hierarchy);
                  apply_submesh_node_transforms(model, hierarchy);
                  bool rigid_animated = false;
                  if (hierarchy.bone_count == 0 && cut_scene_data.has_value() &&
                      slot < cut_scene_data->actors.size()) {
                    const auto& cut_actor_scene = cut_scene_data->actors[slot];
                    for (const auto& cut_track : cut_actor_scene.tracks) {
                      if (cut_track.type_id != 4 || cut_track.clip.empty() ||
                          rigid_animated) {
                        continue;
                      }
                      const auto* anim = resolve_cut_clip_anim(cut_track.clip);
                      if (anim == nullptr) {
                        continue;
                      }
                      for (const auto& channel : anim->channels) {
                        if (!channel.rotation) {
                          continue;
                        }
                        const std::string node =
                            lower_text(dao::world::channel_node_name(channel.name));
                        for (const auto& submesh : hierarchy.submeshes) {
                          if (lower_text(submesh.name) == node) {
                            rigid_animated = true;
                            break;
                          }
                        }
                        if (rigid_animated) {
                          break;
                        }
                      }
                    }
                  }
                  if (rigid_animated) {
                    DoorBody cutdoor;
                    cutdoor.tag = actor_tag_trim;
                    cutdoor.mesh_name = explicit_template;
                    cutdoor.cut_animated = true;
                    cutdoor.cut_actor_slot = static_cast<int>(slot);
                    bool has_area_placeable = false;
                    for (const auto& area_object : area.objects) {
                      if (area_object.kind == "placeable" &&
                          lower_text(area_object.tag.value_or("")) ==
                              lower_text(actor_tag_trim)) {
                        has_area_placeable = true;
                        break;
                      }
                    }
                    if (has_area_placeable) {
                      cut_bound_placeables.insert(lower_text(actor_tag_trim));
                    }
                    for (const auto& submesh : model.submeshes) {
                      DoorBody::Leaf leaf;
                      leaf.mesh.vertices.reserve(submesh.vertices.size());
                      for (const auto& vertex : submesh.vertices) {
                        dao::render::Vertex converted;
                        converted.px = vertex.px;
                        converted.py = vertex.py;
                        converted.pz = vertex.pz;
                        converted.nx = vertex.nx;
                        converted.ny = vertex.ny;
                        converted.nz = vertex.nz;
                        converted.u = vertex.u;
                        converted.v = vertex.v;
                        leaf.mesh.vertices.push_back(converted);
                      }
                      leaf.mesh.indices = submesh.indices;
                      static_cast<void>(load_diffuse(manager, submesh.material, leaf.texture,
                                                     leaf.alpha_test, leaf.tint_class,
                                                     leaf.tint_mask));
                      const std::string lowered_name = lower_text(submesh.name);
                      float hinge_x = 0.0F;
                      for (const auto& node : hierarchy.submeshes) {
                        if (lower_text(node.name) == lowered_name) {
                          hinge_x = node.translation[0];
                          break;
                        }
                      }
                      leaf.hinge_x = hinge_x;
                      leaf.channel = lowered_name;
                      cutdoor.leaves.push_back(std::move(leaf));
                    }
                    if (!cutdoor.leaves.empty()) {
                      std::cout << "cut animated model " << actor_tag_trim
                                << " template=" << explicit_template << " leaves="
                                << cutdoor.leaves.size() << " area_placeable="
                                << (has_area_placeable ? 1 : 0) << '\n';
                      cut_rigid_models.push_back(std::move(cutdoor));
                      model_spawned = true;
                    }
                  }
                  if (!model_spawned) {
                  auto body = std::make_unique<ActorBody>();
                  const auto skin = dao::world::read_skin_data(mesh);
                  body->geometry.begin_actor();
                  body->geometry.append(model, Mat4{}, &skin, &hierarchy);
                  try {
                    auto skeleton = dao::world::parse_skeleton(hierarchy_bytes, hierarchy.mesh_name);
                    if (!skeleton.nodes.empty()) {
                      const auto [it, inserted] = skeletons.emplace(lower_text(explicit_template),
                                                                    std::move(skeleton));
                      body->skeleton = &it->second;
                    }
                  } catch (const std::exception&) {
                  }
                  body->cut_actor_index = static_cast<int>(slot);
                  body->cut_actor_tag = actor_tag_trim;
                  body->cut_static_model = true;
                  body->finalize(manager, actor_materials);
                  if (body->active) {
                    animated_actors.push_back(std::move(body));
                    std::cout << "cut model " << actor_tag_trim << " template="
                              << explicit_template << '\n';
                    model_spawned = true;
                  }
                  }
                }
              } catch (const std::exception&) {
              }
            }
          }
          if (!model_spawned && template_resref.empty() && !creature_resref.empty() &&
              !conditional_hench && !manager.resolve(creature_resref + ".utc").missing()) {
            // Actor::Bind: when no mapped/role template is bound, a non-empty
            // CutsceneActorCreatureResRef is assembled from its .utc via
            // CAppearance::LoadFromCreatureTemplate.
            template_resref = creature_resref;
          } else if (!model_spawned && template_resref.empty() && !conditional_hench &&
                     !suffix.empty() && !manager.resolve(suffix + ".utc").missing()) {
            template_resref = suffix;
          } else if (!model_spawned && template_resref.empty() && !conditional_hench &&
                     !manager.resolve(actor_tag_trim + ".utc").missing()) {
            template_resref = actor_tag_trim;
          }
          if (model_spawned) {
            continue;
          }
        }
        if (template_resref.empty()) {
          continue;
        }
        if (template_resref.size() > 4 &&
            template_resref.substr(template_resref.size() - 4) == ".utc") {
          template_resref.resize(template_resref.size() - 4);
        }
        // Skip when the area already places a creature with this tag/suffix.
        bool already_placed = false;
        for (const auto& object : area.objects) {
          if (object.kind != "creature") {
            continue;
          }
          const std::string object_tag = lower_text(object.tag.value_or(""));
          if (object_tag == tag_lower ||
              (colon != std::string::npos && object_tag == lower_text(actor.tag.substr(colon + 1)))) {
            already_placed = true;
            break;
          }
        }
        if (already_placed) {
          continue;
        }
        AreaObject synthetic;
        synthetic.kind = "creature";
        synthetic.template_resref = template_resref;
        synthetic.tag = actor.tag;
        synthetic.position = actor.position;
        synthetic.orientation = actor.orientation;
        cut_role_objects.push_back(std::move(synthetic));
        synthetic_cut_objects.insert(&cut_role_objects.back());
        creatures.push_back(&cut_role_objects.back());
        std::cout << (from_role ? "cut role " : "cut auto ") << actor.tag
                  << " template=" << template_resref << '\n';
      }
    }
    if (!cut_requested) {
      for (const auto& role : cut_roles) {
        std::string role_tag = role.first;
        std::string utc = role.second;
        while (!role_tag.empty() && (role_tag.back() == ' ' || role_tag.back() == '\0')) {
          role_tag.pop_back();
        }
        while (!utc.empty() && (utc.back() == ' ' || utc.back() == '\0')) {
          utc.pop_back();
        }
        if (role_tag.empty() || utc.empty() || lower_text(role_tag) == "player") {
          continue;
        }
        if (utc.size() > 4 && lower_text(utc.substr(utc.size() - 4)) == ".utc") {
          utc.resize(utc.size() - 4);
        }
        bool already_placed = false;
        for (const auto& object : area.objects) {
          if (object.kind == "creature" &&
              lower_text(object.tag.value_or("")) == lower_text(role_tag)) {
            already_placed = true;
            break;
          }
        }
        if (already_placed) {
          continue;
        }
        AreaObject synthetic;
        synthetic.kind = "creature";
        synthetic.template_resref = utc;
        synthetic.tag = role_tag;
        synthetic.position = {0.0, 0.0, 0.0};
        synthetic.orientation = {0.0, 0.0, 0.0, 1.0};
        cut_role_objects.push_back(std::move(synthetic));
        synthetic_cut_objects.insert(&cut_role_objects.back());
        preloaded_role_tags.insert(lower_text(role_tag));
        creatures.push_back(&cut_role_objects.back());
        std::cout << "cut role preload " << role_tag << " template=" << utc << '\n';
      }
    }
    std::string hair_tint;
    std::string skin_tint;
    std::string eye_tint;
    std::size_t morphs = 0;
    std::size_t placed = 0;
    std::size_t bound = 0;
    int unreadable_models = 0;
    std::size_t parts = 0;
    if (dialog_player_spawned) {
      creatures.insert(creatures.begin(), &dialog_player_object);
    }
    for (const auto* object : creatures) {
      if (static_cast<int>(placed) >= limit) {
        break;
      }
      if (!tag_filter.empty() &&
          object->tag.value_or("").find(tag_filter) == std::string::npos) {
        continue;
      }
      const dao::world::ActorSample* cut_actor =
          cut_requested ? find_cut_actor(object->tag.value_or("")) : nullptr;
      const bool ambient_cut_creature =
          cut_requested && cut_actor == nullptr &&
          synthetic_cut_objects.count(object) == 0 &&
          cut_object_alias.count(lower_text(object->tag.value_or(""))) == 0 &&
          cut_actor_by_tag.count(lower_text(object->tag.value_or(""))) == 0 &&
          cut_actor_by_suffix.count(lower_text(object->tag.value_or(""))) == 0;
      if (cut_requested && cut_actor == nullptr && !ambient_cut_creature) {
        continue;
      }
      const std::array<double, 3> object_position =
          cut_actor != nullptr ? cut_actor->position : object->position;
      const std::array<double, 4> object_orientation =
          cut_actor != nullptr ? cut_actor->orientation : object->orientation;
      const auto template_resolution = manager.resolve(*object->template_resref + ".utc");
      ++placed;
      if (template_resolution.missing()) {
        continue;
      }
      dao::gff3::GFF3File document;
      try {
        document = dao::gff3::parse_gff3(manager.read_resolution(template_resolution),
                                         template_resolution.winner->name);
      } catch (const std::exception&) {
        continue;
      }
      if (!document.root) {
        continue;
      }
      // Creature ambient state: AMBIENT_ANIM_PATTERN selects a pattern row in
      // ambient_anim_patterns.gda; 0 lets the engine pick a standing pattern.
      int ambient_pattern_id = 0;
      if (const auto* var_table = document.root->find("VarTable"); var_table != nullptr) {
        if (const auto* entries =
                std::get_if<std::vector<dao::gff3::StructPtr>>(&var_table->value.storage);
            entries != nullptr) {
          for (const auto& entry : *entries) {
            if (!entry) {
              continue;
            }
            const auto* name_field = entry->find("Name");
            if (name_field == nullptr) {
              continue;
            }
            const auto* name = std::get_if<std::string>(&name_field->value.storage);
            if (name == nullptr) {
              continue;
            }
            std::string variable = *name;
            const auto nul = variable.find('\0');
            if (nul != std::string::npos) {
              variable.resize(nul);
            }
            if (variable != "AMBIENT_ANIM_PATTERN") {
              continue;
            }
            if (const auto* value_field = entry->find("Value"); value_field != nullptr) {
              if (const auto* number =
                      std::get_if<std::int64_t>(&value_field->value.storage)) {
                ambient_pattern_id = static_cast<int>(*number);
              } else if (const auto* real =
                             std::get_if<double>(&value_field->value.storage)) {
                ambient_pattern_id = static_cast<int>(*real);
              } else if (const auto* text =
                             std::get_if<std::string>(&value_field->value.storage)) {
                try {
                  ambient_pattern_id = std::stoi(*text);
                } catch (const std::exception&) {
                  ambient_pattern_id = 0;
                }
              }
            }
            break;
          }
        }
      }
      // A placed creature's own VarTable overrides the template's ambient
      // settings; bhn100ar_castle_cousland places each NPC with
      // AMBIENT_ANIM_PATTERN (Duncan 19 arms_crossed, father 34 hands behind
      // back, Howe 11 arms_crossed, guards 24/28/29, ...) while the shared
      // .utc templates leave the pattern at 0.
      for (const auto& variable : object->variables) {
        std::string variable_name = variable.name;
        const auto variable_nul = variable_name.find('\0');
        if (variable_nul != std::string::npos) {
          variable_name.resize(variable_nul);
        }
        if (variable_name != "AMBIENT_ANIM_PATTERN") {
          continue;
        }
        if (const auto* number = std::get_if<std::int64_t>(&variable.value.storage)) {
          ambient_pattern_id = static_cast<int>(*number);
        } else if (const auto* real = std::get_if<double>(&variable.value.storage)) {
          ambient_pattern_id = static_cast<int>(*real);
        } else if (const auto* text = std::get_if<std::string>(&variable.value.storage)) {
          try {
            ambient_pattern_id = std::stoi(*text);
          } catch (const std::exception&) {
            ambient_pattern_id = 0;
          }
        }
        break;
      }
      const auto type_id = appearance_type(*document.root);
      const auto* appearance = type_id ? appearances.lookup(*type_id) : nullptr;
      if (appearance == nullptr) {
        continue;
      }
      if (cut_actor != nullptr && !cut_actor_heights.empty()) {
        const auto slot = cut_actor - cut_sample->actors.data();
        if (slot >= 0 && static_cast<std::size_t>(slot) < cut_actor_heights.size()) {
          const bool female = dao::world::gender_code(*document.root) == "hf";
          const double row_height =
              female ? appearance->height_female : appearance->height_male;
          if (row_height > 0.0) {
            cut_actor_heights[static_cast<std::size_t>(slot)] = row_height;
          }
        }
      }
      HeadMorph morph;
      if (const auto* appearance_data = document.root->find("Appearance Data");
          appearance_data != nullptr) {
        if (const auto* structure =
                std::get_if<dao::gff3::StructPtr>(&appearance_data->value.storage);
            structure != nullptr && *structure) {
          if (const auto* head_morph = (*structure)->find("HeadMorph"); head_morph != nullptr) {
            morph = read_head_morph(manager,
                                    trim_nul(std::get<std::string>(head_morph->value.storage)));
          }
        }
      }
      if (morph.meshes.empty() && appearance->model.empty()) {
        morph = default_head_morph(manager, *appearance,
                                   dao::world::gender_code(*document.root));
      }
      if (!morph.meshes.empty()) {
        ++morphs;
      }
      if (hair_tint.empty()) {
        hair_tint = morph.hair_tint;
        skin_tint = morph.skin_tint;
        eye_tint = morph.eye_tint;
      }
      std::vector<std::string> meshes = appearance->mesh_names();
      bool wears_helmet = false;
      if (appearance->model.empty()) {
        const auto body = dao::world::assemble_body(document, *appearance,
                                                    dao::world::gender_code(*document.root),
                                                    manager, tables);
        meshes.clear();
        for (const auto& part : body) {
          // A ``.mor`` replaces the generic face/eye/lash placeholders.
          if (!morph.meshes.empty() && part.item.rfind("head:", 0) == 0) {
            continue;
          }
          meshes.insert(meshes.end(), part.meshes.begin(), part.meshes.end());
        }
        for (const auto& part : body) {
          if ((part.variation.slot == "hlm" || part.variation.slot == "hlh") &&
              !part.meshes.empty()) {
            wears_helmet = true;
            break;
          }
        }
        ++parts;
      }
      // The ``.mor`` owns the head whether the body came from modular parts or from a
      // single pre-modelled body. ``bhn100cr_duncan`` names ``nm_bdy_duna`` as its body
      // and ``hm_gen_duncan.mor`` as its head; keeping this inside the parts branch left
      // him headless, which is how he was reported.
      if (!morph.meshes.empty()) {
        std::vector<std::string> morph_entries;
        for (const auto& mesh : morph.meshes) {
          // Hair would poke through a helmet/hood that covers the head.
          if (wears_helmet && mesh.find("_har_") != std::string::npos) {
            continue;
          }
          morph_entries.push_back(mesh + ".mmh");
        }
        // Drop any generic face/eye/lash mesh and anything the morph already names,
        // then de-duplicate.
        const auto is_generic_head = [](const std::string& entry) {
          return entry.find("_uhm_") != std::string::npos ||
                 entry.find("_uem_") != std::string::npos ||
                 entry.find("_ulm_") != std::string::npos;
        };
        meshes.erase(std::remove_if(meshes.begin(), meshes.end(), is_generic_head),
                     meshes.end());
        for (const auto& entry : morph_entries) {
          if (std::find(meshes.begin(), meshes.end(), entry) == meshes.end()) {
            meshes.push_back(entry);
          }
        }
      }
      // Pre-baked creature bodies name their head in ``apr_base`` Head
      // (``HED_DHLa`` -> ``cn_hed_dhla_0.mmh``) instead of a ``.mor``.
      if (morph.meshes.empty()) {
        std::string head_ref = trim_nul(appearance->head);
        if (head_ref.size() > 4 && lower_text(head_ref.substr(0, 4)) == "hed_" &&
            lower_text(head_ref.substr(4, 3)) != "dcp") {
          const std::string head_entry =
              "cn_hed_" + lower_text(head_ref.substr(4)) + "_0.mmh";
          if (!manager.resolve(head_entry).missing() &&
              std::find(meshes.begin(), meshes.end(), head_entry) == meshes.end()) {
            meshes.push_back(head_entry);
          }
        }
      }
      const auto placement =
          dao::render::placement_matrix(object_position, object_orientation);
      const auto world = Mat4::multiply(y_up_to_z_up(), placement);
      accumulator.begin_actor();
      bool any = false;
      // In the interactive shell the placed NPCs are live bodies so their
      // skeletons idle instead of being frozen into one static batch.  A
      // cutscene actor is always a live body: its clips are posed at cut time.
      // Ambient area NPCs visible during cut playback (e.g. the praying
      // Chantry crowd) are also live bodies with a deterministic idle clip.
      const bool live_actor =
          (interactive && anim_name.empty()) || cut_actor != nullptr ||
          (ambient_cut_creature && anim_name.empty());
      std::unique_ptr<ActorBody> live_body;
      if (live_actor) {
        live_body = std::make_unique<ActorBody>();
        live_body->world = world;
        live_body->home_world = world;
        live_body->source_tag = object->tag.value_or("");
        live_body->look_at = look_at_resources ? &*look_at_resources : nullptr;
        live_body->hair_tint = morph.hair_tint;
        live_body->skin_tint = morph.skin_tint;
        live_body->eye_tint = morph.eye_tint;
        live_body->face_diffuse_override = morph.face_diffuse;
        live_body->face_age_diffuse_override = morph.face_age_diffuse;
        live_body->face_normal_override = morph.face_normal;
        live_body->face_age_normal_override = morph.face_age_normal;
        live_body->face_age_weight = morph.face_age_weight;
        live_body->face_tint_mask_colours = morph.tint_mask_colours;
        live_body->has_face_tint_mask_colours = morph.has_tint_mask_colours;
        live_body->face_brow_stubble_override = morph.face_brow_stubble;
        live_body->facial_hair_weights = morph.facial_hair_weights;
        live_body->facial_hair_colour = morph.facial_hair_colour;
        live_body->has_facial_hair = morph.has_facial_hair;
        live_body->geometry.begin_actor();
      }
      if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
        std::cerr << "actor " << object->tag.value_or("-") << " meshes:";
        for (const auto& entry : meshes) {
          std::cerr << ' ' << entry;
        }
        std::cerr << '\n';
      }
      // ``mesh_names`` lists every variant (``_0``, ``_2``, ``_3``): they are the
      // same geometry at different detail levels, and drawing all of them at
      // once doubles surfaces (clipping, "two hands"). Keep the first per base.
      {
        std::vector<std::string> unique;
        std::set<std::string> seen;
        for (const auto& entry : meshes) {
          std::string base = entry;
          const auto dot = base.rfind(".mmh");
          if (dot != std::string::npos) {
            base.resize(dot);
          }
          const auto underscore = base.rfind('_');
          if (underscore != std::string::npos) {
            const auto suffix = base.substr(underscore + 1);
            if (!suffix.empty() &&
                std::all_of(suffix.begin(), suffix.end(),
                            [](unsigned char c) { return std::isdigit(c) != 0; })) {
              base.resize(underscore);
            }
          }
          if (!seen.insert(base).second) {
            continue;
          }
          unique.push_back(entry);
        }
        meshes = std::move(unique);
      }
      // A floor-length robe already covers the boots; drawing them makes the
      // boot poke through the hem. Decide from the actual meshes: if some
      // ``rob``/``cth`` mesh reaches as low as a ``boo`` mesh, drop the boots.
      double lowest_cover = 1e9;
      double lowest_boot = 1e9;
      for (const auto& candidate : meshes) {
        const bool is_boot = candidate.find("_boo_") != std::string::npos;
        const bool is_cover = candidate.find("_rob_") != std::string::npos ||
                              candidate.find("_cth_") != std::string::npos;
        if (!is_boot && !is_cover) {
          continue;
        }
        const auto resolution = manager.resolve(candidate);
        if (resolution.missing()) {
          continue;
        }
        const auto bytes = manager.read_resolution(resolution);
        dao::world::ModelHierarchy hierarchy;
        try {
          hierarchy = dao::world::parse_mmh(bytes, candidate);
        } catch (const std::exception&) {
          // Addin containers carry protected payloads (the ``dao_prc_cp_2`` ones start
          // with a hash, not a GFF signature). One unreadable model must not abort the
          // whole area: skip it and count it.
          ++unreadable_models;
          continue;
        }
        const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
        if (mesh_resolution.missing()) {
          continue;
        }
        const auto mesh_bytes = manager.read_resolution(mesh_resolution);
        dao::world::Mesh mesh;
        try {
          mesh = dao::world::parse_msh(mesh_bytes, hierarchy.mesh_name);
        } catch (const std::exception&) {
          ++unreadable_models;
          continue;
        }
        // Cheap bound: both meshes live in the same rig space, so the stored
        // chunk bounds are directly comparable.
        double low = 1e9;
        for (const auto& chunk : mesh.chunks) {
          if (chunk.bounds.has_value()) {
            const double candidate_low = chunk.bounds->minimum[1];
            low = std::min(low, candidate_low);
          }
        }
        if (is_boot) {
          lowest_boot = std::min(lowest_boot, low);
        } else {
          lowest_cover = std::min(lowest_cover, low);
        }
      }
      if (lowest_cover <= lowest_boot + 0.05) {
        meshes.erase(std::remove_if(meshes.begin(), meshes.end(),
                                    [](const std::string& entry) {
                                      return entry.find("_boo_") != std::string::npos;
                                    }),
                     meshes.end());
      }
      for (const auto& mesh_name : meshes) {
        const auto hierarchy_resolution = manager.resolve(mesh_name);
        if (std::getenv("DAO_AREA_DEBUG") != nullptr && bound < 3) {
          std::cerr << "  mesh " << mesh_name << " -> "
                    << (hierarchy_resolution.winner ? hierarchy_resolution.winner->name
                                                    : std::string("MISSING"))
                    << '\n';
        }
        if (hierarchy_resolution.missing()) {
          continue;
        }
        const auto hierarchy_bytes = manager.read_resolution(hierarchy_resolution);
        dao::world::ModelHierarchy hierarchy;
        try {
          hierarchy = dao::world::parse_mmh(hierarchy_bytes, mesh_name);
        } catch (const std::exception&) {
          ++unreadable_models;
          continue;
        }
        const std::string mesh_entry = hierarchy.mesh_name.find('.') == std::string::npos
                                           ? hierarchy.mesh_name + ".msh"
                                           : hierarchy.mesh_name;
        const auto mesh_resolution = manager.resolve(mesh_entry);
        if (std::getenv("DAO_AREA_DEBUG") != nullptr && bound < 3) {
          std::cerr << "    msh " << mesh_entry << " -> "
                    << (mesh_resolution.winner ? mesh_resolution.winner->name
                                               : std::string("MISSING"))
                    << '\n';
        }
        if (mesh_resolution.missing()) {
          continue;
        }
        const auto mesh_bytes = manager.read_resolution(mesh_resolution);
        dao::world::Mesh mesh;
        try {
          mesh = dao::world::parse_msh(mesh_bytes, hierarchy.mesh_name);
        } catch (const std::exception&) {
          ++unreadable_models;
          continue;
        }
        auto model = dao::world::build_render_model(mesh, hierarchy);
        if (live_body != nullptr && !hierarchy.facial_blueprint.empty() &&
            live_body->facial_blueprint_name.empty()) {
          live_body->facial_blueprint_name = hierarchy.facial_blueprint;
        }

        const dao::world::Animation* active = animation ? &*animation : nullptr;
        double active_time = anim_time;
        std::string active_clip = anim_name;
        if (idle && !animation && object->tag) {
          const auto [clip, phase] = ambient_for(*object->tag, ambient_pattern_id);
          auto cached = idle_cache.find(clip);
          if (cached == idle_cache.end()) {
            const auto resolution = manager.resolve(clip);
            if (resolution.missing()) {
              active = nullptr;
            } else {
              cached = idle_cache
                           .emplace(clip, dao::world::parse_ani(
                                              dao::content::read_entry_payload(
                                                  manager.root() / resolution.winner->container,
                                                  resolution.winner->name),
                                              clip))
                           .first;
              active = &cached->second;
            }
          } else {
            active = &cached->second;
          }
          active_time = phase;
          active_clip = clip;
        }
        if (live_body == nullptr && active != nullptr) {
          auto it = skeletons.find(mesh_name);
          if (it == skeletons.end()) {
            it = skeletons.emplace(mesh_name,
                                   dao::world::parse_skeleton(hierarchy_bytes, mesh_name))
                     .first;
          }
          const auto& skeleton = it->second;
          if (skeleton.bone_count > 0) {
            const auto worlds = dao::world::node_world_poses(
                skeleton, dao::world::sample_poses(*active, skeleton, active_time));
            const auto skin = dao::world::read_skin_data(mesh);
            const auto positions = dao::world::deform(model, skin, hierarchy, skeleton, worlds);
            const auto normals =
                dao::world::deform_normals(model, skin, hierarchy, skeleton, worlds);
            for (std::size_t submesh_index = 0; submesh_index < model.submeshes.size();
                 ++submesh_index) {
              if (submesh_index >= positions.size()) {
                break;
              }
              auto& vertices = model.submeshes[submesh_index].vertices;
              const auto& xyz = positions[submesh_index];
              for (std::size_t vertex = 0; vertex < vertices.size() && vertex * 3 + 2 < xyz.size();
                   ++vertex) {
                vertices[vertex].px = xyz[vertex * 3];
                vertices[vertex].py = xyz[vertex * 3 + 1];
                vertices[vertex].pz = xyz[vertex * 3 + 2];
                if (submesh_index < normals.size() &&
                    vertex * 3 + 2 < normals[submesh_index].size()) {
                  vertices[vertex].nx = normals[submesh_index][vertex * 3];
                  vertices[vertex].ny = normals[submesh_index][vertex * 3 + 1];
                  vertices[vertex].nz = normals[submesh_index][vertex * 3 + 2];
                }
              }
            }
          }
        }

        // Carry skin weights and the mapped bone ids per vertex so the same
        // geometry can be posed on the GPU later (bind pose draws unchanged).
        const auto skin = dao::world::read_skin_data(mesh);
        if (std::getenv("DAO_AREA_DEBUG") != nullptr && bound < 1) {
          float lo[3] = {1e9F, 1e9F, 1e9F};
          float hi[3] = {-1e9F, -1e9F, -1e9F};
          for (const auto& submesh : model.submeshes) {
            for (const auto& vertex : submesh.vertices) {
              const float px = world.m[0] * vertex.px + world.m[4] * vertex.py +
                               world.m[8] * vertex.pz + world.m[12];
              const float py = world.m[1] * vertex.px + world.m[5] * vertex.py +
                               world.m[9] * vertex.pz + world.m[13];
              const float pz = world.m[2] * vertex.px + world.m[6] * vertex.py +
                               world.m[10] * vertex.pz + world.m[14];
              lo[0] = std::min(lo[0], px); hi[0] = std::max(hi[0], px);
              lo[1] = std::min(lo[1], py); hi[1] = std::max(hi[1], py);
              lo[2] = std::min(lo[2], pz); hi[2] = std::max(hi[2], pz);
            }
          }
          std::cerr << "  aabb " << mesh_name << " x[" << lo[0] << ',' << hi[0] << "] y["
                    << lo[1] << ',' << hi[1] << "] z[" << lo[2] << ',' << hi[2] << "]\n";
        }
        Mat4 part_world = world;
        if (const char* lift_env = std::getenv("DAO_HEAD_LIFT")) {
          // Experiment hook: raise the head parts by N metres to see how much of the
          // "no neck" is placement and how much is the garment's collar. Not a fix.
          const bool head_part =
              mesh_name.find("_hed_") != std::string::npos ||
              mesh_name.find("_uhm_") != std::string::npos ||
              mesh_name.find("_uem_") != std::string::npos ||
              mesh_name.find("_ulm_") != std::string::npos ||
              mesh_name.find("_har_") != std::string::npos;
          if (head_part) {
            part_world.m[13] += std::strtof(lift_env, nullptr);
          }
        }
        if (live_body != nullptr) {
          // Search every body part, preferring hook 5 (eyes) wherever it is
          // attached over the fallback hooks 6 then 1 on other parts.
          for (const int hook_id : {5, 6, 1}) {
            const int priority = hook_id == 5 ? 0 : (hook_id == 6 ? 1 : 2);
            if (priority >= live_body->eye_hook_priority) {
              continue;
            }
            const auto hook = find_crust_hook(hierarchy_bytes, hook_id);
            if (hook) {
              live_body->has_eye_hook = true;
              live_body->eye_hook_priority = priority;
              live_body->eye_hook_parent = hook->parent_node;
              live_body->eye_hook_parent_index = -1;
              live_body->eye_hook_translation = hook->translation;
              live_body->eye_hook_local_rotation = hook->rotation;
              break;
            }
          }
          try {
            auto it = skeletons.find(mesh_name);
            if (it == skeletons.end()) {
              it = skeletons
                       .emplace(mesh_name,
                                dao::world::parse_skeleton(hierarchy_bytes, mesh_name))
                       .first;
            }
            if (live_body->skeleton == nullptr && !it->second.nodes.empty()) {
              live_body->skeleton = &it->second;
            }
          } catch (const std::exception&) {
            // A part without a readable skeleton still draws in bind pose;
            // other parts of the same actor may carry the rig.
          }
          live_body->geometry.append(model, Mat4{}, &skin, &hierarchy);
        } else {
          accumulator.append(model, part_world, &skin, &hierarchy);
        }
        any = true;
      }
      if (live_body != nullptr && any) {
        if (cut_actor != nullptr) {
          live_body->cut_actor_tag = cut_actor->tag;
          live_body->cut_actor_index = static_cast<int>(cut_actor - cut_sample->actors.data());
          live_body->cut_actor_visible = cut_actor->visible;
          // Cut actors with pose == -1 (and gaps between action clips) keep the
          // mapped creature's ambient idle as their base layer; without this
          // body.clip the cut layer mixer had no base animation and fell back
          // to the skeleton bind/T-pose while no ActionPlayAnimation clip was
          // active (phase 47 T-pose in bhn100cs_intro).
          const auto [ambient_clip_name, ambient_phase] =
              ambient_for(object->tag.value_or(""), ambient_pattern_id);
          auto ambient_cached = idle_cache.find(ambient_clip_name);
          if (ambient_cached == idle_cache.end()) {
            const auto resolution = manager.resolve(ambient_clip_name);
            if (!resolution.missing()) {
              try {
                ambient_cached = idle_cache
                                     .emplace(ambient_clip_name,
                                              dao::world::parse_ani(
                                                  dao::content::read_entry_payload(
                                                      manager.root() / resolution.winner->container,
                                                      resolution.winner->name),
                                                  ambient_clip_name))
                                     .first;
              } catch (const std::exception&) {
                ambient_cached = idle_cache.end();
              }
            }
          }
          if (ambient_cached != idle_cache.end()) {
            live_body->clip = &ambient_cached->second;
            live_body->animation_time = ambient_phase;
            live_body->ambient_base_time = ambient_phase;
          }
          apply_cut_body_layers(*live_body, *cut_actor, cut_time);
          live_body->finalize(manager, actor_materials);
          if (!live_body->facial_blueprint_name.empty() && live_body->skeleton != nullptr) {
            if (const auto* blueprint = face_blueprint_for(live_body->facial_blueprint_name)) {
              bind_face_rig(*live_body, *blueprint);
              if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
                std::fprintf(stderr, "cut face rig %s blueprint=%s bindings=%zu\n",
                             live_body->cut_actor_tag.c_str(),
                             live_body->facial_blueprint_name.c_str(),
                             live_body->face_bindings.size());
              }
            }
          }
          if (cut_scene_data.has_value()) {
            const auto actor_index = static_cast<std::size_t>(
                cut_actor - cut_sample->actors.data());
            if (actor_index < cut_scene_data->actors.size()) {
              update_cut_face_pose(*live_body, cut_scene_data->actors[actor_index], cut_time);
            }
          }
          live_body->apply_cut_layers();
          std::cout << "cut actor " << object->tag.value_or("-") << " clips="
                    << live_body->cut_layers.size() << " visible=" << (cut_actor->visible ? 1 : 0)
                    << " pos=" << cut_actor->position[0] << ' ' << cut_actor->position[1] << ' '
                    << cut_actor->position[2] << '\n';
        } else {
          const auto [clip_name, phase] =
              ambient_for(object->tag.value_or(""), ambient_pattern_id);
          auto cached = idle_cache.find(clip_name);
          if (cached == idle_cache.end()) {
            const auto resolution = manager.resolve(clip_name);
            if (!resolution.missing()) {
              try {
                cached = idle_cache
                             .emplace(clip_name,
                                      dao::world::parse_ani(
                                          dao::content::read_entry_payload(
                                              manager.root() / resolution.winner->container,
                                              resolution.winner->name),
                                          clip_name))
                             .first;
              } catch (const std::exception&) {
                cached = idle_cache.end();
              }
            }
          }
          if (cached != idle_cache.end()) {
            live_body->clip = &cached->second;
            live_body->animation_time = phase;
            live_body->ambient_base_time = phase;
          }
          live_body->finalize(manager, actor_materials);
          live_body->advance_animation(0.0);
        }
        if (!live_body->geometry.actor_bounds.empty()) {
          const auto& box = live_body->geometry.actor_bounds.back();
          const float xs[2] = {box[0], box[3]};
          const float ys[2] = {box[1], box[4]};
          const float zs[2] = {box[2], box[5]};
          for (const float x : xs) {
            for (const float y : ys) {
              for (const float z : zs) {
                const float wx =
                    world.m[0] * x + world.m[4] * y + world.m[8] * z + world.m[12];
                const float wy =
                    world.m[1] * x + world.m[5] * y + world.m[9] * z + world.m[13];
                const float wz =
                    world.m[2] * x + world.m[6] * y + world.m[10] * z + world.m[14];
                accumulator.grow_actor(wx, wy, wz);
                accumulator.minimum[0] = std::min(accumulator.minimum[0], wx);
                accumulator.minimum[1] = std::min(accumulator.minimum[1], wy);
                accumulator.minimum[2] = std::min(accumulator.minimum[2], wz);
                accumulator.maximum[0] = std::max(accumulator.maximum[0], wx);
                accumulator.maximum[1] = std::max(accumulator.maximum[1], wy);
                accumulator.maximum[2] = std::max(accumulator.maximum[2], wz);
              }
            }
          }
        }
        const bool cut_actor_weapons =
            cut_requested && cut_actor != nullptr && cut_scene_data.has_value() &&
            cut_sample.has_value();
        const int cut_actor_slot_for_weapons =
            cut_actor_weapons ? static_cast<int>(cut_actor - cut_sample->actors.data()) : -1;
        const std::string weapon_template =
            cut_actor_weapons ? object->template_resref.value_or("") : std::string();
        animated_actors.push_back(std::move(live_body));
        if (cut_actor_weapons && !weapon_template.empty()) {
          spawn_cut_weapons(cut_actor_slot_for_weapons, weapon_template);
        }
      }
      if (any) {
        ++bound;
      }
    }
    if (dialog_player_spawned) {
      creatures.erase(std::remove(creatures.begin(), creatures.end(), &dialog_player_object),
                      creatures.end());
    }
    for (auto& body : animated_actors) {
      if (body->source_tag == "PLAYER" ||
          preloaded_role_tags.count(lower_text(body->source_tag)) != 0) {
        body->cut_actor_visible = false;
      }
    }

    if (unreadable_models > 0) {
      std::cout << "skipped " << unreadable_models
                << " unreadable model(s): protected addin payload, left opaque on "
                   "purpose\n";
    }
    if (std::getenv("DAO_TRACE_VIEWER") != nullptr) {
      std::printf("viewer-trace: before area summary\n");
      std::fflush(stdout);
    }
    std::cout << "area " << area_entry << ": creatures " << creatures.size() << ", tried "
              << placed << ", bound " << bound << ", part models " << parts << ", morphs "
              << morphs << ", vertices " << accumulator.vertices.size() << ", triangles "
              << accumulator.indices.size() / 3 << '\n';
    if (!animated_actors.empty()) {
      std::cout << "npc animation " << animated_actors.size() << " live actor(s)\n";
    }
    if (navigation.has_value()) {
      std::size_t walkable = 0;
      std::size_t checked = 0;
      for (const auto* object : creatures) {
        ++checked;
        if (navigation->is_walkable(object->position[0], object->position[1])) {
          ++walkable;
        } else if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
          std::cerr << "  off-nav " << object->tag.value_or("-") << " at " << object->position[0]
                    << ',' << object->position[1] << std::endl;
        }
      }
      std::cout << "nav " << navigation->columns() << 'x' << navigation->rows() << " walkable "
                << walkable << '/' << checked << " cells "
                << navigation->walkable_count() << std::endl;
    }

    if (accumulator.vertices.empty() && animated_actors.empty() && !cut_requested) {
      std::cerr << "dao-area-view: nothing to render\n";
      co_return 1;
    }

    // Framing must only consider the creatures: props and room geometry append
    // their own bounds, and letting them into the centroid pulled the camera
    // away from the actor it was supposed to show.
    const std::size_t creature_bounds = accumulator.actor_bounds.size();

    std::vector<DoorBody> doors;
    std::vector<InteractableProp> interactable_props;

    if (render_props) {
      const auto placeables = dao::world::load_placeable_table(manager);
      const auto prop_collisions = dao::world::read_placeable_collisions(area, manager, placeables);
      std::map<std::size_t, dao::world::PlaceableCollision> collision_by_object;
      for (const auto& prop : prop_collisions.placeables) {
        collision_by_object.emplace(prop.object_index, prop);
      }
      std::map<std::string, DoorClipSet> door_clip_cache;
      if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
        std::cerr << "placeable table rows " << placeables.models.size() << ' '
                  << placeables.animations.size() << '\n';
      }
      std::size_t prop_count = 0;
      std::size_t prop_models = 0;
      if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
        std::set<std::string> kinds;
        for (const auto& object : area.objects) {
          kinds.insert(object.kind);
        }
        std::size_t with_template = 0;
        for (const auto& object : area.objects) {
          if (object.kind == "placeable" && object.template_resref) {
            ++with_template;
          }
        }
        std::cerr << "placeables with template " << with_template << '\n';
        std::cerr << "kinds:";
        for (const auto& kind : kinds) {
          std::cerr << ' ' << kind;
        }
        std::cerr << '\n';
      }
      std::size_t prop_object_index = 0;
      for (const auto& object : area.objects) {
        const std::size_t current_object_index = prop_object_index++;
        if (object.kind != "placeable" || !object.template_resref) {
          continue;
        }
        if (!tag_filter.empty() &&
            object.tag.value_or("").find(tag_filter) == std::string::npos) {
          continue;
        }
        if (static_cast<int>(prop_count) >= limit) {
          break;
        }
        const auto template_resolution = manager.resolve(*object.template_resref + ".utp");
        if (template_resolution.missing()) {
          if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
            std::cerr << "  prop " << object.tag.value_or("-") << " utp missing\n";
          }
          continue;
        }
        dao::gff3::GFF3File document;
        try {
          document = dao::gff3::parse_gff3(manager.read_resolution(template_resolution),
                                           *object.template_resref + ".utp");
        } catch (const std::exception&) {
          continue;
        }
        if (!document.root) {
          if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
            std::cerr << "  prop " << object.tag.value_or("-") << " no root\n";
          }
          continue;
        }
        const auto* appearance = document.root->find("Appearance");
        if (appearance == nullptr) {
          if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
            std::cerr << "  prop " << object.tag.value_or("-") << " no Appearance\n";
          }
          continue;
        }
        const auto* appearance_id = std::get_if<std::int64_t>(&appearance->value.storage);
        if (appearance_id == nullptr) {
          if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
            std::cerr << "  prop " << object.tag.value_or("-") << " Appearance not int\n";
          }
          continue;
        }
        const bool template_useable = gff3_integer(*document.root, "Useable", 0) != 0;
        const bool template_key_required = gff3_integer(*document.root, "KeyRequired", 0) != 0;
        const int template_pick_lock =
            static_cast<int>(gff3_integer(*document.root, "PickLock", 0));
        const int initial_state = static_cast<int>(object.initial_state.value_or(0));
        const auto found = placeables.models.find(static_cast<std::uint32_t>(*appearance_id));
        if (found == placeables.models.end()) {
          if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
            std::cerr << "  prop " << object.tag.value_or("-") << " appearance "
                      << *appearance_id << " not in table\n";
          }
          continue;
        }
        ++prop_count;
        std::string mesh_name = found->second;
        std::transform(mesh_name.begin(), mesh_name.end(), mesh_name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        // ``10008`` already carries the variant suffix (``PLC_rowboat01_0``);
        // only add one when the table row omits it.
        if (mesh_name.back() < '0' || mesh_name.back() > '9') {
          mesh_name += "_0";
        }
        mesh_name += ".mmh";
        const auto hierarchy_resolution = manager.resolve(mesh_name);
        if (hierarchy_resolution.missing()) {
          if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
            std::cerr << "  prop " << object.tag.value_or("-") << " mesh missing "
                      << mesh_name << '\n';
          }
          continue;
        }
        const auto hierarchy =
            dao::world::parse_mmh(manager.read_resolution(hierarchy_resolution), mesh_name);
        const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
        if (mesh_resolution.missing()) {
          continue;
        }
        const auto mesh = dao::world::parse_msh(manager.read_resolution(mesh_resolution),
                                               hierarchy.mesh_name);
        if (std::getenv("DAO_DUMP_PROPS") != nullptr) {
          std::cout << "PROP " << object.tag.value_or("-") << ' ' << *appearance_id << ' '
                    << found->second << '\n';
        }
        auto model = dao::world::build_render_model(mesh, hierarchy);
        apply_submesh_node_transforms(model, hierarchy);
        std::size_t prop_vertices = 0;
        bool finite = true;
        for (const auto& submesh : model.submeshes) {
          prop_vertices += submesh.vertices.size();
          for (const auto& vertex : submesh.vertices) {
            if (!std::isfinite(vertex.px) || !std::isfinite(vertex.py) ||
                !std::isfinite(vertex.pz)) {
              finite = false;
              break;
            }
          }
          if (!finite) {
            break;
          }
        }
        if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
          std::cerr << "  prop " << object.tag.value_or("-") << ' ' << mesh_name << " verts "
                    << prop_vertices << " finite " << finite << '\n';
        }
        // Index streams must stay inside the vertex range: a corrupt chunk
        // would otherwise reach the renderer as a 32-bit runaway index.
        bool indices_ok = true;
        for (const auto& submesh : model.submeshes) {
          for (const auto index : submesh.indices) {
            if (index >= submesh.vertices.size()) {
              indices_ok = false;
              break;
            }
          }
          if (!indices_ok) {
            break;
          }
        }
        if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
          std::cerr << "  prop " << object.tag.value_or("-") << " indices ok " << indices_ok
                    << '\n';
        }
        if (!finite || prop_vertices == 0 || !indices_ok) {
          continue;
        }
        const auto placement =
            dao::render::placement_matrix(object.position, object.orientation);
        bool is_door = false;
        std::string door_animation;
        if (const auto animation = placeables.animations.find(
                static_cast<std::uint32_t>(*appearance_id));
            animation != placeables.animations.end()) {
          std::string lowered = animation->second;
          std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                         [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
          if (lowered.find("door") != std::string::npos) {
            is_door = true;
            door_animation = animation->second;
          }
        }
        if (is_door) {
          if (cut_bound_placeables.count(lower_text(object.tag.value_or("")))) {
            // The cut actor drives this placeable's model as an animated
            // rigid body (its own .ani channels); do not draw the ARE door's
            // static closed duplicate over it.
            continue;
          }
          // Door models are pivoted on their left edge in the original engine;
          // applying each sub-mesh's `trsl` node put a double door at 0..4 m
          // already, so this is now only a sub-centimetre snap.
          float min_x = std::numeric_limits<float>::max();
          for (const auto& submesh : model.submeshes) {
            for (const auto& vertex : submesh.vertices) {
              min_x = std::min(min_x, vertex.px);
            }
          }
          const float shift = std::isfinite(min_x) ? -min_x : 0.0F;
          Mat4 local_shift{};
          local_shift.m[12] = shift;
          const Mat4 shifted_placement = Mat4::multiply(placement, local_shift);
          DoorBody door;
          door.object_index = current_object_index;
          door.tag = object.tag.value_or("");
          door.template_resref = *object.template_resref;
          door.mesh_name = mesh_name;
          door.position = {shifted_placement.m[12], shifted_placement.m[13],
                           shifted_placement.m[14]};
          door.orientation = object.orientation;
          door.base = Mat4::multiply(y_up_to_z_up(), shifted_placement);
          door.useable = template_useable && initial_state < 3;
          // Door state table (StateCnt_Door): 0 Closed_Unlocked, 1
          // Closed_Locked, 2 Open, 3 Dead, 4 Open_1, 5 Dead_2. The ARE
          // instance carries the real initial state; the UTP only carries
          // defaults such as PickLock/KeyRequired.
          door.locked = initial_state == 1;
          door.open = initial_state == 2 || initial_state == 4;
          if (loaded_save) {
            // Saved placeable state (SavegameAreaPlaceableState, field 16100)
            // uses the same StateCnt_Door enum: 0 Closed_Unlocked, 1
            // Closed_Locked, 2 Open, 3 Dead, 4 Open_1, 5 Dead_2. Match the
            // save placeable by template resref and world position.
            const auto& saved_placeables = loaded_save->area().placeables;
            for (const auto& saved : saved_placeables) {
              if (lower_text(saved.template_resref) !=
                  lower_text(*object.template_resref)) {
                continue;
              }
              const double dx = saved.position[0] - object.position[0];
              const double dy = saved.position[1] - object.position[1];
              const double dz = saved.position[2] - object.position[2];
              if (dx * dx + dy * dy + dz * dz > 0.01 * 0.01) {
                continue;
              }
              door.locked = saved.state == 1;
              door.open = saved.state == 2 || saved.state == 4;
              door.useable = saved.usable && saved.state < 3;
              break;
            }
          }
          door.moving = false;
          door.key_required = template_key_required;
          door.pick_lock = template_pick_lock;
          const auto door_bounds = transformed_model_bounds(model, shifted_placement);
          door.bounds_min = door_bounds.minimum;
          door.bounds_max = door_bounds.maximum;
          const float center_x = 0.5F * (door_bounds.minimum[0] + door_bounds.maximum[0]);
          const float center_y = 0.5F * (door_bounds.minimum[1] + door_bounds.maximum[1]);
          const float center_z = 0.5F * (door_bounds.minimum[2] + door_bounds.maximum[2]);
          door.render_center = {center_x, center_z, -center_y};
          if (const auto collision = collision_by_object.find(current_object_index);
              collision != collision_by_object.end()) {
            door.collision = collision->second;
            const double dx = shifted_placement.m[12] - placement.m[12];
            const double dy = shifted_placement.m[13] - placement.m[13];
            const double dz = shifted_placement.m[14] - placement.m[14];
            door.collision.pose[9] += dx;
            door.collision.pose[10] += dy;
            door.collision.pose[11] += dz;
          }
          const auto clip_found = door_clip_cache.find(door_animation);
          if (clip_found == door_clip_cache.end()) {
            door.clips = load_door_clips(manager, door_animation);
            door_clip_cache.emplace(door_animation, door.clips);
          } else {
            door.clips = clip_found->second;
          }
          // Only the submeshes named by the game's door clips are animated
          // leaves; frames or bolts stay rigid. The game's channel names match
          // the sub-mesh node names exactly (``prp_lrgferdbledr`` /
          // ``prp_lrgferdbledr04`` / ``doorlow``).
          std::set<std::string> animated_names;
          const auto* reference_clip = door.clips.open ? &*door.clips.open : nullptr;
          if (reference_clip != nullptr) {
            for (const auto& channel : reference_clip->channels) {
              if (!channel.rotation) {
                continue;
              }
              std::string node = dao::world::channel_node_name(channel.name);
              std::transform(node.begin(), node.end(), node.begin(),
                             [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
              animated_names.insert(node);
            }
          }
          for (const auto& submesh : model.submeshes) {
            std::string lowered_name = submesh.name;
            std::transform(lowered_name.begin(), lowered_name.end(), lowered_name.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const bool animated = animated_names.empty() || animated_names.count(lowered_name) != 0;
            DoorBody::Leaf leaf;
            leaf.mesh.vertices.reserve(submesh.vertices.size());
            for (const auto& vertex : submesh.vertices) {
              dao::render::Vertex converted;
              converted.px = vertex.px;
              converted.py = vertex.py;
              converted.pz = vertex.pz;
              converted.nx = vertex.nx;
              converted.ny = vertex.ny;
              converted.nz = vertex.nz;
              converted.u = vertex.u;
              converted.v = vertex.v;
              leaf.mesh.vertices.push_back(converted);
            }
            leaf.mesh.indices = submesh.indices;
            static_cast<void>(load_diffuse(manager, submesh.material, leaf.texture,
                                           leaf.alpha_test, leaf.tint_class, leaf.tint_mask));
            if (animated) {
              float hinge_x = 0.0F;
              for (const auto& node : hierarchy.submeshes) {
                if (node.name.size() == submesh.name.size() &&
                    std::equal(node.name.begin(), node.name.end(), submesh.name.begin(),
                               [](unsigned char a, unsigned char b) {
                                 return std::tolower(a) == std::tolower(b);
                               })) {
                  hinge_x = node.translation[0];
                  break;
                }
              }
              leaf.hinge_x = hinge_x;
              leaf.channel = lowered_name;
            }
            door.leaves.push_back(std::move(leaf));
          }
          if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
            std::cerr << "  door " << door.tag << ' ' << mesh_name << " leaves "
                      << door.leaves.size() << " shift " << shift << " open "
                      << (door.clips.open.has_value() ? "yes" : "no") << " close "
                      << (door.clips.close.has_value() ? "yes" : "no") << " len "
                      << (door.clips.open ? door.clips.open->length : 0.0) << '\n';
          }
          doors.push_back(std::move(door));
          ++prop_models;
          continue;
        }
        const auto world = Mat4::multiply(y_up_to_z_up(), placement);
        if (template_useable) {
          InteractableProp prop;
          prop.object_index = current_object_index;
          prop.tag = object.tag.value_or("");
          prop.useable = template_useable;
          prop.locked = initial_state == 1;
          prop.key_required = template_key_required;
          prop.pick_lock = template_pick_lock;
          const auto bounds = transformed_model_bounds(model, placement);
          prop.bounds_min = bounds.minimum;
          prop.bounds_max = bounds.maximum;
          const float center_x = 0.5F * (bounds.minimum[0] + bounds.maximum[0]);
          const float center_y = 0.5F * (bounds.minimum[1] + bounds.maximum[1]);
          const float center_z = 0.5F * (bounds.minimum[2] + bounds.maximum[2]);
          prop.render_center = {center_x, center_z, -center_y};
          prop.base = world;
          for (const auto& submesh : model.submeshes) {
            InteractableProp::Part part;
            part.mesh.vertices.reserve(submesh.vertices.size());
            for (const auto& vertex : submesh.vertices) {
              dao::render::Vertex converted;
              converted.px = vertex.px;
              converted.py = vertex.py;
              converted.pz = vertex.pz;
              part.mesh.vertices.push_back(converted);
            }
            part.mesh.indices = submesh.indices;
            static_cast<void>(load_diffuse(manager, submesh.material, part.texture,
                                           part.alpha_test, part.tint_class, part.tint_mask));
            prop.parts.push_back(std::move(part));
          }
          interactable_props.push_back(std::move(prop));
        }
        accumulator.begin_actor();
        accumulator.append(model, world, nullptr, nullptr);
        if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
          const auto& box = accumulator.actor_bounds.back();
          std::cerr << "  prop box " << mesh_name << " size "
                    << (box[3] - box[0]) << ' ' << (box[4] - box[1]) << ' '
                    << (box[5] - box[2]) << '\n';
        }
        ++prop_models;
      }
      std::cout << "props " << prop_count << " with model " << prop_models << '\n';
    }
    if (show_markers) {
      // Waypoints, sound emitters, triggers and stages carry no model: draw an
      // octahedron per object so the placement is visible and countable.
      struct MarkerStyle {
        const char* kind;
        const char* material;
        dao::render::Color colour;
      };
      static const MarkerStyle kStyles[] = {
          {"waypoint", "marker_waypoint", dao::render::Color{80, 150, 255, 255}},
          {"sound", "marker_sound", dao::render::Color{80, 220, 110, 255}},
          {"trigger", "marker_trigger", dao::render::Color{235, 90, 70, 255}},
          {"stage", "marker_stage", dao::render::Color{240, 215, 70, 255}},
      };
      std::size_t marker_counts[4] = {0, 0, 0, 0};
      for (const auto& object : area.objects) {
        for (std::size_t style_index = 0; style_index < 4; ++style_index) {
          if (object.kind != kStyles[style_index].kind) {
            continue;
          }
          const auto placement =
              dao::render::placement_matrix(object.position, object.orientation);
          const auto world = Mat4::multiply(y_up_to_z_up(), placement);
          accumulator.append_marker(world, kStyles[style_index].material,
                                    kStyles[style_index].colour, 0.60F);
          ++marker_counts[style_index];
          break;
        }
      }
      std::cout << "markers waypoint " << marker_counts[0] << " sound " << marker_counts[1]
                << " trigger " << marker_counts[2] << " stage " << marker_counts[3] << '\n';
      if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
        std::cerr << "props appended, batches " << accumulator.batches.size() << '\n';
      }
    }
    /// Live effect sprites from ``fxe_*`` models (fire and sunbeams): emitters
    /// parsed from the effect hierarchy with their original counts, particle
    /// sizes, spawn volumes, transforms and colour/scale curves.
    struct FxInstance {
      std::string kind;
      std::string name;
      std::string source;
      Mat4 world{};
      std::array<float, 3> local_offset{0.0F, 0.0F, 0.0F};
      std::array<float, 4> local_rotation{0.0F, 0.0F, 0.0F, 1.0F};
      int particle_count = 1;
      float lifetime = 1.0F;
      float spawn_radius = 0.0F;
      float spawn_height = 0.0F;
      float base_width = 1.0F;
      float base_height = 1.0F;
      std::array<float, 4> color{1.0F, 1.0F, 1.0F, 1.0F};
      float fps = 0.0F;
      std::vector<FxCurveKey> keys;
      bool oriented = false;
      float scale = 1.0F;
      float brightness = 1.0F;
      bool bottom_anchor = false;
      std::uint32_t seed = 0;
    };
    struct FxKind {
      std::string material;
      dao::render::Blend blend = dao::render::Blend::Additive;
      std::vector<dao::render::MeshData> frames;
    };
    std::vector<FxInstance> fx_instances;
    std::map<std::string, FxKind> fx_kinds;
    std::map<std::string, dao::render::Texture> fx_textures;
    dao::render::MeshData sky_mesh;
    dao::render::Texture sky_texture;
    bool has_sky = false;
    bool sky_textured = false;
    if (render_rooms) {
      // The ARE names its environment (``Layout``); the rooms are
      // ``<env>_*.rml`` inside the env container. Geometry is static, so it is
      // appended once, before the mesh batches are cut.
      const std::string& env = area_env;
      // Distance culling around the first placed creature: a level has tens of
      // thousands of models and only the ones near the viewpoint matter.
      std::optional<std::array<double, 3>> room_anchor;
      if (room_radius > 0.0F) {
        if (has_look_at) {
          room_anchor = look_at;
        } else if (!creatures.empty()) {
          room_anchor = creatures.front()->position;
        }
      }
      std::size_t rooms = 0;
      std::size_t culled = 0;
      std::size_t room_models = 0;
      std::size_t room_missing = 0;
      // The same prop mesh is placed hundreds of times per environment; parsing
      // it once and reusing the geometry is the difference between seconds and
      // minutes here.
      append_opf_soup(collision, manager, area_env);
      std::map<std::string, dao::world::RenderModel> room_geometry;
      // Parallel cache of each hierarchy's chunk -> LMAT suffix (``_5e`` etc).
      std::map<std::string, std::map<std::string, std::string>> room_suffixes;
      // Baked room lightmap atlases (``hrt201d_Room400.dds`` and friends).
      std::map<std::string, dao::render::Texture> lightmap_textures;
      const auto build_fx_kind = [&](const std::string& material, int cols, int rows) -> bool {
        if (fx_kinds.find(material) != fx_kinds.end()) {
          return true;
        }
        const auto blend_mode = fx_material_blend(manager, material);
        if (!blend_mode) {
          return false;
        }
        dao::render::Texture texture;
        bool alpha_test = false;
        int alpha_class = 0;
        dao::render::Texture mask;
        if (!load_diffuse(manager, material, texture, alpha_test, alpha_class, mask) ||
            texture.width <= 0 || texture.height <= 0) {
          return false;
        }
        if (*blend_mode == dao::render::Blend::Additive &&
            material.find("dotblur") != std::string::npos) {
          // dot_blur.dds is a white RGB disc with the shape in alpha; additive
          // blending has no alpha, so premultiply it into the colour.
          for (std::size_t pixel = 0; pixel + 3 < texture.rgba.size(); pixel += 4) {
            const float alpha = static_cast<float>(texture.rgba[pixel + 3]) / 255.0F;
            for (int channel = 0; channel < 3; ++channel) {
              texture.rgba[pixel + channel] = static_cast<std::uint8_t>(
                  static_cast<float>(texture.rgba[pixel + channel]) * alpha);
            }
          }
        }
        FxKind kind;
        kind.material = material;
        kind.blend = *blend_mode;
        // VolTexBlend cloud textures are one continuous cloud animation volume,
        // not a contact sheet; their emitter 6181/6182 grid describes the
        // volume slicing, so draw the whole mask as a single soft card.
        if (*blend_mode == dao::render::Blend::Alpha) {
          cols = 1;
          rows = 1;
        }
        const int frame_count = std::max(1, cols) * std::max(1, rows);
        kind.frames.reserve(static_cast<std::size_t>(frame_count));
        for (int frame = 0; frame < frame_count; ++frame) {
          const int col = frame % cols;
          const int row = frame / cols;
          const float u0 = static_cast<float>(col) / static_cast<float>(cols);
          const float v0 = static_cast<float>(row) / static_cast<float>(rows);
          const float du = 1.0F / static_cast<float>(cols);
          const float dv = 1.0F / static_cast<float>(rows);
          dao::render::MeshData mesh;
          // Unit billboard in render space: X is width, Y is height from the
          // emitter position (0 at the bottom, 1 at the top), Z is unused; the
          // per-particle transform orients it.
          const std::array<std::array<float, 3>, 4> corners = {{
              {-0.5F, 0.0F, 0.0F},
              {0.5F, 0.0F, 0.0F},
              {0.5F, 1.0F, 0.0F},
              {-0.5F, 1.0F, 0.0F},
          }};
          // Bottom of the quad samples the lower image row (the flame base),
          // top samples v0 (the flame tip).
          const std::array<std::array<float, 2>, 4> uvs = {{
              {u0, v0 + dv},
              {u0 + du, v0 + dv},
              {u0 + du, v0},
              {u0, v0},
          }};
          for (std::size_t corner = 0; corner < 4; ++corner) {
            dao::render::Vertex vertex;
            vertex.px = corners[corner][0];
            vertex.py = corners[corner][1];
            vertex.pz = corners[corner][2];
            vertex.nx = 0.0F;
            vertex.ny = 0.0F;
            vertex.nz = 1.0F;
            vertex.u = uvs[corner][0];
            vertex.v = uvs[corner][1];
            mesh.vertices.push_back(vertex);
          }
          mesh.indices = {0, 1, 2, 0, 2, 3};
          kind.frames.push_back(std::move(mesh));
        }
        fx_textures.emplace(material, std::move(texture));
        fx_kinds.emplace(material, std::move(kind));
        return true;
      };
      std::size_t cache_hits = 0;
      // Rooms list some models twice at the identical transform (21 in this
      // environment). Drawing both leaves two coincident surfaces fighting for
      // pixels, which shows up as flickering floor. The key is file + position +
      // orientation, so distinct placements are never dropped.
      std::set<std::string> placed_once;
      std::map<std::string, int> room_id_by_file;
      PhySceneCache phy_scene_cache;
      const auto room_load_started = std::chrono::steady_clock::now();
      double room_layout_ms = 0.0;
      double room_phy_ms = 0.0;
      if (!area_env.empty()) {
        if (const auto area_path = find_area_layout(manager.root(), area_env)) {
          try {
            std::ifstream input(*area_path, std::ios::binary);
            std::vector<char> bytes((std::istreambuf_iterator<char>(input)),
                                    std::istreambuf_iterator<char>());
            const auto document = dao::gff4::parse_gff4(
                std::as_bytes(std::span(bytes.data(), bytes.size())), *area_path);
            if (document.top_level) {
              if (const auto* rooms_field = document.top_level->get(3016);
                  rooms_field != nullptr && rooms_field->value.kind == dao::gff4::ValueKind::list) {
                for (const auto& room_value : rooms_field->value.list) {
                  if (room_value.kind != dao::gff4::ValueKind::struct_value ||
                      !room_value.structure) {
                    continue;
                  }
                  const auto* id_field = room_value.structure->get(3031);
                  const auto* file_field = room_value.structure->get(3033);
                  if (id_field == nullptr || file_field == nullptr ||
                      id_field->value.kind != dao::gff4::ValueKind::integer) {
                    continue;
                  }
                  std::string file = file_field->value.text;
                  while (!file.empty() && file.back() == '\0') {
                    file.pop_back();
                  }
                  room_id_by_file[file] = static_cast<int>(id_field->value.integer);
                }
              }
            }
          } catch (const std::exception&) {
          }
        }
      }
      const auto room_id_for_layout = [&](const std::string& entry, const std::string& source) {
        const auto found = room_id_by_file.find(source);
        if (found != room_id_by_file.end()) {
          return found->second;
        }
        std::string stem = entry;
        if (const auto dot = stem.find_last_of('.'); dot != std::string::npos) {
          stem = stem.substr(0, dot);
        }
        const auto by_name = room_id_by_file.find(stem);
        if (by_name != room_id_by_file.end()) {
          return by_name->second;
        }
        // Room layout names end in ``_<EnvRoomID>`` for standard interiors.
        const auto underscore = stem.find_last_of('_');
        if (underscore != std::string::npos) {
          try {
            return std::stoi(stem.substr(underscore + 1));
          } catch (const std::exception&) {
          }
        }
        return -1;
      };
      if (!env.empty()) {
        for (const auto& [container, entries] : room_layouts_of(manager, env)) {
          for (const auto& entry : entries) {
            dao::world::RoomLayout layout;
            const auto layout_started = std::chrono::steady_clock::now();
            try {
              layout = dao::world::read_room_layout(manager.root() / container, entry);
            } catch (const std::exception&) {
              continue;
            }
            room_layout_ms += std::chrono::duration<double, std::milli>(
                                  std::chrono::steady_clock::now() - layout_started)
                                  .count();
            const std::string source_name = container;
            const int layout_room_id = room_id_for_layout(entry, source_name);
            ++rooms;
            for (const auto& model : layout.models) {
              {
                const auto& p = model.position.value_or(std::array<double, 3>{0.0, 0.0, 0.0});
                auto q = model.orientation.value_or(std::array<double, 4>{0.0, 0.0, 0.0, 1.0});
                const auto& room = layout.position.value_or(std::array<double, 3>{0.0, 0.0, 0.0});
                // q and -q are the same rotation, and the room offset belongs in the
                // key: the same model placed by two rooms at one world position is
                // still double geometry.
                if (q[3] < 0.0) {
                  q = {-q[0], -q[1], -q[2], -q[3]};
                }
                char placement[320];
                std::snprintf(placement, sizeof(placement),
                              "%s|%.3f,%.3f,%.3f|%.2f,%.2f,%.2f,%.2f", model.file.c_str(),
                              p[0] + room[0], p[1] + room[1], p[2] + room[2], q[0], q[1], q[2],
                              q[3]);
                if (!placed_once.insert(placement).second) {
                  ++culled;
                  if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
                    std::cerr << "duplicate placement skipped: " << model.file << '\n';
                  }
                  continue;
                }
              }
              // Collision is assembled for every placement, cached geometry or
              // not, because the cache only reuses the mesh while the transform
              // (and therefore the collision) differs per placement.
              {
                // The oracle's composition, not the render matrix: room pose then
                // model pose, with neither tile shrink nor the stacked offset
                // (both are render workarounds, and the oracle does not know them).
                const std::optional<std::array<double, 3>>* room_position = &layout.position;
                const std::optional<std::array<double, 4>>* room_orientation =
                    &layout.orientation;
                const auto room_pose = pose_from(room_position, room_orientation, 1.0);
                const std::optional<std::array<double, 3>>* model_position = &model.position;
                const std::optional<std::array<double, 4>>* model_orientation =
                    &model.orientation;
                const auto model_pose =
                    pose_from(model_position, model_orientation, model.scale.value_or(1.0));
                const auto phy_started = std::chrono::steady_clock::now();
                append_phy_soup(collision, manager, model.file,
                                compose_pose(room_pose, model_pose), layout_room_id,
                                &phy_scene_cache);
                room_phy_ms += std::chrono::duration<double, std::milli>(
                                   std::chrono::steady_clock::now() - phy_started)
                                   .count();
              }
              if (room_anchor.has_value()) {
                const auto& anchor = *room_anchor;
                // ``bounds_center`` is already in area/world space (room transform
                // included), so do not add ``layout.position`` again.
                const bool has_bounds = model.bounds_center.has_value();
                const auto center = model.bounds_center.value_or(
                    model.position.value_or(std::array<double, 3>{0.0, 0.0, 0.0}));
                const auto dx = center[0] +
                                (has_bounds || !layout.position ? 0.0 : (*layout.position)[0]) -
                                anchor[0];
                const auto dy = center[1] +
                                (has_bounds || !layout.position ? 0.0 : (*layout.position)[1]) -
                                anchor[1];
                const auto dz = center[2] +
                                (has_bounds || !layout.position ? 0.0 : (*layout.position)[2]) -
                                anchor[2];
                const auto reach = room_radius + static_cast<float>(model.bounds_radius.value_or(0.0));
                if (dx * dx + dy * dy + dz * dz > static_cast<double>(reach) * reach) {
                  ++culled;
                  continue;
                }
              }
              if (model.file.empty()) {
                continue;
              }
              if (!exclude_flags.empty() && model.flag.has_value() &&
                  std::find(exclude_flags.begin(), exclude_flags.end(), *model.flag) !=
                      exclude_flags.end()) {
                ++culled;
                continue;
              }
              if (!exclude_models.empty()) {
                const bool skipped = std::any_of(
                    exclude_models.begin(), exclude_models.end(), [&](const std::string& needle) {
                      return model.file.find(needle) != std::string::npos;
                    });
                if (skipped) {
                  ++culled;
                  continue;
                }
              }
              std::string mesh_name = model.file;
              std::transform(mesh_name.begin(), mesh_name.end(), mesh_name.begin(),
                             [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
              if (mesh_name.size() < 4 || mesh_name.compare(mesh_name.size() - 4, 4, ".mmh") != 0) {
                mesh_name += ".mmh";
              }
              if (mesh_name.find("_lc.mmh") != std::string::npos ||
                  mesh_name.find("_ll.mmh") != std::string::npos) {
                // Room light hierarchies: no renderable mesh. ``_lc`` carries
                // the static figure lights (`Char_*`, affectDomain 1); ``_ll``
                // carries the room's `nalt` ambient light (used by figures too).
                try {
                  const auto light_resolution = manager.resolve(mesh_name);
                  if (!light_resolution.missing()) {
                    const auto light_document =
                        dao::gff4::parse_gff4(manager.read_resolution(light_resolution),
                                              mesh_name);
                    if (light_document.top_level) {
                      CharacterLightSet* target = nullptr;
                      auto& light_sets = character_light_sets();
                      for (auto& existing : light_sets) {
                        if (existing.entry == layout.entry) {
                          target = &existing;
                          break;
                        }
                      }
                      if (target == nullptr) {
                        light_sets.emplace_back();
                        target = &light_sets.back();
                        target->entry = layout.entry;
                        target->room_id = layout_room_id;
                      }
                      std::vector<CharacterPointLight> lights;
                      std::vector<CharacterPointLight> level_lights;
                      dao::gff4::Value4 root;
                      root.kind = dao::gff4::ValueKind::struct_value;
                      root.structure = light_document.top_level;
                      collect_character_point_lights(root, {0.0F, 0.0F, 0.0F}, lights, target,
                                                     &level_lights);
                      if (!lights.empty() || !level_lights.empty() || target->has_ambient) {
                        const Mat4 light_world = Mat4::multiply(
                            y_up_to_z_up(), room_model_matrix(layout, model, room_scale));
                        if (!target->has_anchor) {
                          target->anchor = {light_world.m[12], light_world.m[13],
                                            light_world.m[14]};
                          target->has_anchor = true;
                        }
                        for (auto light : lights) {
                          light.position = transform_point(light_world, light.position);
                          target->lights.push_back(light);
                        }
                        for (auto light : level_lights) {
                          light.position = transform_point(light_world, light.position);
                          target->level_lights.push_back(light);
                        }
                        if (std::getenv("DAO_LIGHT_DEBUG") != nullptr) {
                          std::cerr << "char light set " << layout.entry << " room "
                                    << target->room_id << ' ' << model.file
                                    << " anchor " << target->anchor[0] << ' '
                                    << target->anchor[1] << ' ' << target->anchor[2]
                                    << " lights " << target->lights.size() << " level "
                                    << target->level_lights.size() << " ambient "
                                    << (target->has_ambient ? 1 : 0) << '\n';
                          for (const auto& light : target->lights) {
                            std::cerr << "  light " << light.position[0] << ' '
                                      << light.position[1] << ' ' << light.position[2]
                                      << " reach " << light.reach << " colour "
                                      << light.colour[0] << ' ' << light.colour[1] << ' '
                                      << light.colour[2] << '\n';
                          }
                          for (const auto& light : target->level_lights) {
                            std::cerr << "  level light " << light.position[0] << ' '
                                      << light.position[1] << ' ' << light.position[2]
                                      << " reach " << light.reach << " colour "
                                      << light.colour[0] << ' ' << light.colour[1] << ' '
                                      << light.colour[2] << '\n';
                          }
                        }
                      }
                    }
                  }
                } catch (const std::exception&) {
                }
                continue;
              }
              if (mesh_name.rfind("fxe_", 0) == 0) {
                try {
                  const auto fx_resolution = manager.resolve(mesh_name);
                  if (!fx_resolution.missing()) {
                    const auto fx_file =
                        dao::gff4::parse_gff4(manager.read_resolution(fx_resolution), mesh_name);
                    std::vector<FxEmitterDef> emitters;
                    if (fx_file.top_level) {
                      collect_fx_emitters(*fx_file.top_level, emitters);
                    }
                    const auto fx_world =
                        Mat4::multiply(y_up_to_z_up(),
                                       room_model_matrix(layout, model, room_scale));
                    float scale = 1.0F;
                    {
                      const auto axis = fx_transform_direction(fx_world, {1.0F, 0.0F, 0.0F});
                      scale = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] +
                                        axis[2] * axis[2]);
                      if (scale < 1e-4F) {
                        scale = 1.0F;
                      }
                    }
                    for (const auto& emitter : emitters) {
                      std::string emitter_model = emitter.model;
                      std::transform(emitter_model.begin(), emitter_model.end(),
                                     emitter_model.begin(),
                                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                      if (emitter_model.empty() || emitter_model.find("dis") != std::string::npos) {
                        continue;
                      }
                      if (!build_fx_kind(emitter_model, emitter.sheet_cols, emitter.sheet_rows)) {
                        continue;
                      }
                      FxInstance instance;
                      instance.kind = emitter_model;
                      instance.name = emitter.name;
                      instance.source = mesh_name;
                      instance.world = fx_world;
                      instance.local_offset = emitter.offset;
                      instance.local_rotation = emitter.rotation;
                      instance.particle_count = std::clamp(emitter.particle_count, 1, 64);
                      instance.lifetime = emitter.lifetime;
                      instance.spawn_radius = emitter.spawn_radius;
                      instance.spawn_height = emitter.spawn_height;
                      instance.base_width = emitter.base_width;
                      instance.base_height = emitter.base_height;
                      instance.color = emitter.color;
                      instance.fps = emitter.fps;
                      instance.keys = emitter.keys;
                      instance.oriented = emitter_model.find("day_beam") != std::string::npos;
                      instance.scale = scale;
                      // Mounted flame emitters (hanging lamps / sconces) sit at
                      // their fixture origin and are bottom-anchored; the larger
                      // effects (bonfire, sun beams) author particle centres
                      // relative to their root. Fog cards sit on the ground.
                      const bool lamp_flame =
                          mesh_name.find("fire_small") != std::string::npos;
                      const bool fog = emitter_model.find("smoke_vol") != std::string::npos;
                      instance.bottom_anchor = lamp_flame || fog;
                      if (fog) {
                        instance.brightness = 0.8F;
                      } else if (emitter_model.find("fire") != std::string::npos) {
                        instance.brightness = 2.4F;
                      } else if (emitter_model.find("dotblur") != std::string::npos) {
                        instance.brightness = 12.0F;
                      } else if (emitter_model.find("dust") != std::string::npos) {
                        instance.brightness = 1.5F;
                      } else if (emitter_model.find("day_beam") != std::string::npos) {
                        instance.brightness = 4.5F;
                      } else if (emitter_model.find("sunshine") != std::string::npos) {
                        instance.brightness = 6.0F;
                      } else {
                        instance.brightness = 1.6F;
                      }
                      instance.seed = 0x9E3779B9U * (static_cast<std::uint32_t>(fx_instances.size()) + 1U);
                      if (std::getenv("DAO_FX_DEBUG") != nullptr) {
                        const auto p = fx_transform_point(fx_world, emitter.offset);
                        const auto o = fx_transform_point(fx_world, {0.0F, 0.0F, 0.0F});
                        std::cerr << "fx " << mesh_name << " " << emitter.name << " "
                                  << emitter_model << " origin " << o[0] << ' ' << o[1] << ' '
                                  << o[2] << " pos " << p[0] << ' ' << p[1] << ' ' << p[2]
                                  << " count " << instance.particle_count << " size "
                                  << emitter.base_width << 'x' << emitter.base_height
                                  << " keys " << emitter.keys.size() << " spawn "
                                  << emitter.spawn_radius << 'x' << emitter.spawn_height
                                  << std::endl;
                      }
                      fx_instances.push_back(std::move(instance));
                    }
                  }
                } catch (const std::exception&) {
                }
                continue;
              }
              for (const auto& lightmap : model.lightmaps) {
                if (lightmap.atlas.empty()) {
                  continue;
                }
                std::string key = lightmap.atlas;
                std::transform(key.begin(), key.end(), key.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (lightmap_textures.find(key) == lightmap_textures.end()) {
                  dao::render::Texture texture;
                  if (load_dds_resource(manager, lightmap.atlas, texture)) {
                    lightmap_textures.emplace(key, std::move(texture));
                  }
                }
              }
              const auto cached = room_geometry.find(mesh_name);
              if (cached != room_geometry.end()) {
                ++cache_hits;
                accumulator.begin_actor();
                accumulator.append(
                    cached->second,
                    Mat4::multiply(y_up_to_z_up(),
                                   room_model_matrix(layout, model, room_scale)),
                    nullptr, nullptr, &model.lightmaps, &lightmap_textures,
                    room_suffixes.find(mesh_name) != room_suffixes.end()
                        ? &room_suffixes[mesh_name]
                        : nullptr);
                ++room_models;
                continue;
              }
              // Room models name their mesh literally (``lak401d_0_ll``); the
              // ``_0``/``_2``/``_3`` variant only exists for some props, so try
              // the literal name first and the variant second.
              auto resolution = manager.resolve(mesh_name);
              if (resolution.missing() && mesh_name.size() > 4) {
                const auto second =
                    manager.resolve(mesh_name.substr(0, mesh_name.size() - 4) + "_0.mmh");
                if (!second.missing()) {
                  mesh_name = mesh_name.substr(0, mesh_name.size() - 4) + "_0.mmh";
                  resolution = second;
                }
              }
              if (resolution.missing()) {
                if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
                  std::cerr << "  room miss " << mesh_name << std::endl;
                }
                ++room_missing;
                continue;
              }
              dao::world::ModelHierarchy hierarchy;
              dao::world::Mesh mesh;
              try {
                hierarchy = dao::world::parse_mmh(manager.read_resolution(resolution), mesh_name);
                const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
                if (mesh_resolution.missing()) {
                  if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
                    std::cerr << "  room mesh miss " << hierarchy.mesh_name << " for " << mesh_name
                              << std::endl;
                  }
                  ++room_missing;
                  continue;
                }
                mesh = dao::world::parse_msh(manager.read_resolution(mesh_resolution),
                                             hierarchy.mesh_name);
              } catch (const std::exception& error) {
                if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
                  std::cerr << "  room error " << mesh_name << ": " << error.what() << std::endl;
                }
                ++room_missing;
                continue;
              }
              auto geometry = dao::world::build_render_model(mesh, hierarchy);
              apply_submesh_node_transforms(geometry, hierarchy);
              // ``BLK_Master``/``black`` are blockout/collision submeshes with no
              // texture bindings at all (``BLK_Master.mao`` has zero texture
              // entries). They are not visible geometry, but many architectural
              // meshes (walls, pillars, arches) carry one blockout submesh *next
              // to* their visible submeshes: drop only the blockout submesh, never
              // the whole model, or the walls and roofs disappear.
              if (std::getenv("DAO_SHOW_BLOCKOUT") == nullptr) {
                geometry.submeshes.erase(
                    std::remove_if(geometry.submeshes.begin(), geometry.submeshes.end(),
                                   [](const auto& submesh) {
                                     return submesh.material == "BLK_Master" ||
                                            submesh.material == "black";
                                   }),
                    geometry.submeshes.end());
                if (geometry.submeshes.empty()) {
                  ++room_missing;
                  continue;
                }
              }
              // A bad scale/orientation in one row must not paint over the whole
              // frame (a stretched water or "sky" plane does exactly that).
              float lo[3] = {1e9F, 1e9F, 1e9F};
              float hi[3] = {-1e9F, -1e9F, -1e9F};
              for (const auto& submesh : geometry.submeshes) {
                for (const auto& vertex : submesh.vertices) {
                  const float px = vertex.px;
                  const float py = vertex.py;
                  const float pz = vertex.pz;
                  lo[0] = std::min(lo[0], px); hi[0] = std::max(hi[0], px);
                  lo[1] = std::min(lo[1], py); hi[1] = std::max(hi[1], py);
                  lo[2] = std::min(lo[2], pz); hi[2] = std::max(hi[2], pz);
                }
              }
              const float diagonal = std::sqrt((hi[0] - lo[0]) * (hi[0] - lo[0]) +
                                               (hi[1] - lo[1]) * (hi[1] - lo[1]) +
                                               (hi[2] - lo[2]) * (hi[2] - lo[2]));
              // Some room models (FX and ``prp_collision_wall``) decode to a
              // degenerate extent of ~3.5e9 units; drawn as-is they envelop the
              // camera and the frame becomes a flat wall. Skip them by extent.
              if (!std::isfinite(diagonal) || diagonal > 5000.0F) {
                if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
                  std::cerr << "  degenerate " << mesh_name << " diag " << diagonal << std::endl;
                }
                ++room_missing;
                continue;
              }
              if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
                // Floor tiles in this environment are 8.23 wide on an 8.00 grid, so
                // neighbours overlap by 23 cm at identical height and fight for
                // pixels. ``--tile-shrink 0.97`` trims them back to the grid cell.
                double extra_scale = 1.0;
                if (tile_shrink != 1.0) {
                  std::string lower = model.file;
                  std::transform(lower.begin(), lower.end(), lower.begin(),
                                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                  if (lower.find("floor") != std::string::npos) {
                    extra_scale = tile_shrink;
                  }
                }
                const float world_diagonal = diagonal * static_cast<float>(model.scale.value_or(1.0)) *
                                             static_cast<float>(extra_scale);
                std::cerr << "  room mesh " << mesh_name << " diag " << diagonal << " world "
                          << world_diagonal << std::endl;
                if (world_diagonal > 200.0F) {
                  std::cerr << "LARGE " << mesh_name << " world " << world_diagonal << " pos "
                            << model.position.value_or(std::array<double, 3>{0, 0, 0})[0] << ' '
                            << model.position.value_or(std::array<double, 3>{0, 0, 0})[1] << ' '
                            << model.position.value_or(std::array<double, 3>{0, 0, 0})[2]
                            << std::endl;
                }
              }
              const auto world =
                  Mat4::multiply(y_up_to_z_up(),
                                 room_model_matrix(
                                     layout, model,
                                     room_scale * tile_shrink_for(model.file, tile_shrink),
                                     stacked_offset(model)));
              std::map<std::string, std::string> suffix_map;
              for (const auto& entry : hierarchy.submeshes) {
                suffix_map[entry.name] = entry.suffix;
              }
              room_suffixes.emplace(mesh_name, suffix_map);
              accumulator.begin_actor();
              accumulator.append(geometry, world, nullptr, nullptr, &model.lightmaps,
                                 &lightmap_textures, &room_suffixes[mesh_name]);
              room_geometry.emplace(mesh_name, std::move(geometry));
              ++room_models;
            }
          }
        }
      }
      if (std::getenv("DAO_LOAD_TIMING") != nullptr) {
        const double total_ms = std::chrono::duration<double, std::milli>(
                                    std::chrono::steady_clock::now() - room_load_started)
                                    .count();
        std::fprintf(stderr, "load timing: rooms %.0f ms (layout %.0f, phy %.0f, other %.0f)\n",
                     total_ms, room_layout_ms, room_phy_ms,
                     total_ms - room_layout_ms - room_phy_ms);
      }
      std::cout << "rooms " << rooms << " models " << room_models << " culled " << culled
                << " missing " << room_missing
                << " unique " << room_geometry.size() << " cache " << cache_hits << " env "
                << (env.empty() ? "-" : env) << std::endl;
      // The ARL names the skydome model (``sb_day`` for this environment) and
      // the sunlight direction. Build the dome mesh in render space, centred on
      // the camera in the draw path; the sky material is procedural (Sky.mat),
      // so drive it with vertex colours from the ARL sun/sky parameters.
      if (const auto layout_path = find_area_layout(manager.root(), area_env)) {
        const auto sky = read_sky_settings(*layout_path);
        if (!sky.skydome_model.empty()) {
          try {
            const auto sky_model = sky.skydome_model + ".mmh";
            const auto sky_resolution = manager.resolve(sky_model);
            if (!sky_resolution.missing()) {
              const auto hierarchy =
                  dao::world::parse_mmh(manager.read_resolution(sky_resolution), sky_model);
              const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
              if (!mesh_resolution.missing()) {
                const auto mesh = dao::world::parse_msh(manager.read_resolution(mesh_resolution),
                                                        hierarchy.mesh_name);
                auto model = dao::world::build_render_model(mesh, hierarchy);
                apply_submesh_node_transforms(model, hierarchy);
                const dao::world::RenderSubmesh* sky_submesh = nullptr;
                for (const auto& submesh : model.submeshes) {
                  if (submesh.material.find("sb_") == 0 ||
                      submesh.material.find("Sky") != std::string::npos) {
                    sky_submesh = &submesh;
                    break;
                  }
                }
                if (sky_submesh == nullptr && !model.submeshes.empty()) {
                  sky_submesh = &model.submeshes.front();
                }
                if (sky_submesh != nullptr && !sky_submesh->indices.empty()) {
                  bool alpha_test = false;
                  int alpha_class = 0;
                  dao::render::Texture mask;
                  sky_textured = load_diffuse(manager, sky_submesh->material, sky_texture,
                                              alpha_test, alpha_class, mask);
                  const auto sun_travel =
                      fx_normalise(fx_transform_direction(y_up_to_z_up(), sky.sun_direction));
                  const std::array<float, 3> sun_position{
                      -sun_travel[0] * 1.0F, -sun_travel[1] * 1.0F, -sun_travel[2] * 1.0F};
                  sky_mesh.vertices.reserve(sky_submesh->vertices.size());
                  for (const auto& source : sky_submesh->vertices) {
                    dao::render::Vertex vertex;
                    const std::array<float, 3> p =
                        fx_transform_point(y_up_to_z_up(),
                                           {source.px, source.py, source.pz});
                    vertex.px = p[0];
                    vertex.py = p[1];
                    vertex.pz = p[2];
                    vertex.nx = 0.0F;
                    vertex.ny = 1.0F;
                    vertex.nz = 0.0F;
                    vertex.u = source.u;
                    vertex.v = source.v;
                    const auto direction = fx_normalise(p);
                    const float altitude = std::clamp(direction[1], 0.0F, 1.0F);
                    const float t = std::pow(altitude, 0.45F);
                    std::array<float, 3> colour{
                        0.95F + (0.46F - 0.95F) * t,
                        0.88F + (0.62F - 0.88F) * t,
                        0.78F + (0.88F - 0.78F) * t};
                    const float d = std::max(
                        0.0F, direction[0] * sun_position[0] + direction[1] * sun_position[1] +
                                  direction[2] * sun_position[2]);
                    const float glow = std::pow(d, 5.0F) * 0.7F + std::pow(d, 28.0F) * 1.6F;
                    colour[0] = std::min(2.0F, colour[0] + sky.sun_color[0] * 2.0F * glow);
                    colour[1] = std::min(2.0F, colour[1] + sky.sun_color[1] * 2.0F * glow);
                    colour[2] = std::min(2.0F, colour[2] + sky.sun_color[2] * 2.0F * glow);
                    vertex.lr = colour[0];
                    vertex.lg = colour[1];
                    vertex.lb = colour[2];
                    sky_mesh.vertices.push_back(vertex);
                  }
                  sky_mesh.indices = sky_submesh->indices;
                  has_sky = true;
                }
              }
            }
          } catch (const std::exception&) {
          }
        }
      }
    }
    // Small triangles alias badly in the software rasteriser (stipple at
    // distance). Render at ``supersample`` times the size and box-filter down.
    const int render_width = width * supersample;
    const int render_height = height * supersample;
    if (std::getenv("DAO_TRACE_VIEWER") != nullptr) {
      std::printf("viewer-trace: after room models\n");
      std::fflush(stdout);
    }
    // All CPU-side loading is done: hand the coroutine back to the main thread so it
    // can tear down the animated loading screen and present the area on the same window.
    if (std::getenv("DAO_TRACE_VIEWER") != nullptr) {
      std::printf("viewer-trace: pre-handoff\n");
      std::fflush(stdout);
    }
    if (handoff != nullptr) {
      co_await LoadingHandoffAwaiter{handoff};
    }
    // The software backend is the reference; ``--backend vulkan`` uses the GPU
    // when the build has it (offscreen: the result is resolved and presented by
    // the caller, so no swapchain is involved yet).
    std::unique_ptr<dao::render::Backend> gpu_backend;
    dao::render::SoftwareBackend software_backend;
#ifdef DAO_HAVE_SDL
    SDL_Window* present_window = nullptr;
    const bool owns_sdl_window = shared_window == nullptr;
    dao::render::WindowTarget window_target;
    if (use_vulkan && present_to_window) {
      // A Vulkan window must exist before the backend creates its instance, so
      // the caller supplies the surface (and the instance extensions SDL needs).
      if (shared_window != nullptr) {
        present_window = shared_window;
      } else {
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
          std::cerr << "dao-area-view: SDL_Init failed: " << SDL_GetError() << '\n';
          co_return 1;
        }
        present_window = SDL_CreateWindow("Dragon Age area walk", SDL_WINDOWPOS_CENTERED,
                                          SDL_WINDOWPOS_CENTERED, width, height,
                                          SDL_WINDOW_VULKAN | SDL_WINDOW_SHOWN);
        if (present_window == nullptr) {
          std::cerr << "dao-area-view: Vulkan window failed: " << SDL_GetError() << '\n';
          SDL_Quit();
          co_return 1;
        }
      }
      unsigned int extension_count = 0;
      SDL_Vulkan_GetInstanceExtensions(present_window, &extension_count, nullptr);
      std::vector<const char*> extensions(extension_count);
      SDL_Vulkan_GetInstanceExtensions(present_window, &extension_count, extensions.data());
      window_target.instance_extensions = extensions;
      window_target.create_surface = [present_window](VkInstance instance) {
        VkSurfaceKHR surface = VK_NULL_HANDLE;
        if (!SDL_Vulkan_CreateSurface(present_window, instance, &surface)) {
          return static_cast<VkSurfaceKHR>(VK_NULL_HANDLE);
        }
        return surface;
      };
    }
#endif
    if (path_query) {
      if (!navigation) {
        std::printf("path: no nav grid for this area\n");
        co_return 1;
      }
      const auto& query = *path_query;
      std::optional<dao::world::NavPath> path;
      try {
        path = dao::world::find_path(*navigation, query[0], query[1], query[2], query[3]);
      } catch (const dao::world::NavGridError& error) {
        std::printf("path: %s\n", error.what());
        co_return 2;
      }
      if (!path) {
        std::printf("path: none between (%.2f, %.2f) and (%.2f, %.2f)\n", query[0], query[1],
                    query[2], query[3]);
        co_return 1;
      }
      std::printf("path cells %zu cost %lld digest %016llx\n", path->cells.size(),
                  static_cast<long long>(path->cost),
                  static_cast<unsigned long long>(dao::world::path_digest(*path)));
      // Walk the path with the physics capsule: the route comes from the grid,
      // the character controller decides every step and the floor height.
      const auto start_floor = collision.height_at(query[0], query[1]);
      const std::array<double, 3> start{
          query[0], query[1], start_floor ? static_cast<double>(*start_floor) : 0.0};
      WalkBody body = build_walk_body(manager, area, area_env, start);
      body.settle(120);
      double px = body.position()[0];
      double py = body.position()[1];
      double pz = body.position()[2];
      double travelled = 0.0;
      // The route as walked, so gameplay objects can be tested against the exact
      // line the player takes rather than the straight line between endpoints.
      std::vector<std::array<double, 2>> route;
      route.push_back({px, py});
      float floor_min = static_cast<float>(pz);
      float floor_max = static_cast<float>(pz);
      int refused = 0;
      bool blocked = false;
      for (std::size_t index = 1; index < path->cells.size() && !blocked; ++index) {
        const auto target = navigation->cell_center(path->cells[index].first,
                                                    path->cells[index].second);
        const auto here = body.position();
        const double dx = target[0] - here[0];
        const double dy = target[1] - here[1];
        const double length = std::hypot(dx, dy);
        if (length <= 1e-9) {
          continue;
        }
        // Walk the segment in 10 cm capsule steps (0.05 s at 2 m/s).
        const int steps = std::max(1, static_cast<int>(std::ceil(length / 0.1)));
        const double ux = dx / length;
        const double uy = dy / length;
        const double step_length = length / static_cast<double>(steps);
        for (int step = 0; step < steps; ++step) {
          const auto before = body.position();
          const auto after = body.character->move({ux, uy, 0.0}, 2.0, step_length / 2.0);
          const double moved = std::hypot(after[0] - before[0], after[1] - before[1]);
          if (moved < 0.25 * step_length) {
            if (refused == 0 && std::getenv("DAO_WALK_DEBUG") != nullptr) {
              std::printf("first refusal at (%.3f, %.3f) -> (%.3f, %.3f)\n", before[0],
                          before[1], after[0], after[1]);
            }
            ++refused;
            blocked = true;
            break;
          }
          px = after[0];
          py = after[1];
          pz = after[2];
          travelled += moved;
          route.push_back({px, py});
          floor_min = std::min(floor_min, static_cast<float>(pz));
          floor_max = std::max(floor_max, static_cast<float>(pz));
        }
      }
      std::printf("walk path travelled %.2f m refused %d end %.2f %.2f floor %.2f (%.2f..%.2f)\n",
                  travelled, refused, px, py, pz, static_cast<double>(floor_min),
                  static_cast<double>(floor_max));
      // Which gameplay trigger volumes the route actually enters. The polygon comes
      // from the ARE row's Geometry list; a trigger is what turns a walk into an
      // area transition, so knowing the route enters none is a result.
      struct Crossing {
        std::size_t step = 0;
        double distance = 0.0;
        std::string label;
        std::string template_resref;
        std::array<double, 3> position{0.0, 0.0, 0.0};
        std::size_t volume_index = 0;
      };
      const auto trigger_volumes = dao::world::read_trigger_volumes(area);
      std::vector<Crossing> crossings;
      std::size_t triggers = 0;
      for (const auto& object : area.objects) {
        if (object.kind == "trigger") {
          ++triggers;
        }
      }
      for (std::size_t volume_index = 0; volume_index < trigger_volumes.size(); ++volume_index) {
        const auto& volume = trigger_volumes[volume_index];
        for (std::size_t step = 0; step < route.size(); ++step) {
          if (!dao::world::trigger_contains(volume, route[step][0], route[step][1])) {
            continue;
          }
          const double distance = std::hypot(route[step][0] - volume.position[0],
                                             route[step][1] - volume.position[1]);
          crossings.push_back({step, distance, volume.tag, volume.template_resref,
                               volume.position, volume_index});
          break;
        }
      }
      std::sort(crossings.begin(), crossings.end(),
                [](const Crossing& left, const Crossing& right) { return left.step < right.step; });
      std::printf("triggers %zu crossed %zu\n", triggers, crossings.size());
      for (const auto& crossing : crossings) {
        std::printf("  trigger %s at (%.2f, %.2f, %.2f) step %zu distance %.2f\n",
                    crossing.label.c_str(), crossing.position[0], crossing.position[1],
                    crossing.position[2], crossing.step, crossing.distance);
        // A trigger only matters through its template's EventScript: the ARE row
        // carries no script field at all, so follow the resref and report what would
        // run, with the script's size and digest.
        if (crossing.template_resref.empty()) {
          continue;
        }
        const auto text_of = [](const dao::gff3::Field3* field) -> std::string {
          if (field == nullptr) {
            return {};
          }
          if (const auto* text = std::get_if<std::string>(&field->value.storage)) {
            return *text;
          }
          return {};
        };
        const auto template_resolution = manager.resolve(crossing.template_resref + ".utt");
        if (template_resolution.missing()) {
          std::printf("    template %s.utt missing\n", crossing.template_resref.c_str());
          continue;
        }
        std::string event_script;
        dao::gff3::StructPtr document_root;
        try {
          const auto document = dao::gff3::parse_gff3(
              manager.read_resolution(template_resolution), crossing.template_resref + ".utt");
          document_root = document.root;
          if (document_root) {
            event_script = text_of(document_root->find("EventScript"));
          }
        } catch (const std::exception& error) {
          std::printf("    template %s.utt unreadable: %s\n", crossing.template_resref.c_str(),
                      error.what());
          continue;
        }
        if (event_script.empty()) {
          std::printf("    template %s.utt has no EventScript\n", crossing.template_resref.c_str());
          continue;
        }
        const auto script_resolution = manager.resolve(event_script + ".ncs");
        if (script_resolution.missing()) {
          std::printf("    script %s.ncs missing\n", event_script.c_str());
          continue;
        }
        const auto script_bytes = manager.read_resolution(script_resolution);
        dao::hash::Fnv1a64 script_hash;
        script_hash.add(std::span<const std::byte>(script_bytes.data(), script_bytes.size()));
        std::printf("    script %s.ncs %zu bytes digest %016llx in %s\n", event_script.c_str(),
                    script_bytes.size(),
                    static_cast<unsigned long long>(script_hash.value()),
                    script_resolution.winner->container.c_str());
        // The template's variable table is what the script will read: the trigger's
        // speaker, its plot gate and its repeat flag all live here, not in the ARE.
        if (document_root != nullptr) {
          const auto* table = document_root->find("VarTable");
          if (table != nullptr) {
            if (const auto* list = std::get_if<std::vector<dao::gff3::StructPtr>>(
                    &table->value.storage)) {
              std::printf("    variables %zu\n", list->size());
              for (const auto& entry : *list) {
                if (!entry) {
                  continue;
                }
                const auto name = text_of(entry->find("Name"));
                const auto* type_field = entry->find("Type");
                const auto type = type_field != nullptr
                                      ? std::get_if<std::int64_t>(&type_field->value.storage)
                                      : nullptr;
                // ``Value`` is stored with the field's own type: integers are
                // int64, floats are double, text is a string. Printing only text
                // made every integer variable look empty.
                std::string value;
                if (const auto* field = entry->find("Value")) {
                  if (const auto* number =
                          std::get_if<std::int64_t>(&field->value.storage)) {
                    value = std::to_string(*number);
                  } else if (const auto* real = std::get_if<double>(&field->value.storage)) {
                    char buffer[64];
                    std::snprintf(buffer, sizeof(buffer), "%g", *real);
                    value = buffer;
                  } else {
                    value = text_of(field);
                  }
                }
                std::printf("      %-40s type %lld = %s\n", name.c_str(),
                            type != nullptr ? static_cast<long long>(*type) : -1LL,
                            value.c_str());
              }
            }
          }
        }

        fire_trigger_volume(manager, area, trigger_volumes[crossing.volume_index],
                            area.tag.value_or(area_name), player_template, plot_state);
      }
      co_return 0;
    }
    if (walk_test_steps > 0) {
      // Start where the player would: the requested point, else the first placed
      // creature (the party's spawn). The capsule settles onto the collision floor.
      const double origin_x = has_look_at ? look_at[0]
                                          : (creatures.empty() ? 0.0 : creatures.front()->position[0]);
      const double origin_y = has_look_at ? look_at[1]
                                          : (creatures.empty() ? 0.0 : creatures.front()->position[1]);
      const double origin_z = has_look_at ? look_at[2]
                                          : (creatures.empty() ? 0.0 : creatures.front()->position[2]);
      WalkBody probe = build_walk_body(manager, area, area_env, {origin_x, origin_y, origin_z});
      probe.settle(120);
      const auto rested = probe.position();
      const bool has_floor = probe.collisions && probe.character->on_ground();
      std::printf("walk-test collision %zu triangles, %zu models, physics bodies %zu\n",
                  collision.triangles.size() / 3, collision.models, probe.world->body_count());
      std::printf("start %.3f %.3f floor %s\n", origin_x, origin_y,
                  has_floor ? std::to_string(rested[2]).c_str() : "none");
      if (!has_floor) {
        std::printf("walk-test: no floor at the start point, nothing to walk\n");
        co_return 1;
      }
      // Fan out: walking a real path means knowing which directions the player can
      // actually leave the spawn in, so each heading is walked until it is refused.
      constexpr int kHeadings = 16;
      constexpr double kStep = 0.1;
      double best = 0.0;
      int reachable = 0;
      for (int heading = 0; heading < kHeadings; ++heading) {
        const double angle = 2.0 * 3.14159265358979323846 *
                             static_cast<double>(heading) / static_cast<double>(kHeadings);
        const double dx = std::cos(angle) * kStep;
        const double dy = std::sin(angle) * kStep;
        const std::array<double, 3> unit{std::cos(angle), std::sin(angle), 0.0};
        auto character = probe.world->add_character(walk_character_desc(rested));
        double px = rested[0];
        double py = rested[1];
        double pz = rested[2];
        int moved = 0;
        const char* reason = "open";
        for (int step = 0; step < walk_test_steps; ++step) {
          // The nav grid owns "is walkable" and is consulted first.
          if (navigation && !navigation->is_walkable(px + dx, py + dy)) {
            reason = "nav";
            break;
          }
          const auto after = character->move(unit, 2.0, kStep / 2.0);
          const double advance = std::hypot(after[0] - px, after[1] - py);
          if (advance < 0.5 * kStep) {
            reason = "wall";
            break;
          }
          if (after[2] < pz - kWalkFallLimit) {
            reason = "fall";
            break;
          }
          px = after[0];
          py = after[1];
          pz = after[2];
          ++moved;
        }
        // The same heading walked on the nav grid alone, to see which source is
        // the binding constraint.
        double nav_px = origin_x;
        double nav_py = origin_y;
        int nav_moved = 0;
        if (navigation) {
          for (int step = 0; step < walk_test_steps; ++step) {
            if (!navigation->is_walkable(nav_px + dx, nav_py + dy)) {
              break;
            }
            nav_px += dx;
            nav_py += dy;
            ++nav_moved;
          }
        }
        const double nav_distance = static_cast<double>(nav_moved) * kStep;
        const double distance = static_cast<double>(moved) * kStep;
        best = std::max(best, distance);
        if (moved > 0) {
          ++reachable;
        }
        std::printf(
            "heading %2d %6.2f deg collision %5.2f m (%s) nav %5.2f m end %.3f %.3f floor %.3f\n",
            heading, angle * 180.0 / 3.14159265358979323846, distance, reason, nav_distance, px,
            py, pz);
      }
      std::printf("walk-test reachable %d/%d headings, best %.2f m\n", reachable, kHeadings,
                  best);
      co_return 0;
    }
    if (!floor_probes.empty()) {
      std::cout << "collision models " << collision.models << " shapes " << collision.shapes
                << " static scenes " << collision.static_scenes << " triangles "
                << collision.triangles.size() / 3 << std::endl;
      for (const auto& probe : floor_probes) {
        const auto height = collision.height_at(probe[0], probe[1]);
        if (height) {
          std::printf("floor %.3f %.3f %.3f\n", probe[0], probe[1],
                      static_cast<double>(*height));
        } else {
          std::printf("floor %.3f %.3f none\n", probe[0], probe[1]);
        }
      }
      co_return 0;
    }
    if (use_vulkan) {
      gpu_backend = dao::render::create_vulkan_backend(
#ifdef DAO_HAVE_SDL
          present_window != nullptr ? &window_target : nullptr
#else
          nullptr
#endif
      );
      if (!gpu_backend) {
        if (use_vulkan && present_to_window) {
          std::cerr << "dao-area-view: Vulkan backend unavailable for presentation\n";
          co_return 1;
        }
        std::cerr << "dao-area-view: Vulkan backend unavailable, using software\n";
      } else if (!accumulator.batches.empty()) {
        std::cout << "backend " << gpu_backend->name() << '\n';
      }
    }
    dao::render::Backend& backend = gpu_backend ? *gpu_backend : software_backend;
    backend.begin_frame(render_width, render_height, dao::render::Color{24, 26, 30, 255});

    std::vector<dao::render::MeshData> meshes;
    meshes.reserve(accumulator.batches.size());
    float hair_colour[4] = {1.0F, 1.0F, 1.0F, 1.0F};
    float skin_colour[4] = {1.0F, 1.0F, 1.0F, 1.0F};
    float eye_colour[4] = {1.0F, 1.0F, 1.0F, 1.0F};
    const bool hair_ok = read_tint(manager, hair_tint, 14000, hair_colour);
    const bool skin_ok = read_tint(manager, skin_tint, 14006, skin_colour);
    const bool eye_ok = read_tint(manager, eye_tint, 14000, eye_colour);
    std::size_t tinted = 0;
    std::size_t textured = 0;
    std::vector<std::pair<const std::string*, Batch*>> material_entries;
    material_entries.reserve(accumulator.batches.size());
    for (auto& [name, batch] : accumulator.batches) {
      material_entries.emplace_back(&name, &batch);
    }
    meshes.resize(material_entries.size());
    std::vector<char> texture_ok(material_entries.size(), 0);
    std::vector<char> tint_applied(material_entries.size(), 0);
    const bool load_debug = std::getenv("DAO_AREA_DEBUG") != nullptr;
    const auto load_material_entry = [&](std::size_t index) {
      const std::string& name = *material_entries[index].first;
      Batch& batch = *material_entries[index].second;
      dao::render::MeshData mesh;
      mesh.vertices = std::move(batch.vertices);
      mesh.indices = std::move(batch.indices);
      if (load_debug) {
        std::size_t bad_values = 0;
        float low[3] = {1e30F, 1e30F, 1e30F};
        float high[3] = {-1e30F, -1e30F, -1e30F};
        for (const auto& vertex : mesh.vertices) {
          const float position[3] = {vertex.px, vertex.py, vertex.pz};
          for (int axis = 0; axis < 3; ++axis) {
            if (!std::isfinite(position[axis])) {
              ++bad_values;
            } else {
              low[axis] = std::min(low[axis], position[axis]);
              high[axis] = std::max(high[axis], position[axis]);
            }
          }
        }
        if (std::getenv("DAO_NORMAL_DEBUG") != nullptr && !mesh.vertices.empty()) {
          const auto& first = mesh.vertices.front();
          std::cerr << "normals " << name << " first " << first.nx << ' ' << first.ny << ' '
                    << first.nz << '\n';
        }
        if (bad_values > 0 || high[0] - low[0] > 500.0F || high[1] - low[1] > 500.0F ||
            high[2] - low[2] > 500.0F) {
          std::cerr << "suspect mesh " << name << " verts " << mesh.vertices.size() << " nonfinite "
                    << bad_values << " extent " << (high[0] - low[0]) << ' ' << (high[1] - low[1])
                    << ' ' << (high[2] - low[2]) << std::endl;
        }
      }
      meshes[index] = std::move(mesh);
      if (load_diffuse(manager, name, batch.texture, batch.alpha_test, batch.tint_class,
                       batch.tint_mask)) {
        texture_ok[index] = 1;
      }
      const float* source = nullptr;
      if (batch.tint_class == 1 && hair_ok) {
        source = hair_colour;
        batch.tint_luminance = true;
      } else if (batch.tint_class == 2 && skin_ok) {
        // Only bare skin (nude parts and the face), never the robe: tinting
        // ``Character.mat`` wholesale would recolour clothing too.
        auto material_name = name;
        std::transform(material_name.begin(), material_name.end(), material_name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        // With a tint mask the atlas itself decides which texels are skin, so
        // the whole ``Character.mat`` family can take the tint safely.
        if (batch.tint_mask.width > 0 || material_name.find("_nud") != std::string::npos ||
            material_name.find("_hed") != std::string::npos ||
            material_name.find("_hnd") != std::string::npos) {
          source = skin_colour;
        }
      } else if (batch.tint_class == 3 && eye_ok) {
        source = eye_colour;
      }
      if (load_debug) {
        std::cerr << "  batch " << name << (batch.alpha_test ? " ALPHA" : "") << " tex " << batch.texture.width << 'x'
                  << batch.texture.height << " tint_class " << batch.tint_class << '\n';
      }
      if (source != nullptr) {
        std::copy(source, source + 4, batch.tint);
        tint_applied[index] = 1;
      }
    };
    unsigned material_threads = 1;
    if (!load_debug && material_entries.size() > 3) {
      material_threads = std::thread::hardware_concurrency();
      if (material_threads == 0) {
        material_threads = 4;
      }
      material_threads = std::clamp(material_threads, 1U, 8U);
    }
    if (material_threads <= 1) {
      for (std::size_t index = 0; index < material_entries.size(); ++index) {
        load_material_entry(index);
      }
    } else {
      std::vector<std::thread> workers;
      workers.reserve(material_threads);
      for (unsigned worker = 0; worker < material_threads; ++worker) {
        workers.emplace_back([&, worker]() {
          for (std::size_t index = worker; index < material_entries.size();
               index += material_threads) {
            load_material_entry(index);
          }
        });
      }
      for (auto& worker : workers) {
        worker.join();
      }
    }
    for (std::size_t index = 0; index < material_entries.size(); ++index) {
      textured += texture_ok[index] != 0 ? 1 : 0;
      tinted += tint_applied[index] != 0 ? 1 : 0;
    }

    // Areas scatter actors over hundreds of units; frame the actor nearest the
    // centroid so the render shows a readable character instead of specks.
    std::vector<std::array<float, 3>> centers;
    for (std::size_t index = 0; index < creature_bounds; ++index) {
      const auto& box = accumulator.actor_bounds[index];
      centers.push_back({(box[0] + box[3]) * 0.5F, (box[1] + box[4]) * 0.5F,
                         (box[2] + box[5]) * 0.5F});
    }
    std::array<float, 3> centroid{0.0F, 0.0F, 0.0F};
    for (const auto& center : centers) {
      centroid[0] += center[0];
      centroid[1] += center[1];
      centroid[2] += center[2];
    }
    const float count = std::max<float>(1.0F, static_cast<float>(centers.size()));
    centroid[0] /= count;
    centroid[1] /= count;
    centroid[2] /= count;
    std::size_t nearest = 0;
    float nearest_distance = std::numeric_limits<float>::max();
    for (std::size_t index = 0; index < centers.size(); ++index) {
      const auto dx = centers[index][0] - centroid[0];
      const auto dy = centers[index][1] - centroid[1];
      const auto square = dx * dx + dy * dy;
      if (square < nearest_distance) {
        nearest_distance = square;
        nearest = index;
      }
    }
    // Frame the whole cluster: a fixed distance parks the camera inside a big
    // actor's geometry (seen from the inside it looks like a glyph stipple).
    if (!distance_given && !cut_requested && !centers.empty()) {
      // Frame the target actor, not the whole map: pull back by its own height
      // so the camera never ends up inside its geometry.
      const auto& box = accumulator.actor_bounds[nearest];
      const float height = std::max(0.5F, box[4] - box[1]);
      distance = std::max(3.0F, 2.4F * height);
      // A prop standing next to the target (door, cabinet, brazier) can swallow
      // the camera at that distance, so also clear the objects that surround
      // it: the radius of their bounding boxes around the target centre.
      float occluder_radius = 0.0F;
      for (const auto& other : accumulator.actor_bounds) {
        const float dx = 0.5F * (other[0] + other[3]) - centers[nearest][0];
        const float dz = 0.5F * (other[2] + other[5]) - centers[nearest][2];
        if (std::sqrt(dx * dx + dz * dz) > 10.0F) {
          continue;
        }
        for (const float x : {other[0], other[3]}) {
          for (const float y : {other[1], other[4]}) {
            for (const float z : {other[2], other[5]}) {
              const float ex = x - centers[nearest][0];
              const float ey = y - centers[nearest][1];
              const float ez = z - centers[nearest][2];
              occluder_radius = std::max(occluder_radius, std::sqrt(ex * ex + ey * ey + ez * ez));
            }
          }
        }
      }
      distance = std::max(distance, occluder_radius + 1.0F);
    }
    if (has_look_at) {
      // Explicit viewpoint: lets a caller inspect any place the area data names
      // (a room centre, a door, a cutscene node) without an actor being there.
      centers.clear();
    }
    float center_x = centers.empty() ? centroid[0] : centers[nearest][0];
    float center_y = centers.empty() ? centroid[1] : centers[nearest][1];
    float center_z = centers.empty() ? centroid[2] : centers[nearest][2];
    if (has_look_at) {
      // ``--at`` is given in area/RML coordinates (the same space the ``.are``,
      // ``.rml`` and navigation grid use). The renderer works in the swapped
      // space (``y_up_to_z_up``), so convert here — once, for both the camera
      // and the culling anchor.
      // ``y_up_to_z_up`` maps area ``(x, y, z)`` to ``(x, z, -y)`` (see the
      // matrix in ``y_up_to_z_up``), not ``(x, -z, y)``; using the wrong pair
      // put the target 40-90 units above the level and the frame came out black.
      center_x = static_cast<float>(look_at[0]);
      center_y = static_cast<float>(look_at[2]);
      center_z = static_cast<float>(-look_at[1]);
      if (!distance_given) {
        distance = 6.0F;
      }
    }
    if (cut_requested && !distance_given) {
      // Cut scenes use the authored camera below; keep the near/far derivation
      // finite. The actor/room framing heuristics read cut-role bounds that can
      // be empty or infinite, which put inf into near_plane and NaN into the
      // projection (software ignored z, Vulkan clipped the whole frame).
      distance = 4.0F;
    }
    if (render_rooms && !interactive && !cut_requested && !distance_given && !has_look_at &&
        tag_filter.empty()) {
      // With level geometry a still frame frames the whole scene from outside
      // instead of standing inside a wall. Interactive play keeps the normal
      // third-person distance; scene-extent framing made the follow camera
      // kilometres away from the player.
      center_x = 0.5F * (accumulator.minimum[0] + accumulator.maximum[0]);
      center_y = 0.5F * (accumulator.minimum[1] + accumulator.maximum[1]);
      center_z = 0.5F * (accumulator.minimum[2] + accumulator.maximum[2]);
      const float extent = std::max({accumulator.maximum[0] - accumulator.minimum[0],
                                     accumulator.maximum[1] - accumulator.minimum[1],
                                     accumulator.maximum[2] - accumulator.minimum[2]});
      distance = std::max(distance, 1.6F * extent);
    }

    // Canonical camera: eye on a sphere around the target, Z up (the area is
    // Z-up after ``y_up_to_z_up``). The previous hand-rolled projection placed
    // the eye in a way that could not frame close geometry.
    double yaw_angle = has_yaw ? yaw_override : 0.6;
    if (eye_view) {
      // Stand where the actor stands and look where it faces.
      const auto& box = accumulator.actor_bounds[nearest];
      center_x = 0.5F * (box[0] + box[3]);
      center_y = 0.5F * (box[1] + box[4]);
      center_z = 0.5F * (box[2] + box[5]);
      const float height = std::max(0.5F, box[4] - box[1]);
      center_z += 0.45F * height;
      distance = 0.6F;
      const auto& target_actor =
          *creatures[std::min<std::size_t>(nearest, creatures.size() - 1)];
      if (!has_yaw) {
        yaw_angle = 2.0 * std::atan2(target_actor.orientation[2], target_actor.orientation[3]);
      }
    }
    const double pitch_angle = has_pitch ? pitch_override : (eye_view ? 0.0 : 0.35);
    // Interactive play uses a fixed third-person distance unless --distance was
    // given; the still-frame heuristics below were polluted by room bounds
    // (actor height/occluders) and pushed the walk camera tens of metres away.
    if (interactive && !distance_given) {
      distance = 4.0F;
    }
    const double aspect_ratio = static_cast<double>(render_width) / render_height;
    // The render space is Y-up: with ``up = +Y`` the actors stand upright and the
    // level reads correctly from above; ``up = +Z`` laid the characters on their
    // side. ``DAO_UP_Z=1`` is kept only to reproduce that.
    const std::array<double, 3> world_up = std::getenv("DAO_UP_Z") != nullptr
                                               ? std::array<double, 3>{0.0, 0.0, 1.0}
                                               : std::array<double, 3>{0.0, 1.0, 0.0};
    const std::array<double, 3> target{center_x, center_y, center_z};
    // Spherical camera around the target. The render space is Y-up, so yaw has to
    // sweep the X/Z plane and pitch lift Y: the old Z-up order made an arrow-key
    // turn swing the camera up and down (an ellipse) instead of walking around
    // the character. ``DAO_UP_Z`` keeps the old behaviour for comparison.
    const bool y_up = std::getenv("DAO_UP_Z") == nullptr;
    const auto orbit_eye = [y_up](const std::array<double, 3>& look_target, double look_yaw,
                                  double look_pitch, double look_distance) {
      const double horizontal = look_distance * std::cos(look_pitch);
      if (y_up) {
        return std::array<double, 3>{look_target[0] - horizontal * std::sin(look_yaw),
                                     look_target[1] + look_distance * std::sin(look_pitch),
                                     look_target[2] + horizontal * std::cos(look_yaw)};
      }
      return std::array<double, 3>{look_target[0] + horizontal * std::sin(look_yaw),
                                   look_target[1] - horizontal * std::cos(look_yaw),
                                   look_target[2] + look_distance * std::sin(look_pitch)};
    };
    const std::array<double, 3> eye = orbit_eye(target, yaw_angle, pitch_angle, distance);
    std::array<double, 3> render_eye = eye;
    std::array<double, 3> render_target = target;
    double render_fov = 0.9;
    // Ground trace for ``Actor::SnapToWalkmesh`` (JumpToPlace and
    // ActionSnapToWalkmesh).  The collision soup is complete once the room and
    // prop geometry has been appended above.
    set_collision_soup(&collision);
    const auto cut_ground_height = [&collision](double x, double y,
                                                double ceiling) -> std::optional<double> {
      const auto height = collision.height_at(x, y, ceiling);
      return height.has_value() ? std::optional<double>(static_cast<double>(*height))
                                : std::nullopt;
    };
    const auto cut_actor_height = [&](const dao::world::CutActor& actor) -> double {
      if (!cut_scene_data.has_value()) {
        return 1.75;
      }
      const auto offset = &actor - cut_scene_data->actors.data();
      if (offset < 0 || static_cast<std::size_t>(offset) >= cut_actor_heights.size()) {
        return 1.75;
      }
      return cut_actor_heights[static_cast<std::size_t>(offset)];
    };
    // Live LookAt/head-tracking state. The engine animates 1/fps substeps and
    // drives the additive lookcenter/lookup/lookdown clips from
    // ActionHeadtracking (type 28). For arbitrary still times the viewer first
    // replays the cut from t=0 at the cut fps so the smoothing state matches.
    double lookat_simulated_time = 0.0;
    bool lookat_started = false;
    const auto reset_cut_lookat = [&]() {
      lookat_simulated_time = 0.0;
      lookat_started = false;
      for (auto& body : animated_actors) {
        if (!body) {
          continue;
        }
        body->look_at_state = LookAtState{};
        body->eye_node_index = -1;
        body->has_eye_node = false;
        body->eye_local = {0.0, 0.0, 0.0};
        body->eye_hook_model_rotation = {0.0, 0.0, 0.0, 1.0};
        body->has_eye_model_rotation = false;
      }
    };
    // A dialogue line cut is a new CutscenePlayer, but the creature's LookAt
    // object belongs to the persistent conversation participant: only the
    // per-action clock resets, while the head/eye controller rotation, blend
    // weights and eyeOffsetRotation stay. Resetting them made the head snap
    // neutral at every line (EC::Cutscene::Actor::Reset calls
    // ResetToNeutralNoRestart only when FindConversationParticipant() == 0).
    const auto continue_cut_lookat_to_next_line = [&]() {
      lookat_simulated_time = 0.0;
      lookat_started = false;
      for (auto& body : animated_actors) {
        if (!body) {
          continue;
        }
        auto& look = body->look_at_state;
        look.action_track_index = -1;
        look.action_start = 0.0;
        look.look_at_time = 0.0;
        look.action_first_frame = true;
      }
    };
    const auto setup_cut_bodies_base = [&](const dao::world::PlaybackSample& smp,
                                            double sample_time, bool include_face) {
      if (!cut_scene_data.has_value()) {
        return;
      }
      const auto& scene = *cut_scene_data;
      for (auto& cutdoor : cut_rigid_models) {
        if (!cutdoor.cut_animated || cutdoor.cut_actor_slot < 0 ||
            static_cast<std::size_t>(cutdoor.cut_actor_slot) >= smp.actors.size()) {
          continue;
        }
        const auto& actor_sample = smp.actors[static_cast<std::size_t>(cutdoor.cut_actor_slot)];
        cutdoor.base = Mat4::multiply(
            y_up_to_z_up(),
            dao::render::placement_matrix(actor_sample.position, actor_sample.orientation));
        cutdoor.cut_visible = actor_sample.visible;
        cutdoor.cut_clip_override = nullptr;
        cutdoor.cut_clip_time = 0.0;
        for (const auto& clip : actor_sample.clips) {
          if (clip.weight <= 0.0) {
            continue;
          }
          const dao::world::Animation* anim = resolve_cut_clip_anim(clip.clip);
          if (anim == nullptr) {
            continue;
          }
          double layer_time = clip.clip_time;
          const auto node_it = cut_cub_nodes.find(lower_text(clip.clip));
          const bool looping =
              node_it != cut_cub_nodes.end() &&
              (node_it->second.playback_flags & 1) == 0;
          if (anim->length > 0.0) {
            if (looping) {
              layer_time -= std::floor(layer_time / anim->length) * anim->length;
            } else if (layer_time > anim->length) {
              layer_time = anim->length;
            }
          }
          if (layer_time < 0.0) {
            layer_time = 0.0;
          }
          cutdoor.cut_clip_override = anim;
          cutdoor.cut_clip_time = layer_time;
        }
      }
      for (auto& body : animated_actors) {
        if (!body || body->cut_actor_tag.empty() || body->cut_actor_index < 0 ||
            static_cast<std::size_t>(body->cut_actor_index) >= smp.actors.size()) {
          continue;
        }
        const std::size_t slot = static_cast<std::size_t>(body->cut_actor_index);
        const auto& actor_sample = smp.actors[slot];
        if (body->cut_static_model) {
          int target_id = -1;
          std::string node_name;
          for (const auto& track : scene.actors[slot].tracks) {
            if (track.type_id == 27 && sample_time >= track.start - 0.0001 &&
                sample_time <= track.end + 0.0001) {
              target_id = track.link_actor_target;
              node_name = cut_node_name(track.link_actor_node);
            }
          }
          body->cut_link_target_actor_id = target_id;
          body->cut_link_node = std::move(node_name);
        }
        body->cut_actor_visible = actor_sample.visible;
        body->world = Mat4::multiply(
            y_up_to_z_up(),
            dao::render::placement_matrix(actor_sample.position, actor_sample.orientation));
        apply_cut_body_layers(*body, actor_sample, sample_time);
        if (include_face && slot < scene.actors.size()) {
          update_cut_face_pose(*body, scene.actors[slot], sample_time);
        }
      }
      // Weapon attachment/visibility: ActionDrawWeapon (41) on the parent
      // actor sets main (slot 3) / offhand (slot 4) drawn; persistence uses
      // the latest track whose start has been reached.
      for (auto& body : animated_actors) {
        if (!body || !body->cut_weapon_model) {
          continue;
        }
        const int parent_slot = body->cut_weapon_parent_slot;
        if (parent_slot < 0 || static_cast<std::size_t>(parent_slot) >= smp.actors.size()) {
          continue;
        }
        bool drawn = false;
        if (static_cast<std::size_t>(parent_slot) < scene.actors.size()) {
          for (const auto& track : scene.actors[parent_slot].tracks) {
            if (track.type_id == 41 && track.start <= sample_time + 0.0001) {
              drawn = body->cut_weapon_slot == 3 ? track.draw_weapon_main != 0
                                                 : track.draw_weapon_off != 0;
            }
          }
        }
        body->cut_actor_visible =
            drawn && smp.actors[static_cast<std::size_t>(parent_slot)].visible;
      }
    };
    const auto apply_cut_bodies_with_lookat = [&]() {
      for (auto& body : animated_actors) {
        if (!body || body->cut_actor_index < 0) {
          continue;
        }
        body->append_look_at_layers();
        body->apply_cut_layers();
      }
      // ActionLinkToActor (27): attach static model actors (arrows, props) to
      // a target actor's skeletal node (weaponparts.gda row -> node name).
      if (!cut_scene_data.has_value()) {
        return;
      }
      const auto& scene = *cut_scene_data;
      for (auto& body : animated_actors) {
        if (!body || !body->cut_static_model || body->cut_link_target_actor_id < 0) {
          continue;
        }
        int parent_slot = -1;
        for (std::size_t slot = 0; slot < scene.actors.size(); ++slot) {
          if (scene.actors[slot].index == body->cut_link_target_actor_id) {
            parent_slot = static_cast<int>(slot);
            break;
          }
        }
        if (parent_slot < 0) {
          continue;
        }
        ActorBody* parent = nullptr;
        for (auto& candidate : animated_actors) {
          if (candidate && candidate->cut_actor_index == parent_slot) {
            parent = candidate.get();
            break;
          }
        }
        if (parent == nullptr) {
          continue;
        }
        const Mat4* node_world =
            body->cut_link_node.empty() ? nullptr : parent->cut_node_world(body->cut_link_node);
        if (node_world != nullptr) {
          body->world = Mat4::multiply(parent->world, *node_world);
          body->cut_actor_visible = parent->cut_actor_visible;
          if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
            std::fprintf(stderr, "cut link %s -> actor %d node %s\n",
                         body->cut_actor_tag.c_str(), body->cut_link_target_actor_id,
                         body->cut_link_node.c_str());
          }
        }
      }
      // Equipped cut weapons follow the parent actor's Prop01/Prop02 node.
      for (auto& body : animated_actors) {
        if (!body || !body->cut_weapon_model) {
          continue;
        }
        ActorBody* parent = nullptr;
        for (auto& candidate : animated_actors) {
          if (candidate && candidate->cut_actor_index == body->cut_weapon_parent_slot) {
            parent = candidate.get();
            break;
          }
        }
        if (parent == nullptr) {
          continue;
        }
        const Mat4* node_world = parent->cut_node_world(body->cut_weapon_node);
        if (node_world != nullptr) {
          body->world = Mat4::multiply(parent->world, *node_world);
          if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
            std::fprintf(stderr, "cut weapon attach slot=%d node=%s pos=%g,%g,%g visible=%d\n",
                         body->cut_weapon_slot, body->cut_weapon_node.c_str(),
                         body->world.m[12], body->world.m[13], body->world.m[14],
                         body->cut_actor_visible ? 1 : 0);
          }
        } else if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
          std::fprintf(stderr, "cut weapon missing node %s for parent %d\n",
                       body->cut_weapon_node.c_str(), body->cut_weapon_parent_slot);
        }
      }
    };
    const auto sync_cut_ambient_time = [&](double time) {
      for (auto& body : animated_actors) {
        if (!body || body->cut_actor_index >= 0 || body->use_cut_layers ||
            body->clip == nullptr) {
          continue;
        }
        body->set_animation_time(body->ambient_base_time + time);
      }
    };
    const auto drive_cut_lookat_at = [&](const dao::world::PlaybackSample& smp,
                                          const dao::world::CutScene& scene, double time) {
      if (!cut_scene_data.has_value() || !look_at_resources.has_value() ||
          !look_at_resources->loaded) {
        return;
      }
      const double fps = scene.fps > 0.0 ? scene.fps : 30.0;
      const double step = 1.0 / fps;
      for (auto& body : animated_actors) {
        if (!body || body->cut_actor_index < 0 ||
            static_cast<std::size_t>(body->cut_actor_index) >= smp.actors.size() ||
            static_cast<std::size_t>(body->cut_actor_index) >= scene.actors.size()) {
          continue;
        }
        const std::size_t slot = static_cast<std::size_t>(body->cut_actor_index);
        const auto& actor_sample = smp.actors[slot];
        const dao::world::CutActor& scene_actor = scene.actors[slot];
        const dao::world::CutTrack* active_track = nullptr;
        int active_track_index = -1;
        int track_index = 0;
        bool has_headtracking_action = false;
        bool realign_cont_active = false;
        for (const auto& track : scene_actor.tracks) {
          if (track.type_id == 28) {
            has_headtracking_action = true;
            if (track.start <= time + 0.0001 && track.end >= time - 0.0001) {
              active_track = &track;
              active_track_index = track_index;
              if (track.headtrack_realign_cont) {
                realign_cont_active = true;
              }
            }
          }
          ++track_index;
        }
        if (!has_headtracking_action) {
          continue;
        }
        auto& look = body->look_at_state;
        la_start_parts(look, *look_at_resources);
        // Actor::Advance clears the realign flags at the start of each frame
        // before category boundaries; only this frame's boundary/action can
        // set them again.
        look.realign_wanted = false;
        look.realign_skips_tolerance = false;
        look.realign_forced = false;
        // Actor::UpdateBetweenCategories at category 20:
        //   time < 0.0001 with any headtracking action sets wanted/forced
        //   (player state 5 also skips the tolerance test);
        //   active realignCont tracks keep wanted set;
        //   RealignOrientation(time) updates eyeOffsetRotation.
        if (time < 0.0001) {
          look.realign_wanted = true;
          look.realign_forced = true;
          look.realign_skips_tolerance = true;
        }
        if (realign_cont_active) {
          look.realign_wanted = true;
        }
        if (body->has_eye_model_rotation) {
          la_realign_orientation(look, body->eye_hook_model_rotation, time);
        }
        if (active_track == nullptr || !actor_sample.headtrack.has_value()) {
          // The engine leaves LookAt enabled with its last weights when the
          // headtracking action ends; keep the current state/layers.
          continue;
        }
        const auto& headtrack = *actor_sample.headtrack;
        const bool new_action =
            look.action_track_index != active_track_index ||
            std::fabs(look.action_start - active_track->start) >= 1e-6;
        if (new_action) {
          look.action_track_index = active_track_index;
          look.action_start = active_track->start;
          look.look_at_time = 0.0;
          look.action_first_frame = true;
          if (std::getenv("DAO_LOOKAT_DEBUG") != nullptr) {
            std::fprintf(stderr,
                         "lookat new action %s track=%d state=%d head=(%.3f,%.3f,%.3f,%.3f) "
                         "eyeoff=(%.3f,%.3f,%.3f,%.3f)\n",
                         scene_actor.tag.c_str(), active_track_index, look.state,
                         look.parts[1].rotation[0], look.parts[1].rotation[1],
                         look.parts[1].rotation[2], look.parts[1].rotation[3],
                         look.eye_offset_rotation[0], look.eye_offset_rotation[1],
                         look.eye_offset_rotation[2], look.eye_offset_rotation[3]);
          }
          la_start_parts(look, *look_at_resources);
          la_enable(look, *look_at_resources);
          la_set_speed_multiplier(look, *look_at_resources, headtrack.turn_speed);
          // ActionHeadtracking::Update first frame: realignStart forces a
          // tolerance-free RealignOrientation at start + tLocal.
          if (headtrack.realign_start) {
            look.realign_wanted = true;
            look.realign_skips_tolerance = true;
            look.realign_forced = true;
            if (body->has_eye_model_rotation) {
              la_realign_orientation(look, body->eye_hook_model_rotation, time);
            }
          }
        }
        if (look.state == 0) {
          la_start_parts(look, *look_at_resources);
          la_enable(look, *look_at_resources);
          la_set_speed_multiplier(look, *look_at_resources, headtrack.turn_speed);
        }
        // Eye placement: object orientation rotates the skeleton-space hook.
        LaVec eye_position = actor_sample.position;
        if (body->has_eye_node) {
          const LaVec rotated = rotate_vector(actor_sample.orientation, body->eye_local);
          eye_position = {eye_position[0] + rotated[0], eye_position[1] + rotated[1],
                          eye_position[2] + rotated[2]};
        }
        bool has_target = false;
        LaVec target_position{0.0, 0.0, 0.0};
        if (headtrack.target_actor_id >= 0 &&
            headtrack.target_actor_id != actor_sample.index) {
          for (std::size_t target_slot = 0; target_slot < smp.actors.size(); ++target_slot) {
            const auto& candidate = smp.actors[target_slot];
            if (candidate.index != headtrack.target_actor_id) {
              continue;
            }
            has_target = true;
            target_position = candidate.position;
            for (const auto& other : animated_actors) {
              if (!other || other->cut_actor_index != static_cast<int>(target_slot) ||
                  !other->has_eye_node) {
                continue;
              }
              const LaVec other_eye =
                  rotate_vector(candidate.orientation, other->eye_local);
              target_position = {candidate.position[0] + other_eye[0],
                                 candidate.position[1] + other_eye[1],
                                 candidate.position[2] + other_eye[2]};
              break;
            }
            break;
          }
        }
        LaTarget target;
        target.eye_position = eye_position;
        target.eye_orientation =
            quat_mul_xyzw(actor_sample.orientation, look.eye_offset_rotation);
        target.has_target = has_target;
        target.target_position = target_position;
        la_set_eye_and_target(look, target);
        if (std::getenv("DAO_LOOKAT_DEBUG") != nullptr) {
          std::cerr << "lookat realign " << scene_actor.tag << " t=" << time
                    << " start=" << headtrack.realign_start
                    << " cont=" << headtrack.realign_cont
                    << " forced=" << look.realign_forced
                    << " skips=" << look.realign_skips_tolerance
                    << " offset=" << look.eye_offset_rotation[0] << ','
                    << look.eye_offset_rotation[1] << ','
                    << look.eye_offset_rotation[2] << ','
                    << look.eye_offset_rotation[3] << '\n';
        }
        const double local = std::max(0.0, time - active_track->start);
        while (look.look_at_time + step <= local + 1e-9) {
          look.look_at_time += step;
          la_apply(look, *look_at_resources, step, false);
          look.action_first_frame = false;
        }
      }
    };
    const auto refresh_cut_bodies_final = [&](const dao::world::PlaybackSample& smp,
                                               double sample_time) {
      if (!cut_scene_data.has_value()) {
        return;
      }
      const auto& scene = *cut_scene_data;
      setup_cut_bodies_base(smp, sample_time, true);
      apply_cut_bodies_with_lookat();
      drive_cut_lookat_at(smp, scene, sample_time);
      // Rebuild the layers so the refreshed LookAt weights/time are applied.
      setup_cut_bodies_base(smp, sample_time, true);
      apply_cut_bodies_with_lookat();
      sync_cut_ambient_time(sample_time);
    };
    const auto simulate_lookat_to = [&](double target_time) {
      if (!cut_scene_data.has_value() || !cut_requested) {
        return;
      }
      const auto& scene = *cut_scene_data;
      const double fps = scene.fps > 0.0 ? scene.fps : 30.0;
      const double step = 1.0 / fps;
      if (!lookat_started) {
        const auto zero_sample = dao::world::sample_playback(
            scene, 0.0, cut_has_stage ? &*cut_stage_data : nullptr,
            cut_stage_placement, cut_ground_height, cut_actor_height,
            conversation_turn_offset);
        setup_cut_bodies_base(zero_sample, 0.0, false);
        apply_cut_bodies_with_lookat();
        drive_cut_lookat_at(zero_sample, scene, 0.0);
        lookat_started = true;
      }
      while (lookat_simulated_time + step <= target_time + 1e-9) {
        const double sim_time = lookat_simulated_time + step;
        const auto sim_sample = dao::world::sample_playback(
            scene, sim_time, cut_has_stage ? &*cut_stage_data : nullptr,
            cut_stage_placement, cut_ground_height, cut_actor_height,
            conversation_turn_offset);
        setup_cut_bodies_base(sim_sample, sim_time, false);
        apply_cut_bodies_with_lookat();
        drive_cut_lookat_at(sim_sample, scene, sim_time);
        lookat_simulated_time = sim_time;
      }
    };
    if (cut_requested && cut_sample.has_value() && cut_scene_data.has_value()) {
      cut_sample = dao::world::sample_playback(
          *cut_scene_data, cut_time, cut_has_stage ? &*cut_stage_data : nullptr,
          cut_stage_placement, cut_ground_height, cut_actor_height,
          conversation_turn_offset);
      for (auto& actor_body : animated_actors) {
        if (actor_body == nullptr || actor_body->cut_actor_index < 0 ||
            static_cast<std::size_t>(actor_body->cut_actor_index) >=
                cut_sample->actors.size()) {
          continue;
        }
        const auto& actor_sample =
            cut_sample->actors[static_cast<std::size_t>(actor_body->cut_actor_index)];
        actor_body->world = Mat4::multiply(
            y_up_to_z_up(),
            dao::render::placement_matrix(actor_sample.position, actor_sample.orientation));
      }
    }
    if (cut_sample.has_value()) {
      const auto to_render = [](const std::array<double, 3>& value) {
        return std::array<double, 3>{value[0], value[2], -value[1]};
      };
      render_eye = to_render(cut_sample->camera_position);
      const auto forward = rotate_vector(cut_sample->camera_orientation, {0.0, 1.0, 0.0});
      render_target = to_render({cut_sample->camera_position[0] + forward[0] * 10.0,
                                 cut_sample->camera_position[1] + forward[1] * 10.0,
                                 cut_sample->camera_position[2] + forward[2] * 10.0});
      // Engine path: CutscenePlayer::GetCameraView returns FOV/aspect as the
      // vertical FOV degrees; CameraRig stores it in fieldOfViewDegrees and the
      // renderer passes it straight to PerspectiveFovRH (fovY, aspect).
      const double aspect = static_cast<double>(render_width) / render_height;
      const double fov = cut_sample->camera_fov > 0.0 ? cut_sample->camera_fov : 45.0;
      render_fov = std::clamp((fov / aspect) * 3.14159265358979323846 / 180.0, 0.05, 2.8);
    }
    // Depth range from the scene itself. A fixed 20 km far plane against a
    // sub-metre near plane gives a ~50,000:1 ratio, and coplanar surfaces then
    // fight for pixels: that reads as lit textures flickering while you move.
    double scene_radius = 0.0;
    for (int corner = 0; corner < 8; ++corner) {
      const double corner_point[3] = {
          (corner & 1) != 0 ? accumulator.maximum[0] : accumulator.minimum[0],
          (corner & 2) != 0 ? accumulator.maximum[1] : accumulator.minimum[1],
          (corner & 4) != 0 ? accumulator.maximum[2] : accumulator.minimum[2]};
      const double dx = corner_point[0] - target[0];
      const double dy = corner_point[1] - target[1];
      const double dz = corner_point[2] - target[2];
      scene_radius = std::max(scene_radius, std::sqrt(dx * dx + dy * dy + dz * dz));
    }
    const double auto_far = std::clamp(scene_radius * 3.0, 200.0, 20000.0);
    // Same camera for the single frame and the interactive loop.
    const auto build_projection = [&](const std::array<double, 3>& look_target, double look_yaw,
                                      double look_pitch, double look_distance) {
      const std::array<double, 3> eye_position =
          orbit_eye(look_target, look_yaw, look_pitch, look_distance);
      const auto view_local = make_look_at(eye_position, look_target, world_up);
      const float near_local = std::max(0.05F, 0.01F * static_cast<float>(look_distance));
      const double far_plane = std::getenv("DAO_FAR") != nullptr
                                   ? std::stod(std::getenv("DAO_FAR"))
                                   : auto_far;
      return Mat4::multiply(make_perspective(0.9, aspect_ratio, near_local, far_plane),
                            view_local);
    };
    // Free camera: project from an explicit eye, no orbit around a target.
    const auto build_view = [&](const std::array<double, 3>& eye_position,
                                const std::array<double, 3>& look_target) {
      const auto view_local = make_look_at(eye_position, look_target, world_up);
      const float near_local = 0.05F;
      const double far_plane = std::getenv("DAO_FAR") != nullptr
                                   ? std::stod(std::getenv("DAO_FAR"))
                                   : auto_far;
      return Mat4::multiply(make_perspective(0.9, aspect_ratio, near_local, far_plane),
                            view_local);
    };
    if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
      std::cerr << "camera eye " << eye[0] << ' ' << eye[1] << ' ' << eye[2] << " target "
                << target[0] << ' ' << target[1] << ' ' << target[2] << " distance "
                << distance << std::endl;
      std::cerr << "scene aabb " << accumulator.minimum[0] << ' ' << accumulator.minimum[1] << ' '
                << accumulator.minimum[2] << " .. " << accumulator.maximum[0] << ' '
                << accumulator.maximum[1] << ' ' << accumulator.maximum[2] << std::endl;
    }
    const auto view = make_look_at(render_eye, render_target, world_up);
    const float near_plane = std::max(0.05F, 0.01F * static_cast<float>(distance));
    // The rasteriser transforms points as ``M * p`` (see ``project``: it reads
    // ``m[3]/m[7]/m[11]/m[15]`` for ``w``), so the combined matrix is the
    // column-vector product ``projection * view`` — with ``view * projection``
    // the clip ``w`` came straight from the perspective row and every triangle
    // behind the camera plane was discarded.
    const double far_plane = std::getenv("DAO_FAR") != nullptr
                                 ? std::stod(std::getenv("DAO_FAR"))
                                 : auto_far;
    const auto projection =
        Mat4::multiply(make_perspective(render_fov,
                                        static_cast<double>(render_width) / render_height,
                                        near_plane, far_plane),
                       view);

    if (std::getenv("DAO_PROBE") != nullptr && !accumulator.vertices.empty()) {
      const auto& v = accumulator.vertices.front();
      const auto& m = projection;
      const float x = m.m[0] * v.px + m.m[4] * v.py + m.m[8] * v.pz + m.m[12];
      const float y = m.m[1] * v.px + m.m[5] * v.py + m.m[9] * v.pz + m.m[13];
      const float z = m.m[2] * v.px + m.m[6] * v.py + m.m[10] * v.pz + m.m[14];
      const float w = m.m[3] * v.px + m.m[7] * v.py + m.m[11] * v.pz + m.m[15];
      std::cerr << "probe vertex " << v.px << ' ' << v.py << ' ' << v.pz << " -> " << x << ' '
                << y << ' ' << z << ' ' << w << std::endl;
    }
    const char* only_batch = std::getenv("DAO_ONLY_BATCH");
    const char* max_batches_env = std::getenv("DAO_MAX_BATCHES");
    const std::size_t max_batches =
        max_batches_env != nullptr ? static_cast<std::size_t>(std::stoul(max_batches_env))
                                   : accumulator.batches.size();
    std::vector<dao::render::DrawItem> items;
    items.reserve(accumulator.batches.size());
    std::size_t batch_index = 0;
    for (auto& [name, batch] : accumulator.batches) {
      if (batch_index >= max_batches) {
        break;
      }
      if (only_batch != nullptr && name != only_batch) {
        ++batch_index;
        continue;
      }
      dao::render::DrawItem item;
      item.mesh = &meshes[batch_index];
      item.texture = batch.texture.width > 0 ? &batch.texture : nullptr;
      item.transform = projection;
      item.normals = Mat4{};
      item.lit = std::getenv("DAO_UNLIT") == nullptr && !batch.unlit && !batch.lightmapped;
      item.alpha_test = batch.alpha_test;
      item.debug_name = name.c_str();
      std::copy(std::begin(batch.tint), std::end(batch.tint), item.tint);
      item.tint_luminance = batch.tint_luminance;
      item.tint_mask = batch.tint_mask.width > 0 ? &batch.tint_mask : nullptr;
      if (debug_ids) {
        // Flat colour per material (no texture, no lighting): the fast way to
        // tell walls apart from meshes glued to the camera.
        item.texture = nullptr;
        item.lit = false;
        std::uint32_t hash = 2166136261U;
        for (const char character : name) {
          hash ^= static_cast<std::uint8_t>(character);
          hash *= 16777619U;
        }
        item.colour = dao::render::Color{static_cast<std::uint8_t>(64 + (hash & 0x7F)),
                                         static_cast<std::uint8_t>(64 + ((hash >> 8) & 0x7F)),
                                         static_cast<std::uint8_t>(64 + ((hash >> 16) & 0x7F)),
                                         255};
      }
      if (!debug_ids) {
        item.colour = batch.colour;
      }
      if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
        std::cerr << "draw " << name << " indices " << item.mesh->indices.size() << " tex "
                  << (item.texture != nullptr ? "yes" : "no") << std::endl;
      }
      items.push_back(item);
      ++batch_index;
    }
    std::cout << "materials " << accumulator.batches.size() << " (" << textured
              << " with diffuse texture, " << tinted << " tinted)\n";

    // Where the player stands in area coordinates: the explicit ``--at`` point
    // when given, otherwise the first placed creature (the party's spawn, the
    // same anchor ``--walk-test`` uses), otherwise the area centre converted
    // back from the renderer's Y-up space.
    PlayerBody player_body;
    bool suppress_player_body = false;
    std::array<double, 3> player_start{0.0, 0.0, 0.0};
    double spawn_yaw = loaded_yaw.value_or(0.0);
    if (!spawn_waypoint.empty()) {
      const auto same_tag = [&](const std::optional<std::string>& tag) {
        if (!tag.has_value()) {
          return false;
        }
        auto a = *tag;
        auto b = spawn_waypoint;
        std::transform(a.begin(), a.end(), a.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::transform(b.begin(), b.end(), b.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return a == b;
      };
      const dao::world::AreaObject* waypoint = nullptr;
      for (const auto& object : area.objects) {
        if (object.kind == "waypoint" && same_tag(object.tag)) {
          waypoint = &object;
          break;
        }
      }
      if (waypoint == nullptr) {
        std::cerr << "dao-area-view: waypoint '" << spawn_waypoint << "' not found in area "
                  << area_name << '\n';
        co_return 1;
      }
      player_start = waypoint->position;
      // Waypoint orientation is a Z-up quaternion (x, y, z, w); its yaw is the
      // heading around Z, matching the player body's yaw convention.
      spawn_yaw = 2.0 * std::atan2(waypoint->orientation[2], waypoint->orientation[3]);
      std::cout << "spawn waypoint " << spawn_waypoint << " at " << player_start[0] << " "
                << player_start[1] << " " << player_start[2] << " yaw " << spawn_yaw << '\n';
    } else if (has_look_at) {
      player_start = look_at;
    } else if (!creatures.empty()) {
      player_start = creatures.front()->position;
    } else {
      player_start = {static_cast<double>(center_x), -static_cast<double>(center_z),
                      static_cast<double>(center_y)};
    }
    if (interactive && player_template.empty()) {
      std::cout << "note: --player not given, so no player body is drawn and the camera starts "
                   "at the area's first placed creature; pass --player <utc> and/or "
                   "--waypoint <tag>\n";
    }
    if (!player_template.empty() && !cut_requested) {
      std::string player_error;
      if (!build_player_body(player_body, manager, appearances, tables, player_template,
                             player_error, player_morph)) {
        std::cerr << "dao-area-view: " << player_error << '\n';
        co_return 1;
      }
      // Humanoid animation clips: idle while standing, walk while moving.
      const auto load_clip = [&](const char* name) -> std::optional<dao::world::Animation> {
        const auto clip_resolution = manager.resolve(name);
        if (clip_resolution.missing()) {
          return std::nullopt;
        }
        try {
          return dao::world::parse_ani(
              dao::content::read_entry_payload(manager.root() / clip_resolution.winner->container,
                                               clip_resolution.winner->name),
              name);
        } catch (const std::exception&) {
          return std::nullopt;
        }
      };
      player_body.idle_clip = load_clip("mh_m.p.ani");
      player_body.walk_clip = load_clip("mov.walkf.ani");
      player_body.jog_clip = load_clip("mov.runf.ani");
      player_body.advance_animation(0.0, false, true);
      player_body.set_pose(player_start, {0.0, 0.0, 0.0, 1.0});
      std::cout << "player " << player_template << " meshes "
                << player_body.geometry.batches.size() << " vertices "
                << player_body.geometry.vertices.size() << " bones "
                << player_body.skeleton.nodes.size() << " idle "
                << (player_body.idle_clip.has_value() ? "yes" : "no") << " walk "
                << (player_body.walk_clip.has_value() ? "yes" : "no") << " jog "
                << (player_body.jog_clip.has_value() ? "yes" : "no") << " speed "
                << player_body.walk_speed << '/' << player_body.jog_speed << " rate "
                << player_body.walk_animation_rate << '/' << player_body.jog_animation_rate
                << " at (" << player_start[0] << ", " << player_start[1] << ", "
                << player_start[2] << ")\n";
    }

    int hover_mouse_x = 0;
    int hover_mouse_y = 0;
    bool hover_mouse_valid = false;
    std::string hover_glow_tag;
    std::optional<WalkBody> walk_body;
    const auto fire_clock_start = std::chrono::steady_clock::now();
    auto draw_scene = [&](const dao::render::Mat4& view_projection,
                          const std::array<double, 3>& eye_render,
                          const std::array<double, 3>& target_render) {
      if (std::getenv("DAO_VK_DIAG") != nullptr) {
        std::fprintf(stderr,
                     "draw_scene eye=%g,%g,%g target=%g,%g,%g items=%zu\n",
                     eye_render[0], eye_render[1], eye_render[2], target_render[0],
                     target_render[1], target_render[2], items.size());
      }
      backend.begin_frame(render_width, render_height, dao::render::Color{24, 26, 30, 255});
      if (has_sky && std::getenv("DAO_NO_SKY") == nullptr) {
        dao::render::DrawItem sky;
        sky.mesh = &sky_mesh;
        sky.texture = sky_textured && sky_texture.width > 0 ? &sky_texture : nullptr;
        sky.lit = false;
        sky.depth_test = false;
        sky.colour = dao::render::Color{255, 255, 255, 255};
        sky.transform = Mat4::multiply(
            view_projection,
            Mat4::translation(static_cast<float>(eye_render[0]),
                              static_cast<float>(eye_render[1]),
                              static_cast<float>(eye_render[2])));
        sky.debug_name = "sky";
        backend.draw(sky);
      }
      for (auto& entry : items) {
        entry.transform = view_projection;
        backend.draw(entry);
      }
      for (auto& actor : animated_actors) {
        const bool glow =
            !hover_glow_tag.empty() &&
            lower_text(actor->source_tag) == hover_glow_tag;
        actor->draw(backend, view_projection, glow);
      }
      for (const auto& door : doors) {
        door.draw(backend, view_projection);
      }
      for (const auto& cutdoor : cut_rigid_models) {
        cutdoor.draw(backend, view_projection);
      }
      if (!suppress_player_body) {
        player_body.draw(backend, view_projection);
      }

      // Hover highlight: project each usable placeable's world AABB into the
      // current frame and draw a slight blue overlay when the cursor is over it.
      int hover_door = -1;
      int hover_prop = -1;
      float best_area = std::numeric_limits<float>::max();
      if (hover_mouse_valid) {
        // Mouse ray in render space, converted back to the area's Z-up axes.
        // Used to refine the AABB hit and to reject objects hidden behind a
        // wall by casting a ray into the physics world up to the object's AABB.
        std::array<double, 3> ray_origin_area{0.0, 0.0, 0.0};
        std::array<double, 3> ray_direction_area{0.0, 0.0, 1.0};
        bool ray_ready = false;
        {
          std::array<double, 3> forward{target_render[0] - eye_render[0],
                                        target_render[1] - eye_render[1],
                                        target_render[2] - eye_render[2]};
          const double forward_len = std::sqrt(forward[0] * forward[0] +
                                               forward[1] * forward[1] +
                                               forward[2] * forward[2]);
          if (forward_len > 1e-9) {
            for (double& value : forward) {
              value /= forward_len;
            }
            const std::array<double, 3> world_up_render{0.0, 1.0, 0.0};
            std::array<double, 3> right{
                forward[1] * world_up_render[2] - forward[2] * world_up_render[1],
                forward[2] * world_up_render[0] - forward[0] * world_up_render[2],
                forward[0] * world_up_render[1] - forward[1] * world_up_render[0]};
            const double right_len = std::sqrt(right[0] * right[0] + right[1] * right[1] +
                                               right[2] * right[2]);
            if (right_len > 1e-9) {
              for (double& value : right) {
                value /= right_len;
              }
              const std::array<double, 3> up{
                  right[1] * forward[2] - right[2] * forward[1],
                  right[2] * forward[0] - right[0] * forward[2],
                  right[0] * forward[1] - right[1] * forward[0]};
              const double aspect = static_cast<double>(render_width) / render_height;
              const double tan_half = std::tan(0.45);
              const double ndc_x =
                  static_cast<double>(hover_mouse_x) / render_width * 2.0 - 1.0;
              const double ndc_y =
                  1.0 - static_cast<double>(hover_mouse_y) / render_height * 2.0;
              std::array<double, 3> direction{
                  forward[0] + right[0] * ndc_x * aspect * tan_half + up[0] * ndc_y * tan_half,
                  forward[1] + right[1] * ndc_x * aspect * tan_half + up[1] * ndc_y * tan_half,
                  forward[2] + right[2] * ndc_x * aspect * tan_half + up[2] * ndc_y * tan_half};
              const double direction_len =
                  std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] +
                            direction[2] * direction[2]);
              if (direction_len > 1e-9) {
                for (double& value : direction) {
                  value /= direction_len;
                }
                ray_origin_area = {eye_render[0], -eye_render[2], eye_render[1]};
                ray_direction_area = {direction[0], -direction[2], direction[1]};
                ray_ready = true;
              }
            }
          }
        }
        const auto ray_box_near = [&](const std::array<float, 3>& minimum,
                                      const std::array<float, 3>& maximum,
                                      double& near_distance) -> bool {
          if (!ray_ready) {
            return false;
          }
          double t_min = 0.0;
          double t_max = std::numeric_limits<double>::max();
          for (int axis = 0; axis < 3; ++axis) {
            if (std::abs(ray_direction_area[axis]) < 1e-9) {
              if (ray_origin_area[axis] < minimum[axis] ||
                  ray_origin_area[axis] > maximum[axis]) {
                return false;
              }
              continue;
            }
            double t1 = (minimum[axis] - ray_origin_area[axis]) / ray_direction_area[axis];
            double t2 = (maximum[axis] - ray_origin_area[axis]) / ray_direction_area[axis];
            if (t1 > t2) {
              std::swap(t1, t2);
            }
            t_min = std::max(t_min, t1);
            t_max = std::min(t_max, t2);
            if (t_min > t_max) {
              return false;
            }
          }
          if (t_max < 0.0) {
            return false;
          }
          near_distance = std::max(0.0, t_min);
          return true;
        };
        const auto visible = [&](const std::array<float, 3>& minimum,
                                 const std::array<float, 3>& maximum) -> bool {
          double near_distance = 0.0;
          if (!ray_box_near(minimum, maximum, near_distance)) {
            return false;
          }
          if (walk_body && walk_body->world && ray_ready) {
            dao::physics::RaycastHit hit;
            if (walk_body->world->raycast(ray_origin_area, ray_direction_area,
                                          near_distance, hit) &&
                hit.distance < near_distance - 0.08) {
              return false;
            }
          }
          return true;
        };
        const auto hit_bounds = [&](const std::array<float, 3>& minimum,
                                    const std::array<float, 3>& maximum) -> bool {
          float min_x = std::numeric_limits<float>::max();
          float min_y = std::numeric_limits<float>::max();
          float max_x = std::numeric_limits<float>::lowest();
          float max_y = std::numeric_limits<float>::lowest();
          for (int corner = 0; corner < 8; ++corner) {
            const float area_x = (corner & 1) != 0 ? maximum[0] : minimum[0];
            const float area_y = (corner & 2) != 0 ? maximum[1] : minimum[1];
            const float area_z = (corner & 4) != 0 ? maximum[2] : minimum[2];
            const float rx = area_x;
            const float ry = area_z;
            const float rz = -area_y;
            const auto& m = view_projection;
            const float cx = m.m[0] * rx + m.m[4] * ry + m.m[8] * rz + m.m[12];
            const float cy = m.m[1] * rx + m.m[5] * ry + m.m[9] * rz + m.m[13];
            const float cw = m.m[3] * rx + m.m[7] * ry + m.m[11] * rz + m.m[15];
            if (cw <= 1e-4F) {
              return false;
            }
            const float sx = (cx / cw * 0.5F + 0.5F) * static_cast<float>(render_width);
            const float sy = (0.5F - cy / cw * 0.5F) * static_cast<float>(render_height);
            min_x = std::min(min_x, sx);
            max_x = std::max(max_x, sx);
            min_y = std::min(min_y, sy);
            max_y = std::max(max_y, sy);
          }
          const float pad = 5.0F;
          if (static_cast<float>(hover_mouse_x) < min_x - pad ||
              static_cast<float>(hover_mouse_x) > max_x + pad ||
              static_cast<float>(hover_mouse_y) < min_y - pad ||
              static_cast<float>(hover_mouse_y) > max_y + pad) {
            return false;
          }
          if (!visible(minimum, maximum)) {
            return false;
          }
          const float area = std::max(1.0F, max_x - min_x) * std::max(1.0F, max_y - min_y);
          if (area < best_area) {
            best_area = area;
            return true;
          }
          return false;
        };
        for (std::size_t index = 0; index < doors.size(); ++index) {
          const auto& door = doors[index];
          if (!door.useable || !door.active()) {
            continue;
          }
          if (hit_bounds(door.bounds_min, door.bounds_max)) {
            hover_door = static_cast<int>(index);
            hover_prop = -1;
          }
        }
        for (std::size_t index = 0; index < interactable_props.size(); ++index) {
          const auto& prop = interactable_props[index];
          if (!prop.useable || prop.parts.empty()) {
            continue;
          }
          if (hit_bounds(prop.bounds_min, prop.bounds_max)) {
            hover_prop = static_cast<int>(index);
            hover_door = -1;
          }
        }
      }
      const auto draw_glow_part = [&](const dao::render::MeshData& mesh,
                                      const dao::render::Texture* texture,
                                      const Mat4& world_base,
                                      const std::array<float, 3>& center) {
        const float scale = 1.015F;
        Mat4 scale_around{};
        scale_around.m[0] = scale;
        scale_around.m[5] = scale;
        scale_around.m[10] = scale;
        scale_around.m[12] = (1.0F - scale) * center[0];
        scale_around.m[13] = (1.0F - scale) * center[1];
        scale_around.m[14] = (1.0F - scale) * center[2];
        const Mat4 world = Mat4::multiply(scale_around, world_base);
        dao::render::DrawItem item;
        item.mesh = &mesh;
        if (texture != nullptr && texture->width > 0) {
          item.texture = texture;
          item.lit = true;
          item.tint_luminance = true;
          item.tint[0] = 1.35F;
          item.tint[1] = 1.10F;
          item.tint[2] = 2.30F;
          item.tint[3] = 1.0F;
        } else {
          item.texture = nullptr;
          item.lit = false;
          item.colour = dao::render::Color{100, 140, 255, 255};
        }
        item.transform = Mat4::multiply(view_projection, world);
        item.normals = Mat4{};
        item.alpha_test = false;
        item.blend = dao::render::Blend::Opaque;
        item.debug_name = "hover_glow";
        backend.draw(item);
      };
      if (hover_door >= 0) {
        doors[static_cast<std::size_t>(hover_door)].draw_highlight(backend, view_projection);
      } else if (hover_prop >= 0) {
        const auto& prop = interactable_props[static_cast<std::size_t>(hover_prop)];
        for (const auto& part : prop.parts) {
          draw_glow_part(part.mesh, part.texture.width > 0 ? &part.texture : nullptr, prop.base,
                         prop.render_center);
        }
      }
      // Effect sprites from the original ``fxe_*`` emitters: particles use the
      // hierarchy's count/lifetime/size/spawn volume, colour-scale curves and
      // contact-sheet textures, drawn as additive camera-facing (or emitter-
      // oriented, for sun beams) quads.
      const double fx_time =
          std::chrono::duration<double>(std::chrono::steady_clock::now() - fire_clock_start)
              .count();
      const std::array<float, 3> world_up{0.0F, 1.0F, 0.0F};
      std::array<float, 3> camera_forward{0.0F, 0.0F, -1.0F};
      {
        const std::array<float, 3> direction{
            static_cast<float>(target_render[0] - eye_render[0]),
            static_cast<float>(target_render[1] - eye_render[1]),
            static_cast<float>(target_render[2] - eye_render[2])};
        camera_forward = fx_normalise(direction);
      }
      std::array<float, 3> camera_right{
          camera_forward[1] * world_up[2] - camera_forward[2] * world_up[1],
          camera_forward[2] * world_up[0] - camera_forward[0] * world_up[2],
          camera_forward[0] * world_up[1] - camera_forward[1] * world_up[0]};
      camera_right = fx_normalise(camera_right);
      if (std::abs(camera_right[0]) + std::abs(camera_right[1]) +
              std::abs(camera_right[2]) <
          1e-4F) {
        camera_right = {1.0F, 0.0F, 0.0F};
      }
      std::uint32_t fx_draws = 0;
      const char* fx_filter = std::getenv("DAO_FX_FILTER");
      const bool fx_disabled = std::getenv("DAO_NO_FX") != nullptr;
      for (const auto& fx : fx_instances) {
        if (fx_disabled) {
          break;
        }
        if (fx_filter != nullptr &&
            fx.source.find(fx_filter) == std::string::npos &&
            fx.name.find(fx_filter) == std::string::npos &&
            fx.kind.find(fx_filter) == std::string::npos) {
          continue;
        }
        const auto kind_it = fx_kinds.find(fx.kind);
        const auto texture_it = fx_textures.find(fx.kind);
        if (kind_it == fx_kinds.end() || texture_it == fx_textures.end() ||
            kind_it->second.frames.empty()) {
          continue;
        }
        const auto& kind = kind_it->second;
        const bool fog_cards = kind.blend == dao::render::Blend::Alpha;
        const std::size_t frame_count = kind.frames.size();
        for (int particle = 0; particle < fx.particle_count; ++particle) {
          const auto random = [&](std::uint32_t salt) {
            return fx_hash01(fx.seed + static_cast<std::uint32_t>(particle) * 2654435761U +
                             salt * 2246822519U);
          };
          const float phase = random(1);
          const float age =
              std::fmod(static_cast<float>(fx_time) / fx.lifetime + phase, 1.0F);
          float scale_x = 1.0F;
          float scale_y = 1.0F;
          std::array<float, 4> color{1.0F, 1.0F, 1.0F, 1.0F};
          fx_eval_curve_ext(fx, age, scale_x, scale_y, color);
          if (color[3] <= 0.002F) {
            continue;
          }
          // Spawn volume from the emitter (6286 radius, 6287 height along the
          // local up axis); the FX model/emitter transform places it in world.
          // Fog volumes have no explicit spawn volume (NaN): spread their
          // cloud cards across a low disc so the result is ground-hugging
          // layered mist instead of one stacked 2-D puff.
          const float radius = fog_cards ? 5.2F * std::sqrt(random(2))
                                         : fx.spawn_radius * std::sqrt(random(2));
          const float theta = random(3) * 6.28318530718F;
          const std::array<float, 3> spawn{
              radius * std::cos(theta),
              radius * std::sin(theta),
              fog_cards ? random(4) * 0.35F : (random(4) - 0.5F) * fx.spawn_height};
          const std::array<float, 3> local{fx.local_offset[0] + spawn[0],
                                           fx.local_offset[1] + spawn[1],
                                           fx.local_offset[2] + spawn[2]};
          const auto position = fx_transform_point(fx.world, local);
          std::array<float, 3> right = camera_right;
          std::array<float, 3> up = world_up;
          if (fx.oriented) {
            const auto rotated_right = fx_rotate(fx.local_rotation, {1.0F, 0.0F, 0.0F});
            const auto rotated_up = fx_rotate(fx.local_rotation, {0.0F, 0.0F, 1.0F});
            right = fx_normalise(fx_transform_direction(fx.world, rotated_right));
            up = fx_normalise(fx_transform_direction(fx.world, rotated_up));
          }
          // Curve 6041 is the Y/height scale and 6042 is the X/width scale:
          // sun-beam cards are tall (6x) and narrow (1x) and the emitter
          // rotation tilts them into diagonal shafts.
          const float width = fx.base_width * scale_x * fx.scale;
          const float height =
              fx.base_height * scale_y * fx.scale * (fog_cards ? 0.38F : 1.0F);
          // Centred cards shift down by half their height; bottom-anchored
          // lamps/fog keep the quad base on the emitter.
          const float anchor_shift =
              (fx.bottom_anchor || fog_cards) ? 0.0F : -0.5F * height;
          Mat4 billboard;
          billboard.m[0] = right[0] * width;
          billboard.m[1] = right[1] * width;
          billboard.m[2] = right[2] * width;
          billboard.m[4] = up[0] * height;
          billboard.m[5] = up[1] * height;
          billboard.m[6] = up[2] * height;
          billboard.m[8] = camera_forward[0] * fx.scale;
          billboard.m[9] = camera_forward[1] * fx.scale;
          billboard.m[10] = camera_forward[2] * fx.scale;
          billboard.m[12] = position[0] + up[0] * anchor_shift;
          billboard.m[13] = position[1] + up[1] * anchor_shift;
          billboard.m[14] = position[2] + up[2] * anchor_shift;
          std::size_t frame_index = 0;
          if (frame_count > 1) {
            if (fx.fps > 0.0F) {
              const auto tick = static_cast<long>(
                  std::floor((fx_time + static_cast<double>(phase) * fx.lifetime) * fx.fps));
              frame_index = static_cast<std::size_t>((tick % static_cast<long>(frame_count)) +
                                                     static_cast<long>(frame_count)) %
                            frame_count;
            } else {
              frame_index = static_cast<std::size_t>(random(5) * static_cast<float>(frame_count)) %
                            frame_count;
            }
          }
          dao::render::DrawItem item;
          item.mesh = &kind.frames[frame_index];
          item.texture = &texture_it->second;
          item.lit = false;
          // Sun-beam cards are authored with tinted streaks but the shader reads
          // them as white light; use their luminance as the additive weight.
          item.tint_luminance = fx.oriented && kind.blend == dao::render::Blend::Additive;
          const float intensity = color[3] * fx.brightness;
          if (kind.blend == dao::render::Blend::Alpha) {
            // Volumetric fog/cloud cards: RGB is the cloud colour (cooled
            // slightly toward the ambient blue from the source texture), alpha
            // comes from the texture mask times the emitter alpha curve.
            item.tint[0] = color[0] * 0.82F;
            item.tint[1] = color[1] * 0.92F;
            item.tint[2] = color[2] * 1.18F;
            item.tint[3] = 1.0F;
            item.colour = dao::render::Color{
                255, 255, 255,
                static_cast<std::uint8_t>(std::clamp(intensity * 255.0F, 0.0F, 255.0F))};
          } else {
            item.tint[0] = color[0] * intensity;
            item.tint[1] = color[1] * intensity;
            item.tint[2] = color[2] * intensity;
            item.tint[3] = 1.0F;
          }
          item.blend = kind.blend;
          item.transform = Mat4::multiply(view_projection, billboard);
          item.normals = Mat4{};
          item.debug_name = "fx";
          backend.draw(item);
          ++fx_draws;
        }
      }
      if (std::getenv("DAO_AREA_DEBUG") != nullptr && fx_draws > 0) {
        static bool reported_fx = false;
        if (!reported_fx) {
          std::cerr << "fx emitters " << fx_instances.size() << " draws " << fx_draws
                    << std::endl;
          reported_fx = true;
        }
      }
    };
    if (cut_requested && cut_frames > 1 && cut_scene_data.has_value()) {
      // Sequential cutscene frames: re-sample the cut at each time, move/pose
      // the bound cut actors, follow the active camera and write numbered BMPs
      // next to ``--offscreen`` (stem_0000.bmp, stem_0001.bmp, ...).
      HudMeshes cut_subtitle_meshes;
      HudMeshes cut_hud_meshes;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
      CutMovieOverlay cut_movie_overlay;
#endif
      int last_cut_line_strref = 0;
      reset_cut_lookat();
      for (int frame = 0; frame < cut_frames; ++frame) {
        const double frame_time = cut_time + static_cast<double>(frame) / cut_fps;
        cut_sample = dao::world::sample_playback(
            *cut_scene_data, frame_time, cut_has_stage ? &*cut_stage_data : nullptr,
            cut_stage_placement, cut_ground_height, cut_actor_height,
            conversation_turn_offset);
        simulate_lookat_to(frame_time);
        refresh_cut_bodies_final(*cut_sample, frame_time);
        const auto to_render = [](const std::array<double, 3>& value) {
          return std::array<double, 3>{value[0], value[2], -value[1]};
        };
        const auto frame_eye = to_render(cut_sample->camera_position);
        const auto forward = rotate_vector(cut_sample->camera_orientation, {0.0, 1.0, 0.0});
        const auto frame_target = to_render({cut_sample->camera_position[0] + forward[0] * 10.0,
                                             cut_sample->camera_position[1] + forward[1] * 10.0,
                                             cut_sample->camera_position[2] + forward[2] * 10.0});
        const double fov_degrees = cut_sample->camera_fov > 0.0 ? cut_sample->camera_fov : 45.0;
        const double frame_fov = std::clamp(
            (fov_degrees / aspect_ratio) * 3.14159265358979323846 / 180.0, 0.05, 2.8);
        const auto frame_view = make_look_at(frame_eye, frame_target, world_up);
        const auto frame_projection = Mat4::multiply(
            make_perspective(frame_fov, aspect_ratio, near_plane, far_plane), frame_view);
        draw_scene(frame_projection, frame_eye, frame_target);
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
        cut_movie_overlay.update(root, *cut_scene_data, frame_time, backend, nullptr,
                                 render_width, render_height);
#endif
        if (cut_sample.has_value()) {
          const dao::world::ActorSample* line_actor = nullptr;
          for (const auto& candidate : cut_sample->actors) {
            if (candidate.speak_strref != 0) {
              line_actor = &candidate;
              break;
            }
          }
          if (line_actor != nullptr) {
            const std::string line_text = cut_line_text(line_actor->speak_strref);
            if (line_actor->speak_strref != last_cut_line_strref) {
              std::cout << "cut line " << line_actor->tag << " strref=" << line_actor->speak_strref
                        << " \"" << line_text << "\"\n";
              last_cut_line_strref = line_actor->speak_strref;
            }
            if (cut_subtitles && !line_text.empty()) {
              draw_cut_subtitle_overlay(backend, cut_subtitle_meshes, render_width, render_height,
                                        line_text, supersample, overlay_face.get());
            }
          } else {
            last_cut_line_strref = 0;
          }
          if (cut_hud_visible && cut_scene_data.has_value()) {
            draw_cut_debug_hud(backend, cut_hud_meshes, render_width, render_height,
                               active_cut_name, *cut_scene_data, *cut_sample, frame_time,
                               cut_scene_data->duration, supersample, overlay_face.get());
          }
        }
        auto surface = backend.resolve();
        if (supersample > 1) {
          dao::render::Surface reduced;
          reduced.width = width;
          reduced.height = height;
          reduced.rgba.assign(static_cast<std::size_t>(width) * height * 4, 0);
          for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
              int sums[4] = {0, 0, 0, 0};
              for (int sy = 0; sy < supersample; ++sy) {
                for (int sx = 0; sx < supersample; ++sx) {
                  const auto* pixel =
                      surface.pixel(x * supersample + sx, y * supersample + sy);
                  for (int channel = 0; channel < 4; ++channel) {
                    sums[channel] += pixel[channel];
                  }
                }
              }
              auto* target = reduced.rgba.data() + (static_cast<std::size_t>(y) * width + x) * 4;
              for (int channel = 0; channel < 4; ++channel) {
                target[channel] =
                    static_cast<std::uint8_t>(sums[channel] / (supersample * supersample));
              }
            }
          }
          surface = std::move(reduced);
        }
        if (cut_sample.has_value()) {
          apply_cut_color_fade(surface, cut_sample->fade_active, cut_sample->fade_colour);
        }
        std::string numbered = output;
        const auto dot = numbered.rfind('.');
        const auto slash = numbered.find_last_of("/\\");
        const bool has_extension = dot != std::string::npos && (slash == std::string::npos || dot > slash);
        char suffix[32];
        std::snprintf(suffix, sizeof(suffix), "_%04d", frame);
        if (has_extension) {
          numbered.insert(dot, suffix);
        } else {
          numbered += suffix;
          numbered += ".bmp";
        }
        if (!write_bmp(surface, numbered)) {
          std::cerr << "dao-area-view: failed to write " << numbered << '\n';
          co_return 1;
        }
        std::cout << "wrote \"" << numbered << "\" (" << width << 'x' << height << ") t="
                  << frame_time << '\n';
      }
      co_return 0;
    }

    if (cut_requested && cut_sample.has_value() && cut_scene_data.has_value()) {
      reset_cut_lookat();
      simulate_lookat_to(cut_time);
      refresh_cut_bodies_final(*cut_sample, cut_time);
    }
    draw_scene(projection, {render_eye[0], render_eye[1], render_eye[2]},
               {render_target[0], render_target[1], render_target[2]});

    if (interactive) {
#ifdef DAO_HAVE_SDL
      SDL_Window* window = present_window != nullptr ? present_window : shared_window;
      if (window == nullptr) {
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
          std::cerr << "dao-area-view: SDL_Init failed: " << SDL_GetError() << '\n';
          co_return 1;
        }
        window = SDL_CreateWindow("Dragon Age area walk", SDL_WINDOWPOS_CENTERED,
                                  SDL_WINDOWPOS_CENTERED, width, height, SDL_WINDOW_SHOWN);
      }
      const bool presenting = present_window != nullptr;
      std::printf("SDL video driver: %s\n", SDL_GetCurrentVideoDriver());
      // Character keys can be swallowed before they reach the key event: SDL enables
      // text input for the window, and under Wayland the compositor then routes letters
      // to the input method, so only arrows, modifiers and shortcuts arrive. Nothing
      // here types text, so switch text input off — that hands the keyboard back.
      if (std::getenv("DAO_TEXT_INPUT") == nullptr) {
        SDL_StopTextInput();
      }
      SDL_Renderer* renderer =
          presenting || window == nullptr
              ? nullptr
              : SDL_CreateRenderer(window, -1, shared_window != nullptr
                                                      ? SDL_RENDERER_SOFTWARE
                                                      : SDL_RENDERER_ACCELERATED);
      SDL_Texture* texture =
          renderer != nullptr
              ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
                                  SDL_TEXTUREACCESS_STREAMING, width, height)
              : nullptr;
      if (window == nullptr || (!presenting && (renderer == nullptr || texture == nullptr))) {
        std::cerr << "dao-area-view: SDL window setup failed: " << SDL_GetError() << '\n';
        // Release the Vulkan swapchain/surface before destroying its SDL window.
        gpu_backend.reset();
        if (texture != nullptr) SDL_DestroyTexture(texture);
        if (renderer != nullptr) SDL_DestroyRenderer(renderer);
        if (window != nullptr && owns_sdl_window) SDL_DestroyWindow(window);
        if (owns_sdl_window) SDL_Quit();
        co_return 1;
      }

      double player_x = player_start[0];
      double player_y = player_start[1];
      double player_z = player_start[2];
      double player_yaw = spawn_yaw;
      bool player_moving = false;
      // The original game jogs by default; Keypad / toggles between walk and jog.
      bool jogging = true;
      double cam_yaw = yaw_angle;
      double cam_pitch = pitch_angle;
      // Free-fly state: the camera detaches from the player and moves along its
      // own view direction. ``orbit_eye`` gives the initial pose so ``--fly``
      // starts where the walking camera would be.
      std::array<double, 3> fly_eye = orbit_eye(
          {player_x, player_z + 1.5, -player_y}, cam_yaw, cam_pitch,
          std::max(2.0, static_cast<double>(distance)));
      // The viewer starts in the free camera: walking needs a walkable nav cell
      // and a silently refused step looks like broken input. ``F`` still toggles,
      // and ``--walk`` starts on foot.
      bool fly_mode = !walk_camera;
      bool noclip = debug_options && debug_noclip;
      if (noclip) {
        fly_mode = false;
      }
      if (debug_options) {
        std::printf("debug controls: N toggles noclip (fly through objects)\n");
        std::fflush(stdout);
      }
      double fly_speed = 8.0;
      bool up = false;
      bool down = false;
      bool boost = false;
      bool mouse_look = false;
      bool forward = false;
      bool backward = false;
      bool strafe_left = false;
      bool strafe_right = false;
      // Turning is driven by held state, not by key-repeat events: rotation used
      // to advance only on OS auto-repeat, so pressing any other key stole the
      // repeat and the camera stopped.
      bool turn_left = false;
      bool turn_right = false;
      bool tilt_up = false;
      bool tilt_down = false;
      bool running = true;
      int frame = 0;
      bool dialogue_cut_active = false;
      bool dialogue_cut_ended = false;
      bool dialogue_camera_active = false;
      // Walk-mode hover target (FloatyStats on the creature under the cursor);
      // right mouse button starts this creature's conversation.
      const AreaObject* hovered_creature = nullptr;
      const AreaObject* last_debug_hovered = nullptr;
      double dialogue_cut_duration = 0.0;
      bool cut_playback = cut_requested && cut_scene_data.has_value();
      double cut_play_time = cut_time;
      std::set<std::pair<std::size_t, std::size_t>> cut_voice_triggered;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
      std::unique_ptr<VoiceAudioOutput> cut_audio;
      std::map<std::string, std::vector<std::int16_t>> cut_voice_pcm;
      if (cut_playback) {
        cut_audio = std::make_unique<VoiceAudioOutput>();
        if (!cut_audio->open()) {
          std::printf("cut audio: no audio device, continuing silent\n");
          std::fflush(stdout);
          cut_audio.reset();
        } else {
          std::printf("cut audio: SDL output 48000 Hz stereo, voice decode libavcodec\n");
          std::fflush(stdout);
        }
      }
      if (cut_playback) {
        for (std::size_t actor_index = 0; actor_index < cut_scene_data->actors.size(); ++actor_index) {
          const auto& actor = cut_scene_data->actors[actor_index];
          for (std::size_t track_index = 0; track_index < actor.tracks.size(); ++track_index) {
            const auto& track = actor.tracks[track_index];
            if (track.type_id != 23 || track.no_vo_in_game != 0 || track.strref == 0) {
              continue;
            }
            const auto [group, offset] = facial_group(track);
            if (!group.empty() && track.start + offset <= cut_play_time) {
              cut_voice_triggered.emplace(actor_index, track_index);
            }
          }
        }
        std::printf("cut playback: '%.1fs' loop, Esc quits, subtitles %s\n",
                    cut_scene_data->duration, cut_subtitles ? "on" : "off (--cut-subtitles)");
        std::fflush(stdout);
      }
#else
      (void)cut_voice_triggered;
#endif
      HudMeshes hud_meshes;
      HudMeshes cut_play_subtitles;
      HudMeshes cut_play_fade;
      HudMeshes cut_play_hud;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
      CutMovieOverlay cut_movie_overlay;
#endif
      int cut_play_last_line = 0;
      // Separate meshes: the dialogue box clears the buffers it draws into, and the
      // backends rasterise after the whole frame is recorded, so sharing them erased the
      // status HUD.
      HudMeshes dialogue_meshes;
      HudMeshes hover_meshes;
      Dialogue dialogue;
      std::map<std::string, std::string> dialogue_name_cache;
      TalkTexts talk_texts;
      bool talk_texts_loaded = false;
      const auto load_texts = [&]() -> const TalkTexts& {
        if (!talk_texts_loaded) {
          std::printf("talk: loading talk tables\n");
          std::fflush(stdout);
          talk_texts = load_talk_tables(root);
          talk_texts_loaded = true;
          std::printf("talk: %zu strings\n", talk_texts.size());
          std::fflush(stdout);
        }
        return talk_texts;
      };
      // A conversation line can carry its own cut scene: an embedded ``CUT ``
      // struct in the .dlg line (the common case) or a ``CUTR`` resref naming
      // <resref>.cut. The game plays it with the authored stage camera and
      // actor animation, then returns to the dialogue line. Reuse the cut
      // playback state/lambdas so walk dialogue gets the same camera, poses,
      // FaceFX and voice as ``--cut``.
      // Conversation.as subtitle state: SubtitlesLevel 0 hides a voiced NPC line
      // (MainTextContainer hidden, m_bDoCallback=true); when the line finishes and
      // replies exist, OnNPCLineFinished schedules UpdateMainTextImpl after 5000 ms.
      bool dialogue_line_has_vo = false;
      bool dialogue_line_finished = false;
      bool dialogue_callback_pending = false;
      double dialogue_reveal_at = -1.0;
      double dialogue_ui_time = 0.0;
      const auto end_dialogue_cut = [&]() {
        if (!dialogue_cut_active) {
          return;
        }
        dialogue_cut_active = false;
        dialogue_cut_ended = false;
        cut_playback = false;
        cut_requested = false;
        suppress_player_body = false;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
        if (cut_audio) {
          cut_audio->stop();
        }
#endif
        // CutscenePlayer::~CutscenePlayer applies FinalPos/FinalOri (transformed
        // by the line stage placement) to every bound non-placeable creature
        // when the line cut is destroyed.  The Human Noble Duncan line cut
        // (25781_m.cut on stage bhn100st_intro) moves father/Howe/guards/Duncan
        // to the hall positions; apply them to ARE rows and live bodies now so
        // later lines, walking and saves see the updated world state.
        if (cut_scene_data.has_value()) {
          const auto& ending_scene = *cut_scene_data;
          const auto ending_placement = cut_stage_placement;
          std::size_t final_applied = 0;
          bool player_moved = false;
          for (auto& body : animated_actors) {
            if (!body || body->cut_actor_index < 0 || body->cut_static_model ||
                body->cut_weapon_model) {
              continue;
            }
            if (static_cast<std::size_t>(body->cut_actor_index) >=
                ending_scene.actors.size()) {
              continue;
            }
            const auto& actor = ending_scene.actors[static_cast<std::size_t>(
                body->cut_actor_index)];
            const std::string wanted_tag = lower_text(body->source_tag);
            if (wanted_tag.empty()) {
              continue;
            }
            if (wanted_tag == "player") {
              const auto rotated =
                  rotate_vector(ending_placement.orientation, actor.final_pos);
              player_x = ending_placement.position[0] + rotated[0];
              player_y = ending_placement.position[1] + rotated[1];
              player_z = ending_placement.position[2] + rotated[2];
              const auto orientation =
                  quat_mul_xyzw(ending_placement.orientation, actor.final_ori);
              player_yaw = std::atan2(
                  2.0 * (orientation[3] * orientation[2] + orientation[0] * orientation[1]),
                  1.0 - 2.0 * (orientation[2] * orientation[2] +
                               orientation[1] * orientation[1]));
              body->home_world = Mat4::multiply(
                  y_up_to_z_up(),
                  dao::render::placement_matrix({player_x, player_y, player_z},
                                                orientation));
              player_moved = true;
              ++final_applied;
              std::printf("dialog cut-final: %s -> PLAYER pos=(%.2f, %.2f, %.2f)\n",
                          actor.tag.c_str(), player_x, player_y, player_z);
              continue;
            }
            for (auto& object : area.objects) {
              if (object.kind != "creature" || !object.tag.has_value() ||
                  lower_text(*object.tag) != wanted_tag) {
                continue;
              }
              const auto rotated =
                  rotate_vector(ending_placement.orientation, actor.final_pos);
              object.position = {ending_placement.position[0] + rotated[0],
                                 ending_placement.position[1] + rotated[1],
                                 ending_placement.position[2] + rotated[2]};
              object.orientation =
                  quat_mul_xyzw(ending_placement.orientation, actor.final_ori);
              body->home_world = Mat4::multiply(
                  y_up_to_z_up(),
                  dao::render::placement_matrix(object.position, object.orientation));
              ++final_applied;
              std::printf("dialog cut-final: %s -> %s pos=(%.2f, %.2f, %.2f)\n",
                          actor.tag.c_str(), wanted_tag.c_str(), object.position[0],
                          object.position[1], object.position[2]);
              break;
            }
          }
          if (player_moved) {
            // The walking capsule must move with the player: otherwise the
            // first movement tick sweeps from the pre-cut location and
            // overwrites player_x/y/z back to where the cutscene started.
            if (walk_body && walk_body->character) {
              walk_body->character->set_position({player_x, player_y, player_z});
              walk_body->settle(20);
              player_z = walk_body->character->position()[2];
              std::printf("dialog cut-final: player capsule at (%.2f, %.2f, %.2f)\n",
                          player_x, player_y, player_z);
            }
          }
          if (final_applied > 0) {
            std::printf("dialog cut-final: applied %zu placements\n", final_applied);
            std::fflush(stdout);
          }
        }
        for (auto& body : animated_actors) {
          if (!body) {
            continue;
          }
          body->cut_actor_index = -1;
          body->cut_actor_tag.clear();
          body->cut_layers.clear();
          body->use_cut_layers = false;
          body->cut_actor_visible =
              body->source_tag != "PLAYER" &&
              preloaded_role_tags.count(lower_text(body->source_tag)) == 0;
          body->world = body->home_world;
          body->face_pose.clear();
          body->face_level = 0;
          body->face_bindings.clear();
          body->face_blueprint = nullptr;
          if (body->clip != nullptr) {
            body->set_animation_time(body->ambient_base_time);
            body->advance_animation(0.0);
          }
        }
        if (dialogue_rigid_models_added) {
          for (const std::size_t door_index : dialogue_hidden_door_indices) {
            if (door_index < doors.size()) {
              doors[door_index].hidden = false;
            }
          }
          if (cut_rigid_models.size() > dialogue_rigid_model_base) {
            cut_rigid_models.resize(dialogue_rigid_model_base);
          }
          dialogue_hidden_door_indices.clear();
          dialogue_rigid_models_added = false;
        }
        cut_scene_data.reset();
        cut_stage_data.reset();
        cut_sample.reset();
        cut_has_stage = false;
        cut_actor_by_tag.clear();
        cut_actor_by_suffix.clear();
        cut_cub_nodes.clear();
        cut_actor_heights.clear();
        cut_voice_triggered.clear();
        cut_play_last_line = 0;
        cut_play_time = 0.0;
        cut_time = 0.0;
        dialogue_cut_duration = 0.0;
      };
      const auto maybe_start_dialogue_cut = [&]() {
        if (dialogue_cut_active || !dialogue.active()) {
          return;
        }
        const std::uint32_t node = dialogue.session->node();
        if (node >= dialogue.file.lines.size()) {
          return;
        }
        const auto& line = dialogue.file.lines[node];
        if (line.cut_kind.empty()) {
          return;
        }
        std::optional<dao::world::CutScene> scene;
        std::string cut_label;
        try {
          if (line.cut_kind == "embedded" && line.cut_struct) {
            cut_label = dialogue.title + ":line" + std::to_string(node);
            scene = dao::world::parse_cut_structure(*line.cut_struct, cut_label);
          } else if (line.cut_kind == "resref" && !line.cut_resref.empty()) {
            std::string entry = line.cut_resref;
            if (entry.size() < 4 || entry.substr(entry.size() - 4) != ".cut") {
              entry += ".cut";
            }
            cut_label = entry;
            const auto resolution = manager.resolve(entry);
            if (resolution.missing()) {
              std::printf("dialog cut: missing %s for %s line %u\n", entry.c_str(),
                          dialogue.title.c_str(), node);
              std::fflush(stdout);
              return;
            }
            if (resolution.winner->version && *resolution.winner->version == "V2.2") {
              std::printf("dialog cut: %s is protected V2.2 content, skipped\n", entry.c_str());
              std::fflush(stdout);
              return;
            }
            scene = dao::world::parse_cut(manager.read_resolution(resolution),
                                          resolution.winner->name);
          }
        } catch (const std::exception& error) {
          std::printf("dialog cut: %s line %u not loaded: %s\n", dialogue.title.c_str(), node,
                      error.what());
          std::fflush(stdout);
          return;
        }
        if (!scene.has_value()) {
          return;
        }
        if (!scene->area.empty() && !area_name.empty() &&
            lower_text(scene->area) != lower_text(area_name)) {
          std::printf("dialog cut: %s targets area %s, current area %s; skipping\n",
                      cut_label.c_str(), scene->area.c_str(), area_name.c_str());
          std::fflush(stdout);
          return;
        }
        cut_scene_data = std::move(*scene);
        active_cut_name = cut_label;
        const auto& loaded = *cut_scene_data;
        const std::string area_for_stage = loaded.area.empty() ? area_name : loaded.area;
        // GameModeDialog calls CutscenePlayer::SetStageByTag(GetLineStageName(line)),
        // and SetStageByTag starts with:
        //   if (g_clientExoApp != 0 && !stageResRef.empty() && tag.size() != 0)
        // With a cut that has no StageResRef (cut.stage empty) the call returns
        // immediately: stagePosition/stageOrientation stay identity and the
        // stage template is not loaded. Such cuts carry world-space actor and
        // camera coordinates (e.g. dog00cr_main line 200 / 25693_m.cut, whose
        // line stage_name is zz2p_100_dog but cut stage is empty); applying the
        // line's area stage placement to them moved the whole cut off-map.
        const bool stage_by_tag = !loaded.stage.empty() && !line.stage_name.empty();
        cut_stage_placement = dao::world::StagePlacement{};
        if (stage_by_tag) {
          if (line.stage_at_current_location) {
            // CutscenePlayer::SetStageByTag with stageAtCurrentLocation: place the
            // stage at the speaking participant's position, facing away from the
            // party leader (direction = leader - speaker; Vector3::ToAngle).
            std::string speaker = lower_text(line.speaker);
            if (speaker.empty() || speaker == "owner") {
              speaker = lower_text(dialogue.owner_tag);
            }
            std::optional<std::array<double, 3>> speaker_pos;
            if (speaker == "player") {
              speaker_pos = std::array<double, 3>{player_x, player_y, player_z};
            } else {
              for (const auto* object : creatures) {
                if (lower_text(object->tag.value_or("")) == speaker) {
                  speaker_pos = object->position;
                  break;
                }
              }
            }
            if (!speaker_pos.has_value()) {
              std::printf("dialog cut: %s line %u speaker '%s' not in area; skipping\n",
                          dialogue.title.c_str(), node, line.speaker.c_str());
              std::fflush(stdout);
              cut_scene_data.reset();
              return;
            }
            double dir_x = player_x - (*speaker_pos)[0];
            double dir_y = player_y - (*speaker_pos)[1];
            const double length = std::hypot(dir_x, dir_y);
            if (length > 1.0e-6) {
              dir_x /= length;
              dir_y /= length;
            } else {
              dir_x = 0.0;
              dir_y = 1.0;
            }
            const double angle = std::atan2(-dir_x, dir_y);
            cut_stage_placement.position = *speaker_pos;
            cut_stage_placement.orientation = {0.0, 0.0, std::sin(angle * 0.5),
                                               std::cos(angle * 0.5)};
            cut_stage_placement.name = line.stage_name;
          } else {
            cut_stage_placement =
                dao::world::stage_world_placement(manager, area_for_stage, line.stage_name);
            if (cut_stage_placement.name.empty()) {
              std::printf("dialog cut: stage '%s' is not placed in area %s; skipping %s line %u\n",
                          line.stage_name.c_str(), area_for_stage.c_str(), dialogue.title.c_str(),
                          node);
              std::fflush(stdout);
              cut_scene_data.reset();
              return;
            }
          }
        }
        if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
          std::fprintf(stderr,
                       "dialog cut area='%s' current='%s' stage='%s' line_stage='%s' "
                       "at_location=%d placement='%s' (%.3f,%.3f,%.3f)\n",
                       loaded.area.c_str(), area_name.c_str(), loaded.stage.c_str(),
                       line.stage_name.c_str(), line.stage_at_current_location ? 1 : 0,
                       cut_stage_placement.name.c_str(), cut_stage_placement.position[0],
                       cut_stage_placement.position[1], cut_stage_placement.position[2]);
        }
        cut_has_stage = false;
        cut_stage_data.reset();
        if (stage_by_tag) {
          dao::world::Stage stage;
          if (dao::world::load_stage(manager, loaded.stage, stage)) {
            cut_has_stage = true;
            cut_stage_data = std::move(stage);
          }
        }
        cut_cub_nodes.clear();
        if (!loaded.cub.empty()) {
          std::string cub_entry = loaded.cub;
          if (cub_entry.size() < 4 ||
              (cub_entry.substr(cub_entry.size() - 4) != ".cub" &&
               cub_entry.substr(cub_entry.size() - 4) != ".dlb")) {
            cub_entry += ".cub";
          }
          const auto cub_resolution = manager.resolve(cub_entry);
          if (!cub_resolution.missing()) {
            try {
              const auto tree = dao::world::parse_cub(manager.read_resolution(cub_resolution),
                                                      cub_resolution.winner->name);
              for (const auto& cub_node : tree.nodes) {
                cut_cub_nodes.emplace(lower_text(cub_node.name), cub_node);
              }
            } catch (const std::exception&) {
            }
          }
        }
        cut_actor_heights.assign(loaded.actors.size(), 1.75);
        cut_sample = dao::world::sample_playback(
            loaded, 0.0, cut_has_stage ? &*cut_stage_data : nullptr, cut_stage_placement,
            cut_ground_height, cut_actor_height, conversation_turn_offset);
        cut_actor_by_tag.clear();
        cut_actor_by_suffix.clear();
        cut_actor_tag_cursor.clear();
        cut_actor_suffix_cursor.clear();
        for (std::size_t index = 0; index < cut_sample->actors.size(); ++index) {
          const auto& actor = cut_sample->actors[index];
          cut_actor_by_tag[lower_text(actor.tag)].push_back(index);
          const auto colon = actor.tag.find(':');
          if (colon != std::string::npos) {
            cut_actor_by_suffix[lower_text(actor.tag.substr(colon + 1))].push_back(index);
          }
        }
        std::map<std::string, ActorBody*> bodies_by_tag;
        for (auto& body : animated_actors) {
          if (!body) {
            continue;
          }
          body->cut_actor_index = -1;
          body->cut_actor_tag.clear();
          body->cut_layers.clear();
          body->use_cut_layers = false;
          body->cut_actor_visible =
              body->source_tag != "PLAYER" &&
              preloaded_role_tags.count(lower_text(body->source_tag)) == 0;
          body->world = body->home_world;
          body->face_pose.clear();
          body->face_level = 0;
          body->face_bindings.clear();
          body->face_blueprint = nullptr;
          const std::string tag = lower_text(body->source_tag);
          if (!tag.empty()) {
            bodies_by_tag.emplace(tag, body.get());
          }
        }
        if (dialogue_rigid_models_added) {
          for (const std::size_t door_index : dialogue_hidden_door_indices) {
            if (door_index < doors.size()) {
              doors[door_index].hidden = false;
            }
          }
          if (cut_rigid_models.size() > dialogue_rigid_model_base) {
            cut_rigid_models.resize(dialogue_rigid_model_base);
          }
          dialogue_hidden_door_indices.clear();
          dialogue_rigid_models_added = false;
        }
        dialogue_rigid_model_base = cut_rigid_models.size();
        dialogue_hidden_door_indices.clear();
        continue_cut_lookat_to_next_line();
        const std::string owner_tag = lower_text(dialogue.owner_tag);
        const auto find_body = [&](const std::string& tag) -> ActorBody* {
          const auto it = bodies_by_tag.find(lower_text(tag));
          return it == bodies_by_tag.end() ? nullptr : it->second;
        };
        std::size_t bound = 0;
        for (std::size_t index = 0; index < loaded.actors.size(); ++index) {
          const auto& actor = loaded.actors[index];
          const std::string tag = lower_text(actor.tag);
          const std::string mapping = lower_text(actor.mapping_tag);
          ActorBody* body = nullptr;
          if (mapping == "owner" || tag == "owner" || tag.rfind("owner:", 0) == 0 ||
              tag.rfind("owner_", 0) == 0) {
            body = find_body(owner_tag);
          }
          if (body == nullptr &&
              (mapping == "player" || tag == "player" || tag.rfind("player", 0) == 0 ||
               tag.rfind("henchman:player", 0) == 0)) {
            body = find_body("PLAYER");
          }
          if (body == nullptr && !mapping.empty() && mapping != "owner" && mapping != "player") {
            body = find_body(mapping);
          }
          if (body == nullptr) {
            body = find_body(tag);
          }
          if (body == nullptr) {
            const auto colon = tag.find(':');
            if (colon != std::string::npos) {
              body = find_body(tag.substr(colon + 1));
            }
          }
          if (body == nullptr && !actor.creature.empty()) {
            body = find_body(actor.creature);
          }
          if (body == nullptr) {
            continue;
          }
          body->cut_actor_index = static_cast<int>(index);
          body->cut_actor_tag = actor.tag;
          body->cut_actor_visible = true;
          if (!body->facial_blueprint_name.empty() && body->skeleton != nullptr) {
            if (const auto* blueprint = face_blueprint_for(body->facial_blueprint_name)) {
              bind_face_rig(*body, *blueprint);
            }
          }
          ++bound;
        }
        // Dialogue line cuts also contain cut-only static model actors (e.g.
        // bhn000ip_door_double / PLC_DbFerDrB_01_0 in bhn100cs_intro inside the
        // Teyrn Bryce conversation). Build their cut-animated leaves like the
        // standalone --cut path and hide the matching ARE door for this line.
        for (std::size_t index = 0; index < loaded.actors.size(); ++index) {
          const auto& actor = loaded.actors[index];
          std::string model_template = trim_nul(actor.template_name);
          while (!model_template.empty() &&
                 (model_template.back() == ' ' || model_template.back() == '\0')) {
            model_template.pop_back();
          }
          if (model_template.empty() || model_template == "tools_null") {
            continue;
          }
          if (model_template.size() > 4 &&
              lower_text(model_template.substr(model_template.size() - 4)) == ".utc") {
            continue;
          }
          const auto hierarchy_resolution = manager.resolve(model_template + ".mmh");
          if (hierarchy_resolution.missing()) {
            continue;
          }
          try {
            const auto hierarchy_bytes = manager.read_resolution(hierarchy_resolution);
            auto hierarchy =
                dao::world::parse_mmh(hierarchy_bytes, model_template + ".mmh");
            if (hierarchy.bone_count != 0) {
              continue;
            }
            const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
            if (mesh_resolution.missing()) {
              continue;
            }
            const auto mesh_bytes = manager.read_resolution(mesh_resolution);
            auto mesh = dao::world::parse_msh(mesh_bytes, hierarchy.mesh_name);
            auto model = dao::world::build_render_model(mesh, hierarchy);
            apply_submesh_node_transforms(model, hierarchy);
            bool rigid_animated = false;
            for (const auto& cut_track : actor.tracks) {
              if (cut_track.type_id != 4 || cut_track.clip.empty() || rigid_animated) {
                continue;
              }
              const auto* anim = resolve_cut_clip_anim(cut_track.clip);
              if (anim == nullptr) {
                continue;
              }
              for (const auto& channel : anim->channels) {
                if (!channel.rotation) {
                  continue;
                }
                const std::string node =
                    lower_text(dao::world::channel_node_name(channel.name));
                for (const auto& submesh : hierarchy.submeshes) {
                  if (lower_text(submesh.name) == node) {
                    rigid_animated = true;
                    break;
                  }
                }
                if (rigid_animated) {
                  break;
                }
              }
            }
            if (!rigid_animated) {
              continue;
            }
            DoorBody cut_door;
            std::string actor_tag = trim_nul(actor.tag);
            while (!actor_tag.empty() &&
                   (actor_tag.back() == ' ' || actor_tag.back() == '\0')) {
              actor_tag.pop_back();
            }
            cut_door.tag = actor_tag;
            cut_door.mesh_name = model_template;
            cut_door.cut_animated = true;
            cut_door.cut_actor_slot = static_cast<int>(index);
            for (const auto& submesh : model.submeshes) {
              DoorBody::Leaf leaf;
              leaf.mesh.vertices.reserve(submesh.vertices.size());
              for (const auto& vertex : submesh.vertices) {
                dao::render::Vertex converted;
                converted.px = vertex.px;
                converted.py = vertex.py;
                converted.pz = vertex.pz;
                converted.nx = vertex.nx;
                converted.ny = vertex.ny;
                converted.nz = vertex.nz;
                converted.u = vertex.u;
                converted.v = vertex.v;
                leaf.mesh.vertices.push_back(converted);
              }
              leaf.mesh.indices = submesh.indices;
              static_cast<void>(load_diffuse(manager, submesh.material, leaf.texture,
                                             leaf.alpha_test, leaf.tint_class,
                                             leaf.tint_mask));
              const std::string lowered_name = lower_text(submesh.name);
              float hinge_x = 0.0F;
              for (const auto& node : hierarchy.submeshes) {
                if (lower_text(node.name) == lowered_name) {
                  hinge_x = node.translation[0];
                  break;
                }
              }
              leaf.hinge_x = hinge_x;
              leaf.channel = lowered_name;
              cut_door.leaves.push_back(std::move(leaf));
            }
            if (cut_door.leaves.empty()) {
              continue;
            }
            const std::string actor_tag_lower = lower_text(actor_tag);
            std::size_t hidden_doors = 0;
            for (std::size_t door_index = 0; door_index < doors.size(); ++door_index) {
              auto& door = doors[door_index];
              if (lower_text(door.tag) != actor_tag_lower) {
                continue;
              }
              if (!door.hidden) {
                door.hidden = true;
                dialogue_hidden_door_indices.push_back(door_index);
                ++hidden_doors;
              }
            }
            std::cout << "dialog cut animated model " << actor_tag
                      << " template=" << model_template << " leaves="
                      << cut_door.leaves.size() << " hidden_doors=" << hidden_doors << '\n';
            cut_rigid_models.push_back(std::move(cut_door));
            dialogue_rigid_models_added = true;
          } catch (const std::exception&) {
          }
        }
        // Embedded line cuts carry CutsceneRunTime (usually the spoken-line
        // length, e.g. 2.78 s). Only fall back to the last finite track end when
        // it is absent; track ends use a 1e10 sentinel (and camera shake tracks
        // may span 60 s), so those must not extend a dialogue line.
        double duration = 0.0;
        if (loaded.duration > 0.0 && loaded.duration < 1000.0) {
          duration = loaded.duration;
        } else {
          for (const auto& actor : loaded.actors) {
            for (const auto& track : actor.tracks) {
              if (track.end > 0.0 && track.end < 1000.0) {
                duration = std::max(duration, track.end + 0.25);
              }
            }
          }
        }
        if (duration <= 0.05) {
          duration = 5.0;
        }
        dialogue_cut_duration = duration;
        cut_play_time = 0.0;
        cut_time = 0.0;
        cut_voice_triggered.clear();
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
        cut_voice_pcm.clear();
#endif
        cut_play_last_line = 0;
        lookat_started = false;
        cut_playback = true;
        cut_requested = true;
        dialogue_cut_active = true;
        dialogue_cut_ended = false;
        dialogue_camera_active = false;
        suppress_player_body = true;
        cut_sample = dao::world::sample_playback(
            loaded, 0.0, cut_has_stage ? &*cut_stage_data : nullptr, cut_stage_placement,
            cut_ground_height, cut_actor_height, conversation_turn_offset);
        simulate_lookat_to(0.0);
        refresh_cut_bodies_final(*cut_sample, 0.0);
        if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
          std::fprintf(stderr,
                       "dialog cut camera=(%.2f,%.2f,%.2f) ori=(%.2f,%.2f,%.2f,%.2f) fov=%.1f "
                       "slots=%zu\n",
                       cut_sample->camera_position[0], cut_sample->camera_position[1],
                       cut_sample->camera_position[2], cut_sample->camera_orientation[0],
                       cut_sample->camera_orientation[1], cut_sample->camera_orientation[2],
                       cut_sample->camera_orientation[3], cut_sample->camera_fov,
                       cut_sample->actors.size());
          for (std::size_t ai = 0; ai < cut_sample->actors.size(); ++ai) {
            const auto& as = cut_sample->actors[ai];
            std::fprintf(stderr, "  cut slot %zu %s pos=(%.2f,%.2f,%.2f) pose=%s\n", ai,
                         as.tag.c_str(), as.position[0], as.position[1], as.position[2],
                         as.pose_clip.c_str());
          }
        }
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
        if (!cut_audio) {
          cut_audio = std::make_unique<VoiceAudioOutput>();
          if (!cut_audio->open()) {
            std::printf("dialog cut audio: no audio device, continuing silent\n");
            std::fflush(stdout);
            cut_audio.reset();
          }
        }
#endif
        bool line_has_vo = false;
        for (const auto& cut_actor : loaded.actors) {
          for (const auto& track : cut_actor.tracks) {
            if (track.type_id == 23 && track.no_vo_in_game == 0 && track.strref != 0 &&
                !track.vo_bank.empty()) {
              line_has_vo = true;
              break;
            }
          }
          if (line_has_vo) {
            break;
          }
        }
        dialogue_line_has_vo = line_has_vo;
        std::printf("dialog cut: %s line %u (%s) stage=%s cub=%s actors=%zu bound=%zu duration=%.2fs\n",
                    dialogue.title.c_str(), node, cut_label.c_str(), loaded.stage.c_str(),
                    loaded.cub.c_str(), loaded.actors.size(), bound, duration);
        std::fflush(stdout);
      };
      const auto dialogue_has_replies = [&]() -> bool {
        if (!dialogue.active()) {
          return false;
        }
        const std::size_t count = dialogue.session->choices().size();
        if (count == 0) {
          return false;
        }
        if (count == 1) {
          const auto texts = dialogue.session->choice_texts();
          return !texts.empty() && !texts[0].empty() && texts[0] != "(continue)";
        }
        return true;
      };
      const auto finish_dialogue_line = [&]() {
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
      };
      // GameModeDialog keeps the conversation camera live until the conversation
      // itself ends. A finished line cut is held on its last frame (CutscenePlayer
      // holdAtEnd=true) while replies are offered; the chosen reply is not shown as
      // a line (Conversation::Advance runs it and plays its child line); only a
      // reply with no children / Esc returns to free walking.
      const auto skip_dialogue_cut_to_end = [&]() {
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
      };
      const auto start_current_line_presentation = [&]() {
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
      };
      const auto close_conversation = [&]() {
        if (dialogue_cut_active) {
          end_dialogue_cut();
        }
        if (dialogue.open && dialogue.plot_state != nullptr) {
          apply_dialog_plot_action(dialogue, dialogue.file.end_plot_guid,
                                   dialogue.file.end_plot_flag,
                                   dialogue.file.end_plot_test,
                                   dialogue.file.end_script, "end action");
        }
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
      };
      // GameModeDialog::Update auto-continues when the finished line offers
      // exactly one empty reply (``offeredReplies.size() == 1 &&
      // !continueWaitsForClick && (reply == -1 || text empty) -> TakeReply(0)``),
      // and a line with no children auto-finishes through TakeReply(-1). A line
      // whose field 12216 (ConversationLineNoVOIngame) is set waits for the
      // Continue click instead.
      const auto current_line_auto_continues = [&]() -> bool {
        if (!dialogue.active()) {
          return false;
        }
        if (dialogue_cut_active && !dialogue_cut_ended) {
          return false;
        }
        const std::uint32_t node = dialogue.session->node();
        const bool no_vo_wait =
            node < dialogue.file.lines.size() && dialogue.file.lines[node].no_vo_in_game &&
            !dialogue_cut_active;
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
      };
      const auto drain_automatic_lines = [&]() {
        for (int guard = 0; guard < 64 && dialogue.active() && current_line_auto_continues();
             ++guard) {
          const bool continued = dialogue.session->advance();
          if (!continued || !dialogue.session->active()) {
            close_conversation();
            return;
          }
          report_line(dialogue);
          start_current_line_presentation();
        }
      };
      // GameModeDialog::PlaceDialogueCamera, reproduced from DAODecomp. It places
      // the camera 0.9 units from the speaker toward the controlled player (or
      // along the speaker facing vector when they coincide), rotated 15 degrees,
      // at the speaker's eye height, looking at the eyes. Returns
      // {camera_x, camera_y, camera_z, target_x, target_y, target_z, fov_degrees}
      // in area coordinates.
      const auto dialogue_camera_pose = [&]() -> std::array<double, 7> {
        const double fallback_fov = 40.0;
        std::array<double, 3> player_pos{player_x, player_y, player_z};
        if (!dialogue.active()) {
          return {player_pos[0] - std::sin(player_yaw) * 3.0, player_pos[1] - std::cos(player_yaw) * 3.0,
                  player_pos[2] + 1.75, player_pos[0], player_pos[1], player_pos[2] + 1.5,
                  fallback_fov};
        }
        const std::size_t node = dialogue.session->node();
        std::array<double, 3> obj_pos = player_pos;
        std::array<double, 3> forward{-std::sin(player_yaw), std::cos(player_yaw), 0.0};
        std::string speaker = "player";
        if (node < dialogue.file.lines.size()) {
          speaker = lower_text(dialogue.file.lines[node].speaker);
          if (speaker.empty() || speaker == "owner") {
            speaker = lower_text(dialogue.owner_tag);
          }
        }
        if (speaker != "player") {
          for (const auto* object : creatures) {
            if (lower_text(object->tag.value_or("")) != speaker) {
              continue;
            }
            obj_pos = object->position;
            const auto& q = object->orientation;
            forward = {2.0 * (q[0] * q[1] - q[3] * q[2]),
                       1.0 - 2.0 * (q[0] * q[0] + q[2] * q[2]),
                       2.0 * (q[2] * q[1] + q[0] * q[3])};
            const double length = std::sqrt(forward[0] * forward[0] + forward[1] * forward[1] +
                                            forward[2] * forward[2]);
            if (length > 1.0e-6) {
              forward[0] /= length;
              forward[1] /= length;
              forward[2] /= length;
            } else {
              forward = {0.0, 1.0, 0.0};
            }
            break;
          }
        }
        // Creature::EyesLocal: use the skeleton eye hook/model space eye when
        // available, otherwise the engine default height (1.75).
        std::array<double, 3> eye = {obj_pos[0], obj_pos[1], obj_pos[2] + 1.75};
        for (auto& body : animated_actors) {
          if (!body || lower_text(body->source_tag) != speaker) {
            continue;
          }
          std::optional<std::array<float, 3>> eye_model;
          if (body->has_eye_node) {
            eye_model = {static_cast<float>(body->eye_local[0]),
                         static_cast<float>(body->eye_local[1]),
                         static_cast<float>(body->eye_local[2])};
          } else if (body->skeleton != nullptr &&
                     body->cut_node_worlds.size() == body->skeleton->nodes.size()) {
            // Ambient bodies have no LookAt eye hook, but their posed skeleton
            // still carries the head/eye nodes; use the same eye attachment
            // nodes CCObject::GetModelEyePlacement resolves (hook order).
            static constexpr const char* kEyeNodes[] = {"eyelookat", "eyelookatbase",
                                                        "headbase", "head"};
            for (const char* wanted : kEyeNodes) {
              for (std::size_t node_index = 0; node_index < body->skeleton->nodes.size();
                   ++node_index) {
                if (lower_text(body->skeleton->nodes[node_index].name) != wanted) {
                  continue;
                }
                const auto& node_pose = body->cut_node_worlds[node_index];
                eye_model = {node_pose.m[12], node_pose.m[13], node_pose.m[14]};
                break;
              }
              if (eye_model.has_value()) {
                break;
              }
            }
          }
          if (eye_model.has_value()) {
            const std::array<float, 3> eye_render = transform_point(body->home_world, *eye_model);
            const std::array<double, 3> eye_area{eye_render[0], -eye_render[2], eye_render[1]};
            if (eye_area[2] > obj_pos[2] + 0.5 && eye_area[2] < obj_pos[2] + 2.6) {
              eye = eye_area;
            }
          }
          break;
        }
        const std::array<double, 3> eye_vec{eye[0] - obj_pos[0], eye[1] - obj_pos[1],
                                            eye[2] - obj_pos[2]};
        std::array<double, 3> offset{forward[0] * 0.9, forward[1] * 0.9, 0.0};
        // GetCameraPartner returns the controlled hero/creature (the player body
        // in walk mode). Stage the camera toward the partner from the speaker's
        // eye; a zero vector falls back to the speaker facing vector.
        double dx = player_x - obj_pos[0] - eye_vec[0];
        double dy = player_y - obj_pos[1] - eye_vec[1];
        double length = std::hypot(dx, dy);
        if (length > 1.0e-6) {
          offset = {dx / length * 0.9, dy / length * 0.9, 0.0};
        }
        constexpr double c15 = 0.9659258262890683;
        constexpr double s15 = 0.2588190451025207;
        const std::array<double, 3> planar{offset[0] * c15 - offset[1] * s15,
                                           offset[0] * s15 + offset[1] * c15, offset[2]};
        const std::array<double, 3> base{obj_pos[0] + eye_vec[0], obj_pos[1] + eye_vec[1],
                                         obj_pos[2] + eye_vec[2]};
        const std::array<double, 3> camera{base[0] + planar[0], base[1] + planar[1],
                                           base[2] + planar[2]};
        std::array<double, 3> look{eye_vec[0], eye_vec[1], eye_vec[2] - 0.06};
        look[0] += planar[0] * 0.00060915947 + planar[1] * 0.034899496;
        look[1] += planar[1] * 0.00060915947 - planar[0] * 0.034899496;
        const std::array<double, 3> target{obj_pos[0] + look[0], obj_pos[1] + look[1],
                                           obj_pos[2] + look[2]};
        if (std::getenv("DAO_DLG_CAM_DEBUG") != nullptr) {
          std::fprintf(stderr,
                       "dialog cam speaker='%s' obj=(%.2f,%.2f,%.2f) fwd=(%.2f,%.2f,%.2f) "
                       "player=(%.2f,%.2f,%.2f) eye=(%.2f,%.2f,%.2f) cam=(%.2f,%.2f,%.2f) "
                       "target=(%.2f,%.2f,%.2f)\n",
                       speaker.c_str(), obj_pos[0], obj_pos[1], obj_pos[2], forward[0],
                       forward[1], forward[2], player_x, player_y, player_z, eye[0], eye[1],
                       eye[2], camera[0], camera[1], camera[2], target[0], target[1], target[2]);
        }
        return {camera[0], camera[1], camera[2], target[0], target[1], target[2],
                fallback_fov};
      };
      // Starting a conversation needs the player's position, which the walk logic owns;
      // the lambda reads it at call time.
      const auto start_talk_after_begin = [&]() {
        cut_pose_states.clear();
        cut_line_pose_states.clear();
        dialogue.plot_state = plot_state.get();
        const TalkTexts& texts = load_texts();
        int requested_start_node = talk_start_node;
        if (requested_start_node == 0) {
          if (const char* start_node_env = std::getenv("DAO_TALK_NODE");
              start_node_env != nullptr) {
            requested_start_node = std::atoi(start_node_env);
          }
        }
        if (requested_start_node > 0 && dialogue.session != nullptr &&
            static_cast<std::size_t>(requested_start_node) < dialogue.file.lines.size()) {
          dialogue.session = std::make_unique<dao::content::DialogSession>(
              dialogue.file, texts, static_cast<std::uint32_t>(requested_start_node),
              dialogue.owner_tag, plot_flag_lookup,
              [&dialogue](std::uint32_t played_node) {
                apply_dialog_line_node(dialogue, played_node);
              });
        }
        // CCObject::nameAttribute comes from the placed creature's template LocName
        // (string ref into the merged talk table). Resolve it for the owner and for
        // every explicit speaker tag a line names, so stdout shows display names
        // (e.g. "Arl Howe") rather than internal tags/resrefs.
        dialogue.speaker_names.clear();
        if (!dialogue.owner_tag.empty() && !dialogue.owner_name.empty()) {
          dialogue.speaker_names[lower_text(dialogue.owner_tag)] = dialogue.owner_name;
        }
        if (!player_template.empty()) {
          const std::string player_name =
              resolve_template_display_name(manager, texts, player_template,
                                            dialogue_name_cache);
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
          const std::string name = resolve_template_display_name(
              manager, texts, template_resref, dialogue_name_cache);
          if (!name.empty()) {
            dialogue.speaker_names[key] = name;
          } else if (!found_object) {
            // GameModeDialog ShowLine: a speaker object that does not exist is labelled
            // "Missing - <tag>" rather than silently borrowing another name.
            dialogue.speaker_names[key] = "Missing - " + raw;
          }
        }
        std::printf("talk: %s (%zu nodes)\n", dialogue.title.c_str(),
                    dialogue.file.lines.size());
        std::fflush(stdout);
        report_line(dialogue);
        start_current_line_presentation();
        drain_automatic_lines();
      };
      // Right mouse button on a hovered creature (the original explore-mode
      // interaction) opens that exact creature's conversation, not just the nearest one.
      const auto start_talk_with = [&](const AreaObject& object,
                                       const std::string& conversation_override = {}) {
        std::string reason;
        if (!begin_dialogue(manager, load_texts(), object, dialogue, reason,
                            plot_flag_lookup, conversation_override)) {
          std::printf("talk: %s (%s)\n", object.tag.value_or("?").c_str(),
                      reason.empty() ? "no conversation" : reason.c_str());
          std::fflush(stdout);
          return false;
        }
        start_talk_after_begin();
        return true;
      };
      const auto start_talk = [&]() {
        const AreaObject* chosen = nullptr;
        if (begin_nearest_dialogue(manager, load_texts(), creatures, player_x, player_y,
                                   dialogue, &chosen, plot_flag_lookup)) {
          start_talk_after_begin();
        }
      };
      std::vector<std::string> pending_opening_talks = opening_talk_tags;
      const auto start_next_opening_talk = [&]() -> bool {
        while (!pending_opening_talks.empty()) {
          const std::string tag = pending_opening_talks.front();
          pending_opening_talks.erase(pending_opening_talks.begin());
          const AreaObject* opening_object = nullptr;
          for (const auto* candidate : creatures) {
            if (candidate != nullptr && candidate->tag.has_value() &&
                lower_text(*candidate->tag) == lower_text(tag)) {
              opening_object = candidate;
              break;
            }
          }
          if (opening_object != nullptr) {
            std::printf("opening talk: auto-starting %s\n", tag.c_str());
            std::fflush(stdout);
            start_talk_with(*opening_object);
            return true;
          }
          std::printf("opening talk: no creature tagged %s\n", tag.c_str());
          std::fflush(stdout);
        }
        return false;
      };
      start_next_opening_talk();
      auto last = std::chrono::steady_clock::now();
      // Milliseconds since an arbitrary origin; used for pacing and the stats line.
      const auto now_ms = [] {
        return std::chrono::duration<double, std::milli>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
      };
      // Frame pacing and timing. Without a cap the software path spins as fast as the CPU
      // allows (one core pegged, laptop hot) and there is no way to tell where the time
      // goes; with ``--present`` the swapchain's FIFO mode paces the loop instead.
      const bool stats_on = std::getenv("DAO_FRAME_STATS") != nullptr;
      if (presenting) {
        std::printf("presenting through Vulkan: vsync paces the loop\n");
      }
      double section_draw = 0.0;
      double section_resolve = 0.0;
      int stats_frames = 0;
      const int fps_cap = fps_arg >= 0 ? fps_arg : (presenting ? 0 : 60);
      double frame_begin = now_ms();
      const auto finish_frame = [&] {
        const double spent = now_ms() - frame_begin;
        const double budget = fps_cap > 0 ? 1000.0 / fps_cap : 0.0;
        if (fps_cap > 0 && spent < budget) {
          // Sleep the remainder instead of burning it in a spin.
          SDL_Delay(static_cast<Uint32>(std::ceil((budget - spent) * 0.9)));
        }
        if (stats_on) {
          ++stats_frames;
          if (stats_frames % 120 == 0) {
            std::printf(
                "frame %.2f ms (draw %.2f + resolve %.2f) ~%.0f fps  [budget %.0f]\n",
                spent, section_draw / 120.0, section_resolve / 120.0,
                spent > 0.0 ? 1000.0 / spent : 0.0, budget);
            std::fflush(stdout);
            section_draw = section_resolve = 0.0;
          }
        }
        frame_begin = now_ms();
      };
      std::printf("camera mode: %s (F toggles, WASD moves, Q/E down-up, KP/ walk-jog)\n",
                  noclip ? "noclip" : (fly_mode ? "fly" : "walk"));
      double travelled = 0.0;
      double blocked = 0.0;
      // The walking capsule over the area's collision; built on the first step on
      // foot so the free camera never pays for the physics world.
      std::vector<dao::world::TriggerVolume> trigger_volumes;
      std::vector<bool> trigger_inside;
      std::set<std::string> fired_talk_triggers;
      bool triggers_ready = false;
      std::set<std::size_t> door_object_indices;
      for (const auto& door : doors) {
        door_object_indices.insert(door.object_index);
      }
      auto attach_door_colliders = [&]() {
        if (!walk_body || !walk_body->world) {
          return;
        }
        for (auto& door : doors) {
          if (door.open || !door.collision_bodies.empty() ||
              door.collision.primitives.empty()) {
            continue;
          }
          door.collision_bodies = dao::physics::add_placeable_collision_bodies(
              *walk_body->world, door.collision, false);
        }
      };
      auto ensure_walk_body = [&]() {
        if (walk_body) {
          return;
        }
        // Rebuilding the Jolt world (e.g. leaving debug noclip) invalidates every
        // door collision body id from the old world. Clear them so a later door
        // open does not call remove_body with stale ids and crash the process.
        for (auto& door : doors) {
          door.collision_bodies.clear();
        }
        walk_body = build_walk_body(manager, area, area_env,
                                    {player_x, player_y, player_z}, &door_object_indices);
        walk_body->settle();
        attach_door_colliders();
        player_z = walk_body->position()[2];
        trigger_volumes = dao::world::read_trigger_volumes(area);
        trigger_inside.assign(trigger_volumes.size(), false);
        triggers_ready = true;
        if (std::getenv("DAO_WALK_DEBUG") != nullptr) {
          std::printf("walk: physics %s bodies %zu at (%.2f, %.2f, %.2f)\n",
                      walk_body->collisions ? "jolt" : "null",
                      walk_body->world->body_count(), player_x, player_y, player_z);
        }
      };
      // Built before the first frame so hover picking can ray-cast against the
      // same static world that the capsule walks in.
      ensure_walk_body();

      // ``DAO_SIM_INPUT`` injects synthetic input events into the real handler, so
      // the input path can be exercised without a keyboard: ``5:f:1,6:f:0`` for keys
      // and ``20:rmb:1,21:rmb:0`` for mouse buttons.
      // Synthetic input replay (DAO_SIM_INPUT) is parsed by viewer/input.cpp.
      const char* sim_script = std::getenv("DAO_SIM_INPUT");
      std::vector<SimInputEvent> simulated =
          sim_script != nullptr ? parse_sim_input(sim_script) : std::vector<SimInputEvent>{};

      const auto creature_ranks = la_read_gda(manager, "creatureranks.gda");
      std::map<std::string, int> hover_rank_cache;

      // In-game pause / save / load / exit menu. The overlay is rendered on
      // the CPU as straight-alpha RGBA and drawn through the backend as one
      // full-screen alpha-blended quad, so it works in software and Vulkan
      // presenting mode alike.
      const std::filesystem::path menu_art = menu_art_directory();
      dao::ui::SaveMenuRenderer save_menu_renderer(menu_art);
      dao::ui::GameMenuRenderer game_menu_renderer(menu_art);
      dao::ui::SaveMenuState save_menu_state;
      dao::ui::GameMenuState game_menu;
      std::vector<std::uint8_t> ui_canvas(static_cast<std::size_t>(width) * height * 4, 0);
      // One persistent overlay texture: backends cache uploads by address, so
      // allocating a fresh Texture per redraw hit stale cache entries (flicker)
      // or leaked a VkImage every frame (frametime spikes).  Render straight
      // into its rgba buffer and bump revision to trigger a re-upload.
      dao::render::Texture ui_texture;
      ui_texture.width = width;
      ui_texture.height = height;
      ui_texture.rgba = ui_canvas;
      ui_texture.mipmaps = false;
      bool ui_texture_ready = false;
      dao::render::MeshData ui_mesh;
      {
        const float positions[4][2] = {{-1.0F, 1.0F}, {1.0F, 1.0F}, {-1.0F, -1.0F},
                                       {1.0F, -1.0F}};
        const float uvs[4][2] = {{0.0F, 0.0F}, {1.0F, 0.0F}, {0.0F, 1.0F}, {1.0F, 1.0F}};
        for (int index = 0; index < 4; ++index) {
          dao::render::Vertex vertex;
          vertex.px = positions[index][0];
          vertex.py = positions[index][1];
          vertex.pz = 0.0F;
          vertex.nz = 1.0F;
          vertex.u = uvs[index][0];
          vertex.v = uvs[index][1];
          ui_mesh.vertices.push_back(vertex);
        }
        ui_mesh.indices = {0, 1, 2, 2, 1, 3};
      }
      bool ui_dirty = false;
      double ui_time_seconds = 0.0;
      double saving_remaining = 0.0;
      double elapsed_play_seconds = 0.0;
      int last_caret_phase = -1;
      int last_menu_mouse_x = -1;
      int last_menu_mouse_y = -1;
      Uint32 last_save_click_ticks = 0;
      std::size_t last_save_click_index = static_cast<std::size_t>(-1);
      const bool menu_debug = std::getenv("DAO_MENU_DEBUG") != nullptr;
      Uint32 menu_input_epoch = 0;
      const auto reset_menu_input = [&]() {
        // Drop any input buffered before a menu transition (keeps held/repeated
        // keys and old clicks from replaying into the new screen), and remember
        // the current pointer so hover only reacts after real movement.
        SDL_FlushEvents(SDL_KEYDOWN, SDL_MOUSEBUTTONUP);
        menu_input_epoch = SDL_GetTicks();
        last_menu_mouse_x = -100000;
        last_menu_mouse_y = -100000;
        last_save_click_ticks = 0;
        last_save_click_index = static_cast<std::size_t>(-1);
      };
      std::string pending_save_slot;
      bool pending_save_new = false;
      bool ui_text_input_started = false;
      const std::string current_character_folder =
          !load_save_path.empty()
              ? character_folder_from_save_path(load_save_path)
              : (character_folder.empty() ? std::string("Hero") : character_folder);
      const std::string current_character_name = [&]() {
        if (loaded_save && loaded_save->metadata &&
            !loaded_save->metadata->name.empty()) {
          return loaded_save->metadata->name;
        }
        if (loaded_save && !loaded_save->player.name.empty()) {
          return loaded_save->player.name;
        }
        return current_character_folder;
      }();
      const auto current_area_display_name = [&]() -> std::string {
        if (loaded_save && loaded_save->metadata &&
            !loaded_save->metadata->area_name.empty()) {
          return loaded_save->metadata->area_name;
        }
        // A New Game has no loaded save metadata; the save-name default is
        // ExternalCommands.GetValue("Area.Name"), i.e. the ARE root Name
        // locstring resolved from the merged talk table (CCArea.cpp:2843).
        if (!area_name.empty()) {
          try {
            const auto resolution = manager.resolve(area_name + ".are");
            if (!resolution.missing() && resolution.winner.has_value()) {
              const auto payload = manager.read_resolution(resolution);
              const auto document = dao::gff3::parse_gff3(
                  std::as_bytes(std::span(payload)), resolution.winner->name);
              if (document.root != nullptr) {
                if (const auto* field = document.root->find("Name");
                    field != nullptr &&
                    std::holds_alternative<dao::gff3::LocString>(field->value.storage)) {
                  const auto name = resolve_locstring_display(
                      std::get<dao::gff3::LocString>(field->value.storage), load_texts());
                  if (!name.empty()) {
                    return name;
                  }
                }
              }
            }
          } catch (const std::exception&) {
            // Missing/unreadable area template: keep the raw area resource.
          }
        }
        return area_name;
      };
      const auto current_time_played = [&]() -> std::uint32_t {
        const auto base = loaded_save && loaded_save->metadata
                              ? static_cast<double>(loaded_save->metadata->time_played)
                              : 0.0;
        return static_cast<std::uint32_t>(std::max(0.0, base + elapsed_play_seconds));
      };
      const auto localize_menu = [&](std::uint32_t strref,
                                     std::string_view fallback) -> std::string {
        const TalkTexts& texts = load_texts();
        const auto found = texts.find(strref);
        if (found != texts.end()) {
          std::string cleaned = found->second;
          while (!cleaned.empty() &&
                 (cleaned.back() == '\0' || cleaned.back() == '\r' || cleaned.back() == '\n')) {
            cleaned.pop_back();
          }
          if (!cleaned.empty()) {
            return cleaned;
          }
        }
        return std::string(fallback);
      };
      // Warm the talk-table lookup, FreeType glyph atlases and baked chrome
      // before gameplay starts so the first Esc press doesn't hitch while the
      // input queue is live.
      {
        dao::ui::GameMenuState warm_state;
        warm_state.open_pause();
        dao::ui::SaveMenuState warm_save_state;
        game_menu_renderer.render(ui_canvas, width, height, warm_state, warm_save_state,
                                  save_menu_renderer, localize_menu);
        std::fill(ui_canvas.begin(), ui_canvas.end(), std::uint8_t{0});
      }
      const auto redraw_ui_overlay = [&]() {
        const auto redraw_started = std::chrono::steady_clock::now();
        game_menu.time_seconds = ui_time_seconds;
        game_menu_renderer.render(ui_texture.rgba, width, height, game_menu, save_menu_state,
                                  save_menu_renderer, localize_menu);
        ++ui_texture.revision;
        ui_texture_ready = true;
        ui_dirty = false;
        last_caret_phase = static_cast<int>(ui_time_seconds * 2.0);
        if (menu_debug) {
          int window_width = width;
          int window_height = height;
          if (window != nullptr) {
            SDL_GetWindowSize(window, &window_width, &window_height);
          }
          const double redraw_ms =
              std::chrono::duration<double, std::milli>(
                  std::chrono::steady_clock::now() - redraw_started)
                  .count();
          std::printf("menu-debug: redraw screen=%d focus=%d window=%dx%d render=%dx%d %.1f ms\n",
                      static_cast<int>(game_menu.screen), game_menu.pause_focus,
                      window_width, window_height, width, height, redraw_ms);
          std::fflush(stdout);
        }
      };
      const auto draw_ui_overlay = [&]() {
        if (!game_menu.active() || !ui_texture_ready) {
          return;
        }
        dao::render::DrawItem item;
        item.mesh = &ui_mesh;
        item.texture = &ui_texture;
        item.lit = false;
        item.blend = dao::render::Blend::Alpha;
        item.depth_test = false;
        item.tint[0] = 1.0F;
        item.tint[1] = 1.0F;
        item.tint[2] = 1.0F;
        item.tint[3] = 1.0F;
        backend.draw(item);
      };
      const auto stop_ui_text_input = [&]() {
        if (ui_text_input_started) {
          SDL_StopTextInput();
          ui_text_input_started = false;
        }
      };
      const auto build_save_game = [&]() -> std::optional<dao::content::SaveGame> {
        dao::content::SaveGame output;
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
        const std::int32_t class_id =
            hero_class == "mage" ? 3 : (hero_class == "rogue" ? 2 : 1);
        if (loaded_save) {
          output = *loaded_save;
        } else {
          // Brand-new session: there is no base save to patch, so build the
          // complete model from the live area, player and plot state.
          output.version_build = 13263;
          output.version_internal = 1;
          output.cheat_used = false;
          output.campaign_resource = "single player";
          output.party_leader_id = 130;
          output.selected_character_id = 130;
          output.money = 0;
          output.player.template_resref = "default_player";
          output.player.object_id = 130;
          output.player.name = current_character_name;
          output.player.name_strref = 0;
          output.player.active = true;
          output.player.appearance_type = 0;
          output.player.appearance_gender = gender_id;
          output.player.sound_set =
              std::string("ss_pc_") + (female ? "f" : "m") + race + "_wise";
          output.player.map_zoom = 1.0;
          output.player.map_legend = 0;
          dao::content::SavedArea saved_area;
          saved_area.resref = area_name;
          saved_area.object_id = 7;
          saved_area.min_creature_importance = 1;
          for (std::size_t index = 0; index < area.objects.size(); ++index) {
            const auto& object = area.objects[index];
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
          output.areas.push_back(std::move(saved_area));
          for (const auto& [key, definition] : plot_table->entries) {
            dao::content::SavedPlotFlag saved;
            saved.guid = !definition.guid.empty() ? definition.guid : key;
            const auto found = plot_state->words.find(key);
            if (found != plot_state->words.end()) {
              saved.words = found->second;
            } else {
              saved.words = definition.flags_words;
            }
            output.plot_flags.push_back(std::move(saved));
          }
        }
        output.player.position = {player_x, player_y, player_z};
        output.player.orientation = {0.0, 0.0, std::sin(player_yaw * 0.5),
                                     std::cos(player_yaw * 0.5)};
        output.player.active = true;
        output.player.time_played = static_cast<std::int32_t>(current_time_played());
        if (output.player.name.empty()) {
          output.player.name = current_character_name;
        }
        if (output.player.sound_set.empty()) {
          output.player.sound_set =
              std::string("ss_pc_") + (female ? "f" : "m") + race + "_wise";
        }
        for (auto& entry : output.plot_flags) {
          const auto found = plot_state->words.find(lower_text(entry.guid));
          if (found != plot_state->words.end()) {
            entry.words = found->second;
          }
        }
        if (!output.areas.empty()) {
          auto& placeables = output.areas.front().placeables;
          for (const auto& door : doors) {
            if (door.object_index >= area.objects.size()) {
              continue;
            }
            const auto& object = area.objects[door.object_index];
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
          for (auto& saved : output.areas.front().creatures) {
            if (saved.tag.empty()) {
              continue;
            }
            const std::string wanted_tag = lower_text(saved.tag);
            for (const auto& object : area.objects) {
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
            for (const auto& object : area.objects) {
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
          metadata.background = 5;
          metadata.name = current_character_name;
          metadata.module_list = "single player;";
          metadata.module_override_list = "SP;";
        }
        metadata.area_name = current_area_display_name();
        metadata.time_played = current_time_played();
        if (metadata.name.empty()) {
          metadata.name = current_character_name;
        }
        metadata.save_name = game_menu.name_input;
        if (metadata.module_list.empty()) {
          metadata.module_list = "single player;";
        }
        if (metadata.module_override_list.empty()) {
          metadata.module_override_list = "SP;";
        }
        output.metadata = metadata;
        return output;
      };
      const auto clear_pause_hover = [&]() {
        game_menu.pause_hover = -1;
        game_menu.pause_pressed = -1;
        game_menu.pause_rollover.fill(0.0);
      };
      const auto open_save_screen = [&]() {
        try {
          const auto root = dao::content::portable_documents_root();
          const auto slots = dao::content::discover_save_slots(root);
          save_menu_state.populate_for_save(slots, current_character_folder,
                                            current_character_name,
                                            current_area_display_name(),
                                            current_time_played());
          clear_pause_hover();
          game_menu.screen = dao::ui::GameMenuScreen::SaveSelect;
          ui_dirty = true;
          std::printf("menu: Save Game (%s, %s)\n", current_character_folder.c_str(),
                      current_area_display_name().c_str());
        } catch (const std::exception& error) {
          std::printf("menu: cannot open save list: %s\n", error.what());
        }
        std::fflush(stdout);
      };
      const auto open_load_screen = [&]() {
        try {
          const auto root = dao::content::portable_documents_root();
          const auto slots = dao::content::discover_save_slots(root);
          // Saves belong to the character that created them: the in-game load
          // list only offers this character's own slots.
          std::vector<dao::content::SaveSlotInfo> own;
          for (const auto& slot : slots) {
            if (slot.character_folder == current_character_folder) {
              own.push_back(slot);
            }
          }
          save_menu_state.mode = dao::ui::SaveMenuMode::Load;
          save_menu_state.populate(own);
          clear_pause_hover();
          game_menu.screen = dao::ui::GameMenuScreen::LoadSelect;
          ui_dirty = true;
          std::printf("menu: Load Game (%zu save(s))\n", own.size());
        } catch (const std::exception& error) {
          std::printf("menu: cannot open load list: %s\n", error.what());
        }
        std::fflush(stdout);
      };
      const auto open_name_prompt = [&](bool new_slot, const std::filesystem::path& target,
                                        const std::string& default_name, bool overwrite) {
        pending_save_new = new_slot;
        pending_save_slot = target.string();
        game_menu.name_input = default_name;
        game_menu.overwrite_prompt = overwrite;
        game_menu.modal_focus = 0;
        game_menu.screen = dao::ui::GameMenuScreen::SaveName;
        ui_dirty = true;
        if (std::getenv("DAO_SIM_INPUT") == nullptr) {
          SDL_StartTextInput();
          ui_text_input_started = true;
        }
        std::printf("menu: name save prompt default='%s'\n", default_name.c_str());
        std::fflush(stdout);
      };
      const auto next_manual_slot = [&]() -> std::string {
        const auto root = dao::content::portable_documents_root();
        const auto saves_dir = root / "Characters" / current_character_folder / "Saves";
        int maximum = 0;
        std::error_code error;
        if (std::filesystem::is_directory(saves_dir, error)) {
          for (const auto& entry : std::filesystem::directory_iterator(saves_dir, error)) {
            if (!std::filesystem::is_regular_file(entry.path() / "savegame.das", error) ||
                error) {
              continue;
            }
            const std::string name = entry.path().filename().string();
            const auto underscore = name.rfind('_');
            if (underscore == std::string::npos) {
              continue;
            }
            const std::string suffix = name.substr(underscore + 1);
            if (!suffix.empty() &&
                std::all_of(suffix.begin(), suffix.end(),
                            [](unsigned char c) { return std::isdigit(c) != 0; })) {
              maximum = std::max(maximum, std::stoi(suffix));
            }
          }
        }
        return "Slot_" + std::to_string(maximum + 1);
      };
      const auto perform_save = [&]() {
        std::filesystem::path target;
        if (pending_save_new || pending_save_slot.empty()) {
          const auto root = dao::content::portable_documents_root();
          target = dao::content::portable_save_path(current_character_folder,
                                                    next_manual_slot(), root);
        } else {
          target = pending_save_slot;
        }
        std::error_code error;
        std::filesystem::create_directories(target.parent_path(), error);
        auto model = build_save_game();
        if (!model) {
          std::printf("menu: cannot build save model\n");
          std::fflush(stdout);
          return false;
        }
        const bool from_scratch = !loaded_save;
        const dao::content::SaveMetadata metadata =
            model->metadata.value_or(dao::content::SaveMetadata{});
        try {
          std::size_t written = 0;
          bool xml_copied = false;
          if (from_scratch) {
            written = dao::content::write_new_save(target, {}, *model, metadata);
          } else {
            const std::filesystem::path base =
                load_save_path.empty() ? target : std::filesystem::path(load_save_path);
            written = dao::content::write_save(base, target, *model);
            // Keep the sibling .met in sync with the typed save name and
            // current area/time while preserving the base's other metadata.
            const auto meta_bytes = dao::content::build_metadata_bytes(metadata);
            std::ofstream meta_handle(target.string() + ".met",
                                      std::ios::binary | std::ios::trunc);
            if (meta_handle) {
              meta_handle.write(reinterpret_cast<const char*>(meta_bytes.data()),
                                static_cast<std::streamsize>(meta_bytes.size()));
            }
            xml_copied = dao::content::copy_character_xml_for(base, target);
          }
          if (from_scratch) {
            // The session now has a base save for subsequent overwrites.
            loaded_save = *model;
            load_save_path = target.string();
          }
          std::printf("menu: saving '%s' -> %s (%zu bytes, %s save, character XML %s)\n",
                      game_menu.name_input.c_str(), target.string().c_str(), written,
                      from_scratch ? "new from-scratch" : "patched",
                      xml_copied ? "copied" : "not present");
          std::fflush(stdout);
          return true;
        } catch (const std::exception& error_save) {
          std::printf("menu: save failed: %s\n", error_save.what());
          std::fflush(stdout);
          return false;
        }
      };
      const auto begin_saving_overlay = [&]() {
        stop_ui_text_input();
        game_menu.screen = dao::ui::GameMenuScreen::Saving;
        saving_remaining = 0.8;
        ui_dirty = true;
      };
      const auto leave_name_prompt = [&]() {
        stop_ui_text_input();
        game_menu.screen = dao::ui::GameMenuScreen::SaveSelect;
        ui_dirty = true;
      };
      const auto resume_from_menu = [&]() {
        stop_ui_text_input();
        game_menu.resume();
        ui_dirty = true;
        std::printf("menu: resumed\n");
        std::fflush(stdout);
      };
      std::function<void(int)> activate_pause;
      std::function<void()> activate_save_row;
      std::function<void()> activate_exit_choice;
      std::function<void()> activate_name_choice;
      activate_pause = [&](int index) {
        game_menu.pause_pressed = -1;
        switch (index) {
          case 0:
            resume_from_menu();
            break;
          case 1:
            open_save_screen();
            break;
          case 2:
            open_load_screen();
            break;
          case 3:
            std::printf("menu: Options: not wired yet\n");
            std::fflush(stdout);
            break;
          case 4:
            std::printf("menu: Player Profile: not wired yet\n");
            std::fflush(stdout);
            break;
          case 5:
            clear_pause_hover();
            game_menu.screen = dao::ui::GameMenuScreen::ExitConfirm;
            game_menu.modal_focus = 0;
            ui_dirty = true;
            std::printf("menu: Exit Game confirmation\n");
            std::fflush(stdout);
            break;
          default:
            break;
        }
      };
      activate_save_row = [&]() {
        const auto* selected = save_menu_state.selected_slot();
        if (selected == nullptr) {
          return;
        }
        if (game_menu.screen == dao::ui::GameMenuScreen::LoadSelect) {
          std::printf("menu: load selected %s\n", selected->save_path.string().c_str());
          if (transition != nullptr && !selected->save_path.empty()) {
            transition->load_save = selected->save_path.string();
          }
          running = false;
          std::fflush(stdout);
          return;
        }
        if (selected->is_new_save) {
          open_name_prompt(true, {}, current_area_display_name(), false);
        } else {
          open_name_prompt(false, selected->save_path, selected->label, true);
        }
      };
      activate_exit_choice = [&]() {
        if (game_menu.modal_focus == 0) {
          std::printf("menu: Exit Game -> return to main menu\n");
          if (transition != nullptr) {
            transition->return_to_menu = true;
          }
          running = false;
          std::fflush(stdout);
        } else {
          game_menu.screen = dao::ui::GameMenuScreen::Pause;
          ui_dirty = true;
          std::printf("menu: Exit Game cancelled\n");
          std::fflush(stdout);
        }
      };
      activate_name_choice = [&]() {
        if (game_menu.modal_focus == 0) {
          if (perform_save()) {
            begin_saving_overlay();
          }
        } else {
          leave_name_prompt();
          std::printf("menu: save name cancelled\n");
          std::fflush(stdout);
        }
      };
      while (running && (frames <= 0 || frame < frames)) {
        for (const auto& entry : simulated) {
          if (entry.frame == frame) {
            SDL_Event injected{};
            const Uint32 sim_window_id =
                window != nullptr ? SDL_GetWindowID(window) : 0;
            if (std::getenv("DAO_SIM_DEBUG") != nullptr) {
              std::printf("sim-inject frame=%d type=%u mouse=%d motion=%d at=(%d,%d)\n",
                          frame, static_cast<unsigned>(entry.mouse || entry.motion),
                          entry.mouse ? 1 : 0, entry.motion ? 1 : 0, entry.x, entry.y);
            }
            if (entry.motion) {
              injected.type = SDL_MOUSEMOTION;
              injected.motion.type = SDL_MOUSEMOTION;
              injected.motion.windowID = sim_window_id;
              injected.motion.which = 0;
              injected.motion.x = entry.x;
              injected.motion.y = entry.y;
              injected.motion.timestamp = SDL_GetTicks();
            } else if (entry.mouse) {
              injected.type = entry.down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
              injected.button.type = injected.type;
              injected.button.windowID = sim_window_id;
              injected.button.which = 0;
              injected.button.button = entry.button;
              injected.button.clicks = 1;
              injected.button.x = entry.x;
              injected.button.y = entry.y;
              injected.button.state = entry.down ? SDL_PRESSED : SDL_RELEASED;
              injected.button.timestamp = SDL_GetTicks();
            } else {
              injected.type = entry.down ? SDL_KEYDOWN : SDL_KEYUP;
              injected.key.type = injected.type;
              injected.key.state = entry.down ? SDL_PRESSED : SDL_RELEASED;
              injected.key.repeat = 0;
              injected.key.timestamp = SDL_GetTicks();
              injected.key.keysym.sym = entry.key;
            }
            SDL_PushEvent(&injected);
          }
        }
        // Held state is recomputed every frame: event flags first, then the
        // keyboard-state array. SDL on Wayland can fail to resolve letter keysyms
        // (arrows still arrive), so polling scancodes keeps movement working.
        forward = backward = strafe_left = strafe_right = false;
        up = down = boost = turn_left = turn_right = tilt_up = tilt_down = false;
        bool interact_requested = false;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
          if (game_menu.active()) {
            if (event.type == SDL_QUIT) {
              running = false;
            } else {
              Uint32 event_time = 0;
              switch (event.type) {
                case SDL_KEYDOWN:
                case SDL_KEYUP:
                  event_time = event.key.timestamp;
                  break;
                case SDL_TEXTINPUT:
                  event_time = event.text.timestamp;
                  break;
                case SDL_MOUSEMOTION:
                  event_time = event.motion.timestamp;
                  break;
                case SDL_MOUSEBUTTONDOWN:
                case SDL_MOUSEBUTTONUP:
                  event_time = event.button.timestamp;
                  break;
                default:
                  break;
              }
              if (event_time != 0 && event_time < menu_input_epoch) {
                continue;
              }
              const auto screen_before_menu_event = game_menu.screen;
            if (event.type == SDL_TEXTINPUT) {
              if (game_menu.screen == dao::ui::GameMenuScreen::SaveName) {
                for (const char* cursor = event.text.text; *cursor != '\0'; ++cursor) {
                  if (game_menu.name_input.size() < 20 && *cursor >= 32 && *cursor < 127) {
                    game_menu.name_input.push_back(*cursor);
                  }
                }
                ui_dirty = true;
              }
            } else if (event.type == SDL_KEYDOWN) {
              const bool key_repeat = event.key.repeat;
              const SDL_Keycode key = dao::input::effective_key(event.key);
              if (menu_debug) {
                std::printf("menu-debug: key sym=0x%x screen=%d repeat=%d\n",
                            static_cast<unsigned>(key), static_cast<int>(game_menu.screen),
                            key_repeat ? 1 : 0);
                std::fflush(stdout);
              }
              const bool ctrl = (event.key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) != 0;
              const bool text_capture = ui_text_input_started;
              if (game_menu.screen == dao::ui::GameMenuScreen::Pause) {
                // GeometricContainer BRD_IGNORE: navigation does not wrap.  On
                // PC MainMenu never calls SetCurrentFocus, so with no current
                // focus FindNextValidIndex(null, direction) returns the topmost
                // visible item (Resume) for any arrow direction.
                if (key == SDLK_UP || key == SDLK_w) {
                  if (game_menu.pause_focus < 0) {
                    game_menu.pause_focus = 0;
                    ui_dirty = true;
                  } else if (game_menu.pause_focus > 0) {
                    --game_menu.pause_focus;
                    ui_dirty = true;
                  }
                } else if (key == SDLK_DOWN || key == SDLK_s) {
                  if (game_menu.pause_focus < 0) {
                    game_menu.pause_focus = 0;
                    ui_dirty = true;
                  } else if (game_menu.pause_focus < 5) {
                    ++game_menu.pause_focus;
                    ui_dirty = true;
                  }
                } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER ||
                            key == SDLK_SPACE) && !key_repeat && game_menu.pause_focus >= 0) {
                  activate_pause(game_menu.pause_focus);
                } else if (key == SDLK_ESCAPE && !key_repeat) {
                  resume_from_menu();
                }
              } else if (game_menu.screen == dao::ui::GameMenuScreen::SaveSelect ||
                         game_menu.screen == dao::ui::GameMenuScreen::LoadSelect) {
                if (key == SDLK_UP || key == SDLK_w) {
                  save_menu_state.move_selection(-1);
                  ui_dirty = true;
                } else if (key == SDLK_DOWN || key == SDLK_s) {
                  save_menu_state.move_selection(1);
                  ui_dirty = true;
                } else if ((key == SDLK_TAB || key == SDLK_LEFT || key == SDLK_a ||
                            key == SDLK_RIGHT || key == SDLK_d) && !key_repeat) {
                  if (game_menu.screen == dao::ui::GameMenuScreen::LoadSelect &&
                      save_menu_state.mode == dao::ui::SaveMenuMode::Load) {
                    save_menu_state.next_character();
                    ui_dirty = true;
                  }
                } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER ||
                            key == SDLK_SPACE) && !key_repeat) {
                  activate_save_row();
                } else if (key == SDLK_ESCAPE && !key_repeat) {
                  // Escape from the save/load screen closes the whole menu
                  // stack back to gameplay; the next Escape opens the first
                  // pause screen again.  (The Cancel button still goes back
                  // to MainMenu like SaveLoad.as FinishScene.)
                  clear_pause_hover();
                  game_menu.pause_focus = -1;
                  std::printf("menu: save/load screen cancelled\n");
                  resume_from_menu();
                } else if (key == SDLK_DELETE && !key_repeat) {
                  std::printf("menu: Delete Save: not wired yet\n");
                  std::fflush(stdout);
                }
              } else if (game_menu.screen == dao::ui::GameMenuScreen::SaveName) {
                if (key == SDLK_ESCAPE && !key_repeat) {
                  leave_name_prompt();
                  std::printf("menu: save name cancelled\n");
                  std::fflush(stdout);
                } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER ||
                            key == SDLK_SPACE) && !key_repeat) {
                  activate_name_choice();
                } else if ((key == SDLK_TAB || key == SDLK_LEFT || key == SDLK_RIGHT) &&
                           !key_repeat) {
                  game_menu.modal_focus = (game_menu.modal_focus + 1) % 2;
                  ui_dirty = true;
                } else if (key == SDLK_BACKSPACE || key == SDLK_DELETE) {
                  if (!game_menu.name_input.empty()) {
                    game_menu.name_input.pop_back();
                    ui_dirty = true;
                  }
                } else if (!text_capture && !ctrl && key >= 32 && key < 127) {
                  if (game_menu.name_input.size() < 20) {
                    game_menu.name_input.push_back(static_cast<char>(key));
                    ui_dirty = true;
                  }
                }
              } else if (game_menu.screen == dao::ui::GameMenuScreen::ExitConfirm) {
                if (key == SDLK_ESCAPE && !key_repeat) {
                  game_menu.screen = dao::ui::GameMenuScreen::Pause;
                  ui_dirty = true;
                  std::printf("menu: Exit Game cancelled\n");
                  std::fflush(stdout);
                } else if ((key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_TAB ||
                            key == SDLK_UP || key == SDLK_DOWN ||
                            key == SDLK_a || key == SDLK_d) && !key_repeat) {
                  game_menu.modal_focus = (game_menu.modal_focus + 1) % 2;
                  ui_dirty = true;
                } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER ||
                            key == SDLK_SPACE) && !key_repeat) {
                  activate_exit_choice();
                }
              }
            } else if (event.type == SDL_MOUSEMOTION) {
              if (game_menu.screen == dao::ui::GameMenuScreen::Pause) {
                const int mouse_x = event.motion.x;
                const int mouse_y = event.motion.y;
                double sx = 0.0;
                double sy = 0.0;
                if (stage_from_window(mouse_x, mouse_y, width, height, window, sx, sy)) {
                  const int picked = pause_button_at(sx, sy);
                  if (game_menu.pause_hover != picked) {
                    game_menu.pause_hover = picked;
                    ui_dirty = true;
                    if (menu_debug) {
                      std::printf("menu-debug: hover event=(%d,%d) stage=(%.1f,%.1f) -> %d\n",
                                  mouse_x, mouse_y, sx, sy, picked);
                      std::fflush(stdout);
                    }
                  }
                  // PushButton onRollOutHitArea cancels a held press when the
                  // pointer leaves the hit area.
                  if (game_menu.pause_pressed >= 0 && picked != game_menu.pause_pressed) {
                    game_menu.pause_pressed = -1;
                    ui_dirty = true;
                  }
                }
              }
            } else if (event.type == SDL_MOUSEBUTTONDOWN &&
                       event.button.button == SDL_BUTTON_LEFT) {
              if (SDL_GetRelativeMouseMode()) {
                SDL_SetRelativeMouseMode(SDL_FALSE);
              }
              // Event coordinates are window-client relative; SDL_GetMouseState
              // can lag or report out-of-window positions on some backends.
              const int mouse_x = event.button.x;
              const int mouse_y = event.button.y;
              double sx = 0.0;
              double sy = 0.0;
              if (stage_from_window(mouse_x, mouse_y, width, height, window, sx, sy)) {
                if (menu_debug) {
                  std::printf("menu-debug: click event=(%d,%d) stage=(%.1f,%.1f) screen=%d\n",
                              mouse_x, mouse_y, sx, sy,
                              static_cast<int>(game_menu.screen));
                  std::fflush(stdout);
                }
                if (game_menu.screen == dao::ui::GameMenuScreen::Pause) {
                  const int picked = pause_button_at(sx, sy);
                  if (picked >= 0) {
                    // SharedLibrary.PushButton shows Down_mc (gold outline)
                    // while held and fires OnButtonAction on release, not on
                    // press.  Activating on press made the outline invisible.
                    game_menu.pause_pressed = picked;
                    ui_dirty = true;
                  }
                } else if (game_menu.screen == dao::ui::GameMenuScreen::SaveName) {
                  const int button = game_menu_renderer.popup_button_at(
                      game_menu, localize_menu, sx, sy);
                  if (button >= 0) {
                    game_menu.modal_focus = button;
                    activate_name_choice();
                  }
                } else if (game_menu.screen == dao::ui::GameMenuScreen::ExitConfirm) {
                  const int button = game_menu_renderer.popup_button_at(
                      game_menu, localize_menu, sx, sy);
                  if (button >= 0) {
                    game_menu.modal_focus = button;
                    activate_exit_choice();
                  }
                } else if (game_menu.screen == dao::ui::GameMenuScreen::SaveSelect ||
                           game_menu.screen == dao::ui::GameMenuScreen::LoadSelect) {
                  using namespace dao::ui::save_layout;
                  const auto* group = save_menu_state.group();
                  const std::size_t count = group != nullptr ? group->slots.size() : 0;
                  const bool save_mode =
                      game_menu.screen == dao::ui::GameMenuScreen::SaveSelect;
                  if (sx >= kListX && sx <= kListX + kListWidth && sy >= kListY &&
                      sy <= kListY + kListHeight && count > 0) {
                    std::size_t first_row = 0;
                    if (save_menu_state.selected >=
                        static_cast<std::size_t>(kVisibleRows)) {
                      first_row = save_menu_state.selected - (kVisibleRows - 1);
                    }
                    const int row =
                        static_cast<int>(std::floor((sy - kListY) / kRowStride));
                    if (row >= 0 && row < kVisibleRows) {
                      const std::size_t picked =
                          first_row + static_cast<std::size_t>(row);
                      if (picked < count) {
                        const Uint32 now = SDL_GetTicks();
                        const bool double_click =
                            save_menu_state.selected == picked &&
                            last_save_click_index == picked &&
                            now - last_save_click_ticks <= 300;
                        save_menu_state.selected = picked;
                        ui_dirty = true;
                        if (double_click || event.button.clicks >= 2) {
                          last_save_click_ticks = 0;
                          last_save_click_index = static_cast<std::size_t>(-1);
                          activate_save_row();
                        } else {
                          last_save_click_ticks = now;
                          last_save_click_index = picked;
                        }
                      }
                    }
                  } else if ((save_mode ? kPrimarySaveButton : kPrimaryLoadButton)
                                 .contains(sx, sy)) {
                    activate_save_row();
                  } else if (!save_mode && kSwitchCharacterButton.contains(sx, sy)) {
                    save_menu_state.next_character();
                    ui_dirty = true;
                  } else if (kCancelButton.contains(sx, sy)) {
                    clear_pause_hover();
                    game_menu.screen = dao::ui::GameMenuScreen::Pause;
                    ui_dirty = true;
                    std::printf("menu: save/load screen cancelled\n");
                    std::fflush(stdout);
                  } else if (kDeleteButton.contains(sx, sy)) {
                    const auto* selected = save_menu_state.selected_slot();
                    const bool enabled =
                        !(save_mode && selected != nullptr && selected->is_new_save) &&
                        !(!save_mode && count == 0);
                    if (enabled) {
                      std::printf("menu: Delete Save: not wired yet\n");
                      std::fflush(stdout);
                    }
                  }
                }
              }
            } else if (event.type == SDL_MOUSEBUTTONUP &&
                       event.button.button == SDL_BUTTON_LEFT) {
              if (game_menu.screen == dao::ui::GameMenuScreen::Pause &&
                  game_menu.pause_pressed >= 0) {
                const int pressed = game_menu.pause_pressed;
                game_menu.pause_pressed = -1;
                ui_dirty = true;
                double sx = 0.0;
                double sy = 0.0;
                if (stage_from_window(event.button.x, event.button.y, width, height, window, sx, sy) &&
                    pause_button_at(sx, sy) == pressed) {
                  activate_pause(pressed);
                }
              }
            }
            if (game_menu.screen != screen_before_menu_event || !game_menu.active()) {
              reset_menu_input();
            }
            }
            continue;
          }
          if (event.type == SDL_QUIT) {
            running = false;
          } else if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_RIGHT) {
            if (!dialogue.active() && !dialogue_cut_active && !dialogue_camera_active) {
              if (!fly_mode && hovered_creature != nullptr) {
                // Explore mode: right mouse button on an NPC opens that NPC's
                // conversation (instead of starting the camera drag), but only
                // while the player is near. Original click-to-talk queues
                // StartConversationStart (CSCommandHandler.cpp): with no
                // .utc InteractRadius it walks to max(3.0, appearance radius
                // 0.6 + kCreatureReachDistance 1.0) = 3.0 m before starting.
                const auto& npc = hovered_creature->position;
                const double dx = static_cast<double>(npc[0]) - player_x;
                const double dy = static_cast<double>(npc[1]) - player_y;
                const double npc_distance = std::sqrt(dx * dx + dy * dy);
                constexpr double kTalkRange = 3.0;
                if (npc_distance <= kTalkRange) {
                  start_talk_with(*hovered_creature);
                } else {
                  std::printf("talk: %s is too far (%.2f m > %.1f m)\n",
                              hovered_creature->tag.value_or("(untagged)").c_str(),
                              npc_distance, kTalkRange);
                  std::fflush(stdout);
                }
              } else {
                mouse_look = true;
                SDL_SetRelativeMouseMode(SDL_TRUE);
              }
            }
          } else if (event.type == SDL_MOUSEBUTTONDOWN &&
                     event.button.button == SDL_BUTTON_LEFT && !dialogue.active()) {
            interact_requested = true;
          } else if (event.type == SDL_MOUSEBUTTONUP &&
                     event.button.button == SDL_BUTTON_RIGHT) {
            mouse_look = false;
            SDL_SetRelativeMouseMode(SDL_FALSE);
          } else if (event.type == SDL_MOUSEWHEEL) {
            // Wheel up zooms in, wheel down zooms out; shared by fly and walk.
            if (!dialogue.active() && !dialogue_cut_active && !dialogue_camera_active) {
              distance = std::clamp(distance - static_cast<float>(event.wheel.y) * 0.75F, 1.5F,
                                    60.0F);
            }
          } else if (event.type == SDL_MOUSEMOTION && mouse_look) {
            // Mouse right turns right; mouse up looks up (pitch decreases).
            if (!dialogue.active() && !dialogue_cut_active && !dialogue_camera_active) {
              cam_yaw += static_cast<double>(event.motion.xrel) * 0.0035;
              cam_pitch += static_cast<double>(event.motion.yrel) * 0.0035;
            }
          } else if (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) {
            const bool down_state = event.type == SDL_KEYDOWN;
            const bool conversation_locked =
                dialogue.active() || dialogue_cut_active || dialogue_camera_active;
            if (down_state && std::getenv("DAO_KEY_DEBUG") != nullptr) {
              std::printf("key sym 0x%x scancode %d name '%s' -> effective '%s'\n",
                          static_cast<unsigned>(event.key.keysym.sym),
                          static_cast<int>(event.key.keysym.scancode),
                          SDL_GetKeyName(event.key.keysym.sym),
                          SDL_GetKeyName(dao::input::effective_key(event.key)));
              std::fflush(stdout);
            }
            // Wayland can deliver keysym 0 for character keys; see dao/input/keyboard.hpp
            // for why the scancode table is the reliable source.
            const SDL_Keycode sym = dao::input::effective_key(event.key);
            switch (sym) {
              case SDLK_ESCAPE:
                // ends the current cut immediately so testing does not wait
                // for the full movie/cut duration (dao-game then starts the
                // next pass or gameplay).
                if (down_state && cut_once && cut_playback && !game_menu.active()) {
                  running = false;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
                  if (cut_audio) {
                    cut_audio->stop();
                  }
                  cut_movie_overlay.stop_audio(cut_audio.get());
#endif
                  std::printf("cut playback: skipped with Escape\n");
                  std::fflush(stdout);
                  break;
                }
                if (dialogue_cut_active && !dialogue_cut_ended) {
                  // Escape on a running conversation line cut skips that cut
                  // (like skipping a cutscene in the original) without closing
                  // the conversation or dropping the pending opening chain.
                  skip_dialogue_cut_to_end();
                  std::printf("talk: line cut skipped with Escape\n");
                  std::fflush(stdout);
                  drain_automatic_lines();
                  break;
                }
                // Esc closes a conversation first; in normal play it opens the
                // pause menu (Resume/Save/Load/Options/Profile/Exit Game).
                // Keep --opening-talk-next queued so skipping the opening
                // conversation still reaches the follow-up cutscene (Duncan).
                if (dialogue.active() || dialogue_cut_active || dialogue_camera_active) {
                  close_conversation();
                } else if (down_state) {
                  mouse_look = false;
                  SDL_SetRelativeMouseMode(SDL_FALSE);
                  forward = backward = strafe_left = strafe_right = false;
                  up = down = boost = turn_left = turn_right = tilt_up = tilt_down = false;
                  game_menu.open_pause();
                  reset_menu_input();
                  ui_dirty = true;
                  std::printf("menu: paused\n");
                  std::fflush(stdout);
                }
                break;
              case SDLK_t:
              case SDLK_SPACE:
                if (down_state) {
                  if (dialogue.active()) {
                    const std::size_t choice_count = dialogue.session->choices().size();
                    const bool cut_running = dialogue_cut_active && !dialogue_cut_ended;
                    if (cut_running) {
                      // Space/T skips the running line cut; it does not leave
                      // the conversation camera or pick a reply.
                      skip_dialogue_cut_to_end();
                      if (choice_count > 1) {
                        std::printf("talk: choose a reply (1-%zu)\n", choice_count);
                        std::fflush(stdout);
                      } else {
                        drain_automatic_lines();
                      }
                    } else if (choice_count > 1) {
                      std::printf("talk: choose a reply (1-%zu)\n", choice_count);
                      std::fflush(stdout);
                    } else if (dialogue.session->advance()) {
                      report_line(dialogue);
                      start_current_line_presentation();
                      drain_automatic_lines();
                    } else {
                      std::printf("talk: end of conversation\n");
                      std::fflush(stdout);
                      close_conversation();
                    }
                  } else if (sym == SDLK_t) {
                    start_talk();
                  } else if (noclip) {
                    up = down_state;
                  }
                }
                break;
              case SDLK_1:
              case SDLK_2:
              case SDLK_3:
              case SDLK_4:
              case SDLK_5:
              case SDLK_6:
              case SDLK_7:
              case SDLK_8:
              case SDLK_9:
                if (down_state && dialogue.active()) {
                  const std::size_t choice = static_cast<std::size_t>(sym - SDLK_1);
                  const std::size_t choice_count = dialogue.session->choices().size();
                  if (choice_count <= 1) {
                    break;
                  }
                  if (dialogue_cut_active && !dialogue_cut_ended) {
                    std::printf("talk: wait for the line cut (SPACE/T skips it)\n");
                    std::fflush(stdout);
                    break;
                  }
                  if (choice >= choice_count) {
                    std::printf("talk: no reply %zu\n", choice + 1);
                    std::fflush(stdout);
                    break;
                  }
                  const bool continued = dialogue.session->choose(choice);
                  if (continued && dialogue.session->active()) {
                    report_line(dialogue);
                    start_current_line_presentation();
                    drain_automatic_lines();
                  } else {
                    std::printf("talk: end of conversation\n");
                    std::fflush(stdout);
                    close_conversation();
                  }
                }
                break;
              case SDLK_h:
                if (down_state && cut_scene_data.has_value()) {
                  cut_hud_visible = !cut_hud_visible;
                  std::printf("cut debug HUD: %s\n", cut_hud_visible ? "on" : "off");
                  std::fflush(stdout);
                }
                break;
              case SDLK_w: forward = conversation_locked ? false : down_state; break;
              case SDLK_s: backward = conversation_locked ? false : down_state; break;
              case SDLK_a: strafe_left = conversation_locked ? false : down_state; break;
              case SDLK_d: strafe_right = conversation_locked ? false : down_state; break;
              case SDLK_q: down = conversation_locked ? false : down_state; break;
              case SDLK_e:
                if (conversation_locked) {
                  up = false;
                } else if (fly_mode) {
                  up = down_state;
                } else if (down_state && !event.key.repeat) {
                  interact_requested = true;
                }
                break;
              // Tab is the fallback toggle: it is layout independent, so it works
              // even when letter keysyms never reach SDL.
              case SDLK_n:
                if (debug_options && down_state && !event.key.repeat) {
                  noclip = !noclip;
                  if (noclip) {
                    fly_mode = false;
                    std::printf("debug noclip: on (WASD along view + Space/Q up/down, E uses, "
                                "F returns to camera fly/walk)\n");
                  } else {
                    // Rebuild the physics capsule at the debug position so leaving
                    // noclip does not snap the player back to the old spot.
                    walk_body.reset();
                    ensure_walk_body();
                    std::printf("debug noclip: off\n");
                  }
                  std::fflush(stdout);
                }
                break;
              case SDLK_f:
              case SDLK_TAB:
                if (down_state && !conversation_locked) {
                  if (noclip) {
                    noclip = false;
                    walk_body.reset();
                    ensure_walk_body();
                    std::printf("debug noclip: off\n");
                  }
                  fly_mode = !fly_mode;
                  if (fly_mode) {
                    fly_eye = orbit_eye({player_x, player_z + 1.5, -player_y}, cam_yaw,
                                        cam_pitch,
                                        std::max(2.0, static_cast<double>(distance)));
                  }
                  std::printf("camera mode: %s\n", fly_mode ? "fly" : "walk");
                  if (window != nullptr) {
                    SDL_SetWindowTitle(window, fly_mode ? "Dragon Age area walk - fly (F/Tab)"
                                                        : "Dragon Age area walk - walk (F/Tab)");
                  }
                }
                break;
              case SDLK_LSHIFT:
              case SDLK_RSHIFT: boost = down_state; break;
              // Keypad / (and the main / key) toggles between walking and jogging.
              case SDLK_KP_DIVIDE:
              case SDLK_SLASH:
                if (down_state && !event.key.repeat && !conversation_locked) {
                  jogging = !jogging;
                  std::printf("gait: %s\n", jogging ? "jog" : "walk");
                  std::fflush(stdout);
                }
                break;
              // Yaw grows to the right (forward is (sin yaw, cos yaw)).
              case SDLK_LEFT: turn_left = conversation_locked ? false : down_state; break;
              case SDLK_RIGHT: turn_right = conversation_locked ? false : down_state; break;
              // Pitch grows downwards (forward.y is -sin pitch).
              case SDLK_UP: tilt_up = conversation_locked ? false : down_state; break;
              case SDLK_DOWN: tilt_down = conversation_locked ? false : down_state; break;
              default: break;
            }
          }
        }

        if (const Uint8* key_state = SDL_GetKeyboardState(nullptr)) {
          const auto held = [key_state](SDL_Scancode code) {
            return key_state[code] != 0;
          };
          forward = forward || held(SDL_SCANCODE_W);
          backward = backward || held(SDL_SCANCODE_S);
          strafe_left = strafe_left || held(SDL_SCANCODE_A);
          strafe_right = strafe_right || held(SDL_SCANCODE_D);
          if (fly_mode) {
            up = up || held(SDL_SCANCODE_E);
          }
          if (fly_mode || noclip) {
            down = down || held(SDL_SCANCODE_Q);
          }
          if (noclip) {
            up = up || held(SDL_SCANCODE_SPACE);
          }
          boost = boost || held(SDL_SCANCODE_LSHIFT) || held(SDL_SCANCODE_RSHIFT);
          turn_left = turn_left || held(SDL_SCANCODE_LEFT);
          turn_right = turn_right || held(SDL_SCANCODE_RIGHT);
          tilt_up = tilt_up || held(SDL_SCANCODE_UP);
          tilt_down = tilt_down || held(SDL_SCANCODE_DOWN);
          if (dialogue.active() || dialogue_cut_active || dialogue_camera_active) {
            forward = backward = strafe_left = strafe_right = false;
            up = down = boost = turn_left = turn_right = tilt_up = tilt_down = false;
            mouse_look = false;
          }
        }
        const auto now = std::chrono::steady_clock::now();
        double dt = std::chrono::duration<double>(now - last).count();
        last = now;
        dt = std::clamp(dt, 0.001, 0.05);
        const double real_dt = dt;
        ui_time_seconds += real_dt;
        game_menu.time_seconds = ui_time_seconds;
        if (game_menu.active()) {
          // Clear any relative camera-look mode left over from gameplay;
          // the menus use the absolute cursor delivered in event coords.
          if (SDL_GetRelativeMouseMode()) {
            SDL_SetRelativeMouseMode(SDL_FALSE);
          }
          if (game_menu.screen == dao::ui::GameMenuScreen::Saving) {
            saving_remaining -= real_dt;
            if (saving_remaining <= 0.0) {
              game_menu.screen = dao::ui::GameMenuScreen::None;
              reset_menu_input();
              ui_dirty = true;
              std::printf("menu: saving finished, resuming gameplay\n");
              std::fflush(stdout);
            }
          }
          // The game is paused behind every menu screen (including the
          // Saving game... banner): no player/actor/camera simulation runs.
          forward = backward = strafe_left = strafe_right = false;
          up = down = boost = turn_left = turn_right = tilt_up = tilt_down = false;
          mouse_look = false;
          interact_requested = false;
          dt = 0.0;
        } else {
          elapsed_play_seconds += real_dt;
        }
        // RollOver_mc is a 10-frame 60 fps tween (frames 0..9, ~0.15 s):
        // mouse hover and FocusManager focus each drive the button's playhead
        // forward while active and backward when left (RollOver.as
        // PlayForward/PlayBackward; FocusItem NavigateOn/NavigateOff).
        if (game_menu.active() && game_menu.screen == dao::ui::GameMenuScreen::Pause) {
          const double toolbar_step = real_dt / (9.0 / 60.0);
          for (std::size_t index = 0; index < game_menu.pause_rollover.size(); ++index) {
            const bool active = static_cast<int>(index) == game_menu.pause_hover ||
                                static_cast<int>(index) == game_menu.pause_focus;
            const double target = active ? 1.0 : 0.0;
            double& progress = game_menu.pause_rollover[index];
            const double before = progress;
            if (progress < target) {
              progress = std::min(target, progress + toolbar_step);
            } else if (progress > target) {
              progress = std::max(target, progress - toolbar_step);
            }
            if (progress != before) {
              ui_dirty = true;
            }
          }
        }
        if (game_menu.active() &&
            (ui_dirty ||
             (game_menu.screen == dao::ui::GameMenuScreen::SaveName &&
              last_caret_phase != static_cast<int>(ui_time_seconds * 2.0)))) {
          redraw_ui_overlay();
        }
        // Finished line cuts keep the clock running (CutscenePlayer holdAtEnd
        // advances accumulator/clock beyond CutsceneRunTime), so pose_<N>
        // looping clips and ambient NPC loops keep animating while replies are
        // chosen. The single empty reply chains advance here too.
        // A conversation chain queued by --opening-talk/--opening-talk-next
        // advances when the previous conversation has fully closed; Human
        // Noble uses this to follow Teyrn Bryce's opening conversation (which
        // contains both bhn100cs_intro and 26080) with Duncan's introduction.
        if (dialogue.active()) {
          drain_automatic_lines();
        } else if (!dialogue_cut_active && !dialogue_camera_active && !game_menu.active() &&
                   !pending_opening_talks.empty()) {
          start_next_opening_talk();
        }
        const bool has_cut_scene = cut_playback && cut_scene_data.has_value();
        const bool has_dialogue_camera = dialogue_camera_active && dialogue.active();
        if (has_cut_scene || has_dialogue_camera) {
          if (dialogue.active() || dialogue_cut_active || dialogue_camera_active) {
            dialogue_ui_time += dt;
          }
          const double draw_begin = now_ms();
          std::array<double, 3> eye_render{};
          std::array<double, 3> target_render{};
          double fov_degrees = 45.0;
          double previous_time = cut_play_time;
          bool wrapped = false;
          if (has_cut_scene) {
            if (dialogue_cut_active) {
              if (!dialogue_cut_ended) {
                cut_play_time += dt;
                if (dialogue_cut_duration > 0.0 && cut_play_time >= dialogue_cut_duration) {
                  cut_play_time = dialogue_cut_duration;
                  dialogue_cut_ended = true;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
                  if (cut_audio) {
                    cut_audio->stop();
                  }
#endif
                  finish_dialogue_line();
                }
              } else {
                // CutscenePlayer holdAtEnd: the finished line cut keeps its
                // accumulator advancing past CutsceneRunTime; pose_<N> loops
                // (all flags 0 / looping in .dlb) and ambient NPC loops keep
                // playing while replies are offered. The camera curves hold
                // their final keys.
                cut_play_time += dt;
              }
            } else {
              cut_play_time += dt;
              if (cut_scene_data->duration > 0.0 &&
                  cut_play_time > cut_scene_data->duration) {
                if (cut_once) {
                  // New-game intro pass: finish this cut and return instead of
                  // looping it; the host then starts the next pass.
                  cut_play_time = cut_scene_data->duration;
                  running = false;
                } else {
                  cut_play_time = 0.0;
                  wrapped = true;
                  reset_cut_lookat();
                  cut_voice_triggered.clear();
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
                  if (cut_audio) {
                    cut_audio->stop();
                  }
                  cut_movie_overlay.stop_audio(cut_audio.get());
#endif
                  cut_play_last_line = 0;
                }
              }
            }
            cut_time = cut_play_time;
            cut_sample = dao::world::sample_playback(
                *cut_scene_data, cut_play_time, cut_has_stage ? &*cut_stage_data : nullptr,
                cut_stage_placement, cut_ground_height, cut_actor_height,
                conversation_turn_offset);
            simulate_lookat_to(cut_play_time);
            refresh_cut_bodies_final(*cut_sample, cut_play_time);
            const auto cut_to_render = [](const std::array<double, 3>& value) {
              return std::array<double, 3>{value[0], value[2], -value[1]};
            };
            eye_render = cut_to_render(cut_sample->camera_position);
            const auto cut_forward =
                rotate_vector(cut_sample->camera_orientation, {0.0, 1.0, 0.0});
            target_render = cut_to_render(
                {cut_sample->camera_position[0] + cut_forward[0] * 10.0,
                 cut_sample->camera_position[1] + cut_forward[1] * 10.0,
                 cut_sample->camera_position[2] + cut_forward[2] * 10.0});
            fov_degrees = cut_sample->camera_fov > 0.0 ? cut_sample->camera_fov : 45.0;
          } else {
            for (auto& actor : animated_actors) {
              actor->advance_animation(dt);
            }
            if (player_body.active) {
              const double half_yaw = 0.5 * player_yaw;
              player_body.set_pose({player_x, player_y, player_z},
                                   {0.0, 0.0, std::sin(half_yaw), std::cos(half_yaw)});
              player_body.advance_animation(dt, false, jogging);
            }
            const auto pose = dialogue_camera_pose();
            eye_render = {pose[0], pose[2], -pose[1]};
            target_render = {pose[3], pose[5], -pose[4]};
            fov_degrees = pose[6];
          }
          const double cut_aspect = static_cast<double>(render_width) / render_height;
          const double cut_fov = std::clamp(
              (fov_degrees / cut_aspect) * 3.14159265358979323846 / 180.0, 0.05, 2.8);
          const auto cut_view = make_look_at(eye_render, target_render, world_up);
          const auto cut_projection = Mat4::multiply(
              make_perspective(cut_fov, cut_aspect, near_plane, far_plane), cut_view);
          draw_scene(cut_projection, eye_render, target_render);
          bool cut_movie_drawn = false;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
          cut_movie_drawn = cut_movie_overlay.update(
              root, *cut_scene_data, cut_play_time, backend, cut_audio.get(),
              render_width, render_height);
#endif

          if (has_cut_scene) {
          const dao::world::ActorSample* line_actor = nullptr;
          for (const auto& candidate : cut_sample->actors) {
            if (candidate.speak_strref != 0) {
              line_actor = &candidate;
              break;
            }
          }
          if (line_actor != nullptr &&
              static_cast<std::size_t>(line_actor - cut_sample->actors.data()) <
                  cut_scene_data->actors.size()) {
            const std::size_t line_actor_index =
                static_cast<std::size_t>(line_actor - cut_sample->actors.data());
            const std::string line_text = cut_line_text(line_actor->speak_strref);
            if (line_actor->speak_strref != cut_play_last_line) {
              std::printf("cut line %s strref=%d \"%s\"\n", line_actor->tag.c_str(),
                          line_actor->speak_strref, line_text.c_str());
              std::fflush(stdout);
              cut_play_last_line = line_actor->speak_strref;
            }
            if (!dialogue.active() && cut_subtitles && !line_text.empty()) {
              draw_cut_subtitle_overlay(backend, cut_play_subtitles, render_width, render_height,
                                        line_text, supersample, overlay_face.get());
            }
          } else {
            cut_play_last_line = 0;
          }
          // Engine RenderFrame::RenderMovieFrame draws only the movie while a
          // Bink PlayMovie is playing; framebuffer effects (da_colorfade on
          // bhn100cs_intro 0-5.2 s) are not applied over it.
          if (!cut_movie_drawn) {
            draw_cut_fade_overlay(backend, cut_play_fade, render_width, render_height,
                                  cut_sample->fade_active, cut_sample->fade_colour);
          }
          if (dialogue.active() && !no_hud) {
            const bool show_choices = !dialogue_cut_active || dialogue_cut_ended;
            const bool line_visible =
                !(subtitles_level <= 0 && dialogue_line_has_vo) ||
                (dialogue_reveal_at >= 0.0 && dialogue_ui_time >= dialogue_reveal_at);
            draw_dialogue_overlay(backend, dialogue_meshes, width, height, dialogue, 1,
                                  overlay_face.get(), show_choices, line_visible);
          }
          if (cut_hud_visible && cut_scene_data.has_value() && cut_sample.has_value()) {
            const double hud_duration =
                dialogue_cut_active ? dialogue_cut_duration : cut_scene_data->duration;
            draw_cut_debug_hud(backend, cut_play_hud, render_width, render_height,
                               active_cut_name, *cut_scene_data, *cut_sample,
                               cut_play_time, hud_duration, supersample, overlay_face.get());
          }
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
          if (cut_audio) {
            for (std::size_t actor_index = 0; actor_index < cut_scene_data->actors.size();
                 ++actor_index) {
              const auto& actor = cut_scene_data->actors[actor_index];
              for (std::size_t track_index = 0; track_index < actor.tracks.size();
                   ++track_index) {
                const auto& track = actor.tracks[track_index];
                if (track.type_id != 23 || track.no_vo_in_game != 0 || track.strref == 0) {
                  continue;
                }
                const auto key = std::make_pair(actor_index, track_index);
                if (cut_voice_triggered.count(key) != 0) {
                  continue;
                }
                const auto [group, offset] = facial_group(track);
                if (group.empty()) {
                  continue;
                }
                const double trigger = track.start + offset;
                const bool crossed = wrapped ? trigger <= cut_play_time
                                             : (trigger > previous_time && trigger <= cut_play_time);
                if (!crossed) {
                  continue;
                }
                cut_voice_triggered.insert(key);
                // The movie owns its audio while a PlayMovie track is active;
                // the cut's Speak tracks still supply the subtitles but must
                // not double-play the VO from the FSB bank.
                if (active_cut_movie(*cut_scene_data, trigger, root).has_value()) {
                  continue;
                }
                const std::string cache_key = track.vo_bank + "\n" + group;
                auto cached = cut_voice_pcm.find(cache_key);
                if (cached == cut_voice_pcm.end()) {
                  cached = cut_voice_pcm
                               .emplace(cache_key,
                                        decode_voice_sample(root, track.vo_bank, group))
                               .first;
                }
                if (!cached->second.empty()) {
                  cut_audio->play(cached->second);
                  int peak = 0;
                  for (const auto sample : cached->second) {
                    peak = std::max(peak, std::abs(static_cast<int>(sample)));
                  }
                  std::printf("cut voice %s/%s frames=%zu peak=%d\n", track.vo_bank.c_str(),
                              group.c_str(), cached->second.size() / 2, peak);
                  std::fflush(stdout);
                }
              }
            }
          }
#endif
          } else if (dialogue.active() && !no_hud) {
            const bool line_visible =
                !(subtitles_level <= 0 && dialogue_line_has_vo) ||
                (dialogue_reveal_at >= 0.0 && dialogue_ui_time >= dialogue_reveal_at);
            draw_dialogue_overlay(backend, dialogue_meshes, width, height, dialogue, 1,
                                  overlay_face.get(), true, line_visible);
          }
          draw_ui_overlay();
          if (presenting) {
            const double resolve_begin = now_ms();
            backend.resolve();
            section_resolve += now_ms() - resolve_begin;
            ++frame;
            finish_frame();
            continue;
          }
          section_draw += now_ms() - draw_begin;
          const double resolve_begin = now_ms();
          auto live = backend.resolve();
          section_resolve += now_ms() - resolve_begin;
          if (dump_every > 0 && frame % dump_every == 0) {
            char name[512];
            std::snprintf(name, sizeof(name), "native/build/scratch/seq_%04d.bmp", frame);
            write_bmp(live, name);
          }
          SDL_UpdateTexture(texture, nullptr, live.rgba.data(), width * 4);
          SDL_RenderClear(renderer);
          SDL_RenderCopy(renderer, texture, nullptr, nullptr);
          SDL_RenderPresent(renderer);
          ++frame;
          if (!output.empty() && frames > 0 && frame == frames) {
            write_bmp(live, output);
          }
          finish_frame();
          continue;
        }
        player_moving = false;
        for (auto& actor : animated_actors) {
          actor->advance_animation(dt);
        }
        for (auto& door : doors) {
          door.advance(dt);
        }

        const double turn_rate = 1.9;  // radians per second
        const double tilt_rate = 1.2;  // radians per second
        cam_yaw += ((turn_right ? 1.0 : 0.0) - (turn_left ? 1.0 : 0.0)) * turn_rate * dt;
        cam_pitch += ((tilt_down ? 1.0 : 0.0) - (tilt_up ? 1.0 : 0.0)) * tilt_rate * dt;
        cam_pitch = std::clamp(cam_pitch, -1.35, 1.35);

        const double move_forward = (forward ? 1.0 : 0.0) - (backward ? 1.0 : 0.0) +
                                    (auto_forward ? 1.0 : 0.0);
        const double move_side = (strafe_right ? 1.0 : 0.0) - (strafe_left ? 1.0 : 0.0);
        const double lift = (up ? 1.0 : 0.0) - (down ? 1.0 : 0.0);

        {
          if (const char* mouse_override = std::getenv("DAO_MOUSE")) {
            int mouse_x = 0;
            int mouse_y = 0;
            if (std::sscanf(mouse_override, "%d,%d", &mouse_x, &mouse_y) == 2) {
              hover_mouse_x = mouse_x;
              hover_mouse_y = mouse_y;
              hover_mouse_valid = true;
            }
          } else {
            int mouse_x = 0;
            int mouse_y = 0;
            SDL_GetMouseState(&mouse_x, &mouse_y);
            int window_width = width;
            int window_height = height;
            if (window != nullptr) {
              SDL_GetWindowSize(window, &window_width, &window_height);
            }
            hover_mouse_valid = window_width > 0 && window_height > 0 && mouse_x >= 0 &&
                                mouse_y >= 0 && mouse_x < window_width &&
                                mouse_y < window_height;
            if (hover_mouse_valid) {
              hover_mouse_x = mouse_x * render_width / window_width;
              hover_mouse_y = mouse_y * render_height / window_height;
            }
          }
        }

        const double draw_begin = now_ms();
        if (fly_mode) {
          // Free camera: forward follows the look direction (Y-up render space),
          // right is its cross with world up, Q/E slide along world up.
          const double cp = std::cos(cam_pitch);
          const std::array<double, 3> look{
              cp * std::sin(cam_yaw), -std::sin(cam_pitch), -cp * std::cos(cam_yaw)};
          // Right of the look direction in the Y-up render space: yaw 0 looks
          // along -z, so right is +x.
          const std::array<double, 3> right{std::cos(cam_yaw), 0.0, std::sin(cam_yaw)};
          const double step = fly_speed * (boost ? 4.0 : 1.0) * dt;
          for (int axis = 0; axis < 3; ++axis) {
            fly_eye[axis] += look[axis] * move_forward * step + right[axis] * move_side * step;
          }
          fly_eye[1] += lift * step;
          const std::array<double, 3> look_target{fly_eye[0] + look[0], fly_eye[1] + look[1],
                                                  fly_eye[2] + look[2]};
          player_body.advance_animation(dt, false, jogging);
          hover_glow_tag.clear();
          draw_scene(build_view(fly_eye, look_target), fly_eye, look_target);
        } else {
          if (interact_requested && !dialogue.active()) {
            const auto distance_to_bounds = [](const std::array<float, 3>& minimum,
                                               const std::array<float, 3>& maximum, double x,
                                               double y) {
              double dx = 0.0;
              double dy = 0.0;
              if (x < minimum[0]) {
                dx = minimum[0] - x;
              } else if (x > maximum[0]) {
                dx = x - maximum[0];
              }
              if (y < minimum[1]) {
                dy = minimum[1] - y;
              } else if (y > maximum[1]) {
                dy = y - maximum[1];
              }
              return std::sqrt(dx * dx + dy * dy);
            };
            int nearest_door = -1;
            int nearest_prop = -1;
            double nearest_distance = 3.5;
            for (std::size_t index = 0; index < doors.size(); ++index) {
              const auto& door = doors[index];
              if (!door.useable) {
                continue;
              }
              const double d = distance_to_bounds(door.bounds_min, door.bounds_max, player_x,
                                                  player_y);
              if (d < nearest_distance) {
                nearest_distance = d;
                nearest_door = static_cast<int>(index);
                nearest_prop = -1;
              }
            }
            for (std::size_t index = 0; index < interactable_props.size(); ++index) {
              const auto& prop = interactable_props[index];
              if (!prop.useable) {
                continue;
              }
              const double d = distance_to_bounds(prop.bounds_min, prop.bounds_max, player_x,
                                                  player_y);
              if (d < nearest_distance) {
                nearest_distance = d;
                nearest_prop = static_cast<int>(index);
                nearest_door = -1;
              }
            }
            if (nearest_door >= 0) {
              auto& door = doors[static_cast<std::size_t>(nearest_door)];
              if (door.locked) {
                if (door.key_required) {
                  std::printf("door %s is locked (requires key)\n", door.tag.c_str());
                } else {
                  std::printf("door %s is locked (pick lock level %d)\n", door.tag.c_str(),
                              door.pick_lock);
                }
              } else {
                door.open = !door.open;
                door.moving = true;
                door.clip_time = 0.0;
                if (walk_body && walk_body->world) {
                  if (door.open) {
                    for (const auto id : door.collision_bodies) {
                      walk_body->world->remove_body(id);
                    }
                    door.collision_bodies.clear();
                  } else {
                    door.collision_bodies = dao::physics::add_placeable_collision_bodies(
                        *walk_body->world, door.collision, false);
                  }
                }
                std::printf("door %s %s\n", door.tag.c_str(),
                            door.open ? "opened" : "closed");
                std::fflush(stdout);
                const auto requested = fire_placeable_use(
                    manager, area, door.object_index, area.tag.value_or(area_name),
                    player_template, plot_state);
                for (const auto& request : requested) {
                  if (!request.area.empty() && request.area != "world_map" && transition != nullptr) {
                    transition->requested = true;
                    transition->area = request.area;
                    transition->waypoint = request.waypoint;
                    running = false;
                    std::printf("area transition requested: %s @ %s\n", request.area.c_str(),
                                request.waypoint.c_str());
                    break;
                  }
                }
              }
              std::fflush(stdout);
            } else if (nearest_prop >= 0) {
              const auto& prop = interactable_props[static_cast<std::size_t>(nearest_prop)];
              if (prop.locked) {
                std::printf("%s is locked\n", prop.tag.c_str());
              } else {
                std::printf("used %s\n", prop.tag.c_str());
                std::fflush(stdout);
                const auto requested = fire_placeable_use(
                    manager, area, prop.object_index, area.tag.value_or(area_name),
                    player_template, plot_state);
                for (const auto& request : requested) {
                  if (!request.area.empty() && request.area != "world_map" && transition != nullptr) {
                    transition->requested = true;
                    transition->area = request.area;
                    transition->waypoint = request.waypoint;
                    running = false;
                    std::printf("area transition requested: %s @ %s\n", request.area.c_str(),
                                request.waypoint.c_str());
                    break;
                  }
                }
              }
              std::fflush(stdout);
            } else {
              std::printf("nothing to use\n");
              std::fflush(stdout);
            }
          }
          // Out-of-combat gait: default jog, Keypad / toggles a slower walk.
          // Speeds come from apr_base.gda (Game_WalkSpeed / Game_RunSpeed).
          const double move_speed = jogging ? player_body.jog_speed : player_body.walk_speed;
          if (noclip) {
            // Debug noclip only: the character flies along the camera look vector
            // (including pitch), strafes, and climbs/descends with Space/Q, ignoring
            // collision and nav. Use/talk/area triggers still work off player_x/y.
            const double cp = std::cos(cam_pitch);
            const double fx = cp * std::sin(cam_yaw);
            const double fy = cp * std::cos(cam_yaw);
            const double fz = -std::sin(cam_pitch);
            const double rx = std::cos(cam_yaw);
            const double ry = -std::sin(cam_yaw);
            const double step = (boost ? 24.0 : 8.0) * dt;
            const double mx = fx * move_forward + rx * move_side;
            const double my = fy * move_forward + ry * move_side;
            const double mz = fz * move_forward + lift;
            if (mx != 0.0 || my != 0.0 || mz != 0.0) {
              player_x += mx * step;
              player_y += my * step;
              player_z += mz * step;
              if (std::hypot(mx, my) > 1e-6) {
                player_yaw = std::atan2(-mx, my);
              }
              player_moving = true;
              travelled += step * std::sqrt(mx * mx + my * my + mz * mz);
            }
          } else {
            const double dx =
                (std::sin(cam_yaw) * move_forward + std::cos(cam_yaw) * move_side) *
                move_speed * dt;
            const double dy =
                (std::cos(cam_yaw) * move_forward - std::sin(cam_yaw) * move_side) *
                move_speed * dt;
            if (dx != 0.0 || dy != 0.0) {
              ensure_walk_body();
              const double step_length = std::hypot(dx, dy);
              const std::array<double, 3> direction{dx / step_length, dy / step_length, 0.0};
              // The nav grid is only a fallback for the null physics backend; with
              // Jolt the capsule itself decides what can be walked, including
              // sliding along walls instead of stopping at a nav-cell edge.
              if (navigation && !walk_body->collisions &&
                  !navigation->is_walkable(player_x + dx, player_y + dy)) {
                if (blocked == 0.0) {
                  std::printf(
                      "walk blocked: (%.2f, %.2f) is not walkable here (no nav cell) - press F "
                      "for the free camera\n",
                      player_x + dx, player_y + dy);
                }
                blocked += 1.0;
              } else {
                const auto before = walk_body->position();
                const auto after = walk_body->character->move(direction, move_speed, dt);
                const double moved = std::hypot(after[0] - before[0], after[1] - before[1]);
                // Face the direction the player asked for, not the tiny slide
                // vector: walking into a wall or prop should not snap the character
                // sideways (the original keeps the facing and slides along).
                player_yaw = std::atan2(-dx, dy);
                if (moved > 1e-4) {
                  player_x = after[0];
                  player_y = after[1];
                  player_z = after[2];
                  player_moving = true;
                  travelled += moved;
                } else {
                  blocked += 1.0;
                }
              }
            }
          }
          if (triggers_ready && !(transition != nullptr && transition->requested)) {
            for (std::size_t index = 0; index < trigger_volumes.size(); ++index) {
              const bool inside = dao::world::trigger_contains(
                  trigger_volumes[index], player_x, player_y);
              if (inside && !trigger_inside[index]) {
                std::printf("trigger entered: %s at (%.2f, %.2f)\n",
                            trigger_volumes[index].tag.c_str(), player_x, player_y);
                std::fflush(stdout);
                std::vector<dao::content::AreaTransitionRequest> requested;
                const auto talk_plan = plan_trigger_talk(
                    manager, area, trigger_volumes[index], plot_state);
                if (talk_plan.talk_script) {
                  const auto& tag = trigger_volumes[index].tag;
                  if (!talk_plan.active) {
                    std::printf("    trigger talk: %s inactive (%s)\n", tag.c_str(),
                                talk_plan.reason.empty() ? "condition" : talk_plan.reason.c_str());
                  } else if (!talk_plan.repeat && fired_talk_triggers.count(tag) != 0) {
                    std::printf("    trigger talk: %s repeat disabled, already fired\n",
                                tag.c_str());
                  } else if (dialogue.active() || dialogue_cut_active || dialogue_camera_active) {
                    std::printf("    trigger talk: %s skipped while a conversation is active\n",
                                tag.c_str());
                  } else {
                    for (const auto& [plot_guid, plot_flag] : talk_plan.set_plots) {
                      const bool applied = plot_state != nullptr &&
                                           plot_state->set_flag(plot_guid, plot_flag, true);
                      std::printf("    trigger talk: set plot %s[%d] = 1%s\n", plot_guid.c_str(),
                                  plot_flag,
                                  applied ? "" : " (undeclared/persisted flag not written)");
                    }
                    const AreaObject* speaker = nullptr;
                    for (const auto* candidate : creatures) {
                      if (candidate != nullptr && candidate->tag.has_value() &&
                          lower_text(*candidate->tag) == lower_text(talk_plan.speaker)) {
                        speaker = candidate;
                        break;
                      }
                    }
                    fired_talk_triggers.insert(tag);
                    if (speaker != nullptr) {
                      std::printf("    trigger talk: %s speaker=%s%s%s\n", tag.c_str(),
                                  talk_plan.speaker.c_str(),
                                  talk_plan.conversation_override.empty() ? "" : " conversation=",
                                  talk_plan.conversation_override.c_str());
                      start_talk_with(*speaker, talk_plan.conversation_override);
                    } else {
                      std::printf("    trigger talk: %s speaker '%s' not placed in area\n",
                                  tag.c_str(), talk_plan.speaker.c_str());
                    }
                  }
                } else {
                  requested = fire_trigger_volume(
                      manager, area, trigger_volumes[index], area.tag.value_or(area_name),
                      player_template, plot_state);
                }
                for (const auto& request : requested) {
                  if (!request.area.empty() && request.area != "world_map" && transition != nullptr) {
                    transition->requested = true;
                    transition->area = request.area;
                    transition->waypoint = request.waypoint;
                    running = false;
                    std::printf("area transition requested: %s @ %s\n", request.area.c_str(),
                                request.waypoint.c_str());
                    break;
                  }
                }
                std::fflush(stdout);
              }
              trigger_inside[index] = inside;
            }
          }
          if (player_body.active) {
            const double half_yaw = 0.5 * player_yaw;
            player_body.set_pose({player_x, player_y, player_z},
                                 {0.0, 0.0, std::sin(half_yaw), std::cos(half_yaw)});
          }
          // Area (x, y, z) -> render (x, z, -y); look a little above the feet.
          const std::array<double, 3> walk_target{player_x, player_z + 1.5, -player_y};
          const double follow_distance = std::max(2.0, static_cast<double>(distance));
          player_body.advance_animation(dt, player_moving, jogging);
          // Walk-mode camera collision: keep the original third-person orbit,
          // but do not let the eye pass into walls/floor/roof. Cast a ray from
          // the player's head to the desired eye in the same Jolt world the
          // capsule walks in and pull the camera in before any hit.
          double effective_distance = follow_distance;
          const std::array<double, 3> head_area{player_x, player_y, player_z + 1.5};
          const auto desired_eye = orbit_eye(walk_target, cam_yaw, cam_pitch, follow_distance);
          const std::array<double, 3> desired_eye_area{desired_eye[0], -desired_eye[2],
                                                       desired_eye[1]};
          {
            std::array<double, 3> offset_area{desired_eye_area[0] - head_area[0],
                                              desired_eye_area[1] - head_area[1],
                                              desired_eye_area[2] - head_area[2]};
            const double length = std::sqrt(offset_area[0] * offset_area[0] +
                                            offset_area[1] * offset_area[1] +
                                            offset_area[2] * offset_area[2]);
            if (length > 1e-4) {
              const std::array<double, 3> direction{offset_area[0] / length,
                                                    offset_area[1] / length,
                                                    offset_area[2] / length};
              if (!noclip && walk_body && walk_body->world) {
                dao::physics::RaycastHit hit;
                if (walk_body->world->raycast(head_area, direction, length, hit)) {
                  effective_distance = std::clamp(hit.distance - 0.25, 0.25, follow_distance);
                }
              }
            }
          }
          // Keep the eye above the floor even if collision geometry is sparse:
          // with a downward pitch the orbit lowers the eye, so cap the distance
          // at the point where it would reach the player's foot height + margin.
          const double min_eye_height = player_z + 0.35;
          const double sin_pitch = std::sin(cam_pitch);
          if (!noclip && sin_pitch < -1e-3 &&
              walk_target[1] + effective_distance * sin_pitch < min_eye_height) {
            const double max_distance =
                (min_eye_height - walk_target[1]) / sin_pitch;
            if (max_distance > 0.0) {
              effective_distance = std::min(effective_distance, max_distance);
            }
          }
          const auto walk_eye = orbit_eye(walk_target, cam_yaw, cam_pitch, effective_distance);
          if (std::getenv("DAO_CAM_DEBUG") != nullptr) {
            std::cerr << "camera walk eye " << walk_eye[0] << ' ' << walk_eye[1] << ' '
                      << walk_eye[2] << " target " << walk_target[0] << ' ' << walk_target[1]
                      << ' ' << walk_target[2] << " desired " << follow_distance << " actual "
                      << effective_distance << std::endl;
          }
          const auto walk_projection =
              build_projection(walk_target, cam_yaw, cam_pitch, effective_distance);
          const AreaObject* new_hovered = nullptr;
          if (hover_mouse_valid && !no_hud && !noclip && !mouse_look && !dialogue.active() &&
              !dialogue_cut_active && !dialogue_camera_active) {
            std::array<double, 3> forward{walk_target[0] - walk_eye[0],
                                          walk_target[1] - walk_eye[1],
                                          walk_target[2] - walk_eye[2]};
            const double forward_len = std::sqrt(forward[0] * forward[0] +
                                                  forward[1] * forward[1] +
                                                  forward[2] * forward[2]);
            if (forward_len > 1e-9) {
              for (double& value : forward) {
                value /= forward_len;
              }
              std::array<double, 3> right{
                  forward[1] * world_up[2] - forward[2] * world_up[1],
                  forward[2] * world_up[0] - forward[0] * world_up[2],
                  forward[0] * world_up[1] - forward[1] * world_up[0]};
              const double right_len = std::sqrt(right[0] * right[0] + right[1] * right[1] +
                                                 right[2] * right[2]);
              if (right_len > 1e-9) {
                for (double& value : right) {
                  value /= right_len;
                }
                const std::array<double, 3> up{right[1] * forward[2] - right[2] * forward[1],
                                               right[2] * forward[0] - right[0] * forward[2],
                                               right[0] * forward[1] - right[1] * forward[0]};
                const double aspect = static_cast<double>(render_width) / render_height;
                const double tan_half = std::tan(0.45);
                const double ndc_x =
                    static_cast<double>(hover_mouse_x) / render_width * 2.0 - 1.0;
                const double ndc_y =
                    1.0 - static_cast<double>(hover_mouse_y) / render_height * 2.0;
                std::array<double, 3> direction{
                    forward[0] + right[0] * ndc_x * aspect * tan_half + up[0] * ndc_y * tan_half,
                    forward[1] + right[1] * ndc_x * aspect * tan_half + up[1] * ndc_y * tan_half,
                    forward[2] + right[2] * ndc_x * aspect * tan_half + up[2] * ndc_y * tan_half};
                const double direction_len =
                    std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] +
                              direction[2] * direction[2]);
                if (direction_len > 1e-9) {
                  for (double& value : direction) {
                    value /= direction_len;
                  }
                  // Render (x, y, z) = area (x, z, -y).
                  const std::array<double, 3> origin{walk_eye[0], -walk_eye[2], walk_eye[1]};
                  const std::array<double, 3> ray{direction[0], -direction[2], direction[1]};
                  double best_t = std::numeric_limits<double>::max();
                  for (const auto* creature : creatures) {
                    const auto& pos = creature->position;
                    const std::array<double, 3> minimum{pos[0] - 0.45, pos[1] - 0.45,
                                                        pos[2] - 0.05};
                    const std::array<double, 3> maximum{pos[0] + 0.45, pos[1] + 0.45,
                                                        pos[2] + 1.85};
                    double t_min = 0.0;
                    double t_max = std::numeric_limits<double>::max();
                    bool hit = true;
                    for (int axis = 0; axis < 3; ++axis) {
                      if (std::abs(ray[axis]) < 1e-9) {
                        if (origin[axis] < minimum[axis] || origin[axis] > maximum[axis]) {
                          hit = false;
                        }
                        continue;
                      }
                      double t1 = (minimum[axis] - origin[axis]) / ray[axis];
                      double t2 = (maximum[axis] - origin[axis]) / ray[axis];
                      if (t1 > t2) {
                        std::swap(t1, t2);
                      }
                      t_min = std::max(t_min, t1);
                      t_max = std::min(t_max, t2);
                      if (t_min > t_max) {
                        hit = false;
                      }
                    }
                    if (!hit || t_max < 0.0 || t_max > 25.0 || t_min >= best_t) {
                      continue;
                    }
                    const double distance_to_player =
                        std::hypot(pos[0] - player_x, pos[1] - player_y);
                    if (distance_to_player > 20.0) {
                      continue;
                    }
                    best_t = t_min;
                    new_hovered = creature;
                  }
                }
              }
            }
          }
          hovered_creature = new_hovered;
          hover_glow_tag.clear();
          if (!dialogue.active() && hovered_creature != nullptr &&
              hovered_creature->tag.has_value()) {
            hover_glow_tag = lower_text(*hovered_creature->tag);
          }
          if (std::getenv("DAO_HOVER_DEBUG") != nullptr &&
              hovered_creature != last_debug_hovered) {
            last_debug_hovered = hovered_creature;
            std::fprintf(stderr, "hover: %s\n",
                         hovered_creature != nullptr
                             ? hovered_creature->tag.value_or("(untagged)").c_str()
                             : "(none)");
          }
          draw_scene(walk_projection, walk_eye, walk_target);
          if (hovered_creature != nullptr && hover_face != nullptr) {
            const TalkTexts& texts = load_texts();
            std::string display_name;
            if (hovered_creature->template_resref.has_value()) {
              display_name = resolve_template_display_name(
                  manager, texts, *hovered_creature->template_resref, dialogue_name_cache);
            }
            if (display_name.empty()) {
              display_name = hovered_creature->tag.value_or("");
            }
            if (!display_name.empty()) {
              int rank = 0;
              if (hovered_creature->template_resref.has_value()) {
                rank = resolve_template_rank(manager, *hovered_creature->template_resref,
                                             hover_rank_cache);
              }
              std::array<float, 3> name_rgb{1.0F, 1.0F, 1.0F};
              if (creature_ranks.has_value()) {
                for (const auto& row : creature_ranks->rows) {
                  const auto id_hash = creature_ranks->columns.empty()
                                           ? 0u
                                           : creature_ranks->columns.front();
                  const double row_id =
                      la_gda_number(*creature_ranks, row, id_hash, -1.0);
                  if (static_cast<int>(std::lround(row_id)) != rank) {
                    continue;
                  }
                  const double colour_value =
                      la_gda_number(*creature_ranks, row, 3521861138u, 16777215.0);
                  const auto packed = static_cast<std::uint32_t>(std::lround(colour_value));
                  name_rgb = {static_cast<float>((packed >> 16) & 0xFF) / 255.0F,
                              static_cast<float>((packed >> 8) & 0xFF) / 255.0F,
                              static_cast<float>(packed & 0xFF) / 255.0F};
                  break;
                }
              }
              const auto& pos = hovered_creature->position;
              const double point_x = pos[0];
              const double point_y = pos[2] + 1.75 + 0.1;
              const double point_z = -pos[1];
              const auto& m = walk_projection;
              const float cx = m.m[0] * point_x + m.m[4] * point_y + m.m[8] * point_z + m.m[12];
              const float cy = m.m[1] * point_x + m.m[5] * point_y + m.m[9] * point_z + m.m[13];
              const float cw = m.m[3] * point_x + m.m[7] * point_y + m.m[11] * point_z + m.m[15];
              if (cw > 1e-4F) {
                const int sx =
                    static_cast<int>(std::lround((cx / cw * 0.5F + 0.5F) * render_width));
                const int sy =
                    static_cast<int>(std::lround((0.5F - cy / cw * 0.5F) * render_height));
                if (sx >= -render_width && sx <= render_width * 2 && sy >= -render_height &&
                    sy <= render_height * 2) {
                  const double scale =
                      static_cast<double>(render_height) / 768.0;
                  const int baseline =
                      sy - static_cast<int>(std::lround(4.0 * scale));
                  draw_floating_name_overlay(backend, hover_meshes, render_width, render_height,
                                             sx, baseline, display_name, 1, hover_face.get(),
                                             name_rgb);
                }
              }
            }
          }
        }

        {
          // Nearest creature to the player, so the HUD answers "who is that?" without a
          // name table: tags are always present even when ``FirstName`` is empty.
          std::string target;
          double best = 12.0;
          for (const auto* creature : creatures) {
            if (!creature->tag.has_value()) {
              continue;
            }
            const double dx = creature->position[0] - player_x;
            const double dy = creature->position[1] - player_y;
            const double distance = std::sqrt(dx * dx + dy * dy);
            if (distance < best) {
              best = distance;
              char line_buffer[128];
              std::snprintf(line_buffer, sizeof(line_buffer), "NEAREST %.1f M", distance);
              target = std::string("TARGET ") + *creature->tag + " " + line_buffer;
            }
          }
          const double eye[3] = {fly_eye[0], fly_eye[1], fly_eye[2]};
          const double player[2] = {player_x, player_y};
          const bool hide_hud_for_menu =
              game_menu.active() &&
              game_menu.screen != dao::ui::GameMenuScreen::Saving;
          if (!no_hud && !hide_hud_for_menu) {
            const char* mode = noclip ? "NOCLIP" : (fly_mode ? "FLY" : "WALK");
            draw_hud_overlay(backend, hud_meshes, width, height, area_name, mode, eye, player,
                             travelled, blocked, frame, target, 1, hud_face.get());
            if (dialogue.active()) {
              const bool line_visible =
                  !(subtitles_level <= 0 && dialogue_line_has_vo) ||
                  (dialogue_reveal_at >= 0.0 && dialogue_ui_time >= dialogue_reveal_at);
              draw_dialogue_overlay(backend, dialogue_meshes, width, height, dialogue, 1,
                                    overlay_face.get(), true, line_visible);
            }
          }
        }

        draw_ui_overlay();
        if (presenting) {
          // The backend blits to the swapchain and presents inside resolve().
          const double resolve_begin = now_ms();
          backend.resolve();
          section_resolve += now_ms() - resolve_begin;
          ++frame;
          if (!output.empty() && frames > 0 && frame == frames) {
            // Presenting gives no pixels back; nothing to write.
          }
          finish_frame();
          continue;
        }
        section_draw += now_ms() - draw_begin;
        const double resolve_begin = now_ms();
        auto live = backend.resolve();
        section_resolve += now_ms() - resolve_begin;
        if (dump_every > 0 && frame % dump_every == 0) {
          char name[512];
          std::snprintf(name, sizeof(name), "native/build/scratch/seq_%04d.bmp", frame);
          write_bmp(live, name);
        }
        // ``ABGR8888`` is byte order R,G,B,A, which is exactly ``Surface::rgba``: the
        // frame is uploaded as-is. The old path converted a full frame to BGRA on the CPU
        // every frame — a million pixel swizzles for nothing, and the reason the software
        // window ran hot.
        SDL_UpdateTexture(texture, nullptr, live.rgba.data(), width * 4);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);
        ++frame;
        if (frame % 120 == 0) {
          std::printf("t=%d mode %s camera (%.2f, %.2f, %.2f) yaw %.2f pitch %.2f\n", frame,
                      noclip ? "noclip" : (fly_mode ? "fly" : "walk"), fly_eye[0], fly_eye[1],
                      fly_eye[2], cam_yaw, cam_pitch);
          std::fflush(stdout);
        }
        // ``--offscreen`` together with ``--interactive`` keeps the last frame,
        // which is how the loop is verified without a display.
        if (!output.empty() && frames > 0 && frame == frames) {
          write_bmp(live, output);
        }
        finish_frame();
      }

      std::printf("interactive frames %d travelled %.2f m blocked %.0f final (%.2f, %.2f)"
                  " camera (%.2f, %.2f, %.2f) mode %s\n",
                  frame, travelled, blocked, player_x, player_y, fly_eye[0], fly_eye[1],
                  fly_eye[2], noclip ? "noclip" : (fly_mode ? "fly" : "walk"));
      if (loaded_save && (!save_out_path.empty() || !save_slot.empty())) {
        // First runtime save writer: patch the loaded base save with the
        // current player pose, persisted plot words and door states.  `.met`
        // is copied by write_save; unsupported string changes stay untouched.
        auto output = *loaded_save;
        output.player.position = {player_x, player_y, player_z};
        output.player.orientation = {0.0, 0.0, std::sin(player_yaw * 0.5),
                                     std::cos(player_yaw * 0.5)};
        for (auto& entry : output.plot_flags) {
          const auto found = plot_state->words.find(lower_text(entry.guid));
          if (found != plot_state->words.end()) {
            entry.words = found->second;
          }
        }
        if (!output.areas.empty()) {
          auto& placeables = output.areas.front().placeables;
          for (const auto& door : doors) {
            if (door.object_index >= area.objects.size()) {
              continue;
            }
            const auto& object = area.objects[door.object_index];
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
          for (auto& saved : output.areas.front().creatures) {
            if (saved.tag.empty()) {
              continue;
            }
            const std::string wanted_tag = lower_text(saved.tag);
            for (const auto& object : area.objects) {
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
            for (const auto& object : area.objects) {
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
              const auto root = dao::content::portable_documents_root();
              output_path = dao::content::portable_save_path(
                  save_slot.substr(0, slash), save_slot.substr(slash + 1), root);
              std::error_code error;
              std::filesystem::create_directories(output_path.parent_path(), error);
              portable_slot = true;
            }
          }
          if (!output_path.empty()) {
            const auto written =
                dao::content::write_save(load_save_path, output_path, output);
            if (portable_slot) {
              const bool xml_copied =
                  dao::content::copy_character_xml_for(load_save_path, output_path);
              std::printf("save-out: wrote %zu bytes to %s (character XML %s)\n", written,
                          output_path.string().c_str(), xml_copied ? "copied" : "not present");
            } else {
              std::printf("save-out: wrote %zu bytes to %s\n", written,
                          output_path.string().c_str());
            }
          }
        } catch (const std::exception& error) {
          std::cerr << "dao-area-view: cannot write save " << save_out_path << ": "
                    << error.what() << '\n';
        }
        std::fflush(stdout);
      }
      // The Vulkan surface/swapchain references the SDL window. Destroy the backend
      // before the window, or SDL teardown leaves Vulkan holding a dangling surface
      // and the process crashes (SIGSEGV) when a standalone area transition returns.
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
      if (cut_audio) {
        cut_audio.reset();
      }
#endif
      gpu_backend.reset();
      if (texture != nullptr) SDL_DestroyTexture(texture);
      if (renderer != nullptr) SDL_DestroyRenderer(renderer);
      if (owns_sdl_window && window != nullptr) SDL_DestroyWindow(window);
      if (owns_sdl_window) SDL_Quit();
      co_return 0;
#else
      std::cerr << "dao-area-view: built without SDL2, --interactive unavailable\n";
      co_return 1;
#endif
    }


    // The mesh must outlive ``resolve()``: the backend rasterises queued draws there and
    // only holds a pointer to the vertices. A scope-local mesh here corrupted the frame.
    HudMeshes still_hud;
    HudMeshes still_dialogue;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
    CutMovieOverlay still_movie_overlay;
    if (cut_requested && cut_scene_data.has_value()) {
      still_movie_overlay.update(root, *cut_scene_data, cut_time, backend, nullptr,
                                 render_width, render_height);
    }
#endif
    if (!no_hud) {
      draw_hud_overlay(backend, still_hud, width * supersample, height * supersample, area_name,
                       "STILL", nullptr, nullptr, 0.0, 0.0, 0, {}, supersample, hud_face.get());
    }
    if (talk_requested && !no_hud) {
      const TalkTexts texts = load_talk_tables(root);
      Dialogue dialogue;
      // Render space is (x, z, -y) of area space, so the camera maps back to (x, -z).
      if (begin_nearest_dialogue(manager, texts, creatures, eye[0], -eye[2], dialogue,
                                 nullptr, plot_flag_lookup)) {
        std::printf("talk: %s (%zu nodes)\n", dialogue.title.c_str(),
                    dialogue.file.lines.size());
        report_line(dialogue);
        for (int step = 0; step < talk_advance; ++step) {
          if (!dialogue.session->advance()) {
            // A pending choice is a real branch; the headless run takes the first reply so
            // the whole path can still be exercised.
            if (dialogue.session->choices().size() > 1) {
              std::printf("talk: auto-picking reply 1 of %zu\n",
                          dialogue.session->choices().size());
              dialogue.session->choose(0);
            }
          }
          report_line(dialogue);
        }
        draw_dialogue_overlay(backend, still_dialogue, width * supersample,
                              height * supersample, dialogue, supersample, overlay_face.get());
      }
    }
    HudMeshes cut_subtitle_meshes;
    HudMeshes cut_hud_meshes;
    if (cut_requested && cut_sample.has_value()) {
      const dao::world::ActorSample* line_actor = nullptr;
      for (const auto& candidate : cut_sample->actors) {
        if (candidate.speak_strref != 0) {
          line_actor = &candidate;
          break;
        }
      }
      if (line_actor != nullptr) {
        const std::string line_text = cut_line_text(line_actor->speak_strref);
        std::cout << "cut line " << line_actor->tag << " strref=" << line_actor->speak_strref
                  << " \"" << line_text << "\"\n";
        if (cut_subtitles && !line_text.empty()) {
          draw_cut_subtitle_overlay(backend, cut_subtitle_meshes, render_width, render_height,
                                    line_text, supersample, overlay_face.get());
        }
      }
      if (cut_hud_visible && cut_scene_data.has_value()) {
        draw_cut_debug_hud(backend, cut_hud_meshes, render_width, render_height,
                           active_cut_name, *cut_scene_data, *cut_sample, cut_time,
                           cut_scene_data->duration, supersample, overlay_face.get());
      }
    }
    auto surface = backend.resolve();
    if (supersample > 1) {
      dao::render::Surface reduced;
      reduced.width = width;
      reduced.height = height;
      reduced.rgba.assign(static_cast<std::size_t>(width) * height * 4, 0);
      for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
          int sums[4] = {0, 0, 0, 0};
          for (int sy = 0; sy < supersample; ++sy) {
            for (int sx = 0; sx < supersample; ++sx) {
              const auto* pixel =
                  surface.pixel(x * supersample + sx, y * supersample + sy);
              for (int channel = 0; channel < 4; ++channel) {
                sums[channel] += pixel[channel];
              }
            }
          }
          auto* target = reduced.rgba.data() + (static_cast<std::size_t>(y) * width + x) * 4;
          for (int channel = 0; channel < 4; ++channel) {
            target[channel] =
                static_cast<std::uint8_t>(sums[channel] / (supersample * supersample));
          }
        }
      }
      surface = std::move(reduced);
    }
    if (cut_sample.has_value()) {
      apply_cut_color_fade(surface, cut_sample->fade_active, cut_sample->fade_colour);
    }
    if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
      std::cerr << "raster triangles " << software_backend.stats().triangles << " fragments "
                << software_backend.stats().fragments << " drawn " << software_backend.stats().depth_passed
                << std::endl;
    }
    if (write_bmp(surface, output)) {
      std::cout << "wrote \"" << output << "\" (" << width << 'x' << height << ")\n";
    } else {
      std::cerr << "dao-area-view: failed to write " << output << '\n';
      co_return 1;
    }
  } catch (const std::exception& error) {
    std::cerr << "dao-area-view: " << error.what() << '\n';
    co_return 1;
  }
  co_return 0;
}

}  // namespace dao::runtime

#ifndef DAO_AREA_VIEW_NO_MAIN
int main(int argc, char** argv) {
  std::vector<std::string> args;
  args.reserve(static_cast<std::size_t>(argc));
  for (int index = 0; index < argc; ++index) {
    args.emplace_back(argv[index]);
  }
  for (;;) {
    std::vector<char*> pointers;
    pointers.reserve(args.size());
    for (auto& argument : args) {
      pointers.push_back(argument.data());
    }
    dao::runtime::AreaTransitionOutcome transition;
    auto task = dao::runtime::run_area_view(static_cast<int>(pointers.size()), pointers.data(),
                                            nullptr, nullptr, &transition);
    while (!task.done()) {
      task.resume();
    }
    const int status = task.result();
    if (status != 0 || !transition.requested || transition.area.empty()) {
      return status;
    }
    std::printf("loading destination area %s", transition.area.c_str());
    if (!transition.waypoint.empty()) {
      std::printf(" at waypoint %s", transition.waypoint.c_str());
    }
    std::printf("\n");
    std::fflush(stdout);
    std::vector<std::string> next;
    if (args.size() >= 2) {
      next.push_back(args[0]);
      next.push_back(args[1]);
    }
    for (std::size_t index = 2; index < args.size(); ++index) {
      if ((args[index] == "--area" || args[index] == "--waypoint" || args[index] == "--use") &&
          index + 1 < args.size()) {
        ++index;
        continue;
      }
      next.push_back(args[index]);
    }
    next.push_back("--area");
    next.push_back(transition.area);
    if (!transition.waypoint.empty()) {
      next.push_back("--waypoint");
      next.push_back(transition.waypoint);
    }
    args = std::move(next);
  }
}
#endif
