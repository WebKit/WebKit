# Copyright (C) 2024-2026 Apple Inc. All rights reserved.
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

import operator
import os
import shutil
import tempfile

from buildbot.process.results import SUCCESS, FAILURE, WARNINGS, SKIPPED, RETRY
from buildbot.test.fake.fakebuild import FakeBuild
from buildbot.test.reactor import TestReactorMixin
from buildbot.test.steps import ExpectShell
from twisted.internet import defer, error, reactor
from twisted.python import failure, log
from twisted.trial import unittest

from . import generate_s3_url
from .step_test_support import BuildStepMixin
from .steps import *

CURRENT_HOSTNAME = socket.gethostname().strip()
SWIFT_DIR = 'swift-project/swift'

# Workaround for https://github.com/buildbot/buildbot/issues/4669
FakeBuild.addStepsAfterCurrentStep = lambda FakeBuild, step_factories: None
FakeBuild._builderid = 1


def expectedFailure(f):
    """A unittest.expectedFailure-like decorator for twisted.trial.unittest"""
    f.todo = 'expectedFailure'
    return f


class ExpectMasterShellCommand(object):
    def __init__(self, command, workdir=None, env=None, usePTY=0):
        self.args = command
        self.usePTY = usePTY
        self.rc = None
        self.path = None
        self.logs = []

        if env is not None:
            self.env = env
        else:
            self.env = os.environ
        if workdir:
            self.path = os.path.join(os.getcwd(), workdir)

    @classmethod
    def log(self, name, value):
        return ('log', name, value)

    def __add__(self, other):
        if isinstance(other, int):
            self.rc = other
        elif isinstance(other, tuple) and other[0] == 'log':
            self.logs.append((other[1], other[2]))
        return self

    def __repr__(self):
        return f'ExpectMasterShellCommand({repr(self.args)})'


class BuildStepMixinAdditions(BuildStepMixin, TestReactorMixin):
    def setup_test_build_step(self):
        self.patch(reactor, 'spawnProcess', lambda *args, **kwargs: self._checkSpawnProcess(*args, **kwargs))
        self._expected_local_commands = []
        self.setup_test_reactor()

        self._temp_directory = tempfile.mkdtemp()
        os.chdir(self._temp_directory)
        self._expected_uploaded_files = []

        super(BuildStepMixinAdditions, self).setup_test_build_step()

    def tear_down_test_build_step(self):
        shutil.rmtree(self._temp_directory)

    def fakeBuildFinished(self, text, results):
        self.build.text = text
        self.build.results = results

    def setup_step(self, step, *args, **kwargs):
        self.previous_steps = kwargs.get('previous_steps') or []
        if self.previous_steps:
            del kwargs['previous_steps']

        super(BuildStepMixinAdditions, self).setup_step(step, *args, **kwargs)
        self.build.terminate = False
        self.build.stopped = False
        self.build.executedSteps = self.executedSteps
        self.build.buildFinished = self.fakeBuildFinished
        self._expected_added_urls = []
        self._expected_sources = None

    @property
    def executedSteps(self):
        return [step for step in self.previous_steps if not step.stopped]

    def setProperty(self, name, value, source='Unknown'):
        self.build.setProperty(name, value, source)

    def getProperty(self, name):
        return self.build.getProperty(name)

    def expectAddedURLs(self, added_urls):
        self._expected_added_urls = added_urls

    def expectUploadedFile(self, path):
        self._expected_uploaded_files.append(path)

    def expectLocalCommands(self, *expected_commands):
        self._expected_local_commands.extend(expected_commands)

    def expectRemoteCommands(self, *expected_commands):
        self.expect_commands(*expected_commands)

    def expectSources(self, expected_sources):
        self._expected_sources = expected_sources

    def _checkSpawnProcess(self, processProtocol, executable, args, env, path, usePTY, **kwargs):
        got = (executable, args, env, path, usePTY)
        if not self._expected_local_commands:
            self.fail(f'got local command {got} when no further commands were expected')
        local_command = self._expected_local_commands.pop(0)
        try:
            self.assertEqual(got, (local_command.args[0], local_command.args, local_command.env, local_command.path, local_command.usePTY))
        except AssertionError:
            log.err()
            raise
        for name, value in local_command.logs:
            if name == 'stdout':
                processProtocol.outReceived(value)
            elif name == 'stderr':
                processProtocol.errReceived(value)
        if local_command.rc != 0:
            value = error.ProcessTerminated(exitCode=local_command.rc)
        else:
            value = error.ProcessDone(None)
        processProtocol.processEnded(failure.Failure(value))

    def _added_files(self):
        results = []
        for dirpath, dirnames, filenames in os.walk(self._temp_directory):
            relative_root_path = os.path.relpath(dirpath, start=self._temp_directory)
            if relative_root_path == '.':
                relative_root_path = ''
            for name in filenames:
                results.append(os.path.join(relative_root_path, name))
        return results

    def run_step(self):
        def check(result):
            self.assertEqual(self._expected_local_commands, [], 'assert all expected local commands were run')
            self.expectAddedURLs(self._expected_added_urls)
            self.assertEqual(self._added_files(), self._expected_uploaded_files)
            if self._expected_sources is not None:
                # Convert to dictionaries because assertEqual() only knows how to diff Python built-in types.
                actual_sources = sorted([source.asDict() for source in self.build.sources], key=operator.itemgetter('codebase'))
                expected_sources = sorted([source.asDict() for source in self._expected_sources], key=operator.itemgetter('codebase'))
                self.assertEqual(actual_sources, expected_sources)
        deferred_result = super(BuildStepMixinAdditions, self).run_step()
        deferred_result.addCallback(check)
        return deferred_result


