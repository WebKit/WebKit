# Copyright (C) 2026 Apple Inc. All rights reserved.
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

"""Unit tests for runner.py."""

import importlib.machinery
import importlib.util
import os
import unittest
from unittest.mock import MagicMock, patch

from webkitpy.api_tests.runner import EarlyExitException, Runner, _Worker, report_result, run_background_load, run_parallel_safety_iterations, run_shard, suite_name
from webkitpy.common.program_status import ProgramStatus
from webkitpy.common.program_status_mock import TTYStringIO, encoded


class FakeDevice(object):
    def __init__(self, udid):
        self.udid = udid


def _port_with_devices(devices):
    port = MagicMock(port_name='ios-simulator')
    port.get_option.return_value = None
    port.DEVICE_MANAGER.INITIALIZED_DEVICES = devices
    port.target_host.side_effect = lambda worker_number: devices[worker_number]
    return port


class RunnerTest(unittest.TestCase):
    def test_is_disabled_test_detects_disabled_method(self):
        self.assertTrue(Runner._is_disabled_test(
            "TestWebKitAPI.SiteIsolation.DISABLED_PostMessageWithMessagePorts"))

    def test_is_disabled_test_allows_enabled_test(self):
        self.assertFalse(Runner._is_disabled_test(
            "TestWebKitAPI.SiteIsolation.LoadingCallbacksAndPostMessage"))

    def test_is_disabled_test_allows_swift_test(self):
        self.assertFalse(Runner._is_disabled_test('TestWebKitAPI.SwiftSuite/works()'))

    def test_suite_name(self):
        self.assertEqual(suite_name('TestWebKitAPI.WebKit.A'), 'TestWebKitAPI.WebKit')
        self.assertEqual(suite_name('TestWTF.WTF_Int128IntegerConversionTest/0.Basic'), 'TestWTF.WTF_Int128IntegerConversionTest/0')
        self.assertEqual(suite_name('TestIPC.ConnectionTest/ConnectionRunLoopTest.SendAsync/ClientIsA'), 'TestIPC.ConnectionTest/ConnectionRunLoopTest')
        self.assertEqual(suite_name('TestWebKitAPI.SwiftSuite/works()'), 'TestWebKitAPI.SwiftSuite')
        self.assertEqual(suite_name('TestWebKitAPI.SwiftSuite/works(inset:expectHit:)'), 'TestWebKitAPI.SwiftSuite')
        self.assertEqual(suite_name('TestWebKitAPI.Outer/Inner/works()'), 'TestWebKitAPI.Outer/Inner')

    def test_shard_tests_groups_tests_by_suite(self):
        tests = [
            'TestIPC.ConnectionTest/ConnectionRunLoopTest.SendAsync/ClientIsA',
            'TestIPC.ConnectionTest/ConnectionRunLoopTest.SendAsync/ServerIsA',
            'TestWebKitAPI.Outer/Inner/works()',
            'TestWebKitAPI.Outer/works()',
            'TestWebKitAPI.SwiftSuite/works()',
            'TestWebKitAPI.SwiftSuite/works(argument:)',
            'TestWebKitAPI.OtherSwiftSuite/works()',
            'TestWebKitAPI.WebKit.A',
        ]
        self.assertEqual(Runner._shard_tests(tests, False), {
            'TestIPC.ConnectionTest/ConnectionRunLoopTest': tests[0:2],
            'TestWebKitAPI.Outer/Inner': ['TestWebKitAPI.Outer/Inner/works()'],
            'TestWebKitAPI.Outer': ['TestWebKitAPI.Outer/works()'],
            'TestWebKitAPI.SwiftSuite': tests[4:6],
            'TestWebKitAPI.OtherSwiftSuite': ['TestWebKitAPI.OtherSwiftSuite/works()'],
            'TestWebKitAPI.WebKit': ['TestWebKitAPI.WebKit.A'],
        })

    def test_chunk_shards_splits_large_shards(self):
        shards = {
            'TestWebKitAPI.Big': [f'TestWebKitAPI.Big.Test{index}' for index in range(5)],
            'TestWebKitAPI.Small': ['TestWebKitAPI.Small.Only'],
        }
        self.assertEqual(Runner._chunk_shards(shards, 2), [
            ('TestWebKitAPI.Big', ['TestWebKitAPI.Big.Test0', 'TestWebKitAPI.Big.Test1']),
            ('TestWebKitAPI.Big', ['TestWebKitAPI.Big.Test2', 'TestWebKitAPI.Big.Test3']),
            ('TestWebKitAPI.Big', ['TestWebKitAPI.Big.Test4']),
            ('TestWebKitAPI.Small', ['TestWebKitAPI.Small.Only']),
        ])

    def test_background_chunks_cover_every_test_in_a_shuffled_order(self):
        background = [f'TestWebKitAPI.Suite{suite}.Test{index}' for suite in range(10) for index in range(3)]
        chunks = Runner._parallel_safety_background_chunks(background, ['TestWebKitAPI.New.Test'])
        self.assertEqual(sorted(test for _, tests in chunks for test in tests), sorted(background))
        self.assertNotEqual([name for name, _ in chunks], sorted(name for name, _ in chunks))

    def test_background_chunk_order_depends_only_on_the_checked_tests(self):
        background = [f'TestWebKitAPI.Suite{suite}.Test' for suite in range(10)]
        first = Runner._parallel_safety_background_chunks(background, ['TestWebKitAPI.New.A'])
        self.assertEqual(Runner._parallel_safety_background_chunks(background, ['TestWebKitAPI.New.A']), first)
        self.assertNotEqual(Runner._parallel_safety_background_chunks(background, ['TestWebKitAPI.New.B']), first)


