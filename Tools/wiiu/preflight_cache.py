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

SCHEMA_VERSION = 3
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


def workspace_git_paths(root: pathlib.Path) -> tuple[set[str], set[str]]:
    """Return tracked and worktree-modified paths covered by the Git tree signature."""
    common = ["git", "-C", str(root)]
    tracked_result = subprocess.run(
        common + ["ls-files", "-z", "--", *WORKSPACE_INPUTS],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )
    if tracked_result.returncode:
        detail = os.fsdecode(tracked_result.stderr).strip()
        raise RuntimeError(f"Could not list tracked workspace compiler inputs: {detail}")

    changed_result = subprocess.run(
        common + ["diff", "--name-only", "-z", "HEAD", "--", *WORKSPACE_INPUTS],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )
    if changed_result.returncode:
        detail = os.fsdecode(changed_result.stderr).strip()
        raise RuntimeError(f"Could not identify modified tracked workspace inputs: {detail}")

    tracked = {
        os.fsdecode(value)
        for value in tracked_result.stdout.split(b"\0")
        if value
    }
    changed = {
        os.fsdecode(value)
        for value in changed_result.stdout.split(b"\0")
        if value
    }
    return tracked, changed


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

    # A restored successful-only object cache remains useful across committed
    # Source changes. Validate that the recorded rebase is exactly the tree diff;
    # changed dependencies stay newer than cached objects so Ninja rebuilds them.
    rebased_source_changes = plan.get("rebased_source_changes", [])
    changed_source_workspace_names: set[str] = set()
    if rebased_source_changes:
        if (
            not isinstance(rebased_source_changes, list)
            or any(not isinstance(name, str) for name in rebased_source_changes)
            or len(set(rebased_source_changes)) != len(rebased_source_changes)
        ):
            return False, "Saved Source-change inventory is malformed."
        source_tree_before_rebase = plan.get("source_tree_before_rebase")
        current_source_tree = (
            signature.get("source_trees", {}).get("Source")
            if isinstance(signature, dict)
            else None
        )
        if (
            not isinstance(source_tree_before_rebase, str)
            or len(source_tree_before_rebase) not in (40, 64)
            or any(character not in "0123456789abcdef" for character in source_tree_before_rebase.lower())
            or not isinstance(current_source_tree, str)
        ):
            return False, "Saved Source-tree rebase metadata is incomplete."
        try:
            actual_source_changes = command_output([
                "git", "-C", str(root), "diff", "--name-only", "--no-renames",
                source_tree_before_rebase, current_source_tree,
            ]).splitlines()
        except RuntimeError as error:
            return False, f"Could not verify the saved Source-tree change inventory: {error}"
        if sorted(actual_source_changes) != sorted(rebased_source_changes):
            return False, "Saved Source-change inventory does not match the committed Source-tree diff."
        for name in actual_source_changes:
            relative = pathlib.PurePosixPath(name)
            if relative.is_absolute() or ".." in relative.parts:
                return False, f"Unsafe path in saved Source-change inventory: {name}"
            changed_source_workspace_names.add(f"Source/{relative.as_posix()}")

        saved_source_tree = plan.get("signature", {}).get("source_trees", {}).get("Source")
        if saved_source_tree != current_source_tree:
            return False, "The saved preflight plan was not rebased to the current Source tree."

    if plan.get("signature") != signature:
        return False, "Source, build graph, toolchain, or successful-build baseline changed."

    # Bind the decision to the exact successful-only snapshot from which it was
    # created. This manifest is restored with the cumulative CMake cache image.
    cache_manifest_path = build / ".wkc-cache-manifest.json"
    expected_manifest_hash = plan.get("cache_manifest_sha256")
    if not expected_manifest_hash or not cache_manifest_path.is_file():
        return False, "The restored successful-only cache manifest is missing."
    if sha256_file(cache_manifest_path) != expected_manifest_hash:
        return False, "The restored object-cache manifest differs from the preflight snapshot."

    try:
        restored_manifest = json.loads(cache_manifest_path.read_text(encoding="utf-8"))
        restored_objects = restored_manifest.get("objects")
        if not isinstance(restored_objects, dict):
            return False, "The restored object-cache manifest has no object inventory."
        restored_names = sorted(restored_objects)
        planned_names = sorted(plan.get("all_cached_objects", []))
        if restored_names != planned_names:
            return False, "The restored object inventory differs from the successful-only preflight snapshot."
        restored_hashes = {
            name: record.get("artifact_sha256")
            for name, record in restored_objects.items()
            if isinstance(record, dict)
        }
        if restored_hashes != plan.get("object_artifact_hashes"):
            return False, "The restored object fingerprints differ from the successful-only preflight snapshot."
    except (OSError, json.JSONDecodeError, AttributeError, TypeError):
        return False, "The restored object-cache manifest is unreadable."

    workspace_fingerprints = plan.get("workspace_fingerprints")
    external_fingerprints = plan.get("external_fingerprints")
    workspace_dependencies = plan.get("workspace_dependencies")
    if (
        not isinstance(workspace_fingerprints, dict)
        or not isinstance(external_fingerprints, dict)
        or not isinstance(workspace_dependencies, list)
        or not workspace_dependencies
        or any(not isinstance(name, str) for name in workspace_dependencies)
    ):
        return False, "Saved workspace dependency inventory or fingerprints are missing or malformed."

    workspace_names = set(workspace_dependencies)
    if len(workspace_names) != len(workspace_dependencies):
        return False, "Saved workspace dependency inventory contains duplicate paths."
    if not set(workspace_fingerprints).issubset(workspace_names):
        return False, "Workspace fingerprints refer to paths outside the saved dependency inventory."

    workspace_paths_by_name = {
        name: safe_relative_path(root, name) for name in workspace_dependencies
    }
    missing_dependencies = {
        name for name, path in workspace_paths_by_name.items()
        if not path.is_file()
    }
    if not missing_dependencies.issubset(changed_source_workspace_names):
        return False, "A previously recorded workspace compiler dependency is missing."
    workspace_paths_by_name = {
        name: path for name, path in workspace_paths_by_name.items()
        if path.is_file()
    }

    # Committed, unchanged inputs are already covered by the Source/Tools/workflow
    # Git tree IDs. Hash only generated/untracked inputs and tracked files that
    # differ from HEAD. Still recheck every fingerprint saved by the original
    # plan, even when a workflow-time patch is no longer applied at this step.
    try:
        tracked_paths, changed_tracked_paths = workspace_git_paths(root)
    except (OSError, RuntimeError) as error:
        return False, f"Could not validate tracked workspace compiler inputs: {error}"
    must_fingerprint = {
        name for name in workspace_names
        if name not in tracked_paths or name in changed_tracked_paths
    }
    if not must_fingerprint.issubset(workspace_fingerprints):
        return False, "A workspace compiler input changed or appeared after the saved preflight."

    fingerprinted_workspace_paths = [
        safe_relative_path(root, name) for name in workspace_fingerprints
    ]
    if any(not path.is_file() for path in fingerprinted_workspace_paths):
        return False, "A previously fingerprinted workspace compiler input is missing."
    current_workspace = {
        pathlib.Path(name).relative_to(root).as_posix(): digest
        for name, digest in fingerprint_paths(fingerprinted_workspace_paths).items()
    }
    if current_workspace != workspace_fingerprints:
        return False, "A workspace compiler input changed since the successful preflight."

    workspace_paths = list(workspace_paths_by_name.values())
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
    # Any committed Source change means the real Ninja build must run so it can
    # rebuild affected outputs. Do not launch a second, duplicate preflight compile.
    source_inputs_changed = bool(changed_source_workspace_names)
    partial_object_cache = bool(missing_bootstrap or missing_all or source_inputs_changed)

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
        if (
            dependency.is_relative_to(root)
            and dependency.relative_to(root).as_posix() in changed_source_workspace_names
        ):
            # Preserve the checkout timestamp for changed committed inputs. Ninja
            # must see them as newer than restored objects and rebuild dependents.
            continue
        try:
            stat = dependency.stat()
            if stat.st_mtime_ns > input_mtime_ns:
                os.utime(dependency, ns=(stat.st_atime_ns, input_mtime_ns))
        except OSError as error:
            return False, f"Could not normalize cached compiler input {dependency}: {error}"

    state = "objects-preflighted" if partial_object_cache else "unchanged"
    safe_marker.write_text(state + "\n", encoding="utf-8")
    if partial_object_cache:
        if source_inputs_changed:
            return True, (
                f"Validated {len(present_all_objects)}/{len(all_objects)} successful cached objects; "
                f"{len(changed_source_workspace_names)} committed Source input(s) changed. "
                "Their timestamps were preserved so Ninja rebuilds affected outputs; skipping the "
                "duplicate preflight compilation."
            )
        return True, (
            f"Partial WebKit cache restored: {len(present_all_objects)}/{len(all_objects)} "
            f"objects are present ({missing_all} missing; {missing_bootstrap} bootstrap missing). "
            "Keeping restored outputs; Ninja will rebuild only missing objects."
        )
    return True, (
        f"Validated {len(workspace_paths)} workspace dependencies "
        f"({len(workspace_fingerprints)} individually fingerprinted) and "
        f"{len(external_paths)} external compiler inputs; normalized timestamps and "
        f"verified all {len(all_objects)} cached objects."
    )


