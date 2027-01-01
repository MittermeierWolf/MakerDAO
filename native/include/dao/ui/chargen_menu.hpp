#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/chargen.hpp"
#include "dao/render/render.hpp"

namespace dao::ui {
/// Logical 1024x768 chargen stage. At runtime the stage is scaled by window
/// height and anchored to the right edge so the right UI panel fills the
/// window height; the live 3D preview fills the full remaining left field up
/// to the baked panel edge (logical x = kChargenPanelLeft), matching retail.
inline constexpr double kChargenStageWidth = 1024.0;
inline constexpr double kChargenStageHeight = 768.0;
inline constexpr int kChargenPanelLeft = 492;
/// The appearance category list starts at stage x=367; clicks left of it can
/// orbit the 3D turntable, clicks at/right of it belong to the UI even though
/// the list overlaps the left preview field.
inline constexpr double kChargenDragRight = 366.0;

/// The five Scaleform scenes of chargen.gfx, in flow order.
enum class ChargenScreen : int {
  RaceGender = 0,
  Appearance = 1,
  Attributes = 2,
  Skills = 3,
  SpellsTalents = 4,
};

/// Portrait framing/backdrop controls (retail Appearance "Portrait" group,
/// sliders ids 50..57; defaults match the shipped portraits.gda default row).
struct ChargenPortraitSettings {
  float pitch = -7.5F;        // Look Up / Down, degrees -30..30
  float yaw = 23.5F;          // Turn Left / Right, degrees -45..45
  float distance = 0.675F;    // Camera Distance 0.5..0.72
  float horizontal = 0.007F;  // Move Left / Right -0.036..0.036
  float vertical = 0.038F;    // Move Up / Down -0.02..0.1
  int background = 1;         // Background 1..20
  float expression = 0.0F;    // Expression 0..0.133333
};

/// Skin-group slider choices; -2 (colors/complexion/tattoo) or -1.0f
/// (intensities) mean "untouched, keep the preset's value".
struct ChargenSkinSettings {
  int complexion = -2;
  int tone = -2;
  int blush_color = -2;
  float blush_intensity = -1.0F;
  int eye_shadow_color = -2;
  float eye_shadow_intensity = -1.0F;
  int lip_color = -2;
  float lip_intensity = -1.0F;
  int tattoo = -2;
  int tattoo_color = -2;
  float tattoo_intensity = -1.0F;
};

/// Eyes-group slider choices; -2 means "untouched, keep the preset's value".
/// shape: 0 = default/base (no eye-shape target), 1..4 shipped eye shapes;
/// spacing/height/size: normalized -1..1 slider values.
struct ChargenEyesSettings {
  int shape = -2;
  float spacing = -2.0F;
  float height = -2.0F;
  float size = -2.0F;
  int color = -2;
};

/// Nose-group slider choices; -2 means "untouched, keep the preset's value".
/// shape: 0 = no nose-shape target, 1..GetNoseShapeCount; sliders: normalized
/// -1..1 (bridge depth/width, nose height/depth, tip width, nose size, tip
/// depth, nostril width).
struct ChargenNoseSettings {
  int shape = -2;
  float bridge_depth = -2.0F;
  float bridge_width = -2.0F;
  float nose_height = -2.0F;
  float nose_depth = -2.0F;
  float tip_width = -2.0F;
  float nose_size = -2.0F;
  float tip_depth = -2.0F;
  float nostril_width = -2.0F;
};

/// Mouth-group slider choices; -2 means "untouched, keep the preset's value".
/// sliders: normalized -1..1 (mouth height, lip size, mouth width,
/// overbite/underbite).
struct ChargenMouthSettings {
  float height = -2.0F;
  float lip_size = -2.0F;
  float width = -2.0F;
  float overbite_underbite = -2.0F;
};

/// Jaw/Cheeks-group slider choices; -2 means "untouched, keep the preset's
/// value". cheek_shallow_full and cheek_width are 0..1; the rest are -1..1.
struct ChargenJawSettings {
  float cheekbone_depth = -2.0F;
  float cheekbone_width = -2.0F;
  float cheek_shallow_full = -2.0F;
  float cheekbone_height = -2.0F;
  float cheek_width = -2.0F;
  float brow_depth = -2.0F;
  float brow_height = -2.0F;
  float chin_height = -2.0F;
  float chin_depth = -2.0F;
  float chin_width = -2.0F;
  float jaw_width = -2.0F;
};

/// Neck / Ears-group slider choices; -2 means untouched, keep preset value.
/// All three are -1..1 normalized slider values.
struct ChargenNeckSettings {
  float ear_height = -2.0F;
  float ear_size = -2.0F;
  float neck_thickness = -2.0F;
};

struct ChargenSelection {
  int gender_id = 0;
  int race_id = 0;
  int class_id = 0;
  int background_id = 0;
  int difficulty_id = 1;
  std::string name;
  std::array<int, 7> attribute_spent{};
  /// Final attribute totals (base + race/class adjustments + spent points),
  /// indexed by properties.gda attribute id 1..6.
  std::array<int, 7> attribute_total{};
  /// Purchased skill/talent/spell abilities (earned in chargen).
  std::vector<int> learned_abilities;
  /// All ability ids the new hero starts with: hidden roots 4001/4002, race
  /// abilities, class starting abilities and purchased abilities.
  std::vector<int> abilities;
  /// Ability type per entry in `abilities` (1 talent, 2 spell, 3 skill) from
  /// abi_base.gda; used to split the save lists (talent/spell/skill).
  std::vector<int> ability_types;
  /// Selected head-preset resource from chargenmorphcfg.xml (e.g.
  /// ``HM_CPS_P01.mop``); empty when none could be resolved.
  std::string morph;
  /// Selected voice sound set resource (playersoundsets.gda SoundSet, e.g.
  /// ``ss_pc_mhuman_wise``); empty when unresolved.
  std::string sound_set;
  /// Portrait framing/backdrop settings chosen in the Portrait slider group.
  ChargenPortraitSettings portrait;
  /// Hair-group slider choices in order {hair, beard, hair color, eyebrows,
  /// stubble, eyebrow color}; -2 means "untouched, keep the preset's value".
  std::array<int, 6> hair_sliders{-2, -2, -2, -2, -2, -2};
  ChargenSkinSettings skin;
  ChargenEyesSettings eyes;
  ChargenNoseSettings nose;
  ChargenMouthSettings mouth;
  ChargenJawSettings jaw;
  ChargenNeckSettings neck;
};

/// A single visible ability icon in the Skills / Spells-Talents grid.
struct ChargenAbilityCell {
  int ability_id = 0;
  int group_index = 0;
  int chain_row = 0;
  int column = 0;
  int rank = 1;
  bool have = false;      ///< learned (including starting abilities)
  bool available = false; ///< prerequisites met and a point is left
  bool locked = false;    ///< visible but cannot be purchased
};

/// One visible ability group heading and its chain cells.
struct ChargenAbilityGroupView {
  int gui_type = 0;
  std::string heading;
  std::vector<ChargenAbilityCell> cells;
};

/// Hit result produced by pointer positions; kept public so hosts and tests
/// can inspect what the pointer is over.
enum class ChargenHitType {
  None,
  Gender,
  Race,
  Class,
  Background,
  AttributeMinus,
  AttributePlus,
  Ability,
  AppearanceGroup,
  Previous,
  Next,
  Play,
  Clear,
  QuickPlay,
  NameField,
  AppearancePrev,
  AppearanceNext,
  AppearanceVoice,
  AppearanceTestVoice,
  AppearanceSlider,
  DifficultyPicker,
  DifficultyEntry,
  DifficultyOk,
  DifficultyCancel,
};

struct ChargenHit {
  ChargenHitType type = ChargenHitType::None;
  int index = -1;
  int sub = -1;
  [[nodiscard]] bool operator==(const ChargenHit& other) const = default;
};

/// Character-creation UI: state, data binding, hit testing and CPU overlay
/// rendering.  Baked static chrome comes from chargen.gfx (see
/// native/tools/bake_chargen_menu.py); dynamic text, icons, selection state,
/// ability grids and the difficulty dialog are drawn here.
class ChargenMenu {
 public:
  ChargenMenu();
  ~ChargenMenu();
  ChargenMenu(ChargenMenu&&) noexcept;
  ChargenMenu& operator=(ChargenMenu&&) noexcept;
  ChargenMenu(const ChargenMenu&) = delete;
  ChargenMenu& operator=(const ChargenMenu&) = delete;

