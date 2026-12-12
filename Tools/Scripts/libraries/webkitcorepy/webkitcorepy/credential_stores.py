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

"""Where webkitcorepy.credentials() keeps credentials between processes."""

from __future__ import annotations

import json
import logging
import os
import sys
from subprocess import CalledProcessError
from typing import Any, Callable, TypeVar

from webkitcorepy.credential_cache import GitCredentialCache
from webkitcorepy.macos_keychain import DUPLICATE_ITEM, HelperKeychain, KeychainError, biometry_available
from webkitcorepy.output_capture import OutputCapture
from webkitcorepy.security_key import SecurityKey, SecurityKeyError
from webkitcorepy.terminal import Terminal

log = logging.getLogger(__name__)

USERNAME_ACCOUNT = 'username'
T = TypeVar('T')


class Store(object):
    description = 'system keyring'
    errors: tuple[type[Exception], ...] = ()

    def username(self, url: str, authenticate: bool = True) -> str | None:
        """The stored username for `url`. If `authenticate` is False, never prompts the user."""
        raise NotImplementedError()

    def get(self, url: str, username: str) -> str | None:
        raise NotImplementedError()

    def set(self, url: str, username: str, key: str) -> None:
        raise NotImplementedError()

    def delete(self, url: str) -> None:
        raise NotImplementedError()

    # Stores that prompt on every read keep what they read in a cache shared across processes, which
    # credentials() checks first.
    def cache(self, url: str, username: str, key: str) -> None:
        pass

    def uncache(self, url: str) -> None:
        pass


class KeyringStore(Store):
    """The `keyring` package's default backend: one item for the username, and one for the key."""

    @classmethod
    def create(cls) -> KeyringStore | None:
        with OutputCapture():
            try:
                import keyring
            except (CalledProcessError, ImportError):
                return None
        return cls(keyring)

    def __init__(self, keyring: Any) -> None:
        self.keyring = keyring
        self.errors = (keyring.errors.KeyringError,)

    def username(self, url: str, authenticate: bool = True) -> str | None:
        username: str | None = self.keyring.get_password(url, USERNAME_ACCOUNT)
        return username

    def get(self, url: str, username: str) -> str | None:
        key: str | None = self.keyring.get_password(url, username)
        return key

    def set(self, url: str, username: str, key: str) -> None:
        self.keyring.set_password(url, USERNAME_ACCOUNT, username)
        self.keyring.set_password(url, username, key)

    def delete(self, url: str) -> None:
        username = self.keyring.get_password(url, USERNAME_ACCOUNT)
        for account in [USERNAME_ACCOUNT, username]:
            if account:
                self.keyring.delete_password(url, account)


class _TouchIndicator(object):
    """A spinner while a security key waits for each touch, which turns into a check once it has it."""

    def __init__(self, message: Callable[[int], str]) -> None:
        self.message = message
        self.touches = 0
        self.spinner: Terminal.Spinner | None = None

    def prompt(self) -> None:
        self.finish()
        self.touches += 1
        self.spinner = Terminal.Spinner(self.message(self.touches))
        self.spinner.start()

    def received(self) -> None:
        if self.spinner:
            self.spinner.stop(succeeded=True)
            self.spinner = None

    def finish(self) -> None:
        """Mark a touch that never came, as when the request times out, with a cross."""
        if self.spinner:
            self.spinner.stop(succeeded=False)
            self.spinner = None


