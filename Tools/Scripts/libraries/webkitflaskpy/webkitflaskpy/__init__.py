# Copyright (C) 2020 Apple Inc. All rights reserved.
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
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS "AS IS" AND
# ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
# ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
# SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
# CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
# OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

from __future__ import annotations

import sys

if sys.version_info < (3, 9):  # noqa: UP036
    raise ImportError("webkitflaskpy requires Python 3.9 or above")

import os


def _maybe_add_webkitcorepy_path() -> None:
    # Hopefully we're beside webkitcorepy, otherwise webkitcorepy will need to be installed.
    libraries_path = os.path.dirname(os.path.dirname(os.path.abspath(os.path.dirname(__file__))))
    webkitcorepy_path = os.path.join(libraries_path, 'webkitcorepy')
    if os.path.isdir(webkitcorepy_path) and os.path.isdir(os.path.join(webkitcorepy_path, 'webkitcorepy')) and webkitcorepy_path not in sys.path:
        sys.path.insert(0, webkitcorepy_path)


_maybe_add_webkitcorepy_path()

try:
    from webkitcorepy import AutoInstall, Package, Version
except ImportError:
    raise ImportError(
        "'webkitcorepy' could not be found on your Python path.\n" +
        "You are not running from a complete WebKit checkout.\n" +
        "See https://github.com/WebKit/WebKit/tree/main/Tools/Scripts/libraries/webkitcorepy"
    )

version = Version(0, 7, 4)

AutoInstall.register(Package('blinker', Version(1, 8, 2)))
AutoInstall.register(Package('click', Version(8, 1, 7)))
AutoInstall.register(Package('flask', Version(2, 3, 3)))
AutoInstall.register(Package('flask-compress', Version(1, 15)))
AutoInstall.register(Package('gunicorn', Version(23, 0, 0)))
AutoInstall.register(Package('hiredis', Version(3, 1, 0), wheel=True))
AutoInstall.register(Package('itsdangerous', Version(1, 1, 0)))
AutoInstall.register(Package('markupsafe', Version(3, 0, 3), pypi_name='MarkupSafe', wheel=True))
AutoInstall.register(Package('jinja2', Version(3, 1, 4), implicit_deps=['markupsafe']))
AutoInstall.register(Package('lupa', Version(2, 2), wheel=True))
AutoInstall.register(Package('redis', Version(3, 5, 3)))
AutoInstall.register(Package('sortedcontainers', Version(2, 4, 0)))
AutoInstall.register(Package('werkzeug', Version(3, 0, 3)))
AutoInstall.register(Package('fakeredis', Version(1, 5, 2)))

from webkitflaskpy.authed_blueprint import AuthedBlueprint  # noqa: E402
from webkitflaskpy.response import Response
from webkitflaskpy.mock_app import mock_app
from webkitflaskpy.database import Database
from webkitflaskpy.ipc_manager import IPCManager

name = 'webkitflaskpy'

__all__ = [
    'AuthedBlueprint',
    'Database',
    'IPCManager',
    'Response',
    'mock_app',
    'name',
    'version',
]
