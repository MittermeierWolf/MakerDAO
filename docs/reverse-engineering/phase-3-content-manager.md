# Phase 3 — Content catalog and resource manager

## Main result

The main executable contains explicit signals that the DLC catalog and the
resource manager are subsystems of the engine in their own right. The
configuration names are not merely launcher artifacts.

Strings observed in `DAOrigins.exe`:

```text
DragonAge.ini
DragonAgeAddInsXML
AddInItem
ExtendedModuleUID
RequiresAuthorization
Enabled AddIn: %s.
Initialize - Resource Manager
Failed to initialize ResourceManager
Shutdown - Resource Manager
ModuleResourceManager
Dragon Age::FileIO
Dragon Age::Streaming
```

This provides a first behavioral specification for the port:

```text
configuration → AddIns/Offers catalog → enabled modules
            → ModuleResourceManager → FileIO/Streaming
            → game resources
```

## Local structural inventory

A structural read was made of the local manifests only, without copying their
contents into the repository:

| Category | Manifest files | Structural items observed |
|---|---:|---:|
| `Addins` | 19 | 19 `AddInItem` |
| `Offers` | 9 | 9 `OfferItem` |
| Total | 28 | 28 items |

The `Offers` manifests use a different element from `AddInItem`:

```xml
<OfferItem ...>
```

Therefore the catalog must have at least two record types:

- installed/enableable content (`AddInItem`);
- content offer/presentation (`OfferItem`).

## Awakening

Four AddIns related to the Awakening module were found:

| UID | ExtendedModuleUID | Priority | Enabled | State | RequiresAuthorization |
|---|---|---:|---:|---:|---:|
| `DAO_PRC_DRK_EP1` | `DAO_PRC_EP_1` | 502 | 1 | 2 | 1 |
| `DAO_PRC_GIB_EP1` | `DAO_PRC_EP_1` | 450 | 1 | 2 | 1 |
| `DAO_PRC_LEL_EP1` | `DAO_PRC_EP_1` | 512 | 1 | 2 | 1 |
| `DAO_PRC_STR_EP1` | `DAO_PRC_EP_1` | 502 | 1 | 2 | 1 |

These records are not the main Awakening module itself; they are
reward/content AddIns that depend on the `DAO_PRC_EP_1` module. The port must
distinguish:

```text
DAO_PRC_EP_1       Awakening module/base
DAO_PRC_*_EP1      Awakening-related content
```

## Priority and state

The `Priority` field must not be treated as simple interface information. It
probably takes part in the resolution order of overrides, scripts, resources
and events.

The fields that need to be modeled from the start are:

```text
UID
Name
ExtendedModuleUID
Priority
Enabled
State
RequiresAuthorization
Format
BioWare
```

For `OfferItem`, at least the following will also need to be preserved:

```text
Presentation
```

Localized titles and descriptions must be read from the manifest, but they do
not need to be embedded in the port code.

## Limitation of the reference analysis

Although the names were found by Ghidra, the xref queries for those strings
returned empty. This does not prove that they are dead data. The most likely
limitations are:

- XML parsing through tables and indirect pointers;
- strings accessed through computed offsets;
- objects and data not classified as direct references;
- references removed or not recovered by auto-analysis;
- use through a reflection/parser layer of its own.

A later inspection confirmed that the names sit in a contiguous pool of
NUL-separated ASCII strings, not in descriptors with individual pointers:

```text
0x00AEC7C0  AddInItem
0x00AEC7CC  targetFileName
0x00AEC7DB  downloadUrl
...
0x00AEC94C  Priority
0x00AEC95C  single player
0x00AEC968  ExtendedModuleName
0x00AEC97C  ExtendedModuleUID
```

The pool contains AddIn, Offer/Entitlement, PRC attribute names and related
fields. The presence of `single player` in lowercase, between `Priority` and
`ExtendedModuleUID`, is consistent with the default module being normalized to
lowercase. No absolute pointer to `0x00AEC97C` was found in the loaded
segments, so the parser probably accesses the pool through computed offsets or
through an index of its own.

`ExtendedModuleName` was also observed, and it must be distinguished from
`ExtendedModuleUID` before modeling module resolution.

## Module as a GFF file

`modules/single player/singleplayer.cif` is not XML. The header is:

```text
GFF V4.0
PC
CIF V0.1
```

That is, the module configuration is a GFF file of type `CIF`. The port will
need a GFF parser before it can resolve modules and resource lists. This is
documented in
[`phase-6-gff-module-config.md`](phase-6-gff-module-config.md).

Consequently, the next step should not be to look only for direct xrefs to
`DragonAgeAddInsXML`. It will be more productive to look for:

1. XML parsing functions;
2. functions that use `CreateFileW`, `ReadFile` and `GetPrivateProfileStringW`;
3. functions near the Resource Manager initialization messages;
4. classes related to `ModuleResourceManager`;
5. calls that open `.erf`, `.rim`, `.dazip` files and manifests.

## Implications for the port architecture

The first original component of the port should not be the renderer. The best
initial prototype becomes a cross-platform **Content Catalog** able to:

1. find the installation root supplied by the user;
2. read `Addins` and `Offers` manifests;
3. validate required fields;
4. build dependencies through `ExtendedModuleUID`;
5. order items by priority;
6. compute the enabled set;
7. report which modules and resources must be mounted;
8. produce reproducible diagnostics without running the original game.

This prototype can be validated against the local installation before any
renderer or gameplay loop exists.

The initial prototype was implemented in
`src/dao_port/content_catalog.py`. It has already been validated against the
local installation and found 28 items with no error diagnostics. The tests use
synthetic fixtures and do not include manifests or game assets. The current
environment has no `pytest`; the validation performed used `compileall` and
manual checks of the library.

## REA evidence

- `DragonAge.ini`: `ev_2d5a3f4278d7e16f4fdec5a7ebf7d4e69f92ccfd20dea255ecfb82c7e15ccdb3`
- `DragonAgeAddInsXML`: `ev_fd4828589d8cbf21a59b8e88fc8bb54bd185ef38481a9a78c006b34c954e5f88`
- `AddInItem`: `ev_4640cd2041c2bba34e60a9ed8923bd0c7df3d2d96da7a596da7a7f67c6cd5aeb`
- `Resource Manager`: `ev_529bd50cc4dba94cb58ccfeced5746d0167858f292a0e872fd7dd9b6a2ad7693`
- `ModuleResourceManager`: `ev_8bbe96b4b1c52c5f1ae32bac561441e92a4570e59ecaa110d586813fb36ef8f8`
- `RequiresAuthorization`: `ev_c21331025a644cafb40173961fc602580b8fe274ac714f240fa0598ce11cb25b`
- `Enabled AddIn`: `ev_350836bdd191ada5c7e42f748f182f041578cf4202e442eb44e6b136ccf0a3f4`
- attribute pool at `0x00AEC700`: `ev_caa6c936415bd7d879eebe131130aeb852416f2d372ed01022ab0c3b45e4f53f`
- `ExtendedModuleUID` at `0x00AEC97C`: `ev_cc1a3aa934e9189bc01017f20fe2ce349ffa376ac16a6656308458fe8311418f`
- `Priority` at `0x00AEC94C`: `ev_46791aed19adaa2ec3e4a9bc8965840132a0fe31105bc8e8f0f03851e62d45a0`

The bundle exported from the session is at
`/tmp/opencode/dao-rea-evidence-phase5.json` (4 records).
