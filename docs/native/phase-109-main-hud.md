# Phase 109 — Main in-game HUD (party portraits, menu bar, minimap)

Replaces the debug text overlay as the default in-game HUD with the retail
Scaleform-derived layout: stacked party portraits with health/resource arcs
and selection, the nine-button top menu bar, and the top-right minimap.
Source-art facts and hashes are in
`docs/reverse-engineering/phase-109-main-hud-art.md`.

## Art bake

`native/tools/bake_hud.py` renders the shipped `portraits.gfx`, `navbar.gfx`
and `minimap.gfx` layers to straight-alpha `.rgba`/`.size` files in the menu
art directory (`native/build/menu` by default; the runtime finds it through
the same `menu_art_directory()` lookup as the menu/journal art):

- `hud_portrait_{dark,frame,selected,bg,placeholder}` (114x113 / 74x74 /
  72x72), `hud_portrait_health/mana/stamina` (1140x1130 sheets, 10x10 cells,
  frames 0..99), `hud_party_buttons` (114x76 atlas: select-all/hold-position
  x normal/hover/down), `hud_navbar_bar` (449x49), `hud_nav_icons` (558x186
  atlas: 9 icons x normal/hover/down 62x62), `hud_minimap_frame` (204x230
  crop of stage 820..1024 x 0..230, frame 24, map/black backing/label
  hidden), `hud_minimap_buttons` (84x27), `hud_minimap_player` (16x16).
- Health/mana/stamina sheets are separate because the movie's three progress
  tracks share one 100-frame sprite; hiding the other class's tracks while
  baking lets the runtime pick the sheet per member (mage = blue mana,
  otherwise gold stamina).
- The minimap zoom button normal cell is the frame-0 composite (ring +
  four-way arrow, matching the retail still); hover/down add the white glow
  cross fade (frames 3/5 of the down sprite).

```bash
PYTHONPATH=src .venv/bin/python native/tools/bake_hud.py \
  "<DAO install root>" native/build/menu
```

Without the baked files `MainHudRenderer::ready()` is false and the viewer
falls back to the previous diagnostic text overlay (and prints the bake hint),
so the viewer still runs before a bake.

## Runtime renderer

`dao::ui::MainHudRenderer` / `MainHudState` (`native/include/dao/ui/main_hud.hpp`,
`native/src/ui/main_hud.cpp`):

- Stage mapping: 1024x768 authored stage anchored per widget at 1:1 for
  1920x1080 (`hud_ui_scale = min(w/1920, h/1080)`); portraits left/top at
  (6, 2/101/201/300) with 114x113 art, menu bar centred, minimap right/top
  from stage x=820, quickbar reserved for the bottom-left later.
- Portraits draw dark ring -> class backdrop (74x74 at +20,+20) -> 72x72
  portrait snapshot (+23,+21) -> health arc sheet cell -> resource arc sheet
  cell -> ornate frame -> selected glow on the controlled member.  Arc frame
  = round(value/max * 99) clamped 0..99, so 0 is empty and full is 99.
- Top bar draws the 449x49 plaque and all nine icons from the atlas; hovered
  icons cross-fade to the brightened cell over 0.12 s, pressed shows the
  pale-gold cell, and a localized tooltip label is drawn under the bar.
  Labels come from the Controls keybind strrefs (Character Record 373296,
  Journal 373297, Inventory 373298, Skills 373299, Spells & Talents 373300,
  Map 373302, Main Menu 373304, Tactics 373305; Party uses the fallback
  "Party").
- Minimap: baked frame crop + zoom-button cell + area label (TitleFont
  `nogard.ttf`, gold with dark shadow).  The circular map is a 48-segment
  triangle fan sampling a top-down area texture built from the ARL
  navigation grid (`build_minimap_map`: walkable = parchment, 1-pixel wall
  outline, unwalkable/background = dark sepia, 24 padded cells, 2 px/cell,
  north = image top).  The fan is centred on the player and maps a square
  window of 22/32/44/64 m (default 44 m) across the 172 px circle; the zoom
  button cycles the window.  Facing (`player_yaw`, actor local +Y) draws a
  translucent FOV wedge under the player marker; the 16x16 `PlayerIcon`
  sprite is centred.
- All static quads are rebuilt only when the state signature changes (stats,
  selection, hover/press, labels, portrait revisions, layout size); the
  minimap fan/wedge/marker (~100 vertices) rebuild each frame.  Meshes are
  marked dynamic once per frame for the persistent-buffer path.
- Draw cost measured on `arl100ar_redcliffe_village` (1920x1080, dummy SDL,
  130 frames): `hud profile: draw_hud 0.03 ms` per frame.

## Viewer wiring

`native/tools/dao-area-view.cpp` constructs the HUD state/renderer with the
menu art directory, calls `viewer::configure_main_hud` (viewer module
`native/src/viewer/main_hud_setup.cpp`: localized area label, nav tooltips,
minimap texture/bounds from `NavGrid`), and binds the state/renderer through
`DAO_INTERACTIVE_CONTEXT_FIELDS` (plus `hero_class` and
`current_character_name`).  `interactive_context.hpp`/`interactive_loop.hpp`:

