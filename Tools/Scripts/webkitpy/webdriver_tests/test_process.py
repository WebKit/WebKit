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

import faulthandler
import io
import logging
import multiprocessing
import os
import signal
import sys
import tempfile
import threading
import time

_log = logging.getLogger(__name__)


class TestProcess(object):
    """Runs test files with pytest in a separate process, one file at a time, and enforces a deadline for each subtest.

    When a subtest doesn't finish in time, the test process prints the stacks of its threads and is killed, restart()
    is called (for example, to restart the WebDriver driver and the browser it controls), and the rest of the test file
    runs in a new test process. Nothing is interrupted inside the test process, so an asyncio event loop there can't
    be left in a bad state, and a hang in a fixture times out just like a hang in a test.

    Launching the browser doesn't count against the time of the subtest that does it: the first launch of a newly
    built browser can take much longer than later ones, for example while the system checks the new executables.
    A launch gets the deadline of the time outside of subtests instead.

    A test file can also be stopped when it turns out to be one of those that can't run alongside other test files.
    The test process reports that and waits, and it's killed and replaced as after a timeout. Its caller then runs the
    file again, the way it has to run.

    The test process sends its output and logging to this process, which writes them out as its own: this process
    may be a worker of a parallel run, which sends them on to the main process through queues, and a test process
    that's killed while it uses one of those can leave it locked.
    """

    STOP_TIMEOUT_SECONDS = 10
    POLL_SECONDS = 1
    # Outside of subtests, pytest starts up and collects the test file, and in the end, the WebDriver tests end their
    # session in pytest_sessionfinish. That can take longer than a subtest on a loaded bot.
    OUTSIDE_OF_SUBTESTS_TIMEOUT_SECONDS = 60
    STACK_DUMP_SECONDS = 1

    def __init__(self, run_file, timeout, restart=None):
        # run_file(path, deselected, report) runs in the test process. It runs the test file at path with
        # pytest_runner.run(), passing deselected and report on, and returns its harness result. It also reports
        # ('launch', 'start', id) and ('launch', 'end', id) around each launch of the browser, with an id of its choice.
        # When the test file turns out to be one that can't run alongside other test files, it reports ('serial', reason)
        # and waits for the test process to be stopped. A timeout of 0 means no deadlines.
        self._run_file = run_file
        self._timeout = timeout
        self._timeout_outside_of_subtests = max(timeout, self.OUTSIDE_OF_SUBTESTS_TIMEOUT_SECONDS) if timeout else 0
        self._restart = restart
        self._process = None
        self._tests = None
        self._events = None
        # Where the test process writes its stacks for _dump_stacks().
        self._stacks = None
        # The streams where the test process wrote part of a line, and not its end yet.
        self._unfinished_lines = set()
        # The browser launches during the last run(), and the seconds they took.
        self.launch_count = 0
        self.launch_seconds = 0
        self._launch_start_times = {}

    def start(self):
        # New connections every time, because a killed process can leave them in a bad state.
        if self._events is not None:
            self._events.close()
        # The test process starts as a copy of this one, so run_file can be any callable.
        context = multiprocessing.get_context('fork')
        self._tests = context.Queue()
        # Not a Queue, which sends from a background thread, so that the events a test process sent before it crashed
        # aren't lost.
        self._events, events_writer = context.Pipe(duplex=False)
        if self._stacks is None:
            self._stacks = tempfile.TemporaryFile(mode='w+')
        process = context.Process(target=TestProcess._main, args=(self._run_file, self._tests, events_writer, self._stacks))
        process.start()
        # Only a process that started can be stopped.
        self._process = process
        # When the test process exits, reading gets to the end of the pipe, instead of waiting for the rest of an event.
        events_writer.close()

    def stop(self):
        if self._process is None:
            return
        self._tests.put(None)
        self._process.join(self.STOP_TIMEOUT_SECONDS)
        if self._process.is_alive():
            self._kill()
        self._events.close()
        self._events = None
        self._process = None
        self._stacks.close()
        self._stacks = None

    def run(self, path):
        results = []
        started = []
        self.launch_count = 0
        self.launch_seconds = 0
        while True:
            self._launch_start_times = {}
            self._tests.put((path, list(started)))
            outcome = self._wait(results, started)
            # A test process that stopped in the middle of a line, like the name of a subtest that timed out, won't end
            # it. End it before the messages about why the test process stopped.
            self._end_unfinished_lines()
            if outcome[0] == 'done':
                return outcome[1], results
            if outcome[0] == 'serial':
                # The test process is waiting, before it does what it can't do alongside other test files. The file
                # will run again from its start, so its browser and test process aren't needed any more.
                self._kill()
                restart_error = self._start_over()
                if restart_error is not None:
                    return ('ERROR', 'Stopped before %s, and the restart failed: %s' % (outcome[1], restart_error)), results
                return ('SERIAL', outcome[1]), results

            _, subtest, phase, expected, timeout = outcome
            exit_code = self._process.exitcode
            if exit_code is None:
                problem = 'Timeout (>%ss)' % timeout
                _log.error('%s in %s, printing the stacks of the test process and restarting it' % (problem, subtest or path))
                self._dump_stacks()
            else:
                problem = 'The test process exited with status %d' % exit_code
                _log.error('%s while running %s, restarting it' % (problem, subtest or path))
            self._kill()
            if subtest is not None:
                results.append(self._result_for_unfinished_subtest(subtest, phase, expected, problem, exit_code is None))

            restart_error = self._start_over()
            if restart_error is not None:
                return ('ERROR', '%s, and the restart failed: %s' % (problem, restart_error)), results
            if subtest is None:
                return ('ERROR', '%s outside of any subtest' % problem), results

    def _start_over(self):
        # Returns the error if the restart failed. The new test process starts either way.
        restart_error = None
        if self._restart:
            try:
                self._restart()
            except Exception as error:
                _log.error('The restart failed: %s' % error)
                restart_error = error
        self.start()
        return restart_error

    @staticmethod
    def _main(run_file, tests, events, stacks):
        # For _dump_stacks(). The handler runs outside of Python code, so it works even when the test is stuck.
        faulthandler.register(signal.SIGUSR1, file=stacks, all_threads=True)
        # Inherited from run-webdriver-tests, which exits through its cleanup on SIGTERM. The test process has
        # nothing to clean up. A worker of a parallel run also only notes SIGINT, but pytest stops on it.
        signal.signal(signal.SIGTERM, signal.SIG_DFL)
        signal.signal(signal.SIGINT, signal.default_int_handler)
        # Launches can be reported from other threads, and a large event is written to the pipe in more than one part.
        lock = threading.Lock()
        # Finalizers that garbage collection runs while this thread sends an event can log or write to stderr. What
        # they report is sent afterwards, since sending it right away would wait for the lock that this thread holds.
        sending = threading.local()
        deferred = []

        def report(event):
            if getattr(sending, 'active', False):
                deferred.append(event)
                return
            sending.active = True
            try:
                with lock:
                    events.send(event)
                    while deferred:
                        events.send(deferred.pop(0))
            finally:
                sending.active = False

        sys.stdout = _ForwardedStream('stdout', sys.stdout.isatty(), report)
        sys.stderr = _ForwardedStream('stderr', sys.stderr.isatty(), report)
        logger = logging.getLogger()
        for handler in list(logger.handlers):
            logger.removeHandler(handler)
        logger.addHandler(_ForwardedLogHandler(report))

        while True:
            test = tests.get()
            if test is None:
                return
            path, deselected = test
            report(('done', run_file(path, deselected, report)))

    def _wait(self, results, started):
        subtest = phase = expected = None
        timeout = self._timeout_outside_of_subtests
        deadline = time.monotonic() + timeout if timeout else None
        # The launches under way in the current subtest, or outside of subtests, which can overlap, for example in
        # different threads of a test. While there are any, the time that was left before the first of them, and the
        # timeout to report after them.
        launches = set()
        after_launch = None
        while True:
            # Wake up regularly to notice if the test process exited.
            wait = self.POLL_SECONDS if deadline is None else max(0, min(self.POLL_SECONDS, deadline - time.monotonic()))
            if not self._events.poll(wait):
                if not self._process.is_alive() or (deadline is not None and time.monotonic() >= deadline):
                    return ('unfinished', subtest, phase, expected, timeout)
                continue
            try:
                event = self._events.recv()
            except (EOFError, OSError):
                # The test process exited, maybe while sending an event. All the events it sent before were read.
                self._process.join(self.STOP_TIMEOUT_SECONDS)
                return ('unfinished', subtest, phase, expected, timeout)

            kind = event[0]
            if kind == 'start':
                _, subtest, timeout, expected = event
                phase = None
                started.append(subtest)
                # A launch that's still under way, for example in a thread that a subtest left behind, belongs to an
                # earlier subtest, so its end mustn't give this one any time.
                launches.clear()
                after_launch = None
            elif kind == 'phase':
                phase = event[1]
                continue
            elif kind == 'result':
                results.append(event[1])
                continue
            elif kind == 'output':
                _, name, text = event
                stream = sys.stderr if name == 'stderr' else sys.stdout
                stream.write(text)
                # In a worker of a parallel run, flushing sends what's written as a line of its own, so wait for the end
                # of the line, where pytest's verbose output for a subtest is written in parts.
                if text.endswith('\n'):
                    stream.flush()
                    self._unfinished_lines.discard(name)
                else:
                    self._unfinished_lines.add(name)
                continue
            elif kind == 'log':
                _, level, name, message = event
                logging.getLogger(name).log(level, message)
                continue
            elif kind == 'serial':
                return ('serial', event[1])
            elif kind == 'launch':
                _, what, launch = event
                if what == 'start':
                    self._launch_start_times[launch] = time.monotonic()
                elif launch in self._launch_start_times:
                    self.launch_count += 1
                    self.launch_seconds += time.monotonic() - self._launch_start_times.pop(launch)
                if deadline is None:
                    continue
                if what == 'start':
                    launches.add(launch)
                    if len(launches) > 1:
                        continue
                    after_launch = (deadline - time.monotonic(), timeout)
                    timeout = self._timeout_outside_of_subtests
                else:
                    if launch not in launches:
                        continue
                    launches.remove(launch)
                    if launches:
                        continue
                    # The subtest gets the time it had left before the first launch.
                    time_left, timeout = after_launch
                    after_launch = None
                    deadline = time.monotonic() + time_left
                    continue
            elif kind == 'finish':
                subtest = None
                timeout = self._timeout_outside_of_subtests
                launches.clear()
                after_launch = None
            elif kind == 'done':
                return ('done', event[1])
            deadline = time.monotonic() + timeout if timeout else None

    def _end_unfinished_lines(self):
        for name in sorted(self._unfinished_lines):
            stream = sys.stderr if name == 'stderr' else sys.stdout
            stream.write('\n')
            stream.flush()
        self._unfinished_lines.clear()

    def _dump_stacks(self):
        # The test process writes them to a file, not to the stderr it shares with this process: in a worker of a parallel
        # run, they'd be spliced into what other workers write at the same time. Give it a moment before it's killed.
        self._stacks.seek(0)
        self._stacks.truncate()
        os.kill(self._process.pid, signal.SIGUSR1)
        time.sleep(self.STACK_DUMP_SECONDS)
        self._stacks.seek(0)
        sys.stderr.write(self._stacks.read())
        sys.stderr.flush()

    def _kill(self):
        self._process.kill()
        self._process.join()

    @staticmethod
    def _result_for_unfinished_subtest(subtest, phase, expected, problem, timed_out):
        # The same results as when pytest-timeout interrupts a subtest. A subtest that's expected to fail or time out is
        # marked xfail, which covers its setup and teardown too, so only a subtest without such an expectation gets an
        # error for a timeout there.
        if timed_out:
            if 'TIMEOUT' in expected:
                return (subtest, 'XFAIL', None, None)
            if 'FAIL' in expected or phase == 'call':
                return (subtest, 'TIMEOUT', None, problem)
        return (subtest, 'ERROR', '%s error' % (phase or 'setup'), problem)


class _ForwardedStream(io.TextIOBase):
    """Sends what's written to it from the test process as ('output', name, text) events."""

    encoding = 'utf-8'

    def __init__(self, name, isatty, report):
        self._name = name
        self._isatty = isatty
        self._report = report

    def write(self, text):
        if text:
            self._report(('output', self._name, text))
        return len(text)

    def writable(self):
        return True

    def isatty(self):
        return self._isatty


class _ForwardedLogHandler(logging.Handler):
    """Sends log records from the test process as ('log', level, logger name, message) events."""

    def __init__(self, report):
        super().__init__()
        self._report = report

    def emit(self, record):
        try:
            message = record.getMessage()
            if record.exc_info:
                message += '\n' + logging.Formatter().formatException(record.exc_info)
            self._report(('log', record.levelno, record.name, message))
        except Exception:
            self.handleError(record)
