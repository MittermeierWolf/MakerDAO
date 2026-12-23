"""Read-only audit of cutscene pose data across ``.cut`` and ``.dlg`` files.

The audit answers three questions over the whole installation, without writing
anything into the game install:

* which cut actor slots have ``pose == -1`` (``EC::Cutscene::Actor::usesPose``
  false: the engine leaves the creature's ambient idle playing, while a wrong
  viewer might show bind pose),
* which referenced ``pose_<N>`` / ``transition_<prev>_<cur>`` nodes are absent
  from the cut's ``.cub``/``.dlb`` tree (and whether their clip resources are
  missing),
* which named cut actors would not bind to a creature body in the area the cut
  belongs to.

The pure :func:`audit_scene` function can be tested without game data; the
resource sweep (:func:`audit_installation`) reads the install through
:class:`dao_port.resource_manager.ResourceManager`, skips protected V2.2
payloads without decrypting them, and can run in parallel worker processes.

This is a report-only tool: it does not modify the install or project data.
"""

from __future__ import annotations

import argparse
import json
import logging
import os
import sys
from collections import Counter, defaultdict
from concurrent.futures import ProcessPoolExecutor
from dataclasses import asdict, dataclass, field, fields
from pathlib import Path
from typing import Callable, Iterable

from .area_objects import AreaObjects, read_area_objects
from .cub import CubNode, read_cub_bytes
from .cut_area import OBJECT_TAG
from .cutscene import CutActor, CutScene, read_cut_bytes, read_cut_structure
from .dialog import read_dlg_bytes
from .resource_manager import ResourceManager

# Finding kinds. Kept as plain strings so JSON/TSV consumers do not need the
# Python enum.
POSE_MINUS_ONE = "pose_minus_one"
MISSING_POSE = "missing_pose"
MISSING_TRANSITION = "missing_transition"
MISSING_CLIP = "missing_clip"
MISSING_CUB = "missing_cub"
EMPTY_CUB = "empty_cub"
UNREADABLE_CUB = "unreadable_cub"
UNBOUND_ACTOR = "unbound_actor"
DIALOGUE_MISSING_CUT = "dialogue_missing_cut"
MALFORMED_EMBEDDED_CUT = "malformed_embedded_cut"
UNREADABLE_CUT = "unreadable_cut"
UNREADABLE_DIALOGUE = "unreadable_dialogue"

# Area object kind that produces an :class:`ActorBody` in the viewer. Only these
# tags can bind a cut actor to a body; other area objects (doors, placeables,
# waypoints) are reported separately as non-creature matches.
CREATURE_KIND = "creature"


@dataclass(frozen=True)
class AreaTagSet:
    """Tag lookup for one ``.are`` file."""

    area: str
    creature_tags: frozenset[str]
    all_tags: frozenset[str]


@dataclass(frozen=True)
class AuditFinding:
    """One audit finding; every field is serialisable for JSON/TSV output."""

    kind: str
    source: str
    cut: str = ""
    actor_index: int = -1
    actor_id: int = -1
    tag: str = ""
    role: str = ""
    category: str = ""
    mapping: str = ""
    template: str = ""
    creature: str = ""
    pose: int = -1
    previous_pose: int = -1
    transition_delay: float = 0.0
    cub: str = ""
    node: str = ""
    area: str = ""
    dialogue: str = ""
    line: int = -1
    detail: str = ""


@dataclass
class AuditSummary:
    cuts_scanned: int = 0
    cuts_protected_skipped: int = 0
    cuts_unreadable: int = 0
    dialogue_files_scanned: int = 0
    dialogue_protected_skipped: int = 0
    dialogue_unreadable: int = 0
    dialogue_embedded_cuts: int = 0
    dialogue_resref_cuts: int = 0
    dialogue_resref_missing: int = 0
    dialogue_resref_protected: int = 0
    actor_slots: int = 0
    cuts_with_area: int = 0
    cuts_without_area: int = 0
    cubs_ok: int = 0
    cubs_missing: int = 0
    cubs_empty: int = 0
    cubs_protected_skipped: int = 0
    cubs_unreadable: int = 0
    counts_by_kind: dict[str, int] = field(default_factory=dict)
    actor_roles_by_role: dict[str, int] = field(default_factory=dict)
    pose_minus_one_by_role: dict[str, int] = field(default_factory=dict)
    unbound_by_role: dict[str, int] = field(default_factory=dict)


