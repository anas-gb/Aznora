"""Local Draft 2020-12 schema registry loader and meta-schema checker."""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any

from jsonschema import Draft202012Validator
from referencing import Registry, Resource

DEFAULT_SCHEMAS_DIR = Path(__file__).resolve().parents[2] / "schemas"


def load_schema_registry(schemas_dir: Path = DEFAULT_SCHEMAS_DIR) -> tuple[Registry, dict[str, dict[str, Any]]]:
    """Load all *.schema.json files into an offline referencing.Registry."""
    schemas: dict[str, dict[str, Any]] = {}
    registry = Registry()

    for path in sorted(schemas_dir.glob("*.schema.json")):
        raw = json.loads(path.read_text(encoding="utf-8"))
        schema_id = raw.get("$id")
        if not schema_id:
            raise ValueError(f"Schema missing $id: {path}")
        schemas[path.name] = raw
        registry = registry.with_resource(uri=schema_id, resource=Resource.from_contents(raw))

    return registry, schemas


def check_all_schemas(schemas_dir: Path = DEFAULT_SCHEMAS_DIR) -> list[str]:
    """Validate every schema document against JSON Schema Draft 2020-12 meta-schema."""
    errors: list[str] = []
    registry, schemas = load_schema_registry(schemas_dir)

    for filename, schema in schemas.items():
        try:
            Draft202012Validator.check_schema(schema)
            # Also instantiate validator bound to registry to ensure valid construction.
            Draft202012Validator(schema, registry=registry)
        except Exception as exc:  # noqa: BLE001
            errors.append(f"{filename}: {exc}")

    return errors


def build_validator(schema_name: str, schemas_dir: Path = DEFAULT_SCHEMAS_DIR) -> Draft202012Validator:
    registry, schemas = load_schema_registry(schemas_dir)
    if schema_name not in schemas:
        raise KeyError(f"Unknown schema: {schema_name}")
    return Draft202012Validator(schemas[schema_name], registry=registry)
