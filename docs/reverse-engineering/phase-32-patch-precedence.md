# Phase 32 — Patch precedence and ordering questions

## What was measured

Before touching the resolution policy, three open questions were
answered with data from the installation, not by inference.

### 1. `packages/core/data` × `modules/<m>/data`

**They never collide.** Scanning the 225.128 names in the index, **no** name has a
simultaneous candidate in the `packages` and `modules` layers (0 samples in 250
attempts; zero in the whole index). The statement copied from the recomp converter
— "packages/core/data is scanned before modules/<m>/data, so it wins the
tie" — is true but **irrelevant**: there is never a tie between these two
layers, because the content is disjoint by construction (core in packages, area in
modules).

Consequence: the order `packages` (100) × `modules` (200) was not touched. Moving
those numbers would have changed winners by speculation.

### 2. Talk tables

`modules/single player/singleplayer.cif` + `en-us` selects **40 tables**,
**237.587 strings**, and the merge reports **0 conflicts** (base and `_f`). That is, the
merge order does not change any text in this installation; no table
overwrites another's strref with different text. The order remains deterministic
and documented, but it is not a current risk.

### 3. Patches: here there was a real defect

`candidate_order` broke ties by alphabetical path. Among
`packages/core/patch/patch000..003.erf` (same layer, same precedence) this
chose the **oldest patch** — `patch001.erf` beat `patch002.erf`.
Measurement:

- **792** names appear in more than one patch `.erf`;
- sample of 201 names with an older and a newer patch: **169 have different
  content** between the two copies (`fxm_dra_lit_c.mmh`, `arl000pt_ambient.ncs`,
  …). Patches are cumulative: the newer one carries the fix.

Fix: `candidate_order` now sorts by **descending** patch number
(`patch_number()` in `resource_index.py`), before the alphabetical tie-break and after
layer/`Priority`.

Verification:

- `abi_base.gda` → `packages/core/patch/patch002.erf` (before: `patch001.erf`);
- `arl000pt_ambient.ncs` → `modules/single player/patch/patch003.erf`;
- `2da_base.gda` → `patch003.erf`, which is the only patch that contains it;
- of the 792 multi-patch names, **12** still resolve to a patch that is not the newest:
  all 12 are because an `Addins` layer (precedence 300) beats the
  `packages_patch` (150) — layer behavior, not patch behavior.

## Tests

`tests/test_resource_index.py`:

- `test_newest_patch_wins_between_patch_erfs` — patch003 beats 001/002;
- `test_patch_order_is_numeric_not_lexicographic` — `patch10` beats `patch9`;
- `test_patches_still_outrank_base_containers` — patch remains above the base.

`pytest`: 303. `compare_actors --limit 20`: 0 mismatches.

The same criterion was ported to the runtime (`candidate_order_less` in
`native/src/content/resource_index.cpp`, `patch_number()`): 25 multi-patch
names resolved by both sides produce **239 identical lines**
(empty `diff` between `dao-resource-manager` and `compare_resource_manager.py`).

## What remains unknown

- Whether `Addins` should really beat `packages_patch` (today it wins by fixed
  precedence; the only runtime hint is that DLC content coexists with the base
  game, not that it overwrites it).
- Where the 30.767 "N containers tie" warnings come from: they are ties within the same
  layer+precedence, today resolved by patch and then alphabetically; there is no
  runtime evidence for the alphabetical tie-break.
