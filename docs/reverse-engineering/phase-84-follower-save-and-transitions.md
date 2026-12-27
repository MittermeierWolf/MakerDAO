# Reverse engineering — phase 84 follower save field and animation transitions

## Save-game party pool members

- DAODecomp `include/Gff4/FieldIds.h:1771`: `SavegamePartyPoolMembers = 16204`.
- DAODecomp `src/Game/CCParty.cpp`, `CCParty::DefineSaveStruct`: the party
  template declares `SavegamePartyPoolMembers` as a struct list using the
  `CRL1` creature template, alongside `SavegamePartyPlotManager`, leader,
  selected character and other party fields.
- DAODecomp `src/Game/CCParty.cpp`, `CCParty::WriteToSave`: writes the party
  leader (`SavegamePartyLeader`), selected character
  (`SavegamePartySelectedCharacter`), then fills `SavegamePartyPoolMembers`
  with the active party ids excluding the hero followed by the remaining pool
  members, each as a saved creature struct. The read path loads creatures from
  the same field.
- Our save model maps field 16204 as `party_followers` (saved creature rows);
  the from-scratch writer declares and emits it on the party struct, and the
  patch writer updates/resizes the list.

## Follower animation switching

- `ActorBody` previously hard-swapped `clip` with no crossfade, so the run/walk
  distance threshold produced a one-frame pose discontinuity.
- Implemented a 0.22 s previous-local-pose crossfade with smoothstep, matching
  the player body's transition approach.
- Hysteresis around the follow and gait thresholds prevents rapid
  run -> walk -> run and moving -> idle oscillation near the hero.

## Verified facts

- Saved follower fixture (one `bhn100cr_gilmore` entry in a manual save):
  2,438 bytes, Python and C++ FNV-1a 64 `0xEAD8435101662BBF` (after the phase
  86 trigger schema addition), round-trips byte-identically.
- Runtime save from the real install after recruiting Gilmore contains one
  `FOLLOWER` row and reloads into a live follower.
