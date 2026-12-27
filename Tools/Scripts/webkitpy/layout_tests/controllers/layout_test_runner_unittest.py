# Copyright (C) 2012 Google Inc. All rights reserved.
# Copyright (C) 2010 Gabor Rapcsanyi (rgabor@inf.u-szeged.hu), University of Szeged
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

import errno
import unittest
from unittest import mock

from webkitpy.common import hang_diagnostics
from webkitpy.common.host_mock import MockHost
from webkitpy.common.system.systemhost_mock import MockSystemHost
from webkitpy.layout_tests import run_webkit_tests
from webkitpy.layout_tests.controllers.layout_test_runner import (
    LayoutTestRunner,
    Sharder,
    TestRunInterruptedException,
    Worker,
    setup_shard,
)
from webkitpy.layout_tests.models import test_expectations, test_failures
from webkitpy.layout_tests.models.test import Test
from webkitpy.layout_tests.models.test_input import TestInput
from webkitpy.layout_tests.models.test_results import TestResult
from webkitpy.layout_tests.models.test_run_results import TestRunResults
from webkitpy.layout_tests.servers.server_lock_unittest import FakeServerLocks, busy
from webkitpy.port.driver import DriverPostTestOutput
from webkitpy.port.test import TestPort

TestExpectations = test_expectations.TestExpectations


class FakePrinter(object):
    num_started = 0
    num_tests = 0

    def begin_tests(self, num_tests, retrying):
        pass

    def print_expected(self, run_results, get_tests_with_result_type):
        pass

    def print_workers_and_shards(self, num_workers, num_shards):
        pass

    def print_started_test(self, test_name):
        pass

    def print_finished_test(self, result, expected, exp_str, got_str):
        pass

    def write(self, msg):
        pass

    def write_update(self, msg):
        pass

    def flush(self):
        pass


