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

"""Generic-password items in the macOS keychain, through the Security framework.

This module only imports the standard library (apart from biometry_available(), which the helper never calls), so
that it can also run as a script under an interpreter other than the one running WebKit tooling. See HelperKeychain
for why that matters.
"""

from __future__ import annotations

import base64
import json
import os
import subprocess
import sys
from typing import IO, Any

# OSStatus values, from <Security/SecBase.h>.
ITEM_NOT_FOUND = -25300  # errSecItemNotFound
DUPLICATE_ITEM = -25299  # errSecDuplicateItem
INTERACTION_NOT_ALLOWED = -25308  # errSecInteractionNotAllowed
AUTH_FAILED = -25293  # errSecAuthFailed
USER_CANCELED = -128  # errSecUserCanceled
MISSING_ENTITLEMENT = -34018  # errSecMissingEntitlement

# SecAccessControlCreateFlags, from <Security/SecAccessControl.h>. Reading a protected item
# requires Touch ID, a paired Apple Watch, or the login password.
_BIOMETRY_ANY = 1 << 1
_DEVICE_PASSCODE = 1 << 4
_COMPANION = 1 << 5  # Named kSecAccessControlWatch before macOS 15.
_OR = 1 << 14
USER_PRESENCE = _BIOMETRY_ANY | _COMPANION | _DEVICE_PASSCODE | _OR

_UTF8 = 0x08000100  # kCFStringEncodingUTF8


def biometry_available() -> bool:
    """Whether Touch ID can authenticate the user right now. Never prompts.

    False on Macs without a sensor, and on laptops in clamshell mode without a Touch ID keyboard. Uses PyObjC,
    which internal builds of macOS include. Without it, or if LocalAuthentication can't answer, assumes Touch ID
    is available, since its dialog falls back to the password.
    """
    try:
        import LocalAuthentication
        import objc

        with objc.autorelease_pool():
            available, _ = LocalAuthentication.LAContext.alloc().init().canEvaluatePolicy_error_(
                LocalAuthentication.LAPolicyDeviceOwnerAuthenticationWithBiometrics, None,
            )
            return bool(available)
    except Exception:
        return True


class KeychainError(Exception):
    """A keychain operation failed. `status` is its OSStatus, or None if the helper itself failed."""

    def __init__(self, status: int | None, message: str | None = None) -> None:
        super().__init__(message or 'Keychain operation failed with OSStatus {}'.format(status))
        self.status = status

    @property
    def needs_user(self) -> bool:
        """The item needed authentication, which was refused or couldn't be shown (for example, over SSH)."""
        return self.status in (INTERACTION_NOT_ALLOWED, AUTH_FAILED, USER_CANCELED)


