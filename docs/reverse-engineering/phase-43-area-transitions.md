# Phase 43 — Area transition scripts (placeable `DoAreaTransition`)

Observed in the installed game (read-only extraction). Hash = SHA-256 of the
decompressed resource payload returned by `ResourceManager.read_resolution`.

| Resource | Winning container | Bytes | SHA-256 |
| --- | --- | --- | --- |
| `den360ip_to_map.utp` | `modules/single player/data/al_den360ar_slaver_compound.rim` | 4,174 | `bb1a3d698cd9b7c75c09e5780544793a51736ec0029436a8ea07faedef183895` |
| `den360ip_to_map.ncs` | `modules/single player/data/al_den360ar_slaver_compound.rim` | 2,736 | `3b162840d9c68cb16710c2397a68ac84c45480c9d4f9a9b9eeb40f11df7273af` |
| `den360ar_slaver_compound.are` | `modules/single player/data/al_den360ar_slaver_compound.rim` | 64,043 | `d55e9cc04e707086066bc23b7d2abb1d23a2f5bc8caf9c337db57964b53e04b3` |
| `den300ar_elven_alienage.are` | `modules/single player/data/al_den03al_den_elven_aliena.rim` | 107,688 | `221a24654a7ae09667fb8c4f3a5e34e76c14484cb92490ecc4fed81f710c2a66` |
| `placeable_core.ncs` | `packages/core/data/designerscripts.rim` | 173,178 | `409a836899260293bbd3b467046046c57ea06d17e720ab9d68dfbca761772c75` |
| `trigger_core.ncs` | `packages/core/data/designerscripts.rim` | 7,031 | `b0343514902367a7b93f1719add2797f1933931eb3ecbc9c5c1dd1b325750ab7` |
| `script.ldf` | `packages/core/patch/patch003.erf` | 306,005 | `d402eed2c4b0f9726a7c5f81b3ee3e18f62eef3bfda030f4f5be9f204c96ce47` |

## Observed facts

- `script.ldf` declares `int DoAreaTransition(string sArea, string sWaypointTag) = 745;`
  and `int GetPlaceableAction(object oPlaceable) = 152;` (see phase 36 notes for the
  action table).
- A scan of placed trigger rows in every installed `.are` found no trigger
  `VarTable` entry named `PLC_AT_DEST_AREA_TAG` or `PLC_AT_DEST_TAG`; trigger
  `EventScript`s are usually `trigger_core.ncs`, which decides from other
  variables. The destination data lives on **placeables**: their `.utp`
  `VarTable` carries `PLC_AT_DEST_AREA_TAG` and `PLC_AT_DEST_TAG`.
- `den360ar_slaver_compound.are` places `den360ip_to_map` as a placeable
  (template `den360ip_to_map.utp`) at `(5.177, 87.950, -6.077)` in area
  coordinates. Its `.utp` has:
  - `EventScript = den360ip_to_map`
  - `PLC_AT_DEST_AREA_TAG = den300ar_elven_alienage`
  - `PLC_AT_DEST_TAG = wmw_den_alienage_ne` (the alienage world-map gate)
  - `PLC_AT_WORLD_MAP_ACTIVE_1 = wml_den_warehouse`; the script calls
    `SetLoadHint(..., "world_map")`. This is the world-map exit, not the
    compound door.
- The compound's actual exit door is `den360ip_to_alienage`
  (`den360ip_to_alienage.utp`, SHA-256
  `04c735c4ad58faeaeec82ba5ef84d69d9363d312b096365c4b984beff2168a26`,
  container `al_den360ar_slaver_compound.rim`), at `(-1.177, -6.015, 0.091)`:
  - `EventScript = placeable_core` (`placeable_core.ncs`, 173,178 bytes)
  - `PLC_AT_DEST_AREA_TAG = den300ar_elven_alienage`
  - `PLC_AT_DEST_TAG = den300wp_from_compound`
  - Running it needs `GetPartyLeader` (624), `GetArea` (223) and `IsHero`
    (500) in addition to the routines above; with a known hero it reaches `retn`
    in 366 instructions and requests `("den300ar_elven_alienage",
    "den300wp_from_compound")`.