class LayoutTestRunnerTests(unittest.TestCase):
    def _runner(self, port=None):
        # FIXME: we shouldn't have to use run_webkit_tests.py to get the options we need.
        options = run_webkit_tests.parse_args(['--platform', 'test-mac-snowleopard'])[0]
        options.child_processes = '1'

        host = MockHost()
        port = port or host.port_factory.get(options.platform, options=options)
        return LayoutTestRunner(options, port, FakePrinter(), port.results_directory())

    def _run_tests(self, runner, tests):
        test_inputs = [TestInput(Test(test), 6000) for test in tests]
        expectations = TestExpectations(runner._port, tests)
        expectations.parse_all_expectations()
        runner.run_tests(expectations, test_inputs,
            num_workers=1, needs_http=any('http' in test for test in tests), needs_websockets=any(['websocket' in test for test in tests]), needs_web_platform_test_server=any(['imported/w3c' in test for test in tests]), retrying=False)

    def test_interrupt_if_at_failure_limits(self):
        runner = self._runner()
        runner._options.exit_after_n_failures = None
        runner._options.exit_after_n_crashes_or_times = None
        test_names = ['passes/text.html', 'passes/image.html']
        runner._test_inputs = [TestInput(Test(test_name), 6000) for test_name in test_names]

        expectations = TestExpectations(runner._port, test_names)
        expectations.parse_all_expectations()
        run_results = TestRunResults(expectations, len(test_names))
        run_results.unexpected_failures = 100
        run_results.unexpected_crashes = 50
        run_results.unexpected_timeouts = 50
        # No exception when the exit_after* options are None.
        runner._interrupt_if_at_failure_limits(run_results)

        # No exception when we haven't hit the limit yet.
        runner._options.exit_after_n_failures = 101
        runner._options.exit_after_n_crashes_or_timeouts = 101
        runner._interrupt_if_at_failure_limits(run_results)

        # Interrupt if we've exceeded either limit:
        runner._options.exit_after_n_crashes_or_timeouts = 10
        self.assertRaises(TestRunInterruptedException, runner._interrupt_if_at_failure_limits, run_results)
        self.assertEqual(run_results.results_by_name['passes/text.html'].type, test_expectations.SKIP)
        self.assertEqual(run_results.results_by_name['passes/image.html'].type, test_expectations.SKIP)

        runner._options.exit_after_n_crashes_or_timeouts = None
        runner._options.exit_after_n_failures = 10
        self.assertRaises(TestRunInterruptedException, runner._interrupt_if_at_failure_limits, run_results)

    def test_update_summary_with_result(self):
        # Reftests expected to be image mismatch should be respected when pixel_tests=False.
        runner = self._runner()
        runner._options.pixel_tests = False
        runner._options.world_leaks = False
        test = 'failures/expected/reftest.html'
        leak_test = 'failures/expected/leak.html'
        timeout_test = 'failures/expected/timeout.html'
        expectations = TestExpectations(runner._port, tests=[test, leak_test, timeout_test])
        expectations.parse_all_expectations()
        runner._expectations = expectations

        runner._current_run_results = TestRunResults(expectations, 1)
        result = TestResult(test, failures=[test_failures.FailureReftestMismatchDidNotOccur()], reftest_type=['!='])
        runner.update_summary_with_result(result)
        self.assertEqual(1, runner._current_run_results.expected)
        self.assertEqual(0, runner._current_run_results.unexpected)

        runner._current_run_results = TestRunResults(expectations, 1)
        result = TestResult(test, failures=[], reftest_type=['=='])
        runner.update_summary_with_result(result)
        self.assertEqual(0, runner._current_run_results.expected)
        self.assertEqual(1, runner._current_run_results.unexpected)

        runner._current_run_results = TestRunResults(expectations, 1)
        result = TestResult(leak_test, failures=[])
        runner.update_summary_with_result(result)
        self.assertEqual(1, runner._current_run_results.expected)
        self.assertEqual(0, runner._current_run_results.unexpected)

        runner._current_run_results = TestRunResults(expectations, 3)
        result = TestResult(timeout_test, failures=[])
        runner.update_summary_with_result(result)
        self.assertEqual(0, runner._current_run_results.expected)
        self.assertEqual(1, runner._current_run_results.unexpected)
        result = TestResult(timeout_test, failures=[test_failures.FailureTextMismatch()])
        runner.update_summary_with_result(result)
        self.assertEqual(0, runner._current_run_results.expected)
        self.assertEqual(2, runner._current_run_results.unexpected)
        result = TestResult(timeout_test, failures=[])
        runner.update_summary_with_result(result)
        self.assertEqual(0, runner._current_run_results.expected)
        self.assertEqual(3, runner._current_run_results.unexpected)
        result = TestResult(timeout_test, failures=[])
        runner.update_summary_with_result(result)
        self.assertEqual(0, runner._current_run_results.expected)
        self.assertEqual(4, runner._current_run_results.unexpected)

    def test_servers_started(self):

        def start_http_server(additional_dirs=None):
            self.http_started = True

        def start_websocket_server():
            self.websocket_started = True

        def start_web_platform_test_server():
            self.web_platform_test_server_started = True

        def stop_http_server():
            self.http_stopped = True

        def stop_websocket_server():
            self.websocket_stopped = True

        def stop_web_platform_test_server():
            self.web_platform_test_server_stopped = True

        def is_http_server_running():
            return self.http_started and not self.http_stopped

        def is_websocket_server_running():
            return self.websocket_started and not self.websocket_stopped

        def is_wpt_server_running():
            return self.websocket_started and not self.web_platform_test_server_stopped

        host = MockHost()
        port = host.port_factory.get('test-mac-leopard')
        port.start_http_server = start_http_server
        port.start_websocket_server = start_websocket_server
        port.start_web_platform_test_server = start_web_platform_test_server
        port.stop_http_server = stop_http_server
        port.stop_websocket_server = stop_websocket_server
        port.stop_web_platform_test_server = stop_web_platform_test_server
        port.is_http_server_running = is_http_server_running
        port.is_websocket_server_running = is_websocket_server_running
        port.is_wpt_server_running = is_wpt_server_running

        self.http_started = self.http_stopped = self.websocket_started = self.websocket_stopped = False
        self.web_platform_test_server_started = self.web_platform_test_server_stopped = False
        runner = self._runner(port=port)
        runner._needs_http = True
        runner._needs_websockets = False
        runner._needs_web_platform_test_server = False
        runner.start_servers()
        self.assertEqual(self.http_started, True)
        self.assertEqual(self.websocket_started, False)
        self.assertEqual(self.web_platform_test_server_started, False)
        runner.stop_servers()
        self.assertEqual(self.http_stopped, True)
        self.assertEqual(self.websocket_stopped, False)
        self.assertEqual(self.web_platform_test_server_stopped, False)

        self.http_started = self.http_stopped = self.websocket_started = self.websocket_stopped = False
        self.web_platform_test_server_started = self.web_platform_test_server_stopped = False
        runner._needs_http = True
        runner._needs_websockets = True
        runner._needs_web_platform_test_server = False
        runner.start_servers()
        self.assertEqual(self.http_started, True)
        self.assertEqual(self.websocket_started, True)
        self.assertEqual(self.web_platform_test_server_started, False)
        runner.stop_servers()
        self.assertEqual(self.http_stopped, True)
        self.assertEqual(self.websocket_stopped, True)
        self.assertEqual(self.web_platform_test_server_stopped, False)

        self.http_started = self.http_stopped = self.websocket_started = self.websocket_stopped = False
        self.web_platform_test_server_started = self.web_platform_test_server_stopped = False
        runner._needs_http = False
        runner._needs_websockets = False
        runner._needs_web_platform_test_server = True
        runner.start_servers()
        self.assertEqual(self.http_started, False)
        self.assertEqual(self.websocket_started, False)
        self.assertEqual(self.web_platform_test_server_started, True)
        runner.stop_servers()
        self.assertEqual(self.http_stopped, False)
        self.assertEqual(self.websocket_stopped, False)
        self.assertEqual(self.web_platform_test_server_stopped, True)

        self.http_started = self.http_stopped = self.websocket_started = self.websocket_stopped = False
        self.web_platform_test_server_started = self.web_platform_test_server_stopped = False
        runner._needs_http = False
        runner._needs_websockets = False
        runner._needs_web_platform_test_server = False
        runner.start_servers()
        self.assertEqual(self.http_started, False)
        self.assertEqual(self.websocket_started, False)
        self.assertEqual(self.web_platform_test_server_started, False)
        runner.stop_servers()
        self.assertEqual(self.http_stopped, False)
        self.assertEqual(self.websocket_stopped, False)
        self.assertEqual(self.web_platform_test_server_stopped, False)


