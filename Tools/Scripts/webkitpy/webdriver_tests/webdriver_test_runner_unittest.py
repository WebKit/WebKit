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

import logging
import os
import pickle
import unittest
from unittest import mock

from webkitcorepy import OutputCapture

from webkitpy.common.host_mock import MockHost
from webkitpy.common.webkit_finder import WebKitFinder
from webkitpy.results.upload import Upload
from webkitpy.tool.mocktool import MockOptions
from webkitpy.webdriver_tests import webdriver_test_runner_w3c
from webkitpy.webdriver_tests.webdriver_driver import create_driver
from webkitpy.webdriver_tests.webdriver_test_result import WebDriverTestResult
from webkitpy.webdriver_tests.webdriver_test_runner import WebDriverTestRunner
from webkitpy.webdriver_tests.webdriver_test_runner_w3c import WebDriverTestRunnerW3C
from webkitpy.webdriver_tests.webdriver_w3c_web_server import WebDriverW3CWebServerAddress

STATUS_TEST = 'imported/w3c/webdriver/tests/bidi/session/status/status.py'
NAVIGATE_TEST = 'imported/w3c/webdriver/tests/classic/navigate_to/navigate.py'
TABS_TEST = 'imported/w3c/webdriver/tests/bidi/browsing_context/close/close.py'


def make_result(test, status, subtests=(), message=None):
    result = WebDriverTestResult(test, status, message)
    for name, subtest_status, *texts in subtests:
        subtest_message, backtrace = texts or (None, None)
        result.add_subtest_results('%s::%s' % (os.path.basename(test), name), subtest_status, subtest_message, backtrace)
    return result


class FakeRunner(object):

    def __init__(self, results):
        self._results = results

    def results(self):
        return self._results


def upload_options(**options):
    return MockOptions(**dict(dict(report_urls=['https://results.webkit.org'], suite=None), **options))