  /// Install the loaded tables (takes ownership).
  void set_data(content::ChargenData data);
  [[nodiscard]] const content::ChargenData& data() const;

  /// Load baked chrome + icons from `art_directory` (native/build/menu).
  [[nodiscard]] bool load_art(const std::filesystem::path& art_directory);

  /// Install the rendered head portrait (straight-alpha RGBA, e.g. 128x128
  /// from viewer/portraits.cpp) drawn inside the Appearance portrait frame.
  /// Pass an empty buffer to clear it.
  void set_portrait(std::vector<std::uint8_t> rgba, int width, int height);

  /// Install the full-body character preview (straight-alpha RGBA, e.g.
  /// viewer preview image, shown on the left stage area.)
  void set_preview(std::vector<std::uint8_t> rgba, int width, int height);

  /// Reset to the first screen and default selections (Male, Human, Warrior).
  void reset();

  [[nodiscard]] ChargenScreen screen() const;
  [[nodiscard]] std::uint64_t revision() const;

  [[nodiscard]] int selected_gender() const;
  [[nodiscard]] int selected_race() const;
  [[nodiscard]] int selected_class() const;
  [[nodiscard]] int selected_background() const;
  /// True when a race/class pair is selectable (disabled icons stay visible
  /// greyed out in the RaceGender rows).
  [[nodiscard]] bool class_choice_enabled(int class_id) const;
  /// True when a background id is selectable for the current race/class.
  [[nodiscard]] bool background_choice_enabled(int background_id) const;
  /// RaceGender description scroll offset / maximum (stage pixels).
  [[nodiscard]] int race_gender_description_scroll() const;
  [[nodiscard]] int race_gender_description_scroll_max() const;
  [[nodiscard]] std::string character_name() const;
  [[nodiscard]] int difficulty_id() const;
  [[nodiscard]] bool difficulty_open() const;
  [[nodiscard]] bool difficulty_picker_open() const;