class FakeDriverWithSavedWorldLeaks(object):
    def __init__(self, world_leaks_dict):
        self.saved_post_test_output = DriverPostTestOutput(world_leaks_dict)
        self.stopped = False

    def take_saved_post_test_output(self):
        saved_post_test_output, self.saved_post_test_output = self.saved_post_test_output, None
        return saved_post_test_output

    def do_post_tests_work(self):
        return self.take_saved_post_test_output()

    def stop(self):
        self.stopped = True


class HangDiagnosticsTests(unittest.TestCase):
    def test_workers_use_the_hang_reporter_of_the_manager(self):
        class StopHere(Exception):
            pass

        host = MockHost()
        port = host.port_factory.get('test')
        options = run_webkit_tests.parse_args(['--platform', 'test'])[0]
        options.child_processes = '2'
        runner = LayoutTestRunner(options, port, FakePrinter(), port.results_directory())
        reporter = hang_diagnostics.HangReporter('/tmp/layout-test-results')
        with mock.patch.object(hang_diagnostics, 'reporter', reporter), \
             mock.patch('webkitpy.layout_tests.controllers.layout_test_runner.TaskPool', side_effect=StopHere) as task_pool:
            with self.assertRaises(StopHere):
                runner.run_tests(mock.Mock(), [TestInput(Test('passes/text.html'), 6000)], 2, retrying=False)
        self.assertIs(hang_diagnostics.capture_workers, task_pool.call_args[1]['on_unresponsive_workers'])

        setup_arguments = task_pool.call_args[1]['setupkwargs']
        self.assertIs(reporter, setup_arguments['hang_reporter'])
        with mock.patch.object(hang_diagnostics, 'reporter', None), \
             mock.patch('webkitpy.layout_tests.controllers.layout_test_runner.TaskPool.Process.name', 'worker/1'), \
             mock.patch('webkitpy.layout_tests.controllers.layout_test_runner.log_stack_trace_on_signal'), \
             mock.patch.object(Worker, 'setup'):
            setup_shard(**setup_arguments)
            self.assertIs(reporter, hang_diagnostics.reporter)