- Normal `genip_door_fer_sml` doors (e.g. `den350ar_slaver_apartments` at
  `(16.6, 24.2)`) also use `placeable_core`, but their VarTables carry no
  destination (`GetPlaceableAction` is 0); a USE event runs 185 instructions
  and stops at unimplemented `GetCurrentScriptName` (145), so the host opens
  the door itself and records no transition.
- In `den300ar_elven_alienage.are`, `den300wp_from_compound` is at
  `(9.717, 71.702, 0.000)` next to the compound door placeable
  `den300ip_to_compound` at `(8.408, 70.734, 0.242)`; that is the intended
  exit through the compound doorway. `wmw_den_alienage_ne` is farther away at
  `(98.314, 117.022, 0.152)` and belongs to the world-map path.
- `den300ar_elven_alienage.are` contains a waypoint `wmw_den_alienage_ne` at
  `(98.314, 117.022, 0.151617)`; its Z-up quaternion yields yaw `2.39983 rad`.
- Running `den360ip_to_map.ncs` in the VM with `OBJECT_SELF = den360ip_to_map`
  (a placeable with the variables above) and an `EVENT_TYPE_USE` event
  (`type_id = 14`, creator = the hero creature) executes 308 instructions and
  ends at `retn`. It records one transition request:
  `(sArea, sWaypointTag) = ("den300ar_elven_alienage", "wmw_den_alienage_ne")`.
- The script's `GetPlaceableAction(OBJECT_SELF)` (routine 152) returns `15`
  (`PLACEABLE_ACTION_AREA_TRANSITION`) when both destination variables are
  non-empty and not `"none"`. Earlier branches query `GetEventType == 14`
  (USE) and `GetEventInteger`; the event creator is the hero, not the
  placeable (extracted engine fact; the script does not need a creator tag on
  this path).

## VM stack facts confirmed by the transition script

These are general NWScript engine facts, not specific to Dragon Age data; they
were found by stepping the real `den360ip_to_map.ncs` and checking the
declarations in `script.ldf`:

- Commands declared `void` in `script.ldf` push **no** return cell. Pushing a
  placeholder shifted every later SP-relative local access; fixing this stopped
  the `den360ip_to_map` arithmetic operand crash at offset 1209.
- `neg` (opcode `0x19`) is unary and pops one cell; the earlier binary
  implementation consumed the frame's low local (visible as the zeroed
  `sArea` local in `den360ip_to_map`).
- `savebp` pushes the old BP onto the operand stack and points BP at that cell;
  `restorebp` pops it; `incbp`/`decbp` adjust an integer cell BP-relative.
- `const object 0` is `OBJECT_SELF` (`const object 1` is invalid).
- Call arguments are pushed in reverse, so the first popped value is the first
  declared parameter: for `DoAreaTransition(sArea, sWaypointTag)`, the area is
  the first popped string and the waypoint the second.

## Reproduce the extraction

```fish
set -x ROOT '/path/to/Dragon Age Ultimate Edition'
cd DragonAgeOriginsPort
PYTHONPATH=src .venv/bin/python - <<'PY'
from dao_port.resource_manager import ResourceManager
rm = ResourceManager(__import__('os').environ['ROOT'], use_cache=False)
for name in ['den360ip_to_map.utp', 'den360ip_to_map.ncs', 'den360ar_slaver_compound.are',
             'den300ar_elven_alienage.are']:
    r = rm.resolve(name)
    print(name, r.winner.container, len(rm.read_resolution(r)))
PY
```

The script-level check is `tests/test_script_vm.py::test_real_placeable_area_transition_script_resolves_both_arguments`;
the host-level headless check is:

```fish
SDL_VIDEODRIVER=dummy ./native/build/dao-area-view "$ROOT" \
    --area den360ar_slaver_compound --use den360ip_to_map --rooms --props \
    --offscreen native/build/scratch/transition.bmp --limit 40 --width 960 --height 720
```

It prints the transition request, then `loading destination area
den300ar_elven_alienage at waypoint wmw_den_alienage_ne`, spawns at the waypoint
and renders the destination area.
