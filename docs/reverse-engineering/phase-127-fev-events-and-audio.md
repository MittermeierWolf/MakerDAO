# Phase 127 — FEV event table facts and audio findings

All observations read the installation read-only. Reference hashes are
sha256 of the untouched files under `packages/core/audio/sound/`:

| file | bytes | sha256 |
|---|---:|---|
| `glo_dog.fev` | 54,347 | `4e0a6ecdedd8fe26f741011336b64c63340aa6799a9fffe14612ff3db82d070c` |
| `music.fev` | 302,109 | `7add71718969fad9b2c53c14e557051f672a043b297c6fb6a9184c3d0174c34a` |
| `global_amb_glo.fev` | — | `1c48fe4e5a316885e28db32b9eeaf6bd629d1ea46ca77a5f016eb58b5df8fe52` |
| `glo_dog_bank00.fsb` | — | `5860fa971c00bdd471d3bb803cd176f8d01a6e9e39751e758f3ad904d467458f` |

## Observed facts

- The bytes after the FEV1 category tree (`FevFile.unparsed_bytes`) contain the
  event records. In `glo_dog.fev` the event section starts at file offset
  `0xae90`; the first event path is at `0xaea3` (length `0x15`, bytes
  `"/dog_bark_angry_loud\0"`), followed by `u32 flags = 0`, `u32 wave_count = 2`
  at `0xaebc`.
- Per wave record (example `/dog_bark_angry_loud`, bank `glo_dog_bank00`):
  two u32 before the wave string (`0`, `100` = volume), length-prefixed wave
  path (`glo_dog/ss_dog_angry_loud_2_02.wav`), length-prefixed wave bank
  (`glo_dog_bank00`), then `u32 sample_index`, `u32 duration_ms`.
- **Verification invariant:** the record's sample index must point at an FSB
  sample whose name matches the wave basename (tolerating 30-byte truncation).
  Applied to all 2,417 `.fev` files with the declared wave banks' tables this
  yields 10,511 events and 90,168 wave records with no failures; oracle and
  native FNV-1a 64 canonical digests match on all 2,417 files (`fev_events`
  parity TOTAL 2418 rows, 0 mismatches).
- Duplicate `global_amb_*` / `music_bank_*` FSB names exist in multiple
  locations (core, `core_ep1`, addins, and pack copies). The correct base-game
  copy is under `packages/core/audio/sound/`; using a shorter Addins copy gives
  mismatched sample tables and rejects valid events. Resolution precedence used
  by the check and runtime: `packages/core/audio/sound/` →
  `modules/single player/audio/sound/` → English VO dirs → other
  `packages/core/audio/` → other paths → `Addins/`.
- `glo_dog.fev` has 33 events; `/dog_bark_normal` has 8 wave variants
  (`ss_dog_bark_var_{1..3}_{01..03}`), `/dog_bark_angry_loud` 2,
  `/dog_bark_angry_loud_double` 2, breath/whine/howl/eat/growl events the rest
  (2–4 waves each). `global_amb_glo.fev` 161 events, `global_amb_wal.fev` 120,
  `global_amb_orz.fev` 51, `vfx_spells.fev` 119, `bdc_proving.fev` 19,
  `elven_ruins.fev` 3, `bhn_day_extra.fev` 4. `music.fev` has 268 events
  (522 waves), including `/music_ingame/DA_music_human_noble_a` (1 wave,
  `ingame_music/DA_m_human_noble_a.wav`), `/music_ingame/slaver_conv` (4),
  `/music_ingame/DA_music_mage_origin_a` (5), `/music_ingame/DA_music_Tower_c`
  (2), and `/music_ingame/slides` (10 waves; a compilation, not a theme).
- `music.fev` declares wave banks `music_notstream_sting`,
  `music_bank_strm_new`, `music_bank_strm_death`; category strings include
  `master`, `music`, `stinger`, `precache` and state/switch names
  (`Human_noble_origin`, `combat`, `Death`, `#music:<state>`,
  `#duck:music,500,0,1000,-15`, …). `music_cutscene.fev` has 0 wave banks and
  0 waves; its 13,374 unparsed bytes are switch/stinger logic, not audio.
