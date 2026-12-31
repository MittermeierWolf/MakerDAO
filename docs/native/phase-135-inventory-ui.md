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
  an opaque black rectangle. Behind the sharp HUD/overlay pass the live scene
  is blurred like the retail screen: `Backend::set_menu_backdrop_blur(radius)`
  is called per frame from the walk/fly/cut draw paths (`sync_menu_backdrop`,
  16 px at 1080p scaled by render height). Vulkan samples a 25-tap Gaussian in
  `post_composite.frag` (push constant `bloom.y`), while the software backend
  splits its queued draws at the first alpha `!depth_test` overlay item and
  runs a separable box blur (clamped edges, ~10–15 ms at 1080p) between the
  scene and overlay passes so the HUD stays sharp.
- **Real party data.** `input.money` comes from the loaded save's party gold
  (`loaded_save->money`, 0 for a new game). Companion party members follow the
  hero in the character selector (`--party` templates or sorted followers, same
  order as the HUD): their UTC template supplies equipment slot icons (UTC
  fallback from the matching area creature row when no `--party` list exists),
  their display name resolves from the template TLK name (e.g. `Ser Gilmore`),
  health/resource mirror the HUD party values, their live follower ActorBody
  (plus equipped weapon meshes riding the sheathed skeleton socket via
  `cut_node_world`) renders the paper-doll, and every member's carried
  `ItemList` joins the shared Party Inventory page and `n / 70` count.
  `inventory: opened ...` log now also reports `characters=N`.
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
- **Exact gfx values from the extracted ActionScript** (facts in
  `docs/reverse-engineering/phase-135-inventory-ui.md`, ffdec scratch
  extraction of `inventory.gfx`):
  - Capacity bar now uses the shipped `Download_ProgressBar` (sprite 790)
    100-frame fill timeline: `bake_inventory_menu.py` bakes
    `inventory_capacity_frame_00..99` (356x18 transparent strips, rendered
    from a fresh unlinked movie because `link_imports` redirects sprite 790)
    and the renderer picks `round(capacity/capacity_max * 100)` like
    `Inventory.as` `gotoAndStop`, blitted at (547.3,628.15). The count text
    is the gfx colour `#ceb874` (gold), not white.
  - Money follows `ItemUtils.FormatMoneyString`: 100 copper = 1 silver,
    100 silver = 1 gold; inline 22x24 coin icons (`ico_gold/silver/copper.dds`)
    after each denomination, gold shown only when > 0, silver when > 0 and no
    gold, copper always, space after gold/silver icons. Coin draws natural size
    instead of the previous squished 15x15.
  - Stack count uses `$BodyFont` 12 white (gfx StackSize markup) instead of 11.
- **UI sounds.** Inventory hover transitions play `glo_gui/gui_rollover`
  (tabs, close, arrows, rows, slots, sort, padlock); each real click plays
  `glo_gui/gui_button1` (empty parchment clicks are silent); keyboard tab/row/
  page changes play rollover, Enter (sort cycle) and Esc/I close play button1.
- **Floating item tooltips.** Rows and equipped slots now show the retail
  floating tooltip after the SharedLibrary.DisplayTooltip 0.2 s InitialDelay:
  - Content comes from the UTI/2DA tables: header `<item name> (<MaterialType>)`
    unless Unique, base item name from bitm_base 10007 via the talk table
    (fallback 10006 label) plus WeaponHandedness (Two-handed for
    EquippableSlots 1 / One-handed for 3), long material type from
    materialtypes.gda -> materialrules.gda (short/long strrefs via TLK, label
    fallback), then ItemUtils.ItemStatsList lines computed from itemstats.gda
    (base value per base item) * materialrules multipliers, with the
    itemstatdefines TLK labels, precision formatting and <powervalue/> /
    <percent/> tag substitution (verified: Ceremonial Armor (Red Steel) shows
    Armor 11.25 / Fatigue 16.80%, Dwarven Armor (Iron) 4.25 / 7.00%, Oathkeeper
    (Steel) Damage 8.40 / Critical chance 2.40% / Armor penetration 2.60 /
    Strength modifier 1.00). The effective material type for non-unique items
    resolves through ts_material.gda's MaterialProgression at level 1 for now
    (no hero level/leveling state exists; all three tested items are
    column-invariant). Non-equippable items use the default tooltip
    (header + UTI Description) instead.
  - Requirements / flags / gating: ItemRequirements lines computed from
    bitm_base ReqProp1/2 + vals + materialrules ReqProp1Mod/2Mod with
    properties.gda display names (Ceremonial Armor "Requires: 32 Strength",
    Oathkeeper "Requires: 15 Strength"); Damaged/Irremovable/Indestructible
    UTI flags emit red #CC0000 lines; ShowMaterial gates the header material
    suffix and LongMaterialType line; WeaponHandedness supports Two-handed /
    One-handed / Main hand (longsword+IsHeavy -> "Main hand", dual-wield master
    exception not checked yet because character mastery is not available).
  - Layout matches FloatingTooltip: `tooltips.gfx` TooltipBackground
    (`inventory_tooltip_bg` baked from `Tooltips_I26.dds`, 80x71) drawn as a
    real 9-slice (`blit_nine_slice` over `blit_region`, scale9 centre
    24.5/24.25..56.5/48.75), panel = field width (clamped 170..240, word wrap
    at 240) + 46 x text height + 34, text inset (19,17); header body14 gold,
    1 px gold separator, body lines body11 gold, wrapped by `wrap_tooltip_lines`.
  - Anchors follow the AS rule: hosts on the right half (list rows) open to the
    left with top aligned to the row top; left-column slots open to the right;
    4 px gap; panel clamped into the 1024x768 stage.
  - Delay state: `hover_since`/`tooltip_shown`; mouse motion restarts the timer
    when hovered row/slot changes; the viewer advances
    `inventory_menu_state.time_seconds` each frame and marks the overlay dirty
    once when the delay elapses. `ItemDefRow::name_strref` reads bitm_base
    field 10007.
  - Tooltip content still lacks rune-slot property lines (ItemRuneString needs
    runtime rune item objects; templates have no rune slots), requirement
    failure colouring / Arcane Warrior magic substitution and the
    dual-wield-master Main hand exception (need selected-character attributes
    and ability/mastery state). Non-unique MaterialProgression uses level 1
    until hero level/leveling data exists.
