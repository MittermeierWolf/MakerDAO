# Native core — Phase 20: skeleton and skinning (`.mmh`)

## Scope

This phase reads the `.mmh` node hierarchy (the skeleton) and the per-vertex
bone weights/indices from the mesh, preparing for skinning deformation. It does
not yet animate or deform the mesh; the readers only extract and validate the data, in
Python/C++ lockstep.

## Fix: sub-mesh binding by `6006`

The previous reader linked the `.msh` chunk to the `mshh` by the `6000` field, but `6000`
is the name of the mesh *group* (e.g. `Mesh1`), not the chunk name. The field that
matches the chunk name is `6006` (e.g. `C_CHICKEN_Mesh1`). For static
single-sub-mesh models the two were equal, so the error went unnoticed;
in models with several sub-meshes (e.g. `c_dog_0` with `C_DOG_Mesh1`/`C_DOG_Mesh2`
and materials `C_DOGa`/`cn_eye_doga`) the material and bone palette were
bound to the wrong chunk.

`ModelSubmesh` now carries `name` (`6006`), `group` (`6000`), `material`
(`6001`), `suffix` (`6004`), and `bone_palette` (`6255`); the binding uses `6006`.

## Skeleton

`read_skeleton`/`parse_skeleton` extracts the node tree in depth-first order:

- `node` (template 33): name `6000`, bone index `6254` (`-1` = no bone);
- translation `trsl` `6047` (vector4f xyz) and rotation `rota` `6048`
  (quaternion xyzw), as generic children of the node;
- `parent_index` is the index of the parent node in the traversal (root = `-1`).

The `.mmh` top (field `6256`) gives the bone count. Models such as
`c_chicken` have 17 bones but only 15 nodes with `bone_index >= 0`: bones `4` and
`8` (fingers) exist in the count and in the palette but have no node of their own —
deformation will have to treat them as bones with an implicit transform (identity
relative to the parent). This is recorded as an observation, not resolved here.

## Skinning

The vertex declaration of skinned meshes has two extra elements:

- `blend_weight` (usage `1`, `float16_4`, offset 36) — up to 4 weights;
- `blend_indices` (usage `2`, `short4`, offset 44) — up to 4 indices.

`read_skin_data` decodes these elements per vertex. The indices are
*raw*: they index the sub-mesh's `bone_palette` (`6255`), which maps to the
skeleton's bone indices (`palette_for(chunk_name)`). Example from `c_chicken`:
palette `[9, 11, 10, 14, 15, 12, 13, 16, 0, 2, 1, 5, 3, 4, 8, 6, 7]`, so a
vertex with blend index `0` uses bone `9` (Spine01).

## Validation

- Suite: 215 Python tests + 21 native executables (new skin data
  and empty skeleton tests in `model`), all green.
- Comparator `native/tools/compare_skeleton.py` (Python × C++, skeleton and
  skin digests per `(container, entry)`, skipping V2.2/empty hierarchies):
  200 models, 0 failures. The existing model comparator
  (`compare_model.py`) also remains at 0 failures after the binding fix.

## Files

- `src/dao_port/model.py`, `tests/test_model.py`
- `native/include/dao/world/model.hpp`, `native/src/world/model.cpp`,
  `native/tests/model_tests.cpp`
- `native/tools/dao-skeleton.cpp`, `native/tools/compare_skeleton.py`

## Deformation (linear blend skinning)

`skinning.py` / `skinning.hpp` compose the bind pose and deform the vertices:

1. **Bind pose per node** — `trsl`/`rota` become a local pose (rotation ``quat →
   matrix`` followed by the translation) and `world = parent_world * local`, descending the
   tree (the nodes already come in depth-first order, parent before child).
2. **Pose per bone** — `bone → world` through the node whose `6254` is that bone. Bones
   without a node of their own (fingers `4`/`8` of `c_chicken`) inherit the pose of the lowest-index
   bone with a node (`4→3`, `8→7`), the same "nearest retained ancestor" fold
   as the engine. Verified: the vertices of each bone sit on the bone position,
   with left/right symmetry (equal distances for `1`/`5`, `2`/`6`,
   `3`/`7`), which confirms that the vertex space is the bind space.
3. **Skin matrix** — `pose_world(bone) * inverse(bind_world(bone))`; identity
   at the bind pose, so the deformation reproduces the mesh (max error `2e-4`, from the
   `float16` weight sum ≈ `1.0005`).
4. **Deformation** — `v' = Σ wᵢ · Mᵢ · v`, accumulated in `double` and written as
   `float32`, reusing the `physics::Pose` convention (3x4, `float32` output) for
   exact Python/C++ parity.

Poses are `physics::Pose` (3x4 row-major, rigid rotation + translation), so the
inverse is `Rᵀ` with translation `-Rᵀt`. A deterministic test pose
(`demo_pose_local`) rotates each node around `Z` by `0.05·index` rad — it returns
**local** poses, and the caller must compose with `node_world_poses` before deforming
(an initial mistake passed the locals as if they were world poses and broke parity).

## Deformation validation

- `tests/test_skinning.py` (7 tests): pose inverse, tree composition,
  identity at bind, 90° rotation around Z (vertex `(2,0,0)` → `(0,2,0)`),
  inheritance of a bone without a node, demo pose, digest determinism.
- `native/tests/skinning_tests.cpp` covers the same cases in C++.
- `native/tools/compare_skinning.py` (Python × C++ per `(container, entry)`,
  FNV-1a64 digest over names, counts, and deformed positions in bind + demo):
  **300 models, 0 failures**, skipping V2.2 (215), static models without bones
  (3,025), and unresolved meshes (4).
- `dao-view --pose bind|demo`: bind reproduces the render without skin; demo
  deforms `c_chicken` (tall silhouette → open), proving the deformation in
  presentation. The reference render of `plc_dwarfcrown` (static) remains
  identical.

## Deformation files

- `src/dao_port/skinning.py`, `tests/test_skinning.py`
- `native/include/dao/world/skinning.hpp`, `native/src/world/skinning.cpp`,
  `native/tests/skinning_tests.cpp`
- `native/tools/dao-skin.cpp`, `native/tools/compare_skinning.py`
- `native/tools/dao-view.cpp` (`--pose bind|demo`)
