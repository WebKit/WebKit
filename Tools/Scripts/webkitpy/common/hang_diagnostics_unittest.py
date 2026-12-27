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


import errno
import logging
import os
import pickle
import shutil
import subprocess
import sys
import tempfile
import threading
import unittest
from unittest import mock

from webkitcorepy import FileLock, OutputCapture

from webkitpy.common import hang_diagnostics
from webkitpy.common.hang_diagnostics import HangReporter

UDID = '0E2F9C4B-0A57-4E0B-9B2C-5A0C4F6B1D11'
OTHER_UDID = '7C6D3A52-96E1-4F0E-8E4D-1B7A2C9F0E22'
RUNTIME = '/Library/Developer/CoreSimulator/Volumes/iOS_24E/Library/Developer/CoreSimulator/Profiles/Runtimes/iOS 27.5.simruntime/Contents/Resources/RuntimeRoot'
LISTING = '''
    1     0 Ss   27-06:03:55   0.0 /sbin/launchd
  992     1 Ss   27-06:03:55   0.0 /usr/libexec/diskimagesiod
  993     1 Ss   01-04:34:49   0.0 /usr/libexec/diskimagesiod
  994     1 Ss   01-02:04:54   0.0 /usr/libexec/diskimagesiod
  500     1 Ss      01:00:00   0.0 launchd_sim.development /Users/bot/Library/Developer/CoreSimulator/Devices/{udid}/data/var/run/launchd_bootstrap.plist
  501   500 S          45:00   0.0 {runtime}/usr/libexec/backboardd
  502   500 U          01:28   0.0 xpcproxy_sim UIKitApplication:org.webkit.WebKitTestRunnerApp[61f1][rb-legacy]
  503   500 S          01:29   0.0 {runtime}/usr/libexec/assertiond
  600     1 Ss      01:00:00   0.0 launchd_sim.development /Users/bot/Library/Developer/CoreSimulator/Devices/{other_udid}/data/var/run/launchd_bootstrap.plist
  601   600 U          01:28   0.0 xpcproxy_sim UIKitApplication:org.webkit.WebKitTestRunnerApp[61f1][rb-legacy]
  700     1 S    01-08:41:29   0.0 /Library/Developer/PrivateFrameworks/CoreSimulator.framework/XPCServices/com.apple.CoreSimulator.CoreSimulatorService.xpc/Contents/MacOS/com.apple.CoreSimulator.CoreSimulatorService
  701     1 Ss   18-01:23:42   0.0 /Library/Developer/PrivateFrameworks/CoreSimulator.framework/Resources/bin/simdiskimaged
{own:5}     1 S          10:00   3.0 /usr/bin/python3 run-webkit-tests
  800 {own:5} S          01:30   0.0 /Applications/Xcode.app/Contents/Developer/usr/bin/simctl launch {udid} org.webkit.WebKitTestRunnerApp --token secret
  801 {own:5} R          00:00   0.0 /bin/ps -axww
  900     1 S       02:00:00   0.0 /Applications/Mail.app/Contents/MacOS/Mail
'''.format(runtime=RUNTIME, udid=UDID, other_udid=OTHER_UDID, own=os.getpid())


