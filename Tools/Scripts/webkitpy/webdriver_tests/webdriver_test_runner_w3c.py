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

import contextlib
import logging
import multiprocessing
import os
import signal
import sys
import time
import traceback

from webkitcorepy import TaskPool

from webkitpy.common.webkit_finder import WebKitFinder
from webkitpy.webdriver_tests.webdriver_driver import create_driver
from webkitpy.webdriver_tests.webdriver_w3c_executor import WebDriverW3CExecutor, do_delayed_imports
from webkitpy.webdriver_tests.webdriver_test_result import WebDriverTestResult
from webkitpy.webdriver_tests.webdriver_w3c_web_server import WebDriverW3CWebServer, WebDriverW3CWebServerAddress

_log = logging.getLogger(__name__)

# How test files that can't run alongside just any other test files run: one at a time, or alone.
SERIAL = 'serial'
ALONE = 'alone'


@contextlib.contextmanager
def _running(pool):
    # Like `with pool`, but it also stops the workers when one of them fails to start: a with statement doesn't call
    # __exit__ when __enter__ raises, and then the other workers would keep running, with their drivers and browsers.
    try:
        pool.__enter__()
    except BaseException:
        pool.__exit__(*sys.exc_info())
        raise
    try:
        yield pool
    except BaseException:
        pool.__exit__(*sys.exc_info())
        raise
    pool.__exit__(None, None, None)


class _Worker(object):
    """Runs test files one at a time, with a driver, browser and test process of its own."""

    instance = None

    @classmethod
    def setup(cls, **kwargs):
        if multiprocessing.parent_process():
            # TaskPool's own handler lets the current test file finish, and TaskPool kills the worker if it doesn't
            # stop soon after. Stop at once instead, through the teardown, which stops the driver: the driver has a
            # process group of its own, so killing the worker would leave it and its browser running.
            signal.signal(signal.SIGTERM, cls._exit_on_sigterm)
        instance = cls(**kwargs)
        try:
            instance.start()
        except BaseException:
            # A driver that failed to start is stopped already, or wasn't launched.
            if instance._display_driver:
                instance._display_driver.stop()
            raise
        cls.instance = instance

    @classmethod
    def teardown(cls):
        instance = cls.instance
        cls.instance = None
        if not instance:
            return
        # TaskPool tells the main process that the worker stopped only after the teardown returns, and the main process
        # waits for that without a timeout, so an exception here would hang the run.
        try:
            instance.stop()
        except Exception:
            _log.error('The worker failed to stop its driver:\n%s' % traceback.format_exc())

    @classmethod
    def run_test(cls, test):
        return cls.instance.run(test)

    @classmethod
    def _exit_on_sigterm(cls, signal_number, frame):
        TaskPool.Process.working = False
        if cls.instance:
            sys.exit(128 + signal_number)

    def __init__(self, port, server, env, timeout, expectations, parallel):
        self._display_driver = None
        worker_number = int(TaskPool.Process.name.rsplit('/', 1)[-1])
        try:
            if worker_number:
                # The first worker uses the display of run-webdriver-tests, so that a run with one worker is like before
                # there were workers. With Xvfb, each of the others gets a display of its own.
                self._display_driver = port._driver_class()(port, worker_number=worker_number, pixel_tests=False, no_timeout=True)
                env = self._display_driver._setup_environ_for_test()
            # The tests compare the platformName capability with this. Like wptrunner, use the OS name as mozinfo has it
            # (mac, linux, win), which PytestExecutor maps to the WebDriver name.
            self._executor = WebDriverW3CExecutor(create_driver(port, parallel), server, env, timeout, expectations, port.host.platform.os_name, parallel=parallel)
        except BaseException:
            if self._display_driver:
                self._display_driver.stop()
            raise
        self._previous_file_failed = False
        self._restart_count = 0
        self._restart_seconds = 0

    def start(self):
        # Import pytest before the test process is forked, so that each test process doesn't have to.
        do_delayed_imports()
        self._executor.setup()

    def stop(self):
        if self._restart_count:
            _log.info('Restarted the driver %d times between test files, taking %.1f s in total, %.1f s on average' % (self._restart_count, self._restart_seconds, self._restart_seconds / self._restart_count))
        try:
            self._executor.teardown()
        finally:
            if self._display_driver:
                self._display_driver.stop()

    def run(self, test):
        # A test file with unexpected results may have left the browser in a bad state, so the next one gets a new
        # driver, browser and pytest process. Restarting before every file would make results independent of the files
        # that ran before, but it takes about 12% longer.
        start_time = time.monotonic()
        if self._previous_file_failed:
            restart_start_time = time.monotonic()
            try:
                self._executor.teardown()
                self._executor.setup()
            except Exception:
                # As below. The next test file tries again.
                return test, ('ERROR', 'Restarting the driver failed:\n' + traceback.format_exc()), [], TaskPool.Process.name, time.monotonic() - start_time, (0, 0)
            self._restart_count += 1
            self._restart_seconds += time.monotonic() - restart_start_time

        launches = (0, 0)
        try:
            harness_result, test_results = self._executor.run(test)
            launches = self._executor.launches()
        except Exception:
            # Without this, the exception would end the whole run when there are several workers.
            harness_result, test_results = ('ERROR', traceback.format_exc()), []
        if harness_result[0] == 'SERIAL':
            # A test file that has to run alone was stopped, and the executor has a new driver and browser already.
            self._previous_file_failed = False
        else:
            self._previous_file_failed = harness_result[0] != 'OK' or any(status in ('FAIL', 'ERROR', 'TIMEOUT') for _, status, _, _ in test_results)
        return test, harness_result, test_results, TaskPool.Process.name, time.monotonic() - start_time, launches


