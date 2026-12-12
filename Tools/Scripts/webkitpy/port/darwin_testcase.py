# Copyright (C) 2014-2022 Apple Inc. All rights reserved.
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

import logging
import os
import re
import time

from unittest.mock import Mock

from webkitpy.port import darwin as darwin_module
from webkitpy.port import port_testcase
from webkitpy.tool.mocktool import MockOptions
from webkitpy.common.system.filesystem_mock import MockFileSystem
from webkitpy.common.system.executive_mock import MockExecutive, MockExecutive2, MockProcess, ScriptError
from webkitpy.common.system.systemhost_mock import MockSystemHost
from webkitpy.common.version_name_map import VersionNameMap
from webkitpy.layout_tests.controllers.layout_test_runner import TestShard

from webkitcorepy import OutputCapture


class DarwinTest(port_testcase.PortTestCase):

    def assert_leaks_and_guard_malloc_environment(self, port):
        env = port.setup_environ_for_server(port.driver_name())
        for name in ['MallocStackLogging', 'MallocScribble', 'SYSTEM_HEAP_USE_DEFAULT_ZONE']:
            for variable in [name, '__XPC_' + name]:
                if port.get_option('leaks'):
                    self.assertEqual(env[variable], '1')
                else:
                    self.assertNotIn(variable, env)
        for variable in ['DYLD_INSERT_LIBRARIES', '__XPC_DYLD_INSERT_LIBRARIES']:
            if port.get_option('guard_malloc'):
                self.assertEqual(env[variable], '/usr/lib/libgmalloc.dylib')
            else:
                self.assertNotIn(variable, env)

    def test_sharding_groups(self):
        port = self.make_port()
        self.assertEqual(sorted(port.sharding_groups().keys()), ['media'])
        self.assertEqual('media', port.group_for_shard(TestShard('media/something', [])))
        self.assertEqual('media', port.group_for_shard(TestShard('webaudio/something', [])))
        self.assertEqual('media', port.group_for_shard(TestShard('fast/media/something', [])))
        self.assertEqual('media', port.group_for_shard(TestShard('media-session/something', [])))
        self.assertEqual('media', port.group_for_shard(TestShard('imported/mediacapture-fromelement/something', [])))
        self.assertEqual('media', port.group_for_shard(TestShard('something/media', [])))
        self.assertEqual(None, port.group_for_shard(TestShard('fast/something', [])))

    def test_sharding_groups_api_tests(self):
        port = self.make_port()
        self.assertEqual('media', port.group_for_shard('TestWebKitAPI.MediaLoading', suite='api-tests'))
        self.assertEqual('media', port.group_for_shard('TestWebKitAPI.WebAudio', suite='api-tests'))
        self.assertEqual(None, port.group_for_shard('TestWebKitAPI.SiteIsolation', suite='api-tests'))

    def test_sharding_groups_api_tests_names_groups(self):
        # Groups for state shared only on macOS are added by MacPort, never by the Darwin base class.
        port = self.make_port()
        self.assertIn('media', port.sharding_groups(suite='api-tests'))
        self.assertEqual(['media'], sorted(port.sharding_groups().keys()))

    def test_sharding_groups_api_tests_media_matches(self):
        port = self.make_port()
        for test in [
            'TestWebKitAPI.WebKit.MSEHasMediaStreamingActivity', 'TestWebKitAPI.WebKit.WebAudioAndGetUserMedia',
            'TestWebKitAPI.WebKit.ManagedMSEBasic', 'TestWebKitAPI.WebKit.NowPlayingControlsTests',
            'TestWebKitAPI.WebKit.CrashedAudibleIFrame', 'TestWebKitAPI.WebKit.CaptureMuteState',
            'TestWebKitAPI.MediaSession.Foo', 'TestWebKitAPI.MediaPlayerPrivate.Foo',
            'TestWebKitAPI.MediaPlayerPrivateAVFoundationObjCTest.IsAudible', 'TestWebKitAPI.AudioSession.Foo',
            'TestWebKitAPI.RemoteAudio.Foo', 'TestWebKitAPI.AudioMediaStream.Foo',
            'TestWebKitAPI.CaptureDevice.Foo', 'TestWebKitAPI.ScreenCapture.Foo', 'TestWebKitAPI.AudioCapture.Foo',
            'TestWebKitAPI.VideoCapture.Foo', 'TestWebKitAPI.MediaCapture.Foo', 'TestWebKitAPI.CameraCapture.Foo',
            'TestWebKitAPI.MicrophoneCapture.Foo', 'TestWebKitAPI.MuteCapture.Foo', 'TestWebKitAPI.WebKit.GetUserMedia',
            'TestWebKitAPI.MediaControls.Foo', 'TestWebKitAPI.MediaPlayback.Foo', 'TestWebKitAPI.MediaRecorder.Foo',
            'TestWebKitAPI.MediaCapabilities.Foo', 'TestWebKitAPI.MediaSource.Foo', 'TestWebKitAPI.EncryptedMedia.Foo',
            'TestWebKitAPI.AVFoundationSoftLink.Classes', 'TestWebKitAPI.AudioContext.Foo', 'TestWTF.MediaTime.Foo',
            'TestWebKitAPI.AirPlay.Foo', 'TestWebKitAPI.PlaybackSession.Foo', 'TestWebKitAPI.MediaElement.Foo',
            'TestWebKitAPI.WebKit.Capture', 'TestWebKitAPI.WebKit.CaptureWhileHidden', 'TestWebKitAPI.WebKit2.DISABLED_CaptureMute',
            'TestWebKitAPI.WebKit2.CloseWKWebViewShortlyAfterStartingToCapture', 'TestWebKitAPI.TabCaptureTest.PicksTab',
            'TestWebKitAPI.TabCapturePicker.ShowsAnOverlayInEachWindow',
        ]:
            self.assertEqual('media', port.group_for_shard(test, suite='api-tests'), test)

    def test_sharding_groups_api_tests_media_false_positives(self):
        port = self.make_port()
        for test in [
            'TestIPC.ConnectionRunLoopTest.RunLoopWaitForAndDispatchImmediately',
            'TestIPC.StreamMessageTest.WaitForAnyAsyncReplyAndDispatchImmediatelyDispatchesOneReply',
            'TestWTF.WTF_TinyLRUCache.ClearReleasesRefsImmediately', 'TestWGSL.WGSLMetalCompilationTests.ImmediateAddressSpaceStructPacking',
            'TestWebKitAPI.SiteIsolation.ImmediateActionOverText', 'TestWebKitAPI.WKNavigation.PreferredHTTPSPolicyUserMediatedHTTPFallbackInitialLoad',
            'TestWebKitAPI.SafeBrowsing.ModalShownImmediatelyWhenNoCheck', 'TestWebKitAPI.SiteIsolation.EditMenuAvoidsControlsInIntermediateCrossOriginFrame',
            'TestWebKitAPI.CSSParser.ParseMediaAndStyleRulesNestedToRuleListLimitStackUse',
            'TestWebKitAPI.MediaQueryListCapacity.SingleQueryListIsTightlySized', 'TestWebKitAPI.WKWebViewContentInversion.ControlsInvertedColorsMediaQuery',
            'TestWebKitAPI.JavaScriptCore_RegularExpression.DuplicateNamedCaptureGroupSimple',
            'TestWebKitAPI.WebGPUUncapturedErrorCallback.IsOptional', 'TestWebKitAPI.URLPatternTest.ExplicitRegexGroupMatchesAndReturnsCapture',
            'TestWebKitAPI.ProcessSuspension.TopScrollPocketCaptureViewAfterResuming', 'TestWebKitAPI.WKScrollViewTests.TopScrollPocketCaptureColorAfterSettingHardStyle',
            'TestWebKitAPI.SiteIsolation.MouseCaptureOutsideSubframeDuringDrag',
        ]:
            self.assertEqual(None, port.group_for_shard(test, suite='api-tests'), test)
        for test in ['TestWebKitAPI.WebKit.OtherTest', 'TestWebKitAPI.WebKit.ItemSelection', 'TestWebKitAPI.WebKit', 'TestWebKitAPI.SiteIsolation.Foo']:
            self.assertEqual(None, port.group_for_shard(test, suite='api-tests'), test)

    def test_default_timeout_ms(self):
        super(DarwinTest, self).test_default_timeout_ms()
        self.assertEqual(self.make_port(options=MockOptions(guard_malloc=True)).default_timeout_ms(), 350000)

    def test_warm_up_runner(self):
        port = self.make_port()
        port.create_driver = Mock()
        port._warm_up_runner(1)
        port.create_driver.assert_called_once_with(1)
        run_test = port.create_driver.return_value.run_test
        self.assertEqual(run_test.call_args.args[0].test_name, 'file:///warmup-does-not-exist')
        self.assertEqual(run_test.call_args.kwargs, {'stop_when_done': True})

    def test_warm_up_runner_with_no_timeout(self):
        port = self.make_port(options=MockOptions(configuration='Release', no_timeout=True))
        port.create_driver = Mock()
        port._warm_up_runner(1)
        port.create_driver.assert_not_called()

    def test_api_test_blocklist_platform_gating(self):
        port = self.make_port()
        current_platform = port.api_test_current_configuration().get('platform')
        if current_platform not in ('mac', 'ios'):
            return

        blocklist_path = os.path.join(os.path.dirname(darwin_module.__file__), '..', 'api_tests', 'blocklist.txt')
        port._filesystem.write_text_file(blocklist_path, '\n'.join([
            'TestIPC.AlwaysBlocked',
            'TestIPC.SharedSuite',
            '[ mac ] TestIPC.MacOnly',
            '[ ios ] TestIPC.IOSOnly',
            '',
        ]))

        self.assertTrue(port.is_test_blocklisted('TestIPC.AlwaysBlocked'))
        self.assertTrue(port.is_test_blocklisted('TestIPC.SharedSuite.NestedCase'))

        if current_platform == 'mac':
            self.assertTrue(port.is_test_blocklisted('TestIPC.MacOnly'))
            self.assertFalse(port.is_test_blocklisted('TestIPC.IOSOnly'))
        else:
            self.assertFalse(port.is_test_blocklisted('TestIPC.MacOnly'))
            self.assertTrue(port.is_test_blocklisted('TestIPC.IOSOnly'))

    def test_api_test_blocklist_entries(self):
        port = self.make_port()
        current_platform = port.api_test_current_configuration().get('platform')
        if current_platform not in ('mac', 'ios'):
            return

        blocklist_path = os.path.join(os.path.dirname(darwin_module.__file__), '..', 'api_tests', 'blocklist.txt')
        port._filesystem.write_text_file(blocklist_path, '\n'.join([
            'TestIPC.SharedSuite',
            '[ {} ] TestIPC.SharedSuite.GatedCase'.format(current_platform),
            '[ {} ] TestIPC.Gated'.format(current_platform),
            'TestIPC.Gated',
            '',
        ]))

        entry = port.is_test_blocklisted('TestIPC.SharedSuite.Case')
        self.assertEqual((entry.test_pattern, entry.configurations, entry.line_number), ('TestIPC.SharedSuite', frozenset(), 1))

        entry = port.is_test_blocklisted('TestIPC.SharedSuite.GatedCase')
        self.assertEqual((entry.test_pattern, entry.configurations, entry.line_number), ('TestIPC.SharedSuite.GatedCase', frozenset([current_platform]), 2))

        entry = port.is_test_blocklisted('TestIPC.Gated')
        self.assertEqual((entry.configurations, entry.line_number), (frozenset([current_platform]), 3))

        self.assertIsNone(port.is_test_blocklisted('TestIPC.Unlisted'))
        self.assertEqual(port.filter_api_tests_by_blocklist(['TestIPC.Gated', 'TestIPC.Unlisted']), (['TestIPC.Unlisted'], ['TestIPC.Gated']))

    def test_api_test_blocklist_swift_testing_entries(self):
        port = self.make_port()
        blocklist_path = os.path.join(os.path.dirname(darwin_module.__file__), '..', 'api_tests', 'blocklist.txt')
        port._filesystem.write_text_file(blocklist_path, '\n'.join([
            'TestWebKitAPI.Outer/Inner',
            'TestWebKitAPI.SwiftSuite',
            'TestWebKitAPI.SwiftTests/blocked()',
            '',
        ]))

        self.assertTrue(port.is_test_blocklisted('TestWebKitAPI.SwiftSuite/works()'))
        self.assertTrue(port.is_test_blocklisted('TestWebKitAPI.SwiftSuite/works(argument:)'))
        self.assertTrue(port.is_test_blocklisted('TestWebKitAPI.Outer/Inner/works()'))
        self.assertTrue(port.is_test_blocklisted('TestWebKitAPI.SwiftTests/blocked()'))
        self.assertFalse(port.is_test_blocklisted('TestWebKitAPI.SwiftTests/works()'))
        self.assertFalse(port.is_test_blocklisted('TestWebKitAPI.Outer/works()'))
        self.assertFalse(port.is_test_blocklisted('TestWebKitAPI.OtherSwiftSuite/works()'))

    def assert_name(self, port_name, os_version_string, expected):
        host = MockSystemHost(os_name=self.os_name, os_version=VersionNameMap.map().from_name(os_version_string)[1])
        port = self.make_port(host=host, port_name=port_name)
        self.assertEqual(expected, port.name())

    def test_show_results_html_file(self):
        port = self.make_port()
        # Delay setting a should_log executive to avoid logging from MacPort.__init__.
        port._executive = MockExecutive(should_log=True)
        with OutputCapture(level=logging.INFO) as captured:
            port.show_results_html_file('test.html')
        self.assertEqual(
            captured.root.log.getvalue(),
            "MOCK popen: ['Tools/Scripts/run-safari', '--release', '--no-saved-state', '-NSOpen', 'test.html'], cwd=/mock-checkout\n",
        )

    def test_helper_starts(self):
        host = MockSystemHost(MockExecutive())
        port = self.make_port(host)
        with OutputCapture():
            host.executive._proc = MockProcess('ready\n')
            port.start_helper()
            port.stop_helper()

        # make sure trying to stop the helper twice is safe.
        port.stop_helper()

    def test_helper_fails_to_start(self):
        host = MockSystemHost(MockExecutive())
        port = self.make_port(host)
        with OutputCapture():
            port.start_helper()
            port.stop_helper()

    def test_helper_fails_to_stop(self):
        host = MockSystemHost(MockExecutive())
        host.executive._proc = MockProcess()

        def bad_waiter():
            raise IOError('failed to wait')
        host.executive._proc.wait = bad_waiter

        port = self.make_port(host)
        with OutputCapture():
            port.start_helper()
            port.stop_helper()

    def test_crashlog_path(self):
        port = self.make_port()
        self.assertEqual(port.path_to_crash_logs(), '/Users/mock/Library/Logs/CrashReporter')

        host = MockSystemHost(filesystem=MockFileSystem(files={'/Users/mock/Library/Logs/DiagnosticReports/crashlog.crash': None}))
        port = self.make_port(host)
        self.assertEqual(port.path_to_crash_logs(), '/Users/mock/Library/Logs/DiagnosticReports')

    def test_crash_log_directories(self):
        port = self.make_port()
        self.assertEqual(port.crash_log_directories(), ['/Users/mock/Library/Logs/CrashReporter'])

        host = MockSystemHost(filesystem=MockFileSystem(files={
            '/Users/mock/Library/Logs/DiagnosticReports/crashlog.crash': None,
            '/Library/Logs/CrashboardArchive/somefile.ips': None,
        }))
        port = self.make_port(host)
        self.assertEqual(port.crash_log_directories(), [
            '/Users/mock/Library/Logs/DiagnosticReports',
            '/Library/Logs/CrashboardArchive',
        ])

    def test_tailspin(self):

        def logging_run_command(args):
            print(args)

        port = self.make_port()
        port.host.filesystem.files['/__im_tmp/tmp_0_/test-42-tailspin-temp.txt'] = 'Temporary tailspin output file'
        port.host.filesystem.files['/__im_tmp/tmp_0_/test-42-tailspin.txt'] = 'Symbolocated tailspin file'
        port.host.executive = MockExecutive2(run_command_fn=logging_run_command)
        with OutputCapture() as captured:
            port.sample_process('test', 42)
        self.assertEqual(
            captured.stdout.getvalue(),
            """['/usr/bin/sudo', '-n', '/usr/bin/tailspin', 'save', '-n', '/__im_tmp/tmp_0_/test-42-tailspin-temp.txt']
['/usr/sbin/spindump', '-i', '/__im_tmp/tmp_0_/test-42-tailspin-temp.txt', '-file', '/__im_tmp/tmp_0_/test-42-tailspin.txt', '-noBulkSymbolication']
""",
        )
        self.assertEqual(port.host.filesystem.files['/mock-build/layout-test-results/test-42-tailspin.txt'], 'Symbolocated tailspin file')
        self.assertIsNone(port.host.filesystem.files['/__im_tmp/tmp_0_/test-42-tailspin-temp.txt'])
        self.assertIsNone(port.host.filesystem.files['/__im_tmp/tmp_0_/test-42-tailspin.txt'])

    def test_sample_process(self):

        def logging_run_command(args):
            if args[0] == '/usr/bin/sudo':
                return 1
            print(args)
            return 0

        port = self.make_port()
        port.host.filesystem.files['/__im_tmp/tmp_0_/test-42-sample.txt'] = 'Sample file'
        port.host.executive = MockExecutive2(run_command_fn=logging_run_command)
        with OutputCapture() as captured:
            port.sample_process('test', 42)
        self.assertEqual(
            captured.stdout.getvalue(),
            "['/usr/bin/sample', 42, 10, 10, '-file', '/__im_tmp/tmp_0_/test-42-sample.txt']\n",
        )
        self.assertEqual(port.host.filesystem.files['/mock-build/layout-test-results/test-42-sample.txt'], 'Sample file')
        self.assertIsNone(port.host.filesystem.files['/__im_tmp/tmp_0_/test-42-sample.txt'])

    def test_sample_process_exception(self):
        def throwing_run_command(args):
            if args[0] == '/usr/bin/sudo':
                return 1
            raise ScriptError("MOCK script error")

        port = self.make_port()
        port.host.executive = MockExecutive2(run_command_fn=throwing_run_command)
        with OutputCapture() as captured:
            port.sample_process('test', 42)
        self.assertEqual(captured.stdout.getvalue(), '')

    def test_get_crash_log(self):
        port = self.make_port(port_name=self.port_name)
        port._get_crash_log('DumpRenderTree', 1234, None, None, time.time(), wait_for_log=False)

    def test_stderr_patterns_to_strip(self):
        content = '\n'.join([
            'Some log line',
            'nil host used in call to allowsAnyHTTPSCertificateForHost',
            'nil host used in call to allowsSpecificHTTPSCertificateForHost',
            'Some other log line',
            '',
        ])
        port = self.make_port(port_name=self.port_name)
        for pattern in port.stderr_patterns_to_strip():
            content = re.sub(pattern[0], pattern[1], content)

        self.assertEqual(
            content, 'Some log line\nSome other log line\n'
        )
