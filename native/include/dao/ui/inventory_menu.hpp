#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace dao::content {
class ResourceManager;
}

namespace dao::ui {

/// The seven category filter tabs of inventory.gfx (ItemCategories icon0..6).
enum class InventoryTab {
  All = 0,         ///< nav_inv: backpack
  Weapons = 1,     ///< nav_wep: crossed weapons
  Armor = 2,       ///< nav_armor: cuirass
  Accessories = 3, ///< nav_acc: ring / amulet
  Other = 4,       ///< nav_other: flask (potions and misc)
  Reagents = 5,    ///< nav_reagents: mortar and pestle
  Plot = 6,        ///< nav_plot: herb / plot items
};

inline constexpr std::size_t kInventoryTabCount = 7;
inline constexpr std::size_t kNoInventoryRow = std::numeric_limits<std::size_t>::max();

/// Equipment slots drawn by inventory.gfx inv_slots_all (hero set), in the
/// order the renderer stores them: left column top-to-bottom, then right.
/// The slot enum mirrors the UTI ``Equip_ItemList`` type id (the bit index of
/// ``bitm_base.gda`` column 10011).
enum class InventorySlot {
  Weapon1 = 0,  ///< main hand (Equip_ItemList type 0)
  Helm = 1,     ///< (type 5)
  Gloves = 2,   ///< (type 7)
  Armor = 3,    ///< chest (type 4)
  Boots = 4,    ///< (type 6)
  Ammo = 5,     ///< (type 2)
  Weapon2 = 6,  ///< offhand / shield (type 1)
  Belt = 7,     ///< (type 12)
  Amulet = 8,   ///< (type 11)
  Ring1 = 9,    ///< (type 9)
  Ring2 = 10,   ///< (type 10)
};

inline constexpr std::size_t kInventorySlotCount = 11;

/// The sort picker cycles these three modes (talk table 398575 / 336178 /
/// 398576: "Sort by type", "Sort by Name", "Sort by newest").
inline constexpr int kInventorySortModeCount = 3;

/// Floating item tooltip content (facts from ItemUtils.SetupEquipableTooltip /
/// SharedLibrary.Item): a larger header line, a separator, then body lines
/// (base item name, material type, stats/properties when those systems exist).
struct InventoryTooltipLine {
  std::string text;
  bool red = false;    ///< ItemUtils red lines (#CC0000 on dark)
  bool green = false;  ///< ItemPropertiesList positive lines (#55FF22)
};

struct InventoryTooltip {
  std::string header;
  std::vector<InventoryTooltipLine> lines;
  int min_width = 170;   ///< DisplayTooltip MinTooltipWidth (stage px)
  int max_width = 240;   ///< DisplayTooltip MaxTooltipWidth (stage px)
  bool anchor_bottom = false;  ///< HostAnchor TOP / TooltipAnchor BOTTOM
  [[nodiscard]] bool empty() const { return header.empty() && lines.empty(); }
};

/// One row in the Party Inventory list.
struct InventoryItemView {
  std::string resref;                 ///< UTI resource (for logs and actions)
  std::string name;                   ///< localized display name
  std::string icon;                   ///< item icon crop name (UTI ``Icon``)
  int stack = 1;                      ///< stack count shown as "xN" when > 1
  InventoryTab category = InventoryTab::Other;  ///< category filter bucket
  int order = 0;                      ///< acquisition order (Sort by newest)
  InventoryTooltip tooltip;
};

struct InventoryPaperdollImage {
  std::vector<std::uint8_t> rgba;
  int width = 0;
  int height = 0;
  [[nodiscard]] bool valid() const { return width > 0 && height > 0 && !rgba.empty(); }
};

/// One character shown on the Equipment page.
struct InventoryCharacterView {
  std::string name;
  /// Equipped item icon crop name per slot (empty = empty slot silhouette).
  std::array<std::string, kInventorySlotCount> slot_icons;
  /// Equipped item resrefs per slot (kept for tooltips / future drag-drop).
  std::array<std::string, kInventorySlotCount> slot_resrefs;
  /// Floating item tooltips for the equipped items.
  std::array<InventoryTooltip, kInventorySlotCount> slot_tooltips;
  /// Live full-body render (RGBA, straight alpha) blitted into the black
  /// paper-doll panel behind the stats.
  InventoryPaperdollImage paperdoll;
  int health = 0;
  int max_health = 0;
  int resource = 0;
  int max_resource = 0;
  double fatigue = 0.0;
  double armor = 0.0;
  double defense = 0.0;
  double attack = 0.0;
  double damage = 0.0;
  /// Stat text colour: true renders the value green (boosted), false white.
  bool armor_green = false;
  bool defense_green = false;
  bool attack_green = false;
  bool damage_green = false;
  /// Party approval bar (SharedLibrary.ApprovalBar): only shown when the
  /// character is in the approval table (companions after recruit).
  bool approval_enabled = false;
  int approval_rating = 0;
  std::uint32_t approval_description_strref = 0;
  std::string approval_description;
};

struct InventoryMenuState {
  std::vector<InventoryCharacterView> characters;
  int character = 0;
  std::vector<InventoryItemView> items;
  int money = 0;
  int capacity = 0;
  int capacity_max = 70;
  InventoryTab tab = InventoryTab::All;
  int sort_mode = 0;
  /// Selected item index into ``items`` (not the display row); -1 = none.
  int selected_item = -1;
  int list_scroll = 0;

