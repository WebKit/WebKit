# Copyright (C) 2021 Apple Inc. All rights reserved.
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

import getpass
import logging
import sys
from typing import Callable, Literal, NoReturn, TypeVar, Union, overload

from webkitcorepy import Environment, Terminal, string_utils
from webkitcorepy.credential_cache import GitCredentialCache
from webkitcorepy.credential_stores import KeyringStore, ProtectedKeychainStore, Store
from webkitcorepy.macos_keychain import HelperKeychain, KeychainError
from webkitcorepy.security_key import SecurityKeyError

log = logging.getLogger(__name__)

_cache: dict[str, tuple[str, str]] = dict()
_store_instance: list[Store | None] = []

Prompt = Union[str, Callable[[], str], None]
Validater = Union[Callable[[str, str], bool], None]
T = TypeVar('T')


def handle_keyring_error(error: Exception) -> NoReturn:
    sys.stderr.write('Could not access credentials from keychain. Please run `security unlock-keychain` before re-running this command.\n')
    sys.exit(1)


class _NeedsUser(Exception):
    """The store has the credential, but the user didn't or couldn't authenticate to read it."""


def _store() -> Store | None:
    if not _store_instance:
        store: Store | None = None
        if sys.platform == 'darwin':
            helper = HelperKeychain()
            try:
                if helper.available():
                    store = ProtectedKeychainStore(helper=helper)
            except KeychainError as error:
                sys.stderr.write('Could not access credentials from the keychain with {}: {}\n'.format(helper.python, error))
                sys.exit(1)
        _store_instance.append(store or KeyringStore.create())
    return _store_instance[0]


def _cached(url: str) -> tuple[str, str] | None:
    # Only ProtectedKeychainStore puts credentials in git's credential-cache. Reading them doesn't need the
    # store, so check before _store(), which starts xcode-select and the keychain helper.
    if sys.platform != 'darwin':
        return None
    return GitCredentialCache.get(url)


def _read(store: Store, read: Callable[[], T]) -> T | None:
    try:
        return read()
    except (RuntimeError, AttributeError):  # keyring has no usable backend.
        return None
    except KeychainError as error:
        if error.status is None:
            log.debug('Failed to read credentials from the keychain: {}'.format(error))
            return None
        if error.needs_user:
            raise _NeedsUser()
        handle_keyring_error(error)
    except store.errors as error:
        handle_keyring_error(error)


def _default_name(url: str, name: str | None) -> str:
    return name or url.split('/')[2].replace('.', '_')


# Required credentials are always returned, since credentials() exits if the user can't provide them.
@overload
def credentials(
    url: str, required: Literal[True] = ..., name: str | None = ..., prompt: Prompt = ..., key_name: str = ...,
    validater: Validater = ..., validate_existing_credentials: bool = ..., retry: int = ..., save_in_keyring: bool | None = ...,
) -> tuple[str, str]:
    ...


@overload
def credentials(
    url: str, required: bool = ..., name: str | None = ..., prompt: Prompt = ..., key_name: str = ...,
    validater: Validater = ..., validate_existing_credentials: bool = ..., retry: int = ..., save_in_keyring: bool | None = ...,
) -> tuple[str | None, str | None]:
    ...


