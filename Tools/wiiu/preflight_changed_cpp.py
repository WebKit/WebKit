#!/usr/bin/env python3
"""Preflight changed WKC translation units and approve safe cached-object reuse."""
import concurrent.futures
import json
import os
import pathlib
import re
import shlex
import shutil
import subprocess
import sys

from cache_input_fingerprints import (
    FINGERPRINT_FILENAME,
    fingerprint_paths,
    load_fingerprints,
    normalize_cached_output_timestamps,
    plan_timestamp_normalization,
    write_fingerprints,
)

root = pathlib.Path.cwd().resolve()
build_dir = root / "build"
baseline_file = build_dir / ".wkc-cache-base-sha"
safe_marker = root / ".cache-manifests" / "wkc-preflight-objects-safe"
safe_marker.parent.mkdir(parents=True, exist_ok=True)
# Invalidate any previous approval by overwriting the status, never deleting files.
safe_marker.write_text("not-approved\n", encoding="utf-8")
baseline = baseline_file.read_text(encoding="utf-8").strip() if baseline_file.is_file() else ""

CXX_SUFFIXES = {".cpp", ".cc", ".cxx", ".c"}
HEADER_SUFFIXES = {".h", ".hh", ".hpp", ".hxx", ".ipp", ".inl", ".inc"}


def has_commit(revision):
    return subprocess.run(
        ["git", "cat-file", "-e", f"{revision}^{{commit}}"],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    ).returncode == 0


ref = os.environ.get("GITHUB_REF")
history_fetched = False
has_successful_baseline = bool(baseline and has_commit(baseline))

# actions/checkout uses a shallow history by default. The cached baseline is
# usually the previous successful commit, so fetch recent branch history before
# deciding that the baseline is missing and forcing a complete bootstrap build.
if baseline and not has_successful_baseline and ref:
    print(f"Cached WKC baseline {baseline} is outside the shallow checkout; fetching recent history from {ref}.")
    subprocess.run(
        ["git", "fetch", "--no-tags", "--no-recurse-submodules", "--deepen=100", "origin", ref],
        check=True,
    )
    history_fetched = True
    has_successful_baseline = has_commit(baseline)

if has_successful_baseline:
    compare_from = baseline
    print(f"Checking source changes since last successful WKC build: {baseline}")
else:
    if baseline:
        print("Cached source baseline is still unavailable; rebuilding the bootstrap range.")
    else:
        print("No successful-build baseline found; checking recent commits once.")

    compare_from = "HEAD~5"
    if not has_commit(compare_from):
        if not ref:
            print("::error::Checkout history is too shallow and GITHUB_REF is unavailable.")
            raise SystemExit(1)
        if not history_fetched:
            print(f"Checkout does not contain {compare_from}; fetching additional history from {ref}.")
            subprocess.run(
                ["git", "fetch", "--no-tags", "--no-recurse-submodules", "--deepen=100", "origin", ref],
                check=True,
            )
            history_fetched = True

    if not has_commit(compare_from):
        recent = subprocess.check_output(
            ["git", "rev-list", "--max-count=6", "HEAD"], text=True
        ).splitlines()
        if len(recent) > 1:
            compare_from = recent[-1]
            print(f"Using oldest available commit in bootstrap window: {compare_from}")
        else:
            compare_from = "4b825dc642cb6eb9a060e54bf8d69288fbee4904"
            print("Only one commit is available; preflighting sources from the complete initial tree.")

try:
    changed = subprocess.check_output(
        ["git", "diff", "--name-only", "-z", f"{compare_from}..HEAD"],
        text=True,
    ).split("\0")
except subprocess.CalledProcessError:
    print(f"::error::Cannot determine changed files from {compare_from}.")
    raise SystemExit(1)

changed = sorted(set(path for path in changed if path))
if not changed:
    print("No tracked source changes since the successful WKC build baseline.")

try:
    with (build_dir / "compile_commands.json").open(encoding="utf-8") as file:
        commands = json.load(file)
except (OSError, json.JSONDecodeError) as error:
    print(f"::error::Cannot load WKC compile_commands.json: {error}")
    raise SystemExit(1)


def command_arguments(entry):
    if "arguments" in entry:
        return entry["arguments"]
    return shlex.split(entry["command"])


