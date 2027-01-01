#pragma once
// actors viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/scene.hpp"
#include "viewer/appearance.hpp"
#include "viewer/material.hpp"
#include "viewer/room.hpp"
#include "viewer/lighting.hpp"
#include "viewer/look_at.hpp"

namespace dao::viewer {
/// Shared character-material textures. Many NPC bodies reference the same
    /// materials, so decode each diffuse/tint mask once and point every actor's
    /// DrawItems at the shared Texture rather than copying RGBA data per actor.
    struct MaterialCache {
    struct Entry {
      dao::render::Texture texture;
      dao::render::Texture tint_mask;
      dao::render::Texture normal_map;
      dao::render::Texture specular_mask;
      bool alpha_test = false;
      int tint_class = 0;
      float falloff[4] = {0.0F, 0.0F, 1.5F, 1.5F};
      float specular_mult = 1.0F;
    };

    const ResourceManager* manager = nullptr;
    std::map<std::string, Entry> entries;

    explicit MaterialCache(const ResourceManager& resource_manager) : manager(&resource_manager) {}

    const Entry& get(const std::string& material_name) {
      const auto found = entries.find(material_name);
      if (found != entries.end()) {
        return found->second;
      }
      Entry entry;
      static_cast<void>(load_diffuse(*manager, material_name, entry.texture, entry.alpha_test,
                                     entry.tint_class, entry.tint_mask));
      static_cast<void>(load_material_shading(*manager, material_name, entry.normal_map,
                                              entry.specular_mask, entry.falloff,
                                              entry.specular_mult));
      return entries.emplace(material_name, std::move(entry)).first->second;
    }
    };

    /// The game's own door clips, selected from the template's `.anb` blend
    /// tree (``door_closetoopen`` / ``door_opentoclose`` / ``door_open`` /
    /// ``door_close``). Empty clips fall back to the static closed pose.
    struct DoorClipSet {
    std::optional<dao::world::Animation> open;
    std::optional<dao::world::Animation> close;
    std::optional<dao::world::Animation> open_idle;
    std::optional<dao::world::Animation> closed_idle;
    };


[[nodiscard]] std::optional<dao::world::Animation> load_door_clip(
        const ResourceManager& manager, const std::string& clip_name);


[[nodiscard]] DoorClipSet load_door_clips(const ResourceManager& manager,
                                              const std::string& anb_name);

    /// An interactable door: kept out of the static scene accumulator so its
    /// leaves can swing open/closed in real time, and so its `.phy` colliders
    /// can be removed while it is open.
    struct DoorBody {
    struct Leaf {
      dao::render::MeshData mesh;
      dao::render::Texture texture;
      dao::render::Texture tint_mask;
      bool alpha_test = false;
      int tint_class = 0;
      bool cast_shadow = false;
      bool receive_shadow = false;
      float hinge_x = 0.0F;
      std::string channel;  ///< animation node name without ``_rotation``
      float tint[4] = {1.0F, 1.0F, 1.0F, 1.0F};
      bool tint_luminance = false;
      dao::render::Color colour{255, 255, 255, 255};
    };

    std::size_t object_index = 0;
    std::string tag;
    std::string template_resref;
    std::string mesh_name;
    std::array<double, 3> position{0.0, 0.0, 0.0};
    std::array<double, 4> orientation{0.0, 0.0, 0.0, 1.0};
    Mat4 base{};
    std::vector<Leaf> leaves;
    DoorClipSet clips;
    double clip_time = 0.0;
    bool moving = false;
    bool open = false;
    bool useable = false;
    bool locked = false;
    bool key_required = false;
    int pick_lock = 0;
    std::array<float, 3> bounds_min{};
    std::array<float, 3> bounds_max{};
    std::array<float, 3> render_center{};
    dao::world::PlaceableCollision collision;
    std::vector<dao::physics::World::BodyId> collision_bodies;
    // A static cut actor whose rigid sub-meshes are animated by cut .ani
    // channels (e.g. the Human Noble intro double doors): rendered through
    // this door leaf path with the sampled cut clip instead of the ARE door
    // clip set, and the matching ARE placeable is skipped so it does not draw
    // a duplicate static closed door.
    bool cut_animated = false;
    /// Room whose `_ll` level lights/ambient light this door (-1 = default fill).
    int lighting_room = -1;
    int cut_actor_slot = -1;
    const dao::world::Animation* cut_clip_override = nullptr;
    double cut_clip_time = 0.0;
    bool cut_visible = true;
    /// Dialogue line cuts reuse the ARE door body slot for the line cut's
    /// placed door leaves; the static ARE door is hidden until the cut ends.
    bool hidden = false;

    [[nodiscard]] bool active() const noexcept { return !leaves.empty(); }

