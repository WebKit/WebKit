#!/usr/bin/env python3
#
# Copyright (C) 2026 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
# 1.  Redistributions of source code must retain the above copyright
#     notice, this list of conditions and the following disclaimer.
# 2.  Redistributions in binary form must reproduce the above copyright
#     notice, this list of conditions and the following disclaimer in the
#     documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND
# ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
# ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
# SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
# CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
# OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

import argparse
import json
import os
import re
import sys

# Generates amended copies of two of the Swift Windows SDK's module maps, plus a
# clang VFS overlay that mounts them, for Swift's clang importer.
#
# vcruntime.modulemap wraps the MSVC STL, but its `std` module names only a few of
# the STL's __msvc_*.hpp internal headers. Each of the others is compiled into
# whichever module includes it first, so other modules can't see what it declares.
# The additions have to go inside `std._Private` rather than into a separate module
# of our own: these headers include other STL headers, and STL headers include them,
# so a separate top-level module would form a cyclic dependency with `std`.
#
# winsdk_um.modulemap, since Swift 6.4, declares <sdkddkver.h> in a WinSDK submodule
# but still not <windef.h>. (Newer toolchains split it into um.modulemap and
# shared.modulemap; this leaves those alone.) <windows.h> isn't modular either, and includes
# <sdkddkver.h> before <windef.h>, so a module that includes <windows.h> loads the
# WinSDK module before <windows.h> gets to <windef.h>. WinSDK's own build has
# included <windef.h> already, and as it is `#pragma once`, clang skips it, so its
# declarations, such as HWND, are only in a WinSDK submodule that the including
# module doesn't import. Declaring <windef.h> in a submodule of its own makes that
# #include import it instead.
#
# Swift's clang importer mounts the SDK's vcruntime.modulemap over the MSVC include
# directory, and its winsdk_um.modulemap over the Windows SDK's um directory, with
# its own overlay. Before Swift 6.4, ours is layered above it, so mounting the
# amended vcruntime.modulemap over the MSVC include directory is enough. Since
# Swift 6.4, its overlay is layered above ours, so its mappings win, but it reads
# the SDK's files through the overlays below it, so ours also mounts each amended
# copy over the SDK's original.
#
# Writes the amended module maps and vfs-overlay.yaml into --output-dir, and prints
# the path of the overlay to stdout for cmake to put on the importer's command line.
# Prints nothing if neither module map needs amending.

# An aggregate that pulls in the whole STL; giving it a module of its own is not useful.
EXCLUDED_HEADERS = frozenset(['__msvc_all_public_headers.hpp'])

# `module _Private [system] {` inside the `std` module, plus any `requires` lines that
# open it, so that the additions land after them. Anchoring on the containing submodule
# rather than on one of its entries keeps this working if the SDK reshuffles which
# __msvc_*.hpp headers it happens to name.
PRIVATE_MODULE_RE = re.compile(
    r'^(?P<indent>[ \t]*)module _Private\b[^\n]*\{[ \t]*\n'
    r'(?:[ \t]*(?:requires[^\n]*)?\n)*', re.MULTILINE)

WINSDK_MODULE_RE = re.compile(r'^module WinSDK\b[^\n{]*\{', re.MULTILINE)

WINDEF_HEADER = '../shared/windef.h'


def declared_headers(modulemap_text):
    return frozenset(re.findall(r'header\s+"([^"]+)"', modulemap_text))


def amend_vcruntime_modulemap(modulemap_text, headers):
    already_declared = declared_headers(modulemap_text)
    missing = sorted(h for h in headers if h not in already_declared and h not in EXCLUDED_HEADERS)
    if not missing:
        return modulemap_text, []

    match = PRIVATE_MODULE_RE.search(modulemap_text)
    if not match:
        raise ValueError("could not find the `module _Private` block to extend")

    indent = match.group('indent') + '  '
    additions = ''
    for header in missing:
        module_name = os.path.splitext(header)[0]
        additions += '%sexplicit module %s {\n' % (indent, module_name)
        additions += '%s  header "%s"\n' % (indent, header)
        additions += '%s  export *\n' % indent
        additions += '%s}\n\n' % indent

    insertion_point = match.end()
    return modulemap_text[:insertion_point] + additions + modulemap_text[insertion_point:], missing


