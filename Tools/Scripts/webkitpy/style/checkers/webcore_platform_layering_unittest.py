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
# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
# "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
# LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
# A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
# OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
# SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
# LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
# DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
# THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

"""Unit tests for webcore_platform_layering.py."""

import os
import shutil
import tempfile
import unittest

from webkitpy.style.checker import _all_categories
from webkitpy.style.checkers import webcore_platform_layering
from webkitpy.style.checkers.cpp import CppChecker
from webkitpy.style.checkers.webcore_platform_layering import WebCoreHeaders, WebCorePlatformLayeringChecker, included_header_above_platform


CATEGORY = 'build/include/platform-layering'

HEADERS = WebCoreHeaders([
    'config.h',
    'PAL/pal/SessionID.h',
    'bridge/objc/objc_runtime.h',
    'dom/Document.h',
    'page/Logging.h',
    'platform/FloatRect.h',
    'platform/Logging.h',
    'platform/network/ResourceRequest.h',
], generated_headers=['EventNames.h', 'HTTPHeaderNames.h', 'JSNode.h'])


class WebCoreHeadersTest(unittest.TestCase):

    def _make_tree(self, paths):
        directory = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, directory)
        for path, contents in paths.items():
            os.makedirs(os.path.dirname(os.path.join(directory, path)), exist_ok=True)
            with open(os.path.join(directory, path), 'w') as tree_file:
                tree_file.write(contents)
        return directory

    def test_header_outside_platform_is_above(self):
        self.assertTrue(HEADERS.is_above_platform('Document.h'))

    def test_platform_pal_and_top_level_headers_are_not_above(self):
        self.assertFalse(HEADERS.is_above_platform('FloatRect.h'))
        self.assertFalse(HEADERS.is_above_platform('ResourceRequest.h'))
        self.assertFalse(HEADERS.is_above_platform('SessionID.h'))
        self.assertFalse(HEADERS.is_above_platform('config.h'))

    def test_name_in_both_layers_is_not_above(self):
        self.assertFalse(HEADERS.is_above_platform('Logging.h'))

    def test_unknown_name_is_not_above(self):
        self.assertFalse(HEADERS.is_above_platform('video_frame.h'))
        self.assertFalse(HEADERS.is_above_platform('JSONValues.h'))

    def test_generated_headers_are_above(self):
        self.assertTrue(HEADERS.is_above_platform('JSNode.h'))
        self.assertTrue(HEADERS.is_above_platform('EventNames.h'))

    def test_headers_generated_from_platform_inputs_are_not_above(self):
        self.assertFalse(HEADERS.is_above_platform('HTTPHeaderNames.h'))

    def test_from_directory(self):
        headers = WebCoreHeaders.from_directory(self._make_tree({
            'config.h': '',
            'dom/Document.h': '',
            'dom/Node.cpp': '',
            'platform/graphics/FloatRect.h': '',
            'DerivedSources-output.xcfilelist': (
                '# A comment.\n'
                '$(BUILT_PRODUCTS_DIR)/DerivedSources/WebCore/ColorData.cpp\n'
                '$(BUILT_PRODUCTS_DIR)/DerivedSources/WebCore/HTTPHeaderNames.h\n'
                '$(BUILT_PRODUCTS_DIR)/DerivedSources/WebCore/JSNode.h\n'),
        }))
        self.assertTrue(headers.is_above_platform('Document.h'))
        self.assertTrue(headers.is_above_platform('JSNode.h'))
        self.assertFalse(headers.is_above_platform('FloatRect.h'))
        self.assertFalse(headers.is_above_platform('config.h'))
        self.assertFalse(headers.is_above_platform('HTTPHeaderNames.h'))
        self.assertFalse(headers.is_above_platform('Node.h'))
        self.assertFalse(headers.is_above_platform('ColorData.cpp'))

    def test_from_directory_without_a_list_of_generated_files(self):
        headers = WebCoreHeaders.from_directory(self._make_tree({'dom/Document.h': ''}))
        self.assertTrue(headers.is_above_platform('Document.h'))
        self.assertFalse(headers.is_above_platform('JSNode.h'))


class HeadersOfCheckoutTest(unittest.TestCase):

    def setUp(self):
        self._saved_headers = webcore_platform_layering._checkout_headers
        webcore_platform_layering._checkout_headers = None

    def tearDown(self):
        webcore_platform_layering._checkout_headers = self._saved_headers

    def test_finds_this_checkout_from_any_directory(self):
        directory = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, directory)
        saved_directory = os.getcwd()
        os.chdir(directory)
        try:
            headers = webcore_platform_layering._headers_of_checkout()
        finally:
            os.chdir(saved_directory)
        self.assertTrue(headers.is_above_platform('Document.h'))
        self.assertTrue(headers.is_above_platform('JSDocument.h'))
        self.assertFalse(headers.is_above_platform('FloatRect.h'))
        self.assertFalse(headers.is_above_platform('HTTPHeaderNames.h'))


