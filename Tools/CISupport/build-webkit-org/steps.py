# Copyright (C) 2017-2025 Apple Inc. All rights reserved.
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

from buildbot.plugins import steps, util
from buildbot.process import buildstep, logobserver, properties
from buildbot.process.results import Results, SUCCESS, FAILURE, CANCELLED, WARNINGS, SKIPPED, EXCEPTION, RETRY
from buildbot.steps import master, shell, transfer, trigger
from buildbot.steps.source import git
from twisted.internet import defer
from shlex import quote

import json
import os
import re
import socket
import sys

from Shared.steps import ShellMixin, SetBuildSummary, InstallSwiftToolchain, InstallMetalToolchain, cmake_tools_path, FAILED_RESULTS_UPLOAD_MESSAGE, SCAN_BUILD_PATH, SWIFT_TOOLCHAIN_NAME, SWIFT_TOOLCHAIN_BUNDLE_IDENTIFIER, USER_TOOLCHAINS_DIR, needs_swift_toolchain_setup
from Shared import generate_s3_url

if sys.version_info < (3, 9):  # noqa: UP036
    print('ERROR: Minimum supported Python version for this code is Python 3.9')
    sys.exit(1)

CURRENT_HOSTNAME = socket.gethostname().strip()

custom_suffix = ''
if 'dev' in CURRENT_HOSTNAME:
    custom_suffix = '-dev'
if 'uat' in CURRENT_HOSTNAME:
    custom_suffix = '-uat'

BUILD_WEBKIT_HOSTNAMES = ['build.webkit.org', 'build']
TESTING_ENVIRONMENT_HOSTNAMES = ['build.webkit-uat.org', 'build-uat', 'build.webkit-dev.org', 'build-dev']
COMMITS_INFO_URL = 'https://commits.webkit.org/'
RESULTS_WEBKIT_URL = 'https://results.webkit.org'
RESULTS_SERVER_API_KEY = 'RESULTS_SERVER_API_KEY'
S3URL = 'https://s3-us-west-2.amazonaws.com/'
S3_BUCKET = f'archives.webkit{custom_suffix}.org'
S3_BUCKET_MINIFIED = f'minified-archives.webkit{custom_suffix}.org'
WithProperties = properties.WithProperties
Interpolate = properties.Interpolate
THRESHOLD_FOR_EXCESSIVE_LOGS = 1000000
MSG_FOR_EXCESSIVE_LOGS = f'Stopped due to excessive logging, limit: {THRESHOLD_FOR_EXCESSIVE_LOGS}'
HASH_LENGTH_TO_DISPLAY = 8
SCAN_BUILD_OUTPUT_DIR = 'scan-build-output'
SAFER_CPP_ARCHIVE_DIR = 'smart-pointer-result-archive'
SWIFT_DIR = 'swift-project/swift'
RESULTS_ROOT = 'public_html/results'

IDENTIFIER_RE = re.compile(r'\d+(?:\.\d+)?@[A-Za-z0-9_.-]+(?:/[A-Za-z0-9_.-]+)*')
GIT_HASH_RE = re.compile(r'[0-9a-f]{7,40}')


def is_valid_revision(revision):
    if not isinstance(revision, str):
        return False
    if GIT_HASH_RE.fullmatch(revision):
        return True
    if not IDENTIFIER_RE.fullmatch(revision):
        return False
    return not any(component in ('.', '..') for component in revision.split('@', 1)[1].split('/'))


def is_inside_results_root(path):
    if not path or os.path.islink(path):
        return False
    root = os.path.realpath(RESULTS_ROOT)
    resolved = os.path.realpath(path)
    return resolved != root and os.path.commonpath([root, resolved]) == root

DNS_NAME = CURRENT_HOSTNAME
if DNS_NAME in BUILD_WEBKIT_HOSTNAMES:
    DNS_NAME = 'build.webkit.org'


class CustomFlagsMixin(object):

    def appendCrossTargetFlags(self, additionalArguments):
        if additionalArguments:
            for additionalArgument in additionalArguments:
                if additionalArgument.startswith('--cross-target='):
                    self.command.append(additionalArgument)
                    return

    def customBuildFlag(self, platform, fullPlatform):
        if platform not in ('gtk', 'win', 'ios', 'visionos', 'jsc-only', 'wpe', 'playstation', 'tvos', 'watchos'):
            return []
        if 'simulator' in fullPlatform:
            platform = platform + '-simulator'
        elif platform in ['ios', 'visionos', 'tvos', 'watchos']:
            platform = platform + '-device'
        return ['--' + platform]

    def appendCustomBuildFlags(self, platform, fullPlatform):
        if platform not in ('gtk', 'win', 'ios', 'visionos', 'jsc-only', 'wpe', 'playstation', 'tvos', 'watchos',):
            return
        if 'simulator' in fullPlatform:
            platform = platform + '-simulator'
        elif platform in ['ios', 'tvos', 'watchos']:
            platform = platform + '-device'
        self.command += ['--' + platform]

    def appendCustomTestingFlags(self, platform, device_model):
        if platform not in ('gtk', 'win', 'ios', 'visionos', 'jsc-only', 'wpe'):
            return
        if device_model == 'iphone':
            device_model = 'iphone-simulator'
        elif device_model == 'ipad':
            device_model = 'ipad-simulator'
        elif device_model == 'visionpro':
            device_model = 'visionos-simulator'
        else:
            device_model = platform
        self.command += ['--' + device_model]


class AddToLogMixin(object):
    @defer.inlineCallbacks
    def _addToLog(self, logName, message):
        try:
            log = self.getLog(logName)
        except KeyError:
            log = yield self.addLog(logName)
        log.addStdout(message)


class ParseByLineLogObserver(logobserver.LineConsumerLogObserver):
    """A pretty wrapper for LineConsumerLogObserver to avoid
       repeatedly setting up generator processors."""
    def __init__(self, consumeLineFunc):
        if not callable(consumeLineFunc):
            raise Exception("Error: ParseByLineLogObserver requires consumeLineFunc to be callable.")
        self.consumeLineFunc = consumeLineFunc
        super(ParseByLineLogObserver, self).__init__(self.consumeLineGenerator)

    def consumeLineGenerator(self):
        """The generator LineConsumerLogObserver expects."""
        try:
            while True:
                stream, line = yield
                self.consumeLineFunc(line)
        except GeneratorExit:
            return


class TestWithFailureCount(shell.Test):
    logEnviron = False
    failedTestsFormatString = "%d test%s failed"

    def countFailures(self):
        return 0

    @defer.inlineCallbacks
    def run(self):
        rc = yield super().run()
        self.failedTestCount = self.countFailures()
        self.failedTestPluralSuffix = "" if self.failedTestCount == 1 else "s"
        defer.returnValue(rc)

    def evaluateCommand(self, cmd):
        if self.failedTestCount:
            return FAILURE

        if cmd.rc != 0:
            return FAILURE

        return SUCCESS

    def getResultSummary(self):
        status = self.name

        if self.results != SUCCESS:
            if self.failedTestCount:
                status = self.failedTestsFormatString % (self.failedTestCount, self.failedTestPluralSuffix)
            else:
                status += f' ({Results[self.results]})'

        return {'step': status}


class ConfigureBuild(buildstep.BuildStep, AddToLogMixin):
    name = "configure-build"
    description = ["configuring build"]
    descriptionDone = ["configured build"]

    def __init__(self, platform, configuration, architecture, buildOnly, additionalArguments, device_model, triggers, deployment_target=None, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.platform = platform
        if platform != 'jsc-only':
            self.platform = platform.split('-', 1)[0]
        self.fullPlatform = platform
        self.configuration = configuration
        self.architecture = architecture
        self.buildOnly = buildOnly
        self.additionalArguments = additionalArguments
        self.device_model = device_model
        self.triggers = triggers
        self.deployment_target = deployment_target

    @defer.inlineCallbacks
    def run(self):
        self.setProperty("platform", self.platform)
        self.setProperty("fullPlatform", self.fullPlatform)
        self.setProperty("configuration", self.configuration)
        self.setProperty("architecture", self.architecture)
        self.setProperty("archForUpload", '-'.join(self.architecture.split(' ')))
        self.setProperty("buildOnly", self.buildOnly)
        self.setProperty("additionalArguments", self.additionalArguments)
        self.setProperty("device_model", self.device_model)
        self.setProperty("triggers", self.triggers)
        if self.deployment_target:
            self.setProperty("deployment_target", self.deployment_target)
        yield self._addToLog('stdio', 'Set build properties')
        return defer.returnValue(SUCCESS)


class CheckOutSource(git.Git):
    name = 'clean-and-update-working-directory'
    CHECKOUT_DELAY_AND_MAX_RETRIES_PAIR = (0, 2)
    haltOnFailure = False

    def __init__(self, repourl='https://github.com/WebKit/WebKit.git', **kwargs):
        super(CheckOutSource, self).__init__(repourl=repourl,
                                             retry=self.CHECKOUT_DELAY_AND_MAX_RETRIES_PAIR,
                                             timeout=2 * 60 * 60,
                                             logEnviron=False,
                                             method='clean',
                                             progress=True,
                                             **kwargs)

    def getResultSummary(self):
        revision = self.getProperty('got_revision')
        if revision is not None:
            self.setProperty('revision', revision[:HASH_LENGTH_TO_DISPLAY], 'CheckOutSource')

        if self.results == SUCCESS:
            return {'step': 'Cleaned and updated working directory'}
        return {'step': 'Failed to update working directory'}

    @defer.inlineCallbacks
    def run(self):
        try:
            # The "git fetch" command is executed by the git class with "abandonOnFailure=True"
            # which means that if the command fails a BuildStepFailed exception is raised here.
            rc = yield super().run()
        except buildstep.BuildStepFailed:
            rc = FAILURE
        if rc == FAILURE:
            if self.getProperty("cleanUpGitIndexLockAlreadyTried", False):
                self.build.buildFinished(['Git issue'], FAILURE)
            else:
                self.build.addStepsAfterCurrentStep([CleanUpGitIndexLock()])
        else:
            yield self._dovccmd(['remote', 'set-url', '--push', 'origin', 'PUSH_DISABLED_BY_ADMIN'])
        defer.returnValue(rc)


class CleanUpGitIndexLock(shell.ShellCommand, ShellMixin):
    name = 'clean-git-index-lock'
    command = ['rm', '-f', '.git/index.lock']
    descriptionDone = ['Deleted .git/index.lock']

    def __init__(self, **kwargs):
        super(CleanUpGitIndexLock, self).__init__(timeout=2 * 60, logEnviron=False, **kwargs)

    @defer.inlineCallbacks
    def run(self):
        if self.has_windows_shell():
            self.command = ['del', r'.git\index.lock']

        rc = yield super().run()
        if rc != SUCCESS:
            self.build.buildFinished(['Error deleting stale .git/index.lock file. Please inform an admin.'], FAILURE)

        if not self.getProperty("cleanUpGitIndexLockAlreadyTried", False):
            self.setProperty("cleanUpGitIndexLockAlreadyTried", True)
            self.build.addStepsAfterCurrentStep([CheckOutSource()])

        defer.returnValue(rc)


class CheckOutSpecificRevision(shell.ShellCommand):
    name = 'checkout-specific-revision'
    descriptionDone = ['Checked out required revision']
    flunkOnFailure = True
    haltOnFailure = True

    def __init__(self, **kwargs):
        super(CheckOutSpecificRevision, self).__init__(logEnviron=False, **kwargs)

    def doStepIf(self, step):
        return self.getProperty('user_provided_git_hash', False)

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)

    def run(self):
        self.command = ['git', 'checkout', '--progress', self.getProperty('user_provided_git_hash')]
        return super().run()


class KillOldProcesses(shell.Compile):
    name = "kill-old-processes"
    logEnviron = False
    description = ["killing old processes"]
    descriptionDone = ["killed old processes"]
    command = ["python3", "Tools/CISupport/kill-old-processes", "buildbot"]


class TriggerCrashLogSubmission(shell.Compile):
    name = "trigger-crash-log-submission"
    logEnviron = False
    description = ["triggering crash log submission"]
    descriptionDone = ["triggered crash log submission"]
    command = ["python3", "Tools/CISupport/trigger-crash-log-submission"]


class WaitForCrashCollection(shell.Compile):
    name = "wait-for-crash-collection"
    logEnviron = False
    description = ["waiting for crash collection to quiesce"]
    descriptionDone = ["crash collection has quiesced"]
    command = ["python3", "Tools/CISupport/wait-for-crash-collection", "--timeout", str(5 * 60)]


class CleanBuildIfScheduled(shell.Compile):
    name = "delete-WebKitBuild-directory"
    logEnviron = False
    description = ["deleting WebKitBuild directory"]
    descriptionDone = ["deleted WebKitBuild directory"]
    command = ["python3", "Tools/CISupport/clean-build", WithProperties("--platform=%(fullPlatform)s"), WithProperties("--%(configuration)s")]

    def run(self):
        if not self.getProperty('is_clean'):
            self.hideStepIf = True
            return SKIPPED
        return super().run()


