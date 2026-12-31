# Phase 136 — Character Generation UI (first pass)

## Scope

First UI pass for the native character-creation flow, reachable from **New Game** in
`dao-game` when the baked chargen art is present (falls back to the old origin picker
otherwise). Character appearance/voice customisation is explicitly deferred; the
Appearance screen is a faithful UI shell with the ten slider-group labels and a
placeholder selector / portrait.

Screens implemented:

1. **Character Generation** (`RaceGender` scene) — Gender (Male/Female), Race
   (Human/Elf/Dwarf, reversed table order like `RaceGenderScene`), Class
   (Warrior/Mage/Rogue, filtered by race/class compatibility), Background (filtered by
   race and class). Icons are 56x56 atlas crops; the header bars, description panel and
   nav bar come from bakes of `chargen.gfx` frames 29/53. Description shows the last
   clicked option (Gender text is the retail English blurb; race/class/background use
   their shipped TLK descriptions). Next is disabled until Gender, Race, Class and a
   valid Background are chosen; selecting a class auto-picks the first valid background
   (Human Warrior -> Human Noble, Human/Elf Mage -> Magi). Dwarves cannot be mages because
   no background row validates Dwarf+Mage.
2. **Appearance and Voice** — list entries Preset, Skin, Hair, Eyes, Nose, Mouth,
   Jaw / Cheeks, Neck / Ears, Portrait, Voice; a selector placeholder beside Preset; the
   portrait ring placeholder; Name label + editable first name (surname from
   `background_defaults.gda`); Quick Play, Previous, Next. Customisation sliders, voice
   list and portrait rendering are later phases.
3. **Attributes** — six rows from `properties.gda` rows 1..6 with base = 10 + race
   adjustments + class adjustments, 5 spendable points (from `sys_chargen.ncs`
   `CharGenCreature.Attributes.34 = 5`), decrement/increment arrows, modifier
   `max(0, total - 10)` like `AttributeAdjuster.GetModifier`, description from
   `properties.gda` NameStrRef/DescStrRef + TLK. Next requires all 5 points spent.
4. **Skills** — 1 skill point (attribute 35 = 1), ability chains from `abi_base.gda`
   (ability_type 3) walked in GDA row order (hidden roots 4001/4002/class roots not shown),
   grouped by `guitypes.gda`, rendered in chains of up to four ranks (I..IV) inside the
   254x497-then-0.944-scaled viewport; Clear refunds purchased skills; Next requires the
   point spent. Clicking an available icon learns it; clicking a newly learned icon
   refunds it when nothing depends on it.
5. **Spells / Talents** — header switches to **Spells** for mana classes (`cla_data.gda`
   `bUsesMana`) else **Talents**; 2 points (attribute 36 = 2); group headings from
   `guitypes.gda` StringId TLK names (Warrior, Dual Weapon, Archery, ...), class GUI types
   with a required ability sorted before the others as in `AlmightyContainer`. Play opens
   the difficulty prompt (requires all 2 points spent); title button label is **Play**.
6. **Difficulty dialog** — dark scrim, centred panel, prompt (TLK 398115), dropdown with
   `difficulty.gda` rows (`Casual/Easy`, Normal, Hardcore/Hard, Nightmare), OK/Cancel.
   OK commits the chosen difficulty and starts; Quick Play skips to the same dialog and
   auto-spends remaining attribute/skill/talent points on confirm.

## Data and art

- New `dao::content::ChargenData` loader (`native/src/content/chargen.cpp`):
  `gender.gda`, `race_base.gda`, `raceicons.gda`, `cla_data.gda`, `backgrounds.gda`,
  `background_names.gda`, `background_desc.gda`, `background_icons.gda`,
  `properties.gda`, `difficulty.gda`, `guitypes.gda`, `abi_base.gda`,
  `background_defaults.gda` (extended `BackgroundRow` with default male/female given-name
  and surname strrefs; field values 10010..10012). Generic GDA access uses the engine's
  column-name CRC32 (UTF-16LE lower-case) so columns are looked up by name.
- New `dao::ui::ChargenMenu` (`native/src/ui/chargen_menu.cpp`): state, hit testing,
  keyboard/mouse dispatch, scrollable ability layout, free-text name edit, difficulty
  dialog and CPU overlay rendering (FreeType via `FontFace`, icons/backgrounds from
  `native/build/menu`). Overlay is cached per revision in the host; pointer hover only
  bumps the revision when the hovered widget changes.
