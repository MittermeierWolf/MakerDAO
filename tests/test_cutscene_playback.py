from __future__ import annotations

import math

from dao_port.curve import value_at
from dao_port.cutscene import (
    CurveKey,
    CurvePoint,
    CurveTangent,
    CutActor,
    CutScene,
    CutTrack,
    NamedParam,
)
from dao_port.cutscene_playback import (
    sample,
    quat_rotate,
    yaw_pitch_roll,
)
from dao_port.stage import Stage, StageCamera, StagePlace


def _const(value: float) -> CurveKey:
    return CurveKey(value=value, points=((CurvePoint(0.0, value)),), tangents=())


def _curve(points, kinds, controls=()) -> CurveKey:
    tangents = []
    for index, kind in enumerate(kinds):
        if kind == 0:
            in_a, in_b, out_a, out_b = controls[index]
            tangents.append(CurveTangent(0, in_a, in_b, out_a, out_b))
        else:
            tangents.append(CurveTangent(kind, 0.0, 0.0, 0.0, 0.0))
    return CurveKey(
        value=0.0,
        points=tuple(CurvePoint(t, v) for t, v in points),
        tangents=tuple(tangents),
    )


def _scene(actors: tuple[CutActor, ...], duration: float = 4.0) -> CutScene:
    return CutScene(
        end_script="",
        cub="x.cub",
        duration=duration,
        fps=30,
        curves=(),
        actors=actors,
        area="",
        stage="",
    )


def test_curve_no_keys_returns_base_value() -> None:
    curve = CurveKey(7.0, (), ())
    assert value_at(curve, 1.0) == 7.0


def test_curve_clamps_to_first_and_last_key() -> None:
    curve = _curve([(1.0, 2.0), (3.0, 8.0)], [1])
    assert value_at(curve, -5.0) == 2.0
    assert value_at(curve, 0.5) == 2.0
    assert value_at(curve, 9.0) == 8.0


def test_curve_linear_step_and_bezier() -> None:
    linear = _curve([(0.0, 0.0), (2.0, 10.0)], [1])
    assert abs(value_at(linear, 1.0) - 5.0) < 1e-4
    step = _curve([(0.0, 0.0), (2.0, 10.0)], [2])
    assert value_at(step, 1.9) == 0.0
    assert value_at(step, 2.0) == 10.0
    bezier = _curve(
        [(0.0, 0.0), (2.0, 10.0)],
        [0],
        controls=[(2.0 / 3.0, 0.0, 4.0 / 3.0, 10.0)],
    )
    assert abs(value_at(bezier, 1.0) - 5.0) < 1e-3
    assert value_at(bezier, 0.0) == 0.0
    assert value_at(bezier, 2.0) == 10.0


def test_curve_slope_linear_step_and_bezier() -> None:
    from dao_port.curve import slope_at

    linear = _curve([(0.0, 0.0), (2.0, 10.0)], [1])
    assert abs(slope_at(linear, 1.0) - 5.0) < 1e-4
    step = _curve([(0.0, 0.0), (2.0, 10.0)], [2])
    assert slope_at(step, 1.0) == 0.0
    bezier = _curve(
        [(0.0, 0.0), (2.0, 10.0)],
        [0],
        controls=[(2.0 / 3.0, 0.0, 4.0 / 3.0, 10.0)],
    )
    assert abs(slope_at(bezier, 1.0) - 7.5) < 1e-2


def test_orientation_follows_move_spline_travel_slope() -> None:
    move = CutTrack(
        type_id=17,
        start=0.0,
        end=10.0,
        name="",
        curves=(_curve([(0.0, 0.0), (10.0, 20.0)], [1]), _const(0.0), _const(0.0)),
    )
    follow = CutTrack(type_id=39, start=0.0, end=10.0, name="", curves=())
    actor = CutActor(tag="A", template="", index=1, tracks=(move, follow))
    sampled = sample(_scene((actor,)), 1.0, Stage(places=(), cameras=()))
    orientation = sampled.actors[0].orientation
    expected = yaw_pitch_roll(-90.0, 0.0, 0.0)
    for got, want in zip(orientation, expected):
        assert abs(got - want) < 1e-4