class TestBuildStepMixinAdditions(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def _setup_build_summary(self):
        self.expect_outcome(result=SUCCESS)
        self.setup_step(SetBuildSummary())
        self.build.results = SUCCESS
        self.setProperty('build_summary', 'Passed')

    def test_expectations_before_run_step(self):
        self._setup_build_summary()
        self.successResultOf(self.get_nth_step(0).setBuildData('summary', b'Passed', 'test'))
        self.expect_property('build_summary', 'Passed')
        self.expect_no_property('force_build_success')
        self.expect_log_file('stdio', 'Setting build summary as: Passed')
        self.expect_hidden(False)
        self.expect_build_data('summary', b'Passed', 'test')
        return self.run_step()

    def test_incorrect_property_expectation_fails(self):
        self._setup_build_summary()
        self.expect_property('build_summary', 'Incorrect')
        mismatch = self.failureResultOf(self.run_step(), AssertionError)
        self.assertIn('build_summary', mismatch.getErrorMessage())

    def _assert_late_expectations_rejected(self):
        self.assertRaises(AssertionError, self.expect_no_property, 'name')
        self.assertRaises(AssertionError, self.expect_property, 'name', 'value')
        self.assertRaises(AssertionError, self.expect_outcome, SUCCESS)
        self.assertRaises(AssertionError, self.expect_log_file, 'stdio', '')
        self.assertRaises(AssertionError, self.expect_hidden)
        self.assertRaises(AssertionError, self.expect_build_data, 'summary', b'Passed', 'test')

    def test_rejects_expectations_after_synchronous_step(self):
        self._setup_build_summary()
        self.successResultOf(self.run_step())
        self._assert_late_expectations_rejected()

    @defer.inlineCallbacks
    def test_rejects_expectations_during_and_after_asynchronous_step(self):
        self.setup_step(WaitForDuration(duration=0))
        self.expect_outcome(result=SUCCESS)
        result = self.run_step()
        try:
            self.assertNoResult(result)
            self._assert_late_expectations_rejected()
        except AssertionError:
            # A late expectation can also fail when the step finishes. Preserve the original assertion.
            result.addErrback(lambda _: None)
            raise
        finally:
            yield result
        self._assert_late_expectations_rejected()


class TestInstallCMake(BuildStepMixinAdditions, unittest.TestCase):
    ENV = {'PATH': '/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin:/Applications/CMake.app/Contents/bin/'}

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(InstallCMake())

    def test_success_update(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1200,
                        env=self.ENV,
                        command=['python3', 'Tools/CISupport/Shared/download-and-install-build-tools', 'cmake'])
            .log('stdio', stdout='cmake version 3.30.4\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Successfully installed CMake')
        return self.run_step()

    def test_success_update_skipped(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1200,
                        env=self.ENV,
                        command=['python3', 'Tools/CISupport/Shared/download-and-install-build-tools', 'cmake'])
            .log('stdio', stdout='cmake is already up to date... skipping download and installation.\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='CMake is already installed')
        return self.run_step()

    def test_failure(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1200,
                        env=self.ENV,
                        command=['python3', 'Tools/CISupport/Shared/download-and-install-build-tools', 'cmake'])
            .log('stdio', stdout='zsh: command not found: cmake\n')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to install CMake')
        return self.run_step()


class TestInstallNinja(BuildStepMixinAdditions, unittest.TestCase):
    ENV = {'PATH': "/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin:BuildDir"}

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(InstallNinja())
        self.setProperty('builddir', 'BuildDir')

    def test_success_update(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1200,
                        env=self.ENV,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'cd ../; python3 build/Tools/CISupport/Shared/download-and-install-build-tools ninja'])
            .log('stdio', stdout='1.12.1\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Successfully installed Ninja')
        return self.run_step()

    def test_success_update_skipped(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1200,
                        env=self.ENV,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'cd ../; python3 build/Tools/CISupport/Shared/download-and-install-build-tools ninja'])
            .log('stdio', stdout='ninja is already up to date... skipping download and installation.\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Ninja is already installed')
        return self.run_step()

    def test_failure(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1200,
                        env=self.ENV,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'cd ../; python3 build/Tools/CISupport/Shared/download-and-install-build-tools ninja'])
            .log('stdio', stdout='zsh: command not found: ninja')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to install Ninja')
        return self.run_step()


