# Copyright (C) 2010 Google Inc. All rights reserved.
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
#     * Neither the name of Google Inc. nor the names of its
# contributors may be used to endorse or promote products derived from
# this software without specific prior written permission.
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

import unittest

from webkitpy.common.host_mock import MockHost
from webkitpy.layout_tests.models import test_expectations
from webkitpy.layout_tests.models import test_failures
from webkitpy.layout_tests.models import test_results
from webkitpy.layout_tests.models import test_run_results
from webkitpy.port.driver import ResetFailure
from webkitpy.port.image_diff import ImageDiffResult
from webkitpy.tool.mocktool import MockOptions

from webkitcorepy import OutputCapture
from webkitscmpy import mocks


def get_result(test_name, result_type=test_expectations.PASS, run_time=0):
    failures = []
    if result_type == test_expectations.TIMEOUT:
        failures = [test_failures.FailureTimeout()]
    elif result_type == test_expectations.AUDIO:
        failures = [test_failures.FailureAudioMismatch()]
    elif result_type == test_expectations.CRASH:
        failures = [test_failures.FailureCrash()]
    elif result_type == test_expectations.LEAK:
        failures = [test_failures.FailureDocumentLeak(['http://localhost:8000/failures/expected/leak.html'])]
    return test_results.TestResult(test_name, failures=failures, test_run_time=run_time)


def run_results(port):
    tests = ['passes/text.html', 'failures/expected/timeout.html', 'failures/expected/crash.html', 'failures/expected/hang.html',
             'failures/expected/audio.html', 'failures/expected/leak.html']
    expectations = test_expectations.TestExpectations(port, tests)
    expectations.parse_all_expectations()
    return test_run_results.TestRunResults(expectations, len(tests))


def summarized_results(port, expected, passing, flaky, include_passes=False):
    initial_results = run_results(port)
    if expected:
        initial_results.add(get_result('passes/text.html', test_expectations.PASS), expected)
        initial_results.add(get_result('failures/expected/audio.html', test_expectations.AUDIO), expected)
        initial_results.add(get_result('failures/expected/timeout.html', test_expectations.TIMEOUT), expected)
        initial_results.add(get_result('failures/expected/crash.html', test_expectations.CRASH), expected)

        if port._options.pixel_tests:
            initial_results.add(get_result('failures/expected/pixel-fail.html', test_expectations.IMAGE), expected)
        else:
            initial_results.add(get_result('failures/expected/pixel-fail.html', test_expectations.PASS), expected)

        if port._options.world_leaks:
            initial_results.add(get_result('failures/expected/leak.html', test_expectations.LEAK), expected)
        else:
            initial_results.add(get_result('failures/expected/leak.html', test_expectations.PASS), expected)

    elif passing:
        initial_results.add(get_result('passes/text.html'), expected)
        initial_results.add(get_result('failures/expected/audio.html'), expected)
        initial_results.add(get_result('failures/expected/timeout.html'), expected)
        initial_results.add(get_result('failures/expected/crash.html'), expected)

        if port._options.pixel_tests:
            initial_results.add(get_result('failures/expected/pixel-fail.html'), expected)
        else:
            initial_results.add(get_result('failures/expected/pixel-fail.html', test_expectations.IMAGE), expected)

        if port._options.world_leaks:
            initial_results.add(get_result('failures/expected/leak.html'), expected)
        else:
            initial_results.add(get_result('failures/expected/leak.html', test_expectations.PASS), expected)
    else:
        initial_results.add(get_result('passes/text.html', test_expectations.TIMEOUT), expected)
        initial_results.add(get_result('failures/expected/audio.html', test_expectations.AUDIO), expected)
        initial_results.add(get_result('failures/expected/timeout.html', test_expectations.CRASH), expected)
        initial_results.add(get_result('failures/expected/crash.html', test_expectations.TIMEOUT), expected)
        initial_results.add(get_result('failures/expected/pixel-fail.html', test_expectations.TIMEOUT), expected)
        initial_results.add(get_result('failures/expected/leak.html', test_expectations.CRASH), expected)

        # we only list hang.html here, since normally this is WontFix
        initial_results.add(get_result('failures/expected/hang.html', test_expectations.TIMEOUT), expected)

    if flaky:
        retry_results = run_results(port)
        retry_results.add(get_result('passes/text.html'), True)
        retry_results.add(get_result('failures/expected/timeout.html'), True)
        retry_results.add(get_result('failures/expected/crash.html'), True)
        retry_results.add(get_result('failures/expected/pixel-fail.html'), True)
        retry_results.add(get_result('failures/expected/leak.html'), True)
    else:
        retry_results = None

    return test_run_results.summarize_results(port, {None: initial_results.expectations}, initial_results, retry_results,
        enabled_pixel_tests_in_retry=False, include_passes=include_passes)