class RunnerRunTest(unittest.TestCase):
    PARALLEL = [
        'TestWebKitAPI.SiteIsolation.Target',
        'TestWebKitAPI.SiteIsolation.Other',
        'TestWebKitAPI.WebKit.A',
        'TestWebKitAPI.WebKit.B',
    ]
    BLOCKLISTED = ['TestWebKitAPI.System.Target']

    def setUp(self):
        self._saved_instance = Runner.instance
        Runner.instance = None

    def tearDown(self):
        Runner.instance = self._saved_instance

    def _run(self, parallel_safety_tests, num_workers=6, iterations=3, parallel=None, groups=None):
        options = dict(test_parallel_safety=parallel_safety_tests, parallel_safety_iterations=iterations, fully_parallel=False)
        port = MagicMock()
        port.get_option.side_effect = lambda name: options.get(name)
        parallel = parallel or self.PARALLEL
        port.filter_api_tests_by_blocklist.return_value = (parallel, self.BLOCKLISTED)
        port.sharding_groups.return_value = {group: None for group in (groups or {}).values()}
        port.group_for_shard.side_effect = lambda shard, suite=None: (groups or {}).get(shard)
        with patch('webkitpy.api_tests.runner.TaskPool') as task_pool:
            Runner(port, MagicMock()).run(parallel + self.BLOCKLISTED, num_workers)
        return task_pool

    @staticmethod
    def _calls(task_pool, function):
        return [call for call in task_pool.return_value.__enter__.return_value.do.call_args_list if call.args[0] is function]

    def test_parallel_safety_runs_each_checked_test_in_one_task_and_leaves_their_suites_out_of_the_background(self):
        task_pool = self._run(['TestWebKitAPI.SiteIsolation.Target', 'TestWebKitAPI.System.Target'])

        self.assertEqual(task_pool.call_count, 1)
        checked_calls = self._calls(task_pool, run_parallel_safety_iterations)
        self.assertEqual([call.args[1:] for call in checked_calls], [('TestWebKitAPI.SiteIsolation.Target', 3), ('TestWebKitAPI.System.Target', 3)])
        self.assertFalse(any(call.kwargs.get('repeat') for call in checked_calls))

        background_calls = self._calls(task_pool, run_background_load)
        self.assertTrue(all(call.kwargs['repeat'] for call in background_calls))
        self.assertEqual(sorted(call.kwargs['group'] for call in background_calls), sorted(task_pool.call_args.kwargs['mutually_exclusive_groups']))
        background_tests = sorted(test for call in background_calls for _, tests in call.args[1] for test in tests)
        self.assertEqual(background_tests, ['TestWebKitAPI.WebKit.A', 'TestWebKitAPI.WebKit.B'])
        self.assertEqual(task_pool.call_args.kwargs['workers'], 2 + len(background_calls))

    def test_parallel_safety_leaves_only_the_checked_swift_suite_out_of_the_background(self):
        self.PARALLEL = [
            'TestWebKitAPI.SwiftSuite/target()',
            'TestWebKitAPI.SwiftSuite/other()',
            'TestWebKitAPI.OtherSwiftSuite/works()',
            'TestWebKitAPI.WebKit.A',
        ]
        task_pool = self._run(['TestWebKitAPI.SwiftSuite/target()'])

        background_tests = sorted(test for call in self._calls(task_pool, run_background_load) for _, tests in call.args[1] for test in tests)
        self.assertEqual(background_tests, ['TestWebKitAPI.OtherSwiftSuite/works()', 'TestWebKitAPI.WebKit.A'])

    def test_parallel_safety_checks_a_blocklisted_test(self):
        task_pool = self._run(['TestWebKitAPI.System.Target'], iterations=1)

        self.assertEqual([call.args[1:] for call in self._calls(task_pool, run_parallel_safety_iterations)], [('TestWebKitAPI.System.Target', 1)])
        background_tests = sorted(test for call in self._calls(task_pool, run_background_load) for _, tests in call.args[1] for test in tests)
        self.assertEqual(background_tests, sorted(self.PARALLEL))
        self.assertEqual(self._calls(task_pool, run_shard), [])

    def test_parallel_safety_skips_unavailable_tests(self):
        task_pool = self._run(['TestWebKitAPI.SiteIsolation.Unavailable'])
        self.assertEqual(task_pool.call_count, 0)

    def test_parallel_safety_never_uses_more_workers_than_requested(self):
        task_pool = self._run(['TestWebKitAPI.SiteIsolation.Target'], num_workers=1)

        self.assertEqual(task_pool.call_args.kwargs['workers'], 1)
        self.assertEqual(task_pool.call_args.kwargs['mutually_exclusive_groups'], [])
        self.assertEqual([call.args[1:] for call in self._calls(task_pool, run_parallel_safety_iterations)], [('TestWebKitAPI.SiteIsolation.Target', 3)])
        self.assertEqual(self._calls(task_pool, run_background_load), [])

    def test_parallel_safety_with_two_workers_runs_background_on_one(self):
        task_pool = self._run(['TestWebKitAPI.SiteIsolation.Target'], num_workers=2)

        self.assertEqual(task_pool.call_args.kwargs['workers'], 2)
        self.assertEqual(len(self._calls(task_pool, run_background_load)), 1)

    def test_without_parallel_safety_runs_the_largest_shards_first_then_the_system_shard(self):
        task_pool = self._run(None, parallel=['TestWebKitAPI.SiteIsolation.Target', 'TestWebKitAPI.WebKit.A', 'TestWebKitAPI.WebKit.B'])

        self.assertEqual(task_pool.call_count, 2)
        self.assertEqual([call.kwargs['workers'] for call in task_pool.call_args_list], [2, 1])
        shard_names = [call.args[1] for call in self._calls(task_pool, run_shard)]
        self.assertEqual(shard_names, ['TestWebKitAPI.WebKit', 'TestWebKitAPI.SiteIsolation', 'TestWebKitAPI.System'])
        self.assertEqual(self._calls(task_pool, run_background_load), [])

    def test_without_parallel_safety_dispatches_grouped_shards_first(self):
        parallel = [
            'TestWebKitAPI.SiteIsolation.Target',
            'TestWebKitAPI.MediaLoading.A',
            'TestWebKitAPI.WebKit.A',
            'TestWebKitAPI.WebAudio.A',
        ]
        task_pool = self._run(None, parallel=parallel, groups={'TestWebKitAPI.MediaLoading': 'media', 'TestWebKitAPI.WebAudio': 'media'})

        self.assertEqual(task_pool.call_args_list[0].kwargs['mutually_exclusive_groups'], ['media'])
        self.assertEqual(
            [(call.args[1], call.kwargs.get('group')) for call in self._calls(task_pool, run_shard)],
            [
                ('TestWebKitAPI.MediaLoading', 'media'),
                ('TestWebKitAPI.WebAudio', 'media'),
                ('TestWebKitAPI.SiteIsolation', None),
                ('TestWebKitAPI.WebKit', None),
                ('TestWebKitAPI.System', None),
            ],
        )

    def test_without_parallel_safety_never_sends_the_system_group_to_the_pool(self):
        task_pool = self._run(None, groups={'TestWebKitAPI.WebKit': 'system'})

        self.assertEqual(task_pool.call_args_list[0].kwargs['mutually_exclusive_groups'], [])
        self.assertTrue(all('group' not in call.kwargs for call in self._calls(task_pool, run_shard)))


