"""Assemble a playable cutscene from a ``.cut`` stage, its ``.cub`` and clips.

The stage (``dao_port.cutscene``) names a ``.cub`` blend tree; the tree's nodes
name ``.ani`` clips. This module resolves those references against the install
and builds a *plan*: the stage, the actors, and the blend tree with each node's
decoded clip. ``sample_at`` evaluates every clip at a given time (channel values
only, without a skeleton bind pose) so a renderer or tests can drive the scene.

Nothing here invents actor↔node bindings: nodes and actors are reported as the
files declare them, and unresolved clips/actors are listed in ``missing``.
"""

from __future__ import annotations

import struct as _struct
from dataclasses import dataclass
from pathlib import Path

from .animation import Animation, sample_channel
from .cub import CubNode, CubTree, read_cub_bytes
from .cutscene import CutActor, CutScene, read_cut_bytes
from .resource_manager import ResourceManager

FNV_OFFSET_BASIS = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
MASK64 = 0xFFFFFFFFFFFFFFFF


@dataclass(frozen=True)
class ClipSummary:
    file: str
    length: float
    channels: int
    digest: int


@dataclass(frozen=True)
class AssembledNode:
    name: str
    clip: str
    weight: float
    links: tuple[int, int, int, int]
    summary: ClipSummary | None
    animation: Animation | None


@dataclass(frozen=True)
class CutScenePlan:
    tag: str
    duration: float
    cub_file: str
    cub_name: str
    nodes: tuple[AssembledNode, ...]
    actors: tuple[CutActor, ...]
    missing: tuple[str, ...]
    digest: int


def _in_links(node: CubNode) -> tuple[int, int, int, int]:
    links = tuple(int(value) for value in node.links)
    if len(links) != 4:
        return (-1, -1, -1, -1)
    return (links[0], links[1], links[2], links[3])


def _load_clip(manager: ResourceManager, clip: str) -> Animation:
    resolution = manager.resolve(clip)
    if resolution.winner is None:
        raise FileNotFoundError(clip)
    return read_cub_clip(manager.read_resolution(resolution))


def read_cub_clip(data: bytes) -> Animation:
    from .animation import read_ani_bytes

    return read_ani_bytes(data)


def assemble(root: str | Path, cut_name: str) -> CutScenePlan:
    manager = ResourceManager(root, use_cache=True)
    cut_resolution = manager.resolve(cut_name)
    if cut_resolution.winner is None:
        raise FileNotFoundError(cut_name)
    scene: CutScene = read_cut_bytes(manager.read_resolution(cut_resolution))

    cub_resolution = manager.resolve(scene.cub)
    if cub_resolution.winner is None:
        raise FileNotFoundError(scene.cub)
    tree: CubTree = read_cub_bytes(manager.read_resolution(cub_resolution))

    missing: list[str] = []
    nodes: list[AssembledNode] = []
    for node in tree.nodes:
        animation: Animation | None = None
        summary: ClipSummary | None = None
        if node.clip:
            try:
                animation = _load_clip(manager, node.clip)
            except Exception:  # noqa: BLE001 - reported as missing, not fatal
                missing.append(node.clip)
            else:
                summary = ClipSummary(
                    file=node.clip,
                    length=animation.length,
                    channels=len(animation.channels),
                    digest=animation.digest,
                )
        nodes.append(
            AssembledNode(
                name=node.name,
                clip=node.clip,
                weight=float(node.weight),
                links=_in_links(node),
                summary=summary,
                animation=animation,
            )
        )

    plan = CutScenePlan(
        tag=scene.end_script,
        duration=scene.duration,
        cub_file=scene.cub,
        cub_name=tree.name,
        nodes=tuple(nodes),
        actors=scene.actors,
        missing=tuple(missing),
        digest=0,
    )
    return _with_digest(plan)


def _with_digest(plan: CutScenePlan) -> CutScenePlan:
    return CutScenePlan(
        tag=plan.tag,
        duration=plan.duration,
        cub_file=plan.cub_file,
        cub_name=plan.cub_name,
        nodes=plan.nodes,
        actors=plan.actors,
        missing=plan.missing,
        digest=digest_plan(plan),
    )


def canonical_bytes(plan: CutScenePlan) -> bytes:
    buf = bytearray()

    def put_int(value: int) -> None:
        buf.extend(_struct.pack("<i", value))

    def put_float(value: float) -> None:
        buf.extend(_struct.pack("<d", value))

    def put_str(text: str) -> None:
        encoded = text.encode("utf-8")
        put_int(len(encoded))
        buf.extend(encoded)

    put_str(plan.tag)
    put_float(plan.duration)
    put_str(plan.cub_file)
    put_str(plan.cub_name)
    put_int(len(plan.nodes))
    for node in plan.nodes:
        put_str(node.name)
        put_str(node.clip)
        put_float(node.weight)
        for link in node.links:
            put_int(link)
        if node.summary is None:
            put_int(0)
            put_int(0)
            put_float(0.0)
        else:
            put_int(1)
            put_float(node.summary.length)
            put_int(node.summary.channels)
    put_int(len(plan.missing))
    for clip in plan.missing:
        put_str(clip)
    put_int(len(plan.actors))
    for actor in plan.actors:
        put_str(actor.tag)
        put_str(actor.template)
        put_int(actor.index)
    return bytes(buf)


def fnv1a64(data: bytes) -> int:
    digest = FNV_OFFSET_BASIS
    for byte in data:
        digest ^= byte
        digest = (digest * FNV_PRIME) & MASK64
    return digest


def digest_plan(plan: CutScenePlan) -> int:
    return fnv1a64(canonical_bytes(plan))


def digest_samples(plan: CutScenePlan, t: float) -> int:
    """Digest of ``sample_at(plan, t)`` (node index, channel, kind, values)."""

    buf = bytearray()
    samples = sample_at(plan, t)
    buf.extend(_struct.pack("<i", len(samples)))
    for index, name, kind, value in samples:
        encoded = name.encode("utf-8")
        buf.extend(_struct.pack("<i", index))
        buf.extend(_struct.pack("<i", len(encoded)))
        buf.extend(encoded)
        encoded_kind = kind.encode("utf-8")
        buf.extend(_struct.pack("<i", len(encoded_kind)))
        buf.extend(encoded_kind)
        buf.extend(_struct.pack("<i", len(value)))
        for component in value:
            buf.extend(_struct.pack("<d", component))
    return fnv1a64(bytes(buf))


def sample_at(plan: CutScenePlan, t: float) -> tuple[tuple[int, str, str, tuple[float, ...]], ...]:
    """Channel values of every clip at ``t`` seconds, in plan order.

    Entries are ``(node_index, channel_name, kind, value)`` with ``kind`` being
    ``"rotation"`` or ``"translation"``. No skeleton is available here, so the
    values are the clip's own channel samples (bind pose not composed).
    """

    samples: list[tuple[int, str, str, tuple[float, ...]]] = []
    for index, node in enumerate(plan.nodes):
        animation = node.animation
        if animation is None:
            continue
        for channel in animation.channels:
            samples.append((index, channel.name, channel.kind, sample_channel(channel, t)))
    return tuple(samples)


def timeline(plan: CutScenePlan) -> tuple[float, ...]:
    """Sorted union of all clip keyframe times (seconds)."""

    times: set[float] = set()
    for node in plan.nodes:
        if node.animation is None:
            continue
        for channel in node.animation.channels:
            for frame in channel.keyframes:
                times.add(frame.time)
    return tuple(sorted(times))