- New `native/tools/bake_chargen_menu.py`: bakes `chargen_base_{race,appearance,attributes,skills,spells}`
  (1024x768 straight RGBA) and 439 `chargen_icon_*` crops from the atlas pages
  (`atl_shared_dxt1` etc.), copies `nogard.ttf`/`nogard_text.ttf`.
  Requires the oracle change in `src/dao_port/gfx.py` adding optional
  `hidden_chars={character ids}` support to `_draw_display` (used to drop authoring
  placeholders such as the description-bar strips shape 546).
- New diagnostic tool `native/tools/dao-chargen-shot.cpp` renders every screen and
  interaction state to BMP for visual checks and prints loaded table counts.
- Integration in `native/tools/dao-game.cpp`: `Screen::Chargen`, data/art load at start-up,
  New Game opens chargen, mouse motion/click, keyboard, SDL text input, wheel scroll,
  Vulkan overlay quads (cached overlay texture keyed by `ChargenMenu::revision()`), CPU
  SDL path, `--shot` capture. Launch maps the selection back to the six
  `background_defaults.gda` origin rows (elf mage reuses the mage seed's tower), chooses
  `player_placeholder_<race>_{m,f}` by gender and starts the existing viewer pipeline.
  The `origins` origin picker remains as fallback when chargen art/data are unavailable.
- Hermetic test `native/tests/chargen_menu_tests.cpp` (`chargen-menu`): selection and
  background compatibility, default names/gender, name editing, attribute spend/refund,
  skill/talent purchase/refund/Clear, difficulty dialog, elf/human mage spell tree.

## Verification run

- `cmake --build native/build` clean; `ctest --test-dir native/build --output-on-failure`
  55/55 passed (includes `chargen-menu`); `.venv/bin/pytest -q` 524 passed / 20 skipped.
- `native/build/dao-chargen-shot "$DAO_ROOT" native/build/scratch/chargen_shots native/build/menu`
  loaded 2 genders, 3 races, 3 classes (Warrior/Mage/Rogue), 5 backgrounds, 547 abilities;
  walked all screens, purchased one skill and two talents, opened the difficulty picker and
  accepted `Normal` (`selection: race=3 class=1 bg=5 gender=1 diff=1 learned=3`).
- Headless `SDL_VIDEODRIVER=dummy native/build/dao-game "$DAO_ROOT" --menu native/build/menu/title --focus NewGameButton --activate --shot ...` logged
  `Character Generation` and wrote the chargen frame (3840x2160 screenshot path used
  stage_scale=2).

## Known gaps / next steps

- No 3D character preview (left half is the dark letterboxed stage backdrop). The real
  game shows the live world + paperdoll there; next phase should wire a portrait / preview
  renderer.
- Appearance and Voice customisation (morph sliders, presets, portrait, voice sound-set
  list) and the paperdoll portrait are placeholders only; the group labels are the retail
  names from the reference screenshot, not engine token values.
- `bRequiresCombatTraining` is not yet stored/checked (the field lives in engine-created
  ability template tokens rather than `abi_base.gda`); requirements panel lists attribute
  prerequisites only and does not colour failed lines red.
- Female head morph preset selection: launch currently uses the origin seed's male
  `chargenmorphcfg.xml` preset.
- Quick Play auto-spend is a simple legal default (primary attribute + first available
  skill/talent), not the retail recommended build.
- Character name is not threaded into the save folder/template yet (folder comes from the
  existing `allocate_character_folder()`).
- No parity harness yet for the new GDA loader; `dao-chargen-shot` is the current real-install
  check. Consider `native/tools/compare_chargen.py` next.

## Files

- `native/include/dao/content/chargen.hpp`, `native/src/content/chargen.cpp`
- `native/include/dao/ui/chargen_menu.hpp`, `native/src/ui/chargen_menu.cpp`
- `native/tools/bake_chargen_menu.py`, `native/tools/dao-chargen-shot.cpp`
- `native/tests/chargen_menu_tests.cpp`
- `native/tools/dao-game.cpp`, `native/CMakeLists.txt`
- `native/src/content/origins.cpp` / `origins.hpp` (default-name/surname strrefs)
- `src/dao_port/gfx.py` (optional `hidden_chars` for baking)