def test_yaw_pitch_roll_matches_recorded_quaternion() -> None:
    q = yaw_pitch_roll(-75.026, 2.944, 0.0)
    expected = (0.02038, -0.01564, -0.60874, 0.79295)
    for got, want in zip(q, expected):
        assert abs(got - want) < 2e-4


def test_move_spline_is_rotated_by_origin_orientation_and_stage() -> None:
    move = CutTrack(
        type_id=17,
        start=0.0,
        end=1e10,
        name="",
        curves=(_const(1.0), _const(0.0), _const(0.0)),
    )
    actor = CutActor(
        tag="A",
        template="",
        index=1,
        tracks=(move,),
        origin_pos=(1.0, 2.0, 0.0),
        origin_ori=yaw_pitch_roll(90.0, 0.0, 0.0),
    )
    sampled = sample(
        _scene((actor,)),
        0.0,
        Stage(places=(), cameras=()),
        stage_position=(10.0, 0.0, 0.0),
        stage_orientation=yaw_pitch_roll(90.0, 0.0, 0.0),
    )
    position = sampled.actors[0].position
    assert abs(position[0] - 7.0) < 1e-4
    assert abs(position[1] - 1.0) < 1e-4
    assert abs(position[2]) < 1e-4


def test_active_camera_switches_and_fov_follows_camera() -> None:
    event_a = CutTrack(
        type_id=11, start=0.0, end=0.0, name="", curves=(), active_camera=3
    )
    event_b = CutTrack(
        type_id=11, start=2.0, end=2.0, name="", curves=(), active_camera=5
    )
    master = CutActor(tag="MASTER", template="", index=0, tracks=(event_a, event_b))
    cam_a = CutActor(
        tag="CamA",
        template="",
        index=3,
        tracks=(
            CutTrack(type_id=13, start=0.0, end=1e10, name="", curves=(_const(45.0),)),
        ),
    )
    cam_b = CutActor(
        tag="CamB",
        template="",
        index=5,
        tracks=(
            CutTrack(type_id=13, start=0.0, end=1e10, name="", curves=(_const(30.0),)),
        ),
    )
    scene = _scene((master, cam_a, cam_b))
    early = sample(scene, 1.0)
    assert early.camera_index == 3
    assert early.camera_fov == 45.0
    late = sample(scene, 2.5)
    assert late.camera_index == 5
    assert late.camera_fov == 30.0


def test_conversation_camera_turn_offset_scales_and_hands_off() -> None:
    event = CutTrack(
        type_id=11, start=0.0, end=0.0, name="", curves=(), active_camera=3
    )
    master = CutActor(tag="MASTER", template="", index=0, tracks=(event,))
    camera = CutActor(tag="Camera", template="", index=3, tracks=())
    scene = _scene((master, camera))
    mid = sample(scene, 1.5, conversation_turn_offset=(30.0, 10.0, 0.0))
    assert abs(mid.conversation_camera_turn_offset[0] - 15.0) < 1e-6
    assert abs(mid.conversation_camera_turn_offset[1] - 5.0) < 1e-6
    expected = yaw_pitch_roll(15.0, 5.0, 0.0)
    for got, want in zip(mid.camera_orientation, expected):
        assert abs(got - want) < 1e-4
    end = sample(scene, 3.0, conversation_turn_offset=(30.0, 10.0, 0.0))
    assert end.conversation_camera_turn_offset == (0.0, 0.0, 0.0)
    assert end.camera_orientation == (0.0, 0.0, 0.0, 1.0)
    late = sample(scene, 3.5, conversation_turn_offset=(30.0, 10.0, 0.0))
    assert late.conversation_camera_turn_offset == (0.0, 0.0, 0.0)