class DeleteStaleBuildFiles(shell.Compile):
    name = "delete-stale-build-files"
    logEnviron = False
    description = ["deleting stale build files"]
    descriptionDone = ["deleted stale build files"]
    command = ["python3", "Tools/CISupport/delete-stale-build-files", WithProperties("--platform=%(fullPlatform)s"), WithProperties("--%(configuration)s")]

    def run(self):
        if self.getProperty('is_clean'):  # Nothing to be done if WebKitBuild had been removed.
            self.hideStepIf = True
            return SKIPPED
        return super().run()


class InstallGtkDependencies(shell.ShellCommand, CustomFlagsMixin):
    name = "jhbuild"
    logEnviron = False
    description = ["updating gtk dependencies"]
    descriptionDone = ["updated gtk dependencies"]
    command = ["perl", "Tools/Scripts/update-webkitgtk-libs", WithProperties("--%(configuration)s")]
    haltOnFailure = True

    def run(self):
        self.appendCrossTargetFlags(self.getProperty('additionalArguments'))
        return super().run()


class InstallWpeDependencies(shell.ShellCommand, CustomFlagsMixin):
    name = "jhbuild"
    logEnviron = False
    description = ["updating wpe dependencies"]
    descriptionDone = ["updated wpe dependencies"]
    command = ["perl", "Tools/Scripts/update-webkitwpe-libs", WithProperties("--%(configuration)s")]
    haltOnFailure = True

    def run(self):
        self.appendCrossTargetFlags(self.getProperty('additionalArguments'))
        return super().run()


class InstallAndroidDependencies(shell.ShellCommand):
    name = "update-android-dependencies"
    logEnviron = False
    description = ["updating android dependencies"]
    descriptionDone = ["updated android dependencies"]
    command = ["python3", "Tools/Scripts/update-webkit-android-libs", WithProperties("--architecture=%(architecture)s")]
    haltOnFailure = True

    def __init__(self, *args, **kwargs):
        if 'timeout' not in kwargs:
            kwargs['timeout'] = 60 * 60
        super().__init__(*args, **kwargs)


class CompileWebKit(shell.Compile, CustomFlagsMixin, ShellMixin, AddToLogMixin):
    build_command = ["perl", "Tools/Scripts/build-webkit", "--no-fatal-warnings"]
    filter_command = ['perl', 'Tools/Scripts/filter-build-webkit', '-logfile', 'build-log.txt']
    APPLE_PLATFORMS = ('mac', 'ios', 'visionos', 'tvos', 'watchos')
    name = "compile-webkit"
    logEnviron = False
    description = ["compiling"]
    descriptionDone = ["compiled"]
    warningPattern = ".*arning: .*"
    cancelled_due_to_huge_logs = False
    line_count = 0

    @defer.inlineCallbacks
    def run(self):
        platform = self.getProperty('platform')
        buildOnly = self.getProperty('buildOnly')
        architecture = self.getProperty('architecture')
        additionalArguments = self.getProperty('additionalArguments')
        configuration = self.getProperty('configuration')

        self.log_observer = ParseByLineLogObserver(self.parseOutputLine)
        self.addLogObserver('stdio', self.log_observer)

        build_command = self.build_command + [f'--{configuration}']

        if additionalArguments:
            build_command += additionalArguments
        if '--cmake' in (additionalArguments or []):
            self.env['PATH'] = cmake_tools_path(self.getProperty('builddir'))
        if platform in self.APPLE_PLATFORMS:
            use_cmake = '--cmake' in (additionalArguments or [])
            if architecture:
                build_command += ['--architecture', f'"{architecture}"']
            deployment_target = self.getProperty('deployment_target')
            if use_cmake:
                cmake_args = []
                if buildOnly:
                    # Tests run on separate machines. Package debug info as
                    # dSYMs and only include line tables to reduce size.
                    build_command += ['--dsym']
                    cmake_args += [f'-DCMAKE_{lang}_FLAGS=-gline-tables-only' for lang in ('C', 'CXX', 'OBJC', 'OBJCXX')]
                if deployment_target and platform == 'mac':
                    cmake_args += [f'-DCMAKE_OSX_DEPLOYMENT_TARGET={deployment_target}']
                if cmake_args:
                    build_command += [f'--cmakeargs="{" ".join(cmake_args)}"']
            else:
                # FIXME: Once WK_VALIDATE_DEPENDENCIES is set via xcconfigs, it can
                # be removed here. We can't have build-webkit pass this by default
                # without invalidating local builds made by Xcode, and we set it
                # via xcconfigs until all building of Xcode-based webkit is done in
                # workspaces (rdar://88135402).
                build_command += ['WK_VALIDATE_DEPENDENCIES=YES']
                build_command += ['WK_ENABLE_SLOW_BUILD_VERIFICATION=YES']
                if buildOnly:
                    # For build-only bots, the expectation is that tests will be run on separate machines,
                    # so we need to package debug info as dSYMs. Only generating line tables makes
                    # this much faster than full debug info, and crash logs still have line numbers.
                    # Some projects (namely lldbWebKitTester) require full debug info, and may override this.
                    build_command += ['DEBUG_INFORMATION_FORMAT=dwarf-with-dsym']
                    build_command += ['CLANG_DEBUG_INFORMATION_LEVEL=\\$\\(WK_OVERRIDE_DEBUG_INFORMATION_LEVEL:default=line-tables-only\\)']
                if deployment_target and platform == 'mac':
                    build_command += [f'MACOSX_DEPLOYMENT_TARGET={deployment_target}']
        elif platform == 'win' and buildOnly:
            build_command += ['--cmakeargs=-DDEBUG_LINE_TABLES_ONLY=ON']

        build_command += self.customBuildFlag(platform, self.getProperty('fullPlatform'))

        # filter-build-webkit is specifically designed for Xcode and doesn't work generally
        if platform in self.APPLE_PLATFORMS:
            full_command = f"{' '.join(build_command)} 2>&1 | {' '.join(self.filter_command)}"
            self.command = self.shell_command(full_command)
        else:
            self.command = build_command

        rc = yield super().run()
        defer.returnValue(rc)

    def __init__(self, *args, **kwargs):
        if 'timeout' not in kwargs:
            kwargs['timeout'] = 60 * 60
        super().__init__(*args, **kwargs)

    def parseOutputLine(self, line):
        self.line_count += 1
        if self.line_count == THRESHOLD_FOR_EXCESSIVE_LOGS:
            self.handleExcessiveLogging()
            return
        # FIXME: Re-enable error and warning filtering from logs.

    def handleExcessiveLogging(self):
        build_url = f'{self.master.config.buildbotURL}#/builders/{self.build._builderid}/builds/{self.build.number}'
        print(f'\n{MSG_FOR_EXCESSIVE_LOGS}, {build_url}\n')
        self.cancelled_due_to_huge_logs = True
        self.build.stopBuild(reason=MSG_FOR_EXCESSIVE_LOGS, results=FAILURE)
        self.build.buildFinished([MSG_FOR_EXCESSIVE_LOGS], FAILURE)

    def follow_up_steps(self):
        if self.getProperty('platform') in self.APPLE_PLATFORMS and CURRENT_HOSTNAME in BUILD_WEBKIT_HOSTNAMES + TESTING_ENVIRONMENT_HOSTNAMES:
            return [
                GenerateS3URL(
                    f"{self.getProperty('fullPlatform')}-{self.getProperty('archForUpload')}-{self.getProperty('configuration')}-{self.name}",
                    extension='txt',
                    content_type='text/plain',
                    additions=f'{self.build.number}'
                ), UploadFileToS3(
                    'build-log.txt',
                    links={self.name: 'Full build log'},
                    content_type='text/plain',
                )
            ]
        return []

    def evaluateCommand(self, cmd):
        rc = super().evaluateCommand(cmd)
        steps_to_add = self.follow_up_steps()

        triggers = self.getProperty('triggers', None)
        full_platform = self.getProperty('fullPlatform')
        arch_for_upload = self.getProperty('archForUpload')
        configuration = self.getProperty('configuration')

        if triggers:
            # Build archive
            steps_to_add += [ArchiveBuiltProduct()]
            if CURRENT_HOSTNAME in BUILD_WEBKIT_HOSTNAMES + TESTING_ENVIRONMENT_HOSTNAMES:
                steps_to_add.extend([
                    GenerateS3URL(f"{full_platform}-{arch_for_upload}-{configuration}"),
                    UploadFileToS3(f"WebKitBuild/{configuration}.zip", links={self.name: 'Archive'}),
                ])
            else:
                # S3 might not be configured on local instances, achieve similar functionality without S3.
                steps_to_add.extend([UploadBuiltProduct()])
        # Minified build archive
        if (full_platform.startswith(('mac', 'ios-simulator', 'visionos-simulator', 'tvos-simulator', 'watchos-simulator'))):
            if (triggers or (rc in (SUCCESS, WARNINGS) and self.getProperty('user_provided_git_hash'))):
                steps_to_add += [ArchiveMinifiedBuiltProduct()]
                if CURRENT_HOSTNAME in BUILD_WEBKIT_HOSTNAMES + TESTING_ENVIRONMENT_HOSTNAMES:
                    steps_to_add.extend([
                        GenerateS3URL(f"{full_platform}-{arch_for_upload}-{configuration}", minified=True),
                        UploadFileToS3(f"WebKitBuild/minified-{configuration}.zip", links={self.name: 'Minified Archive'}),
                    ])
                else:
                    steps_to_add.extend([UploadMinifiedBuiltProduct()])

        # Using a single addStepsAfterCurrentStep because of https://github.com/buildbot/buildbot/issues/4874
        self.build.addStepsAfterCurrentStep(steps_to_add)
        return rc

    def getResultSummary(self):
        if self.cancelled_due_to_huge_logs:
            return {'step': MSG_FOR_EXCESSIVE_LOGS, 'build': MSG_FOR_EXCESSIVE_LOGS}
        if self.results == FAILURE:
            return {'step': f'Failed {self.name}'}
        return super().getResultSummary()


class CompileLLINTCLoop(CompileWebKit):
    build_command = ["perl", "Tools/Scripts/build-jsc", "--cloop"]


class Compile32bitJSC(CompileWebKit):
    name = 'compile-jsc-32bit'
    build_command = ["perl", "Tools/Scripts/build-jsc", "--32-bit"]


class CompileJSCOnly(CompileWebKit):
    name = 'compile-jsc'
    build_command = ["perl", "Tools/Scripts/build-jsc"]


class InstallBuiltProduct(shell.ShellCommand):
    name = 'install-built-product'
    logEnviron = False
    description = ['Installing Built Product']
    descriptionDone = ['Installed Built Product']
    command = ["python3", "Tools/Scripts/install-built-product",
               WithProperties("--platform=%(fullPlatform)s"), WithProperties("--%(configuration)s")]


class ArchiveBuiltProduct(shell.ShellCommand, CustomFlagsMixin):
    command = ["python3", "Tools/CISupport/built-product-archive",
               WithProperties("--platform=%(fullPlatform)s"), WithProperties("--%(configuration)s")]
    name = "archive-built-product"
    logEnviron = False
    description = ["archiving built product"]
    descriptionDone = ["archived built product"]
    haltOnFailure = True

    def run(self):
        self.appendCrossTargetFlags(self.getProperty('additionalArguments'))
        self.command.append("archive")
        return super().run()


class ArchiveMinifiedBuiltProduct(ArchiveBuiltProduct):
    name = 'archive-minified-built-product'
    command = ["python3", "Tools/CISupport/built-product-archive",
               WithProperties("--platform=%(fullPlatform)s"), WithProperties("--%(configuration)s"), "--minify"]


class UploadBuiltProductViaSftp(shell.ShellCommand):
    command = ["python3", "Tools/CISupport/Shared/transfer-archive-via-sftp",
               "--remote-config-file", "../../remote-built-product-upload-config.json",
               "--remote-file", WithProperties("%(archive_revision)s.zip"),
               WithProperties("WebKitBuild/%(configuration)s.zip")]
    name = "upload-built-product-via-sftp"
    logEnviron = False
    description = ["uploading built product via sftp"]
    descriptionDone = ["uploaded built product via sftp"]
    haltOnFailure = True


class UploadMiniBrowserBundleViaSftp(shell.ShellCommand):
    command = ["python3", "Tools/CISupport/Shared/transfer-archive-via-sftp",
               "--remote-config-file", "../../remote-minibrowser-bundle-upload-config.json",
               "--remote-file", WithProperties("MiniBrowser_%(fullPlatform)s_%(archive_revision)s.tar.xz"),
               WithProperties("WebKitBuild/MiniBrowser_%(fullPlatform)s_%(configuration)s.tar.xz")]
    name = "upload-minibrowser-bundle-via-sftp"
    logEnviron = False
    description = ["uploading minibrowser bundle via sftp"]
    descriptionDone = ["uploaded minibrowser bundle via sftp"]
    haltOnFailure = False


