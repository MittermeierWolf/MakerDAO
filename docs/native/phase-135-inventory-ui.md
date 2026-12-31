# Phase 135 — In-game Inventory screen (Equipment / Party Inventory book)

Native renderer for the shipped `inventory.gfx` book screen, reachable from the
HUD menu bar's Inventory button in the interactive viewer (`dao-game` /
`dao-area-view --interactive`). Art is baked from the game install with
`native/tools/bake_inventory_menu.py` into `native/build/menu/`
(`inventory_*` straight-alpha RGBA + `.size` pairs); `bake_menu.py --mode start`
also runs that baker.

## What changed

- **Renderer + model (`native/include/dao/ui/inventory_menu.hpp`,
  `native/src/ui/inventory_menu.cpp`).** `InventoryMenuState` +
  `InventoryMenuRenderer` mirror the journal screen: 1024x768 stage centred at
  the 1080p safe-area scale; left page Equipment (header, character name bar +
  arrows, paper-doll panel with gold filigree, 7 stat readouts, 11 equipment
  slots with item icons), right page Party Inventory (header, close X, money
  pouch + amount + coin, sort picker, 7 category tabs with selected glow, item
  rows with icon frames / gold roll highlight / stack badges / dividers,
  capacity bar fill + count). Hit tests: `close_at`, `tab_at`, `arrow_at`,
  `sort_at`, `row_at`, `slot_at`, `lock_at`; list helpers
  `ensure_selection_visible`, `scroll_list`.
- **Model builder (`native/src/viewer/inventory_menu_ops.{hpp,cpp}`).** Reads
  the character UTC template (`Equip_ItemList` slots by `bitm_base` slot type,
  `ItemList` carriers), resolves UTI names (`LocalizedName` via TLK), `Icon`
  crops (`ico_*.dds` atlas regions through `atl_*_dat.xml`), and the
  bitm_base-derived category bucket for the 7 tabs. Sort modes: type / name /
  newest.
- **Viewer wiring.** `interactive_context.hpp` holds the inventory state and
  renderer; `ui_wiring.{hpp,cpp}` passes them through `GameMenuRenderer::render`;
  `open_inventory` renders a one-shot paper-doll snapshot of the live actor
  through `render_paperdoll` (`viewer/portraits.cpp`). Mouse hover/click and
  keyboard (Up/Down/Page keys, Tab category cycling, Escape/close) drive the
  screen; `interactive_loop.hpp` logs `inventory: opened character='<name>
  items=<n>` and `menu: inventory closed`.
- **HUD + backdrop.** Inventory keeps the main HUD visible like the retail
  screen (`hide_hud_for_menu` / `hud_main_visible` allow Inventory alongside
  Saving). `inventory_base` is baked without bookback.gfx's opaque `BlackBack`
  layer, and the renderer paints a full-screen black scrim (alpha 120,
  measured from the retail HUD brightness ratio ~0.53) behind the book so the
  dimmed live world and HUD show around the transparent book edges instead of
  an opaque black rectangle.
- **Static chrome fixes from the reference screen.** `STATIC_DEPTHS` uses the
  gold filigree frame (depth 177, sprite 822) and drops the companion-only
  `approvalBar` (depth 179); the paper-doll keyhole padlock is the reconstructed
  36x56 `inventory_lock_icon`.
- **Dynamic row/icon fidelity.** Baked `inventory_icon_frame` (36x36
  `inventory_I4E` beveled icon frame, drawn under every row icon at +0,+2),
  `inventory_entry_highlight` (70x70 square gold `PendingHighlight` sprite 135,
  `abilities_I34.dds`, placed at (1.8,3.8) scaled 0.7714 — the ItemEntry roll
  state), and `inventory_slot_highlight` (ItemSlot_Highlight ripple fixed by
  pinning nested sprite 60 to a visible frame; previously both highlight
  bakes rendered empty). Row geometry corrected to the template: list origin
  (545,172), 40 px rows, icon 32x32 at (+2,+4), name at +39 (baseline +18),
  divider +338 wide at row +39, hover/selected text uses the lighter highlight
  ink instead of the placeholder blue. Capacity text is off-white `#f0e9e6`
  and the fill is red.
- **Paper-doll framing/lighting (`viewer/portraits.cpp`).** `render_paperdoll`
  now bounds the skinned/posed vertices (uses the live palette) so the camera
  frames the real idle stance, fills ~85% of the 270x459 panel, turns 0.6 rad
  for the 3/4 view, and lights the character with a three-light studio rig
  (cool key from upper front-left, warm low bounce, dim opposite fill, low
  ambient) through `DrawItem::world_lit`.