def test_animation_clip_time_and_weight() -> None:
    weight = _curve([(1.0, 0.0), (3.0, 100.0)], [1])
    clip = CutTrack(
        type_id=4,
        start=1.0,
        end=3.0,
        name="",
        curves=(weight,),
        clip="mh.po_pose_a__1",
        speed=0.5,
        offset=0.25,
    )
    actor = CutActor(tag="A", template="", index=2, tracks=(clip,))
    sampled = sample(_scene((actor,)), 2.0)
    clips = sampled.actors[0].clips
    assert len(clips) == 1
    assert clips[0].clip == "mh.po_pose_a__1"
    assert abs(clips[0].clip_time - 0.75) < 1e-6
    assert abs(clips[0].weight - 0.5) < 1e-6
    # A finished clip record persists (CutscenePlayer keeps the played clip
    # in the actor tree) until a later non-additive animation action removes it;
    # the clamped sample sits just before Stop and the weight is sampled there.
    held = sample(_scene((actor,)), 3.5).actors[0].clips
    assert len(held) == 1
    assert held[0].clip == "mh.po_pose_a__1"
    assert abs(held[0].clip_time - 1.2495) < 1e-6
    assert abs(held[0].weight - 1.0) < 1e-6


def test_jump_to_place_overrides_origin() -> None:
    jump = CutTrack(
        type_id=25,
        start=0.0,
        end=1e10,
        name="",
        curves=(),
        target="pc",
    )
    actor = CutActor(
        tag="A",
        template="",
        index=4,
        tracks=(jump,),
        origin_pos=(99.0, 99.0, 0.0),
    )
    stage = Stage(
        places=(
            StagePlace(
                tag="pc",
                position=(5.0, 6.0, 0.5),
                orientation=yaw_pitch_roll(0.0, 0.0, 0.0),
            ),
        ),
        cameras=(),
    )
    sampled = sample(_scene((actor,)), 0.0, stage)
    position = sampled.actors[0].position
    assert abs(position[0] - 5.0) < 1e-6
    assert abs(position[1] - 6.0) < 1e-6
    assert abs(position[2] - 0.5) < 1e-6


def test_quat_rotate_matches_yaw() -> None:
    rotated = quat_rotate(yaw_pitch_roll(90.0, 0.0, 0.0), (1.0, 0.0, 0.0))
    assert abs(rotated[0]) < 1e-5
    assert abs(rotated[1] - 1.0) < 1e-5


def test_digest_is_deterministic_and_time_dependent() -> None:
    actor = CutActor(tag="A", template="", index=0, tracks=())
    scene = _scene((actor,))
    assert sample(scene, 1.0).digest == sample(scene, 1.0).digest
    assert isinstance(sample(scene, 0.0).digest, int)
    assert not math.isnan(sample(scene, 0.0).camera_fov)


def test_jump_to_camera_using_stage_rig_and_fov() -> None:
    master = CutActor(
        tag="MASTER",
        template="",
        index=0,
        tracks=(
            CutTrack(
                type_id=11, start=0.0, end=0.0, name="", curves=(), active_camera=7
            ),
        ),
    )
    camera = CutActor(
        tag="Camera",
        template="",
        index=7,
        tracks=(
            CutTrack(
                type_id=17,
                start=0.0,
                end=1e10,
                name="",
                curves=(_const(99.0), _const(99.0), _const(99.0)),
            ),
            CutTrack(
                type_id=13,
                start=0.0,
                end=1e10,
                name="",
                curves=(_const(45.0),),
            ),
            CutTrack(
                type_id=24,
                start=0.0,
                end=1e10,
                name="",
                curves=(),
                target="rig",
            ),
        ),
    )
    stage = Stage(
        places=(),
        cameras=(
            StageCamera(
                tag="rig",
                position=(2.0, 3.0, 1.0),
                orientation=yaw_pitch_roll(90.0, 0.0, 0.0),
                fov=25.0,
            ),
        ),
    )
    sampled = sample(_scene((master, camera)), 1.0, stage)
    assert sampled.camera_index == 7
    for got, want in zip(sampled.camera_position, (2.0, 3.0, 1.0)):
        assert abs(got - want) < 1e-6
    assert abs(sampled.camera_fov - 25.0) < 1e-6