class UploadJSCBundleViaSftp(shell.ShellCommand):
    command = ["python3", "Tools/CISupport/Shared/transfer-archive-via-sftp",
               "--remote-config-file", "../../remote-jsc-bundle-upload-config.json",
               "--remote-file", WithProperties("%(archive_revision)s.zip"),
               WithProperties("WebKitBuild/jsc_%(fullPlatform)s_%(configuration)s.zip")]
    name = "upload-jsc-bundle-via-sftp"
    logEnviron = False
    description = ["uploading jsc bundle via sftp"]
    descriptionDone = ["uploaded jsc bundle via sftp"]
    haltOnFailure = False


class GenerateJSCBundle(shell.ShellCommand):
    command = ["Tools/Scripts/generate-bundle", "--builder-name", WithProperties("%(buildername)s"),
               "--bundle=jsc", "--syslibs=bundle-all", WithProperties("--platform=%(fullPlatform)s"),
               WithProperties("--%(configuration)s"), WithProperties("--revision=%(archive_revision)s")]
    name = "generate-jsc-bundle"
    logEnviron = False
    description = ["generating jsc bundle"]
    descriptionDone = ["generated jsc bundle"]
    haltOnFailure = False

    @defer.inlineCallbacks
    def run(self):
        rc = yield super().run()
        if rc in (SUCCESS, WARNINGS):
            self.build.addStepsAfterCurrentStep([UploadJSCBundleViaSftp()])
        defer.returnValue(rc)


class GenerateMiniBrowserBundle(shell.ShellCommand):
    command = ["Tools/Scripts/generate-bundle",  WithProperties("--%(configuration)s"), WithProperties("--platform=%(fullPlatform)s"),
               "--bundle=MiniBrowser", "--syslibs=bundle-all", "--compression=tar.xz", "--compression-level=9",
               WithProperties("--revision=%(archive_revision)s"), "--builder-name", WithProperties("%(buildername)s")]
    name = "generate-minibrowser-bundle"
    logEnviron = False
    description = ["generating minibrowser bundle"]
    descriptionDone = ["generated minibrowser bundle"]
    haltOnFailure = False

    @defer.inlineCallbacks
    def run(self):
        rc = yield super().run()
        if rc in (SUCCESS, WARNINGS):
            self.build.addStepsAfterCurrentStep([TestMiniBrowserBundle()])
        defer.returnValue(rc)


class TestMiniBrowserBundle(shell.ShellCommand, ShellMixin):
    command = ["Tools/Scripts/test-bundle", WithProperties("--platform=%(fullPlatform)s"), "--bundle-type=universal",
               WithProperties("WebKitBuild/MiniBrowser_%(fullPlatform)s_%(configuration)s.tar.xz")]
    name = "test-minibrowser-bundle"
    logEnviron = False
    description = ["testing minibrowser bundle"]
    descriptionDone = ["tested minibrowser bundle"]
    haltOnFailure = False
    warnOnWarnings = True
    envSetupFailuresRegexp = re.compile(r'\[BUNDLETEST\]\[WARN\] (\d+) distro\(s\) had NON-FATAL environment setup failures')
    envSetupFailures = 0

    @defer.inlineCallbacks
    def run(self):
        filter_command = ' '.join(self.command) + ' 2>&1 | python3 Tools/Scripts/filter-test-logs test-bundle'
        self.command = self.shell_command(filter_command)
        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)

        rc = yield super().run()

        if rc == SUCCESS:
            match = self.envSetupFailuresRegexp.search(self.log_observer.getStdout())
            if match:
                self.envSetupFailures = int(match.group(1))
                rc = WARNINGS

        steps_to_add = [
            GenerateS3URL(
                f"{self.getProperty('fullPlatform')}-{self.getProperty('archForUpload')}-{self.getProperty('configuration')}-{self.name}",
                extension='txt',
                content_type='text/plain',
                additions=f'{self.build.number}',
            ), UploadFileToS3(
                'logs.txt',
                links={self.name: 'Full logs'},
                content_type='text/plain',
            )
        ]

        if rc in (SUCCESS, WARNINGS):
            steps_to_add.append(UploadMiniBrowserBundleViaSftp())
        self.build.addStepsAfterCurrentStep(steps_to_add)

        defer.returnValue(rc)

    def getResultSummary(self):
        if self.results == WARNINGS and self.envSetupFailures:
            s = 's' if self.envSetupFailures > 1 else ''
            return {'step': f'tested minibrowser bundle ({self.envSetupFailures} distro{s} skipped: environment setup failure)'}
        return super().getResultSummary()


class ExtractBuiltProduct(shell.ShellCommand):
    command = ["python3", "Tools/CISupport/built-product-archive",
               WithProperties("--platform=%(fullPlatform)s"), WithProperties("--%(configuration)s"), "extract"]
    name = "extract-built-product"
    logEnviron = False
    description = ["extracting built product"]
    descriptionDone = ["extracted built product"]
    haltOnFailure = True


class UploadBuiltProduct(transfer.FileUpload):
    name = 'upload-built-product'
    workersrc = WithProperties("WebKitBuild/%(configuration)s.zip")
    masterdest = WithProperties("archives/%(fullPlatform)s-%(archForUpload)s-%(configuration)s/%(archive_revision)s.zip")
    haltOnFailure = True

    def __init__(self, **kwargs):
        kwargs['workersrc'] = self.workersrc
        kwargs['masterdest'] = self.masterdest
        kwargs['mode'] = 0o644
        kwargs['blocksize'] = 1024 * 256
        transfer.FileUpload.__init__(self, **kwargs)


class UploadMinifiedBuiltProduct(UploadBuiltProduct):
    name = 'upload-minified-built-product'
    workersrc = WithProperties("WebKitBuild/minified-%(configuration)s.zip")
    masterdest = WithProperties("archives/%(fullPlatform)s-%(archForUpload)s-%(configuration)s/minified-%(archive_revision)s.zip")


class DownloadBuiltProduct(shell.ShellCommand):
    command = [
        "python3", "Tools/CISupport/download-built-product",
        WithProperties("--platform=%(platform)s"), WithProperties("--%(configuration)s"),
        WithProperties(S3URL + S3_BUCKET + "/%(fullPlatform)s-%(archForUpload)s-%(configuration)s/%(archive_revision)s.zip"),
    ]
    name = "download-built-product"
    logEnviron = False
    description = ["downloading built product"]
    descriptionDone = ["downloaded built product"]
    haltOnFailure = True
    flunkOnFailure = True

    @defer.inlineCallbacks
    def run(self):
        # Only try to download from S3 on the official deployment <https://webkit.org/b/230006>
        if CURRENT_HOSTNAME not in BUILD_WEBKIT_HOSTNAMES + TESTING_ENVIRONMENT_HOSTNAMES:
            self.build.addStepsAfterCurrentStep([DownloadBuiltProductFromMaster()])
            defer.returnValue(SKIPPED)

        rc = yield super().run()
        if rc == FAILURE:
            self.build.addStepsAfterCurrentStep([DownloadBuiltProductFromMaster()])
        defer.returnValue(rc)


class DownloadBuiltProductFromMaster(transfer.FileDownload):
    mastersrc = WithProperties('archives/%(fullPlatform)s-%(archForUpload)s-%(configuration)s/%(archive_revision)s.zip')
    workerdest = WithProperties('WebKitBuild/%(configuration)s.zip')
    name = 'download-built-product-from-master'
    description = ['downloading built product from buildbot master']
    descriptionDone = ['Downloaded built product']
    haltOnFailure = True
    flunkOnFailure = True

    def __init__(self, **kwargs):
        # Allow the unit test to override mastersrc
        if 'mastersrc' not in kwargs:
            kwargs['mastersrc'] = self.mastersrc
        kwargs['workerdest'] = self.workerdest
        kwargs['mode'] = 0o0644
        kwargs['blocksize'] = 1024 * 256
        transfer.FileDownload.__init__(self, **kwargs)

    def getResultSummary(self):
        if self.results != SUCCESS:
            return {u'step': u'Failed to download built product from build master'}
        return super(DownloadBuiltProductFromMaster, self).getResultSummary()


class RunJavaScriptCoreTests(TestWithFailureCount, CustomFlagsMixin, ShellMixin):
    name = "jscore-test"
    description = ["jscore-tests running"]
    descriptionDone = ["jscore-tests"]
    jsonFileName = "jsc_results.json"
    command = [
        "perl", "Tools/Scripts/run-javascriptcore-tests",
        "--no-build", "--no-fail-fast",
        f"--json-output={jsonFileName}",
        WithProperties("--%(configuration)s"),
        "--builder-name", WithProperties("%(buildername)s"),
        "--build-number", WithProperties("%(buildnumber)s"),
        "--buildbot-worker", WithProperties("%(workername)s"),
        "--buildbot-master", DNS_NAME,
        "--report", RESULTS_WEBKIT_URL,
    ]
    commandExtra = ['--treat-failing-as-flaky=0.7,10,20', '--max-timeout', '800']
    failedTestsFormatString = "%d JSC test%s failed"
    logfiles = {"json": jsonFileName}

    def __init__(self, *args, **kwargs):
        kwargs['logEnviron'] = False
        kwargs['timeout'] = 20 * 60
        if 'sigtermTime' not in kwargs:
            kwargs['sigtermTime'] = 10
        super().__init__(*args, **kwargs)

    def run(self):
        self.env[RESULTS_SERVER_API_KEY] = os.getenv(RESULTS_SERVER_API_KEY)
        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)
        self.failedTestCount = 0

        platform = self.getProperty('platform')
        architecture = self.getProperty("architecture")
        # Ask run-jsc-stress-tests to report flaky (including to the resultsdb)
        # but do not fail the whole run if the pass rate of the failing tests is
        # high enough.
        self.command += self.commandExtra

        if self.getProperty('architecture') in ["armv7"]:
            self.command = ["linux32"] + self.command

        # Currently run-javascriptcore-test doesn't support run javascript core test binaries list below remotely
        if architecture in ['aarch64']:
            self.command += ['--no-testmasm', '--no-testair', '--no-testb3', '--no-testdfg', '--no-testapi']
        # Linux bots have currently problems with JSC tests that try to use large amounts of memory.
        # Check: https://bugs.webkit.org/show_bug.cgi?id=175140
        if platform in ('gtk', 'wpe', 'jsc-only'):
            self.command += ['--memory-limited', '--verbose']
        # Windows port uses the Windows command prompt, not Cygwin.
        elif platform == 'win':
            self.command += ['--test-writer=ruby']

        self.appendCustomBuildFlags(platform, self.getProperty('fullPlatform'))
        self.command = self.shell_command(' '.join(quote(str(c)) for c in self.command) + ' 2>&1 | python3 Tools/Scripts/filter-test-logs jsc')

        steps_to_add = [
            GenerateS3URL(
                f"{self.getProperty('fullPlatform')}-{self.getProperty('archForUpload')}-{self.getProperty('configuration')}-{self.name}",
                extension='txt',
                content_type='text/plain',
                additions=f'{self.build.number}',
            ), UploadFileToS3(
                'logs.txt',
                links={self.name: 'Full logs'},
                content_type='text/plain',
            )
        ]
        self.build.addStepsAfterCurrentStep(steps_to_add)

        return super().run()

    def countFailures(self):
        logText = self.log_observer.getStdout()
        count = 0

        match = re.search(r'^Results for JSC stress tests:\r?\n\s+(\d+) failure', logText, re.MULTILINE)
        if match:
            count += int(match.group(1))

        match = re.search(r'Results for JSC test binaries:\r?\n\s+(\d+) failure', logText, re.MULTILINE)
        if match:
            count += int(match.group(1))

        match = re.search(r'^Results for Mozilla tests:\r?\n\s+(\d+) regression', logText, re.MULTILINE)
        if match:
            count += int(match.group(1))

        return count

    def evaluateCommand(self, cmd):
        self.failedTestCount = self.countFailures()
        self.failedTestPluralSuffix = "" if self.failedTestCount == 1 else "s"

        return super().evaluateCommand(cmd)


class RunTest262Tests(TestWithFailureCount, CustomFlagsMixin, ShellMixin):
    name = "test262-test"
    description = ["test262-tests running"]
    descriptionDone = ["test262-tests"]
    failedTestsFormatString = "%d Test262 test%s failed"
    command = ["Tools/Scripts/test262-runner", "--verbose", WithProperties("--%(configuration)s")]
    test_summary_re = re.compile(r'^\! NEW FAIL')

    def __init__(self, *args, **kwargs):
        kwargs['timeout'] = 60 * 60
        super().__init__(*args, **kwargs)

    def run(self):
        self.appendCustomBuildFlags(self.getProperty('platform'), self.getProperty('fullPlatform'))
        filter_command = ' '.join(self.command) + ' 2>&1 | python3 Tools/Scripts/filter-test-logs test262'
        self.command = self.shell_command(filter_command)

        self.log_observer = ParseByLineLogObserver(self.parseOutputLine)
        self.addLogObserver('stdio', self.log_observer)
        self.failedTestCount = 0

        steps_to_add = [
            GenerateS3URL(
                f"{self.getProperty('fullPlatform')}-{self.getProperty('archForUpload')}-{self.getProperty('configuration')}-{self.name}",
                extension='txt',
                content_type='text/plain',
                additions=f'{self.build.number}',
            ), UploadFileToS3(
                'logs.txt',
                links={self.name: 'Full logs'},
                content_type='text/plain',
            )
        ]
        self.build.addStepsAfterCurrentStep(steps_to_add)

        return super().run()

    def parseOutputLine(self, line):
        match = self.test_summary_re.match(line)
        if match:
            self.failedTestCount += 1

    def countFailures(self):
        return self.failedTestCount