def argument_output_path(entry, flag):
    arguments = command_arguments(entry)
    for index, argument in enumerate(arguments):
        if argument == flag and index + 1 < len(arguments):
            value = pathlib.Path(arguments[index + 1])
            if not value.is_absolute():
                value = pathlib.Path(entry["directory"]) / value
            return value.resolve()
    return None


def depfile_path(entry):
    return argument_output_path(entry, "-MF")


def object_path(entry):
    return argument_output_path(entry, "-o")


def source_path(entry):
    source = pathlib.Path(entry["file"])
    if not source.is_absolute():
        source = pathlib.Path(entry["directory"]) / source
    return source.resolve()


# A restored successful-only cache may already be configured for the full
# WebCore profile. In that case compile_commands.json contains thousands of
# full-engine TUs, but this preflight is responsible only for the previously
# validated bootstrap object set. Keep the full-only objects in the cache and
# let the separate full-engine build resume them after this preflight.
full_profile_cache = False
cmake_cache = build_dir / "CMakeCache.txt"
if cmake_cache.is_file():
    full_profile_cache = bool(re.search(
        r"^WKC_ENABLE_FULL_WEBCORE:BOOL=ON$",
        cmake_cache.read_text(encoding="utf-8", errors="replace"),
        re.MULTILINE,
    ))

bootstrap_targets = set()
if full_profile_cache:
    bootstrap_manifest = build_dir / ".wkc-bootstrap-objects"
    if not bootstrap_manifest.is_file():
        print("::error::The restored full-profile CMake cache is missing .wkc-bootstrap-objects.")
        raise SystemExit(1)

    for line_number, raw_line in enumerate(
        bootstrap_manifest.read_text(encoding="utf-8").splitlines(), 1
    ):
        value = raw_line.strip()
        if not value:
            continue
        relative = pathlib.Path(value)
        if relative.is_absolute() or ".." in relative.parts:
            print(f"::error::Invalid bootstrap object path at manifest line {line_number}: {value}")
            raise SystemExit(1)
        output = (build_dir / relative).resolve()
        if not output.is_relative_to(build_dir):
            print(f"::error::Bootstrap object path escapes the build directory: {value}")
            raise SystemExit(1)
        bootstrap_targets.add(output)

    if not bootstrap_targets:
        print("::error::The restored full-profile cache has an empty bootstrap object manifest.")
        raise SystemExit(1)

    entries_by_output = {
        output: entry
        for entry in commands
        if (output := object_path(entry)) is not None
    }
    missing_commands = sorted(bootstrap_targets - entries_by_output.keys())
    if missing_commands:
        print(
            f"::error::{len(missing_commands)} cached bootstrap object(s) have no "
            "compile command in the restored full-profile build."
        )
        for output in missing_commands[:20]:
            print(f"  - {output.relative_to(build_dir)}")
        raise SystemExit(1)

    commands = [
        entries_by_output[output]
        for output in sorted(bootstrap_targets)
    ]
    print(
        f"Restored full-profile CMake cache detected; restricting WKC preflight "
        f"to its {len(commands)} manifest-listed bootstrap object(s). "
        "Full-only WebKit objects remain available for the full-engine resume."
    )


# Some OpenGL-to-GX2 translation units are compiled by the dedicated,
# parallel validation step before this preflight. That step writes their
# successful source paths here; those objects are fresh for this checkout
# even though they intentionally have no Ninja dependency-log records.
verified_manifest = build_dir / ".wkc-preflight-verified-sources"
precompiled_sources = set()
if verified_manifest.is_file():
    for line in verified_manifest.read_text(encoding="utf-8").splitlines():
        relative = line.strip()
        if relative:
            precompiled_sources.add((root / relative).resolve())


# Build a header-to-translation-unit map from compiler depfiles, then
# recover any missing on-disk depfiles from Ninja's persisted .ninja_deps
# database. This matters for restored caches: Ninja keeps dependency records
# even when an individual GCC .d file is absent from the cache archive.
dependency_map = {}
by_source = {}
object_sources = {}
object_dependencies = {}
existing_objects = set()
missing_depfiles = set()

