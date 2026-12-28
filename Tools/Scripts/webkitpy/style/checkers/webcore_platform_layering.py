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
# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
# "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
# LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
# A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
# OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
# SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
# LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
# DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
# THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

"""Flags #includes in Source/WebCore/platform of WebCore headers from outside platform/ and PAL."""

import os
import re

from webkitpy.common.system.filesystem import FileSystem
from webkitpy.common.webkit_finder import WebKitFinder


CATEGORY = 'build/include/platform-layering'
categories = {CATEGORY}

_PLATFORM_DIRECTORY = '/Source/WebCore/platform/'
_PLATFORM_LAYER_DIRECTORIES = frozenset(('PAL', 'platform'))
_GENERATED_FILES_LIST = 'DerivedSources-output.xcfilelist'

# The generated headers whose inputs are in platform/.
_GENERATED_PLATFORM_HEADERS = frozenset((
    'HTTPHeaderNames.h',
    'WebCoreLogDefinitions.h',
    'WebCoreVirtualLogFunctions.h',
))

_INCLUDE_RE = re.compile(r'^\s*#\s*(?:include|import)\s*(?P<open>[<"])(?P<path>[^>"]*)[>"]')

_checkout_headers = None


class WebCoreHeaders(object):
    """Knows which WebCore header names belong to the platform layer and which only exist above it."""

    def __init__(self, paths, generated_headers=()):
        """paths: headers under Source/WebCore, relative to it, separated by '/'.
        generated_headers: names of the headers that the build generates."""
        self._platform = set(_GENERATED_PLATFORM_HEADERS)
        self._above = set(generated_headers)
        for path in paths:
            components = path.split('/')
            in_platform_layer = len(components) == 1 or components[0] in _PLATFORM_LAYER_DIRECTORIES
            (self._platform if in_platform_layer else self._above).add(components[-1])

    @classmethod
    def from_directory(cls, webcore_directory):
        paths = []
        for root, _, files in os.walk(webcore_directory):
            relative_root = os.path.relpath(root, webcore_directory).replace(os.sep, '/')
            for name in files:
                if name.endswith('.h'):
                    paths.append(name if relative_root == '.' else relative_root + '/' + name)
        generated_headers = []
        generated_files_list = os.path.join(webcore_directory, _GENERATED_FILES_LIST)
        if os.path.exists(generated_files_list):
            with open(generated_files_list) as generated_files:
                names = (line.strip().split('/')[-1] for line in generated_files)
                generated_headers = [name for name in names if name.endswith('.h')]
        return cls(paths, generated_headers)

    def is_above_platform(self, name):
        return name in self._above and name not in self._platform


def _headers_of_checkout():
    global _checkout_headers
    if _checkout_headers is None:
        _checkout_headers = WebCoreHeaders.from_directory(WebKitFinder(FileSystem()).path_from_webkit_base('Source', 'WebCore'))
    return _checkout_headers


def included_header_above_platform(line, headers):
    """Return the name of the header that line includes if it only exists above the platform layer."""
    match = _INCLUDE_RE.match(line)
    if not match:
        return None
    path = match.group('path')
    if match.group('open') == '<' and path.startswith('WebCore/'):
        path = path[len('WebCore/'):]
    # A path with a directory names a header of another framework or of a third-party library.
    if '/' in path:
        return None
    return path if headers.is_above_platform(path) else None


class WebCorePlatformLayeringChecker(object):
    """Forbids code in Source/WebCore/platform from including WebCore headers that live outside platform/ and PAL.

    platform/ is the layer below the rest of WebCore. When a patch is checked, only its changed lines are
    reported, so an existing include fails a patch only if the patch touches that line or moves the file.
    """

    def __init__(self, file_path, handle_style_error, headers=None):
        self._file_path = file_path
        self._handle_style_error = handle_style_error
        self._headers = headers

    def check(self, lines, line_numbers=None):
        if _PLATFORM_DIRECTORY not in '/' + self._file_path.replace('\\', '/'):
            return
        headers = self._headers if self._headers is not None else _headers_of_checkout()
        changed_lines = None if line_numbers is None else set(line_numbers)
        for line_number, line in enumerate(lines, start=1):
            if changed_lines is not None and line_number not in changed_lines:
                continue
            name = included_header_above_platform(line, headers)
            if not name:
                continue
            self._handle_style_error(
                line_number,
                CATEGORY,
                4,
                '{} is not in WebCore/platform or PAL. Code in WebCore/platform should not depend on the rest '
                'of WebCore.'.format(name),
            )
