# Phase 127 — Audio playback: ambience, music, creature barks, cut sound/VO

## Summary

The viewer now mixes real audio in real time through one SDL2 48 kHz stereo
device instead of queueing only cutscene dialogue lines:

- **Ambient emitters**: every active ARE `SoundList` entry is resolved to its
  `.fev` event wave table (falling back to the project bank or sibling global
  ambience banks) and played as a positional loop or a periodically re-triggered
  one-shot.
- **Music**: the ARE `MusicPreset` selects a `music.fev` event, decoded from the
  wave bank and looped under the ambient/voice mix.
- **Creature sound sets**: creature templates' UTC `SoundSet` values bind idle
  vocalisations. Mabari/dogs (`ss_dog`, `ss_dog_generic`, `ss_wardog`,
  `ss_dog_ambient`) use the 23 bark/howl/yelp wave variants decoded from
  `glo_dog.fev` / `glo_dog_bank00.fsb`.
- **Cut scenes**: type-31 `ActionSound` events now play from the FEV event table,
  and dialogue VO from the VO FSB banks plays during pre-rendered `.bik` movies
  (the shipped Bink audio track is silent and no longer suppresses VO).
- **Options**: the Audio sliders (SFX / Dialogue / Music disabled + volume)
  drive mixer category gains; pause-menu OK applies them live.
- Extra script hook: `PlaySoundSet` (479) is recorded as a `sound_set` event and
  triggers an immediate vocalisation for the tagged creature.

## FEV event table (DIV-3 partial)

The opaque tail of a FEV1 file contains the compiled event → wave records.
They are decoded and validated against the declared wave banks' FSB sample
tables (bank name declared in the file, sample index pointing at the matching
sample):

```
event path (length-prefixed string containing '/')
u32 flags, u32 wave_count
per wave:
  u32 event flags, u32 volume        (volume read from the word before the wave string)
  string wave path ("project/sample.wav")
  string wave bank name
  u32 sample index, u32 duration_ms
```

Numbers verified against the full install:

- `2417` loose `.fev` files → `10,511` events / `90,168` waves.
- `glo_dog.fev` (sha256 `4e0a6ecdedd8fe26f741011336b64c63340aa6799a9fffe14612ff3db82d070c`,
  54,347 bytes): 33 dog events (barks, growls, whines, howls, panting, eating).
- `music.fev` (sha256 `7add71718969fad9b2c53c14e557051f672a043b297c6fb6a9184c3d0174c34a`,
  302,109 bytes): 268 events / 522 waves.
- `global_amb_glo.fev` 161 events, `global_amb_wal.fev` 120,
  `global_amb_orz.fev` 51, `vfx_spells.fev` 119, `bdc_proving.fev` 19,
  `elven_ruins.fev` 3, `bhn_day_extra.fev` 4.
- `fev_events` parity check (oracle + native, all `.fev`): 2418 rows
  (2417 files + TOTAL), matched 2418, mismatched 0, TOTAL events 10511,
  waves 90168.

## Ambience resolution coverage

Area `SoundList` entries are matched against the decoded event table:

1. exact event-path suffix (`global_amb_glo/.../amb_ext_bell1_sgl`);
2. mode-normalised leaf family (`_em`/`_scr`/`_lan` vs `_lp`/`_sgl` events);
3. leaf-token subset (`amb_nan_dog_sgl` → `/amb_dog_sgl`);
4. shared-event directory layers (waterwheel emitter layers);
5. project bank sample family, including sibling `global_amb_*` banks.

Measured on all 346 areas (`5313` active placed sounds):

| resolution | count |
|---|---:|
| exact event | 4615 |
| family (`_em`/`_lp`/`_sgl` normalised) | 244 |
| directory / layers | 284 |
| leaf-token subset | 85 |
| bank family | 1 |
| **resolved** | **5229 (98.4 %)** |
| unresolved | 84 |

Dominant unresolved: `amb_podsquish_em` (41 placements), `amb_rootcreak`
(34), `sfx_wtrfall_lrgmd1_lp` (5); the remaining 4 are single placements.
Those names have no matching event or sample in the extracted bank family
(no `podsquish`/`rootcreak` samples exist in any FSB table scanned).

Live smoke measurements:

- `den360ar_slaver_compound`: 8/8 emitters resolved, 6 loops + 2 one-shots,
  music theme `Landsmeet_slaver` → event `/music_ingame/slaver_conv`.
- `bhn100ar_castle_cousland`: 74/74 emitters resolved, 66 loops + 8 one-shots,
  music theme `Human_noble_origin` → event
  `/music_ingame/DA_music_human_noble_a` (`DA_m_human_noble_a.wav`), creatures
  `gen00fl_dog` (`ss_dog`, 23 waves) and `house_cat` (`ss_cat`, 3 waves).