- Party sync each frame: count = active party (max 4); names from the current
  character name (hero) or UTC template display names (followers); health
  from the controlled member's live combat health or the area creature's
  template health for non-controlled members; `uses_mana` = hero class mage;
  resource is full (100/100) because mana/stamina are not tracked by the
  runtime yet.
- Portraits: on first sight of a member, `viewer::render_head_portrait`
  renders the head parts (`_hed`, `_har_`, `_eye`, `_ulm_`, `_brow`,
  `_lash`, `_stache`, `_beard` material names) of the bound body/PlayerBody
  in model space (Z-up, ~1.86 m character) through the software backend into
  a 72x72 circular-alpha snapshot, orbiting 0.45 rad to the right of the face
  direction so the face turns toward the viewer's right like the retail
  stills.  Face direction comes from face-bbox centre -> eye centroid (+Y
  fallback).  If no body/head is available (e.g. a creature not present in
  the area, or a non-humanoid), the baked 72x72 dark placeholder is used.
- Pointer: `DAO_MOUSE` / real poll drives logical HUD hover; over HUD widgets
  world hover picking is suppressed.  Left click on a portrait calls the
  existing `switch_controlled_member`; Enter key switching (`F1`–`F4`) also
  moves the selected glow because controlled_member is synced.
- Menu buttons: Journal opens the existing journal (`journal_open` +
  `game_menu.open_journal()`), Escape/Main Menu opens the pause menu
  (`open_pause()`); Character/Ability/Skills/Inventory/Map/Tactics/Party are
  not implemented screens yet, so clicking them prints a log line and shows
  a 2.5 s centred HUD notice ("<label> is not available yet").  Clicking the
  minimap circle shows "Area map is not available yet"; the zoom button
  cycles the minimap window.
- Select-all / hold-position buttons toggle their pressed art and log state;
  formation/hold gameplay behaviour is not wired yet.
- HUD visibility: hidden in the pause/journal/options/save screens, dialogue
  and cutscenes, fly/noclip debug cameras.  `--debug` still draws the old
  text overlay on top of the HUD; `--no-hud` hides everything.  QA-only
  `DAO_HUD_FORCE=1` bypasses the dialogue/fly visibility flags in the walk
  branch (used for headless HUD screenshots).
- `sync_main_hud` uses a stable `std::vector<std::string> material_names` in
  `PlayerBody` for `DrawItem::debug_name` (previous `c_str()` pointers from
  local strings were dangling); the portrait filter is the first consumer of
  those names.

## Verified

- `cmake --build native/build -j 8` clean; `ctest --test-dir native/build`
  51/51 passed (including the extended `hud` test: arc frame mapping,
  layout/anchors and hit tests at 1080p/720p, synthetic minimap texture
  colours/bounds/north orientation); `.venv/bin/pytest -q` 513 passed,
  17 skipped.
- Real-install headless render (`arl100ar_redcliffe_village`, 1920x1080,
  `--player gen00fl_alistair --walk --frames 3`, SDL dummy, `DAO_HUD_FORCE`):
  portrait ring + red-left health arc + gold-right stamina arc + 3/4 face
  snapshot, nine-icon centred menu bar, circular parchment minimap with
  walls, FOV wedge, zoom button and "Redcliffe" label.  Side-by-side against
  the downscaled retail `hud_original.jpeg`: bar width/icon order, portrait
  diameter/position, minimap circle size/position and zoom button match;
  remaining differences are paint-level (simpler filigree/map detail because
  the map is generated from the nav grid and the zoom button lacks the
  hover asset's extra glow).
- Hover/click checks with `DAO_MOUSE` + `DAO_SIM_INPUT`: journal icon hover
  glows with "Journal" tooltip; click logs `menu: opened journal` and
  `hud: Journal opened`; inventory click logs `hud: menu button 3 (Inventory)
  not wired yet` and shows the centred notice; select-all click logs
  `hud: select all on`; minimap zoom click logs `hud: minimap zoom 4`;
  portrait click reaches `control: member 1 ...` (the chosen test area did
  not contain that follower, so switch was rejected by the existing guard,
  which is the expected behaviour).
- Portrait renderer diagnostic: first version assumed Y-up and produced a
  back-of-hair crop; measured head-part bounds on `gen00fl_alistair`
  `(-0.091,-0.099,1.526)-(0.090,0.154,1.864)` confirmed Z-up and eye centroid
  y (0.088) > face centre y; after switching up to +Z and orbiting to the
  viewer's right the snapshot is a recognizable 3/4 human face.

## Limits / next steps

- Mana/stamina values are not simulated yet (all arcs full except health);
  wire saved character/creature stats into `HudPartyMember::resource/max`
  when the runtime tracks resource pools.
- Non-humanoid party members (e.g. Dog) fall back to the placeholder portrait
  unless their body exposes head materials; add quad head detection or a
  baked creature portrait path.
- Inventory, Character Record, Abilities/Spells, Skills, Tactics, Party and
  the area-map screen still need their own renderers; the HUD buttons and hit
  areas are ready for them.
- Quickbar/nameplate/XP bar (quickbar.gfx) and minimap POI/note icons are not
  drawn yet.
- Portrait snapshots are rendered once at first sight (no refresh on
  equipment/class change); add invalidation when gear/face state changes.