@dataclass
class AuditReport:
    summary: AuditSummary
    findings: list[AuditFinding]
    dialogue_cut_references: dict[str, list[str]] = field(default_factory=dict)


@dataclass
class _PartialResult:
    summary: AuditSummary
    findings: list[AuditFinding]
    references: dict[str, list[str]]


_DICT_SUMMARY_FIELDS = (
    "actor_roles_by_role",
    "pose_minus_one_by_role",
    "unbound_by_role",
)


def _norm(text: str | None) -> str:
    return (text or "").strip().lower()


def _candidate_actor_tags(actor: CutActor) -> tuple[str, ...]:
    """Names that can bind a cut actor slot to an area object, in viewer order."""

    candidates: list[str] = []
    for raw in (actor.mapping_tag, actor.tag, actor.tag.rsplit(":", 1)[-1], actor.creature):
        value = _norm(raw)
        if value and value not in candidates:
            candidates.append(value)
    return tuple(candidates)


def _actor_role(
    actor: CutActor,
    area: AreaTagSet | None,
    template_exists: Callable[[str], bool] | None = None,
) -> str:
    tag = _norm(actor.tag)
    mapping = _norm(actor.mapping_tag)
    if tag == "master":
        return "master"
    if "camera" in tag:
        return "camera"
    if tag == "owner" or tag.startswith("owner:") or tag.startswith("owner_") or mapping == "owner":
        return "owner"
    if (
        tag == "player"
        or tag.startswith("player")
        or tag.startswith("henchman:player")
        or mapping == "player"
    ):
        return "player"
    if tag.startswith(("henchman", "hench")) or mapping.startswith(("henchman", "hench")):
        # Party member role (HENCHMAN 1/2, HENCH:gen00fl_dog, ...); bound to a
        # party creature at runtime, not to an area object tag.
        return "henchman"
    candidates = _candidate_actor_tags(actor)
    if area is not None:
        if any(candidate in area.creature_tags for candidate in candidates):
            return "creature"
        if any(candidate in area.all_tags for candidate in candidates):
            return "non_creature_area_object"
    if template_exists is not None and any(template_exists(c) for c in candidates):
        # A named `.utc` template (party companion, cut-specific creature)
        # rather than an area-placed object; the cut can spawn/bind by template.
        return "utc_template_actor"
    if (
        not mapping
        and not _norm(actor.creature)
        and actor.pose == -1
        and not any(OBJECT_TAG.match(candidate) for candidate in candidates)
    ):
        # Cut-only helper/model anchor tags (VFX 1, med_move, final, noble_02,
        # 14782, ...) are not area creature tags by design.
        return "helper_actor"
    if area is None:
        return "actor_unknown_area"
    return "unbound_actor"


def _base_finding(
    *,
    source: str,
    cut: str,
    actor: CutActor,
    actor_index: int,
    role: str,
    area: str,
    dialogue: str,
    line: int,
    cub: str,
) -> dict[str, object]:
    return {
        "source": source,
        "cut": cut,
        "actor_index": actor_index,
        "actor_id": actor.index,
        "tag": actor.tag,
        "role": role,
        "category": role,
        "mapping": actor.mapping_tag,
        "template": actor.template,
        "creature": actor.creature,
        "pose": actor.pose,
        "previous_pose": actor.previous_pose,
        "transition_delay": actor.transition_delay,
        "cub": cub,
        "area": area,
        "dialogue": dialogue,
        "line": line,
    }