def summarized_crash_results(port, retry_result_type):
    """Summarizes a run in which passes/text.html crashed and, unless retry_result_type is None, was retried."""
    initial_results = run_results(port)
    initial_results.add(get_result('passes/text.html', test_expectations.CRASH), False)
    retry_results = None
    if retry_result_type is not None:
        retry_results = run_results(port)
        retry_results.add(get_result('passes/text.html', retry_result_type), retry_result_type == test_expectations.PASS)
    return test_run_results.summarize_results(port, {None: initial_results.expectations}, initial_results, retry_results, enabled_pixel_tests_in_retry=False)


def result_with_reset_failure(test_name, result_type=test_expectations.PASS, ran=None):
    result = get_result(test_name, result_type)
    result.reset_failures = [ResetFailure(ResetFailure.AFTER_TEST, "Failed to load 'about:blank' again after termination", test_name=ran or test_name)]
    return result


class InterpretTestFailuresTest(unittest.TestCase):
    def setUp(self):
        host = MockHost()
        self.port = host.port_factory.get(port_name='test')

    def test_interpret_test_failures(self):
        test_dict = test_run_results._interpret_test_failures([test_failures.FailureImageHashMismatch(ImageDiffResult(passed=False, diff_image=b'', difference=0.42))])
        self.assertEqual(test_dict['image_diff_percent'], 0.42)

        result_fuzzy_data = {'max_difference': 6, 'total_pixels': 50}
        test_dict = test_run_results._interpret_test_failures([test_failures.FailureReftestMismatch(self.port.abspath_for_test('foo/reftest-expected.html'), ImageDiffResult(passed=False, diff_image=b'', difference=100.0, fuzzy_data=result_fuzzy_data))])
        self.assertIn('image_diff_percent', test_dict)
        self.assertIn('image_difference', test_dict)

        test_dict = test_run_results._interpret_test_failures([test_failures.FailureReftestMismatchDidNotOccur(self.port.abspath_for_test('foo/reftest-expected-mismatch.html'))])
        self.assertEqual(len(test_dict), 0)

        test_dict = test_run_results._interpret_test_failures([test_failures.FailureMissingAudio()])
        self.assertIn('is_missing_audio', test_dict)

        test_dict = test_run_results._interpret_test_failures([test_failures.FailureMissingResult()])
        self.assertIn('is_missing_text', test_dict)

        test_dict = test_run_results._interpret_test_failures([test_failures.FailureMissingImage()])
        self.assertIn('is_missing_image', test_dict)

        test_dict = test_run_results._interpret_test_failures([test_failures.FailureMissingImageHash()])
        self.assertIn('is_missing_image', test_dict)


