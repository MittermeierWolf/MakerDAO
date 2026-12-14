# Phase 5 — Logical resource index

## Result

`src/dao_port/resource_index.py` was created, and it builds a metadata-only
index over the resources found in the ERF/RIM tables.

Each candidate records:

- resource name;
- source container;
- ERF version;
- offset;
- stored size;
- uncompressed size when available;
- heuristic source layer.
- the corresponding AddIn UID, when identified;
- priority and `Enabled` state of the corresponding manifest;
- language detected in the container path, when present.

The index does not read the payloads. The parser now reads only the header and
the table of each container.

## Current precedence

The order below is an explicit investigation policy, not yet proof of the exact
order used by the game:

| Layer | Precedence |
|---|---:|
| `override` | 400 |
| `Addins` | 300 |
| `modules/*/patch` | 250 |
| `modules` | 200 |
| `packages/*/patch` | 150 |
| `packages` | 100 |
| others | 0 |

All candidates are preserved. The highest-precedence candidate is only the
first result of the ordering and must not be treated as a definitive runtime
decision until it is compared with observed behavior.

## Result on the real installation

```text
Unique resources: 225.128
Total candidates: 309.667
Names with collisions: 48.337
```

The collisions confirm that the override system is central to the port. A
reimplementation that loads only the first container found will behave
incorrectly across much of the content.

One observed case is `abi_gxa.gda`, present in:

```text
Addins/dao_prc_gib/...          DAO_PRC_GIB   Priority=595  unpacked=47.938
Addins/dao_prc_str/...          DAO_PRC_STR   Priority=100  unpacked=47.938
packages/core_ep1/...           —             unpacked=n/a
```

All three payloads have the same uncompressed size. `DAO_PRC_GIB` (Golems of
Amgarrak) and `DAO_PRC_STR` (Witch Hunt) are independent campaigns, with
`ExtendedModuleUID` absent, and `packages/core_ep1` belongs to Awakening. One
campaign does not load the others, so this looks like content duplication
between modules, not an override conflict. Confirmation requires comparing the
content, which is outside the scope of the index.

## Content modules

`ExtendedModuleUID` is not just a dependency: it indicates the module the AddIn
extends. The titles confirm it, for example `"Witchcraft (for Awakening)"` for
`DAO_PRC_STR_EP1` with `ExtendedModuleUID=DAO_PRC_EP_1`.

Candidates by destination module:

```text
Single Player:     16.122
DAO_PRC_EP_1:          36
no destination:    69.410  (independent campaigns)
```

Distribution of the largest AddIns:

```text
DAO_PRC_EP_1   24.850  own module (Awakening)
DAO_PRC_STR    20.506  own module (Witch Hunt)
DAO_PRC_GIB    12.836  own module (Golems of Amgarrak)
DAO_PRC_LEL    10.637  own module (Leliana's Song)
DAO_PRC_CP_2    7.418  extends Single Player
DAO_PRC_NRX_1   5.343  extends Single Player
DAO_PRC_CP_1    2.463  extends Single Player
```

The `*_DAO` and `*_EP1` AddIns have only 7 to 12 candidates each: they are small
patches that extend the base campaign or Awakening, not complete campaigns.

Main hypothesis: the override is **scoped by active module**, not global. This
still needs to be confirmed in the binary before it is adopted in the runtime.

When a container is under `Addins/<directory>`, the index tries to associate it
with the manifest of the same directory. The manifest priority is preserved as
additional metadata; it is not yet declared to be the final override rule.

## Language

Some container paths include a language region. The index detects that value
without inferring that it is already the final localization policy.

```text
Candidates with language: 74.528
en-us: 58.886
de-de:  4.075
fr-fr:  4.053
pl-pl:  3.851
ru-ru:  3.663
```

Collisions caused only by language variation:

```text
4.153 of 48.337
```

