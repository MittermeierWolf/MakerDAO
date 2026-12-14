# Native core — Phase 16: talk table set and locstrings

## Scope

This phase connects `LocName.string_ref` and `Description.string_ref` of the templates
already linked to area objects to an explicit set of talk tables. The goal is not to
guess the engine's internal order, but to:

- select tables by observed content scope (campaign packages,
  active module directory and enabled Addins);
- require an exact language, without inventing a locale fallback;
- keep the `_f` variant separate from the base text;
- expose conflicts and sources instead of resolving duplicates by an unobserved
  order;
- leave Offers out of the default set, because `OfferItem` has no `Enabled`.

Nothing in the installation is written. The tables are read into memory and only the
texts referenced by the templates appear in the opt-in output.

## Observed layout

The installation has 811 `.tlk`, all `TLK V0.2` (GFF4). The names follow two
patterns:

- packages: `packages/<package>/data/talktables/<package>_<language>.tlk`;
- modules and Addins: `.../data/talktables/<name>_<language>.tlk`;
- the `core` directory of an Addin uses `<addin>_c_<language>.tlk`.

Each table has an optional, sparse `_f` variant. In English there is no
`_f`: the 40 base tables selected for the campaign have no feminine
counterpart. In the other languages, the `_f` have few entries and never introduce
ids absent from the base; the text differs when present. Therefore `_f` is
reported as a separate candidate, not as an automatic substitute.

## Selection policy

`select_talk_table_paths` builds the directories from:

1. `packages/core/data/talktables` and the packages listed in the `.cif`;
2. `<module_directory>/data/talktables`;
3. `Addins/<addin>/{core,module}/data/talktables` for enabled Addins
   (or for the explicit `--addin` list);
4. `Offers/<offer>/{core,module}/data/talktables` only when the Offer is
   passed explicitly.

Within each directory, the language is matched by the exact suffix `_<language>` and
`_<language>_f`. There is no attempt at `en-us` → `en` or at base → another language.
This is a documented port policy, not a proof of the engine load order.

## Merge and conflicts

The set loads all selected tables and indexes the ids in two
maps: base and `_f`.

- identical text in several tables: keeps the text and all sources;
- different texts for the same id: `status = conflict`, without choosing a
  winner; `base_conflict`/`f_variant_conflict` mark the affected side;
- id only in the `_f` variant: `f_variant_only`;
- base and `_f` with different texts: `f_variant_available`;
- `0xFFFFFFFF`: `no_string_ref`;
- absent id: `not_found`.

In the English base set of the campaign, the 237,587 ids have no text conflict.
The conflict rule exists for languages/Addins where this has not been
verified, and to avoid turning an ambiguous duplicate into a silent answer.

## Result in the templates

The scan of the readable templates found 5,532 `LocName` references
with a numeric id (17 use `0`/`0xFFFFFFFF`). With the campaign's default set
(without Offers), 5,521 resolve and 11 do not:

- 10 belong to Offer resources (`dao_prc_ocp_*`, `dao_prc_onrx_*`) that are not
  enabled by default; they start to resolve when the Offer is included;
- 1 (`str200ip_sec_spl_fire.utp`, id 458760) does not exist in any English `.tlk`
  of the installation, even with Offers. It stays `not_found`.

In Redcliffe (`arl100ar_redcliffe_village`), the 102 unique templates of the
catalog have 97 `LocName` and 48 `Description`; all resolve in the default
set. The text is preserved as stored, including the trailing NUL observed
in the entries (`'Lloyd\x00'`).

## API and tools

- Python: `src/dao_port/talk_table_set.py` defines `TalkTablePaths`,
  `select_talk_table_paths`, `TalkTableSet`, `TalkStringResolution` and
  `load_runtime_talk_tables`. `AreaTemplateBindings.to_dict(talk_tables)`
  adds `loc_name_resolution`/`description_resolution` only when the
  set is passed.
- C++: `native/include/dao/content/talk_table_set.hpp` and
  `native/src/content/talk_table_set.cpp` implement the same selection and merge.
- Runtime: `--resolve-locstrings` (requires `--templates` and `--language`)
  adds the per-template resolutions; `--offer <name>` includes an Offer
  explicitly. Without these options the existing JSON does not change.

```bash
native/build/dao-runtime "<root>" --campaign \
    --area arl100ar_redcliffe_village --no-collision \
    --templates --resolve-locstrings --language en-us
native/build/dao-runtime "<root>" --campaign \
    --area arl100ar_redcliffe_village --no-collision \
    --templates --resolve-locstrings --language en-us --offer dao_prc_ocp_1
```

## Comparison and tests

The runtime comparator gained the `campaign-locstrings` scenario, which includes an
explicit Offer and compares the complete Python/C++ JSON:

```text
runtime scenarios      7
checks                 7
failures               0
```

`tests/test_talk_table_set.py` covers identical merge, conflict, separate `_f`,
`f_variant_only`, `not_found`, sentinel, selection by package/module/Addin and the
exclusion/inclusion of Offers. The native test `talk_table_set_tests.cpp` covers the
same policy and the same resolutions. The suite after this integration: **181
Python tests and 16 native executables**, all passing.

## Limits

- The table load order and the priority among module, package and Addin were not
  observed in the engine; the merge only accepts identical duplicates and marks the
  rest as a conflict.
- There is no language or `_f` fallback.
- The text is not normalized (NULs remain); the display decision is left to
  the UI layer.
- Offers remain opt-in for lack of an `Enabled` bit observed in the catalog.

## Next

1. Connect `Conversation`/`DialogResRef`/`EventScript` to the corresponding
   resources without asserting unobserved execution semantics. Done in
   `docs/native/phase-17-template-references.md`.
2. Confirm by runtime observation the search order within the package and the
   activation of modules/Addins, currently heuristics.
3. Confirm in the PC files the mesh/model labels and the `CURV` curves
   before writing those readers.