def audit_scene(
    scene: CutScene,
    cub_nodes: Iterable[CubNode] | None,
    *,
    source: str,
    cut_name: str = "",
    cub_name: str = "",
    cub_status: str = "ok",
    area_tags: AreaTagSet | None = None,
    area_name: str = "",
    clip_exists: Callable[[str], bool] | None = None,
    template_exists: Callable[[str], bool] | None = None,
    dialogue: str = "",
    line: int = -1,
) -> list[AuditFinding]:
    """Audit one parsed cut scene.

    ``cub_status`` is ``"ok"``, ``"missing"``, ``"unreadable"`` or
    ``"protected"``. A missing/unreadable tree reports one scene-level finding
    and skips per-actor node checks; a protected V2.2 tree is only counted by
    the caller and produces no findings (the payload stays opaque).
    """

    findings: list[AuditFinding] = []
    resolved_area = area_name or (area_tags.area if area_tags is not None else "")
    if area_tags is not None and not resolved_area:
        resolved_area = area_tags.area
    if cub_status == "missing":
        findings.append(
            AuditFinding(
                kind=MISSING_CUB,
                source=source,
                cut=cut_name,
                cub=cub_name or scene.cub,
                area=resolved_area,
                dialogue=dialogue,
                line=line,
                detail="cut's .cub/.dlb tree was not found",
            )
        )
    elif cub_status == "empty":
        findings.append(
            AuditFinding(
                kind=EMPTY_CUB,
                source=source,
                cut=cut_name,
                cub="",
                area=resolved_area,
                dialogue=dialogue,
                line=line,
                detail="cut has no .cub/.dlb authored (empty field); per-actor pose node checks skipped",
            )
        )
    elif cub_status == "unreadable":
        findings.append(
            AuditFinding(
                kind=UNREADABLE_CUB,
                source=source,
                cut=cut_name,
                cub=cub_name or scene.cub,
                area=resolved_area,
                dialogue=dialogue,
                line=line,
                detail="cut's .cub/.dlb tree could not be parsed",
            )
        )

    cub_by_name: dict[str, CubNode] = {}
    if cub_nodes is not None:
        for node in cub_nodes:
            name = _norm(node.name)
            if name:
                cub_by_name[name] = node
    nodes_known = cub_status == "ok" and cub_nodes is not None

    for index, actor in enumerate(scene.actors):
        role = _actor_role(actor, area_tags, template_exists)
        base = _base_finding(
            source=source,
            cut=cut_name,
            actor=actor,
            actor_index=index,
            role=role,
            area=resolved_area,
            dialogue=dialogue,
            line=line,
            cub=cub_name or scene.cub,
        )
        if actor.pose == -1:
            findings.append(
                AuditFinding(
                    kind=POSE_MINUS_ONE,
                    **base,
                    detail="pose == -1 (usesPose=false): engine keeps ambient blendtree; viewer uses ambient idle fallback",
                )
            )

        if nodes_known and actor.pose >= 0:
            # Engine UpdatePoseTransition formats pose_<previousPose> and
            # transition_<previousPose>_<pose> when previousPose is set and
            # differs from pose. Check both the current and previous pose node.
            required: list[tuple[str, int, str]] = [(f"pose_{actor.pose}", actor.pose, "current")]
            if actor.previous_pose >= 0 and actor.previous_pose != actor.pose:
                required.append(
                    (f"pose_{actor.previous_pose}", actor.previous_pose, "previous")
                )
            for node_name, pose_id, which in required:
                node = cub_by_name.get(node_name.lower())
                if node is None:
                    findings.append(
                        AuditFinding(
                            kind=MISSING_POSE,
                            **base,
                            node=node_name,
                            detail=f"{which} pose {pose_id} node absent from cub '{cub_name or scene.cub}'",
                        )
                    )
                elif clip_exists is not None:
                    if not node.clip or not clip_exists(node.clip):
                        findings.append(
                            AuditFinding(
                                kind=MISSING_CLIP,
                                **base,
                                node=node_name,
                                detail=f"{which} pose {pose_id} node clip '{node.clip}' is missing",
                            )
                        )
            if actor.previous_pose >= 0 and actor.previous_pose != actor.pose:
                trans_name = f"transition_{actor.previous_pose}_{actor.pose}"
                trans_node = cub_by_name.get(trans_name.lower())
                if trans_node is None:
                    findings.append(
                        AuditFinding(
                            kind=MISSING_TRANSITION,
                            **base,
                            node=trans_name,
                            detail=(
                                f"transition {actor.previous_pose}->{actor.pose} node absent "
                                f"from cub '{cub_name or scene.cub}'"
                            ),
                        )
                    )
                elif clip_exists is not None:
                    if not trans_node.clip or not clip_exists(trans_node.clip):
                        findings.append(
                            AuditFinding(
                                kind=MISSING_CLIP,
                                **base,
                                node=trans_name,
                                detail=(
                                    f"transition {actor.previous_pose}->{actor.pose} node "
                                    f"clip '{trans_node.clip}' is missing"
                                ),
                            )
                        )

        if role in (
            "unbound_actor",
            "non_creature_area_object",
            "utc_template_actor",
            "helper_actor",
        ):
            reason = "no area creature tag matches actor mapping/tag/creature"
            if role == "non_creature_area_object":
                reason = "matches an area tag that is not a creature body"
            elif role == "utc_template_actor":
                reason = "matches a standalone .utc template, not an area object tag"
            elif role == "helper_actor":
                reason = "cut helper/model/VFX tag with no area-object shape and no .utc"
            findings.append(
                AuditFinding(
                    kind=UNBOUND_ACTOR,
                    **base,
                    detail=(
                        f"{reason}; tag='{actor.tag}' mapping='{actor.mapping_tag}' "
                        f"creature='{actor.creature}' area='{resolved_area or '?'}'"
                    ),
                )
            )
    return findings


