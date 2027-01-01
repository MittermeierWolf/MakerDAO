"""MO2-style virtual file system over a read-only installation.

Layers are merged in ascending priority: the base installation first, then
enabled mod folders from the lowest to the highest MO2 priority, and finally the
profile's ``overwrite`` folder. A higher layer replaces any file from a lower
layer at the same case-insensitive relative path, which is MO2's loose-file
shadowing rule. Paths are relative to the virtual game root and use forward
slashes.

The overlay only lists files; it never writes to a layer.
"""

from __future__ import annotations

import os
from dataclasses import dataclass, field
from pathlib import Path

from .mod_stack import ModProfile, lower_ascii, resolve_mod_directory


@dataclass(frozen=True)
class OverlayLayer:
    kind: str
    name: str
    root: Path
    priority: int


@dataclass(frozen=True)
class OverlayFile:
    relative: str
    physical: Path
    layer_kind: str
    layer_name: str
    priority: int


def has_container_suffix(relative: str) -> bool:
    """True when the path names an ERF/RIM container (also ``*.gpu.rim``)."""

    lowered = lower_ascii(relative)
    return lowered.endswith(".erf") or lowered.endswith(".rim")


def is_loose_override_path(relative: str) -> bool:
    """True when a directory component of the path is ``override``."""

    parts = relative.replace("\\", "/").split("/")
    return any(lower_ascii(part) == "override" for part in parts[:-1])


@dataclass
class ContentOverlay:
    layers: tuple[OverlayLayer, ...]
    files: dict[str, OverlayFile] = field(default_factory=dict)
    warnings: list[str] = field(default_factory=list)

    def __init__(self, layers: list[OverlayLayer] | tuple[OverlayLayer, ...]) -> None:
        ordered = tuple(sorted(layers, key=lambda layer: layer.priority))
        self.layers = ordered
        self.files = {}
        self.warnings = []
        for layer in ordered:
            self._scan_layer(layer)

    @classmethod
    def base(cls, root: str | os.PathLike[str]) -> ContentOverlay:
        root_path = Path(root).expanduser().resolve()
        if not root_path.is_dir():
            raise NotADirectoryError(f"installation root not found: {root_path}")
        return cls([OverlayLayer("base", "base", root_path, 0)])

    @classmethod
    def from_profile(
        cls,
        base_root: str | os.PathLike[str],
        profile: ModProfile,
    ) -> ContentOverlay:
        base_path = Path(base_root).expanduser().resolve()
        layers: list[OverlayLayer] = [OverlayLayer("base", "base", base_path, 0)]
        warnings: list[str] = []
        for entry in profile.enabled_entries():
            directory = resolve_mod_directory(profile.mods_directory, entry.name)
            if directory is None:
                warnings.append(f"mod directory missing: {entry.name}")
                continue
            layers.append(OverlayLayer("mod", entry.name, directory, len(layers)))
        overwrite = profile.overwrite_directory
        if overwrite is not None and overwrite.is_dir():
            layers.append(OverlayLayer("overwrite", "overwrite", overwrite, len(layers)))
        overlay = cls(layers)
        overlay.warnings = warnings
        return overlay

    def _scan_layer(self, layer: OverlayLayer) -> None:
        if not layer.root.is_dir():
            if layer.kind == "base":
                raise NotADirectoryError(f"installation root not found: {layer.root}")
            return
        discovered: list[tuple[str, Path]] = []
        for directory, dirnames, filenames in os.walk(layer.root):
            dirnames.sort()
            filenames.sort()
            for filename in filenames:
                physical = Path(directory) / filename
                try:
                    if not physical.is_file():
                        continue
                except OSError:
                    continue
                relative = physical.relative_to(layer.root).as_posix()
                discovered.append((relative, physical))
        discovered.sort(key=lambda item: item[0])
        for relative, physical in discovered:
            key = lower_ascii(relative)
            existing = self.files.get(key)
            if existing is not None:
                if existing.priority == layer.priority:
                    continue
                if existing.priority > layer.priority:
                    continue
            self.files[key] = OverlayFile(
                relative=relative,
                physical=physical,
                layer_kind=layer.kind,
                layer_name=layer.name,
                priority=layer.priority,
            )

    def find(self, relative: str) -> OverlayFile | None:
        key = lower_ascii(relative.replace("\\", "/"))
        return self.files.get(key)
