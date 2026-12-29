# Copyright (C) 2021-2026 Apple Inc. All rights reserved.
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

import os
import unittest

from webkitpy.common.host_mock import MockHost
from webkitpy.layout_tests import run_webkit_tests
from webkitpy.layout_tests.controllers.single_test_runner import SingleTestRunner
from webkitpy.layout_tests.models import test_expectations
from webkitpy.layout_tests.models.test_input import Test, TestInput
from webkitpy.layout_tests.run_webkit_tests import parse_args
from webkitpy.port.driver import DriverOutput, ResetFailure
from webkitpy.port.test import TestPort


class TimeoutRecordingDriver:
    def __init__(self, outputs, host):
        self.host = host
        self.outputs = list(outputs)
        self.events = []

    def run_test(self, driver_input, stop_when_done):
        self.events.append('run {}'.format(driver_input.timeout))
        return self.outputs.pop(0)

    def start(self):
        pass

    def stop(self):
        self.events.append('stop')


class TestDriver:
    def run_test(self, driver_input, stop_when_done):
        text = ''
        timeout = False
        crash = False
        return DriverOutput(text, '', '', '', crash=crash, timeout=timeout)

    def start(self):
        """do nothing"""

    def stop(self):
        """do nothing"""


class SkippingDriver:
    def __init__(self, host, crash=False, timeout=False):
        self.host = host
        self.events = []
        self.crash = crash
        self.timeout = timeout

    def run_test(self, driver_input, stop_when_done):
        self.events.append('run {}'.format(driver_input.test_name))
        return DriverOutput('skipIfDisabled: TestKey\n', None, None, None, crash=self.crash, timeout=self.timeout, skipped_key='TestKey')

    def start(self):
        pass

    def stop(self):
        self.events.append('stop')


class HeaderRecordingDriver:
    def __init__(self, host):
        self.host = host
        self.self_comparison_headers = []

    def run_test(self, driver_input, stop_when_done):
        self.self_comparison_headers.append(driver_input.self_comparison_header)
        return DriverOutput('PASS\n', None, None, None)

    def start(self):
        pass

    def stop(self):
        pass


class ResetFailureDriver:
    def __init__(self, host, reset_failure):
        self.host = host
        self.reset_failure = reset_failure

    def run_test(self, driver_input, stop_when_done):
        return DriverOutput('PASS\n', None, None, None, reset_failure=self.reset_failure)

    def start(self):
        pass

    def stop(self):
        pass