class ProtectedKeychainStore(Store):
    """The data-protection keychain, where reading credentials needs Touch ID, an Apple Watch or the login password.

    A random data key lives in an item protected by user presence. Each key is stored AES-GCM encrypted with
    the data key, in an unprotected item named after its username, so usernames can be read without a prompt.
    One unlock decrypts everything, and all of it goes into the git credential-cache, so the user authenticates
    at most once per cache expiry (15 minutes by default) for every service. Credentials that KeyringStore saved
    move here when they're first read.

    Even attribute-only queries prompt when they match the data key's item, so every query except the one that
    unlocks it is narrowed by service or by label.

    Security keys, such as YubiKeys, can also unlock the data key: each enrolled one stores the data key wrapped
    with its hmac-secret (see SecurityKey). Touch ID comes first, but when it can't be used, as in clamshell mode
    or on a Mac without a sensor, unlocking asks for a touch of a connected security key instead.
    """

    description = 'the keychain, protected by Touch ID'

    PREFIX = 'org.webkit.webkitcorepy:'
    DATA_KEY_SERVICE = 'org.webkit.webkitcorepy.data-key'
    DATA_KEY_ACCOUNT = 'user-presence'
    LABEL = 'org.webkit.webkitcorepy credential'
    SECURITY_KEY_SERVICE = 'org.webkit.webkitcorepy.security-key'
    SECURITY_KEY_LABEL = 'org.webkit.webkitcorepy security key'
    UNLOCK_PROMPT = 'unlock the credentials used by WebKit tools'
    VERSION = b'\x01'
    NONCE_SIZE = 12

    def __init__(
        self, helper: HelperKeychain | None = None, legacy: Callable[[], KeyringStore | None] = KeyringStore.create,
        cache: type[GitCredentialCache] = GitCredentialCache, security_key: type[SecurityKey] = SecurityKey,
        biometry_available: Callable[[], bool] = biometry_available,
    ) -> None:
        self.helper = helper or HelperKeychain()
        self._create_legacy = legacy
        self._legacy: list[KeyringStore | None] = []
        self.credential_cache = cache
        self.security_key = security_key
        self.biometry_available = biometry_available
        self._data_key: bytes | None = None

    @property
    def legacy(self) -> KeyringStore | None:
        """Where credentials were kept before this store. Only imported once there's something to migrate."""
        if not self._legacy:
            self._legacy.append(self._create_legacy())
        return self._legacy[0]

    def service(self, url: str) -> str:
        return self.PREFIX + url

    def username(self, url: str, authenticate: bool = True) -> str | None:
        accounts = self.helper.accounts(self.service(url))
        if accounts:
            return accounts[0] if len(accounts) == 1 else None
        # Reading the username from the keyring can prompt.
        if not authenticate or not self.legacy:
            return None
        return self._from_legacy(lambda legacy: legacy.username(url))

    def get(self, url: str, username: str) -> str | None:
        sealed = {(service, account): data for service, account, data in self.helper.items(self.LABEL)}
        if (self.service(url), username) not in sealed:
            return self._migrate(url, username)

        data_key = self._unlock()
        if not data_key:
            return None
        result = None
        for (service, account), data in sealed.items():
            value = self.open(data_key, service, account, data)
            if value is None:
                continue
            if service == self.service(url) and account == username:
                result = value
            else:
                # credentials() caches the requested key once it's validated.
                self.cache(service[len(self.PREFIX):], account, value)
        return result

    def set(self, url: str, username: str, key: str) -> None:
        data_key = self._unlock() or self._create_data_key()
        self.helper.delete(self.service(url))
        self.helper.set(self.service(url), username, self.seal(data_key, self.service(url), username, key), label=self.LABEL, replace=False)

    def delete(self, url: str) -> None:
        # Forget the cached copy first: it must not outlive the credentials even if deleting them fails.
        self.uncache(url)
        self.helper.delete(self.service(url))
        self._from_legacy(lambda legacy: legacy.delete(url))

    def cache(self, url: str, username: str, key: str) -> None:
        self.credential_cache.store(url, username, key)

    def uncache(self, url: str) -> None:
        self.credential_cache.erase(url)

    def security_keys(self) -> list[dict[str, Any]]:
        """Records of enrolled security keys. Reading them never prompts."""
        records = []
        for _, _, data in self.helper.items(self.SECURITY_KEY_LABEL):
            try:
                records.append(json.loads(data.decode('utf-8')))
            except ValueError:
                continue
        return records

    def add_security_key(self) -> None:
        """Enroll the connected security key. Needs the data key unlocked, then two touches of the security key."""
        devices = self.security_key.devices()
        if not devices:
            raise SecurityKeyError('No security key is connected')
        data_key = self._unlock() or self._create_data_key()
        indicator = _TouchIndicator(
            lambda touch: 'Touch your security key ({} of 2) to let it unlock the credentials used by WebKit tools'.format(touch),
        )
        try:
            record = self.security_key.enroll(devices[0], data_key, prompt=indicator.prompt, received=indicator.received)
        except SecurityKeyError:
            raise
        except Exception as error:  # fido2's errors, including timeouts.
            raise SecurityKeyError('Failed to enroll the security key: {}'.format(error))
        finally:
            indicator.finish()
        self.helper.set(
            self.SECURITY_KEY_SERVICE, record['credential'], json.dumps(record).encode('utf-8'), label=self.SECURITY_KEY_LABEL,
        )

    def remove_security_keys(self) -> None:
        self.helper.delete(self.SECURITY_KEY_SERVICE)

    def _unlock(self) -> bytes | None:
        if self._data_key is None:
            records = self.security_keys()
            # Prefer Touch ID, whose dialog also falls back to an Apple Watch or the password.
            if records and not self.biometry_available():
                indicator = _TouchIndicator(lambda touch: 'Touch your security key to {}'.format(self.UNLOCK_PROMPT))
                try:
                    self._data_key = self.security_key.unlock(records, prompt=indicator.prompt, received=indicator.received)
                finally:
                    indicator.finish()
        if self._data_key is None:
            self._data_key = self.helper.get(self.DATA_KEY_SERVICE, self.DATA_KEY_ACCOUNT, prompt=self.UNLOCK_PROMPT)
        return self._data_key

    def _create_data_key(self) -> bytes:
        # Only called once unlocking found no data key, which doesn't prompt. Never replace an existing
        # data key: that would make every credential sealed with it unreadable.
        data_key = os.urandom(32)
        try:
            self.helper.set(self.DATA_KEY_SERVICE, self.DATA_KEY_ACCOUNT, data_key, protected=True, replace=False)
        except KeychainError as error:
            if error.status != DUPLICATE_ITEM:
                raise
            # Another process created one first.
            existing = self._unlock()
            if not existing:
                raise
            return existing
        # Security keys enrolled before wrap a data key that's gone.
        self.remove_security_keys()
        self._data_key = data_key
        return data_key

    def _from_legacy(self, operation: Callable[[KeyringStore], T]) -> T | None:
        legacy = self.legacy
        if not legacy:
            return None
        # RuntimeError means keyring has no usable backend.
        errors: tuple[type[Exception], ...] = (RuntimeError, AttributeError) + legacy.errors
        try:
            return operation(legacy)
        except errors as error:
            log.debug('Failed to use the keyring: {}'.format(error))
            return None

    def _migrate(self, url: str, username: str) -> str | None:
        key = self._from_legacy(lambda legacy: legacy.get(url, username))
        if key is None:
            return None
        try:
            self.set(url, username, key)
        except KeychainError as error:
            log.debug("Failed to move credentials for '{}' out of the keyring: {}".format(url, error))
            return key
        self._from_legacy(lambda legacy: legacy.delete(url))
        sys.stderr.write("Moved credentials for '{}' to {}\n".format(url, self.description))
        return key

    @classmethod
    def _aad(cls, service: str, account: str) -> bytes:
        return service.encode('utf-8') + b'\0' + account.encode('utf-8')

    @classmethod
    def seal(cls, data_key: bytes, service: str, account: str, value: str) -> bytes:
        from cryptography.hazmat.primitives.ciphers.aead import AESGCM

        nonce = os.urandom(cls.NONCE_SIZE)
        ciphertext: bytes = AESGCM(data_key).encrypt(nonce, value.encode('utf-8'), cls._aad(service, account))
        return cls.VERSION + nonce + ciphertext

    @classmethod
    def open(cls, data_key: bytes, service: str, account: str, data: bytes) -> str | None:
        from cryptography.exceptions import InvalidTag
        from cryptography.hazmat.primitives.ciphers.aead import AESGCM

        if not data.startswith(cls.VERSION):
            return None
        nonce = data[len(cls.VERSION):len(cls.VERSION) + cls.NONCE_SIZE]
        try:
            plaintext: bytes = AESGCM(data_key).decrypt(nonce, data[len(cls.VERSION) + cls.NONCE_SIZE:], cls._aad(service, account))
            return plaintext.decode('utf-8')
        except (InvalidTag, ValueError):
            log.debug("Failed to decrypt the keychain item for '{}' ({})".format(service, account))
            return None
