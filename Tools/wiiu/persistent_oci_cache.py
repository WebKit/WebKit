#!/usr/bin/env python3
"""Store the workflow's reusable build caches in one OCI image on GHCR.

The image has one independently content-addressed layer per cache family. This
keeps a cache update from re-uploading unrelated caches. Cache directories are
restored into the workspace only at their individual workflow restore points.
"""

from __future__ import annotations

import argparse
import gzip
import hashlib
import io
import json
import os
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path, PurePosixPath

CACHE_NAMES = (
    "ccache",
    "generated-webcore",
    "generated-jsc",
    "generated-llint",
    "cmake-build",
    "cafeglsl",
    "libwebrtc",
)
# Remove the obsolete standalone preflight-plan layer from existing images.
OBSOLETE_CACHE_NAMES = ("preflight",)
OCI_LAYOUT_VERSION = {"imageLayoutVersion": "1.0.0"}
OCI_CONFIG_MEDIA_TYPE = "application/vnd.oci.image.config.v1+json"
OCI_MANIFEST_MEDIA_TYPE = "application/vnd.oci.image.manifest.v1+json"
OCI_LAYER_MEDIA_TYPE = "application/vnd.oci.image.layer.v1.tar+gzip"
OCI_CREATED = "1970-01-01T00:00:00Z"
CACHE_LAYER_ANNOTATION = "io.github.webkit-wiiu.cache.name"
CACHE_IMAGE_PREFIX = "opt/webkit-wiiu-cache"
CACHE_HISTORY_PREFIX = "Persistent WebKit Wii U cache layer: "


def run(command: list[str], *, check: bool = True) -> subprocess.CompletedProcess[str]:
    result = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.stdout:
        print(result.stdout, end="" if result.stdout.endswith("\n") else "\n")
    if check and result.returncode:
        safe_command = command.copy()
        for flag in ("--creds", "--src-creds", "--dest-creds"):
            if flag in safe_command:
                index = safe_command.index(flag)
                if index + 1 < len(safe_command):
                    safe_command[index + 1] = "<redacted>"
        raise RuntimeError(f"Command failed ({result.returncode}): {' '.join(safe_command)}")
    return result


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def write_json(path: Path, value: dict) -> bytes:
    payload = (json.dumps(value, sort_keys=True, separators=(",", ":")) + "\n").encode()
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(payload)
    return payload


def output_values(path: str | None, values: dict[str, str]) -> None:
    if not path:
        return
    with Path(path).open("a", encoding="utf-8") as output:
        for key, value in values.items():
            output.write(f"{key}={value}\n")


def safe_extract(layer: tarfile.TarFile, destination: Path) -> None:
    root = destination.resolve()
    members = layer.getmembers()
    for member in members:
        name = PurePosixPath(member.name)
        if name.is_absolute() or ".." in name.parts:
            raise ValueError(f"Unsafe path in cache image layer: {member.name}")
        target = (root / Path(*name.parts)).resolve()
        if target != root and root not in target.parents:
            raise ValueError(f"Cache image path escapes extraction root: {member.name}")
        if member.isdev() or member.isfifo():
            raise ValueError(f"Unsupported special file in cache image: {member.name}")
        if member.issym() or member.islnk():
            link = PurePosixPath(member.linkname)
            if link.is_absolute():
                # Absolute symbolic links are valid cache contents (for example,
                # a venv's python3 link to /usr/bin/python3). Preserve the link;
                # it is not dereferenced while copying cache files. Absolute hard
                # links are not needed and are rejected.
                if member.islnk():
                    raise ValueError(f"Absolute hard link in cache image: {member.name}")
                continue
            link_base = target.parent if member.issym() else root
            linked = (link_base / Path(*link.parts)).resolve()
            if linked != root and root not in linked.parents:
                raise ValueError(f"Cache image link escapes extraction root: {member.name}")
    layer.extractall(destination, members=members)


