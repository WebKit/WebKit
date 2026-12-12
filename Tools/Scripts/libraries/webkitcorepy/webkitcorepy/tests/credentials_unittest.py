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

import importlib
import sys
import unittest
from unittest.mock import patch

from webkitcorepy import OutputCapture, Terminal, credentials, credential_username, mocks
from webkitcorepy.credential_stores import KeyringStore, ProtectedKeychainStore, Store
from webkitcorepy.macos_keychain import KeychainError, USER_CANCELED
from webkitcorepy.tests.macos_keychain_unittest import FakeKeychain

URL = 'https://example.com'


class FakeStore(Store):
    def __init__(self, username=None, key=None, error=None):
        self.stored = dict(username=username, key=key)
        self.error = error
        self.calls = []

    def username(self, url, authenticate=True):
        self.calls.append(('username', authenticate))
        return self.stored['username']

    def get(self, url, username):
        self.calls.append(('get', username))
        if self.error:
            raise self.error
        return self.stored['key']

    def set(self, url, username, key):
        self.calls.append(('set', username, key))
        self.stored = dict(username=username, key=key)

    def cache(self, url, username, key):
        self.calls.append(('cache', username, key))

    def uncache(self, url):
        self.calls.append(('uncache',))


class FakeCredentialCache(object):
    entries: dict = {}

    @classmethod
    def get(cls, url):
        return cls.entries.get(url)

    @classmethod
    def store(cls, url, username, secret):
        cls.entries[url] = (username, secret)

    @classmethod
    def erase(cls, url):
        cls.entries.pop(url, None)


