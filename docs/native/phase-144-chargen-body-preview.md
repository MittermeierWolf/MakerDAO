# Phase 144 — Full-body character preview on the chargen stage

## What changed

- `ChargenMenu::set_preview(rgba, width, height)` installs a straight-alpha full-body
  render; `reset()` and invalid buffers clear it and changes bump `revision()`.
  `render()` blits it into the dark left stage area at stage rect x=10, y=40,
  340x700 before drawing the header/screen chrome. It is shown on every chargen
  screen (Character Generation, Appearance and Voice, Attributes, Skills,
  Spells/Talents), matching the retail layout's left-side live character preview.
- `dao-game`'s selection-change renderer (`update_chargen_portrait`, cached by
  `race:gender:preset`) now also builds a `viewer::PaperdollPart` list from the
  selected `player_placeholder_<race>_<m|f>` `PlayerBody` (live meshes/items and
  animation palette when present) and calls `viewer::render_paperdoll(parts, 340,
  700, preview)` after the 128px head portrait. Both results are installed in one
  pass; no work happens per frame, on hover, or while the key is unchanged.
- `dao-chargen-shot` links the viewer library conditionally
  (`DAO_CHARGEN_SHOT_VIEWER=1`) and uses the same portrait + paper-doll path, so
  real-install captures show the full-body preview on all screens.
- `appearance-portrait` test now also installs a synthetic 4x4 green preview and
  checks the overlay pixel at (200,400) reflects it (and clears with it).

## Verification

- `cmake --build native/build` clean; `ctest --test-dir native/build` 55/55 passed;
  `.venv/bin/pytest -q` 526 passed / 20 skipped; `parity.py --only script_run`
  oracle=253 native=253 matched=253 mismatched=0 PASS.
- Real-install `dao-chargen-shot` still runs in ~2.1 s total (body/preview rendered
  only for selection keys used by the shots; 00->05 shots include the preview).
- Vision checks:
  - `02_appearance.png`: full-body armored male human standing on the left third,
    cleanly isolated, no overlap with the right-side group list, portrait or
    Name/Quick Play/Next controls.
  - `00_race_initial.png`: Character Generation screen shows the same left-side
    full-body preview; right-side gender/race/class/background/description panel is
    unoccluded.
  - The rendered body uses the placeholder template's outfit (silver pauldron,
    dark leather/chain cuirass, brown belt/bracers/greaves) and the selected head
    preset; the preview refreshes when race, gender or head preset changes.

## Still open

- The preview uses the generic `player_placeholder_*` outfit rather than class/origin
  starting equipment and shows a static studio bind pose (no live idle animation or
  background world render).
- Non-Preset appearance sliders, difficulty runtime state, and the fresh-save nested
  ability-list layout remain later work.
