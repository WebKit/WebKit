#!/usr/bin/env python3
"""Tests for the persistent bootstrap-only WebKitWKC source inventory."""

from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path
from subprocess import CompletedProcess
from unittest.mock import patch

from wkc_source_inventory import (
    capture_inventory,
    finalize_inventory,
    load_inventory,
    prepare_inventory,
)


def write_build(build_dir: Path, outputs: list[str], *, full_profile: bool) -> None:
    build_dir.mkdir(parents=True, exist_ok=True)
    profile = "ON" if full_profile else "OFF"
    (build_dir / "CMakeCache.txt").write_text(
        f"WKC_ENABLE_FULL_WEBCORE:BOOL={profile}\n", encoding="utf-8"
    )
    entries = []
    for output in outputs:
        source = output.replace("CMakeFiles/WebKitWKC.dir/", "").replace(".obj", ".cpp")
        entries.append({
            "directory": str(build_dir),
            "file": str(Path(source)),
            "arguments": ["powerpc-eabi-g++", "-o", output, "-c", source],
        })
    (build_dir / "compile_commands.json").write_text(
        json.dumps(entries), encoding="utf-8"
    )


class WKCSourceInventoryTests(unittest.TestCase):
    def test_capture_preserves_only_bootstrap_compile_database_objects(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            bootstrap = root / "bootstrap"
            output = root / "cache" / ".wkc-bootstrap-inventory.json"
            outputs = [
                "CMakeFiles/WebKitWKC.dir/Source/WTF/wtf/Example.cpp.obj",
                "CMakeFiles/WebKitWKC.dir/Source/WebCore/html/HTMLExample.cpp.obj",
            ]
            write_build(bootstrap, outputs, full_profile=False)

            captured = capture_inventory(bootstrap, output)

            self.assertEqual(captured, outputs)
            self.assertEqual(load_inventory(output), outputs)

    def test_capture_rejects_full_profile_compile_database(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            build = root / "full"
            write_build(
                build,
                ["CMakeFiles/WebKitWKC.dir/Source/WebCore/html/Extra.cpp.obj"],
                full_profile=True,
            )
            with self.assertRaisesRegex(ValueError, "full-WebCore"):
                capture_inventory(build, root / "inventory.json")

    def test_prepare_uses_saved_wkc_inventory_not_full_engine_database_size(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            bootstrap = root / "bootstrap"
            full = root / "full"
            inventory_file = root / ".wkc-bootstrap-inventory.json"
            progress_file = root / "progress.json"
            targets_file = root / "targets.txt"
            wkc_outputs = [
                "CMakeFiles/WebKitWKC.dir/Source/WTF/wtf/Example.cpp.obj",
                "CMakeFiles/WebKitWKC.dir/Source/WebCore/html/HTMLExample.cpp.obj",
            ]
            write_build(bootstrap, wkc_outputs, full_profile=False)
            capture_inventory(bootstrap, inventory_file)
            write_build(
                full,
                wkc_outputs + [
                    "CMakeFiles/WebKitWKC.dir/Source/WebCore/css/FullOnly.cpp.obj",
                    "CMakeFiles/WebKitWKC.dir/Source/WebCore/dom/AnotherFullOnly.cpp.obj",
                ],
                full_profile=True,
            )

            prepared = prepare_inventory(
                full, inventory_file, progress_file, targets_file
            )

            self.assertEqual(prepared, wkc_outputs)
            self.assertEqual(
                json.loads(progress_file.read_text(encoding="utf-8")),
                [str(full / value) for value in wkc_outputs],
            )
            self.assertEqual(
                targets_file.read_text(encoding="utf-8"),
                "".join(f"{value}\n" for value in wkc_outputs),
            )

    def test_prepare_rejects_saved_objects_missing_from_active_graph(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            bootstrap = root / "bootstrap"
            full = root / "full"
            inventory_file = root / "inventory.json"
            write_build(
                bootstrap,
                ["CMakeFiles/WebKitWKC.dir/Source/WTF/wtf/Removed.cpp.obj"],
                full_profile=False,
            )
            capture_inventory(bootstrap, inventory_file)
            write_build(
                full,
                ["CMakeFiles/WebKitWKC.dir/Source/WebCore/html/OnlyFull.cpp.obj"],
                full_profile=True,
            )

            with self.assertRaisesRegex(ValueError, "absent from the active CMake graph"):
                prepare_inventory(
                    full, inventory_file, root / "progress.json", root / "targets.txt"
                )

    def test_finalize_writes_complete_manifest_only_after_ninja_is_clean(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            build = root / "build"
            inventory_file = root / "inventory.json"
            outputs = [
                "CMakeFiles/WebKitWKC.dir/Source/WTF/wtf/Example.cpp.obj",
                "CMakeFiles/WebKitWKC.dir/Source/WebCore/html/HTMLExample.cpp.obj",
            ]
            write_build(build, outputs, full_profile=True)
            inventory_file.write_text(
                json.dumps({
                    "format_version": 1,
                    "target": "WebKitWKC",
                    "objects": outputs,
                }),
                encoding="utf-8",
            )
            for output in outputs:
                target = build / output
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(b"compiled-object")
            manifest = build / ".wkc-bootstrap-objects"

            with patch(
                "wkc_source_inventory.subprocess.run",
                return_value=CompletedProcess([], 0, "ninja: no work to do.\n", ""),
            ):
                finalized = finalize_inventory(build, inventory_file, manifest)

            self.assertEqual(finalized, outputs)
            self.assertEqual(
                manifest.read_text(encoding="utf-8"),
                "".join(f"{value}\n" for value in outputs),
            )

    def test_inventory_rejects_paths_outside_wkc_target(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "inventory.json"
            path.write_text(
                json.dumps({
                    "format_version": 1,
                    "target": "WebKitWKC",
                    "objects": ["CMakeFiles/OtherTarget.dir/Other.cpp.obj"],
                }),
                encoding="utf-8",
            )
            with self.assertRaisesRegex(ValueError, "Not a WebKitWKC"):
                load_inventory(path)


if __name__ == "__main__":
    unittest.main()
