"""Tests for the linear blend skinning oracle."""

from __future__ import annotations

import math

from dao_port.model import (
    ModelHierarchy,
    ModelSubmesh,
    RenderModel,
    RenderSubmesh,
    RenderVertex,
    Skeleton,
    SkeletonNode,
    SkinChunk,
    SkinData,
    SkinVertex,
)
from dao_port.model_collision import pose_from
from dao_port.skinning import (
    bone_world_poses,
    deform,
    demo_pose_local,
    digest_deformed,
    inverse_pose,
    node_world_poses,
)

IDENTITY = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0)


def _node(name, bone, parent, translation):
    return SkeletonNode(
        name=name,
        bone_index=bone,
        parent_index=parent,
        translation=translation,
        rotation=(0.0, 0.0, 0.0, 1.0),
    )


def _vertex(x, y, z):
    return RenderVertex(px=x, py=y, pz=z, nx=0.0, ny=0.0, nz=0.0, u=0.0, v=0.0)


def _influence(blend):
    return SkinVertex(weights=(1.0, 0.0, 0.0, 0.0), indices=(blend, 0, 0, 0))


def _synthetic():
    skeleton = Skeleton(
        bone_count=2,
        nodes=(_node("Root", 0, -1, (0.0, 0.0, 0.0)), _node("Child", 1, 0, (1.0, 0.0, 0.0))),
        digest=0,
    )
    hierarchy = ModelHierarchy(
        name="H",
        mesh_name="M.msh",
        bone_count=2,
        submeshes=(ModelSubmesh("M", "group", "mat", "", (0, 1)),),
        digest=0,
    )
    model = RenderModel(
        name="H",
        mesh_name="M.msh",
        submeshes=(
            RenderSubmesh("M", "mat", (_vertex(2.0, 0.0, 0.0), _vertex(0.5, 0.0, 0.0)), ()),
        ),
        digest=0,
    )
    # tip vertex -> bone 1 (palette slot 1), root vertex -> bone 0 (slot 0)
    skin = SkinData(chunks=(SkinChunk("M", (_influence(1), _influence(0))),), digest=0)
    return skeleton, hierarchy, model, skin


def test_inverse_pose_round_trip():
    assert inverse_pose(IDENTITY) == IDENTITY
    translated = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 1.0, 2.0, 3.0)
    inverse = inverse_pose(translated)
    assert inverse[9:] == (-1.0, -2.0, -3.0)


def test_node_world_poses_compose_down_the_tree():
    skeleton, _, _, _ = _synthetic()
    worlds = node_world_poses(skeleton)
    assert worlds[0][9] == 0.0
    assert worlds[1][9] == 1.0  # child's own +1 X translation


def test_bind_pose_is_identity():
    skeleton, hierarchy, model, skin = _synthetic()
    deformed = deform(model, skin, hierarchy, skeleton)
    assert len(deformed) == 1
    assert deformed[0][0] == 2.0
    assert deformed[0][1] == 0.0
    assert deformed[0][3] == 0.5


def test_posed_rotation():
    skeleton, hierarchy, model, skin = _synthetic()
    half = math.pi / 4.0
    rotate_z = (0.0, 0.0, math.sin(half), math.cos(half))
    locals = [
        pose_from((0.0, 0.0, 0.0), rotate_z),
        pose_from((1.0, 0.0, 0.0), None),
    ]
    worlds = node_world_poses(skeleton, locals)
    deformed = deform(model, skin, hierarchy, skeleton, worlds)
    # (2, 0, 0) pinned to the child rotates to (0, 2, 0).
    assert abs(deformed[0][0]) < 1e-4
    assert abs(deformed[0][1] - 2.0) < 1e-4
    # (0.5, 0, 0) pinned to the root rotates to (0, 0.5, 0).
    assert abs(deformed[0][3]) < 1e-4
    assert abs(deformed[0][4] - 0.5) < 1e-4


def test_nodeless_bone_inherits_parent():
    skeleton = Skeleton(
        bone_count=3,
        nodes=(_node("Root", 0, -1, (0.0, 0.0, 0.0)), _node("Foot", 1, 0, (1.0, 0.0, 0.0))),
        digest=0,
    )
    worlds = node_world_poses(skeleton)
    bones = bone_world_poses(skeleton, worlds)
    assert bones[2] == bones[1]
    assert bones[2][9] == 1.0


def test_demo_pose_moves_all_vertices():
    skeleton, hierarchy, model, skin = _synthetic()
    demo = node_world_poses(skeleton, demo_pose_local(skeleton))
    deformed = deform(model, skin, hierarchy, skeleton, demo)
    assert any(abs(deformed[0][i] - original) > 1e-3 for i, original in
               enumerate((2.0, 0.0, 0.0, 0.5, 0.0, 0.0)))


def test_digest_deformed_is_stable():
    skeleton, hierarchy, model, skin = _synthetic()
    bind = deform(model, skin, hierarchy, skeleton)
    demo = deform(model, skin, hierarchy, skeleton,
                  node_world_poses(skeleton, demo_pose_local(skeleton)))
    names = ["M"]
    first = digest_deformed(names, bind, demo)
    second = digest_deformed(names, bind, demo)
    assert first == second
    assert first != 0