  int hover_tab = -1;
  bool hover_close = false;
  int hover_arrow = -1;  ///< 0 previous / 1 next character
  int hover_row = -1;    ///< display row index
  int hover_slot = -1;   ///< 0..10 equipment slot
  int hover_sort = 0;    ///< 0 normal / 1 hover / 2 pressed
  bool hover_lock = false;
  bool hover_capacity = false;  ///< hovering the capacity ProgressBar host
  bool hover_approval = false;  ///< hovering the ApprovalBar hit area
  int hover_scroll_arrow = -1;  ///< 0 up arrow / 1 down arrow while hovered
  bool hover_scroll_thumb = false;
  /// Scrollbar thumb drag (SharedLibrary.Slider onMouseDrag): grab offset is
  /// kept in track pixels from the thumb's top-left.
  bool scroll_drag = false;
  double scroll_drag_grab = 0.0;
  double time_seconds = 0.0;
  /// DisplayTooltip InitialDelay (0.2 s): ui time when the current row/slot
  /// hover began; the tooltip shows once time_seconds - hover_since >= 0.2.
  double hover_since = -1.0;
  /// Identifies the current tooltip host (row/slot/close/capacity/tab) so
  /// the 0.2 s timer restarts whenever the host changes.
  int tooltip_host = -1;
  /// Set once the delayed tooltip became visible so the viewer can mark the
  /// overlay dirty a single time instead of every frame.
  bool tooltip_shown = false;

