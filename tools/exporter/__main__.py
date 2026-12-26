"""Build a local Steam export draft from a validated Aznora project and .aznpak."""

from __future__ import annotations

import argparse
from pathlib import Path

from .steam_export import export_project


def main() -> int:
    parser = argparse.ArgumentParser(prog="aznora-export")
    parser.add_argument("project_dir", type=Path)
    parser.add_argument("package", type=Path)
    parser.add_argument("output_dir", type=Path)
    args = parser.parse_args()

    manifest = export_project(args.project_dir, args.package, args.output_dir)
    print(f"Generated Steam export draft (publish_ready={manifest['publish_ready']}) in {args.output_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
