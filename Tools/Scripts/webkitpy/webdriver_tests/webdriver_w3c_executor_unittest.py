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

import unittest
from unittest import mock

# Puts the WPT webdriver client on the path.
from webkitpy.webdriver_tests import webdriver_w3c_executor
from webkitpy.webdriver_tests.webdriver_w3c_executor import WebDriverW3CExecutor

from webdriver.transport import HTTPWireProtocol  # noqa: E402


class ReportingLaunchesTest(unittest.TestCase):

    def setUp(self):
        self.sent = []
        self.reports = []
        self.error = None

        def send(protocol, method, uri, body=None, **kwargs):
            self.sent.append((method, uri))
            self.reports.append('sent')
            if self.error:
                raise self.error
            return 'response'

        patcher = mock.patch.object(HTTPWireProtocol, 'send', send)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.send = send
        self.protocol = HTTPWireProtocol('127.0.0.1', 4444)

    def test_new_session(self):
        with WebDriverW3CExecutor._reporting_launches(self.reports.append):
            self.assertEqual(self.protocol.send('POST', 'session', {'capabilities': {}}), 'response')
            self.protocol.send('POST', '/session/')
        self.assertEqual(self.sent, [('POST', 'session'), ('POST', '/session/')])
        self.assertEqual(self.reports, [('launch', 'start', 0), 'sent', ('launch', 'end', 0), ('launch', 'start', 1), 'sent', ('launch', 'end', 1)])

    def test_other_commands(self):
        with WebDriverW3CExecutor._reporting_launches(self.reports.append):
            self.protocol.send('GET', 'session/1234/url')
            self.protocol.send('POST', 'session/1234/url', {'url': 'about:blank'})
            self.protocol.send('DELETE', 'session/1234')
            self.protocol.send('GET', 'status')
        self.assertEqual(len(self.sent), 4)
        self.assertEqual(self.reports, ['sent'] * 4)

    def test_failed_new_session(self):
        # Like when the driver goes away. The launch ends anyway.
        self.error = ConnectionError()
        with WebDriverW3CExecutor._reporting_launches(self.reports.append):
            with self.assertRaises(ConnectionError):
                self.protocol.send('POST', 'session')
        self.assertEqual(self.reports, [('launch', 'start', 0), 'sent', ('launch', 'end', 0)])

    def test_restores_send(self):
        with WebDriverW3CExecutor._reporting_launches(self.reports.append):
            self.assertIsNot(HTTPWireProtocol.send, self.send)
        self.assertIs(HTTPWireProtocol.send, self.send)


class TeardownTest(unittest.TestCase):

    def setUp(self):
        self.executor = WebDriverW3CExecutor.__new__(WebDriverW3CExecutor)
        self.executor.protocol = None
        self.executor._test_process = mock.Mock()
        self.executor.browser = mock.Mock()
        self.executor.browser.stop.return_value = True

    def test_teardown_stops_test_process_and_browser(self):
        test_process = self.executor._test_process
        with mock.patch.object(webdriver_w3c_executor, '_log') as log:
            self.executor.teardown()
        log.error.assert_not_called()
        test_process.stop.assert_called_once_with()
        self.assertIsNone(self.executor._test_process)
        self.executor.browser.stop.assert_called_once_with(force=True)

    def test_teardown_stops_browser_when_test_process_stop_raises(self):
        self.executor._test_process.stop.side_effect = RuntimeError('test process stop failure')
        with self.assertRaisesRegex(RuntimeError, 'test process stop failure'):
            self.executor.teardown()
        self.executor.browser.stop.assert_called_once_with(force=True)
        self.assertIsNone(self.executor._test_process)

    def test_teardown_stops_browser_when_protocol_teardown_raises(self):
        self.executor.protocol = mock.Mock()
        self.executor.protocol.teardown.side_effect = RuntimeError('protocol teardown failure')
        with self.assertRaisesRegex(RuntimeError, 'protocol teardown failure'):
            self.executor.teardown()
        self.executor.browser.stop.assert_called_once_with(force=True)

    def test_teardown_logs_when_browser_stop_fails(self):
        self.executor.browser.stop.return_value = False
        self.executor.browser.pid = 4321
        with self.assertLogs('webkitpy.webdriver_tests.webdriver_w3c_executor', level='ERROR') as logs:
            self.executor.teardown()
        self.assertTrue(any('4321' in line and 'still running' in line for line in logs.output), logs.output)

    def test_teardown_forgets_port_and_reports_stopped_driver(self):
        self.executor.driver_left_running = True
        self.executor.teardown()
        self.executor.browser.forget_port.assert_called_once_with()
        self.assertIs(self.executor.driver_left_running, False)

    def test_teardown_reports_driver_left_running(self):
        self.executor.driver_left_running = False
        self.executor.browser.stop.return_value = False
        with self.assertLogs('webkitpy.webdriver_tests.webdriver_w3c_executor', level='ERROR'):
            self.executor.teardown()
        self.executor.browser.forget_port.assert_called_once_with()
        self.assertIs(self.executor.driver_left_running, True)

    def test_teardown_reports_driver_left_running_when_browser_stop_raises(self):
        self.executor.driver_left_running = False
        self.executor.browser.stop.side_effect = RuntimeError('browser stop failure')
        with self.assertRaisesRegex(RuntimeError, 'browser stop failure'):
            self.executor.teardown()
        self.executor.browser.forget_port.assert_called_once_with()
        self.assertIs(self.executor.driver_left_running, True)


class RestartDriverTest(unittest.TestCase):

    def setUp(self):
        self.executor = WebDriverW3CExecutor.__new__(WebDriverW3CExecutor)
        self.executor.browser = mock.Mock()
        self.executor.browser.stop.return_value = True

    def test_restart_driver_forgets_port_before_starting(self):
        self.executor._restart_driver()
        self.assertEqual(self.executor.browser.mock_calls, [mock.call.stop(force=True), mock.call.forget_port(), mock.call.start(None)])

    def test_restart_driver_raises_when_driver_left_running(self):
        self.executor.driver_left_running = False
        self.executor.browser.stop.return_value = False
        self.executor.browser.pid = 4321
        with self.assertRaisesRegex(RuntimeError, 'still running'):
            self.executor._restart_driver()
        self.assertIs(self.executor.driver_left_running, True)
        self.executor.browser.start.assert_not_called()


class WebKitDriverBrowserTest(unittest.TestCase):

    def test_forget_port_picks_a_new_port(self):
        browser = webdriver_w3c_executor.WebKitDriverBrowser(mock.Mock(), webdriver_binary='WebKitWebDriver')
        with mock.patch.object(webdriver_w3c_executor, 'get_free_port', side_effect=[5555, 6666]):
            self.assertEqual(browser.port, 5555)
            self.assertEqual(browser.port, 5555)
            browser.forget_port()
            self.assertEqual(browser.port, 6666)
            self.assertIn('--port=6666', browser.make_command())
