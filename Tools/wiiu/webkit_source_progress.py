#!/usr/bin/env python3
"""Show WebKit source-object progress without exposing Ninja's task counter."""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
from pathlib import Path
from typing import Iterable, Iterator

_PROGRESS = re.compile(r"^\s*\[\d+/\d+\]\s*(.*)$")
_BUILD_OBJECT = re.compile(r"^Building (?:C|CXX) object\s+(.+?\.(?:obj|o))(?:\s|$)")


def normalize_output(value: str, build_dir: Path) -> str:
    path = Path(value)
    if not path.is_absolute():
        path = build_dir / path
    return os.path.abspath(str(path))


def source_name(object_output: str) -> str:
    source = object_output
    if source.endswith(".obj"):
        source = source[:-4]
    elif source.endswith(".o"):
        source = source[:-2]
    marker = "/Source/"
    if marker in source:
        return "Source/" + source.split(marker, 1)[1]
    return Path(source).name


def rewrite_ninja_lines(
    lines: Iterable[str],
    *,
    build_dir: Path,
    inventory: set[str],
    total_count: int,
    initial_count: int,
) -> Iterator[str]:
    """Strip Ninja counters and count unique WebKit object outputs only."""
    processed = initial_count
    seen: set[str] = set()

    for raw_line in lines:
        for line in re.split(r"[\r\n]+", raw_line):
            if not line:
                continue

            match = _PROGRESS.match(line)
            if not match:
                yield line
                continue

            description = match.group(1)
            if "Re-checking globbed directories" in description:
                continue

            object_match = _BUILD_OBJECT.match(description)
            if object_match:
                output = normalize_output(object_match.group(1), build_dir)
                if output in inventory:
                    if output not in seen:
                        seen.add(output)
                        processed += 1
                    yield (
                        f"WebKit source files processed: {processed}/{total_count} "
                        f"— Building {source_name(output)}"
                    )
                    continue

            # Keep useful Ninja status text, but never its unrelated [current/total].
            yield description


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", required=True, help="CMake/Ninja build directory")
    parser.add_argument("--inventory", required=True, help="JSON array of absolute object-output paths")
    parser.add_argument("--initial-count", type=int, required=True, help="Verified cached object outputs")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    build_dir = Path(args.build_dir).resolve()
    inventory_path = Path(args.inventory)
    try:
        values = json.loads(inventory_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        print(f"Could not read WebKit source-object inventory: {error}", file=sys.stderr)
        return 2
    if not isinstance(values, list) or not values or not all(isinstance(item, str) for item in values):
        print("WebKit source-object inventory must be a non-empty JSON array of paths.", file=sys.stderr)
        return 2

    inventory = {normalize_output(value, build_dir) for value in values}
    total_count = len(inventory)
    if args.initial_count < 0 or args.initial_count > total_count:
        print(
            f"Cached WebKit source-file count {args.initial_count} is outside the inventory "
            f"of {total_count} files.",
            file=sys.stderr,
        )
        return 2

    for line in rewrite_ninja_lines(
        sys.stdin,
        build_dir=build_dir,
        inventory=inventory,
        total_count=total_count,
        initial_count=args.initial_count,
    ):
        print(line, flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
