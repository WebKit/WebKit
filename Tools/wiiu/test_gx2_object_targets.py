#!/usr/bin/env python3
"""Tests for mapping the dedicated GX2 validation sources to Ninja objects."""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_gx2_objects


class GX2ObjectTargetTests(unittest.TestCase):
    def setUp(self) -> None:
        self.workspace = Path("/workspace").resolve()
        self.build = self.workspace / "build"

    def make_commands(self) -> list[dict]:
        commands = []
        for index, source in enumerate(build_gx2_objects.SOURCE_PATHS):
            commands.append({
                "directory": str(self.build),
                "file": str(self.workspace / source),
                "arguments": [
                    "powerpc-eabi-g++",
                    "-c",
                    str(self.workspace / source),
                    "-o",
                    str(self.build / "CMakeFiles" / "WebKitWKC.dir" / f"gx2-{index}.obj"),
                ],
            })
        return commands

    def test_maps_all_gx2_sources_to_targets_inside_the_build_directory(self) -> None:
        selected = build_gx2_objects.select_targets(
            self.make_commands(), self.workspace, self.build
        )
        self.assertEqual(len(selected), len(build_gx2_objects.SOURCE_PATHS))
        self.assertTrue(all(
            target.startswith("CMakeFiles/WebKitWKC.dir/")
            for _, target in selected
        ))

    def test_missing_source_command_is_rejected(self) -> None:
        with self.assertRaisesRegex(ValueError, "Missing GX2 compiler command"):
            build_gx2_objects.select_targets(
                self.make_commands()[:-1], self.workspace, self.build
            )

    def test_output_outside_build_directory_is_rejected(self) -> None:
        commands = self.make_commands()
        commands[0]["arguments"][-1] = "/tmp/outside.obj"
        with self.assertRaisesRegex(ValueError, "outside the active build directory"):
            build_gx2_objects.select_targets(commands, self.workspace, self.build)


if __name__ == "__main__":
    unittest.main()