class _AreaLibrary:
    """Lazy cache of ``.are`` tag sets and the tag -> areas reverse index."""

    def __init__(self, manager: ResourceManager, *, allow_infer: bool = True) -> None:
        self.manager = manager
        self.allow_infer = allow_infer
        self._cache: dict[str, AreaTagSet | None] = {}
        self._tag_index: dict[str, frozenset[str]] | None = None

    def tag_set(self, area_name: str) -> AreaTagSet | None:
        key = area_name.strip().lower()
        if not key:
            return None
        if not key.endswith(".are"):
            key += ".are"
        if key in self._cache:
            return self._cache[key]
        tag_set: AreaTagSet | None = None
        resolution = self.manager.resolve(key)
        if resolution.winner is not None and resolution.winner.version != "V2.2":
            try:
                objects: AreaObjects = read_area_objects(self.manager.read_resolution(resolution))
            except Exception:  # noqa: BLE001 - report area as unavailable
                objects = None
            if objects is not None:
                all_tags = frozenset(
                    tag
                    for item in objects.objects
                    if (tag := _norm(item.tag))
                )
                creature_tags = frozenset(
                    tag
                    for item in objects.objects
                    if item.kind == CREATURE_KIND and (tag := _norm(item.tag))
                )
                tag_set = AreaTagSet(
                    area=key,
                    creature_tags=creature_tags,
                    all_tags=all_tags,
                )
        self._cache[key] = tag_set
        return tag_set

    def _build_tag_index(self) -> dict[str, frozenset[str]]:
        if self._tag_index is not None:
            return self._tag_index
        areas_by_tag: dict[str, set[str]] = defaultdict(set)
        names = sorted(name for name in self.manager.index if name.endswith(".are"))
        for name in names:
            tag_set = self.tag_set(name)
            if tag_set is None:
                continue
            for tag in tag_set.all_tags:
                areas_by_tag[tag].add(tag_set.area)
        self._tag_index = {
            tag: frozenset(areas)
            for tag, areas in areas_by_tag.items()
        }
        return self._tag_index

    def infer(self, actors: Iterable[CutActor]) -> AreaTagSet | None:
        if not self.allow_infer:
            return None
        index = self._build_tag_index()
        scores: Counter[str] = Counter()
        for actor in actors:
            for candidate in _candidate_actor_tags(actor):
                for area in index.get(candidate, ()):
                    scores[area] += 1
        if not scores:
            return None
        # Prefer the area that explains the most tags; tie-break by name for a
        # deterministic report.
        area_name = sorted(scores.items(), key=lambda item: (-item[1], item[0]))[0][0]
        return self.tag_set(area_name)

    def for_scene(self, scene: CutScene) -> tuple[AreaTagSet | None, str]:
        if scene.area:
            tag_set = self.tag_set(scene.area)
            if tag_set is not None:
                return tag_set, tag_set.area
        inferred = self.infer(scene.actors)
        if inferred is not None:
            return inferred, inferred.area
        return None, _norm(scene.area)


def _resolve_cut_cub(
    manager: ResourceManager,
    cub_name: str,
    cache: dict[str, tuple[str, tuple[CubNode, ...] | None]],
) -> tuple[str, tuple[CubNode, ...] | None]:
    key = _norm(cub_name)
    if not key:
        return "empty", None
    if key in cache:
        return cache[key]
    resolution = manager.resolve(key)
    winner = resolution.winner
    if winner is None:
        result: tuple[str, tuple[CubNode, ...] | None] = ("missing", None)
    elif winner.version == "V2.2":
        result = ("protected", None)
    else:
        try:
            tree = read_cub_bytes(manager.read_resolution(resolution))
            result = ("ok", tree.nodes)
        except Exception:  # noqa: BLE001 - keep sweeping
            result = ("unreadable", None)
    cache[key] = result
    return result


