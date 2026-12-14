# Native core — Phase 17: conversation and script references

## Scope

This phase links the reference fields of the object templates to the resources they
name:

- `DialogResRef` (UTC) and `Conversation` (UTP) → `.dlg`;
- `EventScript` (UTC/UTP/UTT/UTM) → `.ncs`.

The resolution is existence-only: the `.dlg` and the `.ncs` are not read,
decompiled or executed. No dialogue, condition or script semantics
is inferred. The goal is to let the runtime know whether the target exists, in which
container and with what ambiguity, without turning that information into
game behavior.

## Extension evidence

The scan of the 6,399 readable templates found:

```text
EventScript   918 distinct resrefs, 6,390 uses
DialogResRef 1,215 distinct resrefs, 1,520 uses
Conversation  120 distinct resrefs,   129 uses
```

Matching the resrefs against the index:

```text
EventScript + .ncs      916 of 918 distinct (6,388 of 6,390 uses)
EventScript + .nss        2 distinct, both also have .ncs
DialogResRef + .dlg   1,497 of 1,520 uses
Conversation + .dlg     129 of 129 uses
```

There is no script resref that exists only as `.nss`; therefore no
`.ncs` → `.nss` fallback is attempted. The two `.ncs` absences are
`openthedoor` (from `plc_door01.utp`) and `str400tr_wisp_alpha` (from
`str400tr_wisp_alpha.utt`). The 23 `.dlg` absences include
`ss_combatbandit_1` and the `ss_ghoul_*` family, which do not appear in the index.

This is an empirical association between field and suffix, not a promise that the
engine loads the resource at that moment. The target is recorded as a
reference, not as an action.

## Model

Each resolved template gets a list of references, one per present field:

- `field`: `conversation`, `dialog_resref` or `event_script`;
- `resref`: literal value of the field;
- `extension`: `.dlg` or `.ncs`;
- `resource_name`: `<resref><extension>`, or the normalized name of the winner;
- `status`: `resolved`, `not_found`, `protected_v22` or `missing_resref`;
- `container`, `ambiguous` and `tied` from the `ResourceManager`.

`Conversation` and `DialogResRef` remain distinct fields, even when pointing
to the same file type. An empty field produces `missing_resref`; an absent
field produces no entry. A winner in a V2.2 container produces
`protected_v22`, without trying to read the payload.

The resolution uses the same `ResourceManager` as the templates, so it respects
language, `Enabled`, Addin scope and the current heuristic precedence. The
`ambiguous`/`tied` flags remain visible.

## Runtime

The `--template-references` option (requires `--templates`) adds to the template
catalog:

```json
"references": {
  "dialog_resref": {
    "field": "dialog_resref",
    "resref": "arl150cr_lloyd",
    "extension": ".dlg",
    "resource_name": "arl150cr_lloyd.dlg",
    "status": "resolved",
    "container": "modules/single player/data/al_arl01al_redcliffe_villag.rim",
    "ambiguous": true,
    "tied": true
  }
}
```

Without the option, the existing JSON does not change. In Redcliffe, the 102 unique
templates have 102 `event_script`, 48 `dialog_resref` and 49 `conversation`; 47 of the 48
dialogues and all scripts resolve. Four `Conversation` resolve and 45 are
empty fields (`missing_resref`).

```bash
native/build/dao-runtime "<root>" --campaign \
    --area arl100ar_redcliffe_village --no-collision \
    --templates --template-references
```

## Comparison and tests

`tests/test_area_templates.py` covers a resolved reference, `not_found` and
`protected_v22`, besides the absence of fields. The native test
`area_templates_tests.cpp` covers the same states. The runtime comparator
gained the `campaign-references` scenario:

```text
runtime scenarios      8
checks                 8
failures               0
```

The template scan still has **6,403 checks, 0 failures** (6,399
trees and 4 projections), because the reference resolution does not change the digest of the
GFF3 tree. The suite after this integration: **183 Python tests and 16
native executables**.

## Limits

- The `.ncs` extension is an observed association; it was not confirmed in the binary
  that the engine loads the script at that point or in what order.
- Missing references may be scripts generated at runtime or encrypted DLC
  content; the `not_found` state does not claim that the engine would fail.
- No `.dlg`/`.ncs` is read, so there is no validation of content, version or
  internal consistency.

## Next

1. Confirm by runtime observation the search order within the package and the
   activation of modules/Addins, currently heuristics.
2. Confirm in the PC files the mesh/model labels and the `CURV` curves
   before writing those readers.
3. Start the first rendered scene (model/material/texture + renderer),
   keeping the runtime headless as a reference.
