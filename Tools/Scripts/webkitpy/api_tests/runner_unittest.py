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

import unittest
from unittest.mock import MagicMock, patch

from webkitpy.api_tests.runner import EarlyExitException, Runner, report_result, run_background_load, run_parallel_safety_iterations, run_shard, suite_name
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

    def _run(self, parallel_safety_tests, num_workers=6, iterations=3, parallel=None, groups=None, fully_parallel=False):
        options = dict(test_parallel_safety=parallel_safety_tests, parallel_safety_iterations=iterations, fully_parallel=fully_parallel)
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

    def test_without_parallel_safety_chunks_large_ungrouped_suites(self):
        parallel = [f'TestWebKitAPI.SiteIsolation.Test{i}' for i in range(45)]
        task_pool = self._run(None, num_workers=6, parallel=parallel)

        self.assertEqual([call.kwargs['workers'] for call in task_pool.call_args_list], [3, 1])
        parallel_calls = self._calls(task_pool, run_shard)[:-1]
        self.assertEqual([call.args[1] for call in parallel_calls], ['TestWebKitAPI.SiteIsolation'] * 3)
        self.assertEqual([len(call.args) - 2 for call in parallel_calls], [20, 20, 5])
        self.assertEqual([test for call in parallel_calls for test in call.args[2:]], parallel)

    def test_without_parallel_safety_schedules_ungrouped_shards_largest_first(self):
        parallel = (
            [f'TestWebKitAPI.Alpha.Test{i}' for i in range(2)]
            + [f'TestWebKitAPI.Beta.Test{i}' for i in range(15)]
            + [f'TestWebKitAPI.Delta.Test{i}' for i in range(1)]
            + [f'TestWebKitAPI.Gamma.Test{i}' for i in range(25)]
        )
        task_pool = self._run(None, num_workers=6, parallel=parallel)

        self.assertEqual([call.kwargs['workers'] for call in task_pool.call_args_list], [5, 1])
        self.assertEqual(
            [(call.args[1], len(call.args) - 2) for call in self._calls(task_pool, run_shard)],
            [
                ('TestWebKitAPI.Gamma', 20),
                ('TestWebKitAPI.Beta', 15),
                ('TestWebKitAPI.Gamma', 5),
                ('TestWebKitAPI.Alpha', 2),
                ('TestWebKitAPI.Delta', 1),
                ('TestWebKitAPI.System', 1),
            ],
        )

    def test_without_parallel_safety_dispatches_grouped_shards_first_even_when_chunked(self):
        parallel = (
            [f'TestWebKitAPI.MediaLoading.Test{i}' for i in range(25)]
            + [f'TestWebKitAPI.SiteIsolation.Test{i}' for i in range(25)]
            + [f'TestWebKitAPI.WebAudio.Test{i}' for i in range(2)]
        )
        task_pool = self._run(
            None,
            num_workers=6,
            parallel=parallel,
            groups={'TestWebKitAPI.MediaLoading': 'media', 'TestWebKitAPI.WebAudio': 'media'},
        )

        self.assertEqual([call.kwargs['workers'] for call in task_pool.call_args_list], [4, 1])
        self.assertEqual(
            [(call.args[1], len(call.args) - 2, call.kwargs.get('group')) for call in self._calls(task_pool, run_shard)],
            [
                ('TestWebKitAPI.MediaLoading', 25, 'media'),
                ('TestWebKitAPI.WebAudio', 2, 'media'),
                ('TestWebKitAPI.SiteIsolation', 20, None),
                ('TestWebKitAPI.SiteIsolation', 5, None),
                ('TestWebKitAPI.System', 1, None),
            ],
        )

    def test_fully_parallel_dispatches_one_test_per_shard_and_preserves_groups(self):
        parallel = [
            'TestWebKitAPI.Alpha.A',
            'TestWebKitAPI.MediaLoading.B',
            'TestWebKitAPI.SiteIsolation.C',
        ]
        task_pool = self._run(
            None,
            num_workers=6,
            parallel=parallel,
            groups={'TestWebKitAPI.MediaLoading.B.1': 'media'},
            fully_parallel=True,
        )

        self.assertEqual([call.kwargs['workers'] for call in task_pool.call_args_list], [3, 1])
        self.assertEqual(
            [(call.args[1], list(call.args[2:]), call.kwargs.get('group')) for call in self._calls(task_pool, run_shard)],
            [
                ('TestWebKitAPI.MediaLoading.B.1', ['TestWebKitAPI.MediaLoading.B'], 'media'),
                ('TestWebKitAPI.Alpha.A.0', ['TestWebKitAPI.Alpha.A'], None),
                ('TestWebKitAPI.SiteIsolation.C.2', ['TestWebKitAPI.SiteIsolation.C'], None),
                ('TestWebKitAPI.System', ['TestWebKitAPI.System.Target'], None),
            ],
        )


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


if __name__ == '__main__':
    unittest.main()