def pull_cache(args: argparse.Namespace) -> int:
    root = Path(args.root)
    root.mkdir(parents=True, exist_ok=True)
    if any(root.iterdir()):
        raise ValueError(f"Cache staging directory is not empty: {root}")

    # The job is already running inside the combined image. Its cache layers
    # are mounted at this path by the container runtime, so do not download
    # the same image a second time just to extract its cache directories.
    embedded_root = Path("/") / CACHE_IMAGE_PREFIX
    embedded_cache = embedded_root / "cache"
    embedded_metadata = embedded_root / "metadata"
    restored = 0

    for name in CACHE_NAMES:
        cache_source = embedded_cache / name
        metadata_source = embedded_metadata / f"{name}.json"
        if not cache_source.is_dir() or not metadata_source.is_file():
            continue
        destination = root / "cache" / name
        metadata_destination = root / "metadata" / f"{name}.json"
        destination.parent.mkdir(parents=True, exist_ok=True)
        metadata_destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copytree(cache_source, destination, symlinks=True)
        shutil.copy2(metadata_source, metadata_destination)
        restored += 1

    # Force the next normal cache publication to remove obsolete layers from
    # the existing combined image, even when no active cache contents changed.
    for name in OBSOLETE_CACHE_NAMES:
        if (embedded_cache / name).is_dir() or (embedded_metadata / f"{name}.json").is_file():
            (root / ".changed").write_text("remove obsolete cache layer\n", encoding="utf-8")
            print(f"Marked obsolete cache layer for removal: {name}")

    print(f"Copied {restored} cache families from the pulled runnable image into workflow staging.")
    return 0


def restore_cache(args: argparse.Namespace) -> int:
    root = Path(args.root)
    source = root / "cache" / args.name
    metadata_path = root / "metadata" / f"{args.name}.json"
    destination = Path(args.destination)
    metadata = {}
    if metadata_path.is_file():
        metadata = json.loads(metadata_path.read_text(encoding="utf-8"))
    stored_key = metadata.get("key")
    found = source.is_dir()
    exact = found and (args.key is None or stored_key == args.key)
    allowed_fallback = found and args.allow_key_mismatch
    restored = exact or allowed_fallback

    if restored:
        if destination.exists() or destination.is_symlink():
            raise ValueError(f"Refusing to overwrite an existing restore destination: {destination}")
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copytree(source, destination, symlinks=True)
        if args.name == "cmake-build":
            restored_outputs = restore_ninja_output_mtimes(destination)
            print(f"Restored original Ninja output timestamps for {restored_outputs} cached build outputs.")
        print(f"Restored {args.name} cache to {destination} (stored key: {stored_key or 'unkeyed'}).")
    elif found:
        print(f"Skipped {args.name} cache because its key does not match (stored: {stored_key!r}, requested: {args.key!r}).")
    else:
        print(f"No {args.name} cache is present in the consolidated GHCR image.")

    output_values(args.github_output, {
        "cache-hit": "true" if exact else "false",
        "cache-restored": "true" if restored else "false",
    })
    return 0


def restore_ninja_output_mtimes(build_cache: Path) -> int:
    """Recover output mtimes from Ninja's build log for legacy normalized OCI layers.

    Older cache layers normalized every tar member to epoch zero. Ninja's log
    retains each successful output's original nanosecond mtime, so restore those
    timestamps before the incremental build evaluates the cached outputs.
    """
    log_path = build_cache / ".ninja_log"
    if not log_path.is_file():
        return 0

    restored = 0
    with log_path.open("r", encoding="utf-8", errors="replace") as log:
        for raw_line in log:
            line = raw_line.rstrip("\\r\\n")
            if not line or line.startswith("#"):
                continue
            fields = line.split("\\t")
            if len(fields) < 5:
                continue
            try:
                mtime_ns = int(fields[2])
            except ValueError:
                continue
            if mtime_ns <= 1:
                continue

            output = Path(fields[3])
            if output.is_absolute():
                try:
                    relative = output.relative_to(build_cache)
                except ValueError:
                    continue
            else:
                relative = output
            target = (build_cache / relative).resolve()
            if not target.is_relative_to(build_cache.resolve()) or not target.is_file():
                continue
            try:
                stat = target.stat()
                if stat.st_mtime_ns != mtime_ns:
                    os.utime(target, ns=(stat.st_atime_ns, mtime_ns))
                    restored += 1
            except OSError:
                continue
    return restored


def normalize_tar_info(info: tarfile.TarInfo, mtime_ns: int | None = None) -> tarfile.TarInfo:
    info.uid = 0
    info.gid = 0
    info.uname = ""
    info.gname = ""
    # Preserve build-output timestamps: Ninja uses them to decide whether cached
    # objects are current. Ownership normalization is safe; timestamp normalization
    # makes every restored object appear older than every checked-out source file.
    info.mtime = (mtime_ns / 1_000_000_000) if mtime_ns is not None else 0
    info.pax_headers = {}
    return info


