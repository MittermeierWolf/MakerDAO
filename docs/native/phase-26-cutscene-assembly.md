# Phase 26 — Cutscene assembly (`.cut` → `.cub` → `.ani`)

Status: assembly implemented (Python + native). Resolves a `.cut` down to the `.ani`
clips, builds a playable *plan*, and samples the channels at an instant `t`. It still
does not compose the skeleton bind or associate `.cub` nodes with actors.

## What it does

Given a `.cut` stage:

1. reads the stage (`cutscene.py`) — tag, duration, `.cub`, actors, and curves;
2. resolves the `.cub` (`cub.py`) — nodes, clips, weights, and links;
3. resolves each `.ani` clip of the `.cub` (`animation.py`) — duration, channels, digest;
4. builds a `CutScenePlan` with nodes (name, clip, weight, links, clip summary),
   actors (tag, template, index), and the list of missing clips;
5. sampling: `sample_at(plan, t)` returns `(node, channel, type, value)` from all
   clips; `timeline(plan)` returns the sorted union of keyframe times.

Nothing is inferred about which blend tree node belongs to which actor: nodes and actors
are reported as the files declare them, and clips that do not resolve go into
`missing` (without aborting the assembly).

## Digest contract

Two FNV-1a64 digests, identical in Python and C++:

- **plan**: tag, duration, `.cub` file/name, and per node name/clip/weight/4
  links (+ clip presence, duration, and number of channels), `missing` list, and the
  actors (tag/template/index).
- **samples at `t`** (0.5 s by default): count and, per sample, node index,
  channel name, type (`rotation`/`translation`), and the components (4 or 3).

## Tools

```bash
native/build/dao-assemble "<root>" --cut 100082_morrigan_enters.cut --verbose
native/build/dao-assemble "<root>" --scan --limit 50
PYTHONPATH=src .venv/bin/python native/tools/compare_assembly.py "<root>" --limit 10
```

`dao-assemble --cut` prints tag, duration, `.cub`, number of nodes/clips/missing,
actors, `plan=<digest>`, and `samples@T=<digest>`.

## Validation

- `100082_morrigan_enters.cut`: 63 nodes, 62 resolved clips, **0 missing**, 7
  actors; 7,129 channel samples at `t=0.5`; 4,601 distinct times in the timeline;
  `plan=0475b5ed5e9441cb`, `samples@0.5=e9d5929601196718` (Python = native).
- `compare_assembly.py` over the real cutscenes: plan and sample digests
  identical (0 divergences). The Python side is slow (~20 s per cutscene, since it
  decodes dozens of `.ani`), so the comparator accepts `--limit`.
- Tests: `tests/test_cutscene_assembly.py`.

## Rendering a frame (`dao-view --cut`)

`dao-view` accepts `--cut <name.cut> [--node <i>]` and picks the clip from the `.cub`
(first node with a clip or the requested index), composing it over the skeleton bind
and deforming the mesh — the same path as `--anim`, but with the clip coming from the
cutscene:

```bash
native/build/dao-view "<root>" --model c_doga_0 --cut 100082_morrigan_enters.cut \
    --node 11 --time 0.4 --offscreen dog.bmp
# cutscene  cub 100082_morrigan_enters.cub node transition_80_2 clip c_dog.tailwag_exit.ani
# animation c_dog.tailwag_exit.ani t=0.4/0.666667
# wrote "dog.bmp" (640x640, 6663 vertices, 9272 triangles)
```

The model is still **chosen outside the `.cut`**: the stage actors are staging
placeholders (`tools_null` in this file: `MASTER`, `Primary Camera`, `OWNER`,
`PLAYER`, `HENCHMAN 1/2`, `HENCH:gen00fl_dog`), so the node↔actor binding is not
in the file. For the clip `c_dog.tailwag_exit.ani` the complete pair is
`c_doga_0.mmh` (81-node rig, matches 79/79 channels) + `c_dog_0.msh` (referenced
by the `.mmh` itself).

Visual evidence: frames at t=0.00/0.20/0.40/0.60 s of the clip show the dog
intact and with continuous movement (no tears, collapse, or scale change),
checked by inspecting the images in `native/build/scratch/cutscene_dog*`.

## Open

- Node ↔ actor binding is resolved in phase 44: `ActionPlayAnimation` (type 4)
  tracks name `.cub` node names directly (`0x1518`), with speed/offset/weight
  curves; the model still comes from the area/object template (phase 29).
- Camera via `CURV` and continuous playback is sampled in phase 44
  (`dao-cutplay`, `cutscene_playback`); wiring it into a rendered frame is open.
