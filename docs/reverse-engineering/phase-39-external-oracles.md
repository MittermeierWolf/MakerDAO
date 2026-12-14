# Phase 39 — External oracles (DAODecomp, xoreos, nwnxee, fnv_decomp)

Analysis performed on 2026-12-12 on four external projects downloaded to
`/home/mittermeier/development/dragonagedecomp/` (outside the repository, not versioned).
This document fixes **what can be used**, **what cannot**, and **what that changes
in the plan**.

## Usage rule (applies to all four)

| Project | License | What it is | What we can take |
|---|---|---|---|
| DAODecomp | GPLv3 | Byte-by-byte decompilation of `DAOrigins.exe` (GOG 1.05.13263.0, VC8) | **Facts only**: the license covers the contributors' work, not the BioWare binary. |
| xoreos | GPLv3 | Aurora reimplementation (KotOR → DA:O) | **Facts and code** — the project adopted GPLv3; code used goes into `THIRD_PARTY.md`. |
| nwnxee/unified | GPLv3 | Server extender (NWN:EE) with Aurora RE headers | **Facts and code** (GPLv3), respecting that the bytes are from NWN:EE, not from DAO. |
| fnv_decomp | CC0 | Fallout: New Vegas decompilation | **Strategy only** — CC0 covers the contributors' work, not the binary. |

The project rule still applies (`AGENTS.md` → "Third-party code policy"):
code derived from the original executable (decompilations) is never copied, under any
license; original copyleft code is reusable because the port is GPLv3. Every
component used is recorded in `THIRD_PARTY.md` with file, commit and adaptation.

## DAODecomp — what it is

- 684.257 lines; 785 `.cpp` translation units; 2.205 canonical headers.
- Target: `DAOrigins.exe` GOG `1.05.13263.0`, MSVC 8 (2005 SP1).
- Each function carries the original address (`// FUNCTION: 0x00A2DC10`) and the source TU.
- Coverage by subsystem (number of `.cpp`): Rendering 145, ThirdParty_Scaleform 113,
  GUI 65, Game 55, Core 50, Resources 41, ThirdParty_FaceFX 36, Animation 31,
  World 29, Physics 27, AI 23, App 18, GameModes 13, Scripting 10, Data 10.

It is the **specification oracle** that was missing: the original game with real names, and a
map of what each subsystem does. It serves to answer "is there a field for this?" before
any heuristic — exactly the kind of question that has already cost time here
(`--interior` by name, `_ll` as LOD, `10050` as the head).

### Finding 1 — `.phy`: the reader already existed; what was missing was the semantic layer

**Correction of a wrong statement in this document in the first version**: the `.phy`
was not blocked. `src/dao_port/phy_scene.py` already reads `PHY V0.1` as GFF4,
walks the node tree, extracts shapes (sphere/box/capsule/mesh) and decodes the
PhysX `NXS`/`MESH` stream with vertices and indices, with tests
(`tests/test_phy_scene.py`, `test_physics_scene.py`, `test_physics_stream.py`,
`test_model_collision.py`, `test_area_collision.py`). What DAODecomp adds is
the **semantics** of the fields, not the parsing.

Schema read from `src/Physics/PHYLoader.cpp` (`ReadPHYRoot`, `ReadPHYNode`,
`ReadPHYShape`, `ReadPhyCookedData`):

| Label | Dec | Content | Do we read it today? |
|---|---|---|---|
| `0x1770` | 6000 | object name (the owning `.mmh`) | yes |
| `0x185d` | 6237 | object volume (float) | no |
| `0x1b57` | 6999 | children (indexed struct) | yes |
| `0x17aa` | 6058 | shape type | yes (divergent label, see below) |
| `0x17ab` | 6059 | physical material name | as `SHAPE_NAME` |
| `0x17ac` | 6060 | rotation (quaternion) | yes |
| `0x17ad` | 6061 | position (vector4, w=1) | yes |
| `0x17af`–`0x17b6`, `0x1885`, `0x1897`, `0x18a1` | 6063–6070, 6277, 6295, 6305 | collision mask bits | **no** |
| `0x1860` | 6240 | shape volume (float) | as `SHAPE_PARAMETER` |
| `0x1861` | 6241 | shape name | as `SHAPE_ALT_NAME` |
| `0x1864` | 6244 | allows emitter spawn | **no** |
| `0x1865` | 6245 | collision group (default `0x1f`) | **no** |
| `0x186c` | 6252 | fadeable | **no** |
| `0x1b56` | 6998 | sub-struct per type | partial |
| `0x17b7` | 6071 | box dimensions | yes |
| `0x17b8` / `0x17b9` | 6072 / 6073 | radius / height | yes |
| `0x17bb` / `0x17bc` | 6075 / 6076 | heightfield axis and extent | 6076 read as "scale" |
| `0x17bd` | 6077 | cooked mesh (`u32 count` + PhysX) | yes |