- Engine facts from DAODecomp (GOG 1.05.13263.0, read-only reference):
  - `CCArea` reads the ARE `MusicPreset` field (`CCArea.cpp:2887`, function
    `CCArea::LoadArea` area); `SoundManager::SetMusicIntensity(float, float)`
    is declared at `SoundManager.h:121` / implemented around
    `SoundManager.cpp:854`, called by `CCTrigger.cpp:275/418` and script
    command `SoundCommand.cpp:7851` (`SetMusicVolumeStateByTag`).
  - `CCSoundObject` (`include/CCSoundObject.h`, ctor `0x007C1F10`, size
    `0x4B0`, vftable `0x00B2208C`) stores `sound` at `+0x444`, `reverbPreset`
    `+0x460`, `volume` `+0x47C`, `pitch` `+0x480`, `fadeInMs` `+0x484`,
    `fadeOutMs` `+0x488`, `maxDistanceMult` `+0x48C`, cone fields `+0x490..+0x498`,
    `priority` `+0x49C`, `active` `+0x4A0`, `playingAsked` `+0x4A1`,
    `inWorld` `+0x4A2`, `occludable` `+0x4A3`; `SetActive(unsigned char inWorld)`
    creates/destroys the event instance (`CCArea::SetSoundsAndMusicActive`).
  - `CVirtualMachineCommands::PLAYSOUNDSET` (`ScriptCommand.cpp:10062`,
    address `0x006624C0` within this build's code ordering) signature is
    `(object, int soundSet, float volume=0)`; it calls
    `CCCreature::PlaySoundSet(soundSet, volume, false)`. Our VM records the
    call as a `sound_set` dispatched event; the id is not yet mapped to GDA rows.
  - `CMusicThemeContent_FMOD` converts `music/Theme_Name` into project `music`
    and theme group `Theme_Name`; `SetTheme` is at `CContent_FMOD.cpp:1772`.
- ARE `SoundList` rows carry `Sound` (logical event path), `Volume` (dB),
  `FadeIn`/`FadeOut` (ms), `MaxDistanceMult`, `ConeInside/Outside`,
  `ConeVolume`, `Pitch`, `Priority`, `Occludable`; Python and native
  `AreaObject` parse them now. Measured examples in
  `bhn100ar_castle_cousland.are`: `sfx_ext_torch_lp` Volume −4 dB, FadeOut 34 ms,
  MaxDistanceMult 1, Priority 61, Occludable true; `amb_ext_bell1_sgl` Volume
  0 dB, FadeIn 0, FadeOut 34 ms, Cone inside 160°, outside 180°, ConeVolume
  −60 dB, Priority 230.
- Pre-rendered cut movies: `.bik` files are `binkvideo` + `binkaudio_dct`
  48 kHz stereo, but the decoded track of `hn_intro_pt01` (1,328,640 frames)
  has **peak sample 0** (silent). Cut dialogue VO for `bhn100cs_intro.cut`
  comes from `modules/single player/audio/vo/en-us/vo/bhn100dg_introduction.fsb`
  (line `51549`, decoded 456,192 frames, peak 20,260).

## Inferences / unknowns

- INFERENCE: ARE `_em`/`_scr`/`_lan` event suffixes are quest/script variants of
  the same base leaf as `_lp`/`_sgl` event records; mode-normalised leaf
  matching resolves 244 placements that exact matching misses. Directory
  matching resolves shared-emitter layers (waterwheel) but the intended layer
  mix weights are inferred.
- INFERENCE: `MusicPreset` theme names correspond to `music.fev` event leaf
  names by token match; verified for `Human_noble_origin`, `Landsmeet_slaver`,
  `Landsmeet_ARL` (main `da_m_arl_castle_a1`, combat `DA_m_arl_castle_c`),
  `ARL_Eamon_village_day`, `city_elf`, `Dwarf_Noble_Origin`. The authoritative
  mapping lives in the FMOD event tree and `CMusicThemeContent_FMOD` state
  machine, which is not decoded.
- Observed: `music.fev` carries combat tracks alongside ambient themes; `_c`,
  `_c1`, `_c2` and `combat` leaves are fight playlists (`da_m_arl_village_c`,
  `DA_m_arl_castle_c`, `DA_music_denerim_c`, `DA_music_Tower_c`,
  `da_m_tavern_c`, `DA_music_pre_kwilds_c`, `DA_music_lot_village_c`,
  `DA_music_nb_forest_c2`, `DA_music_par_pro_c`, `DA_m_par_gang_c`,
  `DA_music_IM_dungeon_c`, `DA_m_URN_haven_c`, `DA_music_fade_c2`,
  `DA_music_docs_c`, `deep_roads_combat`, `DA_music_boss_c1`,
  `DA_music_final_boss_c`, `DA_m_miniboss_c`). The original `CContent_FMOD`
  switches the theme group to its `combat` event in combat and back to `main`.
- Observed dog ambience: `global_ambience/exterior_ambience/3d_placeables/
  3d_areaeffect/amb_int_dog_sgl` resolves to `amb_ext_dog_sgl` (16 `amb_ext_*dog`
  waves) and `amb_int_wardog_sgl` to `amb_ext_wardog_sgl` (15 waves) in
  `global_amb_glo.fev`; the matching events are random one-shot variants.
- Observed dog cut sounds: `glo_dog.fev` sound definitions use `ss_dog_*` and
  `vo_dog_*` names; `glo_dog/dog/vo/vo_dog_whine_sad` maps to event
  `/dog_whimper` (`ss_dog_whimper_sad_*` waves); `glo_amb_creat` cut
  `.../c_cs_wwolf_howl` maps to `/custom/c_wwolf/wolf` (`wolf.wav`), and
  `music/Prelude_kingscamp/kill_dog` maps to `/music_ingame/killdog`
  (`par_droad_c2_trail.wav`).
- Observed animation-event sound (`.evt`, GFF4 list `4020`): event id 20 holds
  a sound event path in the string field; id 14 holds footstep material tokens
  (`|Left|Scuff`). `dog00cr_main.dlg` line 175 embedded cut has no VO
  (`no_vo_in_game=1`, strref 227243 absent from `dog00cr_main.fsb`); its cut
  track type 4 clip `c_dog.com_cavort__0` resolves to `c_dog.com_cavort.evt`
  with id-20 sound events at 0.27, 2.07 and 2.90 s:
  `glo_dog/dog/ss/ss_dog_bark_excited` (event `/new_dog_bark`, sample
  `glo_dog/glo_creat_big_dog_bark_2.wav`, 10,688 samples @ 11,025 Hz).
- UNKNOWN: sound-set GDA row semantics (`sse_ss_dog*.gda`, `sst_ss_dog*.gda`,
  `playersoundsets.gda`); barks are drawn uniformly across all decoded dog
  bark/howl/yelp waves. `PlaySoundSet` ignores `soundSet` and `volume`.
- UNKNOWN: Bink audio tracks of the remaining `.bik` movies were not measured
  individually; the mixer treats tracks with peak ≤ 4 as silent.
- UNKNOWN: 84 placed ambience sounds remain unresolved (no event and no bank
  sample family match), dominated by `amb_podsquish_em` (41) and
  `amb_rootcreak` (34).
