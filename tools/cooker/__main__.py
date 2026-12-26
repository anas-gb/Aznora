"""Command line interface for the deterministic .aznpak cooker."""

from __future__ import annotations

import argparse
from pathlib import Path

from .pak import cook_project, verify_pack


def main() -> int:
    parser = argparse.ArgumentParser(prog="aznora-cook")
    subparsers = parser.add_subparsers(dest="command", required=True)
    cook_parser = subparsers.add_parser("cook", help="Compile a project directory into .aznpak")
    cook_parser.add_argument("project_dir", type=Path)
    cook_parser.add_argument("output", type=Path)
    verify_parser = subparsers.add_parser("verify", help="Verify a .aznpak and its entry checksums")
    verify_parser.add_argument("pack", type=Path)
    args = parser.parse_args()

    if args.command == "cook":
        manifest = cook_project(args.project_dir, args.output)
        print(f"Cooked {len(manifest['entries'])} files into {args.output}")
    else:
        manifest = verify_pack(args.pack)
        print(f"Verified {len(manifest['entries'])} files in {args.pack}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