**Measured divergence (unresolved).** DAODecomp maps type **4 = cooked mesh**
and **5 = heightfield**. A sweep over our install (1,200 base `.phy`, 0 failures)
gives the distribution `{1: 10, 2: 292, 3: 6.129, 5: 126}` — **type 4 does not exist** — and
the `6077` label appears **only** in type 5 (126 shapes). Either the DAO enum differs from
what DAODecomp deduced, or type 5 is heightfield and it is the one carrying the cooked
payload. Our `SHAPE_KINDS` says `5: "mesh"`, which describes the observed data; switching
to the DAODecomp label without that verification would be worse. It is recorded as an
open divergence, with the number.

Verified in the install: `c_berkbeara_0.phy` (`packages/core/data/abilities/bearform.rim`)
has top `0x1770` = `c_berkbeara_0.mmh`, node `SpineControl` → `Spine05` → shape type 2
(`CollisionBox03`, `0x1860` = 0,0897, `0x1864` = 1). The 19.090 `.phy` include copies
in `Addins/` with a protected payload (`e3 d2 2f 9a …`) — V2.2 DLC, they remain opaque.

### Finding 2 — script VM (opcodes)

`include/Scripting/VMOpcodes.h` gives the complete table: classic NWScript `0x01`–`0x2D`
plus DAO extensions:

| Opcode | Name | Note |
|---|---|---|
| `0x2E` | WaitFor | coroutine wait (seconds) |
| `0x2F` | WaitUntil | wait for delay |
| `0x30`–`0x33` | WriteArray / WriteArrayBP / ReadArray / ReadArrayBP | arrays |
| `0x34` | StoreStateAll2 | duplicate of StoreStateAll |
| `0x35` | Stop | halt / returns Success |
| `0x36` | SetWaitTimeout | timeout in ms |
| `0x37` / `0x39` | GetRef / GetRefArray | references (not handled in the chunk) |

Comments carry details a conformance test does not give: `SHRIGHTII` rounds
negatives to zero (`neg; sar; neg`, `0x00A312BB`) and `USHRIGHTII` uses `sar` **with
sign** (`0x00A3131C`), not `shr`. The resource header is `NCS Vx.y` (version read from
`data[5]`/`data[7]`; `data[8] == 'B'` for the binary variant).

### Finding 3 — engine material semantics

`src/Rendering/MaterialSemantic.cpp` lists the classifications the engine uses:
`opaque`, `punchthrough`, `transparent`, `additive`, `hair`, `MultipassHair`,
`LowLOD`, `static0..static3`, `terrain`, `cloth`, `distortion`,
`distortion_diffuse`, `emitter`, `emittersplat`, `emittergroup`, `occluder`,
`shadowreceiver`, `speedtree`, `character`, `face`, `prop`, `primitive`,
`closeup`, `debug`, `tooloverlay`, `StaticBlendFlat`.

This settles by rule what was settled here by name heuristics:

- **alpha test** = `punchthrough` semantic (and `hair`), not "has alpha in the name".
- **transparency** = `transparent`/`additive`, not the DDS alpha.
- **two faces**: `hair`/`MultipassHair` draw in multiple passes — the "strand
  layer never drawn" is an extra pass, not a lost submesh.
- **LOD** = declared `LowLOD`, reinforcing that the `_ll` suffix in the name is not the rule.

### Finding 4 — gameplay architecture