class HangReporterTest(unittest.TestCase):

    def setUp(self):
        self.results_directory = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.results_directory, ignore_errors=True)
        self.reporter = HangReporter(self.results_directory)
        self.probes = []

    def _captures(self):
        return sorted(name for name in os.listdir(self.reporter.directory) if not name.startswith('.'))

    def _record_probes(self, probes):
        for path, commands, _ in probes:
            self.probes.append((os.path.basename(path), commands))
            if commands[0][-1].endswith('command='):
                with open(path, 'w') as listing:
                    listing.write(LISTING)

    @staticmethod
    def _message_at_limit(description):
        return '{}, but this run already saved {} hang diagnostics, or {} like this one\n'.format(
            description, HangReporter.MAX_CAPTURES, HangReporter.MAX_CAPTURES_OF_A_KIND)

    def _read(self, capture, name):
        with open(os.path.join(self.reporter.directory, capture, name)) as file:
            return file.read()

    @staticmethod
    def _watch_threads():
        return [thread for thread in threading.enumerate() if thread.name == 'hang-diagnostics']

    def test_a_block_that_is_still_running_is_captured_at_each_time(self):
        captured = threading.Semaphore(0)
        calls = []

        def capture(*args, **kwargs):
            calls.append((args, kwargs))
            captured.release()

        with mock.patch.object(self.reporter, 'capture', side_effect=capture):
            with self.reporter.watch('simctl launch', at=(0.01, 0.02), udid=UDID, pids=(7,)):
                self.assertTrue(captured.acquire(timeout=10))
                self.assertTrue(captured.acquire(timeout=10))
        self.assertRegex(calls[0][0][0], r'^simctl launch has not finished after \d+s$')
        self.assertEqual((UDID, (7,)), (calls[1][1]['udid'], calls[1][1]['pids']))

    def test_a_quick_block_is_not_captured_and_leaves_no_thread(self):
        with mock.patch.object(self.reporter, 'capture') as capture:
            with self.reporter.watch('simctl launch', at=(60,)):
                threads = self._watch_threads()
            self.assertEqual(1, len(threads))
            threads[0].join(timeout=10)
        self.assertFalse(threads[0].is_alive())
        capture.assert_not_called()

    def test_the_end_of_the_block_does_not_wait_for_a_capture(self):
        started, release = threading.Event(), threading.Event()
        self.addCleanup(release.set)

        def capture(*args, **kwargs):
            started.set()
            release.wait(timeout=60)

        with mock.patch.object(self.reporter, 'capture', side_effect=capture):
            with self.reporter.watch('simctl launch', at=(0.01,)):
                self.assertTrue(started.wait(timeout=10))
            threads = self._watch_threads()
            self.assertEqual([True], [thread.is_alive() for thread in threads])

    def test_an_exception_in_the_block_propagates_and_stops_the_thread(self):
        with self.assertRaisesRegex(ValueError, 'from the block'):
            with self.reporter.watch('simctl launch', at=(60,)):
                threads = self._watch_threads()
                raise ValueError('from the block')
        self.assertEqual(1, len(threads))
        threads[0].join(timeout=10)
        self.assertFalse(threads[0].is_alive())

    def test_a_capture_that_fails_does_not_reach_the_caller(self):
        with open(self.reporter.directory, 'w'):
            pass
        with OutputCapture(level=logging.WARNING) as captured:
            self.reporter.capture('simctl launch has not finished after 90s')
            with mock.patch('threading.Thread.start', side_effect=RuntimeError("can't start new thread")):
                with self.reporter.watch('simctl launch', at=(60,)):
                    pass
        self.assertEqual(2, captured.root.log.getvalue().count('Failed to save hang diagnostics'))

    def test_a_capture_describes_the_hang_and_samples_the_processes_involved(self):
        with OutputCapture(level=logging.WARNING) as captured, mock.patch.object(self.reporter, '_run_probes', side_effect=self._record_probes):
            self.reporter.capture('simctl launch has not finished after 90s', elapsed=90, udid=UDID)
        name, = self._captures()
        self.assertEqual(
            'simctl launch has not finished after 90s, saving diagnostics to {}\n'.format(os.path.join(self.reporter.directory, name)),
            captured.root.log.getvalue(),
        )

        summary = self._read(name, 'summary.txt')
        self.assertIn('simctl launch has not finished after 90s', summary)
        self.assertIn(UDID, summary)
        self.assertRegex(summary, r'Time: \d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{3}[+-]\d\d:\d\d\n')
        self.assertIn('Load average: ', summary)
        self.assertIn('org.webkit.WebKitTestRunnerApp --token secret', summary)
        self.assertIn('test_a_capture_describes_the_hang', self._read(name, 'python-stacks.txt'))

        probes = dict(self.probes)
        self.assertIn('vm_stat.txt', probes)
        self.assertIn('memory_pressure.txt', probes)
        self.assertEqual('/usr/bin/sample', probes['simctl-800-sample.txt'][0][0])
        self.assertEqual(['/usr/bin/sudo', '-n'] + probes['simctl-800-sample.txt'][0], probes['simctl-800-sample.txt'][1])
        self.assertIn('xpcproxy_sim-502-sample.txt', probes)
        self.assertEqual(['/usr/bin/sudo', '-n', '/usr/sbin/spindump'], probes['system-spindump.txt'][0][:3])

    def test_the_full_process_list_leaves_out_arguments(self):
        with OutputCapture(), mock.patch.object(self.reporter, '_run_probes', side_effect=self._record_probes):
            self.reporter.capture('simctl launch has not finished after 90s')
        columns = dict(self.probes)['processes.txt'][0][-1]
        for column in ('pid', 'ppid', 'stat', 'etime', '%cpu', 'comm'):
            self.assertIn(column, columns.split(','))
        self.assertNotIn('command', columns)

    def test_only_one_capture_at_a_time_runs_spindump_and_samples_the_services(self):
        os.makedirs(self.reporter.directory)
        with OutputCapture(), mock.patch.object(self.reporter, '_run_probes', side_effect=self._record_probes):
            with FileLock(os.path.join(self.reporter.directory, '.system-lock'), timeout=0):
                self.reporter.capture('simctl launch has not finished after 90s', elapsed=90, udid=UDID)
            self.assertIn('simctl-800-sample.txt', dict(self.probes))
            self.assertIn('xpcproxy_sim-502-sample.txt', dict(self.probes))
            shared = {'system-spindump.txt', 'com.apple.CoreSimulator.CoreSimulatorService-700-sample.txt', 'simdiskimaged-701-sample.txt', 'diskimagesiod-994-sample.txt'}
            self.assertEqual(set(), shared & set(dict(self.probes)))
            self.assertIn('Another capture at this time has the spindump', self._read(self._captures()[0], 'summary.txt'))
            self.reporter.capture('simctl launch has not finished after 90s', elapsed=90, udid=UDID)
            self.assertEqual(shared, shared & set(dict(self.probes)))

    def test_nothing_is_sampled_when_the_wait_ends_during_the_process_list(self):
        stop = threading.Event()

        def end_wait(probes):
            self._record_probes(probes)
            stop.time = 'noon'
            stop.set()

        with OutputCapture(), mock.patch.object(self.reporter, '_run_probes', side_effect=end_wait):
            self.reporter.capture('simctl boot has not finished after 20s', elapsed=20, udid=UDID, stop=stop)
        self.assertEqual({'listing.txt', 'processes.txt'}, set(dict(self.probes)))
        self.assertIn('The wait ended at noon, before any process was sampled.\n', self._read(self._captures()[0], 'summary.txt'))

    def test_the_summary_says_whether_the_wait_ended_while_sampling(self):
        ended = threading.Event()

        def end_wait(probes):
            self._record_probes(probes)
            if 'vm_stat.txt' in dict(self.probes):
                ended.time = 'noon'
                ended.set()

        with OutputCapture(), mock.patch.object(self.reporter, '_run_probes', side_effect=end_wait):
            self.reporter.capture('simctl boot has not finished after 20s', elapsed=20, udid=UDID, stop=ended)
        with OutputCapture(), mock.patch.object(self.reporter, '_run_probes', side_effect=self._record_probes):
            self.reporter.capture('simctl boot has not finished after 20s', elapsed=20, udid=UDID, stop=threading.Event())
        summaries = [self._read(name, 'summary.txt') for name in self._captures()]
        self.assertTrue(summaries[0].endswith('\nThe wait ended at noon.\n'), summaries[0])
        self.assertRegex(summaries[1], r'\nThe wait was still going on at \S+\.\n$')

    def test_a_watched_block_tells_its_capture_when_it_ended(self):
        captured = threading.Event()
        with mock.patch.object(self.reporter, 'capture', side_effect=lambda *args, **kwargs: captured.set()) as capture:
            with self.reporter.watch('simctl boot', at=(0.01,)):
                self.assertTrue(captured.wait(timeout=10))
                stop = capture.call_args[1]['stop']
                self.assertFalse(stop.is_set())
        self.assertTrue(stop.is_set())
        self.assertRegex(stop.time, r'^\d{4}-\d\d-\d\dT')

    def test_captures_are_limited_across_processes_and_sort_by_age(self):
        reporters = [self.reporter, pickle.loads(pickle.dumps(self.reporter))]
        descriptions = ['capture ' + chr(ord('a') + number) for number in range(HangReporter.MAX_CAPTURES + 1)]
        with OutputCapture(level=logging.WARNING) as captured, mock.patch.object(HangReporter, '_run_probes'):
            for number, description in enumerate(descriptions):
                reporters[number % 2].capture(description)
            self.assertEqual(HangReporter.MAX_CAPTURES, len(self._captures()))
            self.assertIn(self._message_at_limit(descriptions[-1]), captured.root.log.getvalue())
            for description, name in zip(descriptions, self._captures()):
                self.assertIn(description + '\n', self._read(name, 'summary.txt'))

            self.reporter.capture('exiting', limit=HangReporter.MAX_CAPTURES + 1)
            self.assertIn('exiting', self._read(self._captures()[-1], 'summary.txt'))

    def test_one_kind_of_hang_leaves_captures_for_others(self):
        with OutputCapture(level=logging.WARNING) as captured, mock.patch.object(HangReporter, '_run_probes'):
            for seconds in (90, 240, 91):
                for udid in (UDID, OTHER_UDID, UDID.replace('0E', 'AB'), UDID.replace('0E', 'CD')):
                    description = 'simctl launch {} has not finished after {}s'.format(udid, seconds)
                    self.reporter.capture(description, udid=udid)
            self.assertEqual(HangReporter.MAX_CAPTURES_OF_A_KIND, len(self._captures()))
            self.assertIn(self._message_at_limit(description), captured.root.log.getvalue())
            self.reporter.capture('Waiting for pid 7 to connect has not finished after 90s', udid=UDID)
            self.assertIn('Waiting for pid 7', self._read(self._captures()[-1], 'summary.txt'))

    def test_processes_are_chosen_for_the_device_that_is_stuck(self):
        chosen = HangReporter._processes_to_sample(LISTING, elapsed=90, udid=UDID)
        self.assertEqual([
            ('simctl', 800),
            ('xpcproxy_sim', 502),
            ('com.apple.CoreSimulator.CoreSimulatorService', 700),
            ('simdiskimaged', 701),
            ('diskimagesiod', 994),
            ('diskimagesiod', 993),
            ('launchd_sim.development', 500),
            ('assertiond', 503),
        ], [(process.name, process.pid) for process in chosen])

    def test_processes_are_chosen_without_a_device(self):
        chosen = [process.pid for process in HangReporter._processes_to_sample(LISTING, pids=(900, 12345))]
        self.assertEqual([900, 12345, 800, 502, 601, 700, 701, 994, 993, 500, 600], chosen)

    def test_test_servers_do_not_displace_the_processes_involved(self):
        servers = ''.join('{} {} S 20:00 0.0 /usr/bin/python3 wpt.py serve\n'.format(pid, os.getpid()) for pid in range(100, 115))
        for udid in (UDID, None):
            chosen = [process.pid for process in HangReporter._processes_to_sample(servers + LISTING, elapsed=90, udid=udid, pids=(101, 102, 103, 104))]
            self.assertLessEqual({800, 502, 500, 700}, set(chosen))
            self.assertLessEqual(len(chosen), HangReporter.MAX_SAMPLES)

    def test_the_number_of_samples_is_limited(self):
        self.assertEqual(HangReporter.MAX_SAMPLES_OF_A_KIND, len(HangReporter._processes_to_sample('', pids=range(1000, 1100))))
        with mock.patch.object(HangReporter, 'MAX_SAMPLES', 3):
            self.assertEqual([800, 502, 700], [process.pid for process in HangReporter._processes_to_sample(LISTING, udid=UDID)])

    def test_probes_fall_back_and_do_not_hold_up_each_other(self):
        def path(name):
            return os.path.join(self.results_directory, name)

        with OutputCapture():
            self.reporter._run_probes([
                (path('stuck'), [['/bin/sh', '-c', 'echo before; exec sleep 60']], 0.5),
                (path('missing'), [['/does/not/exist']], 10),
                (path('fallback'), [['/bin/sh', '-c', 'echo denied; exit 1'], ['/bin/sh', '-c', 'echo sampled']], 10),
                (path('plain'), [['/bin/echo', 'first'], ['/bin/echo', 'second']], 10),
            ])

        def read(name):
            with open(path(name)) as file:
                return file.read()

        self.assertEqual('before\nStopped after 0.5s\n', read('stuck'))
        self.assertIn(os.strerror(errno.ENOENT), read('missing'))
        self.assertEqual('denied\nsampled\n', read('fallback'))
        self.assertEqual('first\n', read('plain'))


