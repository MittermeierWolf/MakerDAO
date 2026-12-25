# Native core — Phase 19: first rendered scene

## Scope

This phase closes the first renderable path end to end: load a
model (`.mmh` + `.msh`), build vertices and indices, resolve the material
(`.mao`) and the `.dds` texture, and draw with an SDL2 backend. The runtime
(`dao-runtime`) stays headless; presentation lives in a separate binary,
`dao-view`, the only one linked against SDL2.

No payload is modified; the readers only read. Offscreen rendering
(`--offscreen`) needs no display and serves as a deterministic reference.

## New format readers

Three formats enter Python/C++ lockstep (oracle in `src/dao_port/`,
core in `native/`):

- `.mao` (material, XML): `MaterialObject` with `<Material Name>` (shader),
  `<DefaultSemantic Name>`, `<Texture Name ResName>`, and scalar/vector
  parameters. The C++ reader ignores the UTF-8 BOM (present in
  `arial12.mao`), as does the oracle's ElementTree. `mml_tDiffuse` is the
  texture binding used by the scene.
- `.dds` (texture): DDS header + decoding of the top mip to RGBA8.
  Formats observed in the installation: DXT1 (BC1), DXT3 (BC2), DXT5 (BC3), and
  uncompressed 16/32-bit (A4R4G4B4 and A8R8G8B8, lightmaps/atlases). Decoding
  was validated byte by byte against Pillow on DXT1, DXT5, and
  ARGB4444/8888.
- `.mmh` (model hierarchy, `MMH V0.1`): top `6000` (name), `6005`
  (mesh reference), and `6256` (bone count); generic tree `6999`
  with `mshh` nodes linking sub-mesh (`6000`) to material (`6001`, without
  extension) and bone palette (`6255`). Empty hierarchies (LODs `_ll`/`_lc`
  without their own mesh) and missing mesh references are skipped, not errors.

## Geometry assembly

`build_render_model` decodes each mesh chunk into interleaved vertices
(position/normal/texcoord in float32) and indices, linking each chunk to the
material by name (case-insensitive). D3D element decoding covers the observed
types (float3, float16_2/4) and the other declared ones (D3DCOLOR, ubyte4(n),
short2/4(n), ushort2n/4n, udec3, dec3n); the half→float conversion is exact
IEEE 754, so the vertex digests match the oracle byte for byte.

The FNV-1a 64 digest covers name, mesh reference, sub-meshes, material,
vertices, and assembled indices.

## `dao-view` renderer (SDL2)

`native/tools/dao-view.cpp` loads a model by name base, resolves
`.mmh`/`.msh`/`.mao`/`.dds` through the resource index, rasterizes with a
software z-buffer, perspective projection, nearest-neighbour sampling, and a
frontal light (`0.25 + 0.75 · max(0, n·z)`), and writes a BMP (`--offscreen`)
or opens an interactive window (arrow keys rotate the camera, ESC exits).

## Validation

- Suite: 206 Python tests + 20 native executables (new: `dds`, `material`,
  `model`), all green.
- Comparators `native/tools/compare_{dds,material,model}.py` (Python × C++,
  digests per `(container, entry)`, skipping V2.2): 200 textures, 300
  materials, and 200 models identical, 0 failures.
- Real scene: `plc_dwarfcrown` (1 chunk, 2,830 vertices, 2,172 triangles,
  material `Prop.mat`, diffuse `pn_crown_01d.dds` DXT5 512×512) rendered to a
  512×512 BMP with 85,364 model pixels; `w_gax_ga01a_0` (916 vertices)
  also renders.
- Headless reference check: the reference render (256×256, 21,340 model pixels)
  is a local artifact generated from the user's installation, never committed
  (see Repository principles in `docs/development.md`); default path
  `native/build/scratch/plc_dwarfcrown_256.bmp`. The
  `native/tools/render_scene.py` script re-renders the same model offscreen (no
  window/display) and compares byte by byte against that reference, exiting 0 only on
  equality; `--write-reference` captures the local baseline once. Rendering is
  deterministic.

## Files

- `src/dao_port/{material,dds,model}.py`, `tests/test_{material,dds,model}.py`
- `native/include/dao/world/{material,model}.hpp`,
  `native/include/dao/render/dds.hpp`
- `native/src/world/{material,model}.cpp`, `native/src/render/dds.cpp`
- `native/tools/dao-{material,dds,model,view}.cpp`
- `native/tools/compare_{material,dds,model}.py`
