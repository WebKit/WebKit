# Copyright (C) 2021 Apple Inc. All rights reserved.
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

"""Unit tests for manager.py."""

import json
import logging
import unittest
from unittest.mock import MagicMock, patch

from webkitcorepy import OutputCapture

from webkitpy.api_tests.manager import Manager
from webkitpy.api_tests.runner import Runner, report_result
from webkitpy.api_tests.test_expectations import APITestExpectations, PASS, FAIL, CRASH, TIMEOUT
from webkitpy.common.host_mock import MockHost
from webkitpy.common.program_status import ProgramStatus
from webkitpy.common.program_status_mock import TTYStringIO, encoded
from webkitpy.tool.mocktool import MockOptions
from webkitexpectationspy import FlakeBudget, ModifiersBase
from webkitexpectationspy.expectations import Expectation


class ManagerTest(unittest.TestCase):
    def test_test_list_from_output(self):
        gtest_list_tests_output = """WKWebViewDisableSelection.
  DoubleClickDoesNotSelectWhenTextInteractionsAreDisabled
  DragDoesNotSelectWhenTextInteractionsAreDisabled
Misc/ValueParametrizedTest.
  ValueParametrizedTestsSupported/CatRed  # GetParam() = (Cat, Red)
  ValueParametrizedTestsSupported/CatGreen  # GetParam() = (Cat, Green)
  ValueParametrizedTestsSupported/DogRed  # GetParam() = (Dog, Red)
  ValueParametrizedTestsSupported/DogGreen  # GetParam() = (Dog, Green)
A.
  B
"""
        expected_tests = [
            "WKWebViewDisableSelection.DoubleClickDoesNotSelectWhenTextInteractionsAreDisabled",
            "WKWebViewDisableSelection.DragDoesNotSelectWhenTextInteractionsAreDisabled",
            "Misc/ValueParametrizedTest.ValueParametrizedTestsSupported/CatRed",
            "Misc/ValueParametrizedTest.ValueParametrizedTestsSupported/CatGreen",
            "Misc/ValueParametrizedTest.ValueParametrizedTestsSupported/DogRed",
            "Misc/ValueParametrizedTest.ValueParametrizedTestsSupported/DogGreen",
            "A.B",
        ]
        got_tests = Manager._test_list_from_output(gtest_list_tests_output)
        self.assertEqual(expected_tests, got_tests)

    def test_test_list_from_output_mixed_gtest_and_swift(self):
        mixed_output = """WKWebViewDisableSelection.
  DoubleClickDoesNotSelectWhenTextInteractionsAreDisabled
TestWebKitAPI.WKWebViewSwiftOverlayTests/evaluateJavaScriptWithNilResponse()
TestWebKitAPI.WKWebViewSwiftOverlayTests/evaluateJavaScriptYieldsExpectedResponse()
"""
        expected_tests = [
            "TestWebKitAPI.WKWebViewDisableSelection.DoubleClickDoesNotSelectWhenTextInteractionsAreDisabled",
            "TestWebKitAPI.WKWebViewSwiftOverlayTests/evaluateJavaScriptWithNilResponse()",
            "TestWebKitAPI.WKWebViewSwiftOverlayTests/evaluateJavaScriptYieldsExpectedResponse()",
        ]
        got_tests = Manager._test_list_from_output(mixed_output, prefix='TestWebKitAPI.')
        self.assertEqual(expected_tests, got_tests)

    def test_find_test_subset_gtest_full_name(self):
        superset = ["TestWebKitAPI.WebKit.SomeTest"]
        self.assertEqual(superset, Manager._find_test_subset(superset, ["TestWebKitAPI.WebKit.SomeTest"]))

    def test_find_test_subset_gtest_suite_and_test(self):
        superset = ["TestWebKitAPI.WebKit.SomeTest"]
        self.assertEqual(superset, Manager._find_test_subset(superset, ["WebKit.SomeTest"]))

    def test_find_test_subset_gtest_binary_and_suite(self):
        superset = ["TestWebKitAPI.WebKit.SomeTest"]
        self.assertEqual(superset, Manager._find_test_subset(superset, ["TestWebKitAPI.WebKit"]))

    def test_find_test_subset_gtest_suite_only(self):
        superset = ["TestWebKitAPI.WebKit.SomeTest"]
        self.assertEqual(superset, Manager._find_test_subset(superset, ["WebKit"]))

    def test_find_test_subset_gtest_wildcard(self):
        superset = ["TestWebKitAPI.WebKit.SomeTest", "TestWebKitAPI.WebKit.OtherTest"]
        self.assertEqual(superset, Manager._find_test_subset(superset, ["WebKit.*"]))

    def test_find_test_subset_swift_full_name(self):
        superset = ["TestWebKitAPI.WKWebViewSwiftOverlayTests/evaluateJavaScriptWithNilResponse()"]
        self.assertEqual(superset, Manager._find_test_subset(superset, ["TestWebKitAPI.WKWebViewSwiftOverlayTests/evaluateJavaScriptWithNilResponse()"]))

    def test_find_test_subset_swift_suite_and_test(self):
        superset = ["TestWebKitAPI.WKWebViewSwiftOverlayTests/evaluateJavaScriptWithNilResponse()"]
        self.assertEqual(superset, Manager._find_test_subset(superset, ["WKWebViewSwiftOverlayTests/evaluateJavaScriptWithNilResponse()"]))

    def test_find_test_subset_swift_binary_and_suite(self):
        superset = ["TestWebKitAPI.WKWebViewSwiftOverlayTests/evaluateJavaScriptWithNilResponse()"]
        self.assertEqual(superset, Manager._find_test_subset(superset, ["TestWebKitAPI.WKWebViewSwiftOverlayTests"]))

    def test_find_test_subset_swift_suite_only(self):
        superset = ["TestWebKitAPI.WKWebViewSwiftOverlayTests/evaluateJavaScriptWithNilResponse()"]
        self.assertEqual(superset, Manager._find_test_subset(superset, ["WKWebViewSwiftOverlayTests"]))

    def test_find_test_subset_swift_wildcard(self):
        superset = [
            "TestWebKitAPI.WKWebViewSwiftOverlayTests/evaluateJavaScriptWithNilResponse()",
            "TestWebKitAPI.WKWebViewSwiftOverlayTests/otherTest()",
        ]
        self.assertEqual(superset, Manager._find_test_subset(superset, ["WKWebViewSwiftOverlayTests/*"]))

    def test_find_test_subset_parentheses_are_literal(self):
        superset = ["TestWebKitAPI.Suite/testFunc()"]
        self.assertEqual(superset, Manager._find_test_subset(superset, ["Suite/testFunc()"]))
        self.assertEqual([], Manager._find_test_subset(superset, ["Suite/testFuncXY"]))

    def test_find_test_subset_no_match(self):
        superset = ["TestWebKitAPI.WebKit.SomeTest"]
        self.assertEqual([], Manager._find_test_subset(superset, ["NonExistent"]))

    def test_parallel_safety_tests_are_collected_with_explicit_arguments(self):
        self.assertEqual(
            Manager._arguments_with_parallel_safety_tests(['TestWTF.Base64'], ['TestWTF.WTF_Vector.Basic', 'TestWTF.WTF_Deque.Basic']),
            ['TestWTF.Base64', 'TestWTF.WTF_Vector.Basic', 'TestWTF.WTF_Deque.Basic'])

    def test_parallel_safety_tests_need_no_arguments_when_collecting_everything(self):
        self.assertEqual(Manager._arguments_with_parallel_safety_tests([], ['TestWTF.WTF_Vector.Basic']), [])

    def test_blocklisted_tests_are_left_out(self):
        port = MagicMock()
        port.filter_api_tests_by_blocklist.return_value = (['TestWTF.WTF_Vector.Basic'], ['TestWebKitAPI.Serial.Test'])
        with OutputCapture():
            self.assertEqual(Manager._tests_outside_the_blocklist(port, ['TestWTF.WTF_Vector.Basic', 'TestWebKitAPI.Serial.Test']), ['TestWTF.WTF_Vector.Basic'])
        port.filter_api_tests_by_blocklist.assert_called_once_with(['TestWTF.WTF_Vector.Basic', 'TestWebKitAPI.Serial.Test'])

    def test_args_specify_individual_tests(self):
        self.assertTrue(Manager._args_specify_individual_tests(["WebKit.SomeTest"]))
        self.assertTrue(Manager._args_specify_individual_tests(["TestWebKitAPI.WebKit.SomeTest"]))
        self.assertTrue(Manager._args_specify_individual_tests([
            "TestWebKitAPI.WebKit.SomeTest",
            "TestWebKitAPI.WKWebViewSwiftOverlayTests/evaluateJavaScriptWithNilResponse()",
        ]))
        self.assertFalse(Manager._args_specify_individual_tests([]))
        self.assertFalse(Manager._args_specify_individual_tests(["WebKit"]))
        self.assertFalse(Manager._args_specify_individual_tests(["WebKit.SomeTest", "WebKit"]))

    def test_expected_results_for_upload_no_expectation(self):
        self.assertIsNone(Manager._expected_results_for_upload(None))

    def test_expected_results_for_upload_pass(self):
        self.assertIsNone(Manager._expected_results_for_upload(Expectation('TestWebKitAPI.WebKit.SomeTest', expected={PASS})))

    def test_expected_results_for_upload_fail(self):
        self.assertEqual('FAIL', Manager._expected_results_for_upload(Expectation('TestWebKitAPI.WebKit.SomeTest', expected={FAIL})))

    def test_expected_results_for_upload_crash(self):
        self.assertEqual('CRASH', Manager._expected_results_for_upload(Expectation('TestWebKitAPI.WebKit.SomeTest', expected={CRASH})))

    def test_expected_results_for_upload_timeout(self):
        self.assertEqual('TIMEOUT', Manager._expected_results_for_upload(Expectation('TestWebKitAPI.WebKit.SomeTest', expected={TIMEOUT})))

    def test_expected_results_for_upload_flaky(self):
        result = Manager._expected_results_for_upload(Expectation('TestWebKitAPI.WebKit.SomeTest', expected={PASS, FAIL}))
        self.assertEqual({'PASS', 'FAIL'}, set(result.split()))

    @staticmethod
    def _with_flake_budgets(test, *results):
        return Expectation(test, modifiers=ModifiersBase(flake_budgets=tuple(FlakeBudget(result, 5.0) for result in results)))

    def test_expected_results_for_upload_adds_the_results_with_a_flake_budget(self):
        self.assertEqual('PASS FAIL TIMEOUT', Manager._expected_results_for_upload(self._with_flake_budgets('TestWebKitAPI.WebKit.SomeTest', FAIL, TIMEOUT)))

    def test_program_status_reports_how_the_run_finished(self):
        cases = [
            (Manager.SUCCESS, False, 'state=done:app=run-api-tests'),
            (Manager.FAILED_BUILD_CHECK, False, 'state=error:app=run-api-tests:msg=' + encoded('Build check failed')),
            (Manager.FAILED_COLLECT_TESTS, False, 'state=error:app=run-api-tests:msg=' + encoded('Failed to collect tests')),
            (Manager.FAILED_TESTS, False, 'state=error:app=run-api-tests:msg=' + encoded('Test suite failed')),
            (Manager.FAILED_UPLOAD, False, 'state=error:app=run-api-tests:msg=' + encoded('Upload failed')),
            (Manager.SUCCESS, True, 'state=idle:app=run-api-tests'),
            (Manager.FAILED_TESTS, True, 'state=idle:app=run-api-tests'),
        ]
        for result, interrupted, expected_report in cases:
            with self.subTest(result=result, interrupted=interrupted):
                stream = TTYStringIO()
                manager = Manager(MagicMock(), MagicMock(), MagicMock(), status=ProgramStatus(stream, 'run-api-tests'))
                manager._interrupted = interrupted
                manager._report_finished(result)
                self.assertEqual(stream.program_status_reports(), [expected_report])

    def test_program_status_reports_the_unexpected_failure_count(self):
        stream = TTYStringIO()
        manager = Manager(MagicMock(), MagicMock(), MagicMock(), status=ProgramStatus(stream, 'run-api-tests'))
        manager._unexpected_failure_count = 3
        manager._report_finished(Manager.FAILED_TESTS)
        self.assertEqual(stream.program_status_reports(), ['state=error:app=run-api-tests:msg=' + encoded('3 unexpected failures')])

    def test_write_update_reports_the_phase(self):
        stream = TTYStringIO()
        manager_stream = MagicMock()
        manager = Manager(MagicMock(), MagicMock(), manager_stream, status=ProgramStatus(stream, 'run-api-tests'))
        manager._write_update('Collecting tests ...')
        manager_stream.write_update.assert_called_once_with('Collecting tests ...')
        self.assertEqual(stream.program_status_reports(), ['state=working:app=run-api-tests:msg=' + encoded('Collecting tests ...')])

    def test_run_reports_working_before_the_run_and_finishes_with_its_result(self):
        stream = TTYStringIO()
        manager = Manager(MagicMock(), MagicMock(), MagicMock(), status=ProgramStatus(stream, 'run-api-tests'))
        manager._run = lambda args, json_output: Manager.FAILED_BUILD_CHECK
        self.assertEqual(manager.run([]), Manager.FAILED_BUILD_CHECK)
        self.assertEqual(stream.program_status_reports(), [
            'state=working:app=run-api-tests',
            'state=error:app=run-api-tests:msg=' + encoded('Build check failed'),
        ])

    def test_run_warns_once_about_ignored_sanitizer_options(self):
        port = MockHost().port_factory.get('test', options=MockOptions(additional_env_var=[], api_binary=['TestWTF']))
        port.check_api_test_build = lambda binaries: False
        manager = Manager(port, MockOptions(test_list=None), MagicMock())
        with patch.dict('os.environ', {'ASAN_OPTIONS': 'log_path=/tmp/shell'}), OutputCapture() as captured:
            self.assertEqual(manager.run([]), Manager.FAILED_BUILD_CHECK)
        warnings = [line for line in captured.root.log.getvalue().splitlines() if line.startswith('ASAN_OPTIONS is set')]
        self.assertEqual(['ASAN_OPTIONS is set in the environment but is ignored; pass it with --additional-env-var=ASAN_OPTIONS=... instead.'], warnings)

    FAILURE_OUTPUT = 'Tools/TestWebKitAPI/Tests/WebKit/WKWebView/AdvancedPrivacyProtections.mm:647\nValue of: referrerFromPopup.startsWith(mainURLPrefix)\n  Actual: false\nExpected: true\n'

    def _sample_upload(self):
        return Manager._upload_results_with_logs({
            'TestWebKitAPI.AdvancedPrivacyProtections.DoNotHideReferrerInPopupWindow': {'actual': 'FAIL', 'time': 3717},
            'TestWebKitAPI.GetUserMedia.OriginAndWebArchivePermission': {'actual': 'TIMEOUT', 'time': 33285},
            'TestWebKitAPI.ContextMenuMouseEvents.RightClick': {'expected': 'PASS FAIL', 'actual': 'FAIL', 'time': 2429},
            'TestIPC.ArgumentCoderEditingRange.OverflowingRangeIsRejectedNotCrashed': {'time': 76},
        }, {
            'TestWebKitAPI.AdvancedPrivacyProtections.DoNotHideReferrerInPopupWindow': (Runner.STATUS_FAILED, self.FAILURE_OUTPUT, 3.717),
            'TestWebKitAPI.GetUserMedia.OriginAndWebArchivePermission': (Runner.STATUS_TIMEOUT, '', 33.285),
        })

    def test_upload_log_for_unexpected_failure(self):
        self.assertEqual(self.FAILURE_OUTPUT, self._sample_upload()['TestWebKitAPI.AdvancedPrivacyProtections.DoNotHideReferrerInPopupWindow']['log'])

    def test_no_upload_log_for_unexpected_failure_without_output(self):
        self.assertNotIn('log', self._sample_upload()['TestWebKitAPI.GetUserMedia.OriginAndWebArchivePermission'])

    def test_no_upload_log_for_expected_failure(self):
        self.assertNotIn('log', self._sample_upload()['TestWebKitAPI.ContextMenuMouseEvents.RightClick'])

    def test_no_upload_log_for_pass(self):
        self.assertNotIn('log', self._sample_upload()['TestIPC.ArgumentCoderEditingRange.OverflowingRangeIsRejectedNotCrashed'])

    def test_upload_logs_stop_at_run_limit(self):
        outputs = ['x' * 14610] * 175 + ['x' * 32]
        unexpected_failures = {f'TestWebKitAPI.Crash.Test{index}': (Runner.STATUS_CRASHED, output, 1.0) for index, output in enumerate(outputs)}
        results = Manager._upload_results_with_logs({test: {'actual': 'CRASH'} for test in unexpected_failures}, unexpected_failures)
        self.assertEqual([8191] * 32 + [0] * 144, [len(result.get('log', '')) for result in results.values()])

    def test_upload_log_truncated(self):
        output = self.FAILURE_OUTPUT + 'x' * 10000 + '\n'
        unexpected_failures = {'TestWebKitAPI.MediaSamplesDecoder.DecodeVP8IntoSharedMemory': (Runner.STATUS_FAILED, output, 1.0)}
        results = Manager._upload_results_with_logs({test: {'actual': 'FAIL'} for test in unexpected_failures}, unexpected_failures)
        self.assertEqual(self.FAILURE_OUTPUT + 'x' * 8009 + ' [1,991 more bytes]\n', results['TestWebKitAPI.MediaSamplesDecoder.DecodeVP8IntoSharedMemory']['log'])

    def test_merge_retry_results_reports_a_test_that_passes_on_retry_as_flaky(self):
        first_run = {
            'TestA': (Runner.STATUS_FAILED, 'fail output', 1.0),
            'TestB': (Runner.STATUS_PASSED, '', 0.5),
        }
        final, flakies = Manager._merge_retry_results(first_run, {'TestA': (Runner.STATUS_PASSED, '', 0.9)})
        self.assertEqual({'TestA': Runner.STATUS_PASSED, 'TestB': Runner.STATUS_PASSED}, {test: result[0] for test, result in final.items()})
        self.assertEqual({'TestA': (Runner.STATUS_FAILED, 'fail output', 1.0)}, flakies)

    def test_merge_retry_results_keeps_the_retry_result_of_a_test_that_fails_twice(self):
        final, flakies = Manager._merge_retry_results(
            {'TestA': (Runner.STATUS_FAILED, 'first output', 1.0)},
            {'TestA': (Runner.STATUS_CRASHED, 'second output', 1.1)},
        )
        self.assertEqual({'TestA': (Runner.STATUS_CRASHED, 'second output', 1.1)}, final)
        self.assertEqual({}, flakies)

    def test_merge_retry_results_keeps_the_first_run_result_of_a_test_the_retry_did_not_run(self):
        final, flakies = Manager._merge_retry_results({'TestA': (Runner.STATUS_TIMEOUT, '', 30.0)}, {})
        self.assertEqual({'TestA': (Runner.STATUS_TIMEOUT, '', 30.0)}, final)
        self.assertEqual({}, flakies)

    @staticmethod
    def _manager_with_expectations(expectations=None):
        manager = Manager(MagicMock(), MagicMock(), MagicMock())
        manager._expectations = APITestExpectations(MagicMock())
        manager._expectations.get_expectation = lambda test, config=None: (expectations or {}).get(test)
        return manager

    def test_classify_results_sorts_each_result_by_its_expectation(self):
        manager = self._manager_with_expectations({
            'ExpectedFailure': Expectation('ExpectedFailure', expected={FAIL}),
            'UnexpectedPass': Expectation('UnexpectedPass', expected={FAIL}),
            'WrongFailure': Expectation('WrongFailure', expected={FAIL}),
            'FlakyPass': Expectation('FlakyPass', expected={PASS, FAIL}),
        })
        results = {
            'NewFailure': (Runner.STATUS_FAILED, '', 1.0),
            'Pass': (Runner.STATUS_PASSED, '', 1.0),
            'Disabled': (Runner.STATUS_DISABLED, '', 0.0),
            'StillRunning': (Runner.STATUS_RUNNING, '', 0.0),
            'ExpectedFailure': (Runner.STATUS_FAILED, '', 1.0),
            'UnexpectedPass': (Runner.STATUS_PASSED, '', 1.0),
            'WrongFailure': (Runner.STATUS_CRASHED, '', 1.0),
            'FlakyPass': (Runner.STATUS_PASSED, '', 1.0),
        }

        unexpected_failures, expected_failures, unexpected_passes = manager._classify_results(results, current_config=None)

        self.assertEqual(['NewFailure', 'StillRunning', 'WrongFailure'], sorted(unexpected_failures))
        self.assertEqual(['ExpectedFailure'], list(expected_failures))
        self.assertEqual(['UnexpectedPass'], list(unexpected_passes))

    def test_retry_failing_tests_reruns_only_the_unexpected_failures_with_one_worker(self):
        manager = self._manager_with_expectations({
            'TestD': Expectation('TestD', expected={FAIL}),
            'TestE': Expectation('TestE', expected={FAIL}),
        })
        runner = Runner(MagicMock(), MagicMock())
        runner.results = {
            'TestA': (Runner.STATUS_FAILED, 'fail output', 1.0),
            'TestB': (Runner.STATUS_PASSED, '', 0.5),
            'TestC': (Runner.STATUS_DISABLED, '', 0.0),
            'TestD': (Runner.STATUS_FAILED, 'expected failure output', 1.0),
            'TestE': (Runner.STATUS_CRASHED, 'crash output', 1.0),
        }

        def pass_on_retry(retry_runner, tests, num_workers):
            retry_runner.results = {test: (Runner.STATUS_PASSED, '', 0.9) for test in tests}

        with patch.object(Runner, 'run', autospec=True, side_effect=pass_on_retry) as run:
            flakies = manager._retry_failing_tests(runner, current_config=None)

        self.assertEqual(['TestA', 'TestE'], run.call_args.args[1])
        self.assertEqual({'num_workers': 1}, run.call_args.kwargs)
        self.assertIsNot(runner, run.call_args.args[0])
        self.assertEqual({
            'TestA': (Runner.STATUS_FAILED, 'fail output', 1.0),
            'TestE': (Runner.STATUS_CRASHED, 'crash output', 1.0),
        }, flakies)
        self.assertEqual(Runner.STATUS_PASSED, runner.results['TestA'][0])
        self.assertEqual((Runner.STATUS_FAILED, 'expected failure output', 1.0), runner.results['TestD'])

    def test_retry_failing_tests_skips_the_retry_when_nothing_failed_unexpectedly(self):
        manager = self._manager_with_expectations({'TestB': Expectation('TestB', expected={FAIL})})
        runner = Runner(MagicMock(), MagicMock())
        runner.results = {
            'TestA': (Runner.STATUS_PASSED, '', 0.5),
            'TestB': (Runner.STATUS_FAILED, 'expected failure output', 1.0),
        }

        with patch.object(Runner, 'run', autospec=True) as run:
            self.assertEqual({}, manager._retry_failing_tests(runner, current_config=None))
        run.assert_not_called()

    def _retry_and_upload(self, first_attempt, retry_results):
        manager = self._manager_with_expectations()
        runner = Runner(MagicMock(), MagicMock())
        runner.results = first_attempt

        def retry(retry_runner, tests, num_workers):
            retry_runner.results = {test: retry_results[test] for test in tests}

        with patch.object(Runner, 'run', autospec=True, side_effect=retry):
            flakies = manager._retry_failing_tests(runner, current_config=None)
        return manager._upload_results_from_first_attempt(first_attempt, flakies, current_config=None), manager._results_for_upload(runner.results, current_config=None)

    def test_upload_has_the_first_attempt_of_a_test_that_passes_on_retry(self):
        upload, final = self._retry_and_upload(
            {'TestA': (Runner.STATUS_FAILED, 'first output', 1.0)},
            {'TestA': (Runner.STATUS_PASSED, 'second output', 0.9)},
        )
        self.assertEqual({'TestA': {'actual': 'FAIL', 'time': 1000, 'log': 'first output'}}, upload)
        self.assertEqual({'TestA': {'time': 900}}, final)

    def test_upload_has_the_first_attempt_of_a_test_that_fails_twice(self):
        upload, final = self._retry_and_upload(
            {'TestA': (Runner.STATUS_FAILED, 'first output', 1.0)},
            {'TestA': (Runner.STATUS_CRASHED, 'second output', 1.1)},
        )
        self.assertEqual({'TestA': {'actual': 'FAIL', 'time': 1000, 'log': 'first output'}}, upload)
        self.assertEqual({'TestA': {'actual': 'CRASH', 'time': 1100}}, final)

    def test_upload_keeps_logs_of_tests_that_fail_twice_ahead_of_flaky_tests(self):
        flaky_tests = [f'TestWebKitAPI.Flaky.Test{index}' for index in range(32)]
        first_attempt = {test: (Runner.STATUS_CRASHED, 'x' * 14610, 1.0) for test in flaky_tests + ['TestWebKitAPI.Crash.Test']}
        retry_results = {test: (Runner.STATUS_PASSED, '', 1.0) for test in flaky_tests}
        retry_results['TestWebKitAPI.Crash.Test'] = (Runner.STATUS_CRASHED, '', 1.0)
        upload, _ = self._retry_and_upload(first_attempt, retry_results)
        self.assertIn('log', upload['TestWebKitAPI.Crash.Test'])
        self.assertEqual([8191] * 31 + [0], [len(upload[test].get('log', '')) for test in flaky_tests])

    def test_upload_without_retry_is_the_run(self):
        manager = self._manager_with_expectations({'ExpectedFailure': Expectation('ExpectedFailure', expected={FAIL})})
        results = {
            'Failure': (Runner.STATUS_FAILED, 'failure output', 1.0),
            'ExpectedFailure': (Runner.STATUS_FAILED, 'expected failure output', 2.0),
            'Pass': (Runner.STATUS_PASSED, '', 0.5),
            'Disabled': (Runner.STATUS_DISABLED, '', 0.0),
        }
        self.assertEqual({
            'Failure': {'actual': 'FAIL', 'time': 1000, 'log': 'failure output'},
            'ExpectedFailure': {'expected': 'FAIL', 'actual': 'FAIL', 'time': 2000},
            'Pass': {'time': 500},
        }, manager._upload_results_from_first_attempt(results, {}, current_config=None))

    def test_upload_has_flake_budgets_on_passing_and_failing_runs(self):
        manager = self._manager_with_expectations({
            'Passes': self._with_flake_budgets('Passes', FAIL, TIMEOUT),
            'Fails': self._with_flake_budgets('Fails', FAIL, TIMEOUT),
        })
        self.assertEqual({
            'Passes': {'expected': 'PASS FAIL TIMEOUT', 'time': 500, 'flake_budgets': {'FAIL': 5, 'TIMEOUT': 5}},
            'Fails': {'expected': 'PASS FAIL TIMEOUT', 'actual': 'FAIL', 'time': 1000, 'flake_budgets': {'FAIL': 5, 'TIMEOUT': 5}},
            'Undeclared': {'actual': 'FAIL', 'time': 1000},
        }, manager._results_for_upload({
            'Passes': (Runner.STATUS_PASSED, '', 0.5),
            'Fails': (Runner.STATUS_FAILED, 'failure output', 1.0),
            'Undeclared': (Runner.STATUS_FAILED, 'failure output', 1.0),
        }, current_config=None))

    def test_upload_without_retry_logs_budgeted_failures_after_unexpected_failures(self):
        budgeted_tests = [f'TestWebKitAPI.Budgeted.Test{index}' for index in range(32)]
        expectations = {test: self._with_flake_budgets(test, CRASH) for test in budgeted_tests}
        expectations['TestWebKitAPI.Gardened.Test'] = Expectation('TestWebKitAPI.Gardened.Test', expected={CRASH})
        manager = self._manager_with_expectations(expectations)
        results = {test: (Runner.STATUS_CRASHED, 'x' * 14610, 1.0) for test in budgeted_tests + ['TestWebKitAPI.Crash.Test', 'TestWebKitAPI.Gardened.Test']}
        upload = manager._upload_results_from_first_attempt(results, {}, current_config=None, budget_excused_tests=frozenset(budgeted_tests))
        self.assertIn('log', upload['TestWebKitAPI.Crash.Test'])
        self.assertNotIn('log', upload['TestWebKitAPI.Gardened.Test'])
        self.assertEqual([8191] * 31 + [0], [len(upload[test].get('log', '')) for test in budgeted_tests])

    def test_flake_budgets_judge_a_test_without_observed_statuses_by_its_result(self):
        manager = self._manager_with_expectations({'Declared': self._with_flake_budgets('Declared', FAIL)})
        self.assertEqual({'Declared'}, manager._tests_excused_by_flake_budgets({'Declared': (Runner.STATUS_FAILED, '', 1.0)}, {}, current_config=None))


