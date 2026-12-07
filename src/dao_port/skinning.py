"""Deform mesh vertices with a model's skeleton (linear blend skinning).

The ``.mmh`` node tree gives each bone a local translation and rotation
(``trsl``/``rota``); composing them down the tree gives the bind-pose world
transform of every node. A mesh vertex is influenced by up to four bones whose
raw blend indices index the sub-mesh bone palette (``6255``). Skinning applies,
per influence, ``pose_world(bone) * inverse(bind_world(bone))`` and blends the
results by weight.

At the bind pose every skinning matrix is the identity, so the deformed mesh
equals the input; posing a bone (overriding ``pose_worlds``) deforms the
vertices attached to it. Poses are the row-major 3x4 ``Pose`` used by the
physics oracle; the deformation is computed in ``double`` and stored as
``float32`` so Python and the native core agree byte for byte.

A bone can appear in a palette without a node of its own (e.g. a creature's
toe bones). Such a bone has no transform; it inherits the world pose of the
nearest lower-numbered bone that does have a node, matching the engine's
"fold into the nearest retained parent" behaviour for omitted joints.
"""

from __future__ import annotations

from array import array

from .collision_scene import Pose, compose
from .model import ModelHierarchy, RenderModel, Skeleton, SkinData

IDENTITY_POSE: Pose = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0)


def inverse_pose(pose: Pose) -> Pose:
    """Inverse of a rigid (rotation + translation) 3x4 pose."""
    r0, r1, r2, r3, r4, r5, r6, r7, r8 = pose[:9]
    tx, ty, tz = pose[9:12]
    # Transpose the rotation and negate the rotated translation.
    i0, i1, i2 = r0, r3, r6
    i3, i4, i5 = r1, r4, r7
    i6, i7, i8 = r2, r5, r8
    return (
        i0, i1, i2,
        i3, i4, i5,
        i6, i7, i8,
        -(i0 * tx + i1 * ty + i2 * tz),
        -(i3 * tx + i4 * ty + i5 * tz),
        -(i6 * tx + i7 * ty + i8 * tz),
    )


def _local_pose(node) -> Pose:
    from .model_collision import pose_from

    return pose_from(node.translation, node.rotation)


def node_world_poses(skeleton: Skeleton, local_poses: list[Pose] | None = None) -> list[Pose]:
    """World pose of every node, composing local poses down the tree.

    ``local_poses`` overrides the bind local transform per node (for posing);
    when ``None`` the skeleton's own ``trsl``/``rota`` are the bind pose.
    """
    worlds: list[Pose] = []
    for index, node in enumerate(skeleton.nodes):
        local = _local_pose(node) if local_poses is None else local_poses[index]
        parent = node.parent_index
        worlds.append(local if parent < 0 else compose(worlds[parent], local))
    return worlds


def bone_world_poses(skeleton: Skeleton, worlds: list[Pose]) -> dict[int, Pose]:
    """Map bone index -> world pose, inheriting nodeless bones from the nearest
    lower-numbered bone that has a node (or the identity if there is none)."""
    node_bones: dict[int, int] = {}
    for index, node in enumerate(skeleton.nodes):
        if node.bone_index >= 0:
            node_bones.setdefault(node.bone_index, index)
    result: dict[int, Pose] = {}
    for bone in range(skeleton.bone_count):
        if bone in node_bones:
            result[bone] = worlds[node_bones[bone]]
        else:
            proxy = max((candidate for candidate in node_bones if candidate < bone), default=None)
            result[bone] = worlds[node_bones[proxy]] if proxy is not None else IDENTITY_POSE
    return result


