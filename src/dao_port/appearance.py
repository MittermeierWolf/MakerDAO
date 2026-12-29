"""Creature appearance table (``apr_base.gda``) for actor binding.

Cutscene actors name a template (``.utc``) whose ``Appearance Data`` struct
carries an ``Appearance_Type`` integer. That integer indexes ``apr_base.gda``,
a GFF4 table whose row gives the creature's display name and the model base
(``C_DOGa``), and the meshes on disk are ``<model>_<n>.mmh`` with the usual
``_ll`` low-LOD variant handled by the resource resolver.

The table is a GFF4 file with numeric labels: field ``10003`` is the row list,
``10005`` the row id, ``10006`` the name and ``10010`` the model base.
"""

from __future__ import annotations

import argparse
import json
import logging
from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING

from .gff4 import GFF4Error, Struct, read_gff4_bytes

if TYPE_CHECKING:  # pragma: no cover - typing only
    from .resource_manager import ResourceManager

logger = logging.getLogger(__name__)

APPEARANCE_TABLE = "apr_base.gda"
ROW_LIST_FIELD = 10003
ROW_ID_FIELD = 10005
ROW_NAME_FIELD = 10006
ROW_MODEL_FIELD = 10010
ROW_HEAD_FIELD = 10050
ROW_ANIM_WALK_SPEED_FIELD = 10030
ROW_ANIM_RUN_SPEED_FIELD = 10031
ROW_ANIM_COMBAT_STRAFE_SPEED_FIELD = 10032
ROW_ANIM_COMBAT_SPEED_FIELD = 10033
ROW_GAME_WALK_SPEED_FIELD = 10034
ROW_GAME_RUN_SPEED_FIELD = 10035
ROW_GAME_COMBAT_STRAFE_SPEED_FIELD = 10036
ROW_GAME_COMBAT_SPEED_FIELD = 10037
# CAppearance::SizeFromAprBase reads these columns as the male/female model
# heights (engine lookup hashes 0xdd1f4c1 / 0x1b23d645; the columns are inferred
# from the values: human 1.75/1.68, elf 1.60/1.55, dwarf 1.426, dog 1.338).
ROW_HEIGHT_MALE_FIELD = 10038
ROW_HEIGHT_FEMALE_FIELD = 10039
# CAppearance::SetRadius reads apr_base field 10066 (hash 0xb04db298): the
# creature's personal-space radius (0.35 for Humans, used by
# IsWithinCombatApproachRange and movement collision).
ROW_RADIUS_FIELD = 10066
ROW_ANIM_SET_FIELD = 10019
ROW_COMBAT_TREE_FIELD = 10020
ROW_MOVEMENT_TREE_FIELD = 10021
ROW_COMBAT_MOVEMENT_TREE_FIELD = 10022
ROW_OVERLAY_TREE_FIELD = 10023
ROW_OVERLAY_OVERRIDE_FIELD = 10024


class AppearanceError(ValueError):
    """Raised when the appearance table cannot be interpreted."""


@dataclass(frozen=True)
class Appearance:
    """One ``apr_base`` row."""

    type_id: int
    name: str
    model: str
    head: str = ""
    # Movement/animation speeds from the GDA columns of the same names
    # (``apr_base.gda`` columns 25..32). ``game_*`` is the character's movement
    # speed in m/s; ``anim_*`` is the speed the animation set was authored for.
    # Playback rate for a gait is ``game_speed / anim_speed``.
    anim_walk_speed: float = 0.0
    anim_run_speed: float = 0.0
    anim_combat_strafe_speed: float = 0.0
    anim_combat_speed: float = 0.0
    game_walk_speed: float = 0.0
    game_run_speed: float = 0.0
    game_combat_strafe_speed: float = 0.0
    game_combat_speed: float = 0.0
    height_male: float = 0.0
    height_female: float = 0.0
    # ``10066``: CAppearance radius / personal space (0.35 m for humans).
    radius: float = 0.0
    anim_set: str = ""
    combat_tree: str = ""
    movement_tree: str = ""
    combat_movement_tree: str = ""
    overlay_tree: str = ""
    overlay_override: str = ""

    def mesh_names(self) -> tuple[str, ...]:
        """Mesh resources for this appearance (``<model>_<n>.mmh``)."""
        return tuple(f"{self.model}_{index}.mmh" for index in range(4))