class _Security(object):
    """ctypes bindings for the Security and CoreFoundation calls Keychain needs, loaded on first use."""

    _shared: _Security | None = None

    @classmethod
    def shared(cls) -> _Security:
        if cls._shared is None:
            cls._shared = cls()
        return cls._shared

    def __init__(self) -> None:
        import ctypes
        from ctypes import c_bool, c_char_p, c_int32, c_long, c_ulong, c_void_p

        self.ctypes = ctypes
        self.security = ctypes.CDLL('/System/Library/Frameworks/Security.framework/Security')
        self.cf = ctypes.CDLL('/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation')

        def function(library: Any, name: str, restype: Any, *argtypes: Any) -> Any:
            result = getattr(library, name)
            result.restype = restype
            result.argtypes = list(argtypes)
            return result

        self.CFRelease = function(self.cf, 'CFRelease', None, c_void_p)
        self.CFStringCreateWithBytes = function(self.cf, 'CFStringCreateWithBytes', c_void_p, c_void_p, c_char_p, c_long, ctypes.c_uint32, c_bool)
        self.CFStringGetLength = function(self.cf, 'CFStringGetLength', c_long, c_void_p)
        self.CFStringGetMaximumSizeForEncoding = function(self.cf, 'CFStringGetMaximumSizeForEncoding', c_long, c_long, ctypes.c_uint32)
        self.CFStringGetCString = function(self.cf, 'CFStringGetCString', c_bool, c_void_p, c_char_p, c_long, ctypes.c_uint32)
        self.CFDataCreate = function(self.cf, 'CFDataCreate', c_void_p, c_void_p, c_char_p, c_long)
        self.CFDataGetBytePtr = function(self.cf, 'CFDataGetBytePtr', c_void_p, c_void_p)
        self.CFDataGetLength = function(self.cf, 'CFDataGetLength', c_long, c_void_p)
        self.CFDictionaryCreate = function(self.cf, 'CFDictionaryCreate', c_void_p, c_void_p, c_void_p, c_void_p, c_long, c_void_p, c_void_p)
        self.CFDictionaryGetValue = function(self.cf, 'CFDictionaryGetValue', c_void_p, c_void_p, c_void_p)
        self.CFArrayGetCount = function(self.cf, 'CFArrayGetCount', c_long, c_void_p)
        self.CFArrayGetValueAtIndex = function(self.cf, 'CFArrayGetValueAtIndex', c_void_p, c_void_p, c_long)
        self.SecItemAdd = function(self.security, 'SecItemAdd', c_int32, c_void_p, c_void_p)
        self.SecItemCopyMatching = function(self.security, 'SecItemCopyMatching', c_int32, c_void_p, c_void_p)
        self.SecItemDelete = function(self.security, 'SecItemDelete', c_int32, c_void_p)
        self.SecAccessControlCreateWithFlags = function(self.security, 'SecAccessControlCreateWithFlags', c_void_p, c_void_p, c_void_p, c_ulong, c_void_p)

        self._key_callbacks = ctypes.addressof(c_void_p.in_dll(self.cf, 'kCFTypeDictionaryKeyCallBacks'))
        self._value_callbacks = ctypes.addressof(c_void_p.in_dll(self.cf, 'kCFTypeDictionaryValueCallBacks'))
        self.true = self.constant('kCFBooleanTrue', library=self.cf)

    def constant(self, name: str, library: Any = None) -> Any:
        return self.ctypes.c_void_p.in_dll(library or self.security, name).value

    def string(self, value: str) -> Any:
        encoded = value.encode('utf-8')
        return self.CFStringCreateWithBytes(None, encoded, len(encoded), _UTF8, False)

    def to_string(self, ref: Any) -> str:
        size = self.CFStringGetMaximumSizeForEncoding(self.CFStringGetLength(ref), _UTF8) + 1
        buffer = self.ctypes.create_string_buffer(size)
        if not self.CFStringGetCString(ref, buffer, size, _UTF8):
            raise KeychainError(None, 'Failed to decode a keychain string')
        return buffer.value.decode('utf-8')

    def data(self, value: bytes) -> Any:
        return self.CFDataCreate(None, value, len(value))

    def to_bytes(self, ref: Any) -> bytes:
        return self.ctypes.string_at(self.CFDataGetBytePtr(ref), self.CFDataGetLength(ref))

    def dictionary(self, pairs: list[tuple[str, Any]]) -> Any:
        void_array = self.ctypes.c_void_p * len(pairs)
        keys = void_array(*[self.constant(key) for key, _ in pairs])
        values = void_array(*[value for _, value in pairs])
        return self.CFDictionaryCreate(None, keys, values, len(pairs), self._key_callbacks, self._value_callbacks)

    def copy_matching(self, pairs: list[tuple[str, Any]]) -> Any:
        query = self.dictionary(pairs)
        result = self.ctypes.c_void_p()
        try:
            status = self.SecItemCopyMatching(query, self.ctypes.byref(result))
        finally:
            self.CFRelease(query)
        if status == ITEM_NOT_FOUND:
            return None
        if status:
            raise KeychainError(status)
        return result.value


