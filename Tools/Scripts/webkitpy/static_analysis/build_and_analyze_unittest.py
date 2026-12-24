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
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS "AS IS" AND
# ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
# ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
# SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
# CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
# OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

import importlib.machinery
import importlib.util
import io
import os
import subprocess
import sys
import unittest
from unittest import mock

BUILD_AND_ANALYZE_PATH = os.path.realpath(os.path.join(os.path.dirname(__file__), '..', '..', 'build-and-analyze'))


def load_build_and_analyze():
    loader = importlib.machinery.SourceFileLoader('build_and_analyze', BUILD_AND_ANALYZE_PATH)
    spec = importlib.util.spec_from_loader('build_and_analyze', loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


class BuildAndAnalyzeTest(unittest.TestCase):
    OUTPUT_DIR = '/tmp/scan-build-output'
    SCAN_BUILD = '/path/to/scan-build'

    def setUp(self):
        self.build_and_analyze = load_build_and_analyze()

    def run_main(self, extra_args, make_returncode, static_analyzer_dir_exists=True):
        commands = []
        real_isdir = os.path.isdir

        def fake_run(command, *args, **kwargs):
            commands.append(command)
            returncode = make_returncode if command[:2] == ['make', 'analyze'] else 0
            return subprocess.CompletedProcess(command, returncode)

        def fake_isdir(path):
            if path == os.path.join(os.path.realpath(self.OUTPUT_DIR), 'StaticAnalyzer'):
                return static_analyzer_dir_exists
            return real_isdir(path)

        argv = ['build-and-analyze', '--output-dir', self.OUTPUT_DIR, '--scan-build-path', self.SCAN_BUILD] + extra_args
        with mock.patch.object(sys, 'argv', argv), \
                mock.patch.dict(os.environ), \
                mock.patch('subprocess.check_output', return_value=b''), \
                mock.patch('subprocess.run', side_effect=fake_run), \
                mock.patch('os.path.isdir', side_effect=fake_isdir):
            returncode = self.build_and_analyze.main(self.build_and_analyze.parse_args())
        make_commands = [command for command in commands if command[:2] == ['make', 'analyze']]
        self.assertEqual(len(make_commands), 1)
        archive_commands = [command for command in commands if command[0].endswith('generate-static-analysis-archive')]
        return returncode, make_commands[0], archive_commands

    def test_make_failure_stops_before_archive(self):
        returncode, make_command, archive_commands = self.run_main([], make_returncode=2)
        self.assertEqual(returncode, 2)
        self.assertNotIn('KEEP_PARTIAL_RESULTS=YES', make_command)
        self.assertEqual(archive_commands, [])

    def test_make_failure_with_keep_partial_results_indexes_and_archives(self):
        returncode, make_command, archive_commands = self.run_main(['--keep-partial-results'], make_returncode=2)
        self.assertEqual(returncode, 2)
        self.assertIn('KEEP_PARTIAL_RESULTS=YES', make_command)
        self.assertEqual(len(archive_commands), 1)
        self.assertIn('--count', archive_commands[0])

    def test_make_failure_with_keep_partial_results_and_no_static_analyzer_dir_skips_archive(self):
        returncode, make_command, archive_commands = self.run_main(['--keep-partial-results'], make_returncode=2, static_analyzer_dir_exists=False)
        self.assertEqual(returncode, 2)
        self.assertEqual(archive_commands, [])

    def test_make_success_with_keep_partial_results_archives_once(self):
        returncode, make_command, archive_commands = self.run_main(['--keep-partial-results'], make_returncode=0)
        self.assertEqual(returncode, 0)
        self.assertEqual(len(archive_commands), 1)

    def test_continue_building_after_errors_passes_xcode_default(self):
        returncode, make_command, archive_commands = self.run_main(['--continue-building-after-errors'], make_returncode=0)
        args = [argument for argument in make_command if argument.startswith('ARGS=')]
        self.assertEqual(len(args), 1)
        self.assertIn('-IDEBuildingContinueBuildingAfterErrors=YES', args[0].split())

    def test_default_does_not_pass_continue_building_after_errors(self):
        returncode, make_command, archive_commands = self.run_main([], make_returncode=0)
        self.assertNotIn('IDEBuildingContinueBuildingAfterErrors', ' '.join(make_command))

    def test_concurrent_analyzer_jobs_passes_xcodebuild_jobs(self):
        returncode, make_command, archive_commands = self.run_main(['--concurrent-analyzer-jobs', '4'], make_returncode=0)
        args = [argument for argument in make_command if argument.startswith('ARGS=')]
        self.assertEqual(len(args), 1)
        self.assertIn('-jobs 4', args[0])

    def test_default_does_not_pass_xcodebuild_jobs(self):
        returncode, make_command, archive_commands = self.run_main([], make_returncode=0)
        self.assertNotIn('-jobs', ' '.join(make_command).split())

    def test_concurrent_analyzer_jobs_rejects_zero(self):
        stderr = io.StringIO()
        with mock.patch.object(sys, 'argv', ['build-and-analyze', '--output-dir', self.OUTPUT_DIR, '--concurrent-analyzer-jobs', '0']), \
                mock.patch('sys.stderr', stderr):
            with self.assertRaises(SystemExit):
                self.build_and_analyze.parse_args()
        self.assertIn('--concurrent-analyzer-jobs must be at least 1.', stderr.getvalue())
