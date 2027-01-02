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

import unittest

from webkitcorepy import mocks, string_utils
from webkitcorepy.credential_cache import GitCredentialCache


class GitCredentialCacheTest(unittest.TestCase):
    DESCRIPTION = 'protocol=https\nhost=api.github.com\n'

    def setUp(self):
        self.calls = []

    def route(self, *args, stdout='', returncode=0):
        def generator(*called, **kwargs):
            self.calls.append((called, string_utils.decode(kwargs.get('input'))))
            return mocks.ProcessCompletion(returncode=returncode, stdout=stdout)

        return mocks.Subprocess.Route('git', 'credential-cache', *args, generator=generator)

    def test_get(self):
        with mocks.Subprocess(self.route('get', stdout='capability[]=authtype\nusername=user\npassword=to=ken\n')):
            self.assertEqual(('user', 'to=ken'), GitCredentialCache.get('https://api.github.com'))
        self.assertEqual([(('git', 'credential-cache', 'get'), self.DESCRIPTION + '\n')], self.calls)

    def test_get_miss(self):
        with mocks.Subprocess(self.route('get')):
            self.assertIsNone(GitCredentialCache.get('https://api.github.com'))

    def test_get_failed(self):
        with mocks.Subprocess(self.route('get', stdout='username=user\npassword=token\n', returncode=128)):
            self.assertIsNone(GitCredentialCache.get('https://api.github.com'))

    def test_store(self):
        with mocks.Subprocess(self.route('store')):
            GitCredentialCache.store('https://api.github.com', 'user', 'token')
        self.assertEqual(
            [(('git', 'credential-cache', 'store'), self.DESCRIPTION + 'username=user\npassword=token\n\n')],
            self.calls,
        )

    def test_store_unrepresentable(self):
        with mocks.Subprocess(self.route('store')), self.assertRaises(ValueError):
            GitCredentialCache.store('https://api.github.com', 'user', 'tok\nen')
        self.assertEqual([], self.calls)

    def test_path(self):
        # GitHub Enterprise's API shares a host with its git server.
        with mocks.Subprocess(self.route('get')):
            GitCredentialCache.get('https://ghe.example.com/api/v3/')
        self.assertEqual(
            [(('git', 'credential-cache', 'get'), 'protocol=https\nhost=ghe.example.com\npath=api/v3\n\n')],
            self.calls,
        )

    def test_erase(self):
        with mocks.Subprocess(self.route('erase')):
            GitCredentialCache.erase('https://api.github.com')
        self.assertEqual([(('git', 'credential-cache', 'erase'), self.DESCRIPTION + '\n')], self.calls)

    def test_no_git(self):
        with mocks.Subprocess(mocks.Subprocess.Route('ls')), self.assertRaises(FileNotFoundError):
            GitCredentialCache.get('https://api.github.com')
