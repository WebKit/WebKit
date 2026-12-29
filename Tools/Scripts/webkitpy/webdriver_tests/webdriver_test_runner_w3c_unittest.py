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

import json
import optparse
import os
import re
import tempfile
import unittest
from unittest import mock

from webkitpy.common.host_mock import MockHost
from webkitpy.port import Port
from webkitpy.results.upload import Upload
from webkitpy.tool.mocktool import MockOptions
from webkitpy.webdriver_tests.webdriver_test_runner import WebDriverTestRunner
from webkitpy.webdriver_tests.webdriver_test_runner_w3c import WebDriverTestRunnerW3C

MODULE = 'webkitpy.webdriver_tests.webdriver_test_runner_w3c'


class StubServer(object):

    def __init__(self, port):
        self.start_calls = 0
        self.wait_calls = 0
        self.stop_calls = 0

    def start(self, wait=True):
        self.start_calls += 1

    def wait_until_started(self):
        self.wait_calls += 1

    def stop(self):
        self.stop_calls += 1


class StubExecutor(object):
    # Each entry is True (setup succeeds) or False (setup raises). Once exhausted, setup succeeds.
    setup_script = []
    # Maps a test path to the subtest status its run() reports. Defaults to 'FAIL'.
    subtest_statuses = {}
    teardown_raises = False
    # When set, a failing setup raises this exception class with no arguments.
    setup_exception = None
    # Maps a test path to the harness status its run() reports. Defaults to 'OK'.
    harness_statuses = {}
    # Maps a test path to the exception its run() raises.
    run_exceptions = {}
    # Each entry is True if that teardown leaves the driver running. Once exhausted, teardowns stop it.
    left_running_script = []
    # Test paths whose run() reports a failed restart within the file, which leaves the driver running.
    restart_left_running = set()
    instances = []

    def __init__(self, *args, **kwargs):
        self.setup_calls = 0
        self.teardown_calls = 0
        self.run_calls = []
        self._script = list(StubExecutor.setup_script)
        self._left_running_script = list(StubExecutor.left_running_script)
        self.driver_left_running = False
        StubExecutor.instances.append(self)

    def collect(self, tests):
        pass

    def setup(self):
        self.setup_calls += 1
        if self._script and not self._script.pop(0):
            if StubExecutor.setup_exception is not None:
                raise StubExecutor.setup_exception()
            raise Exception('stub setup failure %d' % self.setup_calls)

    def run(self, test):
        self.run_calls.append(test)
        if test in StubExecutor.restart_left_running:
            self.driver_left_running = True
            return ('ERROR', 'stub restart failure'), []
        if test in StubExecutor.run_exceptions:
            raise StubExecutor.run_exceptions[test]
        harness_status = StubExecutor.harness_statuses.get(test, 'OK')
        if harness_status != 'OK':
            return (harness_status, 'stub harness %s' % harness_status), []
        status = StubExecutor.subtest_statuses.get(test, 'FAIL')
        return ('OK', None), [(test + '::t', status, 'msg', None)]

    def teardown(self):
        self.teardown_calls += 1
        self.driver_left_running = self._left_running_script.pop(0) if self._left_running_script else False
        if StubExecutor.teardown_raises:
            raise Exception('stub teardown failure')