When the language segment is collapsed, 4.092 collisions disappear. The other
44.184 collisions do not involve language variation and remain real duplicates
between containers, patches and AddIns.

`select_for_language` keeps neutral candidates and only the requested language.
That function is a selection helper, not proof of the game's fallback order.

### `_m` and `_f` variants in FaceFX

All `*.fxe` files in the installation are under
`audio/vo/<language>/facialanimations`. The distribution is not uniform:

```text
_m.fxe   en-us 58.886  de-de 4.051  fr-fr 4.004  pl-pl 3.605  ru-ru 3.605
_f.fxe   en-us      0  de-de    24  fr-fr    49  pl-pl   246  ru-ru    58
```

The 289 `_f.fxe` names have an `_m.fxe` counterpart in every language. This
shows that `_m` and `_f` are variant axes within the same resource, not missing
resources. A resolution that treats `_f` as mandatory in `en-us` would fail on
762 names; a resolution based only on language would also be wrong.

The real rule for choosing between `_m` and `_f` has not been confirmed yet. It
must be verified in the binary before it is implemented in the runtime.

## Heuristic resolution

`resolve_candidates` applies, in this order:

1. discards candidates with `Enabled=0`, unless `include_disabled`;
2. discards candidates localized in another language, unless neutral candidates;
3. orders by layer precedence, manifest `Priority` and path.

The first candidate is the provisional winner. The report below shows how much
each filter changes the decision:

```text
                        no language       en-us
resources:                225.128        225.128
0 candidates:                   0            762
1 candidate:              176.791        180.168
2+ candidates:             48.337         44.198
winner changed:                 0          3.531
```

The 762 resources with no candidate in `en-us` are all `_f.fxe` without an
English counterpart, as described in the previous section. They are not orphan
resources.

## Module scope

`resource_manager.py` is the runtime-oriented lookup: it normalizes the name,
applies the filters above and reads the winning payload from the container in
memory. Validation on the installation showed that layer and `Priority` **do
not** decide most of the collisions:

```text
names:                          225.128
with more than one container:    48.337
tied on layer + Priority:        30.767   (63,6% of collisions)
decided by layer/Priority:       17.570
```

The ties, grouped by the layer of the tied candidates:

```text
packages         15.698   all inside packages/core
addins            7.240   all inside the same Addin
modules           6.854
modules_patch       656
other               195
packages_patch      124
```

No tie is between different Addins: conflicts between DLCs are resolved by
`Priority`. The ties are of another kind:

- `h_cailanprca_0.dds` appears in
  `Addins/dao_prc_cp_1/core/textures/high/texturepack.erf` and in
  `.../core/textures/medium/texturepack.erf`; the choice depends on texture
  quality, not on the name.
- `texturecategories.xml` appears in
  `Addins/dao_prc_gib/core/data/resmetrics.erf` and in
  `.../module/data/resmetrics.erf`.
- `c_beara.amb_feed.ani` appears in `packages/core/data/anims.erf`,
  `packages/core/data/abilities/bearform.rim` and
  `packages/core/data/abilities/summonbear.rim`; they are ability RIMs that
  repeat the aggregate animation.

That is, what is missing is not the order between packages, but the lookup order
**within** a package (loose RIM against aggregate ERF, `core` against `module`,
texture quality). None of that is decided by the container path.

The 17.570 cases decided by layer/`Priority`, on the other hand, may be wrong
when a DLC has a high `Priority`: `abi_gxa.gda` exists in
`Addins/dao_prc_gib/.../2da.erf` (`Priority` 595),
`Addins/dao_prc_str/.../2da.erf` (100) and `packages/core_ep1/data/2da.erf`.
Without scoping, the content of *The Golems of Amgarrak* wins over the base game
just for having a higher `Priority`.

That is why the manager accepts `active_addins` (`--addin` on the CLI):
candidates under `Addins/<name>/...` whose `<name>` is not in the active set are
discarded.