for entry in commands:
    source = source_path(entry)
    by_source[source] = entry
    output = object_path(entry)
    if output is not None:
        output = output.resolve()
        object_sources[output] = source
        if output.is_file():
            existing_objects.add(source)

    depfile = depfile_path(entry)
    if depfile is None or not depfile.is_file():
        if output is None or output.is_file():
            missing_depfiles.add(source)
        continue

    try:
        contents = depfile.read_text(encoding="utf-8", errors="replace")
        contents = re.sub(r"\\\r?\n", " ", contents)
        _, separator, prerequisites = contents.partition(":")
        if not separator:
            missing_depfiles.add(source)
            continue
        for dependency in shlex.split(prerequisites):
            dependency_path = pathlib.Path(dependency)
            if not dependency_path.is_absolute():
                dependency_path = pathlib.Path(entry["directory"]) / dependency_path
            resolved_dependency = dependency_path.resolve()
            dependency_map.setdefault(resolved_dependency, set()).add(source)
            if output is not None:
                object_dependencies.setdefault(output, set()).add(resolved_dependency)
    except (OSError, ValueError):
        missing_depfiles.add(source)

# Do not delete objects merely because the bootstrap compile database omits them.
# The combined Full WebKit cache stores full-only WebCore objects in this same
# CMake target directory; they become active again after the full CMake configure.
ninja_dep_sources = set()
try:
    ninja_result = subprocess.run(
        ["ninja", "-C", str(build_dir), "-t", "deps"],
        text=True, capture_output=True, check=False,
    )
except OSError as error:
    ninja_result = None
    print(f"::warning::Could not read Ninja's dependency database: {error}")

if ninja_result is not None and ninja_result.returncode == 0:
    active_output = None
    active_source = None
    for line in ninja_result.stdout.splitlines():
        if not line[:1].isspace():
            target, separator, _ = line.partition(": #deps ")
            if not separator:
                active_output = None
                active_source = None
                continue
            target_path = pathlib.Path(target)
            if not target_path.is_absolute():
                target_path = build_dir / target_path
            active_output = target_path.resolve()
            object_dependencies.setdefault(active_output, set())
            active_source = object_sources.get(active_output)
            if active_source is not None:
                ninja_dep_sources.add(active_source)
            continue

        if active_output is None:
            continue
        dependency = line.strip()
        if not dependency:
            continue
        dependency_path = pathlib.Path(dependency)
        if not dependency_path.is_absolute():
            dependency_path = build_dir / dependency_path
        resolved_dependency = dependency_path.resolve()
        object_dependencies.setdefault(active_output, set()).add(resolved_dependency)
        if active_source is not None:
            dependency_map.setdefault(resolved_dependency, set()).add(active_source)

uncovered_depfiles = (missing_depfiles & existing_objects) - ninja_dep_sources - precompiled_sources
dependency_inventory_complete = bool(commands) and not uncovered_depfiles
if uncovered_depfiles:
    print(
        f"::warning::{len(uncovered_depfiles)} existing object(s) have neither "
        "a readable .d file nor a Ninja dependency record; header-based cache "
        "reuse is disabled for safety."
    )
    for source in sorted(uncovered_depfiles)[:12]:
        print(f"  - {source.relative_to(root) if source.is_relative_to(root) else source}")
elif missing_depfiles:
    print(
        f"Recovered {len(missing_depfiles)} missing compiler depfile(s) "
        "from Ninja's dependency database."
    )

