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

from webkitpy.api_tests.runner import suite_name
from webkitpy.common.memoized import memoized
from webkitpy.common.system.crashlogs import CrashLogs
from webkitpy.common.system.executive import ScriptError
from webkitpy.common.version_name_map import PUBLIC_TABLE, VersionNameMap
from webkitpy.port.apple import ApplePort
from webkitpy.port.driver import DriverInput
from webkitpy.port.leakdetector import LeakDetector

from webkitcorepy import decorators, Version

from webkitexpectationspy.parser import ExpectationParser
from webkitexpectationspy.suites.api_tests import APITestSuite

from webkitpy.common.version_name_map import DARWIN_CURRENT_VERSION


_log = logging.getLogger(__name__)


class DarwinPort(ApplePort):

    # Matched case-sensitively against API test and suite names, so word boundaries come from CamelCase. A plain
    # case-insensitive 'media' substring also matches names such as DispatchImmediately, Intermediate, UserMediated,
    # MediaQueryList and ParseMediaAndStyleRules, and a plain 'capture' matches DuplicateNamedCaptureGroup,
    # WebGPUUncapturedErrorCallback and TopScrollPocketCapture.
    API_TEST_MEDIA_REGEX = re.compile('|'.join([
        r'Media(?!ted|Query|AndStyleRules)', r'(?<![a-z])media',
        r'WebAudio', r'AudioContext(?!Menu)', r'AudioSession', r'RemoteAudio', r'AVFoundation', r'AirPlay', r'PlaybackSession',
        r'\.MSE', r'ManagedMSE', r'NowPlaying', r'CrashedAudibleIFrame',
        r'(?:Screen|Audio|Video|Camera|Microphone|Mute|Tab)Capture', r'Capture(?:Device|Mute)', r'StartingToCapture',
        r'(?<=\.)(?:DISABLED_)?Capture',
    ]))

    CURRENT_VERSION = DARWIN_CURRENT_VERSION
    SDK = None

    API_TEST_BINARY_NAMES = ['TestWTF', 'TestWebKitAPI', 'TestIPC', 'TestWGSL']

    def __init__(self, host, port_name, **kwargs):
        super(DarwinPort, self).__init__(host, port_name, **kwargs)

        self._leak_detector = LeakDetector(self)
        if self.get_option("leaks"):
            # DumpRenderTree slows down noticably if we run more than about 1000 tests in a batch
            # with MallocStackLogging enabled.
            self.set_option_default("batch_size", 1000)

    def _load_api_test_blocklist(self):
        """Load the blocklist entries for this port's configuration, whose tests and suites run in the system shard.

        Accepts optional configuration gates at the start of a line, e.g.:
            TestIPC.PortableTest            # applies to every port
            [ ios ] TestIPC.IOSOnlyTest     # only blocklisted on iOS ports
            [ mac debug ] TestFoo.Bar       # only on macOS debug builds
        Expectations or modifiers (Pass/Fail/Skip/etc.) are not meaningful here and will be warned on by the parser.
        """
        blocklist_path = os.path.join(os.path.dirname(__file__), '..', 'api_tests', 'blocklist.txt')
        if not self._filesystem.exists(blocklist_path):
            return []

        try:
            content = self._filesystem.read_text_file(blocklist_path)
        except OSError:
            return []

        config = self.api_test_current_configuration()
        current_tokens = {v.lower() for v in config.values() if v}
        current_version = config.get('version')
        current_version = current_version.lower() if current_version else None
        version_order = self.api_test_version_order()

        parser = ExpectationParser(APITestSuite())
        entries = []
        for expectation, warnings in parser.parse(blocklist_path, content):
            for warning in warnings:
                _log.warning(str(warning))
            if expectation is None:
                continue
            if not expectation.matches_configuration(current_tokens, current_version, version_order):
                continue
            entries.append(expectation)

        return entries

    @memoized
    def _blocklist_entries(self):
        """Map each blocklisted test or suite name to its first matching entry."""
        entries = {}
        for entry in self._load_api_test_blocklist():
            entries.setdefault(entry.test_pattern, entry)
        return entries

    def is_test_blocklisted(self, test_name):
        """Return the blocklist entry for a test, or None if it is not blocklisted.

        A test is blocklisted if:
        1. Its full name (BINARY.SUITE.TESTCASE) is in the blocklist, OR
        2. Its suite (BINARY.SUITE) is in the blocklist
        The entry's configurations and version_specifiers are its gate, and its line_number is its line in the blocklist.
        """
        entries = self._blocklist_entries()
        return entries.get(test_name) or entries.get(suite_name(test_name))

    def filter_api_tests_by_blocklist(self, tests):
        """Split API tests into parallel and blocklisted (system shard) groups."""
        parallel = []
        blocklisted = []
        for test in tests:
            if self.is_test_blocklisted(test):
                blocklisted.append(test)
            else:
                parallel.append(test)
        return parallel, blocklisted

    def sharding_groups(self, suite=None):
        if suite != 'api-tests':
            return {
                'media': lambda shard: any(name in (shard if isinstance(shard, str) else shard.name).lower() for name in ('media', 'webaudio')),
            }

        # Only groups that are shared by every Darwin port belong here. Ports with per-worker isolation, such as the
        # iOS simulators where each worker has its own device, must not serialize tests that only share state on macOS.
        return {
            'media': lambda shard: bool(DarwinPort.API_TEST_MEDIA_REGEX.search(shard if isinstance(shard, str) else shard.name)),
        }

    @staticmethod
    def api_test_substring_matcher(*patterns):
        """Return a sharding filter matching API test or suite names that contain a pattern, ignoring case."""
        return lambda shard: any(pattern in (shard if isinstance(shard, str) else shard.name).lower() for pattern in patterns)

    def default_timeout_ms(self):
        if self.get_option('guard_malloc'):
            return 350 * 1000
        return super(DarwinPort, self).default_timeout_ms()

    def _warm_up_runner(self, worker_number=0):
        # Skipped under --no-timeout so `lldb --wait-for --attach-name ...` doesn't latch onto the warmup process.
        if self.get_option('no_timeout'):
            return
        _log.debug('Warming up the runner for worker {} ...'.format(worker_number))
        warmup_driver = self.create_driver(worker_number)
        warmup_driver.run_test(DriverInput('file:///warmup-does-not-exist', 60000., None, should_run_pixel_test=False), stop_when_done=True)

    def _api_test_version_name(self, version, table=PUBLIC_TABLE):
        name = VersionNameMap.map(self.host.platform).to_name(version, platform=self.port_name, table=table)
        return name.lower().replace(' ', '') if name else None

    def _port_specific_expectations_files(self, device_type=None):
        return list(reversed([self._filesystem.join(self._webkit_baseline_path(p), 'TestExpectations') for p in self.baseline_search_path(device_type=device_type)]))

    def check_for_leaks(self, process_name, process_id):
        if not self.get_option('leaks'):
            return

        # We could use http://code.google.com/p/psutil/ to get the process_name from the pid.
        self._leak_detector.check_for_leaks(process_name, process_id)

    def print_leaks_summary(self):
        if not self.get_option('leaks'):
            return
        # We're in the manager process, so the leak detector will not have a valid list of leak files.
        # FIXME: This is a hack, but we don't have a better way to get this information from the workers yet.
        # FIXME: This will include too many leaks in subsequent runs until the results directory is cleared!
        leaks_files = self._leak_detector.leaks_files_in_directory(self.results_directory())
        if not leaks_files:
            return
        total_bytes_string, unique_leaks = self._leak_detector.count_total_bytes_and_unique_leaks(leaks_files)
        total_leaks = self._leak_detector.count_total_leaks(leaks_files)
        _log.info("%s total leaks found for a total of %s." % (total_leaks, total_bytes_string))
        _log.info("%s unique leaks found." % unique_leaks)

    def show_results_html_file(self, results_filename):
        # We don't use self._run_script() because we don't want to wait for the script
        # to exit and we want the output to show up on stdout in case there are errors
        # launching the browser.
        with open(os.devnull) as devnull:
            self._executive.popen([self.path_to_script('run-safari')] + self._arguments_for_configuration() + ['--no-saved-state', '-NSOpen', results_filename],
                cwd=self.webkit_base(), stdout=devnull, stderr=devnull)

    @memoized
    def path_to_crash_logs(self):
        log_directory = self.host.filesystem.expanduser('~')
        log_directory = self.host.filesystem.join(log_directory, 'Library', 'Logs')
        diagnositc_reports_directory = self.host.filesystem.join(log_directory, 'DiagnosticReports')
        if self.host.filesystem.exists(diagnositc_reports_directory):
            return diagnositc_reports_directory
        return self.host.filesystem.join(log_directory, 'CrashReporter')

    def crash_log_directories(self):
        directories = [self.path_to_crash_logs()]
        crashboard_archive = '/Library/Logs/CrashboardArchive'
        if self.host.filesystem.exists(crashboard_archive):
            directories.append(crashboard_archive)
        return directories

    def _merge_crash_logs(self, logs, new_logs, crashed_processes):
        def already_collected(process_name, pid):
            # A crash report's parsed procName may be an alias of the reported crash-process
            # name (e.g. a ServiceWorkerProcess crash is recorded under a WebContent procName).
            # Match those the way CrashLogs._find_newest_log_darwin does, so an aliased crash
            # already collected in the first pass is not appended again as a "new" crash.
            for _, reported_name, reported_pid in crashed_processes:
                if reported_pid != pid:
                    continue
                if process_name == reported_name or process_name in CrashLogs.PROCESS_NAME_ALIASES.get(reported_name, ()):
                    return True
            return False

        for test, crash_log in new_logs.items():
            try:
                if test.split('-')[0] == 'Sandbox':
                    process_name = test.split('-')[1]
                    pid = int(test.split('-')[2])
                else:
                    process_name = test.split('-')[0]
                    pid = int(test.split('-')[1])
            except (IndexError, ValueError):
                continue
            if not already_collected(process_name, pid):
                # if this is a new crash, then append the logs
                logs[test] = crash_log
        return logs

    def _look_for_all_crash_logs_in_log_dir(self, newer_than):
        crash_log = CrashLogs(self.host, self.crash_log_directories(), crash_logs_to_skip=self._crash_logs_to_skip_for_host.get(self.host, []))
        return crash_log.find_all_logs(newer_than=newer_than)

    def _get_crash_log(self, name, pid, stdout, stderr, newer_than, time_fn=None, sleep_fn=None, wait_for_log=True, target_host=None):
        # Note that we do slow-spin here and wait, since it appears the time
        # ReportCrash takes to actually write and flush the file varies when there are
        # lots of simultaneous crashes going on.
        time_fn = time_fn or time.time
        sleep_fn = sleep_fn or time.sleep
        crash_log = ''
        crash_logs = CrashLogs(target_host or self.host, self.crash_log_directories(), crash_logs_to_skip=self._crash_logs_to_skip_for_host.get(target_host or self.host, []))
        now = time_fn()
        deadline = now + 5 * int(self.get_option('child_processes', 1))
        while not crash_log and now <= deadline:
            crash_log = crash_logs.find_newest_log(name, pid, include_errors=True, newer_than=newer_than)
            if not wait_for_log:
                break
            if not crash_log or not [line for line in crash_log.splitlines() if not line.startswith('ERROR')]:
                sleep_fn(0.1)
                now = time_fn()

        if not crash_log:
            return (stderr, None)
        return (stderr, crash_log)

    def look_for_new_crash_logs(self, crashed_processes, start_time):
        """Since crash logs can take a long time to be written out if the system is
           under stress do a second pass at the end of the test run.

           crashes: test_name -> pid, process_name tuple of crashed process
           start_time: time the tests started at.  We're looking for crash
               logs after that time.
        """
        crash_logs = {}
        for (test_name, process_name, pid) in crashed_processes:
            # Passing None for output.  This is a second pass after the test finished so
            # if the output had any logging we would have already collected it.
            crash_log = self._get_crash_log(process_name, pid, None, None, start_time, wait_for_log=False)[1]
            if not crash_log:
                continue
            crash_logs[test_name] = crash_log
        all_crash_log = self._look_for_all_crash_logs_in_log_dir(start_time)
        return self._merge_crash_logs(crash_logs, all_crash_log, crashed_processes)

    def sample_process(self, name, pid, target_host=None):
        host = target_host or self.host
        tempdir = host.filesystem.mkdtemp()
        temp_tailspin_file_path = host.filesystem.join(str(tempdir), "{0}-{1}-tailspin-temp.txt".format(name, pid))
        command = [
            '/usr/bin/tailspin',
            'save',
            '-n',
            temp_tailspin_file_path,
        ]
        if host.platform.is_mac():
            command = ['/usr/bin/sudo', '-n'] + command

        exit_status = host.executive.run_command(command, return_exit_code=True)
        if not exit_status:  # Symbolicate tailspin log using spindump
            spindump_command = [
                '/usr/sbin/spindump',
                '-i', temp_tailspin_file_path,
                '-file', DarwinPort.tailspin_file_path(host, name, pid, str(tempdir)),
            ]
            try:
                exit_code = host.executive.run_command(spindump_command + ['-noBulkSymbolication'], return_exit_code=True)
                host.filesystem.move_to_base_host(DarwinPort.tailspin_file_path(host, name, pid, str(tempdir)),
                                                  DarwinPort.tailspin_file_path(self.host, name, pid, self.results_directory()))
            except (IOError, ScriptError, OSError) as e:
                _log.warning('Unable to symbolicate tailspin log of process:' + str(e))
        else:  # Tailspin failed, run sample instead
            try:
                host.executive.run_command([
                    '/usr/bin/sample',
                    pid,
                    10,
                    10,
                    '-file',
                    DarwinPort.sample_file_path(host, name, pid, str(tempdir)),
                ])
                host.filesystem.move_to_base_host(DarwinPort.sample_file_path(host, name, pid, str(tempdir)),
                                                  DarwinPort.sample_file_path(self.host, name, pid, self.results_directory()))
            except (ScriptError, OSError) as e:
                _log.warning('Unable to sample process:' + str(e))
        host.filesystem.rmtree(str(tempdir))

    @staticmethod
    def sample_file_path(host, name, pid, directory):
        return host.filesystem.join(directory, "{0}-{1}-sample.txt".format(name, pid))

    @staticmethod
    def tailspin_file_path(host, name, pid, directory):
        return host.filesystem.join(directory, "{0}-{1}-tailspin.txt".format(name, pid))

    def look_for_new_samples(self, unresponsive_processes, start_time):
        sample_files = {}
        for (test_name, process_name, pid) in unresponsive_processes:
            sample_file = DarwinPort.sample_file_path(self.host, process_name, pid, self.results_directory())
            if self._filesystem.isfile(sample_file):
                sample_files[test_name] = sample_file
            else:
                tailspin_file = DarwinPort.tailspin_file_path(self.host, process_name, pid, self.results_directory())
                if self._filesystem.isfile(tailspin_file):
                    sample_files[test_name] = tailspin_file
        return sample_files

    @decorators.Memoize()
    def _path_to_image_diff(self):
        # ImageDiff for DarwinPorts is a little complicated. It will either be in
        # a directory named ../mac relative to the port build directory, in a directory
        # named ../<build-type> relative to the port build directory or in the port build directory
        _image_diff_in_build_path = super(DarwinPort, self)._path_to_image_diff()
        _port_build_dir = self.host.filesystem.dirname(_image_diff_in_build_path)

        # Test ../mac
        _path_to_test = self.host.filesystem.join(_port_build_dir, '..', 'mac', 'ImageDiff')
        if self.host.filesystem.exists(_path_to_test):
            return _path_to_test

        # Test ../<build-type>
        _build_type = self.host.filesystem.basename(_port_build_dir).split('-')[0]
        _path_to_test = self.host.filesystem.join(_port_build_dir, '..', _build_type, 'ImageDiff')
        if self.host.filesystem.exists(_path_to_test):
            return _path_to_test

        return _image_diff_in_build_path

    @memoized
    def _plist_data_from_bundle(self, app_bundle, entry):
        plist_path = self._filesystem.join(app_bundle, 'Info.plist')
        if not self._filesystem.exists(plist_path):
            plist_path = self._filesystem.join(app_bundle, 'Contents', 'Info.plist')
        if not self._filesystem.exists(plist_path):
            return None
        return self._executive.run_command(['/usr/bin/plutil', '-extract', entry, 'raw', plist_path]).rstrip()

    def app_identifier_from_bundle(self, app_bundle):
        return self._plist_data_from_bundle(app_bundle, 'CFBundleIdentifier')

    def app_executable_from_bundle(self, app_bundle):
        return self._plist_data_from_bundle(app_bundle, 'CFBundleExecutable')

    def environment_for_api_tests(self):
        environment = super(DarwinPort, self).environment_for_api_tests()
        build_root_path = str(self._build_path())
        for name in ['DYLD_LIBRARY_PATH', '__XPC_DYLD_LIBRARY_PATH', 'DYLD_FRAMEWORK_PATH', '__XPC_DYLD_FRAMEWORK_PATH']:
            self._append_value_colon_separated(environment, name, build_root_path)
        return environment

    def stderr_patterns_to_strip(self):
        worthless_patterns = super(DarwinPort, self).stderr_patterns_to_strip()
        # Suppress log message from <rdar://56920527>
        worthless_patterns.append((re.compile('.*nil host used in call to allows.+HTTPSCertificateForHost.*\n'), ''))
        return worthless_patterns
