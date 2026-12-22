# Copyright (C) 2011 Google Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions are
# met:
#
#     * Redistributions of source code must retain the above copyright
# notice, this list of conditions and the following disclaimer.
#     * Redistributions in binary form must reproduce the above
# copyright notice, this list of conditions and the following disclaimer
# in the documentation and/or other materials provided with the
# distribution.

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

import unittest

from webkitpy.common.host_mock import MockHost
from webkitpy.layout_tests.controllers import test_result_writer
from webkitpy.layout_tests.models import test_failures
from webkitpy.port.driver import DriverOutput, ResetFailure
from webkitpy.port.test import TestPort
from webkitpy.port.image_diff import ImageDiffResult


class TestResultWriterTest(unittest.TestCase):

    def test_reftest_diff_image(self):
        """A write_test_result should call port.diff_image with tolerance=0 in case of FailureReftestMismatch."""
        used_tolerance_values = []

        class ImageDiffTestPort(TestPort):
            def diff_image(self, expected_contents, actual_contents, tolerance):
                used_tolerance_values.append(tolerance)
                return ImageDiffResult(passed=False, diff_image=b'', difference=1, tolerance=tolerance)

        host = MockHost()
        port = ImageDiffTestPort(host)
        test_name = 'failures/unexpected/reftest.html'
        test_reference_file = host.filesystem.join(port.layout_tests_dir(), 'failures/unexpected/reftest-expected.html')
        driver_output1 = DriverOutput('text1', 'image1', 'imagehash1', 'audio1')
        driver_output2 = DriverOutput('text2', 'image2', 'imagehash2', 'audio2')
        failures = [test_failures.FailureReftestMismatch(test_reference_file, ImageDiffResult(passed=False, diff_image=b'', difference=1, tolerance=1))]
        test_result_writer.write_test_result(host.filesystem, ImageDiffTestPort(host), port.results_directory(), test_name,
                                             driver_output1, driver_output2, failures)
        self.assertEqual([0], used_tolerance_values)

    def test_output_filename(self):
        host = MockHost()
        port = TestPort(host)
        fs = host.filesystem
        writer = test_result_writer.TestResultWriter(fs, port, port.results_directory(), 'require-corp-revalidated-images.https.html')
        self.assertEqual(writer.output_filename('-diff.txt'), fs.join(port.results_directory(), 'require-corp-revalidated-images.https-diff.txt'))

    def test_output_filename_worker_variant(self):
        host = MockHost()
        port = TestPort(host)
        fs = host.filesystem
        writer = test_result_writer.TestResultWriter(fs, port, port.results_directory(), 'template_test/pbkdf2.https.any.worker.html?1-1000')
        self.assertEqual(fs.join(port.results_directory(), 'template_test/pbkdf2.https.any.worker_1-1000-diff.txt'), writer.output_filename('-diff.txt'))

    def test_output_filename_variant(self):
        host = MockHost()
        port = TestPort(host)
        fs = host.filesystem
        writer = test_result_writer.TestResultWriter(fs, port, port.results_directory(), 'template_test2/pbkdf2.https.any.html?1-1000')
        self.assertEqual(fs.join(port.results_directory(), 'template_test2/pbkdf2.https.any_1-1000-diff.txt'), writer.output_filename('-diff.txt'))

    def test_output_svg_filename(self):
        host = MockHost()
        port = TestPort(host)
        fs = host.filesystem
        writer = test_result_writer.TestResultWriter(fs, port, port.results_directory(), 'svg/W3C-SVG-1.1/animate-elem-02-t.svg')
        self.assertEqual(fs.join(port.results_directory(), 'svg/W3C-SVG-1.1/animate-elem-02-t-diff.txt'), writer.output_filename('-diff.txt'))

    def test_output_testname(self):
        host = MockHost()
        port = TestPort(host)
        fs = host.filesystem

        writer = test_result_writer.TestResultWriter(fs, port, port.results_directory(), '/fast/dom/foo.html')
        self.assertEqual(writer._output_testname(''), 'foo')

        writer = test_result_writer.TestResultWriter(fs, port, port.results_directory(), '/fast/dom/foo.tentative.html')
        self.assertEqual(writer._output_testname(''), 'foo.tentative')

        writer = test_result_writer.TestResultWriter(fs, port, port.results_directory(), '/fast/backgrounds/box-shadow-radius-generated.html?width=50&height=50&spread=50&radius=1px')
        self.assertEqual(writer._output_testname(''), 'box-shadow-radius-generated_width=50&height=50&spread=50&radius=1px')

        writer = test_result_writer.TestResultWriter(fs, port, port.results_directory(), '/fast/backgrounds/box-shadow-radius-generated.html?width=200&height=40&spread=50&radius=100px%20/%2020px')
        self.assertEqual(writer._output_testname(''), 'box-shadow-radius-generated_width=200&height=40&spread=50&radius=100px_20__2020px')

    def test_expected_filename(self):
        host = MockHost()
        port = TestPort(host)
        fs = host.filesystem

        expected = test_result_writer.TestResultWriter.expected_filename(
            "fast/dom/foo.html", fs
        )
        self.assertEqual("fast/dom/foo-expected.txt", expected)

        expected = test_result_writer.TestResultWriter.expected_filename(
            "template_test/pbkdf2.https.any.worker.html?1-1000", fs
        )
        self.assertEqual(
            "template_test/pbkdf2.https.any.worker_1-1000-expected.txt", expected
        )

        expected = test_result_writer.TestResultWriter.expected_filename(
            "template_test/pbkdf2.https.any.worker.html?a%20b", fs
        )
        self.assertEqual(
            "template_test/pbkdf2.https.any.worker_a_20b-expected.txt", expected
        )

        expected = test_result_writer.TestResultWriter.expected_filename(
            "template_test/pbkdf2.https.any.worker.html#1-1000", fs
        )
        self.assertEqual(
            "template_test/pbkdf2.https.any.worker_1-1000-expected.txt", expected
        )

        expected = test_result_writer.TestResultWriter.expected_filename(
            "template_test/pbkdf2.https.any.worker.html?1-1000#aaa", fs
        )
        self.assertEqual(
            "template_test/pbkdf2.https.any.worker_1-1000#aaa-expected.txt", expected
        )

        expected = test_result_writer.TestResultWriter.expected_filename(
            "css/css-backgrounds/box-shadow-radius-generated.html?width=200&height=40&spread=50&radius=100px%20/%2020px", fs
        )
        self.assertEqual(
            "css/css-backgrounds/box-shadow-radius-generated_width=200&height=40&spread=50&radius=100px_20__2020px-expected.txt", expected
        )

    def test_actual_filename(self):
        host = MockHost()
        port = TestPort(host)
        fs = host.filesystem

        actual = test_result_writer.TestResultWriter.actual_filename(
            "fast/dom/foo.html", fs
        )
        self.assertEqual("fast/dom/foo-actual.txt", actual)

        actual = test_result_writer.TestResultWriter.actual_filename(
            "template_test/pbkdf2.https.any.worker.html?1-1000", fs
        )
        self.assertEqual(
            "template_test/pbkdf2.https.any.worker_1-1000-actual.txt", actual
        )

    def _write_reset_failure(self, test_name, reset_failures):
        host = MockHost()
        port = TestPort(host)
        writer = test_result_writer.TestResultWriter(host.filesystem, port, port.results_directory(), test_name)
        writer.write_reset_failure(reset_failures)
        return host.filesystem.read_text_file(host.filesystem.join(port.results_directory(), writer.output_filename('-reset-failure.txt')))

    def test_write_reset_failure(self):
        self.assertEqual(
            self._write_reset_failure('fast/dom/test.html', [ResetFailure(
                ResetFailure.AFTER_TEST, "Failed to load 'about:blank' again after termination", test_name='fast/dom/test.html',
                error="#RESET FAILED - after-test - Failed to load 'about:blank' again after termination\n")]),
            "Stage: after-test\n"
            "Reason: Failed to load 'about:blank' again after termination\n"
            "While running: fast/dom/test.html\n"
            "stderr:\n"
            "#RESET FAILED - after-test - Failed to load 'about:blank' again after termination\n")

    def test_write_reset_failure_two_records_separated_by_one_blank_line(self):
        self.assertEqual(
            self._write_reset_failure('fast/dom/test.html', [
                ResetFailure(ResetFailure.AFTER_TEST, 'first', test_name='fast/dom/test.html', error='first stderr'),
                ResetFailure(ResetFailure.BEFORE_TEST, 'second', test_name='fast/dom/test-expected.html', error='second stderr\n')]),
            "Stage: after-test\n"
            "Reason: first\n"
            "While running: fast/dom/test.html\n"
            "stderr:\n"
            "first stderr\n"
            "\n"
            "Stage: before-test\n"
            "Reason: second\n"
            "While running: fast/dom/test-expected.html\n"
            "stderr:\n"
            "second stderr\n")