- **Scrollbar.** The list now draws the retail SharedLibrary.Scrollbar when
  the filtered list overflows the 11-row viewport (it stays hidden like
  `MovieUtils.HideMovie` when the range is empty):
  - `bake_inventory_menu.py` bakes `inventory_scroll_arrow_{up,down}_{normal,hover,down}`
    (RollOver glow frame 0/9 + Down frame 1), `inventory_scroll_thumb_{normal,hover,down}`
    and the 13x34 `inventory_scroll_shaft` tile (repeated vertically to the
  Slider height 370.56 like the Track shape's repeat fill).
  - Geometry from the AS: Scrollbar at (899,172), Slider (911,201), track
    height viewport 436.56 - 66 = 370.56, thumb range 370.56 - 34 = 336.56,
    down arrow origin (909,577.56), up arrow origin (905,172), arrows 21x21
    hit rects at (899,173) / (904,581.56); thumb x 905..930.
  - Interactions: up/down arrow clicks step `max(1, round(0.10 * max_scroll))`
    rows; pressing the track jumps the thumb centre to the cursor and starts a
    drag; pressing the thumb preserves the grab offset (Slider.ClickOffset);
    motion with left button down updates `list_scroll` from the pointer's
    position in the track; release clears `scroll_drag`; wheel stays ±3 rows.
    Hover on arrows shows the glow frame, hover/drag gives the thumb hover/down
    art, rollover sound plays on arrow entry, button1 on arrow/drag press.
    `row_at` ignores the scrollbar strip while it is visible.
  - Model note: our list scroll is an integer row index (rows are 40 pp stage)
    while the original scrolls YPosition by pixels; the thumb percent is
    `list_scroll / max_scroll` and arrow/pointer moves map back to the nearest
    row, so movement is stepped by whole rows instead of pixel-smooth.
- **Item properties and rune note.** Item tooltips now append
  ItemUtils.ItemPropertiesList from the shipped `itemprps.gda` (engine M2DA
  table 107, found via m2da_base.gda and DAODecomp GdaStore): UTI
  PropertiesList {PropertyID, PropertyPower} entries with IPType 1/2 render
  TLK(NameStrID) with `<powervalue/>` = power * Float0/Float1 scaling and
  green #55FF22 / red #CC0000 colouring (verified: Ceremonial Armor red
  "-3 armor" + green "+10 mental resistance"; Oathkeeper green "+1.5 armor
  penetration" + green "+10% to healing effects received"). Rune base items
  102/103 append the LOC_WEAPON_RUNE_DESC/LOC_ARMOR_RUNE_DESC note.
  `InventoryTooltipLine` gained `green`; renderer draws gold/red/green lines.
  DAODecomp corrections applied: Defense stat has no material multiplier
  (GetStat looks up the same column hash in materialrules; mult<=0 stays 1.0);
  requirement modifier uses the same ReqProp1Mod column for both slots and
  ReqProp2 is only counted when ReqProp1 is set.
- **Approval bar (runtime).** The on-page ApprovalBar (inventory.gfx root 685,
  stage 123,554) is drawn for companions present in the script-state approval
  table: baked `inventory_approval_bar` (330x80, anchor 10) + rating marker
  `inventory_approval_marker` (23x26) positioned on the 100-frame Anim_Rating
  track by GotoAndStopPercent((rating+100)/200). Tooltip on the
  Approval_HitArea_mc host (stage 150.9,596 250x10) at HostAnchor TOP /
  TooltipAnchor BOTTOM, MaxTooltipWidth 200, text `Approval: +N (description)`
  + blank line + LOC_APPROVAL_DESC. VM routines AdjustFollowerApproval (clamp
  -100..100), GetFollowerApproval (0 when absent), SetFollowerApprovalEnabled
  (insert/erase) and SetFollowerApprovalDescription (existing entries only)
  are implemented over GameState maps keyed by object tag; the inventory reads
  them per companion tag. Persistence is wired too: SaveGame parses/writes
  party field 16275 ({16276 object id, 16277 Sint32 rating, 16297 TlkString
  description}; field appended to the port schema, patched or rebuilt when
  absent), startup seeds GameState maps from the loaded save by matching the
  approval object id to the saved follower/area creature tag, and
  build_save_snapshot / write_runtime_save_out sync the list from
  script_state; the Python oracle mirrors the parser/writer and canonical
  APPROVAL lines, and the native/Python save bytes stay identical. Script VM
  tests cover enable, add/clamp +/-100, description and disable via synthetic
  NCS scripts; the inventory description falls back to the saved TlkString
  text when the strref does not resolve locally. Missing-entry fallback for
  old port saves: companion followers (`gen00fl_*`) seed retail initial
  approval when the save's approval list has no object-id match - Dog +100 /
  371489 "Friendly", other henchmen 0 / 371487 "Neutral"; summoned followers
  (bear_black/skeleton_normal/wolf) stay hidden. Verified on the Hero3 Slot_2
  Dog save: bar appears at the far-right +100 position and tooltip reads
  "Approval: +100 (Friendly)"; save-out writes the approval entry
  (1024/100/371489).
- **Simple floating tooltips.** `CloseButton` (LOC_CLOSE 371224), the capacity
  `ProgressBar_mc`/`Capacity_mc` host (LOC_CAPACITY 377713) and the seven
  category buttons (LOC_CATEGORY_* 363227..363232 / CRAFTING 393726) now show
  the retail SIMPLE_FLOATING tooltip: 0.2 s delay (shared `tooltip_host` key
  restarts whenever the hovered host changes), HostAnchor TOP/TooltipAnchor
  BOTTOM anchoring (centred on host, 4 px above it, clamped to the stage),
  BodyFont 11 gold text, and the TooltipBackground 9-slice at fixed 72 px height
  with width = text.width + 40. New `capacity_at` hit test tracks capacity-bar
  hover. The XP-bar tooltip (LOC_DETAILED_EXPERIENCE with current/max XP) is not
  wired yet because no XP/leveling state exists; stat-icon and approval-bar
  tooltips remain part of the missing stat/approval systems.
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

- **Paper-doll model fidelity.** It uses the live idle pose, studio lights and
  the loaded character's appearance (the hero currently uses the placeholder
  template; the sheathed back weapon is now rendered); the retail Aedan
  screenshot is a different save with a different morph/armor set. Hero
  name/stats come from the current runtime state (no attributes/derived-stat
  system yet → armor/defense/attack/damage/fatigue read 0.0, health/resource
  default 100/100); companion health mirrors the HUD party values (a loaded
  save whose `SavedCreature` health is 0 shows 1/1 like the HUD). The menu-pose
  / chromakey panel footage is not wired.
