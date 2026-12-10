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

import ast
import errno
import itertools
import json
import logging
import optparse
import os
import tempfile
import unittest

from unittest import mock

from webkitpy.common.host_mock import MockHost
from webkitpy.common.system.filesystem import FileSystem
from webkitpy.common.webkit_finder import WebKitFinder
from webkitpy.port import Port
from webkitpy.webdriver_tests import webdriver_w3c_web_server
from webkitpy.webdriver_tests.webdriver_w3c_web_server import WebDriverW3CWebServer

FIXTURE_HTTP_PORT = 8802
FIXTURE_HTTPS_PORT = 9444
FIRST_FREE_PORT = 41000

FIXTURE_CONFIG = {
    'browser_host': 'localhost',
    'ports': {
        'http': [FIXTURE_HTTP_PORT, None],
        'https': [FIXTURE_HTTPS_PORT, None],
        'ws': [None],
        'wss': [None],
    },
    'doc_root': '%DOC_ROOT%',
    'aliases': [
        {'url-path': '/_pdf_js/pdf.js', 'local-dir': 'tools/third_party/pdf_js/'},
    ],
    'ssl': {
        'type': 'openssl',
        'openssl': {
            'openssl_binary': 'openssl',
            'base_path': '%CERTS_DIR%',
            'force_regenerate': False,
        },
    },
}


WPT_TOOLS_PATH = os.path.join(WebKitFinder(FileSystem()).webkit_base(), 'LayoutTests', 'imported', 'w3c', 'web-platform-tests', 'tools')
SERVE_PY_PATH = os.path.join(WPT_TOOLS_PATH, 'serve', 'serve.py')
WPTSERVE_SERVER_PY_PATH = os.path.join(WPT_TOOLS_PATH, 'wptserve', 'wptserve', 'server.py')


def _read_source(path):
    with open(path, encoding='utf-8') as source:
        return source.read()


def _wptserve_default_port_keys():
    # The port keys of wptserve's own defaults, read from serve.py so that a reimport that adds
    # a server shows up here.
    tree = ast.parse(_read_source(SERVE_PY_PATH))
    for node in ast.walk(tree):
        if not isinstance(node, ast.ClassDef) or node.name != 'ConfigBuilder':
            continue
        for statement in node.body:
            if not isinstance(statement, ast.Assign):
                continue
            if not any(isinstance(target, ast.Name) and target.id == '_default' for target in statement.targets):
                continue
            for key, value in zip(statement.value.keys, statement.value.values):
                if isinstance(key, ast.Constant) and key.value == 'ports':
                    return sorted(ast.literal_eval(value).keys())
    raise AssertionError('No ports in ConfigBuilder._default in %s' % SERVE_PY_PATH)


def _single_match(matches, description):
    if len(matches) != 1:
        raise AssertionError('Expected exactly one %s in %s, found %d' % (description, SERVE_PY_PATH, len(matches)))
    return matches[0]


def _wptserve_log_format():
    # The format wptserve's log handler uses, read from serve.py.
    matches = []
    for node in ast.walk(ast.parse(_read_source(SERVE_PY_PATH))):
        if not isinstance(node, ast.Call) or not isinstance(node.func, ast.Attribute) or node.func.attr != 'Formatter':
            continue
        if not isinstance(node.func.value, ast.Name) or node.func.value.id != 'logging':
            continue
        if len(node.args) == 1 and isinstance(node.args[0], ast.Constant) and isinstance(node.args[0].value, str):
            matches.append(node.args[0].value)
    return _single_match(matches, 'logging.Formatter(<format>) call')


def _wptserve_process_name_format():
    # The name format of wptserve's server processes, read from serve.py.
    matches = []
    for node in ast.walk(ast.parse(_read_source(SERVE_PY_PATH))):
        if not isinstance(node, ast.keyword) or node.arg != 'name':
            continue
        value = node.value
        if isinstance(value, ast.BinOp) and isinstance(value.op, ast.Mod) and isinstance(value.left, ast.Constant) and isinstance(value.left.value, str):
            matches.append(value.left.value)
    return _single_match(matches, 'name=<format> % (...) keyword')


def _wptserve_started_schemes():
    return sorted(set(_wptserve_default_port_keys()) - {'dns', 'webtransport-h3', 'ws', 'wss'})