def add_path_to_tar(archive: tarfile.TarFile, path: Path, archive_name: str) -> None:
    info = normalize_tar_info(
        archive.gettarinfo(str(path), arcname=archive_name),
        path.lstat().st_mtime_ns,
    )
    if info.isdir() or info.issym():
        archive.addfile(info)
    elif info.isreg():
        with path.open("rb") as stream:
            archive.addfile(info, stream)
    else:
        raise ValueError(f"Unsupported file type in cache directory: {path}")


def write_blob(layout: Path, data: bytes) -> dict:
    checksum = digest(data)
    blob = layout / "blobs" / "sha256" / checksum
    blob.parent.mkdir(parents=True, exist_ok=True)
    blob.write_bytes(data)
    return {"digest": f"sha256:{checksum}", "size": len(data)}


def safe_skopeo_command(command: list[str]) -> list[str]:
    safe = command.copy()
    for flag in ("--creds", "--src-creds", "--dest-creds"):
        if flag in safe:
            index = safe.index(flag)
            if index + 1 < len(safe):
                safe[index + 1] = "<redacted>"
    return safe


def copy_image_to_layout(
    source: str,
    layout: Path,
    reference: str,
    *,
    credentials: str | None = None,
    optional: bool = False,
) -> bool:
    if layout.exists():
        shutil.rmtree(layout)
    layout.parent.mkdir(parents=True, exist_ok=True)
    command = ["skopeo", "copy"]
    if credentials and source.startswith("docker://"):
        command.extend(["--src-creds", credentials])
    command.extend([source, f"oci:{layout}:{reference}"])
    result = run(command, check=False)
    if result.returncode:
        detail = result.stdout.lower()
        missing = any(
            token in detail
            for token in ("manifest unknown", "name unknown", "404", "not found", "does not exist")
        )
        if optional and missing:
            print(f"Optional image is not present: {source}")
            return False
        raise RuntimeError(
            f"Could not copy OCI image ({result.returncode}): {' '.join(safe_skopeo_command(command))}"
        )
    return True


def read_oci_image(layout: Path, reference: str) -> tuple[dict, dict, dict, dict]:
    index_path = layout / "index.json"
    if not index_path.is_file():
        raise ValueError(f"OCI image layout has no index.json: {layout}")
    index = json.loads(index_path.read_text(encoding="utf-8"))
    descriptors = index.get("manifests", [])
    if not descriptors:
        raise ValueError(f"OCI image has no manifest descriptors: {layout}")

    descriptor = next(
        (
            item for item in descriptors
            if item.get("annotations", {}).get("org.opencontainers.image.ref.name") == reference
        ),
        None,
    )
    if descriptor is None:
        descriptor = next(
            (
                item for item in descriptors
                if item.get("platform", {}).get("os") == "linux"
                and item.get("platform", {}).get("architecture") == "amd64"
            ),
            descriptors[0],
        )

    manifest_digest = descriptor["digest"].split(":", 1)[1]
    manifest_path = layout / "blobs" / "sha256" / manifest_digest
    if not manifest_path.is_file():
        raise ValueError(f"OCI image manifest blob is missing: {manifest_digest}")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))

    config_digest = manifest["config"]["digest"].split(":", 1)[1]
    config_path = layout / "blobs" / "sha256" / config_digest
    if not config_path.is_file():
        raise ValueError(f"OCI image config blob is missing: {config_digest}")
    config = json.loads(config_path.read_text(encoding="utf-8"))

    layers = manifest.get("layers", [])
    diff_ids = config.get("rootfs", {}).get("diff_ids", [])
    if len(layers) != len(diff_ids):
        raise ValueError(
            f"OCI image layer/config mismatch: {len(layers)} manifest layers, {len(diff_ids)} rootfs diff IDs."
        )
    return index, descriptor, manifest, config