  void clear();
  [[nodiscard]] const InventoryCharacterView* current_character() const;
  /// Item indices after the active category filter and sort mode.
  [[nodiscard]] std::vector<int> display_items() const;
  [[nodiscard]] std::size_t selected_row() const;
  void select_item(int item_index);
  void set_tab(InventoryTab value);
  void cycle_sort();
  [[nodiscard]] int visible_rows() const;
};

struct InventoryMenuImage {
  std::vector<std::uint8_t> rgba;
  int width = 0;
  int height = 0;
  [[nodiscard]] bool valid() const { return width > 0 && height > 0 && !rgba.empty(); }
};

struct InventoryMenuArt {
  InventoryMenuImage base;
  InventoryMenuImage close_normal;
  InventoryMenuImage close_hover;
  InventoryMenuImage sort_normal;
  InventoryMenuImage sort_hover;
  InventoryMenuImage sort_down;
  std::array<InventoryMenuImage, kInventoryTabCount> nav_normal;
  std::array<InventoryMenuImage, kInventoryTabCount> nav_hover;
  std::array<InventoryMenuImage, kInventoryTabCount> nav_selected;
  InventoryMenuImage arrow[2][3];  ///< [0 left / 1 right][normal, hover, down]
  InventoryMenuImage slot_highlight;
  InventoryMenuImage entry_highlight;
  InventoryMenuImage icon_frame;
  InventoryMenuImage slot_bg;
  InventoryMenuImage lock_icon;
  InventoryMenuImage tooltip_bg;  ///< tooltips.gfx TooltipBackground (9-slice)
  InventoryMenuImage scroll_shaft;  ///< tiled 13x34 scrollbar shaft tile
  std::array<InventoryMenuImage, 3> scroll_thumb;  ///< normal / hover / down
  std::array<std::array<InventoryMenuImage, 3>, 2> scroll_arrow;  ///< [up/down][normal,hover,down]
  /// Download_ProgressBar frames 0..99: capacity bar fill strips (ratio picks
  /// the frame like Inventory.as gotoAndStop).
  std::vector<InventoryMenuImage> capacity_frames;
  InventoryMenuImage approval_bar;     ///< inventory.gfx 685 (static bar + ends), anchor 10
  InventoryMenuImage approval_marker;  ///< inventory.gfx 668 (23x26 rating marker)
  void load(const std::filesystem::path& directory);
};

/// Draws the 1024x768 inventory.gfx interface (Equipment page on the left,
/// Party Inventory on the right) at the same centred 1080p safe-area scale as
/// the journal, pause and save/load screens.  The canvas stays transparent
/// outside the open book so the HUD remains visible like in the original.
class InventoryMenuRenderer {
 public:
  explicit InventoryMenuRenderer(const std::filesystem::path& art_directory,
                                 const dao::content::ResourceManager* manager = nullptr);
  ~InventoryMenuRenderer();
  InventoryMenuRenderer(InventoryMenuRenderer&&) noexcept;
  InventoryMenuRenderer& operator=(InventoryMenuRenderer&&) noexcept;
  InventoryMenuRenderer(const InventoryMenuRenderer&) = delete;
  InventoryMenuRenderer& operator=(const InventoryMenuRenderer&) = delete;

  [[nodiscard]] bool ready() const;

  void render(std::vector<std::uint8_t>& canvas, int width, int height,
              const InventoryMenuState& state,
              const std::function<std::string(std::uint32_t, std::string_view)>& localize) const;

  [[nodiscard]] bool close_at(double sx, double sy) const;
  [[nodiscard]] int tab_at(double sx, double sy) const;
  [[nodiscard]] int arrow_at(double sx, double sy) const;
  [[nodiscard]] int sort_at(double sx, double sy) const;
  [[nodiscard]] int row_at(const InventoryMenuState& state, double sx, double sy) const;
  [[nodiscard]] int slot_at(double sx, double sy) const;
  [[nodiscard]] bool lock_at(double sx, double sy) const;
  [[nodiscard]] bool capacity_at(double sx, double sy) const;
  /// ApprovalBar HitArea_mc (shape 664, 250x10 at stage 150.9,596).
  [[nodiscard]] bool approval_at(double sx, double sy) const;
  /// Scrollbar host hit: 0 up arrow, 1 down arrow, 2 track/thumb body, -1 none.
  [[nodiscard]] int scrollbar_at(double sx, double sy) const;
  /// True when the pointer is inside the slider thumb hit area.
  [[nodiscard]] bool scrollbar_thumb_at(double sy, const InventoryMenuState& state) const;
  /// Row index under the pointer for a track click (thumb centred on cursor).
  [[nodiscard]] int scroll_row_at(double sy, int content_rows) const;
  /// Row index while dragging with the given thumb grab offset (track pixels).
  [[nodiscard]] int scroll_row_for_drag(double sy, double grab, int content_rows) const;
  /// Up/down arrow step in rows (Scrollbar.ScrollbarValue ChangeValueBy 10%).
  [[nodiscard]] int scrollbar_arrow_step(int content_rows) const;
  /// Track-pixel grab offset for a press: half the thumb when hitting the
  /// track (Slider.InitializeTrack sets ClickOffset to thumb centre), or the
  /// pointer offset inside the thumb (Slider.InitializeThumb).
  [[nodiscard]] double scrollbar_drag_grab(double sy, bool on_thumb,
                                          const InventoryMenuState& state) const;
  void ensure_selection_visible(InventoryMenuState& state) const;
  void scroll_list(InventoryMenuState& state, int delta_rows) const;

  /// Resolve one item icon (``ico_*.dds`` atlas crop) for the list / slots.
  [[nodiscard]] const InventoryMenuImage* item_icon(const std::string& name) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace dao::ui
