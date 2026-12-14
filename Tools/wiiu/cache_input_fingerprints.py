#!/usr/bin/env python3
"""Content fingerprints for external compiler inputs in restored WebKit caches."""

from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path

FINGERPRINT_FILENAME = ".wkc-external-input-hashes.json"
SCHEMA_VERSION = 1


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def fingerprint_paths(paths: set[Path]) -> dict[str, str]:
    """Hash existing dependency files using their canonical absolute paths."""
    fingerprints: dict[str, str] = {}
    for path in sorted({item.resolve() for item in paths}, key=str):
        if path.is_file():
            fingerprints[str(path)] = sha256_file(path)
    return fingerprints


def load_fingerprints(path: Path) -> dict[str, str] | None:
    """Load saved fingerprints, returning None when migrating a pre-fingerprint cache."""
    if not path.is_file():
        return None
    try:
        payload = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise ValueError(f"Could not read external compiler-input fingerprints from {path}: {error}") from error

    if not isinstance(payload, dict) or payload.get("schema_version") != SCHEMA_VERSION:
        raise ValueError(f"External compiler-input fingerprint schema is invalid: {path}")
    files = payload.get("files")
    if not isinstance(files, dict):
        raise ValueError(f"External compiler-input fingerprint file map is invalid: {path}")

    fingerprints: dict[str, str] = {}
    for name, digest in files.items():
        if not isinstance(name, str) or not name.startswith("/") or not isinstance(digest, str):
            raise ValueError(f"Invalid external compiler-input fingerprint entry in {path}: {name!r}")
        if len(digest) != 64 or any(character not in "0123456789abcdef" for character in digest):
            raise ValueError(f"Invalid SHA-256 fingerprint for external compiler input: {name}")
        fingerprints[name] = digest
    return fingerprints


def plan_timestamp_normalization(
    current: dict[str, str],
    previous: dict[str, str] | None,
    *,
    allow_legacy_migration: bool = False,
) -> tuple[set[str], set[str]]:
    """Return unchanged inputs safe to normalize and changed/untracked inputs to leave newer."""
    if previous is None:
        if allow_legacy_migration:
            return set(current), set()
        return set(), set(current)

    unchanged = {
        name for name, digest in current.items()
        if previous.get(name) == digest
    }
    changed_or_new = set(current) - unchanged
    return unchanged, changed_or_new


def normalize_cached_output_timestamps(
    outputs: set[Path],
    invalidated_outputs: set[Path],
    input_mtime_ns: int,
) -> int:
    """Move verified cached objects just newer than normalized inputs.

    OCI cache layers deliberately use deterministic zero mtimes. Normalizing
    unchanged source/header mtimes alone therefore still leaves restored object
    files stale. Call only after dependency contents are checked and outputs
    affected by changed dependencies have been excluded.
    """
    target_mtime_ns = max(2, input_mtime_ns + 1)
    normalized = 0
    for output in sorted(outputs - invalidated_outputs, key=str):
        try:
            stat = output.stat()
            if stat.st_mtime_ns <= input_mtime_ns:
                os.utime(output, ns=(stat.st_atime_ns, target_mtime_ns))
                normalized += 1
        except FileNotFoundError:
            continue
    return normalized


def write_fingerprints(path: Path, fingerprints: dict[str, str]) -> None:
    """Atomically persist the content baseline with deterministic JSON ordering."""
    path.parent.mkdir(parents=True, exist_ok=True)
    payload = {
        "schema_version": SCHEMA_VERSION,
        "files": {name: fingerprints[name] for name in sorted(fingerprints)},
    }
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_text(
        json.dumps(payload, indent=2, sort_keys=True) + "\n",
        encoding="utf-8",
    )
    os.replace(temporary, path)
