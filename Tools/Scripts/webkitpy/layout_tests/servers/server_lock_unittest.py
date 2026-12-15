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

import errno
import tempfile
import types
import unittest
from unittest import mock

from webkitpy.common.host_mock import MockHost
from webkitpy.common.system.systemhost import SystemHost
from webkitpy.layout_tests.servers import http_server_base, server_lock
from webkitpy.layout_tests.servers.server_lock import ServerLock


class FakeServerLock(object):
    def __init__(self, events, label, failures=(), always_busy=False):
        self._events = events
        self._label = label
        self._failures = list(failures)
        self._always_busy = always_busy
        self.acquired = False

    def acquire(self):
        if self._always_busy:
            self._events.append('busy ' + self._label)
            raise busy()
        if self._failures:
            self._events.append('busy ' + self._label)
            raise self._failures.pop(0)
        self._events.append('acquire ' + self._label)
        self.acquired = True
        return True

    def release(self):
        self._events.append('release ' + self._label)
        self.acquired = False


class FakeServerLocks(object):
    def __init__(self, events, failures=None, always_busy=()):
        self.events = events
        self.requests = []
        self._failures = failures or {}
        self._always_busy = always_busy
        self._locks = {}

    def make_file_lock(self, path, timeout=20):
        self.requests.append((path, timeout))
        if path not in self._locks:
            label = path.rsplit('/', 1)[-1][len('layout-test-'):-len('-servers.lock')]
            self._locks[path] = FakeServerLock(self.events, label, self._failures.get(label, ()), label in self._always_busy)
        return self._locks[path]


def busy():
    return OSError(errno.EAGAIN, 'Resource temporarily unavailable')


class ServerLockTests(unittest.TestCase):
    def _port(self, failures=None, always_busy=()):
        self.events = []
        self.reports = []
        self.locks = FakeServerLocks(self.events, failures=failures, always_busy=always_busy)

        host = MockHost()
        host.make_file_lock = self.locks.make_file_lock
        return host.port_factory.get('test-mac-leopard')

    def _server_lock(self, name=ServerLock.HTTP, failures=None, always_busy=()):
        port = self._port(failures={name: failures} if failures else None, always_busy=always_busy)
        return ServerLock(port, name, report=self.reports.append)

    def test_acquire_and_release(self):
        lock = self._server_lock()
        self.assertFalse(lock.held)
        lock.acquire()
        self.assertTrue(lock.held)
        lock.release()
        self.assertFalse(lock.held)
        self.assertEqual(self.events, ['acquire http', 'release http'])

    def test_each_group_has_its_own_lock_file_in_the_machine_wide_directory(self):
        port = self._port()
        ServerLock(port, ServerLock.HTTP).acquire()
        ServerLock(port, ServerLock.WPT).acquire()
        self.assertEqual(self.locks.requests, [
            ('/tmp/WebKit/layout-test-http-servers.lock', 0),
            ('/tmp/WebKit/layout-test-wpt-servers.lock', 0),
        ])

    def test_acquire_twice_takes_the_lock_once(self):
        lock = self._server_lock()
        lock.acquire()
        lock.acquire()
        self.assertEqual(self.events, ['acquire http'])

    def test_release_without_acquire_does_nothing(self):
        lock = self._server_lock()
        lock.release()
        self.assertEqual(self.events, [])

    def test_waits_until_the_holder_lets_go(self):
        lock = self._server_lock(failures=[busy(), busy()])
        with mock.patch('time.sleep') as sleep:
            lock.acquire()
        self.assertEqual(sleep.call_count, 2)
        self.assertEqual(self.events, ['busy http', 'busy http', 'acquire http'])
        self.assertTrue(lock.held)

    def test_reports_the_wait_once_a_minute(self):
        lock = self._server_lock(failures=[busy(), busy(), busy()])
        with mock.patch.object(server_lock, 'time') as fake_time:
            fake_time.time.side_effect = [100, 130, 161]
            lock.acquire()
        self.assertEqual(len(self.reports), 2)
        self.assertIn('the http servers (0s so far', self.reports[0])
        self.assertIn('the http servers (61s so far', self.reports[1])

    def test_continues_without_the_lock_when_it_cannot_be_taken(self):
        lock = self._server_lock(failures=[OSError(errno.EACCES, 'Permission denied')])
        with mock.patch('time.sleep') as sleep, mock.patch.object(server_lock, 'sys', mock.Mock(platform='darwin')), self.assertLogs(server_lock._log, level='WARNING'):
            lock.acquire()
        sleep.assert_not_called()
        self.assertFalse(lock.held)
        self.assertEqual(self.reports, [])

    def test_exclusive_create_failing_means_the_lock_is_held(self):
        lock = self._server_lock(failures=[OSError(errno.EEXIST, 'File exists')])
        with mock.patch('time.sleep') as sleep:
            lock.acquire()
        sleep.assert_called_once()
        self.assertTrue(lock.held)

    def test_access_denied_means_the_lock_is_held_on_windows(self):
        lock = self._server_lock(failures=[OSError(errno.EACCES, 'Permission denied')])
        with mock.patch('time.sleep') as sleep, mock.patch.object(server_lock, 'sys', mock.Mock(platform='win32')):
            lock.acquire()
        sleep.assert_called_once()
        self.assertTrue(lock.held)

    def test_one_group_held_elsewhere_does_not_block_another(self):
        lock = self._server_lock(ServerLock.WPT, always_busy=('http',))
        with mock.patch('time.sleep') as sleep:
            lock.acquire()
        sleep.assert_not_called()
        self.assertTrue(lock.held)


class ServerLockWithFileLockTests(unittest.TestCase):
    def test_a_lock_held_through_the_real_file_lock_is_waited_for(self):
        class StopWaiting(Exception):
            pass

        with tempfile.TemporaryDirectory() as directory:
            port = types.SimpleNamespace(host=SystemHost())
            with mock.patch.object(http_server_base, 'runtime_directory', return_value=directory):
                holder = ServerLock(port, ServerLock.HTTP)
                holder.acquire()
                self.assertTrue(holder.held)

                waiter = ServerLock(port, ServerLock.HTTP)
                with mock.patch('time.sleep', side_effect=StopWaiting):
                    self.assertRaises(StopWaiting, waiter.acquire)
                self.assertFalse(waiter.held)

                holder.release()
                waiter.acquire()
                self.assertTrue(waiter.held)
                waiter.release()