def _make_clip_checker(
    manager: ResourceManager,
    cache: dict[str, str],
) -> Callable[[str], bool]:
    def clip_exists(name: str) -> bool:
        key = _norm(name)
        if not key:
            return False
        if key not in cache:
            resolution = manager.resolve(key)
            winner = resolution.winner
            if winner is None:
                cache[key] = "missing"
            elif winner.version == "V2.2":
                # Metadata-only presence of protected content: not inspected.
                cache[key] = "protected"
            else:
                cache[key] = "ok"
        return cache[key] != "missing"

    return clip_exists


class _ScanContext:
    """One manager-backed sweep context (one per process in parallel runs)."""

    def __init__(self, manager: ResourceManager, infer_area: bool) -> None:
        self.manager = manager
        self.area_library = _AreaLibrary(manager, allow_infer=infer_area)
        self.cub_cache: dict[str, tuple[str, tuple[CubNode, ...] | None]] = {}
        self.clip_cache: dict[str, str] = {}
        self.template_cache: dict[str, bool] = {}
        self.clip_exists = _make_clip_checker(manager, self.clip_cache)

    def template_exists(self, name: str) -> bool:
        key = _norm(name)
        if not key:
            return False
        if key not in self.template_cache:
            winner = self.manager.resolve(f"{key}.utc").winner
            self.template_cache[key] = winner is not None
        return self.template_cache[key]

    def _audit_loaded_scene(
        self,
        scene: CutScene,
        *,
        source: str,
        cut_name: str,
        summary: AuditSummary,
        findings: list[AuditFinding],
        dialogue: str = "",
        line: int = -1,
    ) -> None:
        summary.actor_slots += len(scene.actors)
        area_tags, area_name = self.area_library.for_scene(scene)
        if area_tags is None:
            summary.cuts_without_area += 1
        else:
            summary.cuts_with_area += 1
        for actor in scene.actors:
            role = _actor_role(actor, area_tags, self.template_exists)
            summary.actor_roles_by_role[role] = summary.actor_roles_by_role.get(role, 0) + 1
        cub_status, cub_nodes = _resolve_cut_cub(self.manager, scene.cub, self.cub_cache)
        if cub_status == "ok":
            summary.cubs_ok += 1
        elif cub_status == "missing":
            summary.cubs_missing += 1
        elif cub_status == "empty":
            summary.cubs_empty += 1
        elif cub_status == "protected":
            summary.cubs_protected_skipped += 1
        else:
            summary.cubs_unreadable += 1
        scene_findings = audit_scene(
            scene,
            cub_nodes,
            source=source,
            cut_name=cut_name,
            cub_name=scene.cub,
            cub_status=cub_status,
            area_tags=area_tags,
            area_name=area_name,
            clip_exists=self.clip_exists,
            template_exists=self.template_exists,
            dialogue=dialogue,
            line=line,
        )
        findings.extend(scene_findings)
        for finding in scene_findings:
            if finding.kind == POSE_MINUS_ONE:
                summary.pose_minus_one_by_role[finding.role] = (
                    summary.pose_minus_one_by_role.get(finding.role, 0) + 1
                )
            elif finding.kind == UNBOUND_ACTOR:
                summary.unbound_by_role[finding.role] = (
                    summary.unbound_by_role.get(finding.role, 0) + 1
                )

    def scan_cuts(self, names: list[str]) -> _PartialResult:
        partial = _PartialResult(
            summary=AuditSummary(),
            findings=[],
            references={},
        )
        summary = partial.summary
        findings = partial.findings
        for name in names:
            resolution = self.manager.resolve(name)
            winner = resolution.winner
            if winner is None:
                continue
            if winner.version == "V2.2":
                summary.cuts_protected_skipped += 1
                continue
            try:
                scene = read_cut_bytes(self.manager.read_resolution(resolution))
            except Exception as error:  # noqa: BLE001 - sweep continues
                summary.cuts_unreadable += 1
                findings.append(
                    AuditFinding(
                        kind=UNREADABLE_CUT,
                        source=f"cut:{name}",
                        cut=name,
                        detail=str(error),
                    )
                )
                continue
            summary.cuts_scanned += 1
            self._audit_loaded_scene(
                scene,
                source=f"cut:{name}",
                cut_name=name,
                summary=summary,
                findings=findings,
            )
        return partial

    def scan_dialogues(self, names: list[str]) -> _PartialResult:
        partial = _PartialResult(
            summary=AuditSummary(),
            findings=[],
            references={},
        )
        summary = partial.summary
        findings = partial.findings
        references = partial.references
        for name in names:
            resolution = self.manager.resolve(name)
            winner = resolution.winner
            if winner is None:
                continue
            if winner.version == "V2.2":
                summary.dialogue_protected_skipped += 1
                continue
            try:
                raw = self.manager.read_resolution(resolution)
                dialog = read_dlg_bytes(raw)
            except Exception as error:  # noqa: BLE001
                summary.dialogue_unreadable += 1
                findings.append(
                    AuditFinding(
                        kind=UNREADABLE_DIALOGUE,
                        source=f"dlg:{name}",
                        dialogue=name,
                        detail=str(error),
                    )
                )
                continue
            summary.dialogue_files_scanned += 1
            for index, line in enumerate(dialog.lines):
                if line.cut_kind == "embedded":
                    summary.dialogue_embedded_cuts += 1
                    source = f"dlg:{name}:line{index}"
                    struct = line.cut_struct
                    if struct is None:
                        findings.append(
                            AuditFinding(
                                kind=MALFORMED_EMBEDDED_CUT,
                                source=source,
                                dialogue=name,
                                line=index,
                                detail="line declares an embedded CUT but field 12211 has no CUT struct",
                            )
                        )
                        continue
                    try:
                        scene = read_cut_structure(struct)
                    except Exception as error:  # noqa: BLE001
                        findings.append(
                            AuditFinding(
                                kind=MALFORMED_EMBEDDED_CUT,
                                source=source,
                                dialogue=name,
                                line=index,
                                detail=str(error),
                            )
                        )
                        continue
                    self._audit_loaded_scene(
                        scene,
                        source=source,
                        cut_name="embedded",
                        summary=summary,
                        findings=findings,
                        dialogue=name,
                        line=index,
                    )
                elif line.cut_kind == "resref":
                    summary.dialogue_resref_cuts += 1
                    entry = line.cut_resref
                    if entry and not entry.lower().endswith(".cut"):
                        entry += ".cut"
                    key = _norm(entry)
                    if key:
                        references.setdefault(key, []).append(f"{name}:{index}")
                    if not key:
                        summary.dialogue_resref_missing += 1
                        findings.append(
                            AuditFinding(
                                kind=DIALOGUE_MISSING_CUT,
                                source=f"dlg:{name}:line{index}",
                                dialogue=name,
                                line=index,
                                detail="line declares a CUTR cut with an empty resref",
                            )
                        )
                        continue
                    cut_resolution = self.manager.resolve(key)
                    if cut_resolution.winner is None:
                        summary.dialogue_resref_missing += 1
                        findings.append(
                            AuditFinding(
                                kind=DIALOGUE_MISSING_CUT,
                                source=f"dlg:{name}:line{index}",
                                cut=key,
                                dialogue=name,
                                line=index,
                                detail=f"resref '{entry}' not found in the resource index",
                            )
                        )
                    elif cut_resolution.winner.version == "V2.2":
                        summary.dialogue_resref_protected += 1
        return partial