def write_oci_image(
    layout: Path,
    reference: str,
    index: dict,
    original_descriptor: dict,
    manifest: dict,
    config: dict,
) -> None:
    config_bytes = (json.dumps(config, sort_keys=True, separators=(",", ":")) + "\n").encode()
    config_descriptor = write_blob(layout, config_bytes)
    config_descriptor["mediaType"] = manifest.get("config", {}).get(
        "mediaType", OCI_CONFIG_MEDIA_TYPE
    )
    manifest["config"] = config_descriptor

    manifest_bytes = (json.dumps(manifest, sort_keys=True, separators=(",", ":")) + "\n").encode()
    manifest_descriptor = write_blob(layout, manifest_bytes)
    manifest_descriptor["mediaType"] = manifest.get("mediaType", OCI_MANIFEST_MEDIA_TYPE)

    index_descriptor = dict(original_descriptor)
    index_descriptor.update(manifest_descriptor)
    annotations = dict(original_descriptor.get("annotations", {}))
    annotations["org.opencontainers.image.ref.name"] = reference
    index_descriptor["annotations"] = annotations

    new_index = {"schemaVersion": index.get("schemaVersion", 2), "manifests": [index_descriptor]}
    if "mediaType" in index:
        new_index["mediaType"] = index["mediaType"]
    write_json(layout / "index.json", new_index)


def extract_cache_layers(layout: Path, root: Path, *, only_missing: bool = False) -> int:
    _, _, manifest, _ = read_oci_image(layout, "image")
    restored = 0
    for layer_descriptor in manifest.get("layers", []):
        name = layer_descriptor.get("annotations", {}).get(CACHE_LAYER_ANNOTATION)
        if name not in CACHE_NAMES:
            continue
        destination = root / "cache" / name
        metadata_destination = root / "metadata" / f"{name}.json"
        if only_missing and destination.is_dir() and metadata_destination.is_file():
            continue

        layer_digest = layer_descriptor["digest"].split(":", 1)[1]
        layer_path = layout / "blobs" / "sha256" / layer_digest
        if not layer_path.is_file():
            raise ValueError(f"OCI cache layer is missing: {layer_digest}")

        with tempfile.TemporaryDirectory(prefix=f"webkit-cache-layer-{name}-") as temporary:
            extracted = Path(temporary)
            with layer_path.open("rb") as stream:
                with tarfile.open(fileobj=stream, mode="r:*") as layer:
                    safe_extract(layer, extracted)

            new_prefix = extracted / CACHE_IMAGE_PREFIX
            cache_source = new_prefix / "cache" / name
            metadata_source = new_prefix / "metadata" / f"{name}.json"
            if not cache_source.is_dir():
                # Read the previous cache-only snapshot format during migration.
                cache_source = extracted / "cache" / name
                metadata_source = extracted / "metadata" / f"{name}.json"
            if not cache_source.is_dir() or not metadata_source.is_file():
                raise ValueError(f"Cache layer {name} is missing its data or metadata.")

            if destination.exists() or destination.is_symlink():
                if destination.is_dir() and not destination.is_symlink():
                    shutil.rmtree(destination)
                else:
                    destination.unlink()
            if metadata_destination.exists() or metadata_destination.is_symlink():
                metadata_destination.unlink()

            destination.parent.mkdir(parents=True, exist_ok=True)
            metadata_destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copytree(cache_source, destination, symlinks=True)
            shutil.copy2(metadata_source, metadata_destination)
            restored += 1
    return restored


def append_cache_layers(layout: Path, reference: str, cache_root: Path) -> None:
    index, descriptor, manifest, config = read_oci_image(layout, reference)
    original_layers = manifest.get("layers", [])
    original_diff_ids = config["rootfs"]["diff_ids"]
    kept_layers = []
    kept_diff_ids = []

    for layer_descriptor, diff_id in zip(original_layers, original_diff_ids):
        name = layer_descriptor.get("annotations", {}).get(CACHE_LAYER_ANNOTATION)
        if name in (*CACHE_NAMES, *OBSOLETE_CACHE_NAMES):
            continue
        kept_layers.append(layer_descriptor)
        kept_diff_ids.append(diff_id)

    history = [
        entry for entry in config.get("history", [])
        if not str(entry.get("created_by", "")).startswith(CACHE_HISTORY_PREFIX)
    ]

    for name in CACHE_NAMES:
        cache_dir = cache_root / "cache" / name
        metadata_path = cache_root / "metadata" / f"{name}.json"
        if not cache_dir.is_dir() or not metadata_path.is_file():
            continue

        raw, compressed = make_layer(cache_root, name)
        layer_descriptor = write_blob(layout, compressed)
        layer_descriptor["mediaType"] = OCI_LAYER_MEDIA_TYPE
        layer_descriptor["annotations"] = {CACHE_LAYER_ANNOTATION: name}
        kept_layers.append(layer_descriptor)
        kept_diff_ids.append(f"sha256:{digest(raw)}")
        history.append({
            "created": OCI_CREATED,
            "created_by": f"{CACHE_HISTORY_PREFIX}{name}",
        })

    config["rootfs"]["type"] = "layers"
    config["rootfs"]["diff_ids"] = kept_diff_ids
    config["history"] = history
    manifest["layers"] = kept_layers
    write_oci_image(layout, reference, index, descriptor, manifest, config)


