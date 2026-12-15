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

import contextlib
import io
import unittest
from unittest import mock

from webkitpy.common.host_mock import MockHost
from webkitpy.layout_tests.servers import run_webkit_httpd
from webkitpy.layout_tests.servers.server_lock_unittest import FakeServerLocks, busy


class FlushCountingStringIO(io.StringIO):
    flushes = 0

    def flush(self):
        self.flushes += 1
        super().flush()


class RunWebKitHttpdTests(unittest.TestCase):
    def _run(self, *arguments, failures=None):
        self.events = []
        self.locks = FakeServerLocks(self.events, failures=failures)

        host = MockHost()
        host.make_file_lock = self.locks.make_file_lock
        port = host.port_factory.get('test-mac-leopard')
        for name, label in (('http_server', 'http'), ('websocket_server', 'websocket'), ('web_platform_test_server', 'wpt')):
            setattr(port, 'start_' + name, lambda *args, label=label, **kwargs: self.events.append('start ' + label))
            setattr(port, 'stop_' + name, lambda label=label: self.events.append('stop ' + label))
        host.port_factory.get = lambda platform, options=None: port

        def interrupted(path):
            self.events.append('serving')
            raise KeyboardInterrupt()
            yield

        options, _ = run_webkit_httpd.parse_args(['--platform', 'test-mac-leopard'] + list(arguments))
        self.stdout = FlushCountingStringIO()
        with mock.patch.object(run_webkit_httpd, 'follow_file', interrupted), \
                mock.patch.object(run_webkit_httpd.web_platform_test_server, 'base_url_list', lambda port: ['http://localhost:8800/']), \
                mock.patch('time.sleep'), contextlib.redirect_stdout(self.stdout):
            run_webkit_httpd.run_server_with_log_file(host, options, self.stdout, io.StringIO(), '/tmp/log')

    def test_locks_are_held_only_while_starting(self):
        self._run('--no-wpt')
        self.assertEqual(self.events, ['acquire http', 'start http', 'start websocket', 'release http', 'serving', 'stop http', 'stop websocket'])

    def test_takes_the_lock_of_each_server_it_starts_in_the_order_run_webkit_tests_does(self):
        self._run()
        self.assertEqual(self.events, [
            'acquire http', 'acquire wpt', 'start wpt', 'start http', 'start websocket', 'release wpt', 'release http',
            'serving', 'stop wpt', 'stop http', 'stop websocket'])

    def test_does_not_take_the_http_lock_without_httpd(self):
        self._run('--no-httpd')
        self.assertEqual(self.events, ['acquire wpt', 'start wpt', 'release wpt', 'serving', 'stop wpt'])

    def test_waits_for_a_running_test_run_before_starting(self):
        self._run('--no-wpt', failures={'http': [busy()]})
        self.assertEqual(self.events[:3], ['busy http', 'acquire http', 'start http'])
        self.assertIn('Waiting for another test run', self.stdout.getvalue())
        self.assertGreaterEqual(self.stdout.flushes, 1)

    def test_interrupt_while_waiting_starts_nothing_and_lets_go_of_what_it_has(self):
        self._run(failures={'wpt': [KeyboardInterrupt()]})
        self.assertEqual(self.events, ['acquire http', 'busy wpt', 'release http'])
