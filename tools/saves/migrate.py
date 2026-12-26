"""Apply declarative expansion-pack save migrations without mutating input data."""

from __future__ import annotations

from copy import deepcopy
from typing import Any


class SaveMigrationError(ValueError):
    """Raised when a save cannot be migrated safely to the requested version."""


def _path_parent(document: dict[str, Any], dotted_path: str, *, create: bool) -> tuple[dict[str, Any], str]:
    parts = dotted_path.split(".")
    if not parts or any(not part for part in parts):
        raise SaveMigrationError(f"invalid migration path: {dotted_path!r}")
    current = document
    for part in parts[:-1]:
        child = current.get(part)
        if child is None and create:
            child = {}
            current[part] = child
        if not isinstance(child, dict):
            raise SaveMigrationError(f"migration path parent is not an object: {dotted_path!r}")
        current = child
    return current, parts[-1]


def _apply_operation(save: dict[str, Any], migration: dict[str, Any]) -> None:
    operation = migration.get("operation")
    path = migration.get("target_path")
    if not isinstance(path, str) or not path:
        raise SaveMigrationError("migration target_path must be a non-empty string")

    if operation == "add_field_default":
        if "default_value" not in migration:
            raise SaveMigrationError("add_field_default migration requires default_value")
        parent, key = _path_parent(save, path, create=True)
        parent.setdefault(key, deepcopy(migration["default_value"]))
        return

    if operation == "deprecate_field":
        parent, key = _path_parent(save, path, create=False)
        parent.pop(key, None)
        return

    if operation == "rename_field":
        new_path = migration.get("new_path")
        if not isinstance(new_path, str) or not new_path:
            raise SaveMigrationError("rename_field migration requires new_path")
        source_parent, source_key = _path_parent(save, path, create=False)
        if source_key not in source_parent:
            return
        destination_parent, destination_key = _path_parent(save, new_path, create=True)
        if destination_key in destination_parent:
            raise SaveMigrationError(f"rename destination already exists: {new_path!r}")
        destination_parent[destination_key] = source_parent.pop(source_key)
        return

    if operation == "remap_id":
        mapping = migration.get("id_mapping")
        if not isinstance(mapping, dict) or not all(
            isinstance(key, str) and isinstance(value, str) for key, value in mapping.items()
        ):
            raise SaveMigrationError("remap_id migration requires a string-to-string id_mapping")
        parent, key = _path_parent(save, path, create=False)
        if key not in parent:
            return

        def remap(value: Any) -> Any:
            if isinstance(value, str):
                return mapping.get(value, value)
            if isinstance(value, list):
                return [
                    remap(item) if isinstance(item, (str, list, dict)) else item
                    for item in value
                ]
            if isinstance(value, dict):
                result: dict[str, Any] = {}
                for field, item in value.items():
                    is_id_field = field == "id" or field.endswith("_id") or field.endswith("_ids")
                    result[field] = (
                        remap(item)
                        if is_id_field or isinstance(item, (dict, list))
                        else item
                    )
                return result
            return value

        parent[key] = remap(parent[key])
        return

    if operation == "split_inventory_stack":
        max_stack = migration.get("max_stack")
        if not isinstance(max_stack, int) or isinstance(max_stack, bool) or max_stack < 1:
            raise SaveMigrationError("split_inventory_stack migration requires positive max_stack")
        parent, key = _path_parent(save, path, create=False)
        if key not in parent:
            return
        inventory = parent[key]
        if not isinstance(inventory, list):
            raise SaveMigrationError(f"split_inventory_stack target must be an array: {path!r}")
        split: list[Any] = []
        for stack in inventory:
            if (
                not isinstance(stack, dict)
                or not isinstance(stack.get("quantity"), int)
                or isinstance(stack.get("quantity"), bool)
            ):
                raise SaveMigrationError("inventory stacks must be objects with integer quantity values")
            quantity = stack["quantity"]
            if quantity < 0:
                raise SaveMigrationError("inventory stack quantity cannot be negative")
            if quantity > 0 and (quantity + max_stack - 1) // max_stack > 1_000_000 - len(split):
                raise SaveMigrationError("inventory migration exceeds the one-million-stack limit")
            if quantity == 0:
                continue
            remaining = quantity
            while remaining:
                amount = min(remaining, max_stack)
                split.append({**stack, "quantity": amount})
                remaining -= amount
        parent[key] = split
        return

    raise SaveMigrationError(f"unsupported save migration operation: {operation!r}")


def migrate_save(
    save_data: dict[str, Any],
    manifest: dict[str, Any],
    target_version: int | None = None,
) -> dict[str, Any]:
    """Return a migrated save, applying every consecutive manifest migration exactly once."""
    if not isinstance(save_data, dict) or not isinstance(manifest, dict):
        raise SaveMigrationError("save and migration manifest must be JSON objects")
    current_version = save_data.get("save_schema_version")
    if not isinstance(current_version, int) or isinstance(current_version, bool) or current_version < 1:
        raise SaveMigrationError("save must contain a positive integer save_schema_version")
    manifest_version = manifest.get("save_schema_version")
    if not isinstance(manifest_version, int) or isinstance(manifest_version, bool) or manifest_version < 1:
        raise SaveMigrationError("manifest must contain a positive integer save_schema_version")
    target = manifest_version if target_version is None else target_version
    if not isinstance(target, int) or isinstance(target, bool) or target < current_version:
        raise SaveMigrationError("target version must be an integer no lower than the save version")
    if target > manifest_version:
        raise SaveMigrationError("target version exceeds the manifest save_schema_version")

    migrations = manifest.get("migrations")
    if not isinstance(migrations, list):
        raise SaveMigrationError("manifest migrations must be an array")
    by_source: dict[int, dict[str, Any]] = {}
    for migration in migrations:
        if not isinstance(migration, dict):
            raise SaveMigrationError("each migration must be an object")
        source = migration.get("from_version")
        destination = migration.get("to_version")
        if (
            not isinstance(source, int)
            or isinstance(source, bool)
            or source < 1
            or not isinstance(destination, int)
            or isinstance(destination, bool)
        ):
            raise SaveMigrationError("migration versions must be integers")
        if destination != source + 1:
            raise SaveMigrationError("save migrations must advance exactly one version")
        if destination > manifest_version:
            raise SaveMigrationError("migration destination exceeds manifest save_schema_version")
        if source in by_source:
            raise SaveMigrationError(f"ambiguous migrations from save version {source}")
        by_source[source] = migration

    migrated = deepcopy(save_data)
    while current_version < target:
        migration = by_source.get(current_version)
        if migration is None:
            raise SaveMigrationError(f"no migration is defined from save version {current_version}")
        _apply_operation(migrated, migration)
        current_version = migration["to_version"]
        migrated["save_schema_version"] = current_version
    return migrated
