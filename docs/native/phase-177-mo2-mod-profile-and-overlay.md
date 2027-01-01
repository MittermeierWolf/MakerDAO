# Phase 177 — MO2-style mod profiles and content overlay

## Scope

First step of Mod Organizer 2-style modding: parse an MO2 profile and merge its
enabled mods and overwrite folder into an ordered, read-only virtual file
system over the base installation. Renderer, shadowmap and viewer files were
not touched; another agent is working in those areas.

## What was added

- `src/dao_port/mod_stack.py` and `native/include/dao/content/mod_stack.hpp`
  / `native/src/content/mod_stack.cpp`:
  - `parse_modlist` mirrors MO2's `modlist.txt`: first regular row is highest
    priority, `+` enabled, `-` disabled, `*` foreign, `_separator` rows and a
    legacy `overwrite` row ignored, duplicates keep the first row, comments and
    blank lines skipped.
  - `load_mo2_instance` reads a portable MO2 instance: `ModOrganizer.ini`
    `[General] selected_profile` and `[Settings] base_directory`,
    `mod_directory`, `profiles_directory`, `overwrite_directory` with
    `%BASE_DIR%` expansion and `mods`/`profiles`/`overwrite` defaults. An
    explicit profile wins; with none selected a single profile directory is
    accepted.
  - `load_modlist_profile` handles an explicit mods directory, modlist and
    overwrite directory.
  - `resolve_mod_directory` finds `<mods>/<name>` exactly, else a unique
    ASCII-case-insensitive directory match; entries with missing directories
    are skipped with a warning.
- `src/dao_port/content_overlay.py` and
  `native/include/dao/content/content_overlay.hpp` /
  `native/src/content/content_overlay.cpp`:
  - Layers in ascending priority: base installation 0, enabled mods 1..N in
    MO2 priority order, overwrite highest.
  - A higher layer replaces lower layers at the same ASCII-case-insensitive
    relative path (MO2 loose-file shadowing); within one layer the first path
    in byte order wins a case collision.
  - Helpers classify `.erf`/`.rim` containers and loose files under an
    `override` directory segment.

## Verification

- Python: `.venv/bin/pytest -q tests/test_mod_stack.py` — 8 passed.
- Native: `cmake --build native/build --target dao-mod-stack-tests` and
  `native/build/dao-mod-stack-tests` passed (CMake now lists the two new
  `dao_core` sources and the `mod-stack` test).
- Formatting/typing on the new files: `ruff check`, `ruff format --check`,
  `mypy` on the two new modules clean.

## Resource resolution through the overlay

- `ResourceCandidate` gained `mod_priority` (base 0, mods 1..N, overwrite
  highest) and `loose` (a physical override file instead of a container entry).
  The candidate order is now: readable before opaque V2.2, layer precedence,
  manifest `Priority`, newest patch, higher `mod_priority`, then container
  path. `_scope_key`/`same_scope` include `mod_priority`.
- Loose files whose directory path contains an `override` segment are
  indexed as layer `override` (precedence 400), both in the base installation
  and in overlay layers, and are read directly from the physical file. Read
  payloads and `path()` go through the winning overlay file; container paths
  stay the virtual relative path.
- Mod addin manifests discovered at `Addins/<dir>/manifest.xml` (or
  `Offers/<dir>/manifest.xml`) in the overlay supply `UID`, `Priority` and
  `ExtendedModuleUID`; mod-layer addin candidates leave `Enabled` unset so the
  modlist row is the enable state. Base-install addin manifests keep their
  shipped `Enabled` attribute.
- The Python index cache bumped to version 2 (rows carry the two new fields);
  overlay builds bypass the cache for now.
- `dao-resource-manager` and `compare_resource_manager.py` accept
  `--mo2-instance`/`--profile` and `--mods`/`--modlist`/`--overwrite`; the
  Python `ResourceManager` accepts `mod_profile=` and builds the overlay
  index. CLI output columns are unchanged.

## Verification (resource resolution step)

- Python: `.venv/bin/pytest -q tests/test_mod_stack.py tests/test_resource_manager.py
  tests/test_resource_variants.py tests/test_script_vm.py` — 67 passed, 3 skipped.
- Native: `cmake --build native/build --target dao-mod-stack-tests dao-resource-manager`
  and `native/build/dao-mod-stack-tests` passed.
- New parity check `mod_stack` (registered in `native/parity_manifest.json`,
  harness `native/tools/compare_mod_stack.py`) builds a synthetic base install
  + portable MO2 profile (enabled/disabled mods, priority shadowing, overwrite,
  loose override, mod addin) and compares Python and native line streams:
  `TOTAL mod_stack oracle=27 native=27 matched=27 mismatched=0 ...` (run via
  `parity.py --only mod_stack`).

## Still to do for full MO2-style modding

- Wire the profile into the playable viewer / `dao-game` launch options and
  the runtime config (deferred because `native/tools/dao-area-view.cpp` is
  being edited by the shadowmap agent).
- Base/user override directories from `DAO_DOCUMENTS` (`Documents/BioWare/Dragon
  Age/packages/core/override`, `AddIns`, `Offers`), and `AddIns.xml` user state.
- Mod conflict reporting (per-path winners and same-name collisions), dazip
  installation/unpacking, and profile/save separation.
- Performance: reuse a cached base index instead of re-inspecting base
  containers when only overlay layers changed.
