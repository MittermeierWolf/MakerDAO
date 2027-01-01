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

## Next steps

- Resolve loose override files (layer `override`, precedence 400) through the
  resource index and read them directly from the overlay path.
- Give candidates a mod priority and source path so resolution and payload
  reads use the merged virtual file system.
- Expose `--mo2-instance`/`--profile` and explicit mod-stack flags on
  `dao-resource-manager` and `compare_resource_manager.py`; add a paired
  parity harness with a synthetic MO2 fixture.
- Later: addin manifest metadata from mod layers, runtime launch wiring,
  conflict reporting, dazip unpacking, profile/save separation.
