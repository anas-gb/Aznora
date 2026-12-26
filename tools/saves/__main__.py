"""CLI for migrating JSON save files with an expansion-pack migration manifest."""

from __future__ import annotations

import argparse
import json
from pathlib import Path

from .migrate import migrate_save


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
    migrated = migrate_save(save, manifest, args.target_version)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(migrated, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