class IncludedHeaderAbovePlatformTest(unittest.TestCase):

    def assertFlagged(self, line, name):
        self.assertEqual(name, included_header_above_platform(line, HEADERS))

    def assertAllowed(self, line):
        self.assertIsNone(included_header_above_platform(line, HEADERS))

    def test_quoted_include(self):
        self.assertFlagged('#include "Document.h"', 'Document.h')

    def test_framework_style_include(self):
        self.assertFlagged('#include <WebCore/Document.h>', 'Document.h')

    def test_angle_include_without_a_directory(self):
        self.assertFlagged('#import <objc_runtime.h>', 'objc_runtime.h')
        self.assertAllowed('#include <vector>')
        self.assertAllowed('#include <string.h>')

    def test_import_and_spacing(self):
        self.assertFlagged('#import "Document.h"', 'Document.h')
        self.assertFlagged('  #  include "Document.h" // why', 'Document.h')

    def test_generated_headers(self):
        self.assertFlagged('#include "JSNode.h"', 'JSNode.h')
        self.assertFlagged('#include <WebCore/EventNames.h>', 'EventNames.h')
        self.assertAllowed('#include "HTTPHeaderNames.h"')

    def test_platform_layer_headers(self):
        self.assertAllowed('#include "FloatRect.h"')
        self.assertAllowed('#include <WebCore/ResourceRequest.h>')
        self.assertAllowed('#include <pal/SessionID.h>')
        self.assertAllowed('#include "SessionID.h"')
        self.assertAllowed('#include "config.h"')
        self.assertAllowed('#include "Logging.h"')

    def test_other_frameworks_and_unknown_headers(self):
        self.assertAllowed('#include <wtf/Vector.h>')
        self.assertAllowed('#include <JavaScriptCore/JSCJSValue.h>')
        self.assertAllowed('#include "video_frame.h"')

    def test_same_name_in_another_framework_or_library(self):
        self.assertAllowed('#include <WebKit/Document.h>')
        self.assertAllowed('#include "thirdparty/api/Document.h"')

    def test_not_an_include(self):
        self.assertAllowed('class Document;')
        self.assertAllowed('// #include "Document.h"')


class WebCorePlatformLayeringCheckerTest(unittest.TestCase):

    def _errors(self, file_path, lines, line_numbers=None):
        errors = []

        def record(line_number, category, confidence, message):
            errors.append((line_number, category, confidence, message))

        WebCorePlatformLayeringChecker(file_path, record, HEADERS).check(lines, line_numbers)
        return errors

    def test_reports_the_line_category_and_header(self):
        errors = self._errors('Source/WebCore/platform/Widget.cpp', ['#include "config.h"', '#include "Document.h"'])
        self.assertEqual(1, len(errors))
        line_number, category, confidence, message = errors[0]
        self.assertEqual(2, line_number)
        self.assertEqual(CATEGORY, category)
        self.assertEqual(4, confidence)
        self.assertIn('Document.h', message)

    def test_platform_headers_are_checked_too(self):
        self.assertEqual(1, len(self._errors('Source/WebCore/platform/graphics/Widget.h', ['#include <WebCore/Document.h>'])))

    def test_absolute_and_windows_paths(self):
        self.assertEqual(1, len(self._errors('/checkout/Source/WebCore/platform/Widget.cpp', ['#include "Document.h"'])))
        self.assertEqual(1, len(self._errors('C:\\checkout\\Source\\WebCore\\platform\\win\\Widget.cpp', ['#include "Document.h"'])))

    def test_files_outside_platform_are_not_checked(self):
        for path in ('Source/WebCore/dom/Node.cpp', 'Source/WebCore/PAL/pal/SessionID.cpp', 'Source/WebKit/Platform/Logging.cpp'):
            self.assertEqual([], self._errors(path, ['#include "Document.h"']))

    def test_only_changed_lines_of_a_patch_are_reported(self):
        lines = ['#include "Document.h"', '#include "JSNode.h"']
        self.assertEqual([2], [error[0] for error in self._errors('Source/WebCore/platform/Widget.cpp', lines, line_numbers=[2])])
        self.assertEqual([1, 2], [error[0] for error in self._errors('Source/WebCore/platform/Widget.cpp', lines)])


class WiringTest(unittest.TestCase):

    FILE_PATH = 'Source/WebCore/platform/LayeringCheckTestFile.cpp'
    LINES = ['#include "config.h"', '#include "LayeringCheckTestFile.h"', '', '#include "Document.h"', '#include "EventNames.h"', '']

    def setUp(self):
        self._saved_headers = webcore_platform_layering._checkout_headers
        webcore_platform_layering._checkout_headers = HEADERS

    def tearDown(self):
        webcore_platform_layering._checkout_headers = self._saved_headers

    def _layering_error_lines(self, line_numbers):
        errors = []

        def record(line_number, category, confidence, message, *args, **kwargs):
            errors.append((line_number, category))
            return True

        CppChecker(self.FILE_PATH, 'cpp', record, 1).check(self.LINES, line_numbers)
        return [line_number for line_number, category in errors if category == CATEGORY]

    def test_cpp_checker_runs_the_check_on_a_whole_file(self):
        self.assertEqual([4, 5], self._layering_error_lines(None))

    def test_cpp_checker_passes_the_changed_lines_of_a_patch(self):
        self.assertEqual([5], self._layering_error_lines([5]))

    def test_category_is_registered(self):
        self.assertIn(CATEGORY, _all_categories())


if __name__ == '__main__':
    unittest.main()
