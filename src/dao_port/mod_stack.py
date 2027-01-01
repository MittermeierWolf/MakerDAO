"""Mod Organizer 2-style mod profiles.

The parser mirrors the observable parts of MO2's profile format:

* ``profiles/<name>/modlist.txt`` (UTF-8, one line per mod, first regular
  entry has the highest priority, ``+`` enabled, ``-`` disabled, ``*`` foreign,
  ``_separator`` entries ignored, duplicates keep the first line);
* ``ModOrganizer.ini`` path settings (``[Settings]`` ``base_directory``,
  ``mod_directory``, ``profiles_directory``, ``overwrite_directory`` and
  ``[General]`` ``selected_profile``), with ``%BASE_DIR%`` expansion.

The profile is only the parsed state; ``dao_port.content_overlay`` turns it
into an ordered virtual file system over the read-only installation.
"""

from __future__ import annotations

import re
from dataclasses import dataclass
from pathlib import Path

_WHITESPACE = " \t\r\n\f\v"
_DRIVE_PREFIX = re.compile(r"^[A-Za-z]:[\\/]")
_BASE_DIR_TOKEN = re.compile(r"%BASE_DIR%", re.IGNORECASE)


def lower_ascii(text: str) -> str:
    """Lowercase ASCII letters only, matching the C++/DAO key rules."""

    return "".join(chr(ord(char) + 32) if "A" <= char <= "Z" else char for char in text)


def _trim(text: str) -> str:
    return text.strip(_WHITESPACE)


@dataclass(frozen=True)
class ModEntry:
    name: str
    enabled: bool
    foreign: bool
    priority: int


@dataclass(frozen=True)
class ModProfile:
    mods_directory: Path
    entries: tuple[ModEntry, ...]
    overwrite_directory: Path | None = None
    instance_directory: Path | None = None
    profiles_directory: Path | None = None
    profile_directory: Path | None = None
    profile_name: str | None = None
    warnings: tuple[str, ...] = ()

    def enabled_entries(self) -> tuple[ModEntry, ...]:
        """Enabled mods from lowest to highest priority (overlay order)."""

        enabled = [entry for entry in self.entries if entry.enabled]
        return tuple(sorted(enabled, key=lambda entry: entry.priority))


def parse_modlist(text: str) -> tuple[ModEntry, ...]:
    """Parse ``modlist.txt`` text into regular mod entries.

    Returned entries stay in file order (highest priority first) with the
    priority inverted to MO2's 0-based scale where a larger number wins.
    Separators, comment lines and a legacy ``overwrite`` row are ignored.
    """

    seen: set[str] = set()
    collected: list[tuple[str, bool, bool]] = []
    for raw_line in text.split("\n"):
        line = _trim(raw_line)
        if not line or line[0] == "#":
            continue
        prefix = line[0]
        if prefix == "-":
            enabled = False
            foreign = False
            name = _trim(line[1:])
        elif prefix == "+":
            enabled = True
            foreign = False
            name = _trim(line[1:])
        elif prefix == "*":
            enabled = True
            foreign = True
            name = _trim(line[1:])
        else:
            enabled = True
            foreign = False
            name = line
        if not name:
            continue
        lowered = lower_ascii(name)
        if lowered.endswith("_separator") or lowered == "overwrite":
            continue
        if name in seen:
            continue
        seen.add(name)
        collected.append((name, enabled, foreign))

    count = len(collected)
    return tuple(
        ModEntry(name=name, enabled=enabled, foreign=foreign, priority=count - 1 - index)
        for index, (name, enabled, foreign) in enumerate(collected)
    )


def _parse_ini(text: str) -> dict[tuple[str, str], str]:
    settings: dict[tuple[str, str], str] = {}
    section = ""
    for raw_line in text.split("\n"):
        line = _trim(raw_line)
        if not line or line[0] in ";#":
            continue
        if line.startswith("[") and line.endswith("]"):
            section = lower_ascii(_trim(line[1:-1]))
            continue
        if "=" not in line:
            continue
        key, _, value = line.partition("=")
        settings[(section, lower_ascii(_trim(key)))] = _trim(value)
    return settings


def _read_text(path: Path) -> str:
    return path.read_bytes().decode("utf-8", errors="surrogateescape")