class Keychain(object):
    """Generic passwords in the data-protection keychain.

    Login (file-based) keychain items, which the keyring package uses, trust the code signature of the process
    that created them. Ad-hoc signed interpreters, such as Homebrew's, python.org's and AppleInternal's, are
    identified by their cdhash, so every interpreter update breaks that trust and macOS prompts for the login
    password once per item. Data-protection keychain items instead belong to the keychain access group in the
    client's code-signing entitlements, and can require Touch ID to read.

    Any query that matches a protected item prompts the user, even one that only returns attributes,
    so queries that shouldn't prompt must be narrow enough to exclude protected items.
    """

    def _query(self, security: _Security, service: str | None, account: str | None = None, label: str | None = None) -> list[tuple[str, Any]]:
        pairs: list[tuple[str, Any]] = [('kSecClass', security.constant('kSecClassGenericPassword'))]
        if service is not None:
            pairs.append(('kSecAttrService', security.string(service)))
        if account is not None:
            pairs.append(('kSecAttrAccount', security.string(account)))
        if label is not None:
            pairs.append(('kSecAttrLabel', security.string(label)))
        pairs.append(('kSecUseDataProtectionKeychain', security.true))
        return pairs

    def _release(self, security: _Security, pairs: list[tuple[str, Any]], *keys: str) -> None:
        for key, value in pairs:
            if key in keys and value:
                security.CFRelease(value)

    def _attributes(self, service: str | None, label: str | None = None) -> list[tuple[str, str]]:
        security = _Security.shared()
        pairs = self._query(security, service, label=label) + [
            ('kSecReturnAttributes', security.true),
            ('kSecMatchLimit', security.constant('kSecMatchLimitAll')),
        ]
        try:
            result = security.copy_matching(pairs)
        finally:
            self._release(security, pairs, 'kSecAttrService', 'kSecAttrLabel')
        if not result:
            return []
        try:
            items = []
            for index in range(security.CFArrayGetCount(result)):
                item = security.CFArrayGetValueAtIndex(result, index)
                values = [security.CFDictionaryGetValue(item, security.constant(key)) for key in ('kSecAttrService', 'kSecAttrAccount')]
                if all(values):
                    items.append((security.to_string(values[0]), security.to_string(values[1])))
            return items
        finally:
            security.CFRelease(result)

    def accounts(self, service: str) -> list[str]:
        """Accounts with an item for `service`. Prompts if one of them is protected."""
        return [account for _, account in self._attributes(service)]

    def items(self, label: str) -> list[tuple[str, str, bytes]]:
        """(service, account, data) for every item with `label`. Prompts if one of them is protected."""
        result = []
        for service, account in self._attributes(None, label=label):
            data = self.get(service, account)
            if data is not None:
                result.append((service, account, data))
        return result

    def get(self, service: str, account: str, prompt: str | None = None) -> bytes | None:
        """The item's data. Prompts with `prompt` if the item is protected by user presence."""
        security = _Security.shared()
        pairs = self._query(security, service, account) + [('kSecReturnData', security.true)]
        if prompt:
            pairs.append(('kSecUseOperationPrompt', security.string(prompt)))
        try:
            result = security.copy_matching(pairs)
        finally:
            self._release(security, pairs, 'kSecAttrService', 'kSecAttrAccount', 'kSecUseOperationPrompt')
        if not result:
            return None
        try:
            return security.to_bytes(result)
        finally:
            security.CFRelease(result)

    def set(self, service: str, account: str, data: bytes, protected: bool = False, label: str | None = None, replace: bool = True) -> None:
        """Store the item. Protected items need Touch ID, an Apple Watch or the login password to read.

        If `replace` is False and the item exists, raises KeychainError(DUPLICATE_ITEM) instead of replacing it.
        """
        if replace:
            self.delete(service, account)

        security = _Security.shared()
        pairs = self._query(security, service, account, label=label) + [('kSecValueData', security.data(data))]
        accessibility = security.constant('kSecAttrAccessibleWhenUnlockedThisDeviceOnly')
        if protected:
            access_control = security.SecAccessControlCreateWithFlags(None, accessibility, USER_PRESENCE, None)
            if not access_control:
                self._release(security, pairs, 'kSecAttrService', 'kSecAttrAccount', 'kSecAttrLabel', 'kSecValueData')
                raise KeychainError(None, 'Failed to create an access control for a keychain item')
            pairs.append(('kSecAttrAccessControl', access_control))
        else:
            pairs.append(('kSecAttrAccessible', accessibility))
        query = security.dictionary(pairs)
        try:
            status = security.SecItemAdd(query, None)
        finally:
            security.CFRelease(query)
            self._release(security, pairs, 'kSecAttrService', 'kSecAttrAccount', 'kSecAttrLabel', 'kSecValueData', 'kSecAttrAccessControl')
        if status:
            raise KeychainError(status)

    def delete(self, service: str, account: str | None = None) -> None:
        """Delete the service's item for `account`, or all of the service's items. Missing items are fine."""
        security = _Security.shared()
        pairs = self._query(security, service, account)
        query = security.dictionary(pairs)
        try:
            status = security.SecItemDelete(query)
        finally:
            security.CFRelease(query)
            self._release(security, pairs, 'kSecAttrService', 'kSecAttrAccount')
        if status and status != ITEM_NOT_FOUND:
            raise KeychainError(status)


