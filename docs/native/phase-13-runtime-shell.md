# Native core — Phase 13: runtime shell

> Template layer update: `--templates` is an additional runtime option.
> It exposes `TemplateResRef` bindings without changing the default output.
>
> Locstring update: `--resolve-locstrings` (with `--templates` and
> `--language`) adds `loc_name_resolution`/`description_resolution` to
> each template, and `--offer <name>` explicitly includes the tables of an
> Offer. Without these options the output stays the same; see
> `docs/native/phase-16-talk-table-set.md`.
>
> Reference update: `--template-references` (with `--templates`)
> adds `references` for `Conversation`/`DialogResRef` (`.dlg`) and
> `EventScript` (`.ncs`), as existence only; see
> `docs/native/phase-17-template-references.md`.

## Scope

This phase ports `runtime.py`: a thin layer that owns the installation root,
the resource manager, the campaign and the area loader, measures the time of
each step and records failures. It does not yet create a window, renderer or game loop;
those come after the readers are fast and stable.

Everything is read-only. The index is built once per instance and shared with
the area collision. The oracle's `use_cache`/`cache_dir` are still accepted in the
configuration, but the native core does not yet implement the on-disk cache; the
index is always built in memory (~0.6 s).

## Model

- `native/include/dao/runtime/runtime.hpp` +
  `native/src/runtime/runtime.cpp`.
- `RuntimeConfig` stores root, language, active Addins, `include_disabled`,
  `max_triangles`, `use_cache`, `cache_dir` and a `verbose` that only controls the
  log (it does not enter the JSON).
- `Runtime`:
  - normalizes the root like Python: expands `~`, requires a directory and canonicalizes
    (resolves symlinks);
  - `resources()` builds `ResourceManager` on first use and measures the time;
  - `campaign_path()` points to
    `modules/single player/singleplayer.cif`;
  - `load_campaign` accepts an explicit CIF, resolves the relative path against the
    root and measures the time;
  - `area_path` and `area_environment` use `CampaignConfig` +
    `locate_area_files`;
  - `load_area_objects` reads `<area>.are` from the layout RIM;
  - `load_area_by_name` maps a campaign area to the environment directory and
    delegates to `load_area`;
  - `load_area` passes the root, the triangle limit and the shared index
    to `load_area_scene`.
- The shared index comes from `ResourceManager::index()`, a new accessor that
  exposes the normalized map already used in the resolutions.

## JSON and logs

- `describe_json` reproduces `Runtime.describe()`: root, language, Addins,
  `include_disabled`, `max_triangles`, `use_cache`, `index_names` (null before
  building the index), campaign (`path`, `areas`, `entry_area`) and `timings`
  rounded to three places.
- `area_scene_json` reproduces `area_scene.to_dict`, including navigation, collision
  (counts, `missing`, bounds) and optional `room_list`.
- `area_objects_json` reproduces `area_objects.to_dict` without the object list:
  metadata, the six counts, total objects and variables with the raw GFF3
  value (integer, real, string, locstring, void, struct or list).
- `area_entry_json` adds `objects` to the area object when the CLI uses
  `--objects`. With `--templates`, it also adds `object_templates`: one
  binding per object and a deduplicated catalog of the found templates.
  Each binding reports state, resource, container and `ambiguous`/`tied` flags;
  the catalog entry preserves `LocName.string_ref`; with
  `--resolve-locstrings`, it adds the base text and the `_f` variant separately,
  with sources and conflicts. With `--template-references`, it adds the existence
  of the conversation and script targets.
- A shared `dao::json::Writer` (`native/include/dao/json/writer.hpp`)
  replaced the local writer from phase 12. It emits compact or indented JSON,
  uses the shortest representation that round-trips to the same `double` and writes `NaN` and
  `Infinity` like `json.dumps`.
- The logs go to `stderr` (`INFO` always, `DEBUG` with `-v`) and the JSON to
  `stdout`, so the output is comparable even with logging enabled.

