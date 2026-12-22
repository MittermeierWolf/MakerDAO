# Phase 30 — Humanoid body assembly (parts)

## Observed fact

Humanoid rows of `apr_base.gda` (`Human`, `Dwarf`, …) have an empty `10010`:
there is no single mesh. The body is a base + one mesh per equipped piece.

Chain verified in `gen00fl_leliana.utc` (Gender 2) and `gen00fl_oghren.utc`:

1. `Equip_ItemList[].TemplateResRef` — e.g. `gen_im_cth_cha_a00`,
   `gen_im_arm_bot_lgt_ltr`.
2. `.uti`: `BaseItem` (38 clothing, 1 boots light, 32 gloves …) and
   `ModelVariation` (14, 9 …).
3. Variation table: `ModelVariation` → `(slot, code, suffix)` in columns
   `10007`/`10008`/`10009` (row name in `10006`).
   `clothing_variation` row 14 = `Robe, Chantry` → `rob`/`cha`/`a`.
4. Mesh: `<hm|hf>_<slot>_<code><suffix>_<n>.mmh`, `n ∈ {0,2,3}`.
   `rob`+`cha`+`a` → `hf_rob_chaa_{0,2,3}.mmh`;
   `boo`+`lgt`+`a` → `hf_boo_lgta_{0,2,3}.mmh`.

`bodyparts.gda` is the slot table (`0 Torso arm`, `1 Head hed`, `3 Helmet hlm`,
`4 Gloves glv`, `5 Boots boo`, …), not the piece list.

## Table selection

The table comes from the item tag itself (`gen_im_arm_bot_lgt_ltr`):
`arm` + slot (`bot`) + quality (`lgt`) → `boots_light_variation.gda`.
`cth` → `clothing_variation.gda`. The requested quality is tried first and the
other qualities of the same family afterwards (tolerance for tags outside the pattern).

## Result

- `src/dao_port/body_parts.py`: `VariationTables` (cache per table),
  `table_candidates()`, `assemble_equipment()`; `ActorBinding.parts`.
- Leliana: 2 pieces / 6 meshes (`hf_rob_chaa`, `hf_boo_lgta`).
  Oghren: 3 pieces / 9 meshes (`hm_boo_hvyd`, `hm_arm_hvyd`, `hm_glv_hvyd`).
- Sweep of 120 `.cut`: **318 `part-model` actors assembled, 4.503 meshes**
  (2.073 from equipment alone; the rest come from head and naked pieces).

## Base, head and discovered slots

- **Head**: the `apr_base` row carries `10050` (`HED_DCPa`); the mesh is
  `{hm|hf}_hed_` + `dcp` + `a` → `hf_hed_dcpa_{0,2,3}.mmh`. Verified on
  Leliana and Oghren.
- **Base body (nude)**: `naked_variation.gda` has 3 rows (`arm`/`glv`/`boo`,
  code `nud`, suffix `a`) → `hf_arm_nuda`, `hf_glv_nuda`, `hf_boo_nuda`. The
  assembly fills with the naked piece **only** the slot without an equipped piece.
- **Hair**: not resolved. `HeadMorph` points to a `.mor`, which only carries
  the facial morph (name, expressions, beard) — there is no hair id in the `.utc`.
  `human_hair.gda`/`elf_hair.gda`/`dwarf_hair.gda` exist, but the key comes from the
  saved character/chargen, unknown here.

## Recorded uncertainties

- Hair and facial morph are not included; an actor ends up with a base head without hair.
- The fallback order between qualities is an inference; in the tested cases the
  table of the declared quality is correct.
- The native port (`dao::world::VariationTables`, `assemble_body`) exists and the
  digest includes the parts (item, table, slot/code/suffix, meshes), so
  parity covers the whole assembly.


## Native port