class WebDriverTestRunnerW3CTest(unittest.TestCase):

    def setUp(self):
        StubExecutor.setup_script = []
        StubExecutor.subtest_statuses = {}
        StubExecutor.teardown_raises = False
        StubExecutor.setup_exception = None
        StubExecutor.harness_statuses = {}
        StubExecutor.run_exceptions = {}
        StubExecutor.left_running_script = []
        StubExecutor.restart_left_running = set()
        StubExecutor.instances = []
        self.servers = []

        def make_server(port):
            server = StubServer(port)
            self.servers.append(server)
            return server

        patchers = [
            mock.patch(MODULE + '.WebDriverW3CExecutor', StubExecutor),
            mock.patch(MODULE + '.WebDriverW3CWebServer', side_effect=make_server),
        ]
        for patcher in patchers:
            patcher.start()
            self.addCleanup(patcher.stop)

        host = MockHost()
        options = optparse.Values()
        options.ensure_value('timeout', 10)
        port = Port(host, 'test', options)
        self.runner = WebDriverTestRunnerW3C(port, None, {}, None)

    def _test_paths(self, count):
        return [os.path.join(self.runner._tests_dir, 'imported', 'w3c', 'webdriver', 'tests', 'test_%d.py' % i) for i in range(count)]

    def _run(self, tests):
        self.runner.run(tests)
        self.assertEqual(len(StubExecutor.instances), 1)
        return StubExecutor.instances[0], self.servers[0]

    def _outer_runner(self):
        outer = WebDriverTestRunner.__new__(WebDriverTestRunner)
        outer._runners = [self.runner]
        outer._port = MockHost().port_factory.get('mac', MockOptions())
        outer._start_time = 100
        outer._end_time = 200
        return outer

    def _uploads(self, outer):
        with mock.patch.object(outer._port, 'commits_for_upload', return_value=[Upload.create_commit('webkit', '1@main')]), \
                mock.patch.object(Upload, 'upload', autospec=True, return_value=True) as upload:
            outer.upload_results(MockOptions(report_urls=['https://results.webkit.org'], suite=None))
        return upload.call_args_list

    def test_restart_failure_once_is_retried(self):
        StubExecutor.setup_script = [True, False, True, True]
        tests = self._test_paths(3)
        executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual(len(results), len(tests))
        self.assertEqual([result.status for result in results], ['OK', 'OK', 'OK'])
        self.assertEqual(executor.setup_calls, 4)
        self.assertEqual(server.stop_calls, 1)

    def test_restart_always_fails_marks_remaining_tests_error(self):
        attempts = WebDriverTestRunnerW3C.START_ATTEMPTS
        StubExecutor.setup_script = [True] + [False] * 100
        tests = self._test_paths(3)
        executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual(len(results), len(tests))
        self.assertEqual(results[0].status, 'OK')
        for result in results[1:]:
            self.assertEqual(result.status, 'ERROR')
            self.assertIn('WebDriver failed to start', result.message)
        self.assertEqual(executor.setup_calls, 1 + 2 * attempts)
        # One teardown per failed attempt, plus the restart before the second test, plus the final one.
        self.assertEqual(executor.teardown_calls, 2 * attempts + 2)
        self.assertEqual(server.stop_calls, 1)

    def test_consecutive_failure_cap_stops_retrying(self):
        cap = WebDriverTestRunnerW3C.MAX_CONSECUTIVE_START_FAILURES
        attempts = WebDriverTestRunnerW3C.START_ATTEMPTS
        StubExecutor.setup_script = [True] + [False] * 100
        tests = self._test_paths(cap + 4)
        executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual(len(results), len(tests))
        self.assertEqual(executor.setup_calls, 1 + attempts * cap)
        self.assertEqual(executor.teardown_calls, attempts * cap + 2)
        self.assertEqual(results[0].status, 'OK')
        for result in results[1:cap + 1]:
            self.assertEqual(result.status, 'ERROR')
            self.assertIn('WebDriver failed to start', result.message)
            self.assertIn('stub setup failure', result.message)
        for result in results[cap + 1:]:
            self.assertEqual(result.status, 'ERROR')
            self.assertIn('not retrying', result.message)
        self.assertEqual(server.stop_calls, 1)

    def test_initial_setup_failure_still_stops_server(self):
        cap = WebDriverTestRunnerW3C.MAX_CONSECUTIVE_START_FAILURES
        attempts = WebDriverTestRunnerW3C.START_ATTEMPTS
        StubExecutor.setup_script = [False] * 100
        tests = self._test_paths(cap + 1)
        executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual(len(results), len(tests))
        for result in results:
            self.assertEqual(result.status, 'ERROR')
        # The first start counts toward the limit.
        self.assertEqual(executor.setup_calls, attempts * cap)
        self.assertEqual(['not retrying' in result.message for result in results], [False] * (cap - 1) + [True] * 2)
        for result in results[:cap - 1]:
            self.assertIn('WebDriver failed to start: stub setup failure', result.message)
        self.assertEqual(executor.run_calls, [])
        self.assertEqual(server.stop_calls, 1)

    def test_teardown_exception_does_not_escape(self):
        StubExecutor.teardown_raises = True
        tests = self._test_paths(3)
        with self.assertLogs(MODULE, level='ERROR') as logs:
            executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual(len(results), len(tests))
        self.assertTrue(any('Failed to tear down' in line and 'stub teardown failure' in line for line in logs.output), logs.output)
        self.assertEqual(server.stop_calls, 1)

    def test_success_resets_consecutive_failure_count(self):
        attempts = WebDriverTestRunnerW3C.START_ATTEMPTS
        failed_start = [False] * attempts
        # Four failed starts in all, more than the cap, but never more than two in a row.
        StubExecutor.setup_script = [True] + failed_start * 2 + [True] + failed_start * 2
        tests = self._test_paths(6)
        executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual(len(results), len(tests))
        self.assertEqual([result.status for result in results], ['OK', 'ERROR', 'ERROR', 'OK', 'ERROR', 'ERROR'])
        for result in results:
            self.assertNotIn('not retrying', result.message or '')
        self.assertEqual(executor.setup_calls, 2 + 4 * attempts)
        self.assertEqual(server.stop_calls, 1)

    def test_teardown_exception_after_failed_setup_does_not_mask_error(self):
        attempts = WebDriverTestRunnerW3C.START_ATTEMPTS
        StubExecutor.teardown_raises = True
        StubExecutor.setup_script = [True] + [False] * 100
        tests = self._test_paths(3)
        executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual(len(results), len(tests))
        for result in results[1:]:
            self.assertEqual(result.status, 'ERROR')
            self.assertIn('stub setup failure', result.message)
            self.assertNotIn('stub teardown failure', result.message)
        self.assertEqual(executor.teardown_calls, 2 * attempts + 2)
        self.assertEqual(server.stop_calls, 1)

    def test_start_attempts_constant_is_honored(self):
        cap = WebDriverTestRunnerW3C.MAX_CONSECUTIVE_START_FAILURES
        StubExecutor.setup_script = [True] + [False] * 100
        tests = self._test_paths(cap + 2)
        with mock.patch.object(WebDriverTestRunnerW3C, 'START_ATTEMPTS', 3):
            with self.assertLogs(MODULE, level='ERROR') as logs:
                executor, server = self._run(tests)
        self.assertEqual(executor.setup_calls, 1 + 3 * cap)
        self.assertTrue(any('attempt 3 of 3' in line for line in logs.output), logs.output)

    def test_passing_file_does_not_restart(self):
        tests = self._test_paths(4)
        StubExecutor.subtest_statuses = {tests[0]: 'PASS', tests[1]: 'FAIL', tests[2]: 'PASS', tests[3]: 'PASS'}
        executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual(len(results), len(tests))
        self.assertEqual(executor.setup_calls, 2)
        self.assertEqual(executor.teardown_calls, 2)
        self.assertEqual(server.stop_calls, 1)

    def test_driver_left_running_after_failed_attempt_stops_starting_webdriver(self):
        StubExecutor.setup_script = [True, False, True]
        StubExecutor.left_running_script = [False, True]
        tests = self._test_paths(3)
        executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual([result.status for result in results], ['OK', 'ERROR', 'ERROR'])
        self.assertIn('stub setup failure 2', results[1].message)
        self.assertIn(WebDriverTestRunnerW3C.DRIVER_LEFT_RUNNING, results[1].message)
        self.assertIn('could not be stopped; not retrying', results[2].message)
        self.assertIs(getattr(results[2], 'not_run', False), True)
        self.assertEqual(executor.setup_calls, 2)
        self.assertEqual(executor.run_calls, [tests[0]])
        self.assertIs(getattr(self.runner, 'infrastructure_failed', None), True)
        self.assertEqual(server.stop_calls, 1)

    def test_driver_left_running_before_restart_stops_starting_webdriver(self):
        StubExecutor.left_running_script = [True]
        tests = self._test_paths(3)
        executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual([result.status for result in results], ['OK', 'ERROR', 'ERROR'])
        self.assertEqual(results[1].message, 'WebDriver could not be stopped after the previous test file')
        self.assertIn('could not be stopped; not retrying', results[2].message)
        self.assertEqual(executor.setup_calls, 1)
        self.assertEqual(executor.run_calls, [tests[0]])
        self.assertIs(getattr(self.runner, 'infrastructure_failed', None), True)

    def test_driver_left_running_after_restart_in_file_stops_starting_webdriver(self):
        tests = self._test_paths(3)
        StubExecutor.subtest_statuses = {test: 'PASS' for test in tests}
        StubExecutor.restart_left_running = {tests[0]}
        executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual([result.status for result in results], ['ERROR', 'ERROR', 'ERROR'])
        self.assertEqual(results[0].message, 'stub restart failure')
        self.assertIs(getattr(results[0], 'not_run', False), False)
        for result in results[1:]:
            self.assertIn('could not be stopped; not retrying', result.message)
            self.assertIs(getattr(result, 'not_run', False), True)
        self.assertEqual(executor.setup_calls, 1)
        self.assertEqual(executor.run_calls, [tests[0]])
        self.assertIs(getattr(self.runner, 'infrastructure_failed', None), True)

    def test_never_started_webdriver_is_one_infrastructure_failure(self):
        cap = WebDriverTestRunnerW3C.MAX_CONSECUTIVE_START_FAILURES
        attempts = WebDriverTestRunnerW3C.START_ATTEMPTS
        StubExecutor.setup_script = [False] * 100
        tests = self._test_paths(cap + 5)
        executor, server = self._run(tests)
        self.assertEqual(executor.setup_calls, attempts * cap)
        self.assertEqual(executor.run_calls, [])
        outer = self._outer_runner()
        with self.assertLogs('webkitpy.webdriver_tests.webdriver_test_runner', level='INFO') as logs:
            self.assertEqual(outer.process_results(), 254)
        self.assertEqual(re.findall(r"Unexpected failures \((\d+)\)", '\n'.join(logs.output), re.MULTILINE), [])
        infrastructure_lines = [index for index, line in enumerate(logs.output) if 'Infrastructure failure' in line]
        self.assertEqual(len(infrastructure_lines), 1, logs.output)
        self.assertIn('%d test files were not run' % len(tests), logs.output[infrastructure_lines[0]])
        self.assertTrue(any('tests ran as expected' in line for line in logs.output[:infrastructure_lines[0]]), logs.output)
        self.assertEqual(self._uploads(outer), [])
        self.assertEqual(server.stop_calls, 1)

    def test_infrastructure_failure_counts_only_files_that_ran(self):
        cap = WebDriverTestRunnerW3C.MAX_CONSECUTIVE_START_FAILURES
        StubExecutor.setup_script = [True] + [False] * 100
        tests = self._test_paths(cap + 3)
        self._run(tests)
        outer = self._outer_runner()
        with self.assertLogs('webkitpy.webdriver_tests.webdriver_test_runner', level='INFO') as logs:
            self.assertEqual(outer.process_results(), 254)
        self.assertEqual(re.findall(r"Unexpected failures \((\d+)\)", '\n'.join(logs.output), re.MULTILINE), ['1'])
        infrastructure_lines = [line for line in logs.output if 'Infrastructure failure' in line]
        self.assertEqual(len(infrastructure_lines), 1, logs.output)
        self.assertIn('%d test files were not run' % (len(tests) - 1), infrastructure_lines[0])
        self.assertEqual(self._uploads(outer), [])

    def _process_and_upload(self):
        outer = self._outer_runner()
        with self.assertLogs('webkitpy.webdriver_tests.webdriver_test_runner', level='INFO') as logs:
            status = outer.process_results()
        return status, logs.output, self._uploads(outer)

    def test_one_file_that_never_starts_is_infrastructure_failure(self):
        StubExecutor.setup_script = [False] * 100
        tests = self._test_paths(1)
        executor, server = self._run(tests)
        self.assertEqual(executor.setup_calls, 4)
        status, lines, uploads = self._process_and_upload()
        self.assertEqual(status, 254)
        self.assertEqual(uploads, [])
        self.assertEqual(len([line for line in lines if 'Infrastructure failure' in line]), 1, lines)

    def test_fewer_files_than_the_cap_that_never_start_is_infrastructure_failure(self):
        cap = WebDriverTestRunnerW3C.MAX_CONSECUTIVE_START_FAILURES
        StubExecutor.setup_script = [False] * 100
        tests = self._test_paths(cap - 1)
        executor, server = self._run(tests)
        self.assertEqual(executor.setup_calls, 6)
        status, lines, uploads = self._process_and_upload()
        self.assertEqual(status, 254)
        self.assertEqual(uploads, [])

    def test_cap_reached_on_the_last_file_is_infrastructure_failure(self):
        cap = WebDriverTestRunnerW3C.MAX_CONSECUTIVE_START_FAILURES
        StubExecutor.setup_script = [True] + [False] * 100
        tests = self._test_paths(cap + 1)
        executor, server = self._run(tests)
        self.assertEqual(executor.setup_calls, 7)
        self.assertEqual(executor.run_calls, [tests[0]])
        status, lines, uploads = self._process_and_upload()
        self.assertEqual(status, 254)
        self.assertEqual(uploads, [])
        self.assertEqual(re.findall(r"Unexpected failures \((\d+)\)", '\n'.join(lines), re.MULTILINE), ['1'])
        infrastructure_lines = [line for line in lines if 'Infrastructure failure' in line]
        self.assertEqual(len(infrastructure_lines), 1, lines)
        self.assertIn('%d test files were not run' % cap, infrastructure_lines[0])

    def test_cap_files_that_never_start_is_infrastructure_failure(self):
        cap = WebDriverTestRunnerW3C.MAX_CONSECUTIVE_START_FAILURES
        StubExecutor.setup_script = [False] * 100
        tests = self._test_paths(cap)
        executor, server = self._run(tests)
        self.assertEqual(executor.setup_calls, 6)
        status, lines, uploads = self._process_and_upload()
        self.assertEqual(status, 254)
        self.assertEqual(uploads, [])

    def test_start_failures_below_the_cap_after_a_file_ran_count_as_failures(self):
        cap = WebDriverTestRunnerW3C.MAX_CONSECUTIVE_START_FAILURES
        StubExecutor.setup_script = [True] + [False] * 100
        tests = self._test_paths(cap)
        executor, server = self._run(tests)
        self.assertEqual(executor.setup_calls, 5)
        self.assertEqual(executor.run_calls, [tests[0]])
        status, lines, uploads = self._process_and_upload()
        # One FAIL subtest plus two not-run ERROR rows.
        self.assertEqual(status, 3)
        self.assertEqual(len(uploads), 1)
        self.assertEqual(re.findall(r"Unexpected failures \((\d+)\)", '\n'.join(lines), re.MULTILINE), ['3'])
        self.assertFalse(any('Infrastructure failure' in line for line in lines), lines)

    def test_no_test_files_is_not_infrastructure_failure(self):
        StubExecutor.setup_script = [False] * 100
        executor, server = self._run([])
        self.assertEqual(executor.setup_calls, 2)
        status, lines, uploads = self._process_and_upload()
        self.assertEqual(status, 0)
        self.assertFalse(any('Infrastructure failure' in line for line in lines), lines)

    def test_file_that_started_but_failed_to_run_is_not_infrastructure_failure(self):
        StubExecutor.setup_script = [False, False]
        tests = self._test_paths(1)
        StubExecutor.run_exceptions = {tests[0]: RuntimeError('stub run failure')}
        with self.assertLogs(MODULE, level='ERROR'):
            executor, server = self._run(tests)
        self.assertEqual(executor.setup_calls, 3)
        self.assertEqual(executor.run_calls, tests)
        status, lines, uploads = self._process_and_upload()
        self.assertEqual(status, 1)
        self.assertEqual(len(uploads), 1)
        self.assertFalse(any('Infrastructure failure' in line for line in lines), lines)

    def test_harness_error_restarts_before_next_file(self):
        tests = self._test_paths(3)
        StubExecutor.subtest_statuses = {test: 'PASS' for test in tests}
        StubExecutor.harness_statuses = {tests[0]: 'ERROR'}
        executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual([result.status for result in results], ['ERROR', 'OK', 'OK'])
        self.assertEqual(results[0].message, 'stub harness ERROR')
        self.assertEqual(executor.setup_calls, 2)
        # The restart before the second test, plus the final one.
        self.assertEqual(executor.teardown_calls, 2)

    def test_run_exception_reports_error_and_continues(self):
        tests = self._test_paths(3)
        StubExecutor.subtest_statuses = {test: 'PASS' for test in tests}
        StubExecutor.run_exceptions = {tests[1]: RuntimeError('stub run failure')}
        with self.assertLogs(MODULE, level='ERROR') as logs:
            executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual([result.status for result in results], ['OK', 'ERROR', 'OK'])
        self.assertIn('stub run failure', results[1].message)
        self.assertTrue(any('Failed to run' in line for line in logs.output), logs.output)
        self.assertEqual(executor.run_calls, tests)
        # The raise counts as a failed file, so the next one gets a restart.
        self.assertEqual(executor.setup_calls, 2)

    def test_start_error_without_message_names_the_exception(self):
        StubExecutor.setup_script = [True] + [False] * 100
        StubExecutor.setup_exception = ConnectionError
        tests = self._test_paths(2)
        executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual(results[1].message, 'WebDriver failed to start: ConnectionError')

    def test_stop_executor_reports_driver_left_running_when_teardown_raises(self):
        StubExecutor.teardown_raises = True
        StubExecutor.left_running_script = [True]
        executor = StubExecutor()
        with self.assertLogs(MODULE, level='ERROR'):
            self.assertIs(self.runner._stop_executor(executor), False)

    def test_driver_left_running_at_final_teardown_keeps_results(self):
        # Every test file already ran, so a WebDriver that will not stop at the end is logged and the results are kept.
        tests = self._test_paths(1)
        StubExecutor.left_running_script = [True]
        with self.assertLogs(MODULE, level='ERROR') as logs:
            executor, server = self._run(tests)
        self.assertTrue(any('could not be stopped after the last test file' in line for line in logs.output), logs.output)
        self.assertEqual(executor.setup_calls, 1)
        self.assertEqual(executor.teardown_calls, 1)
        self.assertEqual(executor.run_calls, tests)
        self.assertIs(self.runner.infrastructure_failed, False)
        status, lines, uploads = self._process_and_upload()
        self.assertEqual(status, 1)
        self.assertEqual(len(uploads), 1)
        self.assertFalse(any('Infrastructure failure' in line for line in lines), lines)
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, 'results.json')
            self._outer_runner().dump_results_to_json_file(path)
            with open(path) as file:
                self.assertEqual(len(json.load(file)['results']), 1)
        self.assertEqual(server.stop_calls, 1)

    def test_driver_left_running_mid_run_is_still_infrastructure_failure(self):
        # A WebDriver that will not stop between test files discards the run. The final teardown also finds it
        # running, as it would after surviving SIGKILL, and adds no runner log line of its own.
        tests = self._test_paths(3)
        StubExecutor.left_running_script = [True, True]
        with mock.patch(MODULE + '._log') as log:
            executor, server = self._run(tests)
        self.assertFalse(any('could not be stopped after the last test file' in str(call) for call in log.mock_calls), log.mock_calls)
        self.assertEqual(executor.teardown_calls, 2)
        self.assertIs(self.runner.infrastructure_failed, True)
        status, lines, uploads = self._process_and_upload()
        self.assertEqual(status, 254)
        self.assertEqual(uploads, [])
        infrastructure_lines = [line for line in lines if 'Infrastructure failure' in line]
        self.assertEqual(len(infrastructure_lines), 1, lines)
        self.assertIn('2 test files were not run', infrastructure_lines[0])
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, 'results.json')
            with self.assertLogs('webkitpy.webdriver_tests.webdriver_test_runner', level='ERROR'):
                self._outer_runner().dump_results_to_json_file(path)
            self.assertFalse(os.path.exists(path))
        self.assertEqual(server.stop_calls, 1)

    def test_driver_left_running_after_restart_in_last_file_keeps_results(self):
        # No test file follows the last one, so a restart during it that leaves WebDriver running is handled like a
        # WebDriver that will not stop after the last test file: logged, and the results are kept.
        tests = self._test_paths(2)
        StubExecutor.subtest_statuses = {test: 'PASS' for test in tests}
        StubExecutor.restart_left_running = {tests[-1]}
        StubExecutor.left_running_script = [True]
        with self.assertLogs(MODULE, level='ERROR') as logs:
            executor, server = self._run(tests)
        self.assertTrue(any('could not be stopped after the last test file' in line for line in logs.output), logs.output)
        results = self.runner.results()
        self.assertEqual([result.status for result in results], ['OK', 'ERROR'])
        self.assertEqual(results[1].message, 'stub restart failure')
        self.assertEqual(executor.setup_calls, 1)
        self.assertEqual(executor.teardown_calls, 1)
        self.assertEqual(executor.run_calls, tests)
        self.assertIs(self.runner.infrastructure_failed, False)
        status, lines, uploads = self._process_and_upload()
        self.assertEqual(status, 1)
        self.assertEqual(len(uploads), 1)
        self.assertFalse(any('Infrastructure failure' in line for line in lines), lines)
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, 'results.json')
            self._outer_runner().dump_results_to_json_file(path)
            with open(path) as file:
                self.assertEqual(len(json.load(file)['results']), 2)
        self.assertEqual(server.stop_calls, 1)

    def test_driver_stopped_after_restart_in_last_file_keeps_results(self):
        # A restart during the last test file left WebDriver running, but the final teardown stops it, so nothing is
        # logged about stopping it and the results are kept.
        tests = self._test_paths(2)
        StubExecutor.subtest_statuses = {test: 'PASS' for test in tests}
        StubExecutor.restart_left_running = {tests[-1]}
        with mock.patch(MODULE + '._log') as log:
            executor, server = self._run(tests)
        self.assertFalse(any('could not be stopped after the last test file' in str(call) for call in log.mock_calls), log.mock_calls)
        self.assertIs(self.runner.infrastructure_failed, False)
        status, lines, uploads = self._process_and_upload()
        self.assertEqual(status, 1)
        self.assertEqual(len(uploads), 1)
        self.assertFalse(any('Infrastructure failure' in line for line in lines), lines)
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, 'results.json')
            self._outer_runner().dump_results_to_json_file(path)
            with open(path) as file:
                self.assertEqual(len(json.load(file)['results']), 2)

    def test_driver_left_running_after_restart_in_second_to_last_file_is_infrastructure_failure(self):
        # A test file still follows, so a restart that leaves WebDriver running before it discards the run.
        tests = self._test_paths(3)
        StubExecutor.subtest_statuses = {test: 'PASS' for test in tests}
        StubExecutor.restart_left_running = {tests[-2]}
        executor, server = self._run(tests)
        results = self.runner.results()
        self.assertEqual([result.status for result in results], ['OK', 'ERROR', 'ERROR'])
        self.assertIs(getattr(results[2], 'not_run', False), True)
        self.assertEqual(executor.run_calls, tests[:2])
        self.assertIs(self.runner.infrastructure_failed, True)


if __name__ == '__main__':
    unittest.main()
