# Copyright (C) 2011 Google Inc. All rights reserved.
# Copyright (C) 2017 Igalia S.L. All rights reserved.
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
#    * Neither the name of the copyright holder nor the names of its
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

import os
import sys
import unittest

from webkitpy.common.system.executive_mock import MockExecutive, MockExecutive2
from webkitpy.common.system.filesystem_mock import MockFileSystem
from webkitpy.port.wpe import WPEPort
from webkitpy.port import Driver, port_testcase
from webkitpy.thirdparty.mock import Mock, patch
from webkitpy.tool.mocktool import MockOptions
from webkitcorepy import OutputCapture
import logging

class WPEPortTest(port_testcase.PortTestCase):
    port_name = 'wpe'
    port_maker = WPEPort

    def test_default_baseline_search_path(self):
        port = self.make_port()
        self.assertEqual(port.default_baseline_search_path(),
                         ['/mock-checkout/LayoutTests/platform/wpe',
                          '/mock-checkout/LayoutTests/platform/glib',
                          '/mock-checkout/LayoutTests/platform/wk2'])

    def test_port_specific_expectations_files(self):
        port = self.make_port()
        self.assertEqual(port.expectations_files(),
                         ['/mock-checkout/LayoutTests/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/wk2/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/glib/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/wpe/TestExpectations'])

    def test_port_legacy_api_specific_expectations_files(self):
        port = self.make_port(options=MockOptions(configuration='Release', wpe_legacy_api=True))
        self.assertEqual(port.expectations_files(),
                         ['/mock-checkout/LayoutTests/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/wk2/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/glib/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/wpe/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/wpe-legacy-api/TestExpectations'])

    def test_gpu_baseline_search_path(self):
        port = self.make_port(options=MockOptions(configuration='Release', gl_rendering_backend='gpu'))
        self.assertEqual(port.default_baseline_search_path(),
                         ['/mock-checkout/LayoutTests/platform/wpe-gpu',
                          '/mock-checkout/LayoutTests/platform/wpe',
                          '/mock-checkout/LayoutTests/platform/glib',
                          '/mock-checkout/LayoutTests/platform/wk2'])

    def test_port_gpu_specific_expectations_files(self):
        port = self.make_port(options=MockOptions(configuration='Release', gl_rendering_backend='gpu'))
        self.assertEqual(port.expectations_files(),
                         ['/mock-checkout/LayoutTests/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/wk2/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/glib/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/wpe/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/wpe-gpu/TestExpectations'])

    def test_skia_gpu_baseline_search_path(self):
        port = self.make_port(options=MockOptions(configuration='Release', gl_rendering_backend='gpu', skia_rendering_backend='gpu'))
        self.assertEqual(port.default_baseline_search_path(),
                         ['/mock-checkout/LayoutTests/platform/wpe-skia-gpu',
                          '/mock-checkout/LayoutTests/platform/wpe-gpu',
                          '/mock-checkout/LayoutTests/platform/wpe',
                          '/mock-checkout/LayoutTests/platform/glib',
                          '/mock-checkout/LayoutTests/platform/wk2'])

    def test_skia_gpu_with_software_gl_baseline_search_path(self):
        port = self.make_port(options=MockOptions(configuration='Release', skia_rendering_backend='gpu'))
        self.assertEqual(port.default_baseline_search_path(),
                         ['/mock-checkout/LayoutTests/platform/wpe',
                          '/mock-checkout/LayoutTests/platform/glib',
                          '/mock-checkout/LayoutTests/platform/wk2'])

    def test_port_skia_gpu_specific_expectations_files(self):
        port = self.make_port(options=MockOptions(configuration='Release', gl_rendering_backend='gpu', skia_rendering_backend='gpu'))
        self.assertEqual(port.expectations_files(),
                         ['/mock-checkout/LayoutTests/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/wk2/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/glib/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/wpe/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/wpe-gpu/TestExpectations',
                          '/mock-checkout/LayoutTests/platform/wpe-skia-gpu/TestExpectations'])

    def test_crashes_passing_on_retry_are_flaky(self):
        port = self.make_port()
        self.assertTrue(port.should_retry_crashes())
        self.assertTrue(port.should_report_crashes_passing_on_retry_as_flaky())

    def test_default_timeout_ms(self):
        self.assertEqual(self.make_port(options=MockOptions(configuration='Release')).default_timeout_ms(), 30000)
        self.assertEqual(self.make_port(options=MockOptions(configuration='Debug')).default_timeout_ms(), 60000)
        self.assertEqual(self.make_port(options=MockOptions(configuration='Release', leaks=True, wrapper="valgrind")).default_timeout_ms(), 300000)
        self.assertEqual(self.make_port(options=MockOptions(configuration='Debug', leaks=True, wrapper="valgrind")).default_timeout_ms(), 600000)

    def test_architecture_default(self):
        port = self.make_port()
        self.assertEqual(port.architecture(), port.host.platform.architecture())

    def test_architecture_cli_override(self):
        port = self.make_port(options=MockOptions(configuration='Release', architecture='custom_arch'))
        self.assertEqual(port.architecture(), 'custom_arch')

    def test_architecture_aarch64_normalization(self):
        port = self.make_port()
        port.host.platform._architecture = 'aarch64'
        self.assertEqual(port.architecture(), 'arm64')

    def test_architecture_cli_override_aarch64(self):
        port = self.make_port(options=MockOptions(configuration='Release', architecture='aarch64'))
        self.assertEqual(port.architecture(), 'arm64')

    def test_all_test_configurations_architectures(self):
        port = self.make_port()
        configurations = port.all_test_configurations()
        architectures = {config.architecture for config in configurations}
        self.assertEqual(architectures, {'x86_64', 'arm64'})

    def test_get_crash_log(self):
        # This function tested in linux_get_crash_log_unittest.py
        pass

    def test_default_upload_configuration(self):
        port = self.make_port()
        port.host.filesystem.write_text_file(
            '/mock-checkout/Source/cmake/OptionsWPE.cmake',
            'SET_PROJECT_VERSION(2 51 4)\n'
        )
        configuration = port.configuration_for_upload()
        self.assertEqual(configuration['architecture'], port.architecture())
        self.assertEqual(configuration['is_simulator'], False)
        self.assertEqual(configuration['platform'], 'WPE')
        self.assertEqual(configuration['style'], 'release')
        self.assertEqual(configuration['version'], '2.51')
        self.assertNotIn('version_name', configuration)

    def test_get_browser_path(self):
        port = self.make_port()
        # do not rename or remove port.get_browser_path() without also
        # updating webkitpy/browserperfdash/plans/browser_binary_size.py
        mb_path = port.get_browser_path('MiniBrowser')
        self.assertTrue(mb_path.endswith('/MiniBrowser'))

    def test_setup_environ_for_test_wpe_prefix(self):
        environment_user = {'WPE_PLATFORM':  'drm',
                            'WPE_DRM_DEVICE': 'drm1',
                            'WPE_USE_EXPLICIT_SYNC': '1',
                            'WPE_RANDOM_VAR': 'randValue',
                            'WPE-NOTPASS': '0',
                            'WPEWEBKIT_NOT_PASS': '0'}
        # Test that WPE_ prefixed variables from the environment are allowed on the generic
        # base driver. Specific drivers (like headless or wayland) can filter-out or override
        # some of this variables. But that is tested on their respective unit test files.
        with patch('os.environ', environment_user), patch('sys.platform', 'linux2'):
            port = self.make_port()
            driver = Driver(port, None, pixel_tests=False)
            environment_driver_test = driver._setup_environ_for_test()
            for var in environment_user:
                if var.startswith('WPE_'):
                    self.assertIn(var, environment_driver_test)
                    self.assertEqual(environment_user[var], environment_driver_test[var])
                else:
                    self.assertNotIn(var, environment_driver_test)

    def test_driver_creates_gstreamer_registry_before_starting(self):
        with patch('os.environ', {}), patch('sys.platform', 'linux'):
            port = self.make_port()
            commands = []

            def create_registry(args):
                commands.append(args)
                port._filesystem.maybe_make_directory(port._filesystem.join(str(driver._driver_tempdir), 'appcache', 'gstreamer-1.0'))
                return 0

            port._executive = MockExecutive2(run_command_fn=create_registry)
            driver = Driver(port, None, pixel_tests=False)
            environment = driver._setup_environ_for_test()
            self.assertEqual(commands, [['gst-inspect-1.0', '--version']])
            self.assertTrue(environment['XDG_CACHE_HOME'].startswith(str(driver._driver_tempdir)))

            # The registry is already in the cache directory of this driver.
            driver._setup_environ_for_test()
            self.assertEqual(len(commands), 1)

    def test_driver_does_not_create_gstreamer_registry_with_gst_registry(self):
        with patch('os.environ', {'GST_REGISTRY': '/user/registry.bin'}), patch('sys.platform', 'linux'):
            port = self.make_port()
            port._executive = MockExecutive2(run_command_fn=lambda args: self.fail('gst-inspect-1.0 should not run'))
            environment = Driver(port, None, pixel_tests=False)._setup_environ_for_test()
            self.assertEqual(environment['GST_REGISTRY'], '/user/registry.bin')