class RunWebKitTests(shell.Test, CustomFlagsMixin, ShellMixin):
    DO_REPORT = True
    name = "layout-test"
    description = ["layout-tests running"]
    descriptionDone = ["layout-tests"]
    summaryPrefix = "Layout Tests"
    resultDirectory = "layout-test-results"
    command = ["python3", "Tools/Scripts/run-webkit-tests",
               "--no-build",
               "--no-show-results",
               "--no-new-test-results",
               "--clobber-old-results",
               "--builder-name", WithProperties("%(buildername)s"),
               "--build-number", WithProperties("%(buildnumber)s"),
               "--buildbot-worker", WithProperties("%(workername)s"),
               "--buildbot-master", DNS_NAME,
               "--exit-after-n-crashes-or-timeouts", "50",
               "--exit-after-n-failures", "500",
               WithProperties("--%(configuration)s")]

    # FIXME: This will break if run-webkit-tests changes its default log formatter.
    nrwt_log_message_regexp = re.compile(r'\d{2}:\d{2}:\d{2}(\.\d+)?\s+\d+\s+(?P<message>.*)')
    expressions = [
        ('flakes', re.compile(r'Unexpected flakiness.+\((\d+)\)')),
        ('new passes', re.compile(r'Expected to .+, but passed:\s+\((\d+)\)')),
        ('missing results', re.compile(r'Regressions: Unexpected missing results\s+\((\d+)\)')),
        ('failures', re.compile(r'Regressions: Unexpected.+\((\d+)\)')),
    ]
    singularNames = {
        'flakes': 'flake',
        'new passes': 'new pass',
        'missing results': 'missing result',
        'failures': 'failure',
    }
    warningResultNames = ['flakes', 'new passes', 'missing results']
    cancelled_due_to_huge_logs = False
    failed_results_upload = False
    line_count = 0

    def __init__(self, *args, **kwargs):
        kwargs['logEnviron'] = False
        kwargs['timeout'] = 3 * 60 * 60
        super().__init__(*args, **kwargs)

    def run(self):
        self.env[RESULTS_SERVER_API_KEY] = os.getenv(RESULTS_SERVER_API_KEY)
        self.log_observer = ParseByLineLogObserver(self.parseOutputLine)
        self.addLogObserver('stdio', self.log_observer)
        self.incorrectLayoutLines = []
        self.testFailures = {}
        self.failed_results_upload = False

        platform = self.getProperty('platform')
        self.appendCustomTestingFlags(platform, self.getProperty('device_model'))
        additionalArguments = self.getProperty('additionalArguments')

        if self.DO_REPORT:
            self.command += ["--report", RESULTS_WEBKIT_URL]
        self.command += ["--results-directory", self.resultDirectory]
        self.command += ['--debug-rwt-logging']

        if platform in ['gtk', 'wpe']:
            self.command += ['--enable-core-dumps-nolimit']

        if additionalArguments:
            self.command += additionalArguments

        # Up the timeout limit for site isolation queues to 300
        # FIXME: We should remove the need for these timeouts altogether. (webkit.org/b/303404)
        if additionalArguments and '--site-isolation-enabled-by-default' in additionalArguments:
            idx = self.command.index('--exit-after-n-crashes-or-timeouts')
            self.command[idx + 1] = '300'

        filter_command = ' '.join(self.command) + ' 2>&1 | python3 Tools/Scripts/filter-test-logs layout'
        self.command = self.shell_command(filter_command)
        return super().run()

    def _strip_python_logging_prefix(self, line):
        match_object = self.nrwt_log_message_regexp.match(line)
        if match_object:
            return match_object.group('message')
        return line

    def parseOutputLine(self, line):
        self.line_count += 1
        if self.line_count == THRESHOLD_FOR_EXCESSIVE_LOGS:
            self.handleExcessiveLogging()
            return

        if r'Exiting early' in line or r'leaks found' in line:
            self.incorrectLayoutLines.append(self._strip_python_logging_prefix(line))
            return

        if FAILED_RESULTS_UPLOAD_MESSAGE in line:
            self.failed_results_upload = True
            return

        for name, expression in self.expressions:
            match = expression.search(line)
            if match:
                self.testFailures[name] = self.testFailures.get(name, 0) + int(match.group(1))

    def processTestFailures(self):
        for name, result in self.testFailures.items():
            self.incorrectLayoutLines.append(f'{result} {self.singularNames[name] if result == 1 else name}')
        if self.failed_results_upload:
            self.incorrectLayoutLines.append('results upload failed')

    def evaluateCommand(self, cmd):
        self.processTestFailures()
        result = SUCCESS

        steps_to_add = [
            GenerateS3URL(
                f"{self.getProperty('fullPlatform')}-{self.getProperty('archForUpload')}-{self.getProperty('configuration')}-{self.name}",
                additions=f"{self.build.number}{'-wk1' if self.getProperty('use-dump-render-tree', False) else ''}",
                extension='txt',
                content_type='text/plain',
            ), UploadFileToS3(
                'logs.txt',
                links={self.name: 'Full logs'},
                content_type='text/plain',
            )
        ]
        self.build.addStepsAfterCurrentStep(steps_to_add)

        if self.incorrectLayoutLines:
            if len(self.incorrectLayoutLines) == 1:
                line = self.incorrectLayoutLines[0]
                if line.find('were new') >= 0 or line.find('was new') >= 0 or line.find(' leak') >= 0:
                    return WARNINGS

            if len(self.incorrectLayoutLines) > len(self.testFailures):
                return FAILURE
            for name in self.testFailures:
                if name not in self.warningResultNames:
                    return FAILURE
            result = WARNINGS

        # Return code from Tools/Scripts/layout_tests/run_webkit_tests.py.
        # This means that an exception was raised when running run-webkit-tests and
        # was never handled.
        if cmd.rc == 254:
            return EXCEPTION
        if cmd.rc != 0:
            return FAILURE

        return result

    def getResultSummary(self):
        if self.cancelled_due_to_huge_logs:
            return {'step': MSG_FOR_EXCESSIVE_LOGS, 'build': MSG_FOR_EXCESSIVE_LOGS}
        if self.results != SUCCESS and self.incorrectLayoutLines:
            return {'step': f"{self.summaryPrefix}: {' '.join(self.incorrectLayoutLines)}"}
        return super().getResultSummary()

    def handleExcessiveLogging(self):
        build_url = f'{self.master.config.buildbotURL}#/builders/{self.build._builderid}/builds/{self.build.number}'
        print(f'\n{MSG_FOR_EXCESSIVE_LOGS}, {build_url}\n')
        self.cancelled_due_to_huge_logs = True
        self.build.stopBuild(reason=MSG_FOR_EXCESSIVE_LOGS, results=FAILURE)
        self.build.buildFinished([MSG_FOR_EXCESSIVE_LOGS], FAILURE)


class RunDashboardTests(RunWebKitTests):
    DO_REPORT = False
    name = "dashboard-tests"
    description = ["dashboard-tests running"]
    descriptionDone = ["dashboard-tests"]
    summaryPrefix = "Dashboard Tests"
    resultDirectory = os.path.join(RunWebKitTests.resultDirectory, "dashboard-layout-test-results")

    def run(self):
        self.command += ["--no-http-servers", "--layout-tests-directory", "Tools/CISupport/build-webkit-org/public_html/dashboard/Scripts/tests"]
        return super().run()


class RunWorldLeaksTests(RunWebKitTests):
    DO_REPORT = False
    name = "world-leaks-tests"
    description = ["world-leaks-tests running"]
    descriptionDone = ["world-leaks-tests"]
    summaryPrefix = "World Leaks Tests"
    resultDirectory = os.path.join(RunWebKitTests.resultDirectory, "world-leaks-layout-test-results")
    command = ["python3", "Tools/Scripts/run-webkit-tests",
               "--no-build",
               "--no-show-results",
               "--no-new-test-results",
               "--clobber-old-results",
               "--exit-after-n-crashes-or-timeouts", "50",
               "--exit-after-n-failures", "500",
               WithProperties("--%(configuration)s")]

    def run(self):
        self.command += ["--world-leaks"]
        return super().run()


class RunAPITests(TestWithFailureCount, CustomFlagsMixin, ShellMixin):
    name = "run-api-tests"
    VALID_ADDITIONAL_ARGUMENTS_LIST = ["--remote-layer-tree", "--use-gpu-process", "--child-processes", "--site-isolation-enabled-by-default", "--wpe-legacy-api"]
    description = ["api tests running"]
    descriptionDone = ["api-tests"]
    jsonFileName = "api_test_results.json"
    logfiles = {"json": jsonFileName}
    command = [
        "python3",
        "Tools/Scripts/run-api-tests",
        "--timestamps",
        "--no-build",
        f"--json-output={jsonFileName}",
        WithProperties("--%(configuration)s"),
        "--verbose",
        "--buildbot-master", DNS_NAME,
        "--builder-name", WithProperties("%(buildername)s"),
        "--build-number", WithProperties("%(buildnumber)s"),
        "--buildbot-worker", WithProperties("%(workername)s"),
        "--report", RESULTS_WEBKIT_URL,
    ]
    failedTestsFormatString = "%d api test%s failed or timed out"
    test_summary_re = re.compile(r'Ran (?P<ran>\d+) tests of (?P<total>\d+) with (?P<passed>\d+) successful(?: \((?P<expected>\d+) expected failures?\))?')
    cancelled_due_to_huge_logs = False
    line_count = 0

    def __init__(self, *args, **kwargs):
        kwargs['logEnviron'] = False
        kwargs['timeout'] = 20 * 60
        super().__init__(*args, **kwargs)

    def _is_valid_additional_argument(self, argument):
        """Check if the argument is valid, supporting both exact matches and patterns."""
        if argument in self.VALID_ADDITIONAL_ARGUMENTS_LIST:
            return True
        if '=' in argument:
            try:
                value = argument.split('=', 1)[1]
                int(value)
                return True
            except (IndexError, ValueError):
                return False
        return False

    def run(self):
        self.env[RESULTS_SERVER_API_KEY] = os.getenv(RESULTS_SERVER_API_KEY)
        self.log_observer = ParseByLineLogObserver(self.parseOutputLine)
        self.addLogObserver('stdio', self.log_observer)
        self.failedTestCount = 0
        platform = self.getProperty('platform')
        if platform in ['gtk', 'wpe']:
            self.command = ['python3', f'Tools/Scripts/run-{platform}-tests',
                            f'--{self.getProperty("configuration")}',
                            f'--json-output={self.jsonFileName}',
                            f'--buildbot-master={DNS_NAME}',
                            f'--builder-name={self.getProperty("buildername")}',
                            f'--build-number={self.getProperty("buildnumber")}',
                            f'--buildbot-worker={self.getProperty("workername")}',
                            f'--report={RESULTS_WEBKIT_URL}',
                            ]
        else:
            self.appendCustomTestingFlags(platform, self.getProperty('device_model'))
        additionalArguments = self.getProperty("additionalArguments")
        for additionalArgument in additionalArguments or []:
            if self._is_valid_additional_argument(additionalArgument):
                self.command += [additionalArgument]
        self.command = self.shell_command(' '.join(self.command) + ' 2>&1 | python3 Tools/Scripts/filter-test-logs api')

        rc = super().run()

        self.build.addStepsAfterCurrentStep([
            GenerateS3URL(
                f"{self.getProperty('fullPlatform')}-{self.getProperty('archForUpload')}-{self.getProperty('configuration')}-{self.name}",
                extension='txt',
                additions=f'{self.build.number}',
                content_type='text/plain',
            ), UploadFileToS3(
                'logs.txt',
                links={self.name: 'Full logs'},
                content_type='text/plain',
            )
        ])
        return rc

    def countFailures(self):
        return self.failedTestCount

    def parseOutputLine(self, line):
        self.line_count += 1
        if self.line_count == THRESHOLD_FOR_EXCESSIVE_LOGS:
            self.handleExcessiveLogging()
            return

        match = self.test_summary_re.match(line)
        if match:
            expected = int(match.group('expected')) if match.group('expected') else 0
            self.failedTestCount = int(match.group('ran')) - int(match.group('passed')) - expected

    def handleExcessiveLogging(self):
        build_url = f'{self.master.config.buildbotURL}#/builders/{self.build._builderid}/builds/{self.build.number}'
        print(f'\n{MSG_FOR_EXCESSIVE_LOGS}, {build_url}\n')
        self.cancelled_due_to_huge_logs = True
        self.build.stopBuild(reason=MSG_FOR_EXCESSIVE_LOGS, results=FAILURE)
        self.build.buildFinished([MSG_FOR_EXCESSIVE_LOGS], FAILURE)

    def getResultSummary(self):
        if self.cancelled_due_to_huge_logs:
            return {'step': MSG_FOR_EXCESSIVE_LOGS, 'build': MSG_FOR_EXCESSIVE_LOGS}
        return super().getResultSummary()