  /// Attribute display values (base + race + class + spent) indexed by
  /// attribute id 1..6 (1 Strength .. 6 Constitution).
  [[nodiscard]] int attribute_total(int attribute_id) const;
  [[nodiscard]] int attribute_modifier(int attribute_id) const;
  [[nodiscard]] int attribute_points_remaining() const;
  [[nodiscard]] int skill_points_remaining() const;
  [[nodiscard]] int talent_points_remaining() const;
  [[nodiscard]] bool next_enabled() const;

  [[nodiscard]] int selected_appearance_group() const;
  [[nodiscard]] int appearance_preset_index() const;
  [[nodiscard]] int appearance_preset_count() const;
  [[nodiscard]] std::string appearance_preset_name() const;
  [[nodiscard]] int appearance_voice_index() const;
  [[nodiscard]] int appearance_voice_count() const;
  [[nodiscard]] std::string appearance_voice_name() const;
  [[nodiscard]] std::string appearance_sound_set() const;
  /// True once after the Voice "Test Voice" button was clicked; the host
  /// decodes and plays the selected sound set preview.
  [[nodiscard]] bool consume_voice_preview();
  /// Current Portrait-group camera/backdrop settings.
  [[nodiscard]] const ChargenPortraitSettings& portrait_settings() const;
  /// Current Hair-group slider choices (see ChargenSelection::hair_sliders).
  [[nodiscard]] std::array<int, 6> appearance_hair_sliders() const;
  /// Current Skin-group slider choices (Appearance group 1).
  [[nodiscard]] ChargenSkinSettings appearance_skin_settings() const;
  /// Current Eyes-group slider choices (Appearance group 3).
  [[nodiscard]] ChargenEyesSettings appearance_eyes_settings() const;
  /// Current Nose-group slider choices (Appearance group 4).
  [[nodiscard]] ChargenNoseSettings appearance_nose_settings() const;
  /// Current Mouth-group slider choices (Appearance group 5).
  [[nodiscard]] ChargenMouthSettings appearance_mouth_settings() const;
  /// Current Jaw/Cheeks-group slider choices (Appearance group 6).
  [[nodiscard]] ChargenJawSettings appearance_jaw_settings() const;
  /// Current Neck / Ears-group slider choices (Appearance group 7).
  [[nodiscard]] ChargenNeckSettings appearance_neck_settings() const;
  [[nodiscard]] int hovered_ability_id() const;
  [[nodiscard]] int selected_ability_id() const;

