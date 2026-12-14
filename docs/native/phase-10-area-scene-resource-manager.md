# Native core — Phase 10: area scene and resource manager

## Scope

This phase closes the runtime-facing layer on top of the readers already ported:

- `resource_manager.py`: normalizes the index, applies the selection policy and reads the
  bytes of the winning candidate.
- `area_scene.py`: joins `ARL`, navigation, `RML` and collision of an area into a
  single description.

Everything is read into memory; nothing is written to the installation.

## Resource manager

- `native/include/dao/content/resource_manager.hpp` +
  `native/src/content/resource_manager.cpp`.
- The constructor resolves the root (`~` and canonical path), normalizes the language and the
  active Addins to lowercase and indexes the names case-insensitively, preserving the
  candidates and reordering each list with `candidate_order_less`.
- `resolve` applies, in this order:
  1. Addin scope (`Addins/<name>/...`; content outside `Addins` always
     enters);
  2. `Enabled` (unless `include_disabled`);
  3. language (neutral candidates always enter);
  4. layer precedence, `Priority` and container path.
- `ambiguous` indicates more than one container among the kept candidates;
  `tied` indicates that the winner ties in layer and `Priority` with another
  candidate. The policy remains heuristic: 30,767 names tie in the real installation.
- `read`/`read_resolution` return the **stored** bytes of the winner
  (without inflating), like `read_entry` in the oracle.
- `list_extension` returns sorted names without duplicates, filtering only
  by Addin scope, without applying language or `Enabled`.
- `addin_of` accepts `/` and `\` in the container path.

## Area scene

- `native/include/dao/world/area_scene.hpp` +
  `native/src/world/area_scene.cpp`.
- `resolve_environment` reproduces the oracle:
  - name without separator, without extension and that is not a directory →
    `<root>/packages/core/env/<name>` and `<name>.arl` in the parent directory (requires
    `root`);
  - directory → `<dir>/../<dir>.arl`;
  - `.arl` → sibling directory without extension and the `.arl` itself;
  - `.opf` → sibling directory without extension and the corresponding `.arl`;
  - anything else → `AreaSceneError`.
- `load_area_scene` validates the `.arl` and `<env>.rim`, reads the layout, attempts
  navigation (absence becomes a warning, not an error), reads the rooms of the main `.rim` and
  assembles the collision when requested. The resource index can be shared
  between areas.
- `AreaScene` exposes `room_count`, `model_instances` and `navigation_cells`.

## Tools

```bash
# Scene of one or more areas
native/build/dao-area-scene "<root>" --target arena --target lak100d --target brc000d
PYTHONPATH=src .venv/bin/python native/tools/compare_area_scene.py \
    "<root>" --target arena --target lak100d --target brc000d
diff /tmp/scene_native.tsv /tmp/scene_python.tsv

# Resource resolution
native/build/dao-resource-manager "<root>" --resolve 01_fire.dds --read \
    --list-ext utc
PYTHONPATH=src .venv/bin/python native/tools/compare_resource_manager.py \
    "<root>" --resolve 01_fire.dds --read --list-ext utc
diff /tmp/res_native.tsv /tmp/res_python.tsv
```

`dao-area-scene` prints one line per target with relative directory and `.arl`,
environment, name/layout/starting point/skydome, cutoff, rooms, instances,
metadata and navigation counts, collision summary, missing models, optional
room list (`--rooms`) and an FNV-1a digest of the fields themselves. The digest
makes it easier to locate the first difference; the fields can also be read
directly.

`dao-resource-manager` prints records `R` (resolution), `C` (candidate), `B`
(bytes read), `E` (read error), `L`/`N` (extension and names). The Python comparator
uses `ResourceManager(use_cache=False)` to build the index and apply
the same policy.

## Validation

- Scene: `arena`, `lak100d` and `brc000d`, with `--rooms`, produce exactly the
  same three lines in native and in Python, including the digest and the room
  list.
- Resources:
  - `01_fire.dds` (tie in `packages`, 2 containers), `creature_core.nss`
    (3 containers), `aoa100cr_armored_ogre_boss.utc` (Addin),
    `brc000d_mmi.gff`, `abomination_a.utc` and a nonexistent name;
  - `--read` on all of them, comparing the size of the stored bytes;
  - `--list-ext utc` with 3,456 names in the same order;
  - `--language en-us --include-disabled`;
  - scope with `--addin dao_prc_ep_1` and with a nonexistent Addin.
  All runs are **identical** to the Python oracle.
- Collision: the full scan of the 216 areas with the final binary is also
  identical to Python, confirming that the new layer did not change the previous ones.

## Native tests

`native/tests/area_scene_tests.cpp` covers:

- environment resolution by name, `.arl`, `.opf` and invalid inputs;
- `addin_of` with `/` and `\`;
- layer precedence and ordering of the winner;
- active and absent Addin scope;
- language and `Enabled` with `include_disabled`;
- tie, ambiguity, missing name and read error;
- `list_extension` case-insensitive, with optional dot and scope;
- scene summary helpers (`room_count`, `model_instances`,
  `navigation_cells`).

Native suite: 10 executables (container, GFF3, GFF4, GFF4 values, physics, room
layout, content/index, area layout/navigation, collision and area
scene/resource manager), plus the 160 Python tests.

## Next

1. Consolidate the runtime loader on top of `AreaScene` and `ResourceManager`.
2. Resolve area object templates (`.utc`/`.utp`/`.utt`/`.utm`) and the talk
   table of the locstrings.
3. Confirm in the PC files the mesh/model labels and the `CURV` curves of the
   Xbox 360 recompile before porting those readers.
