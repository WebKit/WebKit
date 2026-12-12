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

import os
from unittest.mock import patch

from webkitcorepy import OutputCapture, SecurityKeyError, testing
from webkitscmpy import program, mocks


class TestCredentials(testing.PathTestCase):
    basepath = 'mock/repository'

    def setUp(self):
        super(TestCredentials, self).setUp()
        os.mkdir(os.path.join(self.path, '.git'))

    def test_get(self):
        with OutputCapture() as captured, mocks.remote.GitHub() as remote, \
                mocks.local.Git(self.path, remote='https://{}.git'.format(remote.remote)):
            self.assertEqual(0, program.main(args=('credentials',), path=self.path))
            self.assertEqual(0, program.main(args=('credentials', 'get'), path=self.path))

        self.assertEqual(captured.stdout.getvalue(), 'username=username\npassword=token\n' * 2)

    def test_ignored_actions(self):
        # git calls helpers with 'store' after every successful authentication, and with 'erase' after a rejected
        # one. Neither would help: setup saves credentials, and the keychain would return the same ones again.
        for action in ('store', 'erase'):
            with OutputCapture() as captured, mocks.remote.GitHub() as remote, \
                    mocks.local.Git(self.path, remote='https://{}.git'.format(remote.remote)), \
                    patch('webkitcorepy.credentials') as credentials:
                self.assertEqual(0, program.main(args=('credentials', action), path=self.path))

            credentials.assert_not_called()
            self.assertEqual(captured.stdout.getvalue(), '')

    def test_add_security_key(self):
        with OutputCapture() as captured, patch('webkitcorepy.add_security_key') as add:
            self.assertEqual(0, program.main(args=('credentials', '--add-security-key'), path=self.path))
        add.assert_called_once_with()
        self.assertEqual(captured.stdout.getvalue(), 'Your security key can now unlock your credentials\n')

    def test_add_security_key_failed(self):
        with OutputCapture() as captured, patch('webkitcorepy.add_security_key', side_effect=SecurityKeyError('No security key is connected')):
            self.assertEqual(1, program.main(args=('credentials', '--add-security-key'), path=self.path))
        self.assertEqual(captured.stderr.getvalue(), 'No security key is connected\n')

    def test_remove_security_keys(self):
        with OutputCapture() as captured, patch('webkitcorepy.remove_security_keys') as remove:
            self.assertEqual(0, program.main(args=('credentials', '--remove-security-keys'), path=self.path))
        remove.assert_called_once_with()
        self.assertEqual(captured.stdout.getvalue(), 'Security keys can no longer unlock your credentials\n')
