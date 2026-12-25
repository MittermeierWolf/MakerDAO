from __future__ import annotations

from dao_port.cub import CubNode
from dao_port.cut_audit import (
    EMPTY_CUB,
    MISSING_CLIP,
    MISSING_CUB,
    MISSING_POSE,
    MISSING_TRANSITION,
    POSE_MINUS_ONE,
    UNBOUND_ACTOR,
    AreaTagSet,
    audit_scene,
)
from dao_port.cutscene import CutActor, CutScene


def _actor(
    tag: str,
    *,
    index: int = 1,
    mapping: str = "",
    creature: str = "",
    pose: int = -1,
    previous_pose: int = -1,
    transition_delay: float = 0.0,
) -> CutActor:
    return CutActor(
        tag=tag,
        template="tools_null",
        index=index,
        tracks=(),
        mapping_tag=mapping,
        pose=pose,
        previous_pose=previous_pose,
        transition_delay=transition_delay,
        creature=creature,
    )


def _scene(*actors: CutActor) -> CutScene:
    return CutScene(
        end_script="",
        cub="test.cub",
        duration=1.0,
        fps=30,
        curves=(),
        actors=actors,
    )


def _node(name: str, clip: str = "test.ani") -> CubNode:
    return CubNode(name=name, clip=clip, weight=1.0, links=(-1, -1, -1, -1))


def _area(creatures: tuple[str, ...] = ("bhn100cr_guard1",), others: tuple[str, ...] = ("door1",)) -> AreaTagSet:
    return AreaTagSet(
        area="test.are",
        creature_tags=frozenset(creatures),
        all_tags=frozenset((*creatures, *others)),
    )


def test_pose_minus_one_and_missing_pose_transition_nodes() -> None:
    scene = _scene(
        _actor("Primary Camera", pose=-1),
        _actor("bhn100cr_guard1", mapping="bhn100cr_guard1", pose=9, previous_pose=0),
        _actor("bhn100cr_guard1", mapping="bhn100cr_guard1", pose=3, previous_pose=2),
        _actor("bhn100cr_guard1", mapping="bhn100cr_guard1", pose=5),
    )
    nodes = (_node("pose_9"), _node("pose_3"))
    findings = audit_scene(
        scene,
        nodes,
        source="cut:test.cut",
        cut_name="test.cut",
        cub_name="test.cub",
        area_tags=_area(),
    )
    kinds = [(f.kind, f.actor_index, f.node) for f in findings]

    assert (POSE_MINUS_ONE, 0, "") in kinds
    # pose 9 exists but transition_0_9 and pose_0 do not.
    assert (MISSING_POSE, 1, "pose_0") in kinds
    assert (MISSING_TRANSITION, 1, "transition_0_9") in kinds
    # previous pose 2 and transition_2_3 are missing; current pose 3 exists.
    assert (MISSING_POSE, 2, "pose_2") in kinds
    assert (MISSING_TRANSITION, 2, "transition_2_3") in kinds
    assert not any(f.kind == MISSING_POSE and f.node == "pose_3" for f in findings)
    # pose 5 is absent entirely.
    assert (MISSING_POSE, 3, "pose_5") in kinds


def test_missing_clip_only_reported_for_used_nodes() -> None:
    scene = _scene(
        _actor("bhn100cr_guard1", mapping="bhn100cr_guard1", pose=1, previous_pose=0),
    )
    nodes = (
        _node("pose_1", "present.ani"),
        _node("pose_0", "missing.ani"),
        _node("transition_0_1", "missing_transition.ani"),
        _node("transition_9_9", "unused_missing.ani"),
    )
    findings = audit_scene(
        scene,
        nodes,
        source="cut:test.cut",
        cut_name="test.cut",
        cub_name="test.cub",
        area_tags=_area(),
        clip_exists=lambda name: name == "present.ani",
    )
    missing_clips = [(f.node, f.detail) for f in findings if f.kind == MISSING_CLIP]
    assert [node for node, _ in missing_clips] == ["pose_0", "transition_0_1"]
    assert not any(f.node == "pose_1" for f in findings if f.kind == MISSING_CLIP)


def test_missing_cub_skips_actor_node_checks() -> None:
    scene = _scene(_actor("bhn100cr_guard1", pose=4))
    findings = audit_scene(
        scene,
        None,
        source="cut:test.cut",
        cut_name="test.cut",
        cub_name="gone.cub",
        cub_status="missing",
        area_tags=_area(),
    )
    assert [f.kind for f in findings] == [MISSING_CUB]
    assert findings[0].cub == "gone.cub"


def test_unbound_actor_classification() -> None:
    scene = _scene(
        _actor("bhn100cr_guard1", mapping="bhn100cr_guard1", pose=0),  # bound
        _actor("bhn100cr_missing", mapping="bhn100cr_missing", pose=0),  # unbound
        _actor("bhn100cr_door", mapping="bhn100cr_door", pose=0),  # non-creature
        _actor("OWNER", pose=0),  # role
        _actor("PLAYER", pose=0),  # role
        _actor("HENCHMAN 1", pose=0),  # party role
        _actor("Conversation Camera", pose=-1),  # tool role
        _actor("MASTER", pose=-1),  # tool role
    )
    findings = audit_scene(
        scene,
        (),
        source="cut:test.cut",
        cut_name="test.cut",
        area_tags=_area(others=("door1", "bhn100cr_door")),
    )
    unbound = [f for f in findings if f.kind == UNBOUND_ACTOR]
    assert [(f.actor_index, f.role) for f in unbound] == [
        (1, "unbound_actor"),
        (2, "non_creature_area_object"),
    ]


def test_empty_cub_is_distinct_from_missing_cub() -> None:
    scene = _scene(_actor("bhn100cr_guard1", pose=0))
    findings = audit_scene(
        scene,
        None,
        source="dlg:test.dlg:line1",
        cut_name="embedded",
        cub_name="",
        cub_status="empty",
        dialogue="test.dlg",
        line=1,
    )
    assert [f.kind for f in findings] == [EMPTY_CUB]


def test_template_and_helper_actor_roles() -> None:
    scene = _scene(
        _actor("gen00fl_alistair", mapping="gen00fl_alistair", pose=0),
        _actor("VFX 1", pose=-1),
        _actor("bhn100cr_missing", mapping="bhn100cr_missing", pose=0),
    )
    findings = audit_scene(
        scene,
        (),
        source="cut:test.cut",
        cut_name="test.cut",
        area_tags=_area(),
        template_exists=lambda name: name == "gen00fl_alistair",
    )
    unbound = [f for f in findings if f.kind == UNBOUND_ACTOR]
    assert [(f.actor_index, f.role) for f in unbound] == [
        (0, "utc_template_actor"),
        (1, "helper_actor"),
        (2, "unbound_actor"),
    ]


def test_area_unknown_is_not_reported_as_unbound() -> None:
    scene = _scene(_actor("bhn100cr_someone", mapping="bhn100cr_someone", pose=0))
    findings = audit_scene(
        scene,
        (_node("pose_0"),),
        source="cut:test.cut",
        cut_name="test.cut",
        area_tags=None,
    )
    assert findings == []
