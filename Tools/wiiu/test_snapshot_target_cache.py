#!/usr/bin/env python3
"""Focused tests for the WebKitWKC target-aware cache inventory."""

from __future__ import annotations

import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))

import snapshot_successful_ninja_outputs as cache
import cache_input_fingerprints as fingerprints


class TargetObjectCacheTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)
        self.workspace = self.root / "workspace"
        self.build = self.workspace / "build"
        self.bin = self.root / "bin"
        self.build.mkdir(parents=True)
        self.bin.mkdir()

        (self.build / "compile_commands.json").write_text(
            json.dumps(
                [
                    {
                        "directory": str(self.build),
                        "command": (
                            "powerpc-eabi-g++ -c one.cpp -o "
                            "CMakeFiles/WebKitWKC.dir/one.obj"
                        ),
                        "file": str(self.workspace / "one.cpp"),
                    },
                    {
                        "directory": str(self.build),
                        "arguments": [
                            "powerpc-eabi-g++",
                            "-c",
                            "two.cpp",
                            "-o",
                            "CMakeFiles/WebKitWKC.dir/two.obj",
                        ],
                        "file": str(self.workspace / "two.cpp"),
                    },
                    {
                        "directory": str(self.build),
                        "command": (
                            "powerpc-eabi-g++ -c unrelated.cpp -o "
                            "CMakeFiles/OtherTarget.dir/unrelated.obj"
                        ),
                        "file": str(self.workspace / "unrelated.cpp"),
                    },
                ]
            ),
            encoding="utf-8",
        )

        fake_ninja = self.bin / "ninja"
        fake_ninja.write_text(
            "#!/bin/sh\n"
            "printf '%s\n' "
            "'[1/2] Building CXX object CMakeFiles/WebKitWKC.dir/two.obj' "
            "'[2/2] Building CXX object CMakeFiles/OtherTarget.dir/unrelated.obj'\n",
            encoding="utf-8",
        )
        fake_ninja.chmod(0o755)

    def tearDown(self) -> None:
        self.temporary.cleanup()

    def test_compile_database_is_complete_target_inventory(self) -> None:
        outputs = cache.read_target_object_outputs(self.build, self.workspace)
        relative = {path.relative_to(self.build).as_posix() for path in outputs}
        self.assertEqual(
            relative,
            {
                "CMakeFiles/WebKitWKC.dir/one.obj",
                "CMakeFiles/WebKitWKC.dir/two.obj",
            },
        )

    def test_pending_objects_come_from_the_real_target_dry_run(self) -> None:
        outputs = cache.read_target_object_outputs(self.build, self.workspace)
        with patch.dict(
            os.environ,
            {"PATH": str(self.bin) + os.pathsep + os.environ.get("PATH", "")},
        ):
            pending = cache.read_target_pending_objects(
                self.build, self.workspace, outputs, "WebKitWKC"
            )
        relative = {path.relative_to(self.build).as_posix() for path in pending}
        self.assertEqual(relative, {"CMakeFiles/WebKitWKC.dir/two.obj"})

    def test_bootstrap_dry_run_allows_cmake_regeneration(self) -> None:
        outputs = cache.read_target_object_outputs(self.build, self.workspace)
        result = SimpleNamespace(
            returncode=0,
            stdout=(
                "[0/1] Re-running CMake...\n"
                "[1/1] Building CXX object CMakeFiles/WebKitWKC.dir/two.obj\n"
            ),
            stderr="",
        )
        with patch.object(cache.subprocess, "run", return_value=result):
            pending = cache.read_target_pending_objects(
                self.build, self.workspace, outputs, "WebKitWKC"
            )
        self.assertEqual(
            {path.relative_to(self.build).as_posix() for path in pending},
            {"CMakeFiles/WebKitWKC.dir/two.obj"},
        )

    def test_full_profile_audit_rejects_cmake_regeneration(self) -> None:
        outputs = cache.read_target_object_outputs(self.build, self.workspace)
        result = SimpleNamespace(
            returncode=0,
            stdout="[0/1] Re-running CMake...\n",
            stderr="",
        )
        with patch.object(cache.subprocess, "run", return_value=result):
            with self.assertRaisesRegex(ValueError, "CMake regeneration is still scheduled"):
                cache.read_target_pending_objects(
                    self.build,
                    self.workspace,
                    outputs,
                    "WebKitWKC",
                    require_no_cmake_regeneration=True,
                )

    def test_only_successful_existing_non_pending_objects_are_reusable(self) -> None:
        relative = [
            "CMakeFiles/WebKitWKC.dir/success.obj",
            "CMakeFiles/WebKitWKC.dir/pending.obj",
            "CMakeFiles/WebKitWKC.dir/failed.obj",
            "CMakeFiles/WebKitWKC.dir/missing.obj",
        ]
        paths = [self.build / item for item in relative]
        for path in paths[:3]:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"object")
        successful = set(paths)
        reusable = cache.verified_target_objects(
            set(paths),
            successful,
            {paths[1]},
            {paths[2]},
        )
        self.assertEqual(reusable, {paths[0]})

    def test_missing_compile_database_fails_closed(self) -> None:
        (self.build / "compile_commands.json").unlink()
        with self.assertRaisesRegex(ValueError, "Compile commands database is missing"):
            cache.read_target_object_outputs(self.build, self.workspace)


