"""CLI for migrating JSON save files with an expansion-pack migration manifest."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import tempfile

from .migrate import migrate_save
from tools.validator.registry import build_validator


def _atomic_write(path: Path, content: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary_name: str | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="wb", dir=path.parent, prefix=f".{path.name}.", suffix=".tmp", delete=False
        ) as temporary:
            temporary_name = temporary.name
            temporary.write(content)
            temporary.flush()
            os.fsync(temporary.fileno())
        os.replace(temporary_name, path)
        if os.name == "posix" and hasattr(os, "O_DIRECTORY"):
            directory_fd = os.open(path.parent, os.O_RDONLY | os.O_DIRECTORY)
            try:
                os.fsync(directory_fd)
            finally:
                os.close(directory_fd)
    finally:
        if temporary_name and os.path.exists(temporary_name):
            os.unlink(temporary_name)


def main() -> int:
    parser = argparse.ArgumentParser(prog="aznora-save")
    subparsers = parser.add_subparsers(dest="command", required=True)
    migrate_parser = subparsers.add_parser("migrate", help="Migrate a save to a target schema version")
    migrate_parser.add_argument("save", type=Path)
    migrate_parser.add_argument("manifest", type=Path)
    migrate_parser.add_argument("output", type=Path)
    migrate_parser.add_argument("--target-version", type=int)
    args = parser.parse_args()

    save = json.loads(args.save.read_text(encoding="utf-8"))
    manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
    build_validator("expansion_pack.schema.json").validate(manifest)
    migrated = migrate_save(save, manifest, args.target_version)
    encoded = (json.dumps(migrated, indent=2, sort_keys=True, allow_nan=False) + "\n").encode("utf-8")
    _atomic_write(args.output, encoded)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
