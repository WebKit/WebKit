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

import base64
import io
import json
import unittest
from unittest.mock import patch

from webkitcorepy import mocks
from webkitcorepy.macos_keychain import (
    DUPLICATE_ITEM, HelperKeychain, KeychainError, MISSING_ENTITLEMENT, USER_CANCELED, biometry_available, main,
)


class FakeKeychain(object):
    """Stands in for Keychain: items map (service, account) to (data, protected, label).

    Like the real keychain, any query matching a protected item prompts, even for attributes alone.
    Those prompts are recorded in `unexpected_prompts`.
    """

    def __init__(self, items=None, status=None):
        self.entries = {key: tuple(value) + (None,) * (3 - len(value)) for key, value in (items or {}).items()}
        self.status = status
        self.prompts = []
        self.unexpected_prompts = []

    def _check(self):
        if self.status is not None:
            raise KeychainError(self.status)

    def _matching(self, operation, match):
        result = [(key, value) for key, value in self.entries.items() if match(key, value)]
        self.unexpected_prompts.extend((operation, key) for key, value in result if value[1])
        return result

    def accounts(self, service):
        self._check()
        return [key[1] for key, _ in self._matching('accounts', lambda key, value: key[0] == service)]

    def items(self, label):
        self._check()
        return [key + (value[0],) for key, value in self._matching('items', lambda key, value: value[2] == label)]

    def get(self, service, account, prompt=None):
        self._check()
        entry = self.entries.get((service, account))
        if entry and entry[1]:
            # Like the real keychain, only an existing protected item shows a dialog.
            self.prompts.append(prompt)
        return entry[0] if entry else None

    def set(self, service, account, data, protected=False, label=None, replace=True):
        self._check()
        if not replace and (service, account) in self.entries:
            raise KeychainError(DUPLICATE_ITEM)
        self.entries[(service, account)] = (data, protected, label)

    def delete(self, service, account=None):
        self._check()
        for key in [key for key in self.entries if key[0] == service and (account is None or key[1] == account)]:
            del self.entries[key]


class HelperMainTest(unittest.TestCase):
    def serve(self, keychain, **request):
        stdout = io.StringIO()
        self.assertEqual(0, main(stdin=io.StringIO(json.dumps(request)), stdout=stdout, keychain=keychain))
        return json.loads(stdout.getvalue())

    def test_probe(self):
        self.assertEqual(dict(result=None), self.serve(FakeKeychain(), op='probe'))
        self.assertEqual(dict(status=MISSING_ENTITLEMENT), self.serve(FakeKeychain(status=MISSING_ENTITLEMENT), op='probe'))

    def test_accounts(self):
        keychain = FakeKeychain({('service', 'user'): (b'secret', False)})
        self.assertEqual(dict(result=['user']), self.serve(keychain, op='accounts', service='service'))
        self.assertEqual(dict(result=[]), self.serve(keychain, op='accounts', service='other'))

    def test_items(self):
        keychain = FakeKeychain({
            ('a', 'user'): (b'sealed', False, 'label'),
            ('other', 'user'): (b'other', False),
        })
        self.assertEqual(
            dict(result=[['a', 'user', base64.b64encode(b'sealed').decode()]]),
            self.serve(keychain, op='items', label='label'),
        )

    def test_get(self):
        keychain = FakeKeychain({('service', 'user'): (b'secr\xc3\xabt', True)})
        self.assertEqual(
            dict(result=base64.b64encode(b'secr\xc3\xabt').decode()),
            self.serve(keychain, op='get', service='service', account='user', prompt='unlock'),
        )
        self.assertEqual(['unlock'], keychain.prompts)
        self.assertEqual(dict(result=None), self.serve(keychain, op='get', service='service', account='missing'))

    def test_set_and_delete(self):
        keychain = FakeKeychain()
        self.serve(keychain, op='set', service='service', account='user', data=base64.b64encode(b'secret').decode(), protected=True)
        self.assertEqual({('service', 'user'): (b'secret', True, None)}, keychain.entries)
        self.assertEqual(
            dict(status=DUPLICATE_ITEM),
            self.serve(keychain, op='set', service='service', account='user', data='', replace=False),
        )
        self.serve(keychain, op='delete', service='service')
        self.assertEqual({}, keychain.entries)

    def test_status(self):
        self.assertEqual(dict(status=USER_CANCELED), self.serve(FakeKeychain(status=USER_CANCELED), op='get', service='s', account='a'))

    def test_unknown(self):
        with self.assertRaises(ValueError):
            main(stdin=io.StringIO(json.dumps(dict(op='dance'))), stdout=io.StringIO(), keychain=FakeKeychain())


