# Copyright (C) 2014-2020 Apple Inc. All rights reserved.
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

from unittest.mock import Mock, patch

from webkitcorepy import Version

import unittest

from webkitpy.common.system.systemhost_mock import MockSystemHost
from webkitpy.port.driver import Driver
from webkitpy.port.ios_simulator import IOSSimulatorPort
from webkitpy.port import ios_testcase
from webkitpy.port import port_testcase
from webkitpy.tool.mocktool import MockOptions
from webkitpy.common.system.executive_mock import MockExecutive2, ScriptError
from webkitpy.xcode.device_type import DeviceType

from webkitcorepy import OutputCapture


class IOSSimulatorTest(ios_testcase.IOSTest):
    # FIXME: https://bugs.webkit.org/show_bug.cgi?id=173107
    os_name = 'mac'
    os_version = None
    port_name = 'ios-simulator'
    port_maker = IOSSimulatorPort

    def make_port(self, host=None, port_name=None, options=None, os_name=None, os_version=IOSSimulatorPort.CURRENT_VERSION, **kwargs):
        port = super(IOSSimulatorTest, self).make_port(host=host, port_name=port_name, options=options, os_name=os_name, os_version=os_version, kwargs=kwargs)
        port.set_option('child_processes', 1)
        return port

    def test_sharding_groups_api_tests_only_media(self):
        # Every iOS simulator worker has its own device, so state shared only on macOS must not be serialized here.
        port = self.make_port()
        self.assertEqual(['media'], sorted(port.sharding_groups(suite='api-tests').keys()))
        for group in ('ui-focus', 'webpushd', 'web-inspector', 'keychain-auth'):
            self.assertNotIn(group, port.sharding_groups(suite='api-tests'))
        for test in [
            'TestWebKitAPI.ContextMenuTests.Foo', 'TestWebKitAPI.Fullscreen.Foo', 'TestWebKitAPI.MacTouchSupportTests.Foo',
            'TestWebKitAPI.WebPushDTest.Foo', 'TestWebKitAPI.WKInspectorAttachment.Foo', 'TestWebKitAPI.WebAuthn.Foo',
            'TestWebKitAPI.WKWebExtensionAPIMenusTests.macAudioContextMenuItems',
        ]:
            self.assertEqual(None, port.group_for_shard(test, suite='api-tests'), test)
        self.assertEqual('media', port.group_for_shard('TestWebKitAPI.MediaSession.Foo', suite='api-tests'))

    def test_setup_environ_for_server(self):
        for leaks in [False, True]:
            for guard_malloc in [False, True]:
                with self.subTest(leaks=leaks, guard_malloc=guard_malloc):
                    self.assert_leaks_and_guard_malloc_environment(self.make_port(options=MockOptions(leaks=leaks, guard_malloc=guard_malloc)))

    SANITIZER_ADDITIONAL_ENV_VARS = [
        'ASAN_OPTIONS=log_path=/tmp/asan',
        'TSAN_OPTIONS=halt_on_error=1',
        '__XPC_TSAN_OPTIONS=log_path=/tmp/xpc',
    ]

    def test_setup_environ_for_test_sanitizer_options(self):
        port = self.make_port(options=MockOptions(additional_env_var=self.SANITIZER_ADDITIONAL_ENV_VARS))
        env = Driver(port, None, pixel_tests=False)._setup_environ_for_test()
        self.assertEqual(env['ASAN_OPTIONS'], 'log_path=/tmp/asan:allocator_may_return_null=1')
        self.assertEqual(env['__XPC_ASAN_OPTIONS'], 'log_path=/tmp/asan:allocator_may_return_null=1')
        self.assertEqual(env['TSAN_OPTIONS'], 'halt_on_error=1')
        self.assertEqual(env['__XPC_TSAN_OPTIONS'], 'log_path=/tmp/xpc:halt_on_error=1')

    def test_environment_for_api_tests_sanitizer_options(self):
        port = self.make_port(options=MockOptions(additional_env_var=self.SANITIZER_ADDITIONAL_ENV_VARS))
        env = port.environment_for_api_tests()
        self.assertEqual(env['SIMCTL_CHILD_ASAN_OPTIONS'], 'log_path=/tmp/asan:allocator_may_return_null=1')
        self.assertEqual(env['SIMCTL_CHILD___XPC_ASAN_OPTIONS'], 'log_path=/tmp/asan:allocator_may_return_null=1')
        self.assertEqual(env['SIMCTL_CHILD_TSAN_OPTIONS'], 'halt_on_error=1')
        self.assertEqual(env['SIMCTL_CHILD___XPC_TSAN_OPTIONS'], 'log_path=/tmp/xpc:halt_on_error=1')

    def test_environment_for_api_tests_simctl_child_variable_wins(self):
        port = self.make_port(options=MockOptions(additional_env_var=['SIMCTL_CHILD_ASAN_OPTIONS=detect_leaks=0', 'SIMCTL_CHILD_FOO=prefixed', 'FOO=unprefixed']))
        env = port.environment_for_api_tests()
        self.assertEqual(env['SIMCTL_CHILD_ASAN_OPTIONS'], 'detect_leaks=0')
        self.assertEqual(env['SIMCTL_CHILD_FOO'], 'prefixed')

    def test_operating_system(self):
        self.assertEqual('ios-simulator', self.make_port().operating_system())

    def test_32bit(self):
        port = self.make_port(options=MockOptions(architecture='i386'))

        def run_script(script, args=None, env=None):
            self.args = args

        port._run_script = run_script
        self.assertEqual(port.architecture(), 'i386')
        port._build_driver()
        self.assertEqual(self.args, ['--sdk', 'iphonesimulator', 'ARCHS=i386'])

    def test_64bit(self):
        # Apple Mac port is 64-bit by default
        port = self.make_port()
        self.assertEqual(port.architecture(), 'x86_64')

        def run_script(script, args=None, env=None):
            self.args = args

        port._run_script = run_script
        port._build_driver()
        self.assertEqual(self.args, ['--sdk', 'iphonesimulator', 'ARCHS=x86_64'])

    def test_sdk_name(self):
        port = self.make_port()
        self.assertEqual(port.SDK, 'iphonesimulator')

    def test_layout_test_searchpath_with_apple_additions(self):
        with port_testcase.bind_mock_apple_additions():
            port = self.make_port()
            major_os_version = port._options.version.split('.')[0]
            search_path = port.default_baseline_search_path()

        self.assertEqual(search_path, [
            f'/additional_testing_path/ios-simulator-add-ios{major_os_version}-wk2',
            f'/mock-checkout/LayoutTests/platform/ios-simulator-{major_os_version}-wk2',
            f'/additional_testing_path/ios-simulator-add-ios{major_os_version}',
            f'/mock-checkout/LayoutTests/platform/ios-simulator-{major_os_version}',
            '/additional_testing_path/ios-simulator-wk2',
            '/mock-checkout/LayoutTests/platform/ios-simulator-wk2',
            '/additional_testing_path/ios-simulator',
            '/mock-checkout/LayoutTests/platform/ios-simulator',
            f'/additional_testing_path/ios-add-ios{major_os_version}-wk2',
            f'/mock-checkout/LayoutTests/platform/ios-{major_os_version}-wk2',
            f'/additional_testing_path/ios-add-ios{major_os_version}',
            f'/mock-checkout/LayoutTests/platform/ios-{major_os_version}',
            '/additional_testing_path/ios-wk2',
            '/mock-checkout/LayoutTests/platform/ios-wk2',
            '/additional_testing_path/ios',
            '/mock-checkout/LayoutTests/platform/ios',
            '/mock-checkout/LayoutTests/platform/wk2',
        ])

    def test_layout_test_searchpath_without_apple_additions(self):
        port = self.make_port(port_name='ios-simulator-wk2')
        major_os_version = port._options.version.split('.')[0]
        search_path = port.default_baseline_search_path()

        self.assertEqual(search_path, [
            f'/mock-checkout/LayoutTests/platform/ios-simulator-{major_os_version}-wk2',
            f'/mock-checkout/LayoutTests/platform/ios-simulator-{major_os_version}',
            '/mock-checkout/LayoutTests/platform/ios-simulator-wk2',
            '/mock-checkout/LayoutTests/platform/ios-simulator',
            f'/mock-checkout/LayoutTests/platform/ios-{major_os_version}-wk2',
            f'/mock-checkout/LayoutTests/platform/ios-{major_os_version}',
            '/mock-checkout/LayoutTests/platform/ios-wk2',
            '/mock-checkout/LayoutTests/platform/ios',
            '/mock-checkout/LayoutTests/platform/wk2',
        ])

    def test_api_test_expectations_files_with_apple_additions(self):
        # 'ios' and 'ios-<version>' map to the same internal platform, as do 'ios-simulator' and 'ios-simulator-<version>'.
        # Each internal file should only be listed once.
        with port_testcase.bind_mock_apple_additions():
            port = self.make_port()
            major_os_version = port.device_version().major
            files = port.api_test_expectations_files()

        self.assertEqual(files, [
            '/mock-checkout/TestExpectations/apitests',
            '/mock-checkout/TestExpectations/platform/ios/apitests',
            f'/additional_testing_path/APITestExpectationsForUnreleasedSoftware/ios-add-ios{major_os_version}/apitests',
            f'/mock-checkout/TestExpectations/platform/ios-{major_os_version}/apitests',
            '/mock-checkout/TestExpectations/platform/ios-simulator/apitests',
            f'/additional_testing_path/APITestExpectationsForUnreleasedSoftware/ios-add-ios{major_os_version}-simulator/apitests',
            f'/mock-checkout/TestExpectations/platform/ios-simulator-{major_os_version}/apitests',
        ])

    def test_layout_searchpath_wih_device_type(self):
        port = self.make_port(port_name='ios-simulator-wk2')
        major_os_version = port._options.version.split('.')[0]
        search_path = port.default_baseline_search_path(DeviceType.from_string('iPhone SE'))

        self.assertEqual(search_path, [
            f'/mock-checkout/LayoutTests/platform/iphone-se-simulator-{major_os_version}-wk2',
            f'/mock-checkout/LayoutTests/platform/iphone-se-simulator-{major_os_version}',
            '/mock-checkout/LayoutTests/platform/iphone-se-simulator-wk2',
            '/mock-checkout/LayoutTests/platform/iphone-se-simulator',
            f'/mock-checkout/LayoutTests/platform/iphone-simulator-{major_os_version}-wk2',
            f'/mock-checkout/LayoutTests/platform/iphone-simulator-{major_os_version}',
            '/mock-checkout/LayoutTests/platform/iphone-simulator-wk2',
            '/mock-checkout/LayoutTests/platform/iphone-simulator',
            f'/mock-checkout/LayoutTests/platform/ios-simulator-{major_os_version}-wk2',
            f'/mock-checkout/LayoutTests/platform/ios-simulator-{major_os_version}',
            '/mock-checkout/LayoutTests/platform/ios-simulator-wk2',
            '/mock-checkout/LayoutTests/platform/ios-simulator',
            f'/mock-checkout/LayoutTests/platform/iphone-se-{major_os_version}-wk2',
            f'/mock-checkout/LayoutTests/platform/iphone-se-{major_os_version}',
            '/mock-checkout/LayoutTests/platform/iphone-se-wk2',
            '/mock-checkout/LayoutTests/platform/iphone-se',
            f'/mock-checkout/LayoutTests/platform/iphone-{major_os_version}-wk2',
            f'/mock-checkout/LayoutTests/platform/iphone-{major_os_version}',
            '/mock-checkout/LayoutTests/platform/iphone-wk2',
            '/mock-checkout/LayoutTests/platform/iphone',
            f'/mock-checkout/LayoutTests/platform/ios-{major_os_version}-wk2',
            f'/mock-checkout/LayoutTests/platform/ios-{major_os_version}',
            '/mock-checkout/LayoutTests/platform/ios-wk2',
            '/mock-checkout/LayoutTests/platform/ios',
            '/mock-checkout/LayoutTests/platform/wk2',
        ])

    def test_device_type_matches_any_runtime_patch_version(self):
        port = self.make_port()
        port.set_option('version', None)
        port.device_version = lambda: Version(18, 4, 1)
        self.assertEqual(port._device_type_with_version().software_version, Version(18, 4))

    def test_device_type_keeps_requested_version(self):
        port = self.make_port()
        port.set_option('version', '18.4.1')
        self.assertEqual(port._device_type_with_version().software_version, Version(18, 4, 1))

    def test_max_child_processes(self):
        port = self.make_port()
        self.assertEqual(port.max_child_processes(DeviceType.from_string('Apple Watch')), 0)

    def test_default_upload_configuration(self):
        port = self.make_port()
        configuration = port.configuration_for_upload()
        self.assertEqual(configuration['architecture'], port.architecture())
        self.assertEqual(configuration['is_simulator'], True)
        self.assertEqual(configuration['platform'], 'ios')
        self.assertEqual(configuration['style'], 'release')
        self.assertEqual(configuration['version_name'], 'iOS {}'.format(port.device_version()))

    def test_did_spawn_worker_warms_up_booted_simulator(self):
        port = self.make_port()
        port.target_host = lambda worker_number: Mock(platform_device=Mock(booted_by_script=True))
        with patch.object(port, '_warm_up_runner') as warm_up_runner:
            port.did_spawn_worker(1)
        warm_up_runner.assert_called_once_with(1)

    def test_did_spawn_worker_does_not_warm_up_already_booted_simulator(self):
        port = self.make_port()
        port.target_host = lambda worker_number: Mock(platform_device=Mock(booted_by_script=False))
        with patch.object(port, '_warm_up_runner') as warm_up_runner:
            port.did_spawn_worker(1)
        warm_up_runner.assert_not_called()


class TeardownFailureTest(unittest.TestCase):

    class FailingDevice(object):
        def finished_testing(self):
            raise ValueError('could not shut down')

    def test_a_single_teardown_failure_is_raised(self):
        devices = [self.FailingDevice()]

        class FakeManager(object):
            INITIALIZED_DEVICES = devices

        port = IOSSimulatorPort(MockSystemHost(), 'ios-simulator', options=MockOptions(child_processes=1))
        port.DEVICE_MANAGER = FakeManager

        with self.assertRaises(ValueError):
            port.clean_up_test_run()
