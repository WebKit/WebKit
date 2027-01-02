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

import collections
import contextlib
import itertools
import logging
import os
import json
import sys
import threading

from webkitpy.common.system.filesystem import FileSystem
from webkitpy.common.webkit_finder import WebKitFinder
from webkitpy.webdriver_tests.test_process import TestProcess

from mozlog import structuredlog

w3c_tools_dir = WebKitFinder(FileSystem()).path_from_webkit_base('WebDriverTests', 'imported', 'w3c', 'tools')


def _ensure_directory_in_path(directory):
    if not directory in sys.path:
        sys.path.insert(0, directory)
_ensure_directory_in_path(os.path.join(w3c_tools_dir, 'webdriver'))
_ensure_directory_in_path(os.path.join(w3c_tools_dir, 'wptrunner'))

from wptrunner.executors.base import PytestExecutor  # noqa
from wptrunner.browsers.base import OutputHandler, OutputHandlerState, WebDriverBrowser  # noqa

pytest_runner = None


def do_delayed_imports():
    global pytest_runner
    import webkitpy.webdriver_tests.pytest_runner as pytest_runner


_log = logging.getLogger(__name__)


class MessageLogger(object):

    def __init__(self, message_func):
        self.name = 'WebKit WebDriver WPT logger'
        self.send_message = message_func

    def _log_data(self, action, **kwargs):
        self.send_message('log', action, kwargs)

    def process_output(self, process, data, command):
        self._log_data('process_output', process=process, data=data, command=command)


class TestRunner(object):

    def __init__(self):
        self.logger = MessageLogger(self.send_message)
        structuredlog.set_default_logger(self.logger)

    def send_message(self, command, *args):
        if command == 'log':
            self._log(*args)

    def _log(self, level, details):
        if level == 'process_output':
            self._process_output(details['process'], details['command'], details['data'])
            return

        if not 'message' in details:
            return
        message = details['message']
        if level == 'info':
            _log.info(message)
        elif level == 'debug':
            _log.debug(message)
        elif level == 'error':
            _log.error(message)
        elif level == 'criticial':
            _log.critical(message)
        elif level == 'warning':
            _log.warning(message)

    def _process_output(self, pid, command, data):
        _log.debug('(%s:%d): %s' % (os.path.basename(command).split()[0], pid, data))


def _log_func(level_name):
    def log(self, message):
        self._log_data(level_name.lower(), message=message)
    log.__name__ = str(level_name).lower()
    return log

# Create all the methods on StructuredLog for debug levels.
for level_name in structuredlog.log_levels:
    setattr(MessageLogger, level_name.lower(), _log_func(level_name))


class DriverOutputHandler(OutputHandler):
    """Logs the driver's output, like OutputHandler, and keeps its last lines, to tell why it didn't start."""

    LINE_COUNT = 20

    def __init__(self, logger, command):
        super().__init__(logger, command)
        self.last_lines = collections.deque(maxlen=self.LINE_COUNT)
        self._replaying_thread = None

    def start(self, **kwargs):
        # This passes the lines that came before it to __call__ again, on this thread. New lines keep coming on the thread
        # that reads the driver's output meanwhile.
        self._replaying_thread = threading.get_ident()
        try:
            super().start(**kwargs)
        finally:
            self._replaying_thread = None

    def __call__(self, line):
        if threading.get_ident() != self._replaying_thread:
            self.last_lines.append(line.decode('utf8', 'replace'))
        super().__call__(line)


class WebKitDriverBrowser(WebDriverBrowser):
    test_env = None

    def __init__(self, logger, binary=None, webdriver_binary=None, webdriver_args=None, host="127.0.0.1", port=None, base_path="/", env=None, supports_pac=True, **kwargs):
        WebDriverBrowser.__init__(self, logger, binary, webdriver_binary, webdriver_args, host, port, base_path, self.test_env, supports_pac, manager_number=0)
        self.output_handler = None

    def make_command(self):
        return [self.webdriver_binary, f"--port={self.port}"] + self.webdriver_args

    def create_output_handler(self, cmd):
        self.output_handler = DriverOutputHandler(self.logger, cmd)
        return self.output_handler

    def forget_port(self):
        # The next start gets another free port.
        self._port = None


