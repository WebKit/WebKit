#!/usr/bin/env python3
"""Tests for the successful WebKit preflight result cache."""

from __future__ import annotations

import hashlib
import sys
import tempfile
import unittest
from pathlib import Path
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
        self.object_file = self.build / "CMakeFiles" / "WebKitWKC.dir" / "one.obj"
        self.object_file.parent.mkdir(parents=True)
        self.object_file.write_bytes(b"object")
        self.archive = self.build / "libWebKitWKC.a"
        self.archive.write_bytes(b"archive")
        (self.build / ".wkc-cache-base-sha").write_text("baseline\n", encoding="utf-8")

    def tearDown(self) -> None:
        self.temporary.cleanup()

    def make_plan(self) -> dict:
        digest = hashlib.sha256(self.header.read_bytes()).hexdigest()
        relative_object = self.object_file.relative_to(self.build).as_posix()
        return {
            "schema_version": 1,
            "state": "unchanged",
            "signature": {"fixture": "same"},
            "workspace_fingerprints": {
                self.header.relative_to(self.root).as_posix(): digest,
            },
            "external_fingerprints": {},
            "object_outputs": [relative_object],
            "all_cached_objects": [relative_object],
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
        plan["object_outputs"].append(missing_object.relative_to(self.build).as_posix())
        plan["all_cached_objects"].append(missing_object.relative_to(self.build).as_posix())
        with patch.object(preflight_cache, "compute_signature", return_value={"fixture": "same"}):
            hit, reason = preflight_cache.check_plan(self.root, self.build, plan)
        self.assertTrue(hit, reason)
        self.assertIn("1/2 objects are present", reason)
        marker = self.root / ".cache-manifests" / "wkc-preflight-objects-safe"
        self.assertEqual(marker.read_text(encoding="utf-8"), "objects-preflighted\\n")

    def test_empty_object_cache_falls_back_to_normal_preflight(self) -> None:
        plan = self.make_plan()
        self.object_file.unlink()
        with patch.object(preflight_cache, "compute_signature", return_value={"fixture": "same"}):
            hit, reason = preflight_cache.check_plan(self.root, self.build, plan)
        self.assertFalse(hit)
        self.assertIn("object cache is empty", reason)
        marker = self.root / ".cache-manifests" / "wkc-preflight-objects-safe"
        self.assertEqual(marker.read_text(encoding="utf-8"), "not-approved\\n")


if __name__ == "__main__":
    unittest.main()