def _value(row: Struct, field_id: int) -> object:
    field = row.get(field_id)
    return getattr(field, "value", field)


def _clean(text: str) -> str:
    return text.rstrip("\x00").strip()


def _number(row: Struct, field_id: int) -> float:
    value = _value(row, field_id)
    return float(value) if isinstance(value, (int, float)) else 0.0


def read_appearance_bytes(data: bytes) -> dict[int, Appearance]:
    try:
        document = read_gff4_bytes(data)
    except GFF4Error as error:
        raise AppearanceError(str(error)) from error
    rows = document.top_level.get(ROW_LIST_FIELD)
    if rows is None or not isinstance(rows.value, list):
        raise AppearanceError("apr_base.gda has no row list")
    table: dict[int, Appearance] = {}
    for row in rows.value:
        type_id = _value(row, ROW_ID_FIELD)
        if not isinstance(type_id, int):
            continue
        table[type_id] = Appearance(
            type_id=type_id,
            name=_clean(str(_value(row, ROW_NAME_FIELD) or "")),
            model=_clean(str(_value(row, ROW_MODEL_FIELD) or "")),
            head=_clean(str(_value(row, ROW_HEAD_FIELD) or "")),
            anim_walk_speed=_number(row, ROW_ANIM_WALK_SPEED_FIELD),
            anim_run_speed=_number(row, ROW_ANIM_RUN_SPEED_FIELD),
            anim_combat_strafe_speed=_number(row, ROW_ANIM_COMBAT_STRAFE_SPEED_FIELD),
            anim_combat_speed=_number(row, ROW_ANIM_COMBAT_SPEED_FIELD),
            game_walk_speed=_number(row, ROW_GAME_WALK_SPEED_FIELD),
            game_run_speed=_number(row, ROW_GAME_RUN_SPEED_FIELD),
            game_combat_strafe_speed=_number(row, ROW_GAME_COMBAT_STRAFE_SPEED_FIELD),
            game_combat_speed=_number(row, ROW_GAME_COMBAT_SPEED_FIELD),
            height_male=_number(row, ROW_HEIGHT_MALE_FIELD),
            height_female=_number(row, ROW_HEIGHT_FEMALE_FIELD),
            radius=_number(row, ROW_RADIUS_FIELD),
            anim_set=_clean(str(_value(row, ROW_ANIM_SET_FIELD) or "")),
            combat_tree=_clean(str(_value(row, ROW_COMBAT_TREE_FIELD) or "")),
            movement_tree=_clean(str(_value(row, ROW_MOVEMENT_TREE_FIELD) or "")),
            combat_movement_tree=_clean(str(_value(row, ROW_COMBAT_MOVEMENT_TREE_FIELD) or "")),
            overlay_tree=_clean(str(_value(row, ROW_OVERLAY_TREE_FIELD) or "")),
            overlay_override=_clean(str(_value(row, ROW_OVERLAY_OVERRIDE_FIELD) or "")),
        )
    return table


class AppearanceTable:
    """Lazy view over ``apr_base.gda`` through the resource manager."""

    def __init__(self, manager: ResourceManager, table: str = APPEARANCE_TABLE) -> None:
        self.manager = manager
        self.table_name = table
        self._rows: dict[int, Appearance] | None = None

    @property
    def rows(self) -> dict[int, Appearance]:
        if self._rows is None:
            resolution = self.manager.resolve(self.table_name)
            if resolution.winner is None:
                raise AppearanceError(f"{self.table_name!r} was not found")
            self._rows = read_appearance_bytes(
                self.manager.read_resolution(resolution)
            )
            logger.debug("appearance table: %d rows", len(self._rows))
        return self._rows

    def lookup(self, type_id: int) -> Appearance | None:
        return self.rows.get(type_id)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="install root")
    parser.add_argument("--appearance", type=int, default=None)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()

    from .resource_manager import ResourceManager

    table = AppearanceTable(ResourceManager(args.root, use_cache=True))
    if args.appearance is not None:
        appearance = table.lookup(args.appearance)
        print(appearance)
        return 0
    payload = {
        str(entry.type_id): {"name": entry.name, "model": entry.model}
        for entry in table.rows.values()
    }
    print(json.dumps(payload, indent=2) if args.json else f"{len(payload)} rows")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