_WORKER_CONTEXT: _ScanContext | None = None


def _init_worker(
    root: str,
    language: str | None,
    include_disabled: bool,
    active_addins: frozenset[str] | None,
    infer_area: bool,
) -> None:
    global _WORKER_CONTEXT
    logging.getLogger("dao_port.resource_manager").setLevel(logging.ERROR)
    manager = ResourceManager(
        Path(root),
        language=language,
        include_disabled=include_disabled,
        active_addins=active_addins,
        use_cache=True,
    )
    _WORKER_CONTEXT = _ScanContext(manager, infer_area)


def _worker_scan_cuts(names: list[str]) -> _PartialResult:
    assert _WORKER_CONTEXT is not None
    return _WORKER_CONTEXT.scan_cuts(names)


def _worker_scan_dialogues(names: list[str]) -> _PartialResult:
    assert _WORKER_CONTEXT is not None
    return _WORKER_CONTEXT.scan_dialogues(names)


def _chunks(names: list[str], size: int) -> list[list[str]]:
    return [names[index:index + size] for index in range(0, len(names), size)]


def _merge_summary(total: AuditSummary, part: AuditSummary) -> None:
    for field_def in fields(AuditSummary):
        name = field_def.name
        if name == "counts_by_kind" or name in _DICT_SUMMARY_FIELDS:
            continue
        setattr(total, name, getattr(total, name) + getattr(part, name))
    for name in _DICT_SUMMARY_FIELDS:
        target: dict[str, int] = getattr(total, name)
        for key, value in getattr(part, name).items():
            target[key] = target.get(key, 0) + value


