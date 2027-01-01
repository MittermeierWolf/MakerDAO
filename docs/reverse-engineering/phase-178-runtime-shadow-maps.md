# Phase 178 — Retail runtime shadow maps (reverse-engineering record)

Sources: shipped game data read-only from the installation (first line of
`local-paths.md`), the extracted retail shader disassembly captured in
`native/build/scratch/lightsrc/` (see `docs/native/phase-101-lighting-parity.md`),
and DAODecomp at commit `125c6ec0973a1116e72145748bb5d4660ace4280`
(GOG 1.05.13263.0 addresses).

## Engine facts (DAODecomp)

`Renderer::ShadowMaps` (`src/Rendering/ShadowMaps.cpp`,
`include/Renderer/ShadowMaps.h`):

| Fact | Evidence |
| --- | --- |
| Two partitions: near (`ShadowTexture0`) and far (`ShadowTexture1`), created through `FrameBufferEffect::Create(L"ShadowMap effect")` / `FrameBufferStage(L"Binding filters", 11)` (`CreateTargets 0x00454F60`) | ShadowMaps.cpp |
| Each partition target is named `L"ShadowTexture%d"`, created as a render target | CreateTargets |
| Blur stage: `FrameBufferStage(L"Filtering stage", 11)` with two `GaussianBlur` `FrameBufferFilter`s per partition using temporary target `L"ISMTemporaryTarget"` (format = shadow format, size = `s_mapSize`): horizontal (`Decal0` source = partition target, output = temp, semantic `HBlurShadow`) then vertical (`Decal0` source = temp, output = partition target, semantic `VBlurShadow`), both with `fBlurWidth = s_initialBlurWidth` (0.35) and `fWindowWidth`/`fWindowHeight = mapSize` | CreateBlurFilters 0x00454510 |
| Shadow material parameters: `ShadowTexture_Primary` binds the near target, `ShadowTexture_Secondary` binds the far target | Graphics_ProvideMatrixParameter.cpp (`ParamUsageShadowTexturePrimary/Secondary`) |
| Partition light camera is an orthographic projection fitted to each slice's caster bounds; matrix reset writes identity with `m22 = 0` | ResetMatrices 0x00452CB0, ShadowMaps.cpp |

`LightManagerDefault` (`src/Rendering/LightManagerDefault.cpp`):

- `PrepareFrame`: for exterior layouts (`layoutType == 1`) the shadow direction
  is `layout->sunlightDirection`; for interior (`layoutType == 2`) the active
  room's `dynShadowEnabled` gates the map: when `dynShadowDirection.w == 1.0f`
  the direction is `normalize(playerPos - focus.xyz)`, otherwise the direction
  is `NormalizedW(dynShadowDirection)`.
- `SetLightDirection` normalises the direction and applies the light-angle
  clamp: when `acos(dir.z) > 0.6 rad`, the area Z-up direction is set to
  `z = -cos(0.6)` and re-normalised.
- `SetSunOf`: level objects receive `sunlightColor`, moving figures receive
  `sunlightCharacterColor` (`EnvAreaSunlightColorChar`, falling back to the
  level colour); occludable sun groups scale to 0.1 when hidden.

`IRoomLayout` (`src/World/IRoomLayout.cpp`):

- `dynShadowEnabled = ReadByte(EnvRoomDynShadowEnabled) > 0` (field `3055`).
- `dynShadowDirection` comes from `DynamicShadowVectorGame` (float4, field
  `3107`, default `(0, 0, -1, 1)`) when present, else from
  `EnvRoomDynShadowDirection` (float3, field `3054`, default `(0, 0, -1)`,
  stored with `w = 0`).
- Shipped data probe (`hrt201d_0`/`_1.rml`): field `3107` =
  `(-0.33, -0.26384365, -0.90633214, 0)`, other rooms straight down; `_10.rml`
  = `(0, 0, -1, 0)`. `hrt201d.arl` is interior (`EnvAreaChunkIsChunk = 0`).

`IAreaLayout::Load` (`src/World/IAreaLayout.cpp`, `0x005D1290`):

- Field `3122` `EnvAreaChunkIsChunk`: nonzero selects exterior
  `layoutType = 1` (chunk grid), zero selects interior `layoutType = 2`.
- Field `3150` `EnvAreaSunlightDirection`, `3152` `EnvAreaSunlightColor`,
  `3149` `EnvAreaSunlightColorChar` (falls back to `3152`), `3148`
  `EnvAreaSunlightCanBeOccludedChar`.
- Shipped data probe: exterior `lak100d.arl` has `is_chunk = 1`, sunlight
  colour `(0.72, 0.585, 0.369)`, character colour `(0.64, 0.52, 0.328)`,
  direction `(-0.714, -0.336, -0.615)`; `hrt201d.arl` has `is_chunk = 0`.
  With the 0.6 rad clamp, that exterior direction becomes
  `normalize(-0.7136, -0.3357, -0.825) = (-0.626, -0.294, -0.724)`.

`ModelHierarchyReader` (`src/Rendering/ModelHierarchyReader.cpp`,
`ReadMeshBlueprint`):

- `mshh` mesh flags read as bytes: `MMHMeshCastRuntimeShadow` (label `6176`),
  `MMHMeshCastBakedShadow` (`6177`), `MMHMeshReceiveBakedShadow` (`6301`),
  `MMHMeshReceiveRuntimeShadow` (`6304`).