class WebDriverTestRunnerW3C(object):

    # Tests that can't run alongside just any other tests, relative to WebDriverTests: some run one at a time, some alone.
    SERIAL_TESTS_FILE = 'SerialTests.txt'
    SECTIONS = {'one at a time': SERIAL, 'alone': ALONE}

    def __init__(self, port, driver, env, expectations):
        self._port = port
        self._driver = driver
        self._env = env
        self._expectations = expectations
        self._results = []
        self._tests_dir = WebKitFinder(self._port.host.filesystem).path_from_webkit_base('WebDriverTests')
        self._serial_tests = self._load_serial_tests()

        self._server = WebDriverW3CWebServer(self._port)

    def _load_serial_tests(self):
        # Each entry is in a section that says how its tests run. A directory ends with a slash.
        entries = {SERIAL: [], ALONE: []}
        path = os.path.join(self._tests_dir, self.SERIAL_TESTS_FILE)
        if not self._port.host.filesystem.exists(path):
            return entries
        kind = None
        for line in self._port.host.filesystem.read_text_file(path).splitlines():
            line = line.split('#', 1)[0].strip()
            if not line:
                continue
            if line.startswith('[') and line.endswith(']'):
                kind = self.SECTIONS.get(line[1:-1].strip())
                if not kind:
                    raise ValueError('Unknown section %s in WebDriverTests/%s' % (line, self.SERIAL_TESTS_FILE))
                continue
            if not kind:
                raise ValueError('%s is outside of any section in WebDriverTests/%s' % (line, self.SERIAL_TESTS_FILE))
            entry_path = os.path.join(self._tests_dir, line)
            if not self._port.host.filesystem.exists(entry_path):
                _log.warning('Test %s in WebDriverTests/%s does not exist' % (line, self.SERIAL_TESTS_FILE))
            elif not line.endswith('/') and self._port.host.filesystem.isdir(entry_path):
                # It would match no test file, so the tests in the directory would quietly run alongside others.
                raise ValueError('%s in WebDriverTests/%s is a directory, so it needs a slash at the end' % (line, self.SERIAL_TESTS_FILE))
            entries[kind].append(line)
        return entries

    def _serial_kind(self, test_name):
        """ALONE or SERIAL for a test that can't run alongside just any other tests, or None."""
        def matches(entry):
            return test_name == entry or (entry.endswith('/') and test_name.startswith(entry))
        for kind in (ALONE, SERIAL):
            if any(matches(entry) for entry in self._serial_tests[kind]):
                return kind
        return None

    def _test_name(self, test):
        return os.path.relpath(test.split('::')[0], self._tests_dir)

    def child_processes(self):
        child_processes = self._port.get_option('child_processes')
        if child_processes:
            return int(child_processes)
        return self._driver.default_child_processes()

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

    def run(self, tests=[]):
        # A test file given twice runs once.
        tests = list(dict.fromkeys(tests))
        results = {}
        # The test files that workers stopped, and the command that showed that they have to run alone.
        moved = []
        # The seconds that each test file took, and that each worker spent in test files, the ones that ran one at a time
        # and all.
        durations = {}
        worker_seconds = {}
        worker_serial_seconds = {}
        launch_totals = [0, 0]
        start_time = time.monotonic()

        def record(outcome, serial=False):
            test, harness_result, test_results, worker, seconds, (launch_count, launch_seconds) = outcome
            test_name = self._test_name(test)
            durations[test_name] = durations.get(test_name, 0) + seconds
            launch_totals[0] += launch_count
            launch_totals[1] += launch_seconds
            worker_seconds[worker] = worker_seconds.get(worker, 0) + seconds
            if serial:
                worker_serial_seconds[worker] = worker_serial_seconds.get(worker, 0) + seconds
            if harness_result[0] == 'SERIAL':
                command = harness_result[1]
                _log.info('%s sent %s, so it will run again alone' % (test_name, command))
                moved.append((test, command))
                return
            result = WebDriverTestResult(test_name, *harness_result)
            result.duration = durations[test_name]
            if harness_result[0] == 'OK':
                for subtest, status, message, backtrace in test_results:
                    result.add_subtest_results(self._subtest_name(subtest), status, message, backtrace)
            else:
                _log.error("Test %s failed:" % test_name)
                _log.error(harness_result[1])
            results[test] = result

        try:
            # Collect the tests while the server starts up.
            self._server.start(wait=False)
            WebDriverW3CExecutor.collect(tests)
            self._server.wait_until_started()
            worker_arguments = dict(
                port=self._port,
                server=WebDriverW3CWebServerAddress(self._server),
                env=self._env,
                timeout=self._port.get_option('timeout'),
                expectations=self._expectations,
            )

            # With several workers, tests that use something there's only one of run one at a time, in a worker of
            # their own that runs other tests in between. Tests that depend on the screen run alone, after the others.
            # The workers stop a test that turns out to need that before it does what it can't do alongside other
            # tests, so that it can run again alone.
            kinds = {test: self._serial_kind(self._test_name(test)) for test in tests}
            alone_tests = [test for test in tests if kinds[test] == ALONE]
            serial_tests = [test for test in tests if kinds[test] == SERIAL]
            other_tests = [test for test in tests if kinds[test] is None]
            # The tests that run one at a time all run in the same worker.
            workers = min(self.child_processes(), len(other_tests) + (1 if serial_tests else 0))
            if workers > 1:
                _log.info('Running %d test files in %d workers, %d of them one at a time, then %d alone' % (len(serial_tests) + len(other_tests), workers, len(serial_tests), len(alone_tests)))
                with self._task_pool(workers, worker_arguments, parallel=True, serial_group=bool(serial_tests)) as pool:
                    for test in serial_tests:
                        pool.do(_Worker.run_test, test, group=self.SERIAL_GROUP, callback=lambda outcome: record(outcome, serial=True))
                    for test in other_tests:
                        pool.do(_Worker.run_test, test, callback=record)
                    pool.wait()
                moved_tests = set(test for test, _ in moved)
                alone_tests = [test for test in tests if test in moved_tests or kinds[test] == ALONE]
                if alone_tests:
                    _log.info('Running %d test files alone' % len(alone_tests))
            else:
                # With one worker, nothing runs alongside anything else.
                alone_tests = tests
            if alone_tests:
                with self._task_pool(1, worker_arguments, parallel=False) as pool:
                    for test in alone_tests:
                        pool.do(_Worker.run_test, test, callback=record)
                    pool.wait()
        finally:
            self._server.stop()
            self._results = [results[test] for test in tests if test in results]

        self._log_durations(time.monotonic() - start_time, durations, worker_seconds, worker_serial_seconds, launch_totals)
        if moved:
            _log.warning('')
            _log.warning('These test files ran again alone after they were stopped. Add them to the [alone] section of '
                         'WebDriverTests/%s, so that they run alone from the start:' % self.SERIAL_TESTS_FILE)
            for test, command in sorted(moved, key=lambda entry: self._test_name(entry[0])):
                _log.warning('  %s (%s)' % (self._test_name(test), command))

    SERIAL_GROUP = 'serial'

    def _task_pool(self, workers, worker_arguments, parallel, serial_group=False):
        return _running(TaskPool(
            workers=workers,
            # The worker that runs the tests that have to run alone gets a name of its own.
            name='webdriver' if parallel else 'alone',
            setup=_Worker.setup,
            setupkwargs=dict(worker_arguments, parallel=parallel),
            teardown=_Worker.teardown,
            # FIXME: TaskPool's worker for the group polls its queues without waiting when it has nothing to do, so it
            # takes a core away from the browsers then.
            mutually_exclusive_groups=[self.SERIAL_GROUP] if serial_group else [],
            # Stopping a worker stops its test process, which can take 10 seconds.
            exit_grace_period=30,
        ))

    SLOWEST_TEST_COUNT = 10

    def _log_durations(self, seconds, durations, worker_seconds, worker_serial_seconds, launch_totals):
        _log.info('')
        _log.info('Ran %d test files in %.1f s' % (len(durations), seconds))
        launch_count, launch_seconds = launch_totals
        if launch_count:
            _log.info('Launched the browser %d times, taking %.1f s in total, %.2f s on average' % (launch_count, launch_seconds, launch_seconds / launch_count))
        if len(worker_seconds) > 1:
            for worker in sorted(worker_seconds, key=lambda name: (name.split('/')[0] != 'webdriver', int(name.rsplit('/', 1)[-1]))):
                serial_seconds = worker_serial_seconds.get(worker)
                _log.info('  %s spent %.1f s in test files%s' % (worker, worker_seconds[worker], ', %.1f s in ones that ran one at a time' % serial_seconds if serial_seconds else ''))
        _log.info('Slowest test files:')
        for test_name in sorted(durations, key=durations.get, reverse=True)[:self.SLOWEST_TEST_COUNT]:
            _log.info('  %5.1f s %s' % (durations[test_name], test_name))

    def results(self):
        return self._results
