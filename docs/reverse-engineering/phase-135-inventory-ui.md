# Phase 135 — inventory.gfx / bookback.gfx facts (inventory screen)

Source: local install (`DAO_ROOT`), `inventory.gfx` and `bookback.gfx` resolve
from `packages/core/patch/patch003.erf` (3 containers tie; newest patch wins).
Tools: `native/tools/scan_gfx.py`, `render_gfx.py`, `dao_port.gfx.parse_movie`,
`native/tools/bake_inventory_menu.py`. Art is read-only from the install;
assets are baked under `native/build/menu/` (never committed).

## bookback.gfx

- 1024x768 stage, 51 frames, background colour (102,102,102).
- Frame 25 root depths: 1 = `BlackBack` (sprite 2, opaque black full-stage
  rectangle), 3 = book cover/pages (sprite 5, alpha bounds x 31..1008,
  y 30..752, 87% coverage). The inventory screen keeps the world visible
  around the book, so the bake draws only depth 3.

## inventory.gfx

- 1024x768 stage, 60 frames, settled fade-in frame 24 / 25; close fade-out
  starts at 29+.
- Root frame-24 depths (sprite ids):
  1 IconDestroyDropTarget(805), 3 CloseButton(803, at 897.45,60.5, 27x27),
  7 (808, 489,174), 26 ProgressBar(796, 545,624.1), 36 (795, 545,609),
  38 InventoryContents(784, 534,174), 66 (811, 510.05,90.7),
  121 InventoryHeader(766, 512,60), 123 ItemSortPicker(764, 763,98,
  scale 0.902), 129 (816, 43,607.5), 131 (819, 39.95,84.75, 1.004),
  133 paperdoll_mc(733, 143,138, 270x459 interior), 139 PaperDollFlash_mc(728,
  46 frames), 147 MiniStats(725, 149,144), 177 (822, 97,134, scale
  2.355x4.217 gold filigree frame), 179 approvalBar(685, 123,554 — companion
  only), 201 CharSelect(658, 82,93), 229 Equipment(386, 41.59, frame 11 =
  hero slot set + weapon-set toggle), 355 (825, 223,120), 357
  EquipmentHeader(388, 65,60), 359 RadialMenu(617, 23 frames).
- Equipment slots (`inv_slots_all` sprite 348, 45 frames; frame 20 has all 11
  slots): 80x80 sprites with 58x58 silhouettes at +11,+11, two columns:
  left Weapon1/Helm/Gloves/Armor/Boots at x 53.55, right Ammo/Weapon2/Belt/
  Amulet/Ring1/Ring2 at x 421.55; y steps 74 px from 144.4 (right) / 218.4
  (left). Hover sweep glow = nested depths 89 (green clip rect) + 90
  (`abilities_IA1.dds`), stripped from the base bake.
- Item list: InventoryContents (534,174) -> ItemList at (-14,0) = (520,174);
  ItemEntry row height 40 px, icon frame 36x36 at entry (0,2) using
  `inventory_I4E.dds` (sprite 80/79/78), icon 32x32 at (+2,+4), name text
  field at (37,8)+(2,-4) `Nogard` 14 `#392612`, material text 12 `#392612`,
  stack text white right-aligned at (19,22); row divider at y=211 for row 0
  (entry origin y=172) x 546..883.
- ItemEntry states: sprite 136 frame 0 normal, frame 1 roll. Roll/depth 23
  `PendingHighlight` (sprite 135, 30-frame alpha loop) draws a square gold
  frame: `abilities_I34.dds` 70x70 at placement (1.8,3.8) scaled 0.7714 (54x54
  footprint, inner sprite 133 offset -14,-14). `ItemEntry_Highlight` (sprite
  180, 16 frames wrapping 44-frame ripple sprite 179/178/177 bitmap 176
  `inventory_I36.dds` 71x70) is the circular gold ring; `ItemSlot_Highlight`
  (sprite 61, 10 frames wrapping sprite 60) is the same ring for equipment
  slots. Nested frame 0 alpha is 0, so the bakes pin a visible inner frame.
  `ItemEntry_New` uses the same square frame bitmap at (-9,-8) (new-item mark).
  `Item_unequipable_m` (130) has a grey translucent strip (-700..-60 twips) +
  repeated text at alpha 0 normally.
