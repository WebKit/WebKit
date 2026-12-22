# Copyright (C) 2026 Apple Inc. All rights reserved.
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
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND
# ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
# ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
# SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
# CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
# OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

import importlib.machinery
import importlib.util
import io
import os
import shutil
import stat
import struct
import tempfile
import unittest
import zipfile
from unittest.mock import patch

SCRIPT_PATH = os.path.join(os.path.dirname(__file__), 'extract-zip')
SPEC = importlib.util.spec_from_file_location(
    'extract_zip',
    SCRIPT_PATH,
    loader=importlib.machinery.SourceFileLoader('extract_zip', SCRIPT_PATH),
)
extract_zip = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(extract_zip)

UnsafeArchive = extract_zip.UnsafeArchive
ProgressReporter = extract_zip.ProgressReporter
entry_components = extract_zip.entry_components
extract = extract_zip.extract
main = extract_zip.main


def add_file(archive, name, data=b'data', mode=0o644):
    info = zipfile.ZipInfo(name)
    info.create_system = 3
    info.external_attr = (stat.S_IFREG | mode) << 16
    archive.writestr(info, data)


def add_symlink(archive, name, target):
    info = zipfile.ZipInfo(name)
    info.create_system = 3
    info.external_attr = (stat.S_IFLNK | 0o777) << 16
    archive.writestr(info, target)


class TestEntryComponents(unittest.TestCase):
    def test_relative(self):
        self.assertEqual(entry_components('results.html'), ['results.html'])
        self.assertEqual(entry_components('./a/b/c.txt'), ['a', 'b', 'c.txt'])
        self.assertEqual(entry_components('a//b/'), ['a', 'b'])
        self.assertEqual(entry_components('a\\..\\b.txt'), ['a\\..\\b.txt'])
        self.assertEqual(entry_components('./'), [])

    def test_unsafe(self):
        for name in ('/etc/passwd', '../x', 'a/../../x', 'a/..'):
            with self.assertRaises(UnsafeArchive, msg=repr(name)):
                entry_components(name)


