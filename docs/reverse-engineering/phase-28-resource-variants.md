# Phase 28 — Resource variants (`_ll`, `_lowlod`, `_m`/`_f`)

Inventory of the retail installation index (225,128 names):

| suffix | total | extensions observed |
|---|---|---|
| `_m` | 59,540 | `.fxe` 59,345 (protected V2.2 DLC), `.utc` 32, `.cub` 32, `.cut` 32 |
| `_f` | 516 | `.fxe` 289, `.mao` 46, `.utc` 44, `.mor` 27 |
| `_ll` | 5,170 | `.mmh` 2,581, `.phy` 2,581, `.dds` 8 |
| `_lowlod` | 2,928 | `.dds` 2,928 |

## Observed fact

None of the 2,581 `_ll.mmh` and none of the 2,928 `_lowlod.dds` has a counterpart
without the suffix in the index. These 5,509 resources are only reachable by explicitly
requesting the variant; a resolver that only tries the literal name reports "not found"
for all of them.

## Correction (phase 31)

The "low LOD" hypothesis for `_ll` **does not hold**: there is no `X.mmh`/`X_ll.mmh` pair
at all in the installation — 2,581 `_ll.mmh` without a base and 16,529 `.mmh` without
`_ll`, zero intersections in both directions. `_ll` is a distinct name (another asset
class, probably props that are already reduced detail), not an alternative variant of
another mesh. The same applies to the 2,928 `_lowlod.dds` (verified the same way). The
resolver remains useful — without it these resources are unreachable — but it does **not**
implement LOD switching.

## Implementation

- `variant_candidates(name, gender, lod)` returns the most specific → generic order:
  `_ll_m`, `_ll`, `_lowlod_m`, `_lowlod`, `_m`, bare name (no duplicates; `lod` matches
  by the `low` prefix, so `low`/`lowest` are valid).
- `ResourceManager.resolve_variant(name, gender=None, lod=None)` tries each candidate in
  order and returns the first resolution with a winner.
- `native/tools/check_variants.py <root>` scans `_ll.mmh`, `_ll.phy` and `_lowlod.dds`
  and fails if the winner is not the variant itself.

## Recorded uncertainty

The chosen order (explicit variant before the generic name) is an engineering inference,
not a runtime observation: the "low lod" request should win over the generic asset. Where
both exist (no such case in the `.mmh`/`.dds` above) the decision needs confirmation by
observation.

The 59,345 `.fxe` with `_m` are encrypted V2.2 DLC payloads: they remain opaque and stay
out of the scan.