## Music

`MusicPreset` (96 distinct values across areas) is split into project (`music`)
and theme; the theme is token-matched against `music.fev` event leaf names
(`DA_music_human_noble_a`, `Eamon_saved`, `slaver_conv`, …), excluding
`slides`/`blank`/stinger/death events. The matched event's first wave is decoded
from `music_bank_strm_new.fsb` / `music_bank_strm_death.fsb` (MP3) and looped
in the `Music` category with a 1 s fade-in.

Limitations: the FMOD music state machine/switch graph (`#music:` states,
combat/death transitions, ducking directives, `SetMusicIntensity` triggers) is
not decoded; multi-wave events loop their first segment; matching is heuristic
rather than a decoded FMOD event tree.

## Cut scenes and pre-rendered movies

- `bhn100cs_intro.cut`: `hn_intro_pt01` Bink track decoded to 1,328,640 frames
  with **peak 0** (silent), so movie audio is not queued; cut VO
  `bhn100dg_introduction/51549_m` decoded 456,192 frames peak 20,260 and plays
  alongside the movie, ambience and music. `ActionSound` type-31 events trigger
  at their start time and stop on cut end/skip.
- General Bink decode remains in `viewer/audio.cpp` (`decode_bink_audio`); a
  non-silent track (peak > 4) is played on the `Movie` slot without stopping
  VO or the soundscape. Measured loudness for all 57 `.bik` files was not
  rechecked beyond `hn_intro_pt01`.
- `PlaySoundSet` (479) dispatches a `sound_set` event from the script VM in
  both the Python oracle and native VM; the loop triggers a bark for the
  tagged creature.

## Mixer implementation

- `native/src/viewer/audio_runtime.cpp` adds `VoiceAudioOutput::Impl`: one SDL
  audio device (`48000 Hz`, `S16SYS`, 2 ch, 1024-frame callback), a locked
  voice list (192-voice cap), category gains from Options (`Sfx=1.0`,
  `Ambient=0.9`, `Music=0.7`, `Voice=1.0`, `Movie=0.9`, `Ui=1.0` bases), per-voice
  fade gain, and positional attenuation/equal-power pan against the listener
  pose (camera eye/right or player x/y + camera yaw; 2 m..35 m*MaxDistanceMult).
- All clips are decoded once and cached (`PcmClip`, mono or stereo at 48 kHz):
  FSB MP3 via FFmpeg, IMA ADPCM via `dao::audio::decode_ima_adpcm` with linear
  resampling. FEV/FSB tables are cached per process; bank tables are read from
  the header + info table only (no full bank load).
- ARE sound-object fields `Volume`, `Pitch`, `FadeIn`, `FadeOut`,
  `MaxDistanceMult`, `ConeInside/Outside`, `ConeVolume`, `Priority`,
  `Occludable` are parsed in native and Python (`AreaObject`), and
  `AreaTemplate.SoundSet` is parsed in both for creature binding.
- Cutscene slots keep old semantics: `play` replaces the Voice slot,
  `play_movie`/`stop_movie` owns the Movie slot, `stop` clears Voice + Movie +
  cut sounds only; ambient loops and music continue.

## Verification commands

```fish
# audio debug log + raw 48 kHz stereo S16 dump (scratch inside repo)
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy DAO_AUDIO_DEBUG=1 \
  DAO_AUDIO_DUMP=native/build/scratch/audio.raw \
  native/build/dao-area-view "$DAO_ROOT" --area bhn100ar_castle_cousland \
  --interactive --rooms --props --player player_placeholder_elf_m \
  --waypoint bhn000mn_pantry --frames 250 --width 80 --height 45
ffmpeg -hide_banner -f s16le -ar 48000 -ac 2 -i native/build/scratch/audio.raw \
  -af volumedetect -f null -

# pre-rendered cut with silent Bink audio + VO bank
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy DAO_AUDIO_DEBUG=1 \
  native/build/dao-area-view "$DAO_ROOT" --area bhn100ar_castle_cousland \
  --cut bhn100cs_intro.cut --interactive --frames 120 --width 160 --height 90

PYTHONPATH=src .venv/bin/python native/tools/parity.py --root "$DAO_ROOT" \
  --only fev_events --only fev_scan --only fsb_scan
```

Observed dumps: bhn100ar 18.28 s, mean −25.6 dB / max −10.5 dB; den360ar 3.48 s,
mean −23.2 dB / max −3.8 dB; cut run 3.59 MB, with `cut movie hn_intro_pt01
audio silent ... peak=0` and `cut voice ... peak=20260` in the log.