class TestExtract(unittest.TestCase):
    def setUp(self):
        self.root = tempfile.mkdtemp()
        self.destination = os.path.join(self.root, 'results', 'builder', '1234 (5)')
        self.outside = os.path.join(self.root, 'outside')
        os.makedirs(self.outside)

    def tearDown(self):
        shutil.rmtree(self.root)

    def archive(self, name='archive.zip'):
        return zipfile.ZipFile(os.path.join(self.root, name), 'w')

    def path(self, name='archive.zip'):
        return os.path.join(self.root, name)

    def assertRejected(self, **kwargs):
        with self.assertRaises((UnsafeArchive, zipfile.BadZipFile)):
            extract(self.path(), self.destination, **kwargs)
        self.assertFalse(os.path.lexists(self.destination))
        self.assertEqual(os.listdir(self.outside), [])
        if not kwargs:
            self.assertEqual(main([self.path(), self.destination]), 1)
            self.assertFalse(os.path.lexists(self.destination))

    def test_extract(self):
        with self.archive() as archive:
            archive.writestr('dir/', '')
            add_file(archive, 'results.html', b'<html>', mode=0o600)
            add_file(archive, 'dir/sub/full_results.json', b'{}', mode=0o4755)
        extract(self.path(), self.destination)

        with open(os.path.join(self.destination, 'results.html'), 'rb') as f:
            self.assertEqual(f.read(), b'<html>')
        self.assertEqual(stat.S_IMODE(os.stat(self.destination).st_mode), 0o755)
        self.assertEqual(stat.S_IMODE(os.stat(os.path.join(self.destination, 'dir', 'sub')).st_mode), 0o755)
        self.assertEqual(stat.S_IMODE(os.stat(os.path.join(self.destination, 'results.html')).st_mode), 0o644)
        self.assertEqual(stat.S_IMODE(os.stat(os.path.join(self.destination, 'dir', 'sub', 'full_results.json')).st_mode), 0o644)

    def test_permissions_ignore_umask(self):
        with self.archive() as archive:
            add_file(archive, 'dir/sub/results.html')
            archive.writestr('empty/', '')
        old_umask = os.umask(0o077)
        try:
            extract(self.path(), self.destination)
        finally:
            os.umask(old_umask)
        for path in ('', 'dir', 'dir/sub', 'empty'):
            self.assertEqual(stat.S_IMODE(os.stat(os.path.join(self.destination, path)).st_mode), 0o755, msg=path)
        self.assertEqual(stat.S_IMODE(os.stat(os.path.join(self.destination, 'dir', 'sub', 'results.html')).st_mode), 0o644)

    def test_rejects_empty_file_name(self):
        for name in ('', '.'):
            with self.archive() as archive:
                add_file(archive, 'results.html')
                add_file(archive, name)
            self.assertRejected()

    def test_rejects_symlink(self):
        with self.archive() as archive:
            add_file(archive, 'results.html')
            add_symlink(archive, 'esc', '../../../outside')
            add_file(archive, 'esc/escaped.txt')
        self.assertRejected()

    def test_rejects_special_files(self):
        for file_type in (stat.S_IFIFO, stat.S_IFCHR, stat.S_IFBLK, stat.S_IFSOCK):
            with self.archive() as archive:
                info = zipfile.ZipInfo('special')
                info.create_system = 3
                info.external_attr = (file_type | 0o644) << 16
                archive.writestr(info, 'x')
            self.assertRejected()

    def test_rejects_traversal(self):
        for name in ('../../../outside/escaped.txt', '/tmp/absolute.txt'):
            with self.archive() as archive:
                add_file(archive, 'results.html')
                add_file(archive, name)
            self.assertRejected()

    def test_rejects_file_directory_collision(self):
        with self.archive() as archive:
            add_file(archive, 'results.html')
            archive.writestr('x/', '')
            add_file(archive, 'x')
        self.assertRejected()

    def test_rejects_directory_file_collision(self):
        with self.archive() as archive:
            add_file(archive, 'x')
            add_file(archive, 'x/y')
        self.assertRejected()

    def test_rejects_duplicate_entry(self):
        with self.archive() as archive:
            add_file(archive, 'results.html', b'first')
            with self.assertWarns(UserWarning):
                add_file(archive, 'results.html', b'second')
        self.assertRejected()

    def test_rejects_corrupt_entry(self):
        with self.archive() as archive:
            add_file(archive, 'results.html')
            add_file(archive, 'corrupt.txt', b'A' * 1000)
        with open(self.path(), 'r+b') as f:
            data = f.read()
            f.seek(data.index(b'A' * 1000))
            f.write(b'B')
        self.assertRejected()

    def test_rejects_unsupported_compression(self):
        with self.archive() as archive:
            add_file(archive, 'results.html')
        with open(self.path(), 'r+b') as f:
            data = f.read()
            # Change the compression method in both the local and central directory headers to one zipfile can't read.
            for signature, offset in ((b'PK\x03\x04', 8), (b'PK\x01\x02', 10)):
                f.seek(data.index(signature) + offset)
                f.write(struct.pack('<H', 99))
        with self.assertRaises(NotImplementedError):
            extract(self.path(), self.destination)
        self.assertFalse(os.path.lexists(self.destination))
        self.assertEqual(main([self.path(), self.destination]), 1)
        self.assertFalse(os.path.lexists(self.destination))

    def test_size_limit(self):
        with self.archive() as archive:
            add_file(archive, 'a.txt', b'a' * 600)
            add_file(archive, 'b.txt', b'b' * 600)
        self.assertRejected(max_size=1000)
        extract(self.path(), self.destination, max_size=1200)

    def test_entry_limit(self):
        with self.archive() as archive:
            for index in range(3):
                add_file(archive, f'{index}.txt')
        self.assertRejected(max_entries=2)
        extract(self.path(), self.destination, max_entries=3)

    def test_entry_limit_counts_implied_directories(self):
        with self.archive() as archive:
            add_file(archive, 'a/b/c.txt')
            add_file(archive, 'a/d.txt')
        self.assertRejected(max_entries=3)
        extract(self.path(), self.destination, max_entries=4)

    def test_name_length_limit(self):
        with self.archive() as archive:
            add_file(archive, ('a' * 31 + '/') * 32 + 'b')
        self.assertRejected()

        # A name at the limit is accepted, even though it may exceed PATH_MAX once joined to the destination.
        name = ('a' * 31 + '/') * 31 + 'b' * 32
        self.assertEqual(len(name), extract_zip.MAX_NAME_LENGTH)
        extract_zip.validate([zipfile.ZipInfo(name)], extract_zip.MAX_UNCOMPRESSED_SIZE, extract_zip.MAX_ENTRIES)

    def test_depth_limit(self):
        with self.archive() as archive:
            add_file(archive, 'a/' * extract_zip.MAX_DEPTH + 'b.txt')
        self.assertRejected()

        with self.archive() as archive:
            add_file(archive, 'a/' * (extract_zip.MAX_DEPTH - 1) + 'b.txt')
        extract(self.path(), self.destination)

    def test_extract_into_existing_destination(self):
        os.makedirs(os.path.join(self.destination, 'scan-build-output'))
        with open(os.path.join(self.destination, 'unexpected_results.json'), 'w') as f:
            f.write('existing')
        with self.archive() as archive:
            add_file(archive, 'scan-build-output/unexpected_results.json', b'{}')
            add_file(archive, 'unexpected_results.json', b'overwritten')
        extract(self.path(), self.destination)
        with open(os.path.join(self.destination, 'scan-build-output', 'unexpected_results.json'), 'rb') as f:
            self.assertEqual(f.read(), b'{}')
        with open(os.path.join(self.destination, 'unexpected_results.json'), 'rb') as f:
            self.assertEqual(f.read(), b'overwritten')

    def test_failure_keeps_existing_entries(self):
        os.makedirs(os.path.join(self.destination, 'existing-dir'))
        with open(os.path.join(self.destination, 'existing-dir', 'kept.txt'), 'w') as f:
            f.write('kept')
        with self.archive() as archive:
            add_file(archive, 'existing-dir/new.txt')
            add_file(archive, 'new-dir/sub/new.txt')
            add_file(archive, 'corrupt.txt', b'A' * 1000)
        with open(self.path(), 'r+b') as f:
            data = f.read()
            f.seek(data.index(b'A' * 1000))
            f.write(b'B')
        with self.assertRaises(zipfile.BadZipFile):
            extract(self.path(), self.destination)
        self.assertEqual(os.listdir(self.destination), ['existing-dir'])
        self.assertEqual(os.listdir(os.path.join(self.destination, 'existing-dir')), ['kept.txt'])

    def secret(self):
        secret = os.path.join(self.outside, 'passwords.json')
        with open(secret, 'w') as f:
            f.write('{}')
        os.chmod(secret, 0o600)
        return secret

    def assertSecretUntouched(self, secret):
        self.assertEqual(sorted(os.listdir(self.outside)), ['passwords.json'])
        with open(secret) as f:
            self.assertEqual(f.read(), '{}')
        self.assertEqual(stat.S_IMODE(os.stat(secret).st_mode), 0o600)

    def test_refuses_existing_hard_link(self):
        secret = self.secret()
        os.makedirs(os.path.join(self.destination, 'dir'))
        os.link(secret, os.path.join(self.destination, 'dir', 'results.html'))
        with self.archive() as archive:
            add_file(archive, 'dir/results.html', b'overwritten')
        with self.assertRaises(UnsafeArchive):
            extract(self.path(), self.destination)
        self.assertEqual(os.listdir(self.destination), ['dir'])
        self.assertSecretUntouched(secret)

    def test_refuses_existing_symlink(self):
        secret = self.secret()
        os.makedirs(os.path.join(self.destination, 'dir'))
        os.symlink(self.outside, os.path.join(self.destination, 'dir', 'rce'))
        with self.archive() as archive:
            add_file(archive, 'dir/rce/escaped.txt')
        with self.assertRaises(UnsafeArchive):
            extract(self.path(), self.destination)
        self.assertEqual(os.listdir(os.path.join(self.destination, 'dir')), ['rce'])
        self.assertSecretUntouched(secret)

    def test_refuses_symlinked_destination(self):
        os.makedirs(os.path.dirname(self.destination))
        os.symlink(self.outside, self.destination)
        with self.archive() as archive:
            add_file(archive, 'escaped.txt')
        with self.assertRaises(UnsafeArchive):
            extract(self.path(), self.destination)
        self.assertTrue(os.path.islink(self.destination))
        self.assertEqual(os.listdir(self.outside), [])

    def test_main(self):
        with self.archive() as archive:
            add_file(archive, 'results.html')
        self.assertEqual(main([self.path(), self.destination]), 0)
        self.assertTrue(os.path.isfile(os.path.join(self.destination, 'results.html')))

    def test_main_bad_archive(self):
        with open(self.path('bad.zip'), 'wb') as f:
            f.write(b'not a zip')
        self.assertEqual(main([self.path('bad.zip'), self.destination]), 1)
        self.assertEqual(main([self.path('missing.zip'), self.destination]), 1)
        self.assertFalse(os.path.lexists(self.destination))

    def test_reports_progress(self):
        with self.archive() as archive:
            add_file(archive, 'results.html')
            add_file(archive, 'dir/full_results.json')
        messages = []
        extract(self.path(), self.destination, progress=messages.append)
        self.assertEqual(messages, [
            'Extracted 1 of 2 entries',
            'Extracted 2 of 2 entries',
        ])

    def test_new_destination_skips_setting_permissions(self):
        with self.archive() as archive:
            add_file(archive, 'dir/results.html', mode=0o600)
        with patch.object(extract_zip, 'set_permissions') as set_permissions:
            extract(self.path(), self.destination)
        set_permissions.assert_not_called()
        self.assertEqual(stat.S_IMODE(os.stat(os.path.join(self.destination, 'dir')).st_mode), 0o755)
        self.assertEqual(stat.S_IMODE(os.stat(os.path.join(self.destination, 'dir', 'results.html')).st_mode), 0o644)

    def test_existing_entries_get_permissions(self):
        os.makedirs(os.path.join(self.destination, 'private-dir'))
        os.chmod(os.path.join(self.destination, 'private-dir'), 0o700)
        existing_file = os.path.join(self.destination, 'unexpected_results.json')
        with open(existing_file, 'w') as f:
            f.write('existing')
        os.chmod(existing_file, 0o600)
        with self.archive() as archive:
            add_file(archive, 'unexpected_results.json', b'overwritten')
            add_file(archive, 'private-dir/new.txt')
        messages = []
        extract(self.path(), self.destination, progress=messages.append)
        self.assertEqual(stat.S_IMODE(os.stat(existing_file).st_mode), 0o644)
        self.assertEqual(stat.S_IMODE(os.stat(os.path.join(self.destination, 'private-dir')).st_mode), 0o755)
        self.assertEqual(stat.S_IMODE(os.stat(os.path.join(self.destination, 'private-dir', 'new.txt')).st_mode), 0o644)
        self.assertIn('Set permissions on 3 entries', messages)

    def test_restores_umask(self):
        with self.archive() as archive:
            add_file(archive, 'results.html')
        with self.archive('corrupt.zip') as archive:
            add_file(archive, 'corrupt.txt', b'A' * 1000)
        with open(self.path('corrupt.zip'), 'r+b') as f:
            data = f.read()
            f.seek(data.index(b'A' * 1000))
            f.write(b'B')
        old_umask = os.umask(0o077)
        try:
            extract(self.path(), self.destination)
            self.assertEqual(os.umask(0o077), 0o077)
            with self.assertRaises(zipfile.BadZipFile):
                extract(self.path('corrupt.zip'), os.path.join(self.root, 'other'))
            self.assertEqual(os.umask(0o077), 0o077)
        finally:
            os.umask(old_umask)

    def test_main_reports_progress(self):
        with self.archive() as archive:
            add_file(archive, 'results.html')
        stdout = io.StringIO()
        with patch.object(extract_zip, 'ProgressReporter', lambda: ProgressReporter(stream=stdout, interval=0)):
            self.assertEqual(main([self.path(), self.destination]), 0)
        self.assertIn('Extracted 1 of 1 entries\n', stdout.getvalue())


class TestProgressReporter(unittest.TestCase):
    def test_throttles_to_interval(self):
        now = [0]
        stream = io.StringIO()
        reporter = ProgressReporter(stream=stream, interval=60, clock=lambda: now[0])
        reporter('too soon')
        now[0] = 60
        reporter('first')
        now[0] = 100
        reporter('throttled')
        now[0] = 120
        reporter('second')
        self.assertEqual(stream.getvalue(), 'first\nsecond\n')