class SingleTestRunnerTest(unittest.TestCase):

    def _add_file(self, port, file_path, contents):
        filesystem = port.host.filesystem
        file_dir, file_name = os.path.split(file_path)
        dirname = filesystem.join(port.layout_tests_dir(), file_dir)
        filesystem.maybe_make_directory(dirname)
        filesystem.write_binary_file(filesystem.join(dirname, file_name), contents)

    def _make_test_runner(self, test_name):
        host = MockHost()
        port = TestPort(host)
        driver = TestDriver()
        results_directory = 'layout-test-results'
        worker_name = ''

        test_input = TestInput(Test(test_name))
        return SingleTestRunner(port, port._options, results_directory, worker_name, driver, test_input, True)

    def _run_skipped_test(self, extra_args=(), with_baseline=True, with_reference=False, is_wpt_crash_test=False, crash=False, timeout=False):
        options, _ = parse_args(list(extra_args))
        self.port = TestPort(MockHost(), options=options)
        expected_text_path = None
        reference_files = None
        if with_baseline:
            self._add_file(self.port, 'known/test-expected.txt', b'PASS\n')
            expected_text_path = self.port.host.filesystem.join(self.port.layout_tests_dir(), 'known/test-expected.txt')
        if with_reference:
            reference_files = [('==', self.port.host.filesystem.join(self.port.layout_tests_dir(), 'known/test-expected.html'))]
        self.driver = SkippingDriver(self.port.host, crash=crash, timeout=timeout)
        test = Test('known/test.html', expected_text_path=expected_text_path, reference_files=reference_files, is_wpt_crash_test=is_wpt_crash_test)
        return SingleTestRunner(self.port, self.port._options, 'layout-test-results', '', self.driver, TestInput(test, timeout='30000'), False).run()

    def _assert_skipped_after_one_run(self, result):
        self.assertEqual(test_expectations.SKIP, result.type)
        self.assertEqual('TestKey', result.skipped_by_disabled_key)
        self.assertEqual(['run known/test.html'], self.driver.events)
        self.assertFalse(self.port.host.filesystem.exists('layout-test-results'))

    def test_skip_reply_in_compare_test(self):
        self._assert_skipped_after_one_run(self._run_skipped_test())

    def test_skip_reply_in_wpt_crash_test(self):
        self._assert_skipped_after_one_run(self._run_skipped_test(with_baseline=False, is_wpt_crash_test=True))

    def test_skip_reply_does_not_reset_the_baseline(self):
        self._assert_skipped_after_one_run(self._run_skipped_test(extra_args=['--reset-results']))
        baseline = self.port.host.filesystem.join(self.port.layout_tests_dir(), 'known/test-expected.txt')
        self.assertEqual(b'PASS\n', self.port.host.filesystem.read_binary_file(baseline))

    def test_skip_reply_in_reftest_never_loads_the_reference(self):
        self._assert_skipped_after_one_run(self._run_skipped_test(with_baseline=False, with_reference=True))

    def test_skip_reply_in_site_isolation_reftest_runs_once(self):
        self._assert_skipped_after_one_run(self._run_skipped_test(extra_args=['--site-isolation'], with_baseline=False, with_reference=True))

    def test_skip_reply_in_site_isolation_test_runs_once(self):
        self._assert_skipped_after_one_run(self._run_skipped_test(extra_args=['--site-isolation']))

    def test_skip_reply_with_self_compare_header_runs_once(self):
        self._assert_skipped_after_one_run(self._run_skipped_test(extra_args=['--self-compare-with-header', 'SiteIsolationEnabled=true']))

    def _self_comparison_headers(self, extra_args, with_reference=False):
        options, _ = parse_args(list(extra_args))
        port = TestPort(MockHost(), options=options)
        self._add_file(port, 'known/test-expected.txt', b'PASS\n')
        expected_text_path = port.host.filesystem.join(port.layout_tests_dir(), 'known/test-expected.txt')
        reference_files = [('==', port.host.filesystem.join(port.layout_tests_dir(), 'known/test-expected.html'))] if with_reference else None
        driver = HeaderRecordingDriver(port.host)
        test = Test('known/test.html', expected_text_path=expected_text_path, reference_files=reference_files)
        SingleTestRunner(port, port._options, 'layout-test-results', '', driver, TestInput(test, timeout='30000'), False).run()
        return driver.self_comparison_headers

    def test_site_isolation_compares_explicit_off_against_explicit_on(self):
        self.assertEqual(self._self_comparison_headers(['--site-isolation']), ['SiteIsolationEnabled=false', 'SiteIsolationEnabled=true'])

    def test_site_isolation_reftest_compares_explicit_off_against_explicit_on(self):
        self.assertEqual(self._self_comparison_headers(['--site-isolation'], with_reference=True), ['SiteIsolationEnabled=false', 'SiteIsolationEnabled=true'])

    def test_self_compare_with_header_keeps_default_reference_run(self):
        self.assertEqual(self._self_comparison_headers(['--self-compare-with-header', 'SiteIsolationEnabled=true']), [None, 'SiteIsolationEnabled=true'])

    def test_skip_reply_from_a_crashed_test_is_a_crash(self):
        result = self._run_skipped_test(crash=True)
        self.assertEqual(test_expectations.CRASH, result.type)
        self.assertIsNone(result.skipped_by_disabled_key)

    def test_skip_reply_from_a_timed_out_test_is_a_timeout(self):
        result = self._run_skipped_test(timeout=True)
        self.assertEqual(test_expectations.TIMEOUT, result.type)
        self.assertIsNone(result.skipped_by_disabled_key)

    def _run_with_expected_failure_time_out(self, expected_results, outputs, baseline=b'PASS\n', extra_args=()):
        options, _ = parse_args(['--expected-failure-time-out-ms', '6000'] + list(extra_args))
        port = TestPort(MockHost(), options=options)
        expected_text_path = None
        if baseline is not None:
            self._add_file(port, 'known/test-expected.txt', baseline)
            expected_text_path = port.host.filesystem.join(port.layout_tests_dir(), 'known/test-expected.txt')
        self.driver = TimeoutRecordingDriver(outputs, port.host)
        test = Test('known/test.html', expected_text_path=expected_text_path)
        test_input = TestInput(test, timeout='30000', expected_results=frozenset(expected_results))
        result = SingleTestRunner(port, port._options, 'layout-test-results', '', self.driver, test_input, False).run()
        self.actual_text_was_written = port.host.filesystem.exists('layout-test-results/known/test-actual.txt')
        return [event.split()[1] for event in self.driver.events if event.startswith('run')], result

    def test_expected_failure_runs_once_with_short_timeout(self):
        timeouts, result = self._run_with_expected_failure_time_out({test_expectations.FAIL}, [DriverOutput('FAIL\n', None, None, None, test_time=1)])
        self.assertEqual(timeouts, ['6000'])
        self.assertEqual(test_expectations.TEXT, result.type)
        self.assertTrue(self.actual_text_was_written)

    def test_unexpected_result_cut_short_runs_again_with_full_timeout(self):
        timeouts, result = self._run_with_expected_failure_time_out({test_expectations.FAIL}, [DriverOutput(None, None, None, None, timeout=True, test_time=6), DriverOutput('FAIL\n', None, None, None, test_time=20)])
        self.assertEqual(timeouts, ['6000', '30000'])
        self.assertEqual(test_expectations.TEXT, result.type)

    def test_driver_restarts_after_short_timeout_before_running_again(self):
        self._run_with_expected_failure_time_out({test_expectations.FAIL}, [DriverOutput(None, None, None, None, timeout=True, test_time=6), DriverOutput('FAIL\n', None, None, None, test_time=20)])
        self.assertEqual(self.driver.events, ['run 6000', 'stop', 'run 30000'])

    def test_unexpected_result_before_short_timeout_is_not_run_again(self):
        timeouts, result = self._run_with_expected_failure_time_out({test_expectations.TIMEOUT}, [DriverOutput('PASS\n', None, None, None, test_time=1)])
        self.assertEqual(timeouts, ['6000'])
        self.assertEqual(test_expectations.PASS, result.type)

    def test_crash_is_reported_without_running_again(self):
        for test_time in (1, 5.9):
            timeouts, result = self._run_with_expected_failure_time_out({test_expectations.FAIL}, [DriverOutput(None, None, None, None, crash=True, test_time=test_time), DriverOutput('FAIL\n', None, None, None, test_time=1)])
            self.assertEqual(timeouts, ['6000'])
            self.assertEqual(test_expectations.CRASH, result.type)

    def test_run_again_keeps_no_results_from_short_attempt(self):
        baseline = b'Harness Error (TIMEOUT), message = null\n'
        timeouts, result = self._run_with_expected_failure_time_out({test_expectations.PASS}, [DriverOutput('Harness Error (TIMEOUT), message = different\n', None, None, None, test_time=5.5), DriverOutput(baseline.decode(), None, None, None, test_time=27)], baseline=baseline)
        self.assertEqual(timeouts, ['6000', '30000'])
        self.assertEqual(test_expectations.PASS, result.type)
        self.assertFalse(self.actual_text_was_written)

    def test_run_again_keeps_no_reset_failure_from_short_attempt(self):
        reset_failure = ResetFailure(ResetFailure.AFTER_TEST, "Failed to load 'about:blank' again after termination", test_name='known/test.html')
        timeouts, result = self._run_with_expected_failure_time_out({test_expectations.FAIL}, [DriverOutput(None, None, None, None, timeout=True, test_time=6, reset_failure=reset_failure), DriverOutput('FAIL\n', None, None, None, test_time=20)])
        self.assertEqual(timeouts, ['6000', '30000'])
        self.assertEqual(test_expectations.TEXT, result.type)
        self.assertEqual([], result.reset_failures)

    def test_flaky_test_keeps_full_timeout(self):
        timeouts, _ = self._run_with_expected_failure_time_out({test_expectations.PASS, test_expectations.TIMEOUT}, [DriverOutput('PASS\n', None, None, None)])
        self.assertEqual(timeouts, ['30000'])

    def test_passing_test_keeps_full_timeout(self):
        timeouts, _ = self._run_with_expected_failure_time_out({test_expectations.PASS}, [DriverOutput('PASS\n', None, None, None)])
        self.assertEqual(timeouts, ['30000'])

    def test_recorded_harness_timeout_runs_with_short_timeout(self):
        baseline = b'Harness Error (TIMEOUT), message = null\n'
        timeouts, result = self._run_with_expected_failure_time_out({test_expectations.PASS}, [DriverOutput(baseline.decode(), None, None, None, test_time=5.5)], baseline=baseline)
        self.assertEqual(timeouts, ['6000'])
        self.assertEqual(test_expectations.PASS, result.type)

    def test_full_timeout_when_resetting_results_without_timeouts_or_with_site_isolation(self):
        baseline = b'Harness Error (TIMEOUT), message = null\n'
        for extra_args in (['--reset-results'], ['--no-timeout'], ['--site-isolation']):
            timeouts, _ = self._run_with_expected_failure_time_out({test_expectations.PASS}, [DriverOutput(baseline.decode(), None, None, None, test_time=27)] * 2, baseline=baseline, extra_args=extra_args)
            self.assertEqual(set(timeouts), {'30000'}, extra_args)

    def test_full_timeout_when_a_new_baseline_would_be_written(self):
        timeouts, _ = self._run_with_expected_failure_time_out({test_expectations.FAIL}, [DriverOutput('FAIL\n', None, None, None, test_time=20)], baseline=None)
        self.assertEqual(timeouts, ['30000'])
        timeouts, _ = self._run_with_expected_failure_time_out({test_expectations.FAIL}, [DriverOutput('FAIL\n', None, None, None, test_time=1)], baseline=None, extra_args=['--no-new-test-results'])
        self.assertEqual(timeouts, ['6000'])

    def test_save_baseline_data_rebaselining_uses_test_model_path(self):
        # When rebaselining, the output directory for a new .txt baseline
        # comes from test.expected_text_path, which the finder may have
        # resolved to an existing .webarchive baseline rather than a .txt
        # one -- the directory should still be correct either way.
        host = MockHost()
        options, _ = run_webkit_tests.parse_args([])
        port = TestPort(host, options=options)
        fs = port.host.filesystem
        expected_dir = fs.join(port.layout_tests_dir(), 'platform/test-mac-leopard/passes')
        test = Test(
            'passes/text.html',
            expected_text_path=fs.join(expected_dir, 'text-expected.webarchive'),
        )
        runner = SingleTestRunner(
            port, port._options, 'layout-test-results', '', TestDriver(), TestInput(test), True
        )
        runner._driver.host = host

        runner._save_baseline_data(b'new text', '.txt', rebaselining=True)

        self.assertIn(fs.join(expected_dir, 'text-expected.txt'), fs.written_files)

    def test_save_baseline_data_rebaselining_maps_each_extension_to_its_own_path(self):
        host = MockHost()
        options, _ = run_webkit_tests.parse_args([])
        port = TestPort(host, options=options)
        fs = port.host.filesystem
        d = port.layout_tests_dir()
        dirs = {
            '.txt': fs.join(d, 'platform/test-mac-leopard/txt-dir'),
            '.png': fs.join(d, 'platform/test-mac-leopard/png-dir'),
            '.wav': fs.join(d, 'platform/test-mac-leopard/wav-dir'),
        }
        test = Test(
            'passes/text.html',
            expected_text_path=fs.join(dirs['.txt'], 'text-expected.txt'),
            expected_image_path=fs.join(dirs['.png'], 'text-expected.png'),
            expected_audio_path=fs.join(dirs['.wav'], 'text-expected.wav'),
        )
        for extension, expected_dir in dirs.items():
            with self.subTest(extension=extension):
                runner = SingleTestRunner(
                    port, port._options, 'layout-test-results', '', TestDriver(), TestInput(test), True
                )
                runner._driver.host = host
                runner._save_baseline_data(b'new data', extension, rebaselining=True)
                self.assertIn(fs.join(expected_dir, 'text-expected' + extension), fs.written_files)

    def test_save_baseline_data_rebaselining_without_existing_baseline(self):
        host = MockHost()
        options, _ = run_webkit_tests.parse_args([])
        port = TestPort(host, options=options)
        fs = port.host.filesystem
        runner = SingleTestRunner(
            port, port._options, 'layout-test-results', '', TestDriver(), TestInput(Test('passes/text.html')), True
        )
        runner._driver.host = host

        runner._save_baseline_data(b'new text', '.txt', rebaselining=True)

        self.assertIn(fs.join(port.layout_tests_dir(), 'passes/text-expected.txt'), fs.written_files)

    def test_fuzzy_matching_values(self):
        single_test_runner = self._make_test_runner('fuzzy-test.html')
        self._add_file(single_test_runner._port, 'fuzzy-test.html', b'<html><head><meta name=fuzzy content="maxDifference=15;totalPixels=300">')
        fuzzy_data = single_test_runner._fuzzy_tolerance_for_reference('/test.checkout/LayoutTests/fuzzy-test-expected.html')
        self.assertEqual(fuzzy_data, {'max_difference': [15, 15], 'total_pixels': [300, 300]})

    def test_fuzzy_matching_values_for_ref(self):
        test_name = 'fuzzy-test.html'
        single_test_runner = self._make_test_runner(test_name)
        self._add_file(single_test_runner._port, test_name, """<html><head>
            <meta name=fuzzy content="maxDifference=15;totalPixels=300">
            <meta name=fuzzy content="reference.html:maxDifference=5-8;totalPixels=78-84">
        """)
        fuzzy_data = single_test_runner._fuzzy_tolerance_for_reference('/test.checkout/LayoutTests/reference.html')
        self.assertEqual(fuzzy_data, {'max_difference': [5, 8], 'total_pixels': [78, 84]})

    def test_fuzzy_matching_values_for_relative_path_ref(self):
        test_name = 'fast/borders/fuzzy-test.html'
        single_test_runner = self._make_test_runner(test_name)
        self._add_file(single_test_runner._port, test_name, """<html><head>
            <meta name=fuzzy content="maxDifference=15;totalPixels=300">
            <meta name=fuzzy content="../resources/common-ref.html:maxDifference=5-8;totalPixels=78-84">
        """)
        self._add_file(single_test_runner._port, 'fast/resources/common-ref.html', b'')
        fuzzy_data = single_test_runner._fuzzy_tolerance_for_reference('/test.checkout/LayoutTests/fast/resources/common-ref.html')
        self.assertEqual(fuzzy_data, {'max_difference': [5, 8], 'total_pixels': [78, 84]})

    def test_fuzzy_matching_values_for_xml_document(self):
        test_name = 'fuzzy-test.svg'
        single_test_runner = self._make_test_runner(test_name)
        self._add_file(single_test_runner._port, test_name, """<svg width="340" height="140" xmlns="http://www.w3.org/2000/svg" xmlns:html="http://www.w3.org/1999/xhtml">
            <html:meta name="fuzzy" content="maxDifference=0-1; totalPixels=0-2"/>
        """)
        fuzzy_data = single_test_runner._fuzzy_tolerance_for_reference('/test.checkout/LayoutTests/fuzzy-test-expected.svg')
        self.assertEqual(fuzzy_data, {'max_difference': [0, 1], 'total_pixels': [0, 2]})

    def test_fuzzy_matching_values_no_common_data(self):
        test_name = 'fast/borders/fuzzy-test.html'
        single_test_runner = self._make_test_runner(test_name)
        self._add_file(single_test_runner._port, test_name, """<html><head>
            <meta name=fuzzy content="../resources/common-ref.html:maxDifference=5-8;totalPixels=78-84">
        """)

        fuzzy_data = single_test_runner._fuzzy_tolerance_for_reference('/test.checkout/LayoutTests/reference.html')
        self.assertEqual(fuzzy_data, {'max_difference': [0, 0], 'total_pixels': [0, 0]})

    def test_fuzzy_matching_comparisons(self):
        self.assertTrue(SingleTestRunner._test_passes_fuzzy_matching({'max_difference': [0, 0], 'total_pixels': [0, 0]}, {'max_difference': 0, 'total_pixels': 0}))
        self.assertFalse(SingleTestRunner._test_passes_fuzzy_matching({'max_difference': [0, 0], 'total_pixels': [0, 0]}, {'max_difference': 1, 'total_pixels': 1}))

        self.assertTrue(SingleTestRunner._test_passes_fuzzy_matching({'max_difference': [5, 7], 'total_pixels': [10, 12]}, {'max_difference': 5, 'total_pixels': 10}))
        self.assertTrue(SingleTestRunner._test_passes_fuzzy_matching({'max_difference': [5, 7], 'total_pixels': [10, 12]}, {'max_difference': 6, 'total_pixels': 11}))
        self.assertTrue(SingleTestRunner._test_passes_fuzzy_matching({'max_difference': [5, 7], 'total_pixels': [10, 12]}, {'max_difference': 7, 'total_pixels': 12}))

        self.assertFalse(SingleTestRunner._test_passes_fuzzy_matching({'max_difference': [5, 7], 'total_pixels': [10, 12]}, {'max_difference': 0, 'total_pixels': 0}))
        self.assertFalse(SingleTestRunner._test_passes_fuzzy_matching({'max_difference': [5, 7], 'total_pixels': [10, 12]}, {'max_difference': 5, 'total_pixels': 8}))
        self.assertFalse(SingleTestRunner._test_passes_fuzzy_matching({'max_difference': [5, 7], 'total_pixels': [10, 12]}, {'max_difference': 3, 'total_pixels': 11}))
        self.assertFalse(SingleTestRunner._test_passes_fuzzy_matching({'max_difference': [5, 7], 'total_pixels': [10, 12]}, {'max_difference': 9, 'total_pixels': 11}))
        self.assertFalse(SingleTestRunner._test_passes_fuzzy_matching({'max_difference': [5, 7], 'total_pixels': [10, 12]}, {'max_difference': 6, 'total_pixels': 13}))

    def _fuzzy_metadata_from_test_with_contents(self, test_contents):
        test_path = '/test.checkout/LayoutTests/fuzzy-test.html'
        runner = self._make_test_runner(test_path)
        self._add_file(runner._port, test_path, test_contents)
        return runner._fuzzy_metadata_for_file(test_path)

    def test_simple_fuzzy_data(self):
        """ Tests basic form of fuzzy_metadata()"""

        test_html = b"""<html><head>
<link rel="match" href="green-box-ref.xht" />
<meta name=fuzzy content="maxDifference = 15 ; totalPixels = 300">
</head>
<body>CONTENT OF TEST</body></html>
"""
        actual_fuzzy = self._fuzzy_metadata_from_test_with_contents(test_html)

        expected_fuzzy = {None: [[15, 15], [300, 300]]}
        self.assertEqual(actual_fuzzy, expected_fuzzy, 'fuzzy data did not match expected')

    def test_nameless_fuzzy_data(self):
        """ Tests fuzzy_metadata() in short form"""

        test_html = b"""<html><head>
<link rel="match" href="green-box-ref.xht" />
<meta name=fuzzy content=" 15 ; 300 ">
</head>
<body>CONTENT OF TEST</body></html>
"""
        actual_fuzzy = self._fuzzy_metadata_from_test_with_contents(test_html)
        expected_fuzzy = {None: [[15, 15], [300, 300]]}
        self.assertEqual(actual_fuzzy, expected_fuzzy, 'fuzzy data did not match expected')

    def test_range_fuzzy_data(self):
        """ Tests fuzzy_metadata() in range form"""

        test_html = b"""<html><head>
<link rel="match" href="green-box-ref.xht" />
<meta name=fuzzy content="maxDifference=5-15;totalPixels =  200 - 300 ">
</head>
<body>CONTENT OF TEST</body></html>
"""
        actual_fuzzy = self._fuzzy_metadata_from_test_with_contents(test_html)

        expected_fuzzy = {None: [[5, 15], [200, 300]]}
        self.assertEqual(actual_fuzzy, expected_fuzzy, 'fuzzy data did not match expected')

    def test_nameless_range_fuzzy_data(self):
        """ Tests fuzzy_metadata() in short range form"""

        test_html = b"""<html><head>
<link rel="match" href="green-box-ref.xht" />
<meta name=fuzzy content="5-15;  200 - 300 ">
</head>
<body>CONTENT OF TEST</body></html>
"""
        actual_fuzzy = self._fuzzy_metadata_from_test_with_contents(test_html)

        expected_fuzzy = {None: [[5, 15], [200, 300]]}
        self.assertEqual(actual_fuzzy, expected_fuzzy, 'fuzzy data did not match expected')

    def test_per_ref_fuzzy_data(self):
        """ Tests fuzzy_metadata() with values for difference reference files"""

        test_html = b"""<html><head>
<link rel="match" href="green-box-ref.xht" />
<link rel="match" href="close-match-ref.html" />
<link rel="match" href="worse-match-ref.html" />
<meta name=fuzzy content="5-15;200-300 ">
<meta name=fuzzy content="close-match-ref.html:5;20">
<meta name=fuzzy content="worse-match-ref.html: 15;30">
</head>
<body>CONTENT OF TEST</body></html>
"""
        actual_fuzzy = self._fuzzy_metadata_from_test_with_contents(test_html)

        expected_fuzzy = {
            None: [[5, 15], [200, 300]],
            'close-match-ref.html': [[5, 5], [20, 20]],
            'worse-match-ref.html': [[15, 15], [30, 30]]
        }
        self.assertEqual(actual_fuzzy, expected_fuzzy, 'fuzzy data did not match expected')

    def test_result_carries_reset_failure_without_changing_its_result(self):
        options, _ = parse_args([])
        port = TestPort(MockHost(), options=options)
        self._add_file(port, 'known/test-expected.txt', b'PASS\n')
        reset_failure = ResetFailure(ResetFailure.AFTER_TEST, "Failed to load 'about:blank' again after termination", test_name='known/test.html')
        driver = ResetFailureDriver(port.host, reset_failure)
        test = Test('known/test.html', expected_text_path=port.host.filesystem.join(port.layout_tests_dir(), 'known/test-expected.txt'))
        result = SingleTestRunner(port, port._options, 'layout-test-results', '', driver, TestInput(test, timeout='30000'), False).run()
        self.assertEqual(test_expectations.PASS, result.type)
        self.assertEqual([reset_failure], result.reset_failures)
