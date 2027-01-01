// CLI option parser for the area viewer.
#include "viewer/options.hpp"

#include <charconv>
#include <iostream>
#include <string_view>

namespace dao::viewer {

bool parse_hero_morph_spec(std::string_view spec_view, HeadMorphOverrides& hero_morph) {
  const std::string spec(spec_view);
  std::vector<std::string> parts;
  std::size_t start = 0;
  for (;;) {
    const std::size_t bar = spec.find('|', start);
    parts.push_back(
        spec.substr(start, bar == std::string::npos ? std::string::npos : bar - start));
    if (bar == std::string::npos) {
      break;
    }
    start = bar + 1;
  }
  bool ok = parts.size() == 6 || parts.size() == 18 || parts.size() == 25 ||
            parts.size() == 35 || parts.size() == 39 || parts.size() == 50 ||
            parts.size() == 53;
  auto parse_int = [&](const std::string& token, int fallback) -> int {
    if (token == "-" || token == "-2" || token.empty()) {
      return -2;
    }
    try {
      return std::stoi(token);
    } catch (const std::exception&) {
      ok = false;
      return fallback;
    }
  };
  auto parse_colour = [&](const std::string& token, bool& flag, std::string& dst) {
    if (token == "-" || token.empty()) {
      return;
    }
    flag = true;
    dst = token == "none" ? std::string() : token;
  };
  auto parse_float = [&](const std::string& token, bool& flag, float& dst) {
    if (token == "-" || token.empty()) {
      return;
    }
    try {
      const float value = std::stof(token);
      if (!(value >= 0.0F && value <= 1.0F)) {
        ok = false;
        return;
      }
      flag = true;
      dst = value;
    } catch (const std::exception&) {
      ok = false;
    }
  };
  if (!ok) {
    return false;
  }
  if (parts[0] != "-" && !parts[0].empty()) {
    hero_morph.override_hair = true;
    hero_morph.hair_mesh = parts[0];
  }
  if (parts[1] != "-" && !parts[1].empty()) {
    hero_morph.override_beard = true;
    hero_morph.beard_mesh = parts[1] == "none" ? std::string() : parts[1];
  }
  if (parts[2] != "-" && !parts[2].empty()) {
    hero_morph.override_hair_colour = true;
    hero_morph.hair_tint = parts[2];
  }
  if (parts[3] != "-" && !parts[3].empty()) {
    hero_morph.override_brow_colour = true;
    hero_morph.brow_tint = parts[3];
  }
  hero_morph.eyebrows = parse_int(parts[4], -2);
  hero_morph.stubble = parse_int(parts[5], -2);
  if (hero_morph.eyebrows < -2 || hero_morph.eyebrows > 3 ||
      hero_morph.stubble < -2 || hero_morph.stubble > 15) {
    return false;
  }
  if (parts.size() >= 18) {
    if (parts[6] != "-" && !parts[6].empty()) {
      hero_morph.override_skin_complexion = true;
      hero_morph.skin_diffuse = parts[6];
    }
    if (parts[7] != "-" && !parts[7].empty()) {
      hero_morph.override_skin_tone = true;
      hero_morph.skin_tone_tint = parts[7];
    }
    parse_colour(parts[8], hero_morph.override_blush_colour, hero_morph.blush_palette);
    parse_float(parts[9], hero_morph.override_blush_intensity, hero_morph.blush_intensity);
    parse_colour(parts[10], hero_morph.override_eye_shadow_colour,
                 hero_morph.eye_shadow_palette);
    parse_float(parts[11], hero_morph.override_eye_shadow_intensity,
                hero_morph.eye_shadow_intensity);
    parse_colour(parts[12], hero_morph.override_lip_colour, hero_morph.lip_palette);
    parse_float(parts[13], hero_morph.override_lip_intensity, hero_morph.lip_intensity);
    parse_colour(parts[14], hero_morph.override_tattoo, hero_morph.tattoo_mask);
    if (parts[15] != "-" && !parts[15].empty()) {
      try {
        const int channel = std::stoi(parts[15]);
        if (channel < 0 || channel > 3) {
          return false;
        }
        hero_morph.tattoo_channel = channel;
      } catch (const std::exception&) {
        return false;
      }
    }
    parse_colour(parts[16], hero_morph.override_tattoo_colour, hero_morph.tattoo_palette);
    parse_float(parts[17], hero_morph.override_tattoo_intensity, hero_morph.tattoo_intensity);
  }
  if (parts.size() >= 25) {
    auto parse_eye_name = [&](const std::string& token, std::string& dst) {
      if (token == "-" || token.empty()) {
        return;
      }
      hero_morph.override_eye_shape = true;
      dst = token == "none" ? std::string() : token;
    };
    parse_eye_name(parts[18], hero_morph.eye_shape_face);
    parse_eye_name(parts[19], hero_morph.eye_shape_lashes);
    auto parse_weight = [&](const std::string& token, bool& flag, float& dst) {
      if (token == "-" || token.empty()) {
        return;
      }
      try {
        const float value = std::stof(token);
        if (!(value >= -4.0F && value <= 4.0F)) {
          ok = false;
          return;
        }
        flag = true;
        dst = value;
      } catch (const std::exception&) {
        ok = false;
      }
    };
    parse_weight(parts[20], hero_morph.override_eye_shape, hero_morph.eye_shape_weight);
    parse_weight(parts[21], hero_morph.override_eye_spacing, hero_morph.eye_spacing_weight);
    parse_weight(parts[22], hero_morph.override_eye_height, hero_morph.eye_height_weight);
    parse_weight(parts[23], hero_morph.override_eye_size, hero_morph.eye_size_weight);
    if (parts[24] != "-" && !parts[24].empty()) {
      hero_morph.override_eye_colour = true;
      hero_morph.eye_tint = parts[24] == "none" ? std::string() : parts[24];
    }
  }
  if (parts.size() >= 35) {
    if (parts[25] != "-" && !parts[25].empty()) {
      hero_morph.override_nose_shape = true;
      hero_morph.nose_shape_target = parts[25] == "none" ? std::string() : parts[25];
    }
    auto parse_nose_weight = [&](const std::string& token, bool& flag, float& dst) {
      if (token == "-" || token.empty()) {
        return;
      }
      try {
        const float value = std::stof(token);
        if (!(value >= -4.0F && value <= 4.0F)) {
          ok = false;
          return;
        }
        flag = true;
        dst = value;
      } catch (const std::exception&) {
        ok = false;
      }
    };
    parse_nose_weight(parts[26], hero_morph.override_nose_shape, hero_morph.nose_shape_weight);
    parse_nose_weight(parts[27], hero_morph.override_bridge_depth,
                      hero_morph.bridge_depth_weight);
    parse_nose_weight(parts[28], hero_morph.override_bridge_width,
                      hero_morph.bridge_width_weight);
    parse_nose_weight(parts[29], hero_morph.override_nose_height,
                      hero_morph.nose_height_weight);
    parse_nose_weight(parts[30], hero_morph.override_nose_depth,
                      hero_morph.nose_depth_weight);
    parse_nose_weight(parts[31], hero_morph.override_tip_width, hero_morph.tip_width_weight);
    parse_nose_weight(parts[32], hero_morph.override_nose_size, hero_morph.nose_size_weight);
    parse_nose_weight(parts[33], hero_morph.override_tip_depth, hero_morph.tip_depth_weight);
    parse_nose_weight(parts[34], hero_morph.override_nostril_width,
                      hero_morph.nostril_width_weight);
  }
  if (parts.size() >= 39) {
    auto parse_mouth_weight = [&](const std::string& token, bool& flag, float& dst) {
      if (token == "-" || token.empty()) {
        return;
      }
      try {
        const float value = std::stof(token);
        if (!(value >= -4.0F && value <= 4.0F)) {
          ok = false;
          return;
        }
        flag = true;
        dst = value;
      } catch (const std::exception&) {
        ok = false;
      }
    };
    parse_mouth_weight(parts[35], hero_morph.override_mouth_height,
                       hero_morph.mouth_height_weight);
    parse_mouth_weight(parts[36], hero_morph.override_lip_size, hero_morph.lip_size_weight);
    parse_mouth_weight(parts[37], hero_morph.override_mouth_width,
                       hero_morph.mouth_width_weight);
    parse_mouth_weight(parts[38], hero_morph.override_overbite_underbite,
                       hero_morph.overbite_underbite_weight);
  }
  if (parts.size() >= 50) {
    auto parse_jaw_weight = [&](const std::string& token, bool& flag, float& dst) {
      if (token == "-" || token.empty()) {
        return;
      }
      try {
        const float value = std::stof(token);
        if (!(value >= -4.0F && value <= 4.0F)) {
          ok = false;
          return;
        }
        flag = true;
        dst = value;
      } catch (const std::exception&) {
        ok = false;
      }
    };
    parse_jaw_weight(parts[39], hero_morph.override_cheekbone_depth,
                     hero_morph.cheekbone_depth_weight);
    parse_jaw_weight(parts[40], hero_morph.override_cheekbone_width,
                     hero_morph.cheekbone_width_weight);
    parse_jaw_weight(parts[41], hero_morph.override_cheek_shallow_full,
                     hero_morph.cheek_shallow_full_weight);
    parse_jaw_weight(parts[42], hero_morph.override_cheekbone_height,
                     hero_morph.cheekbone_height_weight);
    parse_jaw_weight(parts[43], hero_morph.override_cheek_width,
                     hero_morph.cheek_width_weight);
    parse_jaw_weight(parts[44], hero_morph.override_brow_depth, hero_morph.brow_depth_weight);
    parse_jaw_weight(parts[45], hero_morph.override_brow_height, hero_morph.brow_height_weight);
    parse_jaw_weight(parts[46], hero_morph.override_chin_height, hero_morph.chin_height_weight);
    parse_jaw_weight(parts[47], hero_morph.override_chin_depth, hero_morph.chin_depth_weight);
    parse_jaw_weight(parts[48], hero_morph.override_chin_width, hero_morph.chin_width_weight);
    parse_jaw_weight(parts[49], hero_morph.override_jaw_width, hero_morph.jaw_width_weight);
  }
  if (parts.size() == 53) {
    auto parse_neck_weight = [&](const std::string& token, bool& flag, float& dst) {
      if (token == "-" || token.empty()) {
        return;
      }
      try {
        const float value = std::stof(token);
        if (!(value >= -4.0F && value <= 4.0F)) {
          ok = false;
          return;
        }
        flag = true;
        dst = value;
      } catch (const std::exception&) {
        ok = false;
      }
    };
    parse_neck_weight(parts[50], hero_morph.override_ear_height, hero_morph.ear_height_weight);
    parse_neck_weight(parts[51], hero_morph.override_ear_size, hero_morph.ear_size_weight);
    parse_neck_weight(parts[52], hero_morph.override_neck_thickness,
                      hero_morph.neck_thickness_weight);
  }
  return ok;
}

OptionParseResult parse_viewer_options(int argc, char** argv) {
  OptionParseResult result;
  auto& area_name = result.options.area_name;
  auto& character_folder = result.options.character_folder;
  auto& load_save_path = result.options.load_save_path;
  auto& save_out_path = result.options.save_out_path;
  auto& save_slot = result.options.save_slot;
  auto& session_state_path = result.options.session_state_path;
  auto& documents_root = result.options.documents_root;
  auto& spawn_waypoint = result.options.spawn_waypoint;
  auto& use_object_tag = result.options.use_object_tag;
  auto& output = result.options.output;
  auto& limit = result.options.limit;
  auto& limit_given = result.options.limit_given;
  auto& width = result.options.width;
  auto& height = result.options.height;
  auto& distance = result.options.distance;
  auto& distance_given = result.options.distance_given;
  auto& supersample = result.options.supersample;
  auto& tag_filter = result.options.tag_filter;
  auto& floor_probes = result.options.floor_probes;
  auto& walk_test_steps = result.options.walk_test_steps;
  auto& path_query = result.options.path_query;
  auto& render_props = result.options.render_props;
  auto& render_rooms = result.options.render_rooms;
  auto& scene_flags_explicit = result.options.scene_flags_explicit;
  auto& eye_view = result.options.eye_view;
  auto& room_radius = result.options.room_radius;
  auto& look_at = result.options.look_at;
  auto& has_look_at = result.options.has_look_at;
  auto& yaw_override = result.options.yaw_override;
  auto& has_yaw = result.options.has_yaw;
  auto& pitch_override = result.options.pitch_override;
  auto& has_pitch = result.options.has_pitch;
  auto& exclude_models = result.options.exclude_models;
  auto& debug_ids = result.options.debug_ids;
  auto& use_vulkan = result.options.use_vulkan;
  auto& present_to_window = result.options.present_to_window;
  auto& debug_options = result.options.debug_options;
  auto& debug_noclip = result.options.debug_noclip;
  auto& fly_camera = result.options.fly_camera;
  auto& tile_shrink = result.options.tile_shrink;
  auto& show_markers = result.options.show_markers;
  auto& dump_every = result.options.dump_every;
  auto& walk_camera = result.options.walk_camera;
  auto& interactive = result.options.interactive;
  auto& frames = result.options.frames;
  auto& fps_arg = result.options.fps_arg;
  auto& auto_forward = result.options.auto_forward;
  auto& room_scale = result.options.room_scale;
  auto& exclude_flags = result.options.exclude_flags;
  auto& anim_name = result.options.anim_name;
  auto& anim_time = result.options.anim_time;
  auto& idle = result.options.idle;
  auto& cut_name = result.options.cut_name;
  auto& cut_time = result.options.cut_time;
  auto& conversation_turn_offset = result.options.conversation_turn_offset;
  auto& cut_requested = result.options.cut_requested;
  auto& cut_once = result.options.cut_once;
  auto& play_cut_requests = result.options.play_cut_requests;
  auto& queued_startup_cuts = result.options.queued_startup_cuts;
  auto& cut_hud_requested = result.options.cut_hud_requested;
  auto& apply_cut_final_name = result.options.apply_cut_final_name;
  auto& opening_talk_tags = result.options.opening_talk_tags;
  auto& plot_overrides = result.options.plot_overrides;
  auto& script_variables = result.options.script_variables;
  auto& cut_frames = result.options.cut_frames;
  auto& cut_fps = result.options.cut_fps;
  auto& cut_subtitles = result.options.cut_subtitles;
  auto& subtitles_level = result.options.subtitles_level;
  auto& cut_roles = result.options.cut_roles;
  auto& party_templates = result.options.party_templates;
  auto& party_slot_overrides = result.options.party_slot_overrides;
  auto& requested_owner = result.options.requested_owner;
  auto& player_template = result.options.player_template;
  auto& player_morph = result.options.player_morph;
  auto& hero_gender = result.options.hero_gender;
  auto& hero_race = result.options.hero_race;
  auto& hero_class = result.options.hero_class;
  auto& hero_name = result.options.hero_name;
  auto& hero_background = result.options.hero_background;
  auto& hero_properties = result.options.hero_properties;
  auto& hero_abilities = result.options.hero_abilities;
  auto& hero_ability_types = result.options.hero_ability_types;
  auto& hero_sound_set = result.options.hero_sound_set;
  auto& hero_portrait = result.options.hero_portrait;
  auto& hero_difficulty = result.options.hero_difficulty;
  auto& hero_morph = result.options.hero_morph;
  auto& hero_morph_blob = result.options.hero_morph_blob;
  auto& talk_requested = result.options.talk_requested;
  auto& talk_advance = result.options.talk_advance;
  auto& talk_start_node = result.options.talk_start_node;
  auto& font_path = result.options.font_path;
  auto& font_disabled = result.options.font_disabled;
  auto& no_hud = result.options.no_hud;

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
    } else if (argument == "--session-state" && index + 1 < argc) {
      session_state_path = argv[++index];
    } else if (argument == "--documents" && index + 1 < argc) {
      documents_root = argv[++index];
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
        result.ok = false;
        result.status = 2;
        return result;
      }
    } else if (argument == "--hero-race" && index + 1 < argc) {
      const std::string value = lower_text(argv[++index]);
      if (value == "human" || value == "elf" || value == "dwarf") {
        hero_race = value;
      } else {
        std::cerr << "dao-area-view: --hero-race expects human|elf|dwarf\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
    } else if (argument == "--hero-name" && index + 1 < argc) {
      hero_name = argv[++index];
    } else if (argument == "--hero-background" && index + 1 < argc) {
      const int value = std::stoi(argv[++index]);
      if (value < 0 || value > 5) {
        std::cerr << "dao-area-view: --hero-background expects 0..5\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
      hero_background = value;
    } else if (argument == "--hero-property" && index + 1 < argc) {
      const std::string spec = argv[++index];
      const auto equals = spec.find('=');
      if (equals == std::string::npos) {
        std::cerr << "dao-area-view: --hero-property expects <id>=<value>\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
      try {
        hero_properties[std::stoi(spec.substr(0, equals))] =
            std::stod(spec.substr(equals + 1));
      } catch (const std::exception&) {
        std::cerr << "dao-area-view: --hero-property expects <id>=<value>\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
    } else if (argument == "--hero-sound-set" && index + 1 < argc) {
      hero_sound_set = argv[++index];
    } else if (argument == "--hero-morph" && index + 1 < argc) {
      if (!parse_hero_morph_spec(argv[++index], hero_morph)) {
        std::cerr << "dao-area-view: --hero-morph expects 6, 18, 25, 35, 39, 50 or 53 "
                     "pipe-separated fields (hair|beard|hairtint|browtint|eyebrows|stubble"
                     "[|skin...][|eyes...][|nose...][|mouth...][|jaw...][|neck...])\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
    } else if (argument == "--hero-morph-blob" && index + 1 < argc) {
      hero_morph_blob = argv[++index];
    } else if (argument == "--hero-difficulty" && index + 1 < argc) {
      try {
        const int value = std::stoi(argv[++index]);
        if (value < 0 || value > 3) {
          throw std::out_of_range("hierarchy");
        }
        hero_difficulty = value;
      } catch (const std::exception&) {
        std::cerr << "dao-area-view: --hero-difficulty expects 0..3\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
    } else if (argument == "--hero-portrait" && index + 1 < argc) {
      const std::string spec = argv[++index];
      float values[7] = {-7.5F, 23.5F, 0.675F, 0.007F, 0.038F, 1.0F, 0.0F};
      int parsed = 0;
      std::size_t start = 0;
      auto next = [&]() -> bool {
        if (parsed >= 7 || start > spec.size()) {
          return false;
        }
        const std::size_t comma = spec.find(',', start);
        const std::string token =
            spec.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        try {
          values[parsed++] = std::stof(token);
        } catch (const std::exception&) {
          return false;
        }
        start = comma == std::string::npos ? spec.size() + 1 : comma + 1;
        return true;
      };
      bool ok = true;
      while (parsed < 7) {
        if (start > spec.size() || !next()) {
          ok = false;
          break;
        }
      }
      if (!ok) {
        std::cerr << "dao-area-view: --hero-portrait expects "
                     "pitch,yaw,distance,horizontal,vertical,background,expression\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
      hero_portrait.pitch = values[0];
      hero_portrait.yaw = values[1];
      hero_portrait.distance = values[2];
      hero_portrait.horizontal = values[3];
      hero_portrait.vertical = values[4];
      hero_portrait.background = values[5];
      hero_portrait.expression = values[6];
    } else if (argument == "--hero-ability" && index + 1 < argc) {
      try {
        const std::string spec = argv[++index];
        const auto colon = spec.find(':');
        const int id = std::stoi(spec.substr(0, colon));
        if (id > 0) {
          hero_abilities.push_back(id);
          if (colon != std::string::npos) {
            const int type = std::stoi(spec.substr(colon + 1));
            if (type >= 1 && type <= 3) {
              hero_ability_types[id] = type;
            }
          }
        }
      } catch (const std::exception&) {
        std::cerr << "dao-area-view: --hero-ability expects <id>[:<type>]\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
    } else if (argument == "--hero-class" && index + 1 < argc) {
      const std::string value = lower_text(argv[++index]);
      if (value == "warrior" || value == "rogue" || value == "mage") {
        hero_class = value;
      } else {
        std::cerr << "dao-area-view: --hero-class expects warrior|rogue|mage\n";
        result.ok = false;
        result.status = 2;
        return result;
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
    } else if (argument == "--play-cut-requests") {
      play_cut_requests = true;
    } else if (argument == "--queue-cut" && index + 1 < argc) {
      queued_startup_cuts.push_back(argv[++index]);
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
    } else if (argument == "--script-var" && index + 1 < argc) {
      const std::string pair = argv[++index];
      const auto equals = pair.find('=');
      if (equals == std::string::npos) {
        result.ok = false;
        result.error = "--script-var expects NAME=VALUE";
        return result;
      }
      script_variables.emplace_back(pair.substr(0, equals), pair.substr(equals + 1));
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
        result.ok = false;
        result.status = 2;
        return result;
      }
    } else if (argument == "--conversation-turn-offset" && index + 1 < argc) {
      const std::string text = argv[++index];
      if (std::sscanf(text.c_str(), "%lf,%lf,%lf", &conversation_turn_offset[0],
                      &conversation_turn_offset[1], &conversation_turn_offset[2]) != 3) {
        std::cerr << "dao-area-view: --conversation-turn-offset expects x,y,z\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
    } else if (argument == "--cut-role" && index + 1 < argc) {
      const std::string spec = argv[++index];
      const auto equals = spec.find('=');
      if (equals == std::string::npos || equals == 0 || equals + 1 >= spec.size()) {
        std::cerr << "dao-area-view: --cut-role expects <tag|role>=<utc>\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
      cut_roles.emplace_back(spec.substr(0, equals), spec.substr(equals + 1));
    } else if (argument == "--party") {
      if (index + 1 >= argc || std::string_view(argv[index + 1]).starts_with("--")) {
        std::cerr << "dao-area-view: --party expects a comma-separated active party in slot "
                     "order, e.g. --party player_placeholder_human_m,gen00fl_alistair,"
                     "gen00fl_dog (slot 0 is the leader; companions start at slot 1)\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
      std::string spec = argv[++index];
      std::size_t start = 0;
      while (start <= spec.size()) {
        const std::size_t comma = spec.find(',', start);
        std::string entry =
            spec.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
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
    } else if (argument == "--party-slot") {
      if (index + 1 >= argc || std::string_view(argv[index + 1]).starts_with("--")) {
        std::cerr << "dao-area-view: --party-slot expects <tag>=<slot> with slot 0..10\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
      const std::string spec = argv[++index];
      const std::size_t equals = spec.find('=');
      if (equals == std::string::npos || equals == 0 || equals + 1 >= spec.size()) {
        std::cerr << "dao-area-view: --party-slot expects <tag>=<slot> with slot 0..10\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
      std::string tag = spec.substr(0, equals);
      std::string slot_text = spec.substr(equals + 1);
      while (!tag.empty() && (tag.front() == ' ' || tag.front() == '\t')) {
        tag.erase(tag.begin());
      }
      while (!tag.empty() && (tag.back() == ' ' || tag.back() == '\t')) {
        tag.pop_back();
      }
      while (!slot_text.empty() && (slot_text.front() == ' ' || slot_text.front() == '\t')) {
        slot_text.erase(slot_text.begin());
      }
      while (!slot_text.empty() && (slot_text.back() == ' ' || slot_text.back() == '\t')) {
        slot_text.pop_back();
      }
      int slot = -1;
      const auto* begin = slot_text.data();
      const auto* end = begin + slot_text.size();
      const auto parsed = std::from_chars(begin, end, slot);
      if (tag.empty() || slot_text.empty() || parsed.ec != std::errc{} || parsed.ptr != end ||
          slot < 0 || slot >= 11) {
        std::cerr << "dao-area-view: --party-slot expects <tag>=<slot> with slot 0..10\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
      party_slot_overrides.emplace_back(lower_text(tag), slot);
    } else if (argument == "--controlled" && index + 1 < argc) {
      result.options.controlled_start = argv[++index];
    } else if (argument == "--attack" && index + 1 < argc) {
      result.options.attack_target = argv[++index];
    } else if (argument == "--formation-side") {
      if (index + 1 >= argc || std::string_view(argv[index + 1]).starts_with("--")) {
        std::cerr << "dao-area-view: --formation-side expects 0 or 1\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
      const std::string text = argv[++index];
      if (text == "0") {
        result.options.formation_side = 0;
      } else if (text == "1") {
        result.options.formation_side = 1;
      } else {
        std::cerr << "dao-area-view: --formation-side expects 0 or 1\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
    } else if (argument == "--formation-style") {
      if (index + 1 >= argc || std::string_view(argv[index + 1]).starts_with("--")) {
        std::cerr << "dao-area-view: --formation-style expects walk|arrival|tight1|tight2|tight3\n";
        result.ok = false;
        result.status = 2;
        return result;
      }
      const std::string style = lower_text(argv[++index]);
      if (style == "walk") {
        result.options.formation_table = dao::world::PartyFormationTable::walk;
      } else if (style == "arrival") {
        result.options.formation_table = dao::world::PartyFormationTable::arrival;
      } else if (style == "tight1") {
        result.options.formation_table = dao::world::PartyFormationTable::tight1;
      } else if (style == "tight2") {
        result.options.formation_table = dao::world::PartyFormationTable::tight2;
      } else if (style == "tight3") {
        result.options.formation_table = dao::world::PartyFormationTable::tight3;
      } else {
        std::cerr << "dao-area-view: --formation-style expects walk|arrival|tight1|tight2|tight3\n";
        result.ok = false;
        result.status = 2;
        return result;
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
      result.ok = false;
      result.status = 2;
      result.error = "dao-area-view: unknown argument " + std::string(argument) + "\n";
      return result;
    }
  }
  return result;
}

}  // namespace dao::viewer
