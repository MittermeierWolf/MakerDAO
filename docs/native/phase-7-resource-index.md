# Native core — Phase 7: content catalog and resource index

## Scope

This phase ports to the native core the two layers the area loader needs to
find where each resource is: the Addins/Offers catalog and the candidate index
by name. The index is pure metadata; no payload is extracted or decoded.

## Content catalog

- `native/include/dao/content/catalog.hpp` +
  `native/src/content/catalog.cpp`.
- Reads `Addins/*/manifest.xml` and `Offers/*/manifest.xml` with the core XML
  parser.
- Each `AddInItem`/`OfferItem` produces a `ContentItem` with `kind`, `uid`,
  `name`, `extended_module_uid`, `priority`, `enabled`, `state`,
  `requires_authorization`, `presentation`, `format`, `bioware`, `title` and
  `dependencies`.
- The title comes from `DefaultText` or from the first non-empty text inside
  `<Title>`.
- `ordered_items` sorts by decreasing priority (absent last), then by `kind`
  and lowercase `effective_id`.
- `dependency_order` performs a stable dependency-first sort using
  `ExtendedModuleUID`; cycles produce a diagnostic and do not enter the result.
- `State` remains opaque: it is not interpreted as a license or activation.

## Index and resolution

- `native/include/dao/content/resource_index.hpp` +
  `native/src/content/resource_index.cpp`.
- `ResourceCandidate` stores name, relative container, version, offset,
  sizes, layer, precedence, Addin metadata and language.
- Layers and precedence: `override` 400, `Addins` 300,
  `modules/.../patch` 250, `modules` 200, `packages/.../patch` 150,
  `packages` 100, `other` 0.
- Language: `audio/vo`, `vo`, `loc` or `localization` followed by an `xx-yy`
  segment; without that, the first `xx-yy` segment in the path. The result is
  normalized to lowercase.
- A container in `Addins/<dir>` inherits `uid`, `priority`, `enabled` and
  `extended_module_uid` from the `addin` item whose manifest is in `<dir>`.
- Candidate order: decreasing precedence, decreasing manifest `Priority`
  (absent after 0), lowercase container path.
- `candidate_is_loadable` discards `Enabled=0` unless `include_disabled` and
  discards languages different from the requested one.
- `resolve_candidates` returns the loadable candidates in the order above; the
  first is the provisional winner.
- The index uses `std::map`, so the names already come out in a stable order.

## Tools

```bash
native/build/dao-content-catalog "<root>" > catalog_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_content_catalog.py "<root>" \
    > catalog_python.tsv
diff catalog_native.tsv catalog_python.tsv

native/build/dao-resource-index "<root>" > index_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_resource_index.py "<root>" \
    > index_python.tsv
diff index_native.tsv index_python.tsv

native/build/dao-resource-index "<root>" --summary
native/build/dao-resource-index "<root>" --name 01_fire.dds --language en-us
```

Each catalog line carries all the item fields and the relative manifest. Each
index line carries the candidate's 14 fields; absent fields appear as `<null>`.

## Validation against the installation

```text
catalog
  items                    28
  addins                   19
  offers                    9
  enabled                  19
  errors                    0
  warnings                  0

index
  resources           225,128
  candidates          309,667
  collisions           48,337
  addins layer         85,568
  modules layer        74,177
  modules_patch layer   1,351
  other layer           1,163
  packages layer      139,277
  packages_patch layer 8,131
  en-us language       58,886
  de-de language        4,075
  fr-fr language        4,053
  pl-pl language        3,851
  ru-ru language        3,663
  language-only collisions 4,153
  time                  0.5 s
```

The 28 catalog lines and the 309,667 index lines are **identical** to the
Python oracle. The resolution of a colliding name (`01_fire.dds`) was also
compared and matches.

## Native tests

`native/tests/content_index_tests.cpp` assembles a synthetic installation and
covers:

- Addin and Offer manifest with priority, state, authorization, title and
  dependency;
- dependency-first order and enabled items;
- language detection in `audio/vo`, `loc` and a neutral path;
- precedence of all layers;
- index with an Addin container inheriting metadata, a neutral package container
  and a localized container;
- exclusion of disabled content and selection by language;
- sorting by `Priority` within the same layer.

Full suite: **160 Python tests + native suite** (7 executables: container,
GFF3, GFF4, GFF4 values, physics, room layout and content/index).

## Next

1. Port `resource_manager.py` and `index_cache.py` on top of the native index.
2. Port the area loader, wiring `ARL`/`RML` to `.phy`/`.opf` and to the index.
3. Resolve the area object templates (`.utc`/`.utp`/`.utt`/`.utm`) and the
   talk table of the locstrings.