class HangDiagnosticsTest(unittest.TestCase):

    def setUp(self):
        self.results_directory = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.results_directory, ignore_errors=True)
        patcher = mock.patch.object(hang_diagnostics, 'reporter', None)
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_nothing_is_watched_until_configured(self):
        with mock.patch.object(HangReporter, '_start', create=True) as start:
            with hang_diagnostics.watch('simctl launch', at=(1,)):
                pass
            hang_diagnostics.capture_workers([mock.Mock(pid=1)])
            hang_diagnostics.watch_exit()
            start.assert_not_called()

            hang_diagnostics.configure(self.results_directory)
            with hang_diagnostics.watch('simctl launch', at=(1,)):
                pass
            self.assertEqual(1, start.call_count)
            with hang_diagnostics.watch('simctl launch', at=()):
                pass
            self.assertEqual(1, start.call_count)

    def test_unresponsive_workers_are_captured_before_returning(self):
        hang_diagnostics.configure(self.results_directory)
        with mock.patch.object(HangReporter, 'capture') as capture:
            hang_diagnostics.capture_workers([mock.Mock(pid=11), mock.Mock(pid=12)])
            self.assertEqual([11, 12], list(capture.call_args[1]['pids']))

    def test_exiting_is_captured_once_so_the_wait_for_output_restarts_once(self):
        hang_diagnostics.configure(self.results_directory)
        with mock.patch.object(HangReporter, 'capture') as capture, mock.patch('threading.Event.wait', return_value=False), \
             mock.patch.object(HangReporter, '_start', side_effect=lambda target, *args, **kwargs: target(*args, **kwargs)):
            hang_diagnostics.watch_exit()
        self.assertEqual(1, capture.call_count)

    def test_a_process_stuck_in_an_exit_handler_is_captured(self):
        script = '''
import atexit, sys, threading
from webkitpy.common import hang_diagnostics

exiting, captured = threading.Lock(), threading.Lock()
exiting.acquire()
captured.acquire()
capture = hang_diagnostics.HangReporter.capture

def exit_handler():
    exiting.release()
    captured.acquire(timeout=20)

def capture_while_exiting(*args, **kwargs):
    exiting.acquire(timeout=20)
    capture(*args, **kwargs)
    captured.release()

atexit.register(exit_handler)
hang_diagnostics.HangReporter.EXIT_CAPTURE_TIMES = (0.01,)
hang_diagnostics.HangReporter.capture = capture_while_exiting
hang_diagnostics.HangReporter._run_probes = lambda self, probes: None
hang_diagnostics.configure(sys.argv[1])
hang_diagnostics.watch_exit()
'''
        process = subprocess.run(
            [sys.executable, '-c', script, self.results_directory], env=dict(os.environ, PYTHONPATH=os.pathsep.join(sys.path)),
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60,
        )
        stacks = [os.path.join(root, 'python-stacks.txt') for root, _, files in os.walk(self.results_directory) if 'python-stacks.txt' in files]
        self.assertEqual(1, len(stacks), process.stdout)
        with open(stacks[0]) as file:
            self.assertIn('in exit_handler', file.read())
        self.assertEqual(0, process.returncode)