def _merge_partial(
    summary: AuditSummary,
    findings: list[AuditFinding],
    references: dict[str, list[str]],
    part: _PartialResult,
) -> None:
    _merge_summary(summary, part.summary)
    findings.extend(part.findings)
    for key, refs in part.references.items():
        references.setdefault(key, []).extend(refs)


def audit_installation(
    manager: ResourceManager,
    *,
    limit: int | None = None,
    infer_area: bool = True,
    include_dialogues: bool = True,
    workers: int = 1,
    progress: bool = False,
) -> AuditReport:
    """Sweep every loadable ``.cut`` and (optionally) every ``.dlg`` resource."""

    summary = AuditSummary()
    findings: list[AuditFinding] = []
    references: dict[str, list[str]] = defaultdict(list)

    cut_names = sorted(name for name in manager.index if name.endswith(".cut"))
    if limit:
        cut_names = cut_names[:limit]
    dlg_names = sorted(name for name in manager.index if name.endswith(".dlg"))
    if include_dialogues and limit:
        dlg_names = dlg_names[:limit]

    total_work = len(cut_names) + (len(dlg_names) if include_dialogues else 0)
    done = 0

    def report_progress(label: str, count: int) -> None:
        nonlocal done
        done += count
        if progress:
            print(f"audit: {done}/{total_work} {label}", file=sys.stderr, flush=True)

    if workers <= 1:
        context = _ScanContext(manager, infer_area)
        for chunk in _chunks(cut_names, 64):
            _merge_partial(summary, findings, references, context.scan_cuts(chunk))
            report_progress("cuts", len(chunk))
        if include_dialogues:
            for chunk in _chunks(dlg_names, 16):
                _merge_partial(summary, findings, references, context.scan_dialogues(chunk))
                report_progress("dialogues", len(chunk))
    else:
        worker_count = max(1, min(workers, total_work or 1))
        cut_chunks = _chunks(cut_names, 64)
        dlg_chunks = _chunks(dlg_names, 16) if include_dialogues else []
        with ProcessPoolExecutor(
            max_workers=worker_count,
            initializer=_init_worker,
            initargs=(
                str(manager.root),
                manager.language,
                manager.include_disabled,
                frozenset(manager.active_addins) if manager.active_addins is not None else None,
                infer_area,
            ),
        ) as pool:
            for part, chunk_size in zip(
                pool.map(_worker_scan_cuts, cut_chunks),
                (len(chunk) for chunk in cut_chunks),
            ):
                _merge_partial(summary, findings, references, part)
                report_progress("cuts", chunk_size)
            if include_dialogues:
                for part, chunk_size in zip(
                    pool.map(_worker_scan_dialogues, dlg_chunks),
                    (len(chunk) for chunk in dlg_chunks),
                ):
                    _merge_partial(summary, findings, references, part)
                    report_progress("dialogues", chunk_size)

    # Sort findings for deterministic JSON/TSV regardless of worker completion
    # order. Source strings already start with cut/dlg labels.
    findings.sort(key=lambda item: (item.source, item.actor_index, item.kind, item.node))
    affected_cuts = {
        finding.cut.lower()
        for finding in findings
        if finding.cut and finding.cut != "embedded"
    }
    filtered_references = {
        key: refs
        for key, refs in sorted(references.items())
        if key in affected_cuts
    }
    summary.counts_by_kind = dict(sorted(Counter(f.kind for f in findings).items()))
    summary.actor_roles_by_role = dict(sorted(summary.actor_roles_by_role.items()))
    summary.pose_minus_one_by_role = dict(sorted(summary.pose_minus_one_by_role.items()))
    summary.unbound_by_role = dict(sorted(summary.unbound_by_role.items()))
    return AuditReport(
        summary=summary,
        findings=findings,
        dialogue_cut_references=filtered_references,
    )


def report_to_dict(report: AuditReport) -> dict[str, object]:
    return {
        "summary": asdict(report.summary),
        "findings": [asdict(finding) for finding in report.findings],
        "dialogue_cut_references": report.dialogue_cut_references,
    }


_FIELDS = tuple(AuditFinding.__dataclass_fields__)


def write_tsv(report: AuditReport, path: Path) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8") as stream:
        stream.write("\t".join(_FIELDS) + "\n")
        for finding in report.findings:
            row = asdict(finding)
            values = []
            for field_name in _FIELDS:
                value = row[field_name]
                text_value = "" if value is None else str(value)
                values.append(text_value.replace("\t", " ").replace("\n", " "))
            stream.write("\t".join(values) + "\n")