`src/GameModes/`: `GameModeExplore` (walking the map), `GameModeCharGen`,
`GameModeDialog`, `GameModeCutscene`, `GameModeLoading`, `GameModePartyPicker`,
`GameModeMovie`, `GameModeGUI`, `GameModePregame`. It is the skeleton of the "controllable
character": mode state + input + camera per mode. `src/Data/` brings
attributes and smart objects (`SmartObject`, `Attribute`, `TokenStringReplacer`).

### How to consult without copying

1. Find the subsystem (`grep -rn "<term>" src/<Sub>`) and read **the signature and the
   comments**, not the body.
2. Extract the fact: field id, constant, read order, enum.
3. Write our reader from scratch (Python oracle + C++), with an FNV-1a64 digest.
4. Validate against the install — their repo is GOG `1.05.13263.0`; ours is Steam, and
   any version divergence shows up in the sweep, not in reading a single file.

## xoreos

Aurora reimplementation in C++ (GPLv3). **It is not a dumper**: the only binary is the
engine (it needs a GPU/window); there is no headless CLI. Its value is being a **second
independent implementation** whose constants and semantics we can confront.

What it covers / what it does not cover:

| Our reader | xoreos | Value |
|---|---|---|
| ERF/containers | V1.0/1.1/2.0/2.1/2.2/3.0, DAO/DA2 Blowfish, zlib | **High** — per-version layout |
| GFF4/GFF3 | V4.0 + V4.1 (shared string table), 19 field types | **High** |
| `.msh`/`.mmh` | full geometry, **no skin weights** | High for geometry, nil for skinning |
| materials + DDS | MAO (GFF4 and XML), DXT1/3/5, RGB(A)8, RGB5(A1) | Medium-high |
| `.phy` | **absent** (only the extension map) | none |
| `.arl` nav | only `ID/Name/SkydomeModel/StartPointName/LayoutName/RoomList`; **no navmesh** | low |
| `.cut`/`.cub` | **no reader**; 146 `kGFF4Cutscene*` labels (5000–5750) in `gff4fields.h` | medium (field names) |
| GFx/.gfx | partial SWF/GFX reader (30 tags, `DefineShape2/3/4`, AVM1 `DoAction`) | medium |
| resource index | complete: FNV64, layers by priority, `.rim`→ERF | **high** (see pitfall) |

Facts that are worth correcting on our side:

- **Layer priorities** (`dragonage.cpp:210-245`, `game.cpp:105-122`):
  `packages/core` 0; fixed RIMs 450–463; `modules/single player` 500; ERFs in
  `data` +100/+200; **`/patch` `0x40000000|p`**; **`/override` `0x40000000|(p+499)`**;
  texture packs +300; area RIMs 11000/11001-2; room RIMs 12000-12003.
  This answers the open defect "priority 150 tie / patch order": the
  patch is NOT a flat layer with priority 150 — it is `0x40000000 | patch number`,
  and override sits **+499 above** the corresponding patch.
- **GFF3 × GFF4 split confirmed**: ARE is GFF3; ARL/RML/CIF/MOR/VAR/MMH/MSH/MAO/GDA
  are GFF4 (agrees with what we measured).
- **ERF V2.2**: `flags` encodes encryption in bits 4–7 and compression in 29–31;
  the header has `moduleID` and a 16-byte MD5 digest; resList at `0x38`.
- **MAO**: the fallback chain is `mml_tDiffuse` → `mml_tPackedTexture` → `LowLodMap`
  (this is exactly why the hair works with the packed map).
- **GDA**: columns are the CRC32 of the name in lowercase UTF-16LE (`gdafile.cpp:124`) —
  2.205 column names already catalogued there.
- **Scripts**: `engines/dragonage/script/function_tables.h` brings **863 functions**
  (ids 0–862) with name, signature and defaults. It is the table missing for the VM;
  their NCS decoder accepts only `V1.0`.

**Pitfall**: xoreos' "FNV" is **FNV-1**, not FNV-1a
(`hash = hash*prime ^ byte`). Comparing their hashes with our FNV-1a
digests never matches — use it only to cross-check names, never digests.

## nwnxee/unified

It is not a decompilation: it is the NWN:EE plugin platform over **hand-made class
layouts** (`NWNXLib/API/API/*.hpp`, 325 headers) + behavior documentation
(`Plugins/*/README.md`, 364 `NWNX_ON_*` hooks). Same Aurora lineage,
but a 2002–2018 build — the *bytes* do not transfer, the **semantics** do.