def _fake_socket_class(script, events):
    ports = iter(script)

    class FakeSocket(object):
        def __init__(self, *args, **kwargs):
            self._port = None

        def bind(self, address):
            self._port = next(ports)
            events.append(('bind', self._port))

        def getsockname(self):
            return ('127.0.0.1', self._port)

        def close(self):
            events.append(('close', self._port))

    return FakeSocket


class _FakeProcess(object):
    def __init__(self, pid):
        self.pid = pid
        self.returncode = None

    def wait(self):
        return 0


class _ServerTestCase(unittest.TestCase):
    patch_find_free_ports = True
    patch_wait_for_server = True

    def setUp(self):
        self.host = MockHost()
        self.host.filesystem.symlink = mock.Mock()
        options = optparse.Values()
        options.ensure_value('results_directory', '/mock/output_dir')
        self.port = Port(self.host, 'test', options)

        webdriver_doc_root = os.path.join(WebKitFinder(self.host.filesystem).path_from_webkit_base('WebDriverTests'), 'imported', 'w3c')
        self.host.filesystem.write_text_file(os.path.join(webdriver_doc_root, 'config.json'), json.dumps(FIXTURE_CONFIG))

        self.popen_argvs = []
        self._pids = itertools.count(1000)

        def fake_popen(cmd, **kwargs):
            self.popen_argvs.append(list(cmd))
            return _FakeProcess(next(self._pids))

        self.popen = mock.patch.object(self.port._executive, 'popen', side_effect=fake_popen).start()
        self.interrupt = mock.patch.object(self.port._executive, 'interrupt', mock.Mock()).start()

        self._free_ports = itertools.count(FIRST_FREE_PORT)
        if self.patch_find_free_ports:
            self.find_free_port = mock.patch.object(WebDriverW3CWebServer, '_find_free_ports', side_effect=lambda host, count, exclude=(): [next(self._free_ports) for _ in range(count)]).start()
        if self.patch_wait_for_server:
            self.wait_for_server = mock.patch.object(WebDriverW3CWebServer, '_wait_for_server', return_value=True).start()

        mock.patch.dict(os.environ).start()
        os.environ.pop('WEBDRIVER_W3C_HTTP_PORT', None)
        os.environ.pop('WEBDRIVER_W3C_HTTPS_PORT', None)

        self.addCleanup(mock.patch.stopall)

    def _config_argument(self, argv):
        return argv[argv.index('--config') + 1]

    def _written_config(self, argv):
        return json.loads(self.host.filesystem.read_text_file(self._config_argument(argv)))

    def _aliases_dir(self, server):
        return os.path.join(server._runtime_path, '_aliases')


