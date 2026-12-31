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

## inventory.gfx ActionScript (ffdec extraction, facts only)

Extraction for RE (scratch only, never committed):
`python native/tools/extract_gfx.py "<root>" inventory.gfx native/build/scratch/inv_extract/inventory.swf`
then `java -jar native/build/scratch/tools/ffdec/ffdec.jar -export script native/build/scratch/inv_extract/scripts native/build/scratch/inv_extract/inventory.swf`
(444 scripts; `__Packages/Inventory.as`, `ItemUtils.as`, `Behaviour/DisplayTooltip.as`,
`SharedLibrary/{ItemEntry,Item,ScrollingWindow,Scrollbar,ApprovalBar,CharSelect,XpBar,PaperDoll}.as`,
plus `item.gfx`-style default-package behaviour scripts). Facts read:

- Root frame-24 names: `Money_mc` = sprite 465 `HTMLMoney` at (442,98), holding
  `TextField` char 462 at +(122,6) (default markup `<p align="left"></p>`, Body
  colour `#ceb874`) and shape 464 (`inventory_I1CF.dds` pouch, 29x28 at +92,0).
  Money text is set from token `Party.Money.Total` with
  `ItemUtils.FormatMoneyString`: 100 copper = 1 silver, 100 silver = 1 gold;
  output is `<gold><ico_gold> <silver><ico_silver> <copper><ico_copper>` when
  gold > 0, `<silver><ico_silver> <copper><ico_copper>` when gold = 0 and
  silver > 0, else `<copper><ico_copper>`. Coin images are 22/23x24 atlas
  crops (`ico_gold/silver/copper.dds`); a space separates denominations after
  a coin image.
- Capacity: `ProgressBar_mc` = root depth 26 sprite 796 at (545,624.15); its
  child `Capacity_mc` is sprite 790 `Download_ProgressBar` at +(2.3,4.0), a
  100-frame timeline (`ProgressBar_mask` shape 787 + fill shape 789 with
  `inventory_I314.dds` + `CapacityNumber_mc` text at +(162.3,-3) TitleFont 12
  `#ceb874`; border strip sprite 795 at +0,20). `Inventory.UpdateCapacity`
  sets the text `<BackpackSize> / <BackpackMaxSize>` then
  `gotoAndStop(size/max * totalFrames)` — the fill is the frame strip for the
  rounded percentage (frame 2 = 7 px, 3 = 11 px, 4 = 14 px, 50 = 175 px,
  99 = 345 px at 1080p stage scale), not a solid colour.