def _colorfade_track(start: float, end: float) -> CutTrack:
    params = [
        *(NamedParam("StartColour", 0.0, -1, channel) for channel in range(4)),
        *(NamedParam("EndColour", 0.0, -1, channel) for channel in range(4)),
        NamedParam("TimeToFade", 2.0, -1, -1),
    ]
    params[3] = NamedParam("StartColour", 1.0, -1, 3)
    return CutTrack(
        type_id=19,
        start=start,
        end=end,
        name="da_colorfade",
        curves=(),
        params=tuple(params),
    )


def test_colorfade_on_master_actor() -> None:
    master = CutActor(
        tag="MASTER",
        template="",
        index=0,
        tracks=(_colorfade_track(0.0, 10.0),),
    )
    scene = _scene((master,))
    at_half = sample(scene, 1.0)
    assert at_half.fade_active
    assert abs(at_half.fade_colour[3] - 0.5) < 1e-6
    assert at_half.fade_colour[:3] == (0.0, 0.0, 0.0)
    at_end = sample(scene, 2.0)
    assert at_end.fade_active
    assert at_end.fade_colour[3] == 0.0
    before = sample(scene, -1.0)
    assert not before.fade_active


def test_colorfade_ignored_on_non_master_non_camera_actor() -> None:
    other = CutActor(
        tag="arl100cr_isolde",
        template="",
        index=4,
        tracks=(_colorfade_track(0.0, 10.0),),
    )
    sampled = sample(_scene((other,)), 0.5)
    assert not sampled.fade_active


def test_actor_pose_base_clip_fields() -> None:
    actor = CutActor(
        tag="arl100cr_isolde",
        template="",
        index=4,
        tracks=(),
    )
    actor = type(actor)(
        tag=actor.tag,
        template=actor.template,
        index=actor.index,
        tracks=actor.tracks,
        pose=8,
        pose_speed=0.75,
        previous_pose=0,
        transition_delay=2.0,
    )
    sampled = sample(_scene((actor,)), 0.0)
    assert sampled.actors[0].pose_clip == "pose_8"
    assert abs(sampled.actors[0].pose_speed - 0.75) < 1e-6
    assert sampled.actors[0].previous_pose == 0
    assert abs(sampled.actors[0].transition_delay - 2.0) < 1e-6
    master = sample(
        _scene((CutActor(tag="MASTER", template="", index=0, tracks=()),)), 0.0
    )
    assert master.actors[0].pose_clip == ""


def test_change_visibility_events_persist_until_next_event() -> None:
    actor = CutActor(
        tag="OWNER",
        template="",
        index=3,
        tracks=(
            CutTrack(type_id=32, start=0.5, end=0.5, name="", curves=(), visible=0),
            CutTrack(type_id=32, start=2.0, end=2.0, name="", curves=(), visible=1),
        ),
    )
    scene = _scene((actor,))
    assert sample(scene, 0.2).actors[0].visible
    assert not sample(scene, 0.6).actors[0].visible
    assert not sample(scene, 1.9).actors[0].visible
    assert sample(scene, 2.1).actors[0].visible


def test_speak_line_active_window_fields() -> None:
    actor = CutActor(
        tag="arl150cr_lloyd",
        template="",
        index=1,
        tracks=(
            CutTrack(
                type_id=23,
                start=1.0,
                end=3.0,
                name="",
                curves=(),
                strref=123456,
                lipsync_set="lloyd_set",
                vo_bank="lloyd_vo",
            ),
        ),
    )
    scene = _scene((actor,))
    assert sample(scene, 0.5).actors[0].speak_strref == 0
    active = sample(scene, 1.5).actors[0]
    assert active.speak_strref == 123456
    assert active.speak_lipsync_set == "lloyd_set"
    assert active.speak_vo_bank == "lloyd_vo"
    assert sample(scene, 3.5).actors[0].speak_strref == 0