class CachedDependencyTimestampAlignmentTests(unittest.TestCase):
    def test_changed_object_does_not_block_shared_unchanged_header_alignment(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            workspace = Path(temporary) / "workspace"
            build = workspace / "build"
            previous_cache = workspace / ".cmake-build-cache"
            object_root = build / "CMakeFiles" / "WebKitWKC.dir"
            source_root = workspace / "Source"
            object_root.mkdir(parents=True)
            previous_cache.mkdir(parents=True)
            source_root.mkdir()

            shared_header = source_root / "shared.h"
            safe_source = source_root / "safe.cpp"
            changed_source = source_root / "changed.cpp"
            shared_header.write_text("#define SHARED 1\\n", encoding="utf-8")
            safe_source.write_text("int safe() { return 1; }\\n", encoding="utf-8")
            changed_source.write_text("int changed() { return 2; }\\n", encoding="utf-8")

            safe_output = object_root / "safe.obj"
            changed_output = object_root / "changed.obj"
            safe_output.write_bytes(b"safe object")
            changed_output.write_bytes(b"changed object")
            for output, timestamp in ((safe_output, 5_000_000_000), (changed_output, 7_000_000_000)):
                os.utime(output, ns=(timestamp, timestamp))

            # Checkout gives every input a newer timestamp than the restored
            # objects. The shared header's bytes are unchanged; changed.cpp is
            # the sole source input that changed since the saved revision.
            input_timestamp = 10_000_000_000
            for path in (shared_header, safe_source, changed_source):
                os.utime(path, ns=(input_timestamp, input_timestamp))

            def digest(path: Path) -> str:
                return cache.sha256_file(path)

            shared_hash = digest(shared_header)
            safe_hash = digest(safe_source)
            changed_hash = digest(changed_source)
            safe_relative = "CMakeFiles/WebKitWKC.dir/safe.obj"
            changed_relative = "CMakeFiles/WebKitWKC.dir/changed.obj"

            previous_manifest = {
                "source_revision": "previous",
                "files": {
                    safe_relative: {
                        "kind": "object",
                        "source": "Source/safe.cpp",
                        "input_hashes": {
                            "Source/shared.h": shared_hash,
                            "Source/safe.cpp": safe_hash,
                        },
                        "dependency_complete": True,
                        "source_sha256": safe_hash,
                    },
                    changed_relative: {
                        "kind": "object",
                        "source": "Source/changed.cpp",
                        "input_hashes": {
                            "Source/shared.h": shared_hash,
                            "Source/changed.cpp": "0" * 64,
                        },
                        "dependency_complete": True,
                        "source_sha256": changed_hash,
                    },
                },
            }
            (previous_cache / ".wkc-cache-manifest.json").write_text(
                json.dumps(previous_manifest), encoding="utf-8"
            )

            inventory = {
                safe_output: {
                    "source": "Source/safe.cpp",
                    "workspace_dependencies": {"Source/shared.h", "Source/safe.cpp"},
                    "input_hashes": {
                        "Source/shared.h": shared_hash,
                        "Source/safe.cpp": safe_hash,
                    },
                    "dependency_complete": True,
                    "source_sha256": safe_hash,
                },
                changed_output: {
                    "source": "Source/changed.cpp",
                    "workspace_dependencies": {"Source/shared.h", "Source/changed.cpp"},
                    "input_hashes": {
                        "Source/shared.h": shared_hash,
                        "Source/changed.cpp": changed_hash,
                    },
                    "dependency_complete": True,
                    "source_sha256": changed_hash,
                },
            }

            def fake_git(command, **kwargs):
                if command[:2] == ["git", "rev-parse"]:
                    return SimpleNamespace(returncode=0, stdout="current\\n", stderr="")
                if command[:3] == ["git", "cat-file", "-e"]:
                    return SimpleNamespace(returncode=0, stdout="", stderr="")
                if command[:3] == ["git", "ls-files", "-z"]:
                    return SimpleNamespace(
                        returncode=0,
                        stdout="Source/shared.h\\0Source/safe.cpp\\0Source/changed.cpp\\0",
                        stderr="",
                    )
                if command[:3] == ["git", "diff", "--name-only"]:
                    return SimpleNamespace(
                        returncode=0, stdout="Source/changed.cpp\\0", stderr=""
                    )
                raise AssertionError(f"Unexpected Git command: {command}")

            original_shared_mtime = shared_header.stat().st_mtime_ns
            original_changed_source_mtime = changed_source.stat().st_mtime_ns
            with patch.object(cache, "read_object_inventory", return_value=inventory):
                with patch.object(cache.subprocess, "run", side_effect=fake_git):
                    cache.align_unchanged_cached_dependency_mtimes(
                        build, workspace, previous_cache
                    )

            self.assertLess(shared_header.stat().st_mtime_ns, safe_output.stat().st_mtime_ns)
            self.assertEqual(changed_source.stat().st_mtime_ns, original_changed_source_mtime)
            self.assertLess(shared_header.stat().st_mtime_ns, original_shared_mtime)


class ExternalInputFingerprintTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)
        self.build = self.root / "build"
        self.build.mkdir()

    def tearDown(self) -> None:
        self.temporary.cleanup()

    def test_legacy_cache_migration_allows_one_time_normalization(self) -> None:
        current = {
            "/opt/devkitpro/include/sched.h": "a" * 64,
            "/opt/devkitpro/include/pthread.h": "b" * 64,
        }
        normalize, leave_newer = fingerprints.plan_timestamp_normalization(
            current, None, allow_legacy_migration=True
        )
        self.assertEqual(normalize, set(current))
        self.assertEqual(leave_newer, set())

    def test_identical_external_inputs_can_be_normalized(self) -> None:
        current = {
            "/opt/devkitpro/include/sched.h": "a" * 64,
            "/opt/devkitpro/include/pthread.h": "b" * 64,
        }
        normalize, leave_newer = fingerprints.plan_timestamp_normalization(
            current, dict(current)
        )
        self.assertEqual(normalize, set(current))
        self.assertEqual(leave_newer, set())

    def test_changed_and_new_external_inputs_remain_newer(self) -> None:
        current = {
            "/opt/devkitpro/include/sched.h": "c" * 64,
            "/opt/devkitpro/include/pthread.h": "b" * 64,
            "/opt/devkitpro/include/new-header.h": "d" * 64,
        }
        previous = {
            "/opt/devkitpro/include/sched.h": "a" * 64,
            "/opt/devkitpro/include/pthread.h": "b" * 64,
            "/opt/devkitpro/include/removed-header.h": "e" * 64,
        }
        normalize, leave_newer = fingerprints.plan_timestamp_normalization(current, previous)
        self.assertEqual(normalize, {"/opt/devkitpro/include/pthread.h"})
        self.assertEqual(
            leave_newer,
            {
                "/opt/devkitpro/include/sched.h",
                "/opt/devkitpro/include/new-header.h",
            },
        )

    def test_zero_mtime_cached_objects_are_moved_after_inputs_but_invalidated_objects_are_not(self) -> None:
        safe = self.build / "safe.obj"
        changed = self.build / "changed.obj"
        safe.write_bytes(b"safe")
        changed.write_bytes(b"changed")
        os.utime(safe, ns=(0, 0))
        os.utime(changed, ns=(0, 0))

        normalized = fingerprints.normalize_cached_output_timestamps(
            {safe, changed}, {changed}, input_mtime_ns=1
        )

        self.assertEqual(normalized, 1)
        self.assertEqual(safe.stat().st_mtime_ns, 2)
        self.assertEqual(changed.stat().st_mtime_ns, 0)

    def test_newer_cached_objects_are_not_retimestamped(self) -> None:
        output = self.build / "already-newer.obj"
        output.write_bytes(b"object")
        os.utime(output, ns=(20, 20))

        normalized = fingerprints.normalize_cached_output_timestamps(
            {output}, set(), input_mtime_ns=10
        )

        self.assertEqual(normalized, 0)
        self.assertEqual(output.stat().st_mtime_ns, 20)

    def test_fingerprint_file_round_trip_and_content_hash(self) -> None:
        source = self.root / "external-header.h"
        source.write_text("#define EXTERNAL_VALUE 1\n", encoding="utf-8")
        current = fingerprints.fingerprint_paths({source})
        destination = self.build / fingerprints.FINGERPRINT_FILENAME
        fingerprints.write_fingerprints(destination, current)
        self.assertEqual(fingerprints.load_fingerprints(destination), current)
        source.write_text("#define EXTERNAL_VALUE 2\n", encoding="utf-8")
        updated = fingerprints.fingerprint_paths({source})
        normalize, leave_newer = fingerprints.plan_timestamp_normalization(
            updated, fingerprints.load_fingerprints(destination)
        )
        self.assertEqual(normalize, set())
        self.assertEqual(leave_newer, set(current))