class WorkerTests(unittest.TestCase):
    def _worker(self):
        port = MockHost().port_factory.get('test-mac-snowleopard')
        return Worker(port, port.results_directory())

    def test_post_tests_work_reports_world_leaks_saved_by_a_driver_killed_after_a_timeout(self):
        worker = self._worker()
        driver = FakeDriverWithSavedWorldLeaks({'fast/harness/zero.html': ['about:blank']})
        worker._driver = driver
        worker._clean_up_after_test(TestInput(Test('fast/harness/first.html'), 6000), TestResult('fast/harness/first.html', failures=[test_failures.FailureTimeout()]))
        self.assertIsNone(worker._driver)
        self.assertTrue(driver.stopped)

        results = worker._do_post_tests_work(worker._driver)
        self.assertEqual([(result.test_name, type(result.failures[0])) for result in results], [('fast/harness/zero.html', test_failures.FailureDocumentLeak)])
        self.assertEqual(worker._do_post_tests_work(worker._driver), [])

    def test_post_tests_work_reports_world_leaks_of_killed_and_current_drivers(self):
        worker = self._worker()
        worker._driver = FakeDriverWithSavedWorldLeaks({'fast/harness/zero.html': ['about:blank']})
        worker._kill_driver()
        worker._driver = FakeDriverWithSavedWorldLeaks({'fast/harness/second.html': ['about:srcdoc']})

        results = worker._do_post_tests_work(worker._driver)
        self.assertEqual(sorted(result.test_name for result in results), ['fast/harness/second.html', 'fast/harness/zero.html'])