- Category tabs: ItemCategories(554,133), 7 icons at local x
  {27,68,109,150,199,240.45,275}, local y -9; hit/glow positions measured on
  the reference stage ~x 604/646/690/736/777/815/854, y 140..172; selected
  state uses down frame + halo (`nav_*_selected`).
- CharSelect name: name bar 325x23.6 at +32,+9; `charselect_name` text 619
  `PLAYER NAME` `$TitleFont` 24 `#392612`; arrows sprites 634 (left, 35x30 at
  +2,+11) and 644 (right at +361,+11).
- MiniStats values: health/resource/fatigue + armor/defense/attack/damage
  fields at local y {3.3, 28.3, 53.3} / {340, 368, 395, 422} (relative to
  MiniStats 149,144), `$BodyFont` 12 white, field text at +26.5.
- XP bar: root 816 (43,607.5) -> sprite 815 -> XPLabel(745, 62.7,14.6)
  right-aligned `$TitleFont` 14 gold `#ceb874`, XPBar_mc(743, 110,21).
- Capacity bar: ProgressBar 26: bg shape 792 (bitmap 791 `inventory_I317.dds`
  351x11), fill bitmap 788 `inventory_I314.dds` 348x9 (red→yellow gradient,
  masked by red mask shape 144 scaled 9.69), text 785 `$TitleFont` 12 at
  (162.3,-3); strip 795 (bitmap 793 `dxt_1printy.png.dds` 351x12) at +0,20.
  Measured retail text paint is near-white `#f0e9e6`, red fill at 2/70 reads
  ~4 px wide on the dark track (exact mask/scale mapping still open).
- Paper-doll lock/padlock: no atlas crop exists (drawn by ActionScript);
  reconstructed in `make_lock_icon()` (36x56, two green chevrons over a 27x27
  neon green frame with keyhole) at stage ~(370,536) drawn 30x48.
- Text colours from embedded markup: ink `#392612` (57,38,18), gold `#ceb874`
  (206,184,116), header 24 `#392612`, approval text red `#990000`, values
  white; highlight/roll row text measured from the reference as a lighter
  warm grey-brown (~86,75,44 on average glyph cores; no blue pixels exist on
  the reference).
- Fonts: `$TitleFont` -> `nogard.ttf`, `$BodyFont`/Nogard body ->
  `nogard_text.ttf`; item entry text markup names `Nogard` 14 which matches
  the `nogard.ttf` face used for headers (width/height verified against the
  reference).
- Item icons (`ico_*.dds` like `ico_armor_light.dds`) are not standalone
  resources; they resolve as crops of the shared `atl_*_dat.xml` atlas pages
  (DXT1 page, e.g. 57x57 region for `ico_armor_light.dds`).
- Player template (`player_placeholder_human_m.utc`) equipment: type 0
  `gen_im_wep_mel_lsw_oth`, 4 `gen_im_arm_cht_lgt_ltr`, 6 boots, 7 gloves;
  carried `ItemList` 3 chest armors (`gen_im_arm_cht_hvy_cer`,
  `gen_im_arm_cht_med_spl`, `gen_im_arm_cht_med_dwv`). Example UTI
  `gen_im_arm_cht_lgt_ltr`: BaseItem 9, Icon `ico_armor_light.dds`, Cost 2000.
- Reference screenshot alignment: `invetory_ui.jpeg` 3790x1981, stage scale
  ~2.006, origin ~ (855,297) (fitted on close-X and padlock centroids),
  stage 1024x768.
- Weapon sockets (`bitm_base` + `weaponparts.gda`): the sheathed longsword row
  resolves to node `Prop10` while the drawn hand node is `Prop01` (offhand
  `Prop02`); the inventory paper-doll renders the sheathed node so the hilt
  sits behind the shoulder. Companion ActorBodies carry their own weapon actor
  (`equip_owner_body`) whose socket matrix is the owner's `cut_node_world`.
- Save party facts: `savegame.das` stores party gold in the party struct
  field `16212` (SaveGame.money) and followers in plot/area rows; when a
  follower has no `--party` UTC template, the matching area `creature` row's
  template resref (e.g. `bhn100cr_gilmore` -> "Ser Gilmore" TLK name) supplies
  the Equipment-page template. Player template `Equip_ItemList` primary weapon
  set is `SetNumber != 1` (set 1 lives in the same list).