## Follow-up fixes — human noble sewage / intro skip

Reported issues: Human Noble castle save/new game had a loud "ploppy" water
loop drowning the low music; skipping the intro with Escape left the intro
music playing.

Root causes and fixes:

1. **Loop variants were all started per emitter.** `ResolvedEvent.refs` holds
   *random variants* for normal FEV events, but the loop binder started a
   voice for every variant: 49 torch emitters × 3 variants = 147 loops and 14
   sewer emitters × 4 variants = 56 loops. That made the sewer event 4× too loud
   and filled the 192-voice cap so new cut sounds (`add_voice_locked`) returned
   id 0 and were silent. Non-layered loop events now pick ONE random variant
   per placed emitter (`bhn100ar`: 66 loop emitters → 66 loop voices; layered
   directory events still start all layers).
2. **No wall/floor occlusion.** The 14 `amb_ext_sewer_lp` emitters are placed
   in sewer/cellar rooms at 0 dB while the pantry/listener is in room 9; with
   linear 35 m falloff they leaked through every wall. `bind_area` now runs
   after `ensure_walk_body()` (collision soup exists) and stores each emitter's
   `collision_room_at(...)` room id; spatial falloff is squared over 25 m ×
   `MaxDistanceMult` and voices in a different room than the listener get a
   further ×0.06 occlusion factor. Measured in `bhn100ar`: listener room 9,
   sewer rooms 48/55/47/59/58/46/45/51 (and -1 outdoors), all attenuated to
   inaudibility at the pantry; the no-cut dump peak dropped from the previous
   loud mix to 3,286 (−20 dBFS) with mean ambience/music around −30 dBFS.
3. **Intro cut tracks failed to resolve.** Cut `ActionSound` paths like
   `game_intro/game_intro/game_intro` and
   `bed100cs_intro/bed100cs_intro/bed100cs_intro` do not match their FEV event
   leaves (`/DA_intro_v8`, `/bed100_intro`). Added a cut-sound fallback in
   `resolve_cut_sound_locked`: when normal resolution fails, a project whose FEV
   has exactly one event (or whose bank has one sample) supplies the cut track.
   Verified resolutions: `game_intro` → `/DA_intro_v8` (`DA_intro_v8.wav`,
   10,248,768 stereo frames), `bhn100cs_intro` →
   `/bhn100cs_intro/bhn100cs_intro_sfx` (`DA_bhn100cs_intro.wav`),
   `bed100cs_intro` → `/bed100_intro`, `pre100cs_intro` → `/pre100cs_intro`,
   `den210cs_denerim_intro` → `/den210_den_intro`. State switches
   `music_cutscene/cutscene/*` stay unresolved (switch logic, not audio waves).
4. **Area sound bed played through cuts and persisted after skip.** A full-cut
   `ActionSound` track (start ≤ 0.05 s and span ≥ 5 s: `bhn100cs_intro`,
   `game_intro`, `bed100cs_intro`, …) is marked as the cut bed and fades the
   area music/ambience/creature bed to 0 over 0.12 s while it plays. Cuts that
   have no resolved full-cut soundtrack (most dialogue line cuts and
   `music/cutscene/*_switch` cuts) instead keep the area bed alive ducked to
   0.80 under VO — previously all sound except voice went silent on those
   cuts. Cut-sound Sfx slots and dialogue VO are never muted. The Escape skip
   path explicitly stops cut voices/movie audio before advancing; skip log:
   `cut playback: skipped with Escape` → `audio: stop cut/movie/voice slots
   stopped=1`, then the opening talk/cut starts (its own cut track triggers
   fresh).
5. **Escape keyup triggered a second skip/close.** The dialogue-cut Escape and
   close-conversation branches lacked the `down_state` guard, so the keyup after
   a script-cut skip closed the just-started opening talk. Both now require
   `down_state`; `DAO_SIM_INPUT="5:esc:1,6:esc:0"` skips only the intro cut and
   leaves the opening talk line cut running.
6. **Mix balance:** ambient category base 0.90 → 0.65, music base 0.70/0.75 →
   0.90 and music voice gain −3 dB → 0 dB so the area theme is not buried.
