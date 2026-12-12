#!/usr/bin/env python3
"""Build the selected OpenGL-to-GX2 objects through Ninja, not raw compiler calls."""

from __future__ import annotations

import argparse
import json
import os
import pathlib
import re
import shlex
import subprocess
import sys


SOURCE_PATHS = (
    "Source/WebKit/WKC/webkit/OpenGLToGX2Buffers.cpp",
    "Source/WebKit/WKC/webkit/OpenGLToGX2Capabilities.cpp",
    "Source/WebKit/WKC/webkit/OpenGLToGX2Driver.cpp",
    "Source/WebKit/WKC/webkit/OpenGLToGX2Framebuffers.cpp",
    "Source/WebKit/WKC/webkit/OpenGLToGX2Shaders.cpp",
    "Source/WebKit/WKC/webkit/OpenGLToGX2Textures.cpp",
    "Source/WebKit/WKC/webkit/OpenGLToGX2VertexArrays.cpp",
    "Source/WebKit/WKC/webkit/OpenGLToGX2WUTBackend.cpp",
    "Source/WebKit/WKC/webkit/OpenGLToGX2WUTResources.cpp",
)


def command_arguments(entry: dict) -> list[str]:
    if isinstance(entry.get("arguments"), list):
        return entry["arguments"]
    command = entry.get("command")
    if not isinstance(command, str):
        raise ValueError("A GX2 compile database entry has no compiler command.")
    return shlex.split(command)


def select_targets(
    commands: list[dict],
    workspace: pathlib.Path,
    build_dir: pathlib.Path,
    source_paths: tuple[str, ...] = SOURCE_PATHS,
) -> list[tuple[str, str]]:
    wanted = {
        (workspace / relative).resolve(): relative
        for relative in source_paths
    }
    selected: dict[pathlib.Path, tuple[str, str]] = {}

    for entry in commands:
        directory = pathlib.Path(entry.get("directory", workspace)).resolve()
        source = pathlib.Path(entry["file"])
        if not source.is_absolute():
            source = directory / source
        source = source.resolve()
        if source not in wanted:
            continue

        arguments = command_arguments(entry)
        output = None
        for index, argument in enumerate(arguments):
            if argument == "-o" and index + 1 < len(arguments):
                output = pathlib.Path(arguments[index + 1])
                if not output.is_absolute():
                    output = directory / output
                output = output.resolve()
                break
        if output is None:
            raise ValueError(f"No object output was found for {wanted[source]}.")

        try:
            relative_output = output.relative_to(build_dir).as_posix()
        except ValueError as error:
            raise ValueError(
                f"GX2 object output is outside the active build directory: {output}"
            ) from error
        if output.suffix not in (".obj", ".o"):
            raise ValueError(f"GX2 compile command has an unexpected output: {output}")
        if source in selected:
            raise ValueError(f"Duplicate compile database entries for {wanted[source]}.")
        selected[source] = (wanted[source], relative_output)

    missing = sorted(set(wanted) - set(selected))
    if missing:
        names = [wanted[source] for source in missing]
        raise ValueError(f"Missing GX2 compiler command(s) for {', '.join(names)}.")

    return sorted(selected.values(), key=lambda item: item[1])


def run(
    workspace: pathlib.Path,
    build_dir: pathlib.Path,
    source_paths: tuple[str, ...] = SOURCE_PATHS,
) -> int:
    workspace = workspace.resolve()
    build_dir = build_dir.resolve()
    if not build_dir.is_dir() or not (build_dir / "compile_commands.json").is_file():
        raise ValueError(f"The configured Ninja build directory is missing: {build_dir}")
    try:
        build_dir.relative_to(workspace)
    except ValueError as error:
        raise ValueError("The GX2 Ninja build directory must be inside the workspace.") from error

    compile_commands = json.loads(
        (build_dir / "compile_commands.json").read_text(encoding="utf-8")
    )
    selected = select_targets(compile_commands, workspace, build_dir, source_paths)
    targets = [target for _, target in selected]
    manifest = build_dir / ".wkc-preflight-verified-sources"
    log_path = workspace / "gx2-driver-crosscompile.log"
    if manifest.is_symlink():
        raise ValueError(f"Refusing to replace a symlinked GX2 validation manifest: {manifest}")
    manifest.write_text("", encoding="utf-8")

    command = ["ninja", "-C", str(build_dir), "-j", "1", "-k", "1", *targets]
    print(
        f"Building {len(targets)} OpenGL-to-GX2 object targets through Ninja "
        "(one compiler at a time; stop after the first failure).",
        flush=True,
    )
    result = subprocess.run(
        command,
        cwd=workspace,
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        check=False,
    )
    log = result.stdout or ""
    print(log, end="" if not log or log.endswith("\n") else "\n", flush=True)
    log_path.write_text("$ " + " ".join(command) + "\n" + log, encoding="utf-8")
    if result.returncode:
        print(
            f"::error::Ninja failed while building the GX2 object targets (exit {result.returncode}).",
            file=sys.stderr,
        )
        return result.returncode or 1

    missing_outputs = [
        relative_output for relative_output in targets
        if not (build_dir / relative_output).is_file()
    ]
    if missing_outputs:
        print(
            "::error::Ninja reported success but GX2 object output(s) are missing: "
            + ", ".join(missing_outputs),
            file=sys.stderr,
        )
        return 1

    # Confirm that Ninja itself now considers every selected object up to date.
    # This prevents the subsequent WKC target from compiling them again.
    preview_command = [
        "ninja", "-C", str(build_dir), "-n", "-d", "explain", *targets
    ]
    preview = subprocess.run(
        preview_command,
        cwd=workspace,
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        check=False,
    )
    preview_log = preview.stdout or ""
    with log_path.open("a", encoding="utf-8") as log_file:
        log_file.write("\n$ " + " ".join(preview_command) + "\n")
        log_file.write(preview_log)
    print(preview_log, end="" if not preview_log or preview_log.endswith("\n") else "\n")
    if preview.returncode:
        print("::error::Could not verify GX2 objects with a Ninja dry run.", file=sys.stderr)
        return preview.returncode or 1

    pending = [
        line for line in preview_log.splitlines()
        if re.search(r"Building (?:C|CXX) object .+?\.(?:obj|o)(?:\s|$)", line)
    ]
    if pending:
        print("::error::Ninja still considers GX2 object targets pending:", file=sys.stderr)
        for line in pending:
            print("  " + line, file=sys.stderr)
        return 1

    manifest.write_text(
        "".join(f"{source}\n" for source, _ in selected),
        encoding="utf-8",
    )
    print(
        f"GX2 validation complete: {len(targets)} objects are built and Ninja reports none pending.",
        flush=True,
    )
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--workspace",
        default=os.environ.get("GITHUB_WORKSPACE", str(pathlib.Path.cwd())),
    )
    parser.add_argument("--build-dir", default="build")
    args = parser.parse_args()

    workspace = pathlib.Path(args.workspace).resolve()
    build_dir = pathlib.Path(args.build_dir)
    if not build_dir.is_absolute():
        build_dir = workspace / build_dir
    try:
        return run(workspace, build_dir)
    except (OSError, ValueError, json.JSONDecodeError, subprocess.SubprocessError) as error:
        print(f"::error::{error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
