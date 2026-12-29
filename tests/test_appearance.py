"""Appearance movement-speed columns (``apr_base.gda``)."""

from __future__ import annotations

import os
from pathlib import Path

import pytest

from dao_port.appearance import AppearanceTable
from dao_port.resource_manager import ResourceManager

INSTALL = Path(os.environ.get("DAO_ROOT", Path(__file__).resolve().parents[1] / "game-install"))


@pytest.mark.skipif(not INSTALL.is_dir(), reason="retail installation not available")
def test_human_appearance_has_exploration_and_combat_move_speeds() -> None:
    rows = AppearanceTable(ResourceManager(str(INSTALL), use_cache=False)).rows
    human = next(row for row in rows.values() if row.name == "Human")
    # Exploration walk/run (m/s) and the authored animation speeds used for
    # playback rates game_speed / anim_speed.
    assert human.game_walk_speed == pytest.approx(1.54, abs=1e-3)
    assert human.game_run_speed == pytest.approx(6.0, abs=1e-3)
    assert human.anim_walk_speed == pytest.approx(1.54, abs=1e-3)
    assert human.anim_run_speed == pytest.approx(3.62, abs=1e-2)
    # MovementController::SetCombatSpeed switches GetSpeed to the combat
    # columns: forward 4.66 m/s (0x0dc3ebb2) and move-target/strafe 3.5 m/s
    # (0x03186054). ComputePlayRate uses anim_combat_speed 3.62 (forward) or
    # anim_combat_strafe_speed 2.0 (strafe).
    assert human.game_combat_speed == pytest.approx(4.66, abs=1e-2)
    assert human.game_combat_strafe_speed == pytest.approx(3.5, abs=1e-2)
    assert human.anim_combat_speed == pytest.approx(3.62, abs=1e-2)
    assert human.anim_combat_strafe_speed == pytest.approx(2.0, abs=1e-2)
    # CAppearance::SetRadius: apr_base field 10066, used as personal space in
    # IsWithinCombatApproachRange (1.5 slack + both radii).
    assert human.radius == pytest.approx(0.35, abs=1e-2)
