#!/usr/bin/env python3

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

# Writes the header maps WEBKIT_ADD_HEADER_MAP queued one "<destination>\t<target>\t<source dir>\t<QUOTED|BRACKETED|BOTH>" line each.

import json
import os
import runpy
import sys

hmaptool = runpy.run_path(sys.argv[1])
with open(sys.argv[2], encoding='utf-8') as jobs:
    for job in jobs:
        destination, target, source_dir, mode = job.rstrip('\n').split('\t')
        manifest = destination + '.v1.txt'
        map = {}
        with open(manifest + '.new', encoding='utf-8') as f:
            for line in f:
                header = line.rstrip()
                name = os.path.basename(header)
                dest = os.path.join(source_dir, header)
                for entry in {'QUOTED': [name], 'BRACKETED': [f'{target}/{name}'], 'BOTH': [name, f'{target}/{name}']}[mode]:
                    map[entry] = dest
        with open(destination + '.json', 'w') as f:
            json.dump({'mappings': map}, f)
        hmaptool['action_write']('write', [destination + '.json', destination + '.tmp'])
        os.replace(destination + '.tmp', destination)
        os.replace(manifest + '.new', manifest)
