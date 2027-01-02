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

import asyncio
import unittest
from unittest import mock

# Puts the WPT webdriver client on the path.
from webkitpy.webdriver_tests.webdriver_w3c_executor import DriverOutputHandler, WebDriverW3CExecutor, alone_reason_for_bidi_command, alone_reason_for_command

from webdriver.bidi.client import BidiSession  # noqa: E402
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


class DriverOutputHandlerTest(unittest.TestCase):

    def test_last_lines(self):
        # start() passes the lines from before it on again, but they're kept once.
        handler = DriverOutputHandler(mock.Mock(), ['minidriver'])
        handler.after_process_start(1234)
        handler(b'before')
        handler.start()
        handler(b'after')
        self.assertEqual(list(handler.last_lines), ['before', 'after'])


class AloneCommandsTest(unittest.TestCase):

    def test_fullscreen_window(self):
        self.assertEqual(alone_reason_for_command('POST', '/session/1234/window/fullscreen'), 'Fullscreen Window')
        self.assertEqual(alone_reason_for_command('POST', 'session/1234/window/fullscreen'), 'Fullscreen Window')

    def test_maximize_window(self):
        self.assertEqual(alone_reason_for_command('POST', '/session/1234/window/maximize'), 'Maximize Window')

    def test_other_window_commands(self):
        # They only change the test's own window.
        self.assertIsNone(alone_reason_for_command('POST', '/session/1234/window/minimize'))
        self.assertIsNone(alone_reason_for_command('POST', '/session/1234/window/rect'))
        self.assertIsNone(alone_reason_for_command('GET', '/session/1234/window/rect'))
        self.assertIsNone(alone_reason_for_command('POST', '/session/1234/window'))

    def test_other_commands(self):
        self.assertIsNone(alone_reason_for_command('POST', 'session'))
        self.assertIsNone(alone_reason_for_command('GET', 'status'))
        self.assertIsNone(alone_reason_for_command('DELETE', '/session/1234'))
        self.assertIsNone(alone_reason_for_command('GET', '/session/1234/screenshot'))

    def test_client_window_state(self):
        self.assertEqual(alone_reason_for_bidi_command('browser.setClientWindowState', {'clientWindow': 'a', 'state': 'fullscreen'}), 'browser.setClientWindowState to fullscreen')
        self.assertEqual(alone_reason_for_bidi_command('browser.setClientWindowState', {'clientWindow': 'a', 'state': 'maximized'}), 'browser.setClientWindowState to maximized')
        for state in ['minimized', 'normal']:
            self.assertIsNone(alone_reason_for_bidi_command('browser.setClientWindowState', {'clientWindow': 'a', 'state': state}))

    def test_other_bidi_commands(self):
        self.assertIsNone(alone_reason_for_bidi_command('browsingContext.setViewport', {'context': 'a', 'viewport': {'width': 2000, 'height': 2000}}))
        self.assertIsNone(alone_reason_for_bidi_command('browsingContext.create', {'type': 'window'}))


class StoppingAloneCommandsTest(unittest.TestCase):

    class Stopped(Exception):
        pass

    def setUp(self):
        self.sent = []
        self.reports = []

        def send(protocol, method, uri, body=None, **kwargs):
            self.sent.append((method, uri))
            return 'response'

        async def send_command(session, method, params):
            self.sent.append((method, params.get('state')))
            return 'future'

        for owner, name, replacement in [(HTTPWireProtocol, 'send', send), (BidiSession, 'send_command', send_command)]:
            patcher = mock.patch.object(owner, name, replacement)
            patcher.start()
            self.addCleanup(patcher.stop)
        self.send = send
        self.send_command = send_command
        self.protocol = HTTPWireProtocol('127.0.0.1', 4444)

    def report(self, event):
        # Instead of the test process waiting to be stopped.
        self.reports.append(event)
        raise self.Stopped()

    def test_alone_commands(self):
        with WebDriverW3CExecutor._stopping_alone_commands(self.report):
            for command in ['fullscreen', 'maximize']:
                with self.assertRaises(self.Stopped):
                    self.protocol.send('POST', 'session/1234/window/' + command, {})
        self.assertEqual(self.sent, [])
        self.assertEqual(self.reports, [('serial', 'Fullscreen Window'), ('serial', 'Maximize Window')])

    def test_other_commands(self):
        with WebDriverW3CExecutor._stopping_alone_commands(self.report):
            self.assertEqual(self.protocol.send('POST', 'session/1234/window/minimize', {}), 'response')
            self.protocol.send('POST', 'session/1234/window/rect', {'width': 2000, 'height': 2000})
        self.assertEqual(self.sent, [('POST', 'session/1234/window/minimize'), ('POST', 'session/1234/window/rect')])
        self.assertEqual(self.reports, [])

    def test_bidi_commands(self):
        session = BidiSession.__new__(BidiSession)
        with WebDriverW3CExecutor._stopping_alone_commands(self.report):
            self.assertEqual(asyncio.run(session.send_command('browser.setClientWindowState', {'state': 'minimized'})), 'future')
            with self.assertRaises(self.Stopped):
                asyncio.run(session.send_command('browser.setClientWindowState', {'state': 'fullscreen'}))
        self.assertEqual(self.sent, [('browser.setClientWindowState', 'minimized')])
        self.assertEqual(self.reports, [('serial', 'browser.setClientWindowState to fullscreen')])

    def test_restores_send(self):
        with WebDriverW3CExecutor._stopping_alone_commands(self.report):
            self.assertIsNot(HTTPWireProtocol.send, self.send)
            self.assertIsNot(BidiSession.send_command, self.send_command)
        self.assertIs(HTTPWireProtocol.send, self.send)
        self.assertIs(BidiSession.send_command, self.send_command)
