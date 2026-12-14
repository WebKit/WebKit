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

"""Unlocking a data key with a FIDO2 security key, such as a YubiKey."""

from __future__ import annotations

import base64
import getpass
import hashlib
import logging
import os
import sys
from typing import TYPE_CHECKING, Any, Callable

if TYPE_CHECKING:
    # Imported where used, so that fido2 is only installed once a security key is.
    from fido2.client import Fido2Client
    from fido2.ctap import CtapDevice
    from fido2.ctap2.pin import ClientPin

log = logging.getLogger(__name__)


class SecurityKeyError(Exception):
    pass


def _encode(data: bytes) -> str:
    return base64.b64encode(data).decode('ascii')


def _field(value: Any, name: str) -> Any:
    """Read `name` from one of fido2's data objects, which are also mappings."""
    if value is None:
        return None
    if isinstance(value, dict):
        return value.get(name)
    return getattr(value, name, None)


class _Touches(object):
    """The prompt fido2 calls when a security key waits for a touch, which also reports when it got one."""

    def __init__(self, prompt: Callable[[], None], received: Callable[[], None]) -> None:
        self.prompt = prompt
        self.received = received
        self.waiting = False

    def __call__(self) -> None:
        self.waiting = True
        self.prompt()

    def done(self) -> None:
        """Call once a request that may have needed a touch returns."""
        if self.waiting:
            self.waiting = False
            self.received()


def _nothing() -> None:
    pass