class HelperKeychainTest(unittest.TestCase):
    PYTHON = '/fake/xcode/python3'

    def route(self, response=None, returncode=0, stderr='', **request):
        return mocks.Subprocess.Route(
            self.PYTHON, '-I', '-S',
            input=json.dumps(request) if request else None,
            completion=mocks.ProcessCompletion(
                returncode=returncode, stdout=json.dumps(response) if response is not None else '', stderr=stderr,
            ),
        )

    def test_get(self):
        with mocks.Subprocess(self.route(
            dict(result=base64.b64encode(b'secret').decode()), op='get', service='service', account='user', prompt='unlock',
        )):
            self.assertEqual(b'secret', HelperKeychain(python=self.PYTHON).get('service', 'user', prompt='unlock'))

    def test_set(self):
        with mocks.Subprocess(self.route(
            dict(result=None), op='set', service='service', account='user', data=base64.b64encode(b'secret').decode(),
            protected=True, label='label', replace=False,
        )):
            HelperKeychain(python=self.PYTHON).set('service', 'user', b'secret', protected=True, label='label', replace=False)

    def test_status(self):
        with mocks.Subprocess(self.route(dict(status=USER_CANCELED))):
            with self.assertRaises(KeychainError) as caught:
                HelperKeychain(python=self.PYTHON).get('service', 'user')
        self.assertEqual(USER_CANCELED, caught.exception.status)
        self.assertTrue(caught.exception.needs_user)

    def test_helper_failure(self):
        with mocks.Subprocess(self.route(returncode=1, stderr='Traceback (most recent call last):')):
            with self.assertRaises(KeychainError) as caught:
                HelperKeychain(python=self.PYTHON).accounts('service')
        self.assertIsNone(caught.exception.status)
        self.assertFalse(caught.exception.needs_user)

    def test_no_helper(self):
        with mocks.Subprocess(mocks.Subprocess.Route('/somewhere/else')):
            with self.assertRaises(KeychainError) as caught:
                HelperKeychain(python=self.PYTHON).accounts('service')
        self.assertIsNone(caught.exception.status)

    def test_available(self):
        with mocks.Subprocess(self.route(dict(result=None), op='probe')):
            self.assertTrue(HelperKeychain(python=self.PYTHON).available())

    def test_unavailable(self):
        with mocks.Subprocess(self.route(dict(status=MISSING_ENTITLEMENT), op='probe')):
            self.assertFalse(HelperKeychain(python=self.PYTHON).available())

    def test_unavailable_without_python(self):
        with patch.object(HelperKeychain, 'xcode_python', return_value=None):
            self.assertFalse(HelperKeychain().available())

    def test_available_helper_failure(self):
        with mocks.Subprocess(self.route(returncode=1, stderr='Traceback (most recent call last):')):
            with self.assertRaises(KeychainError):
                HelperKeychain(python=self.PYTHON).available()

    def test_available_unexpected_status(self):
        with mocks.Subprocess(self.route(dict(status=-25291), op='probe')):  # errSecNotAvailable
            with self.assertRaises(KeychainError):
                HelperKeychain(python=self.PYTHON).available()


class BiometryTest(unittest.TestCase):
    def test_assumes_available_on_failure(self):
        import sys

        # Like a Mac without PyObjC.
        with patch.dict(sys.modules, {'LocalAuthentication': None}):
            self.assertTrue(biometry_available())
