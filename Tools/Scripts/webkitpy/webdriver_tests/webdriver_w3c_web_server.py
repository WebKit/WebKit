# Copyright (C) 2017 Igalia S.L.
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
import json
import logging
import os
import re
import socket
import tempfile
import time

from webkitpy.common.webkit_finder import WebKitFinder

_log = logging.getLogger(__name__)


class WebDriverW3CWebServer(object):
    # wptserve starts these servers only when asked to.
    UNSTARTED_SCHEMES = ('dns', 'webtransport-h3')

    def __init__(self, port):
        self._port = port
        self._name = "wptwd"

        layout_root = self._port.layout_tests_dir()
        self._layout_doc_root = os.path.join(layout_root, 'imported', 'w3c', 'web-platform-tests')
        self._process = None
        self._pid = None
        self._wsout = None

        # Each run gets its own runtime directory, created in start(), so that concurrent runs
        # never share a pid file, a server config, certificates, aliases or a process log.
        self._runtime_path = None
        self._pid_file = None
        self._config_path = None
        self._wpt_certs_dir = None
        self._wpt_certs_cacert_pem = None
        self._output_log_path = None
        self._keep_runtime_dir = False
        self._listener_schemes = []

    def _runtime_parent_path(self):
        if self._port.host.platform.is_mac():
            return '/tmp'
        return tempfile.gettempdir()

    def _find_free_ports(self, host, count, exclude=()):
        # Keep every probe socket bound until all the ports are chosen, so that the ports are distinct.
        ports = []
        sockets = []
        try:
            for _ in range(count + 16):
                s = socket.socket()
                sockets.append(s)
                s.bind((host, 0))
                port = s.getsockname()[1]
                if port not in ports and port not in exclude:
                    ports.append(port)
                    if len(ports) == count:
                        return ports
        finally:
            for s in sockets:
                s.close()
        raise RuntimeError('Could not find %d free ports on %s' % (count, host))

    def _choose_ports(self, host):
        """Returns the (http, https) ports of the server.

        WEBDRIVER_W3C_HTTP_PORT and WEBDRIVER_W3C_HTTPS_PORT pin the HTTP and HTTPS ports; any port
        that isn't pinned is a free port, never one of the pinned ones. Runs that pin the same port
        can't run concurrently.
        """
        chosen = {}
        pinned = set()
        unpinned = []
        for scheme, variable in (('http', 'WEBDRIVER_W3C_HTTP_PORT'), ('https', 'WEBDRIVER_W3C_HTTPS_PORT')):
            value = os.environ.get(variable)
            if value:
                chosen[scheme] = int(value)
                pinned.add(chosen[scheme])
            else:
                unpinned.append(scheme)
        if unpinned:
            free_ports = self._find_free_ports(host, len(unpinned), exclude=pinned)
            for scheme, port in zip(unpinned, free_ports):
                chosen[scheme] = port
        return chosen['http'], chosen['https']

    def _accepts_connections(self, host, port):
        s = socket.socket()
        try:
            s.connect((host, port))
        except IOError as e:
            if e.errno not in (errno.ECONNREFUSED, errno.ECONNRESET):
                raise
            return False
        finally:
            s.close()
        return True

    def _read_process_log(self):
        try:
            return self._port.host.filesystem.read_binary_file(self._output_log_path).decode('utf-8', 'replace')
        except (IOError, OSError):
            return ''

    def _log_names_own_listeners(self, log):
        # Another run's server may accept connections on our ports, so a server only counts as ours
        # once our own process log, which no other run writes, shows each of its listeners bound to
        # the port it was configured with.
        for scheme in self._listener_schemes:
            if scheme == 'http':
                port = str(self._server_http_port)
            elif scheme == 'https':
                port = str(self._server_https_port)
            else:
                port = r'\d+'
            pattern = r'^\[[^\]]* %s on port (%s)\] \w+ - Starting \S+ server on \S+://\S+:\1$' % (re.escape(scheme), port)
            if not re.search(pattern, log, re.MULTILINE):
                return False
        return True

    def _log_shows_port_conflict(self, log):
        return os.strerror(errno.EADDRINUSE) in log

    def _conflicting_ports(self, log):
        ports = []
        for port in re.findall(r'Failed to start HTTP server on port (\d+)', log):
            if port not in ports:
                ports.append(port)
        return ports

    def _wait_for_server(self, wait_secs=20, sleep_secs=0.1):
        start_time = time.time()
        while time.time() - start_time < wait_secs:
            log = self._read_process_log()
            if self._log_shows_port_conflict(log):
                return False
            if self._port._executive.check_running_pid(self._pid) \
               and self._log_names_own_listeners(log) \
               and self._accepts_connections(self._server_host, self._server_http_port) \
               and self._accepts_connections(self._server_host, self._server_https_port):
                return True
            time.sleep(sleep_secs)
        return False

    def start(self, wait=True):
        # Without wait, call wait_until_started() before using the server.
        assert not self._pid, '%s server is already running' % self._name

        filesystem = self._port.host.filesystem
        filesystem.maybe_make_directory(self._runtime_parent_path())
        self._runtime_path = str(filesystem.mkdtemp(prefix='WebKitWebDriverTests-', dir=self._runtime_parent_path()))
        self._keep_runtime_dir = False
        try:
            self._launch()
        except Exception:
            self.stop()
            raise
        if wait:
            self.wait_until_started()

    def _launch(self):
        filesystem = self._port.host.filesystem
        self._pid_file = os.path.join(self._runtime_path, '%s.pid' % self._name)
        self._config_path = os.path.join(self._runtime_path, 'config.json')
        # FIXME: We use the runtime path for now for log output, since we don't have a results directory yet.
        self._output_log_path = os.path.join(self._runtime_path, '%s_process_log.out.txt' % (self._name))

        _log.debug('Writing WebDriver WPT server config.json to %s' % self._config_path)
        doc_root = os.path.join(WebKitFinder(filesystem).path_from_webkit_base('WebDriverTests'), 'imported', 'w3c')
        config_filename = os.path.join(doc_root, 'config.json')
        config = json.loads(filesystem.read_text_file(config_filename))
        config['doc_root'] = doc_root
        self._wpt_certs_dir = os.path.join(self._runtime_path, '_wpt_certs')
        self._wpt_certs_cacert_pem = os.path.join(self._wpt_certs_dir, 'cacert.pem')
        config['ssl']['openssl']['base_path'] = self._wpt_certs_dir
        self._serve_file_aliases_from_runtime_path(config)

        ports = config['ports']
        ports['http'][0], ports['https'][0] = self._choose_ports(config['browser_host'])
        # wptserve layers <wpt root>/config.json, which other runs may leave with fixed ports, under
        # this config, so set every other port explicitly to a free one. HTTP/2 is disabled with
        # --no-h2 below instead, since it would otherwise listen on the fixed port 9000.
        for key in ('http-local', 'http-public', 'https-local', 'https-public', 'webtransport-h3'):
            ports[key] = ['auto']
        # The tests use no WebSocket server, as the source config has it.
        for key in ('ws', 'wss'):
            ports[key] = [None]
        self._listener_schemes = sorted(scheme for scheme, values in ports.items() if scheme not in self.UNSTARTED_SCHEMES and any(value is not None for value in values))

        # Readiness reads wptserve's INFO-level "Starting ... server" lines, so never log above INFO.
        logging_config = config.get('logging')
        if not isinstance(logging_config, dict):
            logging_config = {}
            config['logging'] = logging_config
        level = logging_config.get('level')
        logging_config['level'] = 'debug' if isinstance(level, str) and level.lower() == 'debug' else 'info'

        filesystem.write_text_file(self._config_path, json.dumps(config))
        self._server_host = config['browser_host']
        self._server_http_port = ports['http'][0]
        self._server_https_port = ports['https'][0]

        self._wsout = filesystem.open_text_file_for_writing(self._output_log_path)
        wpt_file = os.path.join(self._layout_doc_root, "wpt.py")
        cmd = ["python3", wpt_file, "serve", "--config", self._config_path, "--no-h2"]
        self._process = self._port._executive.popen(cmd, cwd=self._layout_doc_root, shell=False, stdin=self._port._executive.PIPE, stdout=self._wsout, stderr=self._wsout)
        self._pid = self._process.pid
        filesystem.write_text_file(self._pid_file, str(self._pid))

    def wait_until_started(self):
        if not self._wait_for_server():
            log = self._read_process_log()
            if self._log_shows_port_conflict(log):
                message = 'WPT server address already in use on port %s, see %s' % (', '.join(self._conflicting_ports(log)) or 'unknown', self._output_log_path)
            else:
                message = 'WPT Server process exited prematurely with status code %s, see %s' % (self._process.returncode, self._output_log_path)
            _log.error(message)
            # Keep the runtime directory, including the process log, for diagnosis.
            self._keep_runtime_dir = True
            self.stop()
            raise RuntimeError(message)

        _log.info('WebDriver WPT server listening at http://%s:%s/ and https://%s:%s/' % (self._server_host, self._server_http_port, self._server_host, self._server_https_port))

    def _serve_file_aliases_from_runtime_path(self, config):
        # wptrunner serves its static routes, such as the pdf.js scripts the print tests load, with
        # Cache-Control: max-age=3600. Aliases can't set headers, and wptserve reads them from a
        # .headers file next to the served path, so serve each file alias from a symlink in the
        # runtime directory with a .headers file beside it, keeping the source tree untouched.
        filesystem = self._port.host.filesystem
        aliases_dir = os.path.join(self._runtime_path, '_aliases')
        filesystem.maybe_make_directory(aliases_dir)
        for alias in config.get('aliases', []):
            url_path = alias['url-path']
            if url_path.endswith('/'):
                continue
            file_name = url_path.rsplit('/', 1)[-1]
            source = os.path.normpath(os.path.join(self._layout_doc_root, alias['local-dir'], file_name))
            filesystem.symlink(source, os.path.join(aliases_dir, file_name))
            filesystem.write_text_file(os.path.join(aliases_dir, file_name + '.headers'), 'Cache-Control: max-age=3600\n')
            alias['local-dir'] = aliases_dir

    def stop(self):
        if self._wsout:
            self._wsout.close()
            self._wsout = None
        if self._pid:
            # kill_process will not kill the subprocesses, interrupt does the job.
            self._port._executive.interrupt(self._pid)
        self._pid = None
        if self._runtime_path is None or self._keep_runtime_dir:
            return
        _log.debug('Removing WebDriver WPT server runtime directory %s' % self._runtime_path)
        if self._port.host.filesystem.exists(self._runtime_path):
            self._port.host.filesystem.rmtree(self._runtime_path)

    def host(self):
        return self._server_host

    def http_port(self):
        return self._server_http_port

    def https_port(self):
        return self._server_https_port

    def document_root(self):
        return self._layout_doc_root

    def cacert_pem_file(self):
        return self._wpt_certs_cacert_pem

    # Waits indefinitely until the webserver process is terminated.
    def wait(self):
        if not self._pid:
            return

        self._process.wait()

    def __enter__(self):
        if not self._pid:
            self.start()

        return self

    def __exit__(self, exc_type, exc_value, exc_traceback):
        if self._pid:
            self.stop()
