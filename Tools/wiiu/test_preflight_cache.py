#!/usr/bin/env python3
"""Tests for the successful WebKit preflight result cache."""

from __future__ import annotations

import hashlib
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import preflight_cache


class PreflightCacheTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)
        self.build = self.root / "build"
        self.build.mkdir()
        self.header = self.root / "Source" / "WebCore" / "Header.h"
        self.header.parent.mkdir(parents=True)
        self.header.write_text("#define VALUE 1\n", encoding="utf-8")
        subprocess.run(["git", "init", "-q"], cwd=self.root, check=True)
        subprocess.run(["git", "config", "user.email", "preflight-test@example.invalid"], cwd=self.root, check=True)
        subprocess.run(["git", "config", "user.name", "Preflight Cache Test"], cwd=self.root, check=True)
        subprocess.run(["git", "add", "Source/WebCore/Header.h"], cwd=self.root, check=True)
        subprocess.run(["git", "commit", "-qm", "Add tracked test header"], cwd=self.root, check=True)
        self.object_file = self.build / "CMakeFiles" / "WebKitWKC.dir" / "one.obj"
        self.object_file.parent.mkdir(parents=True)
        self.object_file.write_bytes(b"object")
        self.archive = self.build / "libWebKitWKC.a"
        self.archive.write_bytes(b"archive")
        (self.build / ".wkc-cache-base-sha").write_text("baseline\n", encoding="utf-8")

    def tearDown(self) -> None:
        self.temporary.cleanup()

    def write_cache_manifest(self, names: list[str]) -> tuple[str, dict[str, str]]:
        records = {}
        for name in names:
            object_path = self.build / name
            digest = (
                hashlib.sha256(object_path.read_bytes()).hexdigest()
                if object_path.is_file()
                else hashlib.sha256(name.encode("utf-8")).hexdigest()
            )
            records[name] = {"kind": "object", "artifact_sha256": digest}
        path = self.build / ".wkc-cache-manifest.json"
        path.write_text(
            json.dumps({"schema_version": 1, "objects": records}, sort_keys=True) + "\n",
            encoding="utf-8",
        )
        return hashlib.sha256(path.read_bytes()).hexdigest(), {
            name: record["artifact_sha256"] for name, record in records.items()
        }

    def make_plan(self) -> dict:
        digest = hashlib.sha256(self.header.read_bytes()).hexdigest()
        relative_object = self.object_file.relative_to(self.build).as_posix()
        manifest_hash, object_hashes = self.write_cache_manifest([relative_object])
        return {
            "schema_version": 3,
            "state": "unchanged",
            "signature": {"fixture": "same"},
            "cache_manifest_sha256": manifest_hash,
            "workspace_dependencies": [self.header.relative_to(self.root).as_posix()],
            "workspace_fingerprints": {
                self.header.relative_to(self.root).as_posix(): digest,
            },
            "external_fingerprints": {},
            "object_outputs": [relative_object],
            "all_cached_objects": [relative_object],
            "object_artifact_hashes": object_hashes,
        }

    def test_exact_saved_inputs_allow_fast_path_and_restore_marker(self) -> None:
        plan = self.make_plan()
        with patch.object(preflight_cache, "compute_signature", return_value={"fixture": "same"}):
            hit, reason = preflight_cache.check_plan(self.root, self.build, plan)
        self.assertTrue(hit, reason)
        marker = self.root / ".cache-manifests" / "wkc-preflight-objects-safe"
        self.assertEqual(marker.read_text(encoding="utf-8"), "unchanged\n")

    def test_changed_workspace_header_rejects_fast_path(self) -> None:
        plan = self.make_plan()
        self.header.write_text("#define VALUE 2\n", encoding="utf-8")
        with patch.object(preflight_cache, "compute_signature", return_value={"fixture": "same"}):
            hit, reason = preflight_cache.check_plan(self.root, self.build, plan)
        self.assertFalse(hit)
        self.assertIn("compiler input changed", reason)
        marker = self.root / ".cache-manifests" / "wkc-preflight-objects-safe"
        self.assertEqual(marker.read_text(encoding="utf-8"), "not-approved\n")

    def test_partial_object_cache_is_kept_and_requests_incremental_rebuild(self) -> None:
        plan = self.make_plan()
        missing_object = self.build / "CMakeFiles" / "WebKitWKC.dir" / "two.obj"
        missing_name = missing_object.relative_to(self.build).as_posix()
        plan["object_outputs"].append(missing_name)
        plan["all_cached_objects"].append(missing_name)
        manifest_hash, object_hashes = self.write_cache_manifest(plan["all_cached_objects"])
        plan["cache_manifest_sha256"] = manifest_hash
        plan["object_artifact_hashes"] = object_hashes
        with patch.object(preflight_cache, "compute_signature", return_value={"fixture": "same"}):
            hit, reason = preflight_cache.check_plan(self.root, self.build, plan)
        self.assertTrue(hit, reason)
        self.assertIn("1/2 objects are present", reason)
        marker = self.root / ".cache-manifests" / "wkc-preflight-objects-safe"
        self.assertEqual(marker.read_text(encoding="utf-8"), "objects-preflighted\n")

    def test_committed_header_change_reuses_cache_and_leaves_header_newer(self) -> None:
        plan = self.make_plan()
        # The successful snapshot only fingerprints tracked files that were
        # modified/untracked at snapshot time. This committed header is covered by
        # the Git Source-tree guard instead.
        plan["workspace_fingerprints"] = {}
        old_source_tree = subprocess.check_output(
            ["git", "rev-parse", "HEAD:Source"], cwd=self.root, text=True
        ).strip()
        self.header.write_text("#define VALUE 2\n", encoding="utf-8")
        subprocess.run(
            ["git", "add", "Source/WebCore/Header.h"], cwd=self.root, check=True
        )
        subprocess.run(
            ["git", "commit", "-qm", "Update tracked test header"], cwd=self.root, check=True
        )
        current_source_tree = subprocess.check_output(
            ["git", "rev-parse", "HEAD:Source"], cwd=self.root, text=True
        ).strip()
        self.header.touch()
        current_signature = {
            "source_trees": {
                "Source": current_source_tree,
                "Tools/wiiu": "tools-tree",
                ".github/workflows/build.yml": "workflow-tree",
            },
        }
        plan["signature"] = current_signature
        plan["source_tree_before_rebase"] = old_source_tree
        plan["rebased_source_changes"] = ["WebCore/Header.h"]

        with patch.object(
            preflight_cache, "compute_signature", return_value=current_signature
        ):
            hit, reason = preflight_cache.check_plan(self.root, self.build, plan)

        self.assertTrue(hit, reason)
        self.assertIn("skipping the duplicate preflight compilation", reason)
        self.assertGreater(self.header.stat().st_mtime_ns, self.object_file.stat().st_mtime_ns)
        marker = self.root / ".cache-manifests" / "wkc-preflight-objects-safe"
        self.assertEqual(marker.read_text(encoding="utf-8"), "objects-preflighted\n")

    def test_empty_object_cache_falls_back_to_normal_preflight(self) -> None:
        plan = self.make_plan()
        self.object_file.unlink()
        with patch.object(preflight_cache, "compute_signature", return_value={"fixture": "same"}):
            hit, reason = preflight_cache.check_plan(self.root, self.build, plan)
        self.assertFalse(hit)
        self.assertIn("object cache is empty", reason)
        marker = self.root / ".cache-manifests" / "wkc-preflight-objects-safe"
        self.assertEqual(marker.read_text(encoding="utf-8"), "not-approved\n")

    def test_changed_cache_manifest_rejects_saved_preflight_decision(self) -> None:
        plan = self.make_plan()
        (self.build / ".wkc-cache-manifest.json").write_text(
            '{"schema_version":1,"objects":{}}\n', encoding="utf-8"
        )
        with patch.object(preflight_cache, "compute_signature", return_value={"fixture": "same"}):
            hit, reason = preflight_cache.check_plan(self.root, self.build, plan)
        self.assertFalse(hit)
        self.assertIn("manifest differs", reason)

    def test_workspace_git_paths_detects_modified_tracked_dependencies(self) -> None:
        tracked, changed = preflight_cache.workspace_git_paths(self.root)
        header_name = self.header.relative_to(self.root).as_posix()
        self.assertIn(header_name, tracked)
        self.assertNotIn(header_name, changed)

        self.header.write_text("#define VALUE 2\n", encoding="utf-8")
        tracked, changed = preflight_cache.workspace_git_paths(self.root)
        self.assertIn(header_name, tracked)
        self.assertIn(header_name, changed)

    def test_finalize_uses_only_objects_in_successful_snapshot_manifest(self) -> None:
        relative = self.object_file.relative_to(self.build).as_posix()
        source = self.root / "Source" / "WebCore" / "Node.cpp"
        source.write_text("int node() { return 1; }\n", encoding="utf-8")
        snapshot = self.root / ".cmake-build-cache-next"
        snapshot.mkdir()
        build_inputs = {
            "CMakeCache.txt": "WKC_ENABLE_FULL_WEBCORE:BOOL=ON\n",
            "compile_commands.json": json.dumps([{
                "directory": str(self.build),
                "file": str(source),
                "arguments": [
                    "powerpc-eabi-g++", "-c", str(source),
                    "-o", str(self.object_file),
                ],
            }]),
            "build.ninja": "ninja graph\n",
            ".ninja_deps": "dependency database\n",
            ".wkc-cache-base-sha": "baseline\n",
        }
        for name, content in build_inputs.items():
            (self.build / name).write_text(content, encoding="utf-8")
            (snapshot / name).write_text(content, encoding="utf-8")

        staged_object = snapshot / relative
        staged_object.parent.mkdir(parents=True)
        staged_object.write_bytes(b"saved-successful-object")
        object_hash = hashlib.sha256(staged_object.read_bytes()).hexdigest()
        (snapshot / ".wkc-bootstrap-objects").write_text(relative + "\n", encoding="utf-8")
        manifest = {
            "schema_version": 1,
            "objects": {
                relative: {
                    "kind": "object",
                    "artifact_sha256": object_hash,
                    "dependency_complete": False,
                    "input_hashes": {},
                },
            },
        }
        (snapshot / ".wkc-cache-manifest.json").write_text(
            json.dumps(manifest, sort_keys=True) + "\n", encoding="utf-8"
        )
        manifest_file = self.root / ".cache-manifests" / "wkc-bootstrap-objects"
        manifest_file.parent.mkdir(parents=True)
        manifest_file.write_text(relative + "\n", encoding="utf-8")

        extra = self.build / "CMakeFiles" / "WebKitWKC.dir" / "not-in-snapshot.obj"
        extra.write_bytes(b"failed-or-unsaved-object")
        ninja_deps = (
            f"{relative}: #deps 2, deps mtime 0\n"
            f"  {source}\n"
            f"  {self.header}\n"
        )
        run_result = SimpleNamespace(returncode=0, stdout=ninja_deps, stderr="")
        output_dir = self.root / ".preflight-cache-next"
        real_run = preflight_cache.subprocess.run

        def run_ninja_only(command, *args, **kwargs):
            if command and command[0] == "ninja":
                return run_result
            return real_run(command, *args, **kwargs)

        with (
            patch.object(preflight_cache.subprocess, "run", side_effect=run_ninja_only),
            patch.object(preflight_cache, "compute_signature", return_value={"fixture": "same"}),
        ):
            preflight_cache.finalize_plan(
                self.root, self.build, manifest_file, snapshot, output_dir
            )

        plan = json.loads((output_dir / "plan.json").read_text(encoding="utf-8"))
        self.assertEqual(plan["all_cached_objects"], [relative])
        self.assertNotIn(extra.relative_to(self.build).as_posix(), plan["all_cached_objects"])
        self.assertEqual(
            plan["workspace_dependencies"],
            sorted([
                source.relative_to(self.root).as_posix(),
                self.header.relative_to(self.root).as_posix(),
            ]),
        )
        self.assertEqual(
            set(plan["workspace_fingerprints"]),
            {source.relative_to(self.root).as_posix()},
        )

    def test_finalize_rejects_object_bytes_that_do_not_match_snapshot_manifest(self) -> None:
        relative = self.object_file.relative_to(self.build).as_posix()
        snapshot = self.root / ".cmake-build-cache-next"
        snapshot.mkdir()
        (snapshot / ".wkc-cache-manifest.json").write_text(
            json.dumps({
                "schema_version": 1,
                "objects": {
                    relative: {
                        "kind": "object",
                        "artifact_sha256": "0" * 64,
                    },
                },
            }),
            encoding="utf-8",
        )
        (snapshot / ".wkc-bootstrap-objects").write_text(relative + "\n", encoding="utf-8")
        manifest_file = self.root / ".cache-manifests" / "wkc-bootstrap-objects"
        manifest_file.parent.mkdir(parents=True)
        manifest_file.write_text(relative + "\n", encoding="utf-8")
        staged = snapshot / relative
        staged.parent.mkdir(parents=True)
        staged.write_bytes(b"not-the-manifest-object")
        with self.assertRaisesRegex(ValueError, "fingerprint does not match"):
            preflight_cache.finalize_plan(
                self.root, self.build, manifest_file, snapshot, self.root / "out"
            )


if __name__ == "__main__":
    unittest.main()