class TestPrintSwiftVersion(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(PrintSwiftVersion())
        self.setProperty('fullPlatform', 'mac-tahoe')

    def test_success_with_tag_and_toolchain(self):
        self.configureStep()
        toolchain_path = f'{USER_TOOLCHAINS_DIR}/{SWIFT_TOOLCHAIN_NAME}.xctoolchain'
        self.expectRemoteCommands(
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'test -f {toolchain_path}/{SWIFT_TOOLCHAIN_TAG_FILE} && echo "Installed Swift tag: $(cat {toolchain_path}/{SWIFT_TOOLCHAIN_TAG_FILE})" || echo "Installed Swift tag is unknown"'])
            .log('stdio', stdout='Installed Swift tag: swift-6.3-DEVELOPMENT-SNAPSHOT\n')
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'test -d {toolchain_path} && echo "Toolchain exists at {toolchain_path}" || echo "Toolchain does not exist"'])
            .log('stdio', stdout=f'Toolchain exists at {toolchain_path}\n')
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'{toolchain_path}/usr/bin/swift --version'])
            .log('stdio', stdout='Swift version 6.0.3 (swift-6.0.3-RELEASE)\nTarget: arm64-apple-macosx26.0\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Current Swift tag: swift-6.3-DEVELOPMENT-SNAPSHOT (toolchain installed)')
        self.expect_property('current_swift_tag', 'swift-6.3-DEVELOPMENT-SNAPSHOT')
        self.expect_property('has_swift_toolchain', True)
        return self.run_step()

    def test_no_swift_toolchain(self):
        self.configureStep()
        toolchain_path = f'{USER_TOOLCHAINS_DIR}/{SWIFT_TOOLCHAIN_NAME}.xctoolchain'
        self.expectRemoteCommands(
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'test -f {toolchain_path}/{SWIFT_TOOLCHAIN_TAG_FILE} && echo "Installed Swift tag: $(cat {toolchain_path}/{SWIFT_TOOLCHAIN_TAG_FILE})" || echo "Installed Swift tag is unknown"'])
            .log('stdio', stdout='Installed Swift tag is unknown\n')
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'test -d {toolchain_path} && echo "Toolchain exists at {toolchain_path}" || echo "Toolchain does not exist"'])
            .log('stdio', stdout='Toolchain does not exist\n')
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'{toolchain_path}/usr/bin/swift --version'])
            .log('stdio', stdout='No such file or directory\n')
            .exit(1),
        )
        self.expect_outcome(result=SUCCESS, state_string='Swift toolchain does not exist')
        return self.run_step()

    def test_toolchain_without_tag_file(self):
        self.configureStep()
        toolchain_path = f'{USER_TOOLCHAINS_DIR}/{SWIFT_TOOLCHAIN_NAME}.xctoolchain'
        self.expectRemoteCommands(
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'test -f {toolchain_path}/{SWIFT_TOOLCHAIN_TAG_FILE} && echo "Installed Swift tag: $(cat {toolchain_path}/{SWIFT_TOOLCHAIN_TAG_FILE})" || echo "Installed Swift tag is unknown"'])
            .log('stdio', stdout='Installed Swift tag is unknown\n')
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'test -d {toolchain_path} && echo "Toolchain exists at {toolchain_path}" || echo "Toolchain does not exist"'])
            .log('stdio', stdout=f'Toolchain exists at {toolchain_path}\n')
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'{toolchain_path}/usr/bin/swift --version'])
            .log('stdio', stdout='Swift version 6.0.3 (swift-6.0.3-RELEASE)\nTarget: arm64-apple-macosx26.0\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Current Swift tag is unknown (toolchain installed)')
        self.expect_property('has_swift_toolchain', True)
        return self.run_step()