def test_headtracking_active_window_and_defaults() -> None:
    default = CutTrack(type_id=28, start=0.0, end=1.0, name="", curves=())
    assert default.headtrack_speed == 1.0
    actor = CutActor(
        tag="OWNER",
        template="",
        index=4,
        tracks=(
            CutTrack(
                type_id=28,
                start=1.0,
                end=3.0,
                name="",
                curves=(),
                headtrack_target=77,
                headtrack_speed=0.5,
                headtrack_realign_start=255,
                headtrack_realign_cont=0,
            ),
        ),
    )
    scene = _scene((actor,))
    assert sample(scene, 0.5).actors[0].headtrack is None
    active = sample(scene, 1.5).actors[0].headtrack
    assert active is not None
    assert active.target_actor_id == 77
    assert active.turn_speed == 0.5
    assert active.realign_start
    assert not active.realign_cont
    assert sample(scene, 3.5).actors[0].headtrack is None


def test_gad_root_motion_and_extended_end_offset() -> None:
    track = CutTrack(
        type_id=4,
        start=1.0,
        end=3.0,
        name="",
        curves=(),
        clip="x__1",
        play_gad=1,
        blend_gad=0,
        extend_gad=1,
        apply_future_gads=1,
        gad_positions=(
            0.0, 0.0, 0.0, 0.0,
            1.0, 2.0, 0.0, 0.0,
            2.0, 4.0, 0.0, 0.0,
        ),
        gad_rotations=(
            0.0, 0.0, 0.0, 0.0, 1.0,
            2.0, 0.0, 0.0, 0.0, 1.0,
        ),
    )
    actor = CutActor(
        tag="walker",
        template="",
        index=1,
        tracks=(track,),
        origin_pos=(10.0, 20.0, 30.0),
    )
    scene = _scene((actor,))
    active = sample(scene, 2.0).actors[0]
    assert abs(active.position[0] - 12.0) < 1e-6
    assert abs(active.position[1] - 20.0) < 1e-6
    assert abs(active.orientation[3] - 1.0) < 1e-6
    extended = sample(scene, 4.0).actors[0]
    assert abs(extended.position[0] - 14.0) < 1e-6
    assert abs(extended.position[1] - 20.0) < 1e-6


def test_shake_noise_rotates_and_moves_actor() -> None:
    from dao_port.cutscene import CurveKey
    from dao_port.cutscene_playback import _apply_shake

    constant = CurveKey(1.0, (), ())
    rotate_track = CutTrack(
        type_id=20,
        start=0.0,
        end=1.0,
        name="",
        curves=(constant, constant, constant),
        shake_type=1,
        noise_seed=100082,
        noise_frequency=0.6,
        noise_type=1,
        noise_correlated=0,
        noise_roughness=0.0,
        ramp_in=0.5,
        ramp_out=0.5,
    )
    actor = CutActor(tag="Primary Camera", template="", index=1, tracks=(rotate_track,))
    pos, ori = _apply_shake(actor, 0.0, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0))
    assert ori == (0.0, 0.0, 0.0, 1.0)
    pos, ori = _apply_shake(actor, 0.4, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0))
    assert abs(ori[3] - 1.0) > 1e-6 or abs(ori[0]) > 1e-6
    _, ori_again = _apply_shake(actor, 0.4, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0))
    assert ori == ori_again
    move_track = CutTrack(
        type_id=20,
        start=0.0,
        end=1.0,
        name="",
        curves=(constant, constant, constant),
        shake_type=2,
        noise_seed=100082,
        noise_frequency=0.6,
        noise_type=1,
        noise_correlated=0,
        ramp_in=0.5,
        ramp_out=0.5,
    )
    moving = CutActor(tag="Primary Camera", template="", index=1, tracks=(move_track,))
    moved, moved_ori = _apply_shake(moving, 0.4, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0))
    assert moved != (0.0, 0.0, 0.0)
    assert moved_ori == (0.0, 0.0, 0.0, 1.0)


