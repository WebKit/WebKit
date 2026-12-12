# Copyright (C) 2026 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
# 1.  Redistributions of source code must retain the above copyright
#    notice, this list of conditions and the following disclaimer.
# 2.  Redistributions in binary form must reproduce the above copyright
#    notice, this list of conditions and the following disclaimer in the
#    documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
# EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
# DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
# (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
# LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
# ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
# SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

from __future__ import annotations

import subprocess
from urllib.parse import urlparse


class GitCredentialCache(object):
    """Credentials held in memory by git's credential-cache daemon, for git's default of 15 minutes after they're stored.

    This spares the user an authentication prompt in every process. Any process running as the user
    can read the cached credentials from the daemon until they expire, or until `git credential-cache exit`.
    """

    @classmethod
    def _description(cls, url: str, **fields: str) -> str:
        parsed = urlparse(url)
        description = dict(protocol=parsed.scheme or 'https', host=parsed.netloc or url)
        # Without it, two services on one host (GitHub Enterprise's API and its git server) would share an entry.
        # git's own lookups omit the path, which matches entries stored with one.
        if parsed.path.strip('/'):
            description['path'] = parsed.path.strip('/')
        description.update(fields)
        if any('\n' in value or '\0' in value for value in description.values()):
            raise ValueError("git's credential protocol can't represent newlines or NUL characters")
        return ''.join('{}={}\n'.format(key, value) for key, value in description.items()) + '\n'

    @classmethod
    def _run(cls, action: str, description: str) -> str:
        """The daemon's response. Treats a failing command as an empty one, since caching is only an optimization."""
        result = subprocess.run(['git', 'credential-cache', action], input=description, capture_output=True, encoding='utf-8')
        return '' if result.returncode else result.stdout

    @classmethod
    def get(cls, url: str) -> tuple[str, str] | None:
        output = cls._run('get', cls._description(url))
        fields = dict(line.split('=', 1) for line in output.splitlines() if '=' in line)
        if fields.get('username') and fields.get('password'):
            return fields['username'], fields['password']
        return None

    @classmethod
    def store(cls, url: str, username: str, secret: str) -> None:
        cls._run('store', cls._description(url, username=username, password=secret))

    @classmethod
    def erase(cls, url: str) -> None:
        cls._run('erase', cls._description(url))