7. **Dog ambient emitters resolving to sibling mixes.** The global ambience
   directory `exterior_ambience/3d_placeables/3d_areaeffect` contains many
   placeable one-shots (`amb_ext_dog_sgl`, `amb_ext_wardog_sgl`, ratsqueak,
   bell, ...); `amb_int_dog_sgl`/`amb_int_wardog_sgl` missed exact/family match
   and fell into the directory layer fallback, mixing unrelated sibling events
   (so only some dog barks played). Directory matching now prefers the event
   sharing a distinctive leaf token: `amb_int_dog_sgl` →
   `/global_ambience/exterior_ambience/3d_placeables/3d_areaeffect/amb_ext_dog_sgl`
   (16 waves) and `amb_int_wardog_sgl` → `.../amb_ext_wardog_sgl` (15 waves).
   Dog creature idle refs also cover all `glo_dog` bark/howl/yelp/snarl/growl/
   grunt/whimper/whine events (58 waves, skipping constant growl and bite).
8. **Combat music.** `music.fev` ships combat playlists alongside the area
   themes: `_c`/`_c1`/`_c2`/`combat` events per theme (`da_m_arl_village_c`,
   `DA_m_arl_castle_c`, `DA_music_denerim_c`, `DA_music_Tower_c`,
   `da_m_tavern_c`, `DA_music_pre_kwilds_c`, `DA_music_lot_village_c`,
   `DA_music_nb_forest_c2`, `DA_music_par_pro_c`, `DA_m_par_gang_c`,
   `DA_music_IM_dungeon_c`, `DA_m_URN_haven_c`, `DA_music_fade_c2`,
   `DA_music_docs_c`, `deep_roads_combat`, boss/miniboss beds). Main theme
   resolution now skips combat leaves (previously a combat `_c` event could
   win over the ambient track); combat resolution scores theme + main-theme
   tokens with origin/area aliases (`human`/`city_elf`/`landsmeet` → `denerim`,
   dwarf noble → `pro`, dwarf commoner → `gang`, mage/circle → `tower`,
   dalish/nature → `forest`, etc.) and falls back to `DA_m_miniboss_c`.
   `update_soundscape` receives combat state (`ctx.player_body.combat_stance`),
   crossfades to the combat playlist over 0.35 s and holds 2.5 s before fading
   back to the main theme (`audio: music switch combat/main`). Verified in
   `bhn100ar`: `Human_noble_origin` main `/music_ingame/DA_music_human_noble_a`,
   combat `/music_ingame/DA_music_denerim_c`; walking into the larder rats
   logged `music switch combat ... DA_m_denerim_c.wav`; after the aggro group
   was killed (`party stance=0`) it switched back to `DA_m_human_noble_a.wav`.

9. **Dead/inactive creature sounds and cut-scene one-shots.** Creature vocal
   binding now skips creatures whose `Active` is false or whose health is 0
   (5 inactive dog placements such as the epilogue funeral/gauntlet dog and
   three wardogs in the post-siege castle no longer bark), and `update_locked`
   checks the bound `AreaObject` every frame: dead/inactive creatures stop
   their idle timers and any playing voice with that source tag; combat death
   also calls `notify_creature_dead(tag)`. Ambient `amb_ratsqueak_sgl` is now
   linked to the area's rat creature objects: with rats inactive/dead the
   pantry emitter is silent and its active one-shot voices stop; it resumes
   only while a rat object is alive. Dog ambient emitters are linked the same
   way when the area has dog creatures (dead/inactive dogs suppress the
   emitter) but remain for city/outdoor areas with no dog object. Ambient
   one-shot emitters and idle creature vocal timers are skipped while a cut is
   active (loop ambience/music continue; explicit script `PlaySoundSet` still
   fires and is treated as cut SFX when a cut bed is active). Dog idle interval
   raised to 12–32 s, range ×0.8, gain −3.5 dB to stop constant barking.
10. **Dog cut-scene sound definitions and fuzzy cut paths.** `glo_dog.fev`
    stores cut-scene sound definitions (`ss_dog_*`/`vo_dog_*`) whose names
    differ from the event leaves; cut paths like
    `glo_dog/dog/vo/vo_dog_whine_sad` failed although the waves are the
    `ss_dog_whimper_sad_*` samples. Added aliases for `whine_sad` →
    `/dog_whimper` (plus agree/excited/happy/bare-tooth-med), fuzzy leaf-token
    matching for `wwolf`/`wolf` (`glo_amb_creat/.../c_cs_wwolf_howl` →
    `/custom/c_wwolf/wolf`) and compact leaf matching
    (`music/Prelude_kingscamp/kill_dog` → `/music_ingame/killdog`).
    `vo_dog_whine_sad` now logs `event '/dog_whimper' wave
    'glo_dog/ss_dog_whimper_sad_02.wav'`; dog intro cut VO `dog00cr_main/168755_m`
    was already audible (frames 149760 peak 21551).

