# Reverse-engineering — bdmg hit reaction overlay (phase 117)

Observed from retail `apr_base.gda` and the anim archives (read-only):

| Resource | Container/entry | Size | SHA-256 |
|---|---|---|---|
| `apr_base.gda` | `packages/core/patch/patch003.erf` / `apr_base.gda` | 54108 | `42dba9ba6256b7223dd60cdc287184b7c8e19ef97f295146777d8f95f079dad1` |
| `humanoid_overlay.anb` | `packages/core/data/anims.erf` / `humanoid_overlay.anb` | 994 | `957380c87f6ed86cf9f7dce2a4ed63fb8a217a03183a266f14082555e9e4ddd2` |
| `mh_o.rct_odmg_v1.ani` | `packages/core/data/anims.erf` / `mh_o.rct_odmg_v1.ani` | 19898 | `981bbf92cab3f1ba9c2868d7278552952f72667854e56f98e1a0cda2a1bddac7` |

## Appearance overlay tree columns

`apr_base.gda` fields `10023` (`overlay_tree`) and `10024`
(`overlay_override`):

- Row 1 `Blank Model`, 2 `Elf`, 15 `Human`: `humanoid_overlay.anb`, override
  empty.
- Row 37 `Rat, Large`: `C_RODENTa_ovr.anb` (not present in the resource
  index; no overlay reaction clip resolves), override empty.
- Row 57 `Spider, Corrupted`: `C_SPIDERa_ovr.anb`, override
  `C_SPIDERa_humovr.anb`.

## `humanoid_overlay.anb` nodes

Nine nodes: `bdmg` -> `mh_o.rct_odmg_v1.ani` (flags 1, non-looping);
`bodyoverlay` -> `mh_o.arms.ani` (looping arms overlay); five `look*` head/eye
overlays (`mh_o.eyelow/eyehigh/eyemid/headlow/headhigh/headmid.ani`); plus
the tree root.

`mh_o.rct_odmg_v1.ani`: length 1.3 s, 45 channels — face (`brow_*`, `cheek_*`,
`eyeblink_*`, `head_rotation`, `innerlowlip_*`) and upper body/arms
(`chest1_rotation`, `chest2_rotation`, ...); no `prop01`/`prop02` channels, so
the weapon stays on the stance/action clip while the reaction plays.

## Behavior choices (viewer)

- The reaction is currently applied through the viewer's action-clip layer
  (crossfaded over the current idle/ready clip) and is skipped if that body is
  already playing an attack action or dead. The engine's upper-body overlay
  layer is not separately modelled yet.
- Non-lethal hits trigger `bdmg`; death falls use the normal death clip.