Contracts worth copying conceptually:

1. **Object identity**: `OBJECT_INVALID = 0x7F000000`, creature ids in
   `0x7F000001..0x7FFFFFFF`, non-creatures in `0..0x7EFFFFFF`; no RTTI — type tag
   + virtual downcasts (`AsNWSObject`, `AsNWSCreature`); pointer table
   indexed by id with recycling counters.
2. **Event context is object state**, not an argument: `LastAttacker`,
   `LastDamager`, `LastSpeaker` etc. live on the object and the script reads them.
3. **VM**: stack with type tag (`0x03` int, `0x04` float, `0x05` string, `0x06`
   object, `0x10–0x19` structures); engine structures are **opaque** to the VM
   (create/destroy/copy by numeric id); commands by dense table
   `(commandId, nParameters)`; **8 nested contexts**, IP stack of **128**,
   per-execution instruction budget; errors are **negative strrefs** from the TLK.
   A suspended script is serializable (name, IP, stack, owning object).
4. **Action queue**: generic node with `actionId` + **12 (type, value) pairs** + group
   id + interruptible flag; groups allow interrupting a sequence atomically.
5. **Effects are data**: type, **bit-packed** subtype (bits 0–2 duration, 3–5
   power/class), absolute expiration (`calendarDay`+`timeOfDay`), creator, spell,
   level, generic payload; apply/remove by two parallel tables indexed by
   type; persisted in GFF (with the known asymmetry: an `EQUIPPED` effect does not go
   to the TURD and is re-derived from the equipped items).
6. **Clock**: time is (calendar day, time of day) **integers**, not wall clock;
   events scheduled in a single delta/absolute queue, persisted in GFF; day/night is
   a state machine per area; pause is a timer swap, not a flag.
7. **Area**: **separate static collision world** (structure-of-arrays: vertex ranges,
   index ranges, AABBs) — walkability queries by segment
   intersection, independent of A*. Pathfinding at **two levels** (inter-cell graph
   + intra-cell A*), **time-sliced and resumable** (`PlotPath(..., nTimeSlice)`,
   cursor `CNWGridSearchPath`), path smoothed in post-processing, creatures
   as **soft** obstacles (push), not geometry.
8. **Resources**: the key is the pair **(name, type)**; provenance is `RESID{source, fileId,
   tableId, itemId}`; tables in priority order, **first match wins**, with
   override above everything; cache with demand/release under a memory budget.
9. **Save**: fixed list of named sub-structures (`ObjectState`, `ActionQueue`,
   `VarTable`, `EffectList`, `ListenData`, `VisualTransform`, `MaterialOverrides`) —
   it serves as a checklist to avoid losing AI state in the save.

What **does not** transfer: D&D rules (6 s rounds, class/feat tables),
VM command ids from NWN, tilesets, KEY/BIF/hak, ARE+GIT separation and the 22 module
script slots.

Points to **verify** in DAO before assuming: the `0x7F000000` convention, the object type
enum order, the effect `0x7`/`0x38` packing, the VM 8/128 limits.

## fnv_decomp (strategy)

CC0, 2.989 translation units; `build/units.json` (26 MB) is the recipe that ties
each unit to compiler, flags and functions (address, size, symbol, EH, literals).
Closed score: "70.611 of 70.611 in scope, 11.537.067 of 11.537.067 bytes", with the
exclusion list written down.

Practices we adapted (and our equivalent):