class LayoutTestRunnerServerLockTests(unittest.TestCase):
    def _runner(self, failures=None, always_busy=(), http_already_running=False, websocket_already_running=False, wpt_already_running=False,
                needs_http=False, needs_websockets=False, needs_wpt=False):
        self.events = []
        self.locks = FakeServerLocks(self.events, failures=failures, always_busy=always_busy)

        host = MockHost()
        host.make_file_lock = self.locks.make_file_lock
        port = host.port_factory.get('test-mac-leopard')
        port.is_http_server_running = lambda: http_already_running
        port.is_websocket_server_running = lambda: websocket_already_running
        port.is_wpt_server_running = lambda: wpt_already_running
        for name, label in (('http_server', 'http'), ('websocket_server', 'websocket'), ('web_platform_test_server', 'wpt')):
            setattr(port, 'start_' + name, lambda *args, label=label, **kwargs: self.events.append('start ' + label))
            setattr(port, 'stop_' + name, lambda label=label: self.events.append('stop ' + label))

        options = run_webkit_tests.parse_args(['--platform', 'test-mac-leopard'])[0]
        runner = LayoutTestRunner(options, port, FakePrinter(), port.results_directory())
        runner._needs_http = needs_http
        runner._needs_websockets = needs_websockets
        runner._needs_web_platform_test_server = needs_wpt
        return runner

    def test_http_lock_spans_server_lifetime(self):
        runner = self._runner(needs_http=True)
        runner.start_servers()
        self.assertEqual(self.events, ['acquire http', 'start http'])

        runner.stop_servers()
        self.assertEqual(self.events, ['acquire http', 'start http', 'stop http', 'release http'])

    def test_wpt_run_takes_only_the_wpt_lock(self):
        runner = self._runner(needs_wpt=True)
        runner.start_servers()
        runner.stop_servers()
        self.assertEqual(self.events, ['acquire wpt', 'start wpt', 'stop wpt', 'release wpt'])
        self.assertEqual([path for path, _ in self.locks.requests], ['/tmp/WebKit/layout-test-wpt-servers.lock'])

    def test_websocket_server_shares_the_http_lock(self):
        runner = self._runner(needs_websockets=True)
        runner.start_servers()
        runner.stop_servers()
        self.assertEqual(self.events, ['acquire http', 'start websocket', 'stop websocket', 'release http'])

    def test_both_locks_are_taken_http_first_and_released_wpt_first(self):
        runner = self._runner(needs_http=True, needs_wpt=True)
        runner.start_servers()
        self.assertEqual(self.events, ['acquire http', 'acquire wpt', 'start http', 'start wpt'])
        runner.stop_servers()
        self.assertEqual(self.events[4:], ['stop http', 'stop wpt', 'release wpt', 'release http'])

    def test_wpt_run_does_not_wait_for_an_http_run(self):
        runner = self._runner(always_busy=('http',), needs_wpt=True)
        with mock.patch('time.sleep') as sleep:
            runner.start_servers()
        sleep.assert_not_called()
        self.assertEqual(self.events, ['acquire wpt', 'start wpt'])

    def test_waits_while_another_run_holds_the_lock(self):
        runner = self._runner(failures={'http': [busy(), busy()]}, needs_http=True)
        with mock.patch('time.sleep') as sleep:
            runner.start_servers()
        self.assertEqual(sleep.call_count, 2)
        self.assertEqual(self.events, ['busy http', 'busy http', 'acquire http', 'start http'])

    def test_lock_released_when_the_servers_are_already_running(self):
        runner = self._runner(http_already_running=True, needs_http=True)
        runner.start_servers()
        self.assertEqual(self.events, ['acquire http', 'release http'])

    def test_each_lock_is_released_on_its_own_when_its_servers_are_already_running(self):
        runner = self._runner(wpt_already_running=True, needs_http=True, needs_wpt=True)
        runner.start_servers()
        self.assertEqual(self.events, ['acquire http', 'acquire wpt', 'start http', 'release wpt'])

    def test_every_server_is_stopped_and_the_locks_released_when_stopping_one_fails(self):
        runner = self._runner(needs_http=True, needs_wpt=True)
        runner.start_servers()

        def failing_stop():
            raise RuntimeError('Failed to stop httpd')

        runner._port.stop_http_server = failing_stop
        self.assertRaises(RuntimeError, runner.stop_servers)
        self.assertEqual(self.events[4:], ['stop wpt', 'release wpt', 'release http'])

        runner.stop_servers()
        self.assertEqual(self.events[4:], ['stop wpt', 'release wpt', 'release http'])

    def test_servers_already_started_are_stopped_when_a_later_one_fails_to_start(self):
        runner = self._runner(needs_http=True, needs_wpt=True)

        def failing_start(*args, **kwargs):
            raise RuntimeError('Failed to start the WPT server')

        runner._port.start_web_platform_test_server = failing_start
        self.assertRaises(RuntimeError, runner.start_servers)
        self.assertEqual(self.events, ['acquire http', 'acquire wpt', 'start http', 'stop http', 'release wpt', 'release http'])

    def test_locks_are_released_when_interrupted_while_waiting_for_the_second_lock(self):
        runner = self._runner(failures={'wpt': [KeyboardInterrupt()]}, needs_http=True, needs_wpt=True)
        self.assertRaises(KeyboardInterrupt, runner.start_servers)
        self.assertEqual(self.events, ['acquire http', 'busy wpt', 'release http'])

    def test_no_lock_when_no_server_is_needed(self):
        runner = self._runner()
        runner.start_servers()
        runner.stop_servers()
        self.assertEqual(self.events, [])
        self.assertEqual(self.locks.requests, [])

    def test_starts_servers_when_the_lock_cannot_be_taken(self):
        runner = self._runner(failures={'http': [OSError(errno.ENOENT, 'No such file or directory')]}, needs_http=True)
        with mock.patch('time.sleep') as sleep:
            runner.start_servers()
        sleep.assert_not_called()
        self.assertEqual(self.events, ['busy http', 'start http'])

        runner.stop_servers()
        self.assertEqual(self.events, ['busy http', 'start http', 'stop http'])