class TestGetSwiftTagName(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(GetSwiftTagName())
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('platform', 'mac')

    def test_success(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'cat Tools/CISupport/safer-cpp-swift-version'])
            .log('stdio', stdout='mac: swift-6.3-DEVELOPMENT-SNAPSHOT\nios: swift-6.3-DEVELOPMENT-SNAPSHOT\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Canonical Swift tag name: swift-6.3-DEVELOPMENT-SNAPSHOT')
        self.expect_property('canonical_swift_tag', 'swift-6.3-DEVELOPMENT-SNAPSHOT')
        return self.run_step()

    def test_success_ios(self):
        self.setup_step(GetSwiftTagName())
        self.setProperty('fullPlatform', 'ios-26')
        self.setProperty('platform', 'ios')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'cat Tools/CISupport/safer-cpp-swift-version'])
            .log('stdio', stdout='mac: swift-6.3-DEVELOPMENT-SNAPSHOT\nios: swift-6.3-ios-SNAPSHOT\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Canonical Swift tag name: swift-6.3-ios-SNAPSHOT')
        self.expect_property('canonical_swift_tag', 'swift-6.3-ios-SNAPSHOT')
        return self.run_step()

    def test_failure_empty_file(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'cat Tools/CISupport/safer-cpp-swift-version'])
            .log('stdio', stdout='')
            .exit(0),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to find canonical Swift tag')
        return self.run_step()

    def test_failure_missing_platform(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'cat Tools/CISupport/safer-cpp-swift-version'])
            .log('stdio', stdout='ios: swift-6.3-DEVELOPMENT-SNAPSHOT\n')
            .exit(0),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to find canonical Swift tag')
        return self.run_step()


