"""Resolve the collision primitives of the creatures placed in an area.

The ``.phy`` of a creature's body parts stores its shapes under the skeleton
node they belong to (the file mirrors the model hierarchy with ``node``
structs). A shape's stored pose is relative to that bone's bind pose, so the
model-space pose is ``bone_world_pose * shape_pose``. The capsule convention in
the data (measured against the part meshes): the long axis is the shape's local
+Z, the shape position is one cap centre, and ``height`` is the distance
between the two cap centres.

The C++ runtime has the same reader in ``native/src/world/actor_collision.cpp``.
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path

from .appearance import AppearanceTable
from .area_objects import AreaObjects
from .body_parts import VariationTables, assemble_body
from .collision_scene import Pose, compose
from .gff3 import GFF3File, read_gff3_bytes
from .model import read_skeleton_bytes
from .model_collision import pose_from
from .resource_manager import ResourceManager
from .skinning import node_world_poses
from .phy_scene import read_phy_bytes

SHAPE_KINDS = ("capsule", "box", "sphere")


@dataclass(frozen=True)
class ActorPrimitive:
    """One collision primitive in the creature's local (bind) space."""

    kind: str
    pose: Pose
    radius: float = 0.0
    height: float = 0.0
    dimensions: tuple[float, float, float] = (0.0, 0.0, 0.0)


@dataclass(frozen=True)
class ActorCollisionData:
    tag: str
    template: str
    pose: Pose
    primitives: tuple[ActorPrimitive, ...]
    meshes: int = 0
    missing_phy: int = 0


@dataclass(frozen=True)
class ActorCollisionSummary:
    actors: tuple[ActorCollisionData, ...]
    creatures: int = 0
    missing_templates: int = 0
    missing_phy: int = 0
    shapes: int = 0


def _value(field: object) -> object:
    return getattr(field, "value", field)


def _get(struct: object, label: str) -> object:
    getter = getattr(struct, "get", None)
    return getter(label) if callable(getter) else None


def _appearance_type(root: object) -> int | None:
    data = _get(root, "Appearance Data")
    if data is None:
        return None
    structure = _value(data)
    if structure is None:
        return None
    entry = _get(structure, "Appearance_Type")
    if entry is None:
        return None
    value = _value(entry)
    return int(value) if isinstance(value, (int, float)) else None


def _gender_code(root: object) -> str:
    data = _get(root, "Appearance Data")
    if data is None:
        return "hm"
    structure = _value(data)
    if structure is None:
        return "hm"
    gender = _get(structure, "Gender")
    if gender is None:
        return "hm"
    value = _value(gender)
    return "hf" if value == 2 else "hm"


def mesh_base(name: str) -> str:
    """``hf_arm_lgtd_2.mmh`` -> ``hf_arm_lgtd`` (strip ``.mmh`` and variant)."""
    stem = name[:-4] if name.lower().endswith(".mmh") else name
    head, _, tail = stem.rpartition("_")
    if head and tail.isdigit():
        return head
    return stem


def read_actor_collisions(
    area: AreaObjects,
    manager: ResourceManager,
    appearances: AppearanceTable,
    variations: VariationTables,
) -> ActorCollisionSummary:
    actors: list[ActorCollisionData] = []
    creatures = 0
    missing_templates = 0
    missing_phy_total = 0
    shape_total = 0

    for obj in area.objects:
        if obj.kind != "creature" or not obj.template_resref:
            continue
        creatures += 1
        template = manager.resolve(f"{obj.template_resref}.utc")
        if template.winner is None:
            missing_templates += 1
            continue
        try:
            document = read_gff3_bytes(manager.read_resolution(template))
        except Exception:
            missing_templates += 1
            continue
        if document.root is None:
            missing_templates += 1
            continue
        type_id = _appearance_type(document.root)
        appearance = appearances.lookup(type_id) if type_id is not None else None
        if appearance is None:
            missing_templates += 1
            continue

        meshes: list[str] = list(appearance.mesh_names())
        if not appearance.model:
            parts = assemble_body(document, appearance, _gender_code(document.root), manager,
                                  variations)
            meshes = [mesh for part in parts for mesh in part.meshes]

        actor_pose = pose_from(obj.position, obj.orientation)
        primitives: list[ActorPrimitive] = []
        seen_bases: set[str] = set()
        meshes_used = 0
        missing_phy = 0
        for mesh in meshes:
            base = mesh_base(mesh)
            if base in seen_bases:
                continue
            seen_bases.add(base)
            stem = mesh[:-4] if mesh.lower().endswith(".mmh") else mesh
            mmh_resolution = manager.resolve(mesh)
            if mmh_resolution.winner is None:
                continue
            phy_resolution = manager.resolve(f"{stem}.phy")
            if phy_resolution.winner is None:
                missing_phy += 1
                continue
            try:
                skeleton = read_skeleton_bytes(manager.read_resolution(mmh_resolution))
                worlds = node_world_poses(skeleton)
                bone_poses = {}
                for index, node in enumerate(skeleton.nodes):
                    bone_poses.setdefault(node.name, worlds[index])
                scene = read_phy_bytes(manager.read_resolution(phy_resolution),
                                       phy_resolution.winner.name, warn=False)
            except Exception:
                missing_phy += 1
                continue
            meshes_used += 1
            for shape in scene.shapes:
                if shape.kind not in SHAPE_KINDS:
                    continue
                bone = pose_from((0.0, 0.0, 0.0), None)
                if shape.bone:
                    found = bone_poses.get(shape.bone)
                    if found is None:
                        continue
                    bone = found
                local = pose_from(shape.position[:3] if shape.position else None,
                                  shape.rotation)
                dimensions = (
                    float(shape.dimensions[0]),
                    float(shape.dimensions[1]),
                    float(shape.dimensions[2]),
                ) if shape.dimensions else (0.0, 0.0, 0.0)
                primitives.append(
                    ActorPrimitive(
                        kind=shape.kind,
                        pose=compose(bone, local),
                        radius=float(shape.radius or 0.0),
                        height=float(shape.height or 0.0),
                        dimensions=dimensions,
                    )
                )
                shape_total += 1

        missing_phy_total += missing_phy
        if primitives:
            actors.append(
                ActorCollisionData(
                    tag=obj.tag or "",
                    template=obj.template_resref,
                    pose=actor_pose,
                    primitives=tuple(primitives),
                    meshes=meshes_used,
                    missing_phy=missing_phy,
                )
            )

    return ActorCollisionSummary(
        actors=tuple(actors),
        creatures=creatures,
        missing_templates=missing_templates,
        missing_phy=missing_phy_total,
        shapes=shape_total,
    )