class WebDriverTestRunnerUploadTest(unittest.TestCase):

    def runner(self, results):
        runner = WebDriverTestRunner.__new__(WebDriverTestRunner)
        runner._port = MockHost().port_factory.get('mac', MockOptions())
        runner._runners = [FakeRunner(results)]
        runner._start_time = 100
        runner._end_time = 200
        return runner

    def upload(self, runner, options, succeeds=True):
        with mock.patch.object(runner._port, 'commits_for_upload', return_value=[Upload.create_commit('webkit', '1@main')]), \
                mock.patch.object(Upload, 'upload', autospec=True, return_value=succeeds) as upload:
            result = runner.upload_results(options)
        return result, [call[0][0] for call in upload.call_args_list]

    def test_results_for_upload(self):
        results = WebDriverTestRunner.results_for_upload([
            make_result(STATUS_TEST, 'OK', [
                ('test_pass', 'PASS'),
                ('test_fail', 'FAIL'),
                ('test_error', 'ERROR'),
                ('test_timeout', 'TIMEOUT'),
                ('test_expected_failure', 'XFAIL'),
                ('test_unexpected_pass', 'XPASS'),
                ('test_unexpected_pass_of_timeout', 'XPASS_TIMEOUT'),
                ('test_skip', 'SKIP'),
            ]),
            make_result(NAVIGATE_TEST, 'ERROR'),
            make_result(TABS_TEST, 'CRASH'),
        ])
        self.assertEqual(results, {
            STATUS_TEST + '/test_pass': {},
            STATUS_TEST + '/test_fail': {'actual': 'FAIL'},
            STATUS_TEST + '/test_error': {'actual': 'ERROR'},
            STATUS_TEST + '/test_timeout': {'actual': 'TIMEOUT'},
            STATUS_TEST + '/test_expected_failure': {'expected': 'FAIL', 'actual': 'FAIL'},
            STATUS_TEST + '/test_unexpected_pass': {'expected': 'FAIL'},
            STATUS_TEST + '/test_unexpected_pass_of_timeout': {'expected': 'TIMEOUT'},
            NAVIGATE_TEST: {'actual': 'ERROR'},
            TABS_TEST: {'actual': 'CRASH'},
        })

    def test_log_for_upload(self):
        self.assertEqual(WebDriverTestRunner.log_for_upload('setup error', 'KeyError: session'), 'setup error\nKeyError: session')
        self.assertEqual(WebDriverTestRunner.log_for_upload(None, 'assert 1 == 2'), 'assert 1 == 2')
        self.assertIsNone(WebDriverTestRunner.log_for_upload(None, None))
        self.assertIsNone(WebDriverTestRunner.log_for_upload('', ''))

    def test_log_for_upload_masks_uuids_and_object_addresses(self):
        self.assertEqual(
            WebDriverTestRunner.log_for_upload(
                'driver = <WebDriver (session="8642bd7a-ff65-455d-a28d-9f168eb82457")>\npages = <Pages object at 0x7faf7d8ecec0>',
                'E       +  where False = is_fullscreen(<Session 9394c9b3-4359-492e-9edc-038775436744>)\nE       assert 0x10 == 16\n'
                'AssertionError: Unable to close window page-BDBB4326-266B-4CDC-9512-EA4A4ABAD6CD',
            ),
            'driver = <WebDriver (session="...")>\npages = <Pages object at 0x...>\n'
            'E       +  where False = is_fullscreen(<Session ...>)\nE       assert 0x10 == 16\n'
            'AssertionError: Unable to close window page-...',
        )

    def test_upload_log_for_unexpected_failures(self):
        results = WebDriverTestRunner.results_for_upload([make_result(STATUS_TEST, 'OK', [
            ('test_fail', 'FAIL', None, 'assert 1 == 2'),
            ('test_error', 'ERROR', 'setup error', 'KeyError: session'),
            ('test_timeout', 'TIMEOUT', None, 'Failed: Timeout >30.0s'),
        ])])
        self.assertEqual(results, {
            STATUS_TEST + '/test_fail': {'actual': 'FAIL', 'log': 'assert 1 == 2'},
            STATUS_TEST + '/test_error': {'actual': 'ERROR', 'log': 'setup error\nKeyError: session'},
            STATUS_TEST + '/test_timeout': {'actual': 'TIMEOUT', 'log': 'Failed: Timeout >30.0s'},
        })

    def test_no_upload_log_for_expected_results(self):
        results = WebDriverTestRunner.results_for_upload([make_result(STATUS_TEST, 'OK', [
            ('test_pass', 'PASS', None, 'passed'),
            ('test_expected_failure', 'XFAIL', None, 'assert 1 == 2'),
            ('test_unexpected_pass', 'XPASS', None, 'passed'),
            ('test_unexpected_pass_of_timeout', 'XPASS_TIMEOUT', None, 'passed'),
        ])])
        self.assertEqual(results, {
            STATUS_TEST + '/test_pass': {},
            STATUS_TEST + '/test_expected_failure': {'expected': 'FAIL', 'actual': 'FAIL'},
            STATUS_TEST + '/test_unexpected_pass': {'expected': 'FAIL'},
            STATUS_TEST + '/test_unexpected_pass_of_timeout': {'expected': 'TIMEOUT'},
        })

    def test_upload_log_for_harness_failures(self):
        results = WebDriverTestRunner.results_for_upload([
            make_result(NAVIGATE_TEST, 'ERROR', message='KeyError outside of any subtest'),
            make_result(TABS_TEST, 'CRASH'),
        ])
        self.assertEqual(results, {
            NAVIGATE_TEST: {'actual': 'ERROR', 'log': 'KeyError outside of any subtest'},
            TABS_TEST: {'actual': 'CRASH'},
        })

    def test_upload_log_is_truncated(self):
        backtrace = '\n'.join(f'frame {index}: ' + 'x' * 100 for index in range(200))
        results = WebDriverTestRunner.results_for_upload([make_result(STATUS_TEST, 'OK', [('test_fail', 'FAIL', None, backtrace)])])
        log = results[STATUS_TEST + '/test_fail']['log']
        self.assertEqual(log, Upload.truncate_log(backtrace))
        self.assertLess(len(log), len(backtrace))
        self.assertLessEqual(len(log.encode('utf-8')), Upload.MAXIMUM_LOG_LENGTH)

    def test_upload_log_for_every_failure(self):
        backtrace = 'x' * Upload.MAXIMUM_LOG_LENGTH
        results = WebDriverTestRunner.results_for_upload([make_result(STATUS_TEST, 'OK', [(f'test_fail_{index}', 'FAIL', None, backtrace) for index in range(40)])])
        self.assertEqual([result['log'] for result in results.values()], [backtrace] * 40)

    def test_upload(self):
        succeeded, uploads = self.upload(self.runner([make_result(STATUS_TEST, 'OK', [('test_fail', 'FAIL'), ('test_skip', 'SKIP')])]), upload_options())
        self.assertTrue(succeeded)
        self.assertEqual(len(uploads), 1)
        self.assertEqual(uploads[0].suite, 'webdriver-tests')
        self.assertEqual(uploads[0].run_stats, {'start_time': 100, 'end_time': 200, 'tests_skipped': 1})
        self.assertEqual(uploads[0].results, {STATUS_TEST + '/test_fail': {'actual': 'FAIL'}})
        self.assertEqual(uploads[0].commits, [{'repository_id': 'webkit', 'id': '1@main'}])

    def test_upload_with_suite(self):
        _, uploads = self.upload(self.runner([]), upload_options(suite='webdriver-tests-custom'))
        self.assertEqual(uploads[0].suite, 'webdriver-tests-custom')

    def test_failed_upload(self):
        with OutputCapture() as captured:
            succeeded, _ = self.upload(self.runner([]), upload_options(report_urls=['https://results.webkit.org', 'https://example.com']), succeeds=False)
        self.assertFalse(succeeded)
        self.assertIn('Failed to upload test results to https://results.webkit.org\n', captured.root.log.getvalue())
        self.assertIn('Failed to upload test results to https://example.com\n', captured.root.log.getvalue())


