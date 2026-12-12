#!/usr/bin/env python3
"""Preserve the bootstrap-only WebKitWKC object inventory across full-profile configuration."""

from __future__ import annotations

import argparse
import json
import os
import re
import shlex
import subprocess
import sys
from pathlib import Path, PurePosixPath

FORMAT_VERSION = 1
TARGET = "WebKitWKC"
_TARGET_MARKER = f"CMakeFiles/{TARGET}.dir/"
_BUILD_OBJECT = re.compile(r"Building (?:C|CXX) object\\s+(.+?\\.(?:obj|o))(?:\\s|$)")


def _arguments(entry: dict) -> list[str]:
    raw = entry.get("arguments")
    if isinstance(raw, list):
        return [str(value) for value in raw]
    command = entry.get("command")
    if not isinstance(command, str):
        return []
    return shlex.split(command)


def read_target_object_inventory(build_dir: Path) -> list[str]:
    """Return relative WebKitWKC object paths from this build directory's compile DB."""
    build_dir = build_dir.resolve()
    compile_commands = build_dir / "compile_commands.json"
    if not compile_commands.is_file():
        raise ValueError(f"Compile commands database is missing: {compile_commands}")
    try:
        entries = json.loads(compile_commands.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise ValueError(f"Could not read compile commands database: {error}") from error
    if not isinstance(entries, list):
        raise ValueError("Compile commands database must contain a JSON array.")

    objects: set[str] = set()
    for entry in entries:
        if not isinstance(entry, dict):
            continue
        arguments = _arguments(entry)
        if not arguments:
            continue

        output_value = None
        for index, argument in enumerate(arguments):
            if argument == "-o" and index + 1 < len(arguments):
                output_value = arguments[index + 1]
                break
            if argument.startswith("-o") and argument != "-o":
                output_value = argument[2:]
                break
        if not output_value:
            continue

        directory_value = entry.get("directory") or str(build_dir)
        directory = Path(directory_value)
        if not directory.is_absolute():
            directory = build_dir / directory
        output = Path(output_value)
        if not output.is_absolute():
            output = directory / output
        output = Path(os.path.abspath(str(output)))

        try:
            relative = output.relative_to(build_dir).as_posix()
        except ValueError:
            continue
        if output.suffix not in (".obj", ".o") or _TARGET_MARKER not in relative:
            continue
        objects.add(relative)

    if not objects:
        raise ValueError(
            f"No {TARGET} compiler object outputs were found in {compile_commands}."
        )
    return sorted(objects)


def _validate_object_paths(values: object) -> list[str]:
    if not isinstance(values, list) or not values:
        raise ValueError("The WKC-only object inventory must be a non-empty JSON array.")
    objects: list[str] = []
    seen: set[str] = set()
    for index, value in enumerate(values, 1):
        if not isinstance(value, str) or not value:
            raise ValueError(f"Invalid WKC object path at inventory entry {index}.")
        path = PurePosixPath(value)
        if path.is_absolute() or ".." in path.parts:
            raise ValueError(f"WKC object path escapes the build directory: {value}")
        if _TARGET_MARKER not in value or path.suffix not in (".obj", ".o"):
            raise ValueError(f"Not a {TARGET} object output: {value}")
        normalized = path.as_posix()
        if normalized in seen:
            raise ValueError(f"Duplicate WKC object path in inventory: {normalized}")
        seen.add(normalized)
        objects.append(normalized)
    return sorted(objects)


def load_inventory(path: Path) -> list[str]:
    try:
        payload = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise ValueError(f"Could not read WKC-only object inventory {path}: {error}") from error
    if not isinstance(payload, dict):
        raise ValueError("WKC-only object inventory must be a JSON object.")
    if payload.get("format_version") != FORMAT_VERSION or payload.get("target") != TARGET:
        raise ValueError("WKC-only object inventory has an unsupported format or target.")
    return _validate_object_paths(payload.get("objects"))


def _write_json(path: Path, payload: dict | list) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")
    temporary.replace(path)


def capture_inventory(source_build_dir: Path, output: Path) -> list[str]:
    """Capture the source-set while the CMake directory is in bootstrap-only mode."""
    source_build_dir = source_build_dir.resolve()
    cache_file = source_build_dir / "CMakeCache.txt"
    if cache_file.is_file():
        cache_text = cache_file.read_text(encoding="utf-8", errors="replace")
        if re.search(r"^WKC_ENABLE_FULL_WEBCORE:BOOL=ON$", cache_text, re.MULTILINE):
            raise ValueError(
                "Refusing to capture a WKC-only inventory from a full-WebCore CMake configuration."
            )

    objects = read_target_object_inventory(source_build_dir)
    _write_json(
        output,
        {"format_version": FORMAT_VERSION, "target": TARGET, "objects": objects},
    )
    print(f"Captured WKC-only source inventory: {len(objects)} object files.")
    return objects


def prepare_inventory(
    build_dir: Path,
    inventory_file: Path,
    progress_inventory: Path,
    target_list: Path,
) -> list[str]:
    """Validate the saved bootstrap set against the active graph and emit build inputs."""
    build_dir = build_dir.resolve()
    objects = load_inventory(inventory_file)
    current_objects = set(read_target_object_inventory(build_dir))
    missing = sorted(set(objects) - current_objects)
    if missing:
        preview = "\\n".join(f"  - {value}" for value in missing[:30])
        raise ValueError(
            f"{len(missing)} saved WKC object(s) are absent from the active CMake graph:\\n{preview}"
        )

    absolute_inventory = [
        os.path.abspath(str(build_dir / PurePosixPath(value))) for value in objects
    ]
    _write_json(progress_inventory, absolute_inventory)
    target_list.parent.mkdir(parents=True, exist_ok=True)
    target_list.write_text("".join(f"{value}\\n" for value in objects), encoding="utf-8")
    print(
        f"Validated WKC-only source inventory: {len(objects)} objects "
        f"(full-profile objects excluded)."
    )
    return objects


def finalize_inventory(build_dir: Path, inventory_file: Path, manifest: Path) -> list[str]:
    """After the WKC build, verify every bootstrap object is present and Ninja-clean."""
    build_dir = build_dir.resolve()
    objects = load_inventory(inventory_file)
    current_objects = set(read_target_object_inventory(build_dir))
    missing_from_graph = sorted(set(objects) - current_objects)
    if missing_from_graph:
        raise ValueError(
            f"{len(missing_from_graph)} WKC inventory object(s) are absent from the active graph."
        )

    missing_files = [
        value for value in objects
        if not (build_dir / PurePosixPath(value)).is_file()
    ]
    if missing_files:
        preview = "\\n".join(f"  - {value}" for value in missing_files[:30])
        raise ValueError(
            f"{len(missing_files)} WKC object output(s) are missing after the build:\\n{preview}"
        )

    command = ["ninja", "-C", str(build_dir), "-n", "-d", "explain", *objects]
    result = subprocess.run(
        command, cwd=build_dir.parent, text=True, capture_output=True, check=False
    )
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise ValueError(f"Could not verify completed WKC object targets with Ninja: {detail}")

    inventory_absolute = {
        os.path.abspath(str(build_dir / PurePosixPath(value))) for value in objects
    }
    pending: set[str] = set()
    for line in (result.stdout + "\\n" + result.stderr).splitlines():
        match = _BUILD_OBJECT.search(line)
        if not match:
            continue
        output = Path(match.group(1))
        if not output.is_absolute():
            output = build_dir / output
        normalized = os.path.abspath(str(output))
        if normalized in inventory_absolute:
            pending.add(normalized)
    if pending:
        preview = "\\n".join(
            f"  - {Path(value).relative_to(build_dir).as_posix()}"
            for value in sorted(pending)[:30]
        )
        raise ValueError(
            f"Ninja still has {len(pending)} WKC object(s) pending after the WKC build:\\n{preview}"
        )

    manifest.parent.mkdir(parents=True, exist_ok=True)
    manifest.write_text("".join(f"{value}\\n" for value in objects), encoding="utf-8")
    print(f"Verified and saved complete WKC bootstrap manifest: {len(objects)} objects.")
    return objects


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="command", required=True)

    capture = subparsers.add_parser("capture")
    capture.add_argument("--source-build-dir", required=True)
    capture.add_argument("--output", required=True)

    prepare = subparsers.add_parser("prepare")
    prepare.add_argument("--build-dir", required=True)
    prepare.add_argument("--inventory-file", required=True)
    prepare.add_argument("--progress-inventory", required=True)
    prepare.add_argument("--target-list", required=True)

    finalize = subparsers.add_parser("finalize")
    finalize.add_argument("--build-dir", required=True)
    finalize.add_argument("--inventory-file", required=True)
    finalize.add_argument("--manifest", required=True)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    try:
        if args.command == "capture":
            capture_inventory(Path(args.source_build_dir), Path(args.output))
        elif args.command == "prepare":
            prepare_inventory(
                Path(args.build_dir),
                Path(args.inventory_file),
                Path(args.progress_inventory),
                Path(args.target_list),
            )
        elif args.command == "finalize":
            finalize_inventory(
                Path(args.build_dir), Path(args.inventory_file), Path(args.manifest)
            )
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(f"::error::{error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