class SecurityKey(object):
    """Wraps a data key with the hmac-secret extension of a FIDO2 security key.

    Enrolling creates a non-discoverable credential on the security key. Its hmac-secret output for SALT,
    which the security key only releases after a touch, derives the key that wraps the data key. The
    resulting record holds no secrets: unwrapping the data key needs the security key itself.
    """

    RP_ID = 'org.webkit.webkitcorepy'
    ORIGIN = 'https://{}'.format(RP_ID)
    SALT = hashlib.sha256(b'org.webkit.webkitcorepy data key').digest()
    TIMEOUT = 30  # Seconds to wait for a touch.
    VERSION = 1

    @classmethod
    def devices(cls) -> list[CtapDevice]:
        """Connected FIDO2 devices."""
        try:
            from fido2.hid import CtapHidDevice
            return list(CtapHidDevice.list_devices())
        except Exception as error:
            log.debug('Failed to list security keys: {}'.format(error))
            return []

    @classmethod
    def client(cls, device: CtapDevice, prompt: Callable[[], None]) -> Fido2Client:
        from fido2.client import Fido2Client, UserInteraction

        class Interaction(UserInteraction):
            def prompt_up(self) -> None:
                prompt()

            def request_pin(self, permissions: ClientPin.PERMISSION, rp_id: str | None) -> str | None:
                if not sys.stdin.isatty():
                    return None
                return getpass.getpass('Security key PIN: ')

        # The RP ID only scopes the credential to webkitcorepy; no website is involved.
        return Fido2Client(device, cls.ORIGIN, verify=lambda rp_id, origin: True, user_interaction=Interaction())

    @classmethod
    def _wrapping_key(cls, secret: bytes) -> bytes:
        from cryptography.hazmat.primitives import hashes
        from cryptography.hazmat.primitives.kdf.hkdf import HKDF

        key: bytes = HKDF(algorithm=hashes.SHA256(), length=32, salt=None, info=b'org.webkit.webkitcorepy data key wrapping').derive(secret)
        return key

    @classmethod
    def _wrap(cls, secret: bytes, credential_id: bytes, data_key: bytes) -> bytes:
        from cryptography.hazmat.primitives.ciphers.aead import AESGCM

        nonce = os.urandom(12)
        wrapped: bytes = AESGCM(cls._wrapping_key(secret)).encrypt(nonce, data_key, credential_id)
        return nonce + wrapped

    @classmethod
    def _unwrap(cls, secret: bytes, credential_id: bytes, wrapped: bytes) -> bytes | None:
        from cryptography.exceptions import InvalidTag
        from cryptography.hazmat.primitives.ciphers.aead import AESGCM

        try:
            data_key: bytes = AESGCM(cls._wrapping_key(secret)).decrypt(wrapped[:12], wrapped[12:], credential_id)
            return data_key
        except (InvalidTag, ValueError):
            return None

    @classmethod
    def _secret(cls, client: Fido2Client, credential_ids: list[bytes]) -> tuple[bytes, bytes]:
        """(credential ID, hmac-secret output) from whichever of `credential_ids` the security key holds."""
        from fido2.webauthn import (
            PublicKeyCredentialDescriptor, PublicKeyCredentialRequestOptions, PublicKeyCredentialType,
            UserVerificationRequirement,
        )

        selection = client.get_assertion(PublicKeyCredentialRequestOptions(
            challenge=os.urandom(32),
            timeout=cls.TIMEOUT * 1000,
            rp_id=cls.RP_ID,
            allow_credentials=[
                PublicKeyCredentialDescriptor(type=PublicKeyCredentialType.PUBLIC_KEY, id=credential_id)
                for credential_id in credential_ids
            ],
            user_verification=UserVerificationRequirement.DISCOURAGED,
            extensions=dict(prf=dict(eval=dict(first=cls.SALT))),
        ))
        response = selection.get_response(0)
        secret = _field(_field(_field(response.extension_results, 'prf'), 'results'), 'first')
        if not secret or not response.credential_id:
            raise SecurityKeyError("The security key didn't return an hmac-secret")
        return bytes(response.credential_id), bytes(secret)

    @classmethod
    def enroll(
        cls, device: CtapDevice, data_key: bytes, prompt: Callable[[], None], received: Callable[[], None] = _nothing,
    ) -> dict[str, Any]:
        """Wrap `data_key` with a new credential on `device`, returning the record to store.

        Needs two touches. Calls `prompt` when the security key waits for each one, and `received` once it has it.
        """
        from fido2.webauthn import (
            AuthenticatorSelectionCriteria, PublicKeyCredentialCreationOptions, PublicKeyCredentialParameters,
            PublicKeyCredentialRpEntity, PublicKeyCredentialType, PublicKeyCredentialUserEntity, ResidentKeyRequirement,
            UserVerificationRequirement,
        )

        touches = _Touches(prompt, received)
        client = cls.client(device, touches)
        attestation = client.make_credential(PublicKeyCredentialCreationOptions(
            rp=PublicKeyCredentialRpEntity(name='WebKit tools', id=cls.RP_ID),
            user=PublicKeyCredentialUserEntity(name='webkitcorepy', id=os.urandom(16), display_name='WebKit tools'),
            challenge=os.urandom(32),
            pub_key_cred_params=[
                PublicKeyCredentialParameters(type=PublicKeyCredentialType.PUBLIC_KEY, alg=alg)
                for alg in (-7, -8)  # ES256 and EdDSA.
            ],
            timeout=cls.TIMEOUT * 1000,
            authenticator_selection=AuthenticatorSelectionCriteria(
                resident_key=ResidentKeyRequirement.DISCOURAGED,
                user_verification=UserVerificationRequirement.DISCOURAGED,
            ),
            extensions=dict(prf=dict()),
        ))
        touches.done()
        if not _field(_field(attestation.extension_results, 'prf'), 'enabled'):
            raise SecurityKeyError("This security key doesn't support the hmac-secret extension")
        credential_data = attestation.attestation_object.auth_data.credential_data
        if not credential_data:
            raise SecurityKeyError("The security key didn't return the credential it created")
        credential_id = bytes(credential_data.credential_id)

        _, secret = cls._secret(client, [credential_id])
        touches.done()
        return dict(
            version=cls.VERSION,
            credential=_encode(credential_id),
            wrapped=_encode(cls._wrap(secret, credential_id, data_key)),
        )

    @classmethod
    def unlock(
        cls, records: list[dict[str, Any]], prompt: Callable[[], None], received: Callable[[], None] = _nothing,
    ) -> bytes | None:
        """The data key wrapped by one of `records`, if a connected security key holds its credential.

        Calls `prompt` when a security key waits for a touch, and `received` once it has it.
        """
        wrapped = {
            base64.b64decode(record['credential']): base64.b64decode(record['wrapped'])
            for record in records if record.get('version') == cls.VERSION
        }
        if not wrapped:
            return None
        for device in cls.devices():
            touches = _Touches(prompt, received)
            try:
                credential_id, secret = cls._secret(cls.client(device, touches), list(wrapped))
                touches.done()
            except Exception as error:
                # Including timeouts, and security keys that don't hold any of these credentials.
                log.debug('Failed to unlock with security key {}: {}'.format(device, error))
                continue
            if credential_id in wrapped:
                data_key = cls._unwrap(secret, credential_id, wrapped[credential_id])
                if data_key:
                    return data_key
        return None