def skin_matrices(
    skeleton: Skeleton, pose_worlds: list[Pose] | None = None
) -> dict[int, Pose]:
    """Per-bone skinning matrix ``pose_world * inverse(bind_world)``.

    Identity at the bind pose; a caller passes ``pose_worlds`` to deform into a
    different pose while the inverse binds stay fixed at the bind pose.
    """
    bind_worlds = node_world_poses(skeleton)
    bind_bone = bone_world_poses(skeleton, bind_worlds)
    inverse_bind = {bone: inverse_pose(world) for bone, world in bind_bone.items()}
    current = bind_worlds if pose_worlds is None else pose_worlds
    current_bone = bone_world_poses(skeleton, current)
    return {bone: compose(current_bone[bone], inverse_bind[bone]) for bone in current_bone}


def apply_pose(pose: Pose, x: float, y: float, z: float) -> tuple[float, float, float]:
    r0, r1, r2, r3, r4, r5, r6, r7, r8 = pose[:9]
    tx, ty, tz = pose[9:12]
    return (
        r0 * x + r1 * y + r2 * z + tx,
        r3 * x + r4 * y + r5 * z + ty,
        r6 * x + r7 * y + r8 * z + tz,
    )


def _to_float32(value: float) -> float:
    return array("f", (value,))[0]


def deform(
    model: RenderModel,
    skin: SkinData,
    hierarchy: ModelHierarchy,
    skeleton: Skeleton,
    pose_worlds: list[Pose] | None = None,
) -> list[array]:
    """Deform every sub-mesh; returns one flat ``array('f')`` of xyz per sub-mesh."""
    matrices = skin_matrices(skeleton, pose_worlds)
    result: list[array] = []
    for submesh, skin_chunk in zip(model.submeshes, skin.chunks):
        palette = hierarchy.palette_for(submesh.name)
        out = array("f", bytes(4 * len(submesh.vertices) * 3))
        for index, (vertex, influences) in enumerate(zip(submesh.vertices, skin_chunk.vertices)):
            x = y = z = 0.0
            for slot in range(4):
                weight = influences.weights[slot]
                if weight == 0.0:
                    continue
                blend = influences.indices[slot]
                bone = palette[blend] if 0 <= blend < len(palette) else blend
                px, py, pz = apply_pose(matrices.get(bone, IDENTITY_POSE), vertex.px, vertex.py, vertex.pz)
                x += weight * px
                y += weight * py
                z += weight * pz
            base = index * 3
            out[base] = _to_float32(x)
            out[base + 1] = _to_float32(y)
            out[base + 2] = _to_float32(z)
        result.append(out)
    return result


def demo_pose_local(skeleton: Skeleton) -> list[Pose]:
    """A deterministic test pose: each node rotated about Z by ``0.05 * index`` rad."""
    import math

    from .model_collision import pose_from

    poses: list[Pose] = []
    for index, node in enumerate(skeleton.nodes):
        angle = 0.05 * index
        half = angle * 0.5
        orientation = (0.0, 0.0, math.sin(half), math.cos(half))
        poses.append(pose_from(node.translation, orientation))
    return poses


_FNV_OFFSET = 0xCBF29CE484222325
_FNV_PRIME = 0x100000001B3


def _fnv1a64_update(digest: int, payload: bytes) -> int:
    for byte in payload:
        digest = ((digest ^ byte) * _FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
    return digest


def digest_deformed(names: list[str], bind: list[array], demo: list[array]) -> int:
    """FNV-1a64 over sub-mesh names, vertex counts and the deformed bind-pose and
    demo-pose float32 positions; matches the native ``dao-skin`` digest."""
    import struct

    digest = _FNV_OFFSET
    for name, bind_positions, demo_positions in zip(names, bind, demo):
        encoded = name.encode("utf-8")
        digest = _fnv1a64_update(digest, struct.pack("<I", len(encoded)))
        digest = _fnv1a64_update(digest, encoded)
        digest = _fnv1a64_update(digest, struct.pack("<I", len(bind_positions) // 3))
        digest = _fnv1a64_update(digest, bind_positions.tobytes())
        digest = _fnv1a64_update(digest, demo_positions.tobytes())
    return digest
