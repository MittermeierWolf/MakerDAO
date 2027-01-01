# Phase 155 — Persist chargen appearance overrides in saves (port envelope)

## What changed

- Save models (Python `src/dao_port/savegame.py` and C++
  `native/include/dao/content/savegame.hpp` / `savegame.cpp`) now parse
  `SavegamePlayerMorph = 16950` (the player-character uint8 list blob):
  - retail saves keep the 53,270-byte embedded GFF4 `MORP V0.1` bytes verbatim;
  - canonical output adds `PLAYERMORPH\t<length>:<fnv1a64>` only when non-empty,
    matching in both oracle and native (Aedan save now 1240/1240 matched lines
    plus byte-identical patch; fresh default saves are unchanged/goldens same).
- Fresh-save writers emit field 16950 only when `morph_blob` is non-empty, using
  a conditional field declaration in both Python and C++ so existing default
  save goldens stay byte-identical. The C++ generic scalar-list encoder was also
  fixed to write 1/2-byte list elements at their real width (was writing 4-byte
  slots over packed uint8/uint16 blocks).
- Port chargen saves store a compact ASCII envelope in 16950:
  `DMORPH1|<preset .mop>|<--hero-morph spec>` (6 hair tokens or 18 with skin).
  `dao-game` builds it on chargen Play and passes `--hero-morph-blob <envelope>`
  to the viewer; `SaveSnapshotInput::hero_morph_blob` carries it into the
  from-scratch save's `player.morph_blob`.
- `ViewerOptions` adds `--hero-morph-blob`; `parse_hero_morph_spec` was exposed
  from `options.hpp/.cpp` so both CLI parsing and save-envelope loading share the
  same validated parser.
- On `--load-save`, `dao-area-view` checks `loaded_save->player.morph_blob`:
  - `DMORPH1|` envelope: extracts preset + spec, sets `player_morph` and
    `hero_morph` before body/cutscene binding, and logs
    `save morph: preset <name>, overrides <spec>`;
  - non-empty retail GFF4 `MORP` blob: logs `save morph: embedded MORP blob N
    bytes (retail appearance not decoded yet)` and keeps existing fallback
    behaviour.
- Saving in an interactive session keeps the blob: fresh saves write it, and
  `loaded_save` copies preserve the raw 16950 bytes on later patches.

## Verification

- Clean build; `ctest --test-dir native/build` 56/56 passed; `.venv/bin/pytest -q`
  529 passed / 20 skipped; `compare_savegame` Aedan save 1240/1240 matched +
  byte-identical patch.
- New `test_player_morph_blob_round_trip` in both Python and C++: builds a save
  with `b"DMORPH1|HM_CPS_P01.mop|-|none|-|-|-2|-2|"`, round-trips 40 bytes,
  canonical line `PLAYERMORPH\t40:59cd7ae4053a56c7`, and patch identity holds.
- End-to-end reload check: a save generated with
  `morph_blob = b"DMORPH1|HF_CPS_P01.mop|hf_har_hd2a_0|-|t3_har_blk|t1_stb_blk|-2|-2|uh_hed_fema_0d|t1_skn_002|t1_mub_ro2|0.8|t1_mue_bl1|0.9|t1_mul_pi2|1.0|-|-|-|-"`
  loaded with `dao-area-view --load-save ... --player player_placeholder_human_f
  --player-morph HF_CPS_P01.mop` logs `save morph: preset HF_CPS_P01.mop,
  overrides ...` and then `player morph overrides: hair=hf_har_hd2a_0 ...
  skin=uh_hed_fema_0d tone=t1_skn_002 blush=t1_mub_ro2/0.80 eyeshadow=t1_mue_bl1/0.90
  lip=t1_mul_pi2/1.00 ...`, and the built body uses the overridden head
  (13,006 vertices vs 13,809 without overrides).

## Still open

- Retail GFF4 `MORP V0.1` embedded blobs are parsed/preserved but not decoded
  into `HeadMorph` yet, so loading an origin-only retail save still falls back
  to the launch/origin `.mop` preset (port-created saves with the `DMORPH1`
  envelope do restore all currently supported Hair/Skin overrides).
- Real cross-game compatibility of writing 16950 with a MOP-like/ASCII envelope
  in retail is not guaranteed; the port reader treats the field opaquely unless
  it starts with `DMORPH1|`.
