# Phase 21 — Cross-check against the Xbox 360 recomp

## Source

Locally generated static recompilation build of Dragon Age: Origins (Xbox 360):

    ~/.local/share/DAORecomp/prefix/drive_c/users/steamuser/AppData/Local/DAORecomp-build/

It contains (a) the *runtime* and the tools of the 96dot/Dragon-Age-Origins-Recomp project
(MIT) in `DAORecomp/`, and (b) the engine code regenerated from the disk's `default.xex`
in `ppc/` (255 MB) and `ppc_tu6/`. The code in `ppc/` is an instruction-by-instruction
translation (registers `ctx.rN`), therefore unreadable for high-level semantics; the
practical value lies in the readable converters of `DAORecomp/mods/convert/` and in the
headers, which are an **independent implementation of the same PC formats** that this port
reads.

License: the *tooling* is MIT; the generated code in `ppc/` derives from the BioWare/EA
executable and is **not** MIT. Use here is read-only, as an oracle of facts; nothing is
copied to `src/`/`native/`. Facts observed in this phase:

## GFF V4.0 — confirmed (`DAORecomp/mods/convert/gff.h`)

Header `"GFF V4.0"`, platform `"PC  "` (360 = `"X360"`), file type, type version, struct
count, data offset. 16-byte templates (fourcc, field count, field table offset, size);
12-byte fields (label, `type | flags << 16`, offset). Strings are length + UTF-16 units;
references and lists are offsets from `dataOffset` (lists start with a count); `-1` is
null.

Flags: `kList = 0x8000`, `kStruct = 0x4000`, `kRef = 0x2000`. Types:
`0..9` u8/i8/u16/i16/u32/i32/u64/i64/f32/f64, `10` vec3, `12` vec4, `13` quat,
`14` string, `15` color, `16` matrix, `17` tlk, `0xFFFF` generic. When `flags` has
`kStruct`, the `type` field is a **struct id** (template index).

All of this matches `src/dao_port/gff4.py` and `native/src/gff4/gff4.cpp`
(including `type` = struct id and the single list indirection `0x2000` fixed in
phase 18). Additional fact (only matters for *writing*): struct alignment is 16 if it
contains 16-byte values (directly or in inline structs), otherwise 4.

## `.msh` meshes — confirmed (`DAORecomp/mods/convert/mesh.h`)

PC: positions and texcoords as float/half; normals, tangents and weights in half/float.
The 360 version packs normals/tangents/weights into `UB4N` ([-1,1]) and bone indices into
`UB4`, and is big-endian. Since this port targets the PC, the vertex decoder
(`float16_2`/`float16_4`, `short4` for blend indices) is correct; the packed formats are
360-only.

## `.mmh` skeleton — confirmed (`DAORecomp/mods/convert/skeleton.cpp`)

Fields: `kName = 6000`, `kMeshName = 6005`, `kBoneIndex = 6254`, `kBonePalette = 6255`,
`kBoneCount = 6256`; `kNoBone = 0xFFFFFFFF` (in the Python/C++ reader this is read as
signed `-1`). Nodes are traversed recursively through `fields` + `items`; the palette
(`6255`) is a list of bone indices that the vertices index; the node's bone index
(`6254`) and the palette reference the same bone space. This validates phase 20
(`read_skeleton`/`read_skin_data`) field by field.

Hierarchy detail: to remap bones between PC↔360 rigs, the converter uses the **nearest
ancestor that is a bone** (skips nodes without `6254`). For composing the *bind pose*
this should not be used directly: nodes without a bone (e.g. `GOB`, `GOD`) still have a
transform (the `GOD` of `c_chicken` has a `rota` of 180°), so a bone's world transform
composes along the whole tree path. The reader stores the immediate tree parent (correct
for composition); the deformation stage must compose the whole tree and only then index
by bone.

Note on "node-less" bones: the converter records that bones the console rig omits remain
as *transform nodes without an index*. The reverse case — a palette referencing a bone
(e.g. fingers `4`/`8` of `c_chicken`) without its own node — remains an open observation
for deformation.

## `.dds` textures — confirmed (`DAORecomp/mods/convert/texture.h`)

DXT1/3/5 and BC5 (DXN) keep the blocks; A8R8G8B8, X8R8G8B8, A4R4G4B4 and L8 keep the
texels; other uncompressed formats become A8R8G8B8. It reads the old header and the DX10
(DXGI) one. The oracle reads DXT1/3/5 + uncompressed 16/32 bits and was validated byte by
byte against Pillow. Sample of 500 `.dds` from the installation: only `DXT1`, `DXT5` and
the uncompressed ones; **none with a DX10 header**, so the lack of that support is not a
gap for the PC. PC normal maps are DXT5 with X in the alpha (already recorded in phase 9).

## ERF containers — confirmed (`DAORecomp/ui/erf.h`)

Game files: ERF **V2.1** (`packages/*/data/*.erf`), fixed 32-byte ASCII names, internal
zlib data. PC files: **V2.0** (mods and script files) and **V2.2** (PC DLC, possibly
compressed), with UTF-16 names. This matches this port's container reader
(V2.0/V2.1/V2.2) and the classification of V2.2 as DLC.

## Search precedence — `packages/core/data` beats `modules/<m>`

`DAORecomp/mods/game_files.cpp` builds the game name index for the mod converter and
documents the order:

    // The core's first: where a name is in both, it's read from there.
    std::vector<fs::path> folders = { gameRoot / "packages" / "core" / "data" };
    for (const auto& module : fs::directory_iterator(gameRoot / "modules", ec))
        folders.push_back(module.path() / "data");

and inserts each name with `names_.emplace(Lower(name), archive)` — `emplace` does **not**
overwrite an existing key, so the **first** occurrence wins. Result: for a name present in
`packages/core/data` and in `modules/<module>/data`, the one in `packages/core/data` wins;
among modules, the directory iteration order wins.

This **corroborates** the inference recorded in `PROJECT_STATE.md` (that the 360 recomp's
indexer prefers `packages/core/data` over `modules/<module>/data`). It is an independent
implementation, by the recomp's author, with a comment stating it mirrors the game's
behavior; it is not the engine code itself. It does not cover the precedence between
`packages/core/textures`, `Addins/*` and layers/`Priority`, which remain inferred.

## What this build does NOT answer

Engine-level semantics that depend on search/mount order — full precedence between
containers, module/Addins activation order, talk table merge order and base/`_f` choice.
The core-vs-module precedence was corroborated (above), but the rest is in the recompiled
`ppc/` code, which is instruction-by-instruction and without names (`sub_XXXXXXXX`), and
the host VFS (`DAORecomp/files.cpp`) only serves paths, it does not decide precedence.
Confirming the other hypotheses would require runtime observation (running the recomp and
instrumenting it) or reading `ppc` — outside the scope of this static check.

## Conclusion

This port's GFF4, mesh, skeleton/skinning and DDS readers match, field by field, an
independent implementation of the same formats. No reader correction was needed. The
search-order hypotheses remain open and depend on runtime observation.