def print_summary(report: AuditReport, *, examples: int = 5) -> None:
    summary = report.summary
    print(
        "cuts: {} audited, {} V2.2 protected skipped, {} unreadable; "
        "actor slots {}".format(
            summary.cuts_scanned,
            summary.cuts_protected_skipped,
            summary.cuts_unreadable,
            summary.actor_slots,
        )
    )
    print(
        "dialogues: {} files, {} embedded cuts, {} resref cuts "
        "({} missing, {} V2.2 protected), {} V2.2 skipped, {} unreadable".format(
            summary.dialogue_files_scanned,
            summary.dialogue_embedded_cuts,
            summary.dialogue_resref_cuts,
            summary.dialogue_resref_missing,
            summary.dialogue_resref_protected,
            summary.dialogue_protected_skipped,
            summary.dialogue_unreadable,
        )
    )
    print(
        "cubs: {} ok, {} empty, {} missing, {} unreadable, {} V2.2 protected skipped; "
        "area resolved for {} scenes, unresolved for {} scenes".format(
            summary.cubs_ok,
            summary.cubs_empty,
            summary.cubs_missing,
            summary.cubs_unreadable,
            summary.cubs_protected_skipped,
            summary.cuts_with_area,
            summary.cuts_without_area,
        )
    )
    print("findings by kind:")
    for kind, count in sorted(summary.counts_by_kind.items()):
        print(f"  {kind}: {count}")
    if summary.actor_roles_by_role:
        print("actor slots by role:")
        for role, count in sorted(summary.actor_roles_by_role.items()):
            print(f"  {role}: {count}")
    if summary.pose_minus_one_by_role:
        print("pose == -1 by actor role:")
        for role, count in sorted(summary.pose_minus_one_by_role.items()):
            print(f"  {role}: {count}")
    if summary.unbound_by_role:
        print("unbound actors by role:")
        for role, count in sorted(summary.unbound_by_role.items()):
            print(f"  {role}: {count}")

    if examples > 0:
        by_kind: dict[str, list[AuditFinding]] = defaultdict(list)
        for finding in report.findings:
            if len(by_kind[finding.kind]) < examples:
                by_kind[finding.kind].append(finding)
        print(f"examples (up to {examples} per kind):")
        for kind in sorted(by_kind):
            for finding in by_kind[kind]:
                print(
                    f"  [{kind}] {finding.source} actor#{finding.actor_index} "
                    f"tag={finding.tag!r} role={finding.role} pose={finding.pose} "
                    f"prev={finding.previous_pose} node={finding.node!r} "
                    f"area={finding.area!r} detail={finding.detail}"
                )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="read-only game install root")
    parser.add_argument("--language", default="en")
    parser.add_argument("--limit", type=int, default=None,
                        help="limit .cut and .dlg resources (smoke test)")
    parser.add_argument("--no-infer-area", action="store_true",
                        help="do not infer an area from actor tags when .cut has no area field")
    parser.add_argument("--no-dialogues", action="store_true",
                        help="audit only .cut resources")
    parser.add_argument("--json", type=Path, default=None,
                        help="write full machine-readable JSON report")
    parser.add_argument("--tsv", type=Path, default=None,
                        help="write all findings as TSV")
    parser.add_argument("--examples", type=int, default=5)
    parser.add_argument("--workers", type=int,
                        default=min(8, os.cpu_count() or 1),
                        help="parallel worker processes for the full sweep (1 = sequential)")
    args = parser.parse_args(argv)

    # ResourceManager resolves thousands of tied containers in a full sweep;
    # informational tie warnings would drown the audit summary.
    logging.getLogger("dao_port.resource_manager").setLevel(logging.ERROR)
    manager = ResourceManager(args.root, language=args.language, use_cache=True)
    report = audit_installation(
        manager,
        limit=args.limit,
        infer_area=not args.no_infer_area,
        include_dialogues=not args.no_dialogues,
        workers=args.workers,
        progress=True,
    )
    print_summary(report, examples=args.examples)
    if args.json is not None:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        with args.json.open("w", encoding="utf-8") as stream:
            json.dump(report_to_dict(report), stream, separators=(",", ":"))
        print(f"json: {args.json} ({len(report.findings)} findings)")
    if args.tsv is not None:
        write_tsv(report, args.tsv)
        print(f"tsv: {args.tsv} ({len(report.findings)} findings)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