- **Companion page extras.** The character selector cycles companions and
  renders their slots/paper-doll, but the companion approval bar (retail depth
  179) is not drawn and the Equipment page does not yet show their carried
  items separately from the shared list. Followers without `--party` fall back
  to the matching area creature row for their UTC template.
- **Remaining tooltip blocks.** Item tooltips now include ItemRequirements,
  Damaged/Irremovable/Indestructible red flags, ShowMaterial gating,
  WeaponHandedness (including Main hand for heavy one-hand weapons),
  ItemStatsList, ItemPropertiesList (green/red property lines from
  itemprps.gda) and the rune base-type description note. Rune-slot property
  lines, requirement failure colouring / Arcane Warrior substitution and the
  dual-wield-master exception still need character attribute/mastery and rune
  item state. XP-bar (LOC_DETAILED_EXPERIENCE), stat-icon (CoreStats) and
  approval-bar tooltips are not wired (the XP/stat/approval systems are still
  missing).
- **List scrolling granularity.** The scrollbar and wheel/keys move whole
  rows (integer `list_scroll`) rather than the original's pixel YPosition;
  scrolling the last partially visible 11th row also does not clip at the
  viewport bottom the way Scrollable_mc would (minor with <=11 rows).
- **Companion approval bar** (`approvalBar` sprite 685, 130-frame timeline with
  Anim_Rating) is not drawn; the VM's `GetFollowerApproval` /
  `AdjustFollowerApproval` routines are stubs returning 0, so there is no
  approval value to show yet.
- `open_inventory` builds the party list once when opened; item actions
  (equip/use/drop/transfer, double-click, item compare) are not implemented and
  money is read-only.