class RunPythonTests(TestWithFailureCount):
    test_summary_re = re.compile(r'^FAILED \((?P<counts>[^)]+)\)')  # e.g.: FAILED (failures=2, errors=1)

    def run(self):
        self.log_observer = ParseByLineLogObserver(self.parseOutputLine)
        self.addLogObserver('stdio', self.log_observer)
        self.failedTestCount = 0
        platform = self.getProperty('platform')
        # Python tests are flaky on the GTK builders, running them serially
        # helps and does not significantly prolong the cycle time.
        if platform == 'gtk':
            self.command += ['--child-processes', '1']
        return super().run()

    def parseOutputLine(self, line):
        match = self.test_summary_re.match(line)
        if match:
            self.failedTestCount = sum(int(component.split('=')[1]) for component in match.group('counts').split(', '))

    def countFailures(self):
        return self.failedTestCount


class RunWebKitPyTests(RunPythonTests):
    name = "webkitpy-test"
    description = ["python-tests running"]
    descriptionDone = ["python-tests"]
    command = [
        "python3",
        "Tools/Scripts/test-webkitpy",
        "--verbose",
        "--buildbot-master", DNS_NAME,
        "--builder-name", WithProperties("%(buildername)s"),
        "--build-number", WithProperties("%(buildnumber)s"),
        "--buildbot-worker", WithProperties("%(workername)s"),
        "--report", RESULTS_WEBKIT_URL,
    ]
    failedTestsFormatString = "%d python test%s failed"

    def __init__(self, *args, **kwargs):
        kwargs['logEnviron'] = False
        RunPythonTests.__init__(self, *args, **kwargs)

    def run(self):
        self.env[RESULTS_SERVER_API_KEY] = os.getenv(RESULTS_SERVER_API_KEY)
        return super().run()


class RunLLDBWebKitTests(RunPythonTests):
    name = "lldb-webkit-test"
    description = ["lldb-webkit-tests running"]
    descriptionDone = ["lldb-webkit-tests"]
    command = [
        "python3",
        "Tools/Scripts/test-lldb-webkit",
        "--verbose",
        "--no-build",
        WithProperties("--%(configuration)s"),
    ]
    failedTestsFormatString = "%d lldb test%s failed"


class RunPerlTests(TestWithFailureCount):
    name = "webkitperl-test"
    description = ["perl-tests running"]
    descriptionDone = ["perl-tests"]
    command = ["perl", "Tools/Scripts/test-webkitperl"]
    failedTestsFormatString = "%d perl test%s failed"
    test_summary_re = re.compile(r'^Failed \d+/\d+ test programs\. (?P<count>\d+)/\d+ subtests failed\.')  # e.g.: Failed 2/19 test programs. 5/363 subtests failed.

    def run(self):
        self.log_observer = ParseByLineLogObserver(self.parseOutputLine)
        self.addLogObserver('stdio', self.log_observer)
        self.failedTestCount = 0
        return super().run()

    def parseOutputLine(self, line):
        match = self.test_summary_re.match(line)
        if match:
            self.failedTestCount = int(match.group('count'))

    def countFailures(self):
        return self.failedTestCount


class RunLLINTCLoopTests(TestWithFailureCount):
    name = "webkit-jsc-cloop-test"
    description = ["cloop-tests running"]
    descriptionDone = ["cloop-tests"]
    jsonFileName = "jsc_cloop.json"
    command = [
        "perl", "Tools/Scripts/run-javascriptcore-tests",
        "--no-build", "--cloop",
        "--no-jsc-stress", "--no-fail-fast",
        f"--json-output={jsonFileName}",
        WithProperties("--%(configuration)s"),
        "--builder-name", WithProperties("%(buildername)s"),
        "--build-number", WithProperties("%(buildnumber)s"),
        "--buildbot-worker", WithProperties("%(workername)s"),
        "--buildbot-master", DNS_NAME,
        "--report", RESULTS_WEBKIT_URL,
    ]
    failedTestsFormatString = "%d regression%s found."
    logfiles = {"json": jsonFileName}
    test_summary_re = re.compile(r'\s*(?P<count>\d+) regressions? found.')  # e.g.: 2 regressions found.

    def __init__(self, *args, **kwargs):
        kwargs['logEnviron'] = False
        super().__init__(*args, **kwargs)

    def run(self):
        self.env[RESULTS_SERVER_API_KEY] = os.getenv(RESULTS_SERVER_API_KEY)
        self.log_observer = ParseByLineLogObserver(self.parseOutputLine)
        self.addLogObserver('stdio', self.log_observer)
        self.failedTestCount = 0
        return super().run()

    def parseOutputLine(self, line):
        match = self.test_summary_re.match(line)
        if match:
            self.failedTestCount = int(match.group('count'))

    def countFailures(self):
        return self.failedTestCount


class Run32bitJSCTests(TestWithFailureCount):
    name = "webkit-32bit-jsc-test"
    description = ["32bit-jsc-tests running"]
    descriptionDone = ["32bit-jsc-tests"]
    jsonFileName = "jsc_32bit.json"
    command = [
        "perl", "Tools/Scripts/run-javascriptcore-tests",
        "--32-bit", "--no-build",
        "--no-fail-fast", "--no-jit", "--no-testair", "--no-testb3", "--no-testmasm",
        f"--json-output={jsonFileName}",
        WithProperties("--%(configuration)s"),
        "--builder-name", WithProperties("%(buildername)s"),
        "--build-number", WithProperties("%(buildnumber)s"),
        "--buildbot-worker", WithProperties("%(workername)s"),
        "--buildbot-master", DNS_NAME,
        "--report", RESULTS_WEBKIT_URL,
    ]
    failedTestsFormatString = "%d regression%s found."
    logfiles = {"json": jsonFileName}
    test_summary_re = re.compile(r'\s*(?P<count>\d+) failures? found.')  # e.g.: 2 failures found.

    def __init__(self, *args, **kwargs):
        kwargs['logEnviron'] = False
        super().__init__(*args, **kwargs)

    def run(self):
        self.env[RESULTS_SERVER_API_KEY] = os.getenv(RESULTS_SERVER_API_KEY)
        self.log_observer = ParseByLineLogObserver(self.parseOutputLine)
        self.addLogObserver('stdio', self.log_observer)
        self.failedTestCount = 0
        return super().run()

    def parseOutputLine(self, line):
        match = self.test_summary_re.match(line)
        if match:
            self.failedTestCount = int(match.group('count'))

    def countFailures(self):
        return self.failedTestCount


class RunBindingsTests(shell.Test):
    name = "bindings-generation-tests"
    logEnviron = False
    description = ["bindings-tests running"]
    descriptionDone = ["bindings-tests"]
    command = ["python3", "Tools/Scripts/run-bindings-tests"]


class RunBuiltinsTests(shell.Test):
    name = "builtins-generator-tests"
    logEnviron = False
    description = ["builtins-generator-tests running"]
    descriptionDone = ["builtins-generator-tests"]
    command = ["python3", "Tools/Scripts/run-builtins-generator-tests"]


class RunMVTTests(shell.Test):
    command = ["Tools/Scripts/run-mvt-tests", WithProperties("--%(configuration)s"), WithProperties("--%(fullPlatform)s")]
    name = "MVT-tests"
    logEnviron = False
    description = ["MVT tests running"]
    descriptionDone = ["MVT tests"]

    def evaluateCommand(self, cmd):
        self.totalUnexpectedFailures = cmd.rc
        if self.totalUnexpectedFailures != 0:
            self.commandFailed = True
            return FAILURE
        return SUCCESS

    def getResultSummary(self):
        if self.results != SUCCESS and self.totalUnexpectedFailures > 0:
            s = "s" if self.totalUnexpectedFailures > 1 else ""
            return {'step': f"MVT Tests: {self.totalUnexpectedFailures} unexpected failure{s}"}
        return super().getResultSummary()


class RunWebDriverTests(shell.Test, CustomFlagsMixin, ShellMixin):
    name = "webdriver-test"
    description = ["webdriver-tests running"]
    descriptionDone = ["webdriver-tests"]
    jsonFileName = "webdriver_tests.json"
    command = [
        "python3",
        "Tools/Scripts/run-webdriver-tests",
        "--verbose",
        f"--json-output={jsonFileName}",
        WithProperties("--%(configuration)s"),
        "--buildbot-master", DNS_NAME,
        "--builder-name", WithProperties("%(buildername)s"),
        "--build-number", WithProperties("%(buildnumber)s"),
        "--buildbot-worker", WithProperties("%(workername)s"),
        "--report", RESULTS_WEBKIT_URL,
    ]
    logfiles = {"json": jsonFileName}

    def __init__(self, **kwargs):
        # Logging the environment would expose RESULTS_SERVER_API_KEY.
        kwargs['logEnviron'] = False
        kwargs['timeout'] = 90 * 60
        kwargs['maxTime'] = 3 * 60 * 60
        kwargs['sigtermTime'] = 30
        super().__init__(**kwargs)

    @defer.inlineCallbacks
    def run(self):
        self.env[RESULTS_SERVER_API_KEY] = os.getenv(RESULTS_SERVER_API_KEY)
        additionalArguments = self.getProperty('additionalArguments')
        if additionalArguments:
            self.command += additionalArguments

        self.appendCustomBuildFlags(self.getProperty('platform'), self.getProperty('fullPlatform'))
        self.command = self.shell_command(' '.join(self.command) + ' 2>&1 | python3 Tools/Scripts/filter-test-logs webdriver')

        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)

        rc = yield super().run()

        logText = self.log_observer.getStdout()

        self.failuresCount = 0
        self.timeoutCount = 0
        self.newPassesCount = 0
        self.flakesCount = 0
        foundFailures = re.findall(r"Unexpected failures \((\d+)\)", logText, re.MULTILINE)
        if foundFailures:
            self.failuresCount = int(foundFailures[0])
        foundTimeouts = re.findall(r"Unexpected timeouts \((\d+)\)", logText, re.MULTILINE)
        if foundTimeouts:
            self.timeoutCount = int(foundTimeouts[0])
        foundNewPasses = re.findall(r"Expected to .+, but passed \((\d+)\)", logText, re.MULTILINE)
        if foundNewPasses:
            self.newPassesCount = int(foundNewPasses[0])
        foundFlakes = re.findall(r"Unexpected flakiness \((\d+)\)", logText, re.MULTILINE)
        if foundFlakes:
            self.flakesCount = int(foundFlakes[0])
        self.failedResultsUpload = FAILED_RESULTS_UPLOAD_MESSAGE in logText

        steps_to_add = [
            GenerateS3URL(
                f"{self.getProperty('fullPlatform')}-{self.getProperty('archForUpload')}-{self.getProperty('configuration')}-{self.name}",
                additions=f'{self.build.number}',
                extension='txt',
                content_type='text/plain',
            ), UploadFileToS3(
                'logs.txt',
                links={self.name: 'Full logs'},
                content_type='text/plain',
            )
        ]
        self.build.addStepsAfterCurrentStep(steps_to_add)

        if rc != 0:
            defer.returnValue(FAILURE)
        elif self.failuresCount:
            defer.returnValue(FAILURE)
        elif self.newPassesCount or self.flakesCount:
            defer.returnValue(WARNINGS)
        else:
            defer.returnValue(SUCCESS)

    def getResultSummary(self):
        if self.results != SUCCESS:
            summaries = []
            summary = None
            shouldReportBuild = False
            if self.failuresCount:
                suffix = "" if self.failuresCount == 1 else "s"
                summaries.append(f"{self.failuresCount} failure{suffix}")
                shouldReportBuild = True
            if self.timeoutCount:
                suffix = "" if self.timeoutCount == 1 else "s"
                summaries.append(f"{self.timeoutCount} timeout{suffix}")
                shouldReportBuild = True
            if self.newPassesCount:
                suffix = "" if self.newPassesCount == 1 else "es"
                summaries.append(f"{self.newPassesCount} new pass{suffix}")
            if self.flakesCount:
                suffix = "" if self.flakesCount == 1 else "s"
                summaries.append(f"{self.flakesCount} flake{suffix}")
            if self.failedResultsUpload:
                summaries.append('results upload failed')

            if len(summaries) >= 2:
                last = summaries.pop()
                summary = ', '.join(summaries) + ' and ' + last
            elif summaries:
                summary = summaries[0]

            if summary:
                summary = f'WebDriver Tests: {summary}'
                result = {'step': summary}
                if shouldReportBuild:
                    result['build'] = summary

                return result
        return super().getResultSummary()


class RunWebKit1Tests(RunWebKitTests):
    summaryPrefix = "WebKit1 Layout Tests"

    def run(self):
        self.command += ["--dump-render-tree"]
        self.setProperty('use-dump-render-tree', True)
        return super().run()


class RunWebKit1LeakTests(RunWebKit1Tests):
    want_stdout = False
    want_stderr = False
    warnOnWarnings = True
    summaryPrefix = "WebKit1 Leak Tests"

    def run(self):
        self.command += ["--leaks", "--result-report-flavor", "Leaks"]
        return super().run()