class DirtyOutputParsingTests(unittest.TestCase):
    def test_workspace_phony_edge_does_not_abort_snapshot_collection(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            workspace = Path(temporary) / "workspace"
            build_dir = workspace / "build"
            build_dir.mkdir(parents=True)
            phony_input = workspace / "Source/WebKit/WKC/stubs/WebCore/StyleTextEdge.h"
            dirty_object = build_dir / "CMakeFiles/WebKitWKC.dir/dirty.obj"
            result = SimpleNamespace(
                returncode=0,
                stdout="",
                stderr=(
                    f"ninja explain: {phony_input} of phony edge with no inputs is dirty\n"
                    f"ninja explain: {phony_input} is dirty\n"
                    f"ninja explain: output {dirty_object} older than most recent input "
                    f"{workspace / 'changed-header.h'}\n"
                ),
            )
            with patch.object(cache.subprocess, "run", return_value=result):
                dirty = cache.read_dirty_outputs(build_dir, workspace)

            self.assertEqual(dirty, {dirty_object})

    def test_unrelated_external_dirty_output_still_fails_closed(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            workspace = Path(temporary) / "workspace"
            build_dir = workspace / "build"
            build_dir.mkdir(parents=True)
            external_output = Path(temporary) / "outside" / "unexpected.obj"
            result = SimpleNamespace(
                returncode=0,
                stdout="",
                stderr=f"ninja explain: output {external_output} is dirty\n",
            )
            with patch.object(cache.subprocess, "run", return_value=result):
                with self.assertRaisesRegex(ValueError, "outside the workspace"):
                    cache.read_dirty_outputs(build_dir, workspace)


if __name__ == "__main__":
    unittest.main()
