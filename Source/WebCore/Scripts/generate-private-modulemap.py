#!/usr/bin/env python3
#
# Copyright (C) 2026 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
# 1. Redistributions of source code must retain the above copyright
#    notice, this list of conditions and the following disclaimer.
# 2. Redistributions in binary form must reproduce the above copyright
#    notice, this list of conditions and the following disclaimer in the
#    documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
# AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
# THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
# PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
# BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
# CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
# SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
# INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
# CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
# ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
# THE POSSIBILITY OF SUCH DAMAGE.

"""Write module.private.modulemap from WebCore_Private.modulemap and the headers its listed headers include.

Without those building WebCore_Private fails with a cyclic dependency on _WebCorePrivateHeaders.
"""

import argparse
import os
import re
import sys

INCLUDE = re.compile(r'^\s*#\s*(?:include|import)\s*([<"])([^>"]+)[>"]', re.MULTILINE)
SUBMODULE = re.compile(r'^        module \w+ \{\n            header "([^"]+)"\n            export \*\n        \}\n(?:\n(?=        module ))?', re.MULTILINE)
NAMED_HEADER = re.compile(r'header "([^"]+)"')


def read(path):
    with open(path, encoding='utf-8', errors='replace') as file:
        return file.read()


def closure(private_headers, installed, roots):
    headers = set()
    pending = list(roots)
    while pending:
        name = pending.pop()
        if name in headers:
            continue
        headers.add(name)
        for quote, include in INCLUDE.findall(read(os.path.join(private_headers, name))):
            base = os.path.basename(include)
            if base in installed and base not in headers and (include.startswith('WebCore/') or quote == '"'):
                pending.append(base)
    return headers


def submodule(header):
    name = re.sub(r'\W', '_', os.path.splitext(header)[0])
    return f'        module {name} {{\n            header "{header}"\n            export *\n        }}\n'


def write_if_changed(path, contents):
    try:
        if read(path) == contents:
            return
    except FileNotFoundError:
        pass
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as file:
        file.write(contents)


def depfile_path(path):
    return path.replace(' ', '\\ ')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('module_map', help='Source/WebCore/WebCore_Private.modulemap')
    parser.add_argument('private_headers', help="WebCore.framework's installed PrivateHeaders directory")
    parser.add_argument('output', help='the module.private.modulemap to write')
    parser.add_argument('--depfile', help='also write a depfile listing every header read')
    args = parser.parse_args()

    module_map = read(args.module_map)
    matches = list(SUBMODULE.finditer(module_map))
    if not matches:
        sys.exit(f'{args.module_map} lists no headers in WebCore_Private')
    listed = [match.group(1) for match in matches]
    named_elsewhere = set(NAMED_HEADER.findall(module_map)) - set(listed)
    installed = {entry.name for entry in os.scandir(args.private_headers) if entry.name.endswith('.h')}

    headers = closure(args.private_headers, installed, [header for header in listed if header in installed])
    if not headers:
        sys.exit(f'None of the headers listed in {args.module_map} are in {args.private_headers}')
    lines = '\n'.join(submodule(header) for header in sorted(headers - named_elsewhere, key=str.lower))
    write_if_changed(args.output, module_map[:matches[0].start()] + lines + module_map[matches[-1].end():])

    if args.depfile:
        inputs = [os.path.abspath(args.module_map)] + [os.path.abspath(os.path.join(args.private_headers, header)) for header in sorted(headers)]
        write_if_changed(args.depfile, f'{depfile_path(os.path.abspath(args.output))}: {" ".join(depfile_path(path) for path in inputs)}\n')
    return 0


if __name__ == '__main__':
    sys.exit(main())
