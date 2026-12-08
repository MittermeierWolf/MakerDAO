from __future__ import annotations

import math

from dao_port.animation import ROTATION, TRANSLATION, Animation, AnimationChannel, Keyframe
from dao_port.cutscene import CutActor
from dao_port.cutscene_assembly import (
    AssembledNode,
    ClipSummary,
    CutScenePlan,
    canonical_bytes,
    digest_plan,
    digest_samples,
    fnv1a64,
    sample_at,
    timeline,
)


def _animation() -> Animation:
    return Animation(
        name="walk",
        length=1.0,
        channels=(
            AnimationChannel(
                "root_rotation",
                ROTATION,
                (Keyframe(0.0, 0, (0.0, 0.0, 0.0, 1.0)), Keyframe(1.0, 65535, (0.0, 1.0, 0.0, 0.0))),
            ),
            AnimationChannel(
                "root_translation",
                TRANSLATION,
                (Keyframe(0.0, 0, (0.0, 0.0, 0.0)), Keyframe(1.0, 65535, (1.0, 2.0, 3.0))),
            ),
        ),
        digest=0x1234,
    )


def _node(
    name: str = "transition_0_0",
    clip: str = "mh.walk.ani",
    has_animation: bool = True,
    links: tuple[int, int, int, int] = (0, 0, 0, 1),
    weight: float = 1.0,
) -> AssembledNode:
    anim = _animation() if has_animation else None
    summary = (
        ClipSummary(clip, anim.length, len(anim.channels), anim.digest) if anim is not None else None
    )
    return AssembledNode(name, clip, weight, links, summary, anim)


def _default_nodes() -> tuple[AssembledNode, ...]:
    return (_node(),)


def _default_actors() -> tuple[CutActor, ...]:
    return (CutActor(tag="MASTER", template="tools_null", index=0, tracks=()),)


def _plan(
    tag: str = "gen00cs",
    duration: float = 5.0,
    cub_file: str = "012.cub",
    cub_name: str = "012",
    nodes: tuple[AssembledNode, ...] | None = None,
    actors: tuple[CutActor, ...] | None = None,
    missing: tuple[str, ...] = (),
) -> CutScenePlan:
    return CutScenePlan(
        tag=tag,
        duration=duration,
        cub_file=cub_file,
        cub_name=cub_name,
        nodes=_default_nodes() if nodes is None else nodes,
        actors=_default_actors() if actors is None else actors,
        missing=missing,
        digest=0,
    )


def test_canonical_is_deterministic() -> None:
    assert canonical_bytes(_plan()) == canonical_bytes(_plan())
    assert digest_plan(_plan()) == fnv1a64(canonical_bytes(_plan()))


def test_digest_tracks_plan_structure() -> None:
    base = _plan()
    assert digest_plan(base) != digest_plan(_plan(tag="other"))
    assert digest_plan(base) != digest_plan(_plan(duration=9.0))
    assert digest_plan(base) != digest_plan(_plan(missing=("gone.ani",)))
    other = _node(has_animation=False)
    assert digest_plan(base) != digest_plan(_plan(nodes=(other,)))


def test_digest_distinguishes_actor_order() -> None:
    a = CutActor(tag="A", template="t", index=0, tracks=())
    b = CutActor(tag="B", template="t", index=1, tracks=())
    assert digest_plan(_plan(actors=(a, b))) != digest_plan(_plan(actors=(b, a)))


def test_sample_at_interpolates_channels() -> None:
    plan = _plan()
    start = sample_at(plan, 0.0)
    assert start[0][1:] == ("root_rotation", ROTATION, (0.0, 0.0, 0.0, 1.0))
    assert start[1][1:] == ("root_translation", TRANSLATION, (0.0, 0.0, 0.0))
    mid = sample_at(plan, 0.5)
    rotation = mid[0][3]
    assert abs(math.hypot(*rotation) - 1.0) < 1e-9
    for got, want in zip(rotation, (0.0, math.sqrt(0.5), 0.0, math.sqrt(0.5))):
        assert abs(got - want) < 1e-9
    assert mid[1][3] == (0.5, 1.0, 1.5)


def test_sample_at_skips_nodes_without_animation() -> None:
    plan = _plan(nodes=(_node(has_animation=False),))
    assert sample_at(plan, 0.5) == ()


def test_timeline_is_sorted_union() -> None:
    assert timeline(_plan()) == (0.0, 1.0)


def test_digest_samples_depends_on_time() -> None:
    plan = _plan()
    assert digest_samples(plan, 0.0) != digest_samples(plan, 0.5)
    assert digest_samples(plan, 0.5) == digest_samples(plan, 0.5)