`dao::world::body_parts` mirrors the oracle: `VariationTables` (cache),
`table_candidates`, `head_variation`, `assemble_equipment`, `assemble_body`,
`gender_code`. `ActorBinding.parts` feeds the FNV-1a64 digest after the direct
meshes, and `dao-actors` assembles the parts by default. `compare_actors.py` over the
full corpus: **3156 `.cut`, 0 mismatches** (with the parts in the digest).

## Rendering the parts

`dao-view --assemble` loads several meshes and merges them **without normalizing** (the
viewer's `combine` centers and scales each model, which would separate the pieces).
The part skeletons are Y-up; the viewer camera is Z-up, so the
`--assemble` mode rotates -90° in X.

Verified: assembled Leliana (robe, boots, arms, hands, belt) appears **standing**
and coherent — 9.983 vertices / 14.012 triangles. The **head** does not appear in the
right position: the mesh `hf_hed_dcpa_0` exists, but it is authored relative to the
`hed` bone, so the raw merge (without the bone's bind transform) leaves it out of
place. The next step is to apply the per-bone bind transform before
merging.

## Correction (phase 34): the bind merge is right

The hypothesis that the head was "out of place" because it was authored relative to the
`hed` bone (and that the raw merge would therefore displace it) **is wrong**. Measurement: the
four Leliana meshes (`hf_rob_chaa_0`, `hf_hed_dcpa_0`, `hf_boo_lgta_0`) have
the **same skeleton** — 104 bones, 133 nodes, and `Root`/`Neck` with identical
rest translations (`Root (0, 0.007, 1.027)`, `Neck (0.096, 0, -0.005)`).
That is, merging the parts in bind pose is correct; nothing needs to be
repositioned per bone.

`hf_hed_dcpa_0` rendered with the body appears as a cylindrical **neck stump**
with no face, fitted into the collar — it is not a transform error,
it is the asset itself (`HED_DCPa`, sub-mesh `HF_HED_DCP_NeckM1`). Therefore the reading
of phase 30 still stands: the `10050` field of `apr_base.gda` points to a
decapitation asset, and the live actor's model comes from somewhere else (open
hypothesis: the `uh_*` family).

## Heads: correction (phase 35) — `cn_hed_*` are creature heads, not human heads

**Correction of a wrong conclusion in this same phase.** The sweep found 108
`cn_hed_<code>_{0,2,3}` heads with facial bones (`jaw`, `left_brow_in`,
`left_eyelid`, 133 nodes) and I treated them as a "head library". They are not:
the codes name **specific creatures and NPCs**. `cn_hed_adma_0`, which I
rendered on Leliana's body, is the **Archdemon** head (`ADM`), the final
boss — confirmed by the user, not by me. Fitting into the skeleton proves
nothing: all these heads share the humanoid rig, so any one of them
"fits" any body.

Other codes follow the same pattern (`OGR` = Oghren/ogre, `DGL`/`DHL` =
genlock/hurlock, `SKL` = skeleton, `WER` = werewolf, `REV` = revenant, …).

## Where is the human head? SOLVED (phase 35): `.mop` + UHM/UEM/ULM/HAR

`packages/core/data/misc.erf` carries **`chargenmorphcfg.xml`**, which lists the
playable character heads by race/sex as **`.mop`**:

```xml
<human_female>
  <resource name="HF_CPS_P01.mop"/> ... <resource name="HF_PCC_B01.mop"/>
</human_female>
```

There are **84 `.mop`** in `packages/core/data/chargen.rim`, version **GFF V4.0, type
`MOP `, V1.0`**. Structure decoded from `hf_cps_p01.mop`:

| field | content |
|---|---|
| `23008` (str) | preset name (`hf_cps_p01`) |
| `23000` (list) | **head meshes**: `HF_UHM_BASa_0` (face), `hf_uem_basa_0` (eyes), `hf_har_ha3a_0` (hair), `hf_ulm_basa_0` (eyelashes) |
| `23001` (list) | **textures**: `t1_skn_001` (skin), `t3_eye_lbl`, `t3_har_bln`, `t1_mue_bl1`, `t1_mub_ro2` … |
| `23014` (structs) | sliders: `23009` name, `23010` type, `23011` int, `23012` float |
| `23015` (structs, 78) | sliders with **`vec4` color/value** (`23013`) |
| `23018` (structs) | name + float (scalar values) |
| `23022` (structs) | three strings (color/eye/hair references) |

The cited meshes exist and are readable (`V2.0`), 27 `*_uhm_*` variants
(race × sex × `_0/_2/_3`):

```
hf_uhm_basa_0 -> hf_uhm_bas_0.msh   sub-mesh HF_UHM_BAS_FaceM1   (face)
hf_uem_basa_0 -> hf_uem_bas_0.msh   sub-mesh HF_UEM_BAS_EyesM1   (eyes)
hf_ulm_basa_0 -> hf_ulm_bas_0.msh   sub-mesh HF_ULM_BAS_LashesM1 (eyelashes)
hf_har_ha3a_0 -> hf_har_ha3_0.msh   sub-mesh HF_HAR_HA3_HairM1/2 (hair)
```

Rendered `hf_rob_chaa_0` + UHM + UEM + ULM + HAR: a human head appears
seated on the body. Two details measured later:

- the **face has a texture** (`uh_hed_fema` → `uh_hed_fema_0d.dds`, skin, lips,
  eyebrow), so the material does not need the preset for the skin;
- what made the head white was the **hair**: `pn_har_all` declares
  `<Material Name="HairAlpha.mat">` and uses `mml_tPackedTexture` + `mml_tTintMask`
  (without `mml_tDiffuse`), and we drew the hair **without alpha test** — an
  opaque white shell covering the face.

**Correction**: I had included the `*_hed_dcp_*` in the composition ("neck/skull
base") — that is wrong, it is the decapitation ornament and appeared as a stump
over the face. The live head is **UHM + UEM + ULM (+ HAR chosen by the
character)** and `10050` stays out. Check render without `hed_dcp`:
a normal head seated in the collar, with no stump and no blood.

Implemented rule: a material with `alpha` in the declaration name
(`HairAlpha.mat`) or the `Eyelash` semantic enables `alpha_test` per sub-mesh in the
viewer; `dao-view --yaw` allows looking from the front. Result: visible face with
skin, cut-out hair (but still **white** — the color comes from the tint, not from the diffuse,
and that remains pending).

Answer to the question "how does it work for the player?": the playable
character's head is **not** a single mesh nor the `cn_hed_*` — it is the composition
UHM (face) + UEM (eyes) + ULM (eyelashes) + HAR (hair), chosen by a `.mop` preset
per race/sex, with the character editor sliders stored in the
`23014`/`23015`/`23018` fields of the same `.mop` (or in the save, in the player's case).
Cutscene NPCs use **pre-cooked** heads (`cn_hed_*`), and the decapitation
stump is `*_hed_dcp_*`.

## Sweep that ruled out the alternatives

- **988** meshes with a human prefix (`hf_`/`hm_`): the **only** ones with head
  geometry are the 6 `*_hed_dcp_*` — the decapitation stump.
- **330** `*_har_*` meshes are **hair** (sub-mesh `HF_HAR_HA1_HairM1`), not
  a head; a good part of them only exists in protected V2.2 containers.
- **170** `uh_*` meshes are facial morphology pieces (`nos`, `mth`, `ear`,
  `tee`, `jaw`, `chm`/`cem`/`cdf`/`cdm`/`chk`/`cef`/`chf`), that is, the
  customization system, not a complete head.

Current conclusion: the human head is **not** a single readable mesh — it comes from the
composition of `uh_*` over a base that does not appear under that name (possibly
protected in V2.2) or from `.mor` data. This remains **unresolved**; what
is resolved is that `cn_hed_*` is not the path.

## Previous note (kept only as a record of the error)



Scanning all candidate `.mmh` files and inspecting the skeleton, there are **108
heads** `cn_hed_<code>_{0,2,3}` with facial bones (`jaw`, `left_brow_in`,
`left_eyelid`, …) and 133 nodes — the same skeleton as the bodies. Code examples:
`adma`/`admb` (adult), `ogra` (ogre), `dgla`/`dhla` (genlock/hurlock),
`sklaa`/`sklfa`/`sklsa` (skeletons), `graa`, `hdga`, `wera`, `wsva`, `snga`,
`corda`/`corea`/`corsa`, `glk1a`..`glk3a`, `hlk1a`..`hlk3a`.

Fit check: `hf_rob_chaa_0` + `cn_hed_adma_0` assembled in bind pose
produce a body with **a head (hair and face) seated between the shoulders**, with no
displacement — consistent with the shared 104-bone skeleton.

Conclusion: the `10050` field (`HED_DCPa`) of `apr_base.gda` **is not** the live
actor's head; the head comes from the `cn_hed_*` family, chosen by archetype/character
(probably chargen/genetics data), not by the appearance row. Where
that choice is recorded remains unknown.

## The `.mor` is the head recipe (phase 35)

Correction to phase 30 ("`.mor` only carries the facial morph"). The `.mor` has **the same
structure as the `.mop`**: meshes, tints and sliders. `hf_genfl_leliana.mor`
(`MORP V0.1`, `packages/core/data/face.erf`):

```
23000 = [HF_UHM_BASa_0, hf_uem_basa_0, hf_har_hb3a_0, '', '', hf_ulm_basa_0]
23001 = [t1_skn_003, t1_mul_br1, t3_eye_ice, t3_har_org, t1_mue_ro3, t1_mub_re1,
         '', '', '', '', t1_stb_org, t1_stb_org]
23002 = 19 morph sliders (e.g. "Sneer"), with 8013/8024/23004..23006
```

That is: the `.mor` **says which hair** the actor uses — Leliana is `hf_har_hb3a_0` with
tint `t3_har_org`. This closes the question "where is each actor's hair":
it is in the `.mor` pointed to by `Appearance Data.HeadMorph` of the `.utc` (and
`HairColor = 0` in the same block).

Render checked with `--model hf_har_hb3a_0 --hair-tint t3_har_org`: copper-red
hair with strands, face with skin — the character is recognizable as
Leliana.

Visual check: `--focus-top 1` frames the **face sub-mesh by name**
(`*_FaceM1`), not by "top of the model" — trying to find the top by axis failed
twice (it framed the feet and then the fabric), because the vertical axis varies
with the assembly. With name-based framing at 640×640 the eyes, eyelashes,
eyebrows, nose, lips and hair become legible — this is the reference for
checking skin/eye tints, which were previously 2–3 pixels.

Runtime consumption: `dao-view --morph <name>.mor` reads `23000` (meshes), `23001`
(tints) and applies the hair and the color automatically —
`--model hf_rob_chaa_0 --morph hf_genfl_leliana.mor` produces Leliana with red
hair without passing anything by hand. Tints applied per material class: hair (`hair`, luminance), skin
(face declaration) and eyes (`eye`), each by the id from the `.mor`.

Eye color check (the case that seemed impossible in the wide shot):
with `--focus-top 1` at 640×640, comparing before/after the tint changes **407
pixels**, all in `x 299–405 / y 190–218` (the eye band), with a maximum delta
of 221/255 — and the crop shows **ice-blue** irises, from `t3_eye_ice`
(`14000 = (0.456, 0.530, 0.559)`). That is: it is indeed possible to measure the change.

Skin: the color slot is **not** the same as the hair's. In `t1_skn_004.tnt`,
`14000..14005` are white and **`14006 = (0.74, 0.56, 0.45)`** is the skin tone.
Making the multiplier read `14006` for skin tints, the face close-up
changes **31.461 pixels** (x 236–414, y 127–471) and the skin comes out in a warm
peach tone, without blowing out to orange. Recorded rule: hair/eye → `14000`,
skin → `14006`.

### Hair shading

`pn_har_all` has no `mml_tDiffuse`: the map is `mml_tPackedTexture` and the texel
**is not** color (multiplying texel×tint gave magenta). The correct approach is to use the
texel **luminance** as strand detail and the `tint` color as hue
(`DrawItem.tint_luminance`). With `t1_skn_*`/`t3_har_*` coming from the `.mor`, color and
detail match.

## Hair color: `.tnt` (phase 35)

The preset texture ids (`.mop` field `23001`: `t3_har_bln`, `t1_skn_001`,
`t3_eye_lbl`, …) **are not** DDS: they are **`.tnt`** (441 in the installation). A `.tnt`
is GFF4 type `GFF ` with RGBA lists in `float`:

```
t3_har_bln.tnt (336 bytes)
  14000 = (0.753, 0.710, 0.615, 1.0)   <- base color (blonde)
  14001 = (0.380, 0.319, 0.243, 1.0)   <- dark tone
  ...
  14009 = (0.509, 1.000, 0.363, 0.0)
```

Implemented: `DrawItem.tint[4]` (multiplied into the texel by the software backend),
`load_tint()` in the viewer reading `<id>.tnt` → field `14000`, and
`dao-view --hair-tint t3_har_bln`. Applied only to hair materials
(declaration with `hair`, e.g. `HairAlpha.mat`): hair comes out blonde instead of white,
skin intact. Vulkan also applies the tint since phase 36 (the earlier note that
Vulkan ignored it is stale); the software branch's luminance result was being
overwritten by the ordinary texel*tint path until phase 44.5 fixed it (that
was the purple/blue hair bug).

`hair_tints.gda` is development residue (Red/Green/Blue → `.tnt`), not the
color table.

## A living head needs a hair mesh (phase 42.18)

The generic living head parts alone (`<race><gender>_uhm_basa_0` face,
`_uem_basa_0` eyes, `_ulm_basa_0` lashes) do **not** include the top/back of the
skull. Every `.mor`/`.mop` head recipe in the installation carries a `_har_*`
mesh in field `23000`; even the bald armory preset uses `_har_blda_0` (a scalp
cap), so leaving it out makes the character look decapitated/hairless, not bald.
`hm_gen_player.mor` is the explicit human-male default (`hm_har_hc2a_0`); the
`<race><gender>1.mop` presets carry real hairstyles (`em_em1.mop` →
`em_har_ha2a_0`, `ef_ef1.mor` → `ef_har_hd2a_0`, etc.). The `player_placeholder_*.utc`
templates have `HeadMorph = ''`, which is why the shell falls back to those
presets instead of drawing generic head parts only.

## Eyebrows: separate geometry, unknown selection (phase 35)

Exporting the face diffuse (`uh_hed_fema_0d.dds`, 512×512) and looking at the map in
`native/build/scratch/face_tex.bmp`: **there is no painted eyebrow**. The map has
skin, painted eyes, nose, lips, ear and teeth; the eyebrow region is
smooth skin. That is, the absence of an eyebrow in the render is **not** a
texture or material failure.

The eyebrows are **meshes** `uh_brw_{01,02,04,05}a_0` (4 files; there is no
`03`), sub-mesh `UH_BRW_01_FaceM1`, material `uh_hed_masa` (`Face.mat`) — the same
male face material, with diffuse `uh_hed_masa_0d.dds`, that is, extra geometry
using the face atlas.

Where the game chooses which one: **not located**. It is not in the `.mor`
(`23000` has an empty slot, `23001` has no eyebrow id) nor in
`chargenmorphcfg.xml` (which only lists `.mop`). Hypothesis: it comes from the chargen UI and is
saved in the player's save; for NPCs it may come from character data not yet
read. I did not add it on my own — choosing `01a` without evidence would be
inventing an asset.