class FlakeBudgetRunTest(unittest.TestCase):
    EXPECTATIONS = (
        'webkit.org/b/1 TestWebKitAPI.Load.Failure [ Flaky:Failure:5% ]\n'
        'webkit.org/b/1 TestWebKitAPI.Load.FailureOrTimeout [ Flaky:Failure:5% Flaky:Timeout:5% ]\n'
        'webkit.org/b/1 TestWebKitAPI.Load.Timeout [ Flaky:Timeout:5% ]\n'
        'webkit.org/b/1 TestWebKitAPI.Gardened.Flaky [ Pass Failure ]\n'
        'webkit.org/b/1 TestWebKitAPI.Gardened.FailureOrCrash [ Failure Flaky:Crash:5% ]\n'
        'webkit.org/b/1 TestWebKitAPI.Gardened.FlakyOrTimeout [ Pass Failure Flaky:Timeout:5% ]\n'
    )

    def _run(self, statuses, **options):
        """Runs the tests in statuses, where each attempt at a test gets the next of its statuses."""
        options = MockOptions(
            additional_env_var=[], api_binary=['TestWebKitAPI'], test_list=None, additional_expectations=['/tmp/apitests'],
            iterations=1, repeat_each=1, child_processes=1, retry_failures=False, skip_failing_tests=False, skip_flaky_tests=False,
            skipped='default', exit_after_n_failures=None, check_pre_existing_failures=False, report_urls=[], suite=None,
        ).update(**options)
        port = MockHost().port_factory.get('test', options=options)
        port.host.filesystem.write_text_file('/tmp/apitests', self.EXPECTATIONS)
        port.check_api_test_build = lambda binaries: True
        remaining = {test: list(test_statuses) for test, test_statuses in statuses.items()}

        def run(runner, tests, num_workers):
            Runner.instance = runner
            try:
                for test in tests:
                    report_result('worker/0', test, remaining[test].pop(0), 'output', elapsed=1.0)
            finally:
                Runner.instance = None

        with patch.object(Manager, '_set_up_run', return_value=True), patch.object(Manager, '_clean_up_run'), \
                patch.object(Manager, '_collect_tests', return_value=sorted(statuses)), \
                patch.object(Runner, 'run', autospec=True, side_effect=run) as runner_run, OutputCapture(level=logging.INFO) as captured:
            result = Manager(port, options, MagicMock()).run([], json_output='/tmp/results.json')
        output = json.loads(port.host.filesystem.read_text_file('/tmp/results.json'))
        return result, output, [call.args[1] for call in runner_run.call_args_list], captured.root.log.getvalue()

    def test_with_retry_a_declared_flake_that_passes_its_retry_is_flaky(self):
        result, output, runs, log = self._run({
            'TestWebKitAPI.Load.Failure': [Runner.STATUS_FAILED, Runner.STATUS_PASSED],
            'TestWebKitAPI.Other.Failure': [Runner.STATUS_FAILED, Runner.STATUS_PASSED],
        }, retry_failures=True)
        self.assertEqual(Manager.SUCCESS, result)
        self.assertEqual(['TestWebKitAPI.Load.Failure', 'TestWebKitAPI.Other.Failure'], runs[1])
        self.assertEqual({
            'TestWebKitAPI.Load.Failure': {'expected': 'PASS FAIL', 'actual': 'FAIL', 'time': 1000, 'flake_budgets': {'FAIL': 5}},
            'TestWebKitAPI.Other.Failure': {'actual': 'FAIL', 'time': 1000},
        }, output['flaky_results'])
        self.assertIn('Flaky tests: TestWebKitAPI.Load.Failure (declared), TestWebKitAPI.Other.Failure\n', log)

    def test_with_retry_a_declared_flake_that_fails_its_retry_is_a_failure(self):
        result, output, runs, _ = self._run({'TestWebKitAPI.Load.Failure': [Runner.STATUS_FAILED, Runner.STATUS_FAILED]}, retry_failures=True)
        self.assertEqual(Manager.FAILED_TESTS, result)
        self.assertEqual(2, len(runs))
        self.assertEqual(['TestWebKitAPI.Load.Failure'], [failure['name'] for failure in output['UnexpectedFailures']])

    def test_without_retry_a_declared_failure_is_expected(self):
        result, output, runs, _ = self._run({'TestWebKitAPI.Load.Failure': [Runner.STATUS_FAILED]})
        self.assertEqual(Manager.SUCCESS, result)
        self.assertEqual(1, len(runs))
        self.assertEqual(['TestWebKitAPI.Load.Failure'], [failure['name'] for failure in output['ExpectedFailures']])

    def test_without_retry_an_undeclared_failure_is_unexpected(self):
        result, output, _, _ = self._run({
            'TestWebKitAPI.Load.Timeout': [Runner.STATUS_FAILED],
            'TestWebKitAPI.Other.Failure': [Runner.STATUS_FAILED],
        })
        self.assertEqual(Manager.FAILED_TESTS, result)
        self.assertEqual(['TestWebKitAPI.Load.Timeout', 'TestWebKitAPI.Other.Failure'], [failure['name'] for failure in output['UnexpectedFailures']])

    def test_results_across_iterations_are_declared_when_each_has_a_flake_budget(self):
        result, _, _, _ = self._run({'TestWebKitAPI.Load.FailureOrTimeout': [Runner.STATUS_FAILED, Runner.STATUS_PASSED, Runner.STATUS_TIMEOUT]}, iterations=3)
        self.assertEqual(Manager.SUCCESS, result)

    def test_results_across_iterations_are_unexpected_when_one_has_no_flake_budget(self):
        result, _, _, _ = self._run({'TestWebKitAPI.Load.Timeout': [Runner.STATUS_FAILED, Runner.STATUS_PASSED, Runner.STATUS_TIMEOUT]}, iterations=3)
        self.assertEqual(Manager.FAILED_TESTS, result)

    def test_a_budgeted_result_among_expected_failures_is_expected(self):
        result, output, _, _ = self._run({'TestWebKitAPI.Gardened.FailureOrCrash': [Runner.STATUS_FAILED, Runner.STATUS_CRASHED, Runner.STATUS_FAILED]}, iterations=3)
        self.assertEqual(Manager.SUCCESS, result)
        self.assertEqual(['TestWebKitAPI.Gardened.FailureOrCrash'], [failure['name'] for failure in output['ExpectedFailures']])

    def test_an_expected_result_on_every_attempt_needs_no_flake_budget(self):
        result, _, _, _ = self._run({'TestWebKitAPI.Gardened.FlakyOrTimeout': [Runner.STATUS_FAILED] * 3}, iterations=3)
        self.assertEqual(Manager.SUCCESS, result)

    def test_a_budgeted_result_on_every_attempt_is_unexpected(self):
        result, _, _, _ = self._run({'TestWebKitAPI.Gardened.FlakyOrTimeout': [Runner.STATUS_TIMEOUT] * 3}, iterations=3)
        self.assertEqual(Manager.FAILED_TESTS, result)

    def test_a_test_with_only_flake_budgets_that_fails_every_attempt_is_unexpected(self):
        result, _, runs, _ = self._run({'TestWebKitAPI.Load.Failure': [Runner.STATUS_FAILED] * 50}, repeat_each=50)
        self.assertEqual(Manager.FAILED_TESTS, result)
        self.assertEqual([['TestWebKitAPI.Load.Failure'] * 50], runs)

    def test_parallel_safety_holds_the_checked_tests_to_their_expectations_without_budgets(self):
        result, output, _, _ = self._run({
            'TestWebKitAPI.Load.Failure': [Runner.STATUS_FAILED],
            'TestWebKitAPI.Load.FailureOrTimeout': [Runner.STATUS_TIMEOUT],
            'TestWebKitAPI.Load.Timeout': [Runner.STATUS_TIMEOUT],
        }, test_parallel_safety=['TestWebKitAPI.Load.Failure TestWebKitAPI.Load.FailureOrTimeout'])
        self.assertEqual(Manager.FAILED_TESTS, result)
        self.assertEqual(['TestWebKitAPI.Load.Failure', 'TestWebKitAPI.Load.FailureOrTimeout'], [failure['name'] for failure in output['UnexpectedFailures']])
        self.assertEqual(['TestWebKitAPI.Load.Timeout'], [failure['name'] for failure in output['ExpectedFailures']])

    def test_skip_flags_run_a_test_with_only_flake_budgets(self):
        for option in ['skip_failing_tests', 'skip_flaky_tests']:
            with self.subTest(option=option):
                _, output, runs, _ = self._run({
                    'TestWebKitAPI.Gardened.Flaky': [Runner.STATUS_PASSED],
                    'TestWebKitAPI.Load.Failure': [Runner.STATUS_PASSED],
                }, **{option: True})
                self.assertEqual([['TestWebKitAPI.Load.Failure']], runs)
                self.assertEqual(['TestWebKitAPI.Gardened.Flaky'], [skipped['name'] for skipped in output['Skipped']])