def amend_winsdk_modulemap(modulemap_text):
    # Nothing to do if the SDK declares <windef.h> itself, or if it doesn't declare
    # <sdkddkver.h>, in which case <windows.h> doesn't load WinSDK before <windef.h>.
    already_declared = {os.path.basename(h).lower() for h in declared_headers(modulemap_text)}
    if 'windef.h' in already_declared or 'sdkddkver.h' not in already_declared:
        return modulemap_text, []

    match = WINSDK_MODULE_RE.search(modulemap_text)
    if not match:
        raise ValueError("could not find the `module WinSDK` block to extend")

    # The module maps have no braces in comments or strings, so counting them finds
    # the end of the block.
    depth = 0
    for index in range(match.end() - 1, len(modulemap_text)):
        if modulemap_text[index] == '{':
            depth += 1
        elif modulemap_text[index] == '}':
            depth -= 1
            if not depth:
                break
    else:
        raise ValueError("could not find the end of the `module WinSDK` block")

    addition = '\n  module WinDef {\n    header "%s"\n    export *\n  }\n' % WINDEF_HEADER
    return modulemap_text[:index] + addition + modulemap_text[index:], [WINDEF_HEADER]


def write_if_changed(path, contents):
    try:
        with open(path, 'r') as f:
            if f.read() == contents:
                return False
    except OSError:
        pass
    with open(path, 'w') as f:
        f.write(contents)
    return True


def vfs_overlay(mounts):
    # One root per directory, as both SDK module maps are in the same one.
    roots = {}
    for path, modulemap_path in mounts:
        directory, name = os.path.split(os.path.normpath(path))
        directory = directory.replace('\\', '/')
        root = roots.setdefault(directory.lower(), {'name': directory, 'type': 'directory', 'contents': []})
        root['contents'].append({
            'name': name,
            'type': 'file',
            'external-contents': modulemap_path.replace('\\', '/'),
        })
    return {
        'version': 0,
        'case-sensitive': 'false',
        'roots': list(roots.values()),
    }


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vcruntime-modulemap', required=True,
                        help='the Swift SDK\'s usr/share/vcruntime.modulemap')
    parser.add_argument('--winsdk-modulemap',
                        help='the Swift SDK\'s usr/share/winsdk_um.modulemap, if it has one')
    parser.add_argument('--msvc-include-dir', required=True,
                        help='the MSVC include directory to mount the amended vcruntime.modulemap over')
    parser.add_argument('--output-dir', required=True,
                        help='where to write the amended module maps and vfs-overlay.yaml')
    parser.add_argument('--headers', nargs='*', default=[], metavar='HEADER',
                        help='__msvc_*.hpp header names, relative to --msvc-include-dir')
    args = parser.parse_args(argv[1:])

    if not args.headers:
        raise ValueError('no __msvc_*.hpp headers found in %s' % args.msvc_include_dir)

    with open(args.vcruntime_modulemap, 'r') as f:
        vcruntime, vcruntime_added = amend_vcruntime_modulemap(f.read(), args.headers)
    winsdk, winsdk_added = None, []
    if args.winsdk_modulemap:
        with open(args.winsdk_modulemap, 'r') as f:
            winsdk, winsdk_added = amend_winsdk_modulemap(f.read())

    if not vcruntime_added and not winsdk_added:
        print('no module map needs amending', file=sys.stderr)
        return 0

    os.makedirs(args.output_dir, exist_ok=True)
    mounts = []
    wrote = False
    if vcruntime_added:
        path = os.path.join(args.output_dir, 'vcruntime.modulemap')
        wrote |= write_if_changed(path, vcruntime)
        mounts += [(os.path.join(args.msvc_include_dir, 'module.modulemap'), path), (args.vcruntime_modulemap, path)]
    if winsdk_added:
        path = os.path.join(args.output_dir, 'winsdk_um.modulemap')
        wrote |= write_if_changed(path, winsdk)
        mounts.append((args.winsdk_modulemap, path))

    overlay_path = os.path.join(args.output_dir, 'vfs-overlay.yaml')
    wrote |= write_if_changed(overlay_path, json.dumps(vfs_overlay(mounts), indent=2) + '\n')

    if wrote:
        for added, modulemap in ((vcruntime_added, args.vcruntime_modulemap), (winsdk_added, args.winsdk_modulemap)):
            if added:
                print('declared %d header(s) in %s: %s' % (len(added), modulemap, ' '.join(added)), file=sys.stderr)
    print(overlay_path.replace('\\', '/'))
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main(sys.argv))
    except (OSError, ValueError) as error:
        print('%s: %s' % (os.path.basename(sys.argv[0]), error), file=sys.stderr)
        sys.exit(1)