- Item entry text markup: `ItemEntryText`/117 is `<p align="left"><font
  face="Nogard" size="14" color="#392612" ...`; `ItemEntryMaterialText` 12
  `#392612`; StackSize `$BodyFont` 12 white; headers `ItemHeader`-style
  TitleFont 24 `#392612`; XP label TitleFont 14 `#ceb874`; CharSelect name
  char 619 TitleFont 24 `#392612`. Colour constants
  (`ColorDefines.as`): `TEXT_DEFAULT_LIGHT` 13547636 (0xCEB874),
  `ITEM_TEXT_RED_ON_DARK` 13369344 (#CC0000), `ITEM_TEXT_GREEN_ON_DARK`
  5635874 (#55FF22), `ITEM_TEXT_GREY` 10066329 (#999999), `ITEM_TEXT_GIFT`
  16737023 (#FF62FF), `ITEM_TEXT_RED_ON_LIGHT` 10027008 (#990000),
  `FAILED_REQUIREMENT_TEXT_RED_ON_DARK` 12255232 (#BB0000),
  `TACTICS_TEXT_BEIGE` 14734481 (#E0D491).
- Tooltips: item rows (`SharedLibrary/ItemEntry.as`) attach
  `Behaviour.DisplayTooltip` with `TooltipType = TOOLTIP_TYPE_SIMPLE_FLOATING`
  and `InitialDelay = 0.2` s; `DisplayTooltip` forwards `GUITooltips.*`
  (HostAnchor/TooltipAnchor/HostX/Y/Width/Height/TooltipText + optional
  Compare0/1) to the external `tooltips.gfx` movie (FloatingTooltip sprite 42:
  TextField `ITemTooltipText` char 36 default
  `<p align="left"><font face="$BodyFont" size="11" color="#ceb874"><b><i>…`
  at (10,8) over 9-sliced `TooltipBackground` sprite 40 — texture
  `Tooltips_I26.dds` 80x71, scale9 center rect 24.5,24.25..56.5,48.75; sprite
  12 `ItemIconImage` 58x58; coin/money images in `tooltips.gfx`). Item tooltip
  HTML is composed by `ItemUtils.SetupEquipableTooltip`: `<header>Name
  (Material)</header>`, base item name (+handedness), long material type,
  damaged/irremovable/indestructible red lines, requirements
  (`ItemRequirements`), `ItemStatsList` from 2DA `item_stats_defines`
  (label/strref/precision/showInUI), `ItemPropertiesList` from `item_properties`
  (green/red colours), rune string, optional sell value. Also close/button tooltips:
  CloseButton and Capacity_mc use `LOC_CLOSE` / `LOC_CAPACITY` simple tooltips.
- Scrollbar (`SharedLibrary/ScrollingWindow.as`, `SharedLibrary/Scrollbar.as`,
  `SharedLibrary/Slider.as`, `Behaviour/Scrollable.as`):
  - Tree: `InventoryContents` (root frame 24 depth 38 at 534,172) holds
    `Viewport_mc` (sprite 783, placement -14,0 scale 0.99x1.02, shape 405x428
    -> 401x436.56), `Scrollable_mc` `ItemList` (781, placement -14,0),
    `Scrollbar_mc` sprite 259 at +(365,0) => stage (899,172); symbol bounding
    box 31x100. ScrollingWindow.FinalizeInstance binds Scrollbar_mc.SetHeight
    to Viewport_mc._height with Scrollbar_mc._y = Viewport_mc._y.
  - Children: `UpArrow_mc` sprite 227 at (6,0), `Slider_mc` sprite 246 at
    (12,29), `DownArrow_mc` sprite 258 at (10,69).
    * Arrows: `HitArea_mc` shape 212 21x21 (alpha 0) at UpArrow local (-6,1)
      (stage 899,173..920,194) and DownArrow local (-5,4) (stage
      904,581.56..925,602.56); `RollOver_mc` 222/253 is a 10-frame glow
      (frame 0 normal, highlight shape 218/252 alpha 0 -> 1 in 9 steps);
      `Down_mc` 226/257 has empty frame 0 and pressed shape 225/256/243 at
      frame 1.
    * Slider (`Slider.as`): `Track_mc` sprite 233 contains `HitArea_mc` shape
      229 (10x34, repeat fill) and shaft shape 232 (13x34, repeat fill -> the
      13 px shaft is a vertically tiled strip); `Thumb_mc` sprite 245 at
      (-9,-1) contains HitArea shape 212 scaled 0.9x1.38 (=18.9x29), RollOver
      240 (10 frames, normal thumb shape 236 25x34 + highlight 239 alpha
      0..1), Down 244 (empty frame 0, pressed shape 243 frame 1); visual thumb
      shape x = slider + 3..28 (25x34, centered on the 13 px shaft).
    * Geometry after Scrollbar.SetHeight(436.56): `m_nSliderHeightDiff` =
      initial scrollbar height 100 - Track height 34 = 66; Slider.SetHeight =
      436.56 - 66 = 370.56 -> Track shape height 370.56; `m_nDownArrowOffset`
      = 100 - DownArrow._y 69 = 31 -> DownArrow._y = 436.56 - 31 = 405.56
      (stage origin (909,577.56)); Slider origin stage (911,201).
    * Thumb/range: Slider.Vertical range = track height - thumb height =
      370.56 - 34 = 336.56; GetTrackOffset = Track HitArea yMin = 0 relative
      Slider; GetThumbOffset = Thumb HitArea yMin = 0; SetThumbPosition(p) sets
      Thumb._y = range * p (stage thumb top = 201 + 336.56 * p, visual top
      +1 px). Track top stage y = 201.
  - Behaviour: Scrollbar.ScrollbarValue is DataType.ConstrainedInteger(0..100),
    bound to Scrollable.YPosition (ConstrainedInteger 0..(content height -
    viewport height); 0 when viewport >= content). Scrollbar.OnScrollbarValue
    Changed hides the movie with MovieUtils.HideMovie when the value has an
    empty range (version: list fits), else ShowMovie. Arrows call
    `ScrollbarValue.ChangeValueBy(-/+10)` (10 % steps; ActionOnPress +
    RepeatActionWhilePressed, no explicit sound override -> default button
    click). Thumb/track: Slider.InitializeThumb onPress sets ClickOffset =
    mouse - thumb top-left and onMouseDrag sets thumb.y = mouse_y - ClickOffset
    (SliderValue.SetFromPercent); Slider.InitializeTrack onPress sets
    ClickOffset to the thumb centre (half thumb height) then drags, so a track
    click jumps the thumb centre to the cursor. Wheel: Behaviour.Scrollable
    onMouseWheel changes YPosition by `-delta * 20` pixels while over the list.
    Scrollable.OnYPositionChanged sets `_y = viewport._y - YPosition`.
    ScrollingWindow.ConnectScrollbar also performs the initial
    `Scrollbar.SetHeight(Viewport._height)` and `Scrollbar._y = Viewport._y`.
- Character select arrows/name updates via `GUI.SelectedChar.Name` token;
  `charselctL_m`/`charselctR_m` live inside CharSelect sprite 658; weapon set
  toggle button (`WeaponSetToggleButton`) has a simple tooltip LOC_SWAP_WEAPONS.
- Approval bar (`approvalBar` sprite 685 at 123,554): 130-frame timeline with
  `Anim_Rating` 100-frame sprites, `ApprovalText` and rating icons; driven by
  the Followers approval VM routines (currently stubbed to 0 in our VM, so the
  bar art is omitted on companion pages).
- Closes: root CloseButton sprite 803 (27x27) dispatches
  `GUI.HideFullScreenGUI`; open/close book sounds ST_OPEN_BOOK / ST_CLOSE_BOOK,
  container variant ST_OPEN_CONTAINER.

## tooltips.gfx ActionScript and tooltip layout (ffdec extraction, facts only)

`extract_gfx.py "<root>" tooltips.gfx native/build/scratch/inv_extract/tooltips.swf`
then export scripts to `native/build/scratch/inv_extract/tooltip_scripts`
(6 scripts at top level + `__Packages/*` + `SharedLibrary/*`). Facts read from
`__Packages/Tooltips.as`, `SharedLibrary/FloatingTooltip.as`,
`SharedLibrary/DisplayTooltip.as`, `SharedLibrary/Item.as`, `Item.as`:

- `SharedLibrary.Item.Init` configures item tooltips as
  `TooltipType = MULTILINE_FLOATING (2)`, `Offset = 2`, `InitialDelay = 0.2`,
  `MinTooltipWidth = 170`, `MaxTooltipWidth = 240`. DisplayTooltip defaults are
  fixed (0) with other values for simple/floating; tooltip host geometry comes
  from `GetGlobalBounds`.
- Anchor rule (`FloatingTooltip.SetTooltipAnchor`): if host centre/position x
  exceeds `stageWidth * 0.5` (512), `HostAnchor = TOPLEFT (4)` and
  `TooltipAnchor = TOPRIGHT (6)`; otherwise `HostAnchor = TOPRIGHT (5)` and
  `TooltipAnchor = TOPLEFT (7)`. `SetTooltipPosition` then takes the host box
  corner, subtracts `Offset` from both x and y, anchors the tooltip, then adds
  Offset to the tooltip x/y; the net effect is a 4 px horizontal gap and a
  2 - 2 vertical alignment for the default TOP corners (rows on the right page
  open to the left with the top aligned to the row top; slots on the left
  column open to the right).
- Text field `ITemTooltipText` (char 36 in FloatingTooltip sprite 42) at (10,8)
  inside FloatingTooltip uses `$BodyFont`, 11 px, bold italic, colour #ceb874
  gold, wordWrap false until the intrinsic width exceeds `MaxTooltipWidth`
  (then width = 240 and wordWrap = true); the field width is at least 170.
- `<header>...</header>` is rewritten as `<font size='14'>...</font>
<img
  src='tooltip_linebreak' vspace='12'/>
`: header at 14 px (same gold), then
  the 165x1 `tooltip_linebreak` image (image id 1, 165x1) and line break.
- Background `TooltipBackground` sprite 40 / texture `Tooltips_I26.dds`
  (80x71) sits at (-9,-9) in FloatingTooltip with a Scale9Grid centre rect
  (24.5,24.25)-(56.5,48.75) and is resized per text: multiline width =
  text.width + 46, height = text.height + 34 (from ResizeTooltip: width
  `text.width + text.x*2 + 8`, height `text.height + text.y*2` plus the
  9-px edge extensions; original background 80x72, hit shape 33 scaled
  0.4x2.25); simple floating tooltips keep the original background height.
  Text origin inside the panel is therefore about (19,17) from the panel's
  top-left (bg -9,-9 + text 10,8).
- Item tooltip content (`ItemUtils.SetupEquipableTooltip`): `<header>name
  (MaterialType)</header>` when unique=0 and MaterialType nonempty; then
  BaseItemName + WeaponHandedness for weapons, LongMaterialType, Damaged /
  Unremovable / Indestructible red lines (item has DamageFlags), requirements
  (ItemRequirements), ItemStatsList (2DA `item_stats_defines` rows with label
  strref / precision / showInUI, engine GetItemStat values), ItemPropertiesList
  (UTI PropertiesList -> `itemprops` / `propitem_def` rows, green/red by value)
  and ItemRuneString; sell value only inside a merchant store (store markdown
  > 0). Non-equippable/default tooltips are `<header>name</header>` + UTI
  Description (ItemUtils.ItemDescription).
- Material chain: UTI `Material` -> materialtypes.gda row id (10005), column
  10008 = materialrules row id; materialrules row: 10005 id, 10006 label
  fallback ("Rough"), 10007 short NameStrRef, 10008 LongNameStrRef. Resolve
  through the talk table (`GetTlkString(strref, label)`). E.g. UTI Material 60
  = materialtypes row 60 "Armor, Rough Hide" -> rule 15 "Rough" / "Rough Hide".
- BaseItemName: bitm_base.gda column 10007 (HASH_NAMESTRREF) resolved via talk
  table, fallback to column 10006 label ("Heavy armor", "Light armor").
- Base-item columns resolved through the `_2DA.as` hash constants matched
  against the columns list in bitm_base.gda (hash field 10001): col 6 =
  HASH_EQUIPPABLESLOTS 3585125922 (field 10011), col 44 = HASH_REQPROP1
  1326512164 (10049), col 45 = HASH_REQPROP1VAL 3922541164 (10050), col 46 =
  HASH_REQPROP2 1681763303 (10051), col 47 = HASH_REQPROP2VAL 1732394383
  (10052), col 52 = HASH_ISHEAVY 2313048561 (10057), col 53 =
  HASH_SHOWMATERIAL 1727412578 (10058). Row 58=1 for armor/clothing=0 of
  ShowMaterial; longsword and mace rows have IsHeavy=1, dagger 0, greatsword 0.
- Item requirements (ItemUtils.ItemRequirements + SetupEquipableTooltip):
  for each of ReqProp1/ReqProp2 (when nonzero and value>0) requirement value =
  bitm_base ReqPropNVal + materialrules ReqPropNMod (fields 10015/10016; the
  Toolset/nexus example Dragonbone massive Str = 22 + 20 = 42). Property name
  is properties.gda row's display name (10005 id, 10006 label, 10011 TLK
  NameStrRef, e.g. 1 Strength -> TLK 238932 "Strength"). Checked against the
  shipped items and the DAO wiki tables: Heavy chest Red Steel 18 + 14 = 32
  Strength (Ceremonial Armor 32 strength, Armor 11.25, Fatigue 16.80%); Iron
  Heavy 18+0=18; longsword Steel 11+4=15 Strength (Oathkeeper). The engine
  returns "Requires: <value> <PropertyName>" lines (wiki transcriptions show
  "Requires: 32 strength"); the failure line uses red #CC0000 (we do not have
  the selected character's attribute values yet, so our lines stay gold).
- ShowMaterial / handedness / flags (ItemUtils.ShowMaterial,
  WeaponHandedness, SetupEquipableTooltip): header suffix " (MaterialType)"
  only when Unique == 0 AND ShowMaterial(base) == 1; the LongMaterialType
  line only when ShowMaterial(base) == 1. Handedness appends ", Two-handed"
  for EquippableSlots 1, ", One-handed" for 3 when !IsHeavy, ", Main hand"
  (LOC_MAIN_HANDED 384109 = "Main hand") for 3 when IsHeavy unless
  CreatureUtils.IsDualWieldMaster(selected char) (then One-handed). Damaged
  comes from the UTI root field Damaged (TLK 336177 "Damaged",
  LOC_IRREMOVABLE 363225 "Cannot be unequipped", LOC_INDESTRUCTIBLE 363226
  "Indestructible", all red #CC0000). Weapon/armor rune base types append an
  italic rune-description note (LOC_WEAPON_RUNE_DESC 394134 /
  LOC_ARMOR_RUNE_DESC 394135); runes and UTI PropertiesList were not present
  on the inspected templates. ItemPropertiesList needs the engine's item
  property definitions (TABLE_ITEM_PROPERTIES = 107, HASH_IPTYPE 1340467571,
  HASH_ISNEGATIVE 3656261301, HASH_NAMESTRID 2972972793, HASH_LABEL 3030163814,
  HASH_SCALINGVECTOR 905976579); resolved through DAODecomp GdaStore below.
- Item property definitions / ItemPropertiesList (DAODecomp GdaStore::Load
  0x004E0BF0, CCItem.h attributes "Properties"/"PropertyPowers"):
  the GDA store index is the shipped m2da_base.gda; rows map table ids to
  worksheets: 6 Items/BITM, 89 Material Types/materialtypes, 107 itemprps,
  109 Item Stat Defines/itemstatdefines, 110 Item Stats/ItemStats, 159 Material
  Rules/materialrules. Table 107 is therefore the shipped `itemprps.gda` (176
  rows, 18 columns), not the 62-row itempropdef.gda/itemprops.gda files:
  10005 ID, 10006 Label, 10007 NameStrID (TLK), 10008 IPType, 10012 Float0,
  10013 Float1, 10016 ScalingVector ("Float0"/"Float1"/Int1/empty), 10018
  IsNegative. UTI on-disk PropertiesList entries are structs {PropertyID,
  PropertyPower} (CCItem register names "Properties"/"PropertyPowers",
  offsets +0x680/+0x69C). ItemPropertiesList walks entries in order, keeps
  IPType 1 (ability) or 2, resolves TLK(NameStrID, Label), replaces
  "<powervalue/>" with PropertyPower * scaling value (Float0 -> 10012, Float1
  -> 10013; empty/other -> 0), and colours green (ITEM_TEXT_GREEN_ON_DARK
  5635874 #55FF22) when IsNegative == 0 or red (ITEM_TEXT_RED_ON_DARK 13369344
  #CC0000) when IsNegative != 0. Verified on the shipped items: Ceremonial
  Armor PropertiesList {6102 power 1, 10016 power 10} -> red "-3 armor"
  (Float0 -3.0) + green "+10 mental resistance"; Oathkeeper {1504 power 3,
  5000 power 2} -> green "+1.5 armor penetration" (Float0 0.5) + green
  "+10% to healing effects received" (Float0 5.0).
- CCItem::GetRequirement (0x00755270) reads ReqProp1/Val and ReqProp2/Val from
  table 6 (bitm_base) and adds the same materialrules column (hash 0xa8da350f =
  field 10015 ReqProp1Mod) to both; GetRequirementCount (0x007531C0) only
  counts ReqProp2 when ReqProp1 is set. Its only creature-dependent case:
  Arcane Warrior ability 0x427f with magic > strength changes a Strength
  requirement to Magic (not implemented yet). CCItem flags: data-tree
  attributes "Damaged", "Irremovable", "Indestructible" (CCItem.h offsets
  +0x5E0/+0x630/+0x640); only Damaged is in default UTIs, the other two are
  runtime flags. Rune base types 102 (weapon rune) / 103 (armor rune) append
  LOC_WEAPON_RUNE_DESC 394134 / LOC_ARMOR_RUNE_DESC 394135; rune-slot property
  lines need runtime rune item objects.
- Party approval (SharedLibrary.ApprovalBar + DAODecomp CCParty, commit
  594ba3be1a8c93af7f4a84696b7559d992bb3d23): approval lives in the party
  approval table (save party field 16275 list of {SavegamePartyApprovalID
  16276, SavegamePartyApprovalLevel 16277, SavegamePartyApprovalDesc 16297
  TlkString}; ModifyFollowerApproval clamps -100..100; SetApprovalEnabled
  inserts {id, 0, empty} or removes the entry; SetApprovalDescription updates
  existing entries only; GetFollowerApproval returns 0 when absent; keys are
  creature object IDs, we key by object tag in GameState since VM object refs
  carry tags). ApprovalBar.as: UpdateApproval reads
  CreatureUtils.GetApprovalInfo (Enabled/Rating/Description), hides the movie
  when disabled, otherwise GotoAndStopPercent((rating+100)/200) on the
  100-frame Anim_Rating_mc 669 (marker sprite 668 shape 667 23x26 at x
  -8..233 across frames, root (123,554) + (28,31)); tooltip
  MULTILINE_FLOATING HostAnchor TOP / TooltipAnchor BOTTOM MaxTooltipWidth
  200: "<LOC_APPROVAL 371241>: [+]<rating>[(<description>)]\n\n<LOC_APPROVAL_DESC
  371483>" (plus sign only when rating > 0; parentheses only when the
  description is non-empty). Bar geometry: ApprovalBar 685 at stage (123,554),
  bar shape 671 280x18 at +(13,42), end icons 675/678 30x32 at +(4,30) /
  +(278,30), Approval_HitArea_mc 665 shape 664 250x10 at stage (150.9,596).
- Approval save persistence + missing-entry fallback: party field 16275
  entries {16276 Uint32 object id, 16277 Sint32 rating, 16297 TlkString
  description ref+text}. The port schema appends it after PARTY_PLOT_MANAGER
  (shared template order/index across C++ and Python), patch writer replaces
  the list only when changed (rebuild when the base save lacks the 16275
  declaration), load maps SavegamePartyApprovalID -> saved party-follower or
  area-creature object_id -> tag to seed GameState, and runtime saves write
  approvals from script_state (tag-sorted; object ids from follower rows).
  Real retail saves (Hero Slot_1..Slot_21) carry one approval entry per story
  companion under its area creature object id: Dog 13282 always rating 100
  with desc strref 371489 "Friendly"; early Alistair 4156 rating 2 with
  371487 "Neutral"; later values use 371488 "Warm" / 394162-394165. Summoned
  followers (bear_black, skeleton_normal, wolf) have follower rows but no
  approval entry. Old port-created saves (e.g. Hero3 Slot_2 with gen00fl_dog
  object 1024) predate the list, so startup/runtime seed retail initial values
  when an entry is absent: `gen00fl_*` story companions are approval-enabled
  (CCParty::SetApprovalEnabled is called by their recruit scripts), Dog starts
  +100 / 371489 (LOC_APPROVAL_HIGHEST), other henchmen 0 / 371487
  (LOC_APPROVAL_NEUTRAL); non-companion followers stay disabled.
- Item stats chain (ItemUtils.ItemStatsList / WeaponHandedness /
  ShowMaterial, 2DA layouts from the Dragon Age Toolset Wiki
  BITM_base.xls and Materialtypes.xls pages):
  - itemstats.gda rows share bitm_base row ids (10005) and carry 17 float
    columns at 10007..10023 in this order: Attack, Damage, DamageRange, Armor,
    ArmorPenetration, Defense, BaseAimDelay, Dspeed, CritChanceModifier,
    AbilityCostModifier, MissileDeflection, OptimumRange, SpellPower,
    RngdPenalty, AttributeMod, Attribute0, Attribute1.
  - itemstatdefines.gda rows: 10005 ID (row index used by GetItemStat(item,
    index) for index 1..n), 10006 Label (must match the itemstats column
    name), 10007 NameStrRef, 10008 CreatureProp, 10009 bShowInUI,
    10010 Precision (decimals; 0 = round to integer). Rows: 1 Armor
    (370910, Show 1, Prec 2), 2 Damage (370911, 1, 2), 3 Defense (370912, 1,
    2), 4 Attack (370913, Show 0), 5 CritChanceModifier (TLK "Critical
    chance: <percent/>", 370914), 6 ArmorPenetration (370915 "Armor
    penetration"), 7 AbilityCostModifier (TLK "Fatigue: <powervalue/>%",
    370916), 8 MissileDeflection (370917), 9 OptimumRange (375736 "Range",
    Prec 0), 10 Spellpower (370751, Prec 0), 11 RngdPenalty (no strref, Show
    0), 12 AttributeMod (395011 "Strength modifier").
  - materialrules.gda rows: after the id/label/name strrefs (10005..10008),
    fields 10009..10022 are Damage, Armor, CritChanceModifier,
    ArmorPenetration, ShieldRating, AbilityCostModifier, ReqProp1Mod,
    ReqProp2Mod, RuneCount, CostMultiplier, AbilityScoreModifier, OptimumRange,
    Spellpower, MissileDeflection multipliers (e.g. Red Steel row 5: Damage
    1.4, Armor 1.8, Crit 1.4, ArmPen 1.6, ShieldRating 1.4, AbilityCost 1.2,
    ...). materialtypes row 10008 is the materialrules id (Armor, Red Steel
    row 5 -> rule 5).
  - ts_material.gda is the MaterialProgression table: 10005 ID, 10006 label,
    10007..10021 = Material1..Material15; for non-unique items the Toolset Wiki
    formula picks column ((hero level - 1) / 3) + 1 (level clamped 1..45) to
    get the effective material type id, then materialtypes -> materialrules.
    Example UTIs: gen_im_arm_cht_hvy_cer BaseItem 11 Material 5 Prog 26 (all
    columns 5 Red Steel); gen_im_arm_cht_med_spl / _dwv BaseItem 10 Material 1
    Prog 46 (all-metal progression: level 1..3 -> 1 Iron, 4..6 -> 2 Gray Iron,
    ...).
  - GetItemStat(item, statId) = itemstats base value for the item's BaseItem
    row and the matching column * the materialrules multiplier for that stat
    (Damage, Armor, CritChanceModifier, ArmorPenetration, AbilityCostModifier,
    OptimumRange, Spellpower, MissileDeflection; other stats including Defense
    have no material multiplier). Checked arithmetic on the shipped items:
    Heavy chest (itemstats Armor 6.25, Fatigue/AbilityCost 14.0) with Red Steel
    -> Armor 11.25, Fatigue 16.80%; Medium chest 4.25, Fatigue 7.00 with Iron;
    Longsword (Damage 7.0, Crit 2.0, ArmPen 2.0, Strength modifier 1.0) with
    Steel (1.2/1.2/1.3) -> 8.40, 2.40%, 2.60, 1.00. DAODecomp (commit
    594ba3be1a8c93af7f4a84696b7559d992bb3d23) confirms CCItem::GetStat
    (0x00753CE0): GetStatColumnHash (0x007530A0) looks up the
    itemstatdefines Label string (table 0x6d=109, hash 0xb49ca166) and lower-
    case CRCs it; base float from table 0x6e=110 (ItemStats) by base item row +
    column hash; multiplier from table 0x9f=159 (materialrules) row
    GetMaterialTypeMaterial (0x00753C90: table 0x59=89 materialtypes Material
    column, hash 0x56bce3d9) using the SAME column hash; if the multiplier is
    <= 0 it stays 1.0. materialrules has no "Defense" column, so Defense is not
    scaled (we initially mapped ShieldRating and corrected it). Shared
    itemstats/materialrules column hashes: Damage 1486473115, Armor 4194070896,
    CritChanceModifier 1621741312, ArmorPenetration 2006584394,
    AbilityCostModifier 2383800609, MissileDeflection 798515487, OptimumRange
    1734208093, SpellPower 2531942552; ShieldRating column hash 2017962320 has
    no itemstats counterpart.
  - Formatting: skip stats whose value is 0 or bShowInUI != 1; format with
    Precision decimals (or rounded int when 0); label from TLK NameStrRef with
    fallback Label; replace "<powervalue/>" with the value (no extra %),
    or replace "<percent/>" with the value and append "%", else
    "Label: value". ItemUtils.WeaponHandedness appends ", Two-handed" when
    EquippableSlots == 1 and ", One-handed" when == 3 (becomes ", Main-handed"
    for heavy one-hand weapons unless the selected character is a dual-wield
    master, via bitm_base IsHeavy + CreatureUtils.IsDualWieldMaster). The
    header material suffix and LongMaterialType are only emitted when
    ShowMaterial(base item) == 1 and Unique == 0; MaterialType/LongMaterialType
    read the effective token MaterialType (progression-resolved).
- Simple button tooltips (`Inventory.as SetupInitFunctions`, `ItemCategoryButton.as`,
  `SharedLibrary/XpBar.as`, `WeaponSetToggleButton.as`, `Localization.as`):
  - CloseButton: SIMPLE_FLOATING, HostAnchor TOP, TooltipAnchor BOTTOM,
    `Localization.Strings.LOC_CLOSE` (= 371224); CloseButton itself dispatches
    `GUI.HideFullScreenGUI`.
  - Capacity_mc: SIMPLE_FLOATING, HostAnchor TOP, TooltipAnchor BOTTOM,
    `LOC_CAPACITY` (= 377713).
  - ItemCategories icons 0..6: `ItemCategoryButton` extends StickyButton,
    SIMPLE_FLOATING, HostAnchor TOP, TooltipAnchor BOTTOM, tooltip source =
    `sName = Inventory.aCategoryNames[index]`; Localization ids in category
    order: LOC_CATEGORY_ALL 363227, WEAPONS 363228, ARMOR 363229, ACCESSORIES
    363230, OTHER 363231, CRAFTING 393726, PLOT 363232 (Container uses BUYBACK
    381670 / SELLBACK 394136 variants instead).
  - XpBar: SIMPLE_FLOATING, HostAnchor BOTTOM, TooltipAnchor TOP, text
    `LOC_DETAILED_EXPERIENCE` 397744 with StringUtils.ReplaceArgs(currentXP,
    maxXP, level+1) from `CreatureUtils.GetExperienceInfo("GUI.SelectedChar")`.
  - WeaponSetToggleButton: SIMPLE_FLOATING, HostAnchor RIGHT, TooltipAnchor
    LEFT, `LOC_SWAP_WEAPONS` 371233 (+ key binding when mapped); also
    `ST_TOGGLE_WEAPON` sound.
  - CoreStats stat icons (MiniStats overlays): MULTILINE_FLOATING, HostAnchor
    RIGHT, TooltipAnchor LEFT, multi-line stat detail strings; ApprovalBar also
    adds DisplayTooltip (its tooltip source is the approval description set
    through the follower approval VM).
  - SIMPLE_FLOATING layout: text field width = intrinsic text width, autoSize
    left, no word wrap (MinWidth applies only when set > 0); ResizeTooltip uses
    hit width = text.width + text.x*2 + 2 (not +8), and does NOT set the
    background height, so the 80x72 TooltipBackground keeps its original
    72 px height while its width becomes hit_width + 9 + 9 (text.width + 40);
    text still sits at panel (19,17). PositionTooltip with HostAnchor TOP /
    TooltipAnchor BOTTOM: x = host centre x - tooltip width/2, y = host.y -
    height - Offset - Offset (tooltip sits 4 px above the host top).