| fnv_decomp practice | In our port |
|---|---|
| Per-unit recipe with machine-valid invariants (`units.json`, closed-list flags) | Per-reader manifest (`oracle/manifest.json`): file, corpus sample, FNV-1a digest, counts, order, frozen fields |
| Binary gate: identical bytes at the original address, no judgment | Digest gate: C++ output **identical** to the Python oracle on the frozen sample; no "looks right" |
| `plan` → `shard` → `report` (affected set by include graph, parallel shards, result with base SHA) | Same trio for readers: diff → which sample readers need re-digesting → run in parallel → single verdict |
| Progress with a defended denominator (`functions/bytes`, exclusions written down) | Table per subsystem/format with `artifacts done/total` and `bytes done/total`; exclusions = hard rules (V2.2 DLC, CEG, installers) |
| `staging/` to implement before deciding architecture | `provisional/` layer per format family, with debt on the path and a named generator script |
| Ambiguity as a named axis (`_ob1_variant`, `_rtm_variant`), never a guess | Reader parameterized by axis (version/endianness/DLC variant) and the value that reproduces the digest **is** the finding |
| Provenance with a closed, revocable vocabulary (`// src: TAG 0xADDR`, `GUESS(confidence: low)`) | `// ev: EXE_BYTES | ORACLE_DIGEST | DOC | COMMUNITY_NAME | GUESS(c)` per field; the name `GUESS` never enters a public API/schema |
| Confidence measured with a holdout and lowered on disagreement | Corpus sample not used during development; divergence between oracle/observation lowers confidence, it does not pick a winner |
| "Why not" record + known risks, with counts | Two tables in `PROJECT_STATE` (not modeled and why; risks with blast radius) |
| Legal rules as a test, not prose (per-SHA allow-list, CI rejecting binaries) | A test that verifies the install is unmodified (stat/digest before/after), pre-commit/CI scan rejecting assets/binaries/saves in the repo, corpus as hashes + counts |
| Audited escape hatch for what the check does not prove | "Verified facts" record: fact, evidence, verifier, date, oracle baseline; invalidated when the baseline changes |

**The caveat that decides the adaptation**: the fnv_decomp gate is cheap because the target is
a fixed binary. We do not have a fixed binary — so the "binary" is **our frozen Python
oracle**, and manufacturing it is the first milestone: corpus manifest
(sample → hash), base digest set and **one end-to-end run validated
by hand** against the read-only install. After that §2–§3 hold unchanged.
Skipping this step degrades everything to "run the tests and look at the diff", which is exactly
what the gate was built to eliminate.

## What changes in the plan

1. **Physics: the reader exists; the semantic fields are missing.** `phy_scene.py` already reads the
   GFF4 tree and the PhysX `NXS`/`MESH` payload. What the DAODecomp schema reveals is
   what we do not read yet: collision group (`0x1865`/6245), 10-bit mask
   (`0x17af`–`0x18a1`), `allowEmitterSpawn` (`0x1864`), `fadeable` (`0x186c`) and
   volume (`0x185d`). Add these fields on both sides and use them to filter
   collision by group. Before that, resolve the measured label divergence:
   DAODecomp says 4 = mesh / 5 = heightfield, but in 1,200 base `.phy` there is no
   type 4 and the `6077` payload appears only in type 5.
2. **Materials become semantic.** Read the `.mao` semantics and apply
   `punchthrough`/`hair`/`transparent`/`LowLOD` as engine rules, replacing
   the name heuristics (including the `--interior` filter).
3. **Culling by semantics**, not global: `opaque`/`punchthrough` two-faced
   as the engine declares. It is the right fix for the floor flicker
   (inner faces of stacked slabs) without erasing the floor.
4. **Script VM enters the roadmap** with a verified opcode table, starting with
   `WaitFor`/`WaitUntil`/arrays (DAO extensions) that a standard NWScript VM does not have.
5. **Gameplay by modes** (`Explore` first), instead of a free-camera loop.
6. **Resource precedence settled by engine data**: `/patch` is
   `0x40000000 | patch number` and `/override` is `0x40000000 | (patch + 499)` —
   there is no "tied priority 150". The open defect (7.795 names that would change
   winner) should be re-measured against this rule before any ordering
   change.
7. **VM early, not later**: xoreos' 863 function signatures
   (`function_tables.h`) + the DAODecomp opcode table give an implementable VM
   end to end; the NCS decoder is `V1.0` with an `NCS Vx.y` header.
8. **Verification infrastructure before the next reader** (adaptation of
   fnv_decomp): corpus manifest + base digest set + one end-to-end run
   validated by hand, and **progress with a denominator** per subsystem
   (artifacts and bytes). Without that the gate remains "run pytest and look".
9. **nwnxee gameplay contracts** (object identity, event context
   as state, 12-slot action queue, effects as data, integer calendar/time,
   static collision separate from A*, time-sliced and resumable pathfinding)
   enter as design when `GameModeExplore` starts — with the
   explicit list of points to verify in DAO, not assumed.