class SharderTests(unittest.TestCase):

    test_list = [
        "http/tests/websocket/tests/unicode.htm",
        "animations/keyframes.html",
        "http/tests/security/view-source-no-refresh.html",
        "http/tests/websocket/tests/websocket-protocol-ignored.html",
        "fast/css/display-none-inline-style-change-crash.html",
        "http/tests/xmlhttprequest/supported-xml-content-types.html",
        "dom/html/level2/html/HTMLAnchorElement03.html",
        "ietestcenter/Javascript/11.1.5_4-4-c-1.html",
        "dom/html/level2/html/HTMLAnchorElement06.html",
    ]

    def get_test_input(self, test_file):
        return TestInput(Test(test_file), needs_servers=(test_file.startswith('http')))

    def get_shards(self, num_workers, fully_parallel, test_list=None):
        port = TestPort(MockSystemHost())
        self.sharder = Sharder(port.split_test)
        test_list = test_list or self.test_list
        return self.sharder.shard_tests([self.get_test_input(test) for test in test_list], num_workers, fully_parallel)

    def test_sort_by_duration(self):
        shards = self.get_shards(num_workers=2, fully_parallel=False)
        test_times = {
            'animations/keyframes.html': 1.0,
            'dom/html/level2/html/HTMLAnchorElement03.html': 30.0,
            'fast/css/display-none-inline-style-change-crash.html': 5.0,
            'http/tests/security/view-source-no-refresh.html': 0.1,
        }
        self.assertEqual([shard.name for shard in self.sharder.sort_by_duration(shards, test_times)], [
            'dom/html/level2/html',
            'http/tests/websocket/tests',
            'http/tests/xmlhttprequest',
            'ietestcenter/Javascript',
            'fast/css',
            'animations',
            'http/tests/security',
        ])

    def test_sort_by_duration_without_test_times(self):
        shards = self.get_shards(num_workers=2, fully_parallel=False)
        for test_times in (None, {}):
            self.assertEqual(self.sharder.sort_by_duration(shards, test_times), shards)

    def assert_shards(self, actual_shards, expected_shard_names):
        self.assertEqual(len(actual_shards), len(expected_shard_names))
        for i, shard in enumerate(actual_shards):
            expected_shard_name, expected_test_names = expected_shard_names[i]
            self.assertEqual(shard.name, expected_shard_name)
            self.assertEqual([test_input.test_name for test_input in shard.test_inputs],
                              expected_test_names)

    def test_shard_by_dir(self):
        result = self.get_shards(num_workers=2, fully_parallel=False)

        self.assert_shards(result,
            [('animations', ['animations/keyframes.html']),
             ('dom/html/level2/html', ['dom/html/level2/html/HTMLAnchorElement03.html',
                                      'dom/html/level2/html/HTMLAnchorElement06.html']),
             ('fast/css', ['fast/css/display-none-inline-style-change-crash.html']),
             ('http/tests/security', ['http/tests/security/view-source-no-refresh.html']),
             ('http/tests/websocket/tests', ['http/tests/websocket/tests/unicode.htm', 'http/tests/websocket/tests/websocket-protocol-ignored.html']),
             ('http/tests/xmlhttprequest', ['http/tests/xmlhttprequest/supported-xml-content-types.html']),
             ('ietestcenter/Javascript', ['ietestcenter/Javascript/11.1.5_4-4-c-1.html'])])

    def test_shard_every_file(self):
        result = self.get_shards(num_workers=2, fully_parallel=True)
        self.assert_shards(result,
            [('.', ['http/tests/websocket/tests/unicode.htm']),
             ('.', ['animations/keyframes.html']),
             ('.', ['http/tests/security/view-source-no-refresh.html']),
             ('.', ['http/tests/websocket/tests/websocket-protocol-ignored.html']),
             ('.', ['fast/css/display-none-inline-style-change-crash.html']),
             ('.', ['http/tests/xmlhttprequest/supported-xml-content-types.html']),
             ('.', ['dom/html/level2/html/HTMLAnchorElement03.html']),
             ('.', ['ietestcenter/Javascript/11.1.5_4-4-c-1.html']),
             ('.', ['dom/html/level2/html/HTMLAnchorElement06.html'])])