changed_sources = set()
changed_headers = set()
unsafe_inputs = []
for relative in changed:
    if relative.startswith(".github/"):
        continue

    # These files only control the standalone CI generator/configuration or
    # this preflight. Their effect on cached compiler commands is checked by the
    # dependency-aware Ninja dry-run below; do not mark them as blanket-unsafe.
    if relative in {
        "Tools/wiiu/preflight_changed_cpp.py",
        # These names are deliberately retained so their deletion from older
        # commits is treated as a tooling cleanup, not a compiler-input change.
        "Tools/wiiu/preflight_cache.py",
        "Tools/wiiu/test_preflight_cache.py",
        "Tools/wiiu/persistent_oci_cache.py",
        "Tools/wiiu/webkit_source_progress.py",
        "Tools/wiiu/test_webkit_source_progress.py",
        "Tools/wiiu/wkc_source_inventory.py",
        "Tools/wiiu/test_wkc_source_inventory.py",
        "Tools/wiiu/test_webcore_forwarding_headers.py",
        "Tools/wiiu/snapshot_successful_ninja_outputs.py",
        "Tools/wiiu/test_snapshot_target_cache.py",
        "Tools/wiiu/cache_input_fingerprints.py",
        "Tools/wiiu/build_gx2_objects.py",
        "Tools/wiiu/test_gx2_object_targets.py",
        "Source/WebKit/WKC/CMakeLists.txt",
        "Source/WebKit/WKC/scripts/generate-webcore-derived-sources.py",
    }:
        continue

    path = pathlib.PurePosixPath(relative)
    suffix = path.suffix.lower()

    if relative.startswith("Tools/wiiu/"):
        unsafe_inputs.append(relative)
        continue

    if relative.startswith("Source/"):
        absolute = (root / pathlib.Path(relative)).resolve()
        if suffix in CXX_SUFFIXES:
            changed_sources.add(absolute)
        elif suffix in HEADER_SUFFIXES:
            changed_headers.add(absolute)
        else:
            # CMake files, generator inputs, platform configuration, JSON
            # protocols, and other non-C++ inputs can invalidate object files
            # in ways compiler depfiles cannot fully describe.
            unsafe_inputs.append(relative)

affected_sources = {
    source for source in changed_sources
    if source in by_source and source not in precompiled_sources
}
for header in changed_headers:
    affected_sources.update(dependency_map.get(header, set()) - precompiled_sources)

if changed_headers and not dependency_inventory_complete:
    print("::warning::An existing object lacks a readable depfile; cache timestamps will not be trusted after header edits.")
if unsafe_inputs:
    print("::warning::Non-compiler build inputs changed; restored objects will be left for Ninja to validate:")
    for path in unsafe_inputs[:40]:
        print(f"  - {path}")


CCACHE = shutil.which("ccache")
if not CCACHE:
    print("::error::ccache is required for preflight compilation but is not available in PATH.")
    raise SystemExit(1)

print(f"Preflight compiler cache: {CCACHE}")


def compile_source(source):
    entry = by_source[source]
    relative = source.relative_to(root).as_posix() if source.is_relative_to(root) else str(source)
    print(f"=== Preflight compile (ccache): {relative} ===", flush=True)
    try:
        # compile_commands.json records the compiler itself, not CMake's
        # CMAKE_*_COMPILER_LAUNCHER. Apply the same launcher explicitly so
        # preflight uses the shared Docker ccache exactly like Ninja builds.
        arguments = list(command_arguments(entry))
        if not arguments:
            return relative, "", "Empty compiler command in compile_commands.json", 127
        if pathlib.Path(arguments[0]).name != "ccache":
            arguments.insert(0, CCACHE)
        result = subprocess.run(
            arguments, cwd=entry["directory"],
            text=True, capture_output=True,
        )
        return relative, result.stdout, result.stderr, result.returncode
    except (OSError, KeyError, TypeError, ValueError) as error:
        return relative, "", str(error), 127


failed = []
if affected_sources:
    workers = min(4, len(affected_sources))
    print(f"Preflighting {len(affected_sources)} affected translation unit(s) with {workers} workers.")
    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as executor:
        futures = [executor.submit(compile_source, source) for source in sorted(affected_sources)]
        for future in concurrent.futures.as_completed(futures):
            relative, stdout, stderr, status = future.result()
            if stdout:
                print(stdout, end="" if stdout.endswith("\n") else "\n")
            if stderr:
                print(stderr, end="" if stderr.endswith("\n") else "\n", file=sys.stderr)
            if status:
                failed.append((relative, status))
            else:
                print(f"PASS: {relative}", flush=True)

if failed:
    for source, status in failed:
        print(f"::error::Preflight failed: {source} (exit {status})")
    raise SystemExit(1)

safe_to_reuse = has_successful_baseline and dependency_inventory_complete and not unsafe_inputs
outputs = []
all_cached_objects = []
external_hashes = {}