class TestCheckOutSwiftProject(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(CheckOutSwiftProject())
        self.setProperty('canonical_swift_tag', 'swift-6.3-DEVELOPMENT-SNAPSHOT')

    def test_skipped_already_up_to_date(self):
        self.configureStep()
        self.setProperty('current_swift_tag', 'swift-6.3-DEVELOPMENT-SNAPSHOT')
        self.setProperty('has_swift_toolchain', True)
        self.expect_outcome(result=SKIPPED, state_string='swift-project is already up to date')
        return self.run_step()


class TestUpdateSwiftCheckouts(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(UpdateSwiftCheckouts())
        self.setProperty('canonical_swift_tag', 'swift-6.3-DEVELOPMENT-SNAPSHOT')

    def test_success(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'utils/update-checkout --tag swift-6.3-DEVELOPMENT-SNAPSHOT --clone --skip-repository boringssl'])
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Successfully updated swift checkout')
        return self.run_step()

    def test_skipped_already_up_to_date(self):
        self.configureStep()
        self.setProperty('current_swift_tag', 'swift-6.3-DEVELOPMENT-SNAPSHOT')
        self.setProperty('has_swift_toolchain', True)
        self.expect_outcome(result=SKIPPED, state_string='Swift checkout is already up to date')
        return self.run_step()

    def test_failure_with_previous_checkout(self):
        self.configureStep()
        self.setProperty('current_swift_tag', 'swift-6.4-DEVELOPMENT-SNAPSHOT')
        self.setProperty('has_swift_toolchain', True)
        self.expectRemoteCommands(
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'utils/update-checkout --tag swift-6.3-DEVELOPMENT-SNAPSHOT --clone --skip-repository boringssl'])
            .exit(1),
        )
        self.expect_outcome(result=WARNINGS, state_string='Failed to update swift, using previous checkout')
        return self.run_step()

    def test_failure_with_previous_toolchain_without_tag(self):
        self.configureStep()
        self.setProperty('has_swift_toolchain', True)
        self.expectRemoteCommands(
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'utils/update-checkout --tag swift-6.3-DEVELOPMENT-SNAPSHOT --clone --skip-repository boringssl'])
            .exit(1),
        )
        self.expect_outcome(result=WARNINGS, state_string='Failed to update swift, using previous checkout')
        return self.run_step()

    def test_failure_without_previous_checkout(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'utils/update-checkout --tag swift-6.3-DEVELOPMENT-SNAPSHOT --clone --skip-repository boringssl'])
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to update swift checkout')
        return self.run_step()


class TestWaitForDuration(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_default_duration(self):
        step = WaitForDuration()
        self.assertEqual(step.duration, WaitForDuration.DEFAULT_WAIT_DURATION)

    def test_custom_duration(self):
        step = WaitForDuration(duration=300)
        self.assertEqual(step.duration, 300)

    def test_success(self):
        self.setup_step(WaitForDuration(duration=1))
        self.expect_outcome(result=SUCCESS, state_string='Waited for 1s')
        return self.run_step()


class TestInstallSwiftToolchain(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(InstallSwiftToolchain())
        self.setProperty('builddir', '/Volumes/Data/worker/test-builder')
        self.setProperty('canonical_swift_tag', 'swift-6.3-DEVELOPMENT-SNAPSHOT')

    def test_success(self):
        self.configureStep()
        self.setProperty('swift_toolchain_rebuilt', True)
        self.assertEqual(InstallSwiftToolchain.flunkOnFailure, True)
        source = f'/Volumes/Data/worker/test-builder/{SWIFT_DIR}/swift-nightly-install/Library/Developer/Toolchains/{SWIFT_TOOLCHAIN_NAME}.xctoolchain'
        dest = f'{USER_TOOLCHAINS_DIR}/{SWIFT_TOOLCHAIN_NAME}.xctoolchain'
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=600,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'rm -rf {USER_TOOLCHAINS_DIR}'])
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=600,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'mkdir -p {USER_TOOLCHAINS_DIR}'])
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=600,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'cp -a {source} {dest}'])
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=600,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'echo swift-6.3-DEVELOPMENT-SNAPSHOT > {dest}/{SWIFT_TOOLCHAIN_TAG_FILE}'])
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string=f'Installed {SWIFT_TOOLCHAIN_NAME} toolchain')
        return self.run_step()

    def test_skipped_when_not_rebuilt(self):
        self.configureStep()
        self.setProperty('swift_toolchain_rebuilt', False)
        self.expect_outcome(result=SKIPPED, state_string='Swift toolchain installation skipped')
        return self.run_step()

    def test_failure(self):
        self.configureStep()
        self.setProperty('swift_toolchain_rebuilt', True)
        source = f'/Volumes/Data/worker/test-builder/{SWIFT_DIR}/swift-nightly-install/Library/Developer/Toolchains/{SWIFT_TOOLCHAIN_NAME}.xctoolchain'
        dest = f'{USER_TOOLCHAINS_DIR}/{SWIFT_TOOLCHAIN_NAME}.xctoolchain'
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=600,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'rm -rf {USER_TOOLCHAINS_DIR}'])
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=600,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'mkdir -p {USER_TOOLCHAINS_DIR}'])
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=600,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'cp -a {source} {dest}'])
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to install swift toolchain')
        return self.run_step()


