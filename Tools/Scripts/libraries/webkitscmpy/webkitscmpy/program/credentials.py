# Copyright (C) 2022-2023 Apple Inc. All rights reserved.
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

import os
import sys

from .command import Command
import webkitcorepy
from webkitcorepy import arguments
from webkitcorepy.macos_keychain import KeychainError
from webkitscmpy import local


class Credentials(Command):
    name = 'credentials'
    help = 'Return https credentials for a repository in a format digestable by git'

    @classmethod
    def parser(cls, parser, loggers=None):
        parser.add_argument(
            'action', nargs='?', default='get',
            help="The git credential helper action. Only 'get' does anything: setup saves credentials, "
                 "and erasing them wouldn't help, since the keychain would return the same ones",
        )
        parser.add_argument(
            '--add-security-key', dest='add_security_key', action='store_true', default=False,
            help='Let the connected FIDO2 security key, such as a YubiKey, unlock your credentials instead of Touch ID (macOS)',
        )
        parser.add_argument(
            '--remove-security-keys', dest='remove_security_keys', action='store_true', default=False,
            help='Stop letting security keys unlock your credentials (macOS)',
        )

    @classmethod
    def main(cls, args, repository, **kwargs):
        if getattr(args, 'add_security_key', False) or getattr(args, 'remove_security_keys', False):
            try:
                if args.remove_security_keys:
                    webkitcorepy.remove_security_keys()
                    print('Security keys can no longer unlock your credentials')
                if args.add_security_key:
                    webkitcorepy.add_security_key()
                    print('Your security key can now unlock your credentials')
            except (webkitcorepy.SecurityKeyError, KeychainError, OSError) as error:
                sys.stderr.write('{}\n'.format(error))
                return 1
            return 0

        if (getattr(args, 'action', None) or 'get') != 'get':
            return 0

        if not repository:
            sys.stderr.write('No repository defined\n')
            return 1
        if repository.is_svn and not repository.is_git:
            sys.stderr.write('Cannot extract credentials from subversion repository\n')
            return 1

        if repository.path:
            rmt = repository.remote()
        else:
            rmt = repository

        username = None
        password = None

        try:
            if rmt and getattr(rmt, 'credentials', None):
                username, password = rmt.credentials()

            print('username={}'.format(username or ''))
            print('password={}'.format(password or ''))

        except OSError:
            pass

        if not username or not password:
            sys.stderr.write('No username and password found\n')
            sys.stderr.write("Try running '{} setup' to prime the cache with your credentials\n".format(os.path.basename(sys.argv[0])))
            return 1
        return 0
