# Phase 1 — Executable identity and initial analysis

Analysis date: 2026-11-16

## Artifact

```text
/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition/bin_ship/DAOrigins.exe
```

Observed identity:

| Field | Value |
|---|---|
| SHA-256 | `400c2c9e97bb1a534121553be66f202429ef6f7320c93c86f9b7a491864647bd` |
| Format | PE32 |
| Architecture | x86 / 32-bit |
| Size | 10.594.144 bytes |
| Image base | `0x00400000` |
| Entry point RVA | `0x009ED2EE` |
| Entry point virtual | `0x00DED2EE` |
| Observed sections | 8 in the Ghidra load |

The PE timestamp is 2 November 2011. By itself it does not prove that the
build is v1.05; that confirmation still has to be made with the patch files
and the installation metadata.

## Environment

| Component | Version/location |
|---|---|
| REA | 6.9.0 |
| Provider | Ghidra 12.2 |
| Java | Eclipse Temurin 25.0.5, 64-bit |
| Host | Linux x86_64 |

Ghidra was obtained from the official release and verified against the published
SHA-256:

```text
2c2cd776db3c1f6a097ba418922378ac3649cadd5e844a6f5f088ae628a7be67
```

The JDK was verified against the SHA-256 of the Temurin package used:

```text
68982529869257d0ee6b824ec5aa270ff8b118bb438670da0b97ebdab178d7fb
```

## Ghidra/REA inventory

Auto-analysis finished and REA reported:

- 538 procedures in the provider inventory;
- 11.530 strings defined by Ghidra;
- segments `Headers`, `.text`, `.rdata`, `.data`, `.tls`, `.rsrc`, `.reloc`
  and `.bind`;
- observed image base: `0x00400000`;
- reference to `DragonAge.pdb`, GUID
  `c71bab02-eb89-4dab-9cc4-8bd397ffd23e`, age `1`, with unknown load
  state.

The procedure inventory must not be interpreted as proof that every existing
procedure was discovered. REA itself classifies discovery coverage as unknown.

## Entry point

The address `0x00DED2EE` was located by searching for the Ghidra procedure
`entry`. The analysis returned:

- 247 basic blocks;
- 6.107 bytes of body in eight non-contiguous ranges;
- 1 observed caller;
- 3 resolved callees:
  - `0x00DED005` — `FUN_00ded005`;
  - `0x00DED201` — `FUN_00ded201`;
  - `0x00DED267` — `FUN_00ded267`;
- 66 calls with no resolved destination;
- 1.025 observed outgoing references;
- pseudocode available, but not equivalent to the original source code.

### Initial interpretation

The entry point does not appear to be the game's main loop directly. The
decompiled pseudocode shows characteristics of a bootstrap/loader:

- copying and transformation of embedded data;
- internal validations;
- executable memory allocation;
- validation of the `MZ`/`PE` signature of a loaded image;
- copying of the image sections;
- relocation application;
- import resolution;
- selection of an indirect initialization function;
- creation of shared state and error signalling.

This interpretation is an inference based on the pseudocode and the observed
calls. It is not yet a definitive identification of the gameplay module.

The next target must be to determine which address the loader calls after
preparing the image, and to correlate it with the exported modules and with
resource loading.

## Subsystems confirmed by string/import evidence

The first string pass confirms integration surfaces for:

- Direct3D 9, including `Direct3DCreate9`;
- FMOD event/audio runtime, including version checks, event groups, callbacks,
  3D attributes and memory statistics;
- PhysX through `PhysXLoader.dll`;
- SpeedTree runtime, including geometry, wind, LOD and collision interfaces;
- Umbra, including camera, cells, visibility resolution and occlusion queries;
- Dragon Age engine services such as `WorkerThread`, `FileIO`, `Streaming`,
  `Render` and `Update`;
- GUI messages for inventory, journal, character generation, crafting,
  containers, quests, codex and stores;
- `DragonAge.ini`, talk tables, voice language and add-in XML configuration.

This establishes integration surfaces, not runtime call order. A string or
import match alone does not prove that a subsystem is initialized on every
execution path.

## Bootstrap subfunctions

The three subfunctions resolved directly by the entry point were analyzed:

| Address | Ghidra name | Approximate pseudocode size | Basic blocks | Observation |
|---|---|---:|---:|---|
| `0x00DED005` | `FUN_00ded005` | 2.796 units | 41 | auxiliary routine with resolved internal flow |
| `0x00DED201` | `FUN_00ded201` | 419 units | 5 | short auxiliary routine |
| `0x00DED267` | `FUN_00ded267` | 468 units | 12 | short auxiliary routine |

The names above are automatic Ghidra names, not original names.

## REA evidence

The evidence remains in the current REA session:

- overview: `ev_85a7d6edb555a322b44281d59a43fbb1cf9e1f8a4f2d1e1d02fc7b87e28ceb5b`
- entry point search: `ev_3b5447f107a7ac847f3d5854e8fe46d8fa9e4f3382d46a05ea234a08d100b254`
- entry point analysis: `ev_009edd462f7f667236e9bb972ae16dcf2fb67d2c705cf7b2befc214beb71261f`
- entry point callees: `ev_ea9082f0832cec07e9f9a2308be76348259046cf0d647266152ccff345351cfc`

The full evidence is not stored in Git, to avoid placing pseudocode or data
derived from the proprietary executable in the repository.

## Limitations and next targets

It was not yet possible to state:

- which function corresponds to the engine's logical `main`;
- which module contains the main cycle;
- which functions initialize Direct3D, FMOD, PhysX, SpeedTree, Umbra and Bink;
- which routines implement the resource system;
- where the long-lived allocators and caches are;
- whether the corresponding PDB is available and can be used legally;
- which parts of the logic live in external DLLs.

Recommended next investigation:

1. follow the indirect destinations and the image loaded by the bootstrap;
2. map the functions that reference the Direct3D, FMOD and PhysX imports;
3. analyze the `GThread`, `GSysFile`, `GBufferedFile`, `GImage`,
   `GMatrix2D` and `GColor` exports;
4. search for strings related to configuration, resources, modules, saves and
   initialization;
5. produce a subsystem map before writing the port runtime.

String-search Evidence IDs for this pass:

- Direct3D 9: `ev_d5bd744ac506bc776fcd1a03f7b75271788e8cc82240983896269d170e298379`
- FMOD: `ev_67c7063ce5cde4c1d8dc75098ce8fd4d7340481ee0811d093345f3bb2ce0d4ff`
- PhysX: `ev_7eca8fed8cd48b7cd877142217ab5f12fd18a680590e6ca60136c8539c623290`
- SpeedTree: `ev_a165436148f9a05f307c0a26e3f8adef51cef3579ffbd6c69848bc16816d7b12`
- Umbra: `ev_31cc39d32cb04a73ba7b9d63818e4e93640e9c9098c4b040186cb9ebf26b1afe`
- Dragon Age engine/GUI: `ev_7f95d71ac25d1bb4552864c290e40217ebbb37e63608525d890b930a4ef44551`