## Tool and comparator

```bash
native/build/dao-runtime "<root>" --area brc000d --rooms
native/build/dao-runtime "<root>" --campaign --area arl100ar_redcliffe_village \
    --rooms --objects
native/build/dao-runtime "<root>" --campaign --area arl100ar_redcliffe_village \
    --no-collision --templates
PYTHONPATH=src .venv/bin/python native/tools/compare_runtime.py "<root>"
```

The CLI accepts `--area` (repeatable), `--campaign`, `--cif`, `--language`,
`--addin` (repeatable), `--no-navigation`, `--no-collision`, `--no-cache`,
`--cache-dir`, `--rooms`, `--objects`, `--templates`, `--template-references`,
`--resolve-locstrings`, `--offer` (repeatable), `--pretty` and `-v`.
`--templates` requires a campaign/`.cif` and also includes the `objects` summary;
`--template-references` requires `--templates`; `--resolve-locstrings` requires
`--templates` and `--language`. The areas are loaded before the `runtime` block is serialized,
because the oracle calls `describe()` at the end; thus `index_names` reflects the
index built for the collision.

The comparator runs eight scenarios (description without loading an area, navigation +
rooms, campaign + objects, campaign + templates, campaign + references,
campaign + locstrings with an explicit Offer, collision and language + Addin),
runs the native binary and compares the interpreted JSON. `timings` is removed from both
sides and `NaN` compares equal to `NaN`.

## Validation

```text
scenarios  8
checks     8
failures   0
time      ~11 s (almost all in the Python oracle with collision)
```

Identical scenarios:

- `describe-only`: `arena`, without navigation and without collision, index not built;
- `navigation-rooms`: `lak100d` with `--rooms`;
- `campaign-objects`: `arl100ar_redcliffe_village` via campaign, with
  `--rooms --objects`;
- `campaign-templates`: the same area with `--objects --templates`; bindings and
  catalog match. Of the 346 instances, 222 direct references are
  resolved, 22 triggers have no `TemplateResRef` and 102 objects are of types
  not covered by UTC/UTP/UTT (waypoint, sound, stage). The 222 bindings use
  102 unique templates; 76 catalog entries have a tie/ambiguity in the heuristic
  policy, explicitly preserved in the JSON;
- `campaign-references`: the same area with `--templates --template-references`;
  the `.dlg`/`.ncs` targets and their states match;
- `campaign-locstrings`: the same area with `--templates --resolve-locstrings
  --language en-us --offer dao_prc_ocp_1`; 97 `LocName` and 48 `Description`
  resolve, with sources and `_f` variant kept separate;
- `collision`: `brc000d` with `--rooms`, index of 225,128 names, 114,649
  triangles and 129 rooms;
- `language-addin`: `brc000d` with `--language en-us --addin dao_prc_ep_1`.

## Native tests

`native/tests/runtime_tests.cpp` covers:

- nonexistent root, CIF path and `describe_json` before any load;
- error when resolving an area or loading a campaign without a ready campaign;
- scene JSON with navigation, optional `room_list`, `cutoff` and absence of
  collision;
- object JSON with metadata, counts and integer/string variables;
- `area_entry_json` attaching `objects` and bindings/templates when requested;
- `Runtime.load_area_object_templates` builds the shared index and
  keeps an explicit status for a missing resource, protected V2.2 and a type not yet
  mapped.

Native suite: 16 executables (container, GFF3, GFF4, GFF4 values, physics, room
layout, content/index, area layout/navigation, collision, area
scene/resource manager, area objects and templates, campaign, runtime,
talk table and talk table set), plus the 183 Python tests.

## Next

1. Confirm by observation the merge order of the talk tables and the base/`_f`
   choice, currently explicit but unproven.
3. Take the runtime to a window/renderer when the loaders are
   stable.
4. Confirm in the PC files the mesh/model labels and the `CURV` curves of the
   Xbox 360 recompile before porting those readers.
