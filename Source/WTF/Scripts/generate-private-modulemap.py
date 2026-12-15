#!/usr/bin/env python3

import argparse
from fnmatch import fnmatch
import json
import os
import pathlib
import re
import sys


SPI_HEADER_RE = re.compile(r'^\s*(?:private\s+|textual\s+)*header\s+"([^"]+)"', re.MULTILINE)
MODULEMAP_KEYWORDS = {
    'config_macros', 'conflict', 'exclude', 'explicit', 'export', 'export_as',
    'extern', 'framework', 'header', 'link', 'module', 'private', 'requires',
    'system', 'textual', 'umbrella', 'use',
}


def parse_spi_headers(modulemap: str) -> set[str]:
    return {match.group(1) for match in SPI_HEADER_RE.finditer(modulemap)}


def collect_private_headers_from_vfs(vfs_path: str) -> list[str]:
    excluded_patterns = os.environ.get('EXCLUDED_SOURCE_FILE_NAMES', '').split()
    with open(vfs_path, 'r', encoding='utf-8') as vfs_fd:
        try:
            product_headers = json.load(vfs_fd)
        except json.JSONDecodeError:
            import yaml
            vfs_fd.seek(0)
            product_headers = yaml.safe_load(vfs_fd)

    headers = []
    for root in product_headers.get('roots', []):
        root_name = root.get('name', '').rstrip('/')
        if not root_name.endswith('/PrivateHeaders') and root_name != 'PrivateHeaders':
            continue
        for entry in root.get('contents', []):
            name = entry['name']
            source_path = entry.get('external-contents', name)
            if not name.endswith('.h'):
                continue
            if any(fnmatch(source_path, f'*{pattern}') for pattern in excluded_patterns):
                continue
            headers.append(name)
    return headers


def collect_private_headers_from_dir(headers_dir: str) -> list[str]:
    headers = []
    for dirpath, _, filenames in os.walk(headers_dir):
        for filename in filenames:
            if not filename.endswith('.h'):
                continue
            full_path = os.path.join(dirpath, filename)
            rel_path = os.path.relpath(full_path, headers_dir).replace(os.sep, '/')
            headers.append(rel_path)
    return headers


def collect_private_headers_from_list(list_path: str) -> list[str]:
    headers = []
    with open(list_path, 'r', encoding='utf-8') as list_fd:
        for line in list_fd:
            name = line.strip()
            if name.endswith('.h'):
                headers.append(name)
    return headers


def submodule_name_for_header(header: str, used_names: dict[str, str]) -> str:
    stem = header.removesuffix('.h')
    ident = re.sub(r'[^A-Za-z0-9_]', '_', stem)
    if not ident or ident[0].isdigit() or ident in MODULEMAP_KEYWORDS:
        ident = f'_{ident}'
    if ident in used_names:
        raise ValueError(f'Submodule name collision for "{ident}": "{used_names[ident]}" and "{header}"')
    used_names[ident] = header
    return ident


def render_spi_modulemap(base_modulemap: str, internal_headers: list[str]) -> str:
    if not internal_headers:
        return base_modulemap

    closing_brace = base_modulemap.rfind('}')
    if closing_brace == -1:
        raise ValueError('Input module map is missing a closing brace')

    prefix = base_modulemap[:closing_brace].rstrip()
    suffix = base_modulemap[closing_brace:]
    excluded = '\n'.join(f'    exclude header "{header}"' for header in internal_headers)
    return f'{prefix}\n\n{excluded}\n{suffix}'


def render_internal_modulemap(module_name: str, internal_headers: list[str]) -> str:
    used_names: dict[str, str] = {}
    lines = [
        f'module {module_name} [system] {{',
        '    requires cplusplus',
        '',
    ]
    for header in internal_headers:
        mod_name = submodule_name_for_header(header, used_names)
        lines.append(f'    module {mod_name} {{')
        lines.append(f'        header "{header}"')
        lines.append('        export *')
        lines.append('    }')
    lines.append('}')
    return '\n'.join(lines) + '\n'


def write_if_changed(output_path: pathlib.Path, content: str) -> None:
    output_path.parent.mkdir(parents=True, exist_ok=True)
    if output_path.exists() and output_path.read_text(encoding='utf-8') == content:
        return
    output_path.write_text(content, encoding='utf-8')


def main() -> int:
    parser = argparse.ArgumentParser(
        description='Generate SPI module.private.modulemap and a companion internal module map for non-SPI private headers.'
    )
    parser.add_argument('--input', required=True, type=pathlib.Path, help='Path to base SPI module map')
    parser.add_argument('--spi-output', required=True, type=pathlib.Path, help='Output path for module.private.modulemap')
    parser.add_argument('--internal-output', required=True, type=pathlib.Path, help='Output path for companion internal module map')
    parser.add_argument('--internal-module', required=True, help='Top-level module name for the internal module map')
    parser.add_argument('--from-list', help='Path to newline-delimited list of private header paths')
    parser.add_argument('--from-vfs', help='Path to all-product-headers.yaml VFS file')
    parser.add_argument('--from-dir', help='Path to installed PrivateHeaders directory (fallback)')
    args = parser.parse_args()

    base_modulemap = args.input.read_text(encoding='utf-8')
    spi_headers = parse_spi_headers(base_modulemap)

    if args.from_list and os.path.isfile(args.from_list):
        all_private_headers = collect_private_headers_from_list(args.from_list)
    elif args.from_vfs and os.path.isfile(args.from_vfs):
        all_private_headers = collect_private_headers_from_vfs(args.from_vfs)
    elif args.from_dir and os.path.isdir(args.from_dir):
        all_private_headers = collect_private_headers_from_dir(args.from_dir)
    else:
        raise SystemExit('error: requires an existing --from-list, --from-vfs, or --from-dir input')

    internal_headers = sorted({header for header in all_private_headers if header not in spi_headers})

    write_if_changed(args.spi_output, render_spi_modulemap(base_modulemap, internal_headers))
    write_if_changed(args.internal_output, render_internal_modulemap(args.internal_module, internal_headers))
    return 0


if __name__ == '__main__':
    sys.exit(main())
