# Copyright (C) 2013 Adobe Systems Incorporated. All rights reserved.
# Copyright (C) 2020 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
#
# 1. Redistributions of source code must retain the above
#    copyright notice, this list of conditions and the following
#    disclaimer.
# 2. Redistributions in binary form must reproduce the above
#    copyright notice, this list of conditions and the following
#    disclaimer in the documentation and/or other materials
#    provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDER "AS IS" AND ANY
# EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
# IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
# PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER BE
# LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
# OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
# PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
# PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
# THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR
# TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF
# THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
# SUCH DAMAGE.

import json
import logging
import os
import unittest
from unittest import mock

from webkitcorepy import OutputCapture

from webkitpy.common.host_mock import MockHost
from webkitpy.common.system.executive_mock import MockExecutive2, ScriptError
from webkitpy.common.system.filesystem_mock import MockFileSystem
from webkitpy.port.test import TestPort
from webkitpy.w3c.test_importer import TestImporter, parse_args

FAKE_SOURCE_DIR = '/tests/csswg'
FAKE_TEST_PATH = 'css-fake-1'
FAKE_WPT_DIR = '/wpt'

FAKE_FILES = {
    '/tests/csswg/css-fake-1/empty_dir/README.txt': '',
    '/mock-checkout/LayoutTests/w3c/css-fake-1/README.txt': '',
}

FAKE_RESOURCES = {
    '/mock-checkout/LayoutTests/imported/w3c/resources/import-expectations.json': '''
{
    "test1": "import",
    "test2": "skip"
}''',
    '/mock-checkout/LayoutTests/imported/w3c/resources/resource-files.json': '{"directories": [], "files": []}',
    f'{FAKE_WPT_DIR}/wpt': '',
    f'{FAKE_WPT_DIR}/resources/testharness.js': '',
}

FAKE_FILES.update(FAKE_RESOURCES)


MINIMAL_TESTHARNESS = '''
<!doctype html>
<script src="/resources/testharness.js"></script>
<script src="/resources/testharnessreport.js"></script>
'''