    static const dao::world::AnimChannel* find_channel(const dao::world::Animation* clip,
                                                       const std::string& node) {
      if (clip == nullptr) {
        return nullptr;
      }
      std::string wanted = node;
      std::transform(wanted.begin(), wanted.end(), wanted.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      for (const auto& channel : clip->channels) {
        if (!channel.rotation) {
          continue;
        }
        std::string channel_node = dao::world::channel_node_name(channel.name);
        std::transform(channel_node.begin(), channel_node.end(), channel_node.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (channel_node == wanted) {
          return &channel;
        }
      }
      return nullptr;
    }

    void advance(double dt) {
      if (!moving) {
        return;
      }
      const auto* clip = open ? (clips.open ? &*clips.open : nullptr)
                              : (clips.close ? &*clips.close : nullptr);
      if (clip == nullptr) {
        moving = false;
        return;
      }
      clip_time += dt;
      if (clip_time >= clip->length) {
        clip_time = clip->length;
        moving = false;
      }
    }

    void draw_impl(dao::render::Backend& backend, const Mat4& view_projection,
                   bool highlight, const std::array<double, 3>& eye_render = {0.0, 0.0, 0.0}) const {
      if (!active() || hidden || (cut_animated && !cut_visible)) {
        return;
      }
      const std::array<float, 3> eye_area{static_cast<float>(eye_render[0]),
                                          static_cast<float>(-eye_render[2]),
                                          static_cast<float>(eye_render[1])};
      if (!cut_clip_override && open && !clips.open && !clips.open_idle) {
        // Template has no usable open clip (e.g. a simple pantry door whose
        // .anb is missing): hide the closed leaf instead of drawing a closed
        // door over an open collision state.
        return;
      }
      const dao::world::Animation* active_clip = nullptr;
      double sample_time = 0.0;
      if (cut_animated) {
        active_clip = cut_clip_override;
        sample_time = cut_clip_time;
      } else if (moving) {
        active_clip = open ? (clips.open ? &*clips.open : nullptr)
                           : (clips.close ? &*clips.close : nullptr);
        sample_time = clip_time;
      } else if (open) {
        if (clips.open_idle) {
          active_clip = &*clips.open_idle;
          sample_time = 0.0;
        } else if (clips.open) {
          active_clip = &*clips.open;
          sample_time = clips.open->length;
        }
      } else if (clips.closed_idle) {
        active_clip = &*clips.closed_idle;
        sample_time = 0.0;
      }
      Mat4 highlight_scale{};
      if (highlight) {
        const float scale = 1.015F;
        highlight_scale.m[0] = scale;
        highlight_scale.m[5] = scale;
        highlight_scale.m[10] = scale;
        highlight_scale.m[12] = (1.0F - scale) * render_center[0];
        highlight_scale.m[13] = (1.0F - scale) * render_center[1];
        highlight_scale.m[14] = (1.0F - scale) * render_center[2];
      }
      for (const auto& leaf : leaves) {
        Mat4 local{};
        if (const auto* channel = find_channel(active_clip, leaf.channel)) {
          const auto quaternion = dao::world::sample_channel(*channel, sample_time);
          const double x = quaternion[0];
          const double y = quaternion[1];
          const double z = quaternion[2];
          const double w = quaternion[3];
          const double xx = x * x;
          const double yy = y * y;
          const double zz = z * z;
          const double xy = x * y;
          const double xz = x * z;
          const double yz = y * z;
          const double xw = x * w;
          const double yw = y * w;
          const double zw = z * w;
          local.m[0] = static_cast<float>(1.0 - 2.0 * (yy + zz));
          local.m[1] = static_cast<float>(2.0 * (xy + zw));
          local.m[2] = static_cast<float>(2.0 * (xz - yw));
          local.m[4] = static_cast<float>(2.0 * (xy - zw));
          local.m[5] = static_cast<float>(1.0 - 2.0 * (xx + zz));
          local.m[6] = static_cast<float>(2.0 * (yz + xw));
          local.m[8] = static_cast<float>(2.0 * (xz + yw));
          local.m[9] = static_cast<float>(2.0 * (yz - xw));
          local.m[10] = static_cast<float>(1.0 - 2.0 * (xx + yy));
          local.m[12] = leaf.hinge_x - local.m[0] * leaf.hinge_x;
          local.m[13] = -local.m[1] * leaf.hinge_x;
          local.m[14] = -local.m[2] * leaf.hinge_x;
          local.m[15] = 1.0F;
        }
        Mat4 world = Mat4::multiply(base, local);
        if (highlight) {
          world = Mat4::multiply(highlight_scale, world);
        }
        const Mat4 combined = Mat4::multiply(view_projection, world);
        Mat4 normal_matrix = world;
        normal_matrix.m[12] = 0.0F;
        normal_matrix.m[13] = 0.0F;
        normal_matrix.m[14] = 0.0F;
        dao::render::DrawItem item;
        item.mesh = &leaf.mesh;
        if (highlight) {
          if (leaf.texture.width > 0) {
            item.texture = &leaf.texture;
            item.lit = true;
            item.tint_luminance = true;
            item.tint[0] = 1.35F;
            item.tint[1] = 1.10F;
            item.tint[2] = 2.30F;
            item.tint[3] = 1.0F;
            item.alpha_test = leaf.alpha_test;
            item.blend = dao::render::Blend::Opaque;
          } else {
            item.texture = nullptr;
            item.lit = false;
            item.colour = dao::render::Color{100, 140, 255, 255};
          }
          item.debug_name = "hover_glow";
        } else {
          item.texture = leaf.texture.width > 0 ? &leaf.texture : nullptr;
          item.tint_mask = leaf.tint_mask.width > 0 ? &leaf.tint_mask : nullptr;
          item.lit = std::getenv("DAO_UNLIT") == nullptr;
          item.alpha_test = leaf.alpha_test;
          item.cast_shadow = leaf.cast_shadow &&
                             (scene_sun_enabled() ||
                              std::getenv("DAO_SHADOW_STATIC_INTERIOR") != nullptr);
          item.receive_shadow = leaf.receive_shadow;
          item.debug_name = mesh_name.c_str();
          std::copy(std::begin(leaf.tint), std::end(leaf.tint), item.tint);
          item.tint_luminance = leaf.tint_luminance;
          item.colour = leaf.colour;
        }
        item.transform = combined;
        item.normals = normal_matrix;
        if (!highlight && std::getenv("DAO_UNLIT") == nullptr) {
          // Static1/Prop1 world lighting for door leaves: same room point lights
          // + ambient + per-pixel normal/spec maps as nearby wall batches.
          item.world = world;
          item.world_lit = true;
          item.lighting = level_lighting_for_room(lighting_room);
          apply_scene_fog(item);
          item.view_position[0] = eye_area[0];
          item.view_position[1] = eye_area[1];
          item.view_position[2] = eye_area[2];
          item.view_position[3] = 1.0F;
        }
        backend.draw(item);
      }
    }

    void draw(dao::render::Backend& backend, const Mat4& view_projection,
              const std::array<double, 3>& eye_render = {0.0, 0.0, 0.0}) const {
      draw_impl(backend, view_projection, false, eye_render);
    }

    void draw_highlight(dao::render::Backend& backend, const Mat4& view_projection) const {
      draw_impl(backend, view_projection, true);
    }
    };

    /// A non-door placeable that the template marks as usable: its geometry is
    /// kept separately so hovering it can draw the same blue-violet textured
    /// glow as doors/chests in the original.
    struct InteractableProp {
    struct Part {
      dao::render::MeshData mesh;
      dao::render::Texture texture;
      dao::render::Texture tint_mask;
      bool alpha_test = false;
      int tint_class = 0;
    };

    std::size_t object_index = 0;
    std::string tag;
    bool useable = false;
    bool locked = false;
    bool key_required = false;
    int pick_lock = 0;
    std::array<float, 3> bounds_min{};
    std::array<float, 3> bounds_max{};
    std::array<float, 3> render_center{};
    Mat4 base{};
    std::vector<Part> parts;
    };

    struct FaceBinding {
      std::size_t node_index = 0;
      std::string bone;
      int level = 0;
    };

    /// One placed NPC kept in model space so its skeleton can idle in real time
    /// through the per-bone palette. All humanoid actors share a material texture
    /// cache; each actor keeps its own phase, tint and bone palette.
    struct ActorBody {
    bool active = false;
    /// Runtime `SetObjectActive` state: inactive/destroyed creatures are not drawn.
    bool actor_active = true;
    Accumulator geometry;
    std::vector<dao::render::MeshData> live;
    std::vector<dao::render::DrawItem> items;
    Mat4 world{};
    Mat4 home_world{};
    std::string source_tag;
    const dao::world::Skeleton* skeleton = nullptr;
    const dao::world::Animation* clip = nullptr;
    double animation_time = 0.0;
    /// Idle/walk/run clips the follower controller switches between; the idle
    /// pointer keeps the ambient clip loaded at area bind time.
    const dao::world::Animation* idle_clip = nullptr;
    const dao::world::Animation* walk_clip = nullptr;
    const dao::world::Animation* run_clip = nullptr;
    bool follower_clips_initialized = false;
    bool follower_moving = false;
    bool follower_running = false;
    double animation_rate = 1.0;
    std::vector<dao::physics::Pose> previous_local;
    double transition_remaining = 0.0;
    static constexpr double kTransitionSeconds = 0.22;
    // Ambient NPCs in cut playback sample their idle/pattern loop at
    // ambient_base_time + cut_time so they advance with the cut and reset
    // deterministically on replay/loop.
    double ambient_base_time = 0.0;
    std::string hair_tint;
    std::string skin_tint;
    std::string eye_tint;
    std::string face_diffuse_override;
    std::string face_age_diffuse_override;
    std::string face_normal_override;
    std::string face_age_normal_override;
    float face_age_weight = 0.0F;
    std::array<std::array<float, 4>, 10> face_tint_mask_colours{};
    bool has_face_tint_mask_colours = false;
    std::string face_brow_stubble_override;
    std::string face_tattoo_mask_override;
    std::array<float, 4> face_tattoo_weights{};
    std::array<float, 4> face_tattoo_colour{0.0F, 0.0F, 0.0F, 1.0F};
    bool has_face_tattoo = false;
    std::array<std::array<float, 4>, 2> facial_hair_weights{};
    std::array<float, 4> facial_hair_colour{};
    bool has_facial_hair = false;
    /// Morph-owned blended textures referenced by DrawItems (unique_ptr keeps
    /// the addresses stable across vector growth).
    std::vector<std::unique_ptr<dao::render::Texture>> morph_textures;
    std::vector<dao::render::Mat4> palette;
    /// Precomputed channel -> skeleton node maps per clip (skeleton is fixed
    /// for a body). The naive per-frame name lookup allocated two strings per
    /// channel/node pair and dominated host frame time with dozens of NPCs.
    struct ClipChannelMap {
      std::uint64_t digest = 0;
      std::size_t channels = 0;
      std::vector<std::int32_t> nodes;
    };
    std::map<const dao::world::Animation*, ClipChannelMap> clip_channel_maps;
    const dao::world::Skeleton* channel_map_skeleton = nullptr;
    /// Reused per-frame storage (poses, world poses, skin matrices, cut pose
    /// channels) so 50+ animated bodies do not churn megabytes per frame.
    std::vector<dao::physics::Pose> pose_scratch;
    std::vector<dao::physics::Pose> seam_scratch;
    std::vector<dao::physics::Pose> action_base_scratch;
    std::vector<dao::physics::Pose> world_scratch;
    std::vector<dao::physics::Pose> skin_scratch;
    std::vector<std::array<double, 3>> cut_translations_scratch;
    std::vector<std::array<double, 4>> cut_rotations_scratch;
    std::vector<std::array<double, 3>> cut_bind_translations_scratch;

    const std::vector<std::int32_t>& channel_nodes_for(const dao::world::Animation& animation) {
      if (channel_map_skeleton != skeleton) {
        channel_map_skeleton = skeleton;
        clip_channel_maps.clear();
      }
      auto it = clip_channel_maps.find(&animation);
      if (it == clip_channel_maps.end() || it->second.channels != animation.channels.size() ||
          it->second.digest != animation.digest) {
        ClipChannelMap entry;
        entry.channels = animation.channels.size();
        entry.digest = animation.digest;
        entry.nodes = dao::world::bind_channel_nodes(animation, *skeleton);
        it = clip_channel_maps.insert_or_assign(&animation, std::move(entry)).first;
      }
      return it->second.nodes;
    }

    void cuts_scratch_resize() {
      const std::size_t count = skeleton == nullptr ? 0 : skeleton->nodes.size();
      cut_translations_scratch.resize(count);
      cut_rotations_scratch.resize(count);
      cut_bind_translations_scratch.resize(count);
    }
    /// Model-space world matrices of skeleton nodes from the last posed frame
    /// (bind pose or cut layers), used to attach linked static cut models.
    std::vector<dao::render::Mat4> cut_node_worlds;
    bool cut_static_model = false;
    int cut_link_target_actor_id = -1;
    std::string cut_link_node;
    bool cut_weapon_model = false;
    int cut_weapon_parent_slot = -1;
    int cut_weapon_slot = 0;
    std::string cut_weapon_node;

    /// Gameplay equipment weapon (not a cutscene actor): geometry attached to
    /// the owning creature body's hand/back skeleton node each frame. The
    /// drawn/sheathed node names come from bitm_base + weaponparts.gda.
    bool equip_weapon_model = false;
    ActorBody* equip_owner_body = nullptr;  ///< area actor owner (null for player)
    bool equip_weapon_owner_player = false;
    /// Currently active skeleton node (switches at equip/unequip events).
    std::string equip_weapon_node;
    std::string equip_weapon_sheathed_node;
    std::string equip_weapon_drawn_node;
    int equip_weapon_slot = 0;

    void set_combat_stance(bool enabled) {
      const bool has_stance =
          stance_idle_clip != nullptr || stance_walk_clip != nullptr || stance_run_clip != nullptr;
      if (enabled) {
        if (!has_stance) {
          return;
        }
        if (!combat_stance) {
          base_idle_clip = idle_clip;
          base_walk_clip = walk_clip;
          base_run_clip = run_clip;
          combat_stance = true;
        }
        idle_clip = stance_idle_clip != nullptr ? stance_idle_clip : base_idle_clip;
        walk_clip = stance_walk_clip != nullptr ? stance_walk_clip : base_walk_clip;
        run_clip = stance_run_clip != nullptr ? stance_run_clip : base_run_clip;
      } else if (combat_stance) {
        idle_clip = base_idle_clip;
        walk_clip = base_walk_clip;
        run_clip = base_run_clip;
        combat_stance = false;
        if (idle_clip != nullptr && clip != idle_clip && action_clip == nullptr) {
          switch_animation_clip(idle_clip, 1.0);
        }
      }
    }

    /// Combat animation tree resolved from the creature's weapon set, and the
    /// exploration tree used as ``die`` fallback. Loaded lazily by the host.
    std::string combat_tree;
    std::string die_tree;
    std::string movement_tree;
    std::string overlay_tree;
    /// Appearance model height (``apr_base`` 10038/10039); kept for future
    /// posture/line-of-sight work, currently unused by combat AI.
    double height = 1.8;
    /// Appearance movement speeds (``apr_base`` game/anim columns) for AI
    /// chase locomotion and clip playback rates.
    double walk_speed = 1.54;
    double run_speed = 6.0;
    double walk_animation_rate = 1.0;
    double run_animation_rate = 1.0;
    /// Combat movement speeds (`apr_base` `Game_CombatSpeed` /
    /// `Game_CombatStrafeSpeed`).
    double combat_speed = 0.0;
    double combat_strafe_speed = 0.0;
    /// `apr_base` 10066 personal-space radius (0.35 m for humans).
    double personal_space = 0.35;
    /// Combat movement clip rates (`game_*_speed / anim_combat_speed`).
    double combat_walk_rate = 1.0;
    double combat_run_rate = 1.0;
    /// Draw/sheath full-body action suppresses locomotion translation.
    bool action_locks_movement = false;
    /// Combat-ready stance (drawn weapon in hand). `idle_clip`/`walk_clip`/
    /// `run_clip` are swapped to these while `combat_stance` is active and
    /// restored afterwards.
    const dao::world::Animation* stance_idle_clip = nullptr;
    const dao::world::Animation* stance_walk_clip = nullptr;
    const dao::world::Animation* stance_run_clip = nullptr;
    const dao::world::Animation* base_idle_clip = nullptr;
    const dao::world::Animation* base_walk_clip = nullptr;
    const dao::world::Animation* base_run_clip = nullptr;
    bool combat_stance = false;
    bool stance_prepared = false;

    /// One cutscene animation layer: a clip sampled at a cut time with its
    /// weight curve (0..1).  Layers are combined per skeleton channel.
    struct ClipLayer {
      const dao::world::Animation* animation = nullptr;
      double time = 0.0;
      double weight = 1.0;
    };
    std::vector<ClipLayer> cut_layers;
    bool use_cut_layers = false;
    bool cut_actor_visible = true;
    bool dead = false;
    int cut_actor_index = -1;
    std::string cut_actor_tag;
    // Head tracking (LookAt): additive lookcenter/lookup/lookdown clips driven
    // by ActionHeadtracking (type 28) through the engine smoothing controller.
    const LookAtResources* look_at = nullptr;
    LookAtState look_at_state;
    int eye_node_index = -1;
    std::array<double, 3> eye_local{0.0, 0.0, 0.0};
    bool has_eye_node = false;
    LaQuat eye_hook_local_rotation{0.0, 0.0, 0.0, 1.0};
    LaQuat eye_hook_model_rotation{0.0, 0.0, 0.0, 1.0};
    bool has_eye_model_rotation = false;
    // Real LookAt eye hook: .mmh `crst` hook 5 (CrustHook1, child of Head);
    // fallback hook 6 then 1 per LookAt::GetModelEyePlacement.
    bool has_eye_hook = false;
    int eye_hook_priority = 99;
    std::string eye_hook_parent;
    std::array<double, 3> eye_hook_translation{0.0, 0.0, 0.0};
    int eye_hook_parent_index = -1;
    // FaceFX face rig: blueprint (from the UHM head hierarchy's 6248 field),
    // skeleton-node bindings and the pose evaluated for the current frame.
    std::string facial_blueprint_name;
    const dao::world::FxActorBlueprint* face_blueprint = nullptr;
    std::vector<FaceBinding> face_bindings;
    std::map<std::string, dao::world::FaceBonePose> face_pose;
    int face_level = 0;

    static constexpr double kLoopFadeSeconds = 0.2;

    static double smoothstep(double alpha) {
      const double value = std::clamp(alpha, 0.0, 1.0);
      return value * value * (3.0 - 2.0 * value);
    }

    void finalize(const ResourceManager& manager, MaterialCache& materials) {
      if (geometry.batches.empty()) {
        return;
      }
      float hair_colour[4] = {1.0F, 1.0F, 1.0F, 1.0F};
      float skin_colour[4] = {1.0F, 1.0F, 1.0F, 1.0F};
      float eye_colour[4] = {1.0F, 1.0F, 1.0F, 1.0F};
      const bool hair_ok = read_tint(manager, hair_tint, 14000, hair_colour);
      const bool skin_ok = read_tint(manager, skin_tint, 14006, skin_colour);
      const bool eye_ok = read_tint(manager, eye_tint, 14000, eye_colour);
      live.reserve(geometry.batches.size());
      items.reserve(geometry.batches.size());
      for (auto& [name, batch] : geometry.batches) {
        // Accumulator keys are composite (material + room lights + lightmap
        // atlas); the actual material name lives on the batch. Using the map
        // key here made actor materials fail to resolve and rendered every
        // character with the white fallback texture.
        const std::string& material_name = batch.material.empty() ? name : batch.material;
        const auto& material = materials.get(material_name);
        const float* source = nullptr;
        std::string lowered_name = material_name;
        std::transform(lowered_name.begin(), lowered_name.end(), lowered_name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const bool face_material =
            material.tint_class == 2 && lowered_name.find("_hed") != std::string::npos;
        const bool bake_face_palette =
            face_material && has_face_tint_mask_colours && material.tint_mask.width > 0;
        bool facial_hair_active = false;
        if (face_material && has_facial_hair) {
          for (const auto& weights : facial_hair_weights) {
            for (const float value : weights) {
              if (std::fabs(value) > 0.001F) {
                facial_hair_active = true;
              }
            }
          }
        }
        if (material.tint_class == 1 && hair_ok) {
          source = hair_colour;
          batch.tint_luminance = true;
        } else if (material.tint_class == 2 && skin_ok) {
          if (!bake_face_palette &&
              (material.tint_mask.width > 0 || lowered_name.find("_nud") != std::string::npos ||
               lowered_name.find("_hed") != std::string::npos ||
               lowered_name.find("_hnd") != std::string::npos)) {
            source = skin_colour;
          }
        } else if (material.tint_class == 3 && eye_ok) {
          source = eye_colour;
        }
        if (source != nullptr) {
          std::copy(source, source + 4, batch.tint);
        } else if (bake_face_palette) {
          for (float& component : batch.tint) {
            component = 1.0F;
          }
        }
        if (std::getenv("DAO_MORPH_DEBUG") != nullptr &&
            (lowered_name.find("_hed") != std::string::npos || material.tint_class == 2)) {
          std::fprintf(stderr,
                       "finalize skin material=%s class=%d tex=%dx%d hed=%d palette=%d "
                       "hair=%d face=%s age=%s w=%g\n",
                       material_name.c_str(), material.tint_class, material.texture.width,
                       material.texture.height, face_material ? 1 : 0,
                       bake_face_palette ? 1 : 0, facial_hair_active ? 1 : 0,
                       face_diffuse_override.c_str(), face_age_diffuse_override.c_str(),
                       face_age_weight);
        }
        dao::render::Texture face_override;
        bool has_face_override = false;
        if (face_material &&
            (!face_diffuse_override.empty() || bake_face_palette || facial_hair_active)) {
          dao::render::Texture base_face;
          auto dds_name = [](std::string raw) {
            std::transform(raw.begin(), raw.end(), raw.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (raw.size() < 4 || raw.compare(raw.size() - 4, 4, ".dds") != 0) {
              raw += ".dds";
            }
            return raw;
          };
          bool loaded = false;
          if (!face_diffuse_override.empty()) {
            loaded = load_dds_resource(manager, dds_name(face_diffuse_override), base_face);
          } else if (material.texture.width > 0 && material.texture.height > 0) {
            base_face = material.texture;
            loaded = true;
          }
          if (loaded && !face_age_diffuse_override.empty() && face_age_weight > 0.0F) {
            dao::render::Texture age_face;
            if (load_dds_resource(manager, dds_name(face_age_diffuse_override), age_face) &&
                age_face.width == base_face.width && age_face.height == base_face.height) {
              const float weight = std::clamp(face_age_weight, 0.0F, 1.0F);
              const float inverse = 1.0F - weight;
              for (std::size_t pixel = 0;
                   pixel + 3 < base_face.rgba.size() && pixel + 3 < age_face.rgba.size();
                   pixel += 4) {
                for (int channel = 0; channel < 3; ++channel) {
                  const float blended =
                      static_cast<float>(base_face.rgba[pixel + channel]) * inverse +
                      static_cast<float>(age_face.rgba[pixel + channel]) * weight;
                  base_face.rgba[pixel + channel] =
                      static_cast<std::uint8_t>(std::clamp(blended + 0.5F, 0.0F, 255.0F));
                }
              }
            }
          }
          if (loaded && bake_face_palette && base_face.width > 0 && base_face.height > 0) {
            const auto& mask_texture = material.tint_mask;
            const auto& diffuse_opacity = face_tint_mask_colours[0];
            for (std::int32_t y = 0; y < base_face.height; ++y) {
              const int my = std::clamp(
                  static_cast<int>((y * mask_texture.height) / base_face.height), 0,
                  mask_texture.height - 1);
              for (std::int32_t x = 0; x < base_face.width; ++x) {
                const int mx = std::clamp(
                    static_cast<int>((x * mask_texture.width) / base_face.width), 0,
                    mask_texture.width - 1);
                const auto* mask =
                    mask_texture.rgba.data() +
                    (static_cast<std::size_t>(my) * mask_texture.width + mx) * 4;
                const std::size_t pixel =
                    (static_cast<std::size_t>(y) * base_face.width + x) * 4;
                float output[3] = {
                    static_cast<float>(base_face.rgba[pixel + 0]),
                    static_cast<float>(base_face.rgba[pixel + 1]),
                    static_cast<float>(base_face.rgba[pixel + 2])};
                for (int channel = 0; channel < 4; ++channel) {
                  const float weight =
                      static_cast<float>(mask[channel]) / 255.0F *
                      std::clamp(diffuse_opacity[static_cast<std::size_t>(channel)], 0.0F, 1.0F);
                  if (weight <= 0.0F) {
                    continue;
                  }
                  const auto& tint = face_tint_mask_colours[2 + 2 * channel];
                  for (int component = 0; component < 3; ++component) {
                    output[component] *=
                        1.0F + (tint[static_cast<std::size_t>(component)] - 1.0F) * weight;
                  }
                }
                for (int component = 0; component < 3; ++component) {
                  base_face.rgba[pixel + component] = static_cast<std::uint8_t>(
                      std::clamp(output[component] + 0.5F, 0.0F, 255.0F));
                }
              }
            }
          }
          if (loaded && facial_hair_active && base_face.width > 0 && base_face.height > 0) {
            dao::render::Texture stubble;
            const std::string stubble_name = dds_name(
                face_brow_stubble_override.empty() ? "uh_hed_stb_0t.dds"
                                                   : face_brow_stubble_override);
            const bool stubble_loaded =
                load_dds_resource(manager, stubble_name, stubble) &&
                stubble.width > 0 && stubble.height > 0;
            if (std::getenv("DAO_MORPH_DEBUG") != nullptr) {
              std::fprintf(stderr, "face hair %s active=%d name=%s loaded=%d %dx%d\n",
                           material_name.c_str(), facial_hair_active ? 1 : 0, stubble_name.c_str(),
                           stubble_loaded ? 1 : 0, stubble.width, stubble.height);
            }
            if (stubble_loaded) {
              const float hair_r = std::clamp(facial_hair_colour[0], 0.0F, 1.0F) * 255.0F;
              const float hair_g = std::clamp(facial_hair_colour[1], 0.0F, 1.0F) * 255.0F;
              const float hair_b = std::clamp(facial_hair_colour[2], 0.0F, 1.0F) * 255.0F;
              for (std::int32_t y = 0; y < base_face.height; ++y) {
                const int sy = std::clamp(
                    static_cast<int>((y * stubble.height) / base_face.height), 0,
                    stubble.height - 1);
                for (std::int32_t x = 0; x < base_face.width; ++x) {
                  const int sx = std::clamp(
                      static_cast<int>((x * stubble.width) / base_face.width), 0,
                      stubble.width - 1);
                  const auto* texel =
                      stubble.rgba.data() +
                      (static_cast<std::size_t>(sy) * stubble.width + sx) * 4;
                  float brow_mask = 0.0F;
                  float beard_mask = 0.0F;
                  for (int channel = 0; channel < 4; ++channel) {
                    const float sample = static_cast<float>(texel[channel]) / 255.0F;
                    if (sy <= 120) {
                      // Rows 83..120 hold the eyebrow strokes in all four
                      // channels of uh_hed_stb_0t; the lower rows are beard
                      // region masks (R jaw/chin, G soul patch, B mustache,
                      // A sideburn/cheek).
                      brow_mask += sample * std::clamp(
                          facial_hair_weights[0][static_cast<std::size_t>(channel)], 0.0F, 1.0F);
                    } else {
                      beard_mask += sample * std::clamp(
                          facial_hair_weights[1][static_cast<std::size_t>(channel)], 0.0F, 1.0F);
                    }
                  }
                  const float mask = std::clamp(brow_mask + beard_mask, 0.0F, 1.0F);
                  if (mask <= 0.0F) {
                    continue;
                  }
                  const std::size_t pixel =
                      (static_cast<std::size_t>(y) * base_face.width + x) * 4;
                  const float inverse = 1.0F - mask;
                  const float hair[3] = {hair_r, hair_g, hair_b};
                  for (int component = 0; component < 3; ++component) {
                    const float blended =
                        static_cast<float>(base_face.rgba[pixel + component]) * inverse +
                        hair[component] * mask;
                    base_face.rgba[pixel + component] = static_cast<std::uint8_t>(
                        std::clamp(blended + 0.5F, 0.0F, 255.0F));
                  }
                }
              }
            }
          }
          if (loaded && has_face_tattoo) {
            FaceShadeInputs tattoo_shade;
            tattoo_shade.has_tattoo = true;
            tattoo_shade.tattoo_mask = face_tattoo_mask_override;
            tattoo_shade.tattoo_weights = face_tattoo_weights;
            tattoo_shade.tattoo_colour = face_tattoo_colour;
            static_cast<void>(apply_tattoo_layer(manager, tattoo_shade, base_face));
          }
          if (loaded) {
            face_override = std::move(base_face);
            has_face_override = true;
          }
        }
        dao::render::DrawItem item;
        if (has_face_override) {
          auto owned = std::make_unique<dao::render::Texture>(std::move(face_override));
          item.texture = owned.get();
          morph_textures.push_back(std::move(owned));
        } else {
          item.texture = material.texture.width > 0 ? &material.texture : nullptr;
        }
        item.tint_mask =
            (!bake_face_palette && material.tint_mask.width > 0) ? &material.tint_mask : nullptr;
        // Per-pixel Static1/Ch1 surface maps: normal map for body/clothing parts
        // (the face keeps its morph-baked, vertex-applied normal perturbation)
        // and the specular mask for all character materials.
        if (!face_material && material.normal_map.width > 0) {
          item.normal_map = &material.normal_map;
        }
        if (material.specular_mask.width > 0) {
          item.specular_mask = &material.specular_mask;
        }
        std::copy(std::begin(material.falloff), std::end(material.falloff), item.falloff);
        item.specular_mult = material.specular_mult;
        item.lit = std::getenv("DAO_UNLIT") == nullptr && !batch.unlit && !batch.lightmapped;
        item.alpha_test = material.alpha_test;
        item.cast_shadow = batch.cast_shadow;
        item.receive_shadow = batch.receive_shadow;
        item.debug_name = material_name.c_str();
        std::copy(std::begin(batch.tint), std::end(batch.tint), item.tint);
        item.tint_luminance = batch.tint_luminance;
        item.colour = batch.colour;
        items.push_back(item);
        if (face_material && !batch.vertices.empty()) {
          auto dds_name = [](std::string raw) {
            std::transform(raw.begin(), raw.end(), raw.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (raw.size() < 4 || raw.compare(raw.size() - 4, 4, ".dds") != 0) {
              raw += ".dds";
            }
            return raw;
          };
          std::string normal_name = face_normal_override;
          if (normal_name.empty()) {
            normal_name = material_texture_name(manager, material_name, "mml_tNormalMap");
          }
          dao::render::Texture normal_map;
          if (!normal_name.empty() &&
              load_dds_resource(manager, dds_name(normal_name), normal_map)) {
            unpack_dxt5nm_normal(normal_map);
            if (!face_age_normal_override.empty() && face_age_weight > 0.0F) {
              dao::render::Texture age_normal;
              if (load_dds_resource(manager, dds_name(face_age_normal_override), age_normal) &&
                  age_normal.width == normal_map.width &&
                  age_normal.height == normal_map.height) {
                unpack_dxt5nm_normal(age_normal);
                const float weight = std::clamp(face_age_weight, 0.0F, 1.0F);
                const float inverse = 1.0F - weight;
                for (std::size_t pixel = 0;
                     pixel + 3 < normal_map.rgba.size() &&
                     pixel + 3 < age_normal.rgba.size();
                     pixel += 4) {
                  float vector[3]{};
                  for (int channel = 0; channel < 3; ++channel) {
                    const float base_value =
                        static_cast<float>(normal_map.rgba[pixel + channel]) / 127.5F - 1.0F;
                    const float age_value =
                        static_cast<float>(age_normal.rgba[pixel + channel]) / 127.5F - 1.0F;
                    vector[channel] = base_value * inverse + age_value * weight;
                  }
                  const float length = std::sqrt(vector[0] * vector[0] + vector[1] * vector[1] +
                                                 vector[2] * vector[2]);
                  if (length < 1e-5F) {
                    vector[2] = 1.0F;
                  } else {
                    for (int channel = 0; channel < 3; ++channel) {
                      vector[channel] /= length;
                    }
                  }
                  for (int channel = 0; channel < 3; ++channel) {
                    normal_map.rgba[pixel + channel] = static_cast<std::uint8_t>(std::clamp(
                        (vector[channel] * 0.5F + 0.5F) * 255.0F + 0.5F, 0.0F, 255.0F));
                  }
                }
              }
            }
            apply_vertex_normal_map(batch, normal_map);
          }
        }
        dao::render::MeshData mesh;
        mesh.indices = std::move(batch.indices);
        mesh.vertices = std::move(batch.vertices);
        live.push_back(std::move(mesh));
      }
      geometry.vertices.clear();
      geometry.vertices.shrink_to_fit();
      geometry.indices.clear();
      geometry.indices.shrink_to_fit();
      active = true;
    }

    /// Pose from cutscene clip layers: bind pose plus each layer's channels
    /// weighted by its weight curve (rotations nlerp, translations add).
    void apply_cut_layers() {
      if (!active || skeleton == nullptr || skeleton->nodes.empty()) {
        return;
      }
      const auto& nodes = skeleton->nodes;
      has_eye_node = false;
      has_eye_model_rotation = false;
      cuts_scratch_resize();
      auto& translations = cut_translations_scratch;
      auto& rotations = cut_rotations_scratch;
      auto& bind_translations = cut_bind_translations_scratch;
      for (std::size_t index = 0; index < nodes.size(); ++index) {
        translations[index] = {nodes[index].translation[0], nodes[index].translation[1],
                               nodes[index].translation[2]};
        bind_translations[index] = translations[index];
        rotations[index] = {nodes[index].rotation[0], nodes[index].rotation[1],
                            nodes[index].rotation[2], nodes[index].rotation[3]};
      }
      // Non-additive layers replace/blend channels first; additive layers
      // (Animation.isAdditive: eyelids, eye jitter, po_* gesture overlays)
      // compose their delta quaternion on top of the accumulated rotation:
      // scaled = slerp(identity, delta, weight); rotation = scaled * rotation.
      for (int pass = 0; pass < 2; ++pass) {
        for (const auto& layer : cut_layers) {
          if (layer.animation == nullptr || layer.weight <= 0.0) {
            continue;
          }
          const bool additive = layer.animation->additive;
          if ((pass == 1) != additive) {
            continue;
          }
          const double weight = std::clamp(layer.weight, 0.0, 1.0);
          const auto& channel_nodes = channel_nodes_for(*layer.animation);
          const auto& animation_channels = layer.animation->channels;
          for (std::size_t channel_index = 0;
               channel_index < animation_channels.size() && channel_index < channel_nodes.size();
               ++channel_index) {
            const std::int32_t target_node = channel_nodes[channel_index];
            if (target_node < 0) {
              continue;
            }
            const auto& channel = animation_channels[channel_index];
            const std::size_t index = static_cast<std::size_t>(target_node);
            const auto value = dao::world::sample_channel(channel, layer.time);
            if (channel.rotation) {
              std::array<double, 4> target{value[0], value[1], value[2], value[3]};
              if (additive) {
                const auto delta = quat_scale_delta(target, weight);
                rotations[index] = quat_mul_xyzw(delta, rotations[index]);
              } else if (weight >= 0.999) {
                rotations[index] = target;
              } else {
                auto& current = rotations[index];
                double dot = 0.0;
                for (int c = 0; c < 4; ++c) {
                  dot += current[c] * target[c];
                }
                if (dot < 0.0) {
                  for (int c = 0; c < 4; ++c) {
                    target[c] = -target[c];
                  }
                }
                double norm = 0.0;
                for (int c = 0; c < 4; ++c) {
                  current[c] = (1.0 - weight) * current[c] + weight * target[c];
                  norm += current[c] * current[c];
                }
                if (norm > 1e-12) {
                  norm = std::sqrt(norm);
                  for (int c = 0; c < 4; ++c) {
                    current[c] /= norm;
                  }
                }
              }
            } else if (additive) {
              for (int c = 0; c < 3; ++c) {
                translations[index][c] += value[c] * weight;
              }
            } else {
              std::array<double, 3> target{};
              for (int c = 0; c < 3; ++c) {
                target[c] = bind_translations[index][c] + value[c];
              }
              if (weight >= 0.999) {
                translations[index] = target;
              } else {
                for (int c = 0; c < 3; ++c) {
                  translations[index][c] =
                      (1.0 - weight) * translations[index][c] + weight * target[c];
                }
              }
            }
          }
        }
      }
      if (!face_pose.empty() && !face_bindings.empty()) {
        // ObjectNode::UpdateWorldTransform: rotation = faceRotation * localRotation,
        // translation = animation + rest + faceTranslation (SetFaceFXTransform).
        for (const auto& binding : face_bindings) {
          if (binding.level < face_level || binding.node_index >= nodes.size()) {
            continue;
          }
          const auto found = face_pose.find(binding.bone);
          if (found == face_pose.end()) {
            continue;
          }
          const auto& pose = found->second;
          const std::array<double, 4> face_rotation{pose.rotation[0], pose.rotation[1],
                                                   pose.rotation[2], pose.rotation[3]};
          rotations[binding.node_index] =
              quat_mul_xyzw(face_rotation, rotations[binding.node_index]);
          for (int channel = 0; channel < 3; ++channel) {
            translations[binding.node_index][channel] += pose.translation[channel];
          }
        }
      }
      pose_scratch.resize(nodes.size());
      for (std::size_t index = 0; index < nodes.size(); ++index) {
        pose_scratch[index] = dao::physics::pose_from(&translations[index], &rotations[index]);
      }
      dao::world::node_world_poses_into(*skeleton, pose_scratch, world_scratch);
      auto& worlds = world_scratch;
      cut_node_worlds.resize(worlds.size());
      for (std::size_t index = 0; index < worlds.size(); ++index) {
        const auto& pose = worlds[index];
        auto& matrix = cut_node_worlds[index];
        matrix = Mat4{};
        matrix.m[0] = static_cast<float>(pose[0]);
        matrix.m[4] = static_cast<float>(pose[1]);
        matrix.m[8] = static_cast<float>(pose[2]);
        matrix.m[12] = static_cast<float>(pose[9]);
        matrix.m[1] = static_cast<float>(pose[3]);
        matrix.m[5] = static_cast<float>(pose[4]);
        matrix.m[9] = static_cast<float>(pose[5]);
        matrix.m[13] = static_cast<float>(pose[10]);
        matrix.m[2] = static_cast<float>(pose[6]);
        matrix.m[6] = static_cast<float>(pose[7]);
        matrix.m[10] = static_cast<float>(pose[8]);
        matrix.m[14] = static_cast<float>(pose[11]);
      }
      if (has_eye_hook) {
        if (eye_hook_parent_index < 0) {
          const std::string wanted_parent = lower_text(eye_hook_parent);
          for (std::size_t index = 0; index < nodes.size(); ++index) {
            if (lower_text(nodes[index].name) == wanted_parent) {
              eye_hook_parent_index = static_cast<int>(index);
              break;
            }
          }
        }
        if (eye_hook_parent_index >= 0 &&
            static_cast<std::size_t>(eye_hook_parent_index) < worlds.size()) {
          const auto& parent_pose = worlds[static_cast<std::size_t>(eye_hook_parent_index)];
          const double tx = eye_hook_translation[0];
          const double ty = eye_hook_translation[1];
          const double tz = eye_hook_translation[2];
          eye_local = {
              parent_pose[0] * tx + parent_pose[1] * ty + parent_pose[2] * tz + parent_pose[9],
              parent_pose[3] * tx + parent_pose[4] * ty + parent_pose[5] * tz + parent_pose[10],
              parent_pose[6] * tx + parent_pose[7] * ty + parent_pose[8] * tz + parent_pose[11]};
          has_eye_node = true;
          const LaQuat parent_rotation = la_quat_from_pose(parent_pose.data());
          eye_hook_model_rotation =
              la_normalize(quat_mul_xyzw(parent_rotation, eye_hook_local_rotation));
          has_eye_model_rotation = true;
        }
      } else {
        if (eye_node_index < 0) {
          const auto find_eye = [&](const char* wanted) -> int {
            for (std::size_t index = 0; index < nodes.size(); ++index) {
              if (lower_text(nodes[index].name) == wanted) {
                return static_cast<int>(index);
              }
            }
            return -1;
          };
          eye_node_index = find_eye("eyelookat");
          if (eye_node_index < 0) {
            eye_node_index = find_eye("eyelookatbase");
          }
          if (eye_node_index < 0) {
            eye_node_index = find_eye("headbase");
          }
        }
        if (eye_node_index >= 0 && static_cast<std::size_t>(eye_node_index) < worlds.size()) {
          const auto& eye_pose = worlds[static_cast<std::size_t>(eye_node_index)];
          eye_local = {eye_pose[9], eye_pose[10], eye_pose[11]};
          has_eye_node = true;
          eye_hook_model_rotation = la_quat_from_pose(eye_pose.data());
          has_eye_model_rotation = true;
        }
      }
      dao::world::skin_matrices_into(*skeleton, worlds, skin_scratch);
      const auto& matrices = skin_scratch;
      palette.resize(matrices.size());
      for (std::size_t index = 0; index < matrices.size(); ++index) {
        const auto& pose = matrices[index];
        auto& matrix = palette[index];
        matrix = Mat4{};
        matrix.m[0] = static_cast<float>(pose[0]);
        matrix.m[4] = static_cast<float>(pose[1]);
        matrix.m[8] = static_cast<float>(pose[2]);
        matrix.m[12] = static_cast<float>(pose[9]);
        matrix.m[1] = static_cast<float>(pose[3]);
        matrix.m[5] = static_cast<float>(pose[4]);
        matrix.m[9] = static_cast<float>(pose[5]);
        matrix.m[13] = static_cast<float>(pose[10]);
        matrix.m[2] = static_cast<float>(pose[6]);
        matrix.m[6] = static_cast<float>(pose[7]);
        matrix.m[10] = static_cast<float>(pose[8]);
        matrix.m[14] = static_cast<float>(pose[11]);
      }
    }

    /// Model-space node matrix by skeleton node name (bind/last posed frame).
    const Mat4* cut_node_world(const std::string& node_name) const {
      if (skeleton == nullptr || cut_node_worlds.size() != skeleton->nodes.size()) {
        return nullptr;
      }
      const std::string wanted = lower_text(node_name);
      for (std::size_t index = 0; index < skeleton->nodes.size(); ++index) {
        if (lower_text(skeleton->nodes[index].name) == wanted) {
          return &cut_node_worlds[index];
        }
      }
      return nullptr;
    }

    /// Add the current LookAt controller weights/time as additive clip layers.
    void append_look_at_layers() {
      if (look_at == nullptr || !look_at->loaded || look_at_state.state == 0) {
        return;
      }
      for (int part_index = 0; part_index < 3; ++part_index) {
        const auto& config = look_at->parts[part_index];
        if (!config.has_clips) {
          continue;
        }
        const auto& part = look_at_state.parts[part_index];
        if (config.centre_clip && part.centre > 0.0) {
          cut_layers.push_back(
              ClipLayer{&*config.centre_clip, part.time, part.centre});
        }
        if (config.up_clip && part.up > 0.0) {
          cut_layers.push_back(ClipLayer{&*config.up_clip, part.time, part.up});
        }
        if (config.down_clip && part.down > 0.0) {
          cut_layers.push_back(ClipLayer{&*config.down_clip, part.time, part.down});
        }
      }
    }

    void set_animation_time(double time) {
      if (use_cut_layers) {
        return;
      }
      animation_time = time;
      advance_animation(0.0);
    }

    void switch_animation_clip(const dao::world::Animation* next_clip, double next_rate) {
      animation_rate = next_rate;
      if (next_clip == nullptr || next_clip == clip) {
        return;
      }
      if (!previous_local.empty()) {
        transition_remaining = kTransitionSeconds;
      }
      clip = next_clip;
      animation_time = 0.0;
    }

    /// Play a one-shot (or looping) combat action clip over the locomotion
    /// animation (attack swing, death fall). The locomotion clip keeps its
    /// state so the body returns to idle/walk when the action finishes.
    void play_action_clip(const dao::world::Animation* next_clip, double rate = 1.0,
                          bool looping = false, bool hide_on_finish = false,
                          bool overlay = false) {
      if (next_clip == nullptr) {
        return;
      }
      action_clip = next_clip;
      action_rate = rate;
      action_looping = looping;
      action_time = 0.0;
      action_finished = false;
      action_hide_on_finish = hide_on_finish;
      action_overlay = overlay;
      action_locks_movement = false;
      if (!previous_local.empty()) {
        transition_remaining = kTransitionSeconds;
      }
    }

    [[nodiscard]] bool action_playing() const noexcept { return action_clip != nullptr; }

    /// Cancel the current action (movement-interrupted attack) with a smooth
    /// crossfade back to the locomotion clip from the last action pose.
    void cancel_action() {
      if (action_clip == nullptr) {
        return;
      }
      action_clip = nullptr;
      action_finished = false;
      action_looping = false;
      action_overlay = false;
      action_hide_on_finish = false;
      action_locks_movement = false;
      if (!previous_local.empty()) {
        transition_remaining = kTransitionSeconds;
      }
    }

    /// Combat action clip state (independent of the locomotion ``clip``).
    const dao::world::Animation* action_clip = nullptr;
    double action_time = 0.0;
    double action_rate = 1.0;
    bool action_looping = false;
    bool action_finished = false;
    bool action_hide_on_finish = false;
    /// Partial-channel action (hit reaction) merged onto the locomotion pose
    /// instead of replacing the whole skeleton (avoids bind/T-pose limbs).
    bool action_overlay = false;

    void advance_animation(double dt) {
      if (use_cut_layers) {
        return;
      }
      if (!active || skeleton == nullptr || skeleton->nodes.empty()) {
        return;
      }
      if (action_clip == nullptr && clip == nullptr) {
        return;
      }
      const dao::world::Animation* play = clip;
      double play_time = animation_time;
      bool from_action = false;
      if (action_clip != nullptr) {
        from_action = true;
        play = action_clip;
        if (play->length > 0.0) {
          action_time += dt * action_rate;
          if (action_time >= play->length) {
            if (action_looping) {
              action_time = std::fmod(action_time, play->length);
            } else {
              action_time = play->length;
              action_finished = true;
            }
          }
        }
        play_time = action_time;
        if (action_finished && action_hide_on_finish) {
          dead = true;
          cut_actor_visible = false;
          action_clip = nullptr;
          action_finished = false;
          action_overlay = false;
          return;
        }
        if (action_finished) {
          // One-shot finished: keep the last action pose as the crossfade
          // source and resume the locomotion clip on this frame.
          action_clip = nullptr;
          action_finished = false;
          action_overlay = false;
          if (!previous_local.empty()) {
            transition_remaining = kTransitionSeconds;
          }
          from_action = false;
          play = clip;
          play_time = animation_time;
          if (play == nullptr) {
            return;
          }
        }
      }
      const bool overlay_active = action_clip != nullptr && action_overlay;
      if ((!from_action || overlay_active) && clip != nullptr && clip->length > 0.0) {
        animation_time += dt * animation_rate;
        animation_time = std::fmod(animation_time, clip->length);
        if (animation_time < 0.0) {
          animation_time += clip->length;
        }
        if (!from_action) {
          play_time = animation_time;
        }
      }
      if (overlay_active && clip != nullptr) {
        // Partial-channel action (bdmg hit reaction) layered over the
        // locomotion pose: head/chest/face react while limbs keep idling.
        const auto& base_nodes = channel_nodes_for(*clip);
        dao::world::sample_poses_into(*clip, *skeleton, animation_time, base_nodes,
                                      action_base_scratch);
        if (clip->length > 2.0 * kLoopFadeSeconds &&
            animation_time > clip->length - kLoopFadeSeconds) {
          const double blend =
              smoothstep((animation_time - (clip->length - kLoopFadeSeconds)) /
                         kLoopFadeSeconds);
          dao::world::sample_poses_into(*clip, *skeleton, 0.0, base_nodes, seam_scratch);
          auto blended = dao::world::blend_poses(action_base_scratch, seam_scratch, blend);
          action_base_scratch.swap(blended);
        }
        const auto& action_nodes = channel_nodes_for(*play);
        dao::world::sample_overlay_poses_into(*play, *skeleton, play_time, action_nodes,
                                              action_base_scratch, pose_scratch);
      } else {
        const auto& nodes_for = channel_nodes_for(*play);
        dao::world::sample_poses_into(*play, *skeleton, play_time, nodes_for, pose_scratch);
        if (!from_action && play->length > 2.0 * kLoopFadeSeconds &&
            play_time > play->length - kLoopFadeSeconds) {
          const double blend =
              smoothstep((play_time - (play->length - kLoopFadeSeconds)) / kLoopFadeSeconds);
          dao::world::sample_poses_into(*play, *skeleton, 0.0, nodes_for, seam_scratch);
          auto blended = dao::world::blend_poses(pose_scratch, seam_scratch, blend);
          pose_scratch.swap(blended);
        }
      }
      if (transition_remaining > 0.0 && previous_local.size() == pose_scratch.size()) {
        const double alpha = 1.0 - transition_remaining / kTransitionSeconds;
        auto blended = dao::world::blend_poses(previous_local, pose_scratch, smoothstep(alpha));
        pose_scratch.swap(blended);
        transition_remaining = std::max(0.0, transition_remaining - dt);
      }
      previous_local = pose_scratch;
      dao::world::node_world_poses_into(*skeleton, pose_scratch, world_scratch);
      cut_node_worlds.resize(world_scratch.size());
      for (std::size_t index = 0; index < world_scratch.size(); ++index) {
        const auto& pose = world_scratch[index];
        auto& matrix = cut_node_worlds[index];
        matrix = Mat4{};
        matrix.m[0] = static_cast<float>(pose[0]);
        matrix.m[4] = static_cast<float>(pose[1]);
        matrix.m[8] = static_cast<float>(pose[2]);
        matrix.m[12] = static_cast<float>(pose[9]);
        matrix.m[1] = static_cast<float>(pose[3]);
        matrix.m[5] = static_cast<float>(pose[4]);
        matrix.m[9] = static_cast<float>(pose[5]);
        matrix.m[13] = static_cast<float>(pose[10]);
        matrix.m[2] = static_cast<float>(pose[6]);
        matrix.m[6] = static_cast<float>(pose[7]);
        matrix.m[10] = static_cast<float>(pose[8]);
        matrix.m[14] = static_cast<float>(pose[11]);
      }
      dao::world::skin_matrices_into(*skeleton, world_scratch, skin_scratch);
      palette.resize(skin_scratch.size());
      for (std::size_t index = 0; index < skin_scratch.size(); ++index) {
        const auto& pose = skin_scratch[index];
        auto& matrix = palette[index];
        matrix = Mat4{};
        matrix.m[0] = static_cast<float>(pose[0]);
        matrix.m[4] = static_cast<float>(pose[1]);
        matrix.m[8] = static_cast<float>(pose[2]);
        matrix.m[12] = static_cast<float>(pose[9]);
        matrix.m[1] = static_cast<float>(pose[3]);
        matrix.m[5] = static_cast<float>(pose[4]);
        matrix.m[9] = static_cast<float>(pose[5]);
        matrix.m[13] = static_cast<float>(pose[10]);
        matrix.m[2] = static_cast<float>(pose[6]);
        matrix.m[6] = static_cast<float>(pose[7]);
        matrix.m[10] = static_cast<float>(pose[8]);
        matrix.m[14] = static_cast<float>(pose[11]);
      }
    }

    void draw(dao::render::Backend& backend, const Mat4& view_projection,
              bool hover_glow_enabled = false, bool hover_glow_hostile = false,
              const std::array<double, 3>& eye_render = {0.0, 0.0, 0.0}) {
      if (!active || live.size() != items.size() || !cut_actor_visible || dead ||
          !actor_active) {
        return;
      }
      const Mat4 combined = Mat4::multiply(view_projection, world);
      Mat4 normal_matrix = world;
      normal_matrix.m[12] = 0.0F;
      normal_matrix.m[13] = 0.0F;
      normal_matrix.m[14] = 0.0F;
      // The actor's lighting depends only on its world placement; resolve it
      // once for all of its sub-meshes instead of per draw item.
      const auto character_lighting = sample_character_lighting(
          world, {world.m[12], world.m[13], world.m[14]},
          {world.m[12], -world.m[14], world.m[13]}, cut_actor_index >= 0);
      // Camera in the area z-up space used by the actor's world/lighting.
      const std::array<float, 3> eye_area{
          static_cast<float>(eye_render[0]), static_cast<float>(-eye_render[2]),
          static_cast<float>(eye_render[1])};
      for (std::size_t index = 0; index < live.size(); ++index) {
        auto item = items[index];
        item.mesh = &live[index];
        item.transform = combined;
        item.normals = normal_matrix;
        // Shadow casters need the model->world matrix even when the actor has
        // no character light set (exterior areas skip the world-lit path).
        item.world = world;
        if (hover_glow_enabled) {
          // CCreature::SetGlow(1): g_glowColorFriendly {120,100,50}/255 for a
          // non-hostile creature and g_glowColorHostile {130,40,40}/255 for a
          // hostile one; tint alpha left at the object's value (0).
          if (hover_glow_hostile) {
            item.glow[0] = 130.0F / 255.0F;
            item.glow[1] = 40.0F / 255.0F;
            item.glow[2] = 40.0F / 255.0F;
          } else {
            item.glow[0] = 120.0F / 255.0F;
            item.glow[1] = 100.0F / 255.0F;
            item.glow[2] = 50.0F / 255.0F;
          }
          item.glow[3] = 0.0F;
        }
        apply_character_lighting(item, character_lighting);
        if (item.world_lit) {
          apply_scene_fog(item);
        }
        item.view_position[0] = eye_area[0];
        item.view_position[1] = eye_area[1];
        item.view_position[2] = eye_area[2];
        item.view_position[3] = 1.0F;
        if (!palette.empty()) {
          item.palette = palette.data();
          item.palette_size = palette.size();
        }
        backend.draw(item);
      }
    }
    };

    // FaceFX binding: Object::SetFacialAnimationPlayer traversal over the
    // skeleton tree. Level 0: neck children up to headBase; level 1: headBase
    // up to mouthBase; level 2: mouthBase and everything below.
void bind_face_rig(ActorBody& body, const dao::world::FxActorBlueprint& blueprint);

}  // namespace dao::viewer