def _resolve_path_value(
    value: str,
    *,
    base_directory: Path,
    default: Path,
    key: str,
    warnings: list[str],
) -> Path:
    text = _trim(value)
    if not text:
        return default
    text = _BASE_DIR_TOKEN.sub(str(base_directory), text)
    text = text.replace("\\", "/")
    candidate = Path(text)
    if _DRIVE_PREFIX.match(text) and not candidate.is_absolute():
        warnings.append(f"ignoring foreign path setting {key}: {value}")
        return default
    if not candidate.is_absolute():
        candidate = base_directory / candidate
    return candidate


def resolve_mod_directory(mods_directory: Path, name: str) -> Path | None:
    """Locate a mod folder by MO2 name (exact, else unique case-insensitive)."""

    if not name or "/" in name or "\\" in name or name in {".", ".."}:
        return None
    exact = mods_directory / name
    if exact.is_dir():
        return exact
    if not mods_directory.is_dir():
        return None
    wanted = lower_ascii(name)
    matches: list[Path] = []
    try:
        for child in mods_directory.iterdir():
            if child.is_dir() and lower_ascii(child.name) == wanted:
                matches.append(child)
    except OSError:
        return None
    matches.sort(key=lambda path: path.name)
    return matches[0] if len(matches) == 1 else None


def load_modlist_profile(
    mods_directory: str | Path,
    modlist_path: str | Path,
    overwrite_directory: str | Path | None = None,
) -> ModProfile:
    """Build a profile from an explicit mods folder, modlist and overwrite."""

    modlist = Path(modlist_path).expanduser().resolve()
    if not modlist.is_file():
        raise FileNotFoundError(f"modlist not found: {modlist}")
    mods = Path(mods_directory).expanduser().resolve()
    overwrite = (
        Path(overwrite_directory).expanduser().resolve()
        if overwrite_directory is not None
        else None
    )
    return ModProfile(
        mods_directory=mods,
        entries=parse_modlist(_read_text(modlist)),
        overwrite_directory=overwrite,
        profile_directory=modlist.parent,
        profiles_directory=modlist.parent.parent,
        profile_name=modlist.parent.name,
    )


def load_mo2_instance(
    instance_directory: str | Path,
    profile: str | None = None,
) -> ModProfile:
    """Load a portable MO2 instance directory and one of its profiles."""

    instance = Path(instance_directory).expanduser().resolve()
    if not instance.is_dir():
        raise NotADirectoryError(f"MO2 instance directory not found: {instance}")
    warnings: list[str] = []
    ini_path = instance / "ModOrganizer.ini"
    settings = _parse_ini(_read_text(ini_path)) if ini_path.is_file() else {}

    base_text = settings.get(("settings", "base_directory"), "")
    base_directory = _resolve_path_value(
        base_text,
        base_directory=instance,
        default=instance,
        key="base_directory",
        warnings=warnings,
    )
    mods_directory = _resolve_path_value(
        settings.get(("settings", "mod_directory"), ""),
        base_directory=base_directory,
        default=base_directory / "mods",
        key="mod_directory",
        warnings=warnings,
    )
    profiles_directory = _resolve_path_value(
        settings.get(("settings", "profiles_directory"), ""),
        base_directory=base_directory,
        default=base_directory / "profiles",
        key="profiles_directory",
        warnings=warnings,
    )
    overwrite_directory = _resolve_path_value(
        settings.get(("settings", "overwrite_directory"), ""),
        base_directory=base_directory,
        default=base_directory / "overwrite",
        key="overwrite_directory",
        warnings=warnings,
    )

    profile_name = profile or settings.get(("general", "selected_profile"), "")
    if not profile_name:
        candidates: list[Path] = []
        if profiles_directory.is_dir():
            candidates = sorted(
                (
                    child
                    for child in profiles_directory.iterdir()
                    if child.is_dir() and (child / "modlist.txt").is_file()
                ),
                key=lambda path: path.name,
            )
        if len(candidates) == 1:
            profile_name = candidates[0].name
        else:
            raise ValueError(
                "no MO2 profile selected; pass --profile or set selected_profile in "
                "ModOrganizer.ini"
            )

    profile_directory = profiles_directory / profile_name
    modlist_path = profile_directory / "modlist.txt"
    if not modlist_path.is_file():
        raise FileNotFoundError(f"MO2 modlist not found: {modlist_path}")

    profile_result = ModProfile(
        mods_directory=mods_directory,
        entries=parse_modlist(_read_text(modlist_path)),
        overwrite_directory=overwrite_directory,
        instance_directory=instance,
        profiles_directory=profiles_directory,
        profile_directory=profile_directory,
        profile_name=profile_name,
        warnings=tuple(warnings),
    )
    return profile_result