class TestImporterTest(unittest.TestCase):
    def setUp(self):
        # This is a horrible hack so we don't actually need to support symlinks in the MockFileSystem.
        MockFileSystem.symlink = lambda self, src, dst: self.copytree(src, dst)
        self.addCleanup(lambda: delattr(MockFileSystem, "symlink"))
        return super().setUp()

    def _parse_options(self, args):
        options, args = parse_args(args)
        return options

    def test_import_dir_with_no_tests_and_no_hg(self):
        host = MockHost()
        host.executive = MockExecutive2(exception=OSError())
        port = host.port_factory.get()
        fs = host.filesystem
        for path, contents in FAKE_FILES.items():
            fs.write_binary_file(path, contents)

        importer = TestImporter(port, [FAKE_TEST_PATH], self._parse_options(['-n', '-d', 'w3c', '-s', FAKE_SOURCE_DIR]))

        importer.do_import()

    def test_import_dir_with_no_tests(self):
        host = MockHost()
        host.executive = MockExecutive2(exception=ScriptError("abort: no repository found in '/Volumes/Source/src/wk/Tools/Scripts/webkitpy/w3c' (.hg not found)!"))
        port = host.port_factory.get()
        fs = host.filesystem
        for path, contents in FAKE_FILES.items():
            fs.write_binary_file(path, contents)

        importer = TestImporter(port, [FAKE_TEST_PATH], self._parse_options(['-n', '-d', 'w3c', '-s', FAKE_SOURCE_DIR]))
        importer.do_import()

    def test_import_dir_with_empty_init_py(self):
        FAKE_FILES = {
            '/tests/csswg/web-platform-tests/test1/__init__.py': '',
            '/tests/csswg/web-platform-tests/test2/__init__.py': 'NOTEMPTY',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        host = MockHost(initialize_scm_by_default=False)
        port = host.port_factory.get()
        fs = host.filesystem
        for path, contents in FAKE_FILES.items():
            fs.write_binary_file(path, contents)

        importer = TestImporter(port, ['web-platform-tests/test1', 'web-platform-tests/test2'], self._parse_options(['-n', '-d', 'w3c', '-s', FAKE_SOURCE_DIR]))
        importer.do_import()

        self.assertEqual(host.filesystem.read_binary_file("/mock-checkout/LayoutTests/w3c/web-platform-tests/test1/__init__.py"), b'')
        self.assertEqual(host.filesystem.read_binary_file("/mock-checkout/LayoutTests/w3c/web-platform-tests/test2/__init__.py"), b'NOTEMPTY')

    def test_import_dir_not_web_platform_tests(self):
        FAKE_FILES = {}
        FAKE_FILES.update(FAKE_RESOURCES)
        FAKE_FILES.update({
            '/t/wpt/test1/test.html': MINIMAL_TESTHARNESS,
            '/t/wpt/wpt': '',
            '/t/wpt/resources/testharness.js': '',
        })

        fs = self.import_downloaded_tests(['--no-fetch', '-s', '/t/wpt', '-d', 'w3c'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/test1/test.html'))

    def import_directory(self, args, files, test_paths):
        return self.import_downloaded_tests(args + test_paths, files)

    def import_downloaded_tests(self, args, files, test_port=False):
        host = MockHost(initialize_scm_by_default=False)
        if test_port:
            port = TestPort(host)
        else:
            port = host.port_factory.get()
        fs = host.filesystem
        for path, contents in files.items():
            fs.write_binary_file(path, contents)

        options, test_paths = parse_args(args)
        importer = TestImporter(port, test_paths, options)
        importer.do_import()
        return host.filesystem

    def test_harnesslinks_conversion(self):
        FAKE_FILES = {
            '/mock-checkout/w3c-tests/csswg-tests/t/test.html': MINIMAL_TESTHARNESS,
            f'{FAKE_WPT_DIR}/css/t/test.html': MINIMAL_TESTHARNESS,
            f'{FAKE_WPT_DIR}/t/test.html': MINIMAL_TESTHARNESS,
            '/mock-checkout/Source/WebCore/css/CSSProperties.json': '',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/css/t/test.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.html'))
        self.assertTrue('src="/resources/testharness.js"' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.html'))
        self.assertTrue('src="/resources/testharness.js"' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/css/t/test.html'))

    def test_tip_of_tree_fetches_and_checks_out_default_repository(self):
        FAKE_FILES = {}
        FAKE_FILES.update(FAKE_RESOURCES)
        FAKE_FILES.update({
            f'{FAKE_WPT_DIR}/dir-to-import/test.html': MINIMAL_TESTHARNESS,
            '/mock-checkout/LayoutTests/imported/w3c/resources/import-expectations.json': '''
{
"web-platform-tests/dir-to-import": "import"
}''',
        })

        with mock.patch('webkitpy.w3c.test_importer.Git') as mock_git:
            mock_git.return_value.default_branch = 'main'
            fs = self.import_downloaded_tests(['-t', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)
            mock_git.return_value.fetch.assert_called_once_with('main')
            mock_git.return_value.checkout.assert_called_once_with('origin/main')

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/dir-to-import/test.html'))

    def test_no_tip_of_tree_does_not_fetch(self):
        FAKE_FILES = {}
        FAKE_FILES.update(FAKE_RESOURCES)
        FAKE_FILES.update({
            f'{FAKE_WPT_DIR}/dir-to-import/test.html': MINIMAL_TESTHARNESS,
            '/mock-checkout/LayoutTests/imported/w3c/resources/import-expectations.json': '''
{
"web-platform-tests/dir-to-import": "import"
}''',
        })

        with mock.patch('webkitpy.w3c.test_importer.Git') as mock_git:
            fs = self.import_downloaded_tests(['--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)
            mock_git.return_value.fetch.assert_not_called()
            mock_git.return_value.checkout.assert_not_called()

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/dir-to-import/test.html'))

    def test_tip_of_tree_with_no_fetch_does_not_fetch(self):
        FAKE_FILES = {}
        FAKE_FILES.update(FAKE_RESOURCES)
        FAKE_FILES.update({
            f'{FAKE_WPT_DIR}/dir-to-import/test.html': MINIMAL_TESTHARNESS,
        })

        with mock.patch('webkitpy.w3c.test_importer.Git') as mock_git:
            self.import_downloaded_tests(['-t', '--no-fetch', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)
            mock_git.return_value.fetch.assert_not_called()
            mock_git.return_value.checkout.assert_not_called()

    def test_skip_test_import_download(self):
        FAKE_FILES = {}
        FAKE_FILES.update(FAKE_RESOURCES)
        FAKE_FILES.update({
            '/w3c-tests/streams-api/reference-implementation/web-platform-tests/test.html': MINIMAL_TESTHARNESS,
            '/mock-checkout/LayoutTests/imported/w3c/resources/import-expectations.json': '''
{
"web-platform-tests/dir-to-skip": "skip",
"web-platform-tests/dir-to-skip/dir-to-import": "import",
"web-platform-tests/dir-to-skip/file-to-import.html": "import"
}''',
            f'{FAKE_WPT_DIR}/dir-to-skip/test-to-skip.html': 'to be skipped',
            f'{FAKE_WPT_DIR}/dir-to-skip/dir-to-import/test-to-import.html': 'to be imported',
            f'{FAKE_WPT_DIR}/dir-to-skip/dir-to-not-import/test-to-not-import.html': 'to be skipped',
            f'{FAKE_WPT_DIR}/dir-to-skip/file-to-import.html': 'to be imported',
        })

        fs = self.import_downloaded_tests(['--no-fetch', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/dir-to-skip/file-to-import.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/dir-to-skip/dir-to-import/test-to-import.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/dir-to-skip/dir-to-not-import/test-to-not-import.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/dir-to-skip/test-to-skip.html'))

    def test_skip_test_import_source(self):
        FAKE_FILES = {}
        FAKE_FILES.update(FAKE_RESOURCES)
        FAKE_FILES.update({
            '/home/user/wpt/streams-api/reference-implementation/web-platform-tests/test.html': MINIMAL_TESTHARNESS,
            '/mock-checkout/LayoutTests/imported/w3c/resources/import-expectations.json': '''
{
"web-platform-tests/dir-to-skip": "skip",
"web-platform-tests/dir-to-skip/dir-to-import": "import",
"web-platform-tests/dir-to-skip/file-to-import.html": "import"
}''',
            '/home/user/wpt/web-platform-tests/dir-to-skip/test-to-skip.html': 'to be skipped',
            '/home/user/wpt/web-platform-tests/dir-to-skip/dir-to-import/test-to-import.html': 'to be imported',
            '/home/user/wpt/web-platform-tests/dir-to-skip/dir-to-not-import/test-to-not-import.html': 'to be skipped',
            '/home/user/wpt/web-platform-tests/dir-to-skip/file-to-import.html': 'to be imported',
        })

        fs = self.import_downloaded_tests(['-s', '/home/user/wpt', '--no-fetch', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/dir-to-skip/file-to-import.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/dir-to-skip/dir-to-import/test-to-import.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/dir-to-skip/dir-to-not-import/test-to-not-import.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/dir-to-skip/test-to-skip.html'))

    def test_no_implicit_skip_with_download(self):
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/css/css-images/tools/test1.html': MINIMAL_TESTHARNESS,
            f'{FAKE_WPT_DIR}/css/css-images/support/test2.html': MINIMAL_TESTHARNESS,
            f'{FAKE_WPT_DIR}/css/css-images/work-in-progress/test3.html': MINIMAL_TESTHARNESS,
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_directory(['-d', '/mock-checkout/LayoutTests/w3c/web-platform-tests'], FAKE_FILES, ['web-platform-tests/css/css-images'])
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/tools/test1.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/support/test2.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/work-in-progress/test3.html'))

    def test_no_implicit_skip_with_source(self):
        FAKE_FILES = {
            '/home/user/wpt/web-platform-tests/css/css-images/tools/test1.html': MINIMAL_TESTHARNESS,
            '/home/user/wpt/web-platform-tests/css/css-images/support/test2.html': MINIMAL_TESTHARNESS,
            '/home/user/wpt/web-platform-tests/css/css-images/work-in-progress/test3.html': MINIMAL_TESTHARNESS,
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_directory(['-s', '/home/user/wpt', '-d', '/mock-checkout/LayoutTests/w3c/web-platform-tests'], FAKE_FILES, ['web-platform-tests/css/css-images'])
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/tools/test1.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/support/test2.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/work-in-progress/test3.html'))

    def test_skip_new_directories(self):
        FAKE_FILES = {}
        FAKE_FILES.update(FAKE_RESOURCES)
        FAKE_FILES.update(
            {
                "/mock-checkout/LayoutTests/imported/w3c/resources/import-expectations.json": """
{
"web-platform-tests/css": "skip-new-directories"
}""",
                f"{FAKE_WPT_DIR}/css/css-viewport/computedStyle-zoom.html": MINIMAL_TESTHARNESS,
                f"{FAKE_WPT_DIR}/css/css-viewport/zoom/scroll-top-test-with-zoom.html": MINIMAL_TESTHARNESS,
            }
        )

        fs = self.import_downloaded_tests(["--no-fetch", "--no-clean-dest-dir", "-d", "w3c"], FAKE_FILES)

        import_expectations = json.loads(
            fs.read_text_file(
                "/mock-checkout/LayoutTests/imported/w3c/resources/import-expectations.json"
            )
        )
        self.assertEqual(
            "skip", import_expectations["web-platform-tests/css/css-viewport"]
        )

        self.assertFalse(
            fs.exists(
                "/mock-checkout/LayoutTests/w3c/web-platform-tests/css/css-viewport/computedStyle-zoom.html"
            )
        )
        self.assertFalse(
            fs.exists(
                "/mock-checkout/LayoutTests/w3c/web-platform-tests/css/css-viewport/zoom/scroll-top-test-with-zoom.html"
            )
        )

    def test_clean_directory_option(self):
        FAKE_FILES = {
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/.gitattributes': '-1',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/.gitignore': '-1',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/.svn/wc.db': '0',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/old-test.html': '1',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/old-test-expected.txt': '2',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/existing-test.html': '3',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/existing-test-expected.txt': '4',
            f'{FAKE_WPT_DIR}/existing-test.html': '5',
            '/mock-checkout/w3c-tests/csswg-tests/test.html': '1',
        }

        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '-d', 'w3c'], FAKE_FILES)

        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/old-test.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/old-test-expected.txt'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/existing-test.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/existing-test-expected.txt'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/.gitattributes'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/.gitignore'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/.svn'))

    def test_case_mismatch_in_test_path(self):
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/webidl/test.html': MINIMAL_TESTHARNESS,
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        with OutputCapture(level=logging.ERROR) as captured:
            fs = self.import_downloaded_tests(['--no-fetch', '-d', 'w3c', 'web-platform-tests/WebIDL'], FAKE_FILES)

        self.assertEqual(captured.root.log.getvalue(), 'web-platform-tests/WebIDL differs only in case from web-platform-tests/webidl in the WPT checkout.\n')
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/webidl/test.html'))
        import_expectations = json.loads(fs.read_text_file('/mock-checkout/LayoutTests/imported/w3c/resources/import-expectations.json'))
        self.assertNotIn('web-platform-tests/WebIDL', import_expectations)

    def test_case_mismatch_in_destination_directory(self):
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/webidl/test.html': MINIMAL_TESTHARNESS,
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/WebIDL/test.html': 'old',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        with OutputCapture(level=logging.ERROR) as captured:
            fs = self.import_downloaded_tests(['--no-fetch', '-d', 'w3c', 'web-platform-tests/webidl'], FAKE_FILES)

        self.assertEqual(captured.root.log.getvalue(), '/mock-checkout/LayoutTests/w3c/web-platform-tests/WebIDL differs only in case from web-platform-tests/webidl in the WPT checkout. Rename it to match before importing.\n')
        self.assertEqual(fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/WebIDL/test.html'), 'old')
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/webidl/test.html'))

    def test_case_mismatch_in_destination_file(self):
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/t/progress.html': MINIMAL_TESTHARNESS,
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/t/Progress.html': 'old',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        with OutputCapture(level=logging.ERROR) as captured:
            fs = self.import_downloaded_tests(['--no-fetch', '-d', 'w3c', 'web-platform-tests/t'], FAKE_FILES)

        self.assertEqual(captured.root.log.getvalue(), '/mock-checkout/LayoutTests/w3c/web-platform-tests/t/Progress.html differs only in case from web-platform-tests/t/progress.html in the WPT checkout. Rename it to match before importing.\n')
        self.assertEqual(fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/Progress.html'), 'old')
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/progress.html'))

    def test_update_slow_test(self):
        existing_resource_files = {
            "directories": [],
            "files": [],
        }
        existing_tests_options = {
            "imported/w3c/web-platform-tests/a/existing-test.html": ["slow"],
        }

        # Note that neither old/new copies of existing-test.html are marked as long timeout.
        FAKE_FILES = {
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/a/existing-test.html': MINIMAL_TESTHARNESS + '1',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/a/existing-test-expected.txt': '2',
            '/mock-checkout/LayoutTests/imported/w3c/resources/resource-files.json': json.dumps(existing_resource_files),
            '/mock-checkout/LayoutTests/tests-options.json': json.dumps(existing_tests_options),
            f'{FAKE_WPT_DIR}/a/existing-test.html': MINIMAL_TESTHARNESS,
            '/mock-checkout/w3c-tests/csswg-tests/test.html': '-1',
        }

        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir'], FAKE_FILES)

        # 'slow' should remain in tests-options.json.
        tests_options = json.loads(fs.read_text_file('/mock-checkout/LayoutTests/tests-options.json'))
        self.assertIn("slow", tests_options["imported/w3c/web-platform-tests/a/existing-test.html"])

    def test_remove_resource_file_after_it_becomes_test(self):
        existing_resource_files = {
            'directories': [],
            'files': [
                'web-platform-tests/b/existing-path.html',
            ],
        }

        FAKE_FILES = {}
        FAKE_FILES.update(FAKE_RESOURCES)
        FAKE_FILES.update(
            {
                '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/b/existing-path.html': '4',
                '/mock-checkout/LayoutTests/imported/w3c/resources/resource-files.json': json.dumps(existing_resource_files),
                f'{FAKE_WPT_DIR}/b/existing-path.html': MINIMAL_TESTHARNESS,
            }
        )

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', 'web-platform-tests/b'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/b/existing-path.html'))

        resource_files = json.loads(fs.read_text_file('/mock-checkout/LayoutTests/imported/w3c/resources/resource-files.json'))
        self.assertEqual(
            resource_files,
            {
                'directories': [],
                'files': [],
            },
        )

    def test_resource_file_in_resource_directory(self):
        existing_resource_files = {
            'directories': [
                'web-platform-tests/b',
            ],
            'files': [],
        }

        FAKE_FILES = {}
        FAKE_FILES.update(FAKE_RESOURCES)
        FAKE_FILES.update(
            {
                '/mock-checkout/LayoutTests/imported/w3c/resources/resource-files.json': json.dumps(existing_resource_files),
                f'{FAKE_WPT_DIR}/b/existing-path.html': '4',
            }
        )

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', 'web-platform-tests/b'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/b/existing-path.html'))

        resource_files = json.loads(fs.read_text_file('/mock-checkout/LayoutTests/imported/w3c/resources/resource-files.json'))
        self.assertEqual(
            resource_files,
            {
                'directories': [
                    'web-platform-tests/b',
                ],
                'files': [],
            },
        )

    def test_clean_directory_option_partial_import(self):
        existing_resource_files = {
            "directories": [],
            "files": [
                "web-platform-tests/a/old-support.html",
                "web-platform-tests/b/old-support.html",
                "web-platform-tests/b/existing-support.html",
            ],
        }
        existing_tests_options = {
            "imported/w3c/web-platform-tests/a/old-test.html": ["slow"],
            "imported/w3c/web-platform-tests/b/old-test.html": ["slow"],
            "imported/w3c/web-platform-tests/b/existing-test.html": ["slow"],
        }

        FAKE_FILES = {}
        FAKE_FILES.update(FAKE_RESOURCES)
        FAKE_FILES.update({
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/a/old-test.html': '1',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/a/old-test-expected.txt': '2',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/a/old-support.html': '3',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/b/old-test.html': '4',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/b/old-test-expected.txt': '5',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/b/old-support.html': '6',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/b/existing-test.html': '4',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/b/existing-test-expected.txt': '5',
            '/mock-checkout/LayoutTests/imported/w3c/resources/resource-files.json': json.dumps(existing_resource_files),
            '/mock-checkout/LayoutTests/tests-options.json': json.dumps(existing_tests_options),
            f'{FAKE_WPT_DIR}/b/existing-test.html': MINIMAL_TESTHARNESS,
            '/mock-checkout/w3c-tests/csswg-tests/test.html': '-1',
        })

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', 'web-platform-tests/b'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/a/old-test.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/a/old-test-expected.txt'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/b/old-test.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/b/old-test-expected.txt'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/b/existing-test.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/b/existing-test-expected.txt'))

        resource_files = json.loads(fs.read_text_file('/mock-checkout/LayoutTests/imported/w3c/resources/resource-files.json'))
        self.assertIn("web-platform-tests/a/old-support.html", resource_files["files"])
        self.assertNotIn("web-platform-tests/b/old-support.html", resource_files["files"])

        tests_options = json.loads(fs.read_text_file('/mock-checkout/LayoutTests/tests-options.json'))
        self.assertIn("imported/w3c/web-platform-tests/a/old-test.html", tests_options)
        self.assertNotIn("imported/w3c/web-platform-tests/b/old-test.html", tests_options)

    def test_clean_directory_option_prefix_name(self):
        existing_resource_files = {
            "directories": [],
            "files": [
                "web-platform-tests/cssom-view/old-support.html",
                "web-platform-tests/cssom/old-support.html",
                "web-platform-tests/cssom/existing-support.html",
            ],
        }
        existing_tests_options = {
            "imported/w3c/web-platform-tests/cssom-view/old-test.html": ["slow"],
            "imported/w3c/web-platform-tests/cssom/old-test.html": ["slow"],
            "imported/w3c/web-platform-tests/cssom/existing-test.html": ["slow"],
        }

        FAKE_FILES = {}
        FAKE_FILES.update(FAKE_RESOURCES)
        FAKE_FILES.update({
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/cssom-view/old-test.html': '1',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/cssom-view/old-test-expected.txt': '2',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/cssom-view/old-support.html': '3',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/cssom/old-test.html': '4',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/cssom/old-test-expected.txt': '5',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/cssom/old-support.html': '6',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/cssom/existing-test.html': '4',
            '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/cssom/existing-test-expected.txt': '5',
            '/mock-checkout/LayoutTests/imported/w3c/resources/resource-files.json': json.dumps(existing_resource_files),
            '/mock-checkout/LayoutTests/tests-options.json': json.dumps(existing_tests_options),
            f'{FAKE_WPT_DIR}/cssom/existing-test.html': MINIMAL_TESTHARNESS,
            '/mock-checkout/w3c-tests/csswg-tests/test.html': '-1',
        })

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', 'web-platform-tests/cssom'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/cssom-view/old-test.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/cssom-view/old-test-expected.txt'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/cssom/old-test.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/cssom/old-test-expected.txt'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/cssom/existing-test.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/cssom/existing-test-expected.txt'))

        resource_files = json.loads(fs.read_text_file('/mock-checkout/LayoutTests/imported/w3c/resources/resource-files.json'))
        self.assertIn("web-platform-tests/cssom-view/old-support.html", resource_files["files"])
        self.assertNotIn("web-platform-tests/cssom/old-support.html", resource_files["files"])

        tests_options = json.loads(fs.read_text_file('/mock-checkout/LayoutTests/tests-options.json'))
        self.assertIn("imported/w3c/web-platform-tests/cssom-view/old-test.html", tests_options)
        self.assertNotIn("imported/w3c/web-platform-tests/cssom/old-test.html", tests_options)

    def test_no_initpy_generation(self):
        FAKE_FILES = {
            '/mock-checkout/w3c-tests/csswg-tests/.gitmodules': '[submodule "tools/resources"]\n	path = tools/resources\n	url = https://github.com/w3c/testharness.js.git\n  ignore = dirty\n',
            f'{FAKE_WPT_DIR}/.gitmodules': '[submodule "tools/resources"]\n	path = tools/resources\n	url = https://github.com/w3c/testharness.js.git\n  ignore = dirty\n',
        }

        FAKE_FILES.update(FAKE_RESOURCES)

        host = MockHost()
        host.executive = MockExecutive2()
        host.filesystem = MockFileSystem(files=FAKE_FILES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)

        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/csswg-tests/__init__.py'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/__init__.py'))

    def test_remove_obsolete_content(self):
        FAKE_FILES = {
            '/mock-checkout/w3c-tests/csswg-tests/temp': '',
            f'{FAKE_WPT_DIR}/t/new.html': MINIMAL_TESTHARNESS,
            f'{FAKE_WPT_DIR}/t/w3c-import.log': 'List of files:\n/LayoutTests/w3c/web-platform-tests/t/obsolete.html',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/t/obsolete.html': 'obsoleted content',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/t/obsolete-expected.txt': 'PASS',
        }

        FAKE_FILES.update(FAKE_RESOURCES)

        host = MockHost()
        host.executive = MockExecutive2()
        host.filesystem = MockFileSystem(files=FAKE_FILES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)

        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/obsolete.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/obsolete-expected.txt'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/new.html'))

    def test_manual_slow_test(self):
        tests_options = '{"a": ["slow"]}'
        FAKE_FILES = {
            '/mock-checkout/w3c-tests/csswg-tests/temp': '',
            f'{FAKE_WPT_DIR}/t/new-manual.html': '<!doctype html><meta name="timeout" content="long"><script src="/resources/testharness.js"></script><script src="/resources/testharnessreport.js"></script>',
            '/mock-checkout/LayoutTests/tests-options.json': tests_options}
        FAKE_FILES.update(FAKE_RESOURCES)

        host = MockHost()
        host.executive = MockExecutive2()
        host.filesystem = MockFileSystem(files=FAKE_FILES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/new-manual.html'))
        self.assertEqual(tests_options, fs.read_text_file('/mock-checkout/LayoutTests/tests-options.json'))

    def test_crash_test_with_resource_file(self):
        FAKE_FILES = {
            '/home/user/wpt/web-platform-tests/css/css-images/test-crash.html': '<!DOCTYPE html>',
            '/home/user/wpt/web-platform-tests/css/css-images/some-file.html': '<!DOCTYPE html>',
            '/home/user/wpt/web-platform-tests/css/css-images/resources/some-file.html': '<!DOCTYPE html>',
            '/mock-checkout/LayoutTests/imported/w3c/resources/resource-files.json': '{"directories": [], "files": []}',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_directory(['-s', '/home/user/wpt', '-d', '/mock-checkout/LayoutTests/imported/w3c/web-platform-tests'], FAKE_FILES, ['web-platform-tests/css/css-images'])
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/web-platform-tests/css/css-images/test-crash.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/web-platform-tests/css/css-images/some-file.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/imported/w3c/web-platform-tests/web-platform-tests/css/css-images/resources/some-file.html'))

        self.assertEqual(fs.read_text_file('/mock-checkout/LayoutTests/imported/w3c/resources/resource-files.json'), """{
    "directories": [],
    "files": [
        "web-platform-tests/css/css-images/some-file.html"
    ]
}""")

    def test_webkit_test_runner_options(self):
        FAKE_FILES = {
            '/mock-checkout/w3c-tests/csswg-tests/t/test.html': '<!doctype html><script src="/resources/testharness.js"></script><script src="/resources/testharnessreport.js"></script>',
            f'{FAKE_WPT_DIR}/css/test.html': '<!doctype html>\n<script src="/resources/testharness.js"></script><script src="/resources/testharnessreport.js"></script>',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/css/test.html': '<!-- doctype html --><!-- webkit-test-runner [ dummy ] -->',
            f'{FAKE_WPT_DIR}/t/test.html': '<!doctype html><script src="/resources/testharness.js"></script><script src="/resources/testharnessreport.js"></script>',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.html': '<!-- doctype html --><!-- webkit-test-runner [ dummy ] -->',
            f'{FAKE_WPT_DIR}/t/test.any.js': 'test(() => {}, "empty")',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.any.html': '<!-- This file is required for WebKit test infrastructure to run the templated test --><!-- webkit-test-runner [ dummy ] -->',
            '/mock-checkout/Source/WebCore/css/CSSProperties.json': '',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/css/test.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.any.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.any.worker.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.any.serviceworker.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.any.sharedworker.html'))
        self.assertTrue('<!-- webkit-test-runner [ dummy ] -->' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/css/test.html').split('\n')[0])
        self.assertTrue('<!-- webkit-test-runner [ dummy ] -->' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.html').split('\n')[0])
        self.assertTrue('<!-- webkit-test-runner [ dummy ] -->' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.any.html').split('\n')[0])
        self.assertFalse('<!-- webkit-test-runner [ dummy ] -->' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.any.worker.html').split('\n')[0])

    def test_webkit_test_runner_options_with_clean_dest_dir(self):
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/css/test.html': '<!doctype html>\n<script src="/resources/testharness.js"></script><script src="/resources/testharnessreport.js"></script>',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/css/test.html': '<!doctype html><!-- webkit-test-runner [ dummy ] -->\nold',
            f'{FAKE_WPT_DIR}/t/test.html': '<!doctype html>\n<script src="/resources/testharness.js"></script><script src="/resources/testharnessreport.js"></script>',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.html': '<!doctype html> <!-- webkit-test-runner [ dummy ] -->\nold',
            f'{FAKE_WPT_DIR}/t/later.html': '<!doctype html>\n<script src="/resources/testharness.js"></script><script src="/resources/testharnessreport.js"></script>',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/t/later.html': '<!doctype html>\n<!-- webkit-test-runner [ dummy ] -->',
            f'{FAKE_WPT_DIR}/t/test.any.js': 'test(() => {}, "empty")',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.any.html': '<!-- This file is required for WebKit test infrastructure to run the templated test --><!-- webkit-test-runner [ dummy ] -->',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/t/removed.html': '<!doctype html><!-- webkit-test-runner [ dummy ] -->',
            '/mock-checkout/Source/WebCore/css/CSSProperties.json': '',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '-d', 'w3c'], FAKE_FILES)

        self.assertEqual(fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/css/test.html').split('\n')[0], '<!doctype html><!-- webkit-test-runner [ dummy ] -->')
        self.assertEqual(fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.html').split('\n')[0], '<!doctype html> <!-- webkit-test-runner [ dummy ] -->')
        self.assertTrue('<!-- webkit-test-runner [ dummy ] -->' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.any.html').split('\n')[0])
        self.assertFalse('webkit-test-runner' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.any.worker.html'))
        self.assertFalse('webkit-test-runner' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/later.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/removed.html'))

    def test_webkit_test_runner_import_reftests_with_absolute_paths_download(self):
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/css/css-images/test3.html': '<html><head><link rel=match href=/css/css-images/test3-ref.html></head></html>',
            f'{FAKE_WPT_DIR}/css/css-images/test3-ref.html': '<html></html>',
            f'{FAKE_WPT_DIR}/css/css-images/test4.html': '<html><head><link rel=match href=/some/directory/in/wpt-root/test4-ref.html></head></html>',
            f'{FAKE_WPT_DIR}/some/directory/in/wpt-root/test4-ref.html': '<html></html>',
            f'{FAKE_WPT_DIR}/css/css-images/test5.html': '<html><head><link rel=match href="     /some/directory/in/wpt-root/test5-ref.html    "></head></html>',
            f'{FAKE_WPT_DIR}/some/directory/in/wpt-root/test5-ref.html': '<html></html>',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)
        # test3
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/css/css-images/test3.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/css/css-images/test3-expected.html'))
        # test4
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/css/css-images/test4.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/css/css-images/test4-expected.html'))
        # test5
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/css/css-images/test5.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/css/css-images/test5-expected.html'))

    def test_webkit_test_runner_import_reftests_with_absolute_paths_from_source_dir(self):
        FAKE_FILES = {
            '/home/user/wpt/web-platform-tests/css/css-images/test1.html': '<html><head><link rel=match href=/css/css-images/test1-ref.html></head></html>',
            '/home/user/wpt/web-platform-tests/css/css-images/test1-ref.html': '<html></html>',
            '/home/user/wpt/web-platform-tests/css/css-images/test2.html': '<html><head><link rel=match href=/some/directory/in/wpt-root/test2-ref.html></head></html>',
            '/home/user/wpt/some/directory/in/wpt-root/test2-ref.html': '<html></html>',
            '/home/user/wpt/web-platform-tests/css/css-images/test3.html': '<html><head><link rel=match href="             /some/directory/in/wpt-root/test3-ref.html    "></head></html>',
            '/home/user/wpt/some/directory/in/wpt-root/test3-ref.html': '<html></html>',
            '/home/user/wpt/web-platform-tests/css/css-images/test4.html': '<html><head><link rel=match href=/web-platform-tests/css/css-images/test1-ref.html></head></html>',
            '/home/user/wpt/web-platform-tests/css/css-images/test4-ref.html': '<html></html>',

        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_directory(['-s', '/home/user/wpt', '-d', '/mock-checkout/LayoutTests/w3c/web-platform-tests'], FAKE_FILES, ['web-platform-tests/css/css-images'])
        # test1
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/test1.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/test1-expected.html'))
        # test2
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/test2.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/test2-expected.html'))
        # test3
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/test3.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/test3-expected.html'))
        # test4
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/test4.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/test4-expected.html'))

    def test_keep_original_reftest_reference(self):
        FAKE_FILES = {
            '/home/user/wpt/web-platform-tests/css/css-images/test1.html': '<html><head><link rel=match href=test1-ref.html></head></html>',
            '/home/user/wpt/web-platform-tests/css/css-images/test1-ref.html': '<html></html>',
            '/home/user/wpt/web-platform-tests/css/css-images/test2.html': '<html><head><link rel=mismatch href=test2-notref.html></head></html>',
            '/home/user/wpt/web-platform-tests/css/css-images/test2-notref.html': '<html></html>',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_directory(['-s', '/home/user/wpt', '-d', '/mock-checkout/LayoutTests/w3c/web-platform-tests'], FAKE_FILES, ['web-platform-tests/css/css-images'])

        # test1
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/test1.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/test1-ref.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/test1-expected.html'))

        # test2
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/test2.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/test2-notref.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/web-platform-tests/css/css-images/test2-expected-mismatch.html'))

    def test_template_test(self):
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/t/test.any.js': '// META: global=window,dedicatedworker,sharedworker,serviceworker\n',
            f'{FAKE_WPT_DIR}/t/test2.any.js': '\n// META: global=dedicatedworker,serviceworker\n',
            f'{FAKE_WPT_DIR}/t/test3.any.js': '\n// META: global=worker\n',
            f'{FAKE_WPT_DIR}/t/test4.any.js': '\n// META: global=dedicatedworker\n',
            f'{FAKE_WPT_DIR}/t/test5.any.js': '\n// META: global=window,worker\n',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.any.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.any.worker.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.any.serviceworker.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.any.sharedworker.html'))

        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test2.any.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test2.any.worker.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test2.any.serviceworker.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test2.any.sharedworker.html'))

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test3.any.worker.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test3.any.serviceworker.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test3.any.sharedworker.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test3.any.html'))

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test4.any.worker.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test4.any.sharedworker.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test4.any.serviceworker.html'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test4.any.html'))

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test5.any.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test5.any.worker.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test5.any.serviceworker.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test5.any.sharedworker.html'))

    def test_template_test_variant(self):
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/t/variant.any.js': '// META: variant=?1-10\n// META: variant=?11-20',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.any.html'))
        self.assertTrue('<!-- META: variant=?1-10 -->' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.any.html'))
        self.assertTrue('<!-- META: variant=?11-20 -->' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.any.html'))

    def test_template_test_variant_window(self):
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/t/variant.window.js': '// META: variant=?urlType=origin\n// META: variant=?urlType=blob',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.window.html'))
        self.assertTrue('<!-- META: variant=?urlType=origin -->' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.window.html'))
        self.assertTrue('<!-- META: variant=?urlType=blob -->' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.window.html'))

    def test_template_test_variant_worker(self):
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/t/variant.worker.js': '// META: variant=?1-10\n// META: variant=?11-20',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.worker.html'))
        self.assertTrue('<!-- META: variant=?1-10 -->' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.worker.html'))
        self.assertTrue('<!-- META: variant=?11-20 -->' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.worker.html'))

    def test_template_test_non_utf8_worker(self):
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/t/encoding.worker.js': b'// META: variant=?1-10\n// \xff\xfe not UTF-8',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/encoding.worker.html'))
        self.assertTrue('<!-- META: variant=?1-10 -->' in fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/encoding.worker.html'))

    def test_template_test_variant_dangling(self):
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/t/variant.any.js': '// META: variant=?1-10\n// META: variant=?11-20',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.any.js': '// META: variant=?1-10\n// META: variant=?11-20',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.any_1-10-expected.txt': '1',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.any_11-20-expected.txt': '2',
            '/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.any_21-30-expected.txt': '3',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)

        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.any.html'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.any_1-10-expected.txt'))
        self.assertTrue(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.any_11-20-expected.txt'))
        self.assertFalse(fs.exists('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/variant.any_21-30-expected.txt'))

    def test_non_dangling_platform(self):
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/t/test.html': MINIMAL_TESTHARNESS,
            '/test.checkout/LayoutTests/imported/w3c/resources/import-expectations.json': '{}',
            '/test.checkout/LayoutTests/w3c/web-platform-tests/t/test.html': MINIMAL_TESTHARNESS,
            '/test.checkout/LayoutTests/w3c/web-platform-tests/t/test-expected.txt': '1',
            '/test.checkout/LayoutTests/platform/test-mac-leopard/w3c/web-platform-tests/t/test-expected.txt': '2',
            '/test.checkout/LayoutTests/platform/test-linux-x86_64/w3c/web-platform-tests/t/test-expected.txt': '3',
            '/test.checkout/LayoutTests/platform/unknown-platform/w3c/web-platform-tests/t/test-expected.txt': '4',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '-d', 'w3c'], FAKE_FILES, test_port=True)

        self.assertTrue(fs.exists('/test.checkout/LayoutTests/w3c/web-platform-tests/t/test.html'))
        self.assertTrue(fs.exists('/test.checkout/LayoutTests/w3c/web-platform-tests/t/test-expected.txt'))
        self.assertTrue(fs.exists('/test.checkout/LayoutTests/platform/test-mac-leopard/w3c/web-platform-tests/t/test-expected.txt'))
        self.assertTrue(fs.exists('/test.checkout/LayoutTests/platform/test-linux-x86_64/w3c/web-platform-tests/t/test-expected.txt'))
        self.assertTrue(fs.exists('/test.checkout/LayoutTests/platform/unknown-platform/w3c/web-platform-tests/t/test-expected.txt'))

    def test_unmodified_files_not_rewritten(self):
        """HTML files that need no conversion should be copied verbatim, not parsed and re-serialized."""
        # HTMLParser lowercases end tags, so this content would be mangled by a parse/serialize cycle.
        TEST_HTML = '<!DOCTYPE html>\n<script src="/resources/testharness.js"></script>\n<script src="/resources/testharnessreport.js"></script>\n<p>Content</P></BODY></HTML>'
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/t/test.html': TEST_HTML,
            '/mock-checkout/Source/WebCore/css/CSSProperties.json': '{"properties":{}}',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)

        imported = fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/test.html')
        self.assertEqual(imported, TEST_HTML)

    def test_resource_files_not_rewritten(self):
        """Resource HTML files should be copied without HTML parsing to avoid corrupting non-UTF-8 encoded content."""
        RESOURCE_HTML = '<span data-bytes="1B 24 42 26 41 1B 28 42">&A</span>'
        FAKE_FILES = {
            f'{FAKE_WPT_DIR}/t/test.html': MINIMAL_TESTHARNESS,
            f'{FAKE_WPT_DIR}/t/resource.html': RESOURCE_HTML,
            '/mock-checkout/Source/WebCore/css/CSSProperties.json': '{"properties":{}}',
        }
        FAKE_FILES.update(FAKE_RESOURCES)

        fs = self.import_downloaded_tests(['--no-fetch', '--import-all', '--no-clean-dest-dir', '-d', 'w3c'], FAKE_FILES)

        imported = fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/t/resource.html')
        self.assertEqual(imported, RESOURCE_HTML)

    def test_import_no_rewrite_policy(self):
        """Files under a directory marked 'import-no-rewrite' should be copied verbatim, and the policy should survive re-running the importer."""
        TEST_HTML = '<!doctype html><meta charset=shift_jis><script src="/resources/testharness.js"></script><script src="/resources/testharnessreport.js"></script><span data-bytes="&A">&A</span>'
        FAKE_FILES = {
            '/mock-checkout/LayoutTests/imported/w3c/resources/import-expectations.json': '''
{
"web-platform-tests/encoding": "import-no-rewrite"
}''',
            f'{FAKE_WPT_DIR}/encoding/raw-test.html': TEST_HTML,
            '/mock-checkout/Source/WebCore/css/CSSProperties.json': '{"properties":{}}',
            '/mock-checkout/LayoutTests/imported/w3c/resources/resource-files.json': '{"directories": [], "files": []}',
            f'{FAKE_WPT_DIR}/wpt': '',
            f'{FAKE_WPT_DIR}/resources/testharness.js': '',
        }

        fs = self.import_downloaded_tests(['--no-fetch', '--no-clean-dest-dir', '-d', 'w3c', 'web-platform-tests/encoding'], FAKE_FILES)

        imported = fs.read_text_file('/mock-checkout/LayoutTests/w3c/web-platform-tests/encoding/raw-test.html')
        self.assertEqual(imported, TEST_HTML)

        import_expectations = json.loads(fs.read_text_file('/mock-checkout/LayoutTests/imported/w3c/resources/import-expectations.json'))
        self.assertEqual('import-no-rewrite', import_expectations['web-platform-tests/encoding'])