def test_jump_to_place_look_at_faces_target_place() -> None:
    jump = CutTrack(
        type_id=25,
        start=0.0,
        end=1e10,
        name="",
        curves=(),
        target="pc",
        look_at="look",
    )
    actor = CutActor(tag="A", template="", index=4, tracks=(jump,))
    stage = Stage(
        places=(
            StagePlace("pc", (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0)),
            StagePlace("look", (1.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0)),
        ),
        cameras=(),
    )
    sampled = sample(_scene((actor,)), 0.0, stage).actors[0]
    # +X target: engine ToAngle direction -> yaw -90 degrees around Z.
    assert abs(sampled.orientation[2] + math.sqrt(0.5)) < 1e-5
    assert abs(sampled.orientation[3] - math.sqrt(0.5)) < 1e-5


def test_jump_to_camera_default_place_camera() -> None:
    master = CutActor(
        tag="MASTER",
        template="",
        index=0,
        tracks=(
            CutTrack(type_id=11, start=0.0, end=0.0, name="", curves=(), active_camera=7),
        ),
    )
    camera = CutActor(
        tag="Primary Camera",
        template="",
        index=7,
        tracks=(
            CutTrack(
                type_id=13,
                start=0.0,
                end=1e10,
                name="",
                curves=(_const(45.0),),
            ),
            CutTrack(
                type_id=24,
                start=0.0,
                end=1e10,
                name="",
                curves=(),
                target="actor2",
                camera_default=255,
            ),
        ),
    )
    stage = Stage(
        places=(
            StagePlace(
                tag="actor2",
                position=(0.0, 0.0, 0.0),
                orientation=(0.0, 0.0, 0.0, 1.0),
                default_camera="cam2_1_2",
            ),
        ),
        cameras=(
            StageCamera(
                tag="cam2_1_2",
                position=(2.0, 3.0, 1.0),
                orientation=yaw_pitch_roll(90.0, 0.0, 0.0),
                fov=28.0,
            ),
        ),
    )
    sampled = sample(_scene((master, camera)), 1.0, stage)
    assert sampled.camera_index == 7
    assert abs(sampled.camera_position[0] - 2.0) < 1e-6
    assert abs(sampled.camera_position[1] - 3.0) < 1e-6
    assert abs(sampled.camera_position[2] - 1.0) < 1e-6
    assert abs(sampled.camera_fov - 28.0) < 1e-6


def test_jump_to_camera_unresolved_uses_engine_defaults() -> None:
    master = CutActor(
        tag="MASTER",
        template="",
        index=0,
        tracks=(
            CutTrack(type_id=11, start=0.0, end=0.0, name="", curves=(), active_camera=7),
        ),
    )
    camera = CutActor(
        tag="Primary Camera",
        template="",
        index=7,
        tracks=(
            CutTrack(type_id=13, start=0.0, end=1e10, name="", curves=(_const(45.0),)),
            CutTrack(
                type_id=24,
                start=0.0,
                end=1e10,
                name="",
                curves=(),
                target="missing_place",
                camera_default=1,
            ),
        ),
    )
    stage = Stage(places=(), cameras=())
    sampled = sample(_scene((master, camera)), 1.0, stage)
    assert sampled.camera_position == (0.0, 0.0, 0.0)
    assert abs(sampled.camera_fov - 60.0) < 1e-6


