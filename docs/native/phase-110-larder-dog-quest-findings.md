# Phase 110 — Larder dog quest script-chain findings

This phase only documents the reverse engineering behind the Highever larder dog
quest; no runtime code changed. The shipped-script and engine facts are in
`docs/reverse-engineering/phase-110-larder-dog-quest-script-chain.md`.

## What the shipped scripts expect after the sniff scene

1. `dog00cr_main` line 464 sets plot flag `bhn100pt_cook[5]`
   (`BHN_COOK_RAT_FIGHT_BEGINS`). The flag-5 handler is the actual dog-quest
   driver, not a direct host hook.
2. `bhn100pt_cook[5]` requests `SetPlaceableState(bhn000ip_door_pantry, 1)` (state
   1 is `Closed_Locked`), sets party/story plot flags, sends the dog through the
   `bhn100pt_dog` flag 1 (`BHN_DOG_IN_PARTY`) and flag 0
   (`BHN_DOG_JOINS_PARTY`) chain, activates team-1 rats and signals the rat
   script with event 1058, then sets `genpt_dog_main[24]`
   (`DOG_MAIN_GIVE_NAME`).
3. `genpt_dog_main[24]` calls
   `ShowPopup(362390, 2, gen00fl_dog, input=1, textId=0)` for the prompt
   "Please enter a name for the dog:", with the single Confirm label strref
   374937 from `popups.gda` row 2 (`Dog Name Input`).
4. `genpt_dog_main` does not consume the popup result itself; it immediately
   writes the dog/party plot flags. Popup-result event type 76 is handled by
   `module_core`, which reads the event object and result fields and calls
   routine 105 with the dog object.