class RunAndUploadPerfTests(shell.Test):
    name = "perf-test"
    logEnviron = False
    description = ["perf-tests running"]
    descriptionDone = ["perf-tests"]
    command = ["python3", "Tools/Scripts/run-perf-tests",
               "--output-json-path", "perf-test-results.json",
               "--worker-config-json-path", "../../perf-test-config.json",
               "--no-show-results",
               "--reset-results",
               "--test-results-server", "perf.webkit.org",
               "--builder-name", WithProperties("%(buildername)s"),
               "--build-number", WithProperties("%(buildnumber)s"),
               "--platform", WithProperties("%(fullPlatform)s"),
               "--no-build",
               WithProperties("--%(configuration)s")]

    def run(self):
        additionalArguments = self.getProperty("additionalArguments")
        platform = self.getProperty('platform')
        if platform in ['gtk', 'wpe']:
            self.command += ['--display-server=wayland']
        if additionalArguments:
            self.command += additionalArguments
        return super().run()

    def getText(self, cmd, results):
        return self.getText2(cmd, results)

    def getText2(self, cmd, results):
        if results != SUCCESS:
            if cmd.rc == -1 & 0xff:
                return ["build not up to date"]
            elif cmd.rc == -2 & 0xff:
                return ["worker config JSON error"]
            elif cmd.rc == -3 & 0xff:
                return ["output JSON merge error"]
            elif cmd.rc == -4 & 0xff:
                return ["upload error"]
            elif cmd.rc == -5 & 0xff:
                return ["system dependency error"]
            elif cmd.rc == -1:
                return ["timeout"]
            else:
                return ["%d perf tests failed" % cmd.rc]

        return [self.name]


class RunBenchmarkTests(shell.Test):
    name = "benchmark-test"
    logEnviron = False
    description = ["benchmark tests running"]
    descriptionDone = ["benchmark tests"]
    command = ["python3", "Tools/Scripts/browserperfdash-benchmark", "--plans-from-config",
               "--config-file", "../../browserperfdash-benchmark-config.txt",
               "--browser-version", WithProperties("%(archive_revision)s"),
               "--timestamp-from-repo", "."]

    def __init__(self, *args, **kwargs):
        kwargs['timeout'] = 2000
        super().__init__(*args, **kwargs)

    def run(self):
        self.command += ['--build-log-url', f'{self.master.config.buildbotURL}#/builders/{self.build._builderid}/builds/{self.build.number}']
        return super().run()

    def evaluateCommand(self, cmd):
        self.totalUnexpectedFailures = cmd.rc
        if self.totalUnexpectedFailures != 0:
            self.commandFailed = True
            return FAILURE
        return SUCCESS

    def getResultSummary(self):
        if self.results != SUCCESS and self.totalUnexpectedFailures > 0:
            s = "s" if self.totalUnexpectedFailures > 1 else ""
            return {'step': f"Benchmark Tests: {self.totalUnexpectedFailures} unexpected failure{s}"}
        return super().getResultSummary()


class ArchiveTestResults(shell.ShellCommand):
    command = ["python3", "Tools/CISupport/test-result-archive",
               WithProperties("--platform=%(platform)s"), WithProperties("--%(configuration)s"), "archive"]
    name = "archive-test-results"
    logEnviron = False
    description = ["archiving test results"]
    descriptionDone = ["archived test results"]
    haltOnFailure = True


class UploadTestResults(transfer.FileUpload):
    workersrc = "layout-test-results.zip"
    masterdest = WithProperties("public_html/results/%(buildername)s/%(archive_revision)s (%(buildnumber)s).zip")

    def __init__(self, **kwargs):
        kwargs['workersrc'] = self.workersrc
        kwargs['masterdest'] = self.masterdest
        kwargs['mode'] = 0o644
        kwargs['blocksize'] = 1024 * 256
        transfer.FileUpload.__init__(self, **kwargs)


class UploadFileToS3(shell.ShellCommand):
    name = 'upload-file-to-s3'
    descriptionDone = name
    haltOnFailure = True
    flunkOnFailure = True
    MAX_ATTEMPTS = 3

    def __init__(self, file, links=None, content_type=None, attempt=1, **kwargs):
        super().__init__(timeout=31 * 60, logEnviron=False, **kwargs)
        self.file = file
        self.links = links or dict()
        self.content_type = content_type
        self.attempt = attempt
        self.retrying = False

    def getLastBuildStepByName(self, name):
        for step in reversed(self.build.executedSteps):
            if name in step.name:
                return step
        return None

    @defer.inlineCallbacks
    def run(self):
        s3url = self.build.s3url
        if not s3url:
            rc = FAILURE
            yield self._addToLog('stdio', f'Failed to get s3url: {s3url}')
            return defer.returnValue(rc)

        self.env = dict(UPLOAD_URL=s3url)

        self.command = [
            'python3', 'Tools/Scripts/upload-file-to-url',
            '--filename', self.file,
        ]
        if self.content_type:
            self.command += ['--content-type', self.content_type]

        rc = yield super().run()

        if rc in [SUCCESS, WARNINGS] and getattr(self.build, 's3_archives', None):
            for step_name, message in self.links.items():
                step = self.getLastBuildStepByName(step_name)
                if not step:
                    continue
                step.addURL(message, self.build.s3_archives[-1])

        if rc == FAILURE and self.attempt < self.MAX_ATTEMPTS:
            generate_step = self.getLastBuildStepByName(GenerateS3URL.name)
            if generate_step:
                # The presigned URL can expire mid-upload, so each attempt needs a freshly generated one.
                self.build.addStepsAfterCurrentStep([
                    GenerateS3URL(
                        generate_step.identifier,
                        extension=generate_step.extension,
                        additions=generate_step.additions,
                        content_type=generate_step.content_type,
                        minified=generate_step.minified,
                    ), UploadFileToS3(
                        self.file,
                        links=self.links,
                        content_type=self.content_type,
                        attempt=self.attempt + 1,
                    )
                ])
                self.retrying = True
                rc = WARNINGS

        return defer.returnValue(rc)

    def doStepIf(self, step):
        return CURRENT_HOSTNAME in BUILD_WEBKIT_HOSTNAMES + TESTING_ENVIRONMENT_HOSTNAMES

    def getResultSummary(self):
        file = f"{self.file} ({', '.join(self.links)})" if self.links else self.file
        if self.retrying:
            return {'step': f'Failed to upload {file} to S3 (attempt {self.attempt} of {self.MAX_ATTEMPTS}), retrying'}
        if self.results == FAILURE:
            return {'step': f'Failed to upload {file} to S3. Please inform an admin.'}
        if self.results == SKIPPED:
            return {'step': 'Skipped upload to S3'}
        if self.results in [SUCCESS, WARNINGS]:
            return {'step': f'Uploaded {self.file} to S3'}
        return super().getResultSummary()


class GenerateS3URL(buildstep.BuildStep, AddToLogMixin):
    name = 'generate-s3-url'
    descriptionDone = ['Generated S3 URL']
    haltOnFailure = False
    flunkOnFailure = False

    def __init__(self, identifier, extension='zip', content_type=None, minified=False, additions=None, **kwargs):
        super().__init__(**kwargs)
        self.identifier = identifier
        self.extension = extension
        self.content_type = content_type
        self.minified = minified
        self.additions = additions

    @defer.inlineCallbacks
    def run(self):
        self.build.s3url = ''
        if not getattr(self.build, 's3_archives', None):
            self.build.s3_archives = []

        archive_revision = self.getProperty('archive_revision')
        bucket = S3_BUCKET_MINIFIED if self.minified else S3_BUCKET
        try:
            url = generate_s3_url.generateS3URL(
                bucket, self.identifier, archive_revision,
                additions=self.additions,
                extension=self.extension,
                content_type=self.content_type,
            )
        except Exception as e:
            yield self._addToLog('stdio', f'Failed to generate S3 URL: {type(e).__name__}\n')
            return defer.returnValue(FAILURE)

        self.build.s3url = url
        self.build.s3_archives.append(S3URL + f"{bucket}/{self.identifier}/{archive_revision}{f'-{self.additions}' if self.additions else ''}.{self.extension}")
        return defer.returnValue(SUCCESS)

    def hideStepIf(self, results, step):
        return results == SUCCESS

    def doStepIf(self, step):
        return CURRENT_HOSTNAME in BUILD_WEBKIT_HOSTNAMES + TESTING_ENVIRONMENT_HOSTNAMES

    def getResultSummary(self):
        if self.results == FAILURE:
            return {'step': 'Failed to generate S3 URL'}
        return super().getResultSummary()


class ArchiveStaticAnalyzerResults(shell.ShellCommand):
    command = ["Tools/Scripts/generate-static-analysis-archive", "--id-string", WithProperties("Build #%(buildnumber)s"),
               "--output-root", SCAN_BUILD_OUTPUT_DIR, "--destination", "/tmp/static-analysis.zip"]
    name = "archive-static-analyzer-results"
    logEnviron = False
    description = ["archiving static analyzer results"]
    descriptionDone = ["archived static analyzer results"]
    haltOnFailure = True


class UploadStaticAnalyzerResults(UploadTestResults):
    name = "upload-static-analyzer-results"
    workersrc = "/tmp/static-analysis.zip"
    haltOnFailure = True


class ScanBuild(steps.ShellSequence, ShellMixin):
    name = "scan-build"
    logEnviron = False
    description = ["scanning with static analyzer"]
    descriptionDone = ["scanned with static analyzer"]
    flunkOnFailure = True
    analyzeFailed = False
    bugs = 0

    def __init__(self, **kwargs):
        kwargs['timeout'] = 2 * 60 * 60
        super().__init__(**kwargs)
        self.commandFailed = False

    @defer.inlineCallbacks
    def run(self):
        self.commands = []

        build_command = f"Tools/Scripts/build-and-analyze --output-dir {os.path.join(self.getProperty('builddir'), f'build/{SCAN_BUILD_OUTPUT_DIR}')} --configuration {self.build.getProperty('configuration')} --only-smart-pointers "
        sdkroot = 'iphonesimulator' if self.getProperty('platform', '').lower() == 'ios' else 'macosx'
        build_command += f'--toolchains={SWIFT_TOOLCHAIN_BUNDLE_IDENTIFIER} --swift-conditions=SWIFT_WEBKIT_TOOLCHAIN '
        build_command += f'--scan-build-path={SCAN_BUILD_PATH} --sdkroot={sdkroot} '
        build_command += '2>&1 | python3 Tools/Scripts/filter-test-logs scan-build --output build-log.txt'

        for command in [
            self.shell_command(f"/bin/rm -rf {os.path.join(self.getProperty('builddir'), f'build/{SCAN_BUILD_OUTPUT_DIR}')}"),
            self.shell_command(build_command)
        ]:
            self.commands.append(util.ShellArg(command=command, logname='stdio'))

        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)

        rc = yield super().run()

        log_text = self.log_observer.getStdout()
        index = log_text.rfind('Total issue count:')
        if index != -1:
            total_issue_count_regex = re.compile(r'^Total issue count: (\d+)$', re.MULTILINE)
            match = total_issue_count_regex.search(log_text[index:])
            if match:
                self.bugs += int(match.group(1))

        f_index = log_text.rfind('ANALYZE SUCCEEDED')
        if f_index == -1:
            self.analyzeFailed = True
            rc = FAILURE

        steps_to_add = [
            GenerateS3URL(
                f"{self.getProperty('fullPlatform')}-{self.getProperty('archForUpload')}-{self.getProperty('configuration')}-{self.name}",
                extension='txt',
                content_type='text/plain',
                additions=f'{self.build.number}'
            ), UploadFileToS3(
                'build-log.txt',
                links={self.name: 'Full build log'},
                content_type='text/plain',
            )
        ]

        if rc == SUCCESS:
            steps_to_add += [ParseStaticAnalyzerResults(), FindUnexpectedStaticAnalyzerResults(), ArchiveStaticAnalyzerResults(), UploadStaticAnalyzerResults(), ExtractStaticAnalyzerTestResults(), DisplaySaferCPPResults(), CleanSaferCPPArchive(), SetBuildSummary()]
        self.build.addStepsAfterCurrentStep(steps_to_add)

        defer.returnValue(rc)

    def getResultSummary(self):
        status = ''
        if self.analyzeFailed:
            status += 'ANALYZE FAILED: '
        status += self.name

        if self.commandFailed:
            status += ' failed to build, and'
        status += f' found {self.bugs} issues'

        if self.results != SUCCESS:
            status += f' ({Results[self.results]})'

        return {u'step': status}