# Test files that send one of these have to run alone, with no other test files running. A window in fullscreen has a
# Space of its own, and the screen shows only that Space: while the screen switches to it and back, captures of other
# windows, like Take Screenshot, come out wrong. Maximizing depends on the part of the screen that windows can use: each
# browser has an icon in the Dock, and a full Dock changes size whenever a browser launches or quits.
ALONE_COMMANDS = {
    ('POST', 'window/fullscreen'): 'Fullscreen Window',
    ('POST', 'window/maximize'): 'Maximize Window',
}
ALONE_BIDI_COMMANDS = {
    ('browser.setClientWindowState', 'fullscreen'): 'browser.setClientWindowState to fullscreen',
    ('browser.setClientWindowState', 'maximized'): 'browser.setClientWindowState to maximized',
}


def alone_reason_for_command(method, uri):
    """The HTTP command, if test files that send it have to run alone."""
    # The URI is session/<session id>/<command>.
    path = uri.strip('/').split('/', 2)
    if len(path) < 3 or path[0] != 'session':
        return None
    return ALONE_COMMANDS.get((method, path[2]))


def alone_reason_for_bidi_command(method, params):
    """The BiDi command, if test files that send it have to run alone."""
    state = params.get('state')
    # Tests of invalid arguments send other types, like dictionaries, which can't be looked up.
    if not isinstance(state, str):
        return None
    return ALONE_BIDI_COMMANDS.get((method, state))