class TestInstallSwiftOrgToolchain(BuildStepMixinAdditions, unittest.TestCase):
    COMMAND = ['python3', 'Tools/CISupport/install-swift-org-toolchain']

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def expect_command(self, stdout='', rc=0):
        self.setup_step(InstallSwiftOrgToolchain())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, timeout=1800, command=self.COMMAND)
            .log('stdio', stdout=stdout)
            .exit(rc),
        )

    def test_installed(self):
        self.expect_command(stdout='Installed Swift toolchain swift-6.4.3-RELEASE\nSwift toolchain identifier: org.swift.643202611201a\nXcode toolchain: /Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain\n')
        self.expect_outcome(result=SUCCESS, state_string='Installed Swift toolchain swift-6.4.3-RELEASE')
        self.expect_property('swift_toolchain_identifier', 'org.swift.643202611201a')
        self.expect_property('xcode_toolchain', '/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain')
        return self.run_step()

    def test_already_installed(self):
        self.expect_command(stdout='Using Swift toolchain swift-6.4.3-RELEASE\nSwift toolchain identifier: org.swift.643202611201a\nXcode toolchain: /Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain\n')
        self.expect_outcome(result=SUCCESS, state_string='Using Swift toolchain swift-6.4.3-RELEASE')
        self.expect_property('swift_toolchain_identifier', 'org.swift.643202611201a')
        return self.run_step()

    def test_xcode_default(self):
        self.expect_command(stdout='Using Xcode default toolchain\n')
        self.expect_outcome(result=SUCCESS, state_string='Using Xcode default toolchain')
        rc = self.run_step()
        self.assertIsNone(self.getProperty('swift_toolchain_identifier'))
        return rc

    def test_missing_identifier(self):
        self.expect_command(stdout='Using Swift toolchain swift-6.4.3-RELEASE\nXcode toolchain: /Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain\n')
        self.expect_outcome(result=FAILURE, state_string='Failed to find Swift and Xcode toolchains')
        return self.run_step()

    def test_missing_xcode_toolchain(self):
        self.expect_command(stdout='Using Swift toolchain swift-6.4.3-RELEASE\nSwift toolchain identifier: org.swift.643202611201a\n')
        self.expect_outcome(result=FAILURE, state_string='Failed to find Swift and Xcode toolchains')
        rc = self.run_step()
        self.assertIsNone(self.getProperty('swift_toolchain_identifier'))
        return rc

    def test_failure(self):
        self.expect_command(stdout='Failed to install Swift toolchain swift-6.4.3-RELEASE: curl failed\n', rc=1)
        self.expect_outcome(result=FAILURE, state_string='Failed to install Swift toolchain')
        return self.run_step()

    def test_download_failure_retries(self):
        self.expect_command(stdout='Failed to download Swift toolchain swift-6.4.3-RELEASE: Could not download (HTTP status 503)\n', rc=2)
        self.expect_outcome(result=RETRY, state_string='Failed to download Swift toolchain, retrying build')
        return self.run_step()


