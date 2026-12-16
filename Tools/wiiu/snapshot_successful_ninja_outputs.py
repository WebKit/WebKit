#!/usr/bin/env python3
"""Collect successful Ninja outputs into a new cache snapshot.

The snapshot collector inspects the Ninja graph, success log, failed edges,
and dry-run dirty state, then copies only eligible outputs and required build
metadata into a NEW staging directory without modifying the active build tree.
The separate restamp mode advances timestamps only for restored successful
objects whose recorded source and dependency contents still match.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path


def workspace_path(value: str, workspace: Path) -> Path:
    path = Path(value)
    if not path.is_absolute():
        path = workspace / path
    return Path(os.path.abspath(path))


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", default="build", help="Active Ninja build directory (source)")
    parser.add_argument("--destination", help="New cache snapshot directory")
    parser.add_argument(
        "--previous-cache",
        help="Previously restored successful-output cache; unchanged successful objects are carried forward from it",
    )
    parser.add_argument(
        "--manifest-only",
        action="store_true",
        help="validate outputs and write --object-manifest without copying a cache snapshot",
    )
    parser.add_argument("--log", help="Ninja output log containing FAILED lines")
    parser.add_argument(
        "--require-failures",
        action="store_true",
        help="fail rather than create a snapshot if no FAILED Ninja edges are found",
    )
    parser.add_argument(
        "--object-manifest",
        help="write successful, clean WebKitWKC object paths relative to the build directory",
    )
    parser.add_argument(
        "--trusted-object-manifest",
        help="bootstrap WKC object inventory; full-profile Ninja success and dirtiness still decide which outputs are reusable",
    )
    parser.add_argument(
        "--require-no-cmake-regeneration",
        action="store_true",
        help="fail the cache snapshot if Ninja still schedules CMake regeneration after explicit full-profile configure",
    )
    parser.add_argument(
        "--align-unchanged-dependency-mtimes",
        action="store_true",
        help="backdate content-identical inputs without touching cached objects or invalidating Ninja's deps log",
    )
    args = parser.parse_args()
    if args.align_unchanged_dependency_mtimes:
        if not args.previous_cache:
            parser.error("--align-unchanged-dependency-mtimes requires --previous-cache")
        if args.destination or args.manifest_only or args.object_manifest or args.trusted_object_manifest:
            parser.error("--align-unchanged-dependency-mtimes cannot be combined with snapshot/manifest output options")
    else:
        if not args.log:
            parser.error("--log is required when collecting a cache snapshot")
        if not args.manifest_only and not args.destination:
            parser.error("--destination is required unless --manifest-only is used")
        if args.manifest_only and not args.object_manifest:
            parser.error("--manifest-only requires --object-manifest")
    return args


def target_path(value: str, build_dir: Path) -> Path:
    path = Path(value)
    if not path.is_absolute():
        path = build_dir / path
    return Path(os.path.abspath(path))


def read_successful_outputs(build_dir: Path) -> set[Path]:
    ninja_log = build_dir / ".ninja_log"
    if not ninja_log.is_file():
        raise ValueError(f"Ninja success log is missing: {ninja_log}")

    successful: set[Path] = set()
    with ninja_log.open("r", encoding="utf-8", errors="replace") as log:
        for line_number, raw_line in enumerate(log, 1):
            line = raw_line.rstrip("\r\n")
            if not line or line.startswith("#"):
                continue

            fields = line.split("\t")
            # Ninja build log v5/v6: start, end, restat_mtime, output, command hash.
            if len(fields) < 5:
                raise ValueError(f"Malformed .ninja_log entry at line {line_number}")

            output = target_path(fields[3], build_dir)
            try:
                output.relative_to(build_dir)
            except ValueError:
                # Outputs outside the cached build directory are not copied.
                continue
            successful.add(output)

    return successful


def read_target_object_outputs(
    build_dir: Path,
    workspace: Path,
    target: str = "WebKitWKC",
) -> set[Path]:
    """Read the compiler object outputs belonging to one CMake/Ninja target.

    compile_commands.json is the authoritative source inventory for C++ object
    outputs. Do not infer this inventory from "ninja -t targets all": that
    listing can omit object outputs created through CMake's target graph.
    """
    compile_commands = build_dir / "compile_commands.json"
    if not compile_commands.is_file():
        raise ValueError(f"Compile commands database is missing: {compile_commands}")

    try:
        entries = json.loads(compile_commands.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise ValueError(f"Could not read compile commands database: {error}") from error
    if not isinstance(entries, list):
        raise ValueError("Compile commands database must contain a JSON array.")

    target_marker = f"CMakeFiles/{target}.dir"
    outputs: set[Path] = set()
    for entry in entries:
        if not isinstance(entry, dict):
            continue

        raw_arguments = entry.get("arguments")
        if isinstance(raw_arguments, list):
            arguments = [str(value) for value in raw_arguments]
        else:
            command = entry.get("command")
            if not isinstance(command, str):
                continue
            try:
                arguments = shlex.split(command)
            except ValueError as error:
                raise ValueError(f"Could not parse a compile command: {error}") from error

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

        directory_value = entry.get("directory") or str(workspace)
        directory = Path(directory_value)
        if not directory.is_absolute():
            directory = workspace / directory
        output = Path(output_value)
        if not output.is_absolute():
            output = directory / output
        output = Path(os.path.abspath(output))

        try:
            relative = output.relative_to(build_dir)
        except ValueError:
            continue
        if output.suffix not in (".obj", ".o"):
            continue
        if target_marker not in relative.as_posix():
            continue
        outputs.add(output)

    if not outputs:
        raise ValueError(
            f"No compiler object outputs for target {target!r} were found in {compile_commands}."
        )
    return outputs


def read_target_pending_objects(
    build_dir: Path,
    workspace: Path,
    target_objects: set[Path],
    target: str = "WebKitWKC",
    require_no_cmake_regeneration: bool = False,
) -> set[Path]:
    """Return object outputs the actual target dry-run says it will rebuild."""
    command = ["ninja", "-C", str(build_dir), "-n", "-d", "explain", target]
    result = subprocess.run(command, cwd=workspace, text=True, capture_output=True)
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise ValueError(f"Could not inspect pending outputs for Ninja target {target}: {detail}")

    combined_output = result.stdout + "\n" + result.stderr
    if require_no_cmake_regeneration and re.search(
        r"(?:Re-running CMake|RERUN_CMAKE|cmake_check_build_system)",
        combined_output,
        re.IGNORECASE,
    ):
        raise ValueError(
            "CMake regeneration is still scheduled after the explicit configure; "
            "the target dry-run cannot be used as a cache audit."
        )

    pending: set[Path] = set()
    object_pattern = re.compile(r"Building (?:C|CXX) object (.+?\.(?:obj|o))(?:\s|$)")
    for line in combined_output.splitlines():
        match = object_pattern.search(line)
        if not match:
            continue
        output = target_path(match.group(1), build_dir)
        if output in target_objects:
            pending.add(output)
    return pending


def verified_target_objects(
    target_objects: set[Path],
    successful_outputs: set[Path],
    pending_outputs: set[Path],
    failed_outputs: set[Path] | None = None,
) -> set[Path]:
    """Return only existing target objects Ninja has successfully built and will skip."""
    failed_outputs = failed_outputs or set()
    return {
        path for path in target_objects
        if path.is_file()
        and path in successful_outputs
        and path not in pending_outputs
        and path not in failed_outputs
    }


def read_graph_outputs(build_dir: Path, workspace: Path) -> set[Path]:
    command = ["ninja", "-C", str(build_dir), "-t", "targets", "all"]
    result = subprocess.run(command, cwd=workspace, text=True, capture_output=True)
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise ValueError(f"Could not enumerate Ninja build outputs: {detail}")

    outputs: set[Path] = set()
    for line in result.stdout.splitlines():
        if ": " not in line:
            continue
        name = line.split(": ", 1)[0]
        output = target_path(name, build_dir)
        try:
            output.relative_to(build_dir)
        except ValueError:
            continue
        outputs.add(output)

    if not outputs:
        raise ValueError("Ninja reported no build-graph outputs; refusing to create a cache snapshot.")
    return outputs


def read_dirty_outputs(
    build_dir: Path,
    workspace: Path,
    targets: set[Path] | None = None,
) -> set[Path]:
    # Ninja's dry run identifies targets that are missing, out of date, or have
    # changed commands. It does not execute compiler or generator commands.
    # The full-engine snapshot supplies only non-WKC object targets here, because
    # the WKC cache was already validated before the full build started.
    command = ["ninja", "-C", str(build_dir), "-n", "-d", "explain"]
    if targets is not None:
        if not targets:
            return set()
        for target in sorted(targets):
            try:
                relative_target = target.relative_to(build_dir)
            except ValueError as error:
                raise ValueError(f"Dirty-check target is outside the build directory: {target}") from error
            command.append(relative_target.as_posix())
    result = subprocess.run(command, cwd=workspace, text=True, capture_output=True)
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise ValueError(f"Could not identify unbuilt/dirty Ninja outputs: {detail}")

    dirty: set[Path] = set()
    patterns = (
        # Ninja can report a source-tree phony dependency without an "output "
        # prefix, e.g. "/workspace/Source/.../StyleTextEdge.h of phony edge
        # with no inputs is dirty". Strip the explanatory suffix before
        # resolving the path so it is not mistaken for a build output.
        ("", " of phony edge with no inputs doesn't exist"),
        ("", " of phony edge with no inputs is dirty"),
        ("output ", " of phony edge with no inputs doesn't exist"),
        ("output ", " of phony edge with no inputs is dirty"),
        ("output ", " doesn't exist"),
        ("output ", " older than most recent input "),
        ("output ", " is dirty"),
        # Ninja can also report generated force targets as a bare path:
        # "ninja explain: /.../VerifyGlobs.cmake_force is dirty".
        # Keep this after the prefixed form and validate the resolved path
        # against build_dir below before excluding it from the cache.
        ("", " is dirty"),
        ("command line changed for ", ""),
        ("deps for ", " are missing"),
        ("deps for ", " are out of date"),
    )

    for raw_line in result.stderr.splitlines():
        line = raw_line.strip()
        if not line.startswith("ninja explain: "):
            continue
        message = line[len("ninja explain: "):]
        matched = False
        for prefix, suffix in patterns:
            if message.startswith(prefix) and (not suffix or suffix in message):
                target = message[len(prefix):]
                if suffix:
                    target = target.split(suffix, 1)[0]
                output = target_path(target, build_dir)
                try:
                    output.relative_to(build_dir)
                except ValueError:
                    # The snapshot contains build-directory outputs only. Ninja may
                    # also explain why a source-tree input is dirty (including
                    # generated/phony headers), but those paths are dependencies,
                    # never cache outputs. Their dependent build outputs are reported
                    # separately and are the only paths that belong in this set.
                    if output.is_relative_to(workspace):
                        matched = True
                        break
                    raise ValueError(
                        f"Ninja reported a dirty output outside the workspace: {target}"
                    )
                dirty.add(output)
                matched = True
                break
        if not matched:
            raise ValueError(
                f"Unrecognized Ninja dirty-target explanation; refusing to cache an uncertain build tree: {message}"
            )

    return dirty


def read_failed_outputs(log_path: Path, workspace: Path, build_dir: Path) -> tuple[set[Path], int]:
    failed: set[Path] = set()
    edge_count = 0

    if not log_path.is_file():
        return failed, edge_count

    with log_path.open("r", encoding="utf-8", errors="replace") as log:
        for raw_line in log:
            line = raw_line.lstrip()
            if not line.startswith("FAILED:"):
                continue

            edge_count += 1
            target_text = line[len("FAILED:") :].strip()
            if not target_text:
                raise ValueError("A FAILED Ninja edge has no listed outputs.")

            try:
                targets = shlex.split(target_text)
            except ValueError as error:
                raise ValueError(f"Could not parse failed Ninja outputs: {error}") from error

            for target in targets:
                output = target_path(target, build_dir)
                try:
                    output.relative_to(build_dir)
                except ValueError as error:
                    raise ValueError(
                        f"Refusing to filter a failed output outside the build directory: {target}"
                    ) from error
                failed.add(output)

    return failed, edge_count


def copy_snapshot(
    source: Path,
    destination: Path,
    graph_outputs: set[Path],
    successful_outputs: set[Path],
    failed_outputs: set[Path],
    dirty_outputs: set[Path],
    trusted_outputs: set[Path],
    preserved_previous_outputs: set[Path],
) -> tuple[int, int, int, int, int]:
    copied_files = 0
    skipped_unbuilt = 0
    skipped_failed = 0
    skipped_dirty = 0
    skipped_stale_compiler_outputs = 0
    destination.mkdir(parents=False, exist_ok=False)

    for current_root, directory_names, file_names in os.walk(source, topdown=True, followlinks=False):
        current = Path(current_root)
        relative_dir = current.relative_to(source)
        destination_root = destination / relative_dir
        destination_root.mkdir(parents=True, exist_ok=True)

        kept_directories: list[str] = []
        for name in directory_names:
            source_item = current / name
            destination_item = destination / source_item.relative_to(source)
            if source_item.is_symlink():
                os.symlink(os.readlink(source_item), destination_item, target_is_directory=True)
            else:
                destination_item.mkdir(parents=True, exist_ok=True)
                kept_directories.append(name)
        directory_names[:] = kept_directories

        for name in file_names:
            source_item = current / name
            destination_item = destination / source_item.relative_to(source)

            # Manifests are written into the new snapshot from external state;
            # never copy stale in-build copies into the collector output.
            if source_item in {
                source / ".wkc-bootstrap-objects",
                source / ".wkc-cache-manifest.json",
            }:
                continue

            # If an unchanged successful object must be carried forward, use
            # its verified bytes from the prior cache, not a possibly dirtied
            # or partially rewritten file in the active build directory.
            if source_item in preserved_previous_outputs:
                continue
            if source_item.name.endswith((".obj.d", ".o.d")):
                paired_object = source_item.with_name(source_item.name[:-2])
                if paired_object in preserved_previous_outputs:
                    continue

            # These WKC outputs came from the separately saved and validated
            # bootstrap cache. Carry them into the cumulative full-engine cache
            # verbatim; do not recheck their Ninja success/dirty/failure state.
            if source_item in trusted_outputs:
                if source_item.is_symlink():
                    os.symlink(os.readlink(source_item), destination_item)
                else:
                    shutil.copy2(source_item, destination_item)
                copied_files += 1
                continue

            in_cmake_target_directory = (
                "CMakeFiles" in source_item.parts
                and any(part.endswith(".dir") for part in source_item.parts)
            )
            if in_cmake_target_directory and source_item.name.endswith((".obj", ".o")):
                if source_item not in graph_outputs:
                    skipped_stale_compiler_outputs += 1
                    continue
            if in_cmake_target_directory and source_item.name.endswith((".obj.d", ".o.d")):
                object_output = source_item.with_name(source_item.name[:-2])
                if object_output not in graph_outputs:
                    skipped_stale_compiler_outputs += 1
                    continue

            if source_item in graph_outputs:
                if source_item in failed_outputs:
                    skipped_failed += 1
                    continue
                if source_item in dirty_outputs:
                    skipped_dirty += 1
                    continue
                if source_item not in successful_outputs:
                    skipped_unbuilt += 1
                    continue

            if source_item.is_symlink():
                os.symlink(os.readlink(source_item), destination_item)
            else:
                shutil.copy2(source_item, destination_item)
            copied_files += 1

    return copied_files, skipped_unbuilt, skipped_failed, skipped_dirty, skipped_stale_compiler_outputs



def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as file:
        for block in iter(lambda: file.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def read_ninja_dependency_database(build_dir: Path, workspace: Path) -> dict[Path, set[Path]]:
    """Read compiler dependencies retained by Ninja when it removes GCC depfiles."""
    result = subprocess.run(
        ["ninja", "-C", str(build_dir), "-t", "deps"],
        cwd=workspace,
        text=True,
        capture_output=True,
        check=False,
    )
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        print(f"::warning::Could not read Ninja's dependency database: {detail}")
        return {}

    dependencies: dict[Path, set[Path]] = {}
    current_output: Path | None = None
    for line in result.stdout.splitlines():
        if not line:
            current_output = None
            continue
        if not line[0].isspace():
            marker = ": #deps "
            if marker not in line:
                current_output = None
                continue
            raw_output = line.split(marker, 1)[0]
            current_output = target_path(raw_output, build_dir)
            dependencies.setdefault(current_output, set())
            continue

        if current_output is None:
            continue
        raw_dependency = line.strip()
        if not raw_dependency:
            continue
        dependency = Path(raw_dependency)
        if not dependency.is_absolute():
            dependency = build_dir / dependency
        dependencies[current_output].add(dependency.resolve())

    return dependencies


def read_object_inventory(build_dir: Path, workspace: Path) -> dict[Path, dict]:
    """Map compiler outputs to sources and dependencies from depfiles or Ninja's deps log."""
    compile_commands = build_dir / "compile_commands.json"
    if not compile_commands.is_file():
        return {}

    try:
        entries = json.loads(compile_commands.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return {}

    # Ninja consumes GCC .d files after importing them into .ninja_deps. On a
    # restored cache the sidecar is commonly absent, so read the persisted deps
    # database rather than silently reducing every object to its source file.
    ninja_dependencies = read_ninja_dependency_database(build_dir, workspace)
    inventory: dict[Path, dict] = {}
    hash_cache: dict[Path, str] = {}

    def digest_if_present(path: Path) -> str | None:
        try:
            if not path.is_relative_to(workspace) or not path.is_file():
                return None
            if path not in hash_cache:
                hash_cache[path] = sha256_file(path)
            return hash_cache[path]
        except OSError:
            return None

    for entry in entries:
        arguments = entry.get("arguments")
        if arguments is None:
            try:
                arguments = shlex.split(entry["command"])
            except (KeyError, ValueError):
                continue

        directory = Path(entry.get("directory", workspace)).resolve()
        source = Path(entry["file"])
        if not source.is_absolute():
            source = directory / source
        source = source.resolve()

        output = None
        depfile = None
        for index, argument in enumerate(arguments):
            if argument in ("-o", "-MF") and index + 1 < len(arguments):
                value = Path(arguments[index + 1])
                if not value.is_absolute():
                    value = directory / value
                if argument == "-o":
                    output = value.resolve()
                else:
                    depfile = value.resolve()

        if output is None or output.suffix not in (".obj", ".o"):
            continue

        dependencies = {source}
        depfile_complete = False
        if depfile is not None and depfile.is_file():
            try:
                contents = depfile.read_text(encoding="utf-8", errors="replace")
                contents = re.sub(r"\\\r?\n", " ", contents)
                _, separator, prerequisites = contents.partition(":")
                if separator:
                    for dependency in shlex.split(prerequisites):
                        path = Path(dependency)
                        if not path.is_absolute():
                            path = directory / path
                        dependencies.add(path.resolve())
                    depfile_complete = True
            except (OSError, ValueError):
                pass

        if not depfile_complete and output in ninja_dependencies:
            dependencies.update(ninja_dependencies[output])
            depfile_complete = True

        input_hashes = {}
        workspace_dependencies = set()
        for dependency in sorted(dependencies):
            if dependency.is_relative_to(workspace):
                relative_dependency = dependency.relative_to(workspace).as_posix()
                workspace_dependencies.add(relative_dependency)
                digest = digest_if_present(dependency)
                if digest is not None:
                    input_hashes[relative_dependency] = digest

        source_relative = (
            source.relative_to(workspace).as_posix()
            if source.is_relative_to(workspace) else str(source)
        )
        inventory[output] = {
            "source": source_relative,
            "input_hashes": input_hashes,
            "workspace_dependencies": sorted(workspace_dependencies),
            "dependency_complete": depfile_complete,
            "source_sha256": input_hashes.get(source_relative),
        }

    return inventory


def read_git_renames(workspace: Path, previous_revision: str | None, current_revision: str) -> dict[str, str]:
    """Return old-source -> new-source paths for tracked renames since the last saved cache."""
    if not previous_revision or previous_revision == current_revision:
        return {}

    has_revision = subprocess.run(
        ["git", "cat-file", "-e", f"{previous_revision}^{{commit}}"],
        cwd=workspace, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False,
    ).returncode == 0
    if not has_revision:
        ref = os.environ.get("GITHUB_REF")
        if ref:
            print(
                f"Previous cache revision {previous_revision} is outside the shallow checkout; "
                "fetching branch history before checking renames."
            )
            subprocess.run(
                ["git", "fetch", "--no-tags", "--no-recurse-submodules", "--deepen=100", "origin", ref],
                cwd=workspace, text=True, capture_output=True, check=False,
            )
            has_revision = subprocess.run(
                ["git", "cat-file", "-e", f"{previous_revision}^{{commit}}"],
                cwd=workspace, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False,
            ).returncode == 0
    if not has_revision:
        print(
            "::warning::Previous cache revision is unavailable even after fetching history; "
            "old cache files will be retained unless their content can be proven changed."
        )
        return {}

    result = subprocess.run(
        [
            "git", "diff", "--name-status", "-z", "--find-renames=20%",
            previous_revision, current_revision,
        ],
        cwd=workspace, text=True, capture_output=True, check=False,
    )
    if result.returncode:
        print(
            "::warning::Could not inspect Git rename history for the previous cache; "
            "unchanged cached outputs will be preserved rather than guessed as renamed."
        )
        return {}

    fields = result.stdout.split("\0")
    renames = {}
    index = 0
    while index < len(fields):
        status = fields[index]
        index += 1
        if not status:
            continue
        if status.startswith(("R", "C")) and index + 1 < len(fields):
            old_path, new_path = fields[index], fields[index + 1]
            index += 2
            if old_path and new_path and status.startswith("R"):
                renames[old_path] = new_path
        else:
            index += 1
    return renames


def previous_object_policy(
    build_dir: Path,
    workspace: Path,
    previous_cache: Path | None,
    current_saved_outputs: set[Path],
    inventory: dict[Path, dict],
    pending_target_objects: set[Path] | None = None,
) -> tuple[dict[Path, dict], dict, list[dict], list[str]]:
    """Preserve old successful objects unless the target says they need rebuilding."""
    pending_target_objects = pending_target_objects or set()
    empty = ({}, {}, [], [])
    if previous_cache is None:
        return empty

    manifest_path = previous_cache / ".wkc-cache-manifest.json"
    if not manifest_path.is_file():
        print(
            "No prior content manifest found; reconstructing a conservative baseline "
            "from the old cache and its compiler depfiles. Unknown files will be retained."
        )
        previous_manifest = read_legacy_cache_manifest(previous_cache, workspace)
    else:
        try:
            previous_manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as error:
            raise ValueError(f"Could not read previous cache content manifest: {error}") from error

    previous_files = previous_manifest.get("files")
    if not isinstance(previous_files, dict):
        # Backward compatibility with the first content-tracked manifest,
        # which recorded object outputs only.
        previous_files = previous_manifest.get("objects", {})
    if not isinstance(previous_files, dict):
        raise ValueError("Previous cache content manifest has an invalid files map.")

    current_revision_result = subprocess.run(
        ["git", "rev-parse", "HEAD"], cwd=workspace,
        text=True, capture_output=True, check=False,
    )
    current_revision = current_revision_result.stdout.strip() if current_revision_result.returncode == 0 else ""
    previous_revision = previous_manifest.get("source_revision")
    renames = read_git_renames(workspace, previous_revision, current_revision)

    source_to_output = {}
    source_hash_to_paths: dict[str, list[str]] = {}
    for output, metadata in inventory.items():
        source_to_output.setdefault(metadata.get("source"), output)
        if metadata.get("source_sha256"):
            source_hash_to_paths.setdefault(metadata["source_sha256"], []).append(metadata.get("source"))

    # A byte-identical source whose path changed is an unambiguous rename even
    # when Git history was too shallow to return a rename record.
    known_old_sources = {
        record.get("source"): record.get("source_sha256")
        for record in previous_files.values()
        if record.get("source") and record.get("source_sha256")
    }
    for old_source, old_hash in known_old_sources.items():
        if old_source not in renames and not (workspace / old_source).is_file():
            candidates = sorted(set(source_hash_to_paths.get(old_hash, [])) - {old_source})
            if len(candidates) == 1:
                renames[old_source] = candidates[0]

    preserved: dict[Path, dict] = {}
    changes = {"code_changed": [], "renamed": [], "replaced_content": [], "target_pending": []}
    rename_events: list[dict] = []
    code_changed_paths: list[str] = []

    for relative_output, record in previous_files.items():
        old_output = (build_dir / relative_output).resolve()
        is_object = record.get("kind") == "object" or Path(relative_output).suffix in (".obj", ".o")
        if is_object and old_output in pending_target_objects:
            changes["target_pending"].append(relative_output)
            print(
                f"Cached object is still pending in the WebKitWKC target: {relative_output}; "
                "the stale cached copy will not be carried forward."
            )
            continue
        old_source = record.get("source")
        new_source = renames.get(old_source) if is_object and old_source else None

        if new_source:
            new_output = source_to_output.get(new_source)
            event = {
                "old_source": old_source,
                "new_source": new_source,
                "old_output": relative_output,
                "new_output": (
                    new_output.relative_to(build_dir).as_posix()
                    if new_output is not None and new_output.is_relative_to(build_dir)
                    else None
                ),
            }
            rename_events.append(event)
            changes["renamed"].append(relative_output)
            print(
                f"Cache rename detected: {old_source} -> {new_source}; "
                f"old object {relative_output} will not be carried into the new snapshot."
            )
            continue

        old_cache_file = previous_cache / relative_output
        previous_artifact_hash = record.get("artifact_sha256")

        # Non-object Ninja outputs (archives and generated build products) do
        # not have compiler depfiles. Compare their saved bytes directly: if
        # they are unchanged, carry the last successful copy forward; if their
        # bytes changed, the prior version is eligible for replacement.
        if not is_object:
            active_output = build_dir / relative_output
            if old_output in current_saved_outputs:
                if old_cache_file.is_file() and previous_artifact_hash and active_output.is_file():
                    try:
                        if sha256_file(active_output) != previous_artifact_hash:
                            changes["replaced_content"].append(relative_output)
                            print(
                                f"Saved build output bytes changed: {relative_output}; "
                                "the newly successful output replaces the previous cached version."
                            )
                    except OSError:
                        pass
                continue
            if active_output.is_file() and previous_artifact_hash:
                try:
                    if sha256_file(active_output) != previous_artifact_hash:
                        changes["code_changed"].append(relative_output)
                        print(
                            f"Saved build output content changed: {relative_output}; "
                            "the prior version will not be carried into the new snapshot."
                        )
                        continue
                except OSError:
                    pass
            if not old_cache_file.is_file() or not previous_artifact_hash:
                continue
            try:
                if sha256_file(old_cache_file) != previous_artifact_hash:
                    print(f"::warning::Prior cached output hash mismatch; not carrying forward {relative_output}.")
                    continue
            except OSError:
                continue
            preserved[old_output] = record
            continue

        old_inputs = record.get("input_hashes") or {}
        current_metadata = inventory.get(old_output)
        code_changed = False

        if current_metadata is not None and old_inputs:
            # Compare complete dependency inventories only when both manifests
            # have them. If either side lacks a depfile, fall back to the source
            # file's own bytes rather than interpreting missing header data as
            # proof that the code changed.
            if record.get("dependency_complete") and current_metadata.get("dependency_complete"):
                code_changed = current_metadata.get("input_hashes", {}) != old_inputs
            else:
                # When either dependency scan is incomplete, compare every input
                # recorded previously against its current on-disk bytes. This
                # still catches modified headers; a source hash check catches
                # newly added include dependencies.
                for relative_input, previous_hash in old_inputs.items():
                    current_input = workspace / relative_input
                    try:
                        if not current_input.is_file() or sha256_file(current_input) != previous_hash:
                            code_changed = True
                            break
                    except OSError:
                        code_changed = True
                        break
                old_source_hash = record.get("source_sha256")
                new_source_hash = current_metadata.get("source_sha256")
                if old_source_hash and new_source_hash and old_source_hash != new_source_hash:
                    code_changed = True
        elif old_inputs:
            # The object is no longer in the current compile database. Test the old
            # dependencies directly; missing/changed source or header bytes permit retirement.
            for relative_input, previous_hash in old_inputs.items():
                current_input = workspace / relative_input
                try:
                    if not current_input.is_file() or sha256_file(current_input) != previous_hash:
                        code_changed = True
                        break
                except OSError:
                    code_changed = True
                    break

        if not code_changed and not old_inputs and old_cache_file.is_file() and previous_artifact_hash:
            # Old manifests without dependency inventories are handled conservatively.
            # Only a direct saved-file content change authorizes replacement.
            try:
                current_hash = sha256_file(old_cache_file)
                code_changed = current_hash != previous_artifact_hash
            except OSError:
                code_changed = False

        if code_changed:
            changes["code_changed"].append(relative_output)
            code_changed_paths.append(relative_output)
            print(
                f"Cached object content/code inputs changed: {relative_output}; "
                "the prior object will be replaced only by a newly successful output."
            )
            continue

        if old_output in current_saved_outputs:
            # The active output has a successful, clean Ninja record. Compare its
            # actual bytes with the previously saved artifact so rebuilt object
            # content is explicitly recognized as a permitted replacement.
            if old_cache_file.is_file() and previous_artifact_hash:
                try:
                    active_output = build_dir / relative_output
                    if active_output.is_file() and sha256_file(active_output) != previous_artifact_hash:
                        changes["replaced_content"].append(relative_output)
                        print(
                            f"Saved object bytes changed: {relative_output}; "
                            "the new successful object replaces the previous cached version."
                        )
                except OSError:
                    pass
            continue

        if not old_cache_file.is_file() or not previous_artifact_hash:
            # No verified previous bytes to carry forward. Do not invent a cache entry.
            continue
        try:
            if sha256_file(old_cache_file) != previous_artifact_hash:
                # The restored snapshot itself no longer matches its manifest.
                # Preserve safety by refusing to carry forward an unverified object.
                print(f"::warning::Prior cached object hash mismatch; not carrying forward {relative_output}.")
                continue
        except OSError:
            continue

        preserved[old_output] = record

    changes["replaced_content"] = sorted(set(changes["replaced_content"]))
    return preserved, changes, rename_events, code_changed_paths


def copy_preserved_previous_objects(
    previous_cache: Path | None,
    destination: Path,
    build_dir: Path,
    preserved: dict[Path, dict],
) -> dict[str, dict]:
    """Copy byte-verified previous successful build outputs that were not invalidated."""
    records = {}
    if previous_cache is None:
        return records

    for output, record in sorted(preserved.items()):
        relative = output.relative_to(build_dir)
        source = previous_cache / relative
        target = destination / relative
        if not source.is_file():
            continue
        target.parent.mkdir(parents=True, exist_ok=True)
        if target.exists() or target.is_symlink():
            raise ValueError(f"Refusing to overwrite newly collected output while carrying prior object: {relative}")
        shutil.copy2(source, target)

        if output.suffix in (".obj", ".o"):
            sidecar_source = Path(str(source) + ".d")
            sidecar_target = Path(str(target) + ".d")
            if sidecar_source.is_file() and not sidecar_target.exists():
                sidecar_target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(sidecar_source, sidecar_target)

        updated = dict(record)
        updated["carried_forward"] = True
        records[relative.as_posix()] = updated

    return records



def read_legacy_cache_manifest(previous_cache: Path, workspace: Path) -> dict:
    """Build a conservative manifest for an older cache that predates SHA metadata."""
    records: dict[str, dict] = {}
    hash_cache: dict[Path, str] = {}

    def digest(path: Path) -> str | None:
        try:
            if not path.is_file():
                return None
            if path not in hash_cache:
                hash_cache[path] = sha256_file(path)
            return hash_cache[path]
        except OSError:
            return None

    for cached in previous_cache.rglob("*"):
        if not cached.is_file() or cached.name.endswith((".obj.d", ".o.d")):
            continue
        relative = cached.relative_to(previous_cache).as_posix()
        is_object = cached.suffix in (".obj", ".o")
        metadata = {
            "kind": "object" if is_object else "artifact",
            "source": None,
            "input_hashes": {},
            "dependency_complete": False,
            "source_sha256": None,
            "artifact_sha256": digest(cached),
            "carried_forward": True,
        }

        if is_object:
            depfile = Path(str(cached) + ".d")
            if depfile.is_file():
                try:
                    contents = depfile.read_text(encoding="utf-8", errors="replace")
                    contents = re.sub(r"\\\r?\n", " ", contents)
                    _, separator, prerequisites = contents.partition(":")
                    if separator:
                        dependencies = []
                        for dependency in shlex.split(prerequisites):
                            path = Path(dependency)
                            if not path.is_absolute():
                                path = workspace / path
                            path = path.resolve()
                            if path.is_relative_to(workspace) and path.is_file():
                                dependencies.append(path)
                                file_hash = digest(path)
                                if file_hash is not None:
                                    metadata["input_hashes"][path.relative_to(workspace).as_posix()] = file_hash
                        source_candidates = [
                            path for path in dependencies
                            if path.suffix.lower() in {".c", ".cc", ".cpp", ".cxx"}
                        ]
                        if source_candidates:
                            source = source_candidates[0]
                            metadata["source"] = source.relative_to(workspace).as_posix()
                            metadata["source_sha256"] = digest(source)
                            metadata["dependency_complete"] = True
                except (OSError, ValueError):
                    pass

        records[relative] = metadata

    return {
        "schema_version": 0,
        "source_revision": (
            (previous_cache / ".wkc-cache-base-sha").read_text(encoding="utf-8").strip()
            if (previous_cache / ".wkc-cache-base-sha").is_file() else None
        ),
        "files": records,
        "objects": {
            path: record for path, record in records.items()
            if record.get("kind") == "object"
        },
    }


def copy_untracked_previous_cache_files(
    previous_cache: Path | None,
    destination: Path,
    retired_outputs: set[str],
    known_records: dict[str, dict],
) -> dict[str, dict]:
    """Carry forward untracked old files unless a recorded code change/rename permits retirement."""
    carried: dict[str, dict] = {}
    if previous_cache is None:
        return carried

    for current_root, directory_names, file_names in os.walk(previous_cache, topdown=True, followlinks=False):
        current = Path(current_root)
        for dirname in list(directory_names):
            source_dir = current / dirname
            if source_dir.is_symlink():
                relative_dir = source_dir.relative_to(previous_cache).as_posix()
                target_dir = destination / relative_dir
                if not target_dir.exists() and not target_dir.is_symlink():
                    target_dir.parent.mkdir(parents=True, exist_ok=True)
                    os.symlink(os.readlink(source_dir), target_dir, target_is_directory=True)
                directory_names.remove(dirname)

        for filename in file_names:
            source = current / filename
            relative = source.relative_to(previous_cache).as_posix()
            if relative in {".wkc-cache-manifest.json", ".wkc-bootstrap-objects"}:
                continue
            if relative in retired_outputs:
                continue
            if relative.endswith((".obj.d", ".o.d")):
                paired = relative[:-2]
                if paired in retired_outputs:
                    continue

            target = destination / relative
            if target.exists() or target.is_symlink():
                continue

            target.parent.mkdir(parents=True, exist_ok=True)
            if source.is_symlink():
                os.symlink(os.readlink(source), target)
            else:
                shutil.copy2(source, target)

            old_record = dict(known_records.get(relative, {}))
            old_record.setdefault(
                "kind", "object" if Path(relative).suffix in (".obj", ".o") else "artifact"
            )
            old_record.setdefault("source", None)
            old_record.setdefault("input_hashes", {})
            old_record.setdefault("dependency_complete", False)
            old_record.setdefault("source_sha256", None)
            old_record["artifact_sha256"] = sha256_file(target) if target.is_file() else None
            old_record["carried_forward"] = True
            carried[relative] = old_record

    return carried


def align_unchanged_cached_dependency_mtimes(
    build_dir: Path,
    workspace: Path,
    previous_cache: Path,
) -> tuple[int, int, int]:
    """Backdate only tracked inputs proven unchanged since the cached source revision.

    Ninja's GCC depfiles are ingested into .ninja_deps and then removed. Rebuild
    the dependency inventory from that database, compare every in-workspace
    dependency against Git history, and move only proven-unchanged inputs behind
    their cached object outputs. Never touch cached object timestamps.
    """
    manifest_path = previous_cache / ".wkc-cache-manifest.json"
    if not manifest_path.is_file():
        print(
            "No content manifest found in the restored full-profile cache; "
            "cached output timestamps will remain untouched."
        )
        return 0, 0, 0

    try:
        previous_manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise ValueError(f"Could not read restored cache content manifest: {error}") from error

    previous_files = previous_manifest.get("files")
    if not isinstance(previous_files, dict):
        previous_files = previous_manifest.get("objects", {})
    if not isinstance(previous_files, dict):
        raise ValueError("Restored cache content manifest has no valid files map.")

    previous_revision = previous_manifest.get("source_revision")
    current_revision_result = subprocess.run(
        ["git", "rev-parse", "HEAD"],
        cwd=workspace,
        text=True,
        capture_output=True,
        check=False,
    )
    current_revision = current_revision_result.stdout.strip()
    if current_revision_result.returncode or not previous_revision or not current_revision:
        object_count = sum(
            1 for path, record in previous_files.items()
            if record.get("kind") == "object" or Path(path).suffix in (".obj", ".o")
        )
        print(
            "::warning::Cannot prove cached dependencies against Git revisions; "
            "leaving all cached input timestamps unchanged."
        )
        return 0, 0, object_count

    previous_commit = subprocess.run(
        ["git", "cat-file", "-e", f"{previous_revision}^{{commit}}"],
        cwd=workspace,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        check=False,
    )
    if previous_commit.returncode:
        subprocess.run(
            ["git", "fetch", "--quiet", "--no-tags", "--depth=1", "origin", previous_revision],
            cwd=workspace,
            text=True,
            capture_output=True,
            check=False,
        )
        previous_commit = subprocess.run(
            ["git", "cat-file", "-e", f"{previous_revision}^{{commit}}"],
            cwd=workspace,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            check=False,
        )
    if previous_commit.returncode:
        object_count = sum(
            1 for path, record in previous_files.items()
            if record.get("kind") == "object" or Path(path).suffix in (".obj", ".o")
        )
        print(
            f"::warning::Cached source revision {previous_revision} is unavailable; "
            "leaving all cached input timestamps unchanged."
        )
        return 0, 0, object_count

    tracked_result = subprocess.run(
        ["git", "ls-files", "-z"],
        cwd=workspace,
        text=True,
        capture_output=True,
        check=False,
    )
    changed_result = subprocess.run(
        ["git", "diff", "--name-only", "-z", previous_revision, current_revision],
        cwd=workspace,
        text=True,
        capture_output=True,
        check=False,
    )
    if tracked_result.returncode or changed_result.returncode:
        detail = tracked_result.stderr.strip() or changed_result.stderr.strip()
        raise ValueError(f"Could not compare cached dependency paths with Git history: {detail}")

    tracked_paths = set(tracked_result.stdout.split("\0"))
    tracked_paths.discard("")
    changed_paths = set(changed_result.stdout.split("\0"))
    changed_paths.discard("")

    inventory = read_object_inventory(build_dir, workspace)
    unchanged_objects = 0
    changed = 0
    unverified = 0
    unsafe_inputs: set[str] = set()
    input_mtime_limits: dict[str, int] = {}

    for relative_output, record in previous_files.items():
        if record.get("kind") != "object" and Path(relative_output).suffix not in (".obj", ".o"):
            continue

        output = Path(os.path.abspath(build_dir / relative_output))
        current = inventory.get(output)
        if current is None or not output.is_file():
            continue

        previous_inputs = set((record.get("input_hashes") or {}).keys())
        current_inputs = set(current.get("workspace_dependencies") or ())
        all_inputs = previous_inputs | current_inputs
        previous_source = record.get("source")
        current_source = current.get("source")

        # An object without a complete Ninja/GCC dependency record cannot be
        # safely reused by timestamp alone. Missing or newly-added dependencies
        # are treated as unverified, not as proof that the source is unchanged.
        if not current.get("dependency_complete") or not current_inputs:
            unverified += 1
            unsafe_inputs.update(all_inputs)
            if previous_source:
                unsafe_inputs.add(previous_source)
            if current_source:
                unsafe_inputs.add(current_source)
            continue

        # Tracked inputs are safe only when the source revision proves they
        # did not change AND their cached/current content hashes agree. Generated
        # inputs are often intentionally untracked, so do not classify them as
        # changed merely because Git does not list them; require an exact hash
        # match against the previous cache manifest instead.
        previous_input_hashes = record.get("input_hashes") or {}
        current_input_hashes = current.get("input_hashes") or {}
        changed_inputs = set()
        for path in all_inputs:
            dependency_exists = (workspace / path).is_file()
            previous_hash = previous_input_hashes.get(path)
            current_hash = current_input_hashes.get(path)

            if path in tracked_paths:
                if path in changed_paths or not dependency_exists:
                    changed_inputs.add(path)
                    continue
            elif not dependency_exists:
                changed_inputs.add(path)
                continue

            # A dependency absent from either manifest, or whose bytes changed,
            # is not proven reusable regardless of whether Git tracks it.
            if (
                not previous_hash
                or not current_hash
                or previous_hash != current_hash
            ):
                changed_inputs.add(path)
        if previous_source and previous_source != current_source:
            changed_inputs.add(previous_source)
            if current_source:
                changed_inputs.add(current_source)

        previous_source_hash = record.get("source_sha256")
        current_source_hash = current.get("source_sha256")
        if (
            previous_source_hash and current_source_hash
            and previous_source_hash != current_source_hash
        ):
            changed_inputs.add(current_source or previous_source or "")

        if changed_inputs:
            changed += 1
            # Keep only the inputs that actually changed or could not be
            # verified newer. Other shared dependencies have already passed
            # their own Git and content-hash checks, so a changed object must
            # not prevent those unchanged inputs from being aligned for the
            # remaining reusable objects.
            unsafe_inputs.update(changed_inputs)
            continue

        output_mtime_ns = output.stat().st_mtime_ns
        if output_mtime_ns <= 1:
            unverified += 1
            unsafe_inputs.update(all_inputs)
            continue

        unchanged_objects += 1
        # Keep a small margin below the cached output. If multiple objects use
        # one header, use the oldest dependent output as that header's limit.
        safe_limit = output_mtime_ns - 1_000_000
        for relative_input in current_inputs:
            existing_limit = input_mtime_limits.get(relative_input)
            input_mtime_limits[relative_input] = (
                safe_limit if existing_limit is None else min(existing_limit, safe_limit)
            )

    aligned_inputs = 0
    for relative_input, target_mtime_ns in input_mtime_limits.items():
        if relative_input in unsafe_inputs:
            continue
        dependency = (workspace / relative_input).resolve()
        if not dependency.is_file() or dependency.is_relative_to(build_dir):
            continue
        try:
            stat = dependency.stat()
            if stat.st_mtime_ns > target_mtime_ns:
                os.utime(dependency, ns=(stat.st_atime_ns, target_mtime_ns))
                aligned_inputs += 1
        except OSError as error:
            print(f"::warning::Could not align unchanged dependency timestamp for {relative_input}: {error}")

    print(
        f"Left {unchanged_objects} unchanged successful cached WebKit objects untouched; "
        f"aligned {aligned_inputs} Git-verified source/dependency timestamps; "
        f"left {changed} changed and {unverified} unverified objects for Ninja."
    )
    return unchanged_objects, changed, unverified


def main() -> int:
    args = parse_args()
    workspace = Path.cwd().resolve()
    build_dir = workspace_path(args.build_dir, workspace)
    destination = workspace_path(args.destination, workspace) if args.destination else None
    log_path = workspace_path(args.log, workspace) if args.log else None
    manifest_path = workspace_path(args.object_manifest, workspace) if args.object_manifest else None
    trusted_manifest_path = (
        workspace_path(args.trusted_object_manifest, workspace)
        if args.trusted_object_manifest else None
    )

    try:
        build_dir.relative_to(workspace)
    except ValueError:
        print(f"Refusing build directory outside the workspace: {build_dir}", file=sys.stderr)
        return 2

    if destination is not None:
        try:
            destination.relative_to(workspace)
        except ValueError:
            print(f"Refusing cache destination outside the workspace: {destination}", file=sys.stderr)
            return 2

    if not build_dir.is_dir():
        print(f"Ninja build directory does not exist: {build_dir}", file=sys.stderr)
        return 2

    previous_cache = workspace_path(args.previous_cache, workspace) if args.previous_cache else None
    if previous_cache is not None:
        try:
            previous_cache.relative_to(workspace)
        except ValueError:
            print(f"Refusing previous cache outside the workspace: {previous_cache}", file=sys.stderr)
            return 2
        if previous_cache == build_dir or previous_cache.is_relative_to(build_dir) or build_dir.is_relative_to(previous_cache):
            print("The previous cache must be separate from the active build directory.", file=sys.stderr)
            return 2
        if previous_cache.is_symlink():
            print(f"Refusing a symlink previous cache directory: {previous_cache}", file=sys.stderr)
            return 2
        if args.align_unchanged_dependency_mtimes:
            if not previous_cache.is_dir():
                print(f"Restored cache directory is missing: {previous_cache}; leaving Ninja outputs untouched.")
                return 0
            try:
                align_unchanged_cached_dependency_mtimes(build_dir, workspace, previous_cache)
            except (OSError, ValueError) as error:
                print(f"Could not safely restamp restored WebKit objects: {error}", file=sys.stderr)
                return 2
            return 0
        if destination is not None and (
            previous_cache == destination
            or previous_cache.is_relative_to(destination)
            or destination.is_relative_to(previous_cache)
        ):
            print("The previous cache and new snapshot destination must be separate directories.", file=sys.stderr)
            return 2

    if destination is not None and (
        destination == build_dir or destination.is_relative_to(build_dir) or build_dir.is_relative_to(destination)
    ):
        print("The cache destination must be separate from the active build directory.", file=sys.stderr)
        return 2

    if manifest_path is not None:
        try:
            manifest_path.relative_to(workspace)
        except ValueError:
            print(f"Refusing object manifest outside the workspace: {manifest_path}", file=sys.stderr)
            return 2
        if manifest_path.is_relative_to(build_dir):
            print(f"Object manifest must be outside the active build directory: {manifest_path}", file=sys.stderr)
            return 2
        if manifest_path.is_symlink():
            print(f"Refusing to replace a symlink object manifest: {manifest_path}", file=sys.stderr)
            return 2

    if trusted_manifest_path is not None:
        try:
            trusted_manifest_path.relative_to(workspace)
        except ValueError:
            print(f"Refusing trusted WKC object manifest outside the workspace: {trusted_manifest_path}", file=sys.stderr)
            return 2
        if trusted_manifest_path.is_relative_to(build_dir):
            print(f"Trusted WKC object manifest must be outside the active build directory: {trusted_manifest_path}", file=sys.stderr)
            return 2
        if trusted_manifest_path.is_symlink() or not trusted_manifest_path.is_file():
            print(f"Trusted WKC object manifest is missing or is a symlink: {trusted_manifest_path}", file=sys.stderr)
            return 2

    trusted_outputs: set[Path] = set()
    trusted_wkc_objects: set[Path] = set()
    if trusted_manifest_path is not None:
        try:
            with trusted_manifest_path.open("r", encoding="utf-8", errors="replace") as manifest:
                for line_number, raw_line in enumerate(manifest, 1):
                    value = raw_line.strip()
                    if not value:
                        continue
                    output = target_path(value, build_dir)
                    try:
                        output.relative_to(build_dir)
                    except ValueError as error:
                        raise ValueError(
                            f"Trusted WKC object path escapes the build directory at line {line_number}: {value}"
                        ) from error
                    trusted_wkc_objects.add(output)
                    # This is an inventory of bootstrap target paths, not an
                    # unconditional trust list. The expanded full-profile Ninja
                    # graph may change commands or dependencies; its success log
                    # and dirty checks must validate every object and the archive.
        except (OSError, ValueError) as error:
            print(f"Could not read trusted WKC object manifest: {error}", file=sys.stderr)
            return 2

    try:
        successful = read_successful_outputs(build_dir)
        target_object_outputs = read_target_object_outputs(build_dir, workspace)
        pending_target_objects = read_target_pending_objects(
            build_dir,
            workspace,
            target_object_outputs,
            require_no_cmake_regeneration=args.require_no_cmake_regeneration,
        )
        graph_outputs = read_graph_outputs(build_dir, workspace)
        # The CMake compile database is the authoritative inventory for
        # WebKitWKC objects; the general Ninja target listing can omit them.
        graph_outputs.update(target_object_outputs)
        failed, failed_edges = read_failed_outputs(log_path, workspace, build_dir)
    except (OSError, ValueError) as error:
        print(str(error), file=sys.stderr)
        return 2

    if args.require_failures and failed_edges == 0:
        print("The build failed but its log contains no FAILED Ninja edges; refusing to cache an unfiltered failure.", file=sys.stderr)
        return 2

    # Only existing outputs that Ninja identifies as real build targets need
    # the success-log allowlist. Configure metadata and generated non-target
    # files are copied normally.
    graph_files = {
        path for path in graph_outputs
        if path.is_file() or path.is_symlink()
    }

    try:
        # The bootstrap manifest describes which objects belong to the
        # bootstrap source set. It does not override the expanded full-profile
        # graph: every cached output must still be successful and clean there.
        dirty = read_dirty_outputs(build_dir, workspace)
        dirty.update(pending_target_objects)
    except (OSError, ValueError) as error:
        print(str(error), file=sys.stderr)
        return 2

    eligible_successes = (
        (graph_files - target_object_outputs - trusted_outputs)
        & successful - dirty - failed
    )
    eligible_successes.update(
        verified_target_objects(
            target_object_outputs, successful, pending_target_objects, failed
        ) - trusted_outputs
    )
    manifest_objects: list[Path] = []
    if manifest_path is not None:
        object_root = build_dir / "CMakeFiles" / "WebKitWKC.dir"
        manifest_objects = sorted(
            path for path in eligible_successes
            if path.suffix == ".obj" and path.is_relative_to(object_root)
        )
        try:
            manifest_path.parent.mkdir(parents=True, exist_ok=True)
            manifest_path.write_text(
                "".join(f"{path.relative_to(build_dir).as_posix()}\n" for path in manifest_objects),
                encoding="utf-8",
            )
        except OSError as error:
            print(f"Could not write successful WKC object manifest: {error}", file=sys.stderr)
            return 2

    copied = 0
    skipped_unbuilt = 0
    skipped_failed = 0
    skipped_dirty = 0
    skipped_stale_compiler_outputs = 0
    preserved_control_metadata: list[str] = []

    if args.manifest_only:
        print("Manifest-only validation requested; no WKC-only cache snapshot will be created.")
    else:
        if destination is None:
            print("A cache destination is required when manifest-only mode is disabled.", file=sys.stderr)
            return 2
        if destination.is_symlink():
            print(f"Refusing to replace a symlink cache destination: {destination}", file=sys.stderr)
            return 2

        try:
            destination.parent.mkdir(parents=True, exist_ok=True)
            if destination.exists() or destination.is_symlink():
                print(
                    f"Refusing to overwrite existing cache staging directory: {destination}. "
                    "Use a fresh destination; the collector never deletes an existing snapshot.",
                    file=sys.stderr,
                )
                return 2
            current_saved_outputs = {
                path for path in (eligible_successes | trusted_outputs)
                if path.is_file() and not path.name.endswith((".obj.d", ".o.d"))
            }
            current_saved_objects = {
                path for path in current_saved_outputs
                if path.suffix in (".obj", ".o")
            }
            object_inventory = read_object_inventory(build_dir, workspace)
            preserved_previous, change_summary, rename_events, code_changed_paths = previous_object_policy(
                build_dir, workspace, previous_cache, current_saved_outputs, object_inventory,
                pending_target_objects,
            )
            preserved_paths = set(preserved_previous)

            copied, skipped_unbuilt, skipped_failed, skipped_dirty, skipped_stale_compiler_outputs = copy_snapshot(
                build_dir, destination, graph_files, successful, failed, dirty,
                trusted_outputs, preserved_paths
            )
            carried_records = copy_preserved_previous_objects(
                previous_cache, destination, build_dir, preserved_previous
            )
            retired_outputs = set(change_summary.get("code_changed", []))
            retired_outputs.update(change_summary.get("renamed", []))
            retired_outputs.update(change_summary.get("target_pending", []))
            # Also retire pending outputs that were untracked in an older cache
            # manifest; their stale object and matching depfile must not leak
            # back into the next cumulative snapshot.
            retired_outputs.update(
                path.relative_to(build_dir).as_posix()
                for path in pending_target_objects
            )
            legacy_carried_records = copy_untracked_previous_cache_files(
                previous_cache, destination, retired_outputs, preserved_previous
            )
            carried_records.update(legacy_carried_records)

            # These files are Ninja's incremental state, not target outputs.
            # Preserve them explicitly with the successful-output snapshot so a
            # later runner can reuse both the compiler outputs and dependency graph.
            for name in (".ninja_deps", ".ninja_log", ".wkc-cache-base-sha", ".wkc-deps-refresh-v2"):
                source_item = build_dir / name
                if source_item.is_file():
                    target_item = destination / name
                    # The current build directory is authoritative: Ninja may
                    # have appended dependency records for newly completed
                    # objects, and the refresh marker must describe this exact
                    # dependency database. Never retain an older copy merely
                    # because the cumulative snapshot already contains it.
                    shutil.copy2(source_item, target_item)
                    preserved_control_metadata.append(name)
            if trusted_manifest_path is not None:
                shutil.copy2(trusted_manifest_path, destination / ".wkc-bootstrap-objects")
                preserved_control_metadata.append(".wkc-bootstrap-objects")

            current_records = {}
            current_object_records = {}
            for output in sorted(current_saved_outputs):
                if not output.is_relative_to(build_dir):
                    continue
                relative = output.relative_to(build_dir).as_posix()
                staged_output = destination / relative
                if not staged_output.is_file():
                    continue
                is_object = output.suffix in (".obj", ".o")
                metadata = object_inventory.get(output, {}) if is_object else {}
                record = {
                    "kind": "object" if is_object else "artifact",
                    "source": metadata.get("source"),
                    "input_hashes": metadata.get("input_hashes", {}),
                    "dependency_complete": bool(metadata.get("dependency_complete", False)),
                    "source_sha256": metadata.get("source_sha256"),
                    "artifact_sha256": sha256_file(staged_output),
                    "carried_forward": False,
                }
                current_records[relative] = record
                if is_object:
                    current_object_records[relative] = record

            all_saved_records = {**carried_records, **current_records}
            object_records = {
                path: record for path, record in all_saved_records.items()
                if record.get("kind") == "object" or Path(path).suffix in (".obj", ".o")
            }
            cache_manifest = {
                "schema_version": 1,
                "source_revision": os.environ.get("GITHUB_SHA") or subprocess.check_output(
                    ["git", "rev-parse", "HEAD"], cwd=workspace, text=True
                ).strip(),
                "files": all_saved_records,
                "objects": object_records,
                "changes": change_summary,
                "renames": rename_events,
            }
            manifest_output = destination / ".wkc-cache-manifest.json"
            with manifest_output.open("x", encoding="utf-8") as manifest_file:
                json.dump(cache_manifest, manifest_file, indent=2, sort_keys=True)
                manifest_file.write("\n")
            preserved_control_metadata.append(".wkc-cache-manifest.json")
        except (OSError, ValueError, subprocess.CalledProcessError) as error:
            print(
                f"Could not finish successful-output cache snapshot: {error}. "
                f"Any partial staging files were left in place; the active build remains untouched.",
                file=sys.stderr,
            )
            return 2

    print(f"WebKitWKC compiler object outputs in compile database: {len(target_object_outputs)}")
    print(f"WebKitWKC compiler object outputs still pending: {len(pending_target_objects)}")
    print(
        "Successful reusable WebKitWKC objects in this snapshot: "
        f"{len((eligible_successes | trusted_outputs) & target_object_outputs)}"
    )
    print(f"Ninja build-graph output files checked: {len(graph_files - trusted_outputs)}")
    if trusted_manifest_path is not None:
        print(
            "Bootstrap WKC object paths revalidated against full-profile Ninja: "
            f"{len(trusted_wkc_objects)}"
        )
    print(f"Successful and currently clean new full-build outputs eligible for cache: {len(eligible_successes)}")
    if manifest_path is not None:
        print(f"Successful clean WKC object files written to manifest: {len(manifest_objects)}")
    print(f"Outputs with no successful build record excluded: {skipped_unbuilt}")
    print(f"Failed outputs excluded: {skipped_failed}")
    print(f"Dirty or not-yet-built outputs excluded by Ninja dry run: {skipped_dirty}")
    print(f"Stale compiler object/depfile outputs outside the current Ninja graph excluded: {skipped_stale_compiler_outputs}")
    print(f"Other build metadata and successful outputs copied: {copied}")
    if not args.manifest_only:
        print(f"Unchanged prior successful outputs carried forward: {len(carried_records)}")
        print(f"Prior outputs retired because saved content/code inputs changed: {len(change_summary.get('code_changed', []))}")
        print(f"Prior objects retired because the target still schedules them: {len(change_summary.get('target_pending', []))}")
        print(f"Prior object paths retired because source filenames were renamed: {len(rename_events)}")
        for event in rename_events[:30]:
            print(
                f"  rename: {event['old_output']} "
                f"({event['old_source']}) -> {event['new_output']} ({event['new_source']})"
            )
    print(f"Control metadata preserved in cache: {', '.join(preserved_control_metadata) if preserved_control_metadata else 'none'}")
    print(f"Active build directory left untouched: {build_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