def credentials(
    url: str, required: bool = True, name: str | None = None, prompt: Prompt = None, key_name: str = 'password',
    validater: Validater = None, validate_existing_credentials: bool = False, retry: int = 3, save_in_keyring: bool | None = None,
) -> tuple[str | None, str | None]:
    global _cache

    ignore_entry = False
    name = _default_name(url, name)
    if _cache.get(name):
        if not validate_existing_credentials:
            return _cache[name]
        elif validater and validater(*_cache[name]):
            return _cache[name]

        # If we've failed the validation check, invalidate cache and ignore the current keychain entry
        del _cache[name]
        ignore_entry = True

    username = Environment.instance().get('{}_USERNAME'.format(name.upper()))
    key = Environment.instance().get('{}_{}'.format(name.upper(), key_name.upper()))

    if username and key:
        _cache[name] = (username, key)
        return username, key

    cached = None if ignore_entry else _cached(url)
    if cached and not validate_existing_credentials:
        _cache[name] = cached
        return cached

    store = _store()
    if store and ignore_entry:
        store.uncache(url)

    username_prompted = False
    key_prompted = False
    from_store = False  # The credentials came from the store itself, rather than its cache.
    unreadable = False  # The store has the credentials, but the user didn't authenticate to read them.

    for attempt in range(retry):
        if not attempt and ignore_entry:
            continue
        if attempt:
            sys.stderr.write('Ignoring keychain values and re-prompting user\n')
        use_store = store is not None and not attempt

        if cached and not attempt and not username:
            username, key = cached

        if not username:
            if store and use_store:
                try:
                    username = _read(store, lambda: store.username(url))
                except _NeedsUser:
                    pass

            if not username and required:
                if not Terminal.isatty(sys.stderr) or not Terminal.isatty(sys.stdin):
                    raise OSError('No tty to prompt user for username')
                if prompt and callable(prompt):
                    prompt = prompt()
                sys.stderr.write("Authentication required to use {}\n".format(prompt or name))
                sys.stderr.write('Username: ')
                username = Terminal.input().strip()
                username_prompted = True

        if not key and username:
            if store and use_store:
                found_username = username
                try:
                    key = _read(store, lambda: store.get(url, found_username))
                    from_store = bool(key)
                except _NeedsUser:
                    unreadable = True

            if not key and required:
                if not Terminal.isatty(sys.stderr) or not Terminal.isatty(sys.stdin):
                    raise OSError('No tty to prompt user for username')
                key = getpass.getpass('{}: '.format(key_name.capitalize())).strip()
                key_prompted = True

        should_validate = validater and (username_prompted or key_prompted or validate_existing_credentials)
        if username and key and (not should_validate or (validater is not None and validater(username, key))):
            _cache[name] = (username, key)
            break

        if store:
            store.uncache(url)
        username = None
        key = None
        from_store = False

        if not required:  # Failed validation, but credentials aren't required
            break

        sys.stderr.write("Failed to validate credentials for '{}' ({} attempt)\n".format(url, string_utils.ordinal(attempt + 1)))

    if required and (not username or not key):
        sys.stderr.write("Exhausted attempts to prompt user for '{}' credentials\n".format(url))
        sys.exit(1)

    if store and username and key and from_store and not (username_prompted or key_prompted):
        store.cache(url, username, key)

    if store and (username_prompted or key_prompted):
        if not unreadable and (save_in_keyring or (save_in_keyring is None and Terminal.choose(
            'Store username and {} in {} for {}?'.format(key_name, store.description, url),
            default='Yes',
        ) == 'Yes')):
            sys.stderr.write('Storing credentials...\n')
            # Credentials are only prompted for when they're required, so they've been provided.
            assert username and key
            try:
                store.set(url, username, key)
                store.cache(url, username, key)
            except KeychainError as error:
                if not error.needs_user:
                    handle_keyring_error(error)
                sys.stderr.write('Credentials cached in process.\n')
            except store.errors as error:
                handle_keyring_error(error)
        else:
            sys.stderr.write('Credentials cached in process.\n')

    return username, key


def credential_username(url: str, name: str | None = None) -> str | None:
    """The username credentials() would return for `url`, without ever prompting the user."""
    name = _default_name(url, name)
    if _cache.get(name):
        return _cache[name][0]
    username = Environment.instance().get('{}_USERNAME'.format(name.upper()))
    if username:
        return username

    cached = _cached(url)
    if cached:
        return cached[0]
    store = _store()
    if not store:
        return None
    try:
        return _read(store, lambda: store.username(url, authenticate=False))
    except _NeedsUser:
        return None


def delete_credentials(url: str, name: str | None = None) -> None:
    global _cache

    name = _default_name(url, name)
    if name in _cache:
        del _cache[name]

    store = _store()
    if not store:
        return
    try:
        store.delete(url)
    except (RuntimeError, AttributeError):  # keyring has no usable backend.
        pass


def _protected_store() -> ProtectedKeychainStore:
    store = _store()
    if not isinstance(store, ProtectedKeychainStore):
        raise SecurityKeyError("Security keys need the macOS data-protection keychain, which isn't available")
    return store


def add_security_key() -> None:
    """Let the connected FIDO2 security key, such as a YubiKey, unlock credentials instead of Touch ID."""
    _protected_store().add_security_key()


def remove_security_keys() -> None:
    _protected_store().remove_security_keys()