class ReportResultEarlyExitTest(unittest.TestCase):
    def setUp(self):
        self._saved_instance = Runner.instance
        fake = MagicMock()
        fake.port.get_option.return_value = False
        fake.results = {}
        fake.exit_after_n_failures = None
        fake._failure_count = 0
        Runner.instance = fake
        self.fake = fake

    def tearDown(self):
        Runner.instance = self._saved_instance

    def _fail(self, name):
        report_result('worker', name, Runner.STATUS_FAILED, output='err', elapsed=0.1)

    def test_no_early_exit_when_disabled(self):
        self.fake.exit_after_n_failures = None
        for i in range(20):
            self._fail(f'T{i}')
        self.assertEqual(self.fake._failure_count, 20)

    def test_raises_when_threshold_reached(self):
        self.fake.exit_after_n_failures = 3
        self._fail('T1')
        self._fail('T2')
        with self.assertRaises(EarlyExitException) as ctx:
            self._fail('T3')
        self.assertEqual(ctx.exception.failure_count, 3)
        self.assertEqual(self.fake._failure_count, 3)

    def test_crash_and_timeout_count_as_failures(self):
        self.fake.exit_after_n_failures = 3
        report_result('w', 'T1', Runner.STATUS_CRASHED, output='c', elapsed=0.1)
        report_result('w', 'T2', Runner.STATUS_TIMEOUT, output='t', elapsed=0.1)
        with self.assertRaises(EarlyExitException):
            report_result('w', 'T3', Runner.STATUS_FAILED, output='f', elapsed=0.1)

    def test_pass_and_disabled_do_not_count(self):
        self.fake.exit_after_n_failures = 2
        report_result('w', 'P1', Runner.STATUS_PASSED, output='', elapsed=0.1)
        report_result('w', 'D1', Runner.STATUS_DISABLED, output='', elapsed=0.1)
        report_result('w', 'P2', Runner.STATUS_PASSED, output='', elapsed=0.1)
        self.assertEqual(self.fake._failure_count, 0)


class ReportResultTest(unittest.TestCase):
    def setUp(self):
        self._saved_instance = Runner.instance
        Runner.instance = Runner(MagicMock(), MagicMock())

    def tearDown(self):
        Runner.instance = self._saved_instance

    def test_keeps_the_worst_result_and_every_status(self):
        for status in [Runner.STATUS_FAILED, Runner.STATUS_TIMEOUT, Runner.STATUS_PASSED]:
            report_result('worker', 'TestWebKitAPI.Suite.Test', status, output='', elapsed=0.1)
        self.assertEqual(Runner.STATUS_TIMEOUT, Runner.instance.results['TestWebKitAPI.Suite.Test'][0])
        self.assertEqual([Runner.STATUS_FAILED, Runner.STATUS_TIMEOUT, Runner.STATUS_PASSED], Runner.instance.observed_statuses['TestWebKitAPI.Suite.Test'])


