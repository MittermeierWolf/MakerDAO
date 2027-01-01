# Phase 166 — Sheathed weapons in the chargen 3D preview

## What changed

- `viewer/equipment.hpp/.cpp`: added `ChargenPreviewWeapon` and
  `build_chargen_preview_weapons(manager, tables, materials, outfit_template)`.
  - Parses the selected `default_*.utc` outfit template, loads `ItemDefs`,
    calls `resolve_combat_loadout`, and builds each primary-set weapon with
    `build_equipped_weapon_body`.
  - Keeps the `weaponparts.gda` sheathed socket name (falling back to the drawn
    socket / `Prop01`/`Prop02` if empty).
  - `materials` must outlive the returned bodies (DrawItems reference cached
    textures).
- `dao-chargen-shot` and `dao-game` chargen preview now append the built weapon
  bodies as `PaperdollPart`s with `model = body.node_world(socket)`, the same
  attachment pattern the inventory paper-doll already uses. The preview camera
  frames the combined posed bounds, so the sheathed sword hilt above the
  shoulder stays in frame.
- `dao-game` keeps a persistent `MaterialCache` for the chargen weapons and
  clears/recreates the weapon bodies whenever the body is rebuilt (class,
  background, race or gender change); portrait-slider changes reuse them.
- Fixed `cut_weapon_table` to accept the shipped dagger item family `dag`
  (`gen_im_wep_mel_dag_*`), not only `dgr`. Previously rogue starting daggers
  produced no weapon body (also affects any gameplay/cutscene spawn using those
  item tags).

## Verification on the real install

`DAO_CHARGEN_OUTFIT_PROBE=1 DAO_CHARGEN_OUTFIT_DEBUG=1 dao-chargen-shot`:

```
preview outfit: race=3 class=1 bg=5 template=default_hm_noble.utc
preview weapons: 2 socket0=Prop10
...
preview outfit: race=3 class=3 bg=5 template=default_hm_noble_r.utc
preview weapons: 2 socket0=Prop10
...
preview outfit: race=3 class=2 bg=4 template=default_mage.utc
preview weapons: 0
```

- Human noble warrior (sword + shield): sword hilt now rises above the right
  shoulder (viewer's left), with the shield strapped behind the back/arm; both
  attached via skeleton sockets with no floating or giant geometry. This matches
  the retail noble chargen reference (hilt above the shoulder).
- Human noble rogue: two dagger blades/hilts built from
  `gen_im_wep_mel_dag_dag` (after the `dag` table fix); at least one hilt is
  clearly visible above/behind the shoulder, the second is occluded by the body
  at the rest pose; no misplaced/floating geometry.
- Human mage: no weapons (`default_mage.utc` has only robe/boots), complete
  robe body unchanged.
- `dao-chargen-shot` and `dao-game` both compile the same socket attachment
  path; body completeness and character framing remain intact with weapons
  included.

## Tests

Clean build; `ctest --test-dir native/build` 56/56; `.venv/bin/pytest -q` 529
passed / 20 skipped.

## Still open

- The chargen preview stage background is still the flat dark panel rather
  than retail's stone chamber; separate fidelity item.
- For dual-wield/same-socket pairs the two daggers can overlap depending on the
  rest pose; retail's exact per-class preview pose could be refined later.
