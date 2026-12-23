# Copyright (C) 2010 Google Inc. All rights reserved.
# Copyright (C) 2014-2020 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions are
# met:
#
#    * Redistributions of source code must retain the above copyright
# notice, this list of conditions and the following disclaimer.
#    * Redistributions in binary form must reproduce the above
# copyright notice, this list of conditions and the following disclaimer
# in the documentation and/or other materials provided with the
# distribution.
#    * Neither the name of Google Inc. nor the names of its
# contributors may be used to endorse or promote products derived from
# this software without specific prior written permission.
#
# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
# "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
# LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
# A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
# OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
# SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
# LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
# DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
# THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

import logging

from unittest.mock import patch

from webkitcorepy import Version, OutputCapture

from webkitpy.port.mac import MacPort
from webkitpy.api_tests.test_expectations import APITestExpectations
from webkitpy.port import darwin_testcase
from webkitpy.port import port_testcase
from webkitpy.tool.mocktool import MockOptions
from webkitpy.common.system.executive_mock import MockExecutive, MockExecutive2, ScriptError
from webkitpy.common.system.platforminfo_mock import MockPlatformInfo
from webkitpy.common.system.systemhost_mock import MockSystemHost
from webkitpy.common.version_name_map import VersionNameMap


class MacTest(darwin_testcase.DarwinTest):
    os_name = 'mac'
    os_version = Version.from_name('Lion')
    port_name = 'mac-lion'
    port_maker = MacPort

    # 2 minor versions from the current version should always be a future version.
    FUTURE_VERSION = Version.from_iterable(MacPort.CURRENT_VERSION)
    FUTURE_VERSION.major += 2

    def test_sharding_groups_api_tests_names_groups(self):
        port = self.make_port()
        self.assertEqual(['keychain-auth', 'media', 'ui-focus', 'web-inspector', 'webpushd'], sorted(port.sharding_groups(suite='api-tests').keys()))
        self.assertEqual(['media'], sorted(port.sharding_groups().keys()))

    def test_sharding_groups_api_tests_individual_tests(self):
        port = self.make_port()
        expectations = {
            'media': ['TestWebKitAPI.WebKit.ManagedMSEBasic', 'TestWebKitAPI.MediaSession.Foo', 'TestWebKitAPI.WebKit.CaptureMuteState'],
            'webpushd': [
                'TestWebKitAPI.WebPushDTest.Foo', 'TestWebKitAPI.WebPushDBuiltInTest.Foo',
                'TestWebKitAPI.WebPushDBuiltInTest.PushNotificationCloseImmediatelyAfterShowShouldFail',
                'TestWebKitAPI.WebPushDBuiltInWebCentersTest.Foo',
            ],
            'web-inspector': [
                'TestWebKitAPI.WKInspectorAttachment.Foo', 'TestWebKitAPI.WKInspectorDelegate.Foo', 'TestWebKitAPI.WKWebExtensionAPIDevToolsTests.Foo',
                'TestWebKitAPI.ProcessSwapWebInspectorTests.Foo', 'TestWebKitAPI.WebViewInspectorAttachmentTests.Foo',
                'TestWebKitAPI.SiteIsolationElementsFindTests.Foo',
            ],
            'keychain-auth': [
                'TestWebKitAPI.WebAuthenticationPanel.Foo', 'TestWebKitAPI.WebAuthn.Foo', 'TestWebKitAPI.SerializedCryptoKeyWrapTest.Foo',
                'TestWebKitAPI.SOAuthorization.Foo',
            ],
            'ui-focus': [
                'TestWebKitAPI.ContextMenuTests.Foo', 'TestWebKitAPI.WKWebExtensionAPIMenusTests.Foo', 'TestWebKitAPI.DragAndDropTests.Foo',
                'TestWebKitAPI.FocusWebView.Foo', 'TestWebKitAPI.MouseEventTests.Foo', 'TestWebKitAPI.PointerLockTests.Foo',
                'TestWebKitAPI.ImageServicesMenuTests.Foo', 'TestWebKitAPI.Fullscreen.Foo', 'TestWebKitAPI.PictureInPicture.Foo',
                'TestWebKitAPI.WebKit.ExitFullscreenOnEnterPiP', 'TestWebKitAPI.ObscuredContentInsets.Foo', 'TestWebKitAPI.ScreenTime.Foo',
                'TestWebKitAPI.WritingTools.Foo', 'TestWebKitAPI.MacTouchSupportTests.RefreshControl.Foo',
            ],
        }
        for group, tests in expectations.items():
            for test in tests:
                self.assertEqual(group, port.group_for_shard(test, suite='api-tests'), test)
        for test in ['TestWebKitAPI.WebKit.OtherTest', 'TestWebKitAPI.WebKit.ItemSelection', 'TestWebKitAPI.WebKit', 'TestWebKitAPI.SiteIsolation.Foo']:
            self.assertEqual(None, port.group_for_shard(test, suite='api-tests'), test)

    def test_sharding_groups_api_tests_false_positives(self):
        port = self.make_port()
        for test in ['TestIPC.ConnectionRunLoopTest.RunLoopWaitForAndDispatchImmediately', 'TestWebKitAPI.SiteIsolation.ImmediateActionOverText',
                     'TestWebKitAPI.SiteIsolation.MouseCaptureOutsideSubframeDuringDrag', 'TestWebKitAPI.CSSParser.ParseMediaAndStyleRulesFoo']:
            self.assertEqual(None, port.group_for_shard(test, suite='api-tests'), test)

    def test_sharding_groups_layout_tests_unchanged(self):
        self.assertEqual(['media'], sorted(self.make_port().sharding_groups().keys()))

    def test_version(self):
        port = self.make_port()
        self.assertIsNotNone(port.version_name())

    def test_versions(self):
        # Note: these tests don't need to be exhaustive as long as we get path coverage.
        self.assert_name('mac', 'snowleopard', 'mac-snowleopard-wk2')
        self.assert_name('mac-snowleopard', 'leopard', 'mac-snowleopard-wk2')
        self.assert_name('mac-snowleopard', 'lion', 'mac-snowleopard-wk2')
        self.assert_name('mac', 'lion', 'mac-lion-wk2')
        self.assert_name('mac-lion', 'lion', 'mac-lion-wk2')
        self.assert_name('mac', 'mountainlion', 'mac-mountainlion-wk2')
        self.assert_name('mac-mountainlion', 'lion', 'mac-mountainlion-wk2')
        self.assert_name('mac', 'mavericks', 'mac-mavericks-wk2')
        self.assert_name('mac-mavericks', 'mountainlion', 'mac-mavericks-wk2')
        self.assert_name('mac', 'yosemite', 'mac-yosemite-wk2')
        self.assert_name('mac-yosemite', 'mavericks', 'mac-yosemite-wk2')
        self.assert_name('mac', 'elcapitan', 'mac-elcapitan-wk2')
        self.assert_name('mac-elcapitan', 'mavericks', 'mac-elcapitan-wk2')
        self.assert_name('mac-elcapitan', 'yosemite', 'mac-elcapitan-wk2')
        self.assert_name('mac', 'sierra', 'mac-sierra-wk2')
        self.assert_name('mac-sierra', 'yosemite', 'mac-sierra-wk2')
        self.assert_name('mac-sierra', 'elcapitan', 'mac-sierra-wk2')
        self.assert_name('mac', 'highsierra', 'mac-highsierra-wk2')
        self.assert_name('mac-highsierra', 'elcapitan', 'mac-highsierra-wk2')
        self.assert_name('mac-highsierra', 'sierra', 'mac-highsierra-wk2')
        self.assert_name('mac', 'mojave', 'mac-mojave-wk2')
        self.assert_name('mac-mojave', 'sierra', 'mac-mojave-wk2')
        self.assert_name('mac-mojave', 'highsierra', 'mac-mojave-wk2')
        self.assertRaises(AssertionError, self.assert_name, 'mac-tiger', 'leopard', 'mac-leopard-wk2')

    def test_setup_environ_for_server(self):
        for leaks in [False, True]:
            for guard_malloc in [False, True]:
                with self.subTest(leaks=leaks, guard_malloc=guard_malloc):
                    self.assert_leaks_and_guard_malloc_environment(self.make_port(options=MockOptions(leaks=leaks, guard_malloc=guard_malloc)))

    def test_show_results_html_file(self):
        port = self.make_port()
        # Delay setting a should_log executive to avoid logging from MacPort.__init__.
        port._executive = MockExecutive(should_log=True)
        with OutputCapture(level=logging.INFO) as captured:
            port.show_results_html_file('test.html')
        self.assertEqual(
            captured.root.log.getvalue(),
            "MOCK popen: ['Tools/Scripts/run-safari', '--release', '--no-saved-state', '-NSOpen', 'test.html'], cwd=/mock-checkout\n"
        )

    def test_operating_system(self):
        self.assertEqual('mac', self.make_port().operating_system())

    def test_default_child_processes(self):
        port = self.make_port(port_name='mac-lion')
        # MockPlatformInfo only has 2 mock cores.  The important part is that 2 > 1.
        self.assertEqual(port.default_child_processes(), 2)

        bytes_for_drt = 200 * 1024 * 1024
        port.host.platform.total_bytes_memory = lambda: bytes_for_drt
        with OutputCapture(level=logging.INFO) as captured:
            child_processes = port.default_child_processes()
        self.assertEqual(
            captured.root.log.getvalue(),
            "This machine could support 2 child processes, but only has enough memory for 1.\n"
        )
        self.assertEqual(child_processes, 1)

        # Make sure that we always use one process, even if we don't have the memory for it.
        port.host.platform.total_bytes_memory = lambda: bytes_for_drt - 1
        with OutputCapture(level=logging.INFO) as captured:
            child_processes = port.default_child_processes()
        self.assertEqual(
            captured.root.log.getvalue(),
            "This machine could support 2 child processes, but only has enough memory for 1.\n"
        )
        self.assertEqual(child_processes, 1)

    def test_setup_test_run_warms_up_with_multiple_workers(self):
        port = self.make_port()
        port.set_option('child_processes', 2)
        with patch.object(port, '_warm_up_runner') as warm_up_runner:
            port.setup_test_run()
        warm_up_runner.assert_called_once_with()

    def test_setup_test_run_with_one_worker_does_not_warm_up(self):
        port = self.make_port()
        port.set_option('child_processes', 1)
        with patch.object(port, '_warm_up_runner') as warm_up_runner:
            port.setup_test_run()
        warm_up_runner.assert_not_called()

    def test_32bit(self):
        port = self.make_port(options=MockOptions(architecture='x86'))

        def run_script(script, args=None, env=None):
            self.args = args

        port._run_script = run_script
        self.assertEqual(port.architecture(), 'x86')
        port._build_driver()
        self.assertEqual(self.args, ['ARCHS=i386'])

    def test_64bit(self):
        port = self.make_port(options=MockOptions(architecture='x86_64'))
        self.assertEqual(port.architecture(), 'x86_64')

        def run_script(script, args=None, env=None):
            self.args = args

        port._run_script = run_script
        port._build_driver()
        self.assertEqual(self.args, ['ARCHS=x86_64'])

    def test_arm(self):
        port = self.make_port(options=MockOptions(architecture='arm64e'))
        self.assertEqual(port.architecture(), 'arm64')

        def run_script(script, args=None, env=None):
            self.args = args

        port._run_script = run_script
        port._build_driver()
        self.assertEqual(self.args, ['ARCHS=arm64'])

    def test_default(self):
        port = self.make_port()
        self.assertEqual(port.architecture(), port.host.platform.architecture())

        def run_script(script, args=None, env=None):
            self.args = args

        port._run_script = run_script
        port._build_driver()
        self.assertEqual(self.args, ['ARCHS={}'.format(port.host.platform.architecture())])

    def test_sdk_name(self):
        port = self.make_port()
        self.assertEqual(port.SDK, 'macosx')

    def test_layout_test_searchpath_with_apple_additions(self):
        with port_testcase.bind_mock_apple_additions():
            search_path = self.make_port().default_baseline_search_path()
        self.assertEqual(search_path[0], '/additional_testing_path/mac-add-lion-wk2')
        self.assertEqual(search_path[1], '/mock-checkout/LayoutTests/platform/mac-lion-wk2')
        self.assertEqual(search_path[2], '/additional_testing_path/mac-add-lion')
        self.assertEqual(search_path[3], '/mock-checkout/LayoutTests/platform/mac-lion')
        self.assertEqual(search_path[4], '/additional_testing_path/mac-add-mountainlion-wk2')
        self.assertEqual(search_path[5], '/mock-checkout/LayoutTests/platform/mac-mountainlion-wk2')

    def test_latest_baseline_search_path(self):
        search_path = self.make_port(port_name='macos-golden-gate').default_baseline_search_path()
        self.assertEqual(search_path[0], '/mock-checkout/LayoutTests/platform/mac-wk2')
        self.assertEqual(search_path[1], '/mock-checkout/LayoutTests/platform/mac')

    def test_downlevel_baseline_search_path(self):
        search_path = self.make_port(port_name='macos-tahoe').default_baseline_search_path()
        self.assertEqual(search_path[0], '/mock-checkout/LayoutTests/platform/mac-tahoe-wk2')
        self.assertEqual(search_path[1], '/mock-checkout/LayoutTests/platform/mac-tahoe')
        self.assertEqual(search_path[2], '/mock-checkout/LayoutTests/platform/mac-wk2')
        self.assertEqual(search_path[3], '/mock-checkout/LayoutTests/platform/mac')

    def test_factory_with_future_version(self):
        port = self.make_port(os_version=MacTest.FUTURE_VERSION, os_name='mac', port_name='mac')
        self.assertEqual(port.driver_name(), 'WebKitTestRunner')
        self.assertEqual(port.version_name(), VersionNameMap().to_name(MacPort.CURRENT_VERSION, platform=MacPort.port_name))

        port = self.make_port(options=MockOptions(driver_names=['DumpRenderTree']), os_version=MacTest.FUTURE_VERSION, os_name='mac', port_name='mac')
        self.assertEqual(port.driver_name(), 'DumpRenderTree')
        self.assertEqual(port.version_name(), VersionNameMap().to_name(MacPort.CURRENT_VERSION, platform=MacPort.port_name))

        port = self.make_port(options=MockOptions(driver_names=['DumpRenderTree']), os_version=MacTest.FUTURE_VERSION, os_name='mac', port_name='mac')
        self.assertEqual(port.driver_name(), 'DumpRenderTree')
        self.assertEqual(port.version_name(), VersionNameMap().to_name(MacPort.CURRENT_VERSION, platform=MacPort.port_name))

        port = self.make_port(os_version=MacTest.FUTURE_VERSION, os_name='mac', port_name='mac-wk2')
        self.assertEqual(port.driver_name(), 'WebKitTestRunner')
        self.assertEqual(port.version_name(), VersionNameMap().to_name(MacPort.CURRENT_VERSION, platform=MacPort.port_name))

    def test_factory_with_future_version_and_apple_additions(self):
        with port_testcase.bind_mock_apple_additions():
            port = self.make_port(os_version=MacTest.FUTURE_VERSION, os_name='mac', port_name='mac')
            self.assertEqual(port.driver_name(), 'WebKitTestRunner')
            self.assertEqual(port.version_name(), None)

            port = self.make_port(options=MockOptions(driver_names=['DumpRenderTree']), os_version=MacTest.FUTURE_VERSION, os_name='mac', port_name='mac')
            self.assertEqual(port.driver_name(), 'DumpRenderTree')
            self.assertEqual(port.version_name(), None)

            port = self.make_port(options=MockOptions(driver_names=['DumpRenderTree']), os_version=MacTest.FUTURE_VERSION, os_name='mac', port_name='mac')
            self.assertEqual(port.driver_name(), 'DumpRenderTree')
            self.assertEqual(port.version_name(), None)

            port = self.make_port(os_version=MacTest.FUTURE_VERSION, os_name='mac', port_name='mac-wk2')
            self.assertEqual(port.driver_name(), 'WebKitTestRunner')
            self.assertEqual(port.version_name(), None)

    def test_factory_with_portname_version(self):
        port = self.make_port(options=MockOptions(driver_names=['DumpRenderTree']), port_name='mac-mountainlion')
        self.assertEqual(port.driver_name(), 'DumpRenderTree')
        self.assertEqual(port.version_name(), 'Mountain Lion')

        port = self.make_port(port_name='mac-mountainlion')
        self.assertEqual(port.driver_name(), 'WebKitTestRunner')
        self.assertEqual(port.version_name(), 'Mountain Lion')

        port = self.make_port(port_name='mac-mountainlion-wk2')
        self.assertEqual(port.driver_name(), 'WebKitTestRunner')
        self.assertEqual(port.version_name(), 'Mountain Lion')

    def test_factory_with_portname_wk2(self):
        port = self.make_port(options=MockOptions(driver_names=['DumpRenderTree']), port_name='mac')
        self.assertEqual(port.driver_name(), 'DumpRenderTree')

        port = self.make_port(port_name='mac')
        self.assertEqual(port.driver_name(), 'WebKitTestRunner')

        port = self.make_port(port_name='mac-wk2')
        self.assertEqual(port.driver_name(), 'WebKitTestRunner')

    def test_configuration_for_upload(self):
        port = self.make_port()
        self.assertEqual(
            dict(
                platform='mac',
                is_simulator=False,
                architecture='x86_64',
                version='10.7',
                version_name='Lion',
                sdk='17A405',
                style='release',
            ),
            port.configuration_for_upload(),
        )

    def test_api_test_current_configuration_omits_flavor_without_site_isolation(self):
        port = self.make_port(options=MockOptions(configuration='Release'))
        self.assertNotIn('flavor', port.api_test_current_configuration())
        self.assertNotIn('siteisolation', APITestExpectations(port).get_current_configuration())

    def test_api_test_current_configuration_adds_site_isolation_flavor(self):
        port = self.make_port(options=MockOptions(configuration='Release', site_isolation_enabled_by_default=True))
        self.assertEqual('siteisolation', port.api_test_current_configuration().get('flavor'))
        self.assertIn('siteisolation', APITestExpectations(port).get_current_configuration())

    def test_api_test_current_configuration_adds_no_site_isolation_flavor(self):
        port = self.make_port(options=MockOptions(configuration='Release', site_isolation_disabled_by_default=True))
        self.assertEqual('nositeisolation', port.api_test_current_configuration().get('flavor'))
        self.assertIn('nositeisolation', APITestExpectations(port).get_current_configuration())

    def test_api_test_expectations_files_with_apple_additions(self):
        # Both 'mac' and 'mac-lion' map to the internal 'mac-add-lion', which should only be listed once.
        with port_testcase.bind_mock_apple_additions():
            files = self.make_port().api_test_expectations_files()
        self.assertEqual(files, [
            '/mock-checkout/TestExpectations/apitests',
            '/mock-checkout/TestExpectations/platform/mac/apitests',
            '/additional_testing_path/APITestExpectationsForUnreleasedSoftware/mac-add-lion/apitests',
            '/mock-checkout/TestExpectations/platform/mac-lion/apitests',
        ])

    def test_api_test_expectations_files_without_apple_additions(self):
        files = self.make_port().api_test_expectations_files()
        self.assertEqual(files, [
            '/mock-checkout/TestExpectations/apitests',
            '/mock-checkout/TestExpectations/platform/mac/apitests',
            '/mock-checkout/TestExpectations/platform/mac-lion/apitests',
        ])

    def test_api_test_expectations_in_apple_additions_are_not_duplicates(self):
        with port_testcase.bind_mock_apple_additions():
            port = self.make_port()
            port.host.filesystem.write_text_file(
                '/additional_testing_path/APITestExpectationsForUnreleasedSoftware/mac-add-lion/apitests',
                'TestWTF.Foo.Bar [ Skip ]\n',
            )
            expectations = APITestExpectations(port)
            expectations.parse_all_expectations()
        self.assertEqual([str(warning) for warning in expectations.lint() if 'Duplicate' in str(warning)], [])
        self.assertTrue(expectations.get_expectation('TestWTF.Foo.Bar').skip)

    def test_rosetta_expectations(self):
        mock_host = MockSystemHost()
        mock_host.platform = MockPlatformInfo(architecture='arm64')
        mock_host.filesystem.write_text_file(
            '/mock-checkout/LayoutTests/platform/mac/TestExpectationsRosetta',
            '# FIXME <https://bugs.webkit.org/show_bug.cgi?id=213761>\n',
        )
        port = self.make_port(
            host=mock_host,
            options=MockOptions(architecture='x86_64', configuration='Release'),
        )
        self.assertEqual(
            list(port.expectations_dict().keys())[-1],
            '/mock-checkout/LayoutTests/platform/mac/TestExpectationsRosetta',
        )

    def test_merge_crash_logs_service_worker_process(self):
        # A ServiceWorkerProcess crash is recorded on disk under a WebContent procName, so
        # look_for_new_crash_logs() collects it in its first pass keyed by the layout-test
        # name, while find_all_logs() re-keys the same report as
        # "com.apple.WebKit.WebContent[.Development]-<pid>".  _merge_crash_logs() must treat
        # that WebContent procName as the same ServiceWorkerProcess crash (via
        # CrashLogs.PROCESS_NAME_ALIASES) and not append it a second time.
        port = self.make_port()
        crashed_processes = [('http/tests/workers/service/basic.https', 'ServiceWorkerProcess', 4242)]
        for procname in ('com.apple.WebKit.WebContent', 'com.apple.WebKit.WebContent.Development'):
            merged = port._merge_crash_logs(
                {'http/tests/workers/service/basic.https': 'first-pass-log'},
                {'{}-4242'.format(procname): 'all-logs-log', 'FooProcess-4243': 'unrelated-log'},
                crashed_processes,
            )
            # The aliased WebContent crash duplicates the ServiceWorkerProcess crash: not re-added.
            self.assertNotIn('{}-4242'.format(procname), merged)
            # The first-pass ServiceWorkerProcess log is preserved.
            self.assertEqual('first-pass-log', merged['http/tests/workers/service/basic.https'])
            # An unrelated crash is still appended.
            self.assertEqual('unrelated-log', merged['FooProcess-4243'])

        # A WebContent crash whose PID does not match the ServiceWorkerProcess PID is a
        # genuinely new crash and is still appended.
        merged = port._merge_crash_logs({}, {'com.apple.WebKit.WebContent-9999': 'other-pid-log'}, crashed_processes)
        self.assertEqual('other-pid-log', merged['com.apple.WebKit.WebContent-9999'])

    def test_sharding_groups_api_tests(self):
        super(MacTest, self).test_sharding_groups_api_tests()
        port = self.make_port()
        self.assertEqual(sorted(port.sharding_groups(suite='api-tests').keys()), ['mac-touch-support', 'media'])
        self.assertEqual('mac-touch-support', port.group_for_shard('TestWebKitAPI.MacTouchSupportTests/DragLift', suite='api-tests'))
        self.assertEqual('mac-touch-support', port.group_for_shard('TestWebKitAPI.MacTouchSupportTests/DragLift/holdingImageInsideSelectionLiftsTheSelection().0', suite='api-tests'))
        self.assertEqual('mac-touch-support', port.group_for_shard('TestWebKitAPI.MacTouchSupportTests/Media', suite='api-tests'))