class HelperKeychain(object):
    """Keychain, run in a helper process under Xcode's python3.

    Data-protection keychain access is granted by code-signing entitlements, which ad-hoc signed
    interpreters can't carry: their queries fail with errSecMissingEntitlement. Xcode's python3 is
    signed by Apple with com.apple.application-identifier = com.apple.python3, so this module runs
    itself under that interpreter, whichever one is running WebKit tooling. Requests and responses
    are JSON on the helper's stdin and stdout, so secrets never appear in a process's arguments.
    """

    PROBE_SERVICE = 'org.webkit.webkitcorepy.probe'

    _xcode_python: str | None = None

    def __init__(self, python: str | None = None) -> None:
        self._python = python

    @classmethod
    def xcode_python(cls) -> str | None:
        if cls._xcode_python is None:
            # xcode-select, unlike /usr/bin/python3, never offers to install the Command Line Tools.
            try:
                developer_dir = subprocess.run(
                    ['/usr/bin/xcode-select', '--print-path'], capture_output=True, encoding='utf-8',
                ).stdout.strip()
            except OSError:
                developer_dir = ''
            python = os.path.join(developer_dir, 'usr', 'bin', 'python3') if developer_dir else ''
            cls._xcode_python = python if python and os.access(python, os.X_OK) else ''
        return cls._xcode_python or None

    @property
    def python(self) -> str | None:
        return self._python or self.xcode_python()

    def _request(self, op: str, **arguments: Any) -> Any:
        python = self.python
        if not python:
            raise KeychainError(None, "Xcode's python3 isn't available to access the keychain")
        try:
            result = subprocess.run(
                [python, '-I', '-S', os.path.abspath(__file__)],
                input=json.dumps(dict(op=op, **arguments)), capture_output=True, encoding='utf-8',
            )
        except OSError as error:
            raise KeychainError(None, 'Failed to run the keychain helper: {}'.format(error))
        try:
            response = json.loads(result.stdout) if not result.returncode else None
        except ValueError:
            response = None
        if not isinstance(response, dict):
            raise KeychainError(None, 'The keychain helper failed: {}'.format((result.stderr or '').strip()))
        if response.get('status') is not None:
            raise KeychainError(response['status'])
        return response.get('result')

    def available(self) -> bool:
        """Whether the helper's interpreter can use the data-protection keychain.

        False if there's no Xcode python3, or it lacks the entitlement. Raises KeychainError for anything else, such
        as the helper crashing: falling back to another store then would hide the user's credentials from them.
        """
        if not self.python:
            return False
        try:
            self._request('probe')
            return True
        except KeychainError as error:
            if error.status == MISSING_ENTITLEMENT:
                return False
            raise

    def accounts(self, service: str) -> list[str]:
        return [str(account) for account in self._request('accounts', service=service) or []]

    def items(self, label: str) -> list[tuple[str, str, bytes]]:
        return [
            (str(service), str(account), base64.b64decode(data))
            for service, account, data in self._request('items', label=label) or []
        ]

    def get(self, service: str, account: str, prompt: str | None = None) -> bytes | None:
        data = self._request('get', service=service, account=account, prompt=prompt)
        return None if data is None else base64.b64decode(data)

    def set(self, service: str, account: str, data: bytes, protected: bool = False, label: str | None = None, replace: bool = True) -> None:
        self._request(
            'set', service=service, account=account, data=base64.b64encode(data).decode('ascii'),
            protected=protected, label=label, replace=replace,
        )

    def delete(self, service: str, account: str | None = None) -> None:
        self._request('delete', service=service, account=account)


def main(stdin: IO[str] | None = None, stdout: IO[str] | None = None, keychain: Keychain | None = None) -> int:
    """Serve one HelperKeychain request with the data-protection keychain."""
    stdin = stdin or sys.stdin
    stdout = stdout or sys.stdout
    keychain = keychain or Keychain()

    def encode(data: bytes) -> str:
        return base64.b64encode(data).decode('ascii')

    request = json.load(stdin)
    op = request.get('op')
    result: Any = None
    try:
        if op == 'probe':
            keychain.accounts(HelperKeychain.PROBE_SERVICE)
        elif op == 'accounts':
            result = keychain.accounts(request['service'])
        elif op == 'items':
            result = [[service, account, encode(data)] for service, account, data in keychain.items(request['label'])]
        elif op == 'get':
            data = keychain.get(request['service'], request['account'], prompt=request.get('prompt'))
            result = None if data is None else encode(data)
        elif op == 'set':
            keychain.set(
                request['service'], request['account'], base64.b64decode(request['data']),
                protected=bool(request.get('protected')), label=request.get('label'), replace=request.get('replace', True),
            )
        elif op == 'delete':
            keychain.delete(request['service'], request.get('account'))
        else:
            raise ValueError("Unknown keychain helper operation '{}'".format(op))
    except KeychainError as error:
        json.dump(dict(status=error.status), stdout)
        return 0
    json.dump(dict(result=result), stdout)
    return 0


if __name__ == '__main__':
    sys.exit(main())
