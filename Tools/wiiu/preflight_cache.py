#!/usr/bin/env python3
"""Validate and reuse a previously successful WebKit C++ preflight result."""

from __future__ import annotations

import argparse
import concurrent.futures
import hashlib
import json
import os
import pathlib
import shutil
import subprocess
from typing import Iterable

SCHEMA_VERSION = 1
WORKSPACE_INPUTS = ("Source", "Tools/wiiu", ".github/workflows/build.yml")
BUILD_INPUTS = ("CMakeCache.txt", "compile_commands.json", "build.ninja", "rules.ninja")
OBJECT_DIRECTORY = pathlib.Path("CMakeFiles/WebKitWKC.dir")


def sha256_file(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def fingerprint_paths(paths: Iterable[pathlib.Path]) -> dict[str, str]:
    unique = sorted({path.resolve() for path in paths}, key=str)
    if not unique:
        return {}

    def fingerprint(path: pathlib.Path) -> tuple[str, str]:
        return str(path), sha256_file(path)

    with concurrent.futures.ThreadPoolExecutor(max_workers=min(8, len(unique))) as executor:
        return dict(executor.map(fingerprint, unique))


def command_output(command: list[str]) -> str:
    result = subprocess.run(
        command, text=True, stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT, check=False,
    )
    if result.returncode:
        raise RuntimeError(f"{' '.join(command)} failed: {result.stdout.strip()}")
    return result.stdout.strip()


def safe_relative_path(root: pathlib.Path, value: str) -> pathlib.Path:
    relative = pathlib.PurePosixPath(value)
    if relative.is_absolute() or ".." in relative.parts:
        raise ValueError(f"Unsafe workspace path in preflight cache: {value}")
    result = (root / pathlib.Path(*relative.parts)).resolve()
    if not result.is_relative_to(root):
        raise ValueError(f"Workspace path escapes repository root: {value}")
    return result


def safe_build_path(build: pathlib.Path, value: str) -> pathlib.Path:
    relative = pathlib.PurePosixPath(value)
    if relative.is_absolute() or ".." in relative.parts:
        raise ValueError(f"Unsafe build path in preflight cache: {value}")
    result = (build / pathlib.Path(*relative.parts)).resolve()
    if not result.is_relative_to(build):
        raise ValueError(f"Build path escapes build directory: {value}")
    return result


def compute_signature(root: pathlib.Path, build: pathlib.Path) -> dict:
    source_trees = {}
    for item in WORKSPACE_INPUTS:
        source_trees[item] = command_output(
            ["git", "-C", str(root), "rev-parse", f"HEAD:{item}"]
        )

    build_files = {}
    for item in BUILD_INPUTS:
        path = build / item
        if item in ("CMakeCache.txt", "compile_commands.json", "build.ninja") and not path.is_file():
            raise ValueError(f"Required preflight build input is missing: {path}")
        build_files[item] = sha256_file(path) if path.is_file() else None

    toolchain = {}
    for name in ("powerpc-eabi-g++", "powerpc-eabi-gcc", "cmake", "ninja"):
        executable = shutil.which(name)
        if not executable:
            raise ValueError(f"Required compiler/build tool is not on PATH: {name}")
        binary = pathlib.Path(executable).resolve()
        version = command_output([executable, "--version"]).splitlines()[0]
        toolchain[name] = {
            "path": str(binary),
            "sha256": sha256_file(binary),
            "version": version,
        }
        if name == "powerpc-eabi-g++":
            toolchain[name]["target"] = command_output([executable, "-dumpmachine"])

    baseline_file = build / ".wkc-cache-base-sha"
    baseline = baseline_file.read_text(encoding="utf-8").strip() if baseline_file.is_file() else ""
    if not baseline:
        raise ValueError("The successful WKC source baseline is missing.")

    return {
        "source_trees": source_trees,
        "build_files": build_files,
        "toolchain": toolchain,
        "baseline_sha": baseline,
    }


def write_output(path: str | None, values: dict[str, str]) -> None:
    if not path:
        return
    with pathlib.Path(path).open("a", encoding="utf-8") as stream:
        for name, value in values.items():
            stream.write(f"{name}={value}\n")


def check_plan(root: pathlib.Path, build: pathlib.Path, plan: dict) -> tuple[bool, str]:
    safe_marker = root / ".cache-manifests" / "wkc-preflight-objects-safe"
    safe_marker.parent.mkdir(parents=True, exist_ok=True)
    safe_marker.write_text("not-approved\n", encoding="utf-8")

    if plan.get("schema_version") != SCHEMA_VERSION or plan.get("state") != "unchanged":
        return False, "Saved preflight result is not a reusable successful state."

    signature = compute_signature(root, build)
    if plan.get("signature") != signature:
        return False, "Source, build graph, toolchain, or successful-build baseline changed."

    workspace_fingerprints = plan.get("workspace_fingerprints")
    external_fingerprints = plan.get("external_fingerprints")
    if not isinstance(workspace_fingerprints, dict) or not isinstance(external_fingerprints, dict):
        return False, "Saved dependency fingerprints are missing or malformed."

    workspace_paths = [safe_relative_path(root, name) for name in workspace_fingerprints]
    if any(not path.is_file() for path in workspace_paths):
        return False, "A previously fingerprinted workspace compiler input is missing."
    current_workspace = {
        pathlib.Path(name).relative_to(root).as_posix(): digest
        for name, digest in fingerprint_paths(workspace_paths).items()
    }
    if current_workspace != workspace_fingerprints:
        return False, "A workspace compiler input changed since the successful preflight."

    external_paths = [pathlib.Path(name) for name in external_fingerprints]
    if any(not path.is_absolute() or not path.is_file() for path in external_paths):
        return False, "An external compiler input from the cached preflight is missing."
    if fingerprint_paths(external_paths) != external_fingerprints:
        return False, "An external SDK/system compiler input changed."

    object_outputs = [safe_build_path(build, name) for name in plan.get("object_outputs", [])]
    all_objects = [safe_build_path(build, name) for name in plan.get("all_cached_objects", [])]
    if not object_outputs or not all_objects:
        return False, "The saved preflight plan has no usable object inventory."

    # A partially restored object cache is still valuable. Keep every object
    # that arrived, let Ninja recreate only missing outputs, and reserve the
    # normal preflight fallback for a completely empty object cache.
    present_bootstrap_objects = [path for path in object_outputs if path.is_file()]
    present_all_objects = [path for path in all_objects if path.is_file()]
    missing_bootstrap = len(object_outputs) - len(present_bootstrap_objects)
    missing_all = len(all_objects) - len(present_all_objects)
    partial_object_cache = bool(missing_bootstrap or missing_all)

    cmake_cache = build / "CMakeCache.txt"
    full_profile = cmake_cache.is_file() and "WKC_ENABLE_FULL_WEBCORE:BOOL=ON" in cmake_cache.read_text(encoding="utf-8", errors="replace").splitlines()
    bootstrap_manifest = build / ".wkc-bootstrap-objects"
    if full_profile and not bootstrap_manifest.is_file():
        # The preflight plan already records the validated bootstrap object list.
        # Recreate only this small manifest; do not discard the restored objects.
        manifest_text = "".join(path.relative_to(build).as_posix() + "\n" for path in object_outputs)
        temporary_manifest = bootstrap_manifest.with_name(bootstrap_manifest.name + ".tmp")
        temporary_manifest.write_text(manifest_text, encoding="utf-8")
        os.replace(temporary_manifest, bootstrap_manifest)
        partial_object_cache = True

    if not present_all_objects:
        return False, "The restored WebKit object cache is empty; running normal preflight."
    oldest_object_mtime_ns = min(path.stat().st_mtime_ns for path in present_all_objects)
    input_mtime_ns = max(1, oldest_object_mtime_ns - 1_000_000_000)
    for dependency in workspace_paths + external_paths:
        try:
            stat = dependency.stat()
            if stat.st_mtime_ns > input_mtime_ns:
                os.utime(dependency, ns=(stat.st_atime_ns, input_mtime_ns))
        except OSError as error:
            return False, f"Could not normalize cached compiler input {dependency}: {error}"

    state = "objects-preflighted" if partial_object_cache else "unchanged"
    safe_marker.write_text(state + "\n", encoding="utf-8")
    if partial_object_cache:
        return True, (
            f"Partial WebKit cache restored: {len(present_all_objects)}/{len(all_objects)} "
            f"objects are present ({missing_all} missing; {missing_bootstrap} bootstrap missing). "
            "Keeping restored outputs; Ninja will rebuild only missing objects."
        )
    return True, (
        f"Validated {len(workspace_paths)} workspace and {len(external_paths)} external "
        f"compiler inputs; normalized timestamps and verified all {len(all_objects)} cached objects."
    )


def finalize_plan(root: pathlib.Path, build: pathlib.Path, object_manifest: pathlib.Path, output_dir: pathlib.Path) -> bool:
    """Build a fresh preflight plan from the completed, successfully built cache."""
    if not object_manifest.is_file():
        raise ValueError(f"Successful WKC object manifest is missing: {object_manifest}")

    object_outputs = []
    for line_number, raw_line in enumerate(object_manifest.read_text(encoding="utf-8").splitlines(), 1):
        value = raw_line.strip()
        if not value:
            continue
        output = safe_build_path(build, value)
        if not output.is_file():
            raise ValueError(f"Successful WKC object output is missing at manifest line {line_number}: {value}")
        object_outputs.append(output)
    if not object_outputs:
        raise ValueError("Successful WKC object manifest is empty.")

    compile_commands_path = build / "compile_commands.json"
    try:
        commands = json.loads(compile_commands_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise ValueError(f"Cannot read completed build compile_commands.json: {error}") from error

    def command_arguments(entry: dict) -> list[str]:
        import shlex
        if "arguments" in entry:
            return entry["arguments"]
        return shlex.split(entry["command"])

    def argument_path(entry: dict, flag: str) -> pathlib.Path | None:
        arguments = command_arguments(entry)
        for index, argument in enumerate(arguments):
            if argument == flag and index + 1 < len(arguments):
                value = pathlib.Path(arguments[index + 1])
                if not value.is_absolute():
                    value = pathlib.Path(entry["directory"]) / value
                return value.resolve()
        return None

    def source_path(entry: dict) -> pathlib.Path:
        source = pathlib.Path(entry["file"])
        if not source.is_absolute():
            source = pathlib.Path(entry["directory"]) / source
        return source.resolve()

    entries_by_output = {}
    for entry in commands:
        output = argument_path(entry, "-o")
        if output is not None:
            entries_by_output[output] = entry

    missing_commands = [output for output in object_outputs if output not in entries_by_output]
    if missing_commands:
        raise ValueError(
            f"{len(missing_commands)} bootstrap manifest object(s) have no compile command."
        )

    ninja_result = subprocess.run(
        ["ninja", "-C", str(build), "-t", "deps"],
        text=True,
        capture_output=True,
        check=False,
    )
    ninja_dependencies: dict[pathlib.Path, set[pathlib.Path]] = {}
    if ninja_result.returncode == 0:
        active_output = None
        for line in ninja_result.stdout.splitlines():
            if not line[:1].isspace():
                target, separator, _ = line.partition(": #deps ")
                if not separator:
                    active_output = None
                    continue
                target_path = pathlib.Path(target)
                if not target_path.is_absolute():
                    target_path = build / target_path
                active_output = target_path.resolve()
                ninja_dependencies.setdefault(active_output, set())
                continue

            if active_output is None:
                continue
            dependency = pathlib.Path(line.strip())
            if not dependency.is_absolute():
                dependency = build / dependency
            ninja_dependencies.setdefault(active_output, set()).add(dependency.resolve())

    object_root = build / OBJECT_DIRECTORY
    all_objects = sorted(
        path.resolve() for path in object_root.rglob("*.obj") if path.is_file()
    ) if object_root.is_dir() else []
    if not all_objects:
        raise ValueError("No completed WebKit object outputs are present in the successful cache.")

    workspace_dependencies: set[pathlib.Path] = set()
    external_dependencies: set[pathlib.Path] = set()
    missing_dependency_records = []

    # Fingerprint dependencies for every cached WebKit object, not only the
    # bootstrap subset. This keeps full-engine objects safe when an external
    # SDK/system header changes between workflow runs.
    for output in all_objects:
        dependencies: set[pathlib.Path] = set()
        has_dependency_record = False
        entry = entries_by_output.get(output)
        if entry is not None:
            source = source_path(entry)
            dependencies.add(source)
            depfile = argument_path(entry, "-MF")
            if depfile is not None and depfile.is_file():
                import re
                import shlex
                contents = depfile.read_text(encoding="utf-8", errors="replace")
                contents = re.sub(r"\\\r?\n", " ", contents)
                _, separator, prerequisites = contents.partition(":")
                if separator:
                    for value in shlex.split(prerequisites):
                        dependency = pathlib.Path(value)
                        if not dependency.is_absolute():
                            dependency = pathlib.Path(entry["directory"]) / dependency
                        dependencies.add(dependency.resolve())
                    has_dependency_record = bool(prerequisites.strip())

        recorded_dependencies = ninja_dependencies.get(output, set())
        if recorded_dependencies:
            dependencies.update(recorded_dependencies)
            has_dependency_record = True

        if not has_dependency_record:
            missing_dependency_records.append(output)
            continue

        for dependency in dependencies:
            if not dependency.is_file():
                missing_dependency_records.append(output)
                break
            if dependency.is_relative_to(root):
                workspace_dependencies.add(dependency.resolve())
            else:
                external_dependencies.add(dependency.resolve())

    if missing_dependency_records:
        raise ValueError(
            f"{len(set(missing_dependency_records))} cached object(s) have no complete readable dependency inventory."
        )
    if not workspace_dependencies:
        raise ValueError("Completed WebKit build has no workspace compiler dependencies.")

    workspace_hashes = fingerprint_paths(workspace_dependencies)
    external_hashes = fingerprint_paths(external_dependencies)
    if len(workspace_hashes) != len(workspace_dependencies):
        raise ValueError("One or more workspace compiler dependencies could not be fingerprinted.")
    if len(external_hashes) != len(external_dependencies):
        raise ValueError("One or more external compiler dependencies could not be fingerprinted.")

    baseline_file = build / ".wkc-cache-base-sha"
    if not baseline_file.is_file() or not baseline_file.read_text(encoding="utf-8").strip():
        raise ValueError("The successful WKC source baseline was not recorded.")

    plan = {
        "schema_version": SCHEMA_VERSION,
        "state": "unchanged",
        "signature": compute_signature(root, build),
        "workspace_fingerprints": {
            pathlib.Path(name).relative_to(root).as_posix(): digest
            for name, digest in workspace_hashes.items()
        },
        "external_fingerprints": external_hashes,
        "object_outputs": [path.relative_to(build).as_posix() for path in object_outputs],
        "all_cached_objects": [path.relative_to(build).as_posix() for path in all_objects],
    }

    output_dir.mkdir(parents=True, exist_ok=True)
    destination = output_dir / "plan.json"
    temporary = destination.with_name(destination.name + ".tmp")
    temporary.write_text(json.dumps(plan, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    os.replace(temporary, destination)
    return True

def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="command", required=True)

    check_parser = subparsers.add_parser("check")
    check_parser.add_argument("--workspace", required=True)
    check_parser.add_argument("--build-dir", required=True)
    check_parser.add_argument("--plan", required=True)
    check_parser.add_argument("--github-output")

    finalize_parser = subparsers.add_parser("finalize")
    finalize_parser.add_argument("--workspace", required=True)
    finalize_parser.add_argument("--build-dir", required=True)
    finalize_parser.add_argument("--object-manifest", required=True)
    finalize_parser.add_argument("--output-dir", required=True)

    args = parser.parse_args()
    root = pathlib.Path(args.workspace).resolve()
    build = pathlib.Path(args.build_dir).resolve()

    if args.command == "check":
        try:
            plan = json.loads(pathlib.Path(args.plan).read_text(encoding="utf-8"))
            hit, reason = check_plan(root, build, plan)
        except Exception as error:
            hit, reason = False, f"Preflight cache validation failed closed: {error}"
        print(reason)
        if hit:
            print("Preflight result cache hit; skipping changed-C++ scanning and preflight compilation.")
        else:
            print("Preflight result cache miss; running the normal changed-C++ preflight.")
        write_output(args.github_output, {"cache-hit": "true" if hit else "false"})
        return 0

    try:
        finalize_plan(root, build, pathlib.Path(args.object_manifest), pathlib.Path(args.output_dir))
        print("Saved a reusable preflight result from the completed successful build.")
    except Exception as error:
        print(f"::warning::Could not save a reusable preflight result: {error}")
        return 0
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