def publish_oci_layout(layout: Path, reference: str, image: str, credentials: str) -> None:
    run([
        "skopeo", "copy", "--dest-creds", credentials,
        f"oci:{layout}:{reference}", f"docker://{image}",
    ])


def make_layer(root: Path, name: str) -> tuple[bytes, bytes]:
    raw_stream = io.BytesIO()
    cache_dir = root / "cache" / name
    metadata_path = root / "metadata" / f"{name}.json"
    with tarfile.open(fileobj=raw_stream, mode="w", format=tarfile.PAX_FORMAT) as archive:
        paths = [cache_dir, *sorted(cache_dir.rglob("*"))]
        for path in paths:
            relative = path.relative_to(root).as_posix()
            add_path_to_tar(archive, path, f"{CACHE_IMAGE_PREFIX}/{relative}")
        metadata_bytes = metadata_path.read_bytes()
        metadata_info = tarfile.TarInfo(f"{CACHE_IMAGE_PREFIX}/metadata/{name}.json")
        metadata_info.size = len(metadata_bytes)
        metadata_info.mode = 0o644
        normalize_tar_info(metadata_info)
        archive.addfile(metadata_info, io.BytesIO(metadata_bytes))
    raw = raw_stream.getvalue()
    compressed = gzip.compress(raw, compresslevel=6, mtime=0)
    return raw, compressed


def update_cache(args: argparse.Namespace) -> int:
    root = Path(args.root)
    source = Path(args.source)
    if not source.is_dir() or source.is_symlink():
        if args.optional:
            print(f"Optional cache source is absent; keeping previous {args.name} snapshot.")
            return 0
        raise ValueError(f"Cache source directory is missing or invalid: {source}")

    destination = root / "cache" / args.name
    metadata_path = root / "metadata" / f"{args.name}.json"
    metadata = {"key": args.key}
    new_temp = destination.with_name(destination.name + ".new")
    if new_temp.exists():
        shutil.rmtree(new_temp)
    shutil.copytree(source, new_temp, symlinks=True)

    old_digest = None
    if destination.is_dir() and metadata_path.is_file():
        old_digest = make_layer(root, args.name)[1]
    old_metadata = (
        json.loads(metadata_path.read_text(encoding="utf-8"))
        if metadata_path.is_file() else None
    )

    destination.parent.mkdir(parents=True, exist_ok=True)
    if destination.exists():
        shutil.rmtree(destination)
    new_temp.rename(destination)
    metadata_path.parent.mkdir(parents=True, exist_ok=True)
    write_json(metadata_path, metadata)
    new_digest = make_layer(root, args.name)[1]
    if old_digest != new_digest or old_metadata != metadata:
        (root / ".changed").write_text("updated\n", encoding="utf-8")
        print(f"Updated {args.name} cache snapshot.")
    else:
        print(f"{args.name} cache is unchanged; retaining its existing layer.")
    return 0


def publish_cache(args: argparse.Namespace) -> int:
    root = Path(args.root)
    if not (root / ".changed").is_file():
        print("No cache layers changed; the combined GHCR image does not need republishing.")
        return 0

    with tempfile.TemporaryDirectory(prefix="webkit-cache-publish-") as temporary:
        layout = Path(temporary) / "oci"
        credentials = f"{args.username}:{args.password}"
        image = f"docker://{args.image}"
        if not copy_image_to_layout(image, layout, "image", credentials=credentials):
            raise RuntimeError("The combined GHCR toolchain/cache image is missing; refusing to publish cache-only data.")
        # The current workspace snapshot already contains every cache family
        # restored at job start plus updates collected during this run. Preserve
        # the current image's toolchain/config/BuildKit metadata and replace only
        # the cache-annotated OCI layers.
        append_cache_layers(layout, "image", root)
        publish_oci_layout(layout, "image", args.image, credentials)
        (root / ".changed").unlink(missing_ok=True)
        print(f"Published updated WebKit caches inside the runnable image {args.image}.")
    return 0


