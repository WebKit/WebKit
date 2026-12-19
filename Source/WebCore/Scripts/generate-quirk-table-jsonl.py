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

"""Generates QuirkTable.jsonl, the form of the quirk table that WebKit parses at runtime, from QuirkTable.json.

QuirkTable.json is the file people edit: it has a "constants" object that rows refer to as { "constant": "a.b" }, and
its rows are indented. The generated file has one quirk per line, with every constant reference replaced by the
constant's value, so a line stands alone and the lines can be sorted or diffed without changing what they mean.

    generate-quirk-table-jsonl.py [-o OUTPUT] [INPUT]

INPUT defaults to QuirkTable.json in Source/WebCore/page. OUTPUT defaults to standard output.
"""

import argparse
import json
import os
import sys

DEFAULT_INPUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'page', 'QuirkTable.json')


class GenerationError(Exception):
    pass


def flatten_constants(namespace, prefix=''):
    """Returns (constants, namespaces): constants maps dotted names to values, namespaces is the set of dotted
    names that group other constants and so can't be referenced."""
    constants = {}
    namespaces = set()
    for name, value in namespace.items():
        path = prefix + name
        if not name or '.' in name:
            raise GenerationError('constant "%s" has an empty name or a name containing "."' % path)
        if isinstance(value, dict) and value:
            namespaces.add(path)
            nested_constants, nested_namespaces = flatten_constants(value, path + '.')
            constants.update(nested_constants)
            namespaces.update(nested_namespaces)
        else:
            constants[path] = value
    return constants, namespaces


def inline_constants(value, constants, namespaces, where):
    if isinstance(value, dict):
        if len(value) == 1 and 'constant' in value:
            name = value['constant']
            if isinstance(name, str):
                if name in constants:
                    return constants[name]
                if name in namespaces:
                    raise GenerationError('%s: "%s" is a namespace, not a constant' % (where, name))
            raise GenerationError('%s: unknown constant %s' % (where, json.dumps(name)))
        return {key: inline_constants(item, constants, namespaces, where) for key, item in value.items()}
    if isinstance(value, list):
        return [inline_constants(item, constants, namespaces, where) for item in value]
    return value


def generate(table):
    """Returns the lines of the JSONL form of table, the parsed contents of QuirkTable.json."""
    if not isinstance(table, dict) or not isinstance(table.get('quirks'), list):
        raise GenerationError('the top level must be an object with a "quirks" array')

    constants, namespaces = flatten_constants(table.get('constants', {}))
    lines = []
    for index, row in enumerate(table['quirks']):
        if not isinstance(row, dict):
            raise GenerationError('quirks[%d]: a row must be an object' % index)
        where = 'quirks[%d]' % index
        inlined = inline_constants(row, constants, namespaces, where)
        lines.append(json.dumps(inlined, ensure_ascii=False, separators=(',', ':')))
    return lines


def main(argv=None):
    parser = argparse.ArgumentParser(description='Generate QuirkTable.jsonl from QuirkTable.json.')
    parser.add_argument('input', nargs='?', default=DEFAULT_INPUT, help='the QuirkTable.json to read (default: the one in Source/WebCore/page)')
    parser.add_argument('-o', '--output', help='where to write the JSONL (default: standard output)')
    arguments = parser.parse_args(argv)

    try:
        with open(arguments.input, encoding='utf-8') as input_file:
            table = json.load(input_file)
        lines = generate(table)
    except (OSError, ValueError, GenerationError) as error:
        sys.stderr.write('%s: %s\n' % (os.path.basename(__file__), error))
        return 1

    document = ''.join(line + '\n' for line in lines)
    if not arguments.output:
        sys.stdout.write(document)
        return 0

    temporary_path = arguments.output + '.tmp'
    try:
        with open(temporary_path, 'w', encoding='utf-8') as output_file:
            output_file.write(document)
        os.replace(temporary_path, arguments.output)
    except OSError as error:
        sys.stderr.write('%s: %s\n' % (os.path.basename(__file__), error))
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