if safe_to_reuse:
    # Confirm every bootstrap object is present. Full-only objects are not in
    # this bootstrap compile database, but must remain available for the later
    # full configure/build.
    outputs = []
    missing_outputs = []
    for entry in commands:
        output = object_path(entry)
        if output is None or not output.is_file():
            missing_outputs.append(source_path(entry))
        else:
            outputs.append(output)

    if missing_outputs:
        safe_to_reuse = False
        print(f"Incremental cache reuse not approved: {len(missing_outputs)} object output(s) are missing.")
        for source in missing_outputs[:12]:
            print(f"  - {source.relative_to(root) if source.is_relative_to(root) else source}")
    elif outputs:
        wkc_object_directory = (build_dir / "CMakeFiles" / "WebKitWKC.dir").resolve()
        active_wkc_objects = set(object_sources)
        full_only_objects = {
            path.resolve() for path in wkc_object_directory.rglob("*.obj")
            if path.is_file() and path.resolve() not in active_wkc_objects
        } if wkc_object_directory.is_dir() else set()

        # Never delete restored full-engine objects in the WKC preflight.
        # Leave dependency timestamps for changed inputs untouched so the later
        # full WebKit Ninja graph marks only affected full-engine objects dirty.
        changed_dependencies = changed_sources | changed_headers
        affected_full_objects = {
            output for output in full_only_objects
            if object_dependencies.get(output, set()) & changed_dependencies
        }
        print(
            f"Preserved all {len(full_only_objects)} full-engine object(s) from the restored cache; "
            f"Ninja will rebuild {len(affected_full_objects)} whose source/header dependencies changed."
        )

        all_cached_objects = [
            path.resolve() for path in wkc_object_directory.rglob("*.obj")
            if path.is_file()
        ] if wkc_object_directory.is_dir() else outputs
        if not all_cached_objects:
            safe_to_reuse = False
            print("Incremental cache reuse not approved: no cached WebKitWKC object outputs remain.")
        else:
            oldest_object_mtime_ns = min(path.stat().st_mtime_ns for path in all_cached_objects)
            input_mtime_ns = max(1, oldest_object_mtime_ns - 1_000_000_000)
            workspace_dependencies = set(dependency_map)
            workspace_dependencies.update(by_source)
            for output, dependencies in object_dependencies.items():
                if output.is_file():
                    workspace_dependencies.update(dependencies)
            # Changed source/header files must remain newer than cached
            # full-engine objects that depend on them. Ninja will then rebuild
            # those objects after full CMake configuration. Never hide these
            # changes by normalizing their timestamps.
            workspace_dependencies.difference_update(changed_dependencies)
            normalized_inputs = 0

            for dependency in workspace_dependencies:
                if not dependency.is_relative_to(root) or not dependency.is_file():
                    continue
                try:
                    stat = dependency.stat()
                    if stat.st_mtime_ns > input_mtime_ns:
                        os.utime(dependency, ns=(stat.st_atime_ns, input_mtime_ns))
                        normalized_inputs += 1
                except OSError as error:
                    safe_to_reuse = False
                    print(f"::warning::Could not normalize cached compiler input {dependency}: {error}")
                    break

            # OCI cache layers deliberately use deterministic zero mtimes. External
            # SDK/system headers therefore look newer than every restored object,
            # even when their contents are unchanged. Fingerprint them so identical
            # dependencies can be normalized while changed/new headers stay newer
            # and Ninja rebuilds only the objects that depend on them.
            if safe_to_reuse:
                external_dependencies = {
                    dependency.resolve()
                    for output, dependencies in object_dependencies.items()
                    if output.is_file()
                    for dependency in dependencies
                    if not dependency.resolve().is_relative_to(root)
                }
                external_hashes = fingerprint_paths(external_dependencies)
                fingerprint_file = build_dir / FINGERPRINT_FILENAME
                try:
                    previous_external_hashes = load_fingerprints(fingerprint_file)
                    legacy_migration = (
                        previous_external_hashes is None
                        and (build_dir / ".wkc-cache-manifest.json").is_file()
                        and bool(all_cached_objects)
                    )
                    normalize_paths, leave_newer_paths = plan_timestamp_normalization(
                        external_hashes,
                        previous_external_hashes,
                        allow_legacy_migration=legacy_migration,
                    )
                    normalized_external_inputs = 0
                    for dependency_name in sorted(normalize_paths):
                        dependency = pathlib.Path(dependency_name)
                        if not dependency.is_file():
                            continue
                        try:
                            stat = dependency.stat()
                            if stat.st_mtime_ns > input_mtime_ns:
                                os.utime(dependency, ns=(stat.st_atime_ns, input_mtime_ns))
                                normalized_external_inputs += 1
                        except OSError as error:
                            safe_to_reuse = False
                            print(f"::warning::Could not normalize unchanged external compiler input {dependency}: {error}")
                            break

                    if safe_to_reuse:
                        # Preserve invalidation for changed external SDK headers too.
                        changed_external_dependencies = {
                            pathlib.Path(name).resolve() for name in leave_newer_paths
                        }
                        affected_external_objects = {
                            output for output, dependencies in object_dependencies.items()
                            if output in all_cached_objects
                            and dependencies & changed_external_dependencies
                        }
                        invalidated_cached_objects = affected_full_objects | affected_external_objects
                        normalized_cached_objects = normalize_cached_output_timestamps(
                            set(all_cached_objects), invalidated_cached_objects, input_mtime_ns
                        )
                        print(
                            f"Restored cached object timestamps normalized: {normalized_cached_objects}; "
                            f"objects retained dirty for changed inputs: {len(invalidated_cached_objects)}."
                        )
                        write_fingerprints(fingerprint_file, external_hashes)
                        print(
                            f"External compiler dependencies fingerprinted: {len(external_hashes)}; "
                            f"unchanged dependency timestamps normalized: {normalized_external_inputs}; "
                            f"changed/new dependencies left newer: {len(leave_newer_paths)}."
                        )
                        if legacy_migration:
                            print(
                                "Migrated the legacy cache once using current external dependency content "
                                "fingerprints; subsequent runs require exact hash matches."
                            )
                except (OSError, ValueError, json.JSONDecodeError) as error:
                    safe_to_reuse = False
                    print(f"::warning::Could not validate external compiler-input fingerprints: {error}")

            if safe_to_reuse:
                # Prove the bootstrap graph is genuinely clean before allowing
                # the workflow to skip its WKC compilation step.
                if full_profile_cache:
                    preview_targets = [
                        output.relative_to(build_dir).as_posix()
                        for output in outputs
                    ]
                    preview_command = [
                        "ninja", "-C", str(build_dir), "-n", *preview_targets
                    ]
                else:
                    preview_command = ["ninja", "-C", str(build_dir), "-n", "WebKitWKC"]

                preview = subprocess.run(
                    preview_command,
                    text=True, capture_output=True, check=False,
                )
                if preview.returncode:
                    sys.stderr.write(preview.stdout + preview.stderr)
                    safe_to_reuse = False
                else:
                    pending_objects = [
                        line for line in preview.stdout.splitlines()
                        if re.search(r"\] Building (?:C|CXX) object ", line)
                    ]
                    print(f"Restored WKC object outputs present: {len(outputs)}")
                    print(f"Restored full-only WebKit object outputs retained: {len(full_only_objects)}")
                    print(f"Workspace compiler-input timestamps normalized: {normalized_inputs}")
                    print(f"Ninja dry-run WKC object compilations pending: {len(pending_objects)}")
                    if pending_objects:
                        safe_to_reuse = False
                        print("Incremental cache reuse not approved; Ninja will rebuild these WKC objects:")
                        for line in pending_objects[:20]:
                            print(f"  {line}")
                    else:
                        print("Ninja confirms that no cached WKC object needs recompilation.")

if safe_to_reuse:
    state = "objects-preflighted" if affected_sources else "unchanged"
    safe_marker.write_text(state + "\n", encoding="utf-8")
    print(f"Incremental cache reuse approved: {state}.")
else:
    if not has_successful_baseline:
        print(
            "No successful-build baseline is available; preflight is diagnostic only. "
            "Ninja must validate restored objects before the first successful build."
        )
    elif not unsafe_inputs and dependency_inventory_complete:
        print("Incremental cache reuse not approved; Ninja will validate restored objects normally.")
    else:
        print("Incremental cache reuse not approved because build inputs or dependency records are incomplete.")

if affected_sources:
    print(f"Preflight passed for {len(affected_sources)} affected WKC translation unit(s).")
else:
    print("No WKC translation units need preflight compilation.")
