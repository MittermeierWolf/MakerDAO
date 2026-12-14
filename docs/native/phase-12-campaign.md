# Native core — Phase 12: campaign configuration (`CIF`)

## Scope

This phase ports `module_config.py`: it reads the `CIF V0.1` of a campaign, assembles the
RIM tree, the script variables and the entry metadata, and resolves the
files of an area on disk case-insensitively. Everything is read-only; the installation is never
written.

## Model

- `native/include/dao/content/campaign.hpp` +
  `native/src/content/campaign.cpp`.
- `CampaignConfig` stores path, entry (`entry_area`, `entry_area_list`,
  `entry_script`, `entry_client_script`, position and orientation), localized names and
  descriptions, packages, variables, the tree (`RimNode`) and the
  decoded `GFF4File`.
- `RimNode` has `tag`, `area`, `environment`, `rim` and children. The walk is
  pre-order (`walk`), like `RimNode.walk` in Python. `area_map` maps area
  name to node and, in case of a repeated name, the **last** node wins, like the
  oracle dictionary. `variable_map` follows the same rule.
- `CampaignVariable` stores the raw `Value4`; `kind()` translates the numeric type into
  `int`, `float`, `string`, `void`, `resource` or `unknown_N`.

## CIF semantics

- Strings are `CEXOSTRING` with a trailing NUL counted by the format; the reader removes
  all trailing NULs (`rstrip("\x00")`).
- An absent field and a field with value `None` are treated the same: they take the default.
- `entry_position`/`entry_orientation` only apply when the value is a list of
  at least three numbers; the first three become `double`.
- String lists ignore entries that are not `CEXOSTRING` and strings that
  become empty after removing the NUL.
- Variables without `Name` are discarded. The type is truncated to integer; the value
  comes from the **first field** of the generic `ScriptVarValue` struct, and strings
  receive the same NUL treatment. Type `4` (`void`) forces an absent value.
- The reader rejects `file_type != "CIF "` and `type_version != "V0.1"`.
- Real fields: `3290–3294` (tree), `17000–17003` (variables), `17100–17105`
  (entry), `17106–17114` (names per language), `17115–17123` (descriptions) and
  `17124` (packages).

## Path resolution

- `resolve_path_ci` tests the exact component first; if it does not exist, it scans the
  current directory and accepts the first child whose name folds to the same value.
  The fold is ASCII (`A–Z` → `a–z`), sufficient for the installation paths;
  Python `casefold()` is Unicode and is documented as a theoretical difference.
- The returned path preserves the real case on disk, to open on Linux.
- `locate_area_files` uses `packages/core/env/<env>/<env>.rim` and
  `module_directory/data/<rim>.rim`. When case-insensitive resolution fails, the
  expected path is still returned, as in the oracle; the consumer decides whether
  the file needs to exist.
- `validate_areas` walks all areas and separates missing environments and layouts
  (sorted and without duplicates) from case mismatches (in the order of the
  tree). For environments, the mismatch requires that the file name **and** the
  directory name differ from the reference.

## Tool and comparator

```bash
native/build/dao-campaign "<cif>" > /tmp/campaign.json
native/build/dao-campaign "<cif>" --summary --pretty
native/build/dao-campaign "<cif>" --root "<root>" --validate
PYTHONPATH=src .venv/bin/python native/tools/compare_campaign.py \
    "<root>" --no-validate
```

`dao-campaign` accepts a `CIF` and the modes `--summary`, `--pretty`,
`--root <root>` and `--validate`; the precedence is `--validate` > `--summary` >
full dictionary. The output is compact JSON by default.

The comparator runs the native binary in the three modes and compares the already
interpreted JSON with `dao_port.module_config`, so formatting differences do not
count. `NaN` is compared as equal to `NaN`, because the CIFs of nine Addins have
`NaN` entry positions and `nan != nan` in Python. `Infinity` and `NaN` are
written as in `json.dumps`.

## Validation

```text
CIFs           28
checks         84   (campaign + summary + validation per CIF)
failures        0
time          ~0.5 s
```

For `singleplayer.cif`: 431 RIM nodes, 238 areas, 152 environments, 191 layouts,
130 variables, entry `default_start_area` / `sp_module`. Validation against the
installation finds only `al_char_stage` as a missing layout and one case
mismatch (`Den201d` → `den201d`). The full dictionary, the summary and the
validation are identical to the oracle in all 28 CIFs.

## Native tests

`native/tests/campaign_tests.cpp` covers:

- summary counts (nodes, areas, environments, layouts, variables, packages);
- pre-order walk and `area_map` with a repeated name (last wins);
- `variable_map` with a repeated name and type translation;
- compact JSON of the summary, the dictionary and the validation, including `null`,
  lists and `-3.25`;
- `resolve_path_ci` with different case and a nonexistent component;
- `locate_area_files` for an existing path and an unknown area;
- `validate_areas` with a missing environment, a directory with different case and
  a missing layout.

Native suite: 12 executables (container, GFF3, GFF4, GFF4 values, physics, room
layout, content/index, area layout/navigation, collision, area
scene/resource manager, area objects and campaign), plus the 160 Python
tests.

## Next

1. Port the runtime shell (`runtime.py`) on top of `ResourceManager`, `AreaScene`,
   native area objects and `CampaignConfig`.
2. Resolve area object templates (`.utc`/`.utp`/`.utt`/`.utm`) and the talk
   table of the locstrings.
3. Confirm in the PC files the mesh/model labels and the `CURV` curves of the
   Xbox 360 recompile before porting those readers.