  [[nodiscard]] const std::array<ChargenAbilityGroupView, 2>& ability_groups() const;

  /// Pointer dispatch in logical 1024x768 stage coordinates.
  void pointer_move(double sx, double sy);
  void pointer_leave();
  void click(double sx, double sy);

  /// Keyboard dispatch. `text` is UTF-8 for text input keys.
  void key_left();
  void key_right();
  void key_up();
  void key_down();
  void key_enter();
  void key_escape();
  void key_backspace();
  void text_input(std::string_view text);

  /// True once the player accepted the difficulty dialog (or Quick Play).
  [[nodiscard]] bool start_pending() const;
  [[nodiscard]] bool take_selection(ChargenSelection& out) const;
  void consume_start();
  /// True when Previous on the first scene should return to the main menu.
  [[nodiscard]] bool back_pending() const;
  void consume_back();

  /// Baked static chrome for one scene (1024x768 RGBA texture).
  [[nodiscard]] const render::Texture* base_texture(ChargenScreen screen) const;

  /// Baked base layer with its flat background pixels made transparent
  /// (alpha 0), for compositing over the live preview: the UI chrome (title
  /// ornament, panel caps/borders) then sits on top of the 3D stage.
  [[nodiscard]] const render::Texture* chrome_texture(ChargenScreen screen) const;

  /// Draw dynamic layer into a transparent RGBA buffer at `width`x`height`
  /// stage pixels (the buffer is cleared first). `scale` is the logical
  /// stage-to-window scale (1.0 at 1920x1080).
  /// Render the chargen controls into a transparent RGBA layer. When
  /// ``include_preview`` is false the live full-body preview is skipped and is
  /// presented as a separate GPU texture quad by the Vulkan menu host.
  void render_overlay(std::vector<std::uint8_t>& rgba, int width, int height, double scale,
                      bool include_preview = true) const;

  /// Software composition of base + dynamic layer at window stage size
  /// (used by the SDL path and headless shots).
  void compose_frame(std::vector<std::uint8_t>& rgba, int width, int height, double scale) const;

  struct Impl;

 private:
  std::unique_ptr<Impl> impl_;
};

/// Stage scaling used by the shell for the chargen UI: the 1024x768 logical
/// stage is scaled by window height and anchored to the right edge (the right
/// UI panel fills the window height; the 3D stage fills the left remainder).
struct ChargenStageMap {
  double scale = 1.0;
  double origin_x = 0.0;
  double origin_y = 0.0;
  int width = 1024;
  int height = 768;
};

[[nodiscard]] ChargenStageMap chargen_stage_map(int window_width, int window_height);
/// Map a logical window point to chargen stage coordinates.
[[nodiscard]] bool chargen_stage_from_window(const ChargenStageMap& map, double wx, double wy,
                                             double& sx, double& sy);

}  // namespace dao::ui
