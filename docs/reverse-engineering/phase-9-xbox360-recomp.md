# Phase 9 — facts from the Xbox 360 recomp

## Source

`https://github.com/96dot/Dragon-Age-Origins-Recomp` — static recompilation of the Xbox
360 version of Dragon Age: Origins for x86-64 Windows, using XenonRecomp to translate
PowerPC into C++ and Xenia's D3D12 renderer.

The repository is MIT, contains neither game code nor game data (`game/`, `ppc/`,
`analysis/`, DLC, title updates and dumps stay outside git) and is not reusable as the PC
port's runtime: it executes the console binary. The value for this project lies in the
**format and engine-behavior facts** that the mod converter and the hooks reveal.

Nothing was copied from the repository. The sections below record facts and were
cross-checked against the PC installation and against this project's readers.

## Confirmed PC formats

### GFF V4.0

- 28-byte header: `GFF V4.0` (8), platform (4), type (4), type version (4), template
  count at `0x14` and `data_offset` at `0x18`.
- The PC platform is `PC  `; the Xbox 360 one is `X360`. The port only needs `PC  ` and
  little-endian, but the field exists and must be validated.
- Strings are `u32` + **UTF-16LE** units. The native reader already did this.
- Talk string is `(talk table id, string ref)`; `ref` `0` or `0xFFFFFFFF` means no
  inline string.
- The `generic` field is `(typeAndFlags, ref)`; `ref` is relative to `data_offset`.
- A `u8` list is packed: count + bytes.
- The engine looks up fields **by label** and uses a default value when the field is
  missing. Extra or missing fields are safe; this confirms the label-driven reading used
  by the port.
- Inline structs with `vec4`/`quat`/`color`/`matrix` (direct or nested up to 16 levels)
  align to 16 bytes; the others to 4. This matters for writing files, not for reading.

### PC ERF/RIM

- V2.0 and V2.2 have the signature in **UTF-16LE** (`E\0R\0F\0...`), the count at
  `0x10` and the entries at `0x20` (V2.0) or `0x38` (V2.2).
- V2.0 entry: 72 bytes — 32-character UTF-16 name (64 bytes), offset at `+64`, stored
  size at `+68`.
- V2.2 entry: 76 bytes — the same fields plus the uncompressed size at `+72`.
- V2.2 flags at `0x20`: encryption field at `(flags >> 4) & 0xF` and compression in
  bit 29.
- V2.1 is ASCII (`ERF V2.1`), 44-byte entries and a 32-byte name. The repository treats
  it as a console format, but the PC installation also uses it in the environment RIMs of
  `Addins/dao_prc_str` and `Addins/dao_prc_gib`.
- PC compression can be normal zlib, raw deflate, or BioWare's zlib (one byte followed by
  raw deflate). The native reader today only inflates zlib detected by `0x78`; the
  BioWare variant is left for when there is a real file that uses it.

The native reader `native/src/content/container.cpp` already used exactly these layouts
(`0x20`/72/64, `0x20`/44/32, `0x38`/76/64), which is an independent confirmation.

### V2.2 encryption

In the installation, **all 346 V2.2 containers have flags `0x21`**: encryption field
`2`, no compression. All of them are under `Addins/` and the payloads do not begin with a
readable signature. This explains the 52 `.are` files in `designerareas.erf` that the
area reader does not open: they are encrypted DLC content, not zlib. The repository also
refuses these files ("it's encrypted (downloadable content)") and does not bring the key.

### Meshes and models

Mesh labels (GFF V4.0, type `MESH`), used on both PC and console:

| Label | Field |
|---|---|
| 8021 | chunks (list of structs) |
| 8022 | vertex data (list of bytes) |
| 8023 | index data (list of bytes) |
| 8000 | vertex size |
| 8001 | vertex count |
| 8002 | index count |
| 8006 | vertex offset |
| 8009 | index start |
| 8025 | declaration (list of structs) |
| 8026 | decl stream |
| 8027 | decl offset |
| 8028 | decl type |
| 8029 | decl usage |
| 8030 | decl method |
| 8031 | decl usage index |
| 8035 | x360-only |

- End of declaration: `stream = 0xFFFFFFFF` (`D3DDECL_END`).
- Declaration types follow `D3DDECLTYPE` (0–16): `F1/F2/F3/F4`, `COLOR`, `UB4`,
  `S2/S4`, `UB4N`, `S2N/S4N`, `US2N/US4N`, `UDEC3`, `DEC3N`, `H2/H4`.
- Usages follow `D3DDECLUSAGE`: 0 position, 1 blend weight, 2 blend indices, 3 normal,
  5 texcoord, 6 tangent, 7 binormal, 10 vertex color.
