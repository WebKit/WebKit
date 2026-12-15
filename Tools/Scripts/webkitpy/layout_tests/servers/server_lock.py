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
import logging
import sys
import time

from webkitpy.layout_tests.servers import http_server_base


_log = logging.getLogger(__name__)


class ServerLock(object):
    # One lock per group of servers that share ports and a pid file, so runs that need different groups do not wait for each other.
    # Take them in the order HTTP, WPT. The kernel drops a lock when its holder dies, so a crashed run leaves nothing to clean up.
    HTTP = 'http'  # httpd and the WebSocket servers
    WPT = 'wpt'

    POLL_SECONDS = 1
    REPORT_SECONDS = 60

    def __init__(self, port, name, report=None):
        self._port = port
        self._name = name
        self._report = report
        self._lock = None

    @property
    def held(self):
        return self._lock is not None

    @staticmethod
    def _is_held_elsewhere(error):
        # FileLock reports a lock held elsewhere as EAGAIN (flock, O_EXLOCK), EEXIST (O_EXCL fallback) or EACCES (msvcrt.locking, Windows).
        if error.errno in (errno.EAGAIN, errno.EWOULDBLOCK, errno.EEXIST):
            return True
        return error.errno == errno.EACCES and sys.platform.startswith('win')

    def acquire(self):
        if self._lock:
            return
        filesystem = self._port.host.filesystem
        directory = http_server_base.runtime_directory(self._port)
        filesystem.maybe_make_directory(directory)
        path = filesystem.join(directory, 'layout-test-{}-servers.lock'.format(self._name))
        # timeout=0 makes acquire() fail at once instead of blocking inside FileLock, which is what lets the wait be reported.
        lock = self._port.host.make_file_lock(path, timeout=0)
        start_time = last_report_time = None
        while True:
            try:
                lock.acquire()
                break
            except (IOError, OSError) as e:
                if not self._is_held_elsewhere(e):
                    _log.warning('Cannot lock {} ({}), continuing without it'.format(path, e))
                    return
            now = time.time()
            if start_time is None:
                start_time = now
            if self._report and (last_report_time is None or now - last_report_time >= self.REPORT_SECONDS):
                last_report_time = now
                self._report('Waiting for another test run to finish with the {} servers ({}s so far, lock: {}) ...'.format(self._name, int(now - start_time), path))
            time.sleep(self.POLL_SECONDS)
        self._lock = lock

    def release(self):
        if self._lock:
            self._lock.release()
            self._lock = None