class WebDriverW3CWebServerTest(_ServerTestCase):

    def test_two_instances_get_distinct_runtime_state(self):
        a = WebDriverW3CWebServer(self.port)
        b = WebDriverW3CWebServer(self.port)
        a.start(wait=False)
        b.start(wait=False)

        self.assertNotEqual(a._runtime_path, b._runtime_path)
        self.assertNotEqual(a._pid_file, b._pid_file)
        self.assertNotEqual(a._config_path, b._config_path)
        self.assertNotEqual(a.http_port(), b.http_port())
        self.assertNotEqual(a.https_port(), b.https_port())
        self.assertNotEqual(a.cacert_pem_file(), b.cacert_pem_file())

        free_ports = set(range(FIRST_FREE_PORT, FIRST_FREE_PORT + 4))
        self.assertEqual({a.http_port(), a.https_port(), b.http_port(), b.https_port()}, free_ports)

        for server in (a, b):
            self.assertFalse(server._config_path.startswith(server.document_root() + os.sep))
            self.assertTrue(self._aliases_dir(server).startswith(server._runtime_path + os.sep))
            self.assertTrue(self.host.filesystem.isdir(self._aliases_dir(server)))

        a.wait_until_started()
        b.wait_until_started()

    def test_start_does_not_signal_foreign_pid(self):
        tmpdir = '/tmp' if self.host.platform.is_mac() else tempfile.gettempdir()
        legacy_pid_file = os.path.join(tmpdir, 'WebKitWebDriverTests', 'wptwd.pid')
        foreign_pid = 4242
        self.host.filesystem.write_text_file(legacy_pid_file, str(foreign_pid))

        server = WebDriverW3CWebServer(self.port)
        server.start()

        self.assertNotIn(mock.call(foreign_pid), self.interrupt.call_args_list)
        self.assertEqual(self.host.filesystem.read_text_file(legacy_pid_file), str(foreign_pid))

    def test_stop_leaves_other_instance_intact(self):
        a = WebDriverW3CWebServer(self.port)
        b = WebDriverW3CWebServer(self.port)
        a.start()
        b.start()
        a_runtime_path = a._runtime_path

        a.stop()

        filesystem = self.host.filesystem
        self.assertTrue(filesystem.exists(b._config_path))
        self.assertTrue(filesystem.exists(b._pid_file))
        self.assertTrue(filesystem.exists(os.path.join(self._aliases_dir(b), 'pdf.js.headers')))
        self.assertFalse(filesystem.exists(a_runtime_path))

    def test_env_pins_ports(self):
        with mock.patch.dict(os.environ, {'WEBDRIVER_W3C_HTTP_PORT': '18802', 'WEBDRIVER_W3C_HTTPS_PORT': '19444'}):
            server = WebDriverW3CWebServer(self.port)
            server.start()

        self.assertEqual(server.http_port(), 18802)
        self.assertEqual(server.https_port(), 19444)
        config = self._written_config(self.popen_argvs[-1])
        self.assertEqual(config['ports']['http'][0], 18802)
        self.assertEqual(config['ports']['https'][0], 19444)
        self.find_free_port.assert_not_called()

    def test_serve_command_disables_h2_and_uses_run_config(self):
        server = WebDriverW3CWebServer(self.port)
        server.start()

        argv = self.popen_argvs[-1]
        self.assertIn('--no-h2', argv)
        self.assertEqual(self._config_argument(argv), server._config_path)

    def test_run_config_sets_every_port_key(self):
        server = WebDriverW3CWebServer(self.port)
        server.start()

        ports = self._written_config(self.popen_argvs[-1])['ports']
        for key in _wptserve_default_port_keys():
            if key == 'dns':
                continue
            self.assertIn(key, ports)
        for key, value in ports.items():
            if key in ('http', 'https', 'ws', 'wss'):
                continue
            self.assertEqual(value, ['auto'], key)
        self.assertNotIn('h2', ports)
        self.assertEqual(ports['http'], [server.http_port(), None])
        self.assertEqual(ports['https'], [server.https_port(), None])

    def test_run_config_leaves_websocket_servers_off(self):
        server = WebDriverW3CWebServer(self.port)
        server.start()

        ports = self._written_config(self.popen_argvs[-1])['ports']
        self.assertEqual(ports['ws'], [None])
        self.assertEqual(ports['wss'], [None])

    def test_listener_schemes_cover_every_started_port(self):
        server = WebDriverW3CWebServer(self.port)
        server.start()

        self.assertEqual(set(server._listener_schemes), set(_wptserve_started_schemes()))

    def _written_logging_level(self, source_config):
        filesystem = self.host.filesystem
        webdriver_doc_root = os.path.join(WebKitFinder(filesystem).path_from_webkit_base('WebDriverTests'), 'imported', 'w3c')
        filesystem.write_text_file(os.path.join(webdriver_doc_root, 'config.json'), json.dumps(source_config))
        server = WebDriverW3CWebServer(self.port)
        server.start()
        return self._written_config(self.popen_argvs[-1])['logging']

    def test_run_config_keeps_debug_logging(self):
        for level in ('debug', 'DEBUG'):
            with self.subTest(level=level):
                config = dict(FIXTURE_CONFIG, logging={'level': level})
                self.assertEqual(self._written_logging_level(config)['level'].lower(), 'debug')

    def test_run_config_forces_info_logging(self):
        cases = [
            ('no logging key', None),
            ('logging is null', {'logging': None}),
            ('no level', {'logging': {}}),
            ('level is null', {'logging': {'level': None}}),
            ('level is not a string', {'logging': {'level': 10}}),
            ('warning', {'logging': {'level': 'warning'}}),
            ('ERROR', {'logging': {'level': 'ERROR'}}),
        ]
        for description, overrides in cases:
            with self.subTest(description):
                config = dict(FIXTURE_CONFIG, **(overrides or {}))
                self.assertEqual(self._written_logging_level(config)['level'], 'info')

        with self.subTest('other logging keys are kept'):
            config = dict(FIXTURE_CONFIG, logging={'level': 'warning', 'suppress_handler_traceback': True})
            self.assertEqual(self._written_logging_level(config), {'level': 'info', 'suppress_handler_traceback': True})

    def test_start_failure_before_ready_cleans_up(self):
        opened = []
        original_open = self.host.filesystem.open_text_file_for_writing

        def capturing_open(*args, **kwargs):
            file_object = original_open(*args, **kwargs)
            opened.append(file_object)
            return file_object

        mock.patch.object(self.host.filesystem, 'open_text_file_for_writing', side_effect=capturing_open).start()
        self.popen.side_effect = OSError(errno.ENOENT, 'no such file')
        server = WebDriverW3CWebServer(self.port)

        with self.assertRaises(OSError):
            server.start()

        self.assertEqual(len(opened), 1)
        self.assertTrue(opened[0].closed)
        self.assertIsNone(server._wsout)
        self.assertFalse(self.host.filesystem.exists(server._runtime_path))

    def test_port_conflict_fails_loudly_without_retry(self):
        self.wait_for_server.return_value = False
        server = WebDriverW3CWebServer(self.port)
        server.start(wait=False)
        port = server.https_port()
        in_use = os.strerror(errno.EADDRINUSE)
        server._wsout.write('[2026-11-21 11:42:28,811 https on port %d] CRITICAL - Failed to start HTTP server on port %d; is something already using that port?\n' % (port, port))
        server._wsout.write('[2026-11-21 11:42:28,812 https on port %d] CRITICAL - Caught exception from wptserve.WebTestHttpd: [Errno %d] %s\n' % (port, errno.EADDRINUSE, in_use))

        with self.assertLogs('webkitpy.webdriver_tests.webdriver_w3c_web_server', level=logging.ERROR):
            with self.assertRaises(RuntimeError) as raised:
                server.wait_until_started()

        self.assertIn('already in use on port %d' % port, str(raised.exception))
        self.assertIn(server._output_log_path, str(raised.exception))
        self.assertEqual(self.popen.call_count, 1)
        self.assertTrue(self.host.filesystem.isdir(server._runtime_path))
        self.assertIn(in_use, self.host.filesystem.read_text_file(server._output_log_path))

    def test_constructor_has_no_filesystem_side_effects(self):
        filesystem = self.host.filesystem
        dirs_before = set(filesystem.dirs)
        files_before = dict(filesystem.files)

        server = WebDriverW3CWebServer(self.port)
        self.assertEqual(filesystem.dirs, dirs_before)
        self.assertIsNone(server._runtime_path)

        server.stop()
        self.assertEqual(filesystem.dirs, dirs_before)
        self.assertEqual(filesystem.files, files_before)
        self.interrupt.assert_not_called()

    def test_failed_start_keeps_runtime_dir(self):
        self.wait_for_server.return_value = False
        server = WebDriverW3CWebServer(self.port)

        with self.assertLogs('webkitpy.webdriver_tests.webdriver_w3c_web_server', level=logging.ERROR) as captured:
            with self.assertRaises(RuntimeError):
                server.start()
        server.stop()

        self.assertTrue(self.host.filesystem.isdir(server._runtime_path))
        self.assertTrue(any(server._output_log_path in line for line in captured.output))
        self.assertEqual(self.popen.call_count, 1)


