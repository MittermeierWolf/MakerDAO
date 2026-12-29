# Reverse-engineering — animation events and attack impact timing (phase 118)

Observed from retail `.evt` / `.ani` resources (read-only) and DAODecomp
`594ba3be` (facts only).

## Source samples

| Resource | Container/entry | Size | SHA-256 |
|---|---|---|---|
| `mh_c.sw_atk_v4.evt` | `packages/core/data/anims.erf` / `mh_c.sw_atk_v4.evt` | 348 | `bde165f8cddfb5dc8658d842e2bae35308ad220dac1f78147496ff5dfdea6bfb` |
| `mh_c.sw_atk_v5.evt` | `anims.erf` / `mh_c.sw_atk_v5.evt` | 488 | `ef719cc00a39cb6fa9f8dec2ef3af9a2786eb7432bfe604c81bec1657267045b` |
| `c_rat.attk_v1.evt` | `packages/core/data/abilities/mouseform.rim` / `c_rat.attk_v1.evt` | 244 | `f449742e9245b220691f135d3c9caa7e2cd24d42603c107bf195e0bce7f25b84` |
| `mh_c.sw_atk_v4.ani` | `anims.erf` / `mh_c.sw_atk_v4.ani` | 45738 | `568c05788d7b226595814833dbb0b576a36624256aa5c115d7353a46096b8f93` |

## `.evt` schema (GFF4)

Top-level struct field `4020` is a list of structs:

- `4016` float/double: event time in seconds (relative to clip start)
- `4017` int: event id/type
- `4018` int: target id (observed 1)
- `4019` string: event value (sound key, "Left" hand marker, or empty)

DAODecomp `AnimationManager::GetEventTime` builds the `.evt` name from the
clip name (extension replaced with `.evt`) and reads field
`Gff4::FieldId::AnimationEventList = 4020` (`include/Gff4/FieldIds.h:420-424`).

Observed events:

- `mh_c.sw_atk_v4.evt`: `(0.03, id 14, "|Left|Left|Left|Scuff")`,
  `(0.33, id 17, "Small")`, `(0.60, id 14, "|Left")`,
  `(0.63, id 2, "")`, `(0.70, id 19, "")`, `(0.93, id 1, "")`,
  `(1.60, id 14, "|Left")`.
- `mh_c.sw_atk_v5.evt`: id 17 at 0.46/1.0 "Small", id 2 at 0.80, id 1 at 1.10.
- `c_rat.attk_v1.evt`: `(0.13, id 20, "glo_amb_creat/glo_amb_rat/ss_attack")`,
  `(0.40, id 1, "")`.
- `mh_o.rct_odmg_v1.evt`: `(0.57, id 11, "")`.

## Event type semantics

DAODecomp `CCCreature::OnAnimationEvent` (`src/Game/CCCreature.cpp`
~12520): case `1` calls `OnAnimEventAttackImpact(event)` (the strike lands;
`RaiseAttackImpact`); case `2` calls `OnAttackImpactReactionEvent(event)`
(miss/evade reaction, string contains `Left` for offhand). `OnAnimEventAttackImpact`
looks for `Left` in `event->value` to choose main vs offhand attack record.

The viewer uses the first event with id `1` as the swing impact delay; if the
clip has no `.evt` or no id 1 event, the hit resolves immediately (delay 0).

## Viewer choices (provisional)

- Damage applies at the impact time to the target recorded at swing start;
  attacker death before a hostile swing's impact cancels that hit.
- Pending hits are frozen while dialogue/cut playback suppresses the combat
  tick.
- Cooldowns start at swing start (`max(1.2, clip length)` / `max(1.5, clip length)`).
