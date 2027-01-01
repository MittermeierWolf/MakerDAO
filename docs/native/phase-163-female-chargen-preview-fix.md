# Phase 163 — Fix missing female torso/arms/legs in chargen preview

## Symptom / root cause

In the chargen full-body (and race-select) preview, human/elf/dwarf female
characters showed only the head and boots; the torso, arms, gloves and thighs
were missing. In game and cutscenes the same bodies rendered normally.

Cause was in `render_paperdoll` (`native/src/viewer/portraits.cpp`): it forced
`item.alpha_test = true` for every part instead of preserving the
material-driven alpha-test flag. Female light-armor torso/arms use material
`PF_ARM_LGTa` (`Character.mat`, DefaultSemantic `ArmourSkinTint`) whose diffuse
DDS atlas (`pf_arm_lgta_0d.dds`, 1024x1024) has an **all-zero alpha channel** even
though the material is opaque (not alpha-tested; `load_diffuse` only sets
`alpha_test` for materials declaring `alpha`/`HairAlpha` or an `Eyelash`
semantic). The software rasteriser therefore discarded every fragment of the
female torso/arms mesh; gameplay/cutscene Vulkan rendering preserved the
material flag and showed the body normally. Male armor `PM_ARM_LGTa` has mixed
alpha so only some parts were affected; female `PF_ARM_LGTa` had 1,048,576 /
1,048,576 zero-alpha texels, hiding the whole part.

## Fix

- In `render_paperdoll`, set `item.alpha_test` from the source
  `DrawItem::alpha_test` (`(*part.items)[index].alpha_test`) instead of forcing
  `true`. Hair (`HairAlpha.mat`) and eyelashes still alpha-test from their
  material declarations; opaque clothing atlases no longer get discarded.
- Left the head-portrait rasteriser unchanged (its head materials have
  near-opaque atlases and currently rely on the existing alpha behavior).

## Verification

- Added an env-gated multi-race probe to `dao-chargen-shot`:
  `DAO_CHARGEN_FEMALE_PROBE=1` clicks Female, captures human/elf/dwarf previews
  (`race_female_probe`, `race_female_elf_probe`, `race_female_dwarf_probe`),
  then restores Human/Male so the default shot sequence is unchanged.
- Real-install probe after the fix:
  - female human: complete head/torso/arms/gloves/belt/tassets/legs/boots, no
    missing middle; lit preview pixels 29,674 (was only head+boots before);
  - female elf: complete body, lit preview pixels 30,260;
  - female dwarf: complete body, lit preview pixels 41,150;
  - vision checks on all three confirmed continuous torso → belt/skirt → legs/
    boots, intact arms/hands, and unchanged male default (clean hair edges,
    beard/face as before).
- Before the fix, debug instrumentation showed `PF_ARM_LGTa` texels
  `zeroA=1048576/1048576` with `alpha_test=1`, while `alpha_test` from the
  material loader was false for `Character.mat`.
- Clean build; `ctest --test-dir native/build` 56/56; `.venv/bin/pytest -q` 529
  passed / 20 skipped.

## Note

The same trap would hide any other opaque part whose atlas is stored with a
zero/empty alpha channel; preserving the material-driven flag avoids that class
of bug in all paperdoll previews.