class SummarizedResultsTest(unittest.TestCase):
    def setUp(self):
        host = MockHost(initialize_scm_by_default=False, create_stub_repository_files=True)
        self.port = host.port_factory.get(port_name='test', options=MockOptions(http=True, pixel_tests=False, world_leaks=False))

    def test_no_git_revision(self):
        summary = summarized_results(self.port, expected=False, passing=False, flaky=False)
        self.assertNotIn('revision', summary)

    def test_git_revision_identifier(self):
        with mocks.local.Git(path='/'), OutputCapture():
            self.port._options.builder_name = 'dummy builder'
            summary = summarized_results(self.port, expected=False, passing=False, flaky=False)
            self.assertEqual(summary['revision'], '5@main')

    def test_summarized_results_wontfix(self):
        with mocks.local.Git(path='/'), OutputCapture():
            self.port._options.builder_name = 'dummy builder'
            summary = summarized_results(self.port, expected=False, passing=False, flaky=False)
            self.assertTrue(summary['tests']['failures']['expected']['hang.html']['wontfix'])

    def test_summarized_results_include_passes(self):
        with mocks.local.Git(path='/'), OutputCapture():
            self.port._options.builder_name = 'dummy builder'
            summary = summarized_results(self.port, expected=False, passing=True, flaky=False, include_passes=True)
            self.assertEqual(summary['tests']['passes']['text.html']['expected'], 'PASS')

    def test_summarized_results_world_leaks_disabled(self):
        with mocks.local.Git(path='/'), OutputCapture():
            self.port._options.builder_name = 'dummy builder'
            summary = summarized_results(self.port, expected=False, passing=True, flaky=False, include_passes=True)
            self.assertEqual(summary['tests']['failures']['expected']['leak.html']['expected'], 'PASS')

    def test_summarized_run_metadata(self):
        with mocks.local.Git(path='/'), OutputCapture():
            self.port._options.builder_name = 'dummy builder'
            summary = summarized_results(self.port, expected=False, passing=True, flaky=False, include_passes=True)
            self.assertEqual(summary['port_name'], 'test-mac-leopard')
            self.assertEqual(
                summary['test_configuration'],
                {'version': 'leopard', 'architecture': 'x86', 'build_type': 'release'},
            )
            self.assertEqual(
                summary['baseline_search_path'],
                ['platform/test-mac-leopard', 'platform/test-mac-snowleopard'],
            )

    def _summarize_crash(self, retry_result_type, report_crashes_passing_on_retry_as_flaky):
        self.port.should_report_crashes_passing_on_retry_as_flaky = lambda: report_crashes_passing_on_retry_as_flaky
        return summarized_crash_results(self.port, retry_result_type)

    def test_crash_passing_on_retry_is_regression_by_default(self):
        summary = self._summarize_crash(test_expectations.PASS, report_crashes_passing_on_retry_as_flaky=False)
        self.assertEqual(summary['tests']['passes']['text.html'], {'report': 'REGRESSION', 'expected': 'PASS', 'actual': 'CRASH'})
        self.assertEqual(summary['num_regressions'], 1)
        self.assertEqual(summary['num_flaky'], 0)

    def test_crash_passing_on_retry_reported_as_flaky(self):
        summary = self._summarize_crash(test_expectations.PASS, report_crashes_passing_on_retry_as_flaky=True)
        self.assertEqual(summary['tests']['passes']['text.html'], {'report': 'FLAKY', 'expected': 'PASS', 'actual': 'CRASH PASS'})
        self.assertEqual(summary['num_regressions'], 0)
        self.assertEqual(summary['num_flaky'], 1)

    def test_crash_crashing_on_retry_is_regression(self):
        summary = self._summarize_crash(test_expectations.CRASH, report_crashes_passing_on_retry_as_flaky=True)
        self.assertEqual(summary['tests']['passes']['text.html'], {'report': 'REGRESSION', 'expected': 'PASS', 'actual': 'CRASH'})
        self.assertEqual(summary['num_regressions'], 1)
        self.assertEqual(summary['num_flaky'], 0)

    def test_crash_failing_differently_on_retry_is_regression(self):
        summary = self._summarize_crash(test_expectations.TIMEOUT, report_crashes_passing_on_retry_as_flaky=True)
        self.assertEqual(summary['tests']['passes']['text.html'], {'report': 'REGRESSION', 'expected': 'PASS', 'actual': 'CRASH'})
        self.assertEqual(summary['num_regressions'], 1)
        self.assertEqual(summary['num_flaky'], 0)

    def test_crash_not_retried_is_regression(self):
        summary = self._summarize_crash(None, report_crashes_passing_on_retry_as_flaky=True)
        self.assertEqual(summary['tests']['passes']['text.html'], {'report': 'REGRESSION', 'expected': 'PASS', 'actual': 'CRASH'})
        self.assertEqual(summary['num_regressions'], 1)
        self.assertEqual(summary['num_flaky'], 0)


