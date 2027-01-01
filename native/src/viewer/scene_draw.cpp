#include "viewer/scene_draw.hpp"

#include "viewer/lighting.hpp"

namespace dao::viewer {

// Draw all `fxe_*` effect emitters (fire/dust/fog/sun-beam cards) for one frame.
// Shared by the area viewer and the character-creation stage so both apply the
// same particle curves, tint and additive/alpha blend rules.
std::uint32_t draw_fx_cards(dao::render::Backend& backend,
                                          const Mat4& view_projection,
                                          const std::array<double, 3>& eye_render,
                                          const std::array<double, 3>& target_render,
                                          const std::vector<FxInstance>& fx_instances,
                                          std::map<std::string, FxKind>& fx_kinds,
                                          std::map<std::string, dao::render::Texture>& fx_textures,
                                          double fx_time) {
  const std::array<float, 3> fx_world_up{0.0F, 1.0F, 0.0F};
  std::array<float, 3> camera_forward{0.0F, 0.0F, -1.0F};
  {
    const std::array<float, 3> direction{static_cast<float>(target_render[0] - eye_render[0]),
                                         static_cast<float>(target_render[1] - eye_render[1]),
                                         static_cast<float>(target_render[2] - eye_render[2])};
    camera_forward = fx_normalise(direction);
  }
  std::array<float, 3> camera_right{
      camera_forward[1] * fx_world_up[2] - camera_forward[2] * fx_world_up[1],
      camera_forward[2] * fx_world_up[0] - camera_forward[0] * fx_world_up[2],
      camera_forward[0] * fx_world_up[1] - camera_forward[1] * fx_world_up[0]};
  camera_right = fx_normalise(camera_right);
  if (std::abs(camera_right[0]) + std::abs(camera_right[1]) + std::abs(camera_right[2]) < 1e-4F) {
    camera_right = {1.0F, 0.0F, 0.0F};
  }
  std::uint32_t fx_draws = 0;
  const char* fx_filter = std::getenv("DAO_FX_FILTER");
  const bool fx_disabled = std::getenv("DAO_NO_FX") != nullptr;
  for (const auto& fx : fx_instances) {
    if (fx_disabled) {
      break;
    }
    if (fx_filter != nullptr && fx.source.find(fx_filter) == std::string::npos &&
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
      const float age = std::fmod(static_cast<float>(fx_time) / fx.lifetime + phase, 1.0F);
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
      const float radius =
          fog_cards ? 5.2F * std::sqrt(random(2)) : fx.spawn_radius * std::sqrt(random(2));
      const float theta = random(3) * 6.28318530718F;
      const std::array<float, 3> spawn{
          radius * std::cos(theta), radius * std::sin(theta),
          fog_cards ? random(4) * 0.35F : (random(4) - 0.5F) * fx.spawn_height};
      const std::array<float, 3> local{fx.local_offset[0] + spawn[0], fx.local_offset[1] + spawn[1],
                                       fx.local_offset[2] + spawn[2]};
      const auto position = fx_transform_point(fx.world, local);
      std::array<float, 3> right = camera_right;
      std::array<float, 3> up = fx_world_up;
      if (fx.oriented) {
        const auto rotated_right = fx_rotate(fx.local_rotation, {1.0F, 0.0F, 0.0F});
        const auto rotated_up = fx_rotate(fx.local_rotation, {0.0F, 0.0F, 1.0F});
        right = fx_normalise(fx_transform_direction(fx.world, rotated_right));
        up = fx_normalise(fx_transform_direction(fx.world, rotated_up));
      }
      // Curve 6041 is the Y/height scale and 6042 is the X/width scale:
      // sun-beam cards are tall (6x) and narrow (1x) and the emitter
      // rotation tilts them into diagonal shafts.
      const float card_width = fx.base_width * scale_x * fx.scale;
      const float card_height = fx.base_height * scale_y * fx.scale * (fog_cards ? 0.38F : 1.0F);
      // Centred cards shift down by half their height; bottom-anchored
      // lamps/fog keep the quad base on the emitter.
      const float anchor_shift = (fx.bottom_anchor || fog_cards) ? 0.0F : -0.5F * card_height;
      Mat4 billboard;
      billboard.m[0] = right[0] * card_width;
      billboard.m[1] = right[1] * card_width;
      billboard.m[2] = right[2] * card_width;
      billboard.m[4] = up[0] * card_height;
      billboard.m[5] = up[1] * card_height;
      billboard.m[6] = up[2] * card_height;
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
          frame_index =
              static_cast<std::size_t>(random(5) * static_cast<float>(frame_count)) % frame_count;
        }
      }
      dao::render::DrawItem item;
      item.mesh = &kind.frames[frame_index];
      item.texture = &texture_it->second;
      item.lit = false;
      // Sun-beam cards are authored with tinted streaks but the shader reads
      // them as white light; use their luminance as the additive weight.
      item.tint_luminance = fx.oriented && kind.blend == dao::render::Blend::Additive;
      // Additive emitters stack dozens of cards per brazier in DAO's dense
      // fire fixtures; full-strength RGB clips the whole hearth to white and
      // loses flame structure. Scale point additive cards back so the hot core
      // stays readable (oriented sun-beam cards keep full strength).
      const char* fire_scale_env = std::getenv("DAO_FIRE_SCALE");
      const float fire_scale = fire_scale_env != nullptr ? std::strtof(fire_scale_env, nullptr) : 0.35F;
      const float additive_scale =
          (kind.blend == dao::render::Blend::Additive && !fx.oriented) ? fire_scale : 1.0F;
      const float intensity = color[3] * fx.brightness * additive_scale;
      if (kind.blend == dao::render::Blend::Alpha) {
        // Volumetric fog/cloud cards: RGB is the cloud colour (cooled
        // slightly toward the ambient blue from the source texture), alpha
        // comes from the texture mask times the emitter alpha curve.
        item.tint[0] = color[0] * 0.82F;
        item.tint[1] = color[1] * 0.92F;
        item.tint[2] = color[2] * 1.18F;
        item.tint[3] = 1.0F;
        item.colour = dao::render::Color{
            255, 255, 255, static_cast<std::uint8_t>(std::clamp(intensity * 255.0F, 0.0F, 255.0F))};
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
  return fx_draws;
}

void draw_area_scene(SceneDrawState& state, const dao::render::Mat4& view_projection,
                     const std::array<double, 3>& eye_render,
                     const std::array<double, 3>& target_render) {
  auto& backend = state.backend;
  const auto& render_width = state.render_width;
  const auto& render_height = state.render_height;
  const auto& has_sky = state.has_sky;
  const auto& sky_textured = state.sky_textured;
  auto& sky_mesh = state.sky_mesh;
  auto& sky_texture = state.sky_texture;
  auto& items = state.items;
  auto& animated_actors = state.animated_actors;
  const auto& doors = state.doors;
  const auto& cut_rigid_models = state.cut_rigid_models;
  auto& player_body = state.player_body;
  auto& walk_body = state.walk_body;
  const auto& fire_clock_start = state.fire_clock_start;
  auto& suppress_player_body = state.suppress_player_body;
  const auto& hover_glow_tag = state.hover_glow_tag;
  auto& hover_mouse_x = state.hover_mouse_x;
  auto& hover_mouse_y = state.hover_mouse_y;
  auto& hover_mouse_valid = state.hover_mouse_valid;
  const auto& interactable_props = state.interactable_props;
  const auto& fx_instances = state.fx_instances;
  auto& fx_kinds = state.fx_kinds;
  auto& fx_textures = state.fx_textures;
  std::chrono::steady_clock::time_point lap_t0 = std::chrono::steady_clock::now();
  static double prof_static_ms = 0.0, prof_actor_ms = 0.0, prof_doors_ms = 0.0, prof_player_ms = 0.0,
                prof_hover_ms = 0.0, prof_fx_ms = 0.0;
  static int prof_frames = 0;
  const auto lap = [&](double& acc) {
    const auto now = std::chrono::steady_clock::now();
    acc += std::chrono::duration<double, std::milli>(now - lap_t0).count();
    lap_t0 = now;
  };
  if (std::getenv("DAO_VK_DIAG") != nullptr) {
    std::fprintf(stderr, "draw_scene eye=%g,%g,%g target=%g,%g,%g items=%zu\n", eye_render[0],
                 eye_render[1], eye_render[2], target_render[0], target_render[1], target_render[2],
                 items.size());
  }
  {
    // Retail dynamic shadow map settings (ShadowMaps + LightManagerDefault):
    // direction from the active room's dynShadow record or the exterior ARL
    // sunlight, slices from the detail level (camera near / 7 / 20 default).
    dao::render::ShadowSettings shadow{};
    shadow.view_projection = view_projection;
    int detail = 2;
    if (const char* env = std::getenv("DAO_SHADOW_DETAIL")) {
      try {
        detail = std::stoi(env);
      } catch (const std::exception&) {
        detail = 2;
      }
    }
    switch (detail) {
      case 1:
        shadow.near_end = 5.0F;
        shadow.far_end = 15.0F;
        shadow.map_size = 512;
        break;
      case 3:
        shadow.near_end = 10.0F;
        shadow.far_end = 30.0F;
        shadow.map_size = 1024;
        break;
      default:
        shadow.near_end = 7.0F;
        shadow.far_end = 20.0F;
        shadow.map_size = 512;
        break;
    }
    shadow.blur_width = 0.35F;
    if (detail <= 0 || std::getenv("DAO_NO_SHADOWS") != nullptr ||
        std::getenv("DAO_UNLIT") != nullptr) {
      shadow.enabled = false;
    } else {
      std::array<float, 3> focus_area{};
      if (state.walk_body.has_value() && state.walk_body->ready()) {
        const auto position = state.walk_body->position();
        focus_area = {static_cast<float>(position[0]), static_cast<float>(position[1]),
                      static_cast<float>(position[2])};
      } else if (player_body.active && !suppress_player_body) {
        focus_area = {static_cast<float>(player_body.position[0]),
                      static_cast<float>(player_body.position[1]),
                      static_cast<float>(player_body.position[2])};
      } else {
        // target_render (Y-up) -> area (Z-up): (rx, ry, rz) -> (rx, -rz, ry).
        focus_area = {static_cast<float>(target_render[0]),
                      static_cast<float>(-target_render[2]),
                      static_cast<float>(target_render[1])};
      }
      const std::array<float, 3> focus_render{focus_area[0], focus_area[2], -focus_area[1]};
      std::array<float, 3> direction{};
      if (active_shadow_direction(focus_area, focus_render, direction)) {
        shadow.enabled = true;
        shadow.direction[0] = direction[0];
        shadow.direction[1] = direction[1];
        shadow.direction[2] = direction[2];
      }
    }
    static const bool shadow_debug = std::getenv("DAO_SHADOW_DEBUG") != nullptr;
    if (shadow_debug) {
      static int shadow_prints = 0;
      if (shadow_prints < 8) {
        std::fprintf(stderr, "shadow enabled=%d dir=%g,%g,%g near=%g far=%g size=%d\n",
                     shadow.enabled ? 1 : 0, shadow.direction[0], shadow.direction[1],
                     shadow.direction[2], shadow.near_end, shadow.far_end, shadow.map_size);
        ++shadow_prints;
      }
    }
    backend.set_shadow_settings(shadow);
  }
  backend.begin_frame(render_width, render_height, dao::render::Color{24, 26, 30, 255});
  if (has_sky && std::getenv("DAO_NO_SKY") == nullptr) {
    dao::render::DrawItem sky;
    sky.mesh = &sky_mesh;
    sky.texture = sky_textured && sky_texture.width > 0 ? &sky_texture : nullptr;
    sky.lit = false;
    sky.depth_test = false;
    sky.colour = dao::render::Color{255, 255, 255, 255};
    sky.transform =
        Mat4::multiply(view_projection, Mat4::translation(static_cast<float>(eye_render[0]),
                                                          static_cast<float>(eye_render[1]),
                                                          static_cast<float>(eye_render[2])));
    sky.debug_name = "sky";
    backend.draw(sky);
  }
  for (auto& entry : items) {
    entry.transform = view_projection;
    // Static level batches store render-space vertices and render-space lights,
    // so the lighting-space camera is eye_render itself.
    entry.view_position[0] = static_cast<float>(eye_render[0]);
    entry.view_position[1] = static_cast<float>(eye_render[1]);
    entry.view_position[2] = static_cast<float>(eye_render[2]);
    entry.view_position[3] = 1.0F;
    backend.draw(entry);
  }
  lap(prof_static_ms);
  for (auto& actor : animated_actors) {
    // Gameplay weapon models ride their owner's Prop01/Prop02 skeleton node
    // (owner skeleton pose was updated by the host before this draw pass).
    if (actor != nullptr && actor->equip_weapon_model) {
      bool visible = false;
      if (actor->equip_weapon_owner_player) {
        if (player_body.active && !suppress_player_body) {
          if (const Mat4* node = player_body.node_world(actor->equip_weapon_node);
              node != nullptr) {
            actor->world = Mat4::multiply(player_body.placement_world(), *node);
            visible = true;
          }
        }
      } else if (actor->equip_owner_body != nullptr) {
        ActorBody* owner = actor->equip_owner_body;
        if (const Mat4* node = owner->cut_node_world(actor->equip_weapon_node);
            node != nullptr) {
          actor->world = Mat4::multiply(owner->world, *node);
          visible = owner->cut_actor_visible && !owner->dead && owner->actor_active;
        }
      }
      actor->cut_actor_visible = visible;
    }
  }
  for (auto& actor : animated_actors) {
    const bool glow = !hover_glow_tag.empty() && !actor->equip_weapon_model &&
                      lower_text(actor->source_tag) == hover_glow_tag;
    actor->draw(backend, view_projection, glow, state.hover_glow_hostile, eye_render);
  }
  lap(prof_actor_ms);
  for (const auto& door : doors) {
    door.draw(backend, view_projection, eye_render);
  }
  for (const auto& cutdoor : cut_rigid_models) {
    cutdoor.draw(backend, view_projection, eye_render);
  }
  lap(prof_doors_ms);
  if (!suppress_player_body) {
    player_body.draw(backend, view_projection, eye_render);
  }
  lap(prof_player_ms);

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
      const double forward_len =
          std::sqrt(forward[0] * forward[0] + forward[1] * forward[1] + forward[2] * forward[2]);
      if (forward_len > 1e-9) {
        for (double& value : forward) {
          value /= forward_len;
        }
        const std::array<double, 3> world_up_render{0.0, 1.0, 0.0};
        std::array<double, 3> right{
            forward[1] * world_up_render[2] - forward[2] * world_up_render[1],
            forward[2] * world_up_render[0] - forward[0] * world_up_render[2],
            forward[0] * world_up_render[1] - forward[1] * world_up_render[0]};
        const double right_len =
            std::sqrt(right[0] * right[0] + right[1] * right[1] + right[2] * right[2]);
        if (right_len > 1e-9) {
          for (double& value : right) {
            value /= right_len;
          }
          const std::array<double, 3> up{right[1] * forward[2] - right[2] * forward[1],
                                         right[2] * forward[0] - right[0] * forward[2],
                                         right[0] * forward[1] - right[1] * forward[0]};
          const double aspect = static_cast<double>(render_width) / render_height;
          const double tan_half = std::tan(0.45);
          const double ndc_x = static_cast<double>(hover_mouse_x) / render_width * 2.0 - 1.0;
          const double ndc_y = 1.0 - static_cast<double>(hover_mouse_y) / render_height * 2.0;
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
          if (ray_origin_area[axis] < minimum[axis] || ray_origin_area[axis] > maximum[axis]) {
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
        if (walk_body->world->raycast(ray_origin_area, ray_direction_area, near_distance, hit) &&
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
      const float pick_area = std::max(1.0F, max_x - min_x) * std::max(1.0F, max_y - min_y);
      if (pick_area < best_area) {
        best_area = pick_area;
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
                                  const dao::render::Texture* texture, const Mat4& world_base,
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
      std::chrono::duration<double>(std::chrono::steady_clock::now() - fire_clock_start).count();
  lap(prof_hover_ms);
  const std::uint32_t fx_draws =
      draw_fx_cards(backend, view_projection, eye_render, target_render, fx_instances,
                    fx_kinds, fx_textures, fx_time);
  if (std::getenv("DAO_DRAW_PROFILE") != nullptr) {
    ++prof_frames;
    if (prof_frames % 120 == 0) {
      std::fprintf(stderr,
                   "draw profile: static %.2f actor %.2f doors %.2f player %.2f hover %.2f fx %.2f ms\n",
                   prof_static_ms / 120.0, prof_actor_ms / 120.0, prof_doors_ms / 120.0,
                   prof_player_ms / 120.0, prof_hover_ms / 120.0, prof_fx_ms / 120.0);
      prof_static_ms = prof_actor_ms = prof_doors_ms = prof_player_ms = prof_hover_ms = prof_fx_ms = 0.0;
    }
    lap_t0 = std::chrono::steady_clock::now();
    lap(prof_fx_ms);
  }
  if (std::getenv("DAO_AREA_DEBUG") != nullptr && fx_draws > 0) {
    static bool reported_fx = false;
    if (!reported_fx) {
      std::cerr << "fx emitters " << fx_instances.size() << " draws " << fx_draws << std::endl;
      reported_fx = true;
    }
  }
}

}  // namespace dao::viewer