```text
without scope:   ace_arch01_0.phy -> Addins/dao_prc_gib/module/data/modelhierarchies.erf
with scope:      ace_arch01_0.phy -> packages/core_ep1/data/modelhierarchies.erf
```

The evidence for scoping is indirect but consistent: each module has its own
manifest, and only the four modules of the Awakening family declare
`packages=('core_ep1',)` in the `.cif`, indicating that the package is activated
by the module that requires it. The exact activation rule (and the role of
`ExtendedModuleUID`) is still pending confirmation in the binary.

The `tied` field of the `Resolution` marks the cases where layer and `Priority`
tie; only those generate a warning. `ambiguous` still means "more than one
container", even when the layer decides.

## Index cache

Building the index reads the entry table of 10.506 containers and takes about
22 s. The result is a function of the headers and manifests only, so
`index_cache.py` writes it compressed outside the installation:

```text
cache:    $DAO_PORT_CACHE | $XDG_CACHE_HOME/dao-port | ~/.cache/dao-port
format:   JSON gzip with the container table and one line per candidate
size:     3,3 MB for 309.667 candidates
time:     21,5 s (build)  ->  1,6 s (cache)
key:      version + max_entries + name, size and mtime of each file
```

Writing is atomic (temporary file + `os.replace`) and keeps the three most
recent caches. An unreadable cache is ignored and the index is rebuilt. Nothing
is written inside the installation.

## Usage

Summary:

```bash
.venv/bin/dao-content-resource-index \
  "/path/to/Dragon Age Ultimate Edition" --summary
```

Query a specific resource:

```bash
.venv/bin/dao-content-resource-index \
  "/path/to/Dragon Age Ultimate Edition" \
  --name "some_resource.gda" --pretty
```

Filter by language (keeps neutral candidates):

```bash
.venv/bin/dao-content-resource-index \
  "/path/to/Dragon Age Ultimate Edition" \
  --name "some_resource.gda" --language en-us --pretty
```

Heuristic resolution summary:

```bash
.venv/bin/dao-content-resource-index \
  "/path/to/Dragon Age Ultimate Edition" \
  --resolve-summary --language en-us --pretty
```

Resolve and read a resource with module scope:

```bash
.venv/bin/dao-resource-manager \
  "/path/to/Dragon Age Ultimate Edition" \
  --addin dao_prc_cp_1 --resolve ace_arch01_0.phy --read --pretty
```

List all names of one extension that survive scoping:

```bash
.venv/bin/dao-resource-manager \
  "/path/to/Dragon Age Ultimate Edition" --list-ext phy
```

## Limitations

- precedence is still heuristic;
- `Priority` is ordering metadata, not the final override rule;
- 30.767 names tie on layer and `Priority`; the path-based tie-break is
  arbitrary and does not represent the engine;
- the lookup order within a package (loose RIM against aggregate ERF, `core`
  against `module`, texture quality) is not modeled;
- Addin scoping is an inference from the manifests and the modules' `.cif`
  files, not a rule confirmed in the binary;
- the lookup order between packages (`core` against `core_ep1`) does not exist
  yet;
- language detection depends on the observed path layout;
- authorization states are not decided by the index;
- V2.2 has structural metadata, but its protected payloads are not read;
- no content is extracted or decoded.
- the original installation is always opened read-only; the index does not
  create, modify, remove or rename files inside it.

## Next target

Confirmation in code is not available statically: the executable's `.text` is
encrypted (see `phase-8-executable-protection.md`). The lookup order has to be
observed at runtime.

Correlate container precedence with:

1. `Priority` of the `AddInItem` and `OfferItem`;
2. `ExtendedModuleUID`;
3. container lookup order within a package and module activation;
4. files in `packages/core/patch`;
5. `override` directories;
6. FaceFX `_m`/`_f` variants;
7. behavior of known mods;
8. `ModuleResourceManager` functions found during reverse engineering.