class ProgramStatusTest(unittest.TestCase):
    def _runner(self, test_parallel_safety=False):
        port = MagicMock()
        port.get_option.side_effect = lambda name: test_parallel_safety if name == 'test_parallel_safety' else None
        stream = TTYStringIO()
        return Runner(port, MagicMock(), status=ProgramStatus(stream, 'run-api-tests')), stream

    def test_reports_progress_as_tests_finish(self):
        runner, stream = self._runner()
        runner.begin_tests(4)
        runner.test_finished()
        runner.test_finished()
        self.assertEqual(stream.program_status_reports(), [
            'state=working:progress=0:app=run-api-tests',
            'state=working:progress=25:app=run-api-tests',
            'state=working:progress=50:app=run-api-tests',
        ])

    def test_reports_failures_so_far(self):
        runner, stream = self._runner()
        saved_instance, Runner.instance = Runner.instance, runner
        self.addCleanup(setattr, Runner, 'instance', saved_instance)
        runner.begin_tests(4)
        report_result('worker', 'TestWTF.Suite.Test', Runner.STATUS_FAILED, output='err', elapsed=0.1)
        self.assertEqual(stream.program_status_reports(), [
            'state=working:progress=0:app=run-api-tests',
            'state=working:progress=25:app=run-api-tests:msg=' + encoded('1 failure'),
        ])

    def test_restarts_progress_for_each_iteration(self):
        runner, stream = self._runner()
        runner.begin_tests(1)
        runner.test_finished()
        runner.begin_tests(1)
        self.assertEqual(stream.program_status_reports()[-2:], [
            'state=working:progress=100:app=run-api-tests',
            'state=working:progress=0:app=run-api-tests',
        ])

    def test_progress_is_indeterminate_in_test_parallel_safety_mode(self):
        runner, stream = self._runner(test_parallel_safety=True)
        runner.begin_tests(2)
        runner.test_finished()
        self.assertEqual(stream.program_status_reports(), ['state=working:app=run-api-tests'])


class CommandForPortTest(unittest.TestCase):

    def test_each_worker_spawns_on_its_own_device(self):
        port = _port_with_devices([FakeDevice('udid-0'), FakeDevice('udid-1')])
        self.assertEqual(
            Runner.command_for_port(port, ['TestWTF'], worker_number=1),
            ['/usr/bin/xcrun', 'simctl', 'spawn', 'udid-1', 'TestWTF'])

    def test_work_outside_a_worker_uses_the_first_device(self):
        port = _port_with_devices([FakeDevice('udid-0'), FakeDevice('udid-1')])
        self.assertEqual(
            Runner.command_for_port(port, ['TestWTF']),
            ['/usr/bin/xcrun', 'simctl', 'spawn', 'udid-0', 'TestWTF'])


class BatchPolicyTest(unittest.TestCase):
    def test_unit_binaries_batch_by_default(self):
        for binary in ('TestWTF', 'TestWGSL', 'TestIPC'):
            with self.subTest(binary=binary):
                self.assertTrue(Runner._should_batch_shard(binary, ['Suite.A', 'Suite.B'], run_singly=None))

    def test_test_webkit_api_runs_singly_by_default(self):
        self.assertFalse(Runner._should_batch_shard('TestWebKitAPI', ['Suite.A', 'Suite.B'], run_singly=None))
        self.assertFalse(Runner._should_batch_shard('TestWebCore', ['Suite.A', 'Suite.B'], run_singly=None))

    def test_death_test_shards_run_singly_by_default(self):
        self.assertFalse(Runner._should_batch_shard('TestWTF', ['WTF_VectorBorrowDeathTest.A', 'WTF_VectorBorrowDeathTest.B'], run_singly=None))
        self.assertFalse(Runner._should_batch_shard('TestWTF', ['WTF_DataMutex.TakingTheMutex', 'WTF_DataMutex.DoubleLockDeathTest'], run_singly=None))

    def test_is_death_test_matches_suite_or_method_names(self):
        names = (
            'TestWTF.WTF_DataMutex.RunUnlockedIllegalAccessDeathTest',
            'TestWTF.WTF_DataMutex.DoubleLockDeathTest',
            'TestWTF.WTF_RefCountedWithInlineWeakPtrDeathTest.RefEscapesDuringDestruction',
            'TestWTF.WTF_BitSetDeathTest.SetEachNthBitZero',
        )
        for name in names:
            with self.subTest(name=name):
                self.assertTrue(Runner._is_death_test(name))

    def test_non_death_tests_in_files_with_death_tests_still_batch(self):
        # These tests live next to ASSERT_DEATH tests, but do not call it themselves.
        names = (
            'TestWTF.WTF_DataMutex.TakingTheMutex',
            'TestWTF.WTF_RefCountedWithInlineWeakPtr.TransientRefDuringDestruction',
        )
        for name in names:
            with self.subTest(name=name):
                self.assertFalse(Runner._is_death_test(name))
        self.assertTrue(Runner._should_batch_shard('TestWTF', ['WTF_DataMutex.TakingTheMutex', 'WTF_DataMutex.OtherTest'], run_singly=None))

    def test_shard_with_one_death_test_runs_singly(self):
        self.assertFalse(Runner._should_batch_shard(
            'TestWTF', ['WTF_RefCountedWithInlineWeakPtr.TransientRefDuringDestruction', 'WTF_RefCountedWithInlineWeakPtrDeathTest.RefEscapesDuringDestruction'], run_singly=None))

    def test_blocklisted_shards_run_singly_by_default(self):
        self.assertFalse(Runner._should_batch_shard('TestWTF', ['WTF_RunLoopCocoa.NoLostWakeUps', 'WTF_RunLoopCocoa.NotRunInPrivateMode'], run_singly=None, is_blocklisted=True))
        self.assertFalse(Runner._should_batch_shard('TestIPC', ['IPCEventTests.A', 'IPCEventTests.B'], run_singly=None, is_blocklisted=True))

    def test_single_test_shard_does_not_batch(self):
        self.assertFalse(Runner._should_batch_shard('TestWTF', ['Suite.Only'], run_singly=None))
        self.assertFalse(Runner._should_batch_shard('TestWebKitAPI', ['Suite.Only'], run_singly=False))

    def test_explicit_run_singly_forces_single_test_execution(self):
        for binary in ('TestWTF', 'TestWGSL', 'TestIPC', 'TestWebKitAPI'):
            with self.subTest(binary=binary):
                self.assertFalse(Runner._should_batch_shard(binary, ['Suite.A', 'Suite.B'], run_singly=True))

    def test_explicit_no_run_singly_batches_all_shards(self):
        self.assertTrue(Runner._should_batch_shard('TestWebKitAPI', ['SwiftSuite/a()', 'SwiftSuite/b()'], run_singly=False))
        self.assertTrue(Runner._should_batch_shard('TestWTF', ['WTF_VectorBorrowDeathTest.A', 'WTF_VectorBorrowDeathTest.B'], run_singly=False))
        self.assertTrue(Runner._should_batch_shard('TestIPC', ['IPCEventTests.A', 'IPCEventTests.B'], run_singly=False, is_blocklisted=True))

    def test_system_shard_pool_marks_workers_blocklisted_and_retry_forces_singly(self):
        saved_instance = Runner.instance
        Runner.instance = None
        self.addCleanup(setattr, Runner, 'instance', saved_instance)

        port = MagicMock()
        port.get_option.return_value = None
        port.filter_api_tests_by_blocklist.return_value = (
            ['TestWTF.Suite.A', 'TestWTF.Suite.B'],
            ['TestWTF.Blocklisted.A', 'TestWTF.Blocklisted.B'],
        )
        port.sharding_groups.return_value = {}
        port.group_for_shard.return_value = None

        with patch('webkitpy.api_tests.runner.TaskPool') as task_pool:
            Runner(port, MagicMock()).run(['TestWTF.Suite.A', 'TestWTF.Suite.B', 'TestWTF.Blocklisted.A', 'TestWTF.Blocklisted.B'], 2)
        self.assertFalse(task_pool.call_args_list[0].kwargs['setupkwargs'].get('is_blocklisted', False))
        self.assertFalse(task_pool.call_args_list[0].kwargs['setupkwargs']['force_run_singly'])
        self.assertTrue(task_pool.call_args_list[1].kwargs['setupkwargs']['is_blocklisted'])

        with patch('webkitpy.api_tests.runner.TaskPool') as task_pool:
            Runner(port, MagicMock(), run_singly=True).run(['TestWTF.Suite.A', 'TestWTF.Suite.B'], 1)
        self.assertTrue(task_pool.call_args_list[0].kwargs['setupkwargs']['force_run_singly'])


