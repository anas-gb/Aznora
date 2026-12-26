"""Schema-gated, atomic JSON authoring operations."""

from __future__ import annotations

import json
import os
from pathlib import Path, PurePosixPath
import re
import tempfile
from typing import Any

from jsonschema import ValidationError

from tools.validator.registry import build_validator

SINGLETON_SCHEMAS = {
    "world_partition": "world_partition.schema.json",
    "city_biome": "city_biome.schema.json",
    "canon_bible": "canon_bible.schema.json",
    "quality_tiers": "quality_tiers.schema.json",
    "quest_graph": "quest_graph.schema.json",
    "progression": "progression.schema.json",
    "economy": "economy.schema.json",
    "faction_law": "faction_law.schema.json",
    "traffic_crowd": "traffic_crowd.schema.json",
    "squad_combat": "squad_combat.schema.json",
    "audio_loc": "audio_loc.schema.json",
    "expansion_pack": "expansion_pack.schema.json",
    "steam_export": "steam_export.schema.json",
}
DIRECTORY_SCHEMAS = {
    "characters_dir": "character.schema.json",
    "weapons_dir": "weapon.schema.json",
    "vehicles_dir": "vehicle.schema.json",
    "banners_dir": "banner.schema.json",
}


class AuthoringError(ValueError):
    """Raised when an edit cannot be safely applied to a known project document."""


class ProjectAuthoring:
    def __init__(self, project_dir: Path):
        self.project_dir = project_dir.resolve(strict=True)
        if not self.project_dir.is_dir():
            raise AuthoringError("project path must be a directory")
        self.project = json.loads((self.project_dir / "project.json").read_text(encoding="utf-8"))
        try:
            build_validator("project.schema.json").validate(self.project)
        except ValidationError as exc:
            raise AuthoringError(f"project manifest is invalid: {exc.message}") from exc

    def list_documents(self) -> list[str]:
        known = {"project.json"}
        entries = self.project.get("entry_paths", {})
        for key in SINGLETON_SCHEMAS:
            relative = entries.get(key)
            if isinstance(relative, str):
                known.add(relative)
        for key in DIRECTORY_SCHEMAS:
            relative = entries.get(key)
            if not isinstance(relative, str):
                continue
            directory = self._safe_path(relative)
            if directory.is_dir():
                known.update(
                    path.relative_to(self.project_dir).as_posix()
                    for path in directory.glob("*.json")
                    if path.is_file() and not path.is_symlink()
                )
        return sorted(name for name in known if self._safe_path(name).is_file())

    def set_value(self, relative_file: str, pointer: str, value: Any) -> None:
        path = self._safe_path(relative_file)
        if path.is_symlink() or not path.is_file():
            raise AuthoringError("editable documents must be existing regular files")
        schema_name = self._schema_for(relative_file)
        try:
            document = json.loads(path.read_text(encoding="utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            raise AuthoringError(f"cannot edit invalid JSON: {relative_file}") from exc
        updated = _set_json_pointer(document, pointer, value)
        try:
            build_validator(schema_name).validate(updated)
        except ValidationError as exc:
            raise AuthoringError(
                f"edit violates {schema_name} at {list(exc.absolute_path)!r}: {exc.message}"
            ) from exc

        encoded = (json.dumps(updated, ensure_ascii=False, indent=2, allow_nan=False) + "\n").encode("utf-8")
        temporary_name: str | None = None
        try:
            with tempfile.NamedTemporaryFile(
                mode="wb", dir=path.parent, prefix=f".{path.name}.", suffix=".tmp", delete=False
            ) as temporary:
                temporary_name = temporary.name
                temporary.write(encoded)
                temporary.flush()
                os.fsync(temporary.fileno())
            os.replace(temporary_name, path)
        finally:
            if temporary_name and os.path.exists(temporary_name):
                os.unlink(temporary_name)

    def _safe_path(self, relative_file: str) -> Path:
        relative = PurePosixPath(relative_file)
        if relative.is_absolute() or not relative.parts or any(part in ("", ".", "..") for part in relative.parts):
            raise AuthoringError("project file path must be a normalized relative path")
        path = self.project_dir.joinpath(*relative.parts)
        try:
            path.resolve(strict=False).relative_to(self.project_dir)
        except ValueError as exc:
            raise AuthoringError("project file path escapes the project root") from exc
        return path

    def _schema_for(self, relative_file: str) -> str:
        if relative_file == "project.json":
            return "project.schema.json"
        entries = self.project.get("entry_paths", {})
        for key, schema_name in SINGLETON_SCHEMAS.items():
            if entries.get(key) == relative_file:
                return schema_name
        for key, schema_name in DIRECTORY_SCHEMAS.items():
            directory = entries.get(key)
            if isinstance(directory, str):
                parent = PurePosixPath(relative_file).parent.as_posix()
                if parent == directory and relative_file.lower().endswith(".json"):
                    return schema_name
        raise AuthoringError(f"no project schema is registered for {relative_file!r}")


def _set_json_pointer(document: Any, pointer: str, value: Any) -> Any:
    if not pointer:
        if not isinstance(value, dict):
            raise AuthoringError("project documents must keep an object root")
        return value
    if not pointer.startswith("/"):
        raise AuthoringError("JSON Pointer must be empty or start with '/'")

    if re.search(r"~(?![01])", pointer):
        raise AuthoringError(f"invalid JSON Pointer escape: {pointer}")
    tokens = [token.replace("~1", "/").replace("~0", "~") for token in pointer[1:].split("/")]
    current = document
    for token in tokens[:-1]:
        if isinstance(current, dict):
            if token not in current:
                raise AuthoringError(f"JSON Pointer parent does not exist: {pointer}")
            current = current[token]
        elif isinstance(current, list):
            index = _array_index(token, len(current), pointer)
            current = current[index]
        else:
            raise AuthoringError(f"JSON Pointer parent is not a container: {pointer}")

    final = tokens[-1]
    if isinstance(current, dict):
        current[final] = value
    elif isinstance(current, list):
        if final == "-":
            current.append(value)
        else:
            current[_array_index(final, len(current), pointer)] = value
    else:
        raise AuthoringError(f"JSON Pointer target parent is not a container: {pointer}")
    return document


def _array_index(token: str, length: int, pointer: str) -> int:
    if not token.isdecimal() or (len(token) > 1 and token.startswith("0")):
        raise AuthoringError(f"invalid JSON Pointer array index: {pointer}")
    index = int(token)
    if index >= length:
        raise AuthoringError(f"JSON Pointer array index is out of range: {pointer}")
    return index
