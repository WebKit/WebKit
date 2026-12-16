# Copyright (C) 2012 Google Inc. All rights reserved.
# Copyright (C) 2020 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions are
# met:
#
#     * Redistributions of source code must retain the above copyright
# notice, this list of conditions and the following disclaimer.
#     * Redistributions in binary form must reproduce the above
# copyright notice, this list of conditions and the following disclaimer
# in the documentation and/or other materials provided with the
# distribution.
#     * Neither the name of Google Inc. nor the names of its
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

import sys
import unittest

from webkitpy.common.system.executive_mock import MockExecutive
from webkitpy.common.host_mock import MockHost
from webkitpy.port import test
from webkitpy.layout_tests.servers.apache_http_server import LayoutTestApacheHttpd

from webkitcorepy import OutputCapture


class TestLayoutTestApacheHttpd(unittest.TestCase):
    def test_start_cmd(self):
        # Fails on win - see https://bugs.webkit.org/show_bug.cgi?id=84726
        if sys.platform.startswith('win') or sys.platform == 'cygwin':
            return

        def fake_pid(_):
            host.filesystem.write_text_file('/tmp/WebKit/httpd.pid', '42')
            return True

        host = MockHost()
        host.executive = MockExecutive(should_log=True)
        test_port = test.TestPort(host)
        host.filesystem.write_text_file(test_port._path_to_apache_config_file(), '')
        host.filesystem.write_text_file(
            "/mock-checkout/Tools/Scripts/webkitpy/layout_tests/servers/aliases.json", '[["/js-test-resources", "resources"], ["/media-resources", "media"], ["/test/test.file", "resources/testfile"]]')

        server = LayoutTestApacheHttpd(test_port, "/mock/output_dir")
        server._check_that_all_ports_are_available = lambda: True
        server._is_server_running_on_all_ports = lambda: True
        server._wait_for_action = fake_pid

        self.assertEqual(server.ports_to_forward(), [8000, 8080, 8443])

        with OutputCapture():
            server.start()
            server.stop()

        self.assertTrue(host.filesystem.exists("/mock/output_dir/httpd.conf"))
<<<<<<< HEAD
=======

    def test_start_cmd_sar3_alias_present_when_dir_exists(self):
        host = MockHost()
        host.executive = MockExecutive(should_log=False)
        test_port = test.TestPort(host)
        host.filesystem.write_text_file(test_port._path_to_apache_config_file(), '')
        host.filesystem.write_text_file(
            "/mock-checkout/Tools/Scripts/webkitpy/layout_tests/servers/aliases.json", '[["/js-test-resources", "resources"]]')
        host.filesystem.maybe_make_directory(
            host.filesystem.join(test_port.layout_tests_dir(), "sar3", "http", "tests"))

        server = LayoutTestApacheHttpd(test_port, "/mock/output_dir")

        sar3_path = host.filesystem.join(test_port.layout_tests_dir(), "sar3", "http", "tests")
        self.assertIn('Alias /sar3/ "%s/"' % sar3_path, server._start_cmd)

    def test_start_cmd_sar3_alias_absent_when_dir_missing(self):
        host = MockHost()
        host.executive = MockExecutive(should_log=False)
        test_port = test.TestPort(host)
        host.filesystem.write_text_file(test_port._path_to_apache_config_file(), '')
        host.filesystem.write_text_file(
            "/mock-checkout/Tools/Scripts/webkitpy/layout_tests/servers/aliases.json", '[["/js-test-resources", "resources"]]')

        server = LayoutTestApacheHttpd(test_port, "/mock/output_dir")

        self.assertFalse(any('/sar3/' in arg for arg in server._start_cmd))

    def test_start_cmd_aliases_every_sar_root(self):
        host = MockHost()
        host.executive = MockExecutive(should_log=False)
        test_port = test.TestPort(host)
        host.filesystem.write_text_file(test_port._path_to_apache_config_file(), '')
        host.filesystem.write_text_file(
            "/mock-checkout/Tools/Scripts/webkitpy/layout_tests/servers/aliases.json", '[["/js-test-resources", "resources"]]')
        for name in ("sar3", "sar4", "sar5"):
            host.filesystem.maybe_make_directory(
                host.filesystem.join(test_port.layout_tests_dir(), name, "http", "tests"))

        server = LayoutTestApacheHttpd(test_port, "/mock/output_dir")

        for name in ("sar3", "sar4", "sar5"):
            path = host.filesystem.join(test_port.layout_tests_dir(), name, "http", "tests")
            self.assertIn('Alias /%s/ "%s/"' % (name, path), server._start_cmd)
>>>>>>> 20130db18064 (Generalize HTTP and WPT layout test support from LayoutTests/sar3/ to any LayoutTests/sarN/)
