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

import contextlib
import logging
import socket
import unittest
from unittest import mock

from webkitcorepy import Timeout

from webkitpy.common import hang_diagnostics
from webkitpy.common.system.executive_mock import MockExecutive2
from webkitpy.common.system.systemhost_mock import MockSystemHost
from webkitpy.port.device import Device
from webkitpy.port.simulator_process import SimulatorProcess


class SimulatorProcessStartTest(unittest.TestCase):

    class FakePort(object):
        def __init__(self, is_simulator):
            self.host = MockSystemHost()
            self._is_simulator = is_simulator

        def app_identifier_from_bundle(self, app_bundle):
            return 'com.apple.WebKitTestRunnerApp'

        def app_executable_from_bundle(self, app_bundle):
            return 'WebKitTestRunnerApp'

        def check_for_leaks(self, process_name, process_id):
            pass

        def is_simulator(self):
            return self._is_simulator

    class FakeSimulatedDevice(object):
        udid = 'UDID-1'

        def __init__(self, abandoned_connections=0, connections_per_launch=()):
            self.executive = MockExecutive2()
            self.clients = []
            self.launches = 0
            self._abandoned_connections = abandoned_connections
            self._connections_per_launch = connections_per_launch

        @staticmethod
        def _connect(port):
            client = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            client.setblocking(False)
            client.connect_ex(('127.0.0.1', port))
            return client

        def launch_app(self, bundle_id, args, env=None, before_retry=None):
            port = int(env['PORT'])
            for _ in range(self._abandoned_connections):
                socket.create_connection(('127.0.0.1', port)).close()
            if before_retry:
                before_retry()
            connections = self._connections_per_launch[self.launches] if self.launches < len(self._connections_per_launch) else 3
            self.launches += 1
            self.clients = [self._connect(port) for _ in range(connections)]
            return 1233 + self.launches

    class FakePhysicalDevice(FakeSimulatedDevice):
        def launch_app(self, bundle_id, args, env=None):
            return super(SimulatorProcessStartTest.FakePhysicalDevice, self).launch_app(bundle_id, args, env)

    def _start(self, port, platform_device):
        device = Device(platform_device)
        device.listening_socket = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        device.listening_socket.bind(('127.0.0.1', 0))
        self.addCleanup(device.listening_socket.close)
        self.addCleanup(lambda: [client.close() for client in platform_device.clients])
        process = SimulatorProcess(port, 'WebKitTestRunnerApp', ['/build/WebKitTestRunnerApp.app'], env={}, target_host=device)
        self.addCleanup(process._reset)
        process._start()
        return process

    def test_connections_from_an_abandoned_launch_are_not_accepted(self):
        platform_device = self.FakeSimulatedDevice(abandoned_connections=1)
        process = self._start(self.FakePort(is_simulator=True), platform_device)
        self.assertEqual(
            [client.getsockname() for client in platform_device.clients],
            [stream.socket.getpeername() for stream in (process._proc.stdin, process._proc.stdout, process._proc.stderr)],
        )

    def test_launch_on_a_physical_device_is_not_given_a_retry_hook(self):
        process = self._start(self.FakePort(is_simulator=False), self.FakePhysicalDevice())
        self.assertEqual(1234, process.pid())

    def test_app_which_does_not_connect_is_launched_again_on_a_simulator(self):
        for running in (True, False):
            with self.subTest(running=running):
                platform_device = self.FakeSimulatedDevice(connections_per_launch=(1,))
                with mock.patch.object(SimulatorProcess, 'CONNECT_TIMEOUT', 1), mock.patch.object(SimulatorProcess.Popen, 'EXIT_TIMEOUT', 0), \
                        mock.patch.object(platform_device.executive, 'check_running_pid', return_value=running), \
                        self.assertLogs('webkitpy.port.simulator_process', logging.WARNING) as logs:
                    process = self._start(self.FakePort(is_simulator=True), platform_device)
                self.assertEqual((2, 1235), (platform_device.launches, process.pid()))
                self.assertIn('UDID-1, launching it again', logs.output[-1])
                self.assertEqual(
                    [client.getsockname() for client in platform_device.clients],
                    [stream.socket.getpeername() for stream in (process._proc.stdin, process._proc.stdout, process._proc.stderr)],
                )

    def test_app_which_never_connects_fails_after_the_last_attempt(self):
        for is_simulator, device_class, launches in ((True, self.FakeSimulatedDevice, 2), (False, self.FakePhysicalDevice, 1)):
            with self.subTest(is_simulator=is_simulator):
                platform_device = device_class(connections_per_launch=(0, 0))
                with mock.patch.object(SimulatorProcess, 'CONNECT_TIMEOUT', 1), mock.patch.object(SimulatorProcess.Popen, 'EXIT_TIMEOUT', 0), \
                        mock.patch.object(platform_device.executive, 'check_running_pid', return_value=True), \
                        self.assertRaisesRegex(RuntimeError, 'Timed out waiting for pid {} to connect'.format(1233 + launches)):
                    self._start(self.FakePort(is_simulator=is_simulator), platform_device)
                self.assertEqual(launches, platform_device.launches)

    def test_waiting_for_the_app_to_connect_is_watched_on_a_simulator(self):
        watches = []

        @contextlib.contextmanager
        def watch(description, at, udid=None, pids=()):
            watches.append((bool(at) and at[-1] < 145, udid, list(pids)))
            yield

        with mock.patch.object(hang_diagnostics, 'watch', watch):
            self._start(self.FakePort(is_simulator=True), self.FakeSimulatedDevice())
            self.assertEqual([(True, 'UDID-1', [1234])], watches)
            self._start(self.FakePort(is_simulator=False), self.FakePhysicalDevice())
            self.assertEqual((False, 'UDID-1', [1234]), watches[1])

    def test_stopping_an_app_which_never_exits_gives_up(self):
        watches = []

        @contextlib.contextmanager
        def watch(description, at, udid=None, pids=()):
            watches.append((at[-1] < SimulatorProcess.Popen.EXIT_TIMEOUT, udid, list(pids)))
            yield

        platform_device = self.FakeSimulatedDevice()
        process = self._start(self.FakePort(is_simulator=True), platform_device)
        with mock.patch.object(platform_device.executive, 'check_running_pid', return_value=True), mock.patch.object(hang_diagnostics, 'watch', watch), \
                mock.patch('webkitpy.port.simulator_process.time.monotonic', side_effect=range(0, 10000, 10)), \
                self.assertLogs('webkitpy.port.simulator_process', logging.WARNING) as logs, \
                Timeout(5, handler=AssertionError('Still waiting for the app to exit'), patch=False):
            process.stop(0)
        self.assertEqual([(True, 'UDID-1', [1234])], watches)
        self.assertEqual(1, len(logs.output))
        self.assertIn('pid 1234 on UDID-1 did not exit', logs.output[0])
        self.assertIsNone(process._proc)