class _FakeServerProcess(object):
    def __init__(self, stdout_lines=None, stderr_lines=None, buffered_stdout=b'', final_stdout=b'', timed_out=False, crashed=False):
        self._stdout_lines = list(stdout_lines or [])
        self._stderr_lines = list(stderr_lines or [])
        self._buffered_stdout = buffered_stdout
        self._final_stdout = final_stdout
        self.timed_out = timed_out
        self._crashed = crashed
        self._stopped = False

    def start(self):
        pass

    def read_stdout_line(self, deadline):
        if self._stdout_lines:
            return self._stdout_lines.pop(0)
        return None

    def read_either_stdout_or_stderr_line(self, deadline):
        if self._stdout_lines:
            return self._stdout_lines.pop(0), None
        if self._stderr_lines:
            return None, self._stderr_lines.pop(0)
        return None, None

    def has_crashed(self):
        return self._crashed

    def pop_all_buffered_stdout(self):
        out = self._buffered_stdout
        self._buffered_stdout = b''
        return out

    def pop_all_buffered_stderr(self):
        return b''

    def stop(self):
        if self._stopped:
            return (None, None)
        self._stopped = True
        return (self._final_stdout, b'')


class WorkerBatchExecutionTest(unittest.TestCase):
    def _make_port(self, run_singly=None, force=False, timeout=30):
        options = dict(run_singly=run_singly, force=force, timeout=timeout)
        port = MagicMock(port_name='mac')
        port.DEVICE_MANAGER = None
        port.host.platform.is_win.return_value = False
        port.get_option.side_effect = lambda name: options.get(name)
        port.path_to_api_test.side_effect = lambda binary: f'/build/{binary}'
        port.environment_for_api_tests.return_value = {}
        return port

    def _run_worker(self, port, name, tests, process_factory, log_limit=250, force_run_singly=False, is_blocklisted=False):
        commands = []
        reported = []

        def fake_server_process(p, binary_name, cmd, env=None, treat_no_data_as_crash=False):
            commands.append((cmd, treat_no_data_as_crash))
            return process_factory(cmd)

        fake_queue = MagicMock()
        fake_queue.send.side_effect = lambda task: reported.append((task.args[1], task.args[2], task.args[3]))

        with patch('webkitpy.api_tests.runner.ServerProcess', side_effect=fake_server_process), \
             patch('webkitpy.api_tests.runner.TaskPool') as task_pool:
            task_pool.Process.name = 'worker/0'
            task_pool.Process.queue = fake_queue
            task_pool.Task.side_effect = lambda fn, target, *args, **kwargs: MagicMock(args=args, kwargs=kwargs)
            worker = _Worker(port, log_limit=log_limit, force_run_singly=force_run_singly, is_blocklisted=is_blocklisted)
            worker.run(name, *tests)

        return commands, reported

    @staticmethod
    def _filters_from_cmd(cmd):
        return [cmd[i + 1] for i in range(len(cmd) - 1) if cmd[i] == '--filter']

    def test_unit_binaries_batch_by_default_with_repeated_filters(self):
        for binary in ('TestWTF', 'TestWGSL', 'TestIPC'):
            with self.subTest(binary=binary):
                port = self._make_port(run_singly=None)
                tests = [f'{binary}.Suite.A', f'{binary}.Suite.B', f'{binary}.Suite.C']
                commands, reported = self._run_worker(
                    port, f'{binary}.Suite', tests,
                    lambda cmd: _FakeServerProcess(stdout_lines=[
                        b'**PASS** Suite.A\n',
                        b'**PASS** Suite.B\n',
                        b'**PASS** Suite.C\n',
                    ]),
                )
                self.assertEqual(len(commands), 1)
                cmd, treat_no_data_as_crash = commands[0]
                self.assertTrue(treat_no_data_as_crash)
                self.assertEqual(cmd, [f'/build/{binary}', '--filter', 'Suite.A', '--filter', 'Suite.B', '--filter', 'Suite.C'])
                self.assertEqual(reported, [
                    (f'{binary}.Suite.A', Runner.STATUS_PASSED, ''),
                    (f'{binary}.Suite.B', Runner.STATUS_PASSED, ''),
                    (f'{binary}.Suite.C', Runner.STATUS_PASSED, ''),
                ])

    def test_large_batchable_shard_is_chunked(self):
        port = self._make_port(run_singly=None)
        tests = [f'TestWTF.Big.T{i}' for i in range(7)]

        def factory(cmd):
            filters = self._filters_from_cmd(cmd)
            return _FakeServerProcess(stdout_lines=[f'**PASS** {test}\n'.encode() for test in filters])

        with patch.object(Runner, 'MAX_BATCH_SIZE', 3):
            commands, reported = self._run_worker(port, 'TestWTF.Big', tests, factory)

        self.assertEqual([self._filters_from_cmd(cmd) for cmd, _ in commands], [
            ['Big.T0', 'Big.T1', 'Big.T2'],
            ['Big.T3', 'Big.T4', 'Big.T5'],
            ['Big.T6'],
        ])
        self.assertEqual([r[0] for r in reported], tests)
        self.assertTrue(all(r[1] == Runner.STATUS_PASSED for r in reported))

    def test_test_webkit_api_runs_singly_by_default(self):
        port = self._make_port(run_singly=None)
        tests = ['TestWebKitAPI.WebKit.A', 'TestWebKitAPI.WebKit.B']
        commands, reported = self._run_worker(
            port, 'TestWebKitAPI.WebKit', tests,
            lambda cmd: _FakeServerProcess(stdout_lines=[f'**PASS** {self._filters_from_cmd(cmd)[0]}\n'.encode()]),
        )
        self.assertEqual([self._filters_from_cmd(cmd) for cmd, _ in commands], [['WebKit.A'], ['WebKit.B']])
        self.assertEqual(reported, [
            ('TestWebKitAPI.WebKit.A', Runner.STATUS_PASSED, ''),
            ('TestWebKitAPI.WebKit.B', Runner.STATUS_PASSED, ''),
        ])

    def test_explicit_run_singly_forces_single_process_per_test_for_unit_binaries(self):
        port = self._make_port(run_singly=True)
        tests = ['TestWTF.Suite.A', 'TestWTF.Suite.B']
        commands, reported = self._run_worker(
            port, 'TestWTF.Suite', tests,
            lambda cmd: _FakeServerProcess(stdout_lines=[f'**PASS** {self._filters_from_cmd(cmd)[0]}\n'.encode()]),
        )
        self.assertEqual([self._filters_from_cmd(cmd) for cmd, _ in commands], [['Suite.A'], ['Suite.B']])
        self.assertEqual(len(reported), 2)

    def test_force_run_singly_overrides_no_run_singly_for_retries(self):
        port = self._make_port(run_singly=False)
        tests = ['TestWTF.Suite.A', 'TestWTF.Suite.B']
        commands, reported = self._run_worker(
            port, 'TestWTF.Suite', tests,
            lambda cmd: _FakeServerProcess(stdout_lines=[f'**PASS** {self._filters_from_cmd(cmd)[0]}\n'.encode()]),
            force_run_singly=True,
        )
        self.assertEqual([self._filters_from_cmd(cmd) for cmd, _ in commands], [['Suite.A'], ['Suite.B']])
        self.assertEqual(len(reported), 2)

    def test_no_run_singly_batches_swift_tests_with_repeated_filters_and_binary_prefix(self):
        port = self._make_port(run_singly=False)
        tests = [
            'TestWebKitAPI.SwiftSuite/a()',
            'TestWebKitAPI.SwiftSuite/b()',
            'TestWebKitAPI.SwiftSuite/c(arg:)',
        ]
        commands, reported = self._run_worker(
            port, 'TestWebKitAPI.SwiftSuite', tests,
            lambda cmd: _FakeServerProcess(stdout_lines=[
                b'**PASS** TestWebKitAPI.SwiftSuite/a()\n',
                b'**DISABLED** TestWebKitAPI.SwiftSuite/b()\n',
                b'**FAIL** TestWebKitAPI.SwiftSuite/c(arg:)\n',
                b'Expectation failed: x == y\n',
            ], crashed=True),
        )
        self.assertEqual(len(commands), 1)
        self.assertEqual(commands[0][0], [
            '/build/TestWebKitAPI',
            '--filter', 'SwiftSuite/a()',
            '--filter', 'SwiftSuite/b()',
            '--filter', 'SwiftSuite/c(arg:)',
        ])
        self.assertEqual(reported, [
            ('TestWebKitAPI.SwiftSuite/a()', Runner.STATUS_PASSED, ''),
            ('TestWebKitAPI.SwiftSuite/b()', Runner.STATUS_DISABLED, ''),
            ('TestWebKitAPI.SwiftSuite/c(arg:)', Runner.STATUS_FAILED, 'Expectation failed: x == y'),
        ])

    def test_batch_failure_in_middle_and_buffered_fast_exit_preserve_failure_status(self):
        port = self._make_port(run_singly=None)
        tests = ['TestWTF.Suite.A', 'TestWTF.Suite.B', 'TestWTF.Suite.C']
        commands, reported = self._run_worker(
            port, 'TestWTF.Suite', tests,
            lambda cmd: _FakeServerProcess(
                stdout_lines=[],
                buffered_stdout=(
                    b'**PASS** Suite.A\n'
                    b'**FAIL** Suite.B\n'
                    b'Foo.cpp:12\n'
                    b'Expected true\n'
                ),
                final_stdout=b'**PASS** Suite.C\n',
                crashed=True,
            ),
        )
        self.assertEqual(len(commands), 1)
        self.assertEqual(reported, [
            ('TestWTF.Suite.A', Runner.STATUS_PASSED, ''),
            ('TestWTF.Suite.B', Runner.STATUS_FAILED, 'Foo.cpp:12\nExpected true'),
            ('TestWTF.Suite.C', Runner.STATUS_PASSED, ''),
        ])

    def test_failure_end_marker_keeps_next_test_output_out_of_failure(self):
        port = self._make_port(run_singly=None)
        tests = ['TestWTF.Suite.A', 'TestWTF.Suite.B']
        commands, reported = self._run_worker(
            port, 'TestWTF.Suite', tests,
            lambda cmd: _FakeServerProcess(
                stdout_lines=[
                    b'**FAIL** Suite.A\n',
                    b'Foo.cpp:12\n',
                    b'Expected true\n',
                    b'**END**\n',
                    b'output from B\n',
                    b'**PASS** Suite.B\n',
                ],
            ),
        )
        self.assertEqual(len(commands), 1)
        self.assertEqual(reported, [
            ('TestWTF.Suite.A', Runner.STATUS_FAILED, 'Foo.cpp:12\nExpected true'),
            ('TestWTF.Suite.B', Runner.STATUS_PASSED, 'output from B'),
        ])

    def test_failure_without_end_marker_still_ends_at_next_marker(self):
        port = self._make_port(run_singly=None)
        tests = ['TestWTF.Suite.A', 'TestWTF.Suite.B']
        commands, reported = self._run_worker(
            port, 'TestWTF.Suite', tests,
            lambda cmd: _FakeServerProcess(
                stdout_lines=[b'**FAIL** Suite.A\n', b'Foo.cpp:12\n', b'**PASS** Suite.B\n'],
            ),
        )
        self.assertEqual(reported, [
            ('TestWTF.Suite.A', Runner.STATUS_FAILED, 'Foo.cpp:12'),
            ('TestWTF.Suite.B', Runner.STATUS_PASSED, ''),
        ])

    def test_batch_crash_falls_back_to_single_tests_without_rerunning_passed_tests(self):
        port = self._make_port(run_singly=None)
        tests = ['TestWTF.Suite.A', 'TestWTF.Suite.B', 'TestWTF.Suite.C', 'TestWTF.Suite.D', 'TestWTF.Suite.E']

        def factory(cmd):
            filters = self._filters_from_cmd(cmd)
            if filters == ['Suite.A', 'Suite.B', 'Suite.C']:
                # A passes, then B crashes before emitting a result marker.
                return _FakeServerProcess(stdout_lines=[b'**PASS** Suite.A\n'], crashed=True)
            if filters == ['Suite.B']:
                return _FakeServerProcess(stderr_lines=[b'ASSERTION FAILED\n'], crashed=True)
            return _FakeServerProcess(stdout_lines=[f'**PASS** {test}\n'.encode() for test in filters])

        with patch.object(Runner, 'MAX_BATCH_SIZE', 3):
            commands, reported = self._run_worker(port, 'TestWTF.Suite', tests, factory)

        self.assertEqual([self._filters_from_cmd(cmd) for cmd, _ in commands], [
            ['Suite.A', 'Suite.B', 'Suite.C'],
            ['Suite.B'],
            ['Suite.C'],
            ['Suite.D', 'Suite.E'],
        ])
        self.assertEqual(reported, [
            ('TestWTF.Suite.A', Runner.STATUS_PASSED, ''),
            ('TestWTF.Suite.B', Runner.STATUS_CRASHED, 'ASSERTION FAILED'),
            ('TestWTF.Suite.C', Runner.STATUS_PASSED, ''),
            ('TestWTF.Suite.D', Runner.STATUS_PASSED, ''),
            ('TestWTF.Suite.E', Runner.STATUS_PASSED, ''),
        ])

    def test_batch_timeout_falls_back_to_single_tests(self):
        port = self._make_port(run_singly=None)
        tests = ['TestIPC.Suite.A', 'TestIPC.Suite.B', 'TestIPC.Suite.C']

        def factory(cmd):
            filters = self._filters_from_cmd(cmd)
            if len(filters) > 1:
                return _FakeServerProcess(stdout_lines=[b'**PASS** Suite.A\n'], timed_out=True)
            if filters == ['Suite.B']:
                return _FakeServerProcess(timed_out=True)
            return _FakeServerProcess(stdout_lines=[b'**PASS** Suite.C\n'])

        commands, reported = self._run_worker(port, 'TestIPC.Suite', tests, factory)
        self.assertEqual([self._filters_from_cmd(cmd) for cmd, _ in commands], [
            ['Suite.A', 'Suite.B', 'Suite.C'],
            ['Suite.B'],
            ['Suite.C'],
        ])
        self.assertEqual(reported, [
            ('TestIPC.Suite.A', Runner.STATUS_PASSED, ''),
            ('TestIPC.Suite.B', Runner.STATUS_TIMEOUT, ''),
            ('TestIPC.Suite.C', Runner.STATUS_PASSED, ''),
        ])

    def test_batch_log_limit_falls_back_to_single_tests(self):
        port = self._make_port(run_singly=None)
        tests = ['TestWTF.Suite.A', 'TestWTF.Suite.B']

        def factory(cmd):
            filters = self._filters_from_cmd(cmd)
            if len(filters) > 1:
                return _FakeServerProcess(stdout_lines=[b'line1\n', b'line2\n', b'line3\n', b'**PASS** Suite.A\n'])
            return _FakeServerProcess(stdout_lines=[f'**PASS** {filters[0]}\n'.encode()])

        commands, reported = self._run_worker(port, 'TestWTF.Suite', tests, factory, log_limit=2)
        self.assertEqual([self._filters_from_cmd(cmd) for cmd, _ in commands], [
            ['Suite.A', 'Suite.B'],
            ['Suite.A'],
            ['Suite.B'],
        ])
        self.assertEqual(reported, [
            ('TestWTF.Suite.A', Runner.STATUS_PASSED, ''),
            ('TestWTF.Suite.B', Runner.STATUS_PASSED, ''),
        ])

    def test_disabled_tests_in_batchable_shard_are_handled_without_batch_spawns(self):
        port = self._make_port(run_singly=None, force=False)
        tests = ['TestWTF.Suite.A', 'TestWTF.Suite.DISABLED_Skip', 'TestWTF.Suite.B']
        commands, reported = self._run_worker(
            port, 'TestWTF.Suite', tests,
            lambda cmd: _FakeServerProcess(stdout_lines=[f'**PASS** {test}\n'.encode() for test in self._filters_from_cmd(cmd)]),
        )
        self.assertEqual([self._filters_from_cmd(cmd) for cmd, _ in commands], [
            ['Suite.DISABLED_Skip'],
            ['Suite.A', 'Suite.B'],
        ])
        self.assertEqual(reported, [
            ('TestWTF.Suite.DISABLED_Skip', Runner.STATUS_DISABLED, ''),
            ('TestWTF.Suite.A', Runner.STATUS_PASSED, ''),
            ('TestWTF.Suite.B', Runner.STATUS_PASSED, ''),
        ])

    def test_repeat_each_duplicates_run_in_separate_batch_rounds(self):
        port = self._make_port(run_singly=None)
        tests = ['TestWTF.Suite.A', 'TestWTF.Suite.A', 'TestWTF.Suite.B', 'TestWTF.Suite.B']
        commands, reported = self._run_worker(
            port, 'TestWTF.Suite', tests,
            lambda cmd: _FakeServerProcess(stdout_lines=[f'**PASS** {test}\n'.encode() for test in self._filters_from_cmd(cmd)]),
        )
        self.assertEqual([self._filters_from_cmd(cmd) for cmd, _ in commands], [
            ['Suite.A', 'Suite.B'],
            ['Suite.A', 'Suite.B'],
        ])
        self.assertEqual(len(reported), 4)

    def test_non_marker_asterisk_lines_and_unexpected_markers_are_ignored(self):
        port = self._make_port(run_singly=None)
        tests = ['TestWTF.Suite.A', 'TestWTF.Suite.B']
        commands, reported = self._run_worker(
            port, 'TestWTF.Suite', tests,
            lambda cmd: _FakeServerProcess(stdout_lines=[
                b'**NOTE** noisy-line\n',
                b'**PASS** Suite.Unexpected\n',
                b'**PASS** Suite.A\n',
                b'**PASS** Suite.B\n',
            ]),
        )
        self.assertEqual(len(commands), 1)
        self.assertEqual(reported, [
            ('TestWTF.Suite.A', Runner.STATUS_PASSED, ''),
            ('TestWTF.Suite.B', Runner.STATUS_PASSED, ''),
        ])


class RunAPITestsOptionParsingTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        script_path = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..', 'run-api-tests'))
        loader = importlib.machinery.SourceFileLoader('run_api_tests_script', script_path)
        spec = importlib.util.spec_from_loader(loader.name, loader)
        module = importlib.util.module_from_spec(spec)
        loader.exec_module(module)
        cls.parse_args = staticmethod(module.parse_args)

    def test_run_singly_option_defaults_to_none_and_honors_explicit_flags(self):
        options, _ = self.parse_args([])
        self.assertIsNone(options.run_singly)

        options, _ = self.parse_args(['--run-singly'])
        self.assertTrue(options.run_singly)

        options, _ = self.parse_args(['--no-run-singly'])
        self.assertFalse(options.run_singly)


if __name__ == '__main__':
    unittest.main()
