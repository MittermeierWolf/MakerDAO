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
