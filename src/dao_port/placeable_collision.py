"""Resolve the collision primitives of the placed placeables (props) of an area.

A placeable (ARE ``placeable`` object) points to a ``.utp`` template whose
``Appearance`` is a row of ``placeable_types.gda``; the row's model is a
``<model>.mmh`` hierarchy whose sibling ``.phy`` stores the collision shapes
(boxes, spheres and capsules under the model skeleton nodes, ``GOB`` for props).
The primitives are in the prop's local space and the placement pose comes from
the ARE object.

The ``.phy`` box ``dimensions`` are half extents (measured against the meshes:
a cabinet's Box10 reads 0.611 x 0.285 x 1.381 against mesh half extents
0.606 x 0.285 x 1.381). Capsules follow the actor convention: local +Z axis,
position at one cap centre, ``height`` between the cap centres.

The C++ runtime has the same reader in
``native/src/world/placeable_collision.cpp``.
"""

from __future__ import annotations

from dataclasses import dataclass

from .area_objects import AreaObjects
from .collision_scene import Pose, compose
from .gff3 import read_gff3_bytes
from .model import read_skeleton_bytes
from .model_collision import pose_from
from .phy_scene import read_phy_bytes
from .placeables import PlaceableTable, appearance_of, resolve_placeable
from .resource_manager import ResourceManager
from .skinning import node_world_poses

SHAPE_KINDS = ("capsule", "box", "sphere")


@dataclass(frozen=True)
class PlaceablePrimitive:
    kind: str
    pose: Pose
    radius: float = 0.0
    height: float = 0.0
    dimensions: tuple[float, float, float] = (0.0, 0.0, 0.0)


@dataclass(frozen=True)
class PlaceableCollisionData:
    tag: str
    template: str
    appearance: int
    mesh: str
    pose: Pose
    primitives: tuple[PlaceablePrimitive, ...]


@dataclass(frozen=True)
class PlaceableCollisionSummary:
    placeables: tuple[PlaceableCollisionData, ...]
    total: int = 0
    missing_templates: int = 0
    missing_models: int = 0
    missing_phy: int = 0
    shapes: int = 0


def placeable_mesh_name(model: str) -> str:
    """``PLC_LrgWdDrR_01_0`` -> ``plc_lrgwddrr_01_0.mmh`` (``_0`` only if absent)."""
    name = model.split("\x00", 1)[0].strip().lower()
    if not name:
        return ""
    if not name[-1].isdigit():
        name += "_0"
    return name + ".mmh"


def read_placeable_collisions(
    area: AreaObjects,
    manager: ResourceManager,
    table: PlaceableTable,
) -> PlaceableCollisionSummary:
    placeables: list[PlaceableCollisionData] = []
    total = 0
    missing_templates = 0
    missing_models = 0
    missing_phy_total = 0
    shape_total = 0

    for obj in area.objects:
        if obj.kind != "placeable":
            continue
        total += 1
        template = getattr(obj, "template_resref", None)
        if not template:
            missing_templates += 1
            continue
        template_resolution = manager.resolve(f"{template}.utp")
        if template_resolution.winner is None:
            missing_templates += 1
            continue
        try:
            document = read_gff3_bytes(manager.read_resolution(template_resolution))
        except Exception:
            missing_templates += 1
            continue
        appearance = appearance_of(document)
        if appearance is None:
            missing_templates += 1
            continue
        placeable_type = resolve_placeable(table, appearance)
        if placeable_type is None:
            missing_models += 1
            continue
        mesh = placeable_mesh_name(placeable_type.model)
        if not mesh:
            missing_models += 1
            continue
        mmh_resolution = manager.resolve(mesh)
        if mmh_resolution.winner is None:
            missing_models += 1
            continue
        stem = mesh[:-4] if mesh.lower().endswith(".mmh") else mesh
        phy_resolution = manager.resolve(f"{stem}.phy")
        if phy_resolution.winner is None:
            missing_phy_total += 1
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
            missing_phy_total += 1
            continue

        pose = pose_from(obj.position, obj.orientation)
        primitives: list[PlaceablePrimitive] = []
        for shape in scene.shapes:
            if shape.kind not in SHAPE_KINDS:
                continue
            bone = pose_from((0.0, 0.0, 0.0), None)
            if shape.bone:
                found = bone_poses.get(shape.bone)
                if found is None:
                    continue
                bone = found
            local = pose_from(shape.position[:3] if shape.position else None, shape.rotation)
            dimensions = (
                float(shape.dimensions[0]),
                float(shape.dimensions[1]),
                float(shape.dimensions[2]),
            ) if shape.dimensions else (0.0, 0.0, 0.0)
            primitives.append(
                PlaceablePrimitive(
                    kind=shape.kind,
                    pose=compose(bone, local),
                    radius=float(shape.radius or 0.0),
                    height=float(shape.height or 0.0),
                    dimensions=dimensions,
                )
            )
            shape_total += 1

        if primitives:
            placeables.append(
                PlaceableCollisionData(
                    tag=obj.tag or "",
                    template=template,
                    appearance=appearance,
                    mesh=stem,
                    pose=pose,
                    primitives=tuple(primitives),
                )
            )

    return PlaceableCollisionSummary(
        placeables=tuple(placeables),
        total=total,
        missing_templates=missing_templates,
        missing_models=missing_models,
        missing_phy=missing_phy_total,
        shapes=shape_total,
    )
