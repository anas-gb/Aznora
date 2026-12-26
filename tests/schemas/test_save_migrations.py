"""Tests for versioned, declarative player-save migrations."""

from __future__ import annotations

import json
import os
from pathlib import Path
from typing import Any

import pytest
from jsonschema import ValidationError

from tools.saves.migrate import SaveMigrationError, migrate_save
from tools.saves.__main__ import _atomic_write
from tools.validator.registry import build_validator

REPO_ROOT = Path(__file__).resolve().parents[2]


def test_sample_expansion_migration_adds_default_without_mutating_input() -> None:
    save: dict[str, Any] = {"save_schema_version": 1, "player": {"name": "Kaito"}}
    manifest = json.loads(
        (REPO_ROOT / "samples/horizon_slice/config/expansion_pack.json").read_text(encoding="utf-8")
    )

    migrated = migrate_save(save, manifest)

    assert migrated["save_schema_version"] == 2
    assert migrated["player"]["garage"]["owned_vehicles"] == []
    assert save == {"save_schema_version": 1, "player": {"name": "Kaito"}}


def test_migrations_preserve_existing_defaults_and_chain_inventory_operations() -> None:
    save = {
        "save_schema_version": 1,
        "player": {
            "garage": {"owned_vehicles": ["veh_vortex_gt"]},
            "inventory": [{"item_id": "itm_old", "description": "itm_old", "quantity": 5}],
        },
    }
    manifest = {
        "save_schema_version": 4,
        "migrations": [
            {
                "from_version": 1,
                "to_version": 2,
                "operation": "add_field_default",
                "target_path": "player.garage.owned_vehicles",
                "default_value": [],
            },
            {
                "from_version": 2,
                "to_version": 3,
                "operation": "remap_id",
                "target_path": "player.inventory",
                "id_mapping": {"itm_old": "itm_new"},
            },
            {
                "from_version": 3,
                "to_version": 4,
                "operation": "split_inventory_stack",
                "target_path": "player.inventory",
                "max_stack": 2,
            },
        ],
    }

    migrated = migrate_save(save, manifest)

    assert migrated["player"]["garage"]["owned_vehicles"] == ["veh_vortex_gt"]
    assert migrated["player"]["inventory"] == [
        {"item_id": "itm_new", "description": "itm_old", "quantity": 2},
        {"item_id": "itm_new", "description": "itm_old", "quantity": 2},
        {"item_id": "itm_new", "description": "itm_old", "quantity": 1},
    ]
    assert migrated["save_schema_version"] == 4


def test_migration_fails_on_missing_version_step() -> None:
    with pytest.raises(SaveMigrationError, match="no migration"):
        migrate_save(
            {"save_schema_version": 1},
            {"save_schema_version": 3, "migrations": []},
        )


def test_expansion_schema_requires_operation_parameters() -> None:
    validator = build_validator("expansion_pack.schema.json")
    manifest = json.loads(
        (REPO_ROOT / "samples/horizon_slice/config/expansion_pack.json").read_text(encoding="utf-8")
    )
    assert validator.is_valid(manifest)

    manifest["migrations"][0].pop("default_value")
    with pytest.raises(ValidationError):
        validator.validate(manifest)


def test_atomic_write_syncs_file_and_parent_directory(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> None:
    if os.name != "posix" or not hasattr(os, "O_DIRECTORY"):
        pytest.skip("directory fsync is only used on POSIX platforms")
    fsynced_descriptors: list[int] = []
    real_fsync = os.fsync

    def record_fsync(descriptor: int) -> None:
        fsynced_descriptors.append(descriptor)
        real_fsync(descriptor)

    monkeypatch.setattr(os, "fsync", record_fsync)
    output = tmp_path / "nested" / "save.json"

    _atomic_write(output, b'{"ok": true}\n')

    assert output.read_bytes() == b'{"ok": true}\n'
    assert len(fsynced_descriptors) == 2