class PinnedPortTest(_ServerTestCase):
    patch_find_free_ports = False

    def setUp(self):
        super(PinnedPortTest, self).setUp()
        self.socket_events = []
        fake_socket_module = mock.Mock(socket=_fake_socket_class([18802, 5001], self.socket_events))
        mock.patch.object(webdriver_w3c_web_server, 'socket', fake_socket_module).start()

    def test_free_port_never_reuses_a_pinned_port(self):
        with mock.patch.dict(os.environ, {'WEBDRIVER_W3C_HTTP_PORT': '18802'}):
            server = WebDriverW3CWebServer(self.port)
            server.start()

        self.assertEqual(server.http_port(), 18802)
        self.assertEqual(server.https_port(), 5001)


class ReadinessTest(_ServerTestCase):
    patch_wait_for_server = False

    def setUp(self):
        super(ReadinessTest, self).setUp()
        mock.patch.object(self.port._executive, 'check_running_pid', return_value=True).start()
        mock.patch.object(WebDriverW3CWebServer, '_accepts_connections', return_value=True).start()
        self.server = WebDriverW3CWebServer(self.port)
        self.server.start(wait=False)

    def _write_listener_lines(self, skip=None, https_port=None, https_url_suffix=''):
        sibling_ports = itertools.count(52000)
        for scheme in _wptserve_started_schemes():
            if scheme == skip:
                continue
            if scheme == 'http':
                port = self.server.http_port()
            elif scheme == 'https':
                port = https_port or self.server.https_port()
            else:
                port = next(sibling_ports)
            url_scheme = 'https' if scheme.startswith('https') else 'http'
            url_port = '%d%s' % (port, https_url_suffix if scheme == 'https' else '')
            self.server._wsout.write('[2026-11-21 11:42:28,811 %s on port %d] INFO - Starting %s server on %s://localhost:%s\n' % (scheme, port, url_scheme, url_scheme, url_port))

    def _ready(self):
        return self.server._wait_for_server(wait_secs=0.05, sleep_secs=0.01)

    def _reset_log(self):
        self.host.filesystem.files[self.server._output_log_path] = b''

    def test_readiness_requires_our_own_listener_lines(self):
        self.assertFalse(self._ready())

        self._write_listener_lines(https_port=self.server.https_port() + 1)
        self.assertFalse(self._ready())

        self._reset_log()
        self._write_listener_lines()
        self.assertTrue(self._ready())

    def test_readiness_waits_for_every_listener(self):
        for scheme in _wptserve_started_schemes():
            self._reset_log()
            self._write_listener_lines(skip=scheme)
            self.assertFalse(self._ready(), scheme)

        self._reset_log()
        self._write_listener_lines()
        self.assertTrue(self._ready())

    def test_readiness_rejects_a_longer_port(self):
        self._write_listener_lines(https_url_suffix='0')
        self.assertFalse(self._ready())

    def test_readiness_gives_up_on_port_conflict(self):
        self._write_listener_lines()
        port = self.server.https_port()
        self.server._wsout.write('[2026-11-21 11:42:28,812 https on port %d] CRITICAL - Caught exception from wptserve.WebTestHttpd: [Errno %d] %s\n' % (port, errno.EADDRINUSE, os.strerror(errno.EADDRINUSE)))

        with mock.patch.object(webdriver_w3c_web_server.time, 'sleep') as sleep:
            self.assertFalse(self.server._wait_for_server(wait_secs=5, sleep_secs=0.01))
        sleep.assert_not_called()

    def test_listener_line_format_matches_wptserve(self):
        self.assertIn('self.logger.info(f"Starting {http_type} server on {http_scheme}://{self.host}:{self.port}")', _read_source(WPTSERVE_SERVER_PY_PATH))
        serve_source = _read_source(SERVE_PY_PATH)
        self.assertIn('name="%s on port %s" % (self.scheme, port)', serve_source)
        self.assertIn('"[%(asctime)s %(processName)s] %(levelname)s - %(message)s"', serve_source)

    def _write_formatted_listener_lines(self, formatter):
        sibling_ports = itertools.count(52000)
        for scheme in _wptserve_started_schemes():
            if scheme == 'http':
                port = self.server.http_port()
            elif scheme == 'https':
                port = self.server.https_port()
            else:
                port = next(sibling_ports)
            url_scheme = 'https' if scheme.startswith('https') else 'http'
            record = logging.LogRecord('wptserve', logging.INFO, __file__, 0, 'Starting %s server on %s://localhost:%d', (url_scheme, url_scheme, port), None)
            record.processName = _wptserve_process_name_format() % (scheme, port)
            self.server._wsout.write(formatter.format(record) + '\n')

    def test_listener_line_from_wptserve_formatter_is_ready(self):
        self._write_formatted_listener_lines(logging.Formatter(_wptserve_log_format()))
        self.assertTrue(self._ready())

        self._reset_log()
        self._write_formatted_listener_lines(logging.Formatter('%(levelname)s - %(message)s'))
        self.assertFalse(self._ready())


class FreePortsTest(unittest.TestCase):

    def _find_free_ports(self, script, count, exclude=()):
        events = []
        server = WebDriverW3CWebServer.__new__(WebDriverW3CWebServer)
        with mock.patch.object(webdriver_w3c_web_server, 'socket', mock.Mock(socket=_fake_socket_class(script, events))):
            ports = server._find_free_ports('localhost', count, exclude=exclude)
        return ports, events

    def test_free_ports_are_distinct_and_held_until_all_are_chosen(self):
        ports, events = self._find_free_ports([5000, 5000, 5001], 2)
        self.assertEqual(ports, [5000, 5001])
        self.assertEqual([kind for kind, _ in events], ['bind', 'bind', 'bind', 'close', 'close', 'close'])

    def test_free_ports_skip_excluded_ports(self):
        ports, _ = self._find_free_ports([18802, 5001], 1, exclude={18802})
        self.assertEqual(ports, [5001])


if __name__ == '__main__':
    unittest.main()