class CredentialsTest(unittest.TestCase):
    def setUp(self):
        self.store = None
        self.cached = None  # What git's credential-cache holds.
        # webkitcorepy.credentials is also the name of the function the package exports.
        module = importlib.import_module('webkitcorepy.credentials')
        for name, value in (('_store', lambda: self.store), ('_cached', lambda url: self.cached)):
            patcher = patch.object(module, name, new=value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def no_store(self):
        raise AssertionError('Created the store, which starts xcode-select and the keychain helper')

    def test_cached(self):
        self.cached = ('user', 'key')
        self.store = FakeStore()
        with mocks.Environment():
            self.assertEqual(('user', 'key'), credentials(URL, required=False))
        # Reading the cache doesn't push its expiration back.
        self.assertEqual([], self.store.calls)

    def test_cached_without_store(self):
        self.cached = ('user', 'key')
        module = importlib.import_module('webkitcorepy.credentials')
        with mocks.Environment(), patch.object(module, '_store', new=self.no_store):
            self.assertEqual(('user', 'key'), credentials(URL, required=False))
            self.assertEqual('user', credential_username(URL))

    def test_from_store(self):
        self.store = FakeStore(username='user', key='key')
        with mocks.Environment():
            self.assertEqual(('user', 'key'), credentials(URL, required=False))
            self.assertEqual(('user', 'key'), credentials(URL, required=False))
        self.assertEqual([('username', True), ('get', 'user'), ('cache', 'user', 'key')], self.store.calls)

    def test_environment(self):
        self.store = FakeStore(username='user', key='key')
        with mocks.Environment(EXAMPLE_COM_USERNAME='env-user', EXAMPLE_COM_PASSWORD='env-key'):
            self.assertEqual(('env-user', 'env-key'), credentials(URL, required=False))
        self.assertEqual([], self.store.calls)

    def test_needs_user(self):
        self.store = FakeStore(username='user', error=KeychainError(USER_CANCELED))
        with mocks.Environment():
            self.assertEqual((None, None), credentials(URL, required=False))

    def test_needs_user_prompts_without_saving(self):
        self.store = FakeStore(username='user', error=KeychainError(USER_CANCELED))
        with OutputCapture() as captured, mocks.Environment(), \
                Terminal.override_atty(sys.stdin), Terminal.override_atty(sys.stderr), \
                patch('getpass.getpass', return_value='typed'):
            self.assertEqual(('user', 'typed'), credentials(URL, save_in_keyring=True))
        self.assertNotIn(('set', 'user', 'typed'), self.store.calls)
        self.assertEqual('Credentials cached in process.\n', captured.stderr.getvalue())

    def test_prompted_and_saved(self):
        self.store = FakeStore(username='user')
        with OutputCapture(), mocks.Environment(), \
                Terminal.override_atty(sys.stdin), Terminal.override_atty(sys.stderr), \
                patch('getpass.getpass', return_value='typed'):
            self.assertEqual(('user', 'typed'), credentials(URL, save_in_keyring=True))
        self.assertEqual(
            [('username', True), ('get', 'user'), ('set', 'user', 'typed'), ('cache', 'user', 'typed')],
            self.store.calls,
        )

    def test_failed_validation_uncaches(self):
        self.cached = ('user', 'stale')
        self.store = FakeStore()
        with mocks.Environment():
            self.assertEqual(
                (None, None),
                credentials(URL, required=False, validater=lambda username, key: False, validate_existing_credentials=True),
            )
        self.assertIn(('uncache',), self.store.calls)

    def test_username_never_reads_keys(self):
        self.store = FakeStore(username='user', key='key')
        with mocks.Environment():
            self.assertEqual('user', credential_username(URL))
        self.assertEqual([('username', False)], self.store.calls)

    def test_username_from_cache(self):
        self.cached = ('cached-user', 'key')
        self.store = FakeStore()
        with mocks.Environment():
            self.assertEqual('cached-user', credential_username(URL))
        self.assertEqual([], self.store.calls)


class FakeKeyring(object):
    """Stands in for the keyring package: passwords map (service, account) to a string."""

    class errors(object):
        class KeyringError(Exception):
            pass

    def __init__(self, passwords=None, error=None):
        self.passwords = dict(passwords or {})
        self.error = error

    def get_password(self, service, account):
        if self.error:
            raise self.error
        return self.passwords.get((service, account))

    def set_password(self, service, account, password):
        self.passwords[(service, account)] = password

    def delete_password(self, service, account):
        if (service, account) not in self.passwords:
            raise self.errors.KeyringError('Item not found')
        del self.passwords[(service, account)]


class ProtectedKeychainStoreTest(unittest.TestCase):
    OTHER = 'https://other.example.com'

    def setUp(self):
        FakeCredentialCache.entries = {}
        self.helper = FakeKeychain()
        self.legacy = FakeKeyring()

    def tearDown(self):
        # Only reading the data key itself may prompt.
        self.assertEqual([], self.helper.unexpected_prompts)

    def store(self):
        return ProtectedKeychainStore(helper=self.helper, legacy=lambda: KeyringStore(self.legacy), cache=FakeCredentialCache)

    def data_key(self):
        return self.helper.entries[(ProtectedKeychainStore.DATA_KEY_SERVICE, ProtectedKeychainStore.DATA_KEY_ACCOUNT)]

    def test_round_trip(self):
        self.store().set(URL, 'user', 'k\xebey')
        data_key, protected, _ = self.data_key()
        self.assertEqual(32, len(data_key))
        self.assertTrue(protected, 'The data key must require user presence')
        sealed, protected, label = self.helper.entries[(ProtectedKeychainStore.PREFIX + URL, 'user')]
        self.assertFalse(protected)
        self.assertEqual(ProtectedKeychainStore.LABEL, label)
        self.assertNotIn('k\xebey'.encode('utf-8'), sealed)

        store = self.store()
        self.assertEqual('user', store.username(URL, authenticate=False))
        self.assertEqual('k\xebey', store.get(URL, 'user'))
        self.assertEqual([ProtectedKeychainStore.UNLOCK_PROMPT] * 2, [p for p in self.helper.prompts if p])

    def test_data_key_kept(self):
        self.store().set(URL, 'user', 'key')
        data_key = self.data_key()
        self.store().set(self.OTHER, 'other-user', 'other-key')
        self.assertEqual(data_key, self.data_key())
        self.assertEqual('key', self.store().get(URL, 'user'))

    def test_data_key_race(self):
        store = self.store()
        unlocks = []

        def get(service, account, prompt=None):
            if service == ProtectedKeychainStore.DATA_KEY_SERVICE and not unlocks:
                unlocks.append(prompt)
                # Another process creates the data key after this one found none.
                self.helper.entries[(service, account)] = (b'k' * 32, True, None)
                return None
            return FakeKeychain.get(self.helper, service, account, prompt=prompt)

        self.helper.get = get
        store.set(URL, 'user', 'key')
        self.assertEqual((b'k' * 32, True, None), self.data_key())
        self.assertEqual('key', ProtectedKeychainStore.open(b'k' * 32, ProtectedKeychainStore.PREFIX + URL, 'user', self.helper.entries[(ProtectedKeychainStore.PREFIX + URL, 'user')][0]))

    def test_one_unlock_caches_every_service(self):
        writer = self.store()
        writer.set(URL, 'user', 'key')
        writer.set(self.OTHER, 'other-user', 'other-key')

        self.assertEqual('key', self.store().get(URL, 'user'))
        self.assertEqual({self.OTHER: ('other-user', 'other-key')}, FakeCredentialCache.entries)

    def test_tampered(self):
        self.store().set(URL, 'user', 'key')
        # Moving a sealed key to another account must not decrypt.
        service = ProtectedKeychainStore.PREFIX + URL
        self.helper.entries[(service, 'mallory')] = self.helper.entries.pop((service, 'user'))
        self.assertIsNone(self.store().get(URL, 'mallory'))

    def test_migrate(self):
        self.legacy.passwords = {(URL, 'username'): 'user', (URL, 'user'): 'key'}
        store = self.store()
        self.assertIsNone(store.username(URL, authenticate=False), 'Reading the username from the keyring can prompt')
        self.assertEqual('user', store.username(URL))
        with OutputCapture() as captured:
            self.assertEqual('key', store.get(URL, 'user'))
        self.assertEqual({}, self.legacy.passwords)
        self.assertIn((ProtectedKeychainStore.PREFIX + URL, 'user'), self.helper.entries)
        self.assertIn("Moved credentials for '{}'".format(URL), captured.stderr.getvalue())
        self.assertEqual('key', self.store().get(URL, 'user'))

    def test_migrate_cancelled(self):
        self.store().set(self.OTHER, 'other-user', 'other-key')
        self.legacy.passwords = {(URL, 'username'): 'user', (URL, 'user'): 'key'}
        store = self.store()

        def cancel(service, account, prompt=None):
            if service == ProtectedKeychainStore.DATA_KEY_SERVICE:
                raise KeychainError(USER_CANCELED)
            return FakeKeychain.get(self.helper, service, account, prompt=prompt)

        self.helper.get = cancel
        with OutputCapture():
            self.assertEqual('key', store.get(URL, 'user'))
        self.assertIn((URL, 'user'), self.legacy.passwords, 'Keyring items stay until they can be moved')

    def test_keyring_unused_after_migration(self):
        self.store().set(URL, 'user', 'key')

        def no_keyring():
            raise AssertionError('Imported keyring for credentials already in the data-protection keychain')

        store = ProtectedKeychainStore(helper=self.helper, legacy=no_keyring, cache=FakeCredentialCache)
        self.assertEqual('user', store.username(URL))
        self.assertEqual('key', store.get(URL, 'user'))

    def test_keyring_error(self):
        self.legacy.error = FakeKeyring.errors.KeyringError('Keychain locked')
        self.assertIsNone(self.store().username(URL))
        self.assertIsNone(self.store().get(URL, 'user'))

    def test_no_keyring(self):
        store = ProtectedKeychainStore(helper=self.helper, legacy=lambda: None, cache=FakeCredentialCache)
        self.assertIsNone(store.username(URL))
        self.assertIsNone(store.get(URL, 'user'))

    def test_set_replaces_account(self):
        store = self.store()
        store.set(URL, 'old', 'key')
        store.set(URL, 'new', 'key')
        self.assertEqual(['new'], self.helper.accounts(ProtectedKeychainStore.PREFIX + URL))

    def test_delete(self):
        store = self.store()
        store.set(URL, 'user', 'key')
        store.cache(URL, 'user', 'key')
        store.delete(URL)
        self.assertEqual([], self.helper.accounts(ProtectedKeychainStore.PREFIX + URL))
        self.assertEqual({}, FakeCredentialCache.entries)

    def test_delete_forgets_cache_even_if_keychain_fails(self):
        store = self.store()
        store.set(URL, 'user', 'key')
        store.cache(URL, 'user', 'key')

        def fail(service, account=None):
            raise KeychainError(None, 'boom')

        self.helper.delete = fail
        with self.assertRaises(KeychainError):
            store.delete(URL)
        self.assertEqual({}, FakeCredentialCache.entries)