def test_jump_to_camera_henchman_uses_henchman_place_default_camera() -> None:
    master = CutActor(
        tag="MASTER",
        template="",
        index=0,
        tracks=(
            CutTrack(type_id=11, start=0.0, end=0.0, name="", curves=(), active_camera=9),
        ),
    )
    hench = CutActor(
        tag="HENCH:gen00fl_dog",
        template="",
        index=5,
        tracks=(
            CutTrack(
                type_id=25,
                start=0.0,
                end=1e10,
                name="",
                curves=(),
                target="dog_spot",
            ),
        ),
    )
    camera = CutActor(
        tag="Primary Camera",
        template="",
        index=9,
        tracks=(
            CutTrack(
                type_id=24,
                start=0.0,
                end=1e10,
                name="",
                curves=(),
                target="",
                camera_henchman=255,
            ),
        ),
    )
    scene = CutScene(
        end_script="",
        cub="x.cub",
        duration=4.0,
        fps=30,
        curves=(),
        actors=(master, hench, camera),
        area="",
        stage="",
        henchman_tag="gen00fl_dog",
    )
    stage = Stage(
        places=(
            StagePlace(
                tag="dog_spot",
                position=(0.0, 0.0, 0.0),
                orientation=(0.0, 0.0, 0.0, 1.0),
                default_camera="dog_cam",
            ),
        ),
        cameras=(
            StageCamera(
                tag="dog_cam",
                position=(4.0, 5.0, 2.0),
                orientation=(0.0, 0.0, 0.0, 1.0),
                fov=33.0,
            ),
        ),
    )
    sampled = sample(scene, 0.0, stage)
    assert sampled.camera_position == (4.0, 5.0, 2.0)
    assert abs(sampled.camera_fov - 33.0) < 1e-6


def test_snap_to_walkmesh_track_queries_ground() -> None:
    snap = CutTrack(type_id=38, start=0.0, end=1e10, name="", curves=())
    actor = CutActor(
        tag="A",
        template="",
        index=1,
        tracks=(snap,),
        origin_pos=(1.0, 2.0, 10.0),
    )
    calls: list[tuple[float, float, float]] = []

    def ground(x: float, y: float, ceiling: float) -> float | None:
        calls.append((x, y, ceiling))
        return 5.0

    sampled = sample(_scene((actor,)), 0.0, ground_height=ground)
    assert sampled.actors[0].position == (1.0, 2.0, 5.0)
    assert calls and calls[0] == (1.0, 2.0, 12.0)
    unchanged = sample(_scene((actor,)), 0.0)
    assert unchanged.actors[0].position == (1.0, 2.0, 10.0)


def test_jump_to_place_snaps_before_gad_and_snap_track_after() -> None:
    jump = CutTrack(
        type_id=25,
        start=0.0,
        end=1e10,
        name="",
        curves=(),
        target="p",
    )
    gad = CutTrack(
        type_id=4,
        start=0.0,
        end=1e10,
        name="",
        curves=(),
        clip="walk",
        play_gad=1,
        gad_positions=(0.0, 0.0, 0.0, 1.0),
        gad_rotations=(0.0, 0.0, 0.0, 0.0, 1.0),
    )
    snap = CutTrack(type_id=38, start=0.0, end=1e10, name="", curves=())
    stage = Stage(
        places=(
            StagePlace(
                tag="p",
                position=(0.0, 0.0, 0.0),
                orientation=(0.0, 0.0, 0.0, 1.0),
            ),
        ),
        cameras=(),
    )

    def ground(x: float, y: float, ceiling: float) -> float | None:
        return 3.0

    without_snap = CutActor(tag="A", template="", index=2, tracks=(jump, gad))
    after_gad = sample(_scene((without_snap,)), 0.0, stage, ground_height=ground)
    # JumpToPlace snaps at category 10; the GAD offset adds after the snap.
    assert abs(after_gad.actors[0].position[2] - 4.0) < 1e-6

    with_snap = CutActor(
        tag="A", template="", index=2, tracks=(jump, gad, snap)
    )
    grounded = sample(_scene((with_snap,)), 0.0, stage, ground_height=ground)
    # ActionSnapToWalkmesh (category 30) grounds the post-GAD position again.
    assert abs(grounded.actors[0].position[2] - 3.0) < 1e-6


def _camera_stage(look_type: int, **camera_kwargs) -> Stage:
    return Stage(
        places=(
            StagePlace("src", (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0)),
            StagePlace("tgt", (6.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0)),
        ),
        cameras=(
            StageCamera(
                tag="rig",
                position=(0.0, 5.0, 2.0),
                orientation=(0.0, 0.0, 0.0, 1.0),
                fov=30.0,
                looking_at_type=look_type,
                **camera_kwargs,
            ),
        ),
    )


