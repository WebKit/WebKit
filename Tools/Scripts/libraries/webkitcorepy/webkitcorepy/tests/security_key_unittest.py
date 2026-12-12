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
import unittest
from types import SimpleNamespace
from unittest.mock import patch

from webkitcorepy.security_key import SecurityKey, SecurityKeyError

DATA_KEY = b'd' * 32


class FakeClient(object):
    """Stands in for fido2's Fido2Client, with a security key holding one credential."""

    def __init__(self, prompt, credential_id=b'credential', secret=b's' * 32, prf=True):
        self.prompt = prompt
        self.credential_id = credential_id
        self.secret = secret
        self.prf = prf

    def make_credential(self, options):
        assert options.rp.id == SecurityKey.RP_ID
        self.prompt()
        return SimpleNamespace(
            extension_results=dict(prf=dict(enabled=self.prf)),
            attestation_object=SimpleNamespace(auth_data=SimpleNamespace(
                credential_data=SimpleNamespace(credential_id=self.credential_id),
            )),
        )

    def get_assertion(self, options):
        assert options.extensions['prf']['eval']['first'] == SecurityKey.SALT
        if self.credential_id not in [credential.id for credential in options.allow_credentials]:
            raise RuntimeError('No credentials')
        self.prompt()
        response = SimpleNamespace(
            credential_id=self.credential_id,
            extension_results=dict(prf=dict(results=dict(first=self.secret))),
        )
        return SimpleNamespace(get_response=lambda index: response)


class SecurityKeyTest(unittest.TestCase):
    def setUp(self):
        self.touches = 0
        self.device = dict()
        for name, value in (('devices', lambda: [self.device]), ('client', self.client)):
            patcher = patch.object(SecurityKey, name, new=value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def client(self, device, prompt):
        def touch():
            self.touches += 1
            prompt()
        return FakeClient(touch, **device)

    def test_round_trip(self):
        record = SecurityKey.enroll(self.device, DATA_KEY, prompt=lambda: None)
        self.assertEqual(2, self.touches)
        self.assertNotIn(DATA_KEY, base64.b64decode(record['wrapped']), 'The record must not hold the data key in the clear')

        self.assertEqual(DATA_KEY, SecurityKey.unlock([record], prompt=lambda: None))
        self.assertEqual(3, self.touches)

    def test_unlock_prompts(self):
        record = SecurityKey.enroll(self.device, DATA_KEY, prompt=lambda: None)
        prompts = []
        SecurityKey.unlock([record], prompt=lambda: prompts.append('touch'))
        self.assertEqual(['touch'], prompts)

    def test_different_security_key(self):
        record = SecurityKey.enroll(self.device, DATA_KEY, prompt=lambda: None)
        self.device['credential_id'] = b'another credential'
        self.assertIsNone(SecurityKey.unlock([record], prompt=lambda: None))

    def test_wrong_secret(self):
        record = SecurityKey.enroll(self.device, DATA_KEY, prompt=lambda: None)
        self.device['secret'] = b'x' * 32
        self.assertIsNone(SecurityKey.unlock([record], prompt=lambda: None))

    def test_no_security_key(self):
        record = SecurityKey.enroll(self.device, DATA_KEY, prompt=lambda: None)
        with patch.object(SecurityKey, 'devices', new=lambda: []):
            self.assertIsNone(SecurityKey.unlock([record], prompt=lambda: None))

    def test_unknown_version(self):
        record = SecurityKey.enroll(self.device, DATA_KEY, prompt=lambda: None)
        record['version'] = 99
        self.assertIsNone(SecurityKey.unlock([record], prompt=lambda: None))

    def test_no_hmac_secret(self):
        self.device['prf'] = False
        with self.assertRaises(SecurityKeyError):
            SecurityKey.enroll(self.device, DATA_KEY, prompt=lambda: None)

    def test_received(self):
        events = []
        record = SecurityKey.enroll(
            self.device, DATA_KEY, prompt=lambda: events.append('prompt'), received=lambda: events.append('received'),
        )
        self.assertEqual(['prompt', 'received'] * 2, events)

        events.clear()
        SecurityKey.unlock([record], prompt=lambda: events.append('prompt'), received=lambda: events.append('received'))
        self.assertEqual(['prompt', 'received'], events)

    def test_not_received_without_touch(self):
        record = SecurityKey.enroll(self.device, DATA_KEY, prompt=lambda: None)
        self.device['credential_id'] = b'another credential'
        events = []
        self.assertIsNone(SecurityKey.unlock(
            [record], prompt=lambda: events.append('prompt'), received=lambda: events.append('received'),
        ))
        self.assertEqual([], events, "A security key without the credential never asks for a touch")
