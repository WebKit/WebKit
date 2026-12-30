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


"""Saves samples and process lists into the results directory while an operation is stuck, for analysis after the run.

Everything here does nothing until configure() is called, which only run-webkit-tests on macOS does."""

import collections
import contextlib
import datetime
import logging
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
import traceback

from webkitcorepy import FileLock

_log = logging.getLogger(__name__)

reporter = None

Process = collections.namedtuple('Process', ['pid', 'parent', 'age', 'name', 'command'])


def configure(results_directory):
    global reporter
    reporter = HangReporter(results_directory)


def watch(description, at, udid=None, pids=()):
    """Returns a context manager which captures if its block is still running at each of the given numbers of seconds."""
    if not reporter or not at:
        return contextlib.nullcontext()
    return reporter.watch(description, at, udid=udid, pids=pids)


def capture_workers(workers):
    if reporter:
        reporter.capture_workers(workers)


def watch_exit():
    if reporter:
        reporter.watch_exit()


class HangReporter(object):
    MAX_CAPTURES = 20
    MAX_CAPTURES_OF_A_KIND = 8
    MAX_CAPTURES_WHEN_EXITING = MAX_CAPTURES + 2
    MAX_SAMPLES = 15
    MAX_SAMPLES_OF_A_KIND = 4
    # A capture logs a warning, which restarts the time buildbot waits for output before it stops a stuck run.
    EXIT_CAPTURE_TIMES = (60,)
    WORKER_CAPTURE_WAIT = 15

    PROBE_TOOLS = ('memory_pressure', 'ps', 'sample', 'spindump', 'sudo', 'vm_stat')
    PS_LINE = re.compile(r'\s*(\d+)\s+(\d+)\s+[^Z\s]\S*\s+(?:(?:(\d+)-)?(\d+):)?(\d+):(\d+)\s+\S+\s+(\S.*)')

    def __init__(self, results_directory):
        self.directory = os.path.join(results_directory, 'hang-diagnostics')
        self.run = time.strftime('%Y%m%d-%H%M%S')

    @contextlib.contextmanager
    def watch(self, description, at, udid=None, pids=()):
        stop = threading.Event()
        try:
            self._start(self._capture_at, stop, description, at, udid=udid, pids=pids)
            yield
        finally:
            stop.time = self._now()
            stop.set()

    def watch_exit(self):
        self._start(self._capture_at, threading.Event(), 'Exiting run-webkit-tests', self.EXIT_CAPTURE_TIMES, pids=[os.getpid()], limit=self.MAX_CAPTURES_WHEN_EXITING)

    def capture_workers(self, workers):
        pids = [worker.pid for worker in workers if worker.pid]
        thread = self._start(self.capture, 'Workers did not start or stop in time', pids=pids, limit=self.MAX_CAPTURES_WHEN_EXITING)
        if thread:
            thread.join(self.WORKER_CAPTURE_WAIT)

    @staticmethod
    def _start(target, *args, **kwargs):
        thread = threading.Thread(target=target, args=args, kwargs=kwargs, name='hang-diagnostics', daemon=True)
        try:
            thread.start()
        except RuntimeError as error:
            _log.warning('Failed to save hang diagnostics: {}'.format(error))
            return None
        return thread

    # Threads started here must not use Timeout, Executive.run_command() or time.sleep(), which act on the main thread's alarm.
    def _capture_at(self, stop, description, at, **kwargs):
        start = time.monotonic()
        for seconds in at:
            if stop.wait(max(0, start + seconds - time.monotonic())):
                return
            elapsed = time.monotonic() - start
            self.capture('{} has not finished after {:.0f}s'.format(description, elapsed), elapsed=elapsed, stop=stop, **kwargs)

    def capture(self, reason, elapsed=0, udid=None, pids=(), limit=MAX_CAPTURES, stop=None):
        try:
            kind = re.sub(r'[^A-Za-z]+', '-', reason.replace(udid or '', ''))[:100]
            directory = self._claim('.{}-{}'.format(self.run, kind), self.MAX_CAPTURES_OF_A_KIND) and self._claim(self.run, limit)
            if not directory:
                _log.warning('{}, but this run already saved {} hang diagnostics, or {} like this one'.format(reason, limit, self.MAX_CAPTURES_OF_A_KIND))
                return
            _log.warning('{}, saving diagnostics to {}'.format(reason, directory))
            self._capture(directory, reason, elapsed, udid, pids, stop)
        except Exception as error:
            _log.warning('Failed to save hang diagnostics: {}'.format(error))

    def _claim(self, name, limit):
        os.makedirs(self.directory, exist_ok=True)
        for number in range(1, limit + 1):
            directory = os.path.join(self.directory, '{}-{:02}'.format(name, number))
            try:
                os.mkdir(directory)
                return directory
            except FileExistsError:
                continue
        return None

    @staticmethod
    def _now():
        return datetime.datetime.now().astimezone().isoformat(timespec='milliseconds')

    def _capture(self, directory, reason, elapsed, udid, pids, stop):
        def path(name):
            return os.path.join(directory, name)

        def summarize(text):
            with open(path('summary.txt'), 'a') as summary:
                summary.write(text)

        summarize('{}\nTime: {}\nProcess: {}\nDevice: {}\nLoad average: {}\n'.format(
            reason, self._now(), os.getpid(), udid,
            ' '.join('{:.2f}'.format(load) for load in os.getloadavg()),
        ))
        with contextlib.suppress(Exception), open(path('python-stacks.txt'), 'w') as stacks:
            self._write_python_stacks(stacks)

        with tempfile.TemporaryDirectory() as temporary_directory:
            # The complete list leaves out arguments, since results can be public and arguments can hold secrets.
            listing = os.path.join(temporary_directory, 'listing.txt')
            self._run_probes([
                (listing, [['/bin/ps', '-axww', '-o', 'pid=,ppid=,stat=,etime=,%cpu=,command=']], 10),
                (path('processes.txt'), [['/bin/ps', '-axww', '-o', 'pid,ppid,stat,etime,%cpu,rss,comm']], 10),
            ])
            listing = self._read(listing)

        if stop and stop.is_set():
            summarize('\nThe wait ended at {}, before any process was sampled.\n'.format(stop.time))
            return

        probes = [
            (path('vm_stat.txt'), [['/usr/bin/vm_stat']], 10),
            (path('memory_pressure.txt'), [['/usr/bin/memory_pressure', '-Q']], 10),
        ]
        system_lock = FileLock(os.path.join(self.directory, '.system-lock'), timeout=0)
        try:
            with contextlib.suppress(OSError):
                system_lock.acquire()
            if system_lock.acquired:
                probes.append((path('system-spindump.txt'), [['/usr/bin/sudo', '-n', '/usr/sbin/spindump', '-notarget', '3', '-noFile', '-noBinary', '-timelimit', '90']], 100))
            else:
                summarize('\nAnother capture at this time has the spindump and the samples of the simulator services.\n')

            processes = self._processes_to_sample(listing, elapsed, udid, pids, include_services=system_lock.acquired)
            summarize('\nSampled processes:\n' + ''.join('{} (parent {}, {}s old): {}\n'.format(p.pid, p.parent, p.age, p.command) for p in processes))
            for process in processes:
                sample = ['/usr/bin/sample', str(process.pid), '2', '-file', '/dev/stdout']
                probes.append((path('{}-{}-sample.txt'.format(process.name, process.pid)), [sample, ['/usr/bin/sudo', '-n'] + sample], 60))
            self._run_probes(probes)
        finally:
            if system_lock.acquired:
                system_lock.release()
        if stop:
            summarize('\nThe wait {}.\n'.format('ended at {}'.format(stop.time) if stop.is_set() else 'was still going on at {}'.format(self._now())))

    @staticmethod
    def _read(path):
        try:
            with open(path, encoding='utf-8', errors='replace') as file:
                return file.read()
        except FileNotFoundError:
            return ''

    @staticmethod
    def _write_python_stacks(file):
        names = {thread.ident: thread.name for thread in threading.enumerate()}
        for identifier, frame in sys._current_frames().items():
            file.write('Thread {} ({}):\n{}\n'.format(identifier, names.get(identifier, 'unknown'), ''.join(traceback.format_stack(frame))))

    @staticmethod
    def _run_probes(probes):
        """Runs (output path, commands, seconds) probes at the same time. A later command only runs if the one before it failed."""
        running = [_Probe(*probe) for probe in probes]
        pause = threading.Event()
        while running:
            running = [probe for probe in running if probe.is_running()]
            if running:
                pause.wait(0.05)

    @classmethod
    def _processes_to_sample(cls, listing, elapsed=0, udid=None, pids=(), include_services=True):
        processes = {}
        children = collections.defaultdict(list)
        for match in filter(None, map(cls.PS_LINE.match, listing.splitlines())):
            days, hours, minutes, seconds = (int(value or 0) for value in match.group(3, 4, 5, 6))
            command = match.group(7)
            # Simulator runtimes have a space in their path.
            name = os.path.basename(re.match(r'(?:/.*?RuntimeRoot)?\S*', command).group())
            process = Process(int(match.group(1)), int(match.group(2)), ((days * 24 + hours) * 60 + minutes) * 60 + seconds, name, command)
            processes[process.pid] = process
            children[process.parent].append(process)

        def descendants(pid):
            for child in children[pid]:
                if child.name not in cls.PROBE_TOOLS:
                    yield child
                    yield from descendants(child.pid)

        def named(name, candidates=processes.values()):
            return [process for process in candidates if name in process.name]

        own = sorted(descendants(os.getpid()), key=lambda process: process.age)
        device_launchd = [process for process in named('launchd_sim') if not udid or udid in process.command]
        spawned = sorted((child for launchd in device_launchd for child in children[launchd.pid]), key=lambda process: -process.age)
        services = [
            *named('CoreSimulatorService'),
            *named('simdiskimaged'),
            *sorted(named('diskimagesiod'), key=lambda process: process.age)[:2],
        ]
        # The test servers are also descendants of this process, so the likely culprits come before other descendants.
        kinds = [
            [processes.get(pid, Process(pid, None, None, 'process', '')) for pid in pids],
            [process for process in own if process.name in ('simctl', 'xcrun')],
            named('xpcproxy', spawned),
            services if include_services else [],
            device_launchd,
            [process for process in spawned if process.age <= elapsed + 5],
            own,
        ]
        chosen = {process.pid: process for kind in kinds for process in kind[:cls.MAX_SAMPLES_OF_A_KIND]}
        return list(chosen.values())[:cls.MAX_SAMPLES]


class _Probe(object):
    def __init__(self, path, commands, seconds):
        self._path = path
        self._commands = list(commands)
        self._seconds = seconds
        self._process = None
        self._deadline = 0

    def _start_next(self):
        self._deadline = time.monotonic() + self._seconds
        try:
            with open(self._path, 'ab') as output:
                self._process = subprocess.Popen(self._commands.pop(0), stdin=subprocess.DEVNULL, stdout=output, stderr=subprocess.STDOUT)
        except OSError as error:
            self._note(error)

    def _note(self, message):
        with open(self._path, 'a') as output:
            output.write('{}\n'.format(message))

    def is_running(self):
        if self._process:
            exit_code = self._process.poll()
            if exit_code is None:
                if time.monotonic() < self._deadline:
                    return True
                self._note('Stopped after {}s'.format(self._seconds))
                try:
                    self._process.kill()
                except PermissionError:
                    pass
                return False
            if exit_code == 0:
                return False
            self._process = None
        if not self._commands:
            return False
        self._start_next()
        return True
