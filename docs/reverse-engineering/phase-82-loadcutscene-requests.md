# Phase 82 — LoadCutscene request facts for the new-game flow

Read-only probes of the GOG install via
`dao_port.resource_manager.ResourceManager` and headless `dao-area-view`
(`SDL_VIDEODRIVER=dummy DAO_SIM_INPUT=...`). Hashes are SHA-256 of the resolved
payload.

## Request sources and cut resources

| Resource | Winner container | Size | SHA-256 |
|---|---|---:|---|
| `game_intro.cut` | `modules/single player/data/designercutscenes.erf` V2.0 | 4,738 | `91f3859f774c007b0e47eea84adab3fee9f68f58b4a9bb6d66985cd4b8cbf9c2` |
| `beccs_intro.cut` | `modules/single player/data/designercutscenes.erf` V2.0 | 6,330 | `d9a14fd95d5c71de0760f1630936142bb9d15ca0f25c1ebc921d830d50f48cbb` |
| `sp_module_start.ncs` | `modules/single player/data/designerscripts.erf` V2.0 | 21,213 | `7283be8ee109ae0168314f612dc7f14671ac19d0bc8ee7cab4d0a20e31d7a651` |
| `bec110ar_players_house.ncs` | `modules/single player/data/al_bec01al_alienage.rim` V2.0 | 7,620 | `247a60db9cab822381b0a771045ed5bd22cc8f5a99f4305c8bdc1518c2442389` |
| `bhmcs_intro.cut` | `designercutscenes.erf` V2.0 | 190,938 | `97c5806e4a5f40c417758813c975595599a5f9c5e4ecc7a8ca07147a86ccd980` |
| `bdncs_intro.cut` | `designercutscenes.erf` V2.0 | 90,672 | `3c01f99d84e5451004621784872d0e5621b1c2f386c20d321271ed1d3c3a0c53` |
| `bdccs_intro.cut` | `designercutscenes.erf` V2.0 | 911,798 | `6caf509a5e6cbcbbcfd1ef5ecfe786b79b898aff600f0d9c6b2565f99e86c12c` |

- `sp_module_start.ncs` EVENT_TYPE_MODULE_START (19) writes module locals
  `CUTSCENE_SET_PLOT` = `D5301CC1DCC14D9D9E555AD56C05C7A3`,
  `CUTSCENE_SET_PLOT_FLAG` = 13, `CUTSCENE_TALK_SPEAKER` = `""`,
  `PARTY_PICKER_GUI_ALLOWED_TO_POP_UP` = 1 and requests
  `LoadCutscene("game_intro.cut", ..., immediate=1)`.
- Area event 40 (AREALOAD_SPECIAL) requests:
  - `bec110ar_players_house.ncs`: `beccs_intro.cut`, with module locals
    `CUTSCENE_SET_PLOT` = `55557EE468084A0C95D4C75D5E0E6D03` (flag 4 on
    `bec110pt_shianni`), `CUTSCENE_TALK_SPEAKER` = `bec110cr_shianni`.
  - `bdn120ar_royal_palace.ncs`: `bdncs_intro.cut`, plot
    `1ABD99914E024CAEBDC4FBB317C61575` flag 19.
  - `bdc200ar_slums.ncs`: `bdccs_intro.cut`, plot
    `2E4DF0DF6E1B474E99AD83502FA444C9` flag 9.
  - `bhm500ar_tower_harrowing.ncs` does not exist; the Magi intro cut
    `bhmcs_intro.cut` comes from the launcher origin seed.
- Cut resource properties:
  - `game_intro.cut`: duration 212.9667 s, area empty, stage empty, cub
    `game_intro.cub`, 3 actors (`MASTER` with PlayMovie tracks
    `game_intro_head` at t=0 and `game_introduction` at t=21.733; `Camera 1`;
    `game_intro`).
  - `beccs_intro.cut`: duration 43.4000 s, area `bec110ar_players_house`,
    stage empty, cub `beccs_intro.cub`, 4 actors (`MASTER` PlayMovie
    `cityofelf_intro` at t=0; `Camera 1`; `bec_intro`; `bec_intro_switch`).
  - `bhmcs_intro.cut`: duration 61.1667 s, area `bhm500ar_tower_harrowing`,
    14 actors (templar/player/greagoir/irving/cullen etc.; player actor
    mapping `PLAYER`).
  - `bdncs_intro.cut`: duration 76.3333 s, area `bdn120ar_royal_palace`,
    22 actors (gorim/servants/ronus/rica/meino/bemot/guards/player placeholder).
  - `bdccs_intro.cut`: duration 56.6667 s, area `bdc200ar_slums`, 52 actors
    (ambient cast, Beraht, Leske, Goilinar, guards, player placeholder).
- Headless request order observed with `--play-cut-requests`:
  - City: module start -> `game_intro.cut`; event 40 -> `beccs_intro.cut`;
    event 38 -> `BeginConversation PLAYER -> bec110cr_shianni`; event 39
    completes with no extra request.
  - Human Noble: module start -> `game_intro.cut`; events 40/38/39 queue
    `bhn100cr_father` conversation (no standalone area cut request); opening
    talk line 61 carries `bhn100cs_intro.cut`.
  - Dwarf Noble/Commoner: event 40 -> `bdncs_intro.cut`/`bdccs_intro.cut`.

## Runtime behavior verified

- Script-requested cuts play in the same process/area; `gen00cs_cutscene_end`
  runs on exit/skip and the process resumes gameplay (and then queued opening
  talks), instead of requiring one extra area load per cut.
- `dao-game` new-game dry-run for Dalish now produces a single command with
  `--play-cut-requests --opening-talk bed100cr_tamlen` and no separate
  `--cut game_intro.cut --cut-once` / `--apply-cut-final` pass.
- Shared session state (session state version 2) still carries cut and module
  plot flags across area transitions; City combined run wrote `55557ee4...`
  (16) and `83ca...` (256).