def finalize_plan(
    root: pathlib.Path,
    build: pathlib.Path,
    object_manifest: pathlib.Path,
    cache_snapshot: pathlib.Path,
    output_dir: pathlib.Path,
) -> bool:
    """Create a preflight decision from the exact filtered cache snapshot."""
    if not object_manifest.is_file():
        raise ValueError(f"Successful WKC object manifest is missing: {object_manifest}")

    if cache_snapshot.is_symlink():
        raise ValueError(f"Successful-only cache snapshot is a symlink: {cache_snapshot}")
    snapshot = cache_snapshot.resolve()
    if not snapshot.is_dir():
        raise ValueError(f"Successful-only cache snapshot is missing: {cache_snapshot}")

    snapshot_manifest_path = snapshot / ".wkc-cache-manifest.json"
    if snapshot_manifest_path.is_symlink() or not snapshot_manifest_path.is_file():
        raise ValueError("The successful-only cache snapshot has no .wkc-cache-manifest.json.")
    try:
        snapshot_manifest = json.loads(snapshot_manifest_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise ValueError(f"Could not read the successful-only cache manifest: {error}") from error

    object_records = snapshot_manifest.get("objects")
    if snapshot_manifest.get("schema_version") != 1 or not isinstance(object_records, dict):
        raise ValueError("The successful-only cache manifest has an unsupported or missing object inventory.")
    if not object_records:
        raise ValueError("The successful-only cache snapshot contains no cached object outputs.")

    def read_object_paths(path: pathlib.Path, label: str) -> list[str]:
        if not path.is_file() or path.is_symlink():
            raise ValueError(f"{label} is missing or unsafe: {path}")
        values = []
        seen = set()
        for line_number, raw_line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            value = raw_line.strip()
            if not value:
                continue
            output = safe_build_path(build, value)
            normalized = output.relative_to(build).as_posix()
            if normalized in seen:
                raise ValueError(f"Duplicate object path in {label} at line {line_number}: {value}")
            seen.add(normalized)
            values.append(normalized)
        return sorted(values)

    object_outputs = read_object_paths(object_manifest, "Successful WKC object manifest")
    snapshot_bootstrap = read_object_paths(
        snapshot / ".wkc-bootstrap-objects", "Snapshot WKC bootstrap manifest"
    )
    if not object_outputs:
        raise ValueError("Successful WKC object manifest is empty.")
    if object_outputs != snapshot_bootstrap:
        raise ValueError("The snapshot WKC bootstrap manifest differs from the validated WKC object manifest.")

    object_names = sorted(object_records)
    if not set(object_outputs).issubset(object_names):
        raise ValueError("The successful-only snapshot does not contain every validated WKC bootstrap object.")

    object_root = (build / OBJECT_DIRECTORY).resolve()
    staged_objects: dict[str, pathlib.Path] = {}
    object_hashes: dict[str, str] = {}
    for value in object_names:
        output = safe_build_path(build, value)
        if output.suffix not in (".obj", ".o") or not output.is_relative_to(object_root):
            raise ValueError(f"Unexpected compiler object path in successful-only manifest: {value}")

        relative = pathlib.PurePosixPath(value)
        if relative.is_absolute() or ".." in relative.parts:
            raise ValueError(f"Unsafe object path in successful-only manifest: {value}")
        staged = (snapshot / pathlib.Path(*relative.parts)).resolve()
        if not staged.is_relative_to(snapshot) or staged.is_symlink() or not staged.is_file():
            raise ValueError(f"Successful-only snapshot object is missing or unsafe: {value}")

        record = object_records[value]
        if not isinstance(record, dict) or record.get("kind") != "object":
            raise ValueError(f"Successful-only snapshot has invalid object metadata for: {value}")
        recorded_hash = record.get("artifact_sha256")
        if not isinstance(recorded_hash, str) or len(recorded_hash) != 64:
            raise ValueError(f"Successful-only snapshot has no artifact fingerprint for: {value}")
        actual_hash = sha256_file(staged)
        if actual_hash != recorded_hash:
            raise ValueError(f"Successful-only snapshot object fingerprint does not match: {value}")

        staged_objects[value] = staged
        object_hashes[value] = recorded_hash

    # The build graph and Ninja dependency database must be the same bytes that
    # will be restored from this snapshot. This prevents the live, possibly
    # failed build from supplying dependency data for older cached object bytes.
    required_snapshot_files = (
        "CMakeCache.txt",
        "compile_commands.json",
        "build.ninja",
        ".ninja_deps",
        ".wkc-cache-base-sha",
    )
    optional_snapshot_files = ("rules.ninja",)
    for name in required_snapshot_files:
        live = build / name
        saved = snapshot / name
        if not live.is_file() or not saved.is_file():
            raise ValueError(f"Required build metadata is missing from the successful-only snapshot: {name}")
        if sha256_file(live) != sha256_file(saved):
            raise ValueError(f"Live build metadata differs from the successful-only snapshot: {name}")
    for name in optional_snapshot_files:
        live = build / name
        saved = snapshot / name
        if live.is_file() != saved.is_file():
            raise ValueError(f"Build metadata presence differs from the successful-only snapshot: {name}")
        if live.is_file() and sha256_file(live) != sha256_file(saved):
            raise ValueError(f"Live build metadata differs from the successful-only snapshot: {name}")

    try:
        commands = json.loads((build / "compile_commands.json").read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise ValueError(f"Cannot read successful-only snapshot compile_commands.json: {error}") from error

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

    missing_commands = [
        value for value in object_names
        if safe_build_path(build, value) not in entries_by_output
    ]
    if missing_commands:
        raise ValueError(
            f"{len(missing_commands)} successful-only snapshot object(s) have no current compile command."
        )

    ninja_result = subprocess.run(
        ["ninja", "-C", str(build), "-t", "deps"],
        text=True,
        capture_output=True,
        check=False,
    )
    if ninja_result.returncode:
        detail = ninja_result.stderr.strip() or ninja_result.stdout.strip()
        raise ValueError(f"Could not read the snapshot's Ninja dependency database: {detail}")

    ninja_dependencies: dict[pathlib.Path, set[pathlib.Path]] = {}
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

    import re
    import shlex

    workspace_dependencies: set[pathlib.Path] = set()
    external_dependencies: set[pathlib.Path] = set()
    missing_dependency_records = []
    for value in object_names:
        output = safe_build_path(build, value)
        entry = entries_by_output[output]
        dependencies = set(ninja_dependencies.get(output, set()))

        # Ninja normally consumes GCC depfiles into .ninja_deps and removes the
        # sidecar. If a sidecar was retained, it belongs to this exact snapshot.
        staged = staged_objects[value]
        staged_depfile = staged.with_name(staged.name + ".d")
        if staged_depfile.is_file() and not staged_depfile.is_symlink():
            contents = staged_depfile.read_text(encoding="utf-8", errors="replace")
            contents = re.sub(r"\\\r?\n", " ", contents)
            _, separator, prerequisites = contents.partition(":")
            if not separator or not prerequisites.strip():
                missing_dependency_records.append(value)
                continue
            for dependency_name in shlex.split(prerequisites):
                dependency = pathlib.Path(dependency_name)
                if not dependency.is_absolute():
                    dependency = pathlib.Path(entry["directory"]) / dependency
                dependencies.add(dependency.resolve())

        source = source_path(entry)
        additional_dependencies = dependencies - {source}
        dependencies.add(source)
        if not additional_dependencies:
            missing_dependency_records.append(value)
            continue

        for dependency in dependencies:
            if not dependency.is_file():
                missing_dependency_records.append(value)
                break
            if dependency.is_relative_to(root):
                workspace_dependencies.add(dependency.resolve())
            else:
                external_dependencies.add(dependency.resolve())

    if missing_dependency_records:
        unique_missing = sorted(set(missing_dependency_records))
        raise ValueError(
            f"{len(unique_missing)} successful-only cached object(s) have no complete readable dependency inventory."
        )
    if not workspace_dependencies:
        raise ValueError("The successful-only WebKit snapshot has no workspace compiler dependencies.")

    workspace_dependency_names = sorted(
        path.relative_to(root).as_posix() for path in workspace_dependencies
    )
    tracked_paths, changed_tracked_paths = workspace_git_paths(root)
    workspace_paths_to_fingerprint = [
        path for path in workspace_dependencies
        if (
            path.relative_to(root).as_posix() not in tracked_paths
            or path.relative_to(root).as_posix() in changed_tracked_paths
        )
    ]
    workspace_hashes = fingerprint_paths(workspace_paths_to_fingerprint)
    external_hashes = fingerprint_paths(external_dependencies)
    if len(workspace_hashes) != len(workspace_paths_to_fingerprint):
        raise ValueError("One or more generated/modified workspace compiler dependencies could not be fingerprinted.")
    if len(external_hashes) != len(external_dependencies):
        raise ValueError("One or more external compiler dependencies could not be fingerprinted.")
    print(
        "Workspace compiler inputs fingerprinted individually: "
        f"{len(workspace_hashes)}/{len(workspace_dependencies)} "
        "(unchanged tracked files are covered by Git tree IDs)."
    )

    baseline_file = build / ".wkc-cache-base-sha"
    if not baseline_file.is_file() or not baseline_file.read_text(encoding="utf-8").strip():
        raise ValueError("The successful WKC source baseline was not recorded.")

    plan = {
        "schema_version": SCHEMA_VERSION,
        "state": "unchanged",
        "signature": compute_signature(root, build),
        "cache_manifest_sha256": sha256_file(snapshot_manifest_path),
        "object_outputs": object_outputs,
        "all_cached_objects": object_names,
        "object_artifact_hashes": object_hashes,
        "workspace_dependencies": workspace_dependency_names,
        "workspace_fingerprints": {
            pathlib.Path(name).relative_to(root).as_posix(): digest
            for name, digest in workspace_hashes.items()
        },
        "external_fingerprints": external_hashes,
    }

    output_dir.mkdir(parents=True, exist_ok=True)
    destination = output_dir / "plan.json"
    temporary = destination.with_name(destination.name + ".tmp")
    temporary.write_text(json.dumps(plan, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    os.replace(temporary, destination)
    print(
        f"Preflight plan verified against {len(object_names)} objects in the successful-only snapshot "
        f"({len(object_outputs)} WKC bootstrap objects)."
    )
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
    finalize_parser.add_argument("--cache-snapshot", required=True)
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
        finalize_plan(
            root,
            build,
            pathlib.Path(args.object_manifest),
            pathlib.Path(args.cache_snapshot),
            pathlib.Path(args.output_dir),
        )
        print("Saved a reusable preflight result from the exact successful-only cache snapshot.")
    except Exception as error:
        print(f"::warning::Could not save a reusable preflight result: {error}")
        return 0
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