class TestInstallMetalToolchain(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(InstallMetalToolchain())
        self.setProperty('fullPlatform', 'mac-tahoe')

    def test_success_symlink_created(self):
        self.configureStep()
        self.setProperty('swift_toolchain_rebuilt', True)
        toolchain_bin = f'{USER_TOOLCHAINS_DIR}/{SWIFT_TOOLCHAIN_NAME}.xctoolchain/usr/bin'
        self.assertEqual(InstallMetalToolchain.flunkOnFailure, True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=600,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c',
                                 f'\nif {toolchain_bin}/metal --version > /dev/null 2>&1; then\n'
                                 f'    echo "Metal symlink already exists and is valid"\n'
                                 f'else\n'
                                 f'    rm -f {toolchain_bin}/metal\n'
                                 f'    xcrun metal --version > /dev/null 2>&1 || xcodebuild -downloadComponent MetalToolchain\n'
                                 f'    ln -s $(xcrun -find metal) {toolchain_bin}/metal\n'
                                 f'    echo "Created metal symlink"\n'
                                 f'fi\n'])
            .log('stdio', stdout='Created metal symlink\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Created metal symlink')
        return self.run_step()

    def test_success_symlink_already_exists(self):
        self.configureStep()
        self.setProperty('swift_toolchain_rebuilt', True)
        toolchain_bin = f'{USER_TOOLCHAINS_DIR}/{SWIFT_TOOLCHAIN_NAME}.xctoolchain/usr/bin'
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=600,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c',
                                 f'\nif {toolchain_bin}/metal --version > /dev/null 2>&1; then\n'
                                 f'    echo "Metal symlink already exists and is valid"\n'
                                 f'else\n'
                                 f'    rm -f {toolchain_bin}/metal\n'
                                 f'    xcrun metal --version > /dev/null 2>&1 || xcodebuild -downloadComponent MetalToolchain\n'
                                 f'    ln -s $(xcrun -find metal) {toolchain_bin}/metal\n'
                                 f'    echo "Created metal symlink"\n'
                                 f'fi\n'])
            .log('stdio', stdout='Metal symlink already exists and is valid\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Metal symlink already exists and is valid')
        return self.run_step()

    def test_failure(self):
        self.configureStep()
        self.setProperty('swift_toolchain_rebuilt', True)
        toolchain_bin = f'{USER_TOOLCHAINS_DIR}/{SWIFT_TOOLCHAIN_NAME}.xctoolchain/usr/bin'
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=600,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c',
                                 f'\nif {toolchain_bin}/metal --version > /dev/null 2>&1; then\n'
                                 f'    echo "Metal symlink already exists and is valid"\n'
                                 f'else\n'
                                 f'    rm -f {toolchain_bin}/metal\n'
                                 f'    xcrun metal --version > /dev/null 2>&1 || xcodebuild -downloadComponent MetalToolchain\n'
                                 f'    ln -s $(xcrun -find metal) {toolchain_bin}/metal\n'
                                 f'    echo "Created metal symlink"\n'
                                 f'fi\n'])
            .log('stdio', stdout='Error: Unable to download MetalToolchain\n')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to install metal toolchain')
        return self.run_step()

    def test_success_installed(self):
        self.configureStep()
        self.setProperty('swift_toolchain_rebuilt', True)
        toolchain_bin = f'{USER_TOOLCHAINS_DIR}/{SWIFT_TOOLCHAIN_NAME}.xctoolchain/usr/bin'
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=600,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c',
                                 f'\nif {toolchain_bin}/metal --version > /dev/null 2>&1; then\n'
                                 f'    echo "Metal symlink already exists and is valid"\n'
                                 f'else\n'
                                 f'    rm -f {toolchain_bin}/metal\n'
                                 f'    xcrun metal --version > /dev/null 2>&1 || xcodebuild -downloadComponent MetalToolchain\n'
                                 f'    ln -s $(xcrun -find metal) {toolchain_bin}/metal\n'
                                 f'    echo "Created metal symlink"\n'
                                 f'fi\n'])
            .log('stdio', stdout='Metal toolchain configured successfully\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Installed metal toolchain')
        return self.run_step()


class TestGenerateS3URL(unittest.TestCase):
    def test_revision_of_none(self):
        with self.assertRaises(TypeError):
            generate_s3_url.generateS3URL('ews-archives.webkit.org', 'mac-sequoia-arm64-release', None)

    def test_invalid_revision(self):
        for revision in ['', 'None']:
            with self.assertRaises(ValueError):
                generate_s3_url.generateS3URL('ews-archives.webkit.org', 'mac-sequoia-arm64-release', revision)


if __name__ == '__main__':
    unittest.main()