- On the console, each chunk starts at a multiple of 16 bytes, the end of the last vertex
  block is aligned to 16 (16 integers if already aligned) and the indices are aligned to
  32. These are write details of the console format; the PC does not need the byte swap.

Model labels (`.mmh`):

| Label | Field |
|---|---|
| 6000 | node name |
| 6005 | mesh name |
| 6254 | bone index |
| 6255 | bone palette (list of `u32`) |
| 6256 | bone count |

- `0xFFFFFFFF` in `bone index` means "no bone".
- The hierarchy is a tree of nested structs; it is what produces the depth 37 observed in
  the `.phy` files of `modelhierarchies.erf`.
- The PC has 104 bones in the playable-race models; the console has 92 (36 in the distant
  models). The palette order is preserved and the bones are matched by name.
- The ring and little fingers, on the console, use the middle finger's joints; distant
  models bend joints omitted in the nearest retained ancestor.

### Animation curves (`CURV`)

- On the PC, `CURV` stores keyframes in a list of `VERT` structs (5370 time, 5371 value)
  and tangents in a list of `TRAN` structs (5380 type).
- On the console, the same data becomes a single list of floats (5354): `0`, then
  time/value pairs.
- All 13,853 dialog curves analyzed by the recompiler have straight tangents (`TRAN`
  type 1, no control points). The PC port must preserve the PC form; the fact serves to
  interpret the two variants.

### Textures and materials

- PC textures are `.dds`: DXT1/DXT3/DXT5, ATI2/BC5U (DXN), and uncompressed 8/16/24/32-bit
  formats.
- PC normal maps are DXT5 with X in the alpha; the recompiler converts them to DXN.
- Materials are `.mao` (XML) and name the textures in `<Texture ResName=...>`.
- Menus use Scaleform Flash 8 / ActionScript 2 (`.gfx`) inside ERF. The `CFX` length field
  can be smaller than the real one; inflate without trusting it.
- Menu atlases use `atl_<name>_dat.xml` and pages `atl_<name>_00.dds`.

### Saves and scripts

- On the console, the save name is `0x<crc32 of the character name in UTF-16BE>`. The PC
  scheme still needs to be confirmed in the local saves.
- `.ncs` has the same format in both versions, but a PC script can call engine functions
  newer than the console's.

## Engine behavior

- `packages/core/override` is opened and listed even when it does not exist. The port
  already treats `override` as a layer; this confirms that the layer is valid even without
  the directory in the installation.
- In the recomp's VFS, mod overlays are applied **before** the disk, from highest to
  lowest priority, and `packages/core/override` is one of those overlays. This confirms
  `override` above the base content, but it is the host VFS, not the engine's internal
  search order.
- The recomp's game file indexer reads `packages/core/data` first and then each
  `modules/<module>/data`, keeping the first name found. It is a hint that core wins ties
  with modules, but it is not proof of the engine order: the indexer exists for the mod
  converter and ignores `Addins`.
- Path resolution is case-insensitive per component, as already observed in the port.
- The game files are ERF V2.0; V2.2 is the PC DLC format (and the recomp refuses its
  encryption field). V2.1 ASCII appears in the environment RIMs of some Addins.
- The engine has its own "no occlusion queries" path (a flag byte that makes the queries
  report full visibility). Useful if the native renderer has problems with queries.
- The presentation interval (`frontbuffer | interval << 8`) controls the 30 fps lock; the
  game reads the interval, not the vblank counters, for the logic.
- Engine options are registered in a `(group, name, &field)` table with diff-based
  application on commit. It is the model to imitate for graphics options.
- The game keeps its own list of `override` files; any file served there needs its parent
  folders to be resolvable and listable.

## What does not apply to the PC port

- Addresses, hooks and switch tables of the console binary.
- XEX, STFS, XMA, Xenos tiling, `.xds` and the 52-byte trailer.
- DLC license mask of `XamContentCreateEx`.
- Conversion of PC mods to 360 (the port loads the PC formats directly).
- Xenia's D3D12 renderer: the port will have its own renderer.

## Next

1. Confirm the mesh/model labels and the `CURV` curves in the PC files before writing the
   corresponding readers.
2. Use the `(group, name, &field)` table as a reference for the runtime options, not as
   code to port.
3. Keep V2.2 encryption documented as a DLC content blocker; do not try to break it.
4. When accepting mods, apply the recomp reader's defenses: a depth limit of 64 and a
   memory budget proportional to the file size, so that shared references do not blow up
   consumption.