def assemble_image(args: argparse.Namespace) -> int:
    credentials = f"{args.username}:{args.password}"
    with tempfile.TemporaryDirectory(prefix="webkit-image-assemble-") as temporary:
        temporary_root = Path(temporary)
        base_layout = temporary_root / "base-oci"
        if not copy_image_to_layout(args.base_image, base_layout, "base"):
            raise RuntimeError("Could not load the freshly built toolchain image.")

        cache_root = temporary_root / "cache-data"
        cache_root.mkdir(parents=True, exist_ok=True)

        # Prefer cache layers already present in the previous combined image.
        if args.previous_image:
            previous_layout = temporary_root / "previous-combined-image"
            if copy_image_to_layout(
                args.previous_image, previous_layout, "image",
                credentials=credentials if args.previous_image.startswith("docker://") else None,
                optional=True,
            ):
                count = extract_cache_layers(previous_layout, cache_root)
                print(f"Recovered {count} cache families from the previous combined image.")

        # The old cache-only tag is a one-time migration source. Read it only
        # when the combined image is still missing one or more cache families.
        missing_families = [
            name for name in CACHE_NAMES
            if not (cache_root / "cache" / name).is_dir()
            or not (cache_root / "metadata" / f"{name}.json").is_file()
        ]
        if args.legacy_cache_image and missing_families:
            legacy_layout = temporary_root / "legacy-cache-image"
            if copy_image_to_layout(
                args.legacy_cache_image, legacy_layout, "image",
                credentials=credentials if args.legacy_cache_image.startswith("docker://") else None,
                optional=True,
            ):
                count = extract_cache_layers(legacy_layout, cache_root, only_missing=True)
                print(f"Migrated {count} missing cache families from the old snapshot.")

        append_cache_layers(base_layout, "base", cache_root)
        publish_oci_layout(base_layout, "base", args.image, credentials)
        count = sum(
            1 for name in CACHE_NAMES
            if (cache_root / "cache" / name).is_dir()
            and (cache_root / "metadata" / f"{name}.json").is_file()
        )
        print(f"Published one runnable image with the toolchain and {count} persistent cache families: {args.image}")
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="command", required=True)

    pull = subparsers.add_parser("pull", help="pull the consolidated GHCR image into local cache staging")
    pull.add_argument("--root", required=True)
    pull.set_defaults(function=pull_cache)

    restore = subparsers.add_parser("restore", help="restore one cache at its workflow restore point")
    restore.add_argument("--root", required=True)
    restore.add_argument("--name", choices=CACHE_NAMES, required=True)
    restore.add_argument("--destination", required=True)
    restore.add_argument("--key")
    restore.add_argument("--allow-key-mismatch", action="store_true")
    restore.add_argument("--github-output")
    restore.set_defaults(function=restore_cache)

    update = subparsers.add_parser("update", help="merge a new cache directory into the local image snapshot")
    update.add_argument("--root", required=True)
    update.add_argument("--name", choices=CACHE_NAMES, required=True)
    update.add_argument("--source", required=True)
    update.add_argument("--key")
    update.add_argument("--optional", action="store_true")
    update.set_defaults(function=update_cache)

    publish = subparsers.add_parser("publish", help="publish the changed consolidated cache image to GHCR")
    publish.add_argument("--root", required=True)
    publish.add_argument("--image", required=True)
    publish.add_argument("--username", required=True)
    publish.add_argument("--password", required=True)
    publish.set_defaults(function=publish_cache)
    assemble = subparsers.add_parser(
        "assemble",
        help="merge the toolchain image and existing cache layers into one runnable GHCR image",
    )
    assemble.add_argument("--base-image", required=True, help="fresh toolchain image source, such as docker-daemon:...")
    assemble.add_argument("--previous-image", help="previous combined image source, such as docker://...")
    assemble.add_argument("--legacy-cache-image", help="old cache-only image source to migrate once")
    assemble.add_argument("--image", required=True, help="destination GHCR image without docker://")
    assemble.add_argument("--username", required=True)
    assemble.add_argument("--password", required=True)
    assemble.set_defaults(function=assemble_image)

    return parser


def main() -> int:
    args = build_parser().parse_args()
    try:
        return args.function(args)
    except (OSError, ValueError, RuntimeError, KeyError, json.JSONDecodeError, tarfile.TarError) as error:
        print(f"::error::{error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