def _camera_scene(extra_actors=()) -> CutScene:
    master = CutActor(
        tag="MASTER",
        template="",
        index=0,
        tracks=(
            CutTrack(type_id=11, start=0.0, end=0.0, name="", curves=(), active_camera=1),
        ),
    )
    camera = CutActor(
        tag="Primary Camera",
        template="",
        index=1,
        tracks=(
            CutTrack(
                type_id=24,
                start=0.0,
                end=1e10,
                name="",
                curves=(),
                target="rig",
            ),
        ),
    )
    return _scene((master, camera, *extra_actors))


def test_camera_look_at_pitch_adjusts_height_and_pitch() -> None:
    source = CutActor(
        tag="SRC",
        template="",
        index=2,
        tracks=(
            CutTrack(type_id=25, start=0.0, end=1e10, name="", curves=(), target="src"),
        ),
    )
    target = CutActor(
        tag="TGT",
        template="",
        index=3,
        tracks=(
            CutTrack(type_id=25, start=0.0, end=1e10, name="", curves=(), target="tgt"),
        ),
    )
    stage = _camera_stage(
        2, looking_from="src", looking_at_primary="tgt", looking_at_secondary="ignored"
    )

    def height(actor: CutActor) -> float:
        return 3.5 if actor.tag == "SRC" else 1.75

    sampled = sample(
        _camera_scene((source, target)), 0.0, stage, actor_height=height
    )
    assert abs(sampled.camera_position[2] - 4.0) < 1e-6
    angle = math.atan(-0.4)
    assert abs(sampled.camera_orientation[0] - math.sin(angle * 0.5)) < 1e-5
    assert abs(sampled.camera_orientation[1]) < 1e-6
    assert abs(sampled.camera_orientation[3] - math.cos(angle * 0.5)) < 1e-5


def test_camera_look_at_height_averages_ground_and_heights() -> None:
    primary = CutActor(
        tag="PRI",
        template="",
        index=2,
        tracks=(
            CutTrack(type_id=25, start=0.0, end=1e10, name="", curves=(), target="tgt"),
        ),
    )
    secondary_actor = CutActor(
        tag="SEC",
        template="",
        index=3,
        tracks=(
            CutTrack(type_id=25, start=0.0, end=1e10, name="", curves=(), target="src"),
        ),
    )
    stage = _camera_stage(
        1,
        looking_from="",
        looking_at_primary="tgt",
        looking_at_secondary="src extra",
    )

    def ground(x: float, y: float, ceiling: float) -> float | None:
        # tgt place is at (6,0,0); src place is at (0,0,0).
        if abs(x - 6.0) < 1e-9:
            return 7.0
        if abs(x - 0.0) < 1e-9:
            return 1.0
        return None

    def height(actor: CutActor) -> float:
        return {"PRI": 2.75, "SEC": 2.25}.get(actor.tag, 1.75)

    sampled = sample(
        _camera_scene((primary, secondary_actor)),
        0.0,
        stage,
        ground_height=ground,
        actor_height=height,
    )
    # tgt: ground delta 7 + (2.75-1.75) = 8; src: 1 + (2.25-1.75) = 1.5; avg 4.75.
    assert abs(sampled.camera_position[2] - (2.0 + 4.75)) < 1e-6


def test_camera_look_at_height_type3_uses_ground_only() -> None:
    primary = CutActor(
        tag="PRI",
        template="",
        index=2,
        tracks=(
            CutTrack(type_id=25, start=0.0, end=1e10, name="", curves=(), target="tgt"),
        ),
    )
    stage = _camera_stage(3, looking_from="", looking_at_primary="tgt")

    def ground(x: float, y: float, ceiling: float) -> float | None:
        return 5.0 if abs(x - 6.0) < 1e-9 else None

    sampled = sample(
        _camera_scene((primary,)), 0.0, stage, ground_height=ground
    )
    assert abs(sampled.camera_position[2] - 7.0) < 1e-6