- Shipped data probe: humanoid parts `hf_arm_lgte_0.mmh`, `hf_arm_masg_0.mmh`,
  etc. are `castRuntime=1, receiveRuntime=0` (46/46 sampled submeshes);
  room architecture `fca_master` submeshes are `castRuntime=1, receiveRuntime=1`.

## Retail shader facts (extracted disassembly)

`static1.psh.asm` (Static1, vs/ps_3.0, `static1.psh.fxo`; CTAB names
`smpShadowPartition1`, `smpShadowPartition2`, `g_vShadowData`,
`g_bShaderControlBooleans`):

- Sampler registers: `s7` (`smpShadowPartition1`, primary/near map), `s15`
  (`smpShadowPartition2`, secondary/far map).
- Near partition texture matrix rows `c12..c15`; far partition rows
  `c16..c19`; `c19.w` = near-end minus far-end view-depth split.
- Near-end plane: `c20.xyz` normal, `c20.w` distance; `D = dot(worldPos,
  c20.xyz) + c20.w`; `nearTest = saturate(D * 1e4)` (`c32.y = 1e4`).
- Far partition: 4 taps of the `.r` (depth) channel at offsets
  `0`, `c33.xy`, `c33.zw`, `c34.xy`; each tap contributes 1 when
  `casterDepth >= receiverDepth`; average × `0.25` (`c30.y = 0.25`).
- Near partition: center `.r` compare vs receiver depth; when shadowed uses
  the average of the `.g` coverage channel over 5 taps (`0`, `c33.xy`,
  `c33.zw`, `c34.xy`, `c34.zw`) × `0.2` (`c35.x = 0.2`).
- Offsets (`g_vShadowData` constants `c33/c34`):
  `c33 = (-1.41302438e-3, -5.98593208e-4, 1.41837914e-3, -1.15336082e-3)`,
  `c34 = (-1.41276148e-4, -1.39408302e-3, 5.17439039e-4, 4.40816395e-4)`.
- Split blend: `blend = saturate((split - D) / (0.25 * split))`,
  `farValue = 1 + blend * (farFactor - 1)`; select near when `nearTest > 0`,
  else `farValue`.
- Directional floor: `shadowFactor = max(cascadeValue, 1 - saturate(10 *
  dot(N, -shadowDirection)))` (`c35.y = 10`, `c29.z = 1`).
- Application: the shadow factor multiplies the static-light + sun diffuse
  and specular accumulation only (`mul_pp r2.yzw, r5.xxzw, r2.x` /
  `mul_pp r5.xyz, r6, r2.x`). The room light-map RGB is scaled by
  `0.5 + 0.5 * shadowFactor` (`mov_sat c23.w(=1) * 0.35 + 0.15` then
  `1 + 0.5 * (shadow - 1)`), light-map alpha masks the shadowed light sum;
  ambient (`c4`) and the dynamic light slot are not shadowed.
  - The port adds a small constant depth bias (0.0008 normalized light depth)
  because surfaces that both cast and receive self-shadowed through bilinear
  depth filtering and `R16G16_UNORM` quantisation; the retail shadow material
  state was not decoded for an exact bias value.
- `static1.vsh` passes the lighting-space position used for the matrices.

`TwoPassBlurShadows` (the shadow-map blur shader, disassembly
`native/build/scratch/lightsrc/twopassblurshadows.psh.asm`,
`HorizontalBlurShadows.vsh`, `VerticalBlurShadows.vsh`):

- 7-tap coverage smoothing at offsets `0, ±2, ±3, ±4 × (fBlurWidth /
  windowWidth)` along one axis, coverage squared and normalised by `1/7`
  (`c0.z = 0.142857`); the `.r` depth channel is copied from the center tap
  unchanged. Horizontal then vertical.

`ShadowMaterialBank` retail pair (`shadowvertexshader.vsh` /
`shadowpixelshader.psh`, ps_2_0): caster vertex reads two matrix rows
`c4..c7`; fragment computes a packed depth/coverage value from the caster
position. The port does not need the retail packing: it stores linear
light-space depth in `R16G16_UNORM.r` and coverage in `.g` (clear `(1,1)`,
caster writes `0`).

## Port implementation facts

- `native/src/viewer/lighting.cpp`: room shadow records from RML fields
  `3055/3054/3107`, ARL sunlight (chunked areas), light-angle clamp 0.6 rad in
  area Z-up space, conversion `(x, y, z) -> (x, z, -y)`, focus selection by
  collision room / nearest `_lc` anchor.
- `native/src/render/vulkan.cpp`: two-partition ortho fit to the camera
  frustum slices (cameraNear..`near_end`, `near_end`..`far_end`, default
  7/20 m), R16G16_UNORM targets, D32 depth, 7-tap coverage blur H/V, 4-tap far
  / 5-tap near sampling in `dao_simple.frag`, shadow factor on static+sun
  accumulation and light-map scaling as in `static1.psh`.
- Interior static room geometry is excluded from casting (retail Umbra culls
  the room shell from the light camera outside the ceiling); exterior static
  geometry and all movable actors, doors and props cast. Override with
  `DAO_SHADOW_STATIC_INTERIOR=1`.