class ResetFailureResultsTest(unittest.TestCase):
    def setUp(self):
        host = MockHost(initialize_scm_by_default=False, create_stub_repository_files=True)
        self.port = host.port_factory.get(port_name='test', options=MockOptions(http=True, pixel_tests=False, world_leaks=False))

    def test_add_files_reset_failure_under_the_result_that_carries_it(self):
        results = run_results(self.port)
        result = result_with_reset_failure('failures/expected/timeout.html', test_expectations.TIMEOUT, ran='failures/expected/timeout-expected.html')
        results.add(result, True)
        results.add(get_result('passes/text.html'), True)
        self.assertEqual(results.reset_failures_by_name, {'failures/expected/timeout.html': result.reset_failures})

    def test_merge_keeps_reset_failures_from_both_runs(self):
        first_results = run_results(self.port)
        second_results = run_results(self.port)
        first_result = result_with_reset_failure('passes/text.html')
        second_result = result_with_reset_failure('failures/expected/crash.html', test_expectations.CRASH)
        first_results.add(first_result, True)
        second_results.add(second_result, True)
        merged = first_results.merge(second_results)
        self.assertEqual(merged.reset_failures_by_name, {'passes/text.html': first_result.reset_failures, 'failures/expected/crash.html': second_result.reset_failures})

    def test_combined_reset_failures_puts_initial_records_before_retry_records(self):
        initial_results = run_results(self.port)
        retry_results = run_results(self.port)
        initial_result = result_with_reset_failure('passes/text.html')
        retry_result = result_with_reset_failure('passes/text.html')
        initial_results.add(initial_result, True)
        retry_results.add(retry_result, True)
        self.assertEqual(test_run_results.combined_reset_failures_by_name(initial_results, retry_results), {'passes/text.html': initial_result.reset_failures + retry_result.reset_failures})

    def test_combined_reset_failures_without_retry_results(self):
        initial_results = run_results(self.port)
        result = result_with_reset_failure('passes/text.html')
        initial_results.add(result, True)
        self.assertEqual(test_run_results.combined_reset_failures_by_name(initial_results, None), {'passes/text.html': result.reset_failures})

    def test_summary_lists_expected_pass_with_reset_failure_without_changing_its_result(self):
        initial_results = run_results(self.port)
        initial_results.add(result_with_reset_failure('passes/text.html'), True)
        initial_results.add(get_result('failures/expected/timeout.html', test_expectations.TIMEOUT), True)
        summary = test_run_results.summarize_results(self.port, {None: initial_results.expectations}, initial_results, None, enabled_pixel_tests_in_retry=False)
        self.assertEqual(summary['tests']['passes']['text.html'], {'expected': 'PASS', 'actual': 'PASS', 'reset_failure': "after-test: Failed to load 'about:blank' again after termination"})
        self.assertNotIn('reset_failure', summary['tests']['failures']['expected']['timeout.html'])
        self.assertEqual(summary['num_reset_failures'], 1)

    def test_summary_without_reset_failures_has_zero_count(self):
        summary = summarized_results(self.port, expected=False, passing=False, flaky=False)
        self.assertEqual(summary['num_reset_failures'], 0)