class ParseStaticAnalyzerResults(shell.ShellCommand):
    name = 'parse-static-analyzer-results'
    logEnviron = False
    description = ['parsing static analyzer results']
    descriptionDone = ['parsed static analyzer results']
    haltOnFailure = True
    resultMsg = ''

    @defer.inlineCallbacks
    def run(self):
        output_dir = f"{SAFER_CPP_ARCHIVE_DIR}/{self.getProperty('buildnumber')}"
        self.command = ['python3', 'Tools/Scripts/generate-dirty-files']
        self.command += [os.path.join(self.getProperty('builddir'), f'build/{SCAN_BUILD_OUTPUT_DIR}')]
        self.command += ['--output-dir', os.path.join(self.getProperty('builddir'), output_dir)]
        self.command += ['--build-dir', os.path.join(self.getProperty('builddir'), 'build')]

        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)

        rc = yield super().run()
        if rc != SUCCESS:
            return defer.returnValue(rc)

        log_text = self.log_observer.getStdout()
        index = log_text.rfind('Total')
        self.resultMsg = log_text[index:]

        return defer.returnValue(rc)

    def evaluateCommand(self, cmd):
        if cmd.rc != 0:
            self.commandFailed = True
            return FAILURE
        return SUCCESS

    def getResultSummary(self):
        status = ''
        if self.resultMsg:
            status += f' Issues by project: {self.resultMsg}'
        if self.results != SUCCESS:
            status += f'{self.name} ({Results[self.results]})'

        return {u'step': status}


class FindUnexpectedStaticAnalyzerResults(shell.ShellCommand):
    name = 'find-unexpected-static-analyzer-results'
    logEnviron = False
    description = ['finding unexpected static analyzer results']
    descriptionDone = ['found unexpected static analyzer results']
    resultMsg = ''

    @defer.inlineCallbacks
    def run(self):
        self.env[RESULTS_SERVER_API_KEY] = os.getenv(RESULTS_SERVER_API_KEY)
        results_dir = os.path.join(self.getProperty('builddir'), f"{SAFER_CPP_ARCHIVE_DIR}/{self.getProperty('buildnumber')}")
        self.command = ['python3', 'Tools/Scripts/compare-static-analysis-results', results_dir]
        self.command += ['--scan-build-path', SCAN_BUILD_PATH]
        self.command += ['--build-output', SCAN_BUILD_OUTPUT_DIR, '--check-expectations']

        self.command += [
            '--builder-name', self.getProperty('buildername'),
            '--build-number', self.getProperty('buildnumber'),
            '--buildbot-worker', self.getProperty('workername'),
            '--buildbot-master', DNS_NAME,
            '--report', RESULTS_WEBKIT_URL,
            '--architecture', self.getProperty('architecture', ''),
            '--platform', self.getProperty('platform', ''),
            '--version', self.getProperty('os_version', ''),
            '--version-name', self.getProperty('os_name', ''),
            '--style', self.getProperty('configuration', ''),
            '--sdk', self.getProperty('build_version', '')
        ]

        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)

        rc = yield super().run()
        if rc != SUCCESS:
            return defer.returnValue(rc)

        self.createResultMessage()

        return defer.returnValue(rc)

    def createResultMessage(self):
        log_text = self.log_observer.getStdout()
        match = re.search(r'^Total unexpected failing files: (\d+)', log_text, re.MULTILINE)
        if match:
            self.resultMsg += f'Unexpected failing files: {match.group(1)} '
            self.setProperty('unexpected_failing_files', int(match.group(1)))
        match = re.search(r'^Total unexpected passing files: (\d+)', log_text, re.MULTILINE)
        if match:
            self.resultMsg += f'Unexpected passing files: {match.group(1)} '
            self.setProperty('unexpected_passing_files', int(match.group(1)))
        match = re.search(r'^Total unexpected issues: (\d+)', log_text, re.MULTILINE)
        if match:
            self.resultMsg += f'Unexpected issues: {match.group(1)}'

    def getResultSummary(self):
        status = ''
        if self.resultMsg:
            status = f'{self.resultMsg}'
        elif self.results == SUCCESS:
            status = 'Found no unexpected results'
        if self.results != SUCCESS:
            status += f' ({Results[self.results]})'

        return {u'step': status}


class DisplaySaferCPPResults(buildstep.BuildStep, AddToLogMixin):
    name = 'display-safer-cpp-results'
    haltOnFailure = False
    flunkOnFailure = True

    @defer.inlineCallbacks
    def run(self):
        self.resultDirectory = f"public_html/results/{self.getProperty('buildername')}/{self.getProperty('archive_revision')} ({self.getProperty('buildnumber')})"
        self.zipFile = self.resultDirectory + '.zip'

        unexpected_results_data = self.loadResultsData(os.path.join(self.resultDirectory, SCAN_BUILD_OUTPUT_DIR, 'unexpected_results.json'))
        is_log = yield self.getFilesPerProject(unexpected_results_data, 'passes')
        is_log += yield self.getFilesPerProject(unexpected_results_data, 'failures')
        if not is_log:
            yield self._addToLog('stdio', 'No unexpected results.\n')

        self.addURL("View full static analyzer results", self.resultDirectoryURL() + SCAN_BUILD_OUTPUT_DIR + "/results.html")
        self.addURL("Download full static analyzer results", self.resultDownloadURL())
        if self.getProperty('unexpected_failing_files', 0) or self.getProperty('unexpected_passing_files', 0):
            self.addURL("View unexpected static analyzer results", self.resultDirectoryURL() + SCAN_BUILD_OUTPUT_DIR + "/unexpected-results.html")
        if self.getProperty('unexpected_failing_files', 0):
            return defer.returnValue(FAILURE)
        elif self.getProperty('unexpected_passing_files', 0):
            return defer.returnValue(WARNINGS)
        return defer.returnValue(SUCCESS)

    def loadResultsData(self, unexpected_results_path):
        with open(unexpected_results_path) as f:
            unexpected_results_data = json.load(f)
        return unexpected_results_data

    @defer.inlineCallbacks
    def getFilesPerProject(self, unexpected_results_data, type):
        is_log = 0
        for project, data in unexpected_results_data[type].items():
            log_content = ''
            for checker, files in data.items():
                if files:
                    file_list = '\n'.join((sorted(files)))
                    log_content += f'\n\n=> {checker}\n\n{file_list}\n\n'
            if log_content:
                yield self._addToLog(f'{project}-unexpected-{type}', log_content)
                is_log += 1
        return defer.returnValue(is_log)

    def getResultSummary(self):
        summary = ''
        if self.results == SUCCESS:
            summary = 'No unexpected results'
        else:
            num_failures = self.getProperty('unexpected_failing_files', 0)
            num_passes = self.getProperty('unexpected_passing_files', 0)
            if num_failures:
                summary += f'Unexpected failing files: {num_failures} '
            if num_passes:
                summary += f'Unexpected passing files: {num_passes}'

        self.build.results = self.results
        self.setProperty('build_summary', summary)
        return {'step': summary}

    def resultDirectoryURL(self):
        self.setProperty('result_directory', self.resultDirectory)
        return self.resultDirectory.replace('public_html/', '/') + '/'

    def resultDownloadURL(self):
        return self.zipFile.replace('public_html/', '')


class UpdateSaferCPPBaseline(steps.ShellSequence, ShellMixin):
    name = 'update-safer-cpp-baseline'
    logEnviron = False
    description = ['updating safer cpp baseline']
    descriptionDone = ['updated safer cpp baseline']

    def run(self):
        new_dir = f"{SAFER_CPP_ARCHIVE_DIR}/{self.getProperty('buildnumber')}"
        self.commands = []
        for command in [
            self.shell_command(f"rm -r {os.path.join(self.getProperty('builddir'), f'{SAFER_CPP_ARCHIVE_DIR}/baseline')}"),
            self.shell_command(f"cp -r {os.path.join(self.getProperty('builddir'), new_dir)} {os.path.join(self.getProperty('builddir'), f'{SAFER_CPP_ARCHIVE_DIR}/baseline')}")
        ]:
            self.commands.append(util.ShellArg(command=command, logname='stdio'))

        return super().run()


class CleanSaferCPPArchive(shell.ShellCommand):
    name = 'clean-safer-cpp-archive'
    description = ['cleaning safer cpp archive']
    descriptionDone = ['cleaned safer cpp archive']
    haltOnFailure = False
    flunkOnFailure = False
    warnOnFailure = False

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)

    @defer.inlineCallbacks
    def run(self):
        archive_dir = f"{self.getProperty('builddir')}/{SAFER_CPP_ARCHIVE_DIR}/{self.getProperty('buildnumber')}"
        self.command = ['rm', '-rf', archive_dir]
        rc = yield super().run()
        return defer.returnValue(rc)


class TransferToS3(master.MasterShellCommand):
    name = "transfer-to-s3"
    description = ["transferring to s3"]
    descriptionDone = ["transferred to s3"]
    archive = WithProperties("archives/%(fullPlatform)s-%(archForUpload)s-%(configuration)s/%(archive_revision)s.zip")
    minifiedArchive = WithProperties("archives/%(fullPlatform)s-%(archForUpload)s-%(configuration)s/minified-%(archive_revision)s.zip")
    identifier = WithProperties("%(fullPlatform)s-%(archForUpload)s-%(configuration)s")
    revision = WithProperties("%(archive_revision)s")
    command = ["python3", "../Shared/transfer-archive-to-s3", "--revision", revision, "--identifier", identifier, "--archive", archive]
    haltOnFailure = True

    def __init__(self, terminate_build=False, **kwargs):
        kwargs['command'] = self.command
        kwargs['logEnviron'] = False
        self.terminate_build = terminate_build
        super().__init__(**kwargs)

    @defer.inlineCallbacks
    def run(self):
        rc = yield super().run()

        if self.terminate_build and self.getProperty('user_provided_git_hash'):
            self.build.buildFinished([f"Uploaded archive with hash {self.getProperty('user_provided_git_hash', '')[:8]}"], SUCCESS)
        defer.returnValue(rc)

    def doStepIf(self, step):
        return CURRENT_HOSTNAME in BUILD_WEBKIT_HOSTNAMES


class ExtractTestResults(master.MasterShellCommand, AddToLogMixin):
    name = 'extract-test-results'
    descriptionDone = ['Extracted test results']
    renderables = ['resultDirectory', 'zipFile']

    def __init__(self, **kwargs):
        kwargs['command'] = ""
        kwargs['logEnviron'] = False
        self.zipFile = Interpolate(f'{RESULTS_ROOT}/%(prop:buildername)s/%(prop:archive_revision)s (%(prop:buildnumber)s).zip')
        self.resultDirectory = Interpolate(f'{RESULTS_ROOT}/%(prop:buildername)s/%(prop:archive_revision)s (%(prop:buildnumber)s)')
        kwargs['command'] = ['unzip', '-q', '-o', self.zipFile, '-d', self.resultDirectory]
        super().__init__(**kwargs)

    def resultDirectoryURL(self):
        return self.resultDirectory.replace('public_html/', '/') + '/'

    def resultDownloadURL(self):
        return self.zipFile.replace('public_html/', '')

    def addCustomURLs(self):
        self.addURL("view layout test results", self.resultDirectoryURL() + "results.html")
        self.addURL("view dashboard test results", self.resultDirectoryURL() + "dashboard-layout-test-results/results.html")

    @defer.inlineCallbacks
    def run(self):
        if not is_inside_results_root(self.zipFile) or not is_inside_results_root(self.resultDirectory):
            yield self._addToLog('stdio', f'Refusing to extract {self.zipFile} into {self.resultDirectory}, path is outside of {RESULTS_ROOT}\n')
            return defer.returnValue(FAILURE)

        rc = yield super().run()
        # SetPermissions acts on result_directory, so only provide it when extraction actually succeeded.
        if rc in (SUCCESS, WARNINGS):
            self.setProperty('result_directory', self.resultDirectory)
        self.addCustomURLs()
        defer.returnValue(rc)


class ExtractStaticAnalyzerTestResults(ExtractTestResults):
    name = 'extract-static-analyzer-test-results'

    def addCustomURLs(self):
        pass


class PrintConfiguration(steps.ShellSequence, ShellMixin):
    name = 'configuration'
    description = ['configuration']
    haltOnFailure = False
    flunkOnFailure = False
    warnOnFailure = False
    logEnviron = False
    command_list_generic = [['hostname']]
    command_list_apple = [['df', '-hl'], ['date'], ['sw_vers'], ['system_profiler', 'SPSoftwareDataType', 'SPHardwareDataType'], ['cat', '/usr/share/zoneinfo/+VERSION'], ['xcodebuild', '-sdk', '-version']]
    command_list_linux = [['df', '-hl', '--exclude-type=fuse.portal'], ['date'], ['uname', '-a'], ['uptime']]

    def __init__(self, **kwargs):
        super(PrintConfiguration, self).__init__(timeout=60, **kwargs)
        self.commands = []
        self.log_observer = logobserver.BufferLogObserver(wantStderr=True)
        self.addLogObserver('stdio', self.log_observer)

    def run(self):
        command_list = list(self.command_list_generic)
        platform = self.getProperty('platform', '*')
        if platform != 'jsc-only':
            platform = platform.split('-')[0]
        if platform in ('mac', 'ios', 'visionos', 'tvos', 'watchos', '*'):
            command_list.extend(self.command_list_apple)
        elif platform in ('gtk', 'wpe', 'jsc-only'):
            command_list.extend(self.command_list_linux)
            if platform in ('gtk', 'wpe'):
                command_list.append(self.shell_command('if test -f /etc/build-info; then cat /etc/build-info; else cat /etc/os-release; fi'))

        for command in command_list:
            self.commands.append(util.ShellArg(command=command, logname='stdio'))
        return super(PrintConfiguration, self).run()

    def convert_build_to_os_name(self, build):
        if not build:
            return 'Unknown'

        build_to_name_mapping = {
            '27': 'Golden Gate',
            '26': 'Tahoe',
            '15': 'Sequoia',
            '14': 'Sonoma'
        }

        for key, value in build_to_name_mapping.items():
            if build.startswith(key):
                return value
        return 'Unknown'

    def getResultSummary(self):
        if self.results != SUCCESS:
            return {'step': 'Failed to print configuration'}
        logText = self.log_observer.getStdout() + self.log_observer.getStderr()
        configuration = 'Printed configuration'
        match = re.search('ProductVersion:[ \t]*(.+?)\n', logText)
        if match:
            os_version = match.group(1).strip()
            os_name = self.convert_build_to_os_name(os_version)
            configuration = f'OS: {os_name} ({os_version})'
            self.setProperty('os_name', os_name)
            self.setProperty('os_version', os_version)
        match = re.search('BuildVersion:[ \t]*(.+?)\n', logText)
        if match:
            build_version = match.group(1).strip()
            self.setProperty('build_version', build_version)

        xcode_re = sdk_re = 'Xcode[ \t]+?([0-9.]+?)\n'
        match = re.search(xcode_re, logText)
        if match:
            xcode_version = match.group(1).strip()
            configuration += f', Xcode: {xcode_version}'
        return {'step': configuration}