5. The bounce/pet conversation after naming is `dog00cr_main` line 175
   (`dog_1.stg`, OWNER strref 227243, "He bounces around you, barking
   excitedly."), reached from root 160. It must only start when the player
   interacts with the dog, not automatically after the sniff cutscene.

## Native gaps to implement

- **VM void declarations:** `routine_is_void()` currently marks `AddCommand`
  (533), `ClearAllCommands` (538), and `SetCommandFloat` (547) as void even
  though the script LDF declares them value-returning; they also remain in the
  return-value switch. Conversely it omits void routines 323, 287, 720, 751,
  276, 593, 594, 598, 599, 603, 616, and 842. Fix this first, because wrong
  stack effect shifts later locals.
- **Script request capture:** add captured effects/requests for ShowPopup (323),
  SetPlaceableState (287), SetObjectActive-family object activation, effects
  removal (593/594/598), SetFollowerState (706) / writeback of followers,
  SetEventScript (122), InitHeartbeat (342), `SetName`/dog-name candidate (276),
  and scripted command objects. Wire them into `PlotState`/`GameState` instead
  of no-op return values.
- **ShowPopup / popup result:** add a popup screen using the existing
  `popuplayer.gfx` art path, text input, and single Confirm button from
  `popups.gda` row 2. On confirm store the dog name in party state
  (`CCParty::dogName` equivalent) and deliver event type 76 back through the
  module/rules dispatch path with the dog object and result fields. Make sure
  `interactive_loop.hpp` redraws the overlay while the popup is active: the
  current redraw gate at `interactive_loop.hpp:1949-1953` only runs for
  `ctx.game_menu.active()` (and SaveName cursor blink), not a separate popup.
- **Dog name token:** `DialogSession` has no `<DogName/>` substitution and
  `resolve_journal_tokens` (`journal_menu_ops.cpp:54`) hardcodes `"Dog"`.
  Replace both with the stored party dog name, keeping `"Dog"` only as the
  pre-naming fallback. The journal path should receive it through the UI input
  state; dialogue text/choices must resolve it too.
- **Follower insertion:** `bhn100pt_dog[0]` and `gen00pt_party[1]` add
  `gen00fl_dog` to `PlotState.followers` and set `GEN_DOG_RECRUITED` /
  `GEN_DOG_IN_PARTY`. `gen00pt_party[1]` also needs `GetEffects` (712) and
  `RemoveEffectsByParameters` (593) semantics and then aborts at routine 219
  in the current trace; implement those paths so party state becomes
  consistent.
- **Scripted rat fight:** `bhn100pt_cook[5]` activates the rat team and sends
  event 1058. Current `is_hostile_object` (`interactive_loop.hpp:382-396`)
  checks group hostility and health but ignores active state. Gate hostility on
  the active state and apply `SetObjectActive` to both `ctx.area.objects` and
  `ctx.script_objects`; otherwise ARE rats placed with `Active=0` can already
  be treated as hostile and the scripted activation has no effect.
- **Chore commands / ambient path:** `bhn100pt_cook[3]` enqueues
  `CommandMoveToObject` (560) for the two servants toward
  `bhn100wp_servantf` / `bhn100wp_servantm` and sets ambient patterns 63/15/19
  for servants/cook. When commands complete, deliver event 36
  (`EVENT_TYPE_COMMAND_COMPLETE`) to `rules_core`, implement routine 57
  (`IntToHexString`), M2DA table 170 lookup (`ambient_anim_patterns.gda` with
  `action0..action12` columns), and `CommandPlayAnimation` (569). Command
  builders 559/560/569/578 and `AddCommand` (533) need a real Command value
  and per-object command queue, not integer stubs.
- **Dialogue auto-start guard:** the current hook at
  `interactive_loop.hpp:3794-3818` calls `ctx.start_talk_with(*dog)` as soon as
  the pantry door settles, the dog is within 6.5 units, and the dog is not yet
  a follower. It does not distinguish the sniff cutscene from the later
  bounce/pet conversation. Once the flag-5 chain inserts the dog and sets the
  popup/party flags, guard this hook on `bhn100pt_cook` flag 5 and make the
  bounce conversation interaction-driven only (root 160/line 175), leaving root
  200 for the scripted sniff scene.
- **Plot flag range:** `PlotState` stores flags 0..127 only
  (`plot_table.cpp:360,381`). The dog-chain flags in this sequence fit, but the
  general limit remains for other quests.

## Verification checklist for implementation

1. Run `bhn100pt_cook[5]` through the nested plot-flag chain in the oracle and
   native harness; verify `bhn100pt_dog[1]/[0]`, `gen00pt_party[1]`
   (`GEN_DOG_RECRUITED`/`GEN_DOG_IN_PARTY`), `genpt_dog_main[24]`, and
   `gen00fl_dog` in followers.
2. Verify `ShowPopup` captures message 362390, row 2, dog object, input box
   enabled and a single Confirm label; confirm stores a real dog name and
   delivers type-76 with the expected object/result fields.
3. Verify `<DogName/>` resolves in `dog00cr_main` choices/dialogue and journal
   rows, and that it is not the literal `"Dog"` after naming.
4. Verify `SetPlaceableState(pantry, 1)` closes and locks the pantry door with
   collider/state-table updates; verify rats remain non-hostile before
   activation and become hostile after team-1 activation plus event 1058.
5. Verify `bhn100pt_cook[3]` queues both servant movement commands and that
   command completion drives the ambient animation selection and
   `CommandPlayAnimation` for the servants/cook.
6. Run `ctest --test-dir native/build --output-on-failure` and the script-VM
   parity checks after each change; last recorded result before this doc pass
   was 51/51 ctest passing at `7b3e39b`.

## Reference map

- Reverse-engineering detail: `docs/reverse-engineering/phase-110-larder-dog-quest-script-chain.md`.
- Earlier hooks: `docs/native/phase-95-larder-script-and-combat-click.md` through
  `docs/native/phase-99-door-animation-and-dead-rats.md`.
- Native VM: `native/src/content/script_vm.cpp`, `native/include/dao/content/script_vm.hpp`.
- Plot state: `native/include/dao/content/plot_table.hpp`, `native/src/content/plot_table.cpp`.
- Viewer flow: `native/src/viewer/interactive_loop.hpp`, `native/src/viewer/menu_save_ops.cpp`,
  `native/src/viewer/dialogue.cpp`, `native/src/viewer/journal_menu_ops.cpp`,
  `native/src/content/dialog_session.hpp`, `native/src/viewer/hud.cpp`.
- Popup/art/UI: `native/include/dao/ui/game_menu.hpp`, `native/src/ui/game_menu.cpp`,
  `native/src/viewer/ui_wiring.cpp`.
