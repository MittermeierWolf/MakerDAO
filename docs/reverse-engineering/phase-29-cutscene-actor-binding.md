# Phase 29 — Cutscene actor binding

## What the `.cut` declares (observed fact)

`100082_morrigan_enters.cut` carries 7 actors, all with `template = 'tools_null'`:

```
MASTER, Primary Camera, OWNER, PLAYER, HENCHMAN 1, HENCHMAN 2, HENCH:gen00fl_dog
```

- Role slots (`MASTER`/`OWNER`/`PLAYER`/`HENCHMAN n`/cameras) are
  filled by the runtime from the party and the scene state — they have no asset.
- Prefixed slots (`PREFIX:tag`) or pure object tags (`urn200cr_…`,
  `gen00fl_dog`) point to an object in the area.
- Remaining slots without a `.utc` are cameras/shots/VFX of the film itself (`final`,
  `behind`, `side`, `lookat`, `Camera 2`, `VFX 1`, `locked`, `14782`).

## Binding chain

1. `.utc` template — `<tag>.utc` exists directly (`gen00fl_dog.utc`), or the
   template comes from the **area object list** (`Tag → TemplateResRef`), because
   instance tags (`urn200cr_cultist_patrol_1`) are not resrefs.
2. `Appearance Data → Appearance_Type` (e.g. 35).
3. `apr_base.gda` (GFF4): `10003` row list, `10005` id, `10006` name,
   `10010` model. Row 35 = `Dog, Party Member` → `C_DOGa`.
4. Meshes `C_DOGa_0.mmh`, `_1`, `_2`, `_3` (`_ll` variants via
   `resolve_variant`, phase 28).

`C_DOGa.mao` is **material XML**, not the mesh list — the `.mao` only describes
textures/semantics.

## Result

- `src/dao_port/appearance.py`: `apr_base.gda` reader (91 rows).
- `src/dao_port/actor_binding.py`: `classify_actor()`, `bind_actor()`,
  `bind_actors()`, `area_template_map()`; reasons `role`, `scene`, `part-model`,
  `bound`, `needs-area`, `missing-utc`/`no-mesh`.
- Sweep `native/tools/check_actor_binding.py`.

Numbers (retail installation):

| scope | result |
|---|---|
| 60 `.cut` | 707 slots: `role` 382, `no-mesh` 146, `missing-utc` 111, `bound` 68 |
| 120 `.cut` + objects from `urn200ar_ruined_temple.are` | `role` 757, `part-model` 300, `scene` 201, **`bound` 104**, `needs-area` 23, `no-mesh` 1 |

## Recorded uncertainties

- **`part-model` (300)**: humanoid rows have an empty `10010` (`Human`, `Dwarf`);
  the body is assembled from parts (head/race/armor), not from a single mesh.
  Part assembly is not implemented.
- **`needs-area` (23)**: binding depends on knowing *which area* the cutscene
  plays in; the `.cut → area` association is not yet derived from the module.
- `no-mesh` (1 case in 120) and the remaining `missing-utc` are object tags whose
  template is not in the area used in the test, not missing data.
- Native (C++) port of the `apr_base.gda` readers + binding: **pending**;
  the Python oracle comes first to settle the facts.

## `.cut → area` association (inference by tags)

`ARE` has no cutscene list and the `.cut` does not record the area, and all `.cut`
files live in `modules/single player/data/designercutscenes.erf` (the container does not
separate modules). The association exists only in the data: instance tags
(`urn200cr_cultist_patrol_1`) appear in the object lists of one or a few
areas.

- `build_area_tag_index()` reads the 346 `.are` files (11618 tags in ~3 s) and builds
  `tag → areas`.
- Ambiguity is common (2 areas with the same tags), but the duplicate
  areas give **the same `TemplateResRef`** for the tag, so
  `union_template_map()` merges the candidates (top 5) instead of choosing a
  winner.
- 43 of the 346 `.are` are not readable: they live in `Addins/dao_prc_*` with a V2.2
  payload (invalid magic `'Q\x8cJ8'`) — protected by policy, not by a bug.

With the area inferred, `needs-area` drops from 23 to 5 in the first 120 `.cut`
files (and the remaining 5 are in those DLC areas).

## Full sweep (all `.cut`)

```
cuts: 3698, actor slots: 39786, unreadable cuts: 542
  role: 15969        (runtime roles)
  part-model: 10372  (humanoids assembled from parts)
  scene: 9869        (film cameras/shots/VFX)
  bound: 2706        (template → appearance → mesh)
  needs-area: 654    (tags missing from the 303 readable `.are`)
  no-mesh: 96        (named model with no mesh on disk)
  unknown-appearance: 75
  protected-template: 45
```

The 542 unreadable `.cut` files are the V2.2 DLC ones (`missing GFF signature`).

## Native port and parity

`ResourceManager::resolve_variant`, `dao::world::AppearanceTable`,
`dao::world::bind_actors` and the `dao-actors` tool reproduce the oracle in
C++. `native/tools/compare_actors.py` runs `dao-actors --scan --verbose` and
recomputes the FNV-1a64 digest of each `.cut` in Python:

```
checked 3156, mismatches 0
```

(3.156 = 3.698 minus the 542 V2.2 DLC `.cut` files, skipped on both sides.)
