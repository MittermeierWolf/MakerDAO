#pragma once
// lighting viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/scene.hpp"
#include "viewer/collision.hpp"

namespace dao::viewer {
struct CharacterLightSet;
std::vector<CharacterLightSet>& character_light_sets();

/// Static character lights from one environment room: ``_lc.mmh`` carries
/// ``nplt`` nodes with ``affectDomain == 1`` (``Char_*``) that the engine's
/// LightManager puts in ``figureStatic`` for moving actors. All positions are
/// transformed to area world space (z-up).
struct CharacterPointLight {
  std::array<float, 3> position{};
  float reach = 1.0F;
  std::array<float, 4> colour{0.0F, 0.0F, 0.0F, 1.0F};
};

struct CharacterLightSet {
  std::string entry;
  int room_id = -1;
  std::array<float, 3> anchor{};
  bool has_anchor = false;
  std::vector<CharacterPointLight> lights;        // affectDomain 1 (figure lights)
  std::vector<CharacterPointLight> level_lights;  // affectDomain != 1 (level static)
  std::array<float, 4> ambient{0.0F, 0.0F, 0.0F, 1.0F};
  bool has_ambient = false;
};


[[nodiscard]] float gff4_number(const dao::gff4::Value4& value, std::size_t index = 0);


[[nodiscard]] bool find_trsl_translation(const dao::gff4::Value4& value,
                                         std::array<float, 3>& out);


void collect_character_point_lights(const dao::gff4::Value4& value,
                                    const std::array<float, 3>& base,
                                    std::vector<CharacterPointLight>& out,
                                    CharacterLightSet* ambient_target = nullptr,
                                    std::vector<CharacterPointLight>* level_out = nullptr);


[[nodiscard]] std::array<float, 3> transform_point(const Mat4& matrix,
                                                  const std::array<float, 3>& point);

/// Resolved world-space character lighting for one actor at one position.
/// Independent of the draw item: evaluating it per sub-mesh re-ran the room
/// lookup for every part of every actor every frame.
struct CharacterLighting {
  bool enabled = false;
  Mat4 world{};
  dao::render::WorldLighting lighting{};
};

/// Global atmosphere fog (ARL AtmoData: fog colour, intensity, cap) applied to
/// world-lit draws. ``density`` is the raw AtmoFogIntensity; the shader uses
/// exp2(-distance^2 * density^2) clamped to 1-fogCap, matching static1.psh.
void set_scene_fog(bool enabled, const std::array<float, 3>& colour, float cap, float density);
void apply_scene_fog(dao::render::DrawItem& item);

/// Level-geometry lighting (``_ll`` room levelStatic lights + nalt ambient) in
/// render space (Y-up: area (x, y, z) -> (x, z, -y)), up to four strongest
/// point lights. Batches already store vertices in render space, so their draw
/// items use an identity ``world`` with these pre-converted lights.
[[nodiscard]] dao::render::WorldLighting level_lighting_for_room(int room_id);

/// Pick the room char-light recipe nearest the actor and resolve its
/// world-lit block once per actor (not once per sub-mesh).
[[nodiscard]] CharacterLighting sample_character_lighting(
    const Mat4& world, const std::array<double, 3>& actor_render_position,
    const std::array<double, 3>& actor_area_position, bool cut_actor = false);

/// Apply a resolved character lighting block to a draw item.
void apply_character_lighting(dao::render::DrawItem& item, const CharacterLighting& lighting);

/// Pick the room char-light recipe nearest the actor and fill the draw item's
/// world-lit block. Rooms whose ``_lc`` anchors are closest are the actor's
/// room; each room's three ``Char_*`` lights are then evaluated in world space.
void apply_character_lighting(dao::render::DrawItem& item, const Mat4& world,
                              const std::array<double, 3>& actor_render_position,
                              const std::array<double, 3>& actor_area_position,
                              bool cut_actor = false);

}  // namespace dao::viewer