class WebDriverW3CExecutor(PytestExecutor):
    PYTEST_ARGS = ['--strict-markers', '-p', 'no:mozlog']
    DRIVER_START_ATTEMPTS = 3

    def __init__(self, driver, server, env, timeout, expectations, target_platform, parallel=False):
        WebKitDriverBrowser.test_env = env
        WebKitDriverBrowser.test_env.update(driver.browser_env())
        WebKitDriverBrowser.test_env['WEBKIT_TLS_CAFILE_PEM'] = server.cacert_pem_file()
        server_config = {'browser_host': server.host(),
                         'domains': {'': {'': server.host()},
                                     'alt': {'': server.alternate_host()}},
                         'ports': {'http': [server.http_port()],
                                   'https': [server.https_port()]},
                         'doc_root': server.document_root()}
        self.runner = TestRunner()
        browser = WebKitDriverBrowser(self.runner.logger, webdriver_binary=driver.binary_path())
        PytestExecutor.__init__(self, self.runner.logger, browser, server_config, driver.binary_path(), None, capabilities=driver.capabilities(), target_platform=target_platform)

        self._timeout = timeout
        self._expectations = expectations
        # With other executors running test files at the same time, a test file that sends a command that it can't send
        # alongside them is stopped.
        self._parallel = parallel
        self._test_process = None

    def setup(self):
        super(WebDriverW3CExecutor, self).setup(self.runner)
        try:
            self._start_browser()
            # When a subtest times out, the browser may be stuck too, for example showing a dialog.
            self._test_process = TestProcess(self._run_file, self._timeout, restart=self._restart_driver)
            self._test_process.start()
        except BaseException:
            # The driver has a process group of its own, so it would keep running, with its browser. A driver that wasn't
            # launched can't be stopped.
            if self.browser.is_alive():
                self.browser.stop(force=True)
            raise

    @classmethod
    def collect(cls, tests):
        # Collecting the tests imports pytest, its plugins and everything that the tests import, and AutoInstall may
        # have to download some of that. Do it before any test process is forked: a download in a test process
        # crashes on macOS, where looking up the system proxy settings isn't safe in a child of a multi-threaded process.
        do_delayed_imports()
        pytest_runner.collect(tests, cls.PYTEST_ARGS)

    def teardown(self):
        try:
            if self._test_process is not None:
                self._test_process.stop()
                self._test_process = None
            super(WebDriverW3CExecutor, self).teardown()
        finally:
            self.browser.stop(force=True)

    def _start_browser(self):
        # wptrunner picks a free port for the driver, but another process can take it before the driver listens on it.
        # That happens when several drivers start at once, in a parallel run, so try again with another port.
        # FIXME: If the other process is a driver that listens already, this connects to that one instead.
        for attempt in range(1, self.DRIVER_START_ATTEMPTS + 1):
            # A new port for restarts too: if another driver took the port, each restart would connect to that driver.
            self.browser.forget_port()
            try:
                # mozprocess looks up sys.stdout.buffer when it starts the driver, though it sends the driver's output
                # elsewhere. In a worker of a parallel run, sys.stdout sends what's written to the main process, and has
                # no buffer.
                with contextlib.redirect_stdout(sys.__stdout__):
                    self.browser.start(None)
                return
            except OSError as error:
                output_handler = self.browser.output_handler
                output = '\n'.join(output_handler.last_lines) if output_handler else ''
                _log.error("The driver didn't start on port %d (attempt %d of %d): %s%s" % (self.browser.port, attempt, self.DRIVER_START_ATTEMPTS, error, '. Its output ended with:\n' + output if output else ''))
                # Like when the executable is missing, a driver that wasn't launched can't be stopped, and there's no
                # point in trying again.
                if not output_handler or output_handler.state < OutputHandlerState.AFTER_PROCESS_START:
                    raise
                self.browser.stop(force=True)
                if attempt == self.DRIVER_START_ATTEMPTS:
                    raise

    def _restart_driver(self):
        # Stopping the driver also stops the browser it launched.
        self.browser.stop(force=True)
        self._start_browser()

    def _run_file(self, test, deselected, report):
        # Runs in the test process.
        if pytest_runner is None:
            do_delayed_imports()

        with pytest_runner.TemporaryDirectory() as cache_directory:
            config_path = os.path.join(cache_directory, 'wd_config.json')
            env = {'WDSPEC_CONFIG_FILE': config_path}

            config = {'host': self.browser.host,
                      'port': self.browser.port,
                      'capabilities': self.capabilities,
                      'webdriver': {'binary': self.browser.webdriver_binary},
                      'wptserve': self.server_config,
                      'timeout_multiplier': 1,
                      'target_platform': self.target_platform,
                      }
            with open(config_path, 'w') as f:
                json.dump(config, f)

            env.update(WebKitDriverBrowser.test_env)
            with self._reporting_launches(report), self._stopping_alone_commands(report) if self._parallel else contextlib.nullcontext():
                harness_result, _ = pytest_runner.run(test, self.PYTEST_ARGS, self._timeout, env, self._expectations, report=report, deselected=deselected)
            return harness_result

    @staticmethod
    @contextlib.contextmanager
    def _reporting_launches(report):
        # Runs in the test process. The driver launches the browser for each New Session command, and the tests send
        # every command through HTTPWireProtocol.send().
        from webdriver.transport import HTTPWireProtocol
        send = HTTPWireProtocol.send
        launches = itertools.count()

        def send_and_report_launch(protocol, method, uri, *args, **kwargs):
            if method != 'POST' or uri.strip('/') != 'session':
                return send(protocol, method, uri, *args, **kwargs)
            launch = next(launches)
            report(('launch', 'start', launch))
            try:
                return send(protocol, method, uri, *args, **kwargs)
            finally:
                report(('launch', 'end', launch))

        HTTPWireProtocol.send = send_and_report_launch
        try:
            yield
        finally:
            HTTPWireProtocol.send = send

    @staticmethod
    @contextlib.contextmanager
    def _stopping_alone_commands(report):
        # Runs in the test process. A command that the test file can't send with other tests running isn't sent: the test
        # process reports it, and waits to be stopped, so that the test file can run again alone.
        from webdriver.bidi.client import BidiSession
        from webdriver.transport import HTTPWireProtocol
        send = HTTPWireProtocol.send
        send_command = BidiSession.send_command

        def stop(reason):
            report(('serial', reason))
            threading.Event().wait()

        def send_unless_alone(protocol, method, uri, body=None, *args, **kwargs):
            reason = alone_reason_for_command(method, uri)
            if reason:
                stop(reason)
            return send(protocol, method, uri, body, *args, **kwargs)

        async def send_command_unless_alone(session, method, params):
            reason = alone_reason_for_bidi_command(method, params)
            if reason:
                stop(reason)
            return await send_command(session, method, params)

        HTTPWireProtocol.send = send_unless_alone
        BidiSession.send_command = send_command_unless_alone
        try:
            yield
        finally:
            HTTPWireProtocol.send = send
            BidiSession.send_command = send_command

    def run(self, test):
        return self._test_process.run(test)

    def launches(self):
        """How many times the last run() launched the browser, and the seconds that took."""
        return self._test_process.launch_count, self._test_process.launch_seconds
