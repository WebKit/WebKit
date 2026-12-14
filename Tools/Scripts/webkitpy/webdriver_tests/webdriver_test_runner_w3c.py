# Copyright (C) 2017 Igalia S.L.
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

import logging
import os
import time

from webkitpy.common.webkit_finder import WebKitFinder
from webkitpy.webdriver_tests.webdriver_w3c_executor import WebDriverW3CExecutor
from webkitpy.webdriver_tests.webdriver_test_result import WebDriverTestResult
from webkitpy.webdriver_tests.webdriver_w3c_web_server import WebDriverW3CWebServer

_log = logging.getLogger(__name__)


def _describe_exception(e):
    # An exception raised without arguments has empty text.
    return str(e) or type(e).__name__


class WebDriverTestRunnerW3C(object):

    # Stop trying to start WebDriver after this many back-to-back failed starts (each one including its retry).
    MAX_CONSECUTIVE_START_FAILURES = 3
    # How many times a single start of WebDriver is attempted before it counts as a failed start.
    START_ATTEMPTS = 2
    # A start whose WebDriver could not be stopped counts as a failed start.
    DRIVER_LEFT_RUNNING = 'the last WebDriver could not be stopped'

    def __init__(self, port, driver, env, expectations):
        self._port = port
        self._driver = driver
        self._env = env
        self._expectations = expectations
        self._results = []
        self._last_start_error = None
        # Set when the runner gave up on WebDriver; WebDriverTestRunner then reports an infrastructure failure.
        self.infrastructure_failed = False
        self._driver_left_running = False
        self._tests_dir = WebKitFinder(self._port.host.filesystem).path_from_webkit_base('WebDriverTests')

        self._server = WebDriverW3CWebServer(self._port)

    def collect_tests(self, tests):
        skipped = [os.path.join(self._tests_dir, test) for test in self._expectations.skipped_tests()]
        relative_tests_dir = os.path.join('imported', 'w3c', 'webdriver', 'tests')
        w3c_tests = []
        if not tests:
            tests = [relative_tests_dir]
        for test in tests:
            subtest = None
            if '::' in test:
                test, subtest = test.split('::')

            if not test.startswith(relative_tests_dir):
                continue

            test_path = os.path.join(self._tests_dir, test)
            if os.path.isdir(test_path):
                w3c_tests.extend(self._scan_directory(test_path, skipped))
            elif self._is_test(test_path) and test_path not in skipped:
                if subtest is not None:
                    w3c_tests.append(test_path + '::' + subtest)
                else:
                    w3c_tests.append(test_path)
        return w3c_tests

    def _is_test(self, test):
        if not os.path.isfile(test):
            return False
        if os.path.splitext(test)[1] != '.py':
            return False
        if os.path.basename(test) in ['conftest.py', '__init__.py']:
            return False
        # Like WPT, don't treat anything in a support directory as a test, at any depth (e.g. support/http_handlers).
        if 'support' in os.path.relpath(os.path.dirname(test), self._tests_dir).split(os.sep):
            return False
        return True

    def _scan_directory(self, directory, skipped):
        tests = []
        for path in self._port.host.filesystem.files_under(directory):
            if self._is_test(path) and path not in skipped:
                tests.append(path)
        return tests

    def _subtest_name(self, subtest):
        path, test = subtest.split('::', 1)
        return os.path.basename(path) + '::' + test

    def _give_up_on_webdriver(self):
        # A WebDriver that survives being killed means the host is unhealthy, and the next start would lose our
        # handle to it. Start no more WebDriver processes in this run and report the remaining tests as not run.
        self._driver_left_running = True
        self.infrastructure_failed = True

    def _not_run_result(self, test_name, message):
        # A test file that WebDriver could not start for. WebDriverTestRunner leaves these out of the failure count
        # when the run is an infrastructure failure.
        result = WebDriverTestResult(test_name, 'ERROR', message)
        result.not_run = True
        return result

    def _stop_executor(self, executor):
        """Tear down the executor, logging instead of raising if that fails.

        Tearing down after a failed setup can itself raise; that must neither mask the original failure nor skip
        stopping the web server. Returns False if WebDriver is still running.
        """
        try:
            executor.teardown()
        except Exception as e:
            _log.error('Failed to tear down the WebDriver executor: %s' % _describe_exception(e))
        return not executor.driver_left_running

    def _start_executor(self, executor):
        """Set up the executor, trying up to START_ATTEMPTS times. Returns True if WebDriver started.

        A failed setup can leave the WebDriver process running on the port it chose, so the executor is torn down
        after every failed attempt, which kills that process before the retry (or before giving up). The text of
        the last failure is kept in self._last_start_error for the test results.

        If a failed attempt leaves WebDriver running even after it was killed, the host is unhealthy, and the next
        start would lose our handle to that process, so this start counts as failed without a further attempt, and
        the runner then starts no more WebDriver processes in this run.
        """
        for attempt in range(self.START_ATTEMPTS):
            try:
                executor.setup()
                return True
            except Exception as e:
                self._last_start_error = _describe_exception(e)
                _log.error('Failed to start WebDriver (attempt %d of %d): %s' % (attempt + 1, self.START_ATTEMPTS, _describe_exception(e)))
                if not self._stop_executor(executor):
                    self._last_start_error += '; %s' % self.DRIVER_LEFT_RUNNING
                    self._give_up_on_webdriver()
                    break
        return False

    def run(self, tests=[]):
        executor = None
        try:
            # Collect the tests while the server starts up.
            self._server.start(wait=False)

            # The tests compare the platformName capability with this. Like wptrunner, use the OS name as mozinfo has it
            # (mac, linux, win), which PytestExecutor maps to the WebDriver name.
            executor = WebDriverW3CExecutor(self._driver, self._server, self._env, self._port.get_option('timeout'), self._expectations, self._port.host.platform.os_name)
            executor.collect(tests)
            self._server.wait_until_started()
            # If WebDriver fails to start or a test file fails to run, keep going: try a fresh start before each
            # remaining test and report the tests it cannot start or run as errors, so every requested test gets a
            # result. After too many back-to-back start failures, stop retrying so that a dead WebDriver does not cost
            # its init timeout for every test. The first start counts toward that limit. Once a WebDriver cannot be
            # stopped, the remaining tests are reported as not run. Hitting the limit, never starting WebDriver for
            # any test file, or a WebDriver that cannot be stopped between test files is an infrastructure failure. A
            # WebDriver that cannot be stopped after the last test file, or that a restart during the last test file
            # left running, is only logged.
            executor_ready = self._start_executor(executor)
            consecutive_start_failures = 0 if executor_ready else 1
            restart_count = 0
            restart_seconds = 0
            previous_file_failed = False
            ran_a_test_file = False
            for index, test in enumerate(tests):
                test_name = os.path.relpath(test.split('::')[0], self._tests_dir)
                not_run_message = None
                if self._driver_left_running:
                    self._results.append(self._not_run_result(test_name, 'WebDriver could not be stopped; not retrying'))
                    continue
                if consecutive_start_failures >= self.MAX_CONSECUTIVE_START_FAILURES:
                    self._results.append(self._not_run_result(test_name, 'WebDriver failed to start %d consecutive times; not retrying' % consecutive_start_failures))
                    continue

                # A test file with unexpected results may have left the browser in a bad state, so the next one gets a
                # new driver, browser and pytest process. Restarting before every file would make results independent
                # of the files that ran before, but it takes about 12% longer.
                if executor_ready and previous_file_failed:
                    restart_start_time = time.monotonic()
                    if self._stop_executor(executor):
                        executor_ready = self._start_executor(executor)
                    else:
                        self._give_up_on_webdriver()
                        executor_ready = False
                        not_run_message = 'WebDriver could not be stopped after the previous test file'
                    restart_count += 1
                    restart_seconds += time.monotonic() - restart_start_time
                    start_failed = not executor_ready
                elif not executor_ready:
                    executor_ready = self._start_executor(executor)
                    start_failed = not executor_ready
                else:
                    start_failed = False

                if start_failed:
                    consecutive_start_failures += 1
                    self._results.append(self._not_run_result(test_name, not_run_message or 'WebDriver failed to start: %s' % self._last_start_error))
                    continue
                consecutive_start_failures = 0

                ran_a_test_file = True
                try:
                    harness_result, test_results = executor.run(test)
                except Exception as e:
                    _log.exception('Failed to run %s' % test_name)
                    harness_result, test_results = ('ERROR', 'Failed to run the test: %s' % _describe_exception(e)), []
                # No test file follows the last one, so a WebDriver left running there is handled like one that will
                # not stop after the last test file.
                if executor.driver_left_running and index < len(tests) - 1:
                    self._give_up_on_webdriver()
                result = WebDriverTestResult(test_name, *harness_result)
                previous_file_failed = harness_result[0] != 'OK' or any(status in ('FAIL', 'ERROR', 'TIMEOUT') for _, status, _, _ in test_results)
                if harness_result[0] == 'OK':
                    for subtest, status, message, backtrace in test_results:
                        result.add_subtest_results(self._subtest_name(subtest), status, message, backtrace)
                else:
                    _log.error("Test %s failed:" % test_name)
                    _log.error(harness_result[1])
                self._results.append(result)
            if consecutive_start_failures >= self.MAX_CONSECUTIVE_START_FAILURES or (tests and not ran_a_test_file):
                self.infrastructure_failed = True
            if restart_count:
                _log.info('Restarted the driver %d times between test files, taking %.1f s in total, %.1f s on average' % (restart_count, restart_seconds, restart_seconds / restart_count))
        finally:
            # Every test file has had its chance by now, so a WebDriver that will not stop here is logged but does
            # not discard the results. If the run is already an infrastructure failure, the executor has logged it.
            if executor is not None and not self._stop_executor(executor) and not self.infrastructure_failed:
                _log.error('WebDriver could not be stopped after the last test file; keeping the results')
            self._server.stop()

    def results(self):
        return self._results