class FakeExpectations(object):

    def skipped_tests(self):
        return []


class FakeTaskPool(object):
    """Runs the tasks in the parent, in the order that workers would start them: the serial group's first."""

    def __init__(self, test_case, **kwargs):
        test_case.pools.append(self)
        self.kwargs = kwargs
        self._test_case = test_case
        self._queue = []
        # The test and its group, for each task that ran.
        self.tasks = []

    def __enter__(self):
        return self

    def __exit__(self, *args):
        pass

    def do(self, function, *args, callback=None, group=None):
        self._queue.append((args, group, callback))

    def wait(self):
        while self._queue:
            index = next((index for index, (_, group, _) in enumerate(self._queue) if group), 0)
            (test,), group, callback = self._queue.pop(index)
            self.tasks.append((self._test_case.short_name(test), group))
            callback(self._test_case.outcome(test, group, self.kwargs['setupkwargs']['parallel']))


class WebDriverTestRunnerW3CTest(unittest.TestCase):
    CLASSIC = 'imported/w3c/webdriver/tests/classic/'
    SERIAL_TESTS = '''
        # A comment.
        [one at a time]
        imported/w3c/webdriver/tests/classic/perform_actions/key_shortcuts.py  # Uses the pasteboard.
        imported/w3c/webdriver/tests/classic/element_send_keys/

        [alone]
        imported/w3c/webdriver/tests/classic/element_send_keys/scroll_into_view.py
        imported/w3c/webdriver/tests/classic/fullscreen_window/
    '''

    def runner(self, commands=None, serial_tests=None, **options):
        host = MockHost()
        port = host.port_factory.get('mac', MockOptions(**dict(dict(child_processes=None, timeout=10), **options)))
        self.tests_dir = WebKitFinder(host.filesystem).path_from_webkit_base('WebDriverTests')
        host.filesystem.write_text_file(os.path.join(self.tests_dir, 'SerialTests.txt'), self.SERIAL_TESTS if serial_tests is None else serial_tests)
        with mock.patch.object(webdriver_test_runner_w3c, 'WebDriverW3CWebServer'):
            runner = WebDriverTestRunnerW3C(port, create_driver(port), {}, FakeExpectations())
        # By short test name, the first command that the test sends that it can't send alongside other tests.
        self.commands = commands or {}
        self.pools = []
        return runner

    def short_name(self, test):
        return os.path.relpath(test, os.path.join(self.tests_dir, self.CLASSIC))

    def outcome(self, test, group, parallel):
        # Like the executor, stop the command when other tests may be running.
        worker = 'webdriver/0' if group else 'webdriver/1' if parallel else 'alone/0'
        command = self.commands.get(self.short_name(test))
        if parallel and command:
            return test, ('SERIAL', command), [], worker, 1, (1, 0.5)
        return test, ('OK', None), [(test + '::test_one', 'PASS', None, None)], worker, 2, (2, 1)

    def run_tests(self, runner, names):
        tests = [os.path.join(self.tests_dir, self.CLASSIC + name) for name in names]
        with mock.patch.object(webdriver_test_runner_w3c.WebDriverW3CExecutor, 'collect'), \
                mock.patch.object(webdriver_test_runner_w3c, 'WebDriverW3CWebServerAddress'), \
                mock.patch.object(webdriver_test_runner_w3c, 'TaskPool', lambda **kwargs: FakeTaskPool(self, **kwargs)), \
                OutputCapture(level=logging.INFO) as captured:
            runner.run(tests)
        self.log = captured.root.log.getvalue()
        return [result.test for result in runner.results()]

    def assertParallelPool(self, pool, workers, groups=['serial']):
        self.assertEqual((pool.kwargs['name'], pool.kwargs['workers'], pool.kwargs['mutually_exclusive_groups']), ('webdriver', workers, groups))
        self.assertTrue(pool.kwargs['setupkwargs']['parallel'])

    def assertAlonePool(self, pool):
        self.assertEqual((pool.kwargs['name'], pool.kwargs['workers'], pool.kwargs['mutually_exclusive_groups']), ('alone', 1, []))
        self.assertFalse(pool.kwargs['setupkwargs']['parallel'])

    def test_serial_kind(self):
        runner = self.runner()
        self.assertEqual(runner._serial_kind(self.CLASSIC + 'perform_actions/key_shortcuts.py'), 'serial')
        self.assertEqual(runner._serial_kind(self.CLASSIC + 'element_send_keys/send_keys.py'), 'serial')
        # A test in both sections runs alone.
        self.assertEqual(runner._serial_kind(self.CLASSIC + 'element_send_keys/scroll_into_view.py'), 'alone')
        self.assertEqual(runner._serial_kind(self.CLASSIC + 'fullscreen_window/fullscreen.py'), 'alone')
        self.assertIsNone(runner._serial_kind(self.CLASSIC + 'perform_actions/key_events.py'))
        self.assertIsNone(runner._serial_kind(self.CLASSIC + 'fullscreen_window'))

    def test_no_serial_tests_file(self):
        host = MockHost()
        port = host.port_factory.get('mac', MockOptions(child_processes=None, timeout=10))
        with mock.patch.object(webdriver_test_runner_w3c, 'WebDriverW3CWebServer'):
            runner = WebDriverTestRunnerW3C(port, create_driver(port), {}, FakeExpectations())
        self.assertIsNone(runner._serial_kind(self.CLASSIC + 'fullscreen_window/fullscreen.py'))

    def test_missing_serial_tests(self):
        # A renamed test would quietly run alongside the others.
        host = MockHost()
        port = host.port_factory.get('mac', MockOptions(child_processes=None, timeout=10))
        tests_dir = WebKitFinder(host.filesystem).path_from_webkit_base('WebDriverTests')
        for name in ['perform_actions/key_shortcuts.py', 'fullscreen_window/fullscreen.py']:
            host.filesystem.write_text_file(os.path.join(tests_dir, self.CLASSIC + name), '')
        host.filesystem.write_text_file(os.path.join(tests_dir, 'SerialTests.txt'), '[one at a time]\n{0}perform_actions/key_shortcuts.py\n{0}perform_actions/renamed.py\n[alone]\n{0}fullscreen_window/\n'.format(self.CLASSIC))
        with mock.patch.object(webdriver_test_runner_w3c, 'WebDriverW3CWebServer'), OutputCapture(level=logging.INFO) as captured:
            WebDriverTestRunnerW3C(port, create_driver(port), {}, FakeExpectations())
        self.assertEqual(captured.root.log.getvalue(), 'Test %sperform_actions/renamed.py in WebDriverTests/SerialTests.txt does not exist\n' % self.CLASSIC)

    def test_invalid_serial_tests_file(self):
        with self.assertRaisesRegex(ValueError, 'Unknown section \\[serially\\]'):
            self.runner(serial_tests='[serially]\nimported/w3c/webdriver/tests/classic/fullscreen_window/\n')
        with self.assertRaisesRegex(ValueError, 'fullscreen_window/ is outside of any section'):
            self.runner(serial_tests='# Fullscreen.\nimported/w3c/webdriver/tests/classic/fullscreen_window/\n')

    def test_directory_without_slash(self):
        # It would match no test file, so its tests would quietly run alongside the others.
        host = MockHost()
        port = host.port_factory.get('mac', MockOptions(child_processes=None, timeout=10))
        tests_dir = WebKitFinder(host.filesystem).path_from_webkit_base('WebDriverTests')
        host.filesystem.write_text_file(os.path.join(tests_dir, self.CLASSIC + 'fullscreen_window/fullscreen.py'), '')
        host.filesystem.write_text_file(os.path.join(tests_dir, 'SerialTests.txt'), '[alone]\n{}fullscreen_window\n'.format(self.CLASSIC))
        with mock.patch.object(webdriver_test_runner_w3c, 'WebDriverW3CWebServer'), \
                self.assertRaisesRegex(ValueError, 'fullscreen_window in WebDriverTests/SerialTests.txt is a directory, so it needs a slash at the end'):
            WebDriverTestRunnerW3C(port, create_driver(port), {}, FakeExpectations())

    def test_parallel(self):
        runner = self.runner(child_processes=4)
        names = ['back/back.py', 'element_send_keys/scroll_into_view.py', 'element_send_keys/send_keys.py', 'fullscreen_window/fullscreen.py',
                 'navigate_to/navigate.py', 'perform_actions/key_shortcuts.py', 'refresh/refresh.py']
        self.assertEqual(self.run_tests(runner, names), [self.CLASSIC + name for name in names])
        self.assertEqual(len(self.pools), 2)
        self.assertParallelPool(self.pools[0], workers=4)
        self.assertEqual(self.pools[0].tasks, [
            ('element_send_keys/send_keys.py', 'serial'),
            ('perform_actions/key_shortcuts.py', 'serial'),
            ('back/back.py', None),
            ('navigate_to/navigate.py', None),
            ('refresh/refresh.py', None),
        ])
        # Then, with nothing else running.
        self.assertAlonePool(self.pools[1])
        self.assertEqual(self.pools[1].tasks, [
            ('element_send_keys/scroll_into_view.py', None),
            ('fullscreen_window/fullscreen.py', None),
        ])
        self.assertIn('Running 5 test files in 4 workers, 2 of them one at a time, then 2 alone\n', self.log)
        self.assertNotIn('ran again', self.log)

    def test_no_serial_tests(self):
        # Without tests for it, there's no worker with the group.
        runner = self.runner(child_processes=4)
        self.run_tests(runner, ['back/back.py', 'fullscreen_window/fullscreen.py', 'navigate_to/navigate.py'])
        self.assertEqual(len(self.pools), 2)
        self.assertParallelPool(self.pools[0], workers=2, groups=[])

    def test_only_serial_tests(self):
        # They'd all run in one worker anyway.
        runner = self.runner(child_processes=4)
        names = ['element_send_keys/send_keys.py', 'perform_actions/key_shortcuts.py']
        self.run_tests(runner, names)
        self.assertEqual(len(self.pools), 1)
        self.assertAlonePool(self.pools[0])
        self.assertEqual(self.pools[0].tasks, [(name, None) for name in names])

    def test_test_given_twice(self):
        runner = self.runner(child_processes=4)
        self.assertEqual(self.run_tests(runner, ['back/back.py', 'refresh/refresh.py', 'back/back.py']), [self.CLASSIC + 'back/back.py', self.CLASSIC + 'refresh/refresh.py'])
        self.assertEqual(self.pools[0].tasks, [('back/back.py', None), ('refresh/refresh.py', None)])

    def test_no_alone_tests(self):
        runner = self.runner(child_processes=4)
        self.run_tests(runner, ['back/back.py', 'perform_actions/key_shortcuts.py'])
        self.assertEqual(len(self.pools), 1)
        self.assertParallelPool(self.pools[0], workers=2)

    def test_moved(self):
        runner = self.runner(child_processes=2, commands={
            'back/back.py': 'Fullscreen Window',
            'navigate_to/navigate.py': 'Maximize Window',
            # It runs one at a time, but alone is what it needs.
            'perform_actions/key_shortcuts.py': 'browser.setClientWindowState to maximized',
        })
        names = ['back/back.py', 'close_window/close.py', 'navigate_to/navigate.py', 'perform_actions/key_shortcuts.py', 'refresh/refresh.py']
        self.assertEqual(self.run_tests(runner, names), [self.CLASSIC + name for name in names])
        self.assertEqual(len(self.pools), 2)
        self.assertEqual(self.pools[0].tasks, [
            ('perform_actions/key_shortcuts.py', 'serial'),
            ('back/back.py', None),
            ('close_window/close.py', None),
            ('navigate_to/navigate.py', None),
            ('refresh/refresh.py', None),
        ])
        # In the order that they were given.
        self.assertAlonePool(self.pools[1])
        self.assertEqual(self.pools[1].tasks, [
            ('back/back.py', None),
            ('navigate_to/navigate.py', None),
            ('perform_actions/key_shortcuts.py', None),
        ])
        self.assertEqual(runner.results()[0].subtest_results, [('back.py::test_one', 'PASS', None, None)])
        self.assertIn('Running 3 test files alone\n', self.log)
        self.assertIn('%sback/back.py sent Fullscreen Window, so it will run again alone\n' % self.CLASSIC, self.log)

        # The stopped runs count too.
        self.assertIn('Ran 5 test files in ', self.log)
        self.assertIn('  webdriver/0 spent 1.0 s in test files, 1.0 s in ones that ran one at a time\n', self.log)
        self.assertIn('  webdriver/1 spent 6.0 s in test files\n', self.log)
        self.assertIn('  alone/0 spent 6.0 s in test files\n', self.log)
        self.assertLess(self.log.index('  webdriver/1 '), self.log.index('  alone/0 '))
        self.assertIn('    3.0 s %sback/back.py\n' % self.CLASSIC, self.log)
        self.assertEqual(runner.results()[0].duration, 3)
        self.assertIn('Launched the browser 13 times, taking 6.5 s in total, 0.50 s on average\n', self.log)

        # By test.
        self.assertIn('These test files ran again alone after they were stopped. Add them to the [alone] section of WebDriverTests/SerialTests.txt, so that they run alone from the start:\n'
                      '  {0}back/back.py (Fullscreen Window)\n'
                      '  {0}navigate_to/navigate.py (Maximize Window)\n'
                      '  {0}perform_actions/key_shortcuts.py (browser.setClientWindowState to maximized)\n'.format(self.CLASSIC), self.log)

    def test_one_worker(self):
        # Everything runs alone, in order, as before there were workers.
        runner = self.runner(child_processes=1, commands={'back/back.py': 'Fullscreen Window'})
        names = ['back/back.py', 'fullscreen_window/fullscreen.py', 'navigate_to/navigate.py', 'perform_actions/key_shortcuts.py']
        self.assertEqual(self.run_tests(runner, names), [self.CLASSIC + name for name in names])
        self.assertEqual(len(self.pools), 1)
        self.assertAlonePool(self.pools[0])
        self.assertEqual(self.pools[0].tasks, [(name, None) for name in names])
        self.assertNotIn('ran again', self.log)

    def test_one_test(self):
        runner = self.runner(child_processes=4)
        self.run_tests(runner, ['perform_actions/key_shortcuts.py'])
        self.assertEqual(len(self.pools), 1)
        self.assertAlonePool(self.pools[0])
        self.assertEqual(self.pools[0].tasks, [('perform_actions/key_shortcuts.py', None)])

    def worker(self, harness_result=('OK', None), test_results=[]):
        worker = webdriver_test_runner_w3c._Worker.__new__(webdriver_test_runner_w3c._Worker)
        worker._executor = mock.Mock(**{'run.return_value': (harness_result, test_results), 'launches.return_value': (0, 0)})
        worker._previous_file_failed = False
        worker._restart_count = 0
        worker._restart_seconds = 0
        return worker

    def test_worker_restarts_after_a_failure(self):
        worker = self.worker(test_results=[('a.py::test_one', 'FAIL', None, None)])
        worker.run('a.py')
        worker._executor.run.return_value = (('OK', None), [])
        worker.run('b.py')
        worker.run('c.py')
        self.assertEqual(worker._executor.setup.call_count, 1)

    def test_worker_after_a_stopped_test(self):
        # The test process restarted the driver already, even if a subtest failed before.
        worker = self.worker(harness_result=('SERIAL', 'Fullscreen Window'), test_results=[('a.py::test_one', 'FAIL', None, None)])
        worker.run('a.py')
        worker.run('b.py')
        self.assertEqual(worker._executor.setup.call_count, 0)

    def test_worker_whose_restart_fails(self):
        # The test file gets an error, instead of the whole run ending, and the next one tries again.
        worker = self.worker()
        worker._previous_file_failed = True
        worker._executor.setup.side_effect = OSError('No port')
        test, harness_result, test_results = worker.run('b.py')[:3]
        self.assertEqual((test, harness_result[0], test_results), ('b.py', 'ERROR', []))
        self.assertIn('Restarting the driver failed', harness_result[1])
        self.assertIn('No port', harness_result[1])
        worker._executor.setup.side_effect = None
        self.assertEqual(worker.run('c.py')[1], ('OK', None))
        self.assertEqual(worker._executor.setup.call_count, 2)

    def test_worker_whose_teardown_fails(self):
        # The failure is logged: if the teardown raised, TaskPool's main process would wait for the worker forever.
        worker = self.worker()
        worker._display_driver = None
        worker._executor.teardown.side_effect = OSError('No such process')
        webdriver_test_runner_w3c._Worker.instance = worker
        with OutputCapture(level=logging.INFO) as captured:
            webdriver_test_runner_w3c._Worker.teardown()
        self.assertIn('failed to stop its driver', captured.root.log.getvalue())
        self.assertIn('No such process', captured.root.log.getvalue())
        self.assertIsNone(webdriver_test_runner_w3c._Worker.instance)

    def test_default_child_processes(self):
        # MockExecutive has 2 CPUs.
        self.assertEqual(self.runner().child_processes(), 1)
        self.assertEqual(self.runner(child_processes=3).child_processes(), 3)

        def default_child_processes(cpu_count, memory_gb, virtual_machine=False):
            port = MockHost().port_factory.get('mac', MockOptions())
            with mock.patch.object(port.host.executive, 'cpu_count', return_value=cpu_count), \
                    mock.patch.object(port.host.executive, 'run_command', return_value='1\n' if virtual_machine else '0\n'), \
                    mock.patch.object(port.host.platform, 'total_bytes_memory', return_value=memory_gb * 1024 ** 3):
                return create_driver(port).default_child_processes()

        self.assertEqual(default_child_processes(cpu_count=10, memory_gb=64), 5)
        self.assertEqual(default_child_processes(cpu_count=24, memory_gb=64), 8)
        self.assertEqual(default_child_processes(cpu_count=12, memory_gb=16), 4)
        self.assertEqual(default_child_processes(cpu_count=8, memory_gb=8), 1)
        self.assertEqual(default_child_processes(cpu_count=12, memory_gb=64, virtual_machine=True), 1)

    def test_server_address_can_be_sent_to_workers(self):
        server = mock.Mock(**{'host.return_value': 'localhost', 'http_port.return_value': 8800, 'https_port.return_value': 8443,
                              'document_root.return_value': '/root', 'cacert_pem_file.return_value': '/certs/cacert.pem'})
        address = pickle.loads(pickle.dumps(WebDriverW3CWebServerAddress(server)))
        self.assertEqual((address.host(), address.http_port(), address.https_port(), address.document_root(), address.cacert_pem_file()),
                         ('localhost', 8800, 8443, '/root', '/certs/cacert.pem'))