class SetPermissions(master.MasterShellCommand, AddToLogMixin):
    name = 'set-permissions'
    renderables = ['resultDirectory']

    def __init__(self, **kwargs):
        self.resultDirectory = Interpolate('%(prop:result_directory)s')
        kwargs['command'] = ['chmod', 'a+rx', self.resultDirectory]
        kwargs['logEnviron'] = False
        super().__init__(**kwargs)

    @defer.inlineCallbacks
    def run(self):
        # chmod follows symlinks, so make sure we're changing a real directory inside the results root.
        if not os.path.isdir(self.resultDirectory) or not is_inside_results_root(self.resultDirectory):
            yield self._addToLog('stdio', f'Refusing to change permissions of {self.resultDirectory!r}, not a directory inside {RESULTS_ROOT}\n')
            return defer.returnValue(FAILURE)
        rc = yield super().run()
        return defer.returnValue(rc)


class ShowIdentifier(shell.ShellCommand, AddToLogMixin):
    name = 'show-identifier'
    identifier_re = '^Identifier: (.*)$'
    flunkOnFailure = False
    haltOnFailure = False

    def __init__(self, **kwargs):
        super().__init__(timeout=10 * 60, logEnviron=False, **kwargs)

    @defer.inlineCallbacks
    def run(self):
        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)
        revision = self.getProperty('user_provided_git_hash', None) or self.getProperty('got_revision')
        self.command = ['python3', 'Tools/Scripts/git-webkit', 'find', revision]

        rc = yield super().run()
        if rc != SUCCESS:
            return defer.returnValue(rc)

        log_text = self.log_observer.getStdout()
        match = re.search(self.identifier_re, log_text, re.MULTILINE)
        identifier = match.group(1).strip().replace('trunk', 'main') if match else None
        if identifier and is_valid_revision(identifier):
            self.setProperty('identifier', identifier)
            self.setProperty('archive_revision', identifier)

            if self.getProperty('user_provided_git_hash'):
                step = self.getLastBuildStepByName(CheckOutSpecificRevision.name)
            else:
                step = self.getLastBuildStepByName(CheckOutSource.name)

            if not step:
                step = self
            step.addURL(f'Updated to {identifier}', self.url_for_identifier(identifier))
            self.descriptionDone = f'Identifier: {identifier}'
            return defer.returnValue(rc)

        if identifier:
            yield self._addToLog('stdio', f'\nIgnoring invalid identifier {identifier!r}\n')
            self.descriptionDone = 'Invalid identifier'
        else:
            self.descriptionDone = 'Failed to find identifier'

        got_revision = self.getProperty('got_revision')
        if not is_valid_revision(got_revision):
            yield self._addToLog('stdio', f'Refusing to use invalid revision {got_revision!r} as archive_revision\n')
            return defer.returnValue(FAILURE)
        self.setProperty('archive_revision', got_revision)
        return defer.returnValue(rc)

    def getLastBuildStepByName(self, name):
        for step in reversed(self.build.executedSteps):
            if name in step.name:
                return step
        return None

    def url_for_identifier(self, identifier):
        return f'{COMMITS_INFO_URL}{identifier}'

    def getResultSummary(self):
        if self.results != SUCCESS:
            return {u'step': u'Failed to find identifier'}
        return super().getResultSummary()

    def hideStepIf(self, results, step):
        return results == SUCCESS


class CheckIfNeededUpdateDeployedCrossTargetImage(shell.ShellCommand, CustomFlagsMixin):
    command = ["python3", "Tools/Scripts/cross-toolchain-helper", "--check-if-image-is-updated", "deployed"]
    name = "check-if-deployed-cross-target-image-is-updated"
    logEnviron = False
    description = ["checking if deployed cross target image is updated"]
    descriptionDone = ["deployed cross target image is updated"]
    haltOnFailure = False
    flunkOnFailure = False
    warnOnFailure = False

    @defer.inlineCallbacks
    def run(self):
        self.appendCrossTargetFlags(self.getProperty('additionalArguments'))
        rc = yield super().run()
        if rc != SUCCESS:
            self.build.addStepsAfterCurrentStep([BuildAndDeployCrossTargetImage()])
        defer.returnValue(rc)


class CheckIfNeededUpdateRunningCrossTargetImage(shell.ShellCommand):
    command = ["python3", "Tools/Scripts/cross-toolchain-helper", "--check-if-image-is-updated", "running"]
    name = "check-if-running-cross-target-image-is-updated"
    logEnviron = False
    description = ["checking if running cross target image is updated"]
    descriptionDone = ["running cross target image is updated"]
    haltOnFailure = False
    flunkOnFailure = False
    warnOnFailure = False

    @defer.inlineCallbacks
    def run(self):
        rc = yield super().run()
        if rc != SUCCESS:
            self.build.addStepsAfterCurrentStep([RebootWithUpdatedCrossTargetImage()])
        defer.returnValue(rc)


class BuildAndDeployCrossTargetImage(shell.ShellCommand, CustomFlagsMixin):
    command = ["python3", "Tools/Scripts/cross-toolchain-helper", "--build-image",
               "--deploy-image-with-script", "../../cross-toolchain-helper-deploy.sh"]
    name = "build-and-deploy-cross-target-image"
    logEnviron = False
    description = ["building and deploying cross target image"]
    descriptionDone = ["cross target image built and deployed"]
    haltOnFailure = True

    def run(self):
        self.appendCrossTargetFlags(self.getProperty('additionalArguments'))
        return super().run()


class RebootWithUpdatedCrossTargetImage(shell.ShellCommand):
    # Either use env var SUDO_ASKPASS or configure /etc/sudoers for passwordless reboot
    command = ["sudo", "-A", "reboot"]
    name = "reboot-with-updated-cross-target-image"
    logEnviron = False
    description = ["rebooting with updated cross target image"]
    descriptionDone = ["rebooted with updated cross target image"]
    haltOnFailure = True

    # This step can never succeed.. either it timeouts (bot has rebooted) or it fails.
    # Ideally buildbot should have built-in reboot support so it waits for the bot to
    # do a reboot, but it doesn't. See: https://github.com/buildbot/buildbot/issues/4578
    @defer.inlineCallbacks
    def run(self):
        rc = yield super().run()
        # The command reboot return success when it instructs the machine to reboot,
        # but the machine can still take a while to stop services and actually reboot.
        # Retry the build if reboot end sucesfully before the connection is lost.
        if rc == SUCCESS:
            self.build.buildFinished(['Rebooting with updated image, retrying build'], RETRY)
        defer.returnValue(rc)


class BuildSwift(steps.ShellSequence, ShellMixin):
    name = 'build-swift'
    flunkOnFailure = True

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, workdir=SWIFT_DIR, **kwargs)
        self.commands = []

    @defer.inlineCallbacks
    def run(self):
        builddir = self.getProperty('builddir')
        swift_install_dir = f'{builddir}/{SWIFT_DIR}/swift-nightly-install'
        swift_symroot_dir = f'{builddir}/{SWIFT_DIR}/swift-nightly-symroot'

        build_script_args = [
            'utils/build-script',
            '--swift-install-components=autolink-driver;back-deployment;compiler;clang-resource-dir-symlink;libexec;stdlib;sdk-overlay;static-mirror-lib;toolchain-tools;license;sourcekit-xpc-service;sourcekit-inproc;swift-remote-mirror;swift-remote-mirror-headers',
            '--llvm-install-components=llvm-ar;llvm-nm;llvm-ranlib;llvm-cov;llvm-profdata;llvm-objdump;llvm-objcopy;llvm-symbolizer;IndexStore;clang;clang-resource-headers;builtins;runtimes;clangd;libclang;dsymutil;LTO;clang-features-file;lld',
            '--ios',
            '--release',
            '--no-assertions',
            '--compiler-vendor=apple',
            '--infer-cross-compile-hosts-on-darwin',
            '--build-ninja',
            '--skip-build-benchmarks',
            '--skip-tvos',
            '--skip-watchos',
            '--skip-xros',
            '--build-subdir=buildbot_osx',
            '--install-llvm',
            '--install-swift',
            f'--install-destdir={swift_install_dir}',
            f'--install-prefix=/Library/Developer/Toolchains/{SWIFT_TOOLCHAIN_NAME}.xctoolchain/usr',
            '--darwin-install-extract-symbols',
            f'--install-symroot={swift_symroot_dir}',
            f'--installable-package={swift_install_dir}/{SWIFT_TOOLCHAIN_NAME}-osx.tar.gz',
            f'--symbols-package={swift_install_dir}/{SWIFT_TOOLCHAIN_NAME}-osx-symbols.tar.gz',
            f'--darwin-toolchain-bundle-identifier={SWIFT_TOOLCHAIN_BUNDLE_IDENTIFIER}',
            '--darwin-toolchain-display-name=WebKit Swift Toolchain',
            '--darwin-toolchain-display-name-short=WebKit Swift',
            f'--darwin-toolchain-name={SWIFT_TOOLCHAIN_NAME}',
            '--darwin-toolchain-version=6.0.0',
            '--darwin-toolchain-alias=webkit',
            '--darwin-toolchain-require-use-os-runtime=0',
            '--swift-testing=1',
            '--install-swift-testing=1',
            '--swift-testing-macros=1',
            '--install-swift-testing-macros=1',
            '--swift-driver=1',
            '--install-swift-driver=1',
        ]

        filter_command = ' '.join(quote(str(c)) for c in build_script_args) + f" 2>&1 | python3 {builddir}/build/Tools/Scripts/filter-test-logs swift --output {builddir}/build/swift-build-log.txt"

        self.commands = [
            util.ShellArg(command=self.shell_command('rm -rf ../build'), logname='stdio', haltOnFailure=False),
            util.ShellArg(command=self.shell_command(f'rm -rf {swift_install_dir} {swift_symroot_dir}'), logname='stdio', haltOnFailure=False),
            util.ShellArg(command=self.shell_command('rm -rf "$(getconf DARWIN_USER_CACHE_DIR)org.llvm.clang"'), logname='stdio', haltOnFailure=False),
            util.ShellArg(command=self.shell_command('rm -rf /Users/buildbot/Library/Developer/Xcode/DerivedData'), logname='stdio'),
            util.ShellArg(command=self.shell_command(filter_command), logname='stdio', haltOnFailure=True),
        ]

        rc = yield super().run()

        steps_to_add = [
            GenerateS3URL(
                f"{self.getProperty('fullPlatform')}-{self.getProperty('archForUpload')}-{self.getProperty('configuration')}-{self.name}",
                extension='txt',
                content_type='text/plain',
                additions=f'{self.build.number}',
            ),
            UploadFileToS3(
                'swift-build-log.txt',
                links={self.name: 'Swift build log'},
                content_type='text/plain',
            )
        ]

        if rc != SUCCESS:
            if self.getProperty('has_swift_toolchain', False):
                return WARNINGS
            self.build.buildFinished(['Failed to set up swift, retrying update'], RETRY)
        else:
            self.setProperty('swift_toolchain_rebuilt', True)
            self.setProperty('is_clean', True)
            steps_to_add += [InstallSwiftToolchain(), CleanBuildIfScheduled()]

        self.build.addStepsAfterCurrentStep(steps_to_add)

        return defer.returnValue(rc)

    def getResultSummary(self):
        if self.results == SKIPPED:
            return {'step': 'Swift toolchain already exists'}
        elif self.results == WARNINGS:
            return {'step': 'Failed to update swift, using previous checkout'}
        elif self.results != SUCCESS:
            return {'step': 'Failed to build Swift'}
        return {'step': 'Successfully built Swift'}

    def doStepIf(self, step):
        return needs_swift_toolchain_setup(self)