- **Tests.** `native/tests/inventory_menu_tests.cpp` registered as
  `inventory-menu` (state sort/filter/selection/scroll/hit-test geometry).

## Shipped-art facts (see `docs/reverse-engineering/phase-135-inventory-ui.md`)

- `inventory.gfx` resolves from `packages/core/patch/patch003.erf` (three-way
  tie, newest patch wins), 1024x768 stage, 60 frames; the settled screen is
  frame 24 (`inventory.gfx`) over `bookback.gfx` frame 25.
- Root depths at frame 24 include Equipment 229 (frame 11 hero slot set),
  InventoryHeader 121, ItemSortPicker 123 (0.902 scale), CharSelect 201,
  Paperdoll 133, MiniStats 147, gold filigree 177 (scale 2.355x4.217),
  approvalBar 179 (companion only), EquipmentHeader 357, Category tabs 68 /
  ItemSortPicker / InventoryContents 38, ProgressBar 26/36 (XP 816/819).
- `ItemEntry` frame 0 normal / frame 1 roll shows `PendingHighlight` (square
  gold frame, `abilities_I34.dds`); `ItemEntry_Highlight` (circular ring,
  `inventory_I36.dds`) is the separate ring animation; `ItemSlot_Highlight`
  wraps the same ring for slots.
- Item text: `ItemEntryText` (sprite 118) `Nogard` 14 `#392612`; stack `xN`
  `$BodyFont` white; capacity `$TitleFont` 12 (rendered white `#f0e9e6`);
  headers `$TitleFont` 24 `#392612`; money `$BodyFont` 14 gold `#ceb874`.

## Validation

- `cmake --build native/build -j 8` clean; `ctest --test-dir native/build
  --output-on-failure`: 54/54 (adds `inventory-menu`; includes `journal-menu`,
  `hud`, `vulkan_render`); `.venv/bin/pytest -q`: 521 passed, 20 skipped.
- Real-install headless runs (`arl100ar_redcliffe_village`, 1920x1080,
  `SDL_VIDEODRIVER=dummy`, `DAO_SIM_INPUT`):
  - `--walk` without `DAO_HUD_FORCE`, click HUD Inventory (916,16): log
    `inventory: opened character='Hero' items=3`; frame shows HUD (portrait,
    nav bar, minimap) around the dimmed world with the open book, no opaque
    black rectangle, gold filigree, no approval bar, unlocked padlock,
    ink item names with icon frames and a gold PendingHighlight on the
    selected row.
  - Click Armor tab (stage icon #3): tab glows selected, 3 armor rows listed;
    hover row 2 → gold square frame + lighter hover ink; click sort picker:
    label cycles `Sort by type` → `Sort by Name`; hover close X (red X
    visible) and click: log `menu: inventory closed`.
- Side-by-side stage comparisons against the retail screenshot (aligned at
  scale ~2.006, origin ~ (855,297) from the close X / lock centroids): headers,
  name bar, tab row, slot columns/icons, XP/capacity bars, filigree and lock
  align; remaining diffs are data-driven (character name/save items/stats) and
  the backdrop / 3D model look noted below.

## Known gaps

- **Backdrop blur.** The retail screen shows the live world heavily blurred
  behind the dimmed backdrop; this phase only dims it (alpha 120 scrim) because
  the renderer has no screen-space blur pass yet. Tracked as a follow-up.
- **Paper-doll model fidelity.** It uses the live idle pose, studio lights and
  the placeholder hero appearance (no sheathed weapon mesh on the shoulder
  socket, no retail Aedan morph/armor set); the hero name/stats come from the
  current runtime state (no attributes/derived-stat system yet → armor/defense/
  attack/damage/fatigue read 0.0, health/resource default 100/100), while the
  retail screenshot is a different save. No full-body menu-pose/chromakey
  panel is wired.
- **Capacity fill** uses a proportional red bar on the 348x9 track
  (`capacity/capacity_max`); the retail screenshot's 2/70 fill reads as a much
  thinner sliver, so the exact ProgressBar fill mapping (mask/scale vs count) is
  still open.
- `open_inventory` currently builds a single character (controlled hero) with
  money 0; companions in the character selector, item actions (equip/use/drop)
  and the approval bar are not implemented.