11. **Cut-scene animation `.evt` sound events.** Dog dialogue line 175
    (`dog00cr_main`, embedded cut `dog_1.stg` / `dog00cr_main.dlb`, 4.13 s)
    carries no VO sample: its `OWNER` type-23 track has `no_vo_in_game=1` and
    strref 227243 ("<desc>He bounces around you, barking excitedly.</desc>")
    has no `227243_m.wav` in `dog00cr_main.fsb` or anywhere in the install.
    The bark comes from the dog's animation clip `c_dog.com_cavort__0`: its
    `.evt` (`c_dog.com_cavort.evt`) has three id-20 sound events at 0.27,
    2.07 and 2.90 s, each naming `glo_dog/dog/ss/ss_dog_bark_excited`.
    `interactive_loop` now resolves each cut actor clip node to its `.evt`
    (strip a trailing `__<digits>` node-instance suffix, append `.evt`), caches
    id-20 `(time, sound path)` events, and fires crossed events through
    `play_cut_sound` with per-actor/track/clip playback cursors and a
    triggered-event set reset on cut change/loop. Verified on the line-175
    dialogue cut: `cut anim evt clip=c_dog.com_cavort__0 ... sounds=3`,
    `cut anim sound actor=2 clip=c_dog.com_cavort__0 clip_t=0.281 ...
    'glo_dog/dog/ss/ss_dog_bark_excited'`, resolution to `/new_dog_bark`
    (`glo_dog/glo_creat_big_dog_bark_2.wav`, 46,532 output frames) at
    0.28/2.08/2.92 s, three `cut sound voice ... added` entries.

Validation: clean build, ctest 52/52, pytest 517 passed / 20 skipped; headless
`bhn100ar` loaded-save dump with no cut; `game_intro.cut` Escape-skip log with
`stopped=1`; `bed100cs_intro` / `pre100cs_intro` / `den210cs_denerim_intro`
cut-sound resolution logs; `113900.cut` (no cut bed) dump keeps area music +
ambience audible under VO; `bhn100cs_intro` logs `bed=1` and plays its cut
track; dog emitter logs for `amb_int_dog_sgl`/`amb_int_wardog_sgl`; combat
music switch + switch-back logs in `bhn100ar_castle_cousland`; funeral area log
`creatures 0` (inactive dog skipped); loaded human-noble save produces no
`amb_ratsqueak_sgl` one-shots while rats are inactive; `12894_m_dog_muzzle`
resolves its `vo_dog_whine_sad` growl/whimper track.

## Known gaps / next

- Decode the FMOD event tree/routing and `music.fev` state machine
  (`SetMusicIntensity`, `#music:` switches, `#duck:` ducks, combat/death
  transitions); choose the right wave/segment for multi-wave music events.
- Read the sound-set GDA tables (`sse_ss_dog*`, `playersoundsets.gda`) for
  faithful bark selection/entry semantics; `PlaySoundSet` currently ignores
  sound-set id and volume.
- Add cones, occlusion/reverb (`ReverbPreset`, `CCSoundObject` cone fields),
  pitch, loop-point playback and crossfades; 84 unresolved ambience placements
  (`amb_podsquish_em`, `amb_rootcreak`, …).
- Move first-play clip decode off the audio callback/main frame if it causes a
  hitch (currently synchronous decode on first trigger) and bound the PCM cache.
- UI hover/click/footstep/combat event sounds are not wired to scripts; menu
  sounds (`gui.fsb`) not yet used.

## Files

- `native/src/viewer/audio_runtime.cpp` (new), `native/src/viewer/audio.hpp`,
  `native/src/viewer/interactive_loop.hpp`, `native/src/viewer/interactive_boot.{hpp,cpp}`,
  `native/src/viewer/hud.hpp`, `native/tools/dao-area-view.cpp`,
  `native/src/viewer/interactive_context.hpp`.
- `native/src/audio/fev.cpp`, `native/include/dao/audio/fev.hpp`,
  `src/dao_port/fev.py`, `native/tools/dao-fev-scan.cpp`,
  `native/tools/compare_fev_scan.py`, `native/tools/compare_fev_events.py`
  (new), `native/parity_manifest.json`, `native/tests/fev_tests.cpp` (new),
  `tests/test_fev.py`, `tests/test_parity_common.py`.
- `native/include/dao/world/area_objects.hpp`, `native/src/world/area_objects.cpp`,
  `src/dao_port/area_objects.py`, `native/include/dao/world/area_templates.hpp`,
  `native/src/world/area_templates.cpp`, `src/dao_port/area_templates.py`.
- `native/src/content/script_vm.cpp`, `src/dao_port/script_vm.py`.
- `native/CMakeLists.txt`.
