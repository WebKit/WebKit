# Copyright (C) 2018-2026 Apple Inc. All rights reserved.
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

import inspect
import json
import logging
import operator
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from datetime import datetime, timezone
from typing import Any, Callable, Generator, Iterable, Optional
from unittest import skip as skipTest
from unittest.mock import Mock, call, create_autospec, patch

from buildbot.config.builder import BuilderConfig
from buildbot.config.master import MasterConfig
from buildbot.process import factory as buildbot_factory
from buildbot.process import properties
from buildbot.process import remotetransfer
from buildbot.process.results import SUCCESS, FAILURE, WARNINGS, SKIPPED, RETRY, CANCELLED
from buildbot.scheduler import Triggerable
from buildbot.test.fake.fakebuild import FakeBuild
from buildbot.test.reactor import TestReactorMixin
from buildbot.test.steps import Expect, ExpectShell
from buildbot.test.steps import TestBuildStepMixin as BuildStepMixin
from buildbot.util import identifiers as buildbot_identifiers
from twisted.internet import defer, error, reactor
from twisted.python import failure, log
from twisted.trial import unittest

from Shared.steps import *

from . import relevance, send_email
from .layout_test_failures import LayoutTestFailures
from .results_db import EWSPayload, EWSRowDetails, FlakyVerdict
from .steps import *

# Workaround for https://github.com/buildbot/buildbot/issues/4669
FakeBuild.addStepsAfterCurrentStep = lambda FakeBuild, step_factories: None
FakeBuild._builderid = 1

# Several tests below replace FindUnexpectedStaticAnalyzerResults methods on the class rather than
# with self.patch, so the replacements outlive the test that made them. Capture the real
# implementations here, at import time, so tests that need them can patch them back.
REAL_FILTER_RESULTS_USING_RESULTS_DB = FindUnexpectedStaticAnalyzerResults.filter_results_using_results_db
REAL_WRITE_UNEXPECTED_RESULTS_FILE_TO_MASTER = FindUnexpectedStaticAnalyzerResults.write_unexpected_results_file_to_master

REAL_FETCH_DATA_FROM_URL_WITH_AUTHENTICATION_GITHUB = GitHubMixin.fetch_data_from_url_with_authentication_github

# Prevent unit-tests from talking to live bugzilla and github servers
GitHubMixin.fetch_data_from_url_with_authentication_github = lambda *args, **kwargs: None

# Prevent unit tests from having huge amounts of logging from alembic.
logging.getLogger('alembic.runtime.migration').setLevel(logging.WARNING)

SCAN_BUILD_OUTPUT_DIR = 'scan-build-output'


def expectedFailure(f):
    """A unittest.expectedFailure-like decorator for twisted.trial.unittest"""
    f.todo = 'expectedFailure'
    return f


def mock_step(step, logs='', results=SUCCESS, stopped=False, properties=None):
    mock = create_autospec(step, spec_set=True)
    mock.configure_mock(
        logs=logs,
        results=results,
        stopped=stopped,
    )
    return mock


def mock_load_contributors(*args, **kwargs):
    return {
        'reviewer@apple.com': {'name': 'WebKit Reviewer', 'status': 'reviewer', 'email': 'reviewer@apple.com'},
        'webkit-reviewer': {'name': 'WebKit Reviewer', 'status': 'reviewer', 'email': 'reviewer@apple.com'},
        'WebKit Reviewer': {'status': 'reviewer'},
        'committer@webkit.org': {'name': 'WebKit Committer', 'status': 'committer', 'email': 'committer@webkit.org'},
        'webkit-commit-queue': {'name': 'WebKit Committer', 'status': 'committer', 'email': 'committer@webkit.org'},
        'WebKit Committer': {'status': 'committer'},
        'Myles C. Maxfield': {'status': 'reviewer'},
        'Abrar Protyasha': {'status': 'reviewer'},
    }, []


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

    def exit(self, rc):
        self.rc = rc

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
    @staticmethod
    def layout_test_failures(failing_tests, flaky_tests, did_exceed_test_failure_limit):
        return LayoutTestFailures({
            **{test: {'report': 'REGRESSION', 'expected': 'PASS', 'actual': 'TEXT'} for test in failing_tests},
            **{test: {'report': 'FLAKY', 'expected': 'PASS', 'actual': 'TIMEOUT PASS'} for test in flaky_tests},
        }, did_exceed_test_failure_limit)

    def setup_test_build_step(self):
        self.patch(reactor, 'spawnProcess', lambda *args, **kwargs: self._checkSpawnProcess(*args, **kwargs))
        self.patch(send_email, 'send_email', self._send_email)
        self.patch(send_email, 'get_email_ids', lambda c: ['test@webkit.org'])
        self.patch(BugzillaMixin, 'get_bugzilla_api_key', lambda f: 'TEST-API-KEY')
        self._emails_list = []
        self._expected_local_commands = []
        self.setup_test_reactor()

        # Test steps report to the results database as they run, so stub the network calls they make
        # rather than each step that makes it.
        self.results_db_reports = []

        def record_report_ews(payload: EWSPayload, logger: Optional[Callable[[str], None]] = None) -> defer.Deferred:
            # details is recorded as the blob that would be uploaded, so assertions can subscript it.
            self.results_db_reports.append(dict(
                suite=payload.suite, results=payload.results, flaky_type=payload.flaky_type,
                commits=payload.commits, configuration=payload.configuration,
                details=payload.details.to_json(), timestamp=payload.timestamp,
            ))
            return defer.succeed(True)

        self.patch(ResultsDatabase, 'report_ews', record_report_ews)
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(
            lambda cls, tests, **kwargs: defer.succeed(({test: FlakyVerdict() for test in tests}, ''))))

        self._temp_directory = tempfile.mkdtemp()
        os.chdir(self._temp_directory)
        self._expected_uploaded_files = []

        super().setup_test_build_step()

    def tear_down_test_build_step(self):
        shutil.rmtree(self._temp_directory)

    def fakeStopBuild(self, reason, results):
        pass

    def fakeBuildFinished(self, text, results):
        self.build.text = text
        self.build.results = results

    def setup_step(self, step, *args, **kwargs):
        self.previous_steps = kwargs.get('previous_steps') or []
        if self.previous_steps:
            del kwargs['previous_steps']

        super().setup_step(step, *args, **kwargs)
        self.build.terminate = False
        self.build.stopped = False
        self.build.executedSteps = self.executedSteps
        self.build.stopBuild = self.fakeStopBuild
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
        assert False, "totally borked"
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

    def _send_email(self, to_emails, subject, text, reference=''):
        if not to_emails:
            self._emails_list.append('Error: skipping email since no recipient is specified')
            return False
        if not subject or not text:
            self._emails_list.append('Error: skipping email since no subject or text is specified')
            return False
        self._emails_list.append(f'Subject: {subject}\nTo: {to_emails}\nReference: {reference}\nBody:\n\n{text}')
        return True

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
        deferred_result = super().run_step()
        deferred_result.addCallback(check)
        return deferred_result


def uploadFileWithContentsOfString(string, timestamp=None):
    def behavior(command):
        writer = command.args['writer']
        writer.remote_write(string + '\n')
        writer.remote_close()
        if timestamp:
            writer.remote_utime(timestamp)
    return behavior


class TestGitHub(unittest.TestCase):
    def test_pr_url(self):
        self.assertEqual(
            GitHub.pr_url(1234),
            'https://github.com/WebKit/WebKit/pull/1234',
        )

    def test_pr_url_with_repository(self):
        self.assertEqual(
            GitHub.pr_url(1234, 'https://github.com/WebKit/WebKit'),
            'https://github.com/WebKit/WebKit/pull/1234',
        )

    def test_pr_url_with_invalid_repository(self):
        self.assertEqual(
            GitHub.pr_url(1234, 'https://github.example.com/WebKit/WebKit'),
            '',
        )

    def test_commit_url(self):
        self.assertEqual(
            GitHub.commit_url('936e3f7cab4a826519121a75bf4481fe56e727e2'),
            'https://github.com/WebKit/WebKit/commit/936e3f7cab4a826519121a75bf4481fe56e727e2',
        )

    def test_commit_url_with_repository(self):
        self.assertEqual(
            GitHub.commit_url('936e3f7cab4a826519121a75bf4481fe56e727e2', 'https://github.com/WebKit/WebKit'),
            'https://github.com/WebKit/WebKit/commit/936e3f7cab4a826519121a75bf4481fe56e727e2',
        )

    def test_commit_url_with_invalid_repository(self):
        self.assertEqual(
            GitHub.commit_url('936e3f7cab4a826519121a75bf4481fe56e727e2', 'https://github.example.com/WebKit/WebKit'),
            '',
        )


class TestGitHubMixin(unittest.TestCase):
    class Response(object):
        @staticmethod
        def fromText(data, url=None, headers=None):
            assert isinstance(data, str)
            return TestGitHubMixin.Response(text=data, url=url, headers=headers)

        @staticmethod
        def fromJson(data, url=None, headers=None, status_code=None):
            assert isinstance(data, list) or isinstance(data, dict)

            headers = headers or {}
            if 'Content-Type' not in headers:
                headers['Content-Type'] = 'text/json'

            return TestGitHubMixin.Response(text=json.dumps(data), url=url, headers=headers, status_code=status_code)

        def __init__(self, status_code=None, text=None, content=None, url=None, headers=None):
            if status_code is not None:
                self.status_code = status_code
            elif text is not None:
                self.status_code = 200
            else:
                self.status_code = 204  # No content

            if text and content:
                raise ValueError("Cannot define both 'text' and 'content'")
            elif text:
                self.content = text.encode('utf-8')
            else:
                self.content = content or b''

            self.url = url
            self.headers = headers or {}

            if 'Content-Type' not in self.headers:
                self.headers['Content-Type'] = 'text'
            if 'Content-Length' not in self.headers:
                self.headers['Content-Length'] = len(self.content) if self.content else 0

        @property
        def text(self):
            return self.content.decode('utf-8')

        def json(self):
            return json.loads(self.text)

    @defer.inlineCallbacks
    def test_no_reviewers(self):
        logs = dict(stdio=[])
        mixin = GitHubMixin()
        mixin.fetch_data_from_url_with_authentication_github = lambda url: defer.succeed(self.Response.fromJson([]))
        mixin._addToLog = lambda logName, message, logs=logs: logs[logName].append(message)
        reviewers = yield mixin.get_reviewers(1234)
        self.assertEqual(reviewers, [])
        self.assertEqual(logs, dict(stdio=[]))

    @defer.inlineCallbacks
    def test_single_review(self):
        logs = dict(stdio=[])
        mixin = GitHubMixin()
        mixin.fetch_data_from_url_with_authentication_github = lambda url: defer.succeed(self.Response.fromJson([
            dict(id=1, state='APPROVED', user=dict(login='webkit-reviewer')),
        ], url=url))
        mixin._addToLog = lambda logName, message, logs=logs: logs[logName].append(message)
        reviewers = yield mixin.get_reviewers(1234)
        self.assertEqual(reviewers, ['webkit-reviewer'])
        self.assertEqual(logs, dict(stdio=[]))

    @defer.inlineCallbacks
    def test_multipe_reviews(self):
        logs = dict(stdio=[])
        mixin = GitHubMixin()
        mixin.fetch_data_from_url_with_authentication_github = lambda url: defer.succeed(self.Response.fromJson([
            dict(id=1, state='APPROVED', user=dict(login='webkit-reviewer')),
            dict(id=2, state='COMMENTED', user=dict(login='webkit-committer')),
            dict(id=3, state='APPROVED', user=dict(login='webkit-committer')),
        ], url=url))
        mixin._addToLog = lambda logName, message, logs=logs: logs[logName].append(message)
        reviewers = yield mixin.get_reviewers(1234)
        self.assertEqual(reviewers, ['webkit-committer', 'webkit-reviewer'])
        self.assertEqual(logs, dict(stdio=[]))

    @defer.inlineCallbacks
    def test_retracted_review(self):
        logs = dict(stdio=[])
        mixin = GitHubMixin()
        mixin.fetch_data_from_url_with_authentication_github = lambda url: defer.succeed(self.Response.fromJson([
            dict(id=1, state='APPROVED', user=dict(login='webkit-reviewer')),
            dict(id=2, state='CHANGES_REQUESTED', user=dict(login='webkit-reviewer')),
        ], url=url))
        mixin._addToLog = lambda logName, message, logs=logs: logs[logName].append(message)
        reviewers = yield mixin.get_reviewers(1234)
        self.assertEqual(reviewers, [])
        self.assertEqual(logs, dict(stdio=[]))

    @defer.inlineCallbacks
    def test_pagination(self):
        logs = dict(stdio=[])
        mixin = GitHubMixin()
        mixin.fetch_data_from_url_with_authentication_github = lambda url: defer.succeed(self.Response.fromJson([
            dict(id=101, state='APPROVED', user=dict(login='webkit-committer')),
        ], url=url)) if 'page=2' in url else defer.succeed(self.Response.fromJson([
            dict(id=1, state='APPROVED', user=dict(login='webkit-reviewer')),
        ] + [
            dict(id=i, state='COMMENTED', user=dict(login='webkit-reviewer')) for i in range(1, 100)
        ], url=url))
        mixin._addToLog = lambda logName, message, logs=logs: logs[logName].append(message)
        reviewers = yield mixin.get_reviewers(1234)
        self.assertEqual(reviewers, ['webkit-committer', 'webkit-reviewer'])
        self.assertEqual(logs, dict(stdio=[]))

    @defer.inlineCallbacks
    def test_reviewers_invalid_response(self):
        logs = dict(stdio=[])
        mixin = GitHubMixin()
        mixin.fetch_data_from_url_with_authentication_github = lambda url: defer.succeed(self.Response.fromJson({}, url=url))
        mixin._addToLog = lambda logName, message, logs=logs: logs[logName].append(message)
        reviewers = yield mixin.get_reviewers(1234)
        self.assertEqual(reviewers, [])
        self.assertEqual(logs, dict(stdio=[]))

    @defer.inlineCallbacks
    def test_reviewers_error(self):
        logs = dict(stdio=[])
        mixin = GitHubMixin()
        mixin.fetch_data_from_url_with_authentication_github = lambda url: defer.succeed(None)
        mixin._addToLog = lambda logName, message, logs=logs: logs[logName].append(message)
        reviewers = yield mixin.get_reviewers(1234)
        self.assertEqual(reviewers, [])
        self.assertEqual(logs, dict(stdio=[]))

    @defer.inlineCallbacks
    def fetch_with_responses(self, status_codes, retry=0):
        mixin = GitHubMixin()
        mixin.getProperty = lambda name, default=None: default
        mixin._addToLog = lambda logName, message: None
        calls = []

        def request(*args, **kwargs):
            calls.append(args[0])
            status_code = status_codes[min(len(calls), len(status_codes)) - 1]
            return defer.succeed(None if status_code is None else self.Response(status_code=status_code))

        with patch.object(GitHubMixin, 'fetch_data_from_url_with_authentication_github', REAL_FETCH_DATA_FROM_URL_WITH_AUTHENTICATION_GITHUB), \
                patch.object(GitHub, 'credentials', return_value=(None, None)), \
                patch('ews-build.steps.TwistedAdditions.request', request), \
                patch('twisted.internet.task.deferLater', lambda *_, **__: None):
            result = yield mixin.fetch_data_from_url_with_authentication_github('https://api.github.com/repos/WebKit/WebKit/pulls/1234', retry=retry)
        return result, len(calls)

    @defer.inlineCallbacks
    def test_fetch_deleted(self):
        for status_code in (404, 410):
            result, calls = yield self.fetch_with_responses([status_code], retry=3)
            self.assertIs(result, False)
            self.assertEqual(calls, 1)

    @defer.inlineCallbacks
    def test_fetch_rate_limited_does_not_retry(self):
        for status_code in (401, 403, 429):
            result, calls = yield self.fetch_with_responses([status_code], retry=3)
            self.assertIsNone(result)
            self.assertEqual(calls, 1)

    @defer.inlineCallbacks
    def test_fetch_retries_server_errors(self):
        result, calls = yield self.fetch_with_responses([500, None, 200], retry=3)
        self.assertEqual(result.status_code, 200)
        self.assertEqual(calls, 3)

    @defer.inlineCallbacks
    def test_fetch_gives_up_after_retries(self):
        result, calls = yield self.fetch_with_responses([502], retry=3)
        self.assertIsNone(result)
        self.assertEqual(calls, 4)

    @defer.inlineCallbacks
    def test_get_pr_json_unusable_body(self):
        for response in (self.Response.fromJson({}), self.Response.fromText('not json')):
            mixin = GitHubMixin()
            mixin.fetch_data_from_url_with_authentication_github = lambda url, retry=0, response=response: defer.succeed(response)
            mixin._addToLog = lambda logName, message: None
            backoffs = []
            with patch('twisted.internet.task.deferLater', lambda *args, **kwargs: backoffs.append(args)):
                pr_json = yield mixin.get_pr_json(1234, retry=3)
            self.assertIsNone(pr_json)
            self.assertEqual(backoffs, [])


class TestStepNameShouldBeValidIdentifier(BuildStepMixinAdditions, unittest.TestCase):
    def test_step_names_are_valid(self):
        from . import steps
        build_step_classes = inspect.getmembers(steps, inspect.isclass)
        for build_step in build_step_classes:
            if 'name' in vars(build_step[1]):
                name = build_step[1].name
                self.assertFalse(' ' in name, f'step name "{name}" contain space.')
                self.assertTrue(buildbot_identifiers.ident_re.match(name), f'step name "{name}" is not a valid buildbot identifier.')


class TestCheckStyle(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success_internal(self):
        self.setup_step(CheckStyle())
        self.setProperty('try-codebase', 'internal')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/check-webkit-style'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='check-webkit-style')
        return self.run_step()

    def test_failure_unknown_try_codebase(self):
        self.setup_step(CheckStyle())
        self.setProperty('try-codebase', 'foo')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/check-webkit-style'],
                        )
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='check-webkit-style (failure)')
        return self.run_step()

    @defer.inlineCallbacks
    def test_warnings(self):
        self.setup_step(CheckStyle())
        self.setProperty('try-codebase', 'internal')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/check-webkit-style'],
                        )
            .log('stdio', stdout='WARNING: File exempt from style guide. Skipping: "Source/ThirdParty/foo.c"\nTotal errors found: 0 in 1 files\n')
            .exit(0),
        )
        self.expect_outcome(result=WARNINGS, state_string='check-webkit-style (warnings)')
        self.expect_property('warnings-count', 1)
        yield self.run_step()
        self.assertIn('warnings (1)', self.get_nth_step(0).logs)

    def test_failures_with_style_issues(self):
        self.setup_step(CheckStyle())
        self.setProperty('try-codebase', 'internal')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/check-webkit-style'],
                        )
            .log('stdio', stdout='''ERROR: Source/WebCore/layout/FloatingContext.cpp:36:  Code inside a namespace should not be indented.  [whitespace/indent] [4]
ERROR: Source/WebCore/layout/FormattingContext.h:94:  Weird number of spaces at line-start.  Are you using a 4-space indent?  [whitespace/indent] [3]
ERROR: Source/WebCore/layout/LayoutContext.cpp:52:  Place brace on its own line for function definitions.  [whitespace/braces] [4]
ERROR: Source/WebCore/layout/LayoutContext.cpp:55:  Extra space before last semicolon. If this should be an empty statement, use { } instead.  [whitespace/semicolon] [5]
ERROR: Source/WebCore/layout/LayoutContext.cpp:60:  Tab found; better to use spaces  [whitespace/tab] [1]
ERROR: Source/WebCore/layout/Verification.cpp:88:  Missing space before ( in while(  [whitespace/parens] [5]
Total errors found: 8 in 48 files''')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='8 style errors')
        return self.run_step()

    def test_failures_no_style_issues(self):
        self.setup_step(CheckStyle())
        self.setProperty('try-codebase', 'internal')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/check-webkit-style'],
                        )
            .log('stdio', stdout='Total errors found: 0 in 6 files')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='check-webkit-style')
        return self.run_step()

    def test_failures_no_changes(self):
        self.setup_step(CheckStyle())
        self.setProperty('try-codebase', 'internal')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/check-webkit-style'],
                        )
            .log('stdio', stdout='Total errors found: 0 in 0 files')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='check-webkit-style (failure)')
        return self.run_step()

    @defer.inlineCallbacks
    def test_failures_with_style_issues_no_stdio_log(self):
        self.setup_step(CheckStyle())
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')
        self.setProperty('sensitive', True)

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/check-webkit-style'],
                        )
            .update('stderr', 'ERROR: Source/WebCore/layout/FloatingContext.cpp:36:  Code inside a namespace should not be indented.  [whitespace/indent] [4]\n')
            .update('stderr', 'ERROR: Source/WebCore/layout/LayoutContext.cpp:60:  Tab found; better to use spaces  [whitespace/tab] [1]\n')
            .update('stdout', 'Total errors found: 2 in 5 files\n')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='2 style errors')
        yield self.run_step()
        self.assertNotIn('stdio', self.get_nth_step(0).logs)

    @defer.inlineCallbacks
    def test_no_style_issues_no_stdio_log(self):
        self.setup_step(CheckStyle())
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')
        self.setProperty('sensitive', True)

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/check-webkit-style'],
                        )
            .update('stdout', 'Total errors found: 0 in 6 files\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='check-webkit-style')
        yield self.run_step()
        self.assertNotIn('stdio', self.get_nth_step(0).logs)


class TestRunBindingsTests(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'bindings_test_results.json'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(RunBindingsTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/run-bindings-tests', f'--json-output={self.jsonFileName}'],
                        logfiles={'json': self.jsonFileName},
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed bindings tests')
        return self.run_step()

    def test_failure(self):
        self.setup_step(RunBindingsTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/run-bindings-tests', f'--json-output={self.jsonFileName}'],
                        logfiles={'json': self.jsonFileName},
                        )
            .log('stdio', stdout='FAIL: (JS) JSTestInterface.cpp')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='bindings-tests (failure)')
        return self.run_step()


class TestRunWebKitPerlTests(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(RunWebKitPerlTests())

    def test_success(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['perl', 'Tools/Scripts/test-webkitperl'],
                        timeout=120,
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed webkitperl tests')
        return self.run_step()

    def test_failure(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['perl', 'Tools/Scripts/test-webkitperl'],
                        timeout=120,
                        )
            .log('stdio', stdout='''Failed tests:  1-3, 5-7, 9, 11-13
Files=40, Tests=630,  4 wallclock secs ( 0.16 usr  0.09 sys +  2.78 cusr  0.64 csys =  3.67 CPU)
Result: FAIL
Failed 1/40 test programs. 10/630 subtests failed.''')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed webkitperl tests')
        return self.run_step()

    def test_flunks_build_on_failure(self):
        # A webkitperl-tests failure must flunk the whole build so the PR
        # goes red. Prior refactors silently flipped these off; keep them pinned.
        self.assertTrue(RunWebKitPerlTests.flunkOnFailure)
        self.assertTrue(RunWebKitPerlTests.haltOnFailure)


class TestRunWebKitPyTests(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'webkitpy_test_results.json'
        self.json_with_failure = '''{"failures": [{"name": "webkitpy.port.wpe_unittest.WPEPortTest.test_diff_image"}]}\n'''
        self.json_with_errros = '''{"failures": [],
"errors": [{"name": "webkitpy.style.checkers.cpp_unittest.WebKitStyleTest.test_os_version_checks"}, {"name": "webkitpy.port.win_unittest.WinPortTest.test_diff_image__missing_actual"}]}\n'''
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(RunWebKitPyTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/test-webkitpy', '--verbose', f'--json-output={self.jsonFileName}'],
                        logfiles={'json': self.jsonFileName},
                        timeout=120,
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed webkitpy tests')
        return self.run_step()

    def test_unexpected_failure(self):
        self.setup_step(RunWebKitPyTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/test-webkitpy', '--verbose', f'--json-output={self.jsonFileName}'],
                        logfiles={'json': self.jsonFileName},
                        timeout=120,
                        )
            .log('stdio', stdout='''Ran 1744 tests in 5.913s
FAILED (failures=1, errors=0)''')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='webkitpy-tests (failure)')
        return self.run_step()

    def test_failure(self):
        self.setup_step(RunWebKitPyTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/test-webkitpy', '--verbose', f'--json-output={self.jsonFileName}'],
                        logfiles={'json': self.jsonFileName},
                        timeout=120,
                        )
            .log('json', stdout=self.json_with_failure)
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Found 1 webkitpy test failure: webkitpy.port.wpe_unittest.WPEPortTest.test_diff_image')
        return self.run_step()

    def test_errors(self):
        self.setup_step(RunWebKitPyTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/test-webkitpy', '--verbose', f'--json-output={self.jsonFileName}'],
                        logfiles={'json': self.jsonFileName},
                        timeout=120,
                        )
            .log('json', stdout=self.json_with_errros)
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Found 2 webkitpy test failures: webkitpy.style.checkers.cpp_unittest.WebKitStyleTest.test_os_version_checks, webkitpy.port.win_unittest.WinPortTest.test_diff_image__missing_actual')
        return self.run_step()

    def test_lot_of_failures(self):
        self.setup_step(RunWebKitPyTests())
        json_with_failures = json.dumps({'failures': [{f'name': f'test{i}'} for i in range(1, 31)]})

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/test-webkitpy', '--verbose', f'--json-output={self.jsonFileName}'],
                        logfiles={'json': self.jsonFileName},
                        timeout=120,
                        )
            .log('json', stdout=json_with_failures)
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Found 30 webkitpy test failures: test1, test2, test3, test4, test5, test6, test7, test8, test9, test10 ...')
        return self.run_step()


class TestRunBuildbotCheckConfigForEWS(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(RunBuildbotCheckConfigForEWS())
        self.expectRemoteCommands(
            ExpectShell(workdir='build/Tools/CISupport/ews-build',
                        timeout=120,
                        log_environ=False,
                        command=['python3', '../buildbot-cmd', 'checkconfig'],
                        env={'LC_CTYPE': 'en_US.UTF-8'}
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed buildbot checkconfig')
        return self.run_step()

    def test_failure(self):
        self.setup_step(RunBuildbotCheckConfigForEWS())
        self.expectRemoteCommands(
            ExpectShell(workdir='build/Tools/CISupport/ews-build',
                        timeout=120,
                        log_environ=False,
                        command=['python3', '../buildbot-cmd', 'checkconfig'],
                        env={'LC_CTYPE': 'en_US.UTF-8'}
                        )
            .log('stdio', stdout='Configuration Errors:  builder(s) iOS-14-Debug-Build-EWS have no schedulers to drive them')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed buildbot checkconfig')
        return self.run_step()


class TestRunBuildbotCheckConfigForBuildWebKit(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(RunBuildbotCheckConfigForBuildWebKit())
        self.expectRemoteCommands(
            ExpectShell(workdir='build/Tools/CISupport/build-webkit-org',
                        timeout=120,
                        log_environ=False,
                        command=['python3', '../buildbot-cmd', 'checkconfig'],
                        env={'LC_CTYPE': 'en_US.UTF-8'}
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed buildbot checkconfig')
        return self.run_step()

    def test_failure(self):
        self.setup_step(RunBuildbotCheckConfigForBuildWebKit())
        self.expectRemoteCommands(
            ExpectShell(workdir='build/Tools/CISupport/build-webkit-org',
                        timeout=120,
                        log_environ=False,
                        command=['python3', '../buildbot-cmd', 'checkconfig'],
                        env={'LC_CTYPE': 'en_US.UTF-8'}
                        )
            .log('stdio', stdout='Configuration Errors:  builder(s) Apple-iOS-14-Release-Build have no schedulers to drive them')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed buildbot checkconfig')
        return self.run_step()


class TestRunEWSUnitTests(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(RunEWSUnitTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='build/Tools/CISupport',
                        timeout=120,
                        log_environ=False,
                        command=['python3', './run-tests', 'ews-build'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed EWS unit tests')
        return self.run_step()

    def test_failure(self):
        self.setup_step(RunEWSUnitTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='build/Tools/CISupport',
                        timeout=120,
                        log_environ=False,
                        command=['python3', './run-tests', 'ews-build'],
                        )
            .log('stdio', stdout='Unhandled Error. Traceback (most recent call last): Keys in cmd missing from expectation: [logfiles.json]')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed EWS unit tests')
        return self.run_step()


class TestRunResultsdbpyTests(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(RunResultsdbpyTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=900,
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/libraries/resultsdbpy/resultsdbpy/run-tests', '--verbose', '--no-selenium', '--fast-tests'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed resultsdbpy unit tests')
        return self.run_step()

    def test_failure(self):
        self.setup_step(RunResultsdbpyTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=900,
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/libraries/resultsdbpy/resultsdbpy/run-tests', '--verbose', '--no-selenium', '--fast-tests'],
                        )
            .log('stdio', stdout='FAILED (errors=5, skipped=224)')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed resultsdbpy unit tests')
        return self.run_step()


class TestRunBuildWebKitOrgUnitTests(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(RunBuildWebKitOrgUnitTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='build/Tools/CISupport',
                        timeout=120,
                        log_environ=False,
                        command=['python3', './run-tests', 'build-webkit-org'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed build.webkit.org unit tests')
        return self.run_step()

    def test_failure(self):
        self.setup_step(RunBuildWebKitOrgUnitTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='build/Tools/CISupport',
                        timeout=120,
                        log_environ=False,
                        command=['python3', './run-tests', 'build-webkit-org'],
                        )
            .log('stdio', stdout='Unhandled Error. Traceback (most recent call last): Keys in cmd missing from expectation: [logfiles.json]')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed build.webkit.org unit tests')
        return self.run_step()


class TestRunSharedUnitTests(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(RunSharedUnitTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='build/Tools/CISupport',
                        timeout=120,
                        log_environ=False,
                        command=['python3', './run-tests', 'Shared'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed Shared unit tests')
        return self.run_step()

    def test_failure(self):
        self.setup_step(RunSharedUnitTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='build/Tools/CISupport',
                        timeout=120,
                        log_environ=False,
                        command=['python3', './run-tests', 'Shared'],
                        )
            .log('stdio', stdout='Unhandled Error. Traceback (most recent call last): Keys in cmd missing from expectation: [logfiles.json]')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed Shared unit tests')
        return self.run_step()


class TestRunBuiltProductArchiveUnitTests(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(RunBuiltProductArchiveUnitTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='build/Tools/CISupport',
                        timeout=120,
                        log_environ=False,
                        command=['python3', './run-tests', 'built_product_archive_unittest'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed built-product-archive unit tests')
        return self.run_step()

    def test_failure(self):
        self.setup_step(RunBuiltProductArchiveUnitTests())
        self.expectRemoteCommands(
            ExpectShell(workdir='build/Tools/CISupport',
                        timeout=120,
                        log_environ=False,
                        command=['python3', './run-tests', 'built_product_archive_unittest'],
                        )
            .log('stdio', stdout='FAIL: test_windows_archive_includes_swift_runtime_libraries (built_product_archive_unittest.ArchiveBuiltProductTest)')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed built-product-archive unit tests')
        return self.run_step()


class TestKillOldProcesses(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(KillOldProcesses())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        command=['python3', 'Tools/CISupport/kill-old-processes', 'buildbot'],
                        log_environ=False,
                        timeout=120,
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Killed old processes')
        return self.run_step()

    def test_failure(self):
        self.setup_step(KillOldProcesses())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        command=['python3', 'Tools/CISupport/kill-old-processes', 'buildbot'],
                        log_environ=False,
                        timeout=120,
                        )
            .log('stdio', stdout='Unexpected error.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to kill old processes')
        return self.run_step()


class TestTriggerCrashLogSubmission(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(TriggerCrashLogSubmission())
        self.assertEqual(TriggerCrashLogSubmission.haltOnFailure, False)
        self.assertEqual(TriggerCrashLogSubmission.flunkOnFailure, False)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        command=['python3', 'Tools/CISupport/trigger-crash-log-submission'],
                        log_environ=False,
                        timeout=60,
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Triggered crash log submission')
        return self.run_step()

    def test_failure(self):
        self.setup_step(TriggerCrashLogSubmission())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        command=['python3', 'Tools/CISupport/trigger-crash-log-submission'],
                        log_environ=False,
                        timeout=60,
                        )
            .log('stdio', stdout='Unexpected error.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to trigger crash log submission')
        return self.run_step()


class TestWaitForCrashCollection(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(WaitForCrashCollection())
        self.assertEqual(WaitForCrashCollection.haltOnFailure, False)
        self.assertEqual(WaitForCrashCollection.flunkOnFailure, False)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        command=['python3', 'Tools/CISupport/wait-for-crash-collection', '--timeout', str(5 * 60)],
                        log_environ=False,
                        timeout=360,
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Crash collection has quiesced')
        return self.run_step()

    def test_failure(self):
        self.setup_step(WaitForCrashCollection())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        command=['python3', 'Tools/CISupport/wait-for-crash-collection', '--timeout', str(5 * 60)],
                        log_environ=False,
                        timeout=360,
                        )
            .log('stdio', stdout='Unexpected error.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Crash log collection process still running')
        return self.run_step()


class TestCleanBuild(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(CleanBuild())
        self.setProperty('fullPlatform', 'ios-11')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(log_environ=False, workdir='wkdir',
                        command=['python3', 'Tools/CISupport/clean-build', '--platform=ios-11', '--release'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Deleted WebKitBuild directory')
        return self.run_step()

    def test_failure(self):
        self.setup_step(CleanBuild())
        self.setProperty('fullPlatform', 'ios-simulator-11')
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(log_environ=False, workdir='wkdir',
                        command=['python3', 'Tools/CISupport/clean-build', '--platform=ios-simulator-11', '--debug'],
                        )
            .log('stdio', stdout='Unexpected error.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Deleted WebKitBuild directory (failure)')
        return self.run_step()


class TestCleanDerivedSources(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(CleanDerivedSources())
        self.setProperty('platform', 'gtk')
        self.setProperty('fullPlatform', 'gtk')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/clean-webkit', '--derived-sources-only'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Cleaned derived sources directories')
        return self.run_step()


class TestCleanUpGitIndexLock(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(CleanUpGitIndexLock())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=120,
                        log_environ=False,
                        command=['rm', '-f', '.git/index.lock'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Deleted .git/index.lock')
        return self.run_step()

    def test_success_different_workdir(self):
        self.setup_step(CleanUpGitIndexLock(workdir='build/OpenSource'))
        self.expectRemoteCommands(
            ExpectShell(workdir='build/OpenSource',
                        timeout=120,
                        log_environ=False,
                        command=['rm', '-f', '.git/index.lock'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Deleted .git/index.lock')
        return self.run_step()

    def test_success_ios(self):
        self.setup_step(CleanUpGitIndexLock())
        self.setProperty('platform', 'ios-16')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=120,
                        log_environ=False,
                        command=['rm', '-f', '.git/index.lock'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Deleted .git/index.lock')
        return self.run_step()

    def test_success_win(self):
        self.setup_step(CleanUpGitIndexLock())
        self.setProperty('platform', 'win')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=120,
                        log_environ=False,
                        command=['del', r'.git\index.lock'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Deleted .git/index.lock')
        return self.run_step()

    def test_failure(self):
        self.setup_step(CleanUpGitIndexLock())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=120,
                        log_environ=False,
                        command=['rm', '-f', '.git/index.lock'],
                        )
            .log('stdio', stdout='Unexpected error.')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Deleted .git/index.lock (failure)')
        return self.run_step()


class TestInstallGtkDependencies(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(InstallGtkDependencies())
        self.setProperty('configuration', 'release')
        self.assertEqual(InstallGtkDependencies.haltOnFailure, True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['perl', 'Tools/Scripts/update-webkitgtk-libs', '--release'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Updated gtk dependencies')
        return self.run_step()

    def test_failure(self):
        self.setup_step(InstallGtkDependencies())
        self.setProperty('configuration', 'release')
        self.assertEqual(InstallGtkDependencies.haltOnFailure, True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['perl', 'Tools/Scripts/update-webkitgtk-libs', '--release'],
                        )
            .log('stdio', stdout='Unexpected error.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Updated gtk dependencies (failure)')
        return self.run_step()


class TestInstallWpeDependencies(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(InstallWpeDependencies())
        self.setProperty('configuration', 'release')
        self.assertEqual(InstallWpeDependencies.haltOnFailure, True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['perl', 'Tools/Scripts/update-webkitwpe-libs', '--release'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Updated wpe dependencies')
        return self.run_step()

    def test_failure(self):
        self.setup_step(InstallWpeDependencies())
        self.setProperty('configuration', 'release')
        self.assertEqual(InstallWpeDependencies.haltOnFailure, True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['perl', 'Tools/Scripts/update-webkitwpe-libs', '--release'],
                        )
            .log('stdio', stdout='Unexpected error.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Updated wpe dependencies (failure)')
        return self.run_step()


class TestCompileWebKit(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'ios')
        self.setProperty('fullPlatform', 'ios-simulator-11')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --release -hideShellScriptEnvironment WK_VALIDATE_DEPENDENCIES=YES WK_ENABLE_SLOW_BUILD_VERIFICATION=YES --ios-simulator 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        return self.run_step()

    @defer.inlineCallbacks
    def test_success_reports_result_before_rebuilding_without_change(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('configuration', 'release')
        self.setProperty('triggers', ['mac-tahoe-release-tests-ews'])
        self.setProperty('rebuild_without_change_on_builder', True)
        added_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: added_steps.extend(steps))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --release -hideShellScriptEnvironment WK_VALIDATE_DEPENDENCIES=YES WK_ENABLE_SLOW_BUILD_VERIFICATION=YES 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        yield self.run_step()
        step_names = [type(step).__name__ for step in added_steps]
        self.assertIn('Trigger', step_names)
        self.assertEqual(step_names[step_names.index('Trigger') + 1:step_names.index('Trigger') + 3], ['ReportBuildResultBeforeBaseline', 'RevertAppliedChanges'])
        self.assertIn('CompileWebKitWithoutChange', step_names)

        for step in added_steps[step_names.index('ReportBuildResultBeforeBaseline') + 1:]:
            if isinstance(step, (RevertAppliedChanges, CompileWebKitWithoutChange, ArchiveBuiltProduct, UploadFileToS3)):
                self.assertEqual((step.flunkOnFailure, step.warnOnFailure, step.haltOnFailure), (False, True, True), type(step).__name__)

    @defer.inlineCallbacks
    def test_success_without_rebuild_does_not_report_result_early(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('configuration', 'release')
        self.setProperty('triggers', ['mac-tahoe-release-tests-ews'])
        added_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: added_steps.extend(steps))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --release -hideShellScriptEnvironment WK_VALIDATE_DEPENDENCIES=YES WK_ENABLE_SLOW_BUILD_VERIFICATION=YES 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        yield self.run_step()
        step_names = [type(step).__name__ for step in added_steps]
        self.assertIn('Trigger', step_names)
        self.assertNotIn('ReportBuildResultBeforeBaseline', step_names)
        self.assertNotIn('CompileWebKitWithoutChange', step_names)

    def test_skip_for_change_without_build_inputs(self):
        # DetermineChangeRelevance sets build_relevant on the merge queue.
        self.setup_step(CompileWebKit(skipUpload=True))
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('configuration', 'release')
        self.setProperty('build_relevant', False)
        self.expect_outcome(result=SKIPPED, state_string='Skipped compiling WebKit')
        return self.run_step()

    def test_success_for_change_with_build_inputs(self):
        self.setup_step(CompileWebKit(skipUpload=True))
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('configuration', 'release')
        self.setProperty('build_relevant', True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --release -hideShellScriptEnvironment WK_VALIDATE_DEPENDENCIES=YES WK_ENABLE_SLOW_BUILD_VERIFICATION=YES 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        return self.run_step()

    def test_success_cmake_mac(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('configuration', 'debug')
        self.setProperty('architecture', 'arm64')
        self.setProperty('additionalArguments', ['--cmake'])
        self.setProperty('builddir', 'BuildDir')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        env={'PATH': '/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin:/Applications/CMake.app/Contents/bin/:BuildDir'},
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --debug --cmake --architecture "arm64" 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        return self.run_step()

    def test_success_cmake_mac_swift_org_toolchain(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('configuration', 'debug')
        self.setProperty('architecture', 'arm64')
        self.setProperty('additionalArguments', ['--cmake'])
        self.setProperty('builddir', 'BuildDir')
        self.setProperty('swift_toolchain_identifier', 'org.swift.65202612071a')
        self.setProperty('xcode_toolchain', '/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        env={'PATH': '/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin:/Applications/CMake.app/Contents/bin/:BuildDir', 'TOOLCHAINS': 'org.swift.65202612071a'},
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --debug --cmake --architecture "arm64" --cmakeargs="-DCMAKE_C_COMPILER=/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin/clang -DCMAKE_ASM_COMPILER=/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin/clang -DCMAKE_CXX_COMPILER=/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin/clang++ -DCMAKE_OBJC_COMPILER=/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin/clang -DCMAKE_OBJCXX_COMPILER=/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin/clang++" 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        return self.run_step()

    def test_swift_org_toolchain_ignored_without_cmake(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('configuration', 'debug')
        self.setProperty('swift_toolchain_identifier', 'org.swift.65202612071a')
        self.setProperty('xcode_toolchain', '/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --debug -hideShellScriptEnvironment WK_VALIDATE_DEPENDENCIES=YES WK_ENABLE_SLOW_BUILD_VERIFICATION=YES 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        return self.run_step()

    def test_swift_org_toolchain_with_space_in_xcode_path(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('configuration', 'debug')
        self.setProperty('additionalArguments', ['--cmake'])
        self.setProperty('builddir', 'BuildDir')
        self.setProperty('swift_toolchain_identifier', 'org.swift.65202612071a')
        self.setProperty('xcode_toolchain', '/Applications/Xcode 27.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain')
        xcode = '/Applications/Xcode 27.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin'
        cmake_args = ' '.join(f"'-DCMAKE_{language}_COMPILER={xcode}/{compiler}'" for language, compiler in CompileWebKit.CMAKE_C_FAMILY_COMPILERS)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        env={'PATH': '/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin:/Applications/CMake.app/Contents/bin/:BuildDir', 'TOOLCHAINS': 'org.swift.65202612071a'},
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/build-webkit --debug --cmake --cmakeargs="{cmake_args}" 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        return self.run_step()

    def run_failing_swift_org_toolchain_build(self, changed_files):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('configuration', 'debug')
        self.setProperty('additionalArguments', ['--cmake'])
        self.setProperty('builddir', 'BuildDir')
        self.setProperty('github.number', 1234)
        self.setProperty('swift_toolchain_identifier', 'org.swift.65202612071a')
        self.setProperty('xcode_toolchain', '/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain')
        self.build.sources[''] = Mock(changes=[Mock(files=changed_files)])
        self.steps_added = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: self.steps_added.extend(steps))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', timeout=3600, log_environ=False,
                        env={'PATH': '/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin:/Applications/CMake.app/Contents/bin/:BuildDir', 'TOOLCHAINS': 'org.swift.65202612071a'},
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --debug --cmake --cmakeargs="' + ' '.join(f'-DCMAKE_{language}_COMPILER=/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin/{compiler}' for language, compiler in CompileWebKit.CMAKE_C_FAMILY_COMPILERS) + '" 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to compile WebKit')
        return self.run_step()

    @defer.inlineCallbacks
    def test_toolchain_change_failure_is_not_rebuilt_without_change(self):
        yield self.run_failing_swift_org_toolchain_build(['+++ Tools/CISupport/swift-toolchain-version', '+++ Source/WTF/wtf/Function.h'])
        self.assertEqual([step.name for step in self.steps_added], [AnalyzeCompileWebKitResults.name])

    @defer.inlineCallbacks
    def test_toolchain_removal_failure_is_not_rebuilt_without_change(self):
        yield self.run_failing_swift_org_toolchain_build(['--- Tools/CISupport/swift-toolchain-version'])
        self.assertEqual([step.name for step in self.steps_added], [AnalyzeCompileWebKitResults.name])

    @defer.inlineCallbacks
    def test_install_script_change_failure_is_not_rebuilt_without_change(self):
        yield self.run_failing_swift_org_toolchain_build(['+++ Tools/CISupport/install-swift-org-toolchain'])
        self.assertEqual([step.name for step in self.steps_added], [AnalyzeCompileWebKitResults.name])

    @defer.inlineCallbacks
    def test_other_failure_is_rebuilt_without_change(self):
        yield self.run_failing_swift_org_toolchain_build(['+++ Source/WTF/wtf/Function.h'])
        self.assertIn(CompileWebKitWithoutChange.name, [step.name for step in self.steps_added])
        self.assertEqual(self.steps_added[-1].name, AnalyzeCompileWebKitResults.name)

    def test_success_cmake_mac_build_only(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'arm64')
        self.setProperty('buildOnly', True)
        self.setProperty('deployment_target', '15.0')
        self.setProperty('additionalArguments', ['--cmake'])
        self.setProperty('builddir', 'BuildDir')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        env={'PATH': '/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin:/Applications/CMake.app/Contents/bin/:BuildDir'},
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --release --cmake --architecture "arm64" --dsym --cmakeargs="-DCMAKE_C_FLAGS=-gline-tables-only -DCMAKE_CXX_FLAGS=-gline-tables-only -DCMAKE_OBJC_FLAGS=-gline-tables-only -DCMAKE_OBJCXX_FLAGS=-gline-tables-only -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0" 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        return self.run_step()

    def test_success_architecture(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-monterey')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'x86_64 arm64')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --release --architecture "x86_64 arm64" -hideShellScriptEnvironment WK_VALIDATE_DEPENDENCIES=YES WK_ENABLE_SLOW_BUILD_VERIFICATION=YES 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        return self.run_step()

    def test_success_deployment_target(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-sequoia')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'arm64')
        self.setProperty('deployment_target', '15.4')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --release --architecture "arm64" -hideShellScriptEnvironment WK_VALIDATE_DEPENDENCIES=YES WK_ENABLE_SLOW_BUILD_VERIFICATION=YES MACOSX_DEPLOYMENT_TARGET=15.4 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        return self.run_step()

    def test_success_gtk(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'gtk')
        self.setProperty('fullPlatform', 'gtk')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['perl', 'Tools/Scripts/build-webkit', '--release', '--gtk'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        return self.run_step()

    def test_success_wpe(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'wpe')
        self.setProperty('fullPlatform', 'wpe')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['perl', 'Tools/Scripts/build-webkit', '--release', '--wpe'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        return self.run_step()

    def test_failure(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-monterey')
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --debug -hideShellScriptEnvironment WK_VALIDATE_DEPENDENCIES=YES WK_ENABLE_SLOW_BUILD_VERIFICATION=YES 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .log('stdio', stdout='1 error generated.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to compile WebKit')
        return self.run_step()

    @defer.inlineCallbacks
    def test_failure_adds_errors_log(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-sequoia')
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --debug -hideShellScriptEnvironment WK_VALIDATE_DEPENDENCIES=YES WK_ENABLE_SLOW_BUILD_VERIFICATION=YES 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .log('stdio', stdout='Compiling A.cpp\nA.cpp:1:1: error: no member named foo\nB.cpp:2:2: error: bar\n2 errors generated.\n')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to compile WebKit')
        yield self.run_step()
        self.assertEqual(
            self.get_nth_step(0).logs['errors'].stdout,
            'Compiling A.cpp\nA.cpp:1:1: error: no member named foo\nB.cpp:2:2: error: bar\n',
        )

    @defer.inlineCallbacks
    def test_success_has_no_errors_log(self):
        self.setup_step(CompileWebKit())
        self.setProperty('platform', 'gtk')
        self.setProperty('fullPlatform', 'gtk')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['perl', 'Tools/Scripts/build-webkit', '--release', '--gtk'],
                        )
            .log('stdio', stdout='Compiling A.cpp\nCompiling B.cpp\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        yield self.run_step()
        self.assertNotIn('errors', self.get_nth_step(0).logs)

    def setup_step_with_triggers(self, changed_files):
        self.setup_step(CompileWebKit())
        self.master.config = make_fast_skip_master_config({
            'wpe-wk2-tests-ews': relevance.LAYOUT_TESTS,
            'api-tests-wpe-ews': None,
            'jsc-tests-wpe-ews': relevance.JSC,
        })
        self.setProperty('platform', 'wpe')
        self.setProperty('fullPlatform', 'wpe')
        self.setProperty('configuration', 'release')
        self.setProperty('github.number', 1234)
        self.setProperty('triggers', ['wpe-wk2-tests-ews', 'api-tests-wpe-ews', 'jsc-tests-wpe-ews'])
        if changed_files is not None:
            self.build.sources[''] = Mock(changes=[Mock(files=changed_files)])
        self.steps_added = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: self.steps_added.extend(steps))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['perl', 'Tools/Scripts/build-webkit', '--release', '--wpe'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')

    def triggered_scheduler_names(self):
        triggers = [step for step in self.steps_added if isinstance(step, Trigger)]
        self.assertEqual(len(triggers), 1)
        return triggers[0].schedulerNames

    @defer.inlineCallbacks
    def test_triggers_irrelevant_testers_through_fast_skip_schedulers(self):
        self.setup_step_with_triggers(['+++ Source/WebCore/dom/Node.cpp'])
        yield self.run_step()
        self.assertEqual(self.triggered_scheduler_names(), ['wpe-wk2-tests-ews', 'api-tests-wpe-ews', 'jsc-tests-wpe-ews-fast'])

    @defer.inlineCallbacks
    def test_triggers_every_irrelevant_tester_through_fast_skip_schedulers(self):
        self.setup_step_with_triggers(['+++ Tools/TestWebKitAPI/Tests/WebKit/Foo.mm'])
        yield self.run_step()
        self.assertEqual(self.triggered_scheduler_names(), ['api-tests-wpe-ews', 'wpe-wk2-tests-ews-fast', 'jsc-tests-wpe-ews-fast'])

    @defer.inlineCallbacks
    def test_triggers_relevant_testers_normally(self):
        self.setup_step_with_triggers(['+++ Source/JavaScriptCore/runtime/JSObject.cpp'])
        yield self.run_step()
        self.assertEqual(self.triggered_scheduler_names(), ['wpe-wk2-tests-ews', 'api-tests-wpe-ews', 'jsc-tests-wpe-ews'])

    @defer.inlineCallbacks
    def test_triggers_every_tester_normally_without_a_change(self):
        # Force builds don't have a change.
        self.setup_step_with_triggers(None)
        yield self.run_step()
        self.assertEqual(self.triggered_scheduler_names(), ['wpe-wk2-tests-ews', 'api-tests-wpe-ews', 'jsc-tests-wpe-ews'])

    @defer.inlineCallbacks
    def test_triggers_every_tester_normally_without_changed_files(self):
        self.setup_step_with_triggers([])
        yield self.run_step()
        self.assertEqual(self.triggered_scheduler_names(), ['wpe-wk2-tests-ews', 'api-tests-wpe-ews', 'jsc-tests-wpe-ews'])


class TestCompileWebKitWithoutChange(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(CompileWebKitWithoutChange())
        self.setProperty('platform', 'ios')
        self.setProperty('fullPlatform', 'ios-simulator-11')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --release -hideShellScriptEnvironment WK_VALIDATE_DEPENDENCIES=YES WK_ENABLE_SLOW_BUILD_VERIFICATION=YES --ios-simulator 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled WebKit')
        return self.run_step()

    def test_failure(self):
        self.setup_step(CompileWebKitWithoutChange())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-monterey')
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --debug -hideShellScriptEnvironment WK_VALIDATE_DEPENDENCIES=YES WK_ENABLE_SLOW_BUILD_VERIFICATION=YES 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .log('stdio', stdout='1 error generated.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to compile WebKit')
        return self.run_step()

    @defer.inlineCallbacks
    def run_failure_with_follow_up_steps(self, step):
        self.setup_step(step)
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-monterey')
        self.setProperty('configuration', 'debug')
        added_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: added_steps.extend(steps))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-webkit --debug -hideShellScriptEnvironment WK_VALIDATE_DEPENDENCIES=YES WK_ENABLE_SLOW_BUILD_VERIFICATION=YES 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .log('stdio', stdout='1 error generated.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to compile WebKit')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        return added_steps

    @defer.inlineCallbacks
    def test_failure_uploads_build_log_when_halting(self):
        added_steps = yield self.run_failure_with_follow_up_steps(CompileWebKitWithoutChange(haltOnFailure=True))
        self.assertEqual([step.name for step in added_steps], ['generate-s3-url', 'upload-file-to-s3'])
        self.assertTrue(all(step.alwaysRun for step in added_steps))

    @defer.inlineCallbacks
    def test_failure_build_log_upload_does_not_always_run(self):
        added_steps = yield self.run_failure_with_follow_up_steps(CompileWebKitWithoutChange())
        self.assertEqual([step.name for step in added_steps], ['generate-s3-url', 'upload-file-to-s3'])
        self.assertFalse(any(step.alwaysRun for step in added_steps))


class TestAnalyzeCompileWebKitResults(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        GitHub.credentials = lambda user=None: ('webkit-commit-queue', 'password')
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()


    def test_pull_request_with_build_failure(self):
        previous_steps = [
            mock_step(CompileWebKit(), results=FAILURE),
            mock_step(CompileWebKitWithoutChange(), results=SUCCESS),
        ]
        self.setup_step(AnalyzeCompileWebKitResults(), previous_steps=previous_steps)
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.expect_outcome(result=FAILURE, state_string='Hash 7496f8ec for PR 1234 does not build (failure)')
        rc = self.run_step()
        self.expect_property('build_finish_summary', 'Hash 7496f8ec for PR 1234 does not build')
        return rc


    @expectedFailure
    def test_pr_with_main_failure(self):
        previous_steps = [
            mock_step(CompileWebKit(), results=FAILURE),
            mock_step(CompileWebKitWithoutChange(), results=FAILURE),
        ]
        self.setup_step(AnalyzeCompileWebKitResults(), previous_steps=previous_steps)
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.expect_outcome(result=FAILURE, state_string='Unable to build WebKit without PR, retrying build (failure)')
        return self.run_step()

    @expectedFailure
    def test_pr_with_branch_failure(self):
        previous_steps = [
            mock_step(CompileWebKit(), results=FAILURE),
            mock_step(CompileWebKitWithoutChange(), results=FAILURE),
        ]
        self.setup_step(AnalyzeCompileWebKitResults(), previous_steps=previous_steps)
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'safari-7614-branch')
        self.expect_outcome(result=FAILURE, state_string='Unable to build WebKit without PR, please check manually (failure)')
        return self.run_step()

    def setup_step_with_error_logs(self, error_logs, without_change_result=SUCCESS, jsc_only=False):
        compile_step = CompileJSC() if jsc_only else CompileWebKit()
        compile_without_change_step = CompileJSCWithoutChange() if jsc_only else CompileWebKitWithoutChange()
        previous_steps = [
            mock_step(compile_step, results=FAILURE),
            mock_step(compile_without_change_step, results=without_change_result),
        ]
        previous_steps[0].name = compile_step.name
        previous_steps[1].name = compile_without_change_step.name
        self.setup_step(AnalyzeCompileWebKitResults(), previous_steps=previous_steps)
        if jsc_only:
            self.setProperty('group', 'jsc')
            self.setProperty('platform', 'mac')
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.setProperty('workername', 'ews193')

        def get_results(step, name):
            step.error_logs[name] = error_logs.get(name)
            return defer.succeed(None)

        self.finished = []
        self.steps_added = []
        self.patch(AnalyzeCompileWebKitResults, 'getResults', get_results)
        self.patch(self.build, 'buildFinished', lambda text, results: self.finished.append((text, results)))
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: self.steps_added.extend(steps))

    @defer.inlineCallbacks
    def test_disk_full_in_build_with_change_is_retried(self):
        self.setup_step_with_error_logs({
            CompileWebKit.name: "error: unable to open output file 'WebKitBuild/SwiftExplicitPrecompiledModules/WebCore_Private.pcm': 'No space left on device'",
        })
        self.expect_outcome(result=FAILURE, state_string='Ran out of disk space, retrying build (failure)')
        yield self.run_step()
        self.assertEqual(self.finished, [(['Ran out of disk space, retrying build'], RETRY)])
        self.assertEqual(self.steps_added, [])
        self.build.workerforbuilder.worker.putInQuarantine.assert_called_once_with()
        self.assertEqual(len(self._emails_list), 1)
        self.assertIn('Subject: ews193 ran out of disk space while building WebKit', self._emails_list[0])

    @defer.inlineCallbacks
    def test_disk_full_in_build_without_change_is_retried(self):
        self.setup_step_with_error_logs({
            CompileWebKit.name: 'error: no member named isListMarker',
            CompileWebKitWithoutChange.name: 'error: CAS operation failed: No space left on device',
        }, without_change_result=FAILURE)
        self.setProperty('github.base.ref', 'safari-7614-branch')
        self.expect_outcome(result=FAILURE, state_string='Ran out of disk space, retrying build (failure)')
        yield self.run_step()
        self.assertEqual(self.finished, [(['Ran out of disk space, retrying build'], RETRY)])

    @defer.inlineCallbacks
    def test_disk_full_in_jsc_build_is_retried(self):
        self.setup_step_with_error_logs({CompileJSC.name: 'error: CAS operation failed: No space left on device'}, jsc_only=True)
        self.expect_outcome(result=FAILURE, state_string='Ran out of disk space, retrying build (failure)')
        yield self.run_step()
        self.assertEqual(self.finished, [(['Ran out of disk space, retrying build'], RETRY)])

    @defer.inlineCallbacks
    def test_disk_full_in_successful_build_without_change_still_blocks_pull_request(self):
        self.setup_step_with_error_logs({
            CompileWebKit.name: 'error: no member named isListMarker',
            CompileWebKitWithoutChange.name: 'error: CAS operation failed: No space left on device',
        })
        self.expect_outcome(result=FAILURE, state_string='Hash 7496f8ec for PR 1234 does not build (failure)')
        yield self.run_step()
        self.assertEqual(self.finished, [])
        self.assertEqual([step.name for step in self.steps_added], [BlockPullRequest.name])
        self.build.workerforbuilder.worker.putInQuarantine.assert_not_called()

    @defer.inlineCallbacks
    def test_disk_full_text_in_quoted_source_still_blocks_pull_request(self):
        self.setup_step_with_error_logs({
            CompileWebKit.name: "status.cc:42:5: error: use of undeclared identifier 'kNoSpace'\n    return \"No space left on device\";",
        })
        self.expect_outcome(result=FAILURE, state_string='Hash 7496f8ec for PR 1234 does not build (failure)')
        yield self.run_step()
        self.assertEqual([step.name for step in self.steps_added], [BlockPullRequest.name])

    @defer.inlineCallbacks
    def test_compile_errors_without_disk_full_still_block_pull_request(self):
        self.setup_step_with_error_logs({CompileWebKit.name: 'error: no member named isListMarker'})
        self.expect_outcome(result=FAILURE, state_string='Hash 7496f8ec for PR 1234 does not build (failure)')
        yield self.run_step()
        self.assertEqual(self.finished, [])
        self.assertEqual([step.name for step in self.steps_added], [BlockPullRequest.name])

    def test_filter_logs_containing_error(self):
        logs = 'In file included from WebCore/unified-sources/UnifiedSource263.cpp:4:\nImageBufferIOSurfaceBackend.cpp:108:30: error: definition of implicitly declared destructor'
        expected_output = 'ImageBufferIOSurfaceBackend.cpp:108:30: error: definition of implicitly declared destructor'
        output = AnalyzeCompileWebKitResults().filter_logs_containing_error(logs)
        self.assertEqual(expected_output, output)

    def test_filter_logs_containing_error_with_too_many_errors(self):
        logs = 'Error:1\nError:2\nerror:3\nerror:4\nerror:5\nrandom-string\nerror:6\nerror:7\nerror8\nerror:9\nerror:10\nerror:11\nerror:12\nerror:13'
        expected_output = 'error:3\nerror:4\nerror:5\nerror:6\nerror:7\nerror:9\nerror:10\nerror:11\nerror:12\nerror:13'
        output = AnalyzeCompileWebKitResults().filter_logs_containing_error(logs)
        self.assertEqual(expected_output, output)

    def test_filter_logs_containing_error_with_no_error(self):
        logs = 'CompileC /Volumes/Data/worker/macOS-Catalina-Release-Build-EWS'
        expected_output = ''
        output = AnalyzeCompileWebKitResults().filter_logs_containing_error(logs)
        self.assertEqual(expected_output, output)


class TestCompileJSC(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(CompileJSC())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-monterey')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-jsc --release WK_VALIDATE_DEPENDENCIES=YES WK_ENABLE_SLOW_BUILD_VERIFICATION=YES 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled JSC')
        return self.run_step()

    def test_failure(self):
        self.setup_step(CompileJSC())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-monterey')
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'perl Tools/Scripts/build-jsc --debug WK_VALIDATE_DEPENDENCIES=YES WK_ENABLE_SLOW_BUILD_VERIFICATION=YES 2>&1 | perl Tools/Scripts/filter-build-webkit -logfile build-log.txt'],
                        )
            .log('stdio', stdout='1 error generated.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to compile JSC')
        return self.run_step()


class TestCompileJSCWithoutChange(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(CompileJSCWithoutChange())
        self.setProperty('fullPlatform', 'jsc-only')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['perl', 'Tools/Scripts/build-jsc', '--release'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Compiled JSC')
        return self.run_step()

    def test_failure(self):
        self.setup_step(CompileJSCWithoutChange())
        self.setProperty('fullPlatform', 'jsc-only')
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=3600,
                        log_environ=False,
                        command=['perl', 'Tools/Scripts/build-jsc', '--debug'],
                        )
            .log('stdio', stdout='1 error generated.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to compile JSC')
        return self.run_step()


class TestRunJavaScriptCoreTests(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'jsc_results.json'
        self.jsc_masm_failure = '''{"allDFGTestsPassed":true,"allMasmTestsPassed":false,"allB3TestsPassed":true,"allAirTestsPassed":true,"stressTestFailures":[],"allApiTestsPassed":true}\n'''
        self.jsc_b3_and_stress_test_failure = '''{"allDFGTestsPassed":true,"allMasmTestsPassed":true,"allB3TestsPassed":false,"allAirTestsPassed":true,"allApiTestsPassed":true,"stressTestFailures":["stress/weakset-gc.js"]}\n'''
        self.jsc_dfg_air_and_stress_test_failure = '''{"allDFGTestsPassed":false,"allMasmTestsPassed":true,"allB3TestsPassed":true,"allAirTestsPassed":false,"allApiTestsPassed":true,"stressTestFailures":["stress/weakset-gc.js"]}\n'''
        self.jsc_single_stress_test_failure = '''{"allDFGTestsPassed":true,"allMasmTestsPassed":true,"allB3TestsPassed":true,"allAirTestsPassed":true,"stressTestFailures":["stress/switch-on-char-llint-rope.js.dfg-eager"],"allApiTestsPassed":true}\n'''
        self.jsc_multiple_stress_test_failures = '''{"allDFGTestsPassed":true,"allMasmTestsPassed":true,"allB3TestsPassed":true,"allAirTestsPassed":true,"stressTestFailures":["stress/switch-on-char-llint-rope.js.dfg-eager","stress/switch-on-char-llint-rope.js.dfg-eager-no-cjit-validate","stress/switch-on-char-llint-rope.js.eager-jettison-no-cjit","stress/switch-on-char-llint-rope.js.ftl-eager","stress/switch-on-char-llint-rope.js.ftl-eager-no-cjit","stress/switch-on-char-llint-rope.js.ftl-eager-no-cjit-b3o1","stress/switch-on-char-llint-rope.js.ftl-no-cjit-b3o0","stress/switch-on-char-llint-rope.js.ftl-no-cjit-no-inline-validate","stress/switch-on-char-llint-rope.js.ftl-no-cjit-no-put-stack-validate","stress/switch-on-char-llint-rope.js.ftl-no-cjit-small-pool","stress/switch-on-char-llint-rope.js.ftl-no-cjit-validate-sampling-profiler","stress/switch-on-char-llint-rope.js.no-cjit-collect-continuously","stress/switch-on-char-llint-rope.js.no-cjit-validate-phases","stress/switch-on-char-llint-rope.js.no-ftl"],"allApiTestsPassed":true}\n'''
        self.jsc_passed_with_flaky = '''{"allDFGTestsPassed":true,"allMasmTestsPassed":true,"allB3TestsPassed":true,"allAirTestsPassed":true,"stressTestFailures":[],"flakyAndPassed":{"stress/switch-on-char-llint-rope.js.default":{"P":"7","T":"10"}},"allApiTestsPassed":true}\n'''
        self.jsc_stress_test_failure_with_results = '''{"allDFGTestsPassed":true,"allMasmTestsPassed":true,"allB3TestsPassed":true,"allAirTestsPassed":true,"stressTestFailures":["stress/weakset-gc.js"],"allApiTestsPassed":true,"results":{"stress/weakset-gc.js":{"report":"REGRESSION","expected":"PASS","actual":"FAIL"}}}\n'''
        self.jsc_too_many_stress_test_failures_with_results = json.dumps({
            'allDFGTestsPassed': True,
            'allMasmTestsPassed': True,
            'allB3TestsPassed': True,
            'allAirTestsPassed': True,
            'allApiTestsPassed': True,
            'stressTestFailures': [f'stress/test-{i}.js' for i in range(RunJavaScriptCoreTests.FAILURE_THRESHOLD + 1)],
            'results': {'stress/test-0.js': {'report': 'REGRESSION', 'expected': 'PASS', 'actual': 'FAIL'}},
        }) + '\n'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self, platform=None, fullPlatform=None, configuration=None):
        self.setup_step(RunJavaScriptCoreTests())
        self.prefix = RunJavaScriptCoreTests.prefix
        self.command_extra = RunJavaScriptCoreTests.command_extra
        RunJavaScriptCoreTests.filter_failures_using_results_db = lambda self, stress_test_failures, binary_failures: ''
        if platform:
            self.setProperty('platform', platform)
        if fullPlatform:
            self.setProperty('fullPlatform', fullPlatform)
        if configuration:
            self.setProperty('configuration', configuration)

    def test_success(self):
        self.configureStep(platform='mac', fullPlatform='mac-highsierra', configuration='release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1 * 60 * 60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/run-javascriptcore-tests --no-build --no-fail-fast --json-output={self.jsonFileName} --release --treat-failing-as-flaky=0.6,10,200 --max-timeout 800 2>&1 | Tools/Scripts/filter-test-logs jsc'],
                        logfiles={'json': self.jsonFileName},
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed JSC tests')
        return self.run_step()

    def test_remote_success(self):
        self.configureStep(platform='jsc-only', fullPlatform='jsc-only', configuration='release')
        self.setProperty('remotes', 'remote-machines.json')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1 * 60 * 60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/run-javascriptcore-tests --no-build --no-fail-fast --json-output={self.jsonFileName} --release --remote-config-file=remote-machines.json --no-testmasm --no-testair --no-testb3 --no-testdfg --no-testapi --memory-limited --verbose --jsc-only --treat-failing-as-flaky=0.6,10,200 --max-timeout 800 2>&1 | Tools/Scripts/filter-test-logs jsc'],
                        logfiles={'json': self.jsonFileName},
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed JSC tests')
        return self.run_step()

    def test_failure(self):
        self.configureStep(platform='mac', fullPlatform='mac-highsierra', configuration='debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1 * 60 * 60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/run-javascriptcore-tests --no-build --no-fail-fast --json-output={self.jsonFileName} --debug --treat-failing-as-flaky=0.6,10,200 --max-timeout 800 2>&1 | Tools/Scripts/filter-test-logs jsc'],
                        logfiles={'json': self.jsonFileName},
                        )
            .log('stdio', stdout='9 failures found.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='jscore-tests (failure)')
        return self.run_step()

    @expectedFailure
    def test_single_stress_test_failure(self):
        self.configureStep(platform='mac', fullPlatform='mac-highsierra', configuration='debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1 * 60 * 60,
                        logfiles={'json': self.jsonFileName},
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/run-javascriptcore-tests --no-build --no-fail-fast --json-output={self.jsonFileName} --debug --treat-failing-as-flaky=0.6,10,200 --max-timeout 800 2>&1 | Tools/Scripts/filter-test-logs jsc'],
                        )
            .exit(2)
            .log('json', stdout=self.jsc_single_stress_test_failure),
        )
        self.expect_outcome(result=FAILURE, state_string='Found 1 jsc stress test failure: stress/switch-on-char-llint-rope.js.dfg-eager')
        rc = self.run_step()
        self.expect_property(self.prefix + 'stress_test_failures', ['stress/switch-on-char-llint-rope.js.dfg-eager'])
        self.expect_property(self.prefix + 'binary_failures', None)
        return rc

    @expectedFailure
    def test_lot_of_stress_test_failure(self):
        self.configureStep(platform='mac', fullPlatform='mac-highsierra', configuration='debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1 * 60 * 60,
                        logfiles={'json': self.jsonFileName},
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/run-javascriptcore-tests --no-build --no-fail-fast --json-output={self.jsonFileName} --debug --treat-failing-as-flaky=0.6,10,200 --max-timeout 800 2>&1 | Tools/Scripts/filter-test-logs jsc'],
                        )
            .exit(2)
            .log('json', stdout=self.jsc_multiple_stress_test_failures),
        )
        self.expect_outcome(result=FAILURE, state_string='Found 14 jsc stress test failures: stress/switch-on-char-llint-rope.js.dfg-eager, stress/switch-on-char-llint-rope.js.dfg-eager-no-cjit-validate, stress/switch-on-char-llint-rope.js.eager-jettison-no-cjit, stress/switch-on-char-llint-rope.js.ftl-eager, stress/switch-on-char-llint-rope.js.ftl-eager-no-cjit ...')
        rc = self.run_step()
        self.expect_property(self.prefix + 'stress_test_failures', ["stress/switch-on-char-llint-rope.js.dfg-eager", "stress/switch-on-char-llint-rope.js.dfg-eager-no-cjit-validate", "stress/switch-on-char-llint-rope.js.eager-jettison-no-cjit", "stress/switch-on-char-llint-rope.js.ftl-eager", "stress/switch-on-char-llint-rope.js.ftl-eager-no-cjit", "stress/switch-on-char-llint-rope.js.ftl-eager-no-cjit-b3o1", "stress/switch-on-char-llint-rope.js.ftl-no-cjit-b3o0", "stress/switch-on-char-llint-rope.js.ftl-no-cjit-no-inline-validate", "stress/switch-on-char-llint-rope.js.ftl-no-cjit-no-put-stack-validate", "stress/switch-on-char-llint-rope.js.ftl-no-cjit-small-pool", "stress/switch-on-char-llint-rope.js.ftl-no-cjit-validate-sampling-profiler", "stress/switch-on-char-llint-rope.js.no-cjit-collect-continuously", "stress/switch-on-char-llint-rope.js.no-cjit-validate-phases", "stress/switch-on-char-llint-rope.js.no-ftl"])
        self.expect_property(self.prefix + 'binary_failures', None)
        return rc

    @expectedFailure
    def test_masm_failure(self):
        self.configureStep(platform='mac', fullPlatform='mac-highsierra', configuration='debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1 * 60 * 60,
                        logfiles={'json': self.jsonFileName},
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/run-javascriptcore-tests --no-build --no-fail-fast --json-output={self.jsonFileName} --debug --treat-failing-as-flaky=0.6,10,200 --max-timeout 800 2>&1 | Tools/Scripts/filter-test-logs jsc'],
                        )
            .exit(2)
            .log('json', stdout=self.jsc_masm_failure),
        )
        self.expect_outcome(result=FAILURE, state_string='JSC test binary failure: testmasm')
        rc = self.run_step()
        self.expect_property(self.prefix + 'stress_test_failures', None)
        self.expect_property(self.prefix + 'binary_failures', ['testmasm'])
        return rc

    def test_b3_and_stress_test_failure(self):
        self.configureStep(platform='mac', fullPlatform='mac-highsierra', configuration='release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1 * 60 * 60,
                        logfiles={'json': self.jsonFileName},
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/run-javascriptcore-tests --no-build --no-fail-fast --json-output={self.jsonFileName} --release --treat-failing-as-flaky=0.6,10,200 --max-timeout 800 2>&1 | Tools/Scripts/filter-test-logs jsc'],
                        )
            .exit(2)
            .log('json', stdout=self.jsc_b3_and_stress_test_failure),
        )
        self.expect_outcome(result=FAILURE, state_string='Found 1 jsc stress test failure: stress/weakset-gc.js, JSC test binary failure: testb3')
        rc = self.run_step()
        self.expect_property(self.prefix + 'stress_test_failures', ['stress/weakset-gc.js'])
        self.expect_property(self.prefix + 'binary_failures', ['testb3'])
        return rc

    def test_dfg_air_and_stress_test_failure(self):
        self.configureStep(platform='jsc-only', fullPlatform='jsc-only', configuration='release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1 * 60 * 60,
                        logfiles={'json': self.jsonFileName},
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/run-javascriptcore-tests --no-build --no-fail-fast --json-output={self.jsonFileName} --release --memory-limited --verbose --jsc-only --treat-failing-as-flaky=0.6,10,200 --max-timeout 800 2>&1 | Tools/Scripts/filter-test-logs jsc'],
                        )
            .exit(2)
            .log('json', stdout=self.jsc_dfg_air_and_stress_test_failure),
        )
        self.expect_outcome(result=FAILURE, state_string='Found 1 jsc stress test failure: stress/weakset-gc.js, JSC test binary failures: testair, testdfg')
        rc = self.run_step()
        self.expect_property(self.prefix + 'stress_test_failures', ['stress/weakset-gc.js'])
        self.expect_property(self.prefix + 'binary_failures', ['testair', 'testdfg'])
        return rc

    @expectedFailure
    def test_success_with_flaky(self):
        self.configureStep(platform='jsc-only', fullPlatform='jsc-only', configuration='release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1 * 60 * 60,
                        logfiles={'json': self.jsonFileName},
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/run-javascriptcore-tests --no-build --no-fail-fast --json-output={self.jsonFileName} --release --memory-limited --verbose --jsc-only --treat-failing-as-flaky=0.6,10,200 --max-timeout 800 2>&1 | Tools/Scripts/filter-test-logs jsc'],
                        )
            .exit(0)
            .log('json', stdout=self.jsc_passed_with_flaky),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed JSC tests (1 flaky)')
        rc = self.run_step()
        self.expect_property(self.prefix + 'flaky_and_passed', {'stress/switch-on-char-llint-rope.js.default': {'P': '7', 'T': '10'}})
        self.expect_property(self.prefix + 'stress_test_failures', None)
        self.expect_property(self.prefix + 'binary_test_failures', None)
        return rc

    def test_stress_test_failure_with_results(self) -> defer.Deferred:
        self.configureStep(platform='mac', fullPlatform='mac-highsierra', configuration='release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1 * 60 * 60,
                        logfiles={'json': self.jsonFileName},
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/run-javascriptcore-tests --no-build --no-fail-fast --json-output={self.jsonFileName} --release --treat-failing-as-flaky=0.6,10,200 --max-timeout 800 2>&1 | Tools/Scripts/filter-test-logs jsc'],
                        )
            .exit(2)
            .log('json', stdout=self.jsc_stress_test_failure_with_results),
        )
        self.expect_outcome(result=FAILURE, state_string='Found 1 jsc stress test failure: stress/weakset-gc.js')
        rc = self.run_step()
        self.expect_property(self.prefix + 'stress_test_failures', ['stress/weakset-gc.js'])
        self.expect_property(self.prefix + 'results', {'stress/weakset-gc.js': {'report': 'REGRESSION', 'expected': 'PASS', 'actual': 'FAIL'}})
        return rc

    def test_too_many_stress_test_failures_does_not_set_results(self) -> defer.Deferred:
        self.configureStep(platform='mac', fullPlatform='mac-highsierra', configuration='release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=1 * 60 * 60,
                        logfiles={'json': self.jsonFileName},
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/run-javascriptcore-tests --no-build --no-fail-fast --json-output={self.jsonFileName} --release --treat-failing-as-flaky=0.6,10,200 --max-timeout 800 2>&1 | Tools/Scripts/filter-test-logs jsc'],
                        )
            .exit(2)
            .log('json', stdout=self.jsc_too_many_stress_test_failures_with_results),
        )
        self.expect_outcome(result=FAILURE, state_string='Found 1001 jsc stress test failures: stress/test-0.js, stress/test-1.js, stress/test-2.js, stress/test-3.js, stress/test-4.js ...')
        rc = self.run_step()
        self.expect_no_property(self.prefix + 'results')
        return rc


class TestRunJavaScriptCoreTestsResultsDBIgnoreBranch(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self) -> defer.Deferred:
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self) -> defer.Deferred:
        return self.tear_down_test_build_step()

    def _configure(self) -> RunJavaScriptCoreTests:
        self.setup_step(RunJavaScriptCoreTests())
        step = self.get_nth_step(0)
        step.countFailures = lambda: 0
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-highsierra')
        self.setProperty('configuration', 'release')
        self.steps_added = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: self.steps_added.append(steps))
        return step

    class _FailedCmd:
        def results(self) -> int:
            return FAILURE

    def test_flaky_verdict_takes_the_ignore_branch(self) -> None:
        step = self._configure()
        step.stressTestFailures_filtered = []
        step.binaryFailures_filtered = []
        step.pre_existing_flakes_in_results_db = {'stress/flaky.js': 'CleanTree'}

        rc = step.evaluateCommand(self._FailedCmd())

        self.assertEqual(rc, WARNINGS)
        self.assertEqual(self.getProperty('build_summary'), 'Ignored pre-existing flakes: stress/flaky.js')
        self.assertEqual(self.build.results, SUCCESS)
        self.assertEqual(self.steps_added, [])

    def test_pre_existing_failure_still_takes_the_ignore_branch(self) -> None:
        # Regression guard: the message used to be hand-built here ("Ignored pre-existing failure: ...")
        # and now comes from the shared results_db_ignore_message() helper, which pluralizes
        # "failures".
        step = self._configure()
        step.stressTestFailures_filtered = []
        step.binaryFailures_filtered = []
        step.pre_existing_failures_in_results_db = ['stress/pre-existing.js']

        rc = step.evaluateCommand(self._FailedCmd())

        self.assertEqual(rc, WARNINGS)
        self.assertEqual(self.getProperty('build_summary'), 'Ignored pre-existing failures: stress/pre-existing.js')
        self.assertEqual(self.build.results, SUCCESS)
        self.assertEqual(self.steps_added, [])

    def test_unexcused_flaky_verdict_takes_the_normal_failure_path(self) -> None:
        # A flaky verdict outside INCLUDED_FLAKY_VERDICTS leaves stressTestFailures_filtered
        # non-empty, so the ignore branch must not fire even though pre_existing_flakes_in_results_db
        # is populated.
        step = self._configure()
        step.stressTestFailures_filtered = ['stress/flaky.js']
        step.binaryFailures_filtered = []
        step.pre_existing_flakes_in_results_db = {'stress/flaky.js': 'BetweenBuilds'}

        rc = step.evaluateCommand(self._FailedCmd())

        self.assertEqual(rc, FAILURE)
        self.assertEqual(len(self.steps_added), 1)
        step_names = [added.name for added in self.steps_added[0] if hasattr(added, 'name')]
        self.assertIn(RunJSCTestsWithoutChange.name, step_names)
        self.assertIn(AnalyzeJSCTestsResults.name, step_names)

    def test_getResultSummary_reports_the_ignore_message_instead_of_the_raw_failures(self) -> None:
        step = self._configure()
        step.results = WARNINGS
        step.stressTestFailures = ['stress/flaky.js']
        step.stressTestFailures_filtered = []
        step.binaryFailures = []
        step.binaryFailures_filtered = []
        step.pre_existing_flakes_in_results_db = {'stress/flaky.js': 'CleanTree'}

        summary = step.getResultSummary()

        self.assertEqual(summary, {'step': 'Ignored pre-existing flakes: stress/flaky.js'})

    def test_getResultSummary_still_reports_raw_failures_when_not_excused(self) -> None:
        step = self._configure()
        step.results = FAILURE
        step.stressTestFailures = ['stress/flaky.js']
        step.stressTestFailures_filtered = ['stress/flaky.js']
        step.binaryFailures = []
        step.binaryFailures_filtered = []

        summary = step.getResultSummary()

        self.assertEqual(summary, {'step': 'Found 1 jsc stress test failure: stress/flaky.js'})


class TestRunJSCTestsWithoutChange(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'jsc_results.json'
        self.command_extra = RunJSCTestsWithoutChange.command_extra
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(RunJSCTestsWithoutChange())
        self.setProperty('fullPlatform', 'jsc-only')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/run-javascriptcore-tests --no-build --no-fail-fast --json-output={self.jsonFileName} --release --treat-failing-as-flaky=0.6,10,200 --max-timeout 800 2>&1 | Tools/Scripts/filter-test-logs jsc'],
                        logfiles={'json': self.jsonFileName},
                        timeout=1 * 60 * 60,
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='jscore-tests')
        return self.run_step()

    def test_failure(self):
        self.setup_step(RunJSCTestsWithoutChange())
        self.setProperty('fullPlatform', 'jsc-only')
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/run-javascriptcore-tests --no-build --no-fail-fast --json-output={self.jsonFileName} --debug --treat-failing-as-flaky=0.6,10,200 --max-timeout 800 2>&1 | Tools/Scripts/filter-test-logs jsc'],
                        logfiles={'json': self.jsonFileName},
                        timeout=1 * 60 * 60,
                        )
            .log('stdio', stdout='9 failures found.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='jscore-tests (failure)')
        return self.run_step()

    def test_a_clean_tree_failure_does_not_clobber_the_with_change_filtered_properties(self) -> defer.Deferred:
        self.setup_step(RunJSCTestsWithoutChange())
        self.setProperty('fullPlatform', 'jsc-only')
        self.setProperty('configuration', 'debug')
        self.setProperty('jsc_stress_test_failures_filtered', ['stress/force-error.js.bytecode-cache'])
        self.setProperty('jsc_binary_failures_filtered', ['testapi'])
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)

        def fake_filter(stress_test_failures: list, binary_failures: list) -> defer.Deferred:
            step.stressTestFailures_filtered = ['stress/weakset-gc.js']
            step.binaryFailures_filtered = ['testb3']
            return defer.succeed(None)

        step.filter_failures_using_results_db = fake_filter
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'perl Tools/Scripts/run-javascriptcore-tests --no-build --no-fail-fast --json-output={self.jsonFileName} --debug --treat-failing-as-flaky=0.6,10,200 --max-timeout 800 2>&1 | Tools/Scripts/filter-test-logs jsc'],
                        logfiles={'json': self.jsonFileName},
                        timeout=1 * 60 * 60,
                        )
            .log('json', stdout='''{"allDFGTestsPassed":true,"allMasmTestsPassed":true,"allB3TestsPassed":false,"allAirTestsPassed":true,"allApiTestsPassed":true,"stressTestFailures":["stress/weakset-gc.js"]}\n''')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Found 1 jsc stress test failure: stress/weakset-gc.js, JSC test binary failure: testb3')
        rc = self.run_step()
        self.expect_property('jsc_stress_test_failures_filtered', ['stress/force-error.js.bytecode-cache'])
        self.expect_property('jsc_binary_failures_filtered', ['testapi'])
        self.expect_property('jsc_clean_tree_stress_test_failures_filtered', ['stress/weakset-gc.js'])
        self.expect_property('jsc_clean_tree_binary_failures_filtered', ['testb3'])
        return rc

    @defer.inlineCallbacks
    def test_does_not_excuse_a_flaky_verdict(self) -> Generator[Any, Any, None]:
        # AnalyzeJSCTestsResults deliberately ignores the clean-tree run's own filtered/results-db
        # properties (see test_pre_existing_flaky_stress_failure_is_not_blamed_on_the_author), so a
        # clean-tree flaky verdict must never remove a failure from stressTestFailures_filtered.
        self.setup_step(RunJSCTestsWithoutChange())
        step = self.get_nth_step(0)
        self.assertEqual(step.INCLUDED_FLAKY_VERDICTS, ())
        self.setProperty('fullPlatform', 'jsc-only')
        self.setProperty('configuration', 'debug')
        self.setProperty('platform', 'mac')
        step._addToLog = lambda logName, message: defer.succeed(None)
        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(
            lambda cls, test, **kwargs: defer.succeed({
                'is_existing_failure': False, 'pass_rate': 100, 'raw_data': {}, 'logs': '', 'request_failed': False,
            })))
        self.patch(ResultsDatabase, 'has_commit', classmethod(lambda cls, commit=None: defer.succeed(False)))
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(lambda cls, tests, **kwargs: defer.succeed((
            {test: FlakyVerdict(flaky_type='CleanTree') for test in tests}, ''))))

        yield step.filter_failures_using_results_db(['stress/flaky.js'], [])

        self.assertEqual(step.stressTestFailures_filtered, ['stress/flaky.js'])
        self.assertEqual(step.pre_existing_flakes_in_results_db, {'stress/flaky.js': 'CleanTree'})


class TestAnalyzeJSCTestsResults(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(AnalyzeJSCTestsResults())
        self.setProperty('jsc_stress_test_failures', [])
        self.setProperty('jsc_binary_failures', [])
        self.setProperty('jsc_flaky_and_passed', {})
        self.setProperty('jsc_clean_tree_stress_test_failures', [])
        self.setProperty('jsc_clean_tree_binary_failures', [])
        self.setProperty('jsc_clean_tree_flaky_and_passed', {})

    def test_single_new_stress_failure(self):
        self.configureStep()
        self.setProperty('jsc_stress_test_failures', ['stress/force-error.js.bytecode-cache'])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new JSC stress test failure: stress/force-error.js.bytecode-cache (failure)')
        return self.run_step()

    def test_single_new_binary_failure(self):
        self.configureStep()
        self.setProperty('jsc_binary_failures', ['testmasm'])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new JSC binary failure: testmasm (failure)')
        return self.run_step()

    def test_multiple_new_stress_failure(self):
        self.configureStep()
        self.setProperty('jsc_stress_test_failures', [f'test{i}' for i in range(0, 30)])
        self.expect_outcome(result=FAILURE, state_string='Found 30 new JSC stress test failures: test0, test1, test10, test11, test12, test13, test14, test15, test16, test17 ... (failure)')
        return self.run_step()

    def test_multiple_new_binary_failure(self):
        self.configureStep()
        self.setProperty('jsc_binary_failures', ['testmasm', 'testair', 'testb3', 'testdfg', 'testapi'])
        self.expect_outcome(result=FAILURE, state_string='Found 5 new JSC binary failures: testair, testapi, testb3, testdfg, testmasm (failure)')
        return self.run_step()

    def test_new_stress_and_binary_failure(self):
        self.configureStep()
        self.setProperty('jsc_stress_test_failures', ['es6.yaml/es6/Set_iterator_closing.js.default'])
        self.setProperty('jsc_binary_failures', ['testmasm'])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new JSC binary failure: testmasm, Found 1 new JSC stress test failure: es6.yaml/es6/Set_iterator_closing.js.default (failure)')
        return self.run_step()

    def test_stress_failure_on_clean_tree(self):
        self.configureStep()
        self.setProperty('jsc_stress_test_failures', ['stress/force-error.js.default'])
        self.setProperty('jsc_clean_tree_stress_test_failures', ['stress/force-error.js.default'])
        self.expect_outcome(result=SUCCESS, state_string='Passed JSC tests')
        return self.run_step()

    def test_binary_failure_on_clean_tree(self):
        self.configureStep()
        self.setProperty('jsc_binary_failures', ['testdfg'])
        self.setProperty('jsc_rerun_binary_failures', ['testdfg'])
        self.setProperty('jsc_clean_tree_binary_failures', ['testdfg'])
        self.expect_outcome(result=SUCCESS, state_string='Passed JSC tests')
        return self.run_step()

    def test_stress_and_binary_failure_on_clean_tree(self):
        self.configureStep()
        self.setProperty('jsc_stress_test_failures', ['es6.yaml/es6/Set_iterator_closing.js.default'])
        self.setProperty('jsc_binary_failures', ['testair'])
        self.setProperty('jsc_clean_tree_stress_test_failures', ['es6.yaml/es6/Set_iterator_closing.js.default'])
        self.setProperty('jsc_clean_tree_binary_failures', ['testair'])
        self.expect_outcome(result=SUCCESS, state_string='Passed JSC tests')
        return self.run_step()

    def test_flaky_and_consistent_stress_failures(self):
        self.configureStep()
        self.setProperty('jsc_stress_test_failures', ['test1'])
        self.setProperty('jsc_flaky_and_passed', {'test2': {'P': '7', 'T': '10'}})
        self.expect_outcome(result=FAILURE, state_string='Found 1 new JSC stress test failure: test1 (failure)')
        return self.run_step()

    def test_flaky_and_consistent_failures_with_clean_tree_failures(self):
        self.configureStep()
        self.setProperty('jsc_stress_test_failures', ['test1'])
        self.setProperty('jsc_flaky_and_passed', {'test2': {'P': 7, 'T': 10}})
        self.setProperty('jsc_clean_tree_stress_test_failures', ['test1'])
        self.expect_outcome(result=SUCCESS, state_string='Passed JSC tests')
        return self.run_step()

    def test_unexpected_infra_issue(self):
        self.configureStep()
        self.setProperty('jsc_stress_test_failures', [])
        self.setProperty('jsc_clean_tree_stress_test_failures', [])
        self.setProperty('clean_tree_run_status', FAILURE)
        self.expect_outcome(result=RETRY, state_string='Unexpected infrastructure issue, retrying build (retry)')
        return self.run_step()

    def test_change_breaking_jsc_test_suite(self):
        self.configureStep()
        self.setProperty('jsc_stress_test_failures', [])
        self.setProperty('jsc_flaky_and_passed', {})
        self.setProperty('jsc_clean_tree_stress_test_failures', [])
        self.setProperty('jsc_clean_tree_flaky_and_passed', {})
        self.setProperty('clean_tree_run_status', SUCCESS)
        self.expect_outcome(result=FAILURE, state_string='Found unexpected failure with change (failure)')
        return self.run_step()

    def test_pre_existing_flaky_stress_failure_is_not_blamed_on_the_author(self) -> None:
        # The flaky test failed with the change and passed on the clean tree, so subtracting the
        # clean-tree failures cannot explain it away; only the results-db filtering can.
        self.configureStep()
        self.setProperty('jsc_stress_test_failures', ['stress/dfg-osr-entry-hoisted-clobber.js.default', 'stress/force-error.js.bytecode-cache'])
        self.setProperty('jsc_stress_test_failures_filtered', ['stress/force-error.js.bytecode-cache'])
        self.setProperty('jsc_clean_tree_stress_test_failures', ['stress/force-error.js.bytecode-cache'])
        self.expect_outcome(result=SUCCESS, state_string='Passed JSC tests')
        return self.run_step()

    def test_pre_existing_flaky_binary_failure_is_not_blamed_on_the_author(self) -> None:
        self.configureStep()
        self.setProperty('jsc_binary_failures', ['testapi', 'testdfg'])
        self.setProperty('jsc_binary_failures_filtered', ['testdfg'])
        self.setProperty('jsc_clean_tree_binary_failures', ['testdfg'])
        self.expect_outcome(result=SUCCESS, state_string='Passed JSC tests')
        return self.run_step()

    def test_new_failure_is_still_reported_when_the_filtered_lists_are_set(self) -> None:
        self.configureStep()
        self.setProperty('jsc_stress_test_failures', ['stress/dfg-osr-entry-hoisted-clobber.js.default', 'stress/force-error.js.bytecode-cache'])
        self.setProperty('jsc_stress_test_failures_filtered', ['stress/force-error.js.bytecode-cache'])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new JSC stress test failure: stress/force-error.js.bytecode-cache (failure)')
        return self.run_step()

    def test_raw_failures_are_used_when_the_filtered_properties_are_absent(self) -> None:
        # RunJavaScriptCoreTests only sets the filtered properties for builds against the default
        # branch, so the raw lists still have to drive the verdict on every other branch.
        self.configureStep()
        self.setProperty('jsc_stress_test_failures', ['stress/dfg-osr-entry-hoisted-clobber.js.default'])
        self.setProperty('jsc_binary_failures', ['testapi'])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new JSC binary failure: testapi, Found 1 new JSC stress test failure: stress/dfg-osr-entry-hoisted-clobber.js.default (failure)')
        return self.run_step()


class TestFilterJSCTestFailuresUsingResultsDB(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self) -> defer.Deferred:
        self.longMessage = True
        self.queried = []
        self.flake_queries = []
        return self.setup_test_build_step()

    def tearDown(self) -> defer.Deferred:
        return self.tear_down_test_build_step()

    def patch_flaky_verdicts(self, verdicts: dict) -> None:
        def fake_flaky_verdicts_for(cls, tests: list, **kwargs) -> defer.Deferred:
            self.flake_queries.append((list(tests), kwargs))
            return defer.succeed(({test: verdicts.get(test, FlakyVerdict()) for test in tests}, ''))

        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(fake_flaky_verdicts_for))

    def configureStep(self, pre_existing: set) -> RunJavaScriptCoreTests:
        self.setup_step(RunJavaScriptCoreTests())
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')

        def fake_is_pre_existing(cls, test: str, **kwargs) -> defer.Deferred:
            self.queried.append(test)
            return defer.succeed({
                'is_existing_failure': test in pre_existing,
                'pass_rate': 0 if test in pre_existing else 100,
                'raw_data': {},
                'logs': '',
                'request_failed': False,
            })

        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(fake_is_pre_existing))
        self.patch(ResultsDatabase, 'has_commit', classmethod(lambda cls, commit=None: defer.succeed(False)))
        self.patch_flaky_verdicts({})
        return step

    @defer.inlineCallbacks
    def test_pre_existing_failure_after_an_unexplained_one_is_still_filtered(self) -> None:
        # The lists have to be complete, since AnalyzeJSCTestsResults decides what to blame on the
        # author from them; an early exit on the first unexplained failure would truncate them.
        step = self.configureStep({'stress/dfg-osr-entry-hoisted-clobber.js.default', 'testapi'})
        yield step.filter_failures_using_results_db(
            ['stress/force-error.js.bytecode-cache', 'stress/dfg-osr-entry-hoisted-clobber.js.default'],
            ['testdfg', 'testapi'],
        )
        self.assertEqual(step.stressTestFailures_filtered, ['stress/force-error.js.bytecode-cache'])
        self.assertEqual(step.binaryFailures_filtered, ['testdfg'])
        self.assertEqual(sorted(step.pre_existing_failures_in_results_db), ['stress/dfg-osr-entry-hoisted-clobber.js.default', 'testapi'])

    @defer.inlineCallbacks
    def test_caps_the_number_of_results_db_queries(self) -> None:
        cap = RunJavaScriptCoreTests.MAX_FAILURES_TO_CHECK_RESULTS_DB
        stress_test_failures = [f'stress/force-error.js.ftl-no-cjit-{i}' for i in range(cap + 10)]
        binary_failures = ['testmasm', 'testair', 'testb3', 'testdfg', 'testapi', 'testLibJSCTools']
        step = self.configureStep(set(stress_test_failures) | set(binary_failures))
        yield step.filter_failures_using_results_db(stress_test_failures, binary_failures)
        self.assertEqual(self.queried, stress_test_failures[:cap] + binary_failures)

    @defer.inlineCallbacks
    def test_a_verdict_in_the_included_set_removes_the_failure(self) -> Generator[Any, Any, None]:
        step = self.configureStep(set())
        logs = []
        step._addToLog = lambda logName, message: logs.append(message) or defer.succeed(None)
        self.patch_flaky_verdicts({'stress/force-error.js.bytecode-cache': FlakyVerdict(flaky_type='CleanTree', pr_numbers={12345})})

        yield step.filter_failures_using_results_db(['stress/force-error.js.bytecode-cache'], ['testapi'])

        self.assertEqual(step.stressTestFailures_filtered, [])
        self.assertEqual(step.binaryFailures_filtered, ['testapi'])
        self.assertEqual(step.pre_existing_flakes_in_results_db, {'stress/force-error.js.bytecode-cache': 'CleanTree'})
        self.assertEqual(step.pre_existing_failures_in_results_db, [])
        self.assertIn("\nstress/force-error.js.bytecode-cache: pre-existing-flake=CleanTree: {'pr_numbers': [12345]}\n", logs)
        self.assertIn('\nIgnored 1 flaky test(s): stress/force-error.js.bytecode-cache\n', logs)
        self.assertNotIn('\nWould have ignored 1 flaky test(s): stress/force-error.js.bytecode-cache\n', logs)

    @defer.inlineCallbacks
    def test_a_verdict_outside_the_included_set_is_recorded_without_ignoring_the_failure(self) -> Generator[Any, Any, None]:
        step = self.configureStep(set())
        step.INCLUDED_FLAKY_VERDICTS = frozenset({'CleanTree'})
        logs = []
        step._addToLog = lambda logName, message: logs.append(message) or defer.succeed(None)
        self.patch_flaky_verdicts({'stress/force-error.js.bytecode-cache': FlakyVerdict(flaky_type='BetweenBuilds', pr_numbers={12345})})

        yield step.filter_failures_using_results_db(['stress/force-error.js.bytecode-cache'], ['testapi'])

        self.assertEqual(step.stressTestFailures_filtered, ['stress/force-error.js.bytecode-cache'])
        self.assertEqual(step.binaryFailures_filtered, ['testapi'])
        self.assertEqual(step.pre_existing_flakes_in_results_db, {'stress/force-error.js.bytecode-cache': 'BetweenBuilds'})
        self.assertEqual(step.pre_existing_failures_in_results_db, [])
        self.assertIn("\nstress/force-error.js.bytecode-cache: pre-existing-flake=BetweenBuilds: {'pr_numbers': [12345]}\n", logs)
        self.assertIn('\nWould have ignored 1 flaky test(s): stress/force-error.js.bytecode-cache\n', logs)
        self.assertNotIn('\nIgnored 1 flaky test(s): stress/force-error.js.bytecode-cache\n', logs)

    @defer.inlineCallbacks
    def test_a_between_builds_verdict_with_no_intra_build_evidence_is_not_excused(self) -> Generator[Any, Any, None]:
        step = self.configureStep(set())
        logs = []
        step._addToLog = lambda logName, message: logs.append(message) or defer.succeed(None)
        self.patch_flaky_verdicts({'stress/force-error.js.bytecode-cache': FlakyVerdict(flaky_type='BetweenBuilds', pr_numbers={12345})})

        yield step.filter_failures_using_results_db(['stress/force-error.js.bytecode-cache'], ['testapi'])

        self.assertEqual(step.stressTestFailures_filtered, ['stress/force-error.js.bytecode-cache'])
        self.assertEqual(step.binaryFailures_filtered, ['testapi'])
        self.assertEqual(step.pre_existing_flakes_in_results_db, {'stress/force-error.js.bytecode-cache': 'BetweenBuilds'})
        self.assertEqual(step.unsupported_flakes_in_results_db, ['stress/force-error.js.bytecode-cache'])
        self.assertIn("\nstress/force-error.js.bytecode-cache: pre-existing-flake=BetweenBuilds: {'pr_numbers': [12345]}\n", logs)
        self.assertIn('\nWould have ignored 1 flaky test(s): stress/force-error.js.bytecode-cache\n', logs)
        self.assertNotIn('\nIgnored 1 flaky test(s): stress/force-error.js.bytecode-cache\n', logs)

    @defer.inlineCallbacks
    def test_a_pre_existing_failure_is_not_asked_for_a_flake_verdict(self) -> Generator[Any, Any, None]:
        step = self.configureStep({'stress/dfg-osr-entry-hoisted-clobber.js.default', 'testapi'})

        yield step.filter_failures_using_results_db(
            ['stress/force-error.js.bytecode-cache', 'stress/dfg-osr-entry-hoisted-clobber.js.default'],
            ['testdfg', 'testapi'],
        )

        self.assertEqual([tests for tests, _ in self.flake_queries], [['stress/force-error.js.bytecode-cache']])

    @defer.inlineCallbacks
    def test_binary_failures_are_never_asked_for_a_flake_verdict(self) -> Generator[Any, Any, None]:
        step = self.configureStep(set())

        yield step.filter_failures_using_results_db(
            ['stress/force-error.js.bytecode-cache', 'stress/dfg-osr-entry-hoisted-clobber.js.default'],
            ['testdfg', 'testapi'],
        )

        self.assertEqual(self.queried, [
            'stress/force-error.js.bytecode-cache', 'stress/dfg-osr-entry-hoisted-clobber.js.default',
            'testdfg', 'testapi',
        ])
        self.assertEqual(len(self.flake_queries), 1)
        tests, kwargs = self.flake_queries[0]
        self.assertEqual(tests, sorted([
            'stress/force-error.js.bytecode-cache', 'stress/dfg-osr-entry-hoisted-clobber.js.default',
        ]))
        self.assertEqual(kwargs, {
            'configuration': {'platform': 'mac', 'style': 'release'}, 'suite': 'javascriptcore-tests',
            'authors': [], 'pr_number': None,
        })

    @defer.inlineCallbacks
    def test_the_jsc_read_forwards_the_change_identity(self) -> Generator[Any, Any, None]:
        step = self.configureStep(set())
        self.setProperty('owners', ['jappleseed'])
        self.setProperty('github.number', 42)

        yield step.filter_failures_using_results_db(['stress/force-error.js.bytecode-cache'], ['testapi'])

        self.assertEqual(len(self.flake_queries), 1)
        _, kwargs = self.flake_queries[0]
        self.assertEqual((kwargs['authors'], kwargs['pr_number']), (['jappleseed'], 42))

    @defer.inlineCallbacks
    def test_caps_the_number_of_flake_verdict_queries(self) -> Generator[Any, Any, None]:
        cap = RunJavaScriptCoreTests.MAX_FAILURES_TO_CHECK_RESULTS_DB
        stress_test_failures = [f'stress/force-error.js.ftl-no-cjit-{i}' for i in range(cap + 10)]
        step = self.configureStep(set())

        yield step.filter_failures_using_results_db(stress_test_failures, [])

        self.assertEqual(len(self.flake_queries), 1)
        tests, _ = self.flake_queries[0]
        self.assertEqual(tests, sorted(stress_test_failures[:cap]))

    @defer.inlineCallbacks
    def test_a_failed_verdict_query_is_recorded_as_unknown(self) -> Generator[Any, Any, None]:
        step = self.configureStep(set())
        self.patch_flaky_verdicts({'stress/force-error.js.bytecode-cache': FlakyVerdict(request_failed=True)})

        yield step.filter_failures_using_results_db(['stress/force-error.js.bytecode-cache'], ['testapi'])

        self.assertEqual(step.unknown_flakes_in_results_db, ['stress/force-error.js.bytecode-cache'])
        self.assertEqual(step.pre_existing_flakes_in_results_db, {})
        self.assertEqual(step.stressTestFailures_filtered, ['stress/force-error.js.bytecode-cache'])
        self.assertEqual(step.binaryFailures_filtered, ['testapi'])


class TestRunWebKitTests(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'layout-test-results/full_results.json'
        self.results_json_regressions = '''ADD_RESULTS({"tests":{"imported":{"w3c":{"web-platform-tests":{"IndexedDB":{"interleaved-cursors-large.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}},"wasm":{"jsapi":{"interface.any.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"},"instance":{"constructor-bad-imports.any.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}},"global":{"constructor.any.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"},"constructor.any.worker.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"},"toString.any.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}},"constructor":{"instantiate-bad-imports.any.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"},"instantiate-bad-imports.any.worker.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}},"interface.any.worker.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}}}}},"blink":{"storage":{"indexeddb":{"blob-valid-before-commit.html":{"report":"REGRESSION","expected":"PASS","actual":"TIMEOUT","has_stderr":true}}}}}},"skipped":23256,"num_regressions":10,"other_crashes":{},"interrupted":true,"num_missing":0,"layout_tests_dir":"/Volumes/Data/worker/iOS-12-Simulator-WK2-Tests-EWS/build/LayoutTests","version":4,"num_passes":32056,"pixel_tests_enabled":false,"date":"06:21AM on July 15, 2019","has_pretty_patch":true,"fixable":23267,"num_flaky":0,"uses_expectations_file":true});
        '''
        self.results_json_flakes = '''ADD_RESULTS({"tests":{"http":{"tests":{"workers":{"service":{"service-worker-resource-timing.https.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS","has_stderr":true}}},"xmlhttprequest":{"post-content-type-document.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"}}}},"imported":{"blink":{"storage":{"indexeddb":{"blob-valid-before-commit.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS","has_stderr":true}}},"fast":{"text":{"international":{"repaint-glyph-bounds.html":{"report":"FLAKY","expected":"PASS","actual":"IMAGE PASS","reftest_type":["=="],"image_diff_percent":0.08}}}}}}},"skipped":13176,"num_regressions":0,"other_crashes":{},"interrupted":false,"num_missing":0,"layout_tests_dir":"/Volumes/Data/worker/iOS-12-Simulator-WK2-Tests-EWS/build/LayoutTests","version":4,"num_passes":42185,"pixel_tests_enabled":false,"date":"06:54AM on July 17, 2019","has_pretty_patch":true,"fixable":55356,"num_flaky":4,"uses_expectations_file":true});
        '''
        self.results_json_mix_flakes_and_regression = '''ADD_RESULTS({"tests":{"http":{"tests":{"IndexedDB":{"collect-IDB-objects.https.html":{"report":"FLAKY","expected":"PASS","actual":"TEXT PASS"}},"xmlhttprequest":{"on-network-timeout-error-during-preflight.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"}}}},"transitions":{"lengthsize-transition-to-from-auto.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"}},"imported":{"blink":{"storage":{"indexeddb":{"blob-valid-before-commit.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS","has_stderr":true}}}}},"fast":{"text":{"font-weight-fallback.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS","has_stderr":true,"reftest_type":["=="]}},"scrolling":{"ios":{"reconcile-layer-position-recursive.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}}}}},"skipped":13174,"num_regressions":1,"other_crashes":{},"interrupted":false,"num_missing":0,"layout_tests_dir":"/Volumes/Data/worker/iOS-12-Simulator-WK2-Tests-EWS/build/LayoutTests","version":4,"num_passes":42158,"pixel_tests_enabled":false,"date":"11:28AM on July 16, 2019","has_pretty_patch":true,"fixable":55329,"num_flaky":5,"uses_expectations_file":true});
        '''

        self.results_json_with_newlines = '''ADD_RESULTS({"tests":{"http":{"tests":{"IndexedDB":{"collect-IDB-objects.https.html":{"report":"FLAKY","expected":"PASS","actual":"TEXT PASS"}},"xmlhttprequest":{"on-network-timeout-error-during-preflight.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"}}}},"transitions":{"lengthsize-trans
ition-to-from-auto.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"}},"imported":{"blink":{"storage":{"indexeddb":{"blob-valid-before-commit.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS","has_stderr":true}}}}},"fast":{"text":{"font-weight-fallback.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS","has_stderr":true,"reftest_type":["=="]}},"scrolling":{"ios":{"reconcile-layer-position-recursive.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}}}}},"skipped":13174,"num_regressions":1,"other_crashes":{},"interrupted":false,"num_missing":0,"layout_tests_dir":"/Volumes/Data/worker/iOS-12-Simulator-WK2-Tests-EWS/build/LayoutTes
ts","version":4,"num_passes":42158,"pixel_tests_enabled":false,"date":"11:28AM on July 16, 2019","has_pretty_patch":true,"fixable":55329,"num_flaky":5,"uses_expectations_file":true});
        '''

        self.results_with_missing_results = '''ADD_RESULTS({"tests":{"http":{"wpt":{"css":{"css-highlight-api":{"highlight-image-expected-mismatched.html":{"report":"MISSING","expected":"PASS","is_missing_text":true,"actual":"MISSING"},"highlight-image.html":{"report":"MISSING","expected":"PASS","is_missing_text":true,"actual":"MISSING"}}}}}}, "interrupted":false});
        '''

        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(RunWebKitTests())
        self.property_exceed_failure_limit = 'first_results_exceed_failure_limit'
        self.property_failures = 'first_run_failures'
        RunWebKitTests.filter_failures_using_results_db = lambda x, failing_tests: ''

    def test_success(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    @defer.inlineCallbacks
    def test_the_run_labels_the_build_wk2(self) -> None:
        # Nothing else sets `flavor`, and a query missing it is a partial configuration: it reads
        # wk1 and site-isolation history for the same test alongside this queue's own.
        self.configureStep()
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-sequoia')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        yield self.run_step()

        self.assertEqual(self.getProperty('flavor'), 'wk2')
        self.assertEqual(
            self.get_nth_step(0).results_db_query_configuration(),
            {'platform': 'mac', 'style': 'release', 'flavor': 'wk2'},
        )

    def test_warnings(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0)
            .log('stdio', stdout='''Unexpected flakiness: timeouts (2)
                              imported/blink/storage/indexeddb/blob-valid-before-commit.html [ Timeout Pass ]
                              storage/indexeddb/modern/deleteindex-2.html [ Timeout Pass ]'''),
        )
        self.expect_outcome(result=WARNINGS, state_string='2 flakes')
        return self.run_step()

    def test_success_additional_arguments(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('additionalArguments', ['--exclude-tests', 'imported/w3c/web-platform-tests'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests --exclude-tests imported/w3c/web-platform-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    def test_skip_for_mac_wk2_passed_change_on_merge_queue(self):
        self.configureStep()
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88a')
        self.setProperty('buildername', 'Merge-Queue')
        self.setProperty('fullPlatform', 'mac')
        self.setProperty('configuration', 'debug')
        self.setProperty('passed_mac_wk2', True)
        self.expect_outcome(result=SKIPPED, state_string='Skipped layout-tests')
        return self.run_step()

    def test_skip_for_change_without_build_inputs_on_merge_queue(self):
        # Nothing was built, and CheckStatusOnEWSQueues didn't run, so passed_mac_wk2 isn't set.
        self.configureStep()
        self.setProperty('buildername', 'Merge-Queue')
        self.setProperty('fullPlatform', 'mac')
        self.setProperty('configuration', 'debug')
        self.setProperty('build_relevant', False)
        self.expect_outcome(result=SKIPPED, state_string='Skipped layout-tests')
        return self.run_step()

    def test_skip_for_change_without_build_inputs_even_when_mac_wk2_has_not_passed_on_merge_queue(self):
        self.configureStep()
        self.setProperty('buildername', 'Merge-Queue')
        self.setProperty('fullPlatform', 'mac')
        self.setProperty('configuration', 'debug')
        self.setProperty('build_relevant', False)
        self.setProperty('passed_mac_wk2', None)
        self.expect_outcome(result=SKIPPED, state_string='Skipped layout-tests')
        return self.run_step()

    def test_skip_for_mac_wk2_passed_change_with_build_inputs_on_merge_queue(self):
        self.configureStep()
        self.setProperty('buildername', 'Merge-Queue')
        self.setProperty('fullPlatform', 'mac')
        self.setProperty('configuration', 'debug')
        self.setProperty('build_relevant', True)
        self.setProperty('passed_mac_wk2', True)
        self.expect_outcome(result=SKIPPED, state_string='Skipped layout-tests')
        return self.run_step()

    def test_success_on_merge_queue_for_change_mac_wk2_skipped(self):
        # A pull request labeled skip-ews is reported as skipped by mac-wk2, so the merge queue is its only test run.
        self.configureStep()
        self.setProperty('buildername', 'Merge-Queue')
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-sequoia')
        self.setProperty('configuration', 'release')
        self.setProperty('build_relevant', True)
        self.setProperty('passed_mac_wk2', None)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    def test_success_on_merge_queue_for_change_mac_wk2_failed(self):
        self.configureStep()
        self.setProperty('buildername', 'Merge-Queue')
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-sequoia')
        self.setProperty('configuration', 'release')
        self.setProperty('build_relevant', True)
        self.setProperty('passed_mac_wk2', False)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    def test_parse_results_json_regression(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(2)
            .log('json', stdout=self.results_json_regressions),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        rc = self.run_step()
        self.expect_property(self.property_exceed_failure_limit, True)
        self.expect_property(self.property_failures,
                             ['imported/blink/storage/indexeddb/blob-valid-before-commit.html',
                              'imported/w3c/web-platform-tests/IndexedDB/interleaved-cursors-large.html',
                              'imported/w3c/web-platform-tests/wasm/jsapi/constructor/instantiate-bad-imports.any.html',
                              'imported/w3c/web-platform-tests/wasm/jsapi/constructor/instantiate-bad-imports.any.worker.html',
                              'imported/w3c/web-platform-tests/wasm/jsapi/global/constructor.any.html',
                              'imported/w3c/web-platform-tests/wasm/jsapi/global/constructor.any.worker.html',
                              'imported/w3c/web-platform-tests/wasm/jsapi/global/toString.any.html',
                              'imported/w3c/web-platform-tests/wasm/jsapi/instance/constructor-bad-imports.any.html',
                              'imported/w3c/web-platform-tests/wasm/jsapi/interface.any.html',
                              'imported/w3c/web-platform-tests/wasm/jsapi/interface.any.worker.html'])
        return rc

    def test_parse_results_json_flakes(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0)
            .log('json', stdout=self.results_json_flakes),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        rc = self.run_step()
        self.expect_property(self.property_exceed_failure_limit, False)
        self.expect_property(self.property_failures, [])
        return rc

    def test_parse_results_json_flakes_and_regressions(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(2)
            .log('json', stdout=self.results_json_mix_flakes_and_regression),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        rc = self.run_step()
        self.expect_property(self.property_exceed_failure_limit, False)
        self.expect_property(self.property_failures, ['fast/scrolling/ios/reconcile-layer-position-recursive.html'])
        return rc

    def test_parse_results_json_with_newlines(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(2)
            .log('json', stdout=self.results_json_with_newlines),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        rc = self.run_step()
        self.expect_property(self.property_exceed_failure_limit, False)
        self.expect_property(self.property_failures, ['fast/scrolling/ios/reconcile-layer-position-recursive.html'])
        return rc

    @expectedFailure
    def test_parse_results_invalid_json(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(2)
            .log('json', stdout=self.results_json_with_newlines + " non-JSON nonsense\n"),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        rc = self.run_step()
        self.expect_property(self.property_exceed_failure_limit, None)
        self.expect_property(self.property_failures, None)
        return rc

    def test_parse_results_json_with_missing_results(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(2)
            .log('json', stdout=self.results_with_missing_results),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        rc = self.run_step()
        self.expect_property(self.property_exceed_failure_limit, False)
        self.expect_property(self.property_failures,
                             ['http/wpt/css/css-highlight-api/highlight-image-expected-mismatched.html',
                              'http/wpt/css/css-highlight-api/highlight-image.html'])
        return rc

    def test_unexpected_error(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'mac-highsierra')
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --debug --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .log('stdio', stdout='Unexpected error.')
            .exit(254),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        return self.run_step()

    def test_failure(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .log('stdio', stdout='9 failures found.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        return self.run_step()

    def test_failure_with_failed_results_upload(self):
        # When the upload to the results server fails, run-webkit-tests exits with -1 (255), but it still prints the results.
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .log('stdio', stdout='''=> Results: 2/5 tests passed (40.0%)

Unexpected flakiness: text-only failures (1)
  failures/flaky/text.html [ Pass Failure ]


Regressions: Unexpected crashes (1)
  failures/unexpected/crash.html [ Crash ]

Regressions: Unexpected image and text failures (1)
  failures/unexpected/text-image-checksum.html [ Failure ]

------------------------------------------------------------------------------

Failed to upload test results to https://results.webkit.org (1 failed), exiting with status -1.
''')
            .exit(255),
        )
        self.expect_outcome(result=FAILURE, state_string='1 flakes 2 failures results upload failed')
        return self.run_step()

    def test_failure_no_failure_limits(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('github_labels', ['no-failure-limits'])

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        max_time=60 * 90,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --no-retry 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .log('stdio', stdout='9 failures found.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        return self.run_step()

    def test_success_no_failure_limits(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('github_labels', ['no-failure-limits'])

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        max_time=60 * 90,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --no-retry 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()


class TestReRunWebKitTests(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        # Copied from TestRunWebKitTests.setUp()
        self.longMessage = True
        self.jsonFileName = 'layout-test-results/full_results.json'
        self.results_json_regressions = '''ADD_RESULTS({"tests":{"imported":{"w3c":{"web-platform-tests":{"IndexedDB":{"interleaved-cursors-large.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}},"wasm":{"jsapi":{"interface.any.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"},"instance":{"constructor-bad-imports.any.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}},"global":{"constructor.any.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"},"constructor.any.worker.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"},"toString.any.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}},"constructor":{"instantiate-bad-imports.any.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"},"instantiate-bad-imports.any.worker.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}},"interface.any.worker.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}}}}},"blink":{"storage":{"indexeddb":{"blob-valid-before-commit.html":{"report":"REGRESSION","expected":"PASS","actual":"TIMEOUT","has_stderr":true}}}}}},"skipped":23256,"num_regressions":10,"other_crashes":{},"interrupted":true,"num_missing":0,"layout_tests_dir":"/Volumes/Data/worker/iOS-12-Simulator-WK2-Tests-EWS/build/LayoutTests","version":4,"num_passes":32056,"pixel_tests_enabled":false,"date":"06:21AM on July 15, 2019","has_pretty_patch":true,"fixable":23267,"num_flaky":0,"uses_expectations_file":true});
        '''
        self.results_json_flakes = '''ADD_RESULTS({"tests":{"http":{"tests":{"workers":{"service":{"service-worker-resource-timing.https.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS","has_stderr":true}}},"xmlhttprequest":{"post-content-type-document.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"}}}},"imported":{"blink":{"storage":{"indexeddb":{"blob-valid-before-commit.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS","has_stderr":true}}},"fast":{"text":{"international":{"repaint-glyph-bounds.html":{"report":"FLAKY","expected":"PASS","actual":"IMAGE PASS","reftest_type":["=="],"image_diff_percent":0.08}}}}}}},"skipped":13176,"num_regressions":0,"other_crashes":{},"interrupted":false,"num_missing":0,"layout_tests_dir":"/Volumes/Data/worker/iOS-12-Simulator-WK2-Tests-EWS/build/LayoutTests","version":4,"num_passes":42185,"pixel_tests_enabled":false,"date":"06:54AM on July 17, 2019","has_pretty_patch":true,"fixable":55356,"num_flaky":4,"uses_expectations_file":true});
        '''
        self.results_json_mix_flakes_and_regression = '''ADD_RESULTS({"tests":{"http":{"tests":{"IndexedDB":{"collect-IDB-objects.https.html":{"report":"FLAKY","expected":"PASS","actual":"TEXT PASS"}},"xmlhttprequest":{"on-network-timeout-error-during-preflight.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"}}}},"transitions":{"lengthsize-transition-to-from-auto.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"}},"imported":{"blink":{"storage":{"indexeddb":{"blob-valid-before-commit.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS","has_stderr":true}}}}},"fast":{"text":{"font-weight-fallback.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS","has_stderr":true,"reftest_type":["=="]}},"scrolling":{"ios":{"reconcile-layer-position-recursive.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}}}}},"skipped":13174,"num_regressions":1,"other_crashes":{},"interrupted":false,"num_missing":0,"layout_tests_dir":"/Volumes/Data/worker/iOS-12-Simulator-WK2-Tests-EWS/build/LayoutTests","version":4,"num_passes":42158,"pixel_tests_enabled":false,"date":"11:28AM on July 16, 2019","has_pretty_patch":true,"fixable":55329,"num_flaky":5,"uses_expectations_file":true});
        '''

        self.results_json_with_newlines = '''ADD_RESULTS({"tests":{"http":{"tests":{"IndexedDB":{"collect-IDB-objects.https.html":{"report":"FLAKY","expected":"PASS","actual":"TEXT PASS"}},"xmlhttprequest":{"on-network-timeout-error-during-preflight.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"}}}},"transitions":{"lengthsize-trans
ition-to-from-auto.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"}},"imported":{"blink":{"storage":{"indexeddb":{"blob-valid-before-commit.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS","has_stderr":true}}}}},"fast":{"text":{"font-weight-fallback.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS","has_stderr":true,"reftest_type":["=="]}},"scrolling":{"ios":{"reconcile-layer-position-recursive.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}}}}},"skipped":13174,"num_regressions":1,"other_crashes":{},"interrupted":false,"num_missing":0,"layout_tests_dir":"/Volumes/Data/worker/iOS-12-Simulator-WK2-Tests-EWS/build/LayoutTes
ts","version":4,"num_passes":42158,"pixel_tests_enabled":false,"date":"11:28AM on July 16, 2019","has_pretty_patch":true,"fixable":55329,"num_flaky":5,"uses_expectations_file":true});
        '''

        self.results_with_missing_results = '''ADD_RESULTS({"tests":{"http":{"wpt":{"css":{"css-highlight-api":{"highlight-image-expected-mismatched.html":{"report":"MISSING","expected":"PASS","is_missing_text":true,"actual":"MISSING"},"highlight-image.html":{"report":"MISSING","expected":"PASS","is_missing_text":true,"actual":"MISSING"}}}}}}, "interrupted":false});
        '''

        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(ReRunWebKitTests())
        self.property_exceed_failure_limit = 'second_results_exceed_failure_limit'
        self.property_failures = 'second_run_failures'
        ReRunWebKitTests.filter_failures_using_results_db = lambda x, failing_tests: ''

    @defer.inlineCallbacks
    def test_the_rerun_leaves_the_label_the_first_run_set(self) -> None:
        # Every queue reruns with this class, wk1 queues included, so relabelling here would move a
        # wk1 build's rows and queries to wk2 halfway through the build.
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('flavor', 'wk1')
        self.setProperty('first_run_failures', ['test1'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        yield self.run_step()

        self.assertEqual(self.getProperty('flavor'), 'wk1')

    def test_flaky_failures_in_first_run(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('first_run_failures', ['test1', 'test2'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        rc = self.run_step()
        self.expect_property('build_summary', 'Found flaky tests: test1, test2')
        return rc

    def test_first_run_failed_unexpectedly(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('first_run_failures', [])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        rc = self.run_step()
        self.expect_property('build_summary', 'Passed layout tests')
        return rc

    def test_too_many_flaky_failures_in_first_and_second_run(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('first_run_failures', ['test1', 'test2', 'test3', 'test4', 'test5'])
        self.setProperty('second_run_failures', ['test6', 'test7', 'test8', 'test9', 'test10', 'test11'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        return self.run_step()


class TestRunWebKitTestsInStressMode(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'layout-test-results/full_results.json'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(RunWebKitTestsInStressMode())
        self.property_exceed_failure_limit = 'first_results_exceed_failure_limit'
        self.property_failures = 'first_run_failures'

    def test_failure_blocks_pull_request(self):
        self.configureStep()
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.patch(RunWebKitTestsInStressMode, 'evaluateResult', lambda s, r: r)
        self.get_nth_step(0).evaluateCommand(FAILURE)
        self.assertTrue(BlockPullRequest() in next_steps)

    def test_success_does_not_block_pull_request(self):
        self.configureStep()
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.patch(RunWebKitTestsInStressMode, 'evaluateResult', lambda s, r: r)
        self.get_nth_step(0).evaluateCommand(SUCCESS)
        self.assertFalse(BlockPullRequest() in next_steps)

    @defer.inlineCallbacks
    def test_stress_mode_does_not_label_the_build(self) -> None:
        # It runs one test 100 times to provoke a failure, so its rates are not comparable with an
        # ordinary run's. It reports nothing, and must not label the rows the real run writes.
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_tests', ['test1'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release -2 --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 10 --skipped always --iterations 100 test1 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        yield self.run_step()

        self.assertIsNone(self.getProperty('flavor'))

    def test_success(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_tests', ['test1', 'test2'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['python3',
                                 'Tools/Scripts/run-webkit-tests',
                                 '--no-build', '--no-show-results', '--no-new-test-results', '--clobber-old-results',
                                 '--release', '--results-directory', 'layout-test-results', '--debug-rwt-logging',
                                 '--exit-after-n-failures', '10',
                                 '--skipped', 'always',
                                 '--iterations', 100, 'test1', 'test2'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    def test_success_wk1(self):
        self.setup_step(RunWebKitTestsInStressMode(layout_test_class=RunWebKit1Tests))
        self.property_exceed_failure_limit = 'first_results_exceed_failure_limit'
        self.property_failures = 'first_run_failures'
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_tests', ['test1', 'test2'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release -1 --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 10 --skipped always --iterations 100 test1 test2 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    def test_failure(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_tests', ['test'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release -2 --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 10 --skipped always --iterations 100 test 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .log('stdio', stdout='9 failures found.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        rc = self.run_step()
        self.expect_property('build_summary', 'Found test failures in stress mode')
        return rc

    def test_success(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_tests', ['test1', 'test2'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release -2 --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 10 --skipped always --iterations 100 test1 test2 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    def check_additional_arguments(self, additional_arguments, forwarded_arguments):
        """Runs stress mode on a queue with `additional_arguments`, which must add only `forwarded_arguments` to the command."""
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_tests', ['test1', 'test2'])
        self.setProperty('additionalArguments', additional_arguments)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release -2 --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 10 --skipped always {forwarded_arguments}--iterations 100 test1 test2 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    def test_success_additional_arguments(self):
        # ios-cmake-wk2: only the child process count is forwarded, not the exclusion.
        return self.check_additional_arguments(['--child-processes=5', '--exclude-tests', 'imported/w3c/web-platform-tests'], '--child-processes=5 ')

    def test_additional_arguments_keep_child_processes_with_separate_value(self):
        # ios-cmake-wk2-wpt: its positional test path must not add the whole WPT directory to the run.
        return self.check_additional_arguments(['--child-processes', '4', 'imported/w3c/web-platform-tests'], '--child-processes 4 ')

    def test_additional_arguments_keep_child_processes_with_attached_value(self):
        return self.check_additional_arguments(['--child-processes=4', 'imported/w3c/web-platform-tests'], '--child-processes=4 ')

    def test_additional_arguments_keep_child_processes_only(self):
        # vision-wk2
        return self.check_additional_arguments(['--child-processes=2'], '--child-processes=2 ')

    def test_additional_arguments_without_child_processes(self):
        # mac-site-isolation: nothing from its additionalArguments belongs on the command.
        return self.check_additional_arguments(['imported/w3c/web-platform-tests', '--site-isolation-enabled-by-default', '--exclude-tests', 'imported/w3c/web-platform-tests/css'], '')

    def test_additional_arguments_with_driver_options_only(self):
        # mac-wk2: stress mode picks the driver itself.
        return self.check_additional_arguments(['-2', '-1'], '')

    def test_additional_arguments_with_other_options_taking_values(self):
        return self.check_additional_arguments(['--time-out-ms', '60000', '--child-processes', '4'], '--child-processes 4 ')

    def test_additional_arguments_with_unknown_option_and_no_child_processes(self):
        return self.check_additional_arguments(['--time-out-ms', '60000'], '')

    def test_additional_arguments_with_incomplete_child_processes(self):
        return self.check_additional_arguments(['--child-processes=', '--child-processes', '--exclude-tests', 'wpt'], '')


class TestRunWebKitTestsInStressGuardmallocMode(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'layout-test-results/full_results.json'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(RunWebKitTestsInStressGuardmallocMode())
        self.property_exceed_failure_limit = 'first_results_exceed_failure_limit'
        self.property_failures = 'first_run_failures'

    def test_success(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_tests', ['test1', 'test2'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release -2 --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 10 --skipped always --guard-malloc --iterations 100 test1 test2 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    def test_failure(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_tests', ['test'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release -2 --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 10 --skipped always --guard-malloc --iterations 100 test 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .log('stdio', stdout='9 failures found.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        rc = self.run_step()
        self.expect_property('build_summary', 'Found test failures in stress mode')
        return rc


class TestRunWebKitTestsInSiteIsolationMode(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'layout-test-results/full_results.json'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(RunWebKitTestsInSiteIsolationMode())
        self.property_exceed_failure_limit = 'first_results_exceed_failure_limit'
        self.property_failures = 'first_run_failures'

    def test_failure_does_not_block_pull_request(self):
        self.configureStep()
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.patch(RunWebKitTestsInSiteIsolationMode, 'evaluateResult', lambda s, r: r)
        self.get_nth_step(0).evaluateCommand(FAILURE)
        self.assertFalse(BlockPullRequest() in next_steps)

    def test_success(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_tests', ['test1', 'test2'])
        self.setProperty('stress_mode_passed', True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release -2 --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 10 --skipped always --site-isolation test1 test2 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        rc = self.run_step()
        self.expect_property('build_summary', 'Passed layout tests')
        return rc

    def test_success_wk1(self):
        self.setup_step(RunWebKitTestsInSiteIsolationMode(layout_test_class=RunWebKit1Tests))
        self.property_exceed_failure_limit = 'first_results_exceed_failure_limit'
        self.property_failures = 'first_run_failures'
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_tests', ['test1', 'test2'])
        self.setProperty('stress_mode_passed', True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release -1 --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 10 --skipped always --site-isolation test1 test2 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    def test_failure(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_tests', ['test'])
        self.setProperty('stress_mode_passed', True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release -2 --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 10 --skipped always --site-isolation test 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .log('stdio', stdout='9 failures found.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        rc = self.run_step()
        self.expect_property('build_summary', 'Found test failures in site isolation mode')
        return rc

    def test_skipped_if_stress_mode_not_passed(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_tests', ['test1', 'test2'])
        self.expect_outcome(result=SKIPPED)
        return self.run_step()


class TestRunWebKitTestsWithoutChange(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'layout-test-results/full_results.json'
        os.environ['RESULTS_SERVER_API_KEY'] = 'test-api-key'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(RunWebKitTestsWithoutChange())
        self.property_exceed_failure_limit = 'clean_tree_results_exceed_failure_limit'
        self.property_failures = 'clean_tree_run_failures'
        self.setProperty('buildername', 'iOS-13-Simulator-WK2-Tests-EWS')
        self.setProperty('buildnumber', '123')
        self.setProperty('workername', 'ews126')

    def test_success(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests --builder-name iOS-13-Simulator-WK2-Tests-EWS --build-number 123 --buildbot-worker ews126 --buildbot-master {EWS_BUILD_HOSTNAMES[0]} --report https://results.webkit.org/ 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'},
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='layout-tests')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_passing_with_failed_results_upload(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests --builder-name iOS-13-Simulator-WK2-Tests-EWS --build-number 123 --buildbot-worker ews126 --buildbot-master {EWS_BUILD_HOSTNAMES[0]} --report https://results.webkit.org/ 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'},
                        )
            .log('stdio', stdout='''=> Results: 2/2 tests passed (100.0%)

=> Tests to be fixed (0):

=> Tests that will only be fixed if they crash (WONTFIX) (0):


Failed to upload test results to https://results.webkit.org/ (1 failed), exiting with status -1.
''')
            .exit(255),
        )
        self.expect_outcome(result=FAILURE, state_string='results upload failed')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_run_subtest_tests_success(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('first_run_failures', ['test1.html', 'test2.html', 'test3.html'])
        self.setProperty('second_run_failures', ['test3.html', 'test4.html', 'test5.html'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests --builder-name iOS-13-Simulator-WK2-Tests-EWS --build-number 123 --buildbot-worker ews126 --buildbot-master {EWS_BUILD_HOSTNAMES[0]} --report https://results.webkit.org/ --skipped=always test1.html test2.html test3.html test4.html test5.html 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'},
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='layout-tests')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_run_subtest_skips_results_db_pre_existing(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('first_run_failures', ['test1.html', 'test2.html', 'test3.html'])
        self.setProperty('second_run_failures', ['test3.html', 'test4.html', 'test5.html'])
        # results-db flagged test1/test5 as pre-existing; the clean tree should only run the filtered union.
        self.setProperty('first_run_failures_filtered', ['test2.html', 'test3.html'])
        self.setProperty('second_run_failures_filtered', ['test3.html', 'test4.html'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests --builder-name iOS-13-Simulator-WK2-Tests-EWS --build-number 123 --buildbot-worker ews126 --buildbot-master {EWS_BUILD_HOSTNAMES[0]} --report https://results.webkit.org/ --skipped=always test2.html test3.html test4.html 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'},
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='layout-tests')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_run_subtest_tests_strips_wpt_directory_from_additional_arguments(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('additionalArguments', ['--child-processes=4', 'imported/w3c/web-platform-tests'])
        self.setProperty('first_run_failures', ['imported/w3c/web-platform-tests/test1.html', 'imported/w3c/web-platform-tests/test2.html'])
        self.setProperty('second_run_failures', ['imported/w3c/web-platform-tests/test2.html', 'imported/w3c/web-platform-tests/test3.html'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests --child-processes=4 --builder-name iOS-13-Simulator-WK2-Tests-EWS --build-number 123 --buildbot-worker ews126 --buildbot-master {EWS_BUILD_HOSTNAMES[0]} --report https://results.webkit.org/ --skipped=always imported/w3c/web-platform-tests/test1.html imported/w3c/web-platform-tests/test2.html imported/w3c/web-platform-tests/test3.html 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'},
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='layout-tests')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_run_subtest_tests_preserves_flags_and_exclude_value(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('additionalArguments', ['imported/w3c/web-platform-tests', '--site-isolation-enabled-by-default', '--exclude-tests', 'imported/w3c/web-platform-tests/css'])
        self.setProperty('first_run_failures', ['imported/w3c/web-platform-tests/test1.html'])
        self.setProperty('second_run_failures', ['imported/w3c/web-platform-tests/test1.html'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests --site-isolation-enabled-by-default --exclude-tests imported/w3c/web-platform-tests/css --builder-name iOS-13-Simulator-WK2-Tests-EWS --build-number 123 --buildbot-worker ews126 --buildbot-master {EWS_BUILD_HOSTNAMES[0]} --report https://results.webkit.org/ --skipped=always imported/w3c/web-platform-tests/test1.html 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'},
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='layout-tests')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_run_subtest_tests_removes_skipped_that_fails(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('first_run_failures', ['test-was-skipped-change-removed-expectation-but-still-fails.html'])
        self.setProperty('second_run_failures', ['test-was-skipped-change-removed-expectation-but-still-fails.html'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests --builder-name iOS-13-Simulator-WK2-Tests-EWS --build-number 123 --buildbot-worker ews126 --buildbot-master {EWS_BUILD_HOSTNAMES[0]} --report https://results.webkit.org/ --skipped=always test-was-skipped-change-removed-expectation-but-still-fails.html 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'},
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='layout-tests')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_run_subtest_tests_fail(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('first_run_failures', ['test-fails-withchange1.html', 'test-pre-existent-failure1.html'])
        self.setProperty('second_run_failures', ['test-fails-withchange2.html', 'test-pre-existent-failure2.html'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests --builder-name iOS-13-Simulator-WK2-Tests-EWS --build-number 123 --buildbot-worker ews126 --buildbot-master {EWS_BUILD_HOSTNAMES[0]} --report https://results.webkit.org/ --skipped=always test-fails-withchange1.html test-fails-withchange2.html test-pre-existent-failure1.html test-pre-existent-failure2.html 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'},
                        )
            .log('stdio', stdout='2 failures found.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_run_subtest_tests_limit_exceeded(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.setProperty('first_run_failures', ['test1.html', 'test2.html', 'test3.html'])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', [f'test{i}.html' for i in range(0, 30)])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests --builder-name iOS-13-Simulator-WK2-Tests-EWS --build-number 123 --buildbot-worker ews126 --buildbot-master {EWS_BUILD_HOSTNAMES[0]} --report https://results.webkit.org/ 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'},
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='layout-tests')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_failure(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests --builder-name iOS-13-Simulator-WK2-Tests-EWS --build-number 123 --buildbot-worker ews126 --buildbot-master {EWS_BUILD_HOSTNAMES[0]} --report https://results.webkit.org/ 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'}
                        )
            .log('stdio', stdout='9 failures found.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        self.expect_no_property('clean_tree_run_results')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_sets_clean_tree_run_results(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        results_json = '''ADD_RESULTS({"tests":{"fast":{"flaky.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"},"failing.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}}},"interrupted":false});'''
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests --builder-name iOS-13-Simulator-WK2-Tests-EWS --build-number 123 --buildbot-worker ews126 --buildbot-master {EWS_BUILD_HOSTNAMES[0]} --report https://results.webkit.org/ 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'}
                        )
            .log('stdio', stdout='1 failures found.')
            .log('json', stdout=results_json)
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            rc = self.run_step()
        self.expect_property(self.property_failures, ['fast/failing.html'])
        self.expect_property('clean_tree_run_flakies', ['fast/flaky.html'])
        self.expect_property('clean_tree_run_results', {
            'fast/flaky.html': {'report': 'FLAKY', 'expected': 'PASS', 'actual': 'TIMEOUT PASS'},
            'fast/failing.html': {'report': 'REGRESSION', 'expected': 'PASS', 'actual': 'TEXT'},
        })
        return rc


class TestRunWebKitTestsEWSSiteIsolation(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'layout-test-results/full_results.json'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(RunWebKitTestsEWSSiteIsolation())
        self.property_exceed_failure_limit = 'first_results_exceed_failure_limit'
        self.property_failures = 'first_run_failures'
        RunWebKitTestsEWSSiteIsolation.filter_failures_using_results_db = lambda x, failing_tests: ''

    def test_success(self):
        self.configureStep()
        self.setProperty('platform', 'mac-sequoia')
        self.setProperty('fullPlatform', 'mac-sequoia')
        self.setProperty('configuration', 'release')
        self.setProperty('additionalArguments', ['imported/w3c/web-platform-tests', '--site-isolation-enabled-by-default', '--exclude-tests', 'imported/w3c/web-platform-tests/css'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests imported/w3c/web-platform-tests --site-isolation-enabled-by-default --exclude-tests imported/w3c/web-platform-tests/css 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    def test_failure(self):
        self.configureStep()
        self.setProperty('platform', 'mac-sequoia')
        self.setProperty('fullPlatform', 'mac-sequoia')
        self.setProperty('configuration', 'release')
        self.setProperty('additionalArguments', ['imported/w3c/web-platform-tests', '--site-isolation-enabled-by-default', '--exclude-tests', 'imported/w3c/web-platform-tests/css'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests imported/w3c/web-platform-tests --site-isolation-enabled-by-default --exclude-tests imported/w3c/web-platform-tests/css 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .log('stdio', stdout='9 failures found.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        return self.run_step()

    @defer.inlineCallbacks
    def test_the_run_labels_the_build_site_isolation(self) -> None:
        # The rows this queue writes carry the label, so the query has to ask for it too. An
        # unlabelled query is a partial configuration, which matches every other flavor instead.
        self.configureStep()
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-sequoia')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        yield self.run_step()

        self.assertEqual(self.getProperty('flavor'), 'site-isolation')
        self.assertEqual(
            self.get_nth_step(0).results_db_query_configuration(),
            {'platform': 'mac', 'style': 'release', 'flavor': 'site-isolation'},
        )

    def test_failure_schedules_site_isolation_rerun(self):
        self.configureStep()
        self.setProperty('platform', 'mac-sequoia')
        self.setProperty('fullPlatform', 'mac-sequoia')
        self.setProperty('configuration', 'release')
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.patch(RunWebKitTestsEWSSiteIsolation, 'evaluateResult', lambda s, r: r)
        self.get_nth_step(0).evaluateCommand(FAILURE)
        self.assertTrue(any(isinstance(step, ReRunWebKitTestsEWSSiteIsolation) for step in next_steps))
        self.assertFalse(any(type(step) is ReRunWebKitTests for step in next_steps))


class TestReRunWebKitTestsEWSSiteIsolation(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'layout-test-results/full_results.json'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(ReRunWebKitTestsEWSSiteIsolation())
        ReRunWebKitTestsEWSSiteIsolation.filter_failures_using_results_db = lambda x, failing_tests: ''

    @defer.inlineCallbacks
    def test_the_rerun_keeps_the_site_isolation_label(self) -> None:
        # ReRunWebKitTests declares no flavor so an ordinary rerun leaves the first run's label
        # alone; the mixin has to win the MRO here or a site-isolation rerun would go unlabelled.
        self.configureStep()
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-sequoia')
        self.setProperty('configuration', 'release')
        self.setProperty('first_run_failures', ['imported/w3c/web-platform-tests/test1.html'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        yield self.run_step()

        self.assertEqual(self.getProperty('flavor'), 'site-isolation')

    def test_failure_schedules_clean_tree_run(self):
        self.configureStep()
        self.setProperty('platform', 'mac-sequoia')
        self.setProperty('fullPlatform', 'mac-sequoia')
        self.setProperty('configuration', 'release')
        self.setProperty('first_run_failures', ['imported/w3c/web-platform-tests/test1.html'])
        self.setProperty('second_run_failures', ['imported/w3c/web-platform-tests/test1.html'])
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.patch(ReRunWebKitTestsEWSSiteIsolation, 'evaluateResult', lambda s, r: r)
        self.get_nth_step(0).evaluateCommand(FAILURE)
        self.assertTrue(any(isinstance(step, RunWebKitTestsWithoutChange) for step in next_steps))
        self.assertTrue(any(isinstance(step, ValidateChange) for step in next_steps))


class TestRunWebKit1Tests(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'layout-test-results/full_results.json'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(RunWebKit1Tests())
        self.setProperty('fullPlatform', 'ios-11')
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --debug -1 --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    @defer.inlineCallbacks
    def test_the_run_labels_the_build_wk1(self) -> None:
        # wk1 and wk2 keep separate history for the same test, so a wk1 queue asking without the
        # label would be answered largely out of wk2's rows.
        self.setup_step(RunWebKit1Tests())
        RunWebKit1Tests.filter_failures_using_results_db = lambda x, failing_tests: ''
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-sequoia')
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --debug -1 --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        yield self.run_step()

        self.assertEqual(self.getProperty('flavor'), 'wk1')
        self.assertEqual(
            self.get_nth_step(0).results_db_query_configuration(),
            {'platform': 'mac', 'style': 'debug', 'flavor': 'wk1'},
        )

    def test_failure(self):
        self.setup_step(RunWebKit1Tests())
        self.setProperty('fullPlatform', 'ios-11')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release -1 --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests 2>&1 | Tools/Scripts/filter-test-logs layout'],
                        )
            .log('stdio', stdout='9 failures found.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        return self.run_step()


class TestAnalyzeLayoutTestsResults(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self, results_db_failures=(), results_db_flakes=()):
        self.setup_step(AnalyzeLayoutTestsResults())
        self.setProperty('first_results_exceed_failure_limit', False)
        self.setProperty('second_results_exceed_failure_limit', False)
        self.setProperty('clean_tree_results_exceed_failure_limit', False)
        self.setProperty('clean_tree_run_failures', [])

        self.results_db_queries = []

        def fake_is_pre_existing(cls, test, **kwargs):
            self.results_db_queries.append(test)
            return defer.succeed({
                'is_existing_failure': test in results_db_failures,
                'pass_rate': 0 if test in results_db_failures else 100,
                'raw_data': {},
                'logs': '',
                'request_failed': False,
            })

        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(fake_is_pre_existing))
        self.patch(ResultsDatabase, 'has_commit', classmethod(lambda cls, commit=None: defer.succeed(False)))
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(lambda cls, tests, **kwargs: defer.succeed((
            {test: FlakyVerdict(flaky_type='CleanTree', intra_build_evidence=True) if test in results_db_flakes else FlakyVerdict() for test in tests}, ''))))

    def test_failure_introduced_by_change(self):
        self.configureStep()
        self.setProperty('first_run_failures', ["jquery/offset.html"])
        self.setProperty('second_run_failures', ["jquery/offset.html"])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new test failure: jquery/offset.html (failure)')
        return self.run_step()

    def setFlakyOnCleanTree(self, test, actual='TIMEOUT PASS'):
        self.setProperty('clean_tree_run_flakies', [test])
        self.setProperty('clean_tree_run_results', {test: {'actual': actual, 'expected': 'PASS', 'report': 'FLAKY'}})

    def setResultsWithChange(self, first_run_results, second_run_results):
        self.setProperty('first_run_results', {test: {'actual': actual, 'expected': 'PASS', 'report': 'REGRESSION'} for test, actual in first_run_results.items()})
        self.setProperty('second_run_results', {test: {'actual': actual, 'expected': 'PASS', 'report': 'REGRESSION'} for test, actual in second_run_results.items()})

    def test_consistent_failure_flaky_on_clean_tree_same_type(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['fast/flaky.html'])
        self.setProperty('second_run_failures', ['fast/flaky.html'])
        self.setResultsWithChange({'fast/flaky.html': 'TIMEOUT'}, {'fast/flaky.html': 'TIMEOUT'})
        self.setFlakyOnCleanTree('fast/flaky.html')
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        self.expect_property('build_summary', ' Found test flaky on the clean tree: fast/flaky.html')
        return self.run_step()

    def test_consistent_failure_flaky_on_clean_tree_different_type(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['fast/flaky.html'])
        self.setProperty('second_run_failures', ['fast/flaky.html'])
        self.setResultsWithChange({'fast/flaky.html': 'CRASH'}, {'fast/flaky.html': 'CRASH'})
        self.setFlakyOnCleanTree('fast/flaky.html')
        self.expect_outcome(result=FAILURE, state_string='Found 1 new test failure: fast/flaky.html (failure)')
        self.expect_property('build_finish_summary', 'Found 1 new test failure: fast/flaky.html')
        return self.run_step()

    def test_consistent_failure_flaky_on_clean_tree_missing_results(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['fast/flaky.html'])
        self.setProperty('second_run_failures', ['fast/flaky.html'])
        self.setResultsWithChange({'fast/flaky.html': 'TIMEOUT'}, {'fast/flaky.html': 'TIMEOUT'})
        self.setProperty('clean_tree_run_flakies', ['fast/flaky.html'])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new test failure: fast/flaky.html (failure)')
        return self.run_step()

    def test_partial_excuse(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['fast/flaky.html', 'fast/broken.html'])
        self.setProperty('second_run_failures', ['fast/flaky.html', 'fast/broken.html'])
        self.setResultsWithChange(
            {'fast/flaky.html': 'TIMEOUT', 'fast/broken.html': 'TEXT'},
            {'fast/flaky.html': 'TIMEOUT', 'fast/broken.html': 'TEXT'},
        )
        self.setFlakyOnCleanTree('fast/flaky.html')
        self.expect_outcome(result=FAILURE, state_string='Found 1 new test failure: fast/broken.html (failure)')
        self.expect_property('build_finish_summary', 'Found 1 new test failure: fast/broken.html')
        return self.run_step()

    def test_inconsistent_runs_with_consistent_failure_flaky_on_clean_tree(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['fast/flaky.html', 'fast/other.html'])
        self.setProperty('second_run_failures', ['fast/flaky.html'])
        self.setResultsWithChange({'fast/flaky.html': 'TIMEOUT', 'fast/other.html': 'TEXT'}, {'fast/flaky.html': 'TIMEOUT'})
        self.setFlakyOnCleanTree('fast/flaky.html')
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        self.expect_property('build_summary', ' Found flaky test: fast/other.html Found test flaky on the clean tree: fast/flaky.html')
        return self.run_step()

    def test_consistent_failure_flaky_on_clean_tree_types_differ_between_runs(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['fast/flaky.html'])
        self.setProperty('second_run_failures', ['fast/flaky.html'])
        self.setResultsWithChange({'fast/flaky.html': 'TEXT'}, {'fast/flaky.html': 'TIMEOUT'})
        self.setFlakyOnCleanTree('fast/flaky.html', actual='TIMEOUT PASS')
        self.expect_outcome(result=FAILURE, state_string='Found 1 new test failure: fast/flaky.html (failure)')
        self.expect_property('build_finish_summary', 'Found 1 new test failure: fast/flaky.html')
        return self.run_step()

    def test_failure_on_clean_tree(self):
        self.configureStep()
        self.setProperty('first_run_failures', ["jquery/offset.html"])
        self.setProperty('second_run_failures', ["jquery/offset.html"])
        self.setProperty('clean_tree_run_failures', ["jquery/offset.html"])
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        rc = self.run_step()
        self.expect_property('build_summary', 'Found 1 pre-existing test failure: jquery/offset.html')
        return rc

    def test_flaky_and_consistent_failures_without_clean_tree_failures(self):
        self.configureStep()
        self.setProperty('buildername', 'iOS-13-Simulator-WK2-Tests-EWS')
        self.setProperty('first_run_failures', ['test1', 'test2'])
        self.setProperty('second_run_failures', ['test1'])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new test failure: test1 (failure)')
        rc = self.run_step()
        self.expect_property('comment_text', None)
        self.expect_property('build_finish_summary', 'Found 1 new test failure: test1')
        return rc


    def test_flaky_and_inconsistent_failures_without_clean_tree_failures(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['test1', 'test2'])
        self.setProperty('second_run_failures', ['test3'])
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    def test_flaky_failures_in_first_run(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['test1', 'test2'])
        self.setProperty('second_run_failures', [])
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        rc = self.run_step()
        self.expect_property('build_summary', ' Found flaky tests: test1, test2')
        return rc

    def test_flaky_and_inconsistent_failures_with_clean_tree_failures(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['test1', 'test2'])
        self.setProperty('second_run_failures', ['test3'])
        self.setProperty('clean_tree_run_failures', ['test1', 'test2', 'test3'])
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        rc = self.run_step()
        self.expect_property('build_summary', 'Found 3 pre-existing test failures: test1, test2, test3 Found flaky tests: test1, test2, test3')
        return rc

    def test_flaky_and_consistent_failures_with_clean_tree_failures(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['test1', 'test2'])
        self.setProperty('second_run_failures', ['test1'])
        self.setProperty('clean_tree_run_failures', ['test1', 'test2'])
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    def test_mildly_flaky_change_with_some_tree_redness_and_flakiness(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['test1', 'test2', 'test3'])
        self.setProperty('second_run_failures', ['test1', 'test2'])
        self.setProperty('clean_tree_run_failures', ['test1', 'test2', 'test4'])
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        rc = self.run_step()
        self.expect_property('build_summary', 'Found 3 pre-existing test failures: test1, test2, test4 Found flaky test: test3')
        return rc

    def test_first_run_exceed_failure_limit(self):
        self.configureStep()
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures',  [f'test{i}' for i in range(0, 30)])
        self.setProperty('second_run_failures', [])
        self.expect_outcome(result=RETRY, state_string='Unable to confirm if test failures are introduced by change, retrying build (retry)')
        return self.run_step()

    def test_second_run_exceed_failure_limit(self):
        self.configureStep()
        self.setProperty('first_run_failures', [])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures',  [f'test{i}' for i in range(0, 30)])
        self.expect_outcome(result=RETRY, state_string='Unable to confirm if test failures are introduced by change, retrying build (retry)')
        return self.run_step()

    def test_clean_tree_exceed_failure_limit(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['test1'])
        self.setProperty('second_run_failures', ['test1'])
        self.setProperty('clean_tree_results_exceed_failure_limit', True)
        self.setProperty('clean_tree_run_failures',  [f'test{i}' for i in range(0, 30)])
        self.expect_outcome(result=RETRY, state_string='Unable to confirm if test failures are introduced by change, retrying build (retry)')
        return self.run_step()

    def test_clean_tree_exceed_failure_limit_with_triggered_by(self):
        self.configureStep()
        self.setProperty('buildername', 'iOS-13-Simulator-WK2-Tests-EWS')
        self.setProperty('triggered_by', 'ios-13-sim-build-ews')
        self.setProperty('first_run_failures', ['test1'])
        self.setProperty('second_run_failures', ['test1'])
        self.setProperty('clean_tree_results_exceed_failure_limit', True)
        self.setProperty('clean_tree_run_failures',  [f'test{i}' for i in range(0, 30)])
        message = 'Unable to confirm if test failures are introduced by change, retrying build'
        self.expect_outcome(result=SUCCESS, state_string=message)
        rc = self.run_step()
        self.expect_property('build_summary', message)
        return rc

    def test_retry_build_triggers_only_current_queue(self):
        self.configureStep()
        self.setProperty('buildername', 'iOS-13-Simulator-WK2-Tests-EWS')
        self.setProperty('triggered_by', 'ios-13-sim-build-ews')
        self.setProperty('scheduler', 'ios-13-sim-wk2-tests-ews')
        self.setProperty('first_run_failures', ['test1'])
        self.setProperty('second_run_failures', ['test1'])
        self.setProperty('clean_tree_results_exceed_failure_limit', True)
        self.setProperty('clean_tree_run_failures', [f'test{i}' for i in range(0, 30)])
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expect_outcome(result=SUCCESS, state_string='Unable to confirm if test failures are introduced by change, retrying build')
        rc = self.run_step()
        self.assertEqual(len(next_steps), 1)
        self.assertEqual(next_steps[0].set_properties['triggers'], ['ios-13-sim-wk2-tests-ews'])
        return rc

    def test_clean_tree_has_lot_of_failures(self):
        self.configureStep()
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('clean_tree_run_failures', [f'test{i}' for i in range(0, 27)])
        self.expect_outcome(result=FAILURE, state_string='Failure limit exceeded. Found at least 3 new test failures: test27 test28 test29 (failure)')
        return self.run_step()

    def test_clean_tree_has_some_failures(self):
        self.configureStep()
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('clean_tree_run_failures', [f'test{i}' for i in range(0, 10)])
        self.expect_outcome(result=FAILURE, state_string='Failure limit exceeded. Found at least 20 new test failures: test10 test11 test12 test13 test14 test15 test16 test17 test18 test19 ... (failure)')
        return self.run_step()

    def test_both_runs_exceed_failure_limit_with_failures_that_are_flaky_on_clean_tree(self):
        # A test that leaves WebKitTestRunner in a bad state fails the tests after it in every run.
        # Without the change, those pass on retry.
        self.configureStep()
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('clean_tree_run_failures', [f'test{i}' for i in range(0, 5)])
        self.setProperty('clean_tree_run_flakies', [f'test{i}' for i in range(5, 30)])
        self.expect_outcome(result=RETRY, state_string='Unable to confirm if test failures are introduced by change, retrying build (retry)')
        return self.run_step()

    def test_both_runs_exceed_failure_limit_blames_only_tests_failing_in_both(self):
        self.configureStep()
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', [f'test{i}' for i in range(25, 55)])
        self.expect_outcome(result=FAILURE, state_string='Failure limit exceeded. Found at least 5 new test failures: test25 test26 test27 test28 test29 (failure)')
        return self.run_step()

    def test_both_runs_exceed_failure_limit_without_common_failures(self):
        self.configureStep()
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', [f'test{i}' for i in range(30, 60)])
        self.expect_outcome(result=RETRY, state_string='Unable to confirm if test failures are introduced by change, retrying build (retry)')
        return self.run_step()

    def test_both_runs_exceed_failure_limit_with_failures_known_to_results_db(self):
        self.configureStep(results_db_failures={'test0', 'test1'}, results_db_flakes={'test2'})
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', ['test0', 'test1', 'test2'])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', ['test0', 'test1', 'test2'])
        self.expect_outcome(result=RETRY, state_string='Unable to confirm if test failures are introduced by change, retrying build (retry)')
        return self.run_step()

    def test_both_runs_exceed_failure_limit_with_new_failure_and_failures_known_to_results_db(self):
        self.configureStep(results_db_failures={'test0'}, results_db_flakes={'test1'})
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', ['test0', 'test1', 'test2'])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', ['test0', 'test1', 'test2'])
        self.expect_outcome(result=FAILURE, state_string='Failure limit exceeded. Found at least 1 new test failure: test2 (failure)')
        return self.run_step()

    def test_both_runs_exceed_failure_limit_does_not_excuse_modified_tests(self):
        # The results database only knows the test without the change.
        self.configureStep(results_db_failures={'test0'})
        self.setProperty('modified_tests', ['LayoutTests/test0'])
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', ['test0'])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', ['test0'])
        self.expect_outcome(result=FAILURE, state_string='Failure limit exceeded. Found at least 1 new test failure: test0 (failure)')
        return self.run_step()

    def test_both_runs_exceed_failure_limit_on_other_branch_does_not_consult_results_db(self):
        self.configureStep(results_db_failures={'test0'})
        self.setProperty('github.base.ref', 'safari-7620-branch')
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', ['test0'])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', ['test0'])
        self.expect_outcome(result=FAILURE, state_string='Failure limit exceeded. Found at least 1 new test failure: test0 (failure)')
        rc = self.run_step()
        self.assertEqual(self.results_db_queries, [])
        return rc

    def test_one_run_exceeds_failure_limit_does_not_consult_results_db_again(self):
        # The run that completed already filtered its failures through the results database.
        self.configureStep(results_db_failures={'test2'})
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('second_run_failures', ['test2'])
        self.setProperty('second_run_failures_filtered', [])
        self.expect_outcome(result=RETRY, state_string='Unable to confirm if test failures are introduced by change, retrying build (retry)')
        rc = self.run_step()
        self.assertEqual(self.results_db_queries, [])
        return rc

    def test_both_runs_exceed_failure_limit_checks_every_common_failure_with_results_db(self):
        failures = [f'test{i}' for i in range(0, 60)]
        self.configureStep(results_db_failures=set(failures))
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', failures)
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', failures)
        self.expect_outcome(result=RETRY, state_string='Unable to confirm if test failures are introduced by change, retrying build (retry)')
        rc = self.run_step()
        self.assertEqual(sorted(self.results_db_queries), sorted(failures))
        return rc

    def test_all_runs_exceed_failure_limit(self):
        self.configureStep()
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('clean_tree_results_exceed_failure_limit', True)
        self.setProperty('clean_tree_run_failures', [f'test{i}' for i in range(30, 60)])
        self.expect_outcome(result=RETRY, state_string='Unable to confirm if test failures are introduced by change, retrying build (retry)')
        return self.run_step()

    def test_first_run_exceed_failure_limit_with_failure_that_is_flaky_on_clean_tree(self):
        self.configureStep()
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('second_run_failures', ['test1'])
        self.setProperty('clean_tree_run_flakies', ['test1'])
        self.expect_outcome(result=RETRY, state_string='Unable to confirm if test failures are introduced by change, retrying build (retry)')
        return self.run_step()

    def test_first_run_exceed_failure_limit_with_new_failure_in_second_run(self):
        self.configureStep()
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('second_run_failures', ['test1', 'test2'])
        self.setProperty('clean_tree_run_flakies', ['test1'])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new test failure: test2 (failure)')
        return self.run_step()

    def test_first_run_exceed_failure_limit_with_failure_only_in_second_run(self):
        # The first run may have exited before reaching the test, and run-webkit-tests reports a crash
        # even if the test passes on retry, so one failing run doesn't identify a regression.
        self.configureStep()
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('second_run_failures', ['test40'])
        self.expect_outcome(result=RETRY, state_string='Unable to confirm if test failures are introduced by change, retrying build (retry)')
        return self.run_step()

    def test_second_run_exceed_failure_limit_with_failure_only_in_first_run(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['test40'])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', [f'test{i}' for i in range(0, 30)])
        self.expect_outcome(result=RETRY, state_string='Unable to confirm if test failures are introduced by change, retrying build (retry)')
        return self.run_step()

    def test_second_run_exceed_failure_limit_with_failure_that_is_flaky_on_clean_tree(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['test1'])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('clean_tree_run_flakies', ['test1'])
        self.expect_outcome(result=RETRY, state_string='Unable to confirm if test failures are introduced by change, retrying build (retry)')
        return self.run_step()

    def test_second_run_exceed_failure_limit_with_new_failure_in_first_run(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['test1', 'test2'])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', [f'test{i}' for i in range(0, 30)])
        self.setProperty('clean_tree_run_failures', ['test1'])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new test failure: test2 (failure)')
        return self.run_step()

    def test_clean_tree_has_lot_of_failures_and_no_new_failure(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['test1'])
        self.setProperty('second_run_failures', ['test1'])
        self.setProperty('clean_tree_run_failures', [f'test{i}' for i in range(0, 20)])
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        rc = self.run_step()
        self.expect_property('build_summary', 'Found 20 pre-existing test failures: test0, test1, test10, test11, test12, test13, test14, test15, test16, test17 ...')
        return rc

    def test_change_introduces_lot_of_failures(self):
        self.configureStep()
        self.setProperty('buildername', 'Commit-Queue')
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', [f'test{i}' for i in range(0, 300)])
        self.setProperty('second_results_exceed_failure_limit', True)
        self.setProperty('second_run_failures', [f'test{i}' for i in range(0, 300)])
        failure_message = 'Failure limit exceeded. Found at least 300 new test failures: test0 test1 test10 test100 test101 test102 test103 test104 test105 test106 ...'
        self.expect_outcome(result=FAILURE, state_string=failure_message + ' (failure)')
        rc = self.run_step()
        self.expect_property('comment_text', failure_message)
        self.expect_property('build_finish_summary', failure_message)
        return rc

    def test_change_introduces_lot_of_flakiness(self):
        self.configureStep()
        self.setProperty('first_results_exceed_failure_limit', False)
        self.setProperty('first_run_failures', [f'test{i}' for i in range(0, 5)])
        self.setProperty('second_results_exceed_failure_limit', False)
        self.setProperty('second_run_failures', [f'test{i}' for i in range(5, 12)])
        failure_message = 'Too many flaky failures: test0, test1, test10, test11, test2, test3, test4, test5, test6, test7 (failure)'
        self.expect_outcome(result=FAILURE, state_string=failure_message)
        return self.run_step()

    def test_unexpected_infra_issue(self):
        self.configureStep()
        self.setProperty('first_run_failures', [])
        self.setProperty('second_run_failures', [])
        self.setProperty('clean_tree_run_status', FAILURE)
        self.expect_outcome(result=RETRY, state_string='Unexpected infrastructure issue, retrying build (retry)')
        return self.run_step()

    def test_change_breaks_layout_tests1(self):
        self.configureStep()
        self.setProperty('first_run_failures', [])
        self.setProperty('second_run_failures', [])
        self.setProperty('clean_tree_run_failures', [])
        self.setProperty('clean_tree_run_status', SUCCESS)
        self.expect_outcome(result=FAILURE, state_string='Found unexpected failure with change (failure)')
        return self.run_step()

    def test_change_breaks_layout_tests2(self):
        self.configureStep()
        self.setProperty('first_run_failures', [])
        self.setProperty('second_run_failures', [])
        self.setProperty('clean_tree_run_failures', [])
        self.setProperty('clean_tree_run_status', WARNINGS)
        self.expect_outcome(result=FAILURE, state_string='Found unexpected failure with change (failure)')
        return self.run_step()

    def test_change_removes_skipped_test_that_fails(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['test-was-skipped-change-removed-expectation-but-still-fails.html'])
        self.setProperty('second_run_failures', ['test-was-skipped-change-removed-expectation-but-still-fails.html'])
        self.setProperty('clean_tree_run_failures', [])
        self.setProperty('clean_tree_run_status', SUCCESS)
        self.expect_outcome(result=FAILURE, state_string='Found 1 new test failure: test-was-skipped-change-removed-expectation-but-still-fails.html (failure)')
        return self.run_step()

    def test_pre_existing_flaky_failure_not_blamed(self):
        # A pre-existing flaky test fails with the change (both runs) but passes on the clean tree.
        # results-db flagged it, so it is stripped from the *_filtered lists and must not be blamed.
        self.configureStep()
        self.setProperty('first_run_failures', ['pre-existing-flaky.html'])
        self.setProperty('second_run_failures', ['pre-existing-flaky.html'])
        self.setProperty('first_run_failures_filtered', [])
        self.setProperty('second_run_failures_filtered', [])
        self.setProperty('clean_tree_run_failures', [])
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    def test_new_failure_still_reported_with_filtered_lists(self):
        # A genuinely new failure stays in the *_filtered lists and must still be reported, while the
        # pre-existing flaky one (stripped by results-db) is not blamed.
        self.configureStep()
        self.setProperty('first_run_failures', ['pre-existing-flaky.html', 'real-regression.html'])
        self.setProperty('second_run_failures', ['pre-existing-flaky.html', 'real-regression.html'])
        self.setProperty('first_run_failures_filtered', ['real-regression.html'])
        self.setProperty('second_run_failures_filtered', ['real-regression.html'])
        self.setProperty('clean_tree_run_failures', [])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new test failure: real-regression.html (failure)')
        return self.run_step()

    def test_flaky_limit_ignores_pre_existing(self):
        # >10 tests flake between the two runs, but all are pre-existing (excluded by the filtered
        # lists), so we must not report 'Too many flaky failures' and block the PR.
        self.configureStep()
        self.setProperty('first_run_failures', [f'test{i}' for i in range(0, 5)])
        self.setProperty('second_run_failures', [f'test{i}' for i in range(5, 12)])
        self.setProperty('first_run_failures_filtered', [])
        self.setProperty('second_run_failures_filtered', [])
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()


class TestFilterLayoutTestFailuresUsingResultsDB(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def _configure(self, pre_existing):
        # pre_existing: set of test names results-db considers pre-existing failures.
        self.setup_step(RunWebKitTests())
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)

        def fake_is_pre_existing(cls, test, **kwargs):
            return defer.succeed({
                'is_existing_failure': test in pre_existing,
                'pass_rate': 0 if test in pre_existing else 100,
                'raw_data': {},
                'logs': '',
                'request_failed': False,
            })

        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(fake_is_pre_existing))
        self.patch(ResultsDatabase, 'has_commit', classmethod(lambda cls, commit=None: defer.succeed(False)))
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(lambda cls, tests, **kwargs: defer.succeed((
            {test: FlakyVerdict() for test in tests}, ''))))
        return step

    @defer.inlineCallbacks
    def _check_order(self, failing_tests, pre_existing):
        step = self._configure(pre_existing)
        yield step.filter_failures_using_results_db(failing_tests)
        self.assertEqual(step.failing_tests_filtered, ['real.html'])
        self.assertEqual(sorted(step.pre_existing_failures_in_results_db), ['flaky1.html', 'flaky2.html'])

    def test_pre_existing_after_real_failure_still_stripped(self):
        # Regression guard: a pre-existing failure listed after a non-pre-existing one must still be
        # filtered out (previously an early-break stopped at the first non-pre-existing test).
        return self._check_order(
            ['real.html', 'flaky1.html', 'flaky2.html'],
            {'flaky1.html', 'flaky2.html'},
        )

    def test_pre_existing_interleaved_with_real_failure_stripped(self):
        return self._check_order(
            ['flaky1.html', 'real.html', 'flaky2.html'],
            {'flaky1.html', 'flaky2.html'},
        )

    @defer.inlineCallbacks
    def test_a_verdict_in_the_included_set_removes_the_failure(self) -> Generator[Any, Any, None]:
        step = self._configure(set())
        builds = [f'https://build.webkit.org/#/builders/1/builds/{number}' for number in (11, 12, 13)]
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(
            lambda cls, tests, **kwargs: defer.succeed(({
                test: (
                    FlakyVerdict(flaky_type='DirtyTree', build_urls=set(builds))
                    if test == 'flaky.html' else FlakyVerdict()
                ) for test in tests
            }, ''))))

        yield step.filter_failures_using_results_db(['real.html', 'flaky.html'])

        self.assertEqual(step.failing_tests_filtered, ['real.html'])
        self.assertEqual(step.pre_existing_flakes_in_results_db, {'flaky.html': 'DirtyTree'})
        self.assertEqual(step.pre_existing_failures_in_results_db, [])
        self.assertEqual(step.results_db_ignore_message(), 'Ignored pre-existing flakes: flaky.html')

    @defer.inlineCallbacks
    def test_a_verdict_outside_the_included_set_is_recorded_without_ignoring_the_failure(self) -> Generator[Any, Any, None]:
        step = self._configure(set())
        step.INCLUDED_FLAKY_VERDICTS = frozenset({'CleanTree'})
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(
            lambda cls, tests, **kwargs: defer.succeed(({
                test: (
                    FlakyVerdict(flaky_type='BetweenBuilds')
                    if test == 'flaky.html' else FlakyVerdict()
                ) for test in tests
            }, ''))))

        yield step.filter_failures_using_results_db(['real.html', 'flaky.html'])

        self.assertEqual(step.failing_tests_filtered, ['real.html', 'flaky.html'])
        self.assertEqual(step.pre_existing_flakes_in_results_db, {'flaky.html': 'BetweenBuilds'})

    @defer.inlineCallbacks
    def test_a_between_builds_verdict_with_no_intra_build_evidence_is_not_excused(self) -> Generator[Any, Any, None]:
        step = self._configure(set())
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(
            lambda cls, tests, **kwargs: defer.succeed(({
                test: (
                    FlakyVerdict(flaky_type='BetweenBuilds')
                    if test == 'flaky.html' else FlakyVerdict()
                ) for test in tests
            }, ''))))

        yield step.filter_failures_using_results_db(['real.html', 'flaky.html'])

        self.assertEqual(step.failing_tests_filtered, ['real.html', 'flaky.html'])
        self.assertEqual(step.pre_existing_flakes_in_results_db, {'flaky.html': 'BetweenBuilds'})
        self.assertEqual(step.unsupported_flakes_in_results_db, ['flaky.html'])

    @defer.inlineCallbacks
    def test_a_test_with_no_verdict_is_not_treated_as_sound(self):
        # flaky_verdicts_for answers for every test it is given, so this cannot happen today. If that
        # ever drifts, the failure must not read as a clean 'not flaky'.
        step = self._configure(set())
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(
            lambda cls, tests, **kwargs: defer.succeed(({}, ''))))

        yield step.filter_failures_using_results_db(['real.html'])

        self.assertEqual(step.failing_tests_filtered, ['real.html'])
        self.assertEqual(step.pre_existing_flakes_in_results_db, {})

    @defer.inlineCallbacks
    def test_the_ignore_message_covers_both_categories(self):
        step = self._configure({'pre-existing.html'})
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(
            lambda cls, tests, **kwargs: defer.succeed(({
                test: (
                    FlakyVerdict(flaky_type='CleanTree')
                    if test == 'flaky.html' else FlakyVerdict()
                ) for test in tests
            }, ''))))

        yield step.filter_failures_using_results_db(['pre-existing.html', 'flaky.html'])

        self.assertEqual(step.failing_tests_filtered, [])
        self.assertEqual(
            step.results_db_ignore_message(),
            'Ignored pre-existing failures: pre-existing.html\nIgnored pre-existing flakes: flaky.html',
        )

    @defer.inlineCallbacks
    def test_set_build_summary_restores_success_from_the_property(self):
        # buildbot overwrites build.results after the step that ignored the failures, so the verdict
        # has to be restored here. Driven by a property rather than the summary's wording.
        self.setup_step(SetBuildSummary())
        self.setProperty('build_summary', 'Ignored pre-existing flakes: flaky.html')
        self.setProperty('force_build_success', True)
        self.build.results = FAILURE
        self.expect_outcome(result=SUCCESS)
        yield self.run_step()
        self.assertEqual(self.build.results, SUCCESS)

    @defer.inlineCallbacks
    def test_set_build_summary_fails_a_build_with_stress_mode_failures(self):
        self.setup_step(SetBuildSummary())
        self.setProperty('build_summary', RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE)
        self.setProperty('force_build_success', True)
        self.build.results = SUCCESS
        self.expect_outcome(result=SUCCESS)
        yield self.run_step()
        self.assertEqual(self.build.results, FAILURE)

    @defer.inlineCallbacks
    def test_set_build_summary_keeps_a_cancelled_build_cancelled(self):
        self.setup_step(SetBuildSummary())
        self.setProperty('build_summary', 'Passed layout tests')
        self.build.results = CANCELLED
        self.expect_outcome(result=SUCCESS)
        yield self.run_step()
        self.assertEqual(self.build.results, CANCELLED)

    def test_ignoring_every_failure_sets_the_property_set_build_summary_reads(self):
        # The other half of the wiring: nothing else tells SetBuildSummary to keep this build green.
        class Cmd:
            rc = 1

        self.setup_step(RunWebKitTests())
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        step.incorrectLayoutLines = []
        step.failing_tests_filtered = []
        step.pre_existing_failures_in_results_db = ['pre-existing.html']
        step.pre_existing_flakes_in_results_db = ['flaky.html']
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: None)

        self.assertEqual(step.evaluateCommand(Cmd()), WARNINGS)
        self.assertTrue(self.getProperty('force_build_success'))

    @defer.inlineCallbacks
    def test_wpe_platform_is_translated_to_uppercase_for_results_db(self):
        configurations = []

        def fake_is_pre_existing(cls, test, configuration=None, **kwargs):
            configurations.append(configuration)
            return defer.succeed({
                'is_existing_failure': False, 'pass_rate': 100, 'raw_data': {}, 'logs': '', 'request_failed': False,
            })

        self.setup_step(RunWebKitTests())
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        self.setProperty('platform', 'wpe')
        self.setProperty('configuration', 'release')
        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(fake_is_pre_existing))
        self.patch(ResultsDatabase, 'has_commit', classmethod(lambda cls, commit=None: defer.succeed(False)))
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(lambda cls, tests, **kwargs: defer.succeed((
            {test: FlakyVerdict() for test in tests}, ''))))

        yield step.filter_failures_using_results_db(['real.html'])
        self.assertEqual(configurations, [dict(platform='WPE', style='release')])

    def test_queries_include_the_flavor_being_tested(self):
        # wk1 and wk2 record separate history for the same test.
        self.setup_step(RunWebKitTests())
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('flavor', 'wk2')
        self.assertEqual(
            self.get_nth_step(0).results_db_query_configuration(),
            {'platform': 'mac', 'style': 'release', 'flavor': 'wk2'},
        )

    def test_a_flavor_override_takes_precedence_over_the_flavor_property(self):
        # A step running more than one driver queries each driver's results under its own flavor.
        self.setup_step(RunWebKitTests())
        step = self.get_nth_step(0)
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('flavor', 'wk2')
        with step.overriding_results_db_flavor('wk1'):
            self.assertEqual(step.results_db_query_configuration()['flavor'], 'wk1')
            with step.overriding_results_db_flavor(None):
                self.assertEqual(step.results_db_query_configuration()['flavor'], 'wk2')
            self.assertEqual(step.results_db_query_configuration()['flavor'], 'wk1')
        self.assertEqual(step.results_db_query_configuration()['flavor'], 'wk2')
        self.assertIsNone(step.results_db_flavor_override)

    @defer.inlineCallbacks
    def test_flaky_verdicts_are_returned_without_being_recorded_on_the_step(self):
        self.setup_step(RunWebKitTests())
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(lambda cls, tests, **kwargs: defer.succeed((
            {'flaky.html': FlakyVerdict(flaky_type=ResultsDatabase.DIRTY_TREE_VERDICT, intra_build_evidence=True)}, ''))))

        verdicts = yield step.flaky_verdicts_using_results_db({'flaky.html', 'unknown.html'})
        self.assertEqual(verdicts.flaky, {'flaky.html': ResultsDatabase.DIRTY_TREE_VERDICT})
        self.assertEqual(verdicts.unknown, ['unknown.html'])
        self.assertEqual(verdicts.excused, {'flaky.html'})
        self.assertEqual(step.pre_existing_flakes_in_results_db, {})
        self.assertIsNone(self.getProperty('results-db_first_run_flaky'))

    def test_glib_queries_include_the_architecture(self):
        self.setup_step(RunWebKitTests())
        self.setProperty('platform', 'wpe')
        self.setProperty('configuration', 'release')
        self.setProperty('flavor', 'wk2')
        self.setProperty('architecture', 'x86_64')
        self.assertEqual(
            self.get_nth_step(0).results_db_query_configuration(),
            {'platform': 'WPE', 'style': 'release', 'flavor': 'wk2', 'architecture': 'x86_64'},
        )

    def test_glib_queries_prefer_the_machine_architecture(self):
        # Queues without architectures in config.json only know it from the worker.
        self.setup_step(RunWebKitTests())
        self.setProperty('platform', 'gtk')
        self.setProperty('configuration', 'release')
        self.setProperty('machine_architecture', 'arm64')
        self.assertEqual(
            self.get_nth_step(0).results_db_query_configuration(),
            {'platform': 'GTK', 'style': 'release', 'architecture': 'arm64'},
        )

    def test_glib_queries_skip_a_multi_architecture_value(self):
        self.setup_step(RunWebKitTests())
        self.setProperty('platform', 'wpe')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'x86_64 arm64')
        self.assertEqual(
            self.get_nth_step(0).results_db_query_configuration(),
            {'platform': 'WPE', 'style': 'release'},
        )

    def test_mac_queries_include_the_intel_architecture(self):
        # Most mac history is arm64, so a failure seen only on x86_64 has a high pooled pass rate.
        self.setup_step(RunWebKitTests())
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('flavor', 'wk2')
        self.setProperty('machine_architecture', 'x86_64')
        self.assertEqual(
            self.get_nth_step(0).results_db_query_configuration(),
            {'platform': 'mac', 'style': 'release', 'flavor': 'wk2', 'architecture': 'x86_64'},
        )

    def test_mac_queries_include_the_apple_silicon_architecture(self):
        self.setup_step(RunWebKitTests())
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('flavor', 'wk2')
        self.setProperty('machine_architecture', 'arm64')
        self.assertEqual(
            self.get_nth_step(0).results_db_query_configuration(),
            {'platform': 'mac', 'style': 'release', 'flavor': 'wk2', 'architecture': 'arm64'},
        )

    def test_mac_queries_pool_architectures_when_the_architecture_is_unknown(self):
        self.setup_step(RunWebKitTests())
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('flavor', 'wk2')
        self.assertEqual(
            self.get_nth_step(0).results_db_query_configuration(),
            {'platform': 'mac', 'style': 'release', 'flavor': 'wk2'},
        )

    def test_mac_queries_skip_a_multi_architecture_value(self):
        # The build queue's config.json lists both architectures, which says nothing about this worker.
        self.setup_step(RunWebKitTests())
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('flavor', 'wk2')
        self.setProperty('architecture', 'x86_64 arm64')
        self.assertEqual(
            self.get_nth_step(0).results_db_query_configuration(),
            {'platform': 'mac', 'style': 'release', 'flavor': 'wk2'},
        )

    @defer.inlineCallbacks
    def test_mac_flaky_query_uses_the_same_architecture(self):
        # EWS rows carry the worker's architecture, so the flaky-window query is scoped the same way.
        configurations = []

        def fake_flaky_verdicts_for(cls, tests, configuration=None, **kwargs):
            configurations.append(configuration)
            return defer.succeed(({test: FlakyVerdict() for test in tests}, ''))

        self.setup_step(RunWebKitTests())
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('flavor', 'wk2')
        self.setProperty('machine_architecture', 'x86_64')
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(fake_flaky_verdicts_for))

        yield step.pre_existing_flakes_using_results_db({'flaky.html'})
        self.assertEqual(configurations, [{'platform': 'mac', 'style': 'release', 'flavor': 'wk2', 'architecture': 'x86_64'}])

    def _configure_architecture_fallback(self, platform, has_results_for_architecture):
        # Records each pre-existing query's configuration; the architecture-specific one has results only if asked.
        configurations = []
        step = self._configure(pre_existing=set())
        self.setProperty('platform', platform)
        self.setProperty('configuration', 'release')
        self.setProperty('flavor', 'wk2')
        self.setProperty('machine_architecture', 'x86_64')

        def fake_is_pre_existing(cls, test, configuration=None, **kwargs):
            configurations.append(configuration)
            if 'architecture' in configuration and not has_results_for_architecture:
                return defer.succeed({'is_existing_failure': False, 'pass_rate': 'Unknown', 'raw_data': {}, 'logs': '', 'request_failed': True})
            return defer.succeed({'is_existing_failure': True, 'pass_rate': 0, 'raw_data': {}, 'logs': '', 'request_failed': False})

        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(fake_is_pre_existing))
        return step, configurations

    @defer.inlineCallbacks
    def test_mac_queries_across_architectures_when_the_architecture_has_no_results(self):
        # Intel results reach the results database after Apple Silicon ones, so a recent commit can have none yet.
        step, configurations = self._configure_architecture_fallback('mac', has_results_for_architecture=False)
        yield step.filter_failures_using_results_db(['failing.html'])
        self.assertEqual(configurations, [
            {'platform': 'mac', 'style': 'release', 'flavor': 'wk2', 'architecture': 'x86_64'},
            {'platform': 'mac', 'style': 'release', 'flavor': 'wk2'},
        ])
        self.assertEqual(step.pre_existing_failures_in_results_db, ['failing.html'])
        self.assertEqual(step.failing_tests_filtered, [])

    @defer.inlineCallbacks
    def test_mac_does_not_query_across_architectures_when_the_architecture_has_results(self):
        step, configurations = self._configure_architecture_fallback('mac', has_results_for_architecture=True)
        yield step.filter_failures_using_results_db(['failing.html'])
        self.assertEqual(configurations, [{'platform': 'mac', 'style': 'release', 'flavor': 'wk2', 'architecture': 'x86_64'}])
        self.assertEqual(step.pre_existing_failures_in_results_db, ['failing.html'])

    @defer.inlineCallbacks
    def test_gtk_does_not_query_across_architectures_when_the_architecture_has_no_results(self):
        # GTK and WPE query per architecture so that another architecture's failures never excuse this one's.
        step, configurations = self._configure_architecture_fallback('gtk', has_results_for_architecture=False)
        yield step.filter_failures_using_results_db(['failing.html'])
        self.assertEqual(configurations, [{'platform': 'GTK', 'style': 'release', 'flavor': 'wk2', 'architecture': 'x86_64'}])
        self.assertEqual(step.pre_existing_failures_in_results_db, [])
        self.assertEqual(step.failing_tests_filtered, ['failing.html'])

    def test_site_isolation_queries_keep_their_platform(self) -> None:
        # mac has its own site-isolation post-commit queue, so dropping the platform here would
        # fold another platform's history for the same test into the verdict.
        self.setup_step(RunWebKitTestsEWSSiteIsolation())
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('flavor', 'site-isolation')
        self.assertEqual(
            self.get_nth_step(0).results_db_query_configuration(),
            {'platform': 'mac', 'style': 'release', 'flavor': 'site-isolation'},
        )

    @defer.inlineCallbacks
    def test_caps_number_of_results_db_queries(self):
        # Only the first MAX_FAILURES_TO_CHECK_RESULTS_DB failures are checked against results-db.
        queried = []

        def fake_is_pre_existing(cls, test, **kwargs):
            queried.append(test)
            return defer.succeed({
                'is_existing_failure': True, 'pass_rate': 0, 'raw_data': {}, 'logs': '', 'request_failed': False,
            })

        self.setup_step(RunWebKitTests())
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(fake_is_pre_existing))
        self.patch(ResultsDatabase, 'has_commit', classmethod(lambda cls, commit=None: defer.succeed(False)))
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(lambda cls, tests, **kwargs: defer.succeed((
            {test: FlakyVerdict() for test in tests}, ''))))

        cap = RunWebKitTests.MAX_FAILURES_TO_CHECK_RESULTS_DB
        failing_tests = [f'test{i}.html' for i in range(cap + 10)]
        yield step.filter_failures_using_results_db(failing_tests)
        self.assertEqual(len(queried), cap)

    @defer.inlineCallbacks
    def test_a_test_whose_expectations_this_change_modifies_is_not_excused_as_pre_existing(self):
        # Removing an expectation claims the test passes now, which the database cannot vouch for.
        step = self._configure({'ungardened.html', 'unrelated.html'})
        self.setProperty('modified_tests', ['LayoutTests/ungardened.html'])

        yield step.filter_failures_using_results_db(['ungardened.html', 'unrelated.html'])

        self.assertEqual(step.failing_tests_filtered, ['ungardened.html'])
        self.assertEqual(step.pre_existing_failures_in_results_db, ['unrelated.html'])
        self.assertEqual(step.tests_modified_by_change, ['ungardened.html'])

    @defer.inlineCallbacks
    def test_a_test_this_change_modifies_is_not_excused_as_a_known_flake(self):
        step = self._configure(set())
        self.setProperty('modified_tests', ['LayoutTests/modified.html'])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(
            lambda cls, tests, **kwargs: defer.succeed((
                {test: FlakyVerdict(flaky_type='DirtyTree', build_urls={'https://build.webkit.org/'}) for test in tests}, ''))))

        yield step.filter_failures_using_results_db(['modified.html', 'flaky.html'])

        # flaky.html is excused by its verdict, modified.html is never queried at all.
        self.assertEqual(step.failing_tests_filtered, ['modified.html'])
        self.assertEqual(step.pre_existing_flakes_in_results_db, {'flaky.html': 'DirtyTree'})

    @defer.inlineCallbacks
    def test_results_db_is_not_queried_for_tests_this_change_modifies(self):
        queried = []

        def fake_is_pre_existing(cls, test, **kwargs):
            queried.append(test)
            return defer.succeed({
                'is_existing_failure': True, 'pass_rate': 0, 'raw_data': {}, 'logs': '', 'request_failed': False,
            })

        step = self._configure(set())
        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(fake_is_pre_existing))
        self.setProperty('modified_tests', ['LayoutTests/modified.html'])

        yield step.filter_failures_using_results_db(['modified.html', 'other.html'])

        self.assertEqual(queried, ['other.html'])

    @defer.inlineCallbacks
    def test_modified_tests_are_matched_without_the_layouttests_prefix(self):
        # FindModifiedLayoutTests stores 'LayoutTests/foo.html'; failures are reported as 'foo.html'.
        step = self._configure({'ipc/invalid-message-to-web-process-crash.html'})
        self.setProperty('modified_tests', ['LayoutTests/ipc/invalid-message-to-web-process-crash.html'])

        yield step.filter_failures_using_results_db(['ipc/invalid-message-to-web-process-crash.html'])

        self.assertEqual(step.failing_tests_filtered, ['ipc/invalid-message-to-web-process-crash.html'])
        self.assertEqual(step.pre_existing_failures_in_results_db, [])

    @defer.inlineCallbacks
    def test_tests_this_change_does_not_touch_are_still_excused(self):
        # Over-reach guard: modified_tests must not stop unrelated failures being ignored.
        step = self._configure({'unrelated.html'})
        self.setProperty('modified_tests', ['LayoutTests/modified.html'])

        yield step.filter_failures_using_results_db(['unrelated.html'])

        self.assertEqual(step.failing_tests_filtered, [])
        self.assertEqual(step.pre_existing_failures_in_results_db, ['unrelated.html'])
        self.assertEqual(step.tests_modified_by_change, [])

    @defer.inlineCallbacks
    def test_without_modified_tests_every_failure_is_still_checked(self):
        step = self._configure({'pre-existing.html'})

        yield step.filter_failures_using_results_db(['pre-existing.html', 'real.html'])

        self.assertEqual(step.failing_tests_filtered, ['real.html'])
        self.assertEqual(step.pre_existing_failures_in_results_db, ['pre-existing.html'])
        self.assertEqual(step.tests_modified_by_change, [])


class TestLayoutTestsOnQueuesRunningBothDrivers(BuildStepMixinAdditions, unittest.TestCase):
    """
    The mac WK2 queues pass `-2 -1`, so run-webkit-tests runs WebKitTestRunner and then DumpRenderTree,
    writing the WK1 results to layout-test-results/wk1/full_results.json.
    """

    WK1_TEST = 'platform/mac/fast/AppleScript/001.html'
    WK2_TEST = 'fast/forms/input-text.html'
    JSON = 'layout-test-results/full_results.json'
    WK1_JSON = 'layout-test-results/wk1/full_results.json'
    RUN_COMMAND = 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests {} 2>&1 | Tools/Scripts/filter-test-logs layout'

    # FIXME: Several test classes replace filter_failures_using_results_db on RunWebKitTests and its
    # subclasses with a stub, and never restore it. These tests need the real one, so they capture it
    # at import, before any of those run, and patch it back for each test. Those classes should use
    # self.patch() instead.
    real_filter_failures_using_results_db = staticmethod(RunWebKitTests.filter_failures_using_results_db)

    def setUp(self):
        self.longMessage = True
        self.queried = []
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    @staticmethod
    def results_json(failures=(), interrupted=False, subdirectory=None):
        tests = {}
        for test in failures:
            node = tests
            *directories, name = test.split('/')
            for directory in directories:
                node = node.setdefault(directory, {})
            node[name] = {'report': 'REGRESSION', 'expected': 'PASS', 'actual': 'TEXT'}
        label = f"'{subdirectory}'," if subdirectory else ''
        return f"ADD_RESULTS({label}{json.dumps({'tests': tests, 'interrupted': interrupted})});"

    def configureStep(self, step, pre_existing=(), additional_arguments=('-2', '-1')):
        self.setup_step(step)
        self.patch(RunWebKitTests, 'filter_failures_using_results_db', self.real_filter_failures_using_results_db)
        self.patch(ReRunWebKitTests, 'filter_failures_using_results_db', self.real_filter_failures_using_results_db)
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-sequoia')
        self.setProperty('configuration', 'release')
        if additional_arguments is not None:
            self.setProperty('additionalArguments', list(additional_arguments))

        def fake_is_pre_existing(cls, test, configuration=None, **kwargs):
            self.queried.append((test, configuration.get('flavor')))
            return defer.succeed({
                'is_existing_failure': test in pre_existing,
                'pass_rate': 0 if test in pre_existing else 100,
                'raw_data': {}, 'logs': '', 'request_failed': False,
            })

        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(fake_is_pre_existing))
        self.patch(ResultsDatabase, 'has_commit', classmethod(lambda cls, commit=None: defer.succeed(False)))
        self.next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: self.next_steps.extend(steps))

    def expect_layout_tests(self, wk2_failures=(), wk1_failures=(), wk1_interrupted=False, wk2_interrupted=False, arguments='-2 -1', command=None, **kwargs):
        expected = ExpectShell(
            workdir='wkdir',
            logfiles={'json': self.JSON, 'json-wk1': self.WK1_JSON},
            log_environ=False,
            timeout=19800,
            command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', command or self.RUN_COMMAND.format(arguments)],
            **kwargs,
        )
        expected.log('json', stdout=self.results_json(wk2_failures, interrupted=wk2_interrupted))
        expected.log('json-wk1', stdout=self.results_json(wk1_failures, interrupted=wk1_interrupted, subdirectory='wk1'))
        failures = len(wk2_failures) + len(wk1_failures)
        if failures:
            expected.log('stdio', stdout=f'Regressions: Unexpected text-only failures ({failures})\n')
        self.expectRemoteCommands(expected.exit(1 if failures else 0))

    def scheduled(self, step_class):
        return any(isinstance(step, step_class) for step in self.next_steps)

    @defer.inlineCallbacks
    def test_a_pre_existing_wk1_failure_is_excused_without_a_rerun(self):
        self.configureStep(RunWebKitTests(), pre_existing={self.WK1_TEST})
        self.expect_layout_tests(wk1_failures=[self.WK1_TEST])
        self.expect_outcome(result=WARNINGS, state_string='Ignored 1 pre-existing failure(s)')
        yield self.run_step()

        self.assertEqual(self.queried, [(self.WK1_TEST, 'wk1')])
        self.assertEqual(self.getProperty('first_run_failures'), [])
        self.assertEqual(self.getProperty('first_run_wk1_failures'), [self.WK1_TEST])
        self.assertEqual(self.getProperty('first_run_wk1_failures_filtered'), [])
        self.assertEqual(self.getProperty('results-db_first_run_wk1_pre_existing'), [self.WK1_TEST])
        self.assertEqual(self.getProperty('build_summary'), f'Ignored pre-existing failures: {self.WK1_TEST} (WK1)')
        self.assertTrue(self.getProperty('force_build_success'))
        self.assertFalse(self.scheduled(ReRunWebKitTests))

    @defer.inlineCallbacks
    def test_a_new_wk1_failure_is_rerun(self):
        self.configureStep(RunWebKitTests())
        self.expect_layout_tests(wk1_failures=[self.WK1_TEST])
        self.expect_outcome(result=FAILURE, state_string='1 failures')
        yield self.run_step()

        self.assertEqual(self.queried, [(self.WK1_TEST, 'wk1')])
        self.assertEqual(self.getProperty('first_run_wk1_failures'), [self.WK1_TEST])
        self.assertEqual(self.getProperty('first_run_wk1_failures_filtered'), [self.WK1_TEST])
        self.assertTrue(self.scheduled(ReRunWebKitTests))
        # The build stays labelled wk2, the wk1 queries do not leak into later ones.
        self.assertEqual(self.getProperty('flavor'), 'wk2')
        self.assertEqual(self.get_nth_step(0).results_db_query_configuration()['flavor'], 'wk2')

    @defer.inlineCallbacks
    def test_each_driver_queries_its_own_flavor(self):
        self.configureStep(RunWebKitTests(), pre_existing={self.WK2_TEST})
        self.expect_layout_tests(wk2_failures=[self.WK2_TEST], wk1_failures=[self.WK1_TEST])
        self.expect_outcome(result=FAILURE, state_string='2 failures')
        yield self.run_step()

        self.assertEqual(self.queried, [(self.WK2_TEST, 'wk2'), (self.WK1_TEST, 'wk1')])
        self.assertEqual(self.getProperty('first_run_failures_filtered'), [])
        self.assertEqual(self.getProperty('first_run_wk1_failures_filtered'), [self.WK1_TEST])
        self.assertEqual(self.getProperty('results-db_first_run_pre_existing'), [self.WK2_TEST])
        self.assertEqual(self.getProperty('results-db_first_run_wk1_pre_existing'), [])
        # The unexcused WK1 failure keeps the step from being excused.
        self.assertTrue(self.scheduled(ReRunWebKitTests))

    def configure_feature_branch(self, has_commit=True, identifier='328669.12@swift-adoption-experiments'):
        self.commits_checked = []

        def fake_has_commit(cls, commit=None):
            self.commits_checked.append(commit)
            return defer.succeed(has_commit)

        self.patch(ResultsDatabase, 'has_commit', classmethod(fake_has_commit))
        self.setProperty('github.base.ref', 'swift-adoption-experiments')
        self.setProperty('identifier', identifier)

    @defer.inlineCallbacks
    def test_feature_branch_excuses_a_failure_pre_existing_at_the_branch_point(self):
        self.configureStep(RunWebKitTests(), pre_existing={self.WK2_TEST})
        self.configure_feature_branch()
        self.expect_layout_tests(wk2_failures=[self.WK2_TEST])
        self.expect_outcome(result=WARNINGS, state_string='Ignored 1 pre-existing failure(s)')
        yield self.run_step()

        self.assertEqual(self.commits_checked, ['328669@main'])
        self.assertEqual(self.getProperty('first_run_failures_filtered'), [])
        self.assertFalse(self.scheduled(ReRunWebKitTests))

    @defer.inlineCallbacks
    def test_feature_branch_does_not_filter_without_the_branch_point_in_results_db(self):
        self.configureStep(RunWebKitTests(), pre_existing={self.WK2_TEST})
        self.configure_feature_branch(has_commit=False)
        self.expect_layout_tests(wk2_failures=[self.WK2_TEST])
        self.expect_outcome(result=FAILURE, state_string='1 failures')
        yield self.run_step()

        self.assertEqual(self.commits_checked, ['328669@main'])
        self.assertEqual(self.queried, [])
        self.assertEqual(self.getProperty('first_run_failures_filtered'), [self.WK2_TEST])
        self.assertTrue(self.scheduled(ReRunWebKitTests))

    @defer.inlineCallbacks
    def test_feature_branch_does_not_filter_without_a_usable_identifier(self):
        self.configureStep(RunWebKitTests(), pre_existing={self.WK2_TEST})
        self.configure_feature_branch(identifier=None)
        self.expect_layout_tests(wk2_failures=[self.WK2_TEST])
        self.expect_outcome(result=FAILURE, state_string='1 failures')
        yield self.run_step()

        self.assertEqual(self.commits_checked, [])
        self.assertEqual(self.queried, [])
        self.assertTrue(self.scheduled(ReRunWebKitTests))

    @defer.inlineCallbacks
    def test_production_branch_does_not_filter(self):
        self.configureStep(RunWebKitTests(), pre_existing={self.WK2_TEST})
        self.setProperty('github.base.ref', 'safari-7620-branch')
        self.setProperty('identifier', '7620.1.2@safari-7620-branch')
        self.expect_layout_tests(wk2_failures=[self.WK2_TEST])
        self.expect_outcome(result=FAILURE, state_string='1 failures')
        yield self.run_step()

        self.assertEqual(self.queried, [])
        self.assertTrue(self.scheduled(ReRunWebKitTests))

    def test_feature_branch_point_identifier(self):
        self.setup_step(RunWebKitTests())
        step = self.get_nth_step(0)
        for base, identifier, expected in (
            ('swift-adoption-experiments', '328669.12@swift-adoption-experiments', '328669@main'),
            ('swift-adoption-experiments', '328669@main', '328669@main'),
            ('feature/foo', '1000.3@feature/foo', '1000@main'),
            ('swift-adoption-experiments', '328669.12@other-branch', None),
            ('swift-adoption-experiments', '328669.12@main', None),
            ('swift-adoption-experiments', 'garbage', None),
            ('swift-adoption-experiments', None, None),
            ('main', '328669@main', None),
            ('safari-7620-branch', '7620.1@safari-7620-branch', None),
        ):
            self.setProperty('github.base.ref', base)
            self.setProperty('identifier', identifier)
            self.assertEqual(step.feature_branch_point_identifier(), expected, msg=f'{base} {identifier}')
            self.assertEqual(step.should_check_results_db(), base == 'main' or expected is not None, msg=f'{base} {identifier}')

    @defer.inlineCallbacks
    def test_wk1_flakiness_verdicts_are_kept_apart_from_the_wk2_ones(self):
        flaky_queries = []

        def fake_flaky_verdicts_for(cls, tests, configuration=None, **kwargs):
            flaky_queries.append((sorted(tests), configuration.get('flavor')))
            return defer.succeed(({
                test: FlakyVerdict(flaky_type=ResultsDatabase.DIRTY_TREE_VERDICT, intra_build_evidence=True) for test in tests if test == self.WK1_TEST
            }, ''))

        self.configureStep(RunWebKitTests())
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(fake_flaky_verdicts_for))
        self.expect_layout_tests(wk2_failures=[self.WK2_TEST], wk1_failures=[self.WK1_TEST])
        self.expect_outcome(result=FAILURE, state_string='2 failures')
        yield self.run_step()

        step = self.get_nth_step(0)
        self.assertEqual(flaky_queries, [([self.WK2_TEST], 'wk2'), ([self.WK1_TEST], 'wk1')])
        self.assertEqual(self.getProperty('results-db_first_run_flaky'), {})
        self.assertEqual(self.getProperty('results-db_first_run_wk1_flaky'), {self.WK1_TEST: ResultsDatabase.DIRTY_TREE_VERDICT})
        self.assertEqual(self.getProperty('results-db_first_run_wk1_flaky_unknown'), [])
        self.assertEqual(self.getProperty('first_run_failures_filtered'), [self.WK2_TEST])
        self.assertEqual(self.getProperty('first_run_wk1_failures_filtered'), [])
        self.assertEqual(step.pre_existing_flakes_in_results_db, {})
        self.assertEqual(step.failing_tests_filtered, [self.WK2_TEST])
        self.assertEqual(step.results_db_ignored_tests(), ([], [f'{self.WK1_TEST} (WK1)']))
        # The unexcused WK2 failure keeps the step from being excused.
        self.assertTrue(self.scheduled(ReRunWebKitTests))

    @defer.inlineCallbacks
    def test_pre_existing_failures_under_both_drivers_are_excused(self):
        self.configureStep(RunWebKitTests(), pre_existing={self.WK2_TEST, self.WK1_TEST})
        self.expect_layout_tests(wk2_failures=[self.WK2_TEST], wk1_failures=[self.WK1_TEST])
        self.expect_outcome(result=WARNINGS, state_string='Ignored 2 pre-existing failure(s)')
        yield self.run_step()

        self.assertEqual(self.getProperty('build_summary'), f'Ignored pre-existing failures: {self.WK2_TEST}, {self.WK1_TEST} (WK1)')
        self.assertFalse(self.scheduled(ReRunWebKitTests))

    @defer.inlineCallbacks
    def test_wk1_failures_left_unchecked_are_not_excused(self):
        # The WK1 run hit the failure limit, so its failures were never checked against results-db.
        self.configureStep(RunWebKitTests(), pre_existing={self.WK2_TEST})
        self.expect_layout_tests(wk2_failures=[self.WK2_TEST], wk1_failures=[self.WK1_TEST], wk1_interrupted=True)
        self.expect_outcome(result=FAILURE, state_string='2 failures')
        yield self.run_step()

        self.assertEqual(self.queried, [(self.WK2_TEST, 'wk2')])
        self.assertTrue(self.getProperty('first_results_wk1_exceed_failure_limit'))
        self.assertIsNone(self.getProperty('first_run_wk1_failures_filtered'))
        self.assertTrue(self.scheduled(ReRunWebKitTests))

    @defer.inlineCallbacks
    def test_a_test_failing_under_wk2_and_passing_under_wk1(self):
        self.configureStep(RunWebKitTests())
        self.expect_layout_tests(wk2_failures=[self.WK2_TEST])
        self.expect_outcome(result=FAILURE, state_string='1 failures')
        yield self.run_step()

        self.assertEqual(self.getProperty('first_run_failures'), [self.WK2_TEST])
        self.assertEqual(self.getProperty('first_run_wk1_failures'), [])
        self.assertEqual(self.queried, [(self.WK2_TEST, 'wk2')])

    @defer.inlineCallbacks
    def test_a_queue_without_wk1_reads_only_the_wk2_results(self):
        self.configureStep(RunWebKitTests(), additional_arguments=['-2'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.JSON},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', self.RUN_COMMAND.format('-2')])
            .log('json', stdout=self.results_json([self.WK2_TEST]))
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        yield self.run_step()

        self.assertEqual(self.getProperty('first_run_failures'), [self.WK2_TEST])
        self.assertIsNone(self.getProperty('first_run_wk1_failures'))
        self.assertIsNone(self.getProperty('first_results_wk1_exceed_failure_limit'))
        self.assertTrue(self.scheduled(ReRunWebKitTests))

    def test_only_a_run_of_both_drivers_reads_the_wk1_results(self):
        self.setup_step(RunWebKitTests())
        step = self.get_nth_step(0)
        for additional_arguments, driver, expected in (
            (['-2', '-1'], None, True),
            (['--webkit-test-runner', '--dump-render-tree'], None, True),
            (['-1'], 'WebKitTestRunner', True),
            (['-1'], None, False),
            (['-1'], 'DumpRenderTree', False),
            (['-2'], None, False),
            (['--exclude-tests', 'imported/w3c/web-platform-tests'], None, False),
            (None, None, False),
        ):
            self.setProperty('additionalArguments', additional_arguments)
            step.layout_test_driver = driver
            self.assertEqual(step.runs_wk1_in_subdirectory(), expected, (additional_arguments, driver))

    def test_stress_mode_does_not_read_the_wk1_results(self):
        # It ignores additionalArguments, so it never runs both drivers.
        self.setup_step(RunWebKitTestsInStressMode())
        self.setProperty('additionalArguments', ['-2', '-1'])
        self.assertFalse(self.get_nth_step(0).runs_wk1_in_subdirectory())

    @defer.inlineCallbacks
    def test_a_consistent_wk1_failure_is_rerun_on_the_clean_tree(self):
        self.configureStep(ReRunWebKitTests())
        self.setProperty('first_run_failures', [])
        self.setProperty('first_run_wk1_failures', [self.WK1_TEST])
        self.expect_layout_tests(wk1_failures=[self.WK1_TEST])
        self.expect_outcome(result=FAILURE, state_string='1 failures')
        yield self.run_step()

        self.assertEqual(self.getProperty('second_run_wk1_failures'), [self.WK1_TEST])
        self.assertEqual(self.getProperty('second_run_wk1_failures_filtered'), [self.WK1_TEST])
        self.assertTrue(self.scheduled(RunWebKitTestsWithoutChange))

    @defer.inlineCallbacks
    def test_a_missing_wk1_json_is_logged(self):
        # The WK2 run stopped at the failure limit, so run-webkit-tests never started DumpRenderTree.
        self.configureStep(RunWebKitTests())
        expected = ExpectShell(
            workdir='wkdir',
            logfiles={'json': self.JSON, 'json-wk1': self.WK1_JSON},
            log_environ=False,
            timeout=19800,
            command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', self.RUN_COMMAND.format('-2 -1')],
        )
        expected.log('json', stdout=self.results_json([self.WK2_TEST], interrupted=True))
        expected.log('stdio', stdout='Regressions: Unexpected text-only failures (1)\n')
        self.expectRemoteCommands(expected.exit(1))
        self.expect_outcome(result=FAILURE, state_string='1 failures')
        yield self.run_step()

        self.assertIsNone(self.getProperty('first_run_wk1_failures'))
        self.assertIn('No WK1 results for first_run: wk1/full_results.json is missing or unreadable', self.get_nth_step(0).logs['json-wk1'].stdout)

    @defer.inlineCallbacks
    def test_wk1_runs_past_the_failure_limit_are_not_compared(self):
        self.configureStep(ReRunWebKitTests())
        self.setProperty('first_run_failures', [])
        self.setProperty('first_run_wk1_failures', [self.WK1_TEST])
        self.setProperty('first_results_wk1_exceed_failure_limit', True)
        self.expect_layout_tests(wk1_failures=[self.WK1_TEST])
        self.expect_outcome(result=FAILURE, state_string='1 failures')
        yield self.run_step()

        step = self.get_nth_step(0)
        self.assertIn('A WK1 run exceeded the failure limit, so the two WK1 runs are not comparable', step.logs[step.results_db_log_name].stdout)

    @defer.inlineCallbacks
    def test_wk1_failures_that_do_not_reproduce_are_flaky(self):
        other_wk1_test = 'platform/mac/fast/AppleScript/array.html'
        self.configureStep(ReRunWebKitTests())
        self.setProperty('first_run_failures', [])
        self.setProperty('first_run_wk1_failures', [self.WK1_TEST])
        self.expect_layout_tests(wk1_failures=[other_wk1_test])
        self.expect_outcome(result=WARNINGS, state_string='1 failures')
        yield self.run_step()

        self.assertEqual(self.getProperty('build_summary'), f'Found flaky tests in re-run: {self.WK1_TEST} (WK1), {other_wk1_test} (WK1)')
        self.assertFalse(self.scheduled(RunWebKitTestsWithoutChange))

    @defer.inlineCallbacks
    def test_the_same_test_failing_under_different_drivers_is_not_consistent(self):
        self.configureStep(ReRunWebKitTests())
        self.setProperty('first_run_failures', [self.WK2_TEST])
        self.expect_layout_tests(wk1_failures=[self.WK2_TEST])
        self.expect_outcome(result=WARNINGS, state_string='1 failures')
        yield self.run_step()

        self.assertEqual(self.getProperty('build_summary'), f'Found flaky tests in re-run: {self.WK2_TEST}, {self.WK2_TEST} (WK1)')

    def clean_tree_command(self, arguments, tests):
        return (
            'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release '
            '--results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 60 --skip-failing-tests '
            f'{arguments} --builder-name macOS-Sequoia-Release-WK2-Tests-EWS --build-number 123 --buildbot-worker ews126 '
            f'--buildbot-master {EWS_BUILD_HOSTNAMES[0]} --report https://results.webkit.org/ --skipped=always {tests} '
            '2>&1 | Tools/Scripts/filter-test-logs layout'
        )

    def configure_clean_tree(self):
        os.environ['RESULTS_SERVER_API_KEY'] = 'test-api-key'
        self.configureStep(RunWebKitTestsWithoutChange())
        self.setProperty('buildername', 'macOS-Sequoia-Release-WK2-Tests-EWS')
        self.setProperty('buildnumber', '123')
        self.setProperty('workername', 'ews126')

    @defer.inlineCallbacks
    def test_the_clean_tree_runs_wk1_only_failures(self):
        self.configure_clean_tree()
        self.setProperty('first_run_wk1_failures', [self.WK1_TEST])
        self.setProperty('first_run_wk1_failures_filtered', [self.WK1_TEST])
        self.setProperty('second_run_wk1_failures', [self.WK1_TEST])
        self.expect_layout_tests(
            wk1_failures=[self.WK1_TEST],
            command=self.clean_tree_command('-2 -1', self.WK1_TEST),
            env={'RESULTS_SERVER_API_KEY': 'test-api-key'},
        )
        self.expect_outcome(result=FAILURE, state_string='1 failures')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()

        self.assertEqual(self.getProperty('clean_tree_run_wk1_failures'), [self.WK1_TEST])
        self.assertTrue(self.scheduled(AnalyzeLayoutTestsResults))

    @defer.inlineCallbacks
    def test_the_clean_tree_runs_failures_of_both_drivers(self):
        # Each test runs under both drivers.
        self.configure_clean_tree()
        self.setProperty('first_run_failures', [self.WK2_TEST])
        self.setProperty('first_run_failures_filtered', [self.WK2_TEST])
        self.setProperty('first_run_wk1_failures', [self.WK1_TEST, 'pre-existing.html'])
        self.setProperty('first_run_wk1_failures_filtered', [self.WK1_TEST])
        self.setProperty('second_run_failures', [self.WK2_TEST])
        self.setProperty('second_run_wk1_failures', [self.WK1_TEST])
        self.expect_layout_tests(
            command=self.clean_tree_command('-2 -1', f'{self.WK2_TEST} {self.WK1_TEST}'),
            env={'RESULTS_SERVER_API_KEY': 'test-api-key'},
        )
        self.expect_outcome(result=SUCCESS, state_string='layout-tests')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()

        self.assertEqual(self.getProperty('clean_tree_run_failures'), [])
        self.assertEqual(self.getProperty('clean_tree_run_wk1_failures'), [])

    def configure_analysis(self, first_run=(), second_run=(), clean_tree=(), first_run_wk1=(), second_run_wk1=(), clean_tree_wk1=()):
        self.setup_step(AnalyzeLayoutTestsResults())
        self.stdio = []
        step = self.get_nth_step(0)
        add_to_log = step._addToLog

        def record_stdio(log_name, message):
            if log_name == 'stdio':
                self.stdio.append(message)
            return add_to_log(log_name, message)
        step._addToLog = record_stdio
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('flavor', 'wk2')
        self.setProperty('os_version', '15.5')
        self.setProperty('architecture', 'arm64')
        self.setProperty('first_results_exceed_failure_limit', False)
        self.setProperty('second_results_exceed_failure_limit', False)
        self.setProperty('clean_tree_results_exceed_failure_limit', False)
        self.setProperty('first_run_failures', list(first_run))
        self.setProperty('second_run_failures', list(second_run))
        self.setProperty('clean_tree_run_failures', list(clean_tree))
        for name, tests in (('first_run_wk1', first_run_wk1), ('second_run_wk1', second_run_wk1), ('clean_tree_run_wk1', clean_tree_wk1)):
            if tests is not None:
                self.setProperty(f'{name}_failures', list(tests))
        results = {test: {'actual': 'TEXT', 'expected': 'PASS'} for test in set(first_run) | set(second_run) | set(first_run_wk1) | set(second_run_wk1 or [])}
        for name in ('first_run_results', 'second_run_results', 'first_run_wk1_results', 'second_run_wk1_results'):
            self.setProperty(name, results)

    @defer.inlineCallbacks
    def test_a_new_wk1_failure_is_blamed_with_the_wk1_label(self):
        self.configure_analysis(first_run_wk1=[self.WK1_TEST], second_run_wk1=[self.WK1_TEST])
        self.expect_outcome(result=FAILURE, state_string=f'Found 1 new test failure: {self.WK1_TEST} (WK1) (failure)')
        yield self.run_step()

        self.assertEqual(self.getProperty('new_failures_introduced_by_change'), [])
        self.assertEqual(self.getProperty('new_wk1_failures_introduced_by_change'), [self.WK1_TEST])
        self.assertEqual([(report['configuration']['flavor'], list(report['results'])) for report in self.results_db_reports], [('wk1', [self.WK1_TEST])])

    @defer.inlineCallbacks
    def test_a_wk1_failure_is_only_explained_by_a_wk1_clean_tree_failure(self):
        self.configure_analysis(first_run_wk1=[self.WK1_TEST], second_run_wk1=[self.WK1_TEST], clean_tree=[self.WK1_TEST])
        self.expect_outcome(result=FAILURE, state_string=f'Found 1 new test failure: {self.WK1_TEST} (WK1) (failure)')
        yield self.run_step()

    @defer.inlineCallbacks
    def test_a_wk1_failure_on_the_clean_tree_is_pre_existing(self):
        self.configure_analysis(first_run_wk1=[self.WK1_TEST], second_run_wk1=[self.WK1_TEST], clean_tree_wk1=[self.WK1_TEST])
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        yield self.run_step()

        self.assertEqual(self.getProperty('build_summary'), f'Found 1 pre-existing test failure: {self.WK1_TEST} (WK1)')

    @defer.inlineCallbacks
    def test_a_wk2_failure_is_not_explained_by_a_wk1_clean_tree_failure(self):
        self.configure_analysis(first_run=[self.WK2_TEST], second_run=[self.WK2_TEST], clean_tree_wk1=[self.WK2_TEST])
        self.expect_outcome(result=FAILURE, state_string=f'Found 1 new test failure: {self.WK2_TEST} (failure)')
        yield self.run_step()

        self.assertEqual(self.getProperty('new_failures_introduced_by_change'), [self.WK2_TEST])
        self.assertIsNone(self.getProperty('new_wk1_failures_introduced_by_change'))

    @defer.inlineCallbacks
    def test_new_and_pre_existing_failures_under_both_drivers(self):
        self.configure_analysis(
            first_run=[self.WK2_TEST], second_run=[self.WK2_TEST],
            first_run_wk1=[self.WK1_TEST, self.WK2_TEST], second_run_wk1=[self.WK1_TEST, self.WK2_TEST], clean_tree_wk1=[self.WK2_TEST],
        )
        self.expect_outcome(result=FAILURE, state_string=f'Found 2 new test failures: {self.WK2_TEST} {self.WK1_TEST} (WK1) (failure)')
        yield self.run_step()

        self.assertEqual(self.getProperty('new_failures_introduced_by_change'), [self.WK2_TEST])
        self.assertEqual(self.getProperty('new_wk1_failures_introduced_by_change'), [self.WK1_TEST])
        self.assertEqual(
            sorted((report['configuration']['flavor'], list(report['results'])) for report in self.results_db_reports),
            [('wk1', [self.WK1_TEST]), ('wk2', [self.WK2_TEST])],
        )

    @defer.inlineCallbacks
    def test_wk1_failures_are_not_blamed_without_wk1_clean_tree_results(self):
        self.configure_analysis(
            first_run=[self.WK2_TEST], second_run=[self.WK2_TEST],
            first_run_wk1=[self.WK1_TEST], second_run_wk1=[self.WK1_TEST], clean_tree_wk1=None,
        )
        self.expect_outcome(result=FAILURE, state_string=f'Found 1 new test failure: {self.WK2_TEST} (failure)')
        yield self.run_step()

        self.assertEqual(self.stdio, [
            'The clean tree run produced no WK1 results, so these WK1 failures are left out of the analysis instead of being blamed on the change: '
            f'{self.WK1_TEST}\n',
        ])
        self.assertIsNone(self.getProperty('new_wk1_failures_introduced_by_change'))

    @defer.inlineCallbacks
    def test_wk1_failures_excused_by_results_db_need_no_wk1_clean_tree_results(self):
        # The clean tree only runs the failures results-db did not excuse, so it has no WK1 results to report.
        self.configure_analysis(
            first_run=[self.WK2_TEST], second_run=[self.WK2_TEST],
            first_run_wk1=[self.WK1_TEST], second_run_wk1=[self.WK1_TEST], clean_tree_wk1=None,
        )
        self.setProperty('first_run_wk1_failures_filtered', [])
        self.setProperty('second_run_wk1_failures_filtered', [])
        self.expect_outcome(result=FAILURE, state_string=f'Found 1 new test failure: {self.WK2_TEST} (failure)')
        yield self.run_step()

        self.assertEqual(self.stdio, [])
        self.assertIsNone(self.getProperty('new_wk1_failures_introduced_by_change'))

    @defer.inlineCallbacks
    def test_only_wk1_failures_without_wk1_clean_tree_results(self):
        # With the WK1 failures left out, nothing is left to analyze; the build is handled like runs
        # that listed no failing tests.
        self.configure_analysis(first_run_wk1=[self.WK1_TEST], second_run_wk1=[self.WK1_TEST], clean_tree_wk1=None)
        self.setProperty('clean_tree_run_status', SUCCESS)
        self.expect_outcome(result=FAILURE, state_string='Found unexpected failure with change (failure)')
        yield self.run_step()

        self.assertEqual(self.stdio, [
            'The clean tree run produced no WK1 results, so these WK1 failures are left out of the analysis instead of being blamed on the change: '
            f'{self.WK1_TEST}\n'
            'No other test failed with the change, so the runs with the change are handled as if they had reported no failing tests.\n',
        ])
        self.assertIsNone(self.getProperty('new_wk1_failures_introduced_by_change'))

    def test_wk1_tags_round_trip(self):
        tagged = {self.WK2_TEST} | tag_wk1_tests([self.WK1_TEST, self.WK2_TEST])
        self.assertEqual(tagged, {self.WK2_TEST, f'{self.WK1_TEST} (WK1)', f'{self.WK2_TEST} (WK1)'})
        self.assertEqual(split_wk1_tagged_tests(tagged), ({self.WK2_TEST}, {self.WK1_TEST, self.WK2_TEST}))
        self.assertEqual(strip_wk1_tag(f'{self.WK1_TEST} (WK1)'), self.WK1_TEST)
        self.assertEqual(strip_wk1_tag(self.WK2_TEST), self.WK2_TEST)


class TestRunWebKitTestsRedTree(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'layout-test-results/full_results.json'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(RunWebKitTestsRedTree())
        self.setProperty('platform', 'wpe')
        self.setProperty('fullPlatform', 'wpe')
        self.setProperty('configuration', 'release')

    def test_success(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --wpe --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 500 --skip-failing-tests --enable-core-dumps-nolimit 2>&1 | Tools/Scripts/filter-test-logs layout']
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        return self.run_step()

    def test_set_properties_when_executed_scope_this_class(self):
        self.configureStep()
        first_run_failures = ['fast/css/test1.html', 'fast/svg/test2.svg', 'imported/test/test3.html']
        first_run_flakies = ['fast/css/flaky1.html', 'fast/svg/flaky2.svg', 'imported/test/flaky3.html']
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --wpe --results-directory layout-test-results --debug-rwt-logging --exit-after-n-failures 500 --skip-failing-tests --enable-core-dumps-nolimit 2>&1 | Tools/Scripts/filter-test-logs layout']
                        )
            .exit(2)
        )
        # Patch LayoutTestFailures.results_from_string() to report the expected values
        # Check this values end on the properties this class should define
        mock_test_failures = self.layout_test_failures(first_run_failures, first_run_flakies, False)
        self.patch(LayoutTestFailures, 'results_from_string', lambda f: mock_test_failures)
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        rc = self.run_step()
        # Note: first_run properties are considered to belong to RunWebKitTestsRedTree() in this case, so they should be set to mock_test_failures
        self.expect_property('first_run_failures', first_run_failures)
        self.expect_property('first_run_flakies', first_run_flakies)
        self.assertFalse(self.getProperty('first_results_exceed_failure_limit'))
        return rc

    def test_last_try_unexpected_failure_without_list_of_failing_tests_then_schedule_update_libs_and_test_without_change(self):
        self.configureStep()
        self.setProperty('first_run_failures', [])
        self.setProperty('first_run_flakies', [])
        self.setProperty('retry_count', AnalyzeLayoutTestsResultsRedTree.MAX_RETRY)
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.patch(RunWebKitTestsRedTree, 'evaluateResult', lambda s, r: r)
        self.get_nth_step(0).evaluateCommand(FAILURE)
        self.assertTrue(RevertAppliedChanges() in next_steps)
        self.assertTrue(InstallWpeDependencies() in next_steps)
        self.assertTrue(CompileWebKitWithoutChange(retry_build_on_failure=True))
        self.assertTrue(RunWebKitTestsWithoutChangeRedTree() in next_steps)

    def test_flakies_but_no_failures_then_go_to_analyze_results(self):
        self.configureStep()
        self.setProperty('first_run_failures', [])
        self.setProperty('first_run_flakies', ['fast/css/flaky1.html', 'fast/svg/flaky2.svg', 'imported/test/flaky3.html'])
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.patch(RunWebKitTestsRedTree, 'evaluateResult', lambda s, r: r)
        self.get_nth_step(0).evaluateCommand(SUCCESS)
        self.assertFalse(RevertAppliedChanges() in next_steps)
        self.assertFalse(InstallWpeDependencies() in next_steps)
        self.assertFalse(RunWebKitTestsWithoutChangeRedTree() in next_steps)
        self.assertTrue(AnalyzeLayoutTestsResultsRedTree() in next_steps)

    def test_failures_all_pre_existing_in_results_db_then_pass_without_repeating(self):
        self.configureStep()
        pre_existing = ['fast/css/pre-existing1.html', 'fast/css/pre-existing2.html']
        self.setProperty('first_run_failures', pre_existing)
        self.setProperty('first_run_flakies', [])
        self.setProperty('results-db_first_run_pre_existing', pre_existing)
        step = self.get_nth_step(0)
        step.pre_existing_failures_in_results_db = pre_existing
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.patch(RunWebKitTestsRedTree, 'evaluateResult', lambda s, r: r)
        self.assertEqual(step.evaluateCommand(FAILURE), WARNINGS)
        self.assertFalse(RunWebKitTestsRepeatFailuresRedTree() in next_steps)
        self.assertFalse(AnalyzeLayoutTestsResultsRedTree() in next_steps)
        self.assertFalse(RunWebKitTestsWithoutChangeRedTree() in next_steps)
        self.assertTrue(ArchiveTestResults() in next_steps)
        self.assertEqual(self.getProperty('build_summary'), 'Ignored pre-existing failures: fast/css/pre-existing1.html, fast/css/pre-existing2.html')
        self.assertTrue(self.getProperty('force_build_success'))

    def test_failures_all_pre_existing_in_results_db_keep_stress_mode_failure(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['fast/css/pre-existing.html'])
        self.setProperty('first_run_flakies', [])
        self.setProperty('results-db_first_run_pre_existing', ['fast/css/pre-existing.html'])
        self.setProperty('build_summary', RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE)
        step = self.get_nth_step(0)
        step.pre_existing_failures_in_results_db = ['fast/css/pre-existing.html']
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: None)
        self.patch(RunWebKitTestsRedTree, 'evaluateResult', lambda s, r: r)
        step.evaluateCommand(FAILURE)
        self.assertEqual(self.getProperty('build_summary'), RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE)

    def test_success_keep_stress_mode_failure(self):
        self.configureStep()
        self.setProperty('first_run_failures', [])
        self.setProperty('first_run_flakies', [])
        self.setProperty('build_summary', RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE)
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: None)
        self.patch(RunWebKitTestsRedTree, 'evaluateResult', lambda s, r: r)
        self.get_nth_step(0).evaluateCommand(SUCCESS)
        self.assertEqual(self.getProperty('build_summary'), RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE)

    def test_failures_all_pre_existing_in_results_db_with_flakies_then_go_to_analyze_results(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['fast/css/pre-existing.html'])
        self.setProperty('first_run_flakies', ['fast/css/flaky1.html'])
        self.setProperty('results-db_first_run_pre_existing', ['fast/css/pre-existing.html'])
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.patch(RunWebKitTestsRedTree, 'evaluateResult', lambda s, r: r)
        self.get_nth_step(0).evaluateCommand(FAILURE)
        self.assertFalse(RunWebKitTestsRepeatFailuresRedTree() in next_steps)
        self.assertTrue(AnalyzeLayoutTestsResultsRedTree() in next_steps)

    def test_failures_partly_pre_existing_in_results_db_then_repeat_failures(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['fast/css/pre-existing.html', 'fast/css/test1.html'])
        self.setProperty('first_run_flakies', [])
        self.setProperty('results-db_first_run_pre_existing', ['fast/css/pre-existing.html'])
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.patch(RunWebKitTestsRedTree, 'evaluateResult', lambda s, r: r)
        self.assertEqual(self.get_nth_step(0).evaluateCommand(FAILURE), FAILURE)
        self.assertTrue(RunWebKitTestsRepeatFailuresRedTree() in next_steps)


class TestReportToResultsDB(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self, StepClass=RunWebKitTests):
        self.setup_step(StepClass())
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('os_version', '14.6.1')
        self.setProperty('configuration', 'release')
        self.setProperty('flavor', 'wk2')
        self.setProperty('identifier', '286000@main')
        self.setProperty('remote', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.number', 12345)
        self.setProperty('github.head.sha', 'abc123')
        self.setProperty('got_revision', 'def456')
        self.setProperty('commit_timestamp', 1599000000)
        self.setProperty('buildnumber', 678)
        self.setProperty('architecture', 'arm64')
        self.setProperty('workername', 'bot123')
        self.setProperty('owners', ['jdoe'])
        self.setProperty('retry_count', 0)
        return step

    FLAKE = {'fast/flaky.html': dict(expected='PASS', actual='TEXT PASS')}

    @defer.inlineCallbacks
    def test_reports_the_configuration_the_tests_ran_in(self):
        step = self.configureStep()
        yield step.report_to_results_db(self.FLAKE, flaky_type='WithinStepDirtyTree', stage='first-run')

        self.assertEqual(len(self.results_db_reports), 1)
        report = self.results_db_reports[0]
        self.assertEqual(report['suite'], 'layout-tests')
        self.assertEqual(report['flaky_type'], 'WithinStepDirtyTree')
        self.assertEqual(report['configuration'], dict(
            platform='mac', version='14.6.1', is_simulator=False,
            style='release', flavor='wk2', architecture='arm64',
        ))
        self.assertEqual(report['results'], self.FLAKE)

    @defer.inlineCallbacks
    def test_folds_build_provenance_into_details(self):
        # Provenance isn't queryable, so it rides along in details rather than the configuration.
        step = self.configureStep()
        yield step.report_to_results_db(self.FLAKE, stage='first-run')

        details = self.results_db_reports[0]['details']
        self.assertEqual(details['stage'], 'first-run')
        self.assertEqual(details['worker'], 'bot123')
        self.assertEqual(details['authors'], ['jdoe'])
        self.assertEqual(details['retry_count'], 0)
        self.assertEqual(details['remote'], 'https://github.com/WebKit/WebKit')
        self.assertEqual(details['pr_number'], 12345)
        self.assertEqual(details['commit_hash'], 'abc123')
        self.assertEqual(details['build_url'], 'http://localhost:8080/#/builders/1/builds/13')

    API_FLAKE = {'TestWebKitAPI.Suite.Flaky': dict(expected='PASS', actual='FAIL', time=900)}

    @defer.inlineCallbacks
    def api_flake_reports(self, StepClass):
        step = self.configureStep(StepClass)
        step.log_observer_json = TestLayoutTestStepsReportAsTheyRun.FakeLogObserver(json.dumps({'Failed': [], 'flaky_results': self.API_FLAKE}))
        yield step.parse_and_set_failures()
        return [(report['suite'], report['flaky_type'], report['details']['stage'], report['results']) for report in self.results_db_reports]

    @defer.inlineCallbacks
    def test_run_api_tests_reports_its_retry_flakes_as_the_first_run(self):
        reports = yield self.api_flake_reports(RunAPITests)
        self.assertEqual(reports, [('api-tests', 'WithinStepDirtyTree', 'first-run', self.API_FLAKE)])

    @defer.inlineCallbacks
    def test_rerun_api_tests_reports_its_retry_flakes_as_the_second_run(self):
        reports = yield self.api_flake_reports(ReRunAPITests)
        self.assertEqual(reports, [('api-tests', 'WithinStepDirtyTree', 'second-run', self.API_FLAKE)])

    @defer.inlineCallbacks
    def test_run_api_tests_without_change_reports_its_retry_flakes_as_the_clean_tree(self):
        reports = yield self.api_flake_reports(RunAPITestsWithoutChange)
        self.assertEqual(reports, [('api-tests', 'WithinStepCleanTree', 'clean-tree', self.API_FLAKE)])

    @defer.inlineCallbacks
    def test_run_api_tests_reports_nothing_without_flakes(self):
        step = self.configureStep(RunAPITests)
        step.log_observer_json = TestLayoutTestStepsReportAsTheyRun.FakeLogObserver(json.dumps({'Failed': []}))
        yield step.parse_and_set_failures()
        self.assertEqual(self.results_db_reports, [])

    @defer.inlineCallbacks
    def test_reports_the_commit_ews_tested(self):
        step = self.configureStep()
        self.setProperty('ews_revision', 'aaa111')
        yield step.report_to_results_db(self.FLAKE)

        self.assertEqual(self.results_db_reports[0]['commits'], [{
            'repository_id': 'webkit',
            'hash': 'aaa111',
            'branch': 'main',
            'timestamp': 1599000000,
            'identifier': '286000@main',
        }])

    @defer.inlineCallbacks
    def test_commit_is_left_resolvable_without_a_timestamp(self):
        # The endpoint refuses to look a commit up when a timestamp or a second reference is present.
        step = self.configureStep()
        self.setProperty('commit_timestamp', None)
        yield step.report_to_results_db(self.FLAKE)

        self.assertEqual(self.results_db_reports[0]['commits'], [{
            'repository_id': 'webkit',
            'hash': 'def456',
            'branch': 'main',
        }])

    @defer.inlineCallbacks
    def test_reports_when_the_run_started(self):
        # Reports from one build share a partition and a commit-derived uuid, so two that also
        # shared a timestamp would collide on the primary key and overwrite each other.
        step = self.configureStep()
        step.run_started_at = 1600000000
        yield step.report_to_results_db(self.FLAKE)

        self.assertEqual(self.results_db_reports[0]['timestamp'], 1600000000)

    @defer.inlineCallbacks
    def test_falls_back_to_the_current_time_when_no_run_was_timed(self):
        step = self.configureStep(StepClass=AnalyzeLayoutTestsResults)
        yield step.report_to_results_db(self.FLAKE)

        self.assertLessEqual(abs(self.results_db_reports[0]['timestamp'] - int(time.time())), 60)

    def test_merge_skips_a_test_no_run_produced_a_result_for(self):
        # Callers pass the tests a report covers, and a run that never saw one of them has nothing
        # to say about it. Reporting it anyway would upload an empty result leaf.
        step = self.configureStep()
        self.setProperty('first_run_results', {'fast/a.html': dict(expected='PASS', actual='TEXT')})
        self.assertEqual(
            step.merged_results({'fast/a.html', 'fast/never-ran.html'}, {'first-run': 'first_run_results'}),
            {'fast/a.html': dict(expected='PASS', actual='TEXT', actual_by_run={'first-run': 'TEXT'})},
        )

    @defer.inlineCallbacks
    def test_records_results_against_the_branch_the_change_targets(self):
        step = self.configureStep()
        self.setProperty('github.base.ref', 'safari-7620-branch')
        yield step.report_to_results_db(self.FLAKE)

        self.assertEqual(len(self.results_db_reports), 1)
        self.assertEqual(self.results_db_reports[0]['commits'][0]['branch'], 'safari-7620-branch')

    @defer.inlineCallbacks
    def test_reports_nothing_without_a_version(self):
        # PrintConfiguration only reports an OS version for apple platforms, and the resultsdb
        # rejects a configuration without one.
        step = self.configureStep()
        self.setProperty('platform', 'wpe')
        self.setProperty('os_version', None)
        logs = []
        step._addToLog = lambda logName, message: logs.append(message) or defer.succeed(None)
        yield step.report_to_results_db(self.FLAKE)

        self.assertEqual(self.results_db_reports, [])
        self.assertIn('this build has no version', ''.join(logs))

    @defer.inlineCallbacks
    def test_reports_nothing_without_an_architecture(self):
        # A tester triggered by nothing inherits no architecture, e.g. JSC-Tests-O3-Debug-arm64-EWS.
        step = self.configureStep()
        self.setProperty('architecture', None)
        logs = []
        step._addToLog = lambda logName, message: logs.append(message) or defer.succeed(None)
        yield step.report_to_results_db(self.FLAKE)

        self.assertEqual(self.results_db_reports, [])
        self.assertIn('this build has no architecture', ''.join(logs))

    @defer.inlineCallbacks
    def test_reports_the_architecture_the_tests_ran_on(self):
        # The builder config only knows what its build queue produces, so the macOS-Sequoia testers
        # inherit both architectures. PrintConfiguration reads the tester's own.
        step = self.configureStep()
        self.setProperty('architecture', 'x86_64 arm64')
        self.setProperty('machine_architecture', 'x86_64')
        yield step.report_to_results_db(self.FLAKE)

        self.assertEqual(self.results_db_reports[0]['configuration']['architecture'], 'x86_64')

    @defer.inlineCallbacks
    def test_reports_nothing_for_several_architectures_at_once(self):
        step = self.configureStep()
        self.setProperty('architecture', 'x86_64 arm64')
        logs = []
        step._addToLog = lambda logName, message: logs.append(message) or defer.succeed(None)
        yield step.report_to_results_db(self.FLAKE)

        self.assertEqual(self.results_db_reports, [])
        self.assertIn('this build has no architecture', ''.join(logs))

    @defer.inlineCallbacks
    def test_reports_for_a_wildcard_builder_that_resolves_to_apple(self):
        # A builder configured with platform '*' only has one at run time, so the decision can't be
        # made when the factory is built.
        step = self.configureStep()
        self.setProperty('platform', 'ios-simulator-26')
        self.setProperty('fullPlatform', 'ios-simulator-26')
        yield step.report_to_results_db(self.FLAKE)

        self.assertEqual(len(self.results_db_reports), 1)
        self.assertTrue(self.results_db_reports[0]['configuration']['is_simulator'])

    @defer.inlineCallbacks
    def test_a_step_that_provokes_flakiness_reports_nothing(self):
        # Ten iterations of the tests a change touched are not evidence the tests are flaky.
        step = self.configureStep(StepClass=RunWebKitTestsInStressMode)
        yield step.report_to_results_db(self.FLAKE)

        self.assertEqual(self.results_db_reports, [])

    @defer.inlineCallbacks
    def test_an_unreachable_results_database_does_not_fail_the_step(self):
        # Reporting runs inside the steps whose verdict gates the pull request.
        def explode(*args: Any, **kwargs: Any) -> None:
            raise RuntimeError('results.webkit.org is unreachable')

        step = self.configureStep()
        self.patch(ResultsDatabase, 'report_ews', explode)
        reported = yield step.report_to_results_db(self.FLAKE)

        self.assertFalse(reported)

    def test_uploads_the_platform_name_queries_ask_for(self):
        step = self.configureStep()
        self.setProperty('platform', 'wpe')
        self.assertEqual(step.results_db_configuration()['platform'], 'WPE')

    def test_a_glib_port_reports_the_webkit_version_it_builds(self) -> None:
        # GTK and WPE workers leave os_version empty, and version is a required member, so without
        # this fallback the guard drops every glib report.
        step = self.configureStep()
        self.setProperty('platform', 'gtk')
        self.setProperty('os_version', '')
        self.setProperty('webkit_version', '2.53')
        self.assertEqual(step.results_db_configuration()['version'], '2.53')

    def test_merges_a_tests_outcomes_across_runs_without_repeating_them(self):
        step = self.configureStep()

        self.setProperty('first_run_results', {'fast/a.html': dict(expected='PASS', actual='CRASH')})
        self.setProperty('second_run_results', {'fast/a.html': dict(expected='PASS', actual='TEXT')})
        self.assertEqual(
            step.merged_results({'fast/a.html'}, {'first-run': 'first_run_results', 'second-run': 'second_run_results'}),
            {'fast/a.html': dict(
                expected='PASS', actual='CRASH TEXT',
                actual_by_run={'first-run': 'CRASH', 'second-run': 'TEXT'},
            )},
        )

        self.setProperty('second_run_results', {'fast/a.html': dict(expected='PASS', actual='CRASH')})
        self.assertEqual(
            step.merged_results({'fast/a.html'}, {'first-run': 'first_run_results', 'second-run': 'second_run_results'}),
            {'fast/a.html': dict(
                expected='PASS', actual='CRASH',
                actual_by_run={'first-run': 'CRASH', 'second-run': 'CRASH'},
            )},
        )


class TestAPITestFlakinessReadUsingResultsDB(BuildStepMixinAdditions, unittest.TestCase):
    """The earliest the read can happen is ReRunAPITests, which is where the build's only derivable
    evidence, BetweenStepsDirtyTree, has just been reported. AnalyzeAPITestsResults reads again for
    the failures the clean-tree run did not explain."""

    def setUp(self) -> defer.Deferred:
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self) -> defer.Deferred:
        return self.tear_down_test_build_step()

    def configureStep(self, first_run: list, second_run: list, clean_tree: list) -> AnalyzeAPITestsResults:
        self.setup_step(AnalyzeAPITestsResults())
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('os_version', '14.6.1')
        self.setProperty('architecture', 'arm64')
        self.setProperty('got_revision', 'def456')
        self.setProperty('commit_timestamp', 1599000000)
        self.setProperty('api_first_run_failures', first_run)
        self.setProperty('api_second_run_failures', second_run)
        self.setProperty('api_clean_tree_run_failures', clean_tree)
        self.setProperty('api_first_run_results', {test: {'actual': 'FAIL'} for test in first_run})
        self.setProperty('api_second_run_results', {test: {'actual': 'FAIL'} for test in second_run})
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        return step

    @staticmethod
    def fake_verdicts(verdicts: dict, queried: Optional[list] = None) -> classmethod:
        def flaky_verdicts_for(
            cls, tests: list, configuration: Optional[dict] = None, suite: Optional[str] = None,
            authors: Optional[Iterable] = None, pr_number: Optional[int] = None,
        ) -> defer.Deferred:
            if queried is not None:
                queried.append((sorted(tests), configuration, suite, authors, pr_number))
            return defer.succeed(({test: verdicts.get(test, FlakyVerdict()) for test in tests}, ''))
        return classmethod(flaky_verdicts_for)

    @defer.inlineCallbacks
    def test_a_verdict_outside_the_included_set_changes_nothing(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.flaky'], ['suite.flaky'], [])
        step.INCLUDED_FLAKY_VERDICTS = frozenset({'DirtyTree'})
        self.patch(ResultsDatabase, 'flaky_verdicts_for', self.fake_verdicts(
            {'suite.flaky': FlakyVerdict(flaky_type='BetweenBuilds', build_urls={'https://build.webkit.org/#/builders/1/builds/11'})}))

        result = yield step.run()

        self.assertEqual(result, FAILURE)
        self.assertEqual(self.build.text, ['Found 1 new API test failure: suite.flaky'])
        self.assertEqual(self.getProperty('new_api_failures_introduced_by_change'), ['suite.flaky'])
        self.assertEqual(self.getProperty('results-db_api_flaky'), {'suite.flaky': 'BetweenBuilds'})
        self.assertEqual([sorted(report['results']) for report in self.results_db_reports], [['suite.flaky']])

    @defer.inlineCallbacks
    def test_an_included_verdict_removes_the_failure(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.flaky'], ['suite.flaky'], [])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', self.fake_verdicts(
            {'suite.flaky': FlakyVerdict(flaky_type='DirtyTree')}))

        result = yield step.run()

        self.assertEqual(result, SUCCESS)
        self.assertIsNone(self.getProperty('new_api_failures_introduced_by_change'))
        self.assertEqual([sorted(report['results']) for report in self.results_db_reports], [['suite.flaky']])

    @defer.inlineCallbacks
    def test_an_excused_build_names_the_ignored_test_in_the_summary(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.flaky'], ['suite.flaky'], [])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', self.fake_verdicts(
            {'suite.flaky': FlakyVerdict(flaky_type='DirtyTree')}))

        result = yield step.run()

        self.assertEqual(result, SUCCESS)
        self.assertEqual(self.getProperty('build_summary'), 'Ignored pre-existing flakes: suite.flaky')
        self.assertIn('Ignored pre-existing flakes: suite.flaky', self.build.text[0])

    @defer.inlineCallbacks
    def test_a_clean_tree_only_build_sets_no_build_summary(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.pre_existing'], ['suite.pre_existing'], ['suite.pre_existing'])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', self.fake_verdicts({}))

        result = yield step.run()

        self.assertEqual(result, SUCCESS)
        self.assertIsNone(self.getProperty('build_summary'))

    @defer.inlineCallbacks
    def test_only_the_failures_the_clean_tree_did_not_explain_are_queried(self) -> Generator[Any, Any, None]:
        queried = []
        step = self.configureStep(
            ['suite.new', 'suite.pre_existing'], ['suite.new', 'suite.pre_existing'], ['suite.pre_existing'],
        )
        self.patch(ResultsDatabase, 'flaky_verdicts_for', self.fake_verdicts({}, queried))

        yield step.run()

        self.assertEqual(queried, [(['suite.new'], {'platform': 'mac', 'style': 'release', 'architecture': 'arm64'}, 'api-tests', [], None)])

    @defer.inlineCallbacks
    def test_a_test_flaky_only_between_builds_without_intra_build_evidence_is_unsupported(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.a', 'suite.b'], ['suite.a', 'suite.b'], [])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', self.fake_verdicts({
            'suite.a': FlakyVerdict(flaky_type='BetweenBuilds'),
            'suite.b': FlakyVerdict(flaky_type='BetweenBuilds', intra_build_evidence=True),
        }))

        result = yield step.run()

        self.assertEqual(self.getProperty('results-db_api_flaky_unsupported'), ['suite.a'])
        self.assertEqual(result, FAILURE)
        self.assertEqual(self.getProperty('new_api_failures_introduced_by_change'), ['suite.a'])

    @defer.inlineCallbacks
    def test_a_failed_request_is_recorded_as_unknown(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.new'], ['suite.new'], [])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(
            lambda cls, tests, **kwargs: defer.succeed(({test: FlakyVerdict(request_failed=True) for test in tests}, ''))))

        result = yield step.run()

        self.assertEqual(result, FAILURE)
        self.assertEqual(self.getProperty('results-db_api_flaky_unknown'), ['suite.new'])
        self.assertEqual(self.getProperty('results-db_api_flaky'), {})

    @defer.inlineCallbacks
    def test_caps_the_number_of_results_db_queries(self) -> Generator[Any, Any, None]:
        queried = []
        cap = AnalyzeAPITestsResults.MAX_FAILURES_TO_CHECK_RESULTS_DB
        failures = [f'suite.test{index}' for index in range(cap + 10)]
        step = self.configureStep(failures, failures, [])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', self.fake_verdicts({}, queried))

        yield step.run()

        self.assertEqual([len(tests) for tests, _, _, _, _ in queried], [cap])

    @defer.inlineCallbacks
    def test_the_api_read_forwards_the_change_identity(self) -> Generator[Any, Any, None]:
        queried = []
        step = self.configureStep(['suite.new'], ['suite.new'], [])
        self.setProperty('owners', ['jappleseed'])
        self.setProperty('github.number', 42)
        self.patch(ResultsDatabase, 'flaky_verdicts_for', self.fake_verdicts({}, queried))

        yield step.run()

        self.assertEqual([(authors, pr_number) for _, _, _, authors, pr_number in queried], [(['jappleseed'], 42)])


class TestReRunAPITestsExcusesKnownFlakes(BuildStepMixinAdditions, unittest.TestCase):
    """The revert, the rebuild without the change, the clean-tree run and the analyze step exist to
    decide the failures that survived both dirty runs, so a results-db verdict for every one of them
    makes all four unnecessary."""

    LADDER = [
        RevertAppliedChanges(), CleanWorkingDirectory(), ValidateChange(verifyPRClosed=False, addURLs=False),
        CompileWebKitWithoutChange(retry_build_on_failure=True), ValidateChange(verifyPRClosed=False, addURLs=False),
        KillOldProcesses(), RunAPITestsWithoutChange(), AnalyzeAPITestsResults(),
    ]
    PARALLEL_SAFETY = [FindModifiedAPITests(skipBuildIfNoResult=False), FilterAPITestsForPlatform(), RunAPITestsParallelSafety()]

    def setUp(self) -> defer.Deferred:
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self) -> defer.Deferred:
        return self.tear_down_test_build_step()

    def configureStep(self, first_run: list, second_run: list, filtered: bool = True) -> ReRunAPITests:
        self.setup_step(ReRunAPITests())
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('os_version', '14.6.1')
        self.setProperty('architecture', 'arm64')
        self.setProperty('api_first_run_failures', first_run)
        self.setProperty('api_second_run_failures', second_run)
        if filtered:
            self.setProperty('api_first_run_failures_filtered', first_run)
            self.setProperty('api_second_run_failures_filtered', second_run)
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        return step

    @defer.inlineCallbacks
    def test_a_verdict_for_every_candidate_skips_the_revert_and_the_clean_tree_run(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.flaky'], ['suite.flaky'])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts(
            {'suite.flaky': FlakyVerdict(flaky_type='DirtyTree')}))

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, self.PARALLEL_SAFETY)
        self.assertEqual(step.build.results, SUCCESS)
        self.assertEqual(self.getProperty('build_summary'), 'Ignored pre-existing flakes: suite.flaky')
        self.assertEqual(self.getProperty('force_build_success'), True)
        self.assertEqual(step.descriptionDone, 'Ignored pre-existing flakes: suite.flaky')

    @defer.inlineCallbacks
    def test_a_pull_request_against_a_branch_still_queues_the_whole_ladder(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.flaky'], ['suite.flaky'])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts(
            {'suite.flaky': FlakyVerdict(flaky_type='DirtyTree')}))
        self.setProperty('github.base.ref', 'safari-7620-branch')

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, self.LADDER)
        self.assertIsNone(self.getProperty('build_summary'))
        self.assertIsNone(self.getProperty('force_build_success'))

    @defer.inlineCallbacks
    def test_one_candidate_without_a_verdict_queues_the_whole_ladder(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.flaky', 'suite.new'], ['suite.flaky', 'suite.new'])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts(
            {'suite.flaky': FlakyVerdict(flaky_type='DirtyTree')}))

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, self.LADDER)
        self.assertIsNone(self.getProperty('build_summary'))
        self.assertIsNone(self.getProperty('force_build_success'))

    @defer.inlineCallbacks
    def test_a_verdict_the_analyze_step_would_not_excuse_queues_the_ladder(self) -> Generator[Any, Any, None]:
        # BetweenBuilds without intra-build evidence is the bucket the analyze step shadows rather
        # than ignores, so the early exit must not act on it either.
        step = self.configureStep(['suite.flaky'], ['suite.flaky'])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts(
            {'suite.flaky': FlakyVerdict(flaky_type='BetweenBuilds')}))

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, self.LADDER)
        self.assertEqual(self.getProperty('results-db_api_flaky_unsupported'), ['suite.flaky'])

    @defer.inlineCallbacks
    def test_a_failed_request_queues_the_ladder(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.flaky'], ['suite.flaky'])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(
            lambda cls, tests, **kwargs: defer.succeed(({test: FlakyVerdict(request_failed=True) for test in tests}, ''))))

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, self.LADDER)
        self.assertEqual(self.getProperty('results-db_api_flaky_unknown'), ['suite.flaky'])

    @defer.inlineCallbacks
    def test_only_the_failures_of_both_dirty_runs_are_candidates(self) -> Generator[Any, Any, None]:
        queried = []
        step = self.configureStep(['suite.both', 'suite.first_only'], ['suite.both', 'suite.second_only'])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts(
            {'suite.both': FlakyVerdict(flaky_type='DirtyTree')}, queried))

        yield step.doOnFailure()

        self.assertEqual(queried, [(['suite.both'], {'platform': 'mac', 'style': 'release', 'architecture': 'arm64'}, 'api-tests', [], None)])
        self.assertEqual(step.steps_to_add, self.PARALLEL_SAFETY)

    @defer.inlineCallbacks
    def test_a_pre_existing_failure_filtered_out_of_a_run_is_not_a_candidate(self) -> Generator[Any, Any, None]:
        queried = []
        step = self.configureStep(['suite.flaky', 'suite.pre_existing'], ['suite.flaky', 'suite.pre_existing'], filtered=False)
        self.setProperty('api_first_run_failures_filtered', ['suite.flaky'])
        self.setProperty('api_second_run_failures_filtered', ['suite.flaky'])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts(
            {'suite.flaky': FlakyVerdict(flaky_type='DirtyTree')}, queried))

        yield step.doOnFailure()

        self.assertEqual([tests for tests, _, _, _, _ in queried], [['suite.flaky']])
        self.assertEqual(step.steps_to_add, self.PARALLEL_SAFETY)

    @defer.inlineCallbacks
    def test_an_unparsed_run_queries_nothing_and_retries_the_build(self) -> Generator[Any, Any, None]:
        queried = []
        step = self.configureStep(['suite.flaky'], [], filtered=False)
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts({}, queried))

        yield step.doOnFailure()

        self.assertEqual(queried, [])
        self.assertEqual(step.steps_to_add, [])
        self.assertEqual(step.build.results, RETRY)

    @defer.inlineCallbacks
    def test_the_early_read_forwards_the_change_identity(self) -> Generator[Any, Any, None]:
        queried = []
        step = self.configureStep(['suite.flaky'], ['suite.flaky'])
        self.setProperty('owners', ['jappleseed'])
        self.setProperty('github.number', 42)
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts({}, queried))

        yield step.doOnFailure()

        self.assertEqual([(authors, pr_number) for _, _, _, authors, pr_number in queried], [(['jappleseed'], 42)])

    @defer.inlineCallbacks
    def test_a_gtk_build_still_installs_its_dependencies_before_the_rebuild(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.new'], ['suite.new'])
        self.setProperty('platform', 'gtk')
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts({}))

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, [
            RevertAppliedChanges(), CleanWorkingDirectory(), ValidateChange(verifyPRClosed=False, addURLs=False), InstallGtkDependencies(),
            CompileWebKitWithoutChange(retry_build_on_failure=True), ValidateChange(verifyPRClosed=False, addURLs=False), KillOldProcesses(), RunAPITestsWithoutChange(),
            AnalyzeAPITestsResults(),
        ])

    @defer.inlineCallbacks
    def test_a_whole_step_run_excuses_its_failure_and_queues_nothing(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.flaky'], [], filtered=False)
        self.setProperty('api_first_run_failures_filtered', ['suite.flaky'])
        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(
            lambda cls, test, **kwargs: defer.succeed({'is_existing_failure': False, 'pass_rate': 0.98, 'raw_data': '', 'logs': ''})))
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts(
            {'suite.flaky': FlakyVerdict(flaky_type='DirtyTree')}))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --release --verbose --json-output=api_test_results.json --exit-after-n-failures 60 --skip-failing-tests --retry-failures 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': 'api_test_results.json'},
                        timeout=20 * 60,
                        )
            .log('json', stdout='{"Failed":[{"name":"suite.flaky"}],"Timedout":[],"Crashed":[],"results":{"suite.flaky":{"actual":"FAIL"}}}')
            .log('stdio', stdout='Ran 2 tests of 2 with 1 successful')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='1 api test failed or timed out')

        yield self.run_step()

        self.assertEqual([queued for queued in step.steps_to_add if queued in self.LADDER], [])
        self.assertEqual(self.getProperty('build_summary'), 'Ignored pre-existing flakes: suite.flaky')
        self.assertEqual(self.getProperty('force_build_success'), True)

    @defer.inlineCallbacks
    def test_the_early_exit_reports_the_candidates_to_the_results_db(self) -> Generator[Any, Any, None]:
        # AnalyzeAPITestsResults never runs on this path, so nothing else reports the intersection
        # failures the build is about to excuse; a pre-existing BetweenStepsDirtyTree report is
        # seeded here to prove the two stay disjoint rather than being merged or deduplicated.
        step = self.configureStep(['suite.flaky'], ['suite.flaky'])
        self.setProperty('api_first_run_results', {'suite.flaky': {'actual': 'FAIL'}})
        self.setProperty('api_second_run_results', {'suite.flaky': {'actual': 'CRASH'}})
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts(
            {'suite.flaky': FlakyVerdict(flaky_type='DirtyTree')}))
        between_steps_report = {'suite.betweensteps': {'actual': 'FAIL'}}
        self.results_db_reports.append(dict(between_steps_report))

        yield step.doOnFailure()

        self.assertEqual(len(self.results_db_reports), 2)
        self.assertEqual(self.results_db_reports[0], between_steps_report)
        report = self.results_db_reports[1]
        self.assertIsNone(report['flaky_type'])
        self.assertEqual(report['results'], {
            'suite.flaky': {'actual': 'FAIL CRASH', 'actual_by_run': {'first-run': 'FAIL', 'second-run': 'CRASH'}},
        })

    @defer.inlineCallbacks
    def test_the_ladder_path_leaves_the_between_steps_report_untouched(self) -> Generator[Any, Any, None]:
        # The ladder still hands the decision to AnalyzeAPITestsResults, so doOnFailure must not add
        # its own report here; a pre-existing BetweenStepsDirtyTree report is seeded to prove it is
        # left exactly as parse_and_set_failures left it, on this path too.
        step = self.configureStep(['suite.flaky', 'suite.new'], ['suite.flaky', 'suite.new'])
        self.setProperty('api_first_run_results', {'suite.flaky': {'actual': 'FAIL'}, 'suite.new': {'actual': 'FAIL'}})
        self.setProperty('api_second_run_results', {'suite.flaky': {'actual': 'FAIL'}, 'suite.new': {'actual': 'FAIL'}})
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts(
            {'suite.flaky': FlakyVerdict(flaky_type='DirtyTree')}))
        between_steps_report = {'suite.betweensteps': {'actual': 'FAIL'}}
        self.results_db_reports.append(dict(between_steps_report))

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, self.LADDER)
        self.assertEqual(self.results_db_reports, [between_steps_report])

    @defer.inlineCallbacks
    def test_a_cap_hit_run_queues_the_whole_ladder(self) -> Generator[Any, Any, None]:
        # A cap-truncated run produces a nondeterministic subset of the real failures, so the
        # intersection of the two dirty runs cannot be trusted as a "consistent failures" signal.
        # Mirror the layout-tests guard at ReRunWebKitTests.evaluateCommand.
        step = self.configureStep(['suite.flaky'], ['suite.flaky'])
        self.setProperty('api_first_run_exceeded_failure_limit', True)
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts(
            {'suite.flaky': FlakyVerdict(flaky_type='DirtyTree')}))

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, self.LADDER)
        self.assertIsNone(self.getProperty('build_summary'))
        self.assertIsNone(self.getProperty('force_build_success'))

    @defer.inlineCallbacks
    def test_more_than_ten_disagreeing_tests_queues_the_whole_ladder(self) -> Generator[Any, Any, None]:
        # 11 tests in the symmetric difference means the two runs disagree too much to be a
        # trustworthy flakiness signal, even sub-cap. Mirror the num_flaky_failures <= 10 guard
        # at ReRunWebKitTests.evaluateCommand:4560.
        first_only = [f'suite.only_first_{i}' for i in range(6)]
        second_only = [f'suite.only_second_{i}' for i in range(5)]
        step = self.configureStep(['suite.flaky'] + first_only, ['suite.flaky'] + second_only)
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts(
            {'suite.flaky': FlakyVerdict(flaky_type='DirtyTree')}))

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, self.LADDER)
        self.assertIsNone(self.getProperty('build_summary'))
        self.assertIsNone(self.getProperty('force_build_success'))


class TestReRunAPITestsSkipsCleanTreeWithoutRepeatedFailures(BuildStepMixinAdditions, unittest.TestCase):
    """A test that fails in only one of the two runs with the change is flaky, so there is no need
    to rebuild without the change and run the clean tree."""

    LADDER = TestReRunAPITestsExcusesKnownFlakes.LADDER
    PARALLEL_SAFETY = TestReRunAPITestsExcusesKnownFlakes.PARALLEL_SAFETY

    def setUp(self) -> defer.Deferred:
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self) -> defer.Deferred:
        return self.tear_down_test_build_step()

    configureStep = TestReRunAPITestsExcusesKnownFlakes.configureStep

    @defer.inlineCallbacks
    def test_disjoint_failures_skip_the_revert_and_the_clean_tree_run(self) -> Generator[Any, Any, None]:
        queried = []
        step = self.configureStep(['suite.first'], ['suite.second'])
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts({}, queried))

        yield step.doOnFailure()

        self.assertEqual(queried, [])
        self.assertEqual(step.steps_to_add, self.PARALLEL_SAFETY)
        self.assertEqual(step.build.results, SUCCESS)
        self.assertEqual(self.getProperty('build_summary'), 'Found flaky tests: suite.first, suite.second')
        self.assertEqual(self.getProperty('force_build_success'), True)
        self.assertEqual(step.descriptionDone, 'Found flaky tests: suite.first, suite.second')

    @defer.inlineCallbacks
    def test_a_pull_request_against_a_branch_also_skips_the_clean_tree_run(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.first'], ['suite.second'])
        self.setProperty('github.base.ref', 'safari-7620-branch')

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, self.PARALLEL_SAFETY)
        self.assertEqual(self.getProperty('build_summary'), 'Found flaky tests: suite.first, suite.second')

    @defer.inlineCallbacks
    def test_a_failure_excused_in_one_run_does_not_count_as_repeated(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.flaky', 'suite.pre_existing'], ['suite.pre_existing', 'suite.other'], filtered=False)
        self.setProperty('api_first_run_failures_filtered', ['suite.flaky'])
        self.setProperty('api_second_run_failures_filtered', ['suite.other'])

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, self.PARALLEL_SAFETY)
        self.assertEqual(self.getProperty('build_summary'), 'Found flaky tests: suite.flaky, suite.other')

    @defer.inlineCallbacks
    def test_the_summary_lists_at_most_ten_tests(self) -> Generator[Any, Any, None]:
        first_run = [f'suite.first{index:02}' for index in range(5)]
        second_run = [f'suite.second{index:02}' for index in range(5)]
        step = self.configureStep(first_run, second_run)

        yield step.doOnFailure()

        self.assertEqual(self.getProperty('build_summary'), f"Found flaky tests: {', '.join(first_run + second_run)}")

    @defer.inlineCallbacks
    def test_a_run_that_exceeded_the_failure_limit_queues_the_ladder(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.first'], ['suite.second'])
        self.setProperty('api_second_run_exceeded_failure_limit', True)
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts({}))

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, self.LADDER)
        self.assertIsNone(self.getProperty('build_summary'))

    @defer.inlineCallbacks
    def test_more_than_ten_disjoint_failures_queues_the_ladder(self) -> Generator[Any, Any, None]:
        # 11+ tests failing in only one of the two runs signals environmental noise, not real
        # flakiness. Mirror the num_flaky_failures <= 10 guard at
        # ReRunWebKitTests.evaluateCommand:4560.
        first_only = [f'suite.first_{i}' for i in range(6)]
        second_only = [f'suite.second_{i}' for i in range(5)]
        step = self.configureStep(first_only, second_only)
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts({}))

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, self.LADDER)
        self.assertIsNone(self.getProperty('build_summary'))


class TestReRunAPITestsRunsWithoutResults(BuildStepMixinAdditions, unittest.TestCase):
    """A run that fails without parseable results cannot be compared with the other one, so
    AnalyzeAPITestsResults retries the build whatever the clean-tree run finds."""

    def setUp(self) -> defer.Deferred:
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self) -> defer.Deferred:
        return self.tear_down_test_build_step()

    configureStep = TestReRunAPITestsExcusesKnownFlakes.configureStep

    @defer.inlineCallbacks
    def test_a_first_run_without_results_retries_the_build(self) -> Generator[Any, Any, None]:
        step = self.configureStep([], ['suite.second'], filtered=False)

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, [])
        self.assertEqual(step.build.results, RETRY)
        self.assertEqual(step.build.text, ['Unable to parse API test results'])

    @defer.inlineCallbacks
    def test_a_second_run_without_results_retries_the_build(self) -> Generator[Any, Any, None]:
        step = self.configureStep(['suite.first'], [], filtered=False)

        yield step.doOnFailure()

        self.assertEqual(step.steps_to_add, [])
        self.assertEqual(step.build.results, RETRY)
        self.assertEqual(step.build.text, ['Unable to parse API test results'])
        self.assertIsNone(self.getProperty('build_summary'))

    def passing_re_run(self, first_run: list) -> defer.Deferred:
        self.configureStep(first_run, [], filtered=False)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-api-tests --timestamps --no-build --release --verbose --json-output=api_test_results.json --exit-after-n-failures 60 --skip-failing-tests --retry-failures 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': 'api_test_results.json'},
                        timeout=20 * 60,
                        )
            .log('json', stdout='{"Failed":[],"Timedout":[],"Crashed":[]}')
            .log('stdio', stdout='Ran 2 tests of 2 with 2 successful')
            .exit(0),
        )

    def test_a_re_run_passing_after_a_first_run_with_failures_reports_them_as_flaky(self):
        self.passing_re_run(['suite.first'])
        self.expect_outcome(result=SUCCESS, state_string='re-run-api-tests')
        self.expect_property('build_summary', 'Found flaky test: suite.first')
        return self.run_step()

    def test_a_re_run_passing_after_a_first_run_without_results_says_so(self):
        self.passing_re_run([])
        self.expect_outcome(result=SUCCESS, state_string='re-run-api-tests')
        self.expect_property('build_summary', 'Passed API tests on re-run, the first run produced no results')
        return self.run_step()


class TestAPITestStepsReportAsTheyRun(BuildStepMixinAdditions, unittest.TestCase):
    """Every exit of AnalyzeAPITestsResults ends the build, so a step queued after it never runs."""

    SECOND_RUN_JSON = '{"Failed":[{"name":"suite.b"},{"name":"suite.both"}],"Timedout":[],"Crashed":[],"results":{"suite.b":{"actual":"FAIL"},"suite.both":{"actual":"FAIL"}}}'

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self, StepClass):
        self.setup_step(StepClass())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('os_version', '14.6.1')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'arm64')
        self.setProperty('got_revision', 'def456')
        self.setProperty('commit_timestamp', 1599000000)
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        return step

    def reported(self):
        return [
            (report['flaky_type'], sorted(report['results']), report['suite'])
            for report in self.results_db_reports
        ]

    @defer.inlineCallbacks
    def test_api_properties_do_not_collide_with_the_layout_ones(self):
        # Both suites run in one build for API-Tests-* queues, and the names were byte for byte
        # identical, so an unprefixed API run would overwrite the layout run's failures.
        step = self.configureStep(RunAPITests)
        step.log_observer_json = TestLayoutTestStepsReportAsTheyRun.FakeLogObserver(self.SECOND_RUN_JSON)

        yield step.parse_and_set_failures()

        self.assertEqual(self.getProperty('api_first_run_failures'), ['suite.b', 'suite.both'])
        self.assertIsNone(self.getProperty('first_run_failures'))
        self.assertIsNone(self.getProperty('first_run_results'))

    @defer.inlineCallbacks
    def test_the_rerun_reports_what_differed_from_the_first_run(self):
        step = self.configureStep(ReRunAPITests)
        step.log_observer_json = TestLayoutTestStepsReportAsTheyRun.FakeLogObserver(self.SECOND_RUN_JSON)
        self.setProperty('api_first_run_failures', ['suite.a', 'suite.both'])
        self.setProperty('api_first_run_results', {'suite.a': dict(actual='FAIL'), 'suite.both': dict(actual='FAIL')})

        yield step.parse_and_set_failures()

        # suite.both failed both runs, so it is a consistent failure rather than flakiness.
        self.assertEqual(self.reported(), [('BetweenStepsDirtyTree', ['suite.a', 'suite.b'], 'api-tests')])

    @defer.inlineCallbacks
    def test_the_rerun_skips_the_between_steps_report_when_a_run_hit_the_cap(self):
        # A cap-truncated run makes the two runs non-comparable, so writing the symmetric
        # difference as flake evidence would poison results-db. Mirror the layout-tests guard at
        # ReRunWebKitTests.runCommand:4627-4633.
        step = self.configureStep(ReRunAPITests)
        step.log_observer_json = TestLayoutTestStepsReportAsTheyRun.FakeLogObserver(self.SECOND_RUN_JSON)
        self.setProperty('api_first_run_failures', ['suite.a', 'suite.both'])
        self.setProperty('api_first_run_results', {'suite.a': dict(actual='FAIL'), 'suite.both': dict(actual='FAIL')})
        self.setProperty('api_first_run_exceeded_failure_limit', True)

        yield step.parse_and_set_failures()

        self.assertEqual(self.reported(), [])

    @defer.inlineCallbacks
    def test_the_analyze_step_reports_the_failures_it_attributes_to_the_change(self):
        step = self.configureStep(AnalyzeAPITestsResults)
        self.setProperty('api_first_run_failures', ['suite.new'])
        self.setProperty('api_second_run_failures', ['suite.new'])
        self.setProperty('api_clean_tree_run_failures', [])
        self.setProperty('api_first_run_results', {'suite.new': dict(actual='FAIL')})
        self.setProperty('api_second_run_results', {'suite.new': dict(actual='TIMEOUT')})

        yield step.run()

        # No flaky_type: a failure attributed to the change is not flakiness.
        self.assertEqual(self.reported(), [(None, ['suite.new'], 'api-tests')])
        self.assertEqual(
            self.results_db_reports[0]['results']['suite.new']['actual_by_run'],
            {'first-run': 'FAIL', 'second-run': 'TIMEOUT'},
        )


class TestJSCTestStepsReportAsTheyRun(BuildStepMixinAdditions, unittest.TestCase):
    """AnalyzeJSCTestsResults ends the build on every exit, so a step queued after it never runs."""

    JSC_JSON = '{"allDFGTestsPassed":true,"allMasmTestsPassed":true,"allB3TestsPassed":true,"allAirTestsPassed":true,"allApiTestsPassed":true,"stressTestFailures":["stress/broken.js"],"flaky":{"stress/flaky.js":{"P":"7","T":"10","S":1},"stress/broken.js":{"P":"1","T":"10","S":0}},"results":{"stress/broken.js":{"actual":"FAIL","flakiness_num_passes":1,"flakiness_num_tries":10},"stress/flaky.js":{"actual":"PASS","flakiness_num_passes":7,"flakiness_num_tries":10}}}'

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self, StepClass):
        self.setup_step(StepClass())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('os_version', '14.6.1')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'arm64')
        self.setProperty('got_revision', 'def456')
        self.setProperty('commit_timestamp', 1599000000)
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        return step

    def configureRunStep(self, StepClass):
        step = self.configureStep(StepClass)
        step.log_observer_json = TestLayoutTestStepsReportAsTheyRun.FakeLogObserver(self.JSC_JSON)

        def fake_filter(stress_test_failures, binary_failures):
            step.stressTestFailures_filtered = list(stress_test_failures)
            step.binaryFailures_filtered = list(binary_failures)
            step.pre_existing_failures_in_results_db = []
            return defer.succeed(None)

        step.filter_failures_using_results_db = fake_filter
        self.patch(shell.Test, 'runCommand', lambda *args, **kwargs: defer.succeed(None))
        return step

    def reported(self):
        return [
            (report['flaky_type'], (report['details'] or {}).get('stage'), sorted(report['results']))
            for report in self.results_db_reports
        ]

    @defer.inlineCallbacks
    def test_reports_only_stress_tests_that_were_retried_and_then_passed(self):
        # The runner retries stress tests itself, so a test it retried and that still failed is a
        # failure, not evidence of flakiness. stress/broken.js never passed ("S":0).
        step = self.configureRunStep(RunJavaScriptCoreTests)
        yield step.runCommand(['run-javascriptcore-tests'])

        self.assertEqual(self.reported(), [('WithinStepDirtyTree', 'with-change', ['stress/flaky.js'])])
        self.assertEqual(self.results_db_reports[0]['suite'], 'javascriptcore-tests')

    @defer.inlineCallbacks
    def test_the_clean_tree_jsc_run_reports_its_flakes_as_clean_tree(self):
        step = self.configureRunStep(RunJSCTestsWithoutChange)
        yield step.runCommand(['run-javascriptcore-tests'])

        self.assertEqual(self.reported(), [('WithinStepCleanTree', 'clean-tree', ['stress/flaky.js'])])

    @defer.inlineCallbacks
    def test_the_analyze_step_reports_stress_failures_the_clean_tree_did_not_have(self):
        step = self.configureStep(AnalyzeJSCTestsResults)
        step.new_stress_failures_to_display = 'stress/a.js'
        step.new_binary_failures_to_display = ''
        self.setProperty('jsc_results', {
            'stress/a.js': dict(actual='FAIL'),
            'stress/b.js': dict(actual='FAIL'),
        })
        yield step.report_failure(set(), {'stress/a.js'})

        # No flaky_type: a failure attributed to the change is not flakiness.
        self.assertEqual(self.reported(), [(None, None, ['stress/a.js'])])

    @defer.inlineCallbacks
    def test_an_over_threshold_summary_is_not_reported_as_a_test(self):
        # Past FAILURE_THRESHOLD the step records a summary line in place of the test names, and
        # that line is not a test.
        step = self.configureStep(AnalyzeJSCTestsResults)
        step.new_stress_failures_to_display = 'Too many failures: 1500 jsc tests failed'
        step.new_binary_failures_to_display = ''
        self.setProperty('jsc_results', {'stress/a.js': dict(actual='FAIL')})
        yield step.report_failure(set(), {'Too many failures: 1500 jsc tests failed'})

        self.assertEqual(self.results_db_reports, [])


class TestLayoutTestStepsReportAsTheyRun(BuildStepMixinAdditions, unittest.TestCase):
    """Each report has to leave the step that derived it: the analyze steps end the build outright,
    so anything queued behind them never runs."""

    FLAKY = '{"tests":{"fast":{"flaky.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"}}},"num_regressions":0,"interrupted":false,"num_flaky":1,"version":4}'
    FLAKY_AND_REGRESSED = '{"tests":{"fast":{"flaky.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"},"b.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"},"both.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}}},"num_regressions":2,"interrupted":false,"num_flaky":1,"version":4}'
    TRUNCATED = '{"tests":{"fast":{"flaky.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"},"b.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"},"both.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}}},"num_regressions":2,"interrupted":true,"num_flaky":1,"version":4}'
    THREE_REGRESSIONS = '{"tests":{"fast":{"flaky.html":{"report":"FLAKY","expected":"PASS","actual":"TIMEOUT PASS"},"b.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"},"both.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"},"c.html":{"report":"REGRESSION","expected":"PASS","actual":"TEXT"}}},"num_regressions":3,"interrupted":false,"num_flaky":1,"version":4}'

    class FakeLogObserver(object):
        def __init__(self, stdout=''):
            self.stdout = stdout

        def getStdout(self):
            return self.stdout

        def getStderr(self):
            return ''

        def getHeaders(self):
            return ''

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self, StepClass, results_json):
        self.setup_step(StepClass())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('os_version', '14.6.1')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'arm64')
        self.setProperty('got_revision', 'def456')
        self.setProperty('commit_timestamp', 1599000000)

        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        step._parseRunWebKitTestsOutput = lambda logText: None
        step.log_observer = self.FakeLogObserver()
        step.log_observer_json = self.FakeLogObserver(f'ADD_RESULTS({results_json});')

        def fake_filter(failing_tests):
            step.failing_tests_filtered = list(failing_tests)
            step.pre_existing_failures_in_results_db = []
            return defer.succeed(None)

        step.filter_failures_using_results_db = fake_filter
        self.patch(shell.Test, 'runCommand', lambda *args, **kwargs: defer.succeed(None))
        return step

    def reported(self):
        return [
            (report['flaky_type'], (report['details'] or {}).get('stage'), sorted(report['results']))
            for report in self.results_db_reports
        ]

    @defer.inlineCallbacks
    def test_the_first_run_reports_its_own_flakes(self):
        step = self.configureStep(RunWebKitTests, self.FLAKY)
        yield step.runCommand(['run-webkit-tests'])

        self.assertEqual(self.reported(), [('WithinStepDirtyTree', 'first-run', ['fast/flaky.html'])])

    @defer.inlineCallbacks
    def test_the_first_run_records_its_failures_for_later_reports(self):
        # It reports only its flakes, but a later step merging across runs needs the failures too:
        # inter-step and new-failure reports are about tests that failed one run and not another.
        step = self.configureStep(RunWebKitTests, self.FLAKY_AND_REGRESSED)
        yield step.runCommand(['run-webkit-tests'])

        self.assertEqual(self.reported(), [('WithinStepDirtyTree', 'first-run', ['fast/flaky.html'])])
        self.assertEqual(
            sorted(self.getProperty('first_run_results')),
            ['fast/b.html', 'fast/both.html', 'fast/flaky.html'],
        )

    @defer.inlineCallbacks
    def test_the_first_run_exports_the_verdicts_it_relied_on(self) -> Generator[Any, Any, None]:
        # A dashboard outside this tree ingests these four names literally, so a real run of the
        # filter has to write every one of them under the first-run prefix.
        step = self.configureStep(RunWebKitTests, self.THREE_REGRESSIONS)
        del step.filter_failures_using_results_db
        self.patch(ResultsDatabase, 'has_commit', classmethod(lambda cls, commit=None: defer.succeed(False)))
        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(
            lambda cls, test, **kwargs: defer.succeed({
                'is_existing_failure': test == 'fast/b.html',
                'pass_rate': 0 if test == 'fast/b.html' else 100,
                'raw_data': {}, 'logs': '', 'request_failed': False,
            })))
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(lambda cls, tests, **kwargs: defer.succeed((
            {
                'fast/both.html': FlakyVerdict(flaky_type='BetweenBuilds'),
                'fast/c.html': FlakyVerdict(request_failed=True),
            }, ''))))

        yield step.runCommand(['run-webkit-tests'])

        self.assertEqual(self.getProperty('results-db_first_run_pre_existing'), ['fast/b.html'])
        self.assertEqual(self.getProperty('results-db_first_run_flaky'), {'fast/both.html': 'BetweenBuilds'})
        self.assertEqual(self.getProperty('results-db_first_run_flaky_unsupported'), ['fast/both.html'])
        self.assertEqual(self.getProperty('results-db_first_run_flaky_unknown'), ['fast/c.html'])

    @defer.inlineCallbacks
    def test_the_rerun_exports_the_verdicts_it_relied_on_under_its_own_prefix(self) -> Generator[Any, Any, None]:
        # The same four names the dashboard ingests, written by the re-run under second_run_.
        step = self.configureStep(ReRunWebKitTests, self.THREE_REGRESSIONS)
        del step.filter_failures_using_results_db
        self.patch(ResultsDatabase, 'has_commit', classmethod(lambda cls, commit=None: defer.succeed(False)))
        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(
            lambda cls, test, **kwargs: defer.succeed({
                'is_existing_failure': test == 'fast/b.html',
                'pass_rate': 0 if test == 'fast/b.html' else 100,
                'raw_data': {}, 'logs': '', 'request_failed': False,
            })))
        self.patch(ResultsDatabase, 'flaky_verdicts_for', classmethod(lambda cls, tests, **kwargs: defer.succeed((
            {
                'fast/both.html': FlakyVerdict(flaky_type='BetweenBuilds'),
                'fast/c.html': FlakyVerdict(request_failed=True),
            }, ''))))

        yield step.runCommand(['run-webkit-tests'])

        self.assertEqual(self.getProperty('results-db_second_run_pre_existing'), ['fast/b.html'])
        self.assertEqual(self.getProperty('results-db_second_run_flaky'), {'fast/both.html': 'BetweenBuilds'})
        self.assertEqual(self.getProperty('results-db_second_run_flaky_unsupported'), ['fast/both.html'])
        self.assertEqual(self.getProperty('results-db_second_run_flaky_unknown'), ['fast/c.html'])

    @defer.inlineCallbacks
    def test_the_rerun_reports_its_flakes_and_what_differed_from_the_first_run(self):
        step = self.configureStep(ReRunWebKitTests, self.FLAKY_AND_REGRESSED)
        self.setProperty('first_run_failures', ['fast/a.html', 'fast/both.html'])
        self.setProperty('first_run_results', {
            'fast/a.html': dict(expected='PASS', actual='TEXT'),
            'fast/both.html': dict(expected='PASS', actual='TEXT'),
        })
        yield step.runCommand(['run-webkit-tests'])

        self.assertEqual(self.reported(), [
            ('WithinStepDirtyTree', 'second-run', ['fast/flaky.html']),
            ('BetweenStepsDirtyTree', None, ['fast/a.html', 'fast/b.html']),
        ])

    @defer.inlineCallbacks
    def test_the_rerun_reports_no_inter_step_flakes_when_its_own_run_was_truncated(self):
        # Once a run stops at the failure limit the two runs cover different subsets, so a test in
        # only one of them was never run rather than passing.
        step = self.configureStep(ReRunWebKitTests, self.TRUNCATED)
        self.setProperty('first_run_failures', ['fast/a.html', 'fast/both.html'])
        self.setProperty('first_run_results', {
            'fast/a.html': dict(expected='PASS', actual='TEXT'),
            'fast/both.html': dict(expected='PASS', actual='TEXT'),
        })
        yield step.runCommand(['run-webkit-tests'])

        self.assertEqual(self.reported(), [('WithinStepDirtyTree', 'second-run', ['fast/flaky.html'])])

    @defer.inlineCallbacks
    def test_the_rerun_reports_no_inter_step_flakes_when_the_first_run_was_truncated(self):
        step = self.configureStep(ReRunWebKitTests, self.FLAKY_AND_REGRESSED)
        self.setProperty('first_results_exceed_failure_limit', True)
        self.setProperty('first_run_failures', ['fast/a.html', 'fast/both.html'])
        self.setProperty('first_run_results', {
            'fast/a.html': dict(expected='PASS', actual='TEXT'),
            'fast/both.html': dict(expected='PASS', actual='TEXT'),
        })
        yield step.runCommand(['run-webkit-tests'])

        self.assertEqual(self.reported(), [('WithinStepDirtyTree', 'second-run', ['fast/flaky.html'])])

    @defer.inlineCallbacks
    def test_the_rerun_reports_no_inter_step_flakes_without_a_first_run_to_compare(self):
        step = self.configureStep(ReRunWebKitTests, self.FLAKY)
        yield step.runCommand(['run-webkit-tests'])

        self.assertEqual(self.reported(), [('WithinStepDirtyTree', 'second-run', ['fast/flaky.html'])])

    @defer.inlineCallbacks
    def test_the_clean_tree_run_reports_flakes_the_change_cannot_have_caused(self):
        step = self.configureStep(RunWebKitTestsWithoutChange, self.FLAKY)
        yield step.runCommand(['run-webkit-tests'])

        self.assertEqual(self.reported(), [('WithinStepCleanTree', 'clean-tree', ['fast/flaky.html'])])

    @defer.inlineCallbacks
    def test_the_redtree_repeat_run_reports_with_change_flakes(self):
        step = self.configureStep(RunWebKitTestsRepeatFailuresRedTree, self.FLAKY)
        yield step.runCommand(['run-webkit-tests'])

        self.assertEqual(self.reported(), [('WithinStepDirtyTree', 'redtree-with-change', ['fast/flaky.html'])])

    @defer.inlineCallbacks
    def test_the_redtree_clean_tree_repeat_run_reports_without_change_flakes(self):
        step = self.configureStep(RunWebKitTestsRepeatFailuresWithoutChangeRedTree, self.FLAKY)
        yield step.runCommand(['run-webkit-tests'])

        self.assertEqual(self.reported(), [('WithinStepCleanTree', 'redtree-without-change', ['fast/flaky.html'])])

    @defer.inlineCallbacks
    def test_the_analyze_step_reports_the_failures_it_attributes_to_the_change(self):
        # The one report derived from comparing runs rather than produced by one.
        self.setup_step(AnalyzeLayoutTestsResults())
        self.setProperty('platform', 'mac')
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('os_version', '14.6.1')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'arm64')
        self.setProperty('got_revision', 'def456')
        self.setProperty('commit_timestamp', 1599000000)
        self.setProperty('first_run_results', {'fast/b.html': dict(expected='PASS', actual='CRASH')})
        self.setProperty('second_run_results', {'fast/b.html': dict(expected='PASS', actual='TEXT')})
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        step.send_email_for_new_test_failures = lambda *args, **kwargs: defer.succeed(None)
        self.patch(AnalyzeLayoutTestsResults, 'getResultSummary', lambda self: {})

        yield step.report_failure(new_failures=['fast/b.html'])

        # No flaky_type: a failure attributed to the change is not flakiness.
        self.assertEqual(self.reported(), [(None, None, ['fast/b.html'])])
        self.assertEqual(
            self.results_db_reports[0]['results']['fast/b.html']['actual'], 'CRASH TEXT',
            msg='the reported outcome should span both with-change runs',
        )
        self.assertEqual(
            self.results_db_reports[0]['results']['fast/b.html']['actual_by_run'],
            {'first-run': 'CRASH', 'second-run': 'TEXT'},
            msg='a flattened actual cannot say which run saw which outcome',
        )


class TestRunWebKitTestsRepeatFailuresRedTree(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'layout-test-results/full_results.json'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(RunWebKitTestsRepeatFailuresRedTree())
        self.setProperty('platform', 'wpe')
        self.setProperty('fullPlatform', 'wpe')
        self.setProperty('configuration', 'release')

    def test_success(self):
        self.configureStep()
        first_run_failures = ['fast/css/test1.html', 'imported/test/test2.html', 'fast/svg/test3.svg']
        first_run_flakies = ['fast/css/flaky1.html', 'imported/test/flaky2.html', 'fast/svg/flaky3.svg']
        self.setProperty('first_run_failures', first_run_failures)
        self.setProperty('first_run_flakies', first_run_flakies)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        max_time=18000,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --wpe --results-directory layout-test-results --debug-rwt-logging --skip-failing-tests --fully-parallel --repeat-each=10 fast/css/test1.html fast/svg/test3.svg imported/test/test2.html 2>&1 | Tools/Scripts/filter-test-logs layout']
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='layout-tests')
        return self.run_step()

    def test_skips_failures_pre_existing_in_results_db(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['fast/css/test1.html', 'fast/css/pre-existing.html', 'fast/svg/test3.svg'])
        self.setProperty('first_run_flakies', [])
        self.setProperty('results-db_first_run_pre_existing', ['fast/css/pre-existing.html'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        max_time=18000,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --wpe --results-directory layout-test-results --debug-rwt-logging --skip-failing-tests --fully-parallel --repeat-each=10 fast/css/test1.html fast/svg/test3.svg 2>&1 | Tools/Scripts/filter-test-logs layout']
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='layout-tests')
        return self.run_step()

    def test_success_tests_names_with_shell_conflictive_chars(self):
        self.configureStep()
        first_run_failures = ['imported/w3c/web-platform-tests/html/dom/idlharness.https.html?exclude=(Document|Window|HTML.*)',
                              'imported/w3c/web-platform-tests/html/dom/idlharness.https.html?include=HTML.*',
                              'try/crash/for/test_with_brackets[]{}',
                              'try/crash/for/test_with spaces " and \' quotes'
                              ]
        first_run_flakies = ['fast/css/flaky1.html', 'imported/test/flaky2.html', 'fast/svg/flaky3.svg']
        self.setProperty('first_run_failures', first_run_failures)
        self.setProperty('first_run_flakies', first_run_flakies)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        max_time=18000,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --wpe --results-directory layout-test-results --debug-rwt-logging --skip-failing-tests --fully-parallel --repeat-each=10 \'imported/w3c/web-platform-tests/html/dom/idlharness.https.html?exclude=(Document|Window|HTML.*)\' \'imported/w3c/web-platform-tests/html/dom/idlharness.https.html?include=HTML.*\' \'try/crash/for/test_with spaces " and \'"\'"\' quotes\' \'try/crash/for/test_with_brackets[]{}\' 2>&1 | Tools/Scripts/filter-test-logs layout']
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='layout-tests')
        return self.run_step()

    @defer.inlineCallbacks
    def test_set_properties_when_executed_scope_this_class(self):
        self.configureStep()
        first_run_failures = ['fast/css/test1.html', 'imported/test/test2.html', 'fast/svg/test3.svg']
        first_run_flakies = ['fast/css/flaky1.html', 'imported/test/flaky2.html', 'fast/svg/flaky3.svg']
        # Set good values for properties that only the superclass should set
        self.setProperty('first_run_failures', first_run_failures)
        self.setProperty('first_run_flakies', first_run_flakies)
        self.setProperty('first_results_exceed_failure_limit', False)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        max_time=18000,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --wpe --results-directory layout-test-results --debug-rwt-logging --skip-failing-tests --fully-parallel --repeat-each=10 fast/css/test1.html fast/svg/test3.svg imported/test/test2.html 2>&1 | Tools/Scripts/filter-test-logs layout']
                        )
            .exit(2)
        )
        # Patch LayoutTestFailures.results_from_string() so it always reports fake values.
        # Check this fake values do not end on the properties that belong to the superclass.
        fake_failing_tests = ['fake/should/not/happen/failure1.html', 'imported/fake/failure2.html']
        fake_flaky_tests = ['fake/should/not/happen/flaky1.html', 'imported/fake/flaky2.html']
        fake_layout_test_failures = self.layout_test_failures(fake_failing_tests, fake_flaky_tests, True)
        self.patch(LayoutTestFailures, 'results_from_string', lambda f: fake_layout_test_failures)
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        rc = yield self.run_step()
        # first_run properties should not be set to fake_layout_test_failures when running RunWebKitTestsRepeatFailuresRedTree()
        self.expect_property('first_run_failures', first_run_failures)
        self.expect_property('first_run_flakies', first_run_flakies)
        self.assertFalse(self.getProperty('first_results_exceed_failure_limit'))
        # Test also that this fake values are set _only_ for the properties this class should define
        self.expect_property('with_change_repeat_failures_results_nonflaky_failures', fake_failing_tests)
        self.expect_property('with_change_repeat_failures_results_flakies', fake_flaky_tests)
        self.assertTrue(self.getProperty('with_change_repeat_failures_results_exceed_failure_limit'))
        return rc

    def test_last_run_with_change_ends_with_list_of_failing_tests_then_schedule_update_libs_and_test_without_change(self):
        self.configureStep()
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', ['fake/should/not/happen/failure1.html', 'imported/fake/failure2.html'])
        self.setProperty('with_change_repeat_failures_results_flakies', [])
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.patch(RunWebKitTestsRepeatFailuresRedTree, 'evaluateResult', lambda s, r: r)
        self.get_nth_step(0).evaluateCommand(FAILURE)
        self.assertTrue(RevertAppliedChanges() in next_steps)
        self.assertTrue(InstallWpeDependencies() in next_steps)
        self.assertTrue(CompileWebKitWithoutChange(retry_build_on_failure=True) in next_steps)
        self.assertTrue(RunWebKitTestsRepeatFailuresWithoutChangeRedTree() in next_steps)
        self.assertFalse(AnalyzeLayoutTestsResultsRedTree() in next_steps)

    def test_last_run_with_change_ends_with_no_failing_tests_then_go_to_analyze(self):
        self.configureStep()
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', [])
        self.setProperty('with_change_repeat_failures_results_flakies', ['fake/should/not/happen/flaky1.html', 'imported/fake/flaky2.html'])
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.patch(RunWebKitTestsRepeatFailuresRedTree, 'evaluateResult', lambda s, r: r)
        self.get_nth_step(0).evaluateCommand(FAILURE)
        self.assertFalse(RevertAppliedChanges() in next_steps)
        self.assertFalse(InstallWpeDependencies() in next_steps)
        self.assertFalse(CompileWebKitWithoutChange(retry_build_on_failure=True) in next_steps)
        self.assertFalse(RunWebKitTestsRepeatFailuresWithoutChangeRedTree() in next_steps)
        self.assertTrue(AnalyzeLayoutTestsResultsRedTree() in next_steps)


class TestRunWebKitTestsRepeatFailuresWithoutChangeRedTree(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'layout-test-results/full_results.json'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(RunWebKitTestsRepeatFailuresWithoutChangeRedTree())
        self.setProperty('platform', 'wpe')
        self.setProperty('fullPlatform', 'wpe')
        self.setProperty('configuration', 'release')

    def test_success(self):
        self.configureStep()
        first_run_failures = ['fast/css/test1.html', 'imported/test/test2.html', 'fast/svg/test3.svg']
        first_run_flakies = ['fast/css/flaky1.html', 'imported/test/flaky2.html', 'fast/svg/flaky3.svg']
        with_change_repeat_failures_results_nonflaky_failures = ['fast/css/test1.html']
        with_change_repeat_failures_results_flakies = ['imported/test/test2.html', 'fast/svg/test3.svg']
        self.setProperty('first_run_failures', first_run_failures)
        self.setProperty('first_run_flakies', first_run_flakies)
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', with_change_repeat_failures_results_nonflaky_failures)
        self.setProperty('with_change_repeat_failures_results_flakies', with_change_repeat_failures_results_flakies)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        max_time=10800,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --wpe --results-directory layout-test-results --debug-rwt-logging --skip-failing-tests --fully-parallel --repeat-each=10 --skipped=always fast/css/test1.html 2>&1 | Tools/Scripts/filter-test-logs layout']
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='layout-tests')
        return self.run_step()

    def test_step_with_change_did_timeout(self):
        self.configureStep()
        self.setProperty('fullPlatform', 'gtk')
        self.setProperty('configuration', 'release')
        first_run_failures = ['fast/css/test1.html', 'imported/test/test2.html', 'fast/svg/test3.svg']
        first_run_flakies = ['fast/css/flaky1.html', 'imported/test/flaky2.html', 'fast/svg/flaky3.svg']
        with_change_repeat_failures_results_nonflaky_failures = ['fast/css/test1.html']
        with_change_repeat_failures_results_flakies = ['imported/test/test2.html', 'fast/svg/test3.svg']
        self.setProperty('first_run_failures', first_run_failures)
        self.setProperty('first_run_flakies', first_run_flakies)
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', with_change_repeat_failures_results_nonflaky_failures)
        self.setProperty('with_change_repeat_failures_results_flakies', with_change_repeat_failures_results_flakies)
        self.setProperty('with_change_repeat_failures_timedout', True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        max_time=10800,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --wpe --results-directory layout-test-results --debug-rwt-logging --skip-failing-tests --fully-parallel --repeat-each=10 --skipped=always fast/css/test1.html fast/svg/test3.svg imported/test/test2.html 2>&1 | Tools/Scripts/filter-test-logs layout']
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='layout-tests')
        return self.run_step()

    def test_step_with_change_did_timeout_skips_failures_pre_existing_in_results_db(self):
        self.configureStep()
        self.setProperty('first_run_failures', ['fast/css/test1.html', 'fast/css/pre-existing.html'])
        self.setProperty('first_run_flakies', [])
        self.setProperty('results-db_first_run_pre_existing', ['fast/css/pre-existing.html'])
        self.setProperty('with_change_repeat_failures_timedout', True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        max_time=10800,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --wpe --results-directory layout-test-results --debug-rwt-logging --skip-failing-tests --fully-parallel --repeat-each=10 --skipped=always fast/css/test1.html 2>&1 | Tools/Scripts/filter-test-logs layout']
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='layout-tests')
        return self.run_step()

    @defer.inlineCallbacks
    def test_set_properties_when_executed_scope_this_class(self):
        self.configureStep()
        first_run_failures = ['fast/css/test1.html', 'imported/test/test2.html', 'fast/svg/test3.svg']
        first_run_flakies = ['fast/css/flaky1.html', 'imported/test/flaky2.html', 'fast/svg/flaky3.svg']
        with_change_repeat_failures_results_nonflaky_failures = ['fast/css/test1.html']
        with_change_repeat_failures_results_flakies = ['imported/test/test2.html', 'fast/svg/test3.svg']
        # Set good values for properties that only the superclass should set
        self.setProperty('first_run_failures', first_run_failures)
        self.setProperty('first_run_flakies', first_run_flakies)
        self.setProperty('first_results_exceed_failure_limit', False)
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', with_change_repeat_failures_results_nonflaky_failures)
        self.setProperty('with_change_repeat_failures_results_flakies', with_change_repeat_failures_results_flakies)
        self.setProperty('with_change_repeat_failures_timedout', False)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        logfiles={'json': self.jsonFileName},
                        log_environ=False,
                        max_time=10800,
                        timeout=19800,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --no-build --no-show-results --no-new-test-results --clobber-old-results --release --wpe --results-directory layout-test-results --debug-rwt-logging --skip-failing-tests --fully-parallel --repeat-each=10 --skipped=always fast/css/test1.html 2>&1 | Tools/Scripts/filter-test-logs layout']
                        )
            .exit(2)
        )
        # Patch LayoutTestFailures.results_from_string() so it always reports fake values.
        # Check this fake values do not end on the properties that belong to the superclass.
        fake_failing_tests = ['fake/should/not/happen/failure1.html', 'imported/fake/failure2.html']
        fake_flaky_tests = ['fake/should/not/happen/flaky1.html', 'imported/fake/flaky2.html']
        fake_layout_test_failures = self.layout_test_failures(fake_failing_tests, fake_flaky_tests, True)
        self.patch(LayoutTestFailures, 'results_from_string', lambda f: fake_layout_test_failures)
        self.expect_outcome(result=FAILURE, state_string='layout-tests (failure)')
        rc = yield self.run_step()
        # first_run properties should not be set to fake_layout_test_failures when running RunWebKitTestsRepeatFailuresWithoutChangeRedTree()
        self.expect_property('first_run_failures', first_run_failures)
        self.expect_property('first_run_flakies', first_run_flakies)
        self.assertFalse(self.getProperty('first_results_exceed_failure_limit'))
        self.expect_property('with_change_repeat_failures_results_nonflaky_failures', with_change_repeat_failures_results_nonflaky_failures)
        self.expect_property('with_change_repeat_failures_results_flakies', with_change_repeat_failures_results_flakies)
        self.assertFalse(self.getProperty('with_change_repeat_failures_timedout'))
        # Test also that this fake values are set _only_ for the properties this class should define
        self.expect_property('without_change_repeat_failures_results_nonflaky_failures', fake_failing_tests)
        self.expect_property('without_change_repeat_failures_results_flakies', fake_flaky_tests)
        self.assertTrue(self.getProperty('without_change_repeat_failures_results_exceed_failure_limit'))
        return rc


class TestAnalyzeLayoutTestsResultsRedTree(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(AnalyzeLayoutTestsResultsRedTree())

    def configureCommonProperties(self):
        self.setProperty('fullPlatform', 'gtk')
        self.setProperty('configuration', 'release')
        self.setProperty('github.number', 404044)
        self.setProperty('github.head.sha', '1a2b3c4d5e6f7a8b9c0d1e2f3a4b5c6d7e8f9a0b')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('owners', ['webkit-commit-queue'])
        Contributors.load = mock_load_contributors

    def test_failure_introduced_by_change_clean_tree_green(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ["test/failure1.html", "test/failure2.html"])
        self.setProperty('first_run_flakies', ["test/flaky1.html", "test/flaky2.html"])
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', ["test/failure1.html"])
        self.setProperty('with_change_repeat_failures_results_flakies', ["test/failure2.html"])
        self.setProperty('without_change_repeat_failures_results_nonflaky_failures', [])
        self.setProperty('without_change_repeat_failures_results_flakies', ["test/pre-existent/flaky.html"])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new test failure: test/failure1.html (failure)')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 2)
        self.assertTrue('Subject: Info about 4 flaky failures' in self._emails_list[0])
        for flaky_test in ["test/flaky1.html", "test/flaky2.html", "test/failure2.html", "test/pre-existent/flaky.html"]:
            self.assertTrue(f'Test name: <a href="https://github.com/WebKit/WebKit/blob/main/LayoutTests/{flaky_test}">{flaky_test}</a>' in self._emails_list[0])
        self.assertFalse('Test name: <a href="https://github.com/WebKit/WebKit/blob/main/LayoutTests/test/failure1.html">test/failure1.html</a>' in self._emails_list[0])
        self.assertTrue('Subject: Layout test failure for Hash 1a2b3c4d' in self._emails_list[1])
        self.assertTrue('test/failure1.html' in self._emails_list[1])
        return step_result

    def test_failure_introduced_by_change_clean_tree_red(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ["test/failure1.html", "test/failure2.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('first_run_flakies', ["test/flaky1.html", "test/flaky2.html"])
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', ["test/failure1.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('with_change_repeat_failures_results_flakies', ["test/failure2.html"])
        self.setProperty('without_change_repeat_failures_results_nonflaky_failures', ["test/pre-existent/failure.html"])
        self.setProperty('without_change_repeat_failures_results_flakies', ["test/pre-existent/flaky.html"])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new test failure: test/failure1.html (failure)')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 3)
        self.assertTrue('Subject: Info about 4 flaky failures' in self._emails_list[0])
        for flaky_test in ["test/flaky1.html", "test/flaky2.html", "test/failure2.html", "test/pre-existent/flaky.html"]:
            self.assertTrue(f'Test name: <a href="https://github.com/WebKit/WebKit/blob/main/LayoutTests/{flaky_test}">{flaky_test}</a>' in self._emails_list[0])
        self.assertFalse('Test name: <a href="https://github.com/WebKit/WebKit/blob/main/LayoutTests/preexisting-test/pre-existent/failure.html">preexisting-test/pre-existent/failure.html</a>' in self._emails_list[0])
        self.assertTrue('Subject: Info about 1 pre-existent failure at' in self._emails_list[1])
        self.assertTrue('preexisting-test/pre-existent/failure.html' in self._emails_list[1])
        self.assertTrue('Subject: Layout test failure for Hash 1a2b3c4d' in self._emails_list[2])
        self.assertTrue('test/failure1.html' in self._emails_list[2])
        return step_result

    def test_pre_existent_failures(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ["test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('first_run_flakies', ["test/pre-existent/flaky2.html", "test/pre-existent/flaky3.html"])
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', ["test/pre-existent/failure.html"])
        self.setProperty('with_change_repeat_failures_results_flakies', ["test/pre-existent/flaky.html"])
        self.setProperty('without_change_repeat_failures_results_nonflaky_failures', ["test/pre-existent/failure.html"])
        self.setProperty('without_change_repeat_failures_results_flakies', [])
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 2)
        self.assertTrue('Subject: Info about 3 flaky failures' in self._emails_list[0])
        for flaky_test in ["test/pre-existent/flaky.html", "test/pre-existent/flaky2.html", "test/pre-existent/flaky3.html"]:
            self.assertTrue(f'Test name: <a href="https://github.com/WebKit/WebKit/blob/main/LayoutTests/{flaky_test}">{flaky_test}</a>' in self._emails_list[0])
        self.assertFalse('Test name: <a href="https://github.com/WebKit/WebKit/blob/main/LayoutTests/preexisting-test/pre-existent/failure.html">preexisting-test/pre-existent/failure.html</a>' in self._emails_list[0])
        self.assertTrue('Subject: Info about 1 pre-existent failure at' in self._emails_list[1])
        self.assertTrue('preexisting-test/pre-existent/failure.html' in self._emails_list[1])
        return step_result

    def test_pre_existent_failures_keep_stress_mode_failure(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('build_summary', RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE)
        self.setProperty('first_run_failures', ["test/pre-existent/failure.html"])
        self.setProperty('first_run_flakies', [])
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', ["test/pre-existent/failure.html"])
        self.setProperty('with_change_repeat_failures_results_flakies', [])
        self.setProperty('without_change_repeat_failures_results_nonflaky_failures', ["test/pre-existent/failure.html"])
        self.setProperty('without_change_repeat_failures_results_flakies', [])
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        step_result = self.run_step()
        self.assertEqual(self.getProperty('build_summary'), RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE)
        return step_result

    def test_pre_existent_flakies(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ["test/pre-existent/flaky1.html"])
        self.setProperty('first_run_flakies', ["test/pre-existent/flaky2.html", "test/pre-existent/flaky3.html"])
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', [])
        self.setProperty('with_change_repeat_failures_results_flakies', ["test/pre-existent/flaky1.html"])
        self.setProperty('without_change_repeat_failures_results_nonflaky_failures', [])
        self.setProperty('without_change_repeat_failures_results_flakies', [])
        self.setProperty('without_change_repeat_failures_retcode', SUCCESS)
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue('Subject: Info about 3 flaky failures' in self._emails_list[0])
        for flaky_test in ["test/pre-existent/flaky1.html", "test/pre-existent/flaky2.html", "test/pre-existent/flaky3.html"]:
            self.assertTrue(f'Test name: <a href="https://github.com/WebKit/WebKit/blob/main/LayoutTests/{flaky_test}">{flaky_test}</a>' in self._emails_list[0])
        return step_result

    def test_failures_pre_existing_in_results_db_with_only_flakies(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ['test/pre-existent/failure.html'])
        self.setProperty('first_run_flakies', ['test/flaky1.html'])
        self.setProperty('results-db_first_run_pre_existing', ['test/pre-existent/failure.html'])
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue('Subject: Info about 1 flaky failure ' in self._emails_list[0])
        self.assertFalse('test/pre-existent/failure.html' in self._emails_list[0])
        return step_result

    def test_first_step_gives_unexpected_failure_and_clean_tree_pass_last_try(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', [])
        self.setProperty('first_run_flakies', [])
        self.setProperty('retry_count', AnalyzeLayoutTestsResultsRedTree.MAX_RETRY)
        self.setProperty('clean_tree_run_failures', [])
        self.setProperty('clean_tree_run_flakies', ['test/pre-existent/flaky.html'])
        self.setProperty('clean_tree_run_status', WARNINGS)
        self.expect_outcome(result=FAILURE, state_string='Found unexpected failure with change (failure)')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 0)
        return step_result

    def test_first_step_gives_unexpected_failure_and_clean_tree_unexpected_failure_last_try(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', [])
        self.setProperty('first_run_flakies', [])
        self.setProperty('retry_count', AnalyzeLayoutTestsResultsRedTree.MAX_RETRY)
        self.setProperty('clean_tree_run_failures', [])
        self.setProperty('clean_tree_run_flakies', [])
        self.setProperty('clean_tree_run_status', FAILURE)
        expected_infrastructure_error = 'The layout-test run with change generated no list of results and exited with error, and the clean_tree without change run did the same thing.'
        self.expect_outcome(
            result=FAILURE,
            state_string=f'{expected_infrastructure_error}\nReached the maximum number of retries (3). Unable to determine if change is bad or there is a pre-existent infrastructure issue. (failure)')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue(expected_infrastructure_error in self._emails_list[0])
        return step_result

    def test_first_step_gives_unexpected_failure_retry(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', [])
        self.setProperty('first_run_flakies', [])
        self.setProperty('clean_tree_run_failures', [])
        self.setProperty('retry_count', AnalyzeLayoutTestsResultsRedTree.MAX_RETRY - 1)
        self.setProperty('clean_tree_run_flakies', ['test/pre-existent/flaky.html'])
        self.setProperty('clean_tree_run_status', WARNINGS)
        expected_infrastructure_error = 'The layout-test run with change generated no list of results and exited with error, retrying with the hope it was a random infrastructure error.'
        self.expect_outcome(result=RETRY, state_string=f'Unexpected infrastructure issue: {expected_infrastructure_error}\nRetrying build [retry count is 2 of 3] (retry)')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue(expected_infrastructure_error in self._emails_list[0])
        return step_result

    def test_first_step_error_exit_code_with_only_flakies(self):
        self.configureStep()
        self.configureCommonProperties()
        first_run_flakies = ["test/flaky1.html", "test/flaky2.html"]
        self.setProperty('first_run_failures', [])
        self.setProperty('first_run_flakies', first_run_flakies)
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue('Subject: Info about 2 flaky failures' in self._emails_list[0])
        for flaky_test in first_run_flakies:
            self.assertTrue(f'Test name: <a href="https://github.com/WebKit/WebKit/blob/main/LayoutTests/{flaky_test}">{flaky_test}</a>' in self._emails_list[0])
        return step_result

    def test_step_retry_with_change_exits_early_error(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ["test/failure1.html", "test/failure2.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('first_run_flakies', ["test/flaky1.html", "test/flaky2.html"])
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', ["test/failure1.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('with_change_repeat_failures_results_flakies', ["test/failure2.html"])
        self.setProperty('without_change_repeat_failures_results_nonflaky_failures', ["test/pre-existent/failure.html"])
        self.setProperty('without_change_repeat_failures_results_flakies', ["test/pre-existent/flaky.html"])
        self.setProperty('with_change_repeat_failures_results_exceed_failure_limit', True)
        expected_infrastructure_error = 'One of the steps for retrying the failed tests has exited early, but this steps should run without "--exit-after-n-failures" switch, so they should not exit early.'
        self.expect_outcome(result=RETRY, state_string=f'Unexpected infrastructure issue: {expected_infrastructure_error}\nRetrying build [retry count is 0 of 3] (retry)')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue(expected_infrastructure_error in self._emails_list[0])
        return step_result

    def test_step_retry_without_change_exits_early_error(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ["test/failure1.html", "test/failure2.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('first_run_flakies', ["test/flaky1.html", "test/flaky2.html"])
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', ["test/failure1.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('with_change_repeat_failures_results_flakies', ["test/failure2.html"])
        self.setProperty('without_change_repeat_failures_results_nonflaky_failures', ["test/pre-existent/failure.html"])
        self.setProperty('without_change_repeat_failures_results_flakies', ["test/pre-existent/flaky.html"])
        self.setProperty('without_change_repeat_failures_results_exceed_failure_limit', True)
        expected_infrastructure_error = 'One of the steps for retrying the failed tests has exited early, but this steps should run without "--exit-after-n-failures" switch, so they should not exit early.'
        self.expect_outcome(result=RETRY, state_string=f'Unexpected infrastructure issue: {expected_infrastructure_error}\nRetrying build [retry count is 0 of 3] (retry)')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue(expected_infrastructure_error in self._emails_list[0])
        return step_result

    def test_step_retry_with_change_pass(self):
        self.configureStep()
        self.configureCommonProperties()
        first_run_failures = ["test/failure1.html", "test/failure2.html", "test/pre-existent/flaky1.html", "test/pre-existent/flaky2.html"]
        first_run_flakies = ["test/flaky1.html", "test/flaky2.html"]
        self.setProperty('first_run_failures', first_run_failures)
        self.setProperty('first_run_flakies', first_run_flakies)
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', [])
        self.setProperty('with_change_repeat_failures_results_flakies', [])
        self.setProperty('with_change_repeat_failures_retcode', SUCCESS)
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue('Subject: Info about 6 flaky failures' in self._emails_list[0])
        for flaky_test in first_run_failures + first_run_flakies:
            self.assertTrue(f'Test name: <a href="https://github.com/WebKit/WebKit/blob/main/LayoutTests/{flaky_test}">{flaky_test}</a>' in self._emails_list[0])
        return step_result

    def test_step_retry_with_change_warnings(self):
        self.configureStep()
        self.configureCommonProperties()
        first_run_failures = ["test/failure1.html", "test/failure2.html", "test/pre-existent/flaky1.html", "test/pre-existent/flaky2.html"]
        first_run_flakies = ["test/flaky1.html", "test/flaky2.html"]
        self.setProperty('first_run_failures', first_run_failures)
        self.setProperty('first_run_flakies', first_run_flakies)
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', [])
        self.setProperty('with_change_repeat_failures_results_flakies', ["test/pre-existent/flaky1.html"])
        self.setProperty('with_change_repeat_failures_retcode', WARNINGS)
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue('Subject: Info about 6 flaky failures' in self._emails_list[0])
        for flaky_test in first_run_failures + first_run_flakies:
            self.assertTrue(f'Test name: <a href="https://github.com/WebKit/WebKit/blob/main/LayoutTests/{flaky_test}">{flaky_test}</a>' in self._emails_list[0])
        return step_result

    def test_step_retry_with_change_error_with_flakies(self):
        self.configureStep()
        self.configureCommonProperties()
        first_run_failures = ["test/failure1.html", "test/failure2.html", "test/pre-existent/flaky1.html", "test/pre-existent/flaky2.html"]
        first_run_flakies = ["test/flaky1.html", "test/flaky2.html"]
        self.setProperty('first_run_failures', first_run_failures)
        self.setProperty('first_run_flakies', first_run_flakies)
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', [])
        self.setProperty('with_change_repeat_failures_results_flakies', ["test/pre-existent/flaky1.html"])
        self.setProperty('with_change_repeat_failures_retcode', FAILURE)
        self.expect_outcome(result=SUCCESS, state_string='Passed layout tests')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue('Subject: Info about 6 flaky failures' in self._emails_list[0])
        for flaky_test in first_run_failures + first_run_flakies:
            self.assertTrue(f'Test name: <a href="https://github.com/WebKit/WebKit/blob/main/LayoutTests/{flaky_test}">{flaky_test}</a>' in self._emails_list[0])
        return step_result

    def test_step_retry_with_change_timeouts(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ["test/failure1.html", "test/failure2.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('first_run_flakies', ["test/flaky1.html", "test/flaky2.html"])
        self.setProperty('with_change_repeat_failures_timedout', True)
        self.setProperty('without_change_repeat_failures_results_nonflaky_failures', ["test/pre-existent/failure.html"])
        self.setProperty('without_change_repeat_failures_results_flakies', ["test/pre-existent/flaky.html"])
        self.expect_outcome(result=FAILURE, state_string='Found 2 new test failures: test/failure1.html test/failure2.html (failure)')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 2)
        expected_infrastructure_error = 'The step "layout-tests-repeat-failures-with-change" reached the timeout but the step "layout-tests-repeat-failures-without-change" ended. Not trying to repeat this. Reporting 2 failures from the first run.'
        self.assertTrue(expected_infrastructure_error in self._emails_list[0])
        self.assertTrue('Subject: Layout test failure for Hash 1a2b3c4d' in self._emails_list[1])
        for failed_test in ['test/failure1.html', 'test/failure2.html']:
            self.assertTrue(failed_test in self._emails_list[1])
        return step_result

    def test_step_retry_with_change_timeouts_skips_failures_pre_existing_in_results_db(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ["test/failure1.html", "test/pre-existent/failure.html"])
        self.setProperty('first_run_flakies', [])
        self.setProperty('results-db_first_run_pre_existing', ["test/pre-existent/failure.html"])
        self.setProperty('with_change_repeat_failures_timedout', True)
        self.setProperty('without_change_repeat_failures_results_nonflaky_failures', [])
        self.setProperty('without_change_repeat_failures_results_flakies', [])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new test failure: test/failure1.html (failure)')
        return self.run_step()

    def test_step_retry_with_change_unexpected_error(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ["test/failure1.html", "test/failure2.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('first_run_flakies', ["test/flaky1.html", "test/flaky2.html"])
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', [])
        self.setProperty('with_change_repeat_failures_results_flakies', [])
        self.setProperty('with_change_repeat_failures_retcode', FAILURE)
        expected_infrastructure_error = 'The step "layout-tests-repeat-failures" failed to generate any list of failures or flakies and returned an error code.'
        self.expect_outcome(result=RETRY, state_string=f'Unexpected infrastructure issue: {expected_infrastructure_error}\nRetrying build [retry count is 0 of 3] (retry)')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue(expected_infrastructure_error in self._emails_list[0])
        return step_result

    def test_step_retry_without_change_unexpected_error(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ["test/failure1.html", "test/failure2.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('first_run_flakies', ["test/flaky1.html", "test/flaky2.html"])
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', ["test/failure1.html", "test/failure2.html"])
        self.setProperty('with_change_repeat_failures_results_flakies', [])
        self.setProperty('with_change_repeat_failures_retcode', FAILURE)
        self.setProperty('without_change_repeat_failures_results_nonflaky_failures', [])
        self.setProperty('without_change_repeat_failures_results_flakies', [])
        self.setProperty('without_change_repeat_failures_retcode', FAILURE)
        expected_infrastructure_error = 'The step "layout-tests-repeat-failures-without-change" failed to generate any list of failures or flakies and returned an error code.'
        self.expect_outcome(result=RETRY, state_string=f'Unexpected infrastructure issue: {expected_infrastructure_error}\nRetrying build [retry count is 0 of 3] (retry)')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue(expected_infrastructure_error in self._emails_list[0])
        return step_result

    def test_step_retry_without_change_timeouts(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ["test/failure1.html", "test/failure2.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('first_run_flakies', ["test/flaky1.html", "test/flaky2.html"])
        self.setProperty('with_change_repeat_failures_timedout', True)
        self.setProperty('without_change_repeat_failures_timedout', True)
        expected_infrastructure_error = 'The step "layout-tests-repeat-failures-without-change" was interrumped because it reached the timeout.'
        self.expect_outcome(result=RETRY, state_string=f'Unexpected infrastructure issue: {expected_infrastructure_error}\nRetrying build [retry count is 0 of 3] (retry)')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue(expected_infrastructure_error in self._emails_list[0])
        return step_result

    def test_step_retry_with_change_timeouts_and_without_change_timeouts(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ["test/failure1.html", "test/failure2.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('first_run_flakies', ["test/flaky1.html", "test/flaky2.html"])
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', ["test/failure1.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('with_change_repeat_failures_results_flakies', ["test/failure2.html"])
        self.setProperty('without_change_repeat_failures_timedout', True)
        expected_infrastructure_error = 'The step "layout-tests-repeat-failures-without-change" was interrumped because it reached the timeout.'
        self.expect_outcome(result=RETRY, state_string=f'Unexpected infrastructure issue: {expected_infrastructure_error}\nRetrying build [retry count is 0 of 3] (retry)')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue(expected_infrastructure_error in self._emails_list[0])
        return step_result

    def test_retry_third_time(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ["test/failure1.html", "test/failure2.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('first_run_flakies', ["test/flaky1.html", "test/flaky2.html"])
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', ["test/failure1.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('with_change_repeat_failures_results_flakies', ["test/failure2.html"])
        self.setProperty('without_change_repeat_failures_timedout', True)
        self.setProperty('retry_count', 2)
        expected_infrastructure_error = 'The step "layout-tests-repeat-failures-without-change" was interrumped because it reached the timeout.'
        self.expect_outcome(result=RETRY, state_string=f'Unexpected infrastructure issue: {expected_infrastructure_error}\nRetrying build [retry count is 2 of 3] (retry)')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue(expected_infrastructure_error in self._emails_list[0])
        return step_result

    def test_retry_finish(self):
        self.configureStep()
        self.configureCommonProperties()
        self.setProperty('first_run_failures', ["test/failure1.html", "test/failure2.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('first_run_flakies', ["test/flaky1.html", "test/flaky2.html"])
        self.setProperty('with_change_repeat_failures_results_nonflaky_failures', ["test/failure1.html", "test/pre-existent/failure.html", "test/pre-existent/flaky.html"])
        self.setProperty('with_change_repeat_failures_results_flakies', ["test/failure2.html"])
        self.setProperty('without_change_repeat_failures_timedout', True)
        self.setProperty('retry_count', 3)
        expected_infrastructure_error = 'The step "layout-tests-repeat-failures-without-change" was interrumped because it reached the timeout.'
        self.expect_outcome(result=FAILURE, state_string=f'{expected_infrastructure_error}\nReached the maximum number of retries (3). Unable to determine if change is bad or there is a pre-existent infrastructure issue. (failure)')
        step_result = self.run_step()
        self.assertEqual(len(self._emails_list), 1)
        self.assertTrue(expected_infrastructure_error in self._emails_list[0])
        return step_result


class TestCheckOutSpecificRevision(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(CheckOutSpecificRevision())
        self.setProperty('ews_revision', '1a3425cb92dbcbca12a10aa9514f1b77c76dc26')
        self.expect_hidden(False)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=1200,
                        log_environ=False,
                        command=['git', 'checkout', '--progress', '1a3425cb92dbcbca12a10aa9514f1b77c76dc26'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Checked out required revision')
        return self.run_step()

    def test_failure(self):
        self.setup_step(CheckOutSpecificRevision())
        self.setProperty('ews_revision', '1a3425cb92dbcbca12a10aa9514f1b77c76dc26')
        self.expect_hidden(False)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=1200,
                        log_environ=False,
                        command=['git', 'checkout', '--progress', '1a3425cb92dbcbca12a10aa9514f1b77c76dc26'],
                        )
            .log('stdio', stdout='Unexpected failure')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Checked out required revision (failure)')
        return self.run_step()

    def test_skip(self):
        self.setup_step(CheckOutSpecificRevision())
        self.expect_hidden(True)
        self.expect_outcome(result=SKIPPED, state_string='Checked out required revision (skipped)')
        return self.run_step()


class TestCleanWorkingDirectory(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(CleanWorkingDirectory())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/clean-webkit'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Cleaned working directory')
        return self.run_step()

    def test_success_wpe(self):
        self.setup_step(CleanWorkingDirectory())
        self.setProperty('platform', 'wpe')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/clean-webkit', '--keep-jhbuild-directory'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Cleaned working directory')
        return self.run_step()

    def test_failure(self):
        self.setup_step(CleanWorkingDirectory())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/clean-webkit'],
                        )
            .log('stdio', stdout='Unexpected failure.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Cleaned working directory (failure)')
        return self.run_step()


class TestUpdateWorkingDirectory(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(UpdateWorkingDirectory())
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                command=['git', 'checkout', '--progress', 'remotes/origin/main', '-f'],
            ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'git branch -D main || true'],
                        ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'checkout', '--progress', '-B', 'main'],
                        ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Updated working directory')
        return self.run_step()

    def test_success_branch(self):
        self.setup_step(UpdateWorkingDirectory())
        self.setProperty('github.base.ref', 'safari-xxx-branch')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                command=['git', 'checkout', '--progress', 'remotes/origin/safari-xxx-branch', '-f'],
            ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'git branch -D safari-xxx-branch || true'],
                        ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'checkout', '--progress', '-B', 'safari-xxx-branch'],
                        ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'git branch -D main || true'],
                        ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'branch', '--track', 'main', 'remotes/origin/main'],
                        ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Updated working directory')
        return self.run_step()

    def test_success_remote(self):
        self.setup_step(UpdateWorkingDirectory())
        self.setProperty('remote', 'security')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                command=['git', 'checkout', '--progress', 'remotes/security/main', '-f'],
            ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'git branch -D main || true'],
                        ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'checkout', '--progress', '-B', 'main'],
                        ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Updated working directory')
        return self.run_step()

    def test_success_remote_branch(self):
        self.setup_step(UpdateWorkingDirectory())
        self.setProperty('remote', 'security')
        self.setProperty('github.base.ref', 'safari-xxx-branch')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                command=['git', 'checkout', '--progress', 'remotes/security/safari-xxx-branch', '-f'],
            ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'git branch -D safari-xxx-branch || true'],
                        ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'checkout', '--progress', '-B', 'safari-xxx-branch'],
                        ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'git branch -D main || true'],
                        ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'branch', '--track', 'main', 'remotes/origin/main'],
                        ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Updated working directory')
        return self.run_step()

    def test_failure(self):
        self.setup_step(UpdateWorkingDirectory())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'checkout', '--progress', 'remotes/origin/main', '-f'],
                        )
            .log('stdio', stdout='Unexpected failure.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to updated working directory')
        return self.run_step()


class TestCheckOutPullRequest(BuildStepMixinAdditions, unittest.TestCase):
    ENV = dict(
        GIT_COMMITTER_NAME='EWS',
        GIT_COMMITTER_EMAIL='ews@webkit.org',
        GIT_USER='webkit-commit-queue',
        GIT_PASSWORD='password',
    )

    def setUp(self):
        self.longMessage = True
        GitHub.credentials = lambda user=None: ('webkit-commit-queue', 'password')
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(CheckOutPullRequest())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.repo.full_name', 'Contributor/WebKit')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('github.base.sha', 'aaebef7312238f3ad1d25e8894916a1aaea45ba1')
        self.setProperty('got_revision', '59dab0396721db221c264aad3c0cea37ef0d297b')
        self.assertEqual(CheckOutPullRequest.flunkOnFailure, True)
        self.assertEqual(CheckOutPullRequest.haltOnFailure, True)
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'config', 'credential.helper', '!echo_credentials() { sleep 1; echo "username=${GIT_USER}"; echo "password=${GIT_PASSWORD}"; }; echo_credentials'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'git remote add Contributor https://github.com/Contributor/WebKit.git || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'remote', 'set-url', 'Contributor', 'https://github.com/Contributor/WebKit.git'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'fetch', 'Contributor', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', '-B', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'commits=$(git rev-list --reverse HEAD..remotes/Contributor/eng/pull-request-branch) && for commit in $commits; do git cherry-pick --allow-empty "$commit" || { git rev-parse -q --verify CHERRY_PICK_HEAD && git diff-index --quiet HEAD -- && git cherry-pick --abort; } || exit 1; done'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'test "$(git rev-parse HEAD)" != "$(git rev-parse remotes/origin/main)"'],
            ).exit(0)
        )
        self.expect_outcome(result=SUCCESS, state_string='Checked out pull request')
        return self.run_step()

    def test_success_apple(self):
        self.setup_step(CheckOutPullRequest())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.repo.full_name', 'Contributor/WebKit-apple')
        self.setProperty('remote', 'apple')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('github.base.sha', 'aaebef7312238f3ad1d25e8894916a1aaea45ba1')
        self.setProperty('got_revision', '59dab0396721db221c264aad3c0cea37ef0d297b')
        self.assertEqual(CheckOutPullRequest.flunkOnFailure, True)
        self.assertEqual(CheckOutPullRequest.haltOnFailure, True)
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'config', 'credential.helper', '!echo_credentials() { sleep 1; echo "username=${GIT_USER}"; echo "password=${GIT_PASSWORD}"; }; echo_credentials'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'git remote add Contributor-apple https://github.com/Contributor/WebKit-apple.git || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'remote', 'set-url', 'Contributor-apple', 'https://github.com/Contributor/WebKit-apple.git'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'fetch', 'Contributor-apple', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', '-B', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'commits=$(git rev-list --reverse HEAD..remotes/Contributor-apple/eng/pull-request-branch) && for commit in $commits; do git cherry-pick --allow-empty "$commit" || { git rev-parse -q --verify CHERRY_PICK_HEAD && git diff-index --quiet HEAD -- && git cherry-pick --abort; } || exit 1; done'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'test "$(git rev-parse HEAD)" != "$(git rev-parse remotes/apple/main)"'],
            ).exit(0)
        )
        self.expect_outcome(result=SUCCESS, state_string='Checked out pull request')
        return self.run_step()

    def test_success_integration_remote(self):
        self.setup_step(CheckOutPullRequest())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.repo.full_name', 'WebKit/WebKit-integration')
        self.setProperty('remote', 'origin')
        self.setProperty('github.head.ref', 'integration/ci/1234')
        self.setProperty('github.base.sha', 'aaebef7312238f3ad1d25e8894916a1aaea45ba1')
        self.setProperty('got_revision', '59dab0396721db221c264aad3c0cea37ef0d297b')
        self.assertEqual(CheckOutPullRequest.flunkOnFailure, True)
        self.assertEqual(CheckOutPullRequest.haltOnFailure, True)
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'config', 'credential.helper', '!echo_credentials() { sleep 1; echo "username=${GIT_USER}"; echo "password=${GIT_PASSWORD}"; }; echo_credentials'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'git remote add WebKit-integration https://github.com/WebKit/WebKit-integration.git || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'remote', 'set-url', 'WebKit-integration', 'https://github.com/WebKit/WebKit-integration.git'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'fetch', 'WebKit-integration', 'integration/ci/1234'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', '-B', 'integration/ci/1234'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'commits=$(git rev-list --reverse HEAD..remotes/WebKit-integration/integration/ci/1234) && for commit in $commits; do git cherry-pick --allow-empty "$commit" || { git rev-parse -q --verify CHERRY_PICK_HEAD && git diff-index --quiet HEAD -- && git cherry-pick --abort; } || exit 1; done'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'test "$(git rev-parse HEAD)" != "$(git rev-parse remotes/origin/main)"'],
            ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Checked out pull request')
        return self.run_step()

    def test_success_win(self):
        self.setup_step(CheckOutPullRequest())
        self.setProperty('platform', 'win')
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.repo.full_name', 'Contributor/WebKit')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('github.base.sha', 'aaebef7312238f3ad1d25e8894916a1aaea45ba1')
        self.setProperty('got_revision', '59dab0396721db221c264aad3c0cea37ef0d297b')
        self.assertEqual(CheckOutPullRequest.flunkOnFailure, True)
        self.assertEqual(CheckOutPullRequest.haltOnFailure, True)
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'config', 'credential.helper', '!echo_credentials() { sleep 1; echo "username=${GIT_USER}"; echo "password=${GIT_PASSWORD}"; }; echo_credentials'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['bash', '--posix', '-o', 'pipefail', '-c', 'git remote add Contributor https://github.com/Contributor/WebKit.git || exit 0'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'remote', 'set-url', 'Contributor', 'https://github.com/Contributor/WebKit.git'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'fetch', 'Contributor', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', '-B', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['bash', '--posix', '-o', 'pipefail', '-c', 'commits=$(git rev-list --reverse HEAD..remotes/Contributor/eng/pull-request-branch) && for commit in $commits; do git cherry-pick --allow-empty "$commit" || { git rev-parse -q --verify CHERRY_PICK_HEAD && git diff-index --quiet HEAD -- && git cherry-pick --abort; } || exit 1; done'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['bash', '--posix', '-o', 'pipefail', '-c', 'test "$(git rev-parse HEAD)" != "$(git rev-parse remotes/origin/main)"'],
            ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Checked out pull request')
        return self.run_step()

    def test_failure(self):
        self.setup_step(CheckOutPullRequest())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.repo.full_name', 'Contributor/WebKit')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('github.base.sha', 'aaebef7312238f3ad1d25e8894916a1aaea45ba1')
        self.setProperty('got_revision', '59dab0396721db221c264aad3c0cea37ef0d297b')
        self.assertEqual(CheckOutPullRequest.flunkOnFailure, True)
        self.assertEqual(CheckOutPullRequest.haltOnFailure, True)
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'config', 'credential.helper', '!echo_credentials() { sleep 1; echo "username=${GIT_USER}"; echo "password=${GIT_PASSWORD}"; }; echo_credentials'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'git remote add Contributor https://github.com/Contributor/WebKit.git || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'remote', 'set-url', 'Contributor', 'https://github.com/Contributor/WebKit.git'],
            ).exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to checkout and rebase branch from PR 1234')
        return self.run_step()

    @defer.inlineCallbacks
    def test_changes_already_landed_merge_queue(self):
        steps_added = []
        self.setup_step(CheckOutPullRequest())
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: steps_added.extend(steps))
        self.setProperty('buildername', 'Merge-Queue')
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.repo.full_name', 'Contributor/WebKit')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.base.sha', 'aaebef7312238f3ad1d25e8894916a1aaea45ba1')
        self.setProperty('got_revision', '59dab0396721db221c264aad3c0cea37ef0d297b')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'config', 'credential.helper', '!echo_credentials() { sleep 1; echo "username=${GIT_USER}"; echo "password=${GIT_PASSWORD}"; }; echo_credentials'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'git remote add Contributor https://github.com/Contributor/WebKit.git || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'remote', 'set-url', 'Contributor', 'https://github.com/Contributor/WebKit.git'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'fetch', 'Contributor', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', '-B', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'commits=$(git rev-list --reverse HEAD..remotes/Contributor/eng/pull-request-branch) && for commit in $commits; do git cherry-pick --allow-empty "$commit" || { git rev-parse -q --verify CHERRY_PICK_HEAD && git diff-index --quiet HEAD -- && git cherry-pick --abort; } || exit 1; done'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=600,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'test "$(git rev-parse HEAD)" != "$(git rev-parse remotes/origin/main)"'],
            ).exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Changes in PR 1234 have already landed on main')
        yield self.run_step()
        self.expect_property('comment_text', 'Changes in PR #1234 have already landed on main, blocking PR #1234. Update the pull request to contain only unlanded changes, or close it.')
        self.expect_property('build_finish_summary', 'Changes in PR 1234 have already landed on main')
        self.assertEqual([step.name for step in steps_added], ['leave-comment', 'block-pull-request'])

    def test_skipped(self):
        self.setup_step(CheckOutPullRequest())
        self.expect_hidden(True)
        self.expect_outcome(result=SKIPPED, state_string='No pull request to checkout')
        return self.run_step()


class TestRevertAppliedChanges(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(RevertAppliedChanges())
        self.setProperty('got_revision', 'b2db8d1da7b74b5ddf075e301370e64d914eef7c')
        self.setProperty('github.number', 1234)
        self.expect_hidden(False)
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=5 * 60,
                command=['git', 'clean', '-f', '-d'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=5 * 60,
                command=['git', 'checkout', '--progress', 'b2db8d1da7b74b5ddf075e301370e64d914eef7c'],
            ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Reverted applied changes')
        return self.run_step()

    def test_success_exclude(self):
        self.setup_step(RevertAppliedChanges(exclude=['directory*']))
        self.setProperty('got_revision', 'b2db8d1da7b74b5ddf075e301370e64d914eef7c')
        self.setProperty('github.number', 1234)
        self.expect_hidden(False)
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=5 * 60,
                command=['git', 'clean', '-f', '-d', '-e', 'directory*'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=5 * 60,
                command=['git', 'checkout', '--progress', 'b2db8d1da7b74b5ddf075e301370e64d914eef7c'],
            ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Reverted applied changes')
        return self.run_step()

    def test_failure(self):
        self.setup_step(RevertAppliedChanges())
        self.setProperty('ews_revision', 'b2db8d1da7b74b5ddf075e301370e64d914eef7c')
        self.setProperty('github.number', 1234)
        self.expect_hidden(False)
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=5 * 60,
                command=['git', 'clean', '-f', '-d'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=5 * 60,
                command=['git', 'checkout', '--progress', 'b2db8d1da7b74b5ddf075e301370e64d914eef7c'],
            )
            .log('stdio', stdout='Unexpected failure.').exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Reverted applied changes (failure)')
        return self.run_step()

    def test_glib_cleanup(self):
        self.setup_step(RevertAppliedChanges())
        self.setProperty('got_revision', 'b2db8d1da7b74b5ddf075e301370e64d914eef7c')
        self.setProperty('github.number', 1234)
        self.setProperty('platform', 'gtk')
        self.setProperty('configuration', 'release')
        self.expect_hidden(False)
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=5 * 60,
                command=['git', 'clean', '-f', '-d'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=5 * 60,
                command=['git', 'checkout', '--progress', 'b2db8d1da7b74b5ddf075e301370e64d914eef7c'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=5 * 60,
                command=['rm', '-f', 'WebKitBuild/GTK/Release/build-webkit-options.txt'],
            ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Reverted applied changes')
        return self.run_step()


class TestCheckChangeRelevance(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_relevant_change(self):
        CheckChangeRelevance._get_changed_files = lambda x: b'+++ docs/a.md\n+++ Source/WebCore/dom/Node.cpp'
        self.setup_step(CheckChangeRelevance(relevance.BUILD))
        self.assertEqual(CheckChangeRelevance.haltOnFailure, True)
        self.assertEqual(CheckChangeRelevance.flunkOnFailure, True)
        self.expect_outcome(result=SUCCESS, state_string='Pull request contains relevant changes')
        return self.run_step()

    def test_irrelevant_change(self):
        CheckChangeRelevance._get_changed_files = lambda x: b'+++ docs/porting-webkit.md\n+++ docs/images/diagram.png'
        self.setup_step(CheckChangeRelevance(relevance.BUILD))
        self.setProperty('github.number', 1234)
        self.expect_outcome(result=FAILURE, state_string="Pull request doesn't have relevant changes")
        return self.run_step()

    def test_no_change(self):
        # Force builds don't have a change.
        CheckChangeRelevance._get_changed_files = lambda x: None
        self.setup_step(CheckChangeRelevance(relevance.JSC))
        self.expect_outcome(result=SUCCESS, state_string='Pull request contains relevant changes')
        return self.run_step()


class TestDetermineChangeRelevance(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self, changed_files, rule=relevance.BUILD):
        self.patch(DetermineChangeRelevance, '_get_changed_files', lambda step: changed_files)
        self.setup_step(DetermineChangeRelevance(rule))
        self.builds_finished = []
        self.patch(self.build, 'buildFinished', lambda text, results: self.builds_finished.append((text, results)))

    def test_does_not_stop_the_build_on_failure(self):
        self.assertEqual(DetermineChangeRelevance.haltOnFailure, False)
        self.assertEqual(DetermineChangeRelevance.flunkOnFailure, False)

    @defer.inlineCallbacks
    def test_change_without_build_inputs(self):
        self.configureStep(b'+++ docs/foo.md')
        self.expect_outcome(result=SKIPPED, state_string='Pull request has no relevant changes')
        self.expect_property('build_relevant', False)
        yield self.run_step()
        # The merge queue still has to land the change.
        self.assertEqual(self.builds_finished, [])

    @defer.inlineCallbacks
    def test_change_to_ews_without_build_inputs(self):
        self.configureStep(b'+++ Tools/CISupport/ews-build/relevance.py\n+++ Tools/CISupport/ews-build/steps.py')
        self.expect_outcome(result=SKIPPED, state_string='Pull request has no relevant changes')
        self.expect_property('build_relevant', False)
        yield self.run_step()
        self.assertEqual(self.builds_finished, [])

    @defer.inlineCallbacks
    def test_change_to_websites_and_docs_without_build_inputs(self):
        self.configureStep(b'+++ Websites/webkit.org/index.html\n+++ docs/porting-webkit.md\n+++ Tools/README.md')
        self.expect_outcome(result=SKIPPED, state_string='Pull request has no relevant changes')
        self.expect_property('build_relevant', False)
        yield self.run_step()
        self.assertEqual(self.builds_finished, [])

    @defer.inlineCallbacks
    def test_change_with_build_inputs(self):
        self.configureStep(b'+++ Source/WebCore/dom/Node.cpp')
        self.expect_outcome(result=SUCCESS, state_string='Pull request contains relevant changes')
        self.expect_property('build_relevant', True)
        yield self.run_step()
        self.assertEqual(self.builds_finished, [])

    @defer.inlineCallbacks
    def test_change_for_another_port(self):
        self.configureStep(b'+++ Source/WebCore/platform/graphics/gstreamer/GStreamerCommon.cpp', relevance.narrowed_to_platform(relevance.BUILD, 'mac-sequoia'))
        self.expect_outcome(result=SKIPPED, state_string='Pull request has no relevant changes')
        self.expect_property('build_relevant', False)
        yield self.run_step()
        self.assertEqual(self.builds_finished, [])

    @defer.inlineCallbacks
    def test_change_for_this_port(self):
        self.configureStep(b'+++ Source/WebCore/platform/mac/ScrollbarThemeMac.mm', relevance.narrowed_to_platform(relevance.BUILD, 'mac-sequoia'))
        self.expect_outcome(result=SUCCESS, state_string='Pull request contains relevant changes')
        self.expect_property('build_relevant', True)
        yield self.run_step()
        self.assertEqual(self.builds_finished, [])

    @defer.inlineCallbacks
    def test_change_with_and_without_build_inputs(self):
        self.configureStep(b'+++ docs/foo.md\n+++ Source/WebCore/dom/Node.cpp')
        self.expect_outcome(result=SUCCESS, state_string='Pull request contains relevant changes')
        self.expect_property('build_relevant', True)
        yield self.run_step()
        self.assertEqual(self.builds_finished, [])

    @defer.inlineCallbacks
    def test_removed_file(self):
        # A rename only lists the new path, so a removed file may have been a build input.
        self.configureStep(b'--- docs/foo.md')
        self.expect_outcome(result=SUCCESS, state_string='Pull request contains relevant changes')
        self.expect_property('build_relevant', True)
        yield self.run_step()
        self.assertEqual(self.builds_finished, [])

    @defer.inlineCallbacks
    def test_no_change(self):
        # Force builds don't have a change.
        self.configureStep(None)
        self.expect_outcome(result=SUCCESS, state_string='Pull request contains relevant changes')
        self.expect_property('build_relevant', True)
        yield self.run_step()
        self.assertEqual(self.builds_finished, [])

    @defer.inlineCallbacks
    def test_no_files(self):
        # Repositories that aren't public redact the list of files.
        self.configureStep(b'')
        self.expect_outcome(result=SUCCESS, state_string='Pull request contains relevant changes')
        self.expect_property('build_relevant', True)
        yield self.run_step()
        self.assertEqual(self.builds_finished, [])


class TestGetTestExpectationsBaseline(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(GetTestExpectationsBaseline())
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --print-expectations --debug > base-expectations.txt']).exit(0)
        )
        self.expect_outcome(result=SUCCESS, state_string='Found baseline expectations for layout tests')
        return self.run_step()

    def test_additional_args(self):
        self.setup_step(GetTestExpectationsBaseline())
        self.setProperty('configuration', 'release')
        self.setProperty('additionalArguments', ["--child-processes=6", "--exclude-tests", "imported/w3c/web-platform-tests"])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --print-expectations --release --child-processes=6 --exclude-tests imported/w3c/web-platform-tests > base-expectations.txt']).exit(0)
        )
        self.expect_outcome(result=SUCCESS, state_string='Found baseline expectations for layout tests')
        return self.run_step()


class TestGetUpdatedTestExpectations(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(GetUpdatedTestExpectations())
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --print-expectations --debug > new-expectations.txt'],
                        )
            .exit(0),
            ExpectShell(log_environ=False, workdir='wkdir', command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "perl -p -i -e 's/\\].*/\\]/' base-expectations.txt"]).exit(0),
            ExpectShell(log_environ=False, workdir='wkdir', command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "perl -p -i -e 's/\\].*/\\]/' new-expectations.txt"]).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Found updated expectations for layout tests')
        rc = self.run_step()
        return rc

    def test_additional_args(self):
        self.setup_step(GetUpdatedTestExpectations())
        self.setProperty('configuration', 'release')
        self.setProperty('additionalArguments', ["--child-processes=6", "--exclude-tests", "imported/w3c/web-platform-tests"])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-webkit-tests --print-expectations --release --child-processes=6 --exclude-tests imported/w3c/web-platform-tests > new-expectations.txt'],
                        )
            .exit(0),
            ExpectShell(log_environ=False, workdir='wkdir', command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "perl -p -i -e 's/\\].*/\\]/' base-expectations.txt"]).exit(0),
            ExpectShell(log_environ=False, workdir='wkdir', command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "perl -p -i -e 's/\\].*/\\]/' new-expectations.txt"]).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Found updated expectations for layout tests')
        rc = self.run_step()
        return rc


class TestFindModifiedLayoutTestsFilterScript(unittest.TestCase):
    WPT = 'imported/w3c/web-platform-tests'

    def run_filter(self, expectations_content, candidates):
        with tempfile.TemporaryDirectory() as directory:
            expectations_path = os.path.join(directory, 'new-expectations.txt')
            if expectations_content is not None:
                with open(expectations_path, 'w', encoding='utf-8') as expectations_file:
                    expectations_file.write(expectations_content)
            return subprocess.run(
                [sys.executable, '-c', FindModifiedLayoutTests.FILTER_TESTS_TO_RUN_SCRIPT, expectations_path],
                input='\n'.join(candidates) + '\n',
                text=True,
                capture_output=True,
            )

    def test_keeps_only_tests_under_tests_to_run(self):
        expectations = '\n'.join([
            '',
            'Tests to skip (2)',
            'fast/forms/skipped.html                    [\'SKIP\']',
            f'{self.WPT}/dom/skipped.html              [\'SKIP\']',
            '',
            'Tests to run (2)',
            'fast/forms/select.html                     [\'PASS\']',
            'svg/filters/feConvolveMatrix-clipped.svg   [\'FAIL\']',
            '',
        ])
        result = self.run_filter(expectations, [
            'fast/forms/skipped.html',
            f'{self.WPT}/dom/skipped.html',
            f'{self.WPT}/dom/excluded.html',
            'fast/forms/select.html',
            'svg/filters/feConvolveMatrix-clipped.svg',
        ])
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stdout.splitlines(), [
            'fast/forms/select.html',
            'svg/filters/feConvolveMatrix-clipped.svg',
        ])

    def test_multiple_device_types(self):
        expectations = '\n'.join([
            '',
            'Tests to skip (1)',
            'fast/skipped.html        [\'SKIP\']',
            '',
            'Tests to run for iPhone 15 (1)',
            'fast/iphone-test.html    [\'PASS\']',
            '',
            'Tests to run for iPad (1)',
            'fast/ipad-test.html      [\'PASS\']',
            '',
        ])
        result = self.run_filter(expectations, ['fast/skipped.html', 'fast/iphone-test.html', 'fast/ipad-test.html'])
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stdout.splitlines(), ['fast/ipad-test.html', 'fast/iphone-test.html'])

    def test_multiple_drivers(self):
        # mac-wk2 runs `-2 -1`, which emits separate Tests to skip / Tests to run sections per driver.
        expectations = '\n'.join([
            '',
            'Tests to skip (2)',
            'fast/wk1-only.html    [\'SKIP\']',
            'fast/both-skip.html   [\'SKIP\']',
            '',
            'Tests to run (1)',
            'fast/wk2-only.html    [\'PASS\']',
            '',
            'Tests to skip (2)',
            'fast/wk2-only.html    [\'SKIP\']',
            'fast/both-skip.html   [\'SKIP\']',
            '',
            'Tests to run (1)',
            'fast/wk1-only.html    [\'PASS\']',
            '',
        ])
        result = self.run_filter(expectations, ['fast/wk1-only.html', 'fast/wk2-only.html', 'fast/both-skip.html'])
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stdout.splitlines(), ['fast/wk1-only.html', 'fast/wk2-only.html'])

    def test_matches_wpt_variants_and_fragments(self):
        expectations = '\n'.join([
            '',
            'Tests to skip (1)',
            f'{self.WPT}/dom/variant.html?1-1000         [\'SKIP\']',
            '',
            'Tests to run for iPhone 15 (2)',
            f'{self.WPT}/dom/variant.html?1001-2000      [\'PASS\']',
            f'{self.WPT}/dom/fragment.html#part1         [\'PASS\']',
            '',
        ])
        result = self.run_filter(expectations, [f'{self.WPT}/dom/variant.html', f'{self.WPT}/dom/fragment.html'])
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stdout.splitlines(), [f'{self.WPT}/dom/fragment.html', f'{self.WPT}/dom/variant.html'])

    def test_empty_tests_to_run_section_is_valid(self):
        expectations = '\n'.join([
            '',
            'Tests to skip (1)',
            'fast/skipped.html  [\'SKIP\']',
            '',
            'Tests to run (0)',
            '',
        ])
        result = self.run_filter(expectations, ['fast/skipped.html'])
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stdout, '')

    def test_missing_file_exits_nonzero(self):
        result = self.run_filter(None, ['fast/forms/select.html'])
        self.assertNotEqual(result.returncode, 0)

    def test_missing_tests_to_run_header_exits_nonzero(self):
        result = self.run_filter('', ['fast/forms/select.html'])
        self.assertNotEqual(result.returncode, 0)

    def test_chunk_lines_respects_max_bytes(self):
        chunks = list(FindModifiedLayoutTests._chunk_lines(['a.html', 'b.html', 'c.html', 'd.html'], max_bytes=15))
        self.assertEqual(chunks, ['a.html\nb.html\n', 'c.html\nd.html\n'])


class TestFindModifiedLayoutTests(BuildStepMixinAdditions, unittest.TestCase):
    DIFF_COMMAND = ['bash', '-c', 'diff -u -w base-expectations.txt new-expectations.txt | grep "^+[^+]" | grep -v "\\[.SKIP.\\]" | head -n 1000 || true']
    FILTER_COMMAND = ['python3', '-c', FindModifiedLayoutTests.FILTER_TESTS_TO_RUN_SCRIPT, FindModifiedLayoutTests.EXPECTATIONS_FILE]

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(FindModifiedLayoutTests())
        self.assertEqual(FindModifiedLayoutTests.haltOnFailure, True)
        self.assertEqual(FindModifiedLayoutTests.flunkOnFailure, True)
        FindModifiedLayoutTests._get_changed_files = lambda x: b'+++ LayoutTests/http/tests/events/device-orientation-motion-insecure-context.html'
        self.expect_outcome(result=SUCCESS, state_string='Pull request contains relevant changes')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=self.DIFF_COMMAND).exit(0),
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                command=self.FILTER_COMMAND,
                initial_stdin='http/tests/events/device-orientation-motion-insecure-context.html\n',
            ).stdout('http/tests/events/device-orientation-motion-insecure-context.html\n').exit(0),
        )
        rc = self.run_step()
        self.expect_property('modified_tests', ['LayoutTests/http/tests/events/device-orientation-motion-insecure-context.html'])
        return rc

    def test_success_svg(self):
        self.setup_step(FindModifiedLayoutTests())
        self.assertEqual(FindModifiedLayoutTests.haltOnFailure, True)
        self.assertEqual(FindModifiedLayoutTests.flunkOnFailure, True)
        FindModifiedLayoutTests._get_changed_files = lambda x: b'+++ LayoutTests/svg/filters/feConvolveMatrix-clipped.svg'
        self.expect_outcome(result=SUCCESS, state_string='Pull request contains relevant changes')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=self.DIFF_COMMAND).exit(0),
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                command=self.FILTER_COMMAND,
                initial_stdin='svg/filters/feConvolveMatrix-clipped.svg\n',
            ).stdout('svg/filters/feConvolveMatrix-clipped.svg\n').exit(0),
        )
        rc = self.run_step()
        self.expect_property('modified_tests', ['LayoutTests/svg/filters/feConvolveMatrix-clipped.svg'])
        return rc

    def test_success_xml(self):
        self.setup_step(FindModifiedLayoutTests())
        self.assertEqual(FindModifiedLayoutTests.haltOnFailure, True)
        self.assertEqual(FindModifiedLayoutTests.flunkOnFailure, True)
        FindModifiedLayoutTests._get_changed_files = lambda x: b'+++ LayoutTests/fast/table/037.xml'
        self.expect_outcome(result=SUCCESS, state_string='Pull request contains relevant changes')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=self.DIFF_COMMAND).exit(0),
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                command=self.FILTER_COMMAND,
                initial_stdin='fast/table/037.xml\n',
            ).stdout('fast/table/037.xml\n').exit(0),
        )
        rc = self.run_step()
        self.expect_property('modified_tests', ['LayoutTests/fast/table/037.xml'])
        return rc

    WPT = 'imported/w3c/web-platform-tests'

    @defer.inlineCallbacks
    def check_modified_tests(self, changed_files, tests_in_expectations, expected_tests, expectation_changes=(), filter_exit_code=0):
        """
        Runs the step where the pull request changes `changed_files` and `expectation_changes`, and
        new-expectations.txt on the worker lists `tests_in_expectations` under "Tests to run".
        """
        self.setup_step(FindModifiedLayoutTests(skipBuildIfNoResult=False))
        changed_files_output = ''.join(f'+++ {path}\n' for path in changed_files).encode('utf-8')
        self.patch(FindModifiedLayoutTests, '_get_changed_files', lambda step: changed_files_output)

        diff_command = ExpectShell(workdir='wkdir', log_environ=False, command=self.DIFF_COMMAND)
        if expectation_changes:
            diff_command = diff_command.log('stdio', stdout=''.join(f'+{test} [ Pass ]\n' for test in expectation_changes))
        commands = [diff_command.exit(0)]

        candidate_paths = sorted({FindModifiedLayoutTests._strip_layout_tests_prefix(path) for path in changed_files if path.endswith(('.html', '.svg', '.xml'))})
        if candidate_paths:
            filter_command = ExpectShell(
                workdir='wkdir',
                log_environ=False,
                command=self.FILTER_COMMAND,
                initial_stdin='\n'.join(candidate_paths) + '\n',
            )
            if filter_exit_code == 0 and tests_in_expectations:
                filter_command = filter_command.stdout('\n'.join(sorted(tests_in_expectations)) + '\n')
            commands.append(filter_command.exit(filter_exit_code))

        self.expectRemoteCommands(*commands)

        if expected_tests:
            self.expect_outcome(result=SUCCESS, state_string='Pull request contains relevant changes')
        else:
            self.expect_outcome(result=SUCCESS, state_string='Pull request does not modify any layout tests')
        yield self.run_step()

        self.assertEqual(sorted(self.getProperty('modified_tests') or []), sorted(expected_tests))

    def test_keeps_only_changed_tests_listed_under_tests_to_run(self):
        # ios-cmake-wk2 excludes WPT, so new-expectations.txt lists only non-WPT tests under "Tests to run".
        return self.check_modified_tests(
            changed_files=[f'LayoutTests/{self.WPT}/dom/a.html', f'LayoutTests/{self.WPT}/css/b.svg', 'LayoutTests/fast/forms/select.html'],
            tests_in_expectations=['fast/forms/select.html'],
            expected_tests=['LayoutTests/fast/forms/select.html', 'LayoutTests/http/tests/events/d.html'],
            expectation_changes=['http/tests/events/d.html'],
        )

    def test_deduplicates_expectation_and_changed_file_tests(self):
        return self.check_modified_tests(
            changed_files=['LayoutTests/fast/forms/select.html'],
            tests_in_expectations=['fast/forms/select.html'],
            expected_tests=['LayoutTests/fast/forms/select.html'],
            expectation_changes=['fast/forms/select.html'],
        )

    def test_only_tests_the_queue_does_not_run_skips_stress_mode(self):
        # ios-cmake-wk2 still runs its other tests, but there is nothing for stress mode to stress.
        return self.check_modified_tests(
            changed_files=[f'LayoutTests/{self.WPT}/dom/a.html'],
            tests_in_expectations=[],
            expected_tests=[],
        )

    def test_tests_the_queue_does_not_run_do_not_count_toward_the_limit(self):
        excluded = [f'LayoutTests/{self.WPT}/dom/{index}.html' for index in range(FindModifiedLayoutTests.MAX_MODIFIED_TESTS + 20)]
        return self.check_modified_tests(
            changed_files=excluded + ['LayoutTests/fast/forms/select.html'],
            tests_in_expectations=['fast/forms/select.html'],
            expected_tests=['LayoutTests/fast/forms/select.html'],
        )

    def test_falls_back_when_expectations_file_unusable(self):
        return self.check_modified_tests(
            changed_files=[f'LayoutTests/{self.WPT}/dom/a.html', 'LayoutTests/fast/forms/select.html'],
            tests_in_expectations=[],
            expected_tests=[f'LayoutTests/{self.WPT}/dom/a.html', 'LayoutTests/fast/forms/select.html'],
            filter_exit_code=2,
        )

    def test_expectation_changes_only_skips_filter_command(self):
        return self.check_modified_tests(
            changed_files=['LayoutTests/TestExpectations'],
            tests_in_expectations=[],
            expected_tests=['LayoutTests/http/tests/events/d.html'],
            expectation_changes=['http/tests/events/d.html'],
        )

    @defer.inlineCallbacks
    def test_chunks_large_changed_file_list(self):
        self.setup_step(FindModifiedLayoutTests(skipBuildIfNoResult=False))
        self.patch(FindModifiedLayoutTests, 'MAX_STDIN_BYTES', 25)
        self.patch(FindModifiedLayoutTests, '_get_changed_files', lambda step: b'+++ LayoutTests/fast/a.html\n+++ LayoutTests/fast/b.html\n+++ LayoutTests/fast/c.html\n')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=self.DIFF_COMMAND).exit(0),
            ExpectShell(workdir='wkdir', log_environ=False, command=self.FILTER_COMMAND, initial_stdin='fast/a.html\nfast/b.html\n').stdout('fast/b.html\n').exit(0),
            ExpectShell(workdir='wkdir', log_environ=False, command=self.FILTER_COMMAND, initial_stdin='fast/c.html\n').stdout('fast/c.html\n').exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Pull request contains relevant changes')
        yield self.run_step()
        self.assertEqual(sorted(self.getProperty('modified_tests')), ['LayoutTests/fast/b.html', 'LayoutTests/fast/c.html'])

    @expectedFailure
    def test_ignore_certain_directories(self):
        self.setup_step(FindModifiedLayoutTests())
        dir_names = ['reference', 'reftest', 'resources', 'support', 'script-tests', 'tools']
        FindModifiedLayoutTests._get_changed_files = lambda x: f'+++ LayoutTests/reference/test-name.html'.encode('utf-8')
        self.expect_outcome(result=SKIPPED, state_string='Pull request doesn\'t have relevant changes')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=['bash', '-c', 'diff -u -w base-expectations.txt new-expectations.txt | grep "^+[^+]" | grep -v "\\[.SKIP.\\]" | head -n 1000 || true']).exit(0)
        )
        rc = self.run_step()
        self.expect_property('modified_tests', None)
        return rc

    @expectedFailure
    def test_ignore_certain_directories_svg(self):
        self.setup_step(FindModifiedLayoutTests())
        dir_names = ['reference', 'reftest', 'resources', 'support', 'script-tests', 'tools']
        FindModifiedLayoutTests._get_changed_files = lambda x: f'+++ LayoutTests/reference/test-name.svg'.encode('utf-8')
        self.expect_outcome(result=SKIPPED, state_string='Pull request doesn\'t have relevant changes')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=['bash', '-c', 'diff -u -w base-expectations.txt new-expectations.txt | grep "^+[^+]" | grep -v "\\[.SKIP.\\]" | head -n 1000 || true']).exit(0)
        )
        rc = self.run_step()
        self.expect_property('modified_tests', None)
        return rc

    @expectedFailure
    def test_ignore_certain_directories_xml(self):
        self.setup_step(FindModifiedLayoutTests())
        dir_names = ['reference', 'reftest', 'resources', 'support', 'script-tests', 'tools']
        FindModifiedLayoutTests._get_changed_files = lambda x: f'+++ LayoutTests/reference/test-name.xml'.encode('utf-8')
        self.expect_outcome(result=SKIPPED, state_string='Pull request doesn\'t have relevant changes')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=['bash', '-c', 'diff -u -w base-expectations.txt new-expectations.txt | grep "^+[^+]" | grep -v "\\[.SKIP.\\]" | head -n 1000 || true']).exit(0)
        )
        rc = self.run_step()
        self.expect_property('modified_tests', None)
        return rc

    @expectedFailure
    def test_ignore_certain_suffixes(self):
        self.setup_step(FindModifiedLayoutTests())
        FindModifiedLayoutTests._get_changed_files = lambda x: f'+++ LayoutTests/http/tests/events/device-motion-expected-mismatch.html'.encode('utf-8')
        self.expect_outcome(result=SKIPPED, state_string='Pull request doesn\'t have relevant changes')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=['bash', '-c', 'diff -u -w base-expectations.txt new-expectations.txt | grep "^+[^+]" | grep -v "\\[.SKIP.\\]" | head -n 1000 || true']).exit(0)
        )
        rc = self.run_step()
        self.expect_property('modified_tests', None)
        return rc

    @expectedFailure
    def test_ignore_non_layout_test_in_html_directory(self):
        self.setup_step(FindModifiedLayoutTests())
        FindModifiedLayoutTests._get_changed_files = lambda x: '+++ LayoutTests/html/test.txt'.encode('utf-8')
        self.expect_outcome(result=SKIPPED, state_string='Pull request doesn\'t have relevant changes')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=['bash', '-c', 'diff -u -w base-expectations.txt new-expectations.txt | grep "^+[^+]" | grep -v "\\[.SKIP.\\]" | head -n 1000 || true']).exit(0)
        )
        rc = self.run_step()
        self.expect_property('modified_tests', None)
        return rc

    @expectedFailure
    def test_non_relevant_change(self):
        self.setup_step(FindModifiedLayoutTests())
        FindModifiedLayoutTests._get_changed_files = lambda x: b'Sample change which does not modify any layout test'
        self.expect_outcome(result=SKIPPED, state_string='Pull request doesn\'t have relevant changes')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=['bash', '-c', 'diff -u -w base-expectations.txt new-expectations.txt | grep "^+[^+]" | grep -v "\\[.SKIP.\\]" | head -n 1000 || true']).exit(0)
        )
        rc = self.run_step()
        self.expect_property('modified_tests', None)
        return rc

    def test_non_relevant_change_without_skipping_build(self):
        self.setup_step(FindModifiedLayoutTests(skipBuildIfNoResult=False))
        FindModifiedLayoutTests._get_changed_files = lambda x: b'Sample change which does not modify any layout test'
        self.expect_outcome(result=SUCCESS, state_string='Pull request does not modify any layout tests')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=['bash', '-c', 'diff -u -w base-expectations.txt new-expectations.txt | grep "^+[^+]" | grep -v "\\[.SKIP.\\]" | head -n 1000 || true']).exit(0)
        )
        return self.run_step()

    @expectedFailure
    def test_non_accessible_change(self):
        self.setup_step(FindModifiedLayoutTests())
        FindModifiedLayoutTests._get_changed_files = lambda x: b''
        self.expect_outcome(result=WARNINGS, state_string='Pull request could not be accessed')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=['bash', '-c', 'diff -u -w base-expectations.txt new-expectations.txt | grep "^+[^+]" | grep -v "\\[.SKIP.\\]" | head -n 1000 || true']).exit(0)
        )
        rc = self.run_step()
        self.expect_property('modified_tests', None)
        return rc


class TestArchiveBuiltProduct(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(ArchiveBuiltProduct())
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/CISupport/built-product-archive', '--platform=ios-simulator',  '--release', 'archive'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Archived built product')
        return self.run_step()

    def test_failure(self):
        self.setup_step(ArchiveBuiltProduct())
        self.setProperty('fullPlatform', 'mac-sierra')
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/CISupport/built-product-archive', '--platform=mac-sierra',  '--debug', 'archive'],
                        )
            .log('stdio', stdout='Unexpected failure.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Archived built product (failure)')
        return self.run_step()


class TestArchiveStaticAnalysis(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(ArchiveStaticAnalyzerResults())
        self.setProperty('buildnumber', 123)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['Tools/Scripts/generate-static-analysis-archive', '--id-string', 'Build #123', '--output-root', 'scan-build-output', '--destination', '/tmp/static-analysis.zip'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='archived static analyzer results')
        return self.run_step()

    def test_failure(self):
        self.setup_step(ArchiveStaticAnalyzerResults())
        self.setProperty('fullPlatform', 'mac-sierra')
        self.setProperty('configuration', 'debug')
        self.setProperty('buildnumber', 123)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['Tools/Scripts/generate-static-analysis-archive', '--id-string', 'Build #123', '--output-root', 'scan-build-output', '--destination', '/tmp/static-analysis.zip'],
                        )
            .log('stdio', stdout='Unexpected failure.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='archived static analyzer results (failure)')
        return self.run_step()


class TestUploadBuiltProduct(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    @expectedFailure
    def test_success(self):
        self.setup_step(UploadBuiltProduct())
        self.setProperty('fullPlatform', 'mac-sierra')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'x86_64')
        self.setProperty('change_id', '1234')
        self.expect_hidden(False)
        self.expectRemoteCommands(
            Expect('uploadFile', dict(workersrc='WebKitBuild/release.zip', workdir='wkdir',
                                      blocksize=1024 * 256, maxsize=None, keepstamp=False,
                                      writer=ExpectRemoteRef(remotetransfer.FileWriter)))
            + Expect.behavior(uploadFileWithContentsOfString('Dummy zip file content.'))
            .exit(0),
        )
        self.expectUploadedFile('public_html/archives/mac-sierra-x86_64-release/1234.zip')

        self.expect_outcome(result=SUCCESS, state_string='Uploaded built product')
        return self.run_step()

    @expectedFailure
    def test_failure(self):
        self.setup_step(UploadBuiltProduct())
        self.setProperty('fullPlatform', 'mac-sierra')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'x86_64')
        self.setProperty('change_id', '1234')
        self.expect_hidden(False)
        self.expectRemoteCommands(
            Expect('uploadFile', dict(workersrc='WebKitBuild/release.zip', workdir='wkdir',
                                      blocksize=1024 * 256, maxsize=None, keepstamp=False,
                                      writer=ExpectRemoteRef(remotetransfer.FileWriter)))
            + Expect.behavior(uploadFileWithContentsOfString('Dummy zip file content.'))
            .exit(1),
        )
        self.expectUploadedFile('public_html/archives/mac-sierra-x86_64-release/1234.zip')

        self.expect_outcome(result=FAILURE, state_string='Failed to upload built product')
        return self.run_step()


class TestDownloadBuiltProduct(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    @skipTest("This should be expectedFailure, except https://github.com/twisted/twisted/issues/10969")
    def test_success(self):
        self.setup_step(DownloadBuiltProduct())
        self.setProperty('fullPlatform', 'ios-simulator-12')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'x86_64')
        self.setProperty('change_id', '1234')
        self.assertTrue(DownloadBuiltProduct.haltOnFailure)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/CISupport/download-built-product', '--release', 'https://s3-us-west-2.amazonaws.com/ews-archives.webkit.org/ios-simulator-12-x86_64-release/1234.zip'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Downloaded built product')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    @skipTest("This should be expectedFailure, except https://github.com/twisted/twisted/issues/10969")
    def test_failure(self):
        self.setup_step(DownloadBuiltProduct())
        self.setProperty('fullPlatform', 'mac-sierra')
        self.setProperty('configuration', 'debug')
        self.setProperty('architecture', 'x86_64')
        self.setProperty('change_id', '123456')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/CISupport/download-built-product', '--debug', 'https://s3-us-west-2.amazonaws.com/ews-archives.webkit.org/mac-sierra-x86_64-debug/123456.zip'],
                        )
            .log('stdio', stdout='Unexpected failure.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to download built product from S3')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    @skipTest("This should be expectedFailure, except https://github.com/twisted/twisted/issues/10969")
    def test_deployment_skipped(self):
        self.setup_step(DownloadBuiltProduct())
        self.setProperty('fullPlatform', 'gtk')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'x86_64')
        self.setProperty('change_id', '123456')
        self.expect_outcome(result=SKIPPED)
        with current_hostname('test-ews-deployment.igalia.com'):
            return self.run_step()

    def test_halt_on_failure_with_suffix(self):
        step = DownloadBuiltProduct(suffix=SUFFIX_WITHOUT_CHANGE)
        self.assertFalse(step.haltOnFailure)

    def test_step_name_with_suffix(self):
        step = DownloadBuiltProduct(suffix=SUFFIX_WITHOUT_CHANGE)
        self.assertEqual(step.name, 'download-built-product' + SUFFIX_WITHOUT_CHANGE)


class TestDownloadBuiltProductFromMaster(BuildStepMixinAdditions, unittest.TestCase):
    READ_LIMIT = 1000

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    @staticmethod
    def downloadFileRecordingContents(limit, recorder):
        def behavior(command):
            reader = command.args['reader']
            data = reader.remote_read(limit)
            recorder(data)
            reader.remote_close()
        return behavior

    @defer.inlineCallbacks
    @expectedFailure
    def test_success(self):
        self.setup_step(DownloadBuiltProductFromMaster(mastersrc=__file__))
        self.setProperty('fullPlatform', 'ios-simulator-12')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'x86_64')
        self.setProperty('change_id', '1234')
        self.expect_hidden(False)
        buf = []
        self.expectRemoteCommands(
            Expect('downloadFile', dict(
                workerdest='WebKitBuild/release.zip', workdir='wkdir',
                blocksize=1024 * 256, maxsize=None, mode=0o0644,
                reader=ExpectRemoteRef(remotetransfer.FileReader),
            ))
            + Expect.behavior(self.downloadFileRecordingContents(self.READ_LIMIT, buf.append))
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='downloading to release.zip')

        yield self.run_step()

        buf = b''.join(buf)
        self.assertEqual(len(buf), self.READ_LIMIT)
        with open(__file__, 'rb') as masterFile:
            data = masterFile.read(self.READ_LIMIT)
            if data != buf:
                self.assertEqual(buf, data)

    @defer.inlineCallbacks
    @expectedFailure
    def test_failure(self):
        self.setup_step(DownloadBuiltProductFromMaster(mastersrc=__file__))
        self.setProperty('fullPlatform', 'mac-sierra')
        self.setProperty('configuration', 'debug')
        self.setProperty('architecture', 'x86_64')
        self.setProperty('change_id', '123456')
        buf = []
        self.expectRemoteCommands(
            Expect('downloadFile', dict(
                workerdest='WebKitBuild/debug.zip', workdir='wkdir',
                blocksize=1024 * 256, maxsize=None, mode=0o0644,
                reader=ExpectRemoteRef(remotetransfer.FileReader),
            ))
            + Expect.behavior(self.downloadFileRecordingContents(self.READ_LIMIT, buf.append))
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to download built product from build master')
        yield self.run_step()


class TestExtractBuiltProduct(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(ExtractBuiltProduct())
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/CISupport/built-product-archive', '--platform=ios-simulator',  '--release', 'extract'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Extracted built product')
        return self.run_step()

    def test_failure(self):
        self.setup_step(ExtractBuiltProduct())
        self.setProperty('fullPlatform', 'mac-sierra')
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/CISupport/built-product-archive', '--platform=mac-sierra',  '--debug', 'extract'],
                        )
            .log('stdio', stdout='Unexpected failure.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Extracted built product (failure)')
        return self.run_step()


class current_hostname(object):
    def __init__(self, hostname):
        self.hostname = hostname
        self.saved_hostname = None

    def __enter__(self):
        from . import steps
        self.saved_hostname = steps.CURRENT_HOSTNAME
        steps.CURRENT_HOSTNAME = self.hostname

    def __exit__(self, type, value, tb):
        from . import steps
        steps.CURRENT_HOSTNAME = self.saved_hostname


class TestGenerateS3URL(BuildStepMixinAdditions, unittest.TestCase):
    SAMPLE_URL = 'https://s3-us-west-2.amazonaws.com/ews-archives.webkit.org/mac-highsierra-x86_64-release/1234.zip?signed=1'

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self, identifier='mac-highsierra-x86_64-release', extension='zip', additions=None, content_type=None):
        self.setup_step(GenerateS3URL(identifier, extension=extension, additions=additions, content_type=content_type))
        self.setProperty('change_id', '1234')

    def test_success(self):
        self.configureStep()
        mock_generate = create_autospec(generate_s3_url.generateS3URL, return_value=self.SAMPLE_URL)
        self.patch(generate_s3_url, 'generateS3URL', mock_generate)
        self.expect_outcome(result=SUCCESS, state_string='Generated S3 URL')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            d = self.run_step()

        def check(_):
            mock_generate.assert_called_once_with(
                'ews-archives.webkit.org', 'mac-highsierra-x86_64-release', '1234',
                additions=None, extension='zip', content_type=None,
            )
            self.assertEqual(self.build.s3url, self.SAMPLE_URL)
            self.assertEqual(
                self.build.s3_archives,
                ['https://s3-us-west-2.amazonaws.com/ews-archives.webkit.org/mac-highsierra-x86_64-release/1234.zip'],
            )
        d.addCallback(check)
        return d

    def test_success_with_additions_and_content_type(self):
        self.configureStep('ios-simulator-16-x86_64-debug', extension='txt', additions='123', content_type='text/plain')
        mock_generate = create_autospec(generate_s3_url.generateS3URL, return_value=self.SAMPLE_URL)
        self.patch(generate_s3_url, 'generateS3URL', mock_generate)
        self.expect_outcome(result=SUCCESS, state_string='Generated S3 URL')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            d = self.run_step()

        def check(_):
            mock_generate.assert_called_once_with(
                'ews-archives.webkit.org', 'ios-simulator-16-x86_64-debug', '1234',
                additions='123', extension='txt', content_type='text/plain',
            )
            self.assertEqual(self.build.s3url, self.SAMPLE_URL)
            self.assertEqual(
                self.build.s3_archives,
                ['https://s3-us-west-2.amazonaws.com/ews-archives.webkit.org/ios-simulator-16-x86_64-debug/1234-123.txt'],
            )
        d.addCallback(check)
        return d

    def test_failure(self):
        self.configureStep('ios-simulator-16-x86_64-debug', additions='123')
        mock_generate = create_autospec(generate_s3_url.generateS3URL, side_effect=RuntimeError('boom'))
        self.patch(generate_s3_url, 'generateS3URL', mock_generate)
        self.expect_outcome(result=FAILURE, state_string='Failed to generate S3 URL')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            d = self.run_step()

        def check(_):
            self.assertEqual(self.build.s3url, '')
        d.addCallback(check)
        return d

    def test_skipped(self):
        self.configureStep()
        self.expect_outcome(result=SKIPPED, state_string='Generated S3 URL (skipped)')
        with current_hostname('something-other-than-steps.EWS_BUILD_HOSTNAME'):
            return self.run_step()

    def test_missing_change_id(self):
        self.setup_step(GenerateS3URL('mac-highsierra-x86_64-release'))
        mock_generate = create_autospec(generate_s3_url.generateS3URL, side_effect=TypeError('boom'))
        self.patch(generate_s3_url, 'generateS3URL', mock_generate)
        self.expect_outcome(result=FAILURE, state_string='Failed to generate S3 URL')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            d = self.run_step()

        def check(_):
            mock_generate.assert_called_once_with(
                'ews-archives.webkit.org', 'mac-highsierra-x86_64-release', None,
                additions=None, extension='zip', content_type=None,
            )
            self.assertEqual(self.build.s3url, '')
        d.addCallback(check)
        return d


class TestTransferToS3(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    @expectedFailure
    def test_success(self):
        self.setup_step(TransferToS3())
        self.setProperty('fullPlatform', 'mac-highsierra')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'x86_64')
        self.setProperty('change_id', '1234')
        self.expectLocalCommands(
            ExpectMasterShellCommand(command=['python3',
                                              '../Shared/transfer-archive-to-s3',
                                              '--change-id', '1234',
                                              '--identifier', 'mac-highsierra-x86_64-release',
                                              '--archive', 'public_html/archives/mac-highsierra-x86_64-release/1234.zip',
                                              ])
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Transferred archive to S3')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    @expectedFailure
    def test_failure(self):
        self.setup_step(TransferToS3())
        self.setProperty('fullPlatform', 'ios-simulator-12')
        self.setProperty('configuration', 'debug')
        self.setProperty('architecture', 'x86_64')
        self.setProperty('change_id', '1234')
        self.expectLocalCommands(
            ExpectMasterShellCommand(command=['python3',
                                              '../Shared/transfer-archive-to-s3',
                                              '--change-id', '1234',
                                              '--identifier', 'ios-simulator-12-x86_64-debug',
                                              '--archive', 'public_html/archives/ios-simulator-12-x86_64-debug/1234.zip',
                                              ])
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to transfer archive to S3')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    @skipTest("This should be expectedFailure, except https://github.com/twisted/twisted/issues/10969")
    def test_skipped(self):
        self.setup_step(TransferToS3())
        self.setProperty('fullPlatform', 'mac-highsierra')
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'x86_64')
        self.setProperty('change_id', '1234')
        self.expect_outcome(result=SKIPPED, state_string='Transferred archive to S3 (skipped)')
        with current_hostname('something-other-than-steps.EWS_BUILD_HOSTNAME'):
            return self.run_step()


class TestUploadFileToS3(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self, file='WebKitBuild/release.zip', content_type=None):
        self.setup_step(UploadFileToS3(file, content_type=content_type))
        self.build.s3url = 'https://test-s3-url'

    def test_success(self):
        self.configureStep()
        self.assertEqual(UploadFileToS3.haltOnFailure, True)
        self.assertEqual(UploadFileToS3.flunkOnFailure, True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        env=dict(UPLOAD_URL='https://test-s3-url'),
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/upload-file-to-url', '--filename', 'WebKitBuild/release.zip'],
                        timeout=1860,
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Uploaded WebKitBuild/release.zip to S3')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_success_content_type(self):
        self.configureStep(file='build-log.txt', content_type='text/plain')
        self.assertEqual(UploadFileToS3.haltOnFailure, True)
        self.assertEqual(UploadFileToS3.flunkOnFailure, True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        env=dict(UPLOAD_URL='https://test-s3-url'),
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/upload-file-to-url', '--filename', 'build-log.txt', '--content-type', 'text/plain'],
                        timeout=1860,
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Uploaded build-log.txt to S3')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_failure(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        env=dict(UPLOAD_URL='https://test-s3-url'),
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/upload-file-to-url', '--filename', 'WebKitBuild/release.zip'],
                        timeout=1860,
                        )
            .log('stdio', stdout='''Uploading WebKitBuild/release.zip
response: <Response [403]>, 403, Forbidden
exit 1''')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to upload WebKitBuild/release.zip to S3. Please inform an admin.')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    @defer.inlineCallbacks
    def test_failure_retries_with_new_url(self):
        generate_step = GenerateS3URL('wpe-x86_64-release', extension='txt', additions='12', content_type='text/plain')
        self.setup_step(UploadFileToS3('build-log.txt', links={'compile-webkit': 'Full build log'}, content_type='text/plain'), previous_steps=[generate_step])
        self.build.s3url = 'https://test-s3-url'
        steps_added = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: steps_added.extend(steps))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        env=dict(UPLOAD_URL='https://test-s3-url'),
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/upload-file-to-url', '--filename', 'build-log.txt', '--content-type', 'text/plain'],
                        timeout=1860,
                        )
            .exit(255),
        )
        self.expect_outcome(result=WARNINGS, state_string='Failed to upload build-log.txt to S3 (attempt 1 of 3), retrying')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()

        self.assertEqual([step.name for step in steps_added], ['generate-s3-url', 'upload-file-to-s3'])
        new_generate_step, new_upload_step = steps_added
        self.assertEqual(
            (new_generate_step.identifier, new_generate_step.extension, new_generate_step.additions, new_generate_step.content_type),
            ('wpe-x86_64-release', 'txt', '12', 'text/plain'),
        )
        self.assertEqual(
            (new_upload_step.file, new_upload_step.links, new_upload_step.content_type, new_upload_step.attempt),
            ('build-log.txt', {'compile-webkit': 'Full build log'}, 'text/plain', 2),
        )
        self.assertTrue(new_upload_step.flunkOnFailure)

    @defer.inlineCallbacks
    def test_failure_retry_keeps_failure_handling(self):
        self.setup_step(UploadFileToS3('WebKitBuild/release.zip', flunkOnFailure=False, warnOnFailure=True, alwaysRun=True), previous_steps=[GenerateS3URL('wpe-x86_64-release')])
        self.build.s3url = 'https://test-s3-url'
        steps_added = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: steps_added.extend(steps))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        env=dict(UPLOAD_URL='https://test-s3-url'),
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/upload-file-to-url', '--filename', 'WebKitBuild/release.zip'],
                        timeout=1860,
                        )
            .exit(255),
        )
        self.expect_outcome(result=WARNINGS, state_string='Failed to upload WebKitBuild/release.zip to S3 (attempt 1 of 3), retrying')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        new_generate_step, new_upload_step = steps_added
        self.assertEqual((new_upload_step.flunkOnFailure, new_upload_step.warnOnFailure), (False, True))
        self.assertTrue(new_generate_step.alwaysRun)
        self.assertTrue(new_upload_step.alwaysRun)

    @defer.inlineCallbacks
    def test_failure_after_max_attempts(self):
        self.setup_step(UploadFileToS3('WebKitBuild/release.zip', attempt=UploadFileToS3.MAX_ATTEMPTS), previous_steps=[GenerateS3URL('wpe-x86_64-release')])
        self.build.s3url = 'https://test-s3-url'
        steps_added = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: steps_added.extend(steps))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        env=dict(UPLOAD_URL='https://test-s3-url'),
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/upload-file-to-url', '--filename', 'WebKitBuild/release.zip'],
                        timeout=1860,
                        )
            .exit(255),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to upload WebKitBuild/release.zip to S3. Please inform an admin.')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertEqual(steps_added, [])

    def test_skipped(self):
        self.configureStep()
        self.expect_outcome(result=SKIPPED, state_string='Skipped upload to S3')
        with current_hostname('something-other-than-steps.EWS_BUILD_HOSTNAME'):
            return self.run_step()


class TestRunAPITests(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'api_test_results.json'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success_mac(self):
        self.setup_step(RunAPITests())
        self.setProperty('fullPlatform', 'mac-catalina')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --release --verbose --json-output={self.jsonFileName} --exit-after-n-failures 60 --skip-failing-tests --retry-failures 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''...
worker/0 TestWTF.WTF_Variant.OperatorAmpersand Passed
worker/0 TestWTF.WTF_Variant.Ref Passed
worker/0 TestWTF.WTF_Variant.RefPtr Passed
worker/0 TestWTF.WTF_Variant.RetainPtr Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingMakeVisitor Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingSwitchOn Passed
Ran 1888 tests of 1888 with 1888 successful
------------------------------
All tests successfully passed!
''')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='run-api-tests')
        return self.run_step()

    def test_success_no_failure_limits_does_not_retry(self):
        self.setup_step(RunAPITests())
        self.setProperty('fullPlatform', 'mac-catalina')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('github_labels', ['no-failure-limits'])

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --release --verbose --json-output={self.jsonFileName} 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='Ran 1888 tests of 1888 with 1888 successful\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='run-api-tests')
        return self.run_step()

    def test_success_ios_simulator(self):
        self.setup_step(RunAPITests())
        self.setProperty('fullPlatform', 'ios-simulator-11')
        self.setProperty('platform', 'ios')
        self.setProperty('configuration', 'debug')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --debug --verbose --json-output={self.jsonFileName} --ios-simulator --exit-after-n-failures 60 --skip-failing-tests --retry-failures 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''...
worker/0 TestWTF.WTF_Variant.OperatorAmpersand Passed
worker/0 TestWTF.WTF_Variant.Ref Passed
worker/0 TestWTF.WTF_Variant.RefPtr Passed
worker/0 TestWTF.WTF_Variant.RetainPtr Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingMakeVisitor Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingSwitchOn Passed
Ran 1888 tests of 1888 with 1888 successful
------------------------------
All tests successfully passed!
''')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='run-api-tests')
        return self.run_step()

    def test_success_gtk(self):
        self.setup_step(RunAPITests())
        self.setProperty('fullPlatform', 'gtk')
        self.setProperty('platform', 'gtk')
        self.setProperty('configuration', 'release')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-gtk-tests --release --json-output={self.jsonFileName} 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''...
**PASS** TransformationMatrix.Blend
**PASS** TransformationMatrix.Blend2
**PASS** TransformationMatrix.Blend4
**PASS** TransformationMatrix.Equality
**PASS** TransformationMatrix.Casting
**PASS** TransformationMatrix.MakeMapBetweenRects
**PASS** URLParserTextEncodingTest.QueryEncoding
**PASS** GStreamerTest.mappedBufferBasics
**PASS** GStreamerTest.mappedBufferReadSanity
**PASS** GStreamerTest.mappedBufferWriteSanity
**PASS** GStreamerTest.mappedBufferCachesSharedBuffers
**PASS** GStreamerTest.mappedBufferDoesNotAddExtraRefs

Ran 1316 tests of 1318 with 1316 successful
''')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='run-api-tests')
        return self.run_step()

    def test_success_wpe(self):
        self.setup_step(RunAPITests())
        self.setProperty('fullPlatform', 'wpe')
        self.setProperty('platform', 'wpe')
        self.setProperty('configuration', 'release')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-wpe-tests --release --json-output={self.jsonFileName} 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''...
**PASS** TransformationMatrix.Blend
**PASS** TransformationMatrix.Blend2
**PASS** TransformationMatrix.Blend4
**PASS** TransformationMatrix.Equality
**PASS** TransformationMatrix.Casting
**PASS** TransformationMatrix.MakeMapBetweenRects
**PASS** URLParserTextEncodingTest.QueryEncoding
**PASS** GStreamerTest.mappedBufferBasics
**PASS** GStreamerTest.mappedBufferReadSanity
**PASS** GStreamerTest.mappedBufferWriteSanity
**PASS** GStreamerTest.mappedBufferCachesSharedBuffers
**PASS** GStreamerTest.mappedBufferDoesNotAddExtraRefs

Ran 1316 tests of 1318 with 1316 successful
''')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='run-api-tests')
        return self.run_step()

    def test_one_failure(self):
        self.setup_step(RunAPITests())
        self.setProperty('fullPlatform', 'mac-catalina')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --debug --verbose --json-output={self.jsonFileName} --exit-after-n-failures 60 --skip-failing-tests --retry-failures 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''
worker/0 TestWTF.WTF_Variant.OperatorAmpersand Passed
worker/0 TestWTF.WTF_Variant.Ref Passed
worker/0 TestWTF.WTF_Variant.RefPtr Passed
worker/0 TestWTF.WTF_Variant.RetainPtr Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingMakeVisitor Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingSwitchOn Passed
worker/0 exiting
Ran 1888 tests of 1888 with 1887 successful
------------------------------
Test suite failed

Crashed

    TestWTF.WTF.StringConcatenate_Unsigned
        **FAIL** WTF.StringConcatenate_Unsigned

        Tools\\TestWebKitAPI\\Tests\\WTF\\StringConcatenate.cpp:84
        Value of: makeString('hello ', static_cast<unsigned short>(42) , ' world')
          Actual: hello 42 world
        Expected: 'hello * world'
        Which is: 74B00C9C

Testing completed, Exit status: 3
''')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='1 api test failed or timed out')
        return self.run_step()

    def test_multiple_failures_and_timeouts(self):
        self.setup_step(RunAPITests())
        self.setProperty('fullPlatform', 'mac-catalina')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --debug --verbose --json-output={self.jsonFileName} --exit-after-n-failures 60 --skip-failing-tests --retry-failures 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''...
worker/0 TestWTF.WTF_Variant.OperatorAmpersand Passed
worker/0 TestWTF.WTF_Variant.Ref Passed
worker/0 TestWTF.WTF_Variant.RefPtr Passed
worker/0 TestWTF.WTF_Variant.RetainPtr Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingMakeVisitor Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingSwitchOn Passed
worker/0 exiting
Ran 1888 tests of 1888 with 1884 successful
------------------------------
Test suite failed

Failed

    TestWTF.WTF.StringConcatenate_Unsigned
        **FAIL** WTF.StringConcatenate_Unsigned

        Tools\\TestWebKitAPI\\Tests\\WTF\\StringConcatenate.cpp:84
        Value of: makeString('hello ', static_cast<unsigned short>(42) , ' world')
          Actual: hello 42 world
        Expected: 'hello * world'
        Which is: 74B00C9C

    TestWTF.WTF_Expected.Unexpected
        **FAIL** WTF_Expected.Unexpected

        Tools\\TestWebKitAPI\\Tests\\WTF\\Expected.cpp:96
        Value of: s1
          Actual: oops
        Expected: s0
        Which is: oops

Timeout

    TestWTF.WTF_PoisonedUniquePtrForTriviallyDestructibleArrays.Assignment
    TestWTF.WTF_Lock.ContendedShortSection

Testing completed, Exit status: 3
''')
            .exit(4),
        )
        self.expect_outcome(result=FAILURE, state_string='4 api tests failed or timed out')
        return self.run_step()

    def test_unexpected_failure(self):
        self.setup_step(RunAPITests())
        self.setProperty('fullPlatform', 'mac-catalina')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --debug --verbose --json-output={self.jsonFileName} --exit-after-n-failures 60 --skip-failing-tests --retry-failures 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='Unexpected failure. Failed to run api tests.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='run-api-tests (failure)')
        return self.run_step()

    def test_no_failures_or_timeouts_with_disabled(self):
        self.setup_step(RunAPITests())
        self.setProperty('fullPlatform', 'mac-catalina')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --debug --verbose --json-output={self.jsonFileName} --exit-after-n-failures 60 --skip-failing-tests --retry-failures 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''...
worker/0 TestWTF.WTF_Variant.OperatorAmpersand Passed
worker/0 TestWTF.WTF_Variant.Ref Passed
worker/0 TestWTF.WTF_Variant.RefPtr Passed
worker/0 TestWTF.WTF_Variant.RetainPtr Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingMakeVisitor Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingSwitchOn Passed
worker/0 exiting
Ran 1881 tests of 1888 with 1881 successful
------------------------------
All tests successfully passed!
''')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='run-api-tests')
        return self.run_step()

    def test_expected_failures_only_not_blocking(self):
        self.setup_step(RunAPITests())
        self.setProperty('fullPlatform', 'mac-catalina')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --debug --verbose --json-output={self.jsonFileName} --exit-after-n-failures 60 --skip-failing-tests --retry-failures 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''...
worker/0 TestWTF.WTF_Variant.VisitorUsingSwitchOn Passed
worker/0 exiting
Ran 1888 tests of 1888 with 1882 successful (6 expected failures)
------------------------------
All tests passed! (6 expected failures)

Expected failures (not blocking):
    TestWebKitAPI.MediaSessionTest.MinimalCommands
    TestWebKitAPI.NowPlayingTest.VideoElementWithMutedAudio
    TestWebKitAPI.NowPlayingTest.VideoElementWithoutAudio
    TestWebKitAPI.NowPlayingTest.VideoElementWithoutAudioPlayWithUserGesture
    TestWebKitAPI.WKHTTPCookieStore.WebSocketCookiesFromRedirect
    TestWebKitAPI.WKHTTPCookieStore.WebSocketCookiesThroughRedirect
''')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='run-api-tests')
        return self.run_step()

    def test_unexpected_failures_counted_excluding_expected(self):
        self.setup_step(RunAPITests())
        self.setProperty('fullPlatform', 'mac-catalina')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --debug --verbose --json-output={self.jsonFileName} --exit-after-n-failures 60 --skip-failing-tests --retry-failures 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''...
worker/0 TestWTF.WTF_Variant.VisitorUsingSwitchOn Passed
worker/0 exiting
Ran 1888 tests of 1888 with 1880 successful (6 expected failures)
------------------------------
Test suite failed

** UNEXPECTED FAILURES **

    TestWTF.WTF.StringConcatenate_Unsigned
    TestWTF.WTF_Expected.Unexpected

Expected failures (not blocking):
    TestWebKitAPI.MediaSessionTest.MinimalCommands
''')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='2 api tests failed or timed out')
        return self.run_step()


class TestRunAPITestsWithoutChange(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'api_test_results.json'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success_mac(self):
        self.setup_step(RunAPITestsWithoutChange())
        self.setProperty('fullPlatform', 'mac-catalina')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('buildername', 'API-Tests-macOS-EWS')
        self.setProperty('buildnumber', '11525')
        self.setProperty('workername', 'ews155')
        self.setProperty('api_first_run_failures', ['suite.test1', 'suite.test2', 'suite.test3'])
        self.setProperty('api_second_run_failures', ['suite.test3', 'suite.test4', 'suite.test5'])

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --release --verbose --json-output={self.jsonFileName} --skip-failing-tests --retry-failures suite.test1 suite.test2 suite.test3 suite.test4 suite.test5 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''...
worker/0 TestWTF.WTF_Variant.OperatorAmpersand Passed
worker/0 TestWTF.WTF_Variant.Ref Passed
worker/0 TestWTF.WTF_Variant.RefPtr Passed
worker/0 TestWTF.WTF_Variant.RetainPtr Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingMakeVisitor Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingSwitchOn Passed
Ran 1888 tests of 1888 with 1888 successful
------------------------------
All tests successfully passed!
''')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='run-api-tests-without-change')
        return self.run_step()

    def test_special_characters_in_test_name(self):
        self.setup_step(RunAPITestsWithoutChange())
        self.setProperty('fullPlatform', 'mac-catalina')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('buildername', 'API-Tests-macOS-EWS')
        self.setProperty('buildnumber', '11525')
        self.setProperty('workername', 'ews155')
        self.setProperty('api_first_run_failures', ['suite.test1(foo:)', 'suite.test2'])
        self.setProperty('api_second_run_failures', ['suite.test1(foo:)', 'suite.test3'])

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --release --verbose --json-output={self.jsonFileName} --skip-failing-tests --retry-failures \'suite.test1(foo:)\' suite.test2 suite.test3 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''...
worker/0 TestWTF.WTF_Variant.OperatorAmpersand Passed
worker/0 TestWTF.WTF_Variant.Ref Passed
worker/0 TestWTF.WTF_Variant.RefPtr Passed
worker/0 TestWTF.WTF_Variant.RetainPtr Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingMakeVisitor Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingSwitchOn Passed
Ran 1888 tests of 1888 with 1888 successful
------------------------------
All tests successfully passed!
''')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='run-api-tests-without-change')
        return self.run_step()

    def test_one_failure(self):
        self.setup_step(RunAPITestsWithoutChange())
        self.setProperty('fullPlatform', 'mac-catalina')
        self.setProperty('platform', 'ios-simulator')
        self.setProperty('configuration', 'debug')
        self.setProperty('buildername', 'API-Tests-iOS-EWS')
        self.setProperty('buildnumber', '123')
        self.setProperty('workername', 'ews156')
        self.setProperty('api_first_run_failures', ['suite.test-one-failure1'])
        self.setProperty('api_second_run_failures', ['suite.test-one-failure2'])

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --debug --verbose --json-output={self.jsonFileName} --skip-failing-tests --retry-failures suite.test-one-failure1 suite.test-one-failure2 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''
worker/0 TestWTF.WTF_Variant.OperatorAmpersand Passed
worker/0 TestWTF.WTF_Variant.Ref Passed
worker/0 TestWTF.WTF_Variant.RefPtr Passed
worker/0 TestWTF.WTF_Variant.RetainPtr Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingMakeVisitor Passed
worker/0 TestWTF.WTF_Variant.VisitorUsingSwitchOn Passed
worker/0 exiting
Ran 1888 tests of 1888 with 1887 successful
------------------------------
Test suite failed

Crashed

    TestWTF.WTF.StringConcatenate_Unsigned
        **FAIL** WTF.StringConcatenate_Unsigned

        Tools\\TestWebKitAPI\\Tests\\WTF\\StringConcatenate.cpp:84
        Value of: makeString('hello ', static_cast<unsigned short>(42) , ' world')
          Actual: hello 42 world
        Expected: 'hello * world'
        Which is: 74B00C9C

Testing completed, Exit status: 3
''')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='1 api test failed or timed out')
        return self.run_step()

    def test_multiple_failures_gtk(self):
        self.setup_step(RunAPITestsWithoutChange())
        self.setProperty('fullPlatform', 'gtk')
        self.setProperty('platform', 'gtk')
        self.setProperty('configuration', 'debug')
        self.setProperty('buildername', 'API-Tests-GTK-EWS')
        self.setProperty('buildnumber', '13529')
        self.setProperty('workername', 'igalia-ews161')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-gtk-tests --debug --json-output={self.jsonFileName} 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''
**PASS** GStreamerTest.mappedBufferBasics
**PASS** GStreamerTest.mappedBufferReadSanity
**PASS** GStreamerTest.mappedBufferWriteSanity
**PASS** GStreamerTest.mappedBufferCachesSharedBuffers
**PASS** GStreamerTest.mappedBufferDoesNotAddExtraRefs

Unexpected failures (3)
    /TestWTF
        WTF_DateMath.calculateLocalTimeOffset
    /WebKit2Gtk/TestPrinting
        /webkit/WebKitPrintOperation/close-after-print
    /WebKit2Gtk/TestWebsiteData
        /webkit/WebKitWebsiteData/databases

Unexpected passes (1)
    /WebKit2Gtk/TestUIClient
        /webkit/WebKitWebView/usermedia-enumeratedevices-permission-check

Ran 1296 tests of 1298 with 1293 successful
''')
            .exit(3),
        )
        self.expect_outcome(result=FAILURE, state_string='3 api tests failed or timed out')
        return self.run_step()

    def test_multiple_failures_wpe(self):
        self.setup_step(RunAPITestsWithoutChange())
        self.setProperty('fullPlatform', 'wpe')
        self.setProperty('platform', 'wpe')
        self.setProperty('configuration', 'debug')
        self.setProperty('buildername', 'API-Tests-WPE-EWS')
        self.setProperty('buildnumber', '11529')
        self.setProperty('workername', 'igalia-ews241')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-wpe-tests --debug --json-output={self.jsonFileName} 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''
**PASS** GStreamerTest.mappedBufferBasics
**PASS** GStreamerTest.mappedBufferReadSanity
**PASS** GStreamerTest.mappedBufferWriteSanity
**PASS** GStreamerTest.mappedBufferCachesSharedBuffers
**PASS** GStreamerTest.mappedBufferDoesNotAddExtraRefs

Unexpected failures (3)
    /TestWTF
        WTF_DateMath.calculateLocalTimeOffset
    /WebKit2WPE/TestPrinting
        /webkit/WebKitPrintOperation/close-after-print
    /WebKit2WPE/TestWebsiteData
        /webkit/WebKitWebsiteData/databases

Unexpected passes (1)
    /WebKit2WPE/TestUIClient
        /webkit/WebKitWebView/usermedia-enumeratedevices-permission-check

Ran 1296 tests of 1298 with 1293 successful
''')
            .exit(3),
        )
        self.expect_outcome(result=FAILURE, state_string='3 api tests failed or timed out')
        return self.run_step()

    def test_glib_failures_run_whole_test_programs(self):
        self.setup_step(RunAPITestsWithoutChange())
        self.setProperty('fullPlatform', 'gtk')
        self.setProperty('platform', 'gtk')
        self.setProperty('configuration', 'release')
        self.setProperty('buildername', 'API-Tests-GTK-EWS')
        self.setProperty('buildnumber', '164882')
        self.setProperty('workername', 'igalia-ews162')
        self.setProperty('api_first_run_failures', ['TestWebsiteData:/webkit/WebKitWebsiteData/compression-dictionary', 'TestWTF.WTF_DateMath.calculateLocalTimeOffset'])
        self.setProperty('api_second_run_failures', ['TestWebsiteData:/webkit/WebKitWebsiteData/compression-dictionary', 'TestWebsiteData:/webkit/WebKitWebsiteData/sizes'])

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-gtk-tests --release --json-output={self.jsonFileName} TestWTF.WTF_DateMath.calculateLocalTimeOffset TestWebsiteData 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='Ran 12 tests of 12 with 12 successful\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='run-api-tests-without-change')
        return self.run_step()


class TestAnalyzeAPITestsResults(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(AnalyzeAPITestsResults())
        self.setProperty('api_clean_tree_run_failures', [])

    def test_new_failure_introduced_by_change(self):
        self.configureStep()
        self.setProperty('api_first_run_failures', ['suite.test1'])
        self.setProperty('api_second_run_failures', ['suite.test1'])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new API test failure: suite.test1 (failure)')
        return self.run_step()

    def test_pre_existing_failure_on_clean_tree(self):
        self.configureStep()
        self.setProperty('api_first_run_failures', ['suite.test1'])
        self.setProperty('api_second_run_failures', ['suite.test1'])
        self.setProperty('api_clean_tree_run_failures', ['suite.test1'])
        self.expect_outcome(result=SUCCESS, state_string='Passed API tests')
        return self.run_step()

    def test_flaky_failure(self):
        # test1 and test2 fail in different runs (never both), so they are flaky, not new failures.
        self.configureStep()
        self.setProperty('api_first_run_failures', ['suite.test1'])
        self.setProperty('api_second_run_failures', ['suite.test2'])
        self.expect_outcome(result=SUCCESS, state_string='Passed API tests')
        return self.run_step()

    def test_retry_when_both_runs_empty(self):
        # This step runs only after both runs failed, so empty failure lists mean the results could
        # not be parsed (an infrastructure issue), which should retry.
        self.configureStep()
        self.setProperty('api_first_run_failures', [])
        self.setProperty('api_second_run_failures', [])
        self.expect_outcome(result=RETRY, state_string='analyze-api-tests-results (retry)')
        return self.run_step()

    def test_retry_when_results_missing(self):
        # A missing first_run_failures/second_run_failures property means the run step produced no
        # parseable results, which is an infrastructure issue that should retry.
        self.configureStep()
        self.expect_outcome(result=RETRY, state_string='analyze-api-tests-results (retry)')
        return self.run_step()

    def test_retry_when_second_run_results_missing(self):
        self.configureStep()
        self.setProperty('api_first_run_failures', ['suite.test1'])
        self.expect_outcome(result=RETRY, state_string='analyze-api-tests-results (retry)')
        return self.run_step()

    def test_pre_existing_flaky_failure_not_blamed_on_author(self):
        # A pre-existing flaky failure fails in both runs but passes on the clean tree. It is stripped
        # from the *_filtered lists by results-db, so it must not be reported as a new failure.
        self.configureStep()
        self.setProperty('api_first_run_failures', ['suite.MultipleAccounts', 'suite.real_failure'])
        self.setProperty('api_second_run_failures', ['suite.MultipleAccounts', 'suite.real_failure'])
        self.setProperty('api_first_run_failures_filtered', ['suite.real_failure'])
        self.setProperty('api_second_run_failures_filtered', ['suite.real_failure'])
        self.setProperty('api_clean_tree_run_failures', ['suite.real_failure'])
        self.expect_outcome(result=SUCCESS, state_string='Passed API tests')
        return self.run_step()

    def test_new_failure_still_reported_with_filtered_lists(self):
        # A genuinely new failure remains in the *_filtered lists, so it must still be reported.
        self.configureStep()
        self.setProperty('api_first_run_failures', ['suite.MultipleAccounts', 'suite.real_failure'])
        self.setProperty('api_second_run_failures', ['suite.MultipleAccounts', 'suite.real_failure'])
        self.setProperty('api_first_run_failures_filtered', ['suite.real_failure'])
        self.setProperty('api_second_run_failures_filtered', ['suite.real_failure'])
        self.setProperty('api_clean_tree_run_failures', [])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new API test failure: suite.real_failure (failure)')
        return self.run_step()

    def test_all_failures_pre_existing_filtered_lists_empty(self):
        # If every failure was pre-existing, both *_filtered lists are empty and the build passes.
        self.configureStep()
        self.setProperty('api_first_run_failures', ['suite.MultipleAccounts'])
        self.setProperty('api_second_run_failures', ['suite.MultipleAccounts'])
        self.setProperty('api_first_run_failures_filtered', [])
        self.setProperty('api_second_run_failures_filtered', [])
        self.setProperty('api_clean_tree_run_failures', [])
        self.expect_outcome(result=SUCCESS, state_string='Passed API tests')
        return self.run_step()

    def test_falls_back_to_unfiltered_when_filtered_absent(self):
        # When the *_filtered properties are absent, behavior degrades to the unfiltered lists.
        self.configureStep()
        self.setProperty('api_first_run_failures', ['suite.test1'])
        self.setProperty('api_second_run_failures', ['suite.test1'])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new API test failure: suite.test1 (failure)')
        return self.run_step()

    def test_exceeded_limit_appends_note_to_message(self):
        self.configureStep()
        self.setProperty('api_first_run_failures', ['suite.test1'])
        self.setProperty('api_second_run_failures', ['suite.test1'])
        self.setProperty('api_first_run_exceeded_failure_limit', True)
        self.expect_outcome(result=FAILURE, state_string='Found 1 new API test failure (failure limit exceeded): suite.test1 (failure)')
        return self.run_step()

    def test_exceeded_limit_on_second_run_also_triggers_union_path(self):
        self.configureStep()
        self.setProperty('api_first_run_failures', ['suite.test1'])
        self.setProperty('api_second_run_failures', ['suite.test1'])
        self.setProperty('api_second_run_exceeded_failure_limit', True)
        self.expect_outcome(result=FAILURE, state_string='Found 1 new API test failure (failure limit exceeded): suite.test1 (failure)')
        return self.run_step()

    def test_exceeded_limit_disjoint_runs_still_reports_failures(self):
        # Without the cap-hit branch these disjoint failures would look flaky and pass.
        self.configureStep()
        self.setProperty('api_first_run_failures', ['suite.only_first'])
        self.setProperty('api_second_run_failures', ['suite.only_second'])
        self.setProperty('api_first_run_exceeded_failure_limit', True)
        self.expect_outcome(result=FAILURE)
        return self.run_step()

    def test_exceeded_limit_pre_existing_failures_still_filtered(self):
        self.configureStep()
        self.setProperty('api_first_run_failures', ['suite.pre_existing'])
        self.setProperty('api_second_run_failures', ['suite.pre_existing'])
        self.setProperty('api_clean_tree_run_failures', ['suite.pre_existing'])
        self.setProperty('api_first_run_exceeded_failure_limit', True)
        self.expect_outcome(result=SUCCESS, state_string='Passed API tests')
        return self.run_step()


def webdriver_results(*results):
    return json.dumps({'results': [
        {'test': test, 'status': status, 'message': None, 'subtests': [{'name': name, 'status': subtest_status, 'message': None} for name, subtest_status in subtests]}
        for test, status, subtests in results
    ]})


class WebDriverTestsMixin(BuildStepMixinAdditions):
    jsonFileName = 'webdriver_tests.json'
    STATUS = 'imported/w3c/webdriver/tests/bidi/session/status/status.py'
    NAVIGATE = 'imported/w3c/webdriver/tests/classic/navigate_to/navigate.py'

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configure_step(self, step):
        self.setup_step(step)
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')
        self.added_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: self.added_steps.extend(steps))

    def expect_run(self, tests='', json_output=None, exit_code=0):
        expectation = ExpectShell(
            workdir='wkdir',
            log_environ=False,
            command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-webdriver-tests --verbose --debug --json-output={self.jsonFileName}{tests} 2>&1 | Tools/Scripts/filter-test-logs webdriver'],
            logfiles={'json': self.jsonFileName},
            timeout=90 * 60,
            max_time=3 * 60 * 60,
            sigterm_time=30,
        )
        if json_output is not None:
            expectation = expectation.log('json', stdout=json_output)
        self.expectRemoteCommands(expectation.exit(exit_code))

    def added_step_names(self):
        return [type(step).__name__ for step in self.added_steps if type(step).__name__ not in ('GenerateS3URL', 'UploadFileToS3')]


class TestRunWebDriverTests(WebDriverTestsMixin, unittest.TestCase):
    @defer.inlineCallbacks
    def test_success(self):
        self.configure_step(RunWebDriverTests())
        self.expect_run(json_output=webdriver_results((self.STATUS, 'OK', [('test_status', 'PASS')])))
        self.expect_outcome(result=SUCCESS, state_string='Passed WebDriver tests')
        self.expect_property('webdriver_first_run_failures', [])
        self.expect_property('build_summary', 'Passed WebDriver tests')
        yield self.run_step()
        self.assertEqual(self.added_step_names(), [])

    def test_expected_results_are_not_failures(self):
        self.configure_step(RunWebDriverTests())
        self.expect_run(json_output=webdriver_results((self.STATUS, 'OK', [('test_one', 'XFAIL'), ('test_two', 'XPASS'), ('test_three', 'SKIP')])))
        self.expect_outcome(result=SUCCESS, state_string='Passed WebDriver tests')
        return self.run_step()

    @defer.inlineCallbacks
    def test_failures_are_run_again(self):
        self.configure_step(RunWebDriverTests())
        self.expect_run(json_output=webdriver_results(
            (self.STATUS, 'OK', [('test_status', 'FAIL'), ('test_other', 'PASS')]),
            (self.NAVIGATE, 'ERROR', []),
        ), exit_code=1)
        self.expect_outcome(result=FAILURE, state_string=f'2 WebDriver test failures: {self.STATUS}::test_status, {self.NAVIGATE}')
        self.expect_property('webdriver_first_run_failures', [f'{self.STATUS}::test_status', self.NAVIGATE])
        yield self.run_step()
        self.assertEqual(self.added_step_names(), ['ValidateChange', 'KillOldProcesses', 'ReRunWebDriverTests'])

    def test_failures_found_when_the_exit_code_wraps(self):
        self.configure_step(RunWebDriverTests())
        self.expect_run(json_output=webdriver_results((self.STATUS, 'OK', [('test_status', 'TIMEOUT')])), exit_code=0)
        self.expect_outcome(result=FAILURE, state_string=f'1 WebDriver test failure: {self.STATUS}::test_status')
        return self.run_step()

    @defer.inlineCallbacks
    def test_no_results(self):
        self.configure_step(RunWebDriverTests())
        self.expect_run(exit_code=1)
        self.expect_outcome(result=FAILURE, state_string='run-webdriver-tests produced no results')
        self.expect_property('build_summary', 'run-webdriver-tests produced no results')
        yield self.run_step()
        self.assertEqual(self.added_step_names(), [])

    @defer.inlineCallbacks
    def test_error_without_failures(self):
        self.configure_step(RunWebDriverTests())
        self.expect_run(json_output=webdriver_results((self.STATUS, 'OK', [('test_status', 'PASS')])), exit_code=1)
        self.expect_outcome(result=FAILURE, state_string='run-webdriver-tests failed without reporting a test failure')
        self.expect_property('build_summary', 'run-webdriver-tests failed without reporting a test failure')
        yield self.run_step()
        self.assertEqual(self.added_step_names(), [])


class TestReRunWebDriverTests(WebDriverTestsMixin, unittest.TestCase):
    def configure_rerun(self):
        self.configure_step(ReRunWebDriverTests())
        self.setProperty('webdriver_first_run_failures', [f'{self.STATUS}::test_one', f'{self.STATUS}::test_two', f'{self.NAVIGATE}::test_basic'])

    @defer.inlineCallbacks
    def test_flaky_failures_pass(self):
        self.configure_rerun()
        self.expect_run(tests=f' {self.STATUS} {self.NAVIGATE}', json_output=webdriver_results((self.STATUS, 'OK', [('test_one', 'PASS')])))
        self.expect_outcome(result=SUCCESS, state_string=f'Found flaky tests: {self.STATUS}::test_one, {self.STATUS}::test_two, {self.NAVIGATE}::test_basic')
        self.expect_property('force_build_success', True)
        yield self.run_step()
        self.assertEqual(self.added_step_names(), [])

    @defer.inlineCallbacks
    def test_repeated_failures_run_without_change(self):
        self.configure_rerun()
        self.setProperty('rebuild_without_change_on_builder', True)
        self.expect_run(tests=f' {self.STATUS} {self.NAVIGATE}', json_output=webdriver_results((self.STATUS, 'OK', [('test_one', 'FAIL')])), exit_code=1)
        self.expect_outcome(result=FAILURE, state_string=f'1 WebDriver test failure: {self.STATUS}::test_one')
        yield self.run_step()
        self.assertEqual(self.added_step_names(), [
            'RevertAppliedChanges', 'CleanWorkingDirectory', 'ValidateChange', 'DownloadBuiltProduct', 'ExtractBuiltProduct',
            'ValidateChange', 'KillOldProcesses', 'RunWebDriverTestsWithoutChange', 'AnalyzeWebDriverTestsResults',
        ])

    @defer.inlineCallbacks
    def test_repeated_failures_compile_without_change(self):
        self.configure_rerun()
        self.expect_run(tests=f' {self.STATUS} {self.NAVIGATE}', json_output=webdriver_results((self.STATUS, 'OK', [('test_one', 'FAIL')])), exit_code=1)
        self.expect_outcome(result=FAILURE, state_string=f'1 WebDriver test failure: {self.STATUS}::test_one')
        yield self.run_step()
        self.assertIn('CompileWebKitWithoutChange', self.added_step_names())
        self.assertNotIn('DownloadBuiltProduct', self.added_step_names())


class TestRunWebDriverTestsWithoutChange(WebDriverTestsMixin, unittest.TestCase):
    @defer.inlineCallbacks
    def test_runs_files_failing_in_both_runs(self):
        self.configure_step(RunWebDriverTestsWithoutChange())
        self.setProperty('webdriver_first_run_failures', [f'{self.STATUS}::test_one', f'{self.NAVIGATE}::test_basic'])
        self.setProperty('webdriver_second_run_failures', [f'{self.STATUS}::test_one'])
        self.expect_run(tests=f' {self.STATUS}', json_output=webdriver_results((self.STATUS, 'OK', [('test_one', 'FAIL')])), exit_code=1)
        self.expect_outcome(result=FAILURE, state_string=f'1 WebDriver test failure: {self.STATUS}::test_one')
        self.expect_property('webdriver_clean_tree_run_failures', [f'{self.STATUS}::test_one'])
        yield self.run_step()
        self.assertEqual(self.added_step_names(), [])


class TestAnalyzeWebDriverTestsResults(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configure_step(self, clean_tree_failures):
        self.setup_step(AnalyzeWebDriverTestsResults())
        self.setProperty('webdriver_first_run_failures', ['a.py::test_one', 'b.py::test_two', 'c.py::test_flaky'])
        self.setProperty('webdriver_second_run_failures', ['a.py::test_one', 'b.py::test_two'])
        if clean_tree_failures is not None:
            self.setProperty('webdriver_clean_tree_run_failures', clean_tree_failures)

    def test_new_failure(self):
        self.configure_step(['b.py::test_two'])
        self.expect_outcome(result=FAILURE, state_string='Found 1 new WebDriver test failure: a.py::test_one')
        self.expect_property('build_summary', 'Found 1 new WebDriver test failure: a.py::test_one')
        return self.run_step()

    def test_no_results_without_change(self):
        self.configure_step(None)
        self.expect_outcome(result=FAILURE, state_string='Unable to run the WebDriver tests without the change')
        return self.run_step()

    def test_only_pre_existing_failures(self):
        self.configure_step(['a.py::test_one', 'b.py::test_two'])
        self.expect_outcome(result=SUCCESS, state_string='Passed WebDriver tests; ignored pre-existing failures: a.py::test_one, b.py::test_two')
        self.expect_property('force_build_success', True)
        return self.run_step()


class TestFilterAPITestFailuresUsingResultsDB(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def _configure(self, pre_existing):
        # pre_existing: set of test names results-db considers pre-existing failures.
        self.setup_step(RunAPITests())
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)

        def fake_is_pre_existing(cls, test, **kwargs):
            return defer.succeed({
                'is_existing_failure': test in pre_existing,
                'pass_rate': 0 if test in pre_existing else 100,
                'raw_data': {},
                'logs': '',
                'request_failed': False,
            })

        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(fake_is_pre_existing))
        self.patch(ResultsDatabase, 'has_commit', classmethod(lambda cls, commit=None: defer.succeed(False)))
        return step

    @defer.inlineCallbacks
    def _check_order(self, failing_tests, pre_existing):
        step = self._configure(pre_existing)
        yield step.filter_api_test_failures_using_results_db(failing_tests)
        self.assertEqual(step.failing_tests_filtered, ['suite.real_failure'])
        self.assertEqual(sorted(step.pre_existing_failures_in_results_db), ['suite.AlsoFlaky', 'suite.MultipleAccounts'])

    def test_pre_existing_after_real_failure_still_stripped(self):
        # Regression guard: a pre-existing failure listed after a non-pre-existing one must still be
        # filtered out (previously an early-break would stop at the first non-pre-existing test).
        return self._check_order(
            ['suite.real_failure', 'suite.MultipleAccounts', 'suite.AlsoFlaky'],
            {'suite.MultipleAccounts', 'suite.AlsoFlaky'},
        )

    def test_pre_existing_before_real_failure_stripped(self):
        return self._check_order(
            ['suite.MultipleAccounts', 'suite.real_failure', 'suite.AlsoFlaky'],
            {'suite.MultipleAccounts', 'suite.AlsoFlaky'},
        )

    def test_pre_existing_interleaved_with_real_failure_stripped(self):
        return self._check_order(
            ['suite.AlsoFlaky', 'suite.MultipleAccounts', 'suite.real_failure'],
            {'suite.MultipleAccounts', 'suite.AlsoFlaky'},
        )

    @defer.inlineCallbacks
    def test_the_ignore_message_names_the_pre_existing_failures(self) -> Generator[Any, Any, None]:
        # The step used to hand-build this sentence in the singular; the shared helper pluralizes
        # "failures".
        step = self._configure({'suite.MultipleAccounts'})

        yield step.filter_api_test_failures_using_results_db(['suite.MultipleAccounts'])

        self.assertEqual(
            step.results_db_ignore_message(),
            'Ignored pre-existing failures: suite.MultipleAccounts',
        )

    @defer.inlineCallbacks
    def test_gtk_platform_is_translated_to_uppercase_for_results_db(self):
        configurations = []

        def fake_is_pre_existing(cls, test, configuration=None, **kwargs):
            configurations.append(configuration)
            return defer.succeed({
                'is_existing_failure': False, 'pass_rate': 100, 'raw_data': {}, 'logs': '', 'request_failed': False,
            })

        self.setup_step(RunAPITests())
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        self.setProperty('platform', 'gtk')
        self.setProperty('configuration', 'release')
        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(fake_is_pre_existing))
        self.patch(ResultsDatabase, 'has_commit', classmethod(lambda cls, commit=None: defer.succeed(False)))

        yield step.filter_api_test_failures_using_results_db(['suite.real_failure'])
        self.assertEqual(configurations, [dict(platform='GTK', style='release')])

    @defer.inlineCallbacks
    def test_caps_number_of_results_db_queries(self):
        # Only the first MAX_FAILURES_TO_CHECK_RESULTS_DB failures are checked against results-db.
        queried = []

        def fake_is_pre_existing(cls, test, **kwargs):
            queried.append(test)
            return defer.succeed({
                'is_existing_failure': True, 'pass_rate': 0, 'raw_data': {}, 'logs': '', 'request_failed': False,
            })

        self.setup_step(RunAPITests())
        step = self.get_nth_step(0)
        step._addToLog = lambda logName, message: defer.succeed(None)
        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(fake_is_pre_existing))
        self.patch(ResultsDatabase, 'has_commit', classmethod(lambda cls, commit=None: defer.succeed(False)))

        cap = RunAPITests.MAX_FAILURES_TO_CHECK_RESULTS_DB
        failing_tests = [f'suite.test{i}' for i in range(cap + 10)]
        yield step.filter_api_test_failures_using_results_db(failing_tests)
        self.assertEqual(len(queried), cap)


class TestRunAPITestsParallelSafety(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'api_test_results.json'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_skipped_no_modified_tests(self):
        self.setup_step(RunAPITestsParallelSafety())
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')
        self.expect_outcome(result=SKIPPED, state_string='No API tests to check for parallel safety')
        return self.run_step()

    def test_success_mac(self):
        self.setup_step(RunAPITestsParallelSafety())
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')
        self.setProperty('modified_api_tests', ['TestWebKitAPI.TestName'])

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --debug --verbose --json-output={self.jsonFileName} --skip-failing-tests --skip-blocklisted --test-parallel-safety TestWebKitAPI.TestName 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''
worker/0 TestWebKitAPI.TestName Passed
Ran 1 tests of 1 with 1 successful
------------------------------
All tests successfully passed!
''')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed parallel safety for 1 test(s)')
        return self.run_step()

    def test_success_ios_simulator(self):
        self.setup_step(RunAPITestsParallelSafety())
        self.setProperty('fullPlatform', 'ios-simulator-17')
        self.setProperty('platform', 'ios')
        self.setProperty('configuration', 'debug')
        self.setProperty('modified_api_tests', ['TestWebKitAPI.TestName'])

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --debug --verbose --json-output={self.jsonFileName} --skip-failing-tests --ios-simulator --skip-blocklisted --test-parallel-safety TestWebKitAPI.TestName 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''
worker/0 TestWebKitAPI.TestName Passed
Ran 1 tests of 1 with 1 successful
------------------------------
All tests successfully passed!
''')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed parallel safety for 1 test(s)')
        return self.run_step()

    def test_one_failure(self):
        self.setup_step(RunAPITestsParallelSafety())
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_api_tests', ['TestWebKitAPI.TestName'])

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --release --verbose --json-output={self.jsonFileName} --skip-failing-tests --skip-blocklisted --test-parallel-safety TestWebKitAPI.TestName 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''
worker/0 TestWebKitAPI.TestName Failed
Ran 1 tests of 1 with 0 successful
------------------------------
Test suite failed

Failed

    TestWebKitAPI.TestName
        **FAIL** TestName

Testing completed, Exit status: 3
''')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='1 parallel safety test failed')
        return self.run_step()

    def test_multiple_tests(self):
        self.setup_step(RunAPITestsParallelSafety())
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')
        self.setProperty('modified_api_tests', ['TestWebKitAPI.Test1', 'TestWebKitAPI.Test2'])

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-api-tests --timestamps --no-build --debug --verbose --json-output={self.jsonFileName} --skip-failing-tests --skip-blocklisted --test-parallel-safety TestWebKitAPI.Test1 --test-parallel-safety TestWebKitAPI.Test2 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60
                        )
            .log('stdio', stdout='''
worker/0 TestWebKitAPI.Test1 Passed
worker/0 TestWebKitAPI.Test2 Passed
Ran 2 tests of 2 with 2 successful
------------------------------
All tests successfully passed!
''')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed parallel safety for 2 test(s)')
        return self.run_step()


class TestAPITestParallelSafetyScheduling(BuildStepMixinAdditions, unittest.TestCase):
    PARALLEL_SAFETY = TestReRunAPITestsExcusesKnownFlakes.PARALLEL_SAFETY
    COMMAND = ['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-api-tests --timestamps --no-build --release --verbose --json-output=api_test_results.json --exit-after-n-failures 60 --skip-failing-tests --retry-failures 2>&1 | Tools/Scripts/filter-test-logs api']

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configure(self, step, platform='mac'):
        self.setup_step(step)
        self.setProperty('fullPlatform', 'mac-sonoma' if platform == 'mac' else platform)
        self.setProperty('platform', platform)
        self.setProperty('configuration', 'release')
        self.steps_added = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: self.steps_added.extend(steps))
        return self.get_nth_step(0)

    def test_the_first_run_schedules_parallel_safety(self):
        step = self.configure(RunAPITests())
        step.add_parallel_safety_steps()
        self.assertEqual(step.steps_to_add, self.PARALLEL_SAFETY)

    def test_the_re_run_schedules_parallel_safety(self):
        step = self.configure(ReRunAPITests())
        step.add_parallel_safety_steps()
        self.assertEqual(step.steps_to_add, self.PARALLEL_SAFETY)

    def test_the_run_without_the_change_does_not_schedule_parallel_safety(self):
        step = self.configure(RunAPITestsWithoutChange())
        step.add_parallel_safety_steps()
        self.assertEqual(step.steps_to_add, [])

    def test_the_parallel_safety_run_does_not_schedule_itself(self):
        step = self.configure(RunAPITestsParallelSafety())
        step.add_parallel_safety_steps()
        self.assertEqual(step.steps_to_add, [])

    def test_unsupported_platforms_do_not_schedule_parallel_safety(self):
        step = self.configure(RunAPITests(), platform='gtk')
        step.add_parallel_safety_steps()
        self.assertEqual(step.steps_to_add, [])

    @defer.inlineCallbacks
    def test_a_passing_first_run_schedules_parallel_safety(self):
        self.configure(RunAPITests())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=self.COMMAND, logfiles={'json': 'api_test_results.json'}, timeout=20 * 60)
            .log('stdio', stdout='worker/0 TestWebKitAPI.Suite.Passes Passed\nRan 1 tests of 1 with 1 successful\n------------------------------\nAll tests successfully passed!\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='run-api-tests')
        yield self.run_step()
        self.assertEqual(self.steps_added[-3:], self.PARALLEL_SAFETY)

    @defer.inlineCallbacks
    def test_a_first_run_with_only_pre_existing_failures_schedules_parallel_safety(self):
        step = self.configure(RunAPITests())

        def filter_failures(failing_tests):
            step.failing_tests_filtered = []
            step.pre_existing_failures_in_results_db = list(failing_tests)
            return defer.succeed(None)
        step.filter_api_test_failures_using_results_db = filter_failures

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, command=self.COMMAND, logfiles={'json': 'api_test_results.json'}, timeout=20 * 60)
            .log('stdio', stdout='worker/0 TestWebKitAPI.Suite.PreExisting Failed\nRan 1 tests of 1 with 0 successful\n------------------------------\nTest suite failed\n')
            .log('json', stdout='{"Failed": [{"name": "TestWebKitAPI.Suite.PreExisting"}]}')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='1 api test failed or timed out')
        yield self.run_step()
        self.assertEqual(self.build.results, SUCCESS)
        self.assertEqual(self.steps_added[-3:], self.PARALLEL_SAFETY)


class TestRunAPITestsParallelSafetyFailureSummary(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    @defer.inlineCallbacks
    def test_a_failure_fails_the_build_after_the_api_test_runs_passed(self):
        self.setup_step(RunAPITestsParallelSafety())
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_api_tests', ['TestWebKitAPI.Suite.Unsafe'])
        self.setProperty('build_summary', 'Passed API tests')
        self.setProperty('force_build_success', True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-api-tests --timestamps --no-build --release --verbose --json-output=api_test_results.json --skip-failing-tests --skip-blocklisted --test-parallel-safety TestWebKitAPI.Suite.Unsafe 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': 'api_test_results.json'}, timeout=20 * 60)
            .log('stdio', stdout='worker/0 TestWebKitAPI.Suite.Unsafe Failed\nRan 1 tests of 1 with 0 successful\n------------------------------\nTest suite failed\n')
            .log('json', stdout='{"Failed": [{"name": "TestWebKitAPI.Suite.Unsafe"}]}')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='1 parallel safety test failed')
        yield self.run_step()
        self.assertEqual(self.getProperty('build_summary'), 'Found 1 API test that failed when run in parallel: TestWebKitAPI.Suite.Unsafe. Fix it or add it to Tools/Scripts/webkitpy/api_tests/blocklist.txt')
        self.assertEqual(self.getProperty('force_build_success'), False)
        self.assertEqual(self.build.results, FAILURE)

    @defer.inlineCallbacks
    def test_a_background_failure_warns_without_failing_the_build(self):
        self.setup_step(RunAPITestsParallelSafety())
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_api_tests', ['TestWebKitAPI.Suite.Checked'])
        self.setProperty('build_summary', 'Passed API tests')
        self.setProperty('force_build_success', True)
        self.build.results = SUCCESS
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-api-tests --timestamps --no-build --release --verbose --json-output=api_test_results.json --skip-failing-tests --skip-blocklisted --test-parallel-safety TestWebKitAPI.Suite.Checked 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': 'api_test_results.json'}, timeout=20 * 60)
            .log('stdio', stdout='worker/0 TestWebKitAPI.Suite.Checked Passed\nworker/1 TestWebKitAPI.Other.Background Failed\nRan 2 tests of 2 with 1 successful\n------------------------------\nTest suite failed\n')
            .log('json', stdout='{"Failed": [{"name": "TestWebKitAPI.Other.Background"}]}')
            .exit(1),
        )
        self.expect_outcome(result=WARNINGS, state_string='Passed parallel safety for 1 test(s), ignored 1 background failure(s)')
        yield self.run_step()
        self.assertEqual(self.get_nth_step(0).logs['background-failures'].stdout, 'Ignoring 1 failure(s) in tests that only ran as background load: TestWebKitAPI.Other.Background\n')
        self.assertEqual(self.getProperty('build_summary'), 'Passed API tests')
        self.assertEqual(self.getProperty('force_build_success'), True)
        self.assertEqual(self.build.results, SUCCESS)

    @defer.inlineCallbacks
    def test_only_the_checked_test_is_blamed_when_background_tests_also_fail(self):
        self.setup_step(RunAPITestsParallelSafety())
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_api_tests', ['TestWebKitAPI.Suite.Unsafe'])
        self.setProperty('build_summary', 'Passed API tests')
        self.setProperty('force_build_success', True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-api-tests --timestamps --no-build --release --verbose --json-output=api_test_results.json --skip-failing-tests --skip-blocklisted --test-parallel-safety TestWebKitAPI.Suite.Unsafe 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': 'api_test_results.json'}, timeout=20 * 60)
            .log('stdio', stdout='worker/0 TestWebKitAPI.Suite.Unsafe Failed\nworker/1 TestWebKitAPI.Other.Background Failed\nworker/2 TestWebKitAPI.Other.Crashes Crashed\nRan 3 tests of 3 with 0 successful\n------------------------------\nTest suite failed\n')
            .log('json', stdout='{"Failed": [{"name": "TestWebKitAPI.Suite.Unsafe"}, {"name": "TestWebKitAPI.Other.Background"}], "Crashed": [{"name": "TestWebKitAPI.Other.Crashes"}]}')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='1 parallel safety test failed')
        yield self.run_step()
        self.assertEqual(self.get_nth_step(0).logs['background-failures'].stdout, 'Ignoring 2 failure(s) in tests that only ran as background load: TestWebKitAPI.Other.Background, TestWebKitAPI.Other.Crashes\n')
        self.assertEqual(self.getProperty('build_summary'), 'Found 1 API test that failed when run in parallel: TestWebKitAPI.Suite.Unsafe. Fix it or add it to Tools/Scripts/webkitpy/api_tests/blocklist.txt')
        self.assertEqual(self.getProperty('force_build_success'), False)
        self.assertEqual(self.build.results, FAILURE)

    def test_the_run_uses_the_queue_s_arguments(self):
        self.setup_step(RunAPITestsParallelSafety())
        self.setProperty('fullPlatform', 'ios-simulator-27')
        self.setProperty('platform', 'ios')
        self.setProperty('configuration', 'release')
        self.setProperty('additionalArguments', ['--child-processes=5'])
        self.setProperty('modified_api_tests', ['TestWebKitAPI.Suite.Test'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-api-tests --timestamps --no-build --release --verbose --json-output=api_test_results.json --skip-failing-tests --ios-simulator --child-processes=5 --skip-blocklisted --test-parallel-safety TestWebKitAPI.Suite.Test 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': 'api_test_results.json'}, timeout=20 * 60)
            .log('stdio', stdout='worker/0 TestWebKitAPI.Suite.Test Passed\nRan 1 tests of 1 with 1 successful\n------------------------------\nAll tests successfully passed!\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed parallel safety for 1 test(s)')
        return self.run_step()

    def test_swift_test_names_are_quoted_for_the_shell(self):
        self.setup_step(RunAPITestsParallelSafety())
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_api_tests', ['TestWebKitAPI.ExampleTests/basicTest()'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "python3 Tools/Scripts/run-api-tests --timestamps --no-build --release --verbose --json-output=api_test_results.json --skip-failing-tests --skip-blocklisted --test-parallel-safety 'TestWebKitAPI.ExampleTests/basicTest()' 2>&1 | Tools/Scripts/filter-test-logs api"],
                        logfiles={'json': 'api_test_results.json'}, timeout=20 * 60)
            .log('stdio', stdout='worker/0 TestWebKitAPI.ExampleTests/basicTest() Passed\nRan 1 tests of 1 with 1 successful\n------------------------------\nAll tests successfully passed!\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Passed parallel safety for 1 test(s)')
        return self.run_step()

    @defer.inlineCallbacks
    def test_a_run_without_parsed_failures_leaves_the_summary_alone(self):
        self.setup_step(RunAPITestsParallelSafety())
        self.setProperty('fullPlatform', 'mac-sonoma')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_api_tests', ['TestWebKitAPI.Suite.Test'])
        self.setProperty('build_summary', 'Passed API tests')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'python3 Tools/Scripts/run-api-tests --timestamps --no-build --release --verbose --json-output=api_test_results.json --skip-failing-tests --skip-blocklisted --test-parallel-safety TestWebKitAPI.Suite.Test 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': 'api_test_results.json'}, timeout=20 * 60)
            .log('stdio', stdout='Traceback (most recent call last):\n')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='run-api-tests-parallel-safety (failure)')
        yield self.run_step()
        self.assertEqual(self.getProperty('build_summary'), 'Passed API tests')


class TestFindModifiedAPITestsParsing(unittest.TestCase):
    CPP = '''#include "config.h"

TEST(WTF_Vector, Basic)
{
    EXPECT_TRUE(true);
}

TEST_F(SuiteFixture,
    MultiLine)
{
}
'''
    SWIFT = '''struct ExampleTests {
    @Test
    func first() {
        let html = """
            class Decoy extends HTMLElement {}
            """
    }

    @Test(.enabled(if: true)) func second(value: Int) {
    }
}
'''

    def test_cpp_test_spans(self):
        self.assertEqual(FindModifiedAPITests._test_spans_from_content(self.CPP), [('WTF_Vector', 'Basic', 3, 7), ('SuiteFixture', 'MultiLine', 8, 11)])

    def test_swift_test_spans_ignore_string_literals(self):
        self.assertEqual(FindModifiedAPITests._test_spans_from_content(self.SWIFT, swift=True), [('ExampleTests', 'first', 2, 8), ('ExampleTests', 'second', 9, 11)])

    def test_changed_line_ranges(self):
        self.assertEqual(FindModifiedAPITests._changed_line_ranges('@@ -3,0 +4,2 @@\n+a\n+b\n@@ -10 +12 @@\n-c\n+d\n@@ -5,2 +4,0 @@\n'), [(4, 5), (12, 12), (4, 4)])

    def test_binary_for_test_path(self):
        self.assertEqual(FindModifiedAPITests._get_binary_for_test_path('Tools/TestWebKitAPI/Tests/IPC/ArgumentCoderTests.cpp'), 'TestIPC')
        self.assertEqual(FindModifiedAPITests._get_binary_for_test_path('Tools/TestWebKitAPI/Tests/WebGPU/UncapturedErrorCallbackTests.cpp'), 'TestWGSL')
        self.assertEqual(FindModifiedAPITests._get_binary_for_test_path('Tools/TestWebKitAPI/Tests/WTF/Vector.cpp'), 'TestWTF')
        self.assertEqual(FindModifiedAPITests._get_binary_for_test_path('Tools/TestWebKitAPI/Tests/WebKit/WKWebView/PasteHTML.mm'), 'TestWebKitAPI')

    def test_touched_cpp_tests_come_first(self):
        tests = FindModifiedAPITests._tests_in_file('Tools/TestWebKitAPI/Tests/WTF/Vector.cpp', self.CPP, '@@ -9 +9 @@\n')
        self.assertEqual(tests, [
            {'file': 'Tools/TestWebKitAPI/Tests/WTF/Vector.cpp', 'test': 'TestWTF.SuiteFixture.MultiLine', 'touched': True},
            {'file': 'Tools/TestWebKitAPI/Tests/WTF/Vector.cpp', 'test': 'TestWTF.WTF_Vector.Basic', 'touched': False},
        ])

    def test_swift_tests_name_their_suite_and_function(self):
        tests = FindModifiedAPITests._tests_in_file('Tools/TestWebKitAPI/Tests/WebKit/ExampleTests.swift', self.SWIFT, '@@ -0,0 +9,3 @@\n')
        self.assertEqual(tests[0], {'file': 'Tools/TestWebKitAPI/Tests/WebKit/ExampleTests.swift', 'test': 'TestWebKitAPI.ExampleTests/second()', 'touched': True, 'swift': ['ExampleTests', 'second']})
        self.assertFalse(tests[1]['touched'])


class TestFilterAPITestsForPlatformSelection(BuildStepMixinAdditions, unittest.TestCase):
    AVAILABLE = ['TestWTF.WTF_Vector.Basic', 'TestWebKitAPI.URLExtras.Basic', 'TestWebKitAPI.ExampleTests/second(value:)', 'TestWebKitAPI.Outer/ExampleTests/first()']

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_the_binary_comes_from_the_available_tests(self):
        index = FilterAPITestsForPlatform.index_available_tests(self.AVAILABLE)
        self.assertEqual(FilterAPITestsForPlatform.available_test_names({'test': 'TestWebKitAPI.WTF_Vector.Basic'}, index), ['TestWTF.WTF_Vector.Basic'])
        self.assertEqual(FilterAPITestsForPlatform.available_test_names({'test': 'TestWTF.URLExtras.Basic'}, index), ['TestWebKitAPI.URLExtras.Basic'])
        self.assertEqual(FilterAPITestsForPlatform.available_test_names({'test': 'TestWebKitAPI.Missing.Test'}, index), [])

    def test_swift_tests_match_their_suite_and_function(self):
        index = FilterAPITestsForPlatform.index_available_tests(self.AVAILABLE)
        self.assertEqual(FilterAPITestsForPlatform.available_test_names({'test': 'TestWebKitAPI.ExampleTests/second()', 'swift': ['ExampleTests', 'second']}, index), ['TestWebKitAPI.ExampleTests/second(value:)'])
        self.assertEqual(FilterAPITestsForPlatform.available_test_names({'test': 'TestWebKitAPI.ExampleTests/first()', 'swift': ['ExampleTests', 'first']}, index), ['TestWebKitAPI.Outer/ExampleTests/first()'])
        self.assertEqual(FilterAPITestsForPlatform.available_test_names({'test': 'TestWebKitAPI.OtherTests/first()', 'swift': ['OtherTests', 'first']}, index), [])

    def test_round_robin(self):
        tests_by_file = {'a.mm': ['A1', 'A2', 'A3'], 'b.mm': ['B1']}
        self.assertEqual(FilterAPITestsForPlatform.round_robin(tests_by_file, 3, set()), ['A1', 'B1', 'A2'])
        self.assertEqual(FilterAPITestsForPlatform.round_robin(tests_by_file, 3, {'A1'}), ['B1', 'A2', 'A3'])

    def test_the_change_s_own_tests_are_selected_first(self):
        self.setup_step(FilterAPITestsForPlatform())
        self.setProperty('platform', 'ios')
        self.setProperty('fullPlatform', 'ios-simulator-27')
        self.setProperty('configuration', 'release')
        self.setProperty('modified_api_tests', [
            {'file': 'Tools/TestWebKitAPI/Tests/WebKit/A.mm', 'test': 'TestWebKitAPI.Suite.A1', 'touched': False},
            {'file': 'Tools/TestWebKitAPI/Tests/WebKit/A.mm', 'test': 'TestWebKitAPI.Suite.A2', 'touched': False},
            {'file': 'Tools/TestWebKitAPI/Tests/WTF/B.cpp', 'test': 'TestWebKitAPI.WTF_Suite.B1', 'touched': True},
        ])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, timeout=120, command=['python3', 'Tools/Scripts/run-api-tests', '--dump', '--skip-blocklisted', '--release', '--ios-simulator'])
            .log('stdio', stdout='TestWebKitAPI.Suite.A1\nTestWebKitAPI.Suite.A2\nTestWTF.WTF_Suite.B1\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='2 test(s) available on platform')
        self.expect_property('modified_api_tests', ['TestWTF.WTF_Suite.B1', 'TestWebKitAPI.Suite.A1'])
        return self.run_step()

    def test_ios_checks_one_test_per_simulator_but_one(self):
        self.setup_step(FilterAPITestsForPlatform())
        self.setProperty('platform', 'ios')
        self.setProperty('fullPlatform', 'ios-simulator-27')
        self.setProperty('configuration', 'release')
        self.setProperty('additionalArguments', ['--child-processes=5'])
        self.setProperty('modified_api_tests', [{'file': 'Tools/TestWebKitAPI/Tests/WebKit/A.mm', 'test': f'TestWebKitAPI.Suite.A{index}', 'touched': True} for index in range(6)])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir', log_environ=False, timeout=120, command=['python3', 'Tools/Scripts/run-api-tests', '--dump', '--skip-blocklisted', '--release', '--ios-simulator'])
            .log('stdio', stdout=''.join(f'TestWebKitAPI.Suite.A{index}\n' for index in range(6)))
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='4 test(s) available on platform')
        self.expect_property('modified_api_tests', [f'TestWebKitAPI.Suite.A{index}' for index in range(4)])
        return self.run_step()

    def test_child_processes(self):
        self.assertEqual(FilterAPITestsForPlatform.child_processes(['--child-processes=5']), 5)
        self.assertEqual(FilterAPITestsForPlatform.child_processes(None), FilterAPITestsForPlatform.DEFAULT_IOS_SIMULATORS)


class TestFindChangedAPITests(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self, stdout, exit_code=0):
        self.setup_step(FindChangedAPITests())
        self.setProperty('platform', 'gtk')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/run-gtk-tests', '--release', '--changed-since', 'remotes/origin/main', '-l'],
                        timeout=5 * 60,
                        )
            .log('stdio', stdout=stdout)
            .exit(exit_code),
        )

    def test_changed_tests(self):
        self.configureStep('''Tests changed since remotes/origin/main:
    TestLoaderClient (Tools/TestWebKitAPI/Tests/WebKit/WKWebView/glib/TestLoaderClient.cpp)
    TestWTF:WTF_Vector.Basic (Tools/TestWebKitAPI/glib/TestExpectations.json)
''')
        self.expect_outcome(result=SUCCESS, state_string='Found 2 changed API test(s)')
        self.expect_property('changed_api_tests', {
            'TestLoaderClient': 'Tools/TestWebKitAPI/Tests/WebKit/WKWebView/glib/TestLoaderClient.cpp',
            'TestWTF:WTF_Vector.Basic': 'Tools/TestWebKitAPI/glib/TestExpectations.json',
        })
        return self.run_step()

    def test_no_changed_tests(self):
        self.configureStep('No tests changed since remotes/origin/main.\n')
        self.expect_outcome(result=SKIPPED, state_string='No API tests changed')
        self.expect_property('changed_api_tests', {})
        return self.run_step()

    def test_failure_does_not_select_tests(self):
        self.configureStep('Traceback (most recent call last):\n', exit_code=1)
        self.expect_outcome(result=WARNINGS, state_string='Unable to find changed API tests')
        self.expect_property('changed_api_tests', {})
        return self.run_step()


class TestRunAPITestsInStressMode(BuildStepMixinAdditions, unittest.TestCase):
    EXPECTATIONS = 'Tools/TestWebKitAPI/glib/TestExpectations.json'
    SOURCE = 'Tools/TestWebKitAPI/Tests/WebKit/WKWebView/glib/TestLoaderClient.cpp'

    def setUp(self):
        self.longMessage = True
        self.jsonFileName = 'api_test_results.json'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self, changed_tests, failures=None, pre_existing=(), flaky=(), flaky_verdict=FlakyVerdict(flaky_type='DirtyTree', build_urls={'https://ews-build.webkit.org/#/builders/21/builds/1'}), queried=None):
        self.setup_step(RunAPITestsInStressMode())
        self.setProperty('platform', 'gtk')
        self.setProperty('configuration', 'release')
        self.setProperty('changed_api_tests', changed_tests)

        def fake_is_pre_existing(cls, test, **kwargs):
            if queried is not None:
                queried.append(test)
            return defer.succeed({'is_existing_failure': test in pre_existing, 'pass_rate': 0 if test in pre_existing else 100, 'raw_data': {}, 'logs': '', 'request_failed': False})

        self.patch(ResultsDatabase, 'is_test_pre_existing_failure', classmethod(fake_is_pre_existing))
        self.patch(ResultsDatabase, 'has_commit', classmethod(lambda cls, commit=None: defer.succeed(False)))
        self.patch(ResultsDatabase, 'flaky_verdicts_for', TestAPITestFlakinessReadUsingResultsDB.fake_verdicts(
            {test: flaky_verdict for test in flaky}, queried))

        tests = ' '.join(sorted(changed_tests))
        json_output = json.dumps({'Failed': [{'name': failure, 'output': None} for failure in failures or []], 'Crashed': [], 'Timedout': []}) if failures is not None else ''
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'python3 Tools/Scripts/run-gtk-tests --release --json-output={self.jsonFileName} --repeat-each 20 {tests} 2>&1 | Tools/Scripts/filter-test-logs api'],
                        logfiles={'json': self.jsonFileName},
                        timeout=20 * 60,
                        )
            .log('json', stdout=json_output)
            .exit(1 if failures or failures is None else 0),
        )

    def test_skipped_without_changed_tests(self):
        self.setup_step(RunAPITestsInStressMode())
        self.setProperty('platform', 'gtk')
        self.setProperty('configuration', 'release')
        self.expect_outcome(result=SKIPPED)
        return self.run_step()

    def test_passing_changed_tests(self):
        self.configureStep({'TestLoaderClient': self.SOURCE, 'TestWTF:WTF_Vector.Basic': self.EXPECTATIONS}, failures=[])
        self.expect_outcome(result=SUCCESS, state_string='Passed 2 changed API test(s) 20 times')
        return self.run_step()

    def test_a_new_failure_fails_the_build(self):
        self.configureStep({'TestLoaderClient': self.SOURCE}, failures=['TestLoaderClient:/webkit/WebKitWebView/title'])
        self.expect_outcome(result=FAILURE, state_string='Found test failures in stress mode: TestLoaderClient:/webkit/WebKitWebView/title')
        self.expect_property('build_summary', 'Found test failures in stress mode: TestLoaderClient:/webkit/WebKitWebView/title')
        return self.run_step()

    def test_a_known_flake_in_a_changed_test_program_is_excused(self):
        self.configureStep({'TestLoaderClient': self.SOURCE}, failures=['TestLoaderClient:/webkit/WebKitWebView/title'], flaky=['TestLoaderClient:/webkit/WebKitWebView/title'])
        self.expect_outcome(result=SUCCESS, state_string='Ignored pre-existing flakes: TestLoaderClient:/webkit/WebKitWebView/title')
        d = self.run_step()
        d.addCallback(lambda _: self.assertIsNone(self.getProperty('build_summary')))
        return d

    def test_a_flake_without_within_build_evidence_is_not_excused(self):
        test = 'TestLoaderClient:/webkit/WebKitWebView/title'
        self.configureStep({'TestLoaderClient': self.SOURCE}, failures=[test], flaky=[test], flaky_verdict=FlakyVerdict(flaky_type='BetweenBuilds', build_urls={'https://ews-build.webkit.org/#/builders/21/builds/1'}))
        self.expect_outcome(result=FAILURE, state_string=f'Found test failures in stress mode: {test}')
        return self.run_step()

    def test_a_pre_existing_failure_in_a_changed_test_program_is_excused(self):
        self.configureStep({'TestLoaderClient': self.SOURCE}, failures=['TestLoaderClient:/webkit/WebKitWebView/title'], pre_existing=['TestLoaderClient:/webkit/WebKitWebView/title'])
        self.expect_outcome(result=SUCCESS, state_string='Ignored pre-existing failures: TestLoaderClient:/webkit/WebKitWebView/title')
        return self.run_step()

    def test_a_test_with_a_changed_expectation_is_never_excused(self):
        queried = []
        test = 'TestLoaderClient:/webkit/WebKitWebView/title'
        self.configureStep({test: self.EXPECTATIONS}, failures=[test], pre_existing=[test], flaky=[test], queried=queried)
        self.expect_outcome(result=FAILURE, state_string=f'Found test failures in stress mode: {test}')
        d = self.run_step()
        d.addCallback(lambda _: self.assertEqual(queried, []))
        return d

    def test_a_google_test_with_a_changed_expectation_is_never_excused(self):
        self.configureStep({'TestWTF:WTF_Vector.Basic': self.EXPECTATIONS}, failures=['TestWTF.WTF_Vector.Basic'], flaky=['TestWTF.WTF_Vector.Basic'])
        self.expect_outcome(result=FAILURE, state_string='Found test failures in stress mode: TestWTF.WTF_Vector.Basic')
        return self.run_step()

    def test_a_changed_test_program_expectation_covers_its_test_cases(self):
        self.configureStep({'TestLoaderClient': self.EXPECTATIONS}, failures=['TestLoaderClient:/webkit/WebKitWebView/title'], flaky=['TestLoaderClient:/webkit/WebKitWebView/title'])
        self.expect_outcome(result=FAILURE, state_string='Found test failures in stress mode: TestLoaderClient:/webkit/WebKitWebView/title')
        return self.run_step()

    def test_a_run_without_results_fails_the_build(self):
        self.configureStep({'TestLoaderClient': self.SOURCE}, failures=None)
        self.expect_outcome(result=FAILURE, state_string='Found test failures in stress mode, but its results could not be parsed')
        self.expect_property('build_summary', 'Found test failures in stress mode, but its results could not be parsed')
        return self.run_step()


class TestArchiveTestResults(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(ArchiveTestResults())
        self.setProperty('fullPlatform', 'ios-simulator')
        self.setProperty('platform', 'ios-simulator')
        self.setProperty('configuration', 'release')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/CISupport/test-result-archive', '--platform=ios-simulator',  '--release', 'archive'],
                        )
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Archived test results')
        return self.run_step()

    def test_failure(self):
        self.setup_step(ArchiveTestResults())
        self.setProperty('fullPlatform', 'mac-catalina')
        self.setProperty('platform', 'mac')
        self.setProperty('configuration', 'debug')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/CISupport/test-result-archive', '--platform=mac',  '--debug', 'archive'],
                        )
            .log('stdio', stdout='Unexpected failure.')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Archived test results (failure)')
        return self.run_step()


class TestUploadTestResults(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    @expectedFailure
    def test_success(self):
        self.setup_step(UploadTestResults())
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'x86_64')
        self.setProperty('change_id', '1234')
        self.setProperty('buildername', 'macOS-Sierra-Release-WK2-Tests-EWS')
        self.setProperty('buildnumber', '12')
        self.expect_hidden(False)
        self.expectRemoteCommands(
            Expect('uploadFile', dict(workersrc='layout-test-results.zip', workdir='wkdir',
                                      blocksize=1024 * 256, maxsize=None, keepstamp=False,
                                      writer=ExpectRemoteRef(remotetransfer.FileWriter)))
            + Expect.behavior(uploadFileWithContentsOfString('Dummy zip file content.'))
            .exit(0),
        )
        self.expectUploadedFile('public_html/results/macOS-Sierra-Release-WK2-Tests-EWS/1234-12.zip')

        self.expect_outcome(result=SUCCESS, state_string='Uploaded test results')
        return self.run_step()

    @expectedFailure
    def test_success_hash(self):
        self.setup_step(UploadTestResults())
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'x86_64')
        self.setProperty('change_id', '8f75a5fa')
        self.setProperty('buildername', 'macOS-Sierra-Release-WK2-Tests-EWS')
        self.setProperty('buildnumber', '12')
        self.expect_hidden(False)
        self.expectRemoteCommands(
            Expect('uploadFile', dict(workersrc='layout-test-results.zip', workdir='wkdir',
                                      blocksize=1024 * 256, maxsize=None, keepstamp=False,
                                      writer=ExpectRemoteRef(remotetransfer.FileWriter)))
            + Expect.behavior(uploadFileWithContentsOfString('Dummy zip file content.'))
            .exit(0),
        )
        self.expectUploadedFile('public_html/results/macOS-Sierra-Release-WK2-Tests-EWS/8f75a5fa-12.zip')

        self.expect_outcome(result=SUCCESS, state_string='Uploaded test results')
        return self.run_step()

    @expectedFailure
    def test_success_with_identifier(self):
        self.setup_step(UploadTestResults(identifier='clean-tree'))
        self.setProperty('configuration', 'release')
        self.setProperty('architecture', 'x86_64')
        self.setProperty('change_id', '37be32c5')
        self.setProperty('buildername', 'iOS-12-Simulator-WK2-Tests-EWS')
        self.setProperty('buildnumber', '120')
        self.expect_hidden(False)
        self.expectRemoteCommands(
            Expect('uploadFile', dict(workersrc='layout-test-results.zip', workdir='wkdir',
                                      blocksize=1024 * 256, maxsize=None, keepstamp=False,
                                      writer=ExpectRemoteRef(remotetransfer.FileWriter)))
            + Expect.behavior(uploadFileWithContentsOfString('Dummy zip file content.'))
            .exit(0),
        )
        self.expectUploadedFile('public_html/results/iOS-12-Simulator-WK2-Tests-EWS/37be32c5-120-clean-tree.zip')

        self.expect_outcome(result=SUCCESS, state_string='Uploaded test results')
        return self.run_step()


class TestExtractTestResults(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    @expectedFailure
    def test_success(self):
        self.setup_step(ExtractTestResults())
        self.setProperty('configuration', 'release')
        self.setProperty('change_id', '1234')
        self.setProperty('buildername', 'macOS-Sierra-Release-WK2-Tests-EWS')
        self.setProperty('buildnumber', '12')
        self.expectLocalCommands(
            ExpectMasterShellCommand(command=['unzip',
                                              '-q',
                                              '-o',
                                              'public_html/results/macOS-Sierra-Release-WK2-Tests-EWS/1234-12.zip',
                                              '-d',
                                              'public_html/results/macOS-Sierra-Release-WK2-Tests-EWS/1234-12',
                                              ])
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Extracted test results')
        self.expectAddedURLs([call('view layout test results', 'https://ews-build.s3-us-west-2.amazonaws.com/macOS-Sierra-Release-WK2-Tests-EWS/r2468-12/results.html')])
        return self.run_step()

    @expectedFailure
    def test_success_with_identifier(self):
        self.setup_step(ExtractTestResults(identifier='rerun'))
        self.setProperty('configuration', 'release')
        self.setProperty('change_id', '1234')
        self.setProperty('buildername', 'iOS-12-Simulator-WK2-Tests-EWS')
        self.setProperty('buildnumber', '12')
        self.expectLocalCommands(
            ExpectMasterShellCommand(command=['unzip',
                                              '-q',
                                              '-o',
                                              'public_html/results/iOS-12-Simulator-WK2-Tests-EWS/1234-12-rerun.zip',
                                              '-d',
                                              'public_html/results/iOS-12-Simulator-WK2-Tests-EWS/1234-12-rerun',
                                              ])
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Extracted test results')
        self.expectAddedURLs([call('view layout test results', 'https://ews-build.s3-us-west-2.amazonaws.com/iOS-12-Simulator-WK2-Tests-EWS/1234-12/results.html')])
        return self.run_step()

    @expectedFailure
    def test_failure(self):
        self.setup_step(ExtractTestResults())
        self.setProperty('configuration', 'debug')
        self.setProperty('change_id', '1234')
        self.setProperty('buildername', 'macOS-Sierra-Release-WK2-Tests-EWS')
        self.setProperty('buildnumber', '12')
        self.expectLocalCommands(
            ExpectMasterShellCommand(command=['unzip',
                                              '-q',
                                              '-o',
                                              'public_html/results/macOS-Sierra-Release-WK2-Tests-EWS/1234-12.zip',
                                              '-d',
                                              'public_html/results/macOS-Sierra-Release-WK2-Tests-EWS/1234-12',
                                              ])
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='failed (2) (failure)')
        self.expectAddedURLs([call('view layout test results', 'https://ews-build.s3-us-west-2.amazonaws.com/macOS-Sierra-Release-WK2-Tests-EWS/1234-12/results.html')])
        return self.run_step()


class TestPrintConfiguration(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    mac_remote_commands = [
            ExpectShell(command=['hostname'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='ews150.apple.com'),
            ExpectShell(command=['df', '-hl'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='''Filesystem     Size   Used  Avail Capacity iused  ifree %iused  Mounted on
/dev/disk1s1  119Gi   95Gi   23Gi    81%  937959 9223372036853837848    0%   /
/dev/disk1s4  119Gi   20Ki   23Gi     1%       0 9223372036854775807    0%   /private/var/vm
/dev/disk0s3  119Gi   22Gi   97Gi    19%  337595          4294629684    0%   /Volumes/Data'''),
            ExpectShell(command=['date'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='Tue Apr  9 15:30:52 PDT 2019'),
            ExpectShell(command=['sw_vers'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='''\
ProductName:		macOS
ProductVersion:		15.7.3
BuildVersion:		24G419
'''),
            ExpectShell(command=['uname', '-m'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='arm64\n'),
            ExpectShell(command=['system_profiler', 'SPSoftwareDataType', 'SPHardwareDataType'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='Configuration version: Software: System Software Overview: System Version: macOS 11.4 (20F71) Kernel Version: Darwin 20.5.0 Boot Volume: Macintosh HD Boot Mode: Normal Computer Name: bot1020 User Name: WebKit Build Worker (buildbot) Secure Virtual Memory: Enabled System Integrity Protection: Enabled Time since boot: 27 seconds Hardware: Hardware Overview: Model Name: Mac mini Model Identifier: Macmini8,1 Processor Name: 6-Core Intel Core i7 Processor Speed: 3.2 GHz Number of Processors: 1 Total Number of Cores: 6 L2 Cache (per Core): 256 KB L3 Cache: 12 MB Hyper-Threading Technology: Enabled Memory: 32 GB System Firmware Version: 1554.120.19.0.0 (iBridge: 18.16.14663.0.0,0) Serial Number (system): C07DXXXXXXXX Hardware UUID: F724DE6E-706A-5A54-8D16-000000000000 Provisioning UDID: E724DE6E-006A-5A54-8D16-000000000000 Activation Lock Status: Disabled Xcode 12.5 Build version 12E262'),
            ExpectShell(command=['cat', '/usr/share/zoneinfo/+VERSION'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['xcodebuild', '-sdk', '-version'], workdir='wkdir', timeout=60, log_environ=False)
            .log('stdio', stdout='''\
MacOSX26.2.sdk - macOS 26.2 (macosx26.2)
SDKVersion: 26.2
Path: /Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX26.2.sdk
PlatformVersion: 26.2
PlatformPath: /Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform
BuildID: 05A94E40-D000-11F0-8431-777054EDFE1B
ProductBuildVersion: 25C57
ProductCopyright: 1983-2025 Apple Inc.
ProductName: macOS
ProductUserVisibleVersion: 26.2
ProductVersion: 26.2
iOSSupportVersion: 26.2

Xcode 26.2
Build version 17C52''')
            .exit(0),
    ]

    ios_remote_commands = [
            ExpectShell(command=['hostname'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='ews152.apple.com'),
            ExpectShell(command=['df', '-hl'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='''Filesystem     Size   Used  Avail Capacity iused  ifree %iused  Mounted on
/dev/disk1s1  119Gi   95Gi   23Gi    81%  937959 9223372036853837848    0%   /
/dev/disk1s4  119Gi   20Ki   23Gi     1%       0 9223372036854775807    0%   /private/var/vm
/dev/disk0s3  119Gi   22Gi   97Gi    19%  337595          4294629684    0%   /Volumes/Data'''),
            ExpectShell(command=['date'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='Tue Apr  9 15:30:52 PDT 2019'),
            ExpectShell(command=['sw_vers'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='''ProductName:	macOS
ProductVersion:	14.5
BuildVersion:	23F79'''),
            ExpectShell(command=['uname', '-m'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='arm64\n'),
            ExpectShell(command=['system_profiler', 'SPSoftwareDataType', 'SPHardwareDataType'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='Sample system information'),
            ExpectShell(command=['cat', '/usr/share/zoneinfo/+VERSION'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['xcodebuild', '-sdk', '-version'], workdir='wkdir', timeout=60, log_environ=False)
            .log('stdio', stdout='''iPhoneSimulator17.5.sdk - Simulator - iOS 17.5 (iphonesimulator17.5)
SDKVersion: 17.5
Path: /Applications/Xcode.app/Contents/Developer/Platforms/iPhoneSimulator.platform/Developer/SDKs/iPhoneSimulator17.5.sdk
PlatformVersion: 17.5
PlatformPath: /Applications/Xcode.app/Contents/Developer/Platforms/iPhoneSimulator.platform
BuildID: 8EFDDFDC-08C7-11EF-A0A9-DD3864AEFA1C
ProductBuildVersion: 21F77
ProductCopyright: 1983-2024 Apple Inc.
ProductName: iPhone OS
ProductVersion: 17.5

Xcode 15.4
Build version 15F31d''')
            .exit(0),
    ]

    def test_success_mac(self):
        self.setup_step(PrintConfiguration())
        self.setProperty('buildername', 'macOS-Sequoia-Release-WK2-Tests-EWS')
        self.setProperty('platform', 'mac-sequoia')

        self.expectRemoteCommands(*self.mac_remote_commands)
        self.expect_outcome(result=SUCCESS, state_string='OS: Sequoia (15.7.3), Xcode: 26.2')
        self.expect_property('machine_architecture', 'arm64')
        return self.run_step()

    @defer.inlineCallbacks
    def test_failure_deployment_target_different_major_version(self):
        self.setup_step(PrintConfiguration())
        self.setProperty('buildername', 'macOS-Sequoia-Release-WK2-Tests')
        self.setProperty('platform', 'mac-sequoia')
        self.setProperty('deployment_target_builder', '14.0')

        self.expectRemoteCommands(*self.mac_remote_commands)

        # Configuration step will have completed successfully but stopped the
        # build with a cancellation text.
        self.expect_outcome(result=SUCCESS, state_string='OS: Sequoia (15.7.3), Xcode: 26.2')
        rc = yield self.run_step()
        self.assertEqual(self.build.results, FAILURE)
        self.assertIn('Error: Builder deploys to 14.0, but this machine is running 15.7.3', self.build.text)
        return rc

    def test_success_deployment_target_earlier_minor_release(self):
        self.setup_step(PrintConfiguration())
        self.setProperty('buildername', 'macOS-Sequoia-Release-WK2-Tests')
        self.setProperty('platform', 'mac-sequoia')
        self.setProperty('deployment_target_builder', '15.4')

        self.expectRemoteCommands(*self.mac_remote_commands)
        self.expect_outcome(result=SUCCESS, state_string='OS: Sequoia (15.7.3), Xcode: 26.2')
        return self.run_step()

    def test_success_ios_simulator(self):
        self.setup_step(PrintConfiguration())
        self.setProperty('buildername', 'Apple-iOS-17-Simulator-Release-WK2-Tests')
        self.setProperty('platform', 'ios-simulator-17')

        self.expectRemoteCommands(*self.ios_remote_commands)
        self.expect_outcome(result=SUCCESS, state_string='OS: Sonoma (14.5), Xcode: 15.4')
        return self.run_step()

    @defer.inlineCallbacks
    def test_failure_ios_version_mismatch(self):
        self.setup_step(PrintConfiguration())
        self.setProperty('buildername', 'Apple-iOS-17-Simulator-Release-WK2-Tests')
        self.setProperty('platform', 'ios-simulator-17')
        self.setProperty('os_version_builder', '26.0')
        self.setProperty('xcode_version_builder', '26.0')

        self.expectRemoteCommands(*self.ios_remote_commands)

        # Configuration step will have completed successfully but stopped the
        # build with a cancellation text.
        self.expect_outcome(result=SUCCESS, state_string='OS: Sonoma (14.5), Xcode: 15.4')
        rc = yield self.run_step()
        self.assertEqual(self.build.results, FAILURE)
        self.assertIn('Error: OS/SDK version mismatch, please inform an admin.', self.build.text)
        return rc

    def test_success_ios_minor_version_mismatch(self):
        self.setup_step(PrintConfiguration())
        self.setProperty('buildername', 'Apple-iOS-17-Simulator-Release-WK2-Tests')
        self.setProperty('platform', 'ios-simulator-17')
        self.setProperty('os_version_builder', '14.6')
        self.setProperty('xcode_version_builder', '15.3')

        self.expectRemoteCommands(*self.ios_remote_commands)
        self.expect_outcome(result=SUCCESS, state_string='OS: Sonoma (14.5), Xcode: 15.4')
        return self.run_step()

    def test_success_webkitpy(self):
        self.setup_step(PrintConfiguration())
        self.setProperty('platform', '*')

        self.expectRemoteCommands(
            ExpectShell(command=['hostname'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['df', '-hl'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['date'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['sw_vers'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='''ProductName:	macOS
ProductVersion:	14.5
BuildVersion:	23F79'''),
            ExpectShell(command=['uname', '-m'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='arm64\n'),
            ExpectShell(command=['system_profiler', 'SPSoftwareDataType', 'SPHardwareDataType'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='Sample system information'),
            ExpectShell(command=['cat', '/usr/share/zoneinfo/+VERSION'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['xcodebuild', '-sdk', '-version'], workdir='wkdir', timeout=60,
                        log_environ=False).exit(0)
            .log('stdio', stdout='''Xcode 15.4\nBuild version 15F31d'''),
        )
        self.expect_outcome(result=SUCCESS, state_string='OS: Sonoma (14.5), Xcode: 15.4')
        return self.run_step()

    def test_success_linux_wpe(self):
        self.setup_step(PrintConfiguration())
        self.setProperty('platform', 'wpe')

        self.expectRemoteCommands(
            ExpectShell(command=['hostname'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='ews190'),
            ExpectShell(command=['df', '-hl', '--exclude-type=fuse.portal'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='''Filesystem     Size   Used  Avail Capacity iused  ifree %iused  Mounted on
/dev/disk0s3  119Gi   22Gi   97Gi    19%  337595          4294629684    0%   /'''),
            ExpectShell(command=['date'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='Tue Apr  9 15:30:52 PDT 2019'),
            ExpectShell(command=['uname', '-a'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='''Linux kodama-ews 5.0.4-arch1-1-ARCH #1 SMP PREEMPT Sat Mar 23 21:00:33 UTC 2019 x86_64 GNU/Linux'''),
            ExpectShell(command=['uname', '-m'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='aarch64\n'),
            ExpectShell(command=['uptime'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout=' 6:31  up 22 seconds, 12:05, 2 users, load averages: 3.17 7.23 5.45'),
            ExpectShell(command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'if test -f /etc/build-info; then cat /etc/build-info; else cat /etc/os-release; fi'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Printed configuration')
        # uname reports aarch64, GLibPort and results.webkit.org call the same architecture arm64.
        self.expect_property('machine_architecture', 'arm64')
        return self.run_step()

    def test_success_linux_gtk(self):
        self.setup_step(PrintConfiguration())
        self.setProperty('platform', 'gtk')

        self.expectRemoteCommands(
            ExpectShell(command=['hostname'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['df', '-hl', '--exclude-type=fuse.portal'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['date'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['uname', '-a'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['uname', '-m'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='aarch64\n'),
            ExpectShell(command=['uptime'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'if test -f /etc/build-info; then cat /etc/build-info; else cat /etc/os-release; fi'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Printed configuration')
        return self.run_step()

    @defer.inlineCallbacks
    def test_success_win(self):
        # The resultsdb rejects a configuration without a version, and the Windows post-commit
        # testers report the major.minor.build that `ver` prints before the revision.
        self.setup_step(PrintConfiguration())
        self.setProperty('platform', 'win')
        self.expectRemoteCommands(
            ExpectShell(command=['hostname'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='win-bot-004\r\n'),
            ExpectShell(command=['cmd', '/c', 'ver'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='\r\nMicrosoft Windows [Version 10.0.26100.4652]\r\n'),
        )
        self.expect_outcome(result=SUCCESS, state_string='OS: Win10 (10.0.26100)')
        yield self.run_step()
        self.assertEqual(self.getProperty('os_version'), '10.0.26100')
        self.assertEqual(self.getProperty('os_name'), 'Win10')

    def test_failure(self):
        self.setup_step(PrintConfiguration())
        self.setProperty('platform', 'ios-12')
        self.expectRemoteCommands(
            ExpectShell(command=['hostname'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['df', '-hl'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['date'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['sw_vers'], workdir='wkdir', timeout=60, log_environ=False).exit(1)
            .log('stdio', stdout='''Upon execvpe sw_vers ['sw_vers'] in environment id 7696545650400
:Traceback (most recent call last):
  File "/usr/lib/python2.7/site-packages/twisted/internet/process.py", line 445, in _fork
    environment)
  File "/usr/lib/python2.7/site-packages/twisted/internet/process.py", line 523, in _execChild
    os.execvpe(executable, args, environment)
  File "/usr/lib/python2.7/os.py", line 355, in execvpe
    _execvpe(file, args, env)
  File "/usr/lib/python2.7/os.py", line 382, in _execvpe
    func(fullname, *argrest)
OSError: [Errno 2] No such file or directory'''),
            ExpectShell(command=['uname', '-m'], workdir='wkdir', timeout=60, log_environ=False).exit(0)
            .log('stdio', stdout='arm64\n'),
            ExpectShell(command=['system_profiler', 'SPSoftwareDataType', 'SPHardwareDataType'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['cat', '/usr/share/zoneinfo/+VERSION'], workdir='wkdir', timeout=60, log_environ=False).exit(0),
            ExpectShell(command=['xcodebuild', '-sdk', '-version'], workdir='wkdir', timeout=60, log_environ=False)
            .log('stdio', stdout='''Upon execvpe xcodebuild ['xcodebuild', '-sdk', '-version'] in environment id 7696545612416
:Traceback (most recent call last):
  File "/usr/lib/python2.7/site-packages/twisted/internet/process.py", line 445, in _fork
    environment)
  File "/usr/lib/python2.7/site-packages/twisted/internet/process.py", line 523, in _execChild
    os.execvpe(executable, args, environment)
  File "/usr/lib/python2.7/os.py", line 355, in execvpe
    _execvpe(file, args, env)
  File "/usr/lib/python2.7/os.py", line 382, in _execvpe
    func(fullname, *argrest)
OSError: [Errno 2] No such file or directory''')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to print configuration')
        return self.run_step()


class TestCleanGitRepo(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def default_remote_commands(self, branch='main', remote='origin', platform='unix', switch_exit=0):
        shell = 'bash' if platform == 'win' else '/bin/bash'
        exit_0 = 'exit 0' if platform == 'win' else 'true'
        stale_files = ['gc.log', 'index.lock', 'packed-refs.lock', 'packed-refs.new', 'HEAD.lock', 'config.lock', 'FETCH_HEAD.lock']
        if platform == 'win':
            stale_commands = [ExpectShell(command=[shell, '--posix', '-o', 'pipefail', '-c', rf'del .git\{f} || {exit_0}'], workdir='wkdir', timeout=300, log_environ=False).exit(0).log('stdio', stdout='') for f in stale_files]
        else:
            stale_commands = [ExpectShell(command=[shell, '--posix', '-o', 'pipefail', '-c', f'rm -f .git/{f} || {exit_0}'], workdir='wkdir', timeout=300, log_environ=False).exit(0).log('stdio', stdout='') for f in stale_files]
        return [
            *stale_commands,
            ExpectShell(command=[shell, '--posix', '-o', 'pipefail', '-c', f'git rebase --abort || {exit_0}'], workdir='wkdir', timeout=300, log_environ=False).exit(0).log('stdio', stdout=''),
            ExpectShell(command=[shell, '--posix', '-o', 'pipefail', '-c', f'git cherry-pick --abort || {exit_0}'], workdir='wkdir', timeout=300, log_environ=False).exit(0).log('stdio', stdout=''),
            ExpectShell(command=['git', 'clean', '-f', '-d'], workdir='wkdir', timeout=300, log_environ=False).exit(0).log('stdio', stdout=''),
            ExpectShell(command=[shell, '--posix', '-o', 'pipefail', '-c', f'git switch --progress -d --discard-changes {remote}/{branch} || git switch --progress -d --discard-changes {branch} || git switch --progress -d --discard-changes'], workdir='wkdir', timeout=300, log_environ=False).exit(switch_exit).log('stdio', stdout='' if switch_exit else 'HEAD is now at 57015967fef9'),
            ExpectShell(command=[shell, '--posix', '-o', 'pipefail', '-c', f"git for-each-ref --format='delete %(refname) %(objectname)' refs/heads | git update-ref --stdin || {exit_0}"], workdir='wkdir', timeout=300, log_environ=False).exit(0).log('stdio', stdout=''),
            ExpectShell(command=['git', 'branch', '--no-track', branch], workdir='wkdir', timeout=300, log_environ=False).exit(0).log('stdio', stdout=''),
            ExpectShell(command=[shell, '--posix', '-o', 'pipefail', '-c', f"git remote | grep -v '{remote}$' | xargs -L 1 git remote rm || {exit_0}"], workdir='wkdir', timeout=300, log_environ=False).exit(0).log('stdio', stdout=''),
            ExpectShell(command=['git', 'prune'], workdir='wkdir', timeout=300, log_environ=False).exit(0).log('stdio', stdout=''),
        ]

    def test_success(self):
        self.setup_step(CleanGitRepo())
        self.setProperty('buildername', 'Style-EWS')
        self.expectRemoteCommands(*self.default_remote_commands())
        self.expect_outcome(result=SUCCESS, state_string='Cleaned up git repository')
        return self.run_step()

    def test_success_win(self):
        self.setup_step(CleanGitRepo())
        self.setProperty('buildername', 'Win-Build-EWS')
        self.setProperty('platform', 'win')
        self.expectRemoteCommands(*self.default_remote_commands(platform='win'))
        self.expect_outcome(result=SUCCESS, state_string='Cleaned up git repository')
        return self.run_step()

    def test_success_master(self):
        self.setup_step(CleanGitRepo(default_branch='master'))
        self.setProperty('buildername', 'Commit-Queue')
        self.expectRemoteCommands(*self.default_remote_commands(branch='master'))
        self.expect_outcome(result=SUCCESS, state_string='Cleaned up git repository')
        return self.run_step()

    def test_failure(self):
        self.setup_step(CleanGitRepo())
        self.setProperty('buildername', 'Commit-Queue')
        self.expectRemoteCommands(*self.default_remote_commands(switch_exit=128))
        self.expect_outcome(result=FAILURE, state_string='Encountered some issues during cleanup')
        return self.run_step()

    def test_branch(self):
        self.setup_step(CleanGitRepo())
        self.setProperty('buildername', 'Commit-Queue')
        self.setProperty('basename', 'safari-612-branch')
        self.expectRemoteCommands(*self.default_remote_commands())
        self.expect_outcome(result=SUCCESS, state_string='Cleaned up git repository')
        return self.run_step()


class TestCleanWebKitBuildIfBaseChanged(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_passes_base_ref_to_script(self):
        self.setup_step(CleanWebKitBuildIfBaseChanged())
        self.setProperty('github.base.ref', 'safari-7625-branch')

        self.expectRemoteCommands(
            ExpectShell(command=['python3', 'Tools/CISupport/clean-webkitbuild-if-base-changed', '--current-branch', 'safari-7625-branch'], workdir='wkdir', timeout=900, log_environ=False).exit(0)
            .log('stdio', stdout="Base branch unchanged or first build ('safari-7625-branch'); keeping WebKitBuild\n"),
        )
        self.expect_outcome(result=SUCCESS, state_string='Checked base branch for WebKitBuild reuse')
        return self.run_step()

    def test_defaults_to_main_when_base_ref_unset(self):
        self.setup_step(CleanWebKitBuildIfBaseChanged())

        self.expectRemoteCommands(
            ExpectShell(command=['python3', 'Tools/CISupport/clean-webkitbuild-if-base-changed', '--current-branch', DEFAULT_BRANCH], workdir='wkdir', timeout=900, log_environ=False).exit(0)
            .log('stdio', stdout="Base branch unchanged or first build ('main'); keeping WebKitBuild\n"),
        )
        self.expect_outcome(result=SUCCESS, state_string='Checked base branch for WebKitBuild reuse')
        return self.run_step()

    def test_failure_does_not_flunk_build(self):
        # The script always exits 0 in practice, and the step sets
        # haltOnFailure/flunkOnFailure/warnOnFailure to False, so even if the script
        # were to fail it reports an ignored issue rather than blaming the change.
        self.setup_step(CleanWebKitBuildIfBaseChanged())
        self.setProperty('github.base.ref', 'main')

        self.expectRemoteCommands(
            ExpectShell(command=['python3', 'Tools/CISupport/clean-webkitbuild-if-base-changed', '--current-branch', 'main'], workdir='wkdir', timeout=900, log_environ=False).exit(2)
            .log('stdio', stdout=''),
        )
        self.expect_outcome(result=FAILURE, state_string='Encountered an issue checking the base branch (ignored)')
        return self.run_step()


class TestValidateChange(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def get_pr(self, pr_number, title='Sample pull request', closed=False, labels=None, draft=False):
        return dict(
            number=pr_number,
            state='closed' if closed else 'open',
            title=title,
            user=dict(login='JonWBedard'),
            draft=draft,
            head=dict(
                sha='7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c',
                ref='eng/pull-request',
                repo=dict(
                    name='WebKit',
                    full_name='JonWBedard/WebKit',
                ),
            ), base=dict(
                sha='528b99575eebf7fa5b94f1fc51de81977f265005',
                ref='main',
                repo=dict(
                    name='WebKit',
                    full_name='WebKit/WebKit',
                ),
            ), labels=[dict(name=label) for label in labels or []],
        )


    def test_skipped_pr(self):
        self.setup_step(ValidateChange())
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('skip_validation', True)
        self.expect_outcome(result=SKIPPED, state_string='Validated change (skipped)')
        return self.run_step()


    def test_success_pr(self):
        self.setup_step(ValidateChange(verifyPRClosed=False))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request)
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.expect_outcome(result=SUCCESS, state_string='Validated change')
        rc = self.run_step()
        return rc

    def test_success_pr_blocked(self):
        self.setup_step(ValidateChange(verifyPRClosed=False))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request, labels=['merging-blocked'])
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.expect_outcome(result=SUCCESS, state_string='Validated change')
        rc = self.run_step()
        return rc


    def test_obsolete_pr(self):
        self.setup_step(ValidateChange(verifyPRClosed=False))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request)
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '1ad60d45a112301f7b9f93dac06134524dae8480')
        self.expect_outcome(result=FAILURE, state_string='Hash 1ad60d45 on PR 1234 is outdated')
        rc = self.run_step()
        return rc

    def test_deleted_pr(self):
        self.setup_step(ValidateChange(verifyPRClosed=True))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: False
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '1ad60d45a112301f7b9f93dac06134524dae8480')
        self.expect_outcome(result=FAILURE, state_string='Pull request 1234 is already closed')
        rc = self.run_step()
        return rc

    def test_pr_status_unknown(self):
        self.setup_step(ValidateChange(verifyPRClosed=True))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: None
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '1ad60d45a112301f7b9f93dac06134524dae8480')
        self.expect_outcome(result=WARNINGS, state_string='Validated change (warnings)')
        rc = self.run_step()
        return rc


    def test_merge_queue(self):
        self.setup_step(ValidateChange(verifyMergeQueue=True))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request, labels=['merge-queue'])
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.expect_outcome(result=SUCCESS, state_string='Validated change')
        rc = self.run_step()
        return rc

    def test_merge_queue_blocked(self):
        self.setup_step(ValidateChange(verifyMergeQueue=True))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request, labels=['merge-queue', 'merging-blocked'])
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.expect_outcome(result=FAILURE, state_string="PR 1234 has been marked as 'merging-blocked'")
        rc = self.run_step()
        return rc

    def test_no_merge_queue(self):
        self.setup_step(ValidateChange(verifyMergeQueue=True))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request)
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.expect_outcome(result=FAILURE, state_string='PR 1234 does not have a merge queue label')
        rc = self.run_step()
        return rc

    def test_draft(self):
        self.setup_step(ValidateChange(verifyNoDraftForMergeQueue=True))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request, draft=True)
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.expect_outcome(result=FAILURE, state_string='PR 1234 is a draft pull request')
        rc = self.run_step()
        return rc

    def test_no_draft(self):
        self.setup_step(ValidateChange(verifyNoDraftForMergeQueue=True))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request, draft=False)
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.expect_outcome(result=SUCCESS, state_string='Validated change')
        rc = self.run_step()
        return rc


    def test_skipped_branch(self):
        self.setup_step(ValidateChange(verifyPRClosed=False, branches=[r'main']))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request)
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.setProperty('github.base.ref', 'safari-123-branch')

        self.expect_outcome(result=FAILURE, state_string="Changes to 'safari-123-branch' are not tested")
        rc = self.run_step()
        return rc

    def test_excluded_branch(self):
        self.setup_step(ValidateChange(verifyPRClosed=False, excluded_branches=[r'webkitglib/\d+\.\d+']))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request)
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.setProperty('github.base.ref', 'webkitglib/2.46')

        self.expect_outcome(result=FAILURE, state_string="Skipping as PR 1234 targets 'webkitglib/2.46' branch")
        rc = self.run_step()
        return rc

    def test_allowed_branch_not_in_excluded(self):
        self.setup_step(ValidateChange(verifyPRClosed=False, excluded_branches=[r'webkitglib/\d+\.\d+']))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request)
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.setProperty('github.base.ref', 'safari-123-branch')

        self.expect_outcome(result=SUCCESS, state_string='Validated change')
        rc = self.run_step()
        return rc

    def test_feature_branch(self):
        self.setup_step(ValidateChange(verifyPRClosed=False))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request)
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.setProperty('github.base.ref', 'swift-adoption-experiments')

        self.expect_outcome(result=FAILURE, state_string="Skipping as PR 1234 targets the 'swift-adoption-experiments' feature branch")
        rc = self.run_step()
        return rc

    def test_feature_branch_allowed(self):
        self.setup_step(ValidateChange(verifyPRClosed=False, excludeFeatureBranches=False))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request)
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.setProperty('github.base.ref', 'swift-adoption-experiments')

        self.expect_outcome(result=SUCCESS, state_string='Validated change')
        rc = self.run_step()
        return rc

    def test_feature_branch_allowed_by_earlier_validation(self):
        self.setup_step(ValidateChange(verifyPRClosed=False, addURLs=False))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request)
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.setProperty('github.base.ref', 'swift-adoption-experiments')
        self.setProperty('exclude_feature_branches', False)

        self.expect_outcome(result=SUCCESS, state_string='Validated change')
        rc = self.run_step()
        return rc

    def test_feature_branch_prefix(self):
        self.setup_step(ValidateChange(verifyPRClosed=False))
        ValidateChange.get_pr_json = lambda x, pull_request, repository_url=None, retry=None: self.get_pr(pr_number=pull_request)
        self.setProperty('github.number', '1234')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c')
        self.setProperty('github.base.ref', 'feature/new-thing')

        self.expect_outcome(result=FAILURE, state_string="Skipping as PR 1234 targets the 'feature/new-thing' feature branch")
        rc = self.run_step()
        return rc


class TestIsFeatureBranch(unittest.TestCase):
    def test_feature_branches(self):
        self.assertTrue(is_feature_branch('swift-adoption-experiments'))
        self.assertTrue(is_feature_branch('feature/new-thing'))
        self.assertTrue(is_feature_branch('feature/nested/new-thing'))

    def test_not_feature_branches(self):
        self.assertFalse(is_feature_branch('main'))
        self.assertFalse(is_feature_branch('swift-adoption'))
        self.assertFalse(is_feature_branch('swift-adoption-experiments-2'))
        self.assertFalse(is_feature_branch('feature/'))
        self.assertFalse(is_feature_branch('eng/feature/new-thing'))
        self.assertFalse(is_feature_branch('safari-7621-branch'))
        self.assertFalse(is_feature_branch(None))


class TestRetrievePRDataFromLabel(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(RetrievePRDataFromLabel(project='WebKit/WebKit'))
        GitHubMixin.get_number_of_prs_with_label = lambda self, label, retry=0: 4
        query_result = {'data': {'search': {'edges': [
            {'node':
                {'title': 'Fix `test-webkitpy webkitflaskpy`', 'number': 17412, 'commits':
                    {'nodes': [{'commit': {'commitUrl': 'https://github.com/WebKit/WebKit/commit/582fb8b4f85cc9f385c0e0809170cadc48c7fed5', 'status': {'state': 'SUCCESS', 'contexts': [
                        {'context': 'api-gtk', 'state': 'SUCCESS'},
                        {'context': 'api-ios-cmake', 'state': 'SUCCESS'},
                        {'context': 'api-mac', 'state': 'SUCCESS'},
                        {'context': 'api-mac-cmake-debug', 'state': 'SUCCESS'},
                        {'context': 'bindings', 'state': 'SUCCESS'},
                        {'context': 'gtk', 'state': 'SUCCESS'},
                        {'context': 'gtk-wk2', 'state': 'SUCCESS'},
                        {'context': 'ios', 'state': 'SUCCESS'},
                        {'context': 'ios-sim-cmake', 'state': 'SUCCESS'},
                        {'context': 'ios-cmake-wk2', 'state': 'SUCCESS'},
                        {'context': 'ios-cmake-wk2-wpt', 'state': 'SUCCESS'},
                        {'context': 'jsc-x86-64', 'state': 'SUCCESS'},
                        {'context': 'jsc-arm64', 'state': 'SUCCESS'},
                        {'context': 'jsc-armv7', 'state': 'SUCCESS'},
                        {'context': 'jsc-i386', 'state': 'SUCCESS'},
                        {'context': 'mac', 'state': 'SUCCESS'},
                        {'context': 'mac-cmake-debug', 'state': 'SUCCESS'},
                        {'context': 'mac-cmake-debug-wk2', 'state': 'SUCCESS'},
                        {'context': 'mac-wk1', 'state': 'SUCCESS'},
                        {'context': 'mac-wk2', 'state': 'SUCCESS'},
                        {'context': 'mac-wk2-stress', 'state': 'SUCCESS'},
                        {'context': 'services', 'state': 'SUCCESS'},
                        {'context': 'style', 'state': 'SUCCESS'},
                        {'context': 'tv', 'state': 'SUCCESS'},
                        {'context': 'vision', 'state': 'SUCCESS'},
                        {'context': 'vision-sim', 'state': 'SUCCESS'},
                        {'context': 'watch', 'state': 'SUCCESS'},
                        {'context': 'watch-sim', 'state': 'SUCCESS'},
                        {'context': 'webkitperl', 'state': 'SUCCESS'},
                        {'context': 'webkitpy', 'state': 'SUCCESS'},
                        {'context': 'win', 'state': 'SUCCESS'},
                        {'context': 'wpe', 'state': 'SUCCESS'},
                        {'context': 'wpe-wk2', 'state': 'SUCCESS'}]}}}]}}},
            {'node':
                {'title': 'Import WPT css/compositing directory', 'number': 17418, 'commits':
                    {'nodes': [{'commit': {'commitUrl': 'https://github.com/WebKit/WebKit/commit/b8df1771f6cb7197bcc8c3940670a24b8cd77d47', 'status': {'state': 'SUCCESS', 'contexts': [
                        {'context': 'bindings', 'state': 'SUCCESS'},
                        {'context': 'ios', 'state': 'SUCCESS'},
                        {'context': 'jsc-arm64', 'state': 'SUCCESS'},
                        {'context': 'jsc-armv7', 'state': 'SUCCESS'},
                        {'context': 'jsc-i386', 'state': 'SUCCESS'},
                        {'context': 'services', 'state': 'SUCCESS'},
                        {'context': 'style', 'state': 'SUCCESS'},
                        {'context': 'tv', 'state': 'SUCCESS'},
                        {'context': 'watch-sim', 'state': 'SUCCESS'},
                        {'context': 'webkitperl', 'state': 'SUCCESS'},
                        {'context': 'webkitpy', 'state': 'SUCCESS'},
                        {'context': 'wpe', 'state': 'SUCCESS'}]}}}]}}},
            {'node':
                {'title': 'Test safe-merge-queue labelling', 'number': 17451, 'commits':
                    {'nodes': [{'commit': {'commitUrl': 'https://github.com/WebKit/WebKit/commit/b12b5ee6709e3ce6a9019342a12eded04975af18', 'status': {'state': 'FAILURE', 'contexts': [
                        {'context': 'style', 'state': 'FAILURE'},
                        {'context': 'api-gtk', 'state': 'SUCCESS'},
                        {'context': 'api-ios-cmake', 'state': 'SUCCESS'},
                        {'context': 'api-mac', 'state': 'SUCCESS'},
                        {'context': 'bindings', 'state': 'SUCCESS'},
                        {'context': 'gtk', 'state': 'SUCCESS'},
                        {'context': 'ios', 'state': 'SUCCESS'},
                        {'context': 'ios-sim-cmake', 'state': 'SUCCESS'},
                        {'context': 'ios-cmake-wk2', 'state': 'SUCCESS'},
                        {'context': 'jsc-x86-64', 'state': 'SUCCESS'},
                        {'context': 'jsc-arm64', 'state': 'SUCCESS'},
                        {'context': 'jsc-armv7', 'state': 'SUCCESS'},
                        {'context': 'jsc-i386', 'state': 'SUCCESS'},
                        {'context': 'mac', 'state': 'SUCCESS'},
                        {'context': 'mac-cmake-debug', 'state': 'SUCCESS'},
                        {'context': 'mac-wk1', 'state': 'SUCCESS'},
                        {'context': 'mac-wk2', 'state': 'SUCCESS'},
                        {'context': 'mac-wk2-stress', 'state': 'SUCCESS'},
                        {'context': 'services', 'state': 'SUCCESS'},
                        {'context': 'tv', 'state': 'SUCCESS'},
                        {'context': 'watch', 'state': 'SUCCESS'},
                        {'context': 'watch-sim', 'state': 'SUCCESS'},
                        {'context': 'webkitperl', 'state': 'SUCCESS'},
                        {'context': 'webkitpy', 'state': 'SUCCESS'},
                        {'context': 'wpe', 'state': 'SUCCESS'}]}}}]}}},
            {'node':
                {'title': 'Split webkitpy.common.net.bugzilla.TestExpectationUpdater', 'number': 17454, 'commits':
                    {'nodes': [{'commit': {'commitUrl': 'https://github.com/WebKit/WebKit/commit/4b36be2acc1b4b3190f93c69acd6484e58b35ef0', 'status': {'state': 'SUCCESS', 'contexts': [
                        {'context': 'api-gtk', 'state': 'SUCCESS'},
                        {'context': 'bindings', 'state': 'SUCCESS'},
                        {'context': 'gtk', 'state': 'SUCCESS'},
                        {'context': 'ios', 'state': 'SUCCESS'},
                        {'context': 'ios-sim-cmake', 'state': 'SUCCESS'},
                        {'context': 'jsc-arm64', 'state': 'SUCCESS'},
                        {'context': 'jsc-armv7', 'state': 'SUCCESS'},
                        {'context': 'jsc-i386', 'state': 'SUCCESS'},
                        {'context': 'mac-cmake-debug', 'state': 'SUCCESS'},
                        {'context': 'services', 'state': 'SUCCESS'},
                        {'context': 'style', 'state': 'SUCCESS'},
                        {'context': 'tv', 'state': 'SUCCESS'},
                        {'context': 'watch-sim', 'state': 'SUCCESS'},
                        {'context': 'webkitperl', 'state': 'SUCCESS'},
                        {'context': 'webkitpy', 'state': 'SUCCESS'},
                        {'context': 'wpe', 'state': 'SUCCESS'}]}}}]}}}]}}}
        GitHubMixin.query_graph_ql = lambda self, query: query_result
        self.expect_outcome(result=SUCCESS, state_string="Successfully retrieved pull request data")
        rc = self.run_step()
        self.expect_property('project', 'WebKit/WebKit')
        self.expect_property('repository', 'https://github.com/WebKit/WebKit')
        self.expect_property('list_of_prs', [17412, 17418, 17451, 17454])
        return rc

    def test_success_project(self):
        self.setup_step(RetrievePRDataFromLabel(project='testRepo/WebKit'))
        GitHubMixin.get_number_of_prs_with_label = lambda self, label, retry=0: 4
        query_result = {'data': {'search': {'edges': [
            {'node':
                {'title': 'Fix `test-webkitpy webkitflaskpy`', 'number': 17412, 'commits':
                    {'nodes': [{'commit': {'commitUrl': 'https://github.com/WebKit/WebKit/commit/582fb8b4f85cc9f385c0e0809170cadc48c7fed5',
                        'status': {'state': 'SUCCESS', 'contexts': [
                            {'context': 'api-gtk', 'state': 'SUCCESS'},
                            {'context': 'api-ios-cmake', 'state': 'SUCCESS'},
                            {'context': 'api-mac', 'state': 'SUCCESS'},
                            {'context': 'bindings', 'state': 'SUCCESS'},
                            {'context': 'gtk', 'state': 'SUCCESS'},
                            {'context': 'gtk-wk2', 'state': 'SUCCESS'},
                            {'context': 'ios', 'state': 'SUCCESS'},
                            {'context': 'ios-sim-cmake', 'state': 'SUCCESS'},
                            {'context': 'ios-cmake-wk2', 'state': 'SUCCESS'},
                            {'context': 'ios-cmake-wk2-wpt', 'state': 'SUCCESS'},
                            {'context': 'jsc-x86-64', 'state': 'SUCCESS'},
                            {'context': 'jsc-arm64', 'state': 'SUCCESS'},
                            {'context': 'jsc-armv7', 'state': 'SUCCESS'},
                            {'context': 'jsc-i386', 'state': 'SUCCESS'},
                            {'context': 'mac', 'state': 'SUCCESS'},
                            {'context': 'mac-cmake-debug', 'state': 'SUCCESS'},
                            {'context': 'mac-cmake-debug-wk2', 'state': 'SUCCESS'},
                            {'context': 'mac-wk1', 'state': 'SUCCESS'},
                            {'context': 'mac-wk2', 'state': 'SUCCESS'},
                            {'context': 'mac-wk2-stress', 'state': 'SUCCESS'},
                            {'context': 'services', 'state': 'SUCCESS'},
                            {'context': 'style', 'state': 'SUCCESS'},
                            {'context': 'tv', 'state': 'SUCCESS'},
                            {'context': 'watch', 'state': 'SUCCESS'},
                            {'context': 'watch-sim', 'state': 'SUCCESS'},
                            {'context': 'webkitperl', 'state': 'SUCCESS'},
                            {'context': 'webkitpy', 'state': 'SUCCESS'},
                            {'context': 'win', 'state': 'SUCCESS'},
                            {'context': 'wpe', 'state': 'SUCCESS'},
                            {'context': 'wpe-wk2', 'state': 'SUCCESS'}]}}}]}}},
            {'node':
                {'title': 'Import WPT css/compositing directory', 'number': 17418, 'commits':
                    {'nodes': [{'commit': {'commitUrl': 'https://github.com/WebKit/WebKit/commit/b8df1771f6cb7197bcc8c3940670a24b8cd77d47', 'status': {'state': 'SUCCESS', 'contexts': [
                        {'context': 'bindings', 'state': 'SUCCESS'},
                        {'context': 'ios', 'state': 'SUCCESS'},
                        {'context': 'jsc-arm64', 'state': 'SUCCESS'},
                        {'context': 'jsc-armv7', 'state': 'SUCCESS'},
                        {'context': 'jsc-i386', 'state': 'SUCCESS'},
                        {'context': 'services', 'state': 'SUCCESS'},
                        {'context': 'style', 'state': 'SUCCESS'},
                        {'context': 'tv', 'state': 'SUCCESS'},
                        {'context': 'watch-sim', 'state': 'SUCCESS'},
                        {'context': 'webkitperl', 'state': 'SUCCESS'},
                        {'context': 'webkitpy', 'state': 'SUCCESS'},
                        {'context': 'wpe', 'state': 'SUCCESS'}]}}}]}}},
            {'node':
                {'title': 'Test safe-merge-queue labelling', 'number': 17451, 'commits':
                    {'nodes': [{'commit': {'commitUrl': 'https://github.com/WebKit/WebKit/commit/b12b5ee6709e3ce6a9019342a12eded04975af18', 'status': {'state': 'FAILURE', 'contexts': [
                        {'context': 'style', 'state': 'FAILURE'},
                        {'context': 'api-gtk', 'state': 'SUCCESS'},
                        {'context': 'api-ios-cmake', 'state': 'SUCCESS'},
                        {'context': 'api-mac', 'state': 'SUCCESS'},
                        {'context': 'bindings', 'state': 'SUCCESS'},
                        {'context': 'gtk', 'state': 'SUCCESS'},
                        {'context': 'ios', 'state': 'SUCCESS'},
                        {'context': 'ios-sim-cmake', 'state': 'SUCCESS'},
                        {'context': 'ios-cmake-wk2', 'state': 'SUCCESS'},
                        {'context': 'jsc-x86-64', 'state': 'SUCCESS'},
                        {'context': 'jsc-arm64', 'state': 'SUCCESS'},
                        {'context': 'jsc-armv7', 'state': 'SUCCESS'},
                        {'context': 'jsc-i386', 'state': 'SUCCESS'},
                        {'context': 'mac', 'state': 'SUCCESS'},
                        {'context': 'mac-cmake-debug', 'state': 'SUCCESS'},
                        {'context': 'mac-wk1', 'state': 'SUCCESS'},
                        {'context': 'mac-wk2', 'state': 'SUCCESS'},
                        {'context': 'mac-wk2-stress', 'state': 'SUCCESS'},
                        {'context': 'services', 'state': 'SUCCESS'},
                        {'context': 'tv', 'state': 'SUCCESS'},
                        {'context': 'watch', 'state': 'SUCCESS'},
                        {'context': 'watch-sim', 'state': 'SUCCESS'},
                        {'context': 'webkitperl', 'state': 'SUCCESS'},
                        {'context': 'webkitpy', 'state': 'SUCCESS'},
                        {'context': 'wpe', 'state': 'SUCCESS'}]}}}]}}},
            {'node':
                {'title': 'Split webkitpy.common.net.bugzilla.TestExpectationUpdater', 'number': 17454, 'commits':
                    {'nodes': [{'commit': {'commitUrl': 'https://github.com/WebKit/WebKit/commit/4b36be2acc1b4b3190f93c69acd6484e58b35ef0', 'status': {'state': 'SUCCESS', 'contexts': [
                        {'context': 'api-gtk', 'state': 'SUCCESS'},
                        {'context': 'bindings', 'state': 'SUCCESS'},
                        {'context': 'gtk', 'state': 'SUCCESS'},
                        {'context': 'ios', 'state': 'SUCCESS'},
                        {'context': 'ios-sim-cmake', 'state': 'SUCCESS'},
                        {'context': 'jsc-arm64', 'state': 'SUCCESS'},
                        {'context': 'jsc-armv7', 'state': 'SUCCESS'},
                        {'context': 'jsc-i386', 'state': 'SUCCESS'},
                        {'context': 'mac-cmake-debug', 'state': 'SUCCESS'},
                        {'context': 'services', 'state': 'SUCCESS'},
                        {'context': 'style', 'state': 'SUCCESS'},
                        {'context': 'tv', 'state': 'SUCCESS'},
                        {'context': 'watch-sim', 'state': 'SUCCESS'},
                        {'context': 'webkitperl', 'state': 'SUCCESS'},
                        {'context': 'webkitpy', 'state': 'SUCCESS'},
                        {'context': 'wpe', 'state': 'SUCCESS'}]}}}]}}}]}}}
        GitHubMixin.query_graph_ql = lambda self, query: query_result
        self.expect_outcome(result=SUCCESS, state_string="Successfully retrieved pull request data")
        rc = self.run_step()
        self.expect_property('project', 'testRepo/WebKit')
        self.expect_property('repository', 'https://github.com/testRepo/WebKit')
        self.expect_property('list_of_prs', [17412, 17418, 17451, 17454])
        return rc

    def test_failure(self):
        self.timeout = 1000
        self.setup_step(RetrievePRDataFromLabel(project='testRepo/WebKit'))
        GitHubMixin.get_number_of_prs_with_label = lambda self, label, retry=0: None
        query_result = {'errors': [{'message': 'Error'}]}
        GitHubMixin.query_graph_ql = lambda self, query: query_result
        self.expect_outcome(result=FAILURE, state_string="Failed to retrieve pull request data")
        rc = self.run_step()
        self.expect_property('project', 'testRepo/WebKit')
        self.expect_property('repository', 'https://github.com/testRepo/WebKit')
        return rc


class TestCheckStatusOfPR(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(CheckStatusOfPR())
        self.setProperty('github.number', 12345)
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('list_of_prs', [12344, 12346])
        CheckStatusOfPR.validateCommitterStatus = lambda self, pr_number: True
        CheckStatusOfPR.checkPRStatus = lambda self, pr_number: True
        self.expect_outcome(result=SUCCESS, state_string="PR 12345 marked safe for merge-queue")
        rc = self.run_step()
        return rc

    def test_glib_branch_checks_only_linux(self):
        self.setup_step(CheckStatusOfPR())
        self.setProperty('github.number', 12345)
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.base.ref', 'webkitglib/2.46')
        self.setProperty('project', 'WebKit/WebKit')
        self.setProperty('list_of_prs', [])
        self.setProperty('passed_status_check', [])
        self.setProperty('unsafe_passed_status_check', [])
        self.setProperty('failed_status_check', [])
        self.setProperty('pending_prs', [])

        CheckStatusOfPR.query_graph_ql = lambda self, query: {
            'data': {'repository': {'pullRequest': {'commits': {'edges': [
                {'node': {'commit': {'oid': '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c'}}}
            ]}}}}
        }

        # All Linux checks pass; Apple and Windows checks fail to prove they are not required for glib branches
        queue_statuses = {queue: {'state': 0} for queue in CheckStatusOfPR.LINUX_CHECKS}
        for queue in CheckStatusOfPR.MACOS_CHECKS + CheckStatusOfPR.EMBEDDED_CHECKS + CheckStatusOfPR.WINDOWS_CHECKS:
            queue_statuses[queue] = {'state': 2}

        TwistedAdditions.request = lambda *args, **kwargs: TwistedAdditions.Response(
            status_code=200,
            content=json.dumps(queue_statuses).encode('utf-8'),
        )

        self.expect_outcome(result=SUCCESS, state_string='PR 12345 marked safe for merge-queue')
        return self.run_step()


class TestAddMergeLabelsToPRs(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(AddMergeLabelsToPRs())
        self.setProperty('passed_status_check', [12345, 12344])
        self.setProperty('failed_status_check', [12345])
        self.expect_outcome(result=SUCCESS, state_string="Started PR labelling process successfully")
        rc = self.run_step()
        return rc

    def test_glib_stable_branch(self):
        self.setup_step(AddMergeLabelsToPRs())
        self.setProperty('passed_status_check', [])
        self.setProperty('failed_status_check', [])
        self.setProperty('unsafe_passed_status_check', [12345])
        self.expect_outcome(result=SUCCESS, state_string='Started PR labelling process successfully')
        return self.run_step()


class TestRemoveAndAddLabels(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success_blocked(self):
        self.setup_step(RemoveAndAddLabels(label_to_add='merging-blocked'))
        self.setProperty('buildername', 'Merge-Queue')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('failed_status_check', [17451])
        self.setProperty('passed_status_check', [12345])
        RemoveAndAddLabels.update_labels = lambda self, pr_number: SUCCESS
        self.expect_outcome(result=SUCCESS, state_string='Labelled PR 17451 with merging-blocked')
        rc = self.run_step()
        self.expect_property('failed_status_check', [])
        self.expect_property('passed_status_check', [12345])
        return rc

    def test_failure_blocked(self):
        self.setup_step(RemoveAndAddLabels(label_to_add='merging-blocked'))
        self.setProperty('buildername', 'Merge-Queue')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('failed_status_check', [])
        self.expect_outcome(result=FAILURE, state_string='Failed to label PR  with merging-blocked')
        rc = self.run_step()
        self.expect_property('failed_status_check', [])
        return rc

    def test_success_merge_queue(self):
        self.setup_step(RemoveAndAddLabels(label_to_add='merge-queue'))
        self.setProperty('buildername', 'Merge-Queue')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('passed_status_check', [17451])
        RemoveAndAddLabels.update_labels = lambda self, pr_number: SUCCESS
        self.expect_outcome(result=SUCCESS, state_string='Labelled PR 17451 with merge-queue')
        rc = self.run_step()
        self.expect_property('passed_status_check', [])
        return rc

    def test_failure_merge_queue(self):
        self.setup_step(RemoveAndAddLabels(label_to_add='merge-queue'))
        self.setProperty('buildername', 'Merge-Queue')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('passed_status_check', [])
        self.expect_outcome(result=FAILURE, state_string='Failed to label PR  with merge-queue')
        rc = self.run_step()
        self.expect_property('passed_status_check', [])
        return rc

    def test_success_unsafe_merge_queue(self):
        self.setup_step(RemoveAndAddLabels(label_to_add='unsafe-merge-queue'))
        self.setProperty('buildername', 'Safe-Merge-Queue')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('unsafe_passed_status_check', [17451])
        RemoveAndAddLabels.update_labels = lambda self, pr_number: SUCCESS
        self.expect_outcome(result=SUCCESS, state_string='Labelled PR 17451 with unsafe-merge-queue')
        rc = self.run_step()
        self.expect_property('unsafe_passed_status_check', [])
        return rc

    def test_failure_unsafe_merge_queue(self):
        self.setup_step(RemoveAndAddLabels(label_to_add='unsafe-merge-queue'))
        self.setProperty('buildername', 'Safe-Merge-Queue')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('unsafe_passed_status_check', [])
        self.expect_outcome(result=FAILURE, state_string='Failed to label PR  with unsafe-merge-queue')
        rc = self.run_step()
        self.expect_property('unsafe_passed_status_check', [])
        return rc


class TestValidateUserForQueue(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        Contributors.load = mock_load_contributors
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()


    def test_success_pr(self):
        self.setup_step(ValidateUserForQueue())
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.expect_outcome(result=SUCCESS, state_string='Validated user for queue')
        return self.run_step()


    def test_failure_load_contributors_pr(self):
        self.setup_step(ValidateUserForQueue())
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['abc'])
        Contributors.load = lambda *args, **kwargs: ({}, [])
        self.expect_outcome(result=FAILURE, state_string='Failed to get contributors information (failure)')
        return self.run_step()


    def test_failure_invalid_committer_pr(self):
        self.setup_step(ValidateUserForQueue())
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['abc'])
        self.expect_outcome(result=FAILURE, state_string='Skipping queue, as abc lacks committer status (failure)')
        return self.run_step()


class TestValidateCommitterAndReviewer(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        Contributors.load = mock_load_contributors
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()


    def test_success_pr(self):
        self.setup_step(ValidateCommitterAndReviewer())
        ValidateCommitterAndReviewer.get_reviewers = lambda x, pull_request, repository_url=None: ['webkit-reviewer']
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.expect_hidden(False)
        self.assertEqual(ValidateCommitterAndReviewer.haltOnFailure, False)
        self.expect_outcome(result=SUCCESS, state_string='Validated committer and reviewer')
        rc = self.run_step()
        self.expect_property('valid_reviewers', ['WebKit Reviewer'])
        return rc

    def test_success_pr_duplicate(self):
        self.setup_step(ValidateCommitterAndReviewer())
        ValidateCommitterAndReviewer.get_reviewers = lambda x, pull_request, repository_url=None: ['webkit-reviewer', 'webkit-reviewer']
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.expect_hidden(False)
        self.assertEqual(ValidateCommitterAndReviewer.haltOnFailure, False)
        self.expect_outcome(result=SUCCESS, state_string='Validated committer and reviewer')
        rc = self.run_step()
        self.expect_property('valid_reviewers', ['WebKit Reviewer'])
        return rc


    def test_success_no_reviewer_pr(self):
        self.setup_step(ValidateCommitterAndReviewer())
        ValidateCommitterAndReviewer.get_reviewers = lambda x, pull_request, repository_url=None: []
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['webkit-reviewer'])
        self.expect_hidden(False)
        self.expect_outcome(result=SUCCESS, state_string='Validated committer, valid reviewer not found')
        return self.run_step()

    def test_success_integration(self):
        self.setup_step(ValidateCommitterAndReviewer())
        ValidateCommitterAndReviewer.get_reviewers = lambda x, pull_request, repository_url=None: ['webkit-reviewer']
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['webkit-integration'])
        self.expect_hidden(False)
        self.expect_outcome(result=SUCCESS, state_string='Validated committer and reviewer')
        return self.run_step()


    def test_failure_load_contributors_pr(self):
        self.setup_step(ValidateCommitterAndReviewer())
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['abc'])
        Contributors.load = lambda *args, **kwargs: ({}, [])
        self.expect_hidden(False)
        self.expect_outcome(result=FAILURE, state_string='Failed to get contributors information')
        return self.run_step()


    def test_failure_invalid_committer_pr(self):
        self.setup_step(ValidateCommitterAndReviewer())
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['abc'])
        self.expect_hidden(False)
        self.expect_outcome(result=FAILURE, state_string='abc does not have committer permissions')
        return self.run_step()


    def test_success_invalid_reviewer_pr(self):
        self.setup_step(ValidateCommitterAndReviewer())
        ValidateCommitterAndReviewer.get_reviewers = lambda x, pull_request, repository_url=None: ['webkit-commit-queue']
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['webkit-reviewer'])
        self.expect_hidden(False)
        self.expect_outcome(result=SUCCESS, state_string='Validated committer, valid reviewer not found')
        rc = self.run_step()
        self.expect_property('valid_reviewers', [])
        self.expect_property('invalid_reviewers', ['WebKit Committer'])
        return rc

    def test_load_contributors_from_disk(self):
        contributors = filter(lambda element: element.get('name') == 'Aakash Jain', Contributors().load_from_disk()[0])
        self.assertEqual(list(contributors)[0]['emails'][0], 'aakash_jain@apple.com')

    def test_success_pr_validators(self):
        self.setup_step(ValidateCommitterAndReviewer())
        ValidateCommitterAndReviewer.get_reviewers = lambda x, pull_request, repository_url=None: ['webkit-reviewer', 'webkit-bug-bridge']
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('remote', 'apple')
        self.expect_hidden(False)
        self.assertEqual(ValidateCommitterAndReviewer.haltOnFailure, False)
        self.expect_outcome(result=SUCCESS, state_string='Validated committer and reviewer')
        rc = self.run_step()
        self.expect_property('valid_reviewers', ['WebKit Reviewer'])
        return rc

    def test_success_pr_validators_case(self):
        self.setup_step(ValidateCommitterAndReviewer())
        ValidateCommitterAndReviewer.get_reviewers = lambda x, pull_request, repository_url=None: ['webkit-reviewer', 'Webkit-Bug-Bridge']
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('remote', 'apple')
        self.expect_hidden(False)
        self.assertEqual(ValidateCommitterAndReviewer.haltOnFailure, False)
        self.expect_outcome(result=SUCCESS, state_string='Validated committer and reviewer')
        rc = self.run_step()
        self.expect_property('valid_reviewers', ['WebKit Reviewer'])
        return rc

    def test_success_pr_validators_not_reviewer(self):
        self.setup_step(ValidateCommitterAndReviewer())
        ValidateCommitterAndReviewer.get_reviewers = lambda x, pull_request, repository_url=None: ['webkit-bug-bridge']
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('remote', 'apple')
        self.expect_hidden(False)
        self.assertEqual(ValidateCommitterAndReviewer.haltOnFailure, False)
        self.expect_outcome(result=SUCCESS, state_string='Validated committer, valid reviewer not found')
        rc = self.run_step()
        self.expect_property('valid_reviewers', [])
        return rc

    def test_success_no_pr_validators(self):
        self.setup_step(ValidateCommitterAndReviewer())
        ValidateCommitterAndReviewer.get_reviewers = lambda x, pull_request, repository_url=None: ['webkit-reviewer']
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('remote', 'security')
        self.expect_hidden(False)
        self.assertEqual(ValidateCommitterAndReviewer.haltOnFailure, False)
        self.expect_outcome(result=SUCCESS, state_string='Validated committer and reviewer')
        rc = self.run_step()
        self.expect_property('valid_reviewers', ['WebKit Reviewer'])
        return rc

    def test_failure_pr_validators(self):
        self.setup_step(ValidateCommitterAndReviewer())
        ValidateCommitterAndReviewer.get_reviewers = lambda x, pull_request, repository_url=None: ['webkit-reviewer']
        self.setProperty('github.number', '1234')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('remote', 'apple')
        self.expect_hidden(False)
        self.assertEqual(ValidateCommitterAndReviewer.haltOnFailure, False)
        self.expect_outcome(result=FAILURE, state_string="Landing changes on 'apple' remote requires validation from @webkit-bug-bridge, @rjepstein, @JonWBedard, @ryanhaddad, @mogey or @ik128484")
        return self.run_step()


class TestCheckStatusOnEWSQueues(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        CheckStatusOnEWSQueues.get_change_status = lambda cls, change_id, queue: SUCCESS
        self.setup_step(CheckStatusOnEWSQueues())
        self.expect_outcome(result=SUCCESS, state_string='mac-wk2 tests already passed')
        rc = self.run_step()
        self.expect_property('passed_mac_wk2', True)
        return rc

    def test_failure(self):
        self.setup_step(CheckStatusOnEWSQueues())
        CheckStatusOnEWSQueues.get_change_status = lambda cls, change_id, queue: FAILURE
        self.expect_outcome(result=SUCCESS, state_string='mac-wk2 tests failed')
        rc = self.run_step()
        self.expect_property('passed_mac_wk2', False)
        return rc

    def test_mac_wk2_not_finished_yet(self):
        self.setup_step(CheckStatusOnEWSQueues())
        CheckStatusOnEWSQueues.get_change_status = lambda cls, change_id, queue: None
        self.expect_outcome(result=SUCCESS, state_string="mac-wk2 tests haven't completed")
        rc = self.run_step()
        self.expect_property('passed_mac_wk2', None)
        return rc

    def test_mac_wk2_skipped(self):
        # mac-wk2 also reports skipped for a pull request labeled skip-ews, which the merge queue must still test.
        self.setup_step(CheckStatusOnEWSQueues())
        self.patch(CheckStatusOnEWSQueues, 'get_change_status', lambda cls, change_id, queue: SKIPPED)
        self.setProperty('build_relevant', True)
        self.expect_outcome(result=SUCCESS, state_string="mac-wk2 tests haven't completed")
        self.expect_property('passed_mac_wk2', None)
        return self.run_step()

    @defer.inlineCallbacks
    def test_skip_for_change_without_build_inputs(self):
        queues_checked = []
        self.patch(CheckStatusOnEWSQueues, 'get_change_status', lambda cls, change_id, queue: queues_checked.append(queue))
        self.setup_step(CheckStatusOnEWSQueues())
        self.setProperty('github.head.sha', '7496f8ecc4cc8011f19c8cc1bc7b18fe4a88a')
        self.setProperty('build_relevant', False)
        self.expect_outcome(result=SKIPPED, state_string='Skipped checking change status on other queues')
        self.expect_no_property('passed_mac_wk2')
        yield self.run_step()
        self.assertEqual(queues_checked, [])


class TestAcquireLandingLock(BuildStepMixinAdditions, unittest.TestCase):
    class OtherBuild:
        def __init__(self, buildnumber, pr_number, finished=False):
            self.properties = {'buildername': 'Unsafe-Merge-Queue', 'buildnumber': buildnumber, 'github.number': pr_number}
            self.finished = finished

        def getProperty(self, name, default=None):
            return self.properties.get(name, default)

    def setUp(self):
        self.longMessage = True
        self.patch(AcquireLandingLock, 'holder', None)
        self.patch(AcquireLandingLock, 'waiting', [])
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def setup_step(self, step, *args, **kwargs):
        super().setup_step(step, *args, **kwargs)
        self.build.finished = False

    def test_free(self):
        self.setup_step(AcquireLandingLock())
        self.expect_outcome(result=SUCCESS, state_string='Acquired landing lock')
        rc = self.run_step()
        self.assertIs(AcquireLandingLock.holder, self.build)
        self.assertEqual(AcquireLandingLock.waiting, [])
        return rc

    def test_holder_finished(self):
        AcquireLandingLock.holder = self.OtherBuild(31229, 81947, finished=True)
        self.setup_step(AcquireLandingLock())
        self.expect_outcome(result=SUCCESS, state_string='Acquired landing lock')
        rc = self.run_step()
        self.assertIs(AcquireLandingLock.holder, self.build)
        return rc

    @defer.inlineCallbacks
    def test_waits_for_holder(self):
        other = self.OtherBuild(31229, 81947)
        AcquireLandingLock.holder = other
        self.setup_step(AcquireLandingLock())
        self.expect_outcome(result=SUCCESS, state_string='Acquired landing lock')
        self.expect_log_file('stdio', 'Waiting for Unsafe-Merge-Queue build 31229 (PR #81947) to land.\nAcquired the landing lock after 0 seconds.\n')

        def other_build_lands(*args, **kwargs):
            AcquireLandingLock.release(other)
            return defer.succeed(None)

        with patch('twisted.internet.task.deferLater', other_build_lands):
            yield self.run_step()
        self.assertIs(AcquireLandingLock.holder, self.build)
        self.assertEqual(AcquireLandingLock.waiting, [])

    @defer.inlineCallbacks
    def test_waits_for_earlier_waiter(self):
        earlier = self.OtherBuild(31229, 81947)
        later = self.OtherBuild(31231, 81949)
        AcquireLandingLock.waiting = [earlier]
        self.setup_step(AcquireLandingLock())
        self.expect_outcome(result=SUCCESS, state_string='Acquired landing lock')
        self.expect_log_file('stdio', 'Waiting for Unsafe-Merge-Queue build 31229 (PR #81947) to land.\nAcquired the landing lock after 0 seconds.\n')

        def earlier_build_finishes(*args, **kwargs):
            AcquireLandingLock.waiting.append(later)
            earlier.finished = True
            return defer.succeed(None)

        with patch('twisted.internet.task.deferLater', earlier_build_finishes):
            yield self.run_step()
        self.assertIs(AcquireLandingLock.holder, self.build)
        self.assertEqual(AcquireLandingLock.waiting, [earlier, later])
        self.assertIs(AcquireLandingLock.blocker(later), self.build)

    @defer.inlineCallbacks
    def test_interrupted_while_waiting(self):
        other = self.OtherBuild(31229, 81947)
        AcquireLandingLock.holder = other
        self.setup_step(AcquireLandingLock())
        self.expect_outcome(result=CANCELLED, state_string='Stopped waiting for landing lock')
        with patch('twisted.internet.task.deferLater', lambda *_, **__: defer.Deferred()):
            d = self.run_step()
            yield self.get_nth_step(0).interrupt('stopped')
            yield d
        self.assertIs(AcquireLandingLock.holder, other)
        self.assertEqual(AcquireLandingLock.waiting, [])

    def test_release_by_other_build(self):
        other = self.OtherBuild(31229, 81947)
        AcquireLandingLock.holder = other
        AcquireLandingLock.release(self.OtherBuild(31231, 81949))
        self.assertIs(AcquireLandingLock.holder, other)
        AcquireLandingLock.release(other)
        self.assertIsNone(AcquireLandingLock.holder)


class TestPushCommitToWebKitRepo(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        GitHub.credentials = lambda user=None: ('webkit-commit-queue', 'password')
        self.patch(AcquireLandingLock, 'holder', None)
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    @defer.inlineCallbacks
    def test_success(self):
        self.setup_step(PushCommitToWebKitRepo())
        self.setProperty('remote', 'origin')
        AcquireLandingLock.holder = self.build
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'push', 'origin', 'HEAD:main'])
            .log('stdio', stdout=' 4c3bac1de151...b94dc426b331 \n')
            .exit(0),
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'rev-parse', 'HEAD'])
            .stdout('b94dc426b3318b6b5c0b2f2f0f6c3d9c7e8a1b2c\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='')
        self.expect_property('landed_hash', 'b94dc426b3318b6b5c0b2f2f0f6c3d9c7e8a1b2c')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertIsNone(AcquireLandingLock.holder)

    @defer.inlineCallbacks
    def test_success_already_pushed(self):
        self.setup_step(PushCommitToWebKitRepo())
        self.setProperty('github.number', '1234')
        self.setProperty('remote', 'origin')
        self.setProperty('retry_count', 1)
        AcquireLandingLock.holder = self.build
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: next_steps.extend(steps))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'push', 'origin', 'HEAD:main'])
            .log('stdio', stderr='Everything up-to-date\n')
            .exit(0),
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'rev-parse', 'HEAD'])
            .stdout('b94dc426b3318b6b5c0b2f2f0f6c3d9c7e8a1b2c\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='')
        self.expect_property('landed_hash', 'b94dc426b3318b6b5c0b2f2f0f6c3d9c7e8a1b2c')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertIsNone(AcquireLandingLock.holder)
        self.assertEqual([step.name for step in next_steps], ['determine-landed-identifier', 'leave-comment', 'remove-labels-from-pull-request', 'close-bugzilla-bug'])

    @expectedFailure
    def test_failure_retry(self):
        self.setup_step(PushCommitToWebKitRepo())
        self.setProperty('remote', 'origin')

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'push', 'origin', 'HEAD:main'])
            .log('stdio', stdout='Unexpected failure')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to push commit to Webkit repository')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            rc = self.run_step()
        self.expect_property('retry_count', 1)
        self.expect_property('landed_hash', None)
        return rc

    @defer.inlineCallbacks
    def test_failure_pr(self):
        self.setup_step(PushCommitToWebKitRepo())
        self.setProperty('github.number', '1234')
        self.setProperty('remote', 'origin')
        self.setProperty('retry_count', PushCommitToWebKitRepo.MAX_RETRY)
        AcquireLandingLock.holder = self.build
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'push', 'origin', 'HEAD:main'])
            .log('stdio', stdout='Unexpected failure')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to push commit to Webkit repository')
        self.expect_property('build_finish_summary', 'Failed to commit to WebKit repository')
        self.expect_property('comment_text', 'merge-queue failed to commit PR to repository. To retry, remove any blocking labels and re-apply merge-queue label')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertIsNone(AcquireLandingLock.holder)

    @defer.inlineCallbacks
    def test_failure_pr_retry(self):
        self.setup_step(PushCommitToWebKitRepo())
        self.setProperty('github.number', '1234')
        self.setProperty('remote', 'origin')
        AcquireLandingLock.holder = self.build
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: next_steps.extend(steps))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'push', 'origin', 'HEAD:main'])
            .log('stdio', stdout='remote: Internal Server Error\n')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to push commit to Webkit repository')
        self.expect_property('retry_count', 1)
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertEqual([step.name for step in next_steps], ['wait', 'push-commit-to-webkit-repo'])
        self.assertEqual(next_steps[0].duration, PushCommitToWebKitRepo.RETRY_DELAY)
        self.assertIs(AcquireLandingLock.holder, self.build)

    def test_failure_pr_retry_clears_build_summary(self):
        self.setup_step(PushCommitToWebKitRepo())
        self.setProperty('github.number', '1234')
        self.setProperty('remote', 'origin')
        self.setProperty('build_summary', 'Ignored pre-existing failure: test.html')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'push', 'origin', 'HEAD:main'])
            .log('stdio', stdout='Unexpected failure')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to push commit to Webkit repository')
        self.expect_property('retry_count', 1)
        self.expect_property('build_summary', '')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()


class TestBlockPullRequest(BuildStepMixinAdditions, unittest.TestCase):
    ORIGINAL_SHA = '7e3d2544765cd24e1e00607501a81e89fe5ed152'
    PUSHED_SHA = '5115b9c4eb5a501dac86f86ec13fc45b8b71515b'
    UPDATED_SHA = 'f9d8a141822ec3edd8980175a8acd10093f5afea'

    def setUp(self):
        self.longMessage = True
        self.label_changes = []
        self.patch(BlockPullRequest, 'remove_labels', lambda step, pr_number, labels=None, repository_url=None: self.label_changes.append(('remove', pr_number, labels)) or True)
        self.patch(BlockPullRequest, 'add_label', lambda step, pr_number, label, repository_url=None: self.label_changes.append(('add', pr_number, label)) or True)
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configure_step(self, pr_head_sha, pushed_head_sha=None):
        self.patch(BlockPullRequest, 'get_pr_json', lambda step, pr_number, repository_url=None, retry=0: {'number': int(pr_number), 'head': {'sha': pr_head_sha}})
        self.setup_step(BlockPullRequest())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.sha', self.ORIGINAL_SHA)
        if pushed_head_sha:
            self.setProperty('pushed_head_sha', pushed_head_sha)

    def expect_blocked(self):
        self.assertEqual(self.label_changes, [
            ('remove', '1234', [GitHub.MERGE_QUEUE_LABEL, GitHub.UNSAFE_MERGE_QUEUE_LABEL, GitHub.REQUEST_MERGE_QUEUE_LABEL]),
            ('add', '1234', GitHub.BLOCKED_LABEL),
        ])

    @defer.inlineCallbacks
    def test_success(self):
        self.configure_step(self.ORIGINAL_SHA)
        self.expect_outcome(result=SUCCESS, state_string="Added 'merging-blocked' label to pull request")
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.expect_blocked()

    @defer.inlineCallbacks
    def test_success_after_pushing_to_pull_request_branch(self):
        self.configure_step(self.PUSHED_SHA, pushed_head_sha=self.PUSHED_SHA)
        self.expect_outcome(result=SUCCESS, state_string="Added 'merging-blocked' label to pull request")
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.expect_blocked()

    @defer.inlineCallbacks
    def test_skipped_pull_request_updated(self):
        self.configure_step(self.UPDATED_SHA, pushed_head_sha=self.PUSHED_SHA)
        self.expect_outcome(result=SKIPPED, state_string='finished (skipped)')
        self.expect_log_file('stdio', f'Skipping this step as hash {self.UPDATED_SHA} is outdated.\n')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertEqual(self.label_changes, [])


class TestDetermineLabelOwner(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success_merge_queue(self):
        self.setup_step(DetermineLabelOwner())
        self.setProperty('github.number', 17518)
        self.setProperty('buildername', 'Merge-Queue')
        response = {"data": {
                    "repository": {
                        "pullRequest": {
                            "timelineItems": {
                                "nodes": [
                                    {
                                        "actor": {
                                            "login": "JonWBedard"
                                        },
                                        "label": {
                                            "name": "safe-merge-queue"
                                        },
                                        "createdAt": "2023-09-07T00:24:06Z"
                                    },
                                    {
                                        "actor": {
                                            "login": "webkit-ews-buildbot"
                                        },
                                        "label": {
                                            "name": "merge-queue"
                                        },
                                        "createdAt": "2023-09-11T20:53:23Z"}]}}}}}
        GitHubMixin.query_graph_ql = lambda self, query: response
        self.expect_outcome(result=SUCCESS, state_string='Owner of PR 17518 determined to be JonWBedard\n')
        self.run_step()
        self.expect_property('owners', ['JonWBedard'])

    def run_unsafe_merge_queue(self, base_ref, label_events):
        self.setup_step(DetermineLabelOwner())
        self.setProperty('github.number', 17518)
        self.setProperty('github.base.ref', base_ref)
        self.setProperty('buildername', 'Unsafe-Merge-Queue')
        nodes = [{'actor': {'login': login}, 'label': {'name': label}, 'createdAt': '2026-12-09T00:00:00Z'} for login, label in label_events]
        response = {'data': {'repository': {'pullRequest': {'timelineItems': {'nodes': nodes}}}}}
        GitHubMixin.query_graph_ql = lambda self, query: response

    def test_unsafe_merge_queue_takes_merge_queue_label_on_feature_branch(self):
        self.run_unsafe_merge_queue('swift-adoption-experiments', [('JonWBedard', 'merge-queue')])
        self.expect_outcome(result=SUCCESS, state_string='Owner of PR 17518 determined to be JonWBedard\n')
        self.run_step()
        self.expect_property('owners', ['JonWBedard'])

    def test_unsafe_merge_queue_prefers_unsafe_merge_queue_label_on_feature_branch(self):
        self.run_unsafe_merge_queue('swift-adoption-experiments', [('JonWBedard', 'merge-queue'), ('aj062', 'unsafe-merge-queue')])
        self.expect_outcome(result=SUCCESS, state_string='Owner of PR 17518 determined to be aj062\n')
        self.run_step()
        self.expect_property('owners', ['aj062'])

    def test_unsafe_merge_queue_ignores_merge_queue_label_on_main(self):
        self.run_unsafe_merge_queue('main', [('JonWBedard', 'merge-queue')])
        self.expect_outcome(result=FAILURE, state_string='Unable to determine owner of PR 17518\n')
        self.run_step()

    def test_failure(self):
        self.setup_step(DetermineLabelOwner())
        self.setProperty('github.number', 17518)
        self.setProperty('buildername', 'Merge-Queue')
        response = {"data": {
                    "repository": {
                        "pullRequest": {
                            "timelineItems": {
                                "nodes": [
                                    {
                                        "actor": {
                                            "login": "JonWBedard"
                                        },
                                        "label": {
                                            "name": "Tools / Tests"
                                        },
                                        "createdAt": "2023-09-07T00:24:06Z"
                                    },
                                    {
                                        "actor": {
                                            "login": "webkit-commit-queue"
                                        },
                                        "label": {
                                            "name": "merging-blocked"
                                        },
                                        "createdAt": "2023-09-11T20:53:23Z"}]}}}}}
        GitHubMixin.query_graph_ql = lambda self, query: response
        self.expect_outcome(result=FAILURE, state_string="Unable to determine owner of PR 17518\n")
        self.run_step()

    @classmethod
    def mock_sleep(cls):
        return patch('twisted.internet.task.deferLater', lambda *_, **__: None)

    @defer.inlineCallbacks
    def test_github_api_returns_none(self):
        with self.mock_sleep():
            self.setup_step(DetermineLabelOwner())
            self.setProperty('github.number', 17518)
            self.setProperty('buildername', 'Merge-Queue')
            GitHubMixin.query_graph_ql = lambda self, query: None
            next_steps = []
            self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
            self.expect_outcome(result=FAILURE, state_string='Unable to determine owner of PR 17518\n')
            yield self.run_step()
            self.assertTrue(any(isinstance(step, RemoveLabelsFromPullRequest) for step in next_steps))

    @defer.inlineCallbacks
    def test_github_api_returns_false(self):
        with self.mock_sleep():
            self.setup_step(DetermineLabelOwner())
            self.setProperty('github.number', 17518)
            self.setProperty('buildername', 'Merge-Queue')
            GitHubMixin.query_graph_ql = lambda self, query: False
            next_steps = []
            self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
            self.expect_outcome(result=FAILURE, state_string='Unable to determine owner of PR 17518\n')
            yield self.run_step()
            self.assertTrue(any(isinstance(step, RemoveLabelsFromPullRequest) for step in next_steps))

    @defer.inlineCallbacks
    def test_graphql_errors_response(self):
        with self.mock_sleep():
            self.setup_step(DetermineLabelOwner())
            self.setProperty('github.number', 17518)
            self.setProperty('buildername', 'Merge-Queue')
            GitHubMixin.query_graph_ql = lambda self, query: {'errors': [{'message': 'API rate limit exceeded'}]}
            next_steps = []
            self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
            self.expect_outcome(result=FAILURE, state_string='Unable to determine owner of PR 17518\n')
            yield self.run_step()
            self.assertTrue(any(isinstance(step, RemoveLabelsFromPullRequest) for step in next_steps))

    def test_safe_merge_queue_sets_base_ref(self):
        self.setup_step(DetermineLabelOwner())
        self.setProperty('buildername', 'Safe-Merge-Queue')
        self.setProperty('list_of_prs', [17519])
        self.setProperty('all_pr_data', [{'node': {
            'number': 17519,
            'title': 'Fix a bug in WPE',
            'baseRefName': 'webkitglib/2.46',
            'commits': {'nodes': [{'commit': {
                'commitUrl': 'https://github.com/WebKit/WebKit/commit/7496f8ecc4cc8011f19c8cc1bc7b18fe4a88ad5c'
            }}]},
        }}])
        response = {'data': {'repository': {'pullRequest': {'timelineItems': {'nodes': [{
            'actor': {'login': 'csaavedra'},
            'label': {'name': 'safe-merge-queue'},
            'createdAt': '2024-01-01T00:00:00Z',
        }]}}}}}
        GitHubMixin.query_graph_ql = lambda self, query: response
        Contributors.load = lambda *args, **kwargs: ({}, [])
        self.expect_outcome(result=SUCCESS, state_string='Owner of PR 17519 determined to be csaavedra\n')
        self.run_step()
        self.expect_property('github.base.ref', 'webkitglib/2.46')


class TestDetermineLandedIdentifier(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def mock_commits_webkit_org(self, identifier=None):
        return patch('ews-build.steps.TwistedAdditions.request', lambda *args, **kwargs: TwistedAdditions.Response(
            status_code=200,
            content=json.dumps(dict(identifier=identifier) if identifier else dict(status='Not Found')).encode('utf-8'),
        ))

    @classmethod
    def mock_sleep(cls):
        return patch('twisted.internet.task.deferLater', lambda *_, **__: None)

    @defer.inlineCallbacks
    def test_success_pr(self):
        with self.mock_commits_webkit_org(), self.mock_sleep():
            self.setup_step(DetermineLandedIdentifier())
            self.setProperty('landed_hash', '14dbf1155cf5d6a7b8c9d0e1f2a3b4c5d6e7f809')
            self.setProperty('github.number', '1234')
            self.expectRemoteCommands(
                ExpectShell(workdir='wkdir',
                            timeout=300,
                            log_environ=False,
                            command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log -1 --format=%B | sed 's/^Canonical link:/Canonical-link:/' | git -c trailer.Canonical-link.key=Canonical-link -c trailer.Identifier.key=Identifier -c trailer.git-svn-id.key=git-svn-id interpret-trailers --parse --no-divider | grep 'Canonical-link: https://commits\\.webkit\\.org/'"])
                .log('stdio', stdout='Canonical-link: https://commits.webkit.org/220797@main\n')
                .exit(0),
            )
            self.expect_outcome(result=SUCCESS, state_string='Identifier: 220797@main')
            self.expect_property('comment_text', 'Committed 220797@main (14dbf1155cf5): <https://commits.webkit.org/220797@main>\n\nReviewed commits have been landed. Closing PR #1234 and removing active labels.')
            self.expect_property('build_summary', 'Committed 220797@main')
            with current_hostname(EWS_BUILD_HOSTNAMES[0]):
                yield self.run_step()

    @defer.inlineCallbacks
    def test_success_gardening_pr(self):
        with self.mock_commits_webkit_org(), self.mock_sleep():
            self.setup_step(DetermineLandedIdentifier())
            self.setProperty('landed_hash', '5dc27962b4c5')
            self.setProperty('github.number', '1234')
            self.setProperty('is_test_gardening', True)
            self.expectRemoteCommands(
                ExpectShell(workdir='wkdir',
                            timeout=300,
                            log_environ=False,
                            command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log -1 --format=%B | sed 's/^Canonical link:/Canonical-link:/' | git -c trailer.Canonical-link.key=Canonical-link -c trailer.Identifier.key=Identifier -c trailer.git-svn-id.key=git-svn-id interpret-trailers --parse --no-divider | grep 'Canonical-link: https://commits\\.webkit\\.org/'"])
                .log('stdio', stdout='Canonical-link: https://commits.webkit.org/249903@main\n')
                .exit(0),
            )
            self.expect_outcome(result=SUCCESS, state_string='Identifier: 249903@main')
            with current_hostname(EWS_BUILD_HOSTNAMES[0]):
                yield self.run_step()

        self.expect_property('comment_text', 'Test gardening commit 249903@main (5dc27962b4c5): <https://commits.webkit.org/249903@main>\n\nReviewed commits have been landed. Closing PR #1234 and removing active labels.')
        self.expect_property('build_summary', 'Committed 249903@main')

    @defer.inlineCallbacks
    def test_success_pr_fallback(self):
        with self.mock_commits_webkit_org(identifier='220797@main'), self.mock_sleep():
            self.setup_step(DetermineLandedIdentifier())
            self.setProperty('landed_hash', '5dc27962b4c5')
            self.setProperty('github.number', '1234')
            self.expectRemoteCommands(
                ExpectShell(workdir='wkdir',
                            timeout=300,
                            log_environ=False,
                            command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log -1 --format=%B | sed 's/^Canonical link:/Canonical-link:/' | git -c trailer.Canonical-link.key=Canonical-link -c trailer.Identifier.key=Identifier -c trailer.git-svn-id.key=git-svn-id interpret-trailers --parse --no-divider | grep 'Canonical-link: https://commits\\.webkit\\.org/'"])
                .log('stdio', stdout='')
                .exit(1),
            )
            self.expect_outcome(result=SUCCESS, state_string='Identifier: 220797@main')
            with current_hostname(EWS_BUILD_HOSTNAMES[0]):
                yield self.run_step()

        self.expect_property('comment_text', 'Committed 220797@main (5dc27962b4c5): <https://commits.webkit.org/220797@main>\n\nReviewed commits have been landed. Closing PR #1234 and removing active labels.')
        self.expect_property('build_summary', 'Committed 220797@main')

    @defer.inlineCallbacks
    def test_pr_no_identifier(self):
        with self.mock_commits_webkit_org(), self.mock_sleep():
            self.setup_step(DetermineLandedIdentifier())
            self.setProperty('landed_hash', '5dc27962b4c5a1b2c3d4e5f60718293a4b5c6d7e')
            self.setProperty('github.number', '1234')
            self.expectRemoteCommands(
                ExpectShell(workdir='wkdir',
                            timeout=300,
                            log_environ=False,
                            command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log -1 --format=%B | sed 's/^Canonical link:/Canonical-link:/' | git -c trailer.Canonical-link.key=Canonical-link -c trailer.Identifier.key=Identifier -c trailer.git-svn-id.key=git-svn-id interpret-trailers --parse --no-divider | grep 'Canonical-link: https://commits\\.webkit\\.org/'"])
                .log('stdio', stdout='')
                .exit(1),
            )
            self.expect_outcome(result=FAILURE, state_string='Failed to determine identifier')
            self.expect_property('comment_text', 'Committed ? (5dc27962b4c5): <https://commits.webkit.org/5dc27962b4c5a1b2c3d4e5f60718293a4b5c6d7e>\n\nReviewed commits have been landed. Closing PR #1234 and removing active labels.')
            self.expect_property('build_summary', 'Committed 5dc27962b4c5')
            with current_hostname(EWS_BUILD_HOSTNAMES[0]):
                yield self.run_step()


class TestConfigureBuild(BuildStepMixinAdditions, unittest.TestCase):
    HASH = '7496f8ec5a3ba2ee4b6f5e9e2e0f8b9c0d1e2f3a'

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(ConfigureBuild(
            platform='mac-sequoia', configuration='release', architectures=['arm64'],
            buildOnly=False, triggers=None, remotes=None, additionalArguments=None,
        ))

    def test_pull_request(self):
        self.configureStep()
        self.setProperty('github.number', 1234)
        self.setProperty('github.head.sha', self.HASH)
        self.setProperty('project', 'WebKit/WebKit')
        self.expect_outcome(result=SUCCESS, state_string='Configured build')
        rc = self.run_step()
        self.expect_property('change_id', '7496f8ec')
        self.expect_property('remote', 'origin')
        self.expect_property('sensitive', False)
        return rc

    def test_pull_request_against_secret_remote(self):
        self.configureStep()
        self.setProperty('github.number', 1234)
        self.setProperty('github.head.sha', self.HASH)
        self.setProperty('project', 'WebKit/WebKit-security')
        self.expect_outcome(result=SUCCESS, state_string='Configured build')
        rc = self.run_step()
        self.expect_property('change_id', '7496f8ec')
        self.expect_property('remote', 'security')
        self.expect_property('sensitive', True)
        return rc

    def test_pull_request_against_experiments_remote(self):
        self.configureStep()
        self.setProperty('github.number', 1234)
        self.setProperty('github.head.sha', self.HASH)
        self.setProperty('project', 'WebKit/WebKit-experiments')
        self.expect_outcome(result=SUCCESS, state_string='Configured build')
        rc = self.run_step()
        self.expect_property('change_id', '7496f8ec')
        self.expect_property('remote', 'experiments')
        self.expect_property('sensitive', True)
        return rc

    def test_no_pull_request(self):
        self.configureStep()
        self.expect_outcome(result=SUCCESS, state_string='Configured build')
        rc = self.run_step()
        self.expect_property('change_id', None)
        return rc

    def test_pull_request_without_hash(self):
        self.configureStep()
        self.setProperty('github.number', 1234)
        self.setProperty('project', 'WebKit/WebKit')
        self.assertEqual(ConfigureBuild.haltOnFailure, True)
        self.expect_outcome(result=FAILURE, state_string='Failed to determine change_id (failure)')
        return self.run_step()

    def test_pull_request_without_pr_details(self):
        self.configureStep()
        self.patch(ConfigureBuild, 'add_pr_details', lambda self: defer.succeed(None))
        self.setProperty('github.number', 1234)
        self.setProperty('github.head.sha', self.HASH)
        self.setProperty('project', 'WebKit/WebKit')
        self.expect_outcome(result=FAILURE, state_string='Failed to determine change_id (failure)')
        return self.run_step()


class TestCheckOutSource(BuildStepMixinAdditions, unittest.TestCase):
    ENV = dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password')

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    @skipTest("This should be expectedFailure, except https://github.com/twisted/twisted/issues/10969")
    def test_success(self):
        self.setup_step(CheckOutSource())
        self.setProperty('project', 'WebKit/WebKit')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', '--version'],
            )
            .log('stdio', stdout='git version 2.32.3 (Apple Git-135)\n').exit(0),
            Expect(
                'stat', dict(
                    file='wkdir/.buildbot-patched',
                    log_environ=False,
                ),
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', 'clean', '-f', '-f', '-d', '-x'],
            ).exit(0),
            Expect(
                'listdir', dict(
                    dir='wkdir',
                    timeout=7200,
                    log_environ=False,
                ),
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', 'clone', 'https://github.com/WebKit/WebKit.git', '.', '--progress'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', 'rev-parse', 'HEAD'],
            )
            .log('stdio', stdout='3b84731a5f6a0a38b6f48a16ab927e5dbcb5c770\n').exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', 'remote', 'set-url', '--push', 'origin', 'PUSH_DISABLED_BY_ADMIN'],
            ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Cleaned and updated working directory')
        return self.run_step()

    @skipTest("This should be expectedFailure, except https://github.com/twisted/twisted/issues/10969")
    def test_success_merge_queue(self):
        self.setup_step(CheckOutSource())
        self.setProperty('project', 'WebKit/WebKit')
        self.setProperty('buildername', 'Merge-Queue')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', '--version'],
            )
            .log('stdio', stdout='git version 2.32.3 (Apple Git-135)\n').exit(0),
            Expect(
                'stat', dict(
                    file='wkdir/.buildbot-patched',
                    log_environ=False,
                ),
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', 'clean', '-f', '-f', '-d', '-x'],
            ).exit(0),
            Expect(
                'listdir', dict(
                    dir='wkdir',
                    timeout=7200,
                    log_environ=False,
                ),
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', 'clone', 'https://github.com/WebKit/WebKit.git', '.', '--progress'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', 'rev-parse', 'HEAD'],
            )
            .log('stdio', stdout='3b84731a5f6a0a38b6f48a16ab927e5dbcb5c770\n').exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Cleaned and updated working directory')
        return self.run_step()

    @skipTest("This should be expectedFailure, except https://github.com/twisted/twisted/issues/10969")
    def test_success_security(self):
        self.setup_step(CheckOutSource())
        self.setProperty('project', 'WebKit/WebKit-security')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', '--version'],
            )
            .log('stdio', stdout='git version 2.32.3 (Apple Git-135)\n').exit(0),
            Expect(
                'stat', dict(
                    file='wkdir/.buildbot-patched',
                    log_environ=False,
                ),
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', 'clean', '-f', '-f', '-d', '-x'],
            ).exit(0),
            Expect(
                'listdir', dict(
                    dir='wkdir',
                    timeout=7200,
                    log_environ=False,
                ),
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', 'clone', 'https://github.com/WebKit/WebKit.git', '.', '--progress'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', 'rev-parse', 'HEAD'],
            )
            .log('stdio', stdout='3b84731a5f6a0a38b6f48a16ab927e5dbcb5c770\n').exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', 'remote', 'set-url', '--push', 'origin', 'PUSH_DISABLED_BY_ADMIN'],
            ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Cleaned and updated working directory')
        return self.run_step()

    @skipTest("This should be expectedFailure, except https://github.com/twisted/twisted/issues/10969")
    def test_failure(self):
        self.setup_step(CheckOutSource())
        self.setProperty('project', 'WebKit/WebKit')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', '--version'],
            )
            .log('stdio', stdout='git version 2.32.3 (Apple Git-135)\n').exit(0),
            Expect(
                'stat', dict(
                    file='wkdir/.buildbot-patched',
                    log_environ=False,
                ),
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', 'clean', '-f', '-f', '-d', '-x'],
            ).exit(0),
            Expect(
                'listdir', dict(
                    dir='wkdir',
                    timeout=7200,
                    log_environ=False,
                ),
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=7200,
                log_environ=False,
                env=self.ENV,
                command=['git', 'clone', 'https://github.com/WebKit/WebKit.git', '.', '--progress'],
            ).exit(1),
            Expect(
                'rmdir', dict(
                    dir='wkdir',
                    timeout=7200,
                    log_environ=False,
                ),
            )
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to updated working directory')
        return self.run_step()


class TestShowWebKitVersion(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self, platform):
        self.setup_step(ShowWebKitVersion())
        self.setProperty('platform', platform)

    def test_version_for_wpe(self):
        self.configureStep('wpe')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=60,
                        log_environ=False,
                        command=['grep', 'SET_PROJECT_VERSION', 'Source/cmake/OptionsWPE.cmake'])
            .log('stdio', stdout='SET_PROJECT_VERSION(2 53 3)\n')
            .exit(0),
        )
        # GLibPort uploads the port release rather than the OS version, and drops the micro version.
        self.expect_outcome(result=SUCCESS, state_string='WebKit version: 2.53')
        rc = self.run_step()
        self.expect_property('webkit_version', '2.53')
        return rc

    def test_version_for_gtk(self):
        self.configureStep('gtk')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=60,
                        log_environ=False,
                        command=['grep', 'SET_PROJECT_VERSION', 'Source/cmake/OptionsGTK.cmake'])
            .log('stdio', stdout='SET_PROJECT_VERSION(2 48 0)\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='WebKit version: 2.48')
        rc = self.run_step()
        self.expect_property('webkit_version', '2.48')
        return rc

    def test_a_missing_options_file_does_not_fail_the_build(self):
        # grep exits 1 when there is nothing to find, so the step reports that honestly. The version
        # is best effort, so flunkOnFailure keeps it off the build's verdict.
        self.configureStep('gtk')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=60,
                        log_environ=False,
                        command=['grep', 'SET_PROJECT_VERSION', 'Source/cmake/OptionsGTK.cmake'])
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to find WebKit version')
        rc = self.run_step()
        self.assertIsNone(self.get_nth_step(0).getProperty('webkit_version'))
        self.assertFalse(ShowWebKitVersion.flunkOnFailure)
        self.assertFalse(ShowWebKitVersion.haltOnFailure)
        return rc

    def test_the_step_is_skipped_on_a_platform_that_has_no_project_version(self):
        # Only the GLib ports keep a version in the checkout, and doStepIf decides that. It is also
        # called from hideStepIf, so anything it raises surfaces as a buildbot error, not a red step.
        self.configureStep('mac')
        self.expectRemoteCommands()
        self.expect_outcome(result=SKIPPED, state_string='Failed to find WebKit version')
        rc = self.run_step()
        self.assertIsNone(self.get_nth_step(0).getProperty('webkit_version'))
        return rc

    def test_apple_platforms_do_not_run_it(self):
        self.configureStep('mac')
        self.expectRemoteCommands()
        self.expect_outcome(result=SKIPPED)
        return self.run_step()


class TestShowIdentifier(BuildStepMixinAdditions, unittest.TestCase):
    class MockPreviousStep(object):
        def __init__(self):
            self.text = None
            self.url = None

        def addURL(self, text, url):
            self.text = text
            self.url = url

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_records_commit_timestamp(self):
        previous_steps = {
            CheckOutSpecificRevision.name: self.MockPreviousStep(),
            CheckOutSource.name: self.MockPreviousStep(),
        }
        ShowIdentifier.getLastBuildStepByName = lambda _, name: previous_steps.get(name, self.MockPreviousStep())
        self.setup_step(ShowIdentifier())
        self.setProperty('ews_revision', '51a6aec9f664')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/git-webkit', 'find', '51a6aec9f664', '--json'])
            .log('stdio', stdout=json.dumps({'identifier': '233175@main', 'timestamp': 1599031200}))
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Identifier: 233175@main')
        rc = self.run_step()
        self.expect_property('identifier', '233175@main')
        self.expect_property('commit_timestamp', 1599031200)
        return rc

    def test_no_commit_timestamp_when_absent(self):
        ShowIdentifier.getLastBuildStepByName = lambda _, name: self.MockPreviousStep()
        self.setup_step(ShowIdentifier())
        self.setProperty('ews_revision', '51a6aec9f664')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/git-webkit', 'find', '51a6aec9f664', '--json'])
            .log('stdio', stdout=json.dumps({'identifier': '233175@main'}))
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Identifier: 233175@main')
        rc = self.run_step()
        self.assertIsNone(self.get_nth_step(0).getProperty('commit_timestamp'))
        return rc

    def test_output_that_is_not_json_does_not_fail_the_step(self):
        ShowIdentifier.getLastBuildStepByName = lambda _, name: self.MockPreviousStep()
        self.setup_step(ShowIdentifier())
        self.setProperty('ews_revision', '51a6aec9f664')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/git-webkit', 'find', '51a6aec9f664', '--json'])
            .log('stdio', stdout='Identifier: 233175@main\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Failed to find identifier')
        rc = self.run_step()
        self.assertIsNone(self.get_nth_step(0).getProperty('identifier'))
        self.assertIsNone(self.get_nth_step(0).getProperty('commit_timestamp'))
        return rc

    @expectedFailure
    def test_success(self):
        previous_steps = {
            CheckOutSpecificRevision.name: self.MockPreviousStep(),
            CheckOutSource.name: self.MockPreviousStep(),
        }
        ShowIdentifier.getLastBuildStepByName = lambda _, name: previous_steps.get(name, self.MockPreviousStep())
        self.setup_step(ShowIdentifier())
        self.setProperty('ews_revision', '51a6aec9f664')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/git-webkit', 'find', '51a6aec9f664', '--json'])
            .log('stdio', stdout=json.dumps({'identifier': '233175@main'}))
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Identifier: 233175@main')
        rc = self.run_step()
        self.expect_property('identifier', '233175@main')
        self.assertEqual(previous_steps[CheckOutSpecificRevision.name].text, 'Updated to 233175@main')
        self.assertEqual(previous_steps[CheckOutSpecificRevision.name].url, 'https://commits.webkit.org/233175@main')
        self.assertEqual(previous_steps[CheckOutSource.name].text, None)
        self.assertEqual(previous_steps[CheckOutSource.name].url, None)
        return rc

    @expectedFailure
    def test_success_pull_request(self):
        previous_steps = {
            CheckOutSpecificRevision.name: self.MockPreviousStep(),
            CheckOutSource.name: self.MockPreviousStep(),
        }
        ShowIdentifier.getLastBuildStepByName = lambda _, name: previous_steps.get(name, self.MockPreviousStep())
        self.setup_step(ShowIdentifier())
        self.setProperty('got_revision', '51a6aec9f664')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/git-webkit', 'find', '51a6aec9f664', '--json'])
            .log('stdio', stdout=json.dumps({'identifier': '233175@main'}))
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Identifier: 233175@main')
        rc = self.run_step()
        self.expect_property('identifier', '233175@main')
        self.assertEqual(previous_steps[CheckOutSpecificRevision.name].text, None)
        self.assertEqual(previous_steps[CheckOutSpecificRevision.name].url, None)
        self.assertEqual(previous_steps[CheckOutSource.name].text, 'Updated to 233175@main')
        self.assertEqual(previous_steps[CheckOutSource.name].url, 'https://commits.webkit.org/233175@main')
        return rc

    def test_prioritized(self):
        self.setup_step(ShowIdentifier())
        self.setProperty('ews_revision', '51a6aec9f664')
        self.setProperty('got_revision', '9f66451a6aec')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/git-webkit', 'find', '51a6aec9f664', '--json'])
            .log('stdio', stdout=json.dumps({'identifier': '233175@main'}))
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Identifier: 233175@main')
        rc = self.run_step()
        self.expect_property('identifier', '233175@main')
        return rc

    def test_failure(self):
        self.setup_step(ShowIdentifier())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/git-webkit', 'find', 'HEAD', '--json'])
            .log('stdio', stdout='Unexpected failure')
            .exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to find identifier')
        return self.run_step()


class TestInstallHooks(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_no_remote(self):
        self.setup_step(InstallHooks())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=30,
                        log_environ=False,
                        command=['git', 'config', 'include.path', '../metadata/git_config_extension'])
            .log('stdio', stdout='Unexpected failure').exit(0),
            ExpectShell(workdir='wkdir',
                        timeout=30,
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/git-webkit', 'install-hooks', 'pre-push', '--mode', 'no-radar'])
            .log('stdio', stdout='Unexpected failure').exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Installed hooks to checkout')
        return self.run_step()

    def test_unknown_remote(self):
        self.setup_step(InstallHooks())
        self.setProperty('github.head.repo.full_name', 'JonWBedard/WebKit-igalia')
        self.setProperty('project', 'Igalia/WebKit')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=30,
                        log_environ=False,
                        command=['git', 'config', 'include.path', '../metadata/git_config_extension'])
            .log('stdio', stdout='Unexpected failure').exit(0),
            ExpectShell(workdir='wkdir',
                        timeout=30,
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/git-webkit', 'install-hooks', 'pre-push', '--mode', 'no-radar'])
            .log('stdio', stdout='Unexpected failure').exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Installed hooks to checkout')
        return self.run_step()

    def test_origin_remote(self):
        self.setup_step(InstallHooks())
        self.setProperty('github.head.repo.full_name', 'JonWBedard/WebKit')
        self.setProperty('project', 'WebKit/WebKit')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=30,
                        log_environ=False,
                        command=['git', 'config', 'include.path', '../metadata/git_config_extension'])
            .log('stdio', stdout='Unexpected failure').exit(0),
            ExpectShell(workdir='wkdir',
                        timeout=30,
                        log_environ=False,
                        command=[
                            'python3', 'Tools/Scripts/git-webkit',
                            'install-hooks', 'pre-push', '--mode', 'no-radar',
                            '--level', 'github.com:JonWBedard/WebKit=0',
                        ])
            .log('stdio', stdout='Unexpected failure').exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Installed hooks to checkout')
        return self.run_step()

    def test_apple_remote(self):
        self.setup_step(InstallHooks())
        self.setProperty('github.head.repo.full_name', 'JonWBedard/WebKit-security')
        self.setProperty('project', 'WebKit/WebKit-security')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=30,
                        log_environ=False,
                        command=['git', 'config', 'include.path', '../metadata/git_config_extension'])
            .log('stdio', stdout='Unexpected failure').exit(0),
            ExpectShell(workdir='wkdir',
                        timeout=30,
                        log_environ=False,
                        command=[
                            'python3', 'Tools/Scripts/git-webkit',
                            'install-hooks', 'pre-push', '--mode', 'no-radar',
                            '--level', 'github.com:JonWBedard/WebKit-security=1',
                        ])
            .log('stdio', stdout='Unexpected failure').exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Installed hooks to checkout')
        return self.run_step()

    def test_experiments_remote(self):
        self.setup_step(InstallHooks())
        self.setProperty('github.head.repo.full_name', 'JonWBedard/WebKit-experiments')
        self.setProperty('project', 'WebKit/WebKit-experiments')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=30,
                        log_environ=False,
                        command=['git', 'config', 'include.path', '../metadata/git_config_extension'])
            .log('stdio', stdout='Unexpected failure').exit(0),
            ExpectShell(workdir='wkdir',
                        timeout=30,
                        log_environ=False,
                        command=[
                            'python3', 'Tools/Scripts/git-webkit',
                            'install-hooks', 'pre-push', '--mode', 'no-radar',
                            '--level', 'github.com:JonWBedard/WebKit-experiments=1',
                        ])
            .log('stdio', stdout='Unexpected failure').exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Installed hooks to checkout')
        return self.run_step()

    def test_failure(self):
        self.setup_step(InstallHooks())
        self.setProperty('github.head.repo.full_name', 'JonWBedard/WebKit')
        self.setProperty('project', 'WebKit/WebKit')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=30,
                        log_environ=False,
                        command=['git', 'config', 'include.path', '../metadata/git_config_extension'])
            .log('stdio', stdout='Unexpected failure').exit(0),
            ExpectShell(workdir='wkdir',
                        timeout=30,
                        log_environ=False,
                        command=[
                            'python3', 'Tools/Scripts/git-webkit',
                            'install-hooks', 'pre-push', '--mode', 'no-radar',
                            '--level', 'github.com:JonWBedard/WebKit=0',
                        ])
            .log('stdio', stdout='Unexpected failure').exit(2),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to install hooks to checkout')
        return self.run_step()


class TestSetCredentialHelper(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(SetCredentialHelper())
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                command=['git', 'config', '--global', 'credential.helper', '!echo_credentials() { sleep 1; echo "username=${GIT_USER}"; echo "password=${GIT_PASSWORD}"; }; echo_credentials'],
            ).exit(0),
        )
        self.expect_outcome(result=SUCCESS)
        return self.run_step()


class TestFetchBranches(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_success(self):
        self.setup_step(FetchBranches())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        command=['git', 'fetch', 'origin', '--prune'])
            .log('stdio', stdout='   fb192c1de607..afb17ed1708b  main       -> origin/main\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS)
        return self.run_step()

    def test_success_remote(self):
        GitHub.credentials = lambda user=None: ('webkit-commit-queue', 'password')
        self.setup_step(FetchBranches())
        self.setProperty('project', 'WebKit/WebKit-security')
        self.setProperty('remote', 'security')
        env = dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password')

        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=env,
                command=['git', 'fetch', 'origin', '--prune'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=env,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'git remote add security https://github.com/WebKit/WebKit-security.git || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=env,
                command=['git', 'remote', 'set-url', 'security', 'https://github.com/WebKit/WebKit-security.git'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=env,
                command=['git', 'fetch', 'security', '--prune'],
            ).exit(0),
        )
        self.expect_outcome(result=SUCCESS)
        return self.run_step()

    def test_failure(self):
        self.setup_step(FetchBranches())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        timeout=300,
                        log_environ=False,
                        command=['git', 'fetch',  'origin', '--prune'])
            .log('stdio', stdout="fatal: unable to access 'https://github.com/WebKit/WebKit/': Could not resolve host: github.com\n")
            .exit(2),
        )
        self.expect_outcome(result=FAILURE)
        return self.run_step()


class TestValidateRemote(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_no_pull_request(self):
        self.setup_step(ValidateRemote())
        self.expect_outcome(result=SKIPPED, state_string='finished (skipped)')
        return self.run_step()

    def test_origin(self):
        self.setup_step(ValidateRemote())
        self.setProperty('remote', 'origin')
        self.expect_outcome(result=SKIPPED, state_string='finished (skipped)')
        return self.run_step()

    def test_success(self):
        self.setup_step(ValidateRemote())
        self.setProperty('remote', 'security')
        self.setProperty('github.base.ref', 'safari-000-branch')
        self.setProperty('github.number', '1234')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                command=['git', 'merge-base', '--is-ancestor', 'remotes/security/safari-000-branch', 'remotes/origin/safari-000-branch'],
            ).exit(1),
        )
        self.expect_outcome(result=SUCCESS, state_string="Verified 'WebKit/WebKit' does not own 'safari-000-branch'")
        return self.run_step()

    def test_failure(self):
        self.setup_step(ValidateRemote())
        self.setProperty('remote', 'security')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.number', '1234')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                command=['git', 'merge-base', '--is-ancestor', 'remotes/security/main', 'remotes/origin/main'],
            ).exit(0),
        )
        self.expect_outcome(result=FAILURE, state_string="Cannot land on 'main', it is owned by 'WebKit/WebKit'")
        rc = self.run_step()
        self.expect_property('comment_text', "Cannot land on 'main', it is owned by 'WebKit/WebKit', blocking PR #1234.\nMake a pull request against 'WebKit/WebKit' to land this change.")
        self.expect_property('build_finish_summary', "Cannot land on 'main', it is owned by 'WebKit/WebKit'")
        return rc


class TestMapBranchAlias(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_no_pull_request(self):
        self.setup_step(MapBranchAlias())
        self.expect_outcome(result=SKIPPED, state_string='finished (skipped)')
        return self.run_step()

    def test_main(self):
        self.setup_step(MapBranchAlias())
        self.setProperty('remote', 'origin')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.number', '1234')
        self.expect_outcome(result=SKIPPED, state_string='finished (skipped)')
        return self.run_step()

    def test_feature_branch(self):
        self.setup_step(MapBranchAlias())
        self.setProperty('remote', 'origin')
        self.setProperty('github.base.ref', 'swift-adoption-experiments')
        self.setProperty('github.number', '1234')
        self.expect_outcome(result=SKIPPED, state_string='finished (skipped)')
        rc = self.run_step()
        self.expect_property('github.base.ref', 'swift-adoption-experiments')
        return rc

    def test_feature_branch_prefix(self):
        self.setup_step(MapBranchAlias())
        self.setProperty('remote', 'origin')
        self.setProperty('github.base.ref', 'feature/new-thing')
        self.setProperty('github.number', '1234')
        self.expect_outcome(result=SKIPPED, state_string='finished (skipped)')
        rc = self.run_step()
        self.expect_property('github.base.ref', 'feature/new-thing')
        return rc

    def test_prod_branch(self):
        self.setup_step(MapBranchAlias())
        self.setProperty('remote', 'origin')
        self.setProperty('github.base.ref', 'safari-000-branch')
        self.setProperty('github.number', '1234')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=60,
                command=['git', 'branch', '-a', '--contains', 'remotes/origin/safari-000-branch'],
            ).exit(0)
            .log('stdio', stdout='  safari-000-branch\n  remotes/origin/safari-000-branch\n  remotes/origin/safari-alias\n  remotes/origin/eng/pr-branch\n'),
        )
        self.expect_outcome(result=SUCCESS, state_string="'safari-000-branch' is the prevailing alias")
        rc = self.run_step()
        self.expect_property('github.base.ref', 'safari-000-branch')
        return rc

    def test_main_override(self):
        self.setup_step(MapBranchAlias())
        self.setProperty('remote', 'origin')
        self.setProperty('github.base.ref', 'safari-000-branch')
        self.setProperty('github.number', '1234')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=60,
                command=['git', 'branch', '-a', '--contains', 'remotes/origin/safari-000-branch'],
            ).exit(0)
            .log('stdio', stdout='  safari-000-branch\n  remotes/origin/safari-000-branch\n  remotes/origin/safari-alias\n  remotes/origin/eng/pr-branch\n  remotes/origin/main\n'),
        )
        self.expect_outcome(result=SUCCESS, state_string="'main' is the prevailing alias")
        rc = self.run_step()
        self.expect_property('github.base.ref', 'main')
        return rc

    def test_alias_branch(self):
        self.setup_step(MapBranchAlias())
        self.setProperty('remote', 'origin')
        self.setProperty('github.base.ref', 'safari-alias')
        self.setProperty('github.number', '1234')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=60,
                command=['git', 'branch', '-a', '--contains', 'remotes/origin/safari-alias'],
            ).exit(0)
            .log('stdio', stdout='  safari-alias\n  remotes/origin/safari-000-branch\n  remotes/origin/safari-alias\n  remotes/origin/eng/pr-branch\n'),
        )
        self.expect_outcome(result=SUCCESS, state_string="'safari-000-branch' is the prevailing alias")
        rc = self.run_step()
        self.expect_property('github.base.ref', 'safari-000-branch')
        return rc

    def test_prod_branch_alternate_remote(self):
        self.setup_step(MapBranchAlias())
        self.setProperty('remote', 'security')
        self.setProperty('github.base.ref', 'safari-000-branch')
        self.setProperty('github.number', '1234')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=60,
                command=['git', 'branch', '-a', '--contains', 'remotes/security/safari-000-branch'],
            ).exit(0)
            .log('stdio', stdout='  safari-000-branch\n  remotes/security/safari-000-branch\n  remotes/security/safari-alias\n  remotes/security/eng/pr-branch\n  remotes/origin/main\n'),
        )
        self.expect_outcome(result=SUCCESS, state_string="'safari-000-branch' is the prevailing alias")
        rc = self.run_step()
        self.expect_property('github.base.ref', 'safari-000-branch')
        return rc

    def test_alias_branch_alternate_remote(self):
        self.setup_step(MapBranchAlias())
        self.setProperty('remote', 'security')
        self.setProperty('github.base.ref', 'safari-alias')
        self.setProperty('github.number', '1234')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=60,
                command=['git', 'branch', '-a', '--contains', 'remotes/security/safari-alias'],
            ).exit(0)
            .log('stdio', stdout='  safari-alias\n  remotes/security/safari-000-branch\n  remotes/security/safari-alias\n  remotes/security/eng/pr-branch\n  remotes/origin/main\n'),
        )
        self.expect_outcome(result=SUCCESS, state_string="'safari-000-branch' is the prevailing alias")
        rc = self.run_step()
        self.expect_property('github.base.ref', 'safari-000-branch')
        return rc

    def test_failure(self):
        self.setup_step(MapBranchAlias())
        self.setProperty('remote', 'origin')
        self.setProperty('github.base.ref', 'safari-000-branch')
        self.setProperty('github.number', '1234')
        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                log_environ=False,
                timeout=60,
                command=['git', 'branch', '-a', '--contains', 'remotes/origin/safari-000-branch'],
            ).exit(129)
            .log('stdio', stdout='error: malformed object name remotes/origin/safari-000-branch\n'),
        )
        self.expect_outcome(result=FAILURE, state_string="Failed to query checkout for aliases of 'safari-000-branch'")
        return self.run_step()


DIFF_NO_MARKERS = (
    'diff --git a/Source/WebCore/foo.cpp b/Source/WebCore/foo.cpp\n'
    'index 1234567..89abcde 100644\n'
    '--- a/Source/WebCore/foo.cpp\n'
    '+++ b/Source/WebCore/foo.cpp\n'
    '@@ -10,3 +10,4 @@ void foo()\n'
    ' {\n'
    '     int x = 1;\n'
    '+    int y = 2;\n'
    ' }\n'
)

DIFF_WITH_MARKERS = (
    'diff --git a/Source/WebCore/foo.cpp b/Source/WebCore/foo.cpp\n'
    'index 1234567..89abcde 100644\n'
    '--- a/Source/WebCore/foo.cpp\n'
    '+++ b/Source/WebCore/foo.cpp\n'
    '@@ -10,3 +10,7 @@ void foo()\n'
    ' {\n'
    '     int x = 1;\n'
    '+<<<<<<< HEAD\n'
    '+    int y = 2;\n'
    '+=======\n'
    '+    int y = 3;\n'
    '+>>>>>>> branch\n'
    ' }\n'
)

DIFF_WITH_MARKERS_MULTI = (
    'diff --git a/Source/WebCore/Modules/speech/SpeechSynthesis.h b/Source/WebCore/Modules/speech/SpeechSynthesis.h\n'
    '--- a/Source/WebCore/Modules/speech/SpeechSynthesis.h\n'
    '+++ b/Source/WebCore/Modules/speech/SpeechSynthesis.h\n'
    '@@ -105,1 +105,3 @@\n'
    ' class SpeechSynthesis {\n'
    '+<<<<<<< HEAD\n'
    '+>>>>>>> branch\n'
    'diff --git a/Source/WebCore/Modules/speech/SpeechSynthesisUtterance.cpp b/Source/WebCore/Modules/speech/SpeechSynthesisUtterance.cpp\n'
    '--- a/Source/WebCore/Modules/speech/SpeechSynthesisUtterance.cpp\n'
    '+++ b/Source/WebCore/Modules/speech/SpeechSynthesisUtterance.cpp\n'
    '@@ -105,1 +105,2 @@\n'
    ' void foo() {\n'
    '+<<<<<<< HEAD\n'
)


class TestConflictMarkersInDiff(unittest.TestCase):
    def test_is_conflict_marker_accepts_real_markers(self):
        self.assertTrue(ValidateChangeContent.is_conflict_marker('<<<<<<< HEAD'))
        self.assertTrue(ValidateChangeContent.is_conflict_marker('>>>>>>> some-branch'))
        self.assertTrue(ValidateChangeContent.is_conflict_marker('||||||| merged common ancestors'))

    def test_is_conflict_marker_rejects_lookalikes(self):
        self.assertFalse(ValidateChangeContent.is_conflict_marker('======='))
        self.assertFalse(ValidateChangeContent.is_conflict_marker('======= Heading underline'))
        self.assertFalse(ValidateChangeContent.is_conflict_marker('<<<<<<<<'))
        self.assertFalse(ValidateChangeContent.is_conflict_marker('<<<<<<<'))
        self.assertFalse(ValidateChangeContent.is_conflict_marker('    <<<<<<< HEAD'))

    def test_clean_diff_returns_empty(self):
        self.assertEqual(ValidateChangeContent.conflict_markers_in_diff(DIFF_NO_MARKERS), [])

    def test_detects_opening_and_closing_markers_with_line_numbers(self):
        self.assertEqual(
            ValidateChangeContent.conflict_markers_in_diff(DIFF_WITH_MARKERS),
            [('Source/WebCore/foo.cpp', 12), ('Source/WebCore/foo.cpp', 16)],
        )

    def test_ignores_bare_separator(self):
        diff = (
            '--- a/README.md\n'
            '+++ b/README.md\n'
            '@@ -1,2 +1,3 @@\n'
            ' Title\n'
            '+=======\n'
            ' Body\n'
        )
        self.assertEqual(ValidateChangeContent.conflict_markers_in_diff(diff), [])

    def test_ignores_markers_on_removed_lines(self):
        diff = (
            '--- a/Source/WebCore/foo.cpp\n'
            '+++ b/Source/WebCore/foo.cpp\n'
            '@@ -10,5 +10,1 @@\n'
            ' {\n'
            '-<<<<<<< HEAD\n'
            '-    int y = 2;\n'
            '-=======\n'
            '-    int y = 3;\n'
            '->>>>>>> branch\n'
            '+    int y = 2;\n'
            ' }\n'
        )
        self.assertEqual(ValidateChangeContent.conflict_markers_in_diff(diff), [])

    def test_ignores_indented_and_decorative_markers(self):
        diff = (
            '--- a/Source/WebCore/bar.cpp\n'
            '+++ b/Source/WebCore/bar.cpp\n'
            '@@ -1,1 +1,3 @@\n'
            ' code\n'
            "+    marker = '<<<<<<< HEAD'\n"
            '+<<<<<<<<<<<<\n'
        )
        self.assertEqual(ValidateChangeContent.conflict_markers_in_diff(diff), [])

    def test_detects_diff3_base_marker(self):
        diff = (
            '--- a/Source/WebCore/baz.cpp\n'
            '+++ b/Source/WebCore/baz.cpp\n'
            '@@ -1,1 +1,2 @@\n'
            ' code\n'
            '+||||||| merged common ancestors\n'
        )
        self.assertEqual(ValidateChangeContent.conflict_markers_in_diff(diff), [('Source/WebCore/baz.cpp', 2)])

    def test_tracks_files_and_hunks_independently(self):
        diff = (
            '--- a/a.cpp\n'
            '+++ b/a.cpp\n'
            '@@ -1,1 +1,2 @@\n'
            ' a\n'
            '+<<<<<<< HEAD\n'
            '--- a/b.cpp\n'
            '+++ b/b.cpp\n'
            '@@ -5,1 +5,2 @@\n'
            ' b\n'
            '+>>>>>>> theirs\n'
        )
        self.assertEqual(ValidateChangeContent.conflict_markers_in_diff(diff), [('a.cpp', 2), ('b.cpp', 6)])


class TestValidateChangeContent(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configure_pull_request(self, step):
        self.setup_step(step)
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')

    def test_no_markers(self):
        self.configure_pull_request(ValidateChangeContent())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', '-c', 'color.ui=false', 'diff', 'remotes/origin/main...HEAD'],
                        )
            .exit(0)
            .log('stdio', stdout=DIFF_NO_MARKERS),
        )
        self.expect_outcome(result=SUCCESS, state_string='No conflict markers found')
        return self.run_step()

    def test_conflict_markers_found(self):
        self.configure_pull_request(ValidateChangeContent())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', '-c', 'color.ui=false', 'diff', 'remotes/origin/main...HEAD'],
                        )
            .exit(0)
            .log('stdio', stdout=DIFF_WITH_MARKERS),
        )
        self.expect_outcome(result=FAILURE, state_string='Found git conflict markers in foo.cpp')
        rc = self.run_step()
        self.assertIsNone(self.getProperty('comment_text'))
        return rc

    def test_conflict_markers_multiple_files(self):
        self.configure_pull_request(ValidateChangeContent())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', '-c', 'color.ui=false', 'diff', 'remotes/origin/main...HEAD'],
                        )
            .exit(0)
            .log('stdio', stdout=DIFF_WITH_MARKERS_MULTI),
        )
        self.expect_outcome(result=FAILURE, state_string='Found git conflict markers in SpeechSynthesis.h, SpeechSynthesisUtterance.cpp')
        return self.run_step()

    def test_summary_caps_file_list(self):
        files = [f'Source/F{index}.cpp' for index in range(12)]
        diff = ''.join(
            f'--- a/{path}\n+++ b/{path}\n@@ -1,1 +1,2 @@\n code\n+<<<<<<< HEAD\n'
            for path in files
        )
        self.configure_pull_request(ValidateChangeContent())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', '-c', 'color.ui=false', 'diff', 'remotes/origin/main...HEAD'],
                        )
            .exit(0)
            .log('stdio', stdout=diff),
        )
        expected_files = ', '.join(f'F{index}.cpp' for index in range(10))
        self.expect_outcome(result=FAILURE, state_string=f'Found git conflict markers in {expected_files} (and 2 more)')
        return self.run_step()

    @defer.inlineCallbacks
    def test_no_markers_no_stdio_log(self):
        self.configure_pull_request(ValidateChangeContent())
        self.setProperty('sensitive', True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', '-c', 'color.ui=false', 'diff', 'remotes/origin/main...HEAD'],
                        )
            .update('stdout', DIFF_NO_MARKERS)
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='No conflict markers found')
        yield self.run_step()
        self.assertNotIn('stdio', self.get_nth_step(0).logs)

    @defer.inlineCallbacks
    def test_conflict_markers_found_no_stdio_log(self):
        self.configure_pull_request(ValidateChangeContent())
        self.setProperty('sensitive', True)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', '-c', 'color.ui=false', 'diff', 'remotes/origin/main...HEAD'],
                        )
            .update('stdout', DIFF_WITH_MARKERS)
            .exit(0),
        )
        self.expect_outcome(result=FAILURE, state_string='Found git conflict markers in foo.cpp')
        yield self.run_step()
        stdio = self.get_nth_step(0).logs['stdio'].stdout
        self.assertIn('Source/WebCore/foo.cpp:12', stdio)
        self.assertNotIn('int y', stdio)

    def test_uses_base_ref_and_remote_properties(self):
        self.setup_step(ValidateChangeContent())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'safari-7620-branch')
        self.setProperty('remote', 'apple')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', '-c', 'color.ui=false', 'diff', 'remotes/apple/safari-7620-branch...HEAD'],
                        )
            .exit(0)
            .log('stdio', stdout=DIFF_NO_MARKERS),
        )
        self.expect_outcome(result=SUCCESS, state_string='No conflict markers found')
        return self.run_step()

    def test_skipped_without_pull_request(self):
        self.setup_step(ValidateChangeContent())
        self.setProperty('github.base.ref', 'main')
        self.expect_outcome(result=SKIPPED)
        return self.run_step()

    def test_git_diff_failure_is_skipped(self):
        self.configure_pull_request(ValidateChangeContent())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', '-c', 'color.ui=false', 'diff', 'remotes/origin/main...HEAD'],
                        )
            .exit(1),
        )
        self.expect_outcome(result=SKIPPED, state_string='Failed to check for conflict markers')
        return self.run_step()

    def test_merge_queue_blocks_and_comments(self):
        self.configure_pull_request(ValidateChangeContent(block_pr_on_failure=True))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', '-c', 'color.ui=false', 'diff', 'remotes/origin/main...HEAD'],
                        )
            .exit(0)
            .log('stdio', stdout=DIFF_WITH_MARKERS_MULTI),
        )
        self.expect_outcome(result=FAILURE, state_string='Found git conflict markers in SpeechSynthesis.h, SpeechSynthesisUtterance.cpp')
        rc = self.run_step()
        self.expect_property('comment_text', 'This pull request still contains unresolved git conflict markers in the following files and cannot be landed:\n* `Source/WebCore/Modules/speech/SpeechSynthesis.h`\n* `Source/WebCore/Modules/speech/SpeechSynthesisUtterance.cpp`\n\nResolve the conflicts, then re-apply the merge-queue label.')
        self.expect_property('build_finish_summary', 'Found git conflict markers in SpeechSynthesis.h, SpeechSynthesisUtterance.cpp')
        return rc


class TestValidateSquashed(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()


    def test_success(self):
        self.setup_step(ValidateSquashed())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'log', '--format=format:%H', 'eng/pull-request-branch', '^main', '--max-count=51'],
                        )
            .exit(0)
            .log('stdio', stdout='e1eb24603493\n'),
        )
        self.expect_outcome(result=SUCCESS, state_string='Verified commit is squashed')
        return self.run_step()

    def test_failure_multiple_commits(self):
        self.setup_step(ValidateSquashed())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'log', '--format=format:%H', 'eng/pull-request-branch', '^main', '--max-count=51'],
                        )
            .exit(0)
            .log('stdio', stdout='e1eb24603493\n08abb9ddcbb5\n45cf3efe4dfb\n'),
        )
        self.expect_outcome(result=FAILURE, state_string='Can only land squashed commits')
        rc = self.run_step()
        self.expect_property('comment_text', 'This change contains multiple commits which are not squashed together, blocking PR #1234. Please squash the commits to land.')
        self.expect_property('build_finish_summary', 'Can only land squashed commits')
        return rc

    def test_failure_merged(self):
        self.setup_step(ValidateSquashed())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'log', '--format=format:%H', 'eng/pull-request-branch', '^main', '--max-count=51'],
                        )
            .exit(0)
            .log('stdio', stdout=''),
        )
        self.expect_outcome(result=FAILURE, state_string='Can only land squashed commits')
        rc = self.run_step()
        self.expect_property('comment_text', 'This change contains multiple commits which are not squashed together, blocking PR #1234. Please squash the commits to land.')
        self.expect_property('build_finish_summary', 'Can only land squashed commits')
        return rc

    def test_success_multiple_commits_cherry_pick(self):
        self.setup_step(ValidateSquashed())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('classification', ['Cherry-pick'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'log', '--format=format:%H', 'eng/pull-request-branch', '^main', '--max-count=51'],
                        )
            .exit(0)
            .log('stdio', stdout='e1eb24603493\n08abb9ddcbb5\n45cf3efe4dfb\n'),
        )
        self.expect_outcome(result=SUCCESS, state_string='Commit sequence is entirely cherry-picks')
        rc = self.run_step()
        self.expect_property('commit_count', 3)
        return rc

    def test_failure_too_many_commits_cherry_pick(self):
        self.setup_step(ValidateSquashed())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('classification', ['Cherry-pick'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'log', '--format=format:%H', 'eng/pull-request-branch', '^main', '--max-count=51'],
                        )
            .exit(0)
            .log('stdio', stdout='e1eb24603493\n' + 50 * '08abb9ddcbb5\n'),
        )
        self.expect_outcome(result=FAILURE, state_string='Too many commits in a pull-request')
        rc = self.run_step()
        self.expect_property('commit_count', 51)
        self.expect_property('comment_text', 'Policy allows for multiple cherry-picks to be landed simultaneously but there is a limit of 50, blocking PR #1234 because it has 51 commits. Please break this change into multiple pull requests.')
        self.expect_property('build_finish_summary', 'Too many commits in a pull-request')
        return rc


class TestAddReviewerToCommitMessage(BuildStepMixinAdditions, unittest.TestCase):
    ENV = dict(
        GIT_COMMITTER_NAME='WebKit Committer',
        GIT_COMMITTER_EMAIL='committer@webkit.org',
        FILTER_BRANCH_SQUELCH_WARNING='1',
    )

    def setUp(self):
        self.longMessage = True
        Contributors.load = mock_load_contributors
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_skipped_no_pull_request(self):
        self.setup_step(AddReviewerToCommitMessage())
        self.expect_outcome(result=SKIPPED, state_string='Skipped because there are no valid reviewers')
        return self.run_step()

    def test_success(self):
        gmtoffset = int(time.localtime().tm_gmtoff * 100 / (60 * 60))
        fixed_time = int(time.time())
        date = f'{int(time.time())} {gmtoffset}'
        time.time = lambda: fixed_time

        self.setup_step(AddReviewerToCommitMessage())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('valid_reviewers', ['WebKit Reviewer', 'Other Reviewer'])
        self.setProperty('owners', ['webkit-commit-queue'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        env=self.ENV,
                        timeout=60,
                        command=[
                            'git', 'filter-branch', '-f',
                            '--env-filter', "GIT_AUTHOR_DATE='{date}';GIT_COMMITTER_DATE='{date}'".format(date=date),
                            '--msg-filter', 'sed -E "s/by NOBODY( \\(OO*PP*S!*\\))?/by WebKit Reviewer and Other Reviewer/g"',
                            'eng/pull-request-branch...main',
                        ])
            .exit(0)
            .log('stdio', stdout="Ref 'refs/heads/eng/pull-request-branch' was rewritten\n"),
        )
        self.expect_outcome(result=SUCCESS, state_string='Reviewed by WebKit Reviewer and Other Reviewer')
        return self.run_step()

    def test_success_more_than_two_reviewers(self):
        gmtoffset = int(time.localtime().tm_gmtoff * 100 / (60 * 60))
        fixed_time = int(time.time())
        date = f'{int(time.time())} {gmtoffset}'
        time.time = lambda: fixed_time

        self.setup_step(AddReviewerToCommitMessage())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('valid_reviewers', ['WebKit Reviewer', 'Other Reviewer', 'Another Reviewer'])
        self.setProperty('owners', ['webkit-commit-queue'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        env=self.ENV,
                        timeout=60,
                        command=[
                            'git', 'filter-branch', '-f',
                            '--env-filter', "GIT_AUTHOR_DATE='{date}';GIT_COMMITTER_DATE='{date}'".format(date=date),
                            '--msg-filter', 'sed -E "s/by NOBODY( \\(OO*PP*S!*\\))?/by WebKit Reviewer, Other Reviewer, and Another Reviewer/g"',
                            'eng/pull-request-branch...main',
                        ])
            .exit(0)
            .log('stdio', stdout="Ref 'refs/heads/eng/pull-request-branch' was rewritten\n"),
        )
        self.expect_outcome(result=SUCCESS, state_string='Reviewed by WebKit Reviewer, Other Reviewer, and Another Reviewer')
        return self.run_step()

    def test_failure(self):
        gmtoffset = int(time.localtime().tm_gmtoff * 100 / (60 * 60))
        fixed_time = int(time.time())
        date = f'{int(time.time())} {gmtoffset}'
        time.time = lambda: fixed_time

        self.setup_step(AddReviewerToCommitMessage())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('valid_reviewers', ['WebKit Reviewer', 'Other Reviewer'])
        self.setProperty('owners', ['webkit-commit-queue'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        env=self.ENV,
                        timeout=60,
                        command=[
                            'git', 'filter-branch', '-f',
                            '--env-filter', "GIT_AUTHOR_DATE='{date}';GIT_COMMITTER_DATE='{date}'".format(date=date),
                            '--msg-filter', 'sed -E "s/by NOBODY( \\(OO*PP*S!*\\))?/by WebKit Reviewer and Other Reviewer/g"',
                            'eng/pull-request-branch...main',
                        ])
            .exit(2)
            .log('stdio', stdout="Failed to rewrite 'refs/heads/eng/pull-request-branch'\n"),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to apply reviewers')
        return self.run_step()

    def test_no_reviewers(self):
        self.setup_step(AddReviewerToCommitMessage())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('valid_reviewers', [])
        self.expect_outcome(result=SKIPPED, state_string='Skipped because there are no valid reviewers')
        return self.run_step()

    def test_skip_cherry_pick(self):
        self.setup_step(AddReviewerToCommitMessage())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('valid_reviewers', ['WebKit Reviewer', 'Other Reviewer'])
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('classification', ['Cherry-pick'])
        self.expect_outcome(result=SKIPPED, state_string='Skipped because commit is a cherry-pick')
        return self.run_step()


class TestValidateCommitMessage(BuildStepMixinAdditions, unittest.TestCase):
    def expectCommonRemoteCommandsWithOutput(self, expected_remote_command_output):
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c',
                                 "git log eng/pull-request-branch ^main | grep -q 'OO*PP*S!' && echo 'Commit message contains (OOPS!) and no valid reviewer found' || test $? -eq 1"])
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c',
                                 "git log eng/pull-request-branch ^main | grep -q 'by NOBODY' && echo 'Commit message contains \"by NOBODY\" and no valid reviewer found' || test $? -eq 1"])
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c',
                                 "git log --format=%B eng/pull-request-branch ^main > commit_msg.txt; grep -q '^[[:space:]]*\\(Reviewed by\\|Rubber-stamped by\\|Rubber stamped by\\|Unreviewed\\|Versioning.\\)' commit_msg.txt || echo 'No reviewer information in commit message';"])
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c',
                                 "git log --format=%B eng/pull-request-branch ^main | grep '^[[:space:]]*\\(Reviewed by\\|Rubber-stamped by\\|Rubber stamped by\\)' || true"])
            .exit(0)
            .log('stdio', stdout=expected_remote_command_output),
        )

    def setUp(self):
        self.longMessage = True
        Contributors.load = mock_load_contributors
        return self.setup_test_build_step()

    def setUpCommonProperties(self):
        self.setProperty('buildnumber', '2345')
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_no_pull_request(self):
        self.setup_step(ValidateCommitMessage())
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log HEAD ^origin/main | grep -q 'OO*PP*S!' && echo 'Commit message contains (OOPS!) and no valid reviewer found' || test $? -eq 1"])
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log HEAD ^origin/main | grep -q 'by NOBODY' && echo 'Commit message contains \"by NOBODY\" and no valid reviewer found' || test $? -eq 1"])
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log --format=%B HEAD ^origin/main > commit_msg.txt; grep -q '^[[:space:]]*\\(Reviewed by\\|Rubber-stamped by\\|Rubber stamped by\\|Unreviewed\\|Versioning.\\)' commit_msg.txt || echo 'No reviewer information in commit message';"])
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log --format=%B HEAD ^origin/main | grep '^[[:space:]]*\\(Reviewed by\\|Rubber-stamped by\\|Rubber stamped by\\)' || true"])
            .exit(0)
            .log('stdio', stdout='Reviewed by WebKit Reviewer.\n'),
        )
        self.expect_outcome(result=SUCCESS, state_string='Validated commit message')
        return self.run_step()

    def test_success(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: ['+++ Tools/CISupport/ews-build/steps.py']
        self.setUpCommonProperties()
        expected_remote_command_output = 'Reviewed by WebKit Reviewer.\n'
        self.expectCommonRemoteCommandsWithOutput(expected_remote_command_output)
        self.expect_outcome(result=SUCCESS, state_string='Validated commit message')
        return self.run_step()

    def test_success_indented_cherry_pick(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: ['+++ Tools/CISupport/ews-build/steps.py']
        self.setUpCommonProperties()
        expected_remote_command_output = '    Reviewed by WebKit Reviewer.\n'
        self.expectCommonRemoteCommandsWithOutput(expected_remote_command_output)
        self.expect_outcome(result=SUCCESS, state_string='Validated commit message')
        return self.run_step()

    def test_success_period(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: ['+++ Tools/CISupport/ews-build/steps.py']
        self.setUpCommonProperties()
        expected_remote_command_output = 'Reviewed by Myles C. Maxfield.\n'
        self.expectCommonRemoteCommandsWithOutput(expected_remote_command_output)
        self.expect_outcome(result=SUCCESS, state_string='Validated commit message')
        return self.run_step()

    def test_success_two_reviewers(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: ['+++ Tools/CISupport/ews-build/steps.py']
        self.setUpCommonProperties()
        expected_remote_command_output = 'Reviewed by WebKit Reviewer and Abrar Protyasha.\n'
        self.expectCommonRemoteCommandsWithOutput(expected_remote_command_output)
        self.expect_outcome(result=SUCCESS, state_string='Validated commit message')
        return self.run_step()

    def test_success_more_than_two_reviewers(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: ['+++ Tools/CISupport/ews-build/steps.py']
        self.setUpCommonProperties()
        expected_remote_command_output = 'Reviewed by WebKit Reviewer, Abrar Protyasha, and Myles C. Maxfield.\n'
        self.expectCommonRemoteCommandsWithOutput(expected_remote_command_output)
        self.expect_outcome(result=SUCCESS, state_string='Validated commit message')
        return self.run_step()

    def test_success_with_invalid(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: ['+++ Tools/CISupport/ews-build/steps.py']
        self.setUpCommonProperties()
        self.setProperty('invalid_reviewers', ['Web Kit'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log eng/pull-request-branch ^main | grep -q 'OO*PP*S!' && echo 'Commit message contains (OOPS!) and Web Kit is not a reviewer' || test $? -eq 1"])
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log eng/pull-request-branch ^main | grep -q 'by NOBODY' && echo 'Commit message contains \"by NOBODY\" and Web Kit is not a reviewer' || test $? -eq 1"])
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log --format=%B eng/pull-request-branch ^main > commit_msg.txt; grep -q '^[[:space:]]*\\(Reviewed by\\|Rubber-stamped by\\|Rubber stamped by\\|Unreviewed\\|Versioning.\\)' commit_msg.txt || echo 'No reviewer information in commit message';"])
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log --format=%B eng/pull-request-branch ^main | grep '^[[:space:]]*\\(Reviewed by\\|Rubber-stamped by\\|Rubber stamped by\\)' || true"])
            .exit(0)
            .log('stdio', stdout='Reviewed by Myles C. Maxfield.\n'),
        )
        self.expect_outcome(result=SUCCESS, state_string='Validated commit message')
        return self.run_step()

    @expectedFailure
    def test_failure_oops(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: ['+++ Tools/CISupport/ews-build/steps.py']
        self.setUpCommonProperties()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log eng/pull-request-branch ^main | grep -q 'OO*PP*S!' && echo 'Commit message contains (OOPS!) and no valid reviewer found' || test $? -eq 1"])
            .exit(1)
            .log('stdio', stdout='Commit message contains (OOPS!) and no valid reviewer found\n'),
        )
        self.expect_outcome(result=FAILURE, state_string='Commit message contains (OOPS!) and no valid reviewer found')
        rc = self.run_step()
        self.assertRegex(self.getProperty('comment_text'), r'Commit message contains \(OOPS!\) and no valid reviewer found, blocking PR #1234. Details: \[Build #2345\]\(http.*/#/builders/1/builds/13\)')
        return rc

    def test_unoffical_reviewers(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: ['+++ Tools/CISupport/ews-build/steps.py']
        self.setUpCommonProperties()
        self.setProperty('invalid_reviewers', ['Web Kit', 'Kit Web'])
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=60,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log eng/pull-request-branch ^main | grep -q 'OO*PP*S!' && echo 'Commit message contains (OOPS!) and Web Kit, Kit Web are not reviewers' || test $? -eq 1"])
            .exit(1)
            .log('stdio', stdout='Commit message contains (OOPS!) and Web Kit, Kit Web are not reviewers\n'),
        )
        self.expect_outcome(result=FAILURE, state_string="Commit message contains (OOPS!) and Web Kit, Kit Web are not reviewers")
        return self.run_step()

    @expectedFailure
    def test_failure_multiple(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: ['+++ Tools/CISupport/ews-build/steps.py']
        self.setUpCommonProperties()
        self.expectCommonRemoteCommandsWithOutput('No reviewer information in commit message\nFailed to access https://raw.githubusercontent.com/WebKit/WebKit/main/metadata/contributors.json\n')
        self.expect_outcome(result=FAILURE, state_string='No reviewer information in commit message')
        rc = self.run_step()
        self.assertRegex(self.getProperty('comment_text'), r'No reviewer information in commit message, blocking PR #1234. Details: \[Build #2345\]\(http.*/#/builders/1/builds/13\)')
        return rc

    @expectedFailure
    def test_failure_no_reviewer(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: ['+++ Tools/CISupport/ews-build/steps.py']
        self.setUpCommonProperties()
        self.expectCommonRemoteCommandsWithOutput('No reviewer information in commit message\n')
        self.expect_outcome(result=FAILURE, state_string='No reviewer information in commit message')
        rc = self.run_step()
        self.assertRegex(self.getProperty('comment_text'), r'No reviewer information in commit message, blocking PR #1234. Details: \[Build #2345\]\(http.*/#/builders/1/builds/13\)')
        return rc

    def test_failure_no_changelog(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: ['+++ Tools/ChangeLog', '+++ Tools/CISupport/ews-build/steps.py']
        self.setUpCommonProperties()
        expected_remote_command_output = 'Reviewed by WebKit Reviewer.\n'
        self.expectCommonRemoteCommandsWithOutput(expected_remote_command_output)
        self.expect_outcome(result=FAILURE, state_string='ChangeLog modified, WebKit only allows commit messages')
        return self.run_step()

    def test_success_with_changelog_tools(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: [
            '+++ Tools/Scripts/prepare-ChangeLog',
            '+++ Tools/Scripts/webkitperl/prepare-ChangeLog_unittest/resources/swift_unittests-expected.txt',
            '+++ Tools/Scripts/webkitperl/prepare-ChangeLog_unittest/resources/swift_unittests.swift']
        self.setUpCommonProperties()
        expected_remote_command_output = 'Reviewed by WebKit Reviewer.\n'
        self.expectCommonRemoteCommandsWithOutput(expected_remote_command_output)
        self.expect_outcome(result=SUCCESS, state_string='Validated commit message')
        return self.run_step()

    def test_invalid_reviewer(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: ['+++ Tools/CISupport/ews-build/steps.py']
        self.setUpCommonProperties()
        expected_remote_command_output = 'Reviewed by WebKit Contributor.\n'
        self.expectCommonRemoteCommandsWithOutput(expected_remote_command_output)
        self.expect_outcome(result=SUCCESS, state_string="'WebKit Contributor' is not a reviewer, still continuing")
        return self.run_step()

    def test_self_reviewer(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: ['+++ Tools/CISupport/ews-build/steps.py']
        self.setUpCommonProperties()
        self.setProperty('author', 'WebKit Reviewer <reviewer@apple.com>')
        expected_remote_command_output = 'Reviewed by WebKit Reviewer.\n'
        self.expectCommonRemoteCommandsWithOutput(expected_remote_command_output)
        self.expect_outcome(result=FAILURE, state_string="'WebKit Reviewer <reviewer@apple.com>' cannot review their own change")
        return self.run_step()

    def test_self_reviewer_cherry_pick(self):
        self.setup_step(ValidateCommitMessage())
        ValidateCommitMessage._files = lambda x: ['+++ Tools/CISupport/ews-build/steps.py']
        self.setUpCommonProperties()
        self.setProperty('author', 'WebKit Reviewer <reviewer@apple.com>')
        self.setProperty('classification', ['Cherry-pick'])
        expected_remote_command_output = '    Reviewed by WebKit Reviewer.\n'
        self.expectCommonRemoteCommandsWithOutput(expected_remote_command_output)
        self.expect_outcome(result=SUCCESS, state_string='Validated commit message')
        return self.run_step()


class TestCanonicalize(BuildStepMixinAdditions, unittest.TestCase):
    ENV = dict(
        FILTER_BRANCH_SQUELCH_WARNING='1',
        GIT_USER='webkit-commit-queue',
        GIT_PASSWORD='password',
    )

    def setUp(self):
        self.longMessage = True
        Contributors.load = mock_load_contributors
        GitHub.credentials = lambda user=None: ('webkit-commit-queue', 'password')
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()


    def test_success(self):
        self.setup_step(Canonicalize())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('remote', 'origin')

        gmtoffset = int(time.localtime().tm_gmtoff * 100 / (60 * 60))
        fixed_time = int(time.time())
        date = f'{int(time.time())} {gmtoffset}'
        time.time = lambda: fixed_time

        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm .git/identifiers.json || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'pull', 'origin', 'main', '--rebase'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'test "$(git rev-list --count FETCH_HEAD..HEAD)" -eq 1'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'branch', '-f', 'main', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', 'main'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'branch', '-D', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['python3', 'Tools/Scripts/git-webkit', 'canonicalize', '-n', '1'],
            ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        env=self.ENV,
                        timeout=300,
                        command=[
                            'git', 'filter-branch', '-f',
                            '--env-filter', "GIT_AUTHOR_DATE='{date}';GIT_COMMITTER_DATE='{date}';GIT_COMMITTER_NAME='WebKit Committer';GIT_COMMITTER_EMAIL='committer@webkit.org'".format(date=date),
                            'HEAD...HEAD~1',
                        ],
                        ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Canonicalized commit')
        return self.run_step()

    def test_success_no_head_ref(self):
        self.setup_step(Canonicalize())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('remote', 'origin')

        gmtoffset = int(time.localtime().tm_gmtoff * 100 / (60 * 60))
        fixed_time = int(time.time())
        date = f'{int(time.time())} {gmtoffset}'
        time.time = lambda: fixed_time

        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm .git/identifiers.json || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'pull', 'origin', 'main', '--rebase'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'test "$(git rev-list --count FETCH_HEAD..HEAD)" -eq 1'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', 'main'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['python3', 'Tools/Scripts/git-webkit', 'canonicalize', '-n', '1'],
            ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        env=self.ENV,
                        timeout=300,
                        command=[
                            'git', 'filter-branch', '-f',
                            '--env-filter', "GIT_AUTHOR_DATE='{date}';GIT_COMMITTER_DATE='{date}';GIT_COMMITTER_NAME='WebKit Committer';GIT_COMMITTER_EMAIL='committer@webkit.org'".format(date=date),
                            'HEAD...HEAD~1',
                        ],
                        ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Canonicalized commit')
        return self.run_step()

    def test_success_multiple_commits(self):
        self.setup_step(Canonicalize())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('remote', 'origin')
        self.setProperty('commit_count', 4)

        gmtoffset = int(time.localtime().tm_gmtoff * 100 / (60 * 60))
        fixed_time = int(time.time())
        date = f'{int(time.time())} {gmtoffset}'
        time.time = lambda: fixed_time

        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm .git/identifiers.json || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'pull', 'origin', 'main', '--rebase'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'test "$(git rev-list --count FETCH_HEAD..HEAD)" -eq 4'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'branch', '-f', 'main', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', 'main'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'branch', '-D', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['python3', 'Tools/Scripts/git-webkit', 'canonicalize', '-n', '4'],
            ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        env=self.ENV,
                        timeout=300,
                        command=[
                            'git', 'filter-branch', '-f',
                            '--env-filter', "GIT_AUTHOR_DATE='{date}';GIT_COMMITTER_DATE='{date}';GIT_COMMITTER_NAME='WebKit Committer';GIT_COMMITTER_EMAIL='committer@webkit.org'".format(date=date),
                            'HEAD...HEAD~4',
                        ],
                        ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Canonicalized commits')
        return self.run_step()

    def test_success_branch(self):
        self.setup_step(Canonicalize())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'safari-000-branch')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('remote', 'security')

        gmtoffset = int(time.localtime().tm_gmtoff * 100 / (60 * 60))
        fixed_time = int(time.time())
        date = f'{int(time.time())} {gmtoffset}'
        time.time = lambda: fixed_time

        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm .git/identifiers.json || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'pull', 'security', 'safari-000-branch', '--rebase'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'test "$(git rev-list --count FETCH_HEAD..HEAD)" -eq 1'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'branch', '-f', 'safari-000-branch', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', 'safari-000-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'branch', '-D', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['python3', 'Tools/Scripts/git-webkit', 'canonicalize', '-n', '1'],
            ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        env=self.ENV,
                        timeout=300,
                        command=[
                            'git', 'filter-branch', '-f',
                            '--env-filter', "GIT_AUTHOR_DATE='{date}';GIT_COMMITTER_DATE='{date}';GIT_COMMITTER_NAME='WebKit Committer';GIT_COMMITTER_EMAIL='committer@webkit.org'".format(date=date),
                            'HEAD...HEAD~1',
                        ],
                        ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Canonicalized commit')
        return self.run_step()

    def test_success_same_head_ref(self):
        self.setup_step(Canonicalize())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'swift-adoption-experiments')
        self.setProperty('github.head.ref', 'swift-adoption-experiments')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('remote', 'origin')

        gmtoffset = int(time.localtime().tm_gmtoff * 100 / (60 * 60))
        fixed_time = int(time.time())
        date = f'{int(time.time())} {gmtoffset}'
        time.time = lambda: fixed_time

        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm .git/identifiers.json || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', 'swift-adoption-experiments'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'pull', 'origin', 'swift-adoption-experiments', '--rebase'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'test "$(git rev-list --count FETCH_HEAD..HEAD)" -eq 1'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'branch', '-f', 'swift-adoption-experiments', 'swift-adoption-experiments'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', 'swift-adoption-experiments'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['python3', 'Tools/Scripts/git-webkit', 'canonicalize', '-n', '1'],
            ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        env=self.ENV,
                        timeout=300,
                        command=[
                            'git', 'filter-branch', '-f',
                            '--env-filter', f"GIT_AUTHOR_DATE='{date}';GIT_COMMITTER_DATE='{date}';GIT_COMMITTER_NAME='WebKit Committer';GIT_COMMITTER_EMAIL='committer@webkit.org'",
                            'HEAD...HEAD~1',
                        ],
                        ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Canonicalized commit')
        return self.run_step()

    def test_success_no_rebase(self):
        self.setup_step(Canonicalize(rebase_enabled=False))
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('remote', 'origin')

        gmtoffset = int(time.localtime().tm_gmtoff * 100 / (60 * 60))
        fixed_time = int(time.time())
        date = f'{int(time.time())} {gmtoffset}'
        time.time = lambda: fixed_time

        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm .git/identifiers.json || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['python3', 'Tools/Scripts/git-webkit', 'canonicalize', '-n', '3'],
            ).exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        env=self.ENV,
                        timeout=300,
                        command=[
                            'git', 'filter-branch', '-f',
                            '--env-filter', "GIT_AUTHOR_DATE='{date}';GIT_COMMITTER_DATE='{date}';GIT_COMMITTER_NAME='WebKit Committer';GIT_COMMITTER_EMAIL='committer@webkit.org'".format(date=date),
                            'HEAD...HEAD~1',
                        ],
                        ).exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Canonicalized commits')
        return self.run_step()

    def test_failure(self):
        self.setup_step(Canonicalize())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('remote', 'origin')

        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm .git/identifiers.json || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'pull', 'origin', 'main', '--rebase'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'test "$(git rev-list --count FETCH_HEAD..HEAD)" -eq 1'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'branch', '-f', 'main', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', 'main'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'branch', '-D', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['python3', 'Tools/Scripts/git-webkit', 'canonicalize', '-n', '1'],
            ).exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to canonicalize commit')
        return self.run_step()

    def run_rebase_conflict(self, stdio_log=True):
        self.setup_step(Canonicalize())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('remote', 'origin')
        self.setProperty('build_summary', 'Ignored pre-existing failure: test.html')
        if not stdio_log:
            self.setProperty('sensitive', True)

        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm .git/identifiers.json || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'pull', 'origin', 'main', '--rebase'],
            ).update('stdout', 'CONFLICT (content): Merge conflict in Source/WebCore/platform/ScrollingEffectsController.h\n')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to canonicalize commit')
        self.expect_property('build_summary', '')
        return self.run_step()

    @defer.inlineCallbacks
    def test_failure_rebase_conflict(self):
        yield self.run_rebase_conflict()
        self.assertIn('stdio', self.get_nth_step(0).logs)

    @defer.inlineCallbacks
    def test_no_stdio_log(self):
        yield self.run_rebase_conflict(stdio_log=False)
        self.assertNotIn('stdio', self.get_nth_step(0).logs)

    def test_failure_changes_already_landed(self):
        self.setup_step(Canonicalize())
        self.setProperty('github.number', '1234')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('owners', ['webkit-commit-queue'])
        self.setProperty('remote', 'origin')

        self.expectRemoteCommands(
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm .git/identifiers.json || true'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'checkout', '--progress', 'eng/pull-request-branch'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['git', 'pull', 'origin', 'main', '--rebase'],
            ).exit(0),
            ExpectShell(
                workdir='wkdir',
                timeout=300,
                log_environ=False,
                env=self.ENV,
                command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'test "$(git rev-list --count FETCH_HEAD..HEAD)" -eq 1'],
            ).exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Changes already landed on main')
        self.expect_property('build_finish_summary', 'Changes already landed on main')
        self.expect_property('comment_text', 'Commits in PR #1234 were dropped when rebasing onto main because their changes have already landed, blocking PR #1234. Update the pull request to contain only unlanded changes, or close it.')
        return self.run_step()


class TestPushPullRequestBranch(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_skipped_no_pull_request(self):
        self.setup_step(PushPullRequestBranch())
        self.expect_outcome(result=SKIPPED, state_string='finished (skipped)')
        return self.run_step()

    def test_success(self):
        GitHub.credentials = lambda user=None: ('webkit-commit-queue', 'password')
        self.setup_step(PushPullRequestBranch())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.repo.full_name', 'Contributor/WebKit')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=300,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'push', '-f', 'Contributor', 'HEAD:eng/pull-request-branch'])
            .log('stdio', stdout='To https://github.com/Contributor/WebKit.git\n + 37b7da95723b...9e2cb83b07b6 HEAD -> eng/pull-request-branch (forced update)\n')
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=300,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'rev-parse', 'HEAD'])
            .stdout('9e2cb83b07b6a1f5d1e1d8c8e2f9b1c1a0d4e5f6\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Pushed to pull request branch')
        self.expect_property('pushed_head_sha', '9e2cb83b07b6a1f5d1e1d8c8e2f9b1c1a0d4e5f6')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_success_already_pushed(self):
        GitHub.credentials = lambda user=None: ('webkit-commit-queue', 'password')
        self.setup_step(PushPullRequestBranch())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.repo.full_name', 'Contributor/WebKit')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('push_pull_request_branch_retry_count', 1)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=300,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'push', '-f', 'Contributor', 'HEAD:eng/pull-request-branch'])
            .log('stdio', stderr='Everything up-to-date\n')
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=300,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'rev-parse', 'HEAD'])
            .stdout('9e2cb83b07b6a1f5d1e1d8c8e2f9b1c1a0d4e5f6\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Pushed to pull request branch')
        self.expect_property('pushed_head_sha', '9e2cb83b07b6a1f5d1e1d8c8e2f9b1c1a0d4e5f6')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_success_apple(self):
        GitHub.credentials = lambda user=None: ('webkit-commit-queue', 'password')
        self.setup_step(PushPullRequestBranch())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.repo.full_name', 'Contributor/WebKit-apple')
        self.setProperty('remote', 'apple')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=300,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'push', '-f', 'Contributor-apple', 'HEAD:eng/pull-request-branch'])
            .log('stdio', stdout='To https://github.com/Contributor/WebKit.git\n + 37b7da95723b...9e2cb83b07b6 HEAD -> eng/pull-request-branch (forced update)\n')
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=300,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'rev-parse', 'HEAD'])
            .stdout('9e2cb83b07b6a1f5d1e1d8c8e2f9b1c1a0d4e5f6\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Pushed to pull request branch')
        self.expect_property('pushed_head_sha', '9e2cb83b07b6a1f5d1e1d8c8e2f9b1c1a0d4e5f6')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def test_success_integration(self):
        GitHub.credentials = lambda user=None: ('webkit-commit-queue', 'password')
        self.setup_step(PushPullRequestBranch())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.repo.full_name', 'WebKit/WebKit-integration')
        self.setProperty('remote', 'origin')
        self.setProperty('github.head.ref', 'integration/ci/1234')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=300,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'push', '-f', 'WebKit-integration', 'HEAD:integration/ci/1234'])
            .log('stdio', stdout='To https://github.com/WebKit/WebKit-integration.git\n + 37b7da95723b...9e2cb83b07b6 HEAD -> integration/ci/1234 (forced update)\n')
            .exit(0),
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=300,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'rev-parse', 'HEAD'])
            .stdout('9e2cb83b07b6a1f5d1e1d8c8e2f9b1c1a0d4e5f6\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Pushed to pull request branch')
        self.expect_property('pushed_head_sha', '9e2cb83b07b6a1f5d1e1d8c8e2f9b1c1a0d4e5f6')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    def configure_failure(self, retry_count):
        GitHub.credentials = lambda user=None: ('webkit-commit-queue', 'password')
        self.setup_step(PushPullRequestBranch())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.repo.full_name', 'Contributor/WebKit')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('build_summary', 'Test summary.')
        self.setProperty('push_pull_request_branch_retry_count', retry_count)
        self.next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda steps: self.next_steps.extend(steps))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=300,
                        env=dict(GIT_USER='webkit-commit-queue', GIT_PASSWORD='password'),
                        command=['git', 'push', '-f', 'Contributor', 'HEAD:eng/pull-request-branch'])
            .log('stdio', stdout='remote: fatal error in commit_refs\n')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to push to pull request branch')
        self.expect_no_property('pushed_head_sha')
        self.expect_property('build_summary', '')

    @defer.inlineCallbacks
    def test_failure_retry(self):
        self.configure_failure(retry_count=0)
        self.expect_property('push_pull_request_branch_retry_count', 1)
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertFalse(self.get_nth_step(0).haltOnFailure)
        self.assertEqual([step.name for step in self.next_steps], ['wait', 'push-pull-request-branch'])
        self.assertEqual(self.next_steps[0].duration, PushPullRequestBranch.RETRY_DELAY)

    @defer.inlineCallbacks
    def test_failure(self):
        self.configure_failure(retry_count=PushPullRequestBranch.MAX_RETRY)
        self.expect_property('push_pull_request_branch_retry_count', PushPullRequestBranch.MAX_RETRY)
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertTrue(self.get_nth_step(0).haltOnFailure)
        self.assertEqual(self.next_steps, [])


class TestUpdatePullRequest(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_skipped_no_pull_request(self):
        self.setup_step(UpdatePullRequest())
        self.expect_outcome(result=SKIPPED, state_string="'git log ...' (skipped)")
        return self.run_step()

    def test_success(self):
        def update_pr(x, pr_number, title, description, base=None, head=None, repository_url=None):
            self.assertEqual(pr_number, '1234')
            self.assertEqual(title, '[Merge-Queue] Add http credential helper')
            self.assertEqual(base, 'main')
            self.assertEqual(head, 'JonWBedard:eng/pull-request-branch')

            self.assertEqual(
                description,
                '''#### 44a3b7100bd5dba51c57d874d3e89f89081e7886
<pre>
[Merge-Queue] Add http credential helper
<a href="https://bugs.webkit.org/show_bug.cgi?id=238553">https://bugs.webkit.org/show_bug.cgi?id=238553</a>
&lt;<a href="https://rdar.apple.com/problem/91044821">rdar://problem/91044821</a>&gt;

Reviewed by NOBODY (OOPS!).

* Tools/CISupport/ews-build/steps.py:
(CheckOutPullRequest.run): Add credential helper that pulls http credentials
from environment variables.
* Tools/CISupport/ews-build/steps_unittest.py:

Canonical link: <a href="https://commits.webkit.org/249006@main">https://commits.webkit.org/249006@main</a>
</pre>
''',
            )

            return defer.succeed(True)

        UpdatePullRequest.update_pr = update_pr
        self.setup_step(UpdatePullRequest())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.user.login', 'JonWBedard')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('github.base.ref', 'main')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=300,
                        command=['git', 'log', '--no-decorate', '-1'])
            .exit(0)
            .log('stdio', stdout='''commit 44a3b7100bd5dba51c57d874d3e89f89081e7886
Author: Jonathan Bedard <jbedard@apple.com>
Date:   Tue Mar 29 16:04:35 2022 -0700

    [Merge-Queue] Add http credential helper
    https://bugs.webkit.org/show_bug.cgi?id=238553
    <rdar://problem/91044821>

    Reviewed by NOBODY (OOPS!).

    * Tools/CISupport/ews-build/steps.py:
    (CheckOutPullRequest.run): Add credential helper that pulls http credentials
    from environment variables.
    * Tools/CISupport/ews-build/steps_unittest.py:

    Canonical link: https://commits.webkit.org/249006@main
'''),
        )
        self.expect_outcome(result=SUCCESS, state_string='Updated pull request')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            rc = self.run_step()
            self.expect_property('bug_id', '238553')
            self.expect_property('is_test_gardening', False)
            return rc

    def test_bugs_url_with_angle_bracket(self):
        def update_pr(x, pr_number, title, description, base=None, head=None, repository_url=None):
            return defer.succeed(True)

        UpdatePullRequest.update_pr = update_pr
        self.setup_step(UpdatePullRequest())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.user.login', 'JonWBedard')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('github.base.ref', 'main')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=300,
                        command=['git', 'log', '--no-decorate', '-1'])
            .exit(0)
            .log('stdio', stdout='''commit 44a3b7100bd5dba51c57d874d3e89f89081e7886
Author: Jonathan Bedard <jbedard@apple.com>
Date:   Tue Mar 29 16:04:35 2022 -0700
    [Merge-Queue] Add http credential helper
    <https://bugs.webkit.org/show_bug.cgi?id=238553>
    <rdar://problem/91044821>

    Reviewed by NOBODY (OOPS!).

    * Tools/CISupport/ews-build/steps.py:
    Canonical link: https://commits.webkit.org/249006@main
'''),
        )
        self.expect_outcome(result=SUCCESS, state_string='Updated pull request')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            rc = self.run_step()
            self.expect_property('bug_id', '238553')
            self.expect_property('is_test_gardening', False)
            return rc

    @defer.inlineCallbacks
    def test_success_gardening(self):
        def update_pr(x, pr_number, title, description, base=None, head=None, repository_url=None):
            self.assertEqual(pr_number, '1234')
            self.assertEqual(title, '[ macOS wk2 ] some/test/path.html a flaky failure')
            self.assertEqual(base, 'main')
            self.assertEqual(head, 'karlrackler:eng/pull-request-branch')

            self.assertEqual(
                description,
                '''#### 6a50b47fd71d922f753c06f46917086c839520b
<pre>
[ macOS wk2 ] some/test/path.html a flaky failure
<a href="https://bugs.webkit.org/show_bug.cgi?id=239577">https://bugs.webkit.org/show_bug.cgi?id=239577</a>

Unreviewed test gardening.

* LayoutTests/platform/mac-wk2/TestExpectations:

Canonical link: <a href="https://commits.webkit.org/249833@main">https://commits.webkit.org/249833@main</a>
</pre>
''',
            )

            return defer.succeed(True)

        UpdatePullRequest.update_pr = update_pr
        self.setup_step(UpdatePullRequest())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.user.login', 'karlrackler')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('github.base.ref', 'main')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=300,
                        command=['git', 'log', '--no-decorate', '-1'])
            .exit(0)
            .log('stdio', stdout='''commit 6a50b47fd71d922f753c06f46917086c839520b
Author: Karl Rackler <rackler@apple.com>
Date:   Thu Apr 21 00:25:03 2022 +0000

    [ macOS wk2 ] some/test/path.html a flaky failure
    https://bugs.webkit.org/show_bug.cgi?id=239577

    Unreviewed test gardening.

    * LayoutTests/platform/mac-wk2/TestExpectations:

    Canonical link: https://commits.webkit.org/249833@main
'''),
        )
        self.expect_outcome(result=SUCCESS, state_string='Updated pull request')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            rc = yield self.run_step()
            self.expect_property('bug_id', '239577')
            self.expect_property('is_test_gardening', True)
            return rc

    @defer.inlineCallbacks
    def test_failure(self):
        def update_pr(x, pr_number, title, description, base=None, head=None, repository_url=None):
            return defer.succeed(False)

        UpdatePullRequest.update_pr = update_pr
        self.setup_step(UpdatePullRequest())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.user.login', 'JonWBedard')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('github.base.ref', 'main')
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=300,
                        command=['git', 'log', '--no-decorate', '-1'])
            .exit(0)
            .log('stdio', stdout='''commit 44a3b7100bd5dba51c57d874d3e89f89081e7886
Author: Jonathan Bedard <jbedard@apple.com>
Date:   Tue Mar 29 16:04:35 2022 -0700

    [Merge-Queue] Add http credential helper
    https://bugs.webkit.org/show_bug.cgi?id=238553
    <rdar://problem/91044821>

    Reviewed by NOBODY (OOPS!).

    * Tools/CISupport/ews-build/steps.py:
    (CheckOutPullRequest.run): Add credential helper that pulls http credentials
    from environment variables.
    * Tools/CISupport/ews-build/steps_unittest.py:

    Canonical link: https://commits.webkit.org/249006@main
'''),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to update pull request')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            rc = yield self.run_step()
            self.expect_property('bug_id', '238553')
            self.expect_property('is_test_gardening', False)
            return rc

    def test_success_series(self):

        def update_pr(x, pr_number, title, description, base=None, head=None, repository_url=None):
            self.assertEqual(pr_number, '1234')
            self.assertEqual(title, 'Cherry-pick 252432.1026@safari-7614-branch (2a8469e53b2f). rdar://107367418')
            self.assertEqual(base, 'main')
            self.assertEqual(head, 'JonWBedard:eng/pull-request-branch')

            self.assertEqual(
                description,
                '''#### 9140b95e718e7342366bbcdc29cb1ba0f9328422
<pre>
Cherry-pick 252432.1026@safari-7614-branch (2a8469e53b2f). <a href="https://rdar.apple.com/107367418">rdar://107367418</a>

    Remove inheritance of designMode attribute
    <a href="https://bugs.webkit.org/show_bug.cgi?id=248615">https://bugs.webkit.org/show_bug.cgi?id=248615</a>
    <a href="https://rdar.apple.com/102868995">rdar://102868995</a>

    Reviewed by Wenson Hsieh and Jonathan Bedard.

    Stop making design mode inherit across frame boundaries.

    This will prevent a form element from being injected into a victim page via drag &amp; drop
    and the new behavior matches that of Firefox and Chrome.

    * LayoutTests/editing/editability/design-mode-does-not-inherit-across-frames-expected.txt: Added.
    * LayoutTests/editing/editability/design-mode-does-not-inherit-across-frames.html: Added.
    * LayoutTests/fast/dom/HTMLElement/iscontenteditable-designmodeon-allinherit-subframe-expected.txt:
    * LayoutTests/fast/dom/HTMLElement/iscontenteditable-designmodeon-allinherit-subframe.html:
    * Source/WebCore/dom/Document.cpp:
    (WebCore::Document::setDesignMode):
    (WebCore::Document::inDesignMode const): Deleted.
    * Source/WebCore/dom/Document.h:
    (WebCore::Document::inDesignMode const):

    Canonical link: <a href="https://commits.webkit.org/252432.1026@safari-7614-branch">https://commits.webkit.org/252432.1026@safari-7614-branch</a>

Canonical link: <a href="https://commits.webkit.org/262299@main">https://commits.webkit.org/262299@main</a>
</pre>
----------------------------------------------------------------------
#### 6ec5319be307db36a27ea61d208cf68ce84abd67
<pre>
Cherry-pick 252432.1024@safari-7614-branch (2ea437d75522). <a href="https://rdar.apple.com/107367090">rdar://107367090</a>

    Use-after-free in ContactsManager::select
    <a href="https://bugs.webkit.org/show_bug.cgi?id=250351">https://bugs.webkit.org/show_bug.cgi?id=250351</a>
    <a href="https://rdar.apple.com/101241436">rdar://101241436</a>

    Reviewed by Wenson Hsieh and Jonathan Bedard.

    `ContactsManager` can be destroyed prior to receiving the user&apos;s selection, which
    is performed asynchronously. Deploy `WeakPtr` to avoid a use-after-free in this
    scenario.

    A test was unable to be added, as the failure scenario involves opening a new
    Window, using the new Window object&apos;s `navigator.contacts`, and performing user
    interaction. Creating a new Window results in the creation of a new web view,
    however all of our existing UIScriptController hooks only apply to the original
    (main) web view. Consequently, it is not possible to use our testing
    infrastructure to dismiss the contact picker and trigger the callback in the
    failure scenario.

    * Source/WebCore/Modules/contact-picker/ContactsManager.cpp:
    (WebCore::ContactsManager::select):
    * Source/WebCore/Modules/contact-picker/ContactsManager.h:

    Canonical link: <a href="https://commits.webkit.org/252432.1024@safari-7614-branch">https://commits.webkit.org/252432.1024@safari-7614-branch</a>

Canonical link: <a href="https://commits.webkit.org/262298@main">https://commits.webkit.org/262298@main</a>
</pre>
''',
            )

            return defer.succeed(True)

        UpdatePullRequest.update_pr = update_pr
        self.setup_step(UpdatePullRequest())
        self.setProperty('github.number', '1234')
        self.setProperty('github.head.user.login', 'JonWBedard')
        self.setProperty('github.head.ref', 'eng/pull-request-branch')
        self.setProperty('github.base.ref', 'main')
        self.setProperty('commit_count', 2)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        timeout=300,
                        command=['git', 'log', '--no-decorate', '-2'])
            .exit(0)
            .log('stdio', stdout='''commit 9140b95e718e7342366bbcdc29cb1ba0f9328422
Author: Jonathan Bedard <jbedard@apple.com>
Date:   Tue Mar 29 16:04:35 2023 -0700

    Cherry-pick 252432.1026@safari-7614-branch (2a8469e53b2f). rdar://107367418

        Remove inheritance of designMode attribute
        https://bugs.webkit.org/show_bug.cgi?id=248615
        rdar://102868995

        Reviewed by Wenson Hsieh and Jonathan Bedard.

        Stop making design mode inherit across frame boundaries.

        This will prevent a form element from being injected into a victim page via drag & drop
        and the new behavior matches that of Firefox and Chrome.

        * LayoutTests/editing/editability/design-mode-does-not-inherit-across-frames-expected.txt: Added.
        * LayoutTests/editing/editability/design-mode-does-not-inherit-across-frames.html: Added.
        * LayoutTests/fast/dom/HTMLElement/iscontenteditable-designmodeon-allinherit-subframe-expected.txt:
        * LayoutTests/fast/dom/HTMLElement/iscontenteditable-designmodeon-allinherit-subframe.html:
        * Source/WebCore/dom/Document.cpp:
        (WebCore::Document::setDesignMode):
        (WebCore::Document::inDesignMode const): Deleted.
        * Source/WebCore/dom/Document.h:
        (WebCore::Document::inDesignMode const):

        Canonical link: https://commits.webkit.org/252432.1026@safari-7614-branch

    Canonical link: https://commits.webkit.org/262299@main

commit 6ec5319be307db36a27ea61d208cf68ce84abd67
Author: Jonathan Bedard <jbedard@apple.com>
Date:   Tue Mar 29 16:04:35 2023 -0700

    Cherry-pick 252432.1024@safari-7614-branch (2ea437d75522). rdar://107367090

        Use-after-free in ContactsManager::select
        https://bugs.webkit.org/show_bug.cgi?id=250351
        rdar://101241436

        Reviewed by Wenson Hsieh and Jonathan Bedard.

        `ContactsManager` can be destroyed prior to receiving the user's selection, which
        is performed asynchronously. Deploy `WeakPtr` to avoid a use-after-free in this
        scenario.

        A test was unable to be added, as the failure scenario involves opening a new
        Window, using the new Window object's `navigator.contacts`, and performing user
        interaction. Creating a new Window results in the creation of a new web view,
        however all of our existing UIScriptController hooks only apply to the original
        (main) web view. Consequently, it is not possible to use our testing
        infrastructure to dismiss the contact picker and trigger the callback in the
        failure scenario.

        * Source/WebCore/Modules/contact-picker/ContactsManager.cpp:
        (WebCore::ContactsManager::select):
        * Source/WebCore/Modules/contact-picker/ContactsManager.h:

        Canonical link: https://commits.webkit.org/252432.1024@safari-7614-branch

    Canonical link: https://commits.webkit.org/262298@main
'''),
        )
        self.expect_outcome(result=SUCCESS, state_string='Updated pull request')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            rc = self.run_step()
            self.expect_property('bug_id', '248615')
            self.expect_property('is_test_gardening', False)
            return rc


class TestBuildSwift(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(BuildSwift())
        self.setProperty('archForUpload', 'arm64')
        self.setProperty('builddir', 'webkit')
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('canonical_swift_tag', 'swift-6.0.3-RELEASE')

    def expectedShellCommand(self):
        builddir = 'webkit'
        swift_install_dir = f'{builddir}/{SWIFT_DIR}/swift-nightly-install'
        swift_symroot_dir = f'{builddir}/{SWIFT_DIR}/swift-nightly-symroot'
        return (
            f"utils/build-script "
            f"'--swift-install-components=autolink-driver;back-deployment;compiler;clang-resource-dir-symlink;libexec;stdlib;sdk-overlay;static-mirror-lib;toolchain-tools;license;sourcekit-xpc-service;sourcekit-inproc;swift-remote-mirror;swift-remote-mirror-headers' "
            f"'--llvm-install-components=llvm-ar;llvm-nm;llvm-ranlib;llvm-cov;llvm-profdata;llvm-objdump;llvm-objcopy;llvm-symbolizer;IndexStore;clang;clang-resource-headers;builtins;runtimes;clangd;libclang;dsymutil;LTO;clang-features-file;lld' "
            f"--ios --release --no-assertions --compiler-vendor=apple --infer-cross-compile-hosts-on-darwin --build-ninja --skip-build-benchmarks --skip-tvos --skip-watchos --skip-xros --build-subdir=buildbot_osx "
            f"--install-llvm --install-swift "
            f"--install-destdir={swift_install_dir} "
            f"--install-prefix=/Library/Developer/Toolchains/{SWIFT_TOOLCHAIN_NAME}.xctoolchain/usr "
            f"--darwin-install-extract-symbols "
            f"--install-symroot={swift_symroot_dir} "
            f"--installable-package={swift_install_dir}/{SWIFT_TOOLCHAIN_NAME}-osx.tar.gz "
            f"--symbols-package={swift_install_dir}/{SWIFT_TOOLCHAIN_NAME}-osx-symbols.tar.gz "
            f"--darwin-toolchain-bundle-identifier={SWIFT_TOOLCHAIN_BUNDLE_IDENTIFIER} "
            f"'--darwin-toolchain-display-name=WebKit Swift Toolchain' "
            f"'--darwin-toolchain-display-name-short=WebKit Swift' "
            f"--darwin-toolchain-name={SWIFT_TOOLCHAIN_NAME} "
            f"--darwin-toolchain-version=6.0.0 --darwin-toolchain-alias=webkit --darwin-toolchain-require-use-os-runtime=0 "
            f"--swift-testing=1 --install-swift-testing=1 --swift-testing-macros=1 --install-swift-testing-macros=1 --swift-driver=1 --install-swift-driver=1 "
            f"2>&1 | python3 {builddir}/build/Tools/Scripts/filter-test-logs swift --output {builddir}/build/swift-build-log.txt"
        )

    def test_success(self):
        self.configureStep()
        self.setProperty('has_swift_toolchain', False)
        self.expectRemoteCommands(
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf ../build'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'rm -rf webkit/{SWIFT_DIR}/swift-nightly-install webkit/{SWIFT_DIR}/swift-nightly-symroot'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf "$(getconf DARWIN_USER_CACHE_DIR)org.llvm.clang"'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf /Users/buildbot/Library/Developer/Xcode/DerivedData'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', self.expectedShellCommand()])
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Successfully built Swift')
        return self.run_step()

    def test_skipped_toolchain_exists_same_tag(self):
        self.configureStep()
        self.setProperty('has_swift_toolchain', True)
        self.setProperty('canonical_swift_tag', 'swift-6.0.3-RELEASE')
        self.setProperty('current_swift_tag', 'swift-6.0.3-RELEASE')
        self.expect_outcome(result=SKIPPED, state_string='Swift toolchain already exists')
        return self.run_step()

    def test_build_when_tag_changed(self):
        self.configureStep()
        self.setProperty('has_swift_toolchain', True)
        self.setProperty('canonical_swift_tag', 'swift-6.0.3-RELEASE')
        self.setProperty('current_swift_tag', 'swift-6.0.2-RELEASE')
        self.expectRemoteCommands(
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf ../build'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'rm -rf webkit/{SWIFT_DIR}/swift-nightly-install webkit/{SWIFT_DIR}/swift-nightly-symroot'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf "$(getconf DARWIN_USER_CACHE_DIR)org.llvm.clang"'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf /Users/buildbot/Library/Developer/Xcode/DerivedData'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', self.expectedShellCommand()])
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Successfully built Swift')
        return self.run_step()

    def test_failure_with_previous_checkout(self):
        self.configureStep()
        self.setProperty('has_swift_toolchain', True)
        self.setProperty('current_swift_tag', 'swift-6.0.2-RELEASE')
        self.expectRemoteCommands(
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf ../build'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'rm -rf webkit/{SWIFT_DIR}/swift-nightly-install webkit/{SWIFT_DIR}/swift-nightly-symroot'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf "$(getconf DARWIN_USER_CACHE_DIR)org.llvm.clang"'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf /Users/buildbot/Library/Developer/Xcode/DerivedData'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', self.expectedShellCommand()])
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
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf ../build'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'rm -rf webkit/{SWIFT_DIR}/swift-nightly-install webkit/{SWIFT_DIR}/swift-nightly-symroot'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf "$(getconf DARWIN_USER_CACHE_DIR)org.llvm.clang"'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf /Users/buildbot/Library/Developer/Xcode/DerivedData'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', self.expectedShellCommand()])
            .exit(1),
        )
        self.expect_outcome(result=WARNINGS, state_string='Failed to update swift, using previous checkout')
        return self.run_step()

    def test_failure_without_previous_checkout(self):
        self.configureStep()
        self.setProperty('has_swift_toolchain', False)
        self.expectRemoteCommands(
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf ../build'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'rm -rf webkit/{SWIFT_DIR}/swift-nightly-install webkit/{SWIFT_DIR}/swift-nightly-symroot'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf "$(getconf DARWIN_USER_CACHE_DIR)org.llvm.clang"'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', 'rm -rf /Users/buildbot/Library/Developer/Xcode/DerivedData'])
            .exit(0),
            ExpectShell(workdir=SWIFT_DIR,
                        log_environ=False,
                        timeout=1200,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', self.expectedShellCommand()])
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to build Swift')
        return self.run_step()


class TestScanBuild(BuildStepMixinAdditions, unittest.TestCase):
    WORK_DIR = 'wkdir'
    EXPECTED_BUILD_COMMAND = ['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'Tools/Scripts/build-and-analyze --output-dir wkdir/build/{SCAN_BUILD_OUTPUT_DIR} --configuration release --only-smart-pointers --toolchains=org.webkit.swift --swift-conditions=SWIFT_WEBKIT_TOOLCHAIN --scan-build-path=../swift-project/llvm-project/clang/tools/scan-build/bin/scan-build --sdkroot=macosx 2>&1 | python3 Tools/Scripts/filter-test-logs scan-build --output build-log.txt']
    EXPECTED_IOS_BUILD_COMMAND = ['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'Tools/Scripts/build-and-analyze --output-dir wkdir/build/{SCAN_BUILD_OUTPUT_DIR} --configuration release --only-smart-pointers --toolchains=org.webkit.swift --swift-conditions=SWIFT_WEBKIT_TOOLCHAIN --scan-build-path=../swift-project/llvm-project/clang/tools/scan-build/bin/scan-build --sdkroot=iphonesimulator 2>&1 | python3 Tools/Scripts/filter-test-logs scan-build --output build-log.txt']

    def setUp(self):
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(ScanBuild())
        self.setProperty('configuration', 'release')
        self.setProperty('builddir', self.WORK_DIR)
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('architecture', 'arm64')

    @expectedFailure
    def test_failure(self):
        self.configureStep()
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectRemoteCommands(
            ExpectShell(workdir=self.WORK_DIR,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'/bin/rm -rf wkdir/build/{SCAN_BUILD_OUTPUT_DIR}'],
                        log_environ=False,
                        timeout=2 * 60 * 60).exit(0),
            ExpectShell(workdir=self.WORK_DIR,
                        command=self.EXPECTED_BUILD_COMMAND,
                        log_environ=False,
                        timeout=2 * 60 * 60)
            .log('stdio', stdout='scan-build-static-analyzer: No bugs found.\nTotal issue count: 123\n')
            .exit(0)
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to build and analyze WebKit')
        rc = self.run_step()
        expected_steps = [
            GenerateS3URL('mac-tahoe-arm64-release-scan-build', extension='txt', content_type='text/plain'),
            UploadFileToS3('build-log.txt', links={'scan-build': 'Full build log'}, content_type='text/plain'),
            ValidateChange(verifyPRClosed=False, addURLs=False),
            RevertAppliedChanges(exclude=['new*', 'scan-build-output*']),
            ScanBuildWithoutChange(analyze_safercpp_results=False)
        ]
        self.assertEqual(expected_steps, next_steps)
        return rc

    @expectedFailure
    def test_success(self):
        self.configureStep()
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectRemoteCommands(
            ExpectShell(workdir=self.WORK_DIR,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'/bin/rm -rf wkdir/build/{SCAN_BUILD_OUTPUT_DIR}'],
                        log_environ=False,
                        timeout=2 * 60 * 60)
            .exit(0),
            ExpectShell(workdir=self.WORK_DIR,
                        command=self.EXPECTED_BUILD_COMMAND,
                        log_environ=False,
                        timeout=2 * 60 * 60)
            .log('stdio', stdout='ANALYZE SUCCEEDED No issues found.\n')
            .exit(0)
        )
        self.expect_outcome(result=SUCCESS, state_string='Found 0 issues')
        rc = self.run_step()
        expected_steps = [
            GenerateS3URL('mac-arm64-release-scan-build', extension='txt', content_type='text/plain'),
            UploadFileToS3('build-log.txt', links={'scan-build': 'Full build log'}, content_type='text/plain'),
            ParseStaticAnalyzerResults(),
            FindUnexpectedStaticAnalyzerResults()
        ]
        self.assertEqual(expected_steps, next_steps)
        return rc

    @expectedFailure
    def test_success_with_issues(self):
        self.configureStep()
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectRemoteCommands(
            ExpectShell(workdir=self.WORK_DIR,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'/bin/rm -rf wkdir/build/{SCAN_BUILD_OUTPUT_DIR}'],
                        log_environ=False,
                        timeout=2 * 60 * 60)
            .exit(0),
            ExpectShell(workdir=self.WORK_DIR,
                        command=self.EXPECTED_BUILD_COMMAND,
                        log_environ=False,
                        timeout=2 * 60 * 60)
            .log('stdio', stdout='ANALYZE SUCCEEDED\n Total issue count: 300\n')
            .exit(0)
        )
        self.expect_outcome(result=SUCCESS, state_string='Found 300 issues')
        rc = self.run_step()
        expected_steps = [
            GenerateS3URL('mac-arm64-release-scan-build', extension='txt', content_type='text/plain'),
            UploadFileToS3('build-log.txt', links={'scan-build': 'Full build log'}, content_type='text/plain'),
            ParseStaticAnalyzerResults(),
            FindUnexpectedStaticAnalyzerResults()
        ]
        self.assertEqual(expected_steps, next_steps)
        return rc

    def test_success_ios(self):
        self.configureStep()
        self.setProperty('platform', 'ios')
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectRemoteCommands(
            ExpectShell(workdir=self.WORK_DIR,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'/bin/rm -rf wkdir/build/{SCAN_BUILD_OUTPUT_DIR}'],
                        log_environ=False,
                        timeout=2 * 60 * 60)
            .exit(0),
            ExpectShell(workdir=self.WORK_DIR,
                        command=self.EXPECTED_IOS_BUILD_COMMAND,
                        log_environ=False,
                        timeout=2 * 60 * 60)
            .log('stdio', stdout='ANALYZE SUCCEEDED No issues found.\n')
            .exit(0)
        )
        self.expect_outcome(result=SUCCESS, state_string='Found 0 issues')
        return self.run_step()

    def test_compile_failure(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir=self.WORK_DIR,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'/bin/rm -rf wkdir/build/{SCAN_BUILD_OUTPUT_DIR}'],
                        log_environ=False,
                        timeout=2 * 60 * 60)
            .exit(0),
            ExpectShell(workdir=self.WORK_DIR,
                        command=self.EXPECTED_BUILD_COMMAND,
                        log_environ=False,
                        timeout=2 * 60 * 60)
            .log('stdio', stdout='error: use of undeclared identifier\nANALYZE FAILED\n')
            .exit(2)
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to build and analyze WebKit')
        return self.run_step()

    def test_partial_compile_failure(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir=self.WORK_DIR,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'/bin/rm -rf wkdir/build/{SCAN_BUILD_OUTPUT_DIR}'],
                        log_environ=False,
                        timeout=2 * 60 * 60)
            .exit(0),
            ExpectShell(workdir=self.WORK_DIR,
                        command=self.EXPECTED_BUILD_COMMAND,
                        log_environ=False,
                        timeout=2 * 60 * 60)
            .log('stdio', stdout='ANALYZE SUCCEEDED\nThe following build commands failed:\n')
            .exit(2)
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to build and analyze WebKit')
        return self.run_step()


class TestScanBuildWithoutChange(BuildStepMixinAdditions, unittest.TestCase):
    WORK_DIR = 'wkdir'
    EXPECTED_BUILD_COMMAND = ['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'Tools/Scripts/build-and-analyze --output-dir wkdir/build/{SCAN_BUILD_OUTPUT_DIR}-baseline --configuration release --only-smart-pointers --toolchains=org.webkit.swift --swift-conditions=SWIFT_WEBKIT_TOOLCHAIN --scan-build-path=../swift-project/llvm-project/clang/tools/scan-build/bin/scan-build --sdkroot=macosx 2>&1 | python3 Tools/Scripts/filter-test-logs scan-build --output build-log.txt']

    def setUp(self):
        self.maxDiff = None

        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self, analyze_safercpp_results=True):
        self.setup_step(ScanBuildWithoutChange(analyze_safercpp_results=analyze_safercpp_results))
        self.setProperty('configuration', 'release')
        self.setProperty('builddir', self.WORK_DIR)
        self.setProperty('fullPlatform', 'mac-tahoe')
        self.setProperty('architecture', 'arm64')

    @expectedFailure
    def test_failure_no_analyze(self):
        self.configureStep(analyze_safercpp_results=False)
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectRemoteCommands(
            ExpectShell(workdir=self.WORK_DIR,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'/bin/rm -rf wkdir/build/{SCAN_BUILD_OUTPUT_DIR}-baseline'],
                        log_environ=False,
                        timeout=2 * 60 * 60).exit(0),
            ExpectShell(workdir=self.WORK_DIR,
                        command=self.EXPECTED_BUILD_COMMAND,
                        log_environ=False,
                        timeout=2 * 60 * 60)
            .log('stdio', stdout='ANALYZE FAILED\nNo issues found.')
            .exit(0)
        )
        self.expect_outcome(result=FAILURE, state_string='Failed to build and analyze WebKit')
        rc = self.run_step()
        expected_steps = [
            GenerateS3URL('mac-tahoe-arm64-release-scan-build-without-change', extension='txt', content_type='text/plain'),
            UploadFileToS3('build-log.txt', links={'scan-build-without-change': 'Full build log'}, content_type='text/plain'),
        ]
        self.assertEqual(expected_steps, next_steps)
        return rc

    @expectedFailure
    def test_success_with_issues(self):
        self.configureStep()
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectRemoteCommands(
            ExpectShell(workdir=self.WORK_DIR,
                        command=['/bin/bash', '--posix', '-o', 'pipefail', '-c', f'/bin/rm -rf wkdir/build/{SCAN_BUILD_OUTPUT_DIR}-baseline'],
                        log_environ=False,
                        timeout=2 * 60 * 60)
            .exit(0),
            ExpectShell(workdir=self.WORK_DIR,
                        command=self.EXPECTED_BUILD_COMMAND,
                        log_environ=False,
                        timeout=2 * 60 * 60)
            .log('stdio', stdout='ANALYZE SUCCEEDED\n Total issue count: 300\n')
            .exit(0)
        )
        self.expect_outcome(result=SUCCESS, state_string='Found 300 issues')
        rc = self.run_step()
        expected_steps = [
            GenerateS3URL('mac-arm64-release-scan-build-without-change', extension='txt', content_type='text/plain'),
            UploadFileToS3('build-log.txt', links={'scan-build-without-change': 'Full build log'}, content_type='text/plain'),
            ParseStaticAnalyzerResultsWithoutChange(),
            FindUnexpectedStaticAnalyzerResultsWithoutChange()
        ]
        self.assertEqual(expected_steps, next_steps)
        return rc


class TestParseStaticAnalyzerResults(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(ParseStaticAnalyzerResults())

    def test_success(self):
        self.configureStep()
        self.setProperty('builddir', 'wkdir')
        self.setProperty('buildnumber', 1234)

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/generate-dirty-files', f'wkdir/build/{SCAN_BUILD_OUTPUT_DIR}', '--output-dir', 'wkdir/build/new', '--build-dir', 'wkdir/build'])
            .log('stdio', stdout='Total (24247) WebKit (327) WebCore (23920)\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string=' Issues: Total (24247) WebKit (327) WebCore (23920)')
        return self.run_step()


class TestFindModifiedSaferCPPExpectations(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(FindModifiedSaferCPPExpectations())

    def test_success(self):
        self.configureStep()
        self.setProperty('builddir', 'wkdir')
        self.setProperty('buildnumber', 1234)

        commit_diff = '''
diff --git a/Source/WebCore/SaferCPPExpectations/NoUncountedMemberCheckerExpectations b/Source/WebCore/SaferCPPExpectations/NoUncountedMemberCheckerExpectations
--- a/Source/WebCore/SaferCPPExpectations/NoUncountedMemberCheckerExpectations
+++ b/Source/WebCore/SaferCPPExpectations/NoUncountedMemberCheckerExpectations
-css/ShorthandSerializer.cpp
@@ -53,6 +52,7 @@ inspector/InspectorStyleSheet.cpp
 inspector/agents/worker/WorkerAuditAgent.h
+inspector/agents/worker/WorkerWorkerAgent.h
diff --git a/Source/WebCore/SaferCPPExpectations/UncountedCallArgsCheckerExpectations b/Source/WebCore/SaferCPPExpectations/UncountedCallArgsCheckerExpectations
--- a/Source/WebCore/SaferCPPExpectations/UncountedCallArgsCheckerExpectations
+++ b/Source/WebCore/SaferCPPExpectations/UncountedCallArgsCheckerExpectations
@@ -17,7 +17,6 @@ Modules/WebGPU/GPUExternalTexture.cpp
-Modules/WebGPU/GPUQueue.cpp
 Modules/WebGPU/GPURenderBundle.cpp
'''
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'diff', 'HEAD~1', '--', '*Expectations'])
            .log('stdio', stdout=commit_diff)
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Found modified expectations')
        rc = self.run_step()
        self.expect_property('user_added_tests', ['WebCore/inspector/agents/worker/WorkerWorkerAgent.h/NoUncountedMemberChecker'])
        self.expect_property('user_removed_tests', ['WebCore/css/ShorthandSerializer.cpp/NoUncountedMemberChecker', 'WebCore/Modules/WebGPU/GPUQueue.cpp/UncountedCallArgsChecker'])
        return rc

    def test_replace(self):
        self.configureStep()
        self.setProperty('builddir', 'wkdir')
        self.setProperty('buildnumber', 1234)

        commit_diff = '''
diff --git a/Source/WebCore/SaferCPPExpectations/NoUncountedMemberCheckerExpectations b/Source/WebCore/SaferCPPExpectations/NoUncountedMemberCheckerExpectations
index 8a2d2375b8d2..f7ebc3b11b94 100644
--- a/Source/WebCore/SaferCPPExpectations/NoUncountedMemberCheckerExpectations
+++ b/Source/WebCore/SaferCPPExpectations/NoUncountedMemberCheckerExpectations
@@ -51,7 +51,7 @@ inspector/InspectorShaderProgram.h
 inspector/InspectorStyleSheet.cpp
 inspector/InspectorStyleSheet.h
 inspector/InspectorWebAgentBase.h
-inspector/agents/worker/WorkerAuditAgent.h
+inspector/agents/worker/WorkerWorkerAgent.h
 layout/formattingContexts/inline/InlineItemsBuilder.h
 loader/appcache/ApplicationCacheStorage.cpp
 page/FrameSnapshotting.cpp
'''
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'diff', 'HEAD~1', '--', '*Expectations'])
            .log('stdio', stdout=commit_diff)
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Found modified expectations')
        rc = self.run_step()
        self.expect_property('user_added_tests', ['WebCore/inspector/agents/worker/WorkerWorkerAgent.h/NoUncountedMemberChecker'])
        self.expect_property('user_removed_tests', ['WebCore/inspector/agents/worker/WorkerAuditAgent.h/NoUncountedMemberChecker'])
        return rc

    def test_expectations_file_removed(self):
        self.configureStep()
        self.setProperty('builddir', 'wkdir')
        self.setProperty('buildnumber', 1234)

        commit_diff = '''
diff --git a/Source/WebCore/SaferCPPExpectations/NoUncountedMemberCheckerExpectations b/Source/WebCore/SaferCPPExpectations/NoUncountedMemberCheckerExpectations
deleted file mode 100644
index 8a2d2375b8d2..000000000000
--- a/Source/WebCore/SaferCPPExpectations/NoUncountedMemberCheckerExpectations
+++ /dev/null
@@ -1,3 +0,0 @@
-inspector/InspectorStyleSheet.cpp
-loader/appcache/ApplicationCacheStorage.cpp
'''
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'diff', 'HEAD~1', '--', '*Expectations'])
            .log('stdio', stdout=commit_diff)
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Found modified expectations')
        rc = self.run_step()
        self.expect_property('user_added_tests', [])
        self.expect_property('user_removed_tests', [
            'WebCore/inspector/InspectorStyleSheet.cpp/NoUncountedMemberChecker',
            'WebCore/loader/appcache/ApplicationCacheStorage.cpp/NoUncountedMemberChecker',
        ])
        return rc

    def test_retag_to_other_platform_on_macos(self):
        self.configureStep()
        self.setProperty('builddir', 'wkdir')
        self.setProperty('buildnumber', 1234)
        self.setProperty('platform', 'mac')

        commit_diff = '''
diff --git a/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations b/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations
--- a/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations
+++ b/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations
-Modules/cache/DOMCache.cpp
+[ macOS ] Modules/cache/DOMCache.cpp
-workers/WorkerOrWorkletThread.cpp
+[ macOS ] workers/WorkerOrWorkletThread.cpp
'''
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'diff', 'HEAD~1', '--', '*Expectations'])
            .log('stdio', stdout=commit_diff)
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='No modified expectations')
        rc = self.run_step()
        self.expect_property('user_added_tests', [])
        self.expect_property('user_removed_tests', [])
        return rc

    def test_retag_to_other_platform_on_ios(self):
        self.configureStep()
        self.setProperty('builddir', 'wkdir')
        self.setProperty('buildnumber', 1234)
        self.setProperty('platform', 'ios')

        commit_diff = '''
diff --git a/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations b/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations
--- a/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations
+++ b/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations
-Modules/cache/DOMCache.cpp
+[ macOS ] Modules/cache/DOMCache.cpp
-workers/WorkerOrWorkletThread.cpp
+[ macOS ] workers/WorkerOrWorkletThread.cpp
'''
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'diff', 'HEAD~1', '--', '*Expectations'])
            .log('stdio', stdout=commit_diff)
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Found modified expectations')
        rc = self.run_step()
        self.expect_property('user_added_tests', [])
        self.expect_property('user_removed_tests', ['WebCore/Modules/cache/DOMCache.cpp/UncountedLambdaCapturesChecker', 'WebCore/workers/WorkerOrWorkletThread.cpp/UncountedLambdaCapturesChecker'])
        return rc

    def test_tagged_removal(self):
        self.configureStep()
        self.setProperty('builddir', 'wkdir')
        self.setProperty('buildnumber', 1234)
        self.setProperty('platform', 'mac')

        commit_diff = '''
diff --git a/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations b/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations
--- a/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations
+++ b/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations
-[ Mac ] testing/MockMediaSessionCoordinator.cpp
'''
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'diff', 'HEAD~1', '--', '*Expectations'])
            .log('stdio', stdout=commit_diff)
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Found modified expectations')
        rc = self.run_step()
        self.expect_property('user_added_tests', [])
        self.expect_property('user_removed_tests', ['WebCore/testing/MockMediaSessionCoordinator.cpp/UncountedLambdaCapturesChecker'])
        return rc

    def test_other_platform_tag_ignored(self):
        self.configureStep()
        self.setProperty('builddir', 'wkdir')
        self.setProperty('buildnumber', 1234)
        self.setProperty('platform', 'mac')

        commit_diff = '''
diff --git a/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations b/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations
--- a/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations
+++ b/Source/WebCore/SaferCPPExpectations/UncountedLambdaCapturesCheckerExpectations
-[ iOS ] loader/ios/LegacyPreviewLoader.mm
'''
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'diff', 'HEAD~1', '--', '*Expectations'])
            .log('stdio', stdout=commit_diff)
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='No modified expectations')
        rc = self.run_step()
        self.expect_property('user_added_tests', [])
        self.expect_property('user_removed_tests', [])
        return rc

    @expectedFailure
    def test_unmodified(self):
        self.configureStep()
        self.setProperty('builddir', 'wkdir')
        self.setProperty('buildnumber', 1234)

        commit_diff = ''
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'diff', 'HEAD~1', '--', '*Expectations'])
            .log('stdio', stdout=commit_diff)
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='No modified expectations')
        rc = self.run_step()
        self.expect_property('user_added_tests', None)
        self.expect_property('user_removed_tests', None)
        return rc

    @expectedFailure
    def test_failure(self):
        self.configureStep()
        self.setProperty('builddir', 'wkdir')
        self.setProperty('buildnumber', 1234)

        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['git', 'diff', 'HEAD~1', '--', '*Expectations'])
            .log('stdio', stdout='Failure')
            .exit(1),
        )
        self.expect_outcome(result=FAILURE, state_string='Unable to find modified expectations')
        rc = self.run_step()
        self.expect_property('user_added_tests', None)
        self.expect_property('user_removed_tests', None)
        return rc


class TestFindUnexpectedStaticAnalyzerResults(BuildStepMixinAdditions, unittest.TestCase):
    command = ['python3', 'Tools/Scripts/compare-static-analysis-results', 'wkdir/build/new', '--build-output', SCAN_BUILD_OUTPUT_DIR, '--archived-dir', 'wkdir/build/baseline', '--scan-build-path', '../swift-project/llvm-project/clang/tools/scan-build/bin/scan-build']
    upload_options = ['--builder-name', 'Safer-CPP-Checks', '--build-number', 1234, '--buildbot-worker', 'ews123', '--buildbot-master', EWS_BUILD_HOSTNAMES[0], '--report', 'https://results.webkit.org/']
    configuration = ['--architecture', 'arm64', '--platform', 'mac', '--version', '14.6.1', '--version-name', 'Sonoma', '--style', 'release', '--sdk', '23G93']
    jsonFileName = f'{SCAN_BUILD_OUTPUT_DIR}/unexpected_results.json'

    def setUp(self):
        os.environ['RESULTS_SERVER_API_KEY'] = 'test-api-key'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self, use_expectations, was_filtered=False):
        if use_expectations:
            self.setup_step(FindUnexpectedStaticAnalyzerResults(was_filtered=was_filtered))
        else:
            self.setup_step(FindUnexpectedStaticAnalyzerResultsWithoutChange(was_filtered=was_filtered))
        FindUnexpectedStaticAnalyzerResults._get_changed_files = lambda x: b'Test change 123'
        FindUnexpectedStaticAnalyzerResults.decode_results_data = lambda self: {'passes': {'project': {'checker': ['filename']}}, 'failures': {'project': {'checker': ['filename2']}}}
        self.setProperty('builddir', 'wkdir')
        self.setProperty('buildnumber', 1234)
        self.setProperty('architecture', 'arm64')
        self.setProperty('platform', 'mac')
        self.setProperty('os_version', '14.6.1')
        self.setProperty('os_name', 'Sonoma')
        self.setProperty('configuration', 'release')
        self.setProperty('build_version', '23G93')
        self.setProperty('got_revision', '1234567')
        self.setProperty('branch', 'main')
        self.setProperty('buildername', 'Safer-CPP-Checks')
        self.setProperty('workername', 'ews123')
        self.setProperty('builddir', 'wkdir')
        self.setProperty('buildnumber', 1234)
        self.setProperty('change_id', 1234)

    def test_success_no_issues(self):
        self.configureStep(False)
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        logfiles={'json': self.jsonFileName},
                        command=self.command + self.upload_options + self.configuration,
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'})
            .log('stdio', stdout='')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Found no unexpected results')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()

    @expectedFailure
    def test_new_issues(self):
        self.configureStep(False)
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        logfiles={'json': self.jsonFileName},
                        command=self.command + self.upload_options + self.configuration,
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'})
            .log('stdio', stdout='Total new issues: 19\nTotal fixed files: 3\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='19 new issues 3 fixed files')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            rc = self.run_step()
        self.assertEqual([DeleteStaticAnalyzerResults(), ArchiveStaticAnalyzerResults(), UploadStaticAnalyzerResults(), ExtractStaticAnalyzerTestResults(), DisplaySaferCPPResults()], next_steps)
        return rc

    @expectedFailure
    def test_with_expectations_results_failure(self):
        self.configureStep(True)
        FindUnexpectedStaticAnalyzerResults.filter_results_using_results_db = lambda self, logText: False
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        logfiles={'json': self.jsonFileName},
                        command=['python3', 'Tools/Scripts/compare-static-analysis-results', 'wkdir/build/new', '--build-output', SCAN_BUILD_OUTPUT_DIR, '--check-expectations', '--platform', 'mac'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'})
            .log('stdio', stdout='Total new issues: 19\nTotal fixed files: 3\n')
            .exit(0)
        )
        self.expect_outcome(result=SUCCESS, state_string='19 new issues 3 fixed files')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            rc = self.run_step()
        self.assertEqual([ValidateChange(verifyPRClosed=False, addURLs=False), RevertAppliedChanges(exclude=['new*', 'scan-build-output*']), ScanBuildWithoutChange()], next_steps)
        return rc

    @expectedFailure
    def test_with_expectations_results_success_unexpected(self):
        self.configureStep(True, was_filtered=True)
        FindUnexpectedStaticAnalyzerResults.filter_results_using_results_db = lambda self, logText: True
        FindUnexpectedStaticAnalyzerResults.write_unexpected_results_file_to_master = lambda self: None
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        logfiles={'json': self.jsonFileName},
                        command=['python3', 'Tools/Scripts/compare-static-analysis-results', 'wkdir/build/new', '--build-output', SCAN_BUILD_OUTPUT_DIR, '--check-expectations', '--platform', 'mac'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'})
            .log('stdio', stdout='Total new issues: 19\nTotal new files: 3\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='3 failing files ')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            rc = self.run_step()
        self.assertEqual([DownloadUnexpectedResultsFromMaster(), DeleteStaticAnalyzerResults(results_dir='StaticAnalyzerUnexpectedRegressions'), GenerateSaferCPPResultsIndex(), DeleteStaticAnalyzerResults(), ArchiveStaticAnalyzerResults(), UploadStaticAnalyzerResults(), ExtractStaticAnalyzerTestResults(), DisplaySaferCPPResults()], next_steps)
        return rc

    @expectedFailure
    def test_with_expectations_results_success_without_unexpected(self):
        self.configureStep(True)
        FindUnexpectedStaticAnalyzerResults.filter_results_using_results_db = lambda self, logText: True
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        logfiles={'json': self.jsonFileName},
                        command=['python3', 'Tools/Scripts/compare-static-analysis-results', 'wkdir/build/new', '--build-output', SCAN_BUILD_OUTPUT_DIR, '--check-expectations', '--platform', 'mac'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'})
            .log('stdio', stdout='Total new issues: 19\nTotal fixed files: 3\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='19 new issues 3 fixed files')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            rc = self.run_step()
        self.assertEqual([GenerateSaferCPPResultsIndex(), DeleteStaticAnalyzerResults(), ArchiveStaticAnalyzerResults(), UploadStaticAnalyzerResults(), ExtractStaticAnalyzerTestResults(), DisplaySaferCPPResults()], next_steps)
        return rc

    @expectedFailure
    def test_changed_expectations_match(self):
        self.configureStep(True)
        FindUnexpectedStaticAnalyzerResults.decode_results_data = lambda self: {'passes': {'WebCore': {'NoUncountedMemberChecker': ['css/ShorthandSerializer.cpp']}}, 'failures': {'WebCore': {'NoUncountedMemberChecker': ['inspector/agents/worker/WorkerWorkerAgent.h']}}}
        self.setProperty('user_removed_tests', ['WebCore/inspector/agents/worker/WorkerWorkerAgent.h/NoUncountedMemberChecker'])
        self.setProperty('user_added_tests', ['WebCore/css/ShorthandSerializer.cpp/NoUncountedMemberChecker'])
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        logfiles={'json': self.jsonFileName},
                        command=['python3', 'Tools/Scripts/compare-static-analysis-results', 'wkdir/build/new', '--build-output', SCAN_BUILD_OUTPUT_DIR, '--check-expectations', '--platform', 'mac'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'})
            .log('stdio', stdout='Total new issues: 1\nTotal fixed files: 1\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='1 new issue 1 fixed file')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            rc = self.run_step()
        self.assertEqual([GenerateSaferCPPResultsIndex(), DeleteStaticAnalyzerResults(), ArchiveStaticAnalyzerResults(), UploadStaticAnalyzerResults(), ExtractStaticAnalyzerTestResults(), DisplaySaferCPPResults()], next_steps)
        return rc

    def test_changed_expectations_no_match(self):
        self.configureStep(True)
        FindUnexpectedStaticAnalyzerResults.decode_results_data = lambda self: {'passes': {'WebCore': {'NoUncountedMemberChecker': ['css/ShorthandSerializer.cpp']}}, 'failures': {'WebCore': {'NoUncountedMemberChecker': ['inspector/agents/worker/WorkerWorkerAgent.h']}}}
        FindUnexpectedStaticAnalyzerResults.filter_results_using_results_db = lambda self, logText: False
        self.setProperty('user_removed_tests', [])
        self.setProperty('user_added_tests', ['WebCore/css/ShorthandSerializer.cpp/NoUncountedMemberChecker'])
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        logfiles={'json': self.jsonFileName},
                        command=['python3', 'Tools/Scripts/compare-static-analysis-results', 'wkdir/build/new', '--build-output', SCAN_BUILD_OUTPUT_DIR, '--check-expectations', '--platform', 'mac'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'})
            .log('stdio', stdout='Total new issues: 1\nTotal fixed files: 2\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='1 new issue 2 fixed files')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            return self.run_step()
        self.assertEqual([ValidateChange(verifyPRClosed=False, addURLs=False), RevertAppliedChanges(exclude=['new*', 'scan-build-output*']), ScanBuildWithoutChange()], next_steps)
        return rc

    @expectedFailure
    def test_second_pass_changed_expectations(self):
        self.configureStep(False)
        FindUnexpectedStaticAnalyzerResults.decode_results_data = lambda self: {'passes': {'WebCore': {'NoUncountedMemberChecker': []}}, 'failures': {'WebCore': {'NoUncountedMemberChecker': []}}}
        self.setProperty('test_failures', ['WebCore/inspector/agents/worker/WorkerWorkerAgent.h/NoUncountedMemberChecker'])
        self.setProperty('test_passes', [])
        self.setProperty('user_removed_tests', ['WebCore/inspector/agents/worker/WorkerWorkerAgent.h/NoUncountedMemberChecker'])
        self.setProperty('user_added_tests', [])
        self._expected_uploaded_files = ['public_html/results/Safer-CPP-Checks/1234-1234/unexpected_results.json']
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        logfiles={'json': self.jsonFileName},
                        command=self.command + self.upload_options + self.configuration,
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'})
            .log('stdio', stdout='No unexpected results\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='1 failing file ')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            rc = self.run_step()
        self.assertEqual([DownloadUnexpectedResultsFromMaster(), DeleteStaticAnalyzerResults(results_dir='StaticAnalyzerUnexpectedRegressions'), GenerateSaferCPPResultsIndex(), DeleteStaticAnalyzerResults(), ArchiveStaticAnalyzerResults(), UploadStaticAnalyzerResults(), ExtractStaticAnalyzerTestResults(), DisplaySaferCPPResults()], next_steps)
        return rc

    def test_second_pass_no_results(self):
        self.configureStep(False)
        FindUnexpectedStaticAnalyzerResults.decode_results_data = lambda self: {'passes': {'WebCore': {'NoUncountedMemberChecker': []}}, 'failures': {'WebCore': {'NoUncountedMemberChecker': ['css/ShorthandSerializer.cpp']}}}
        self.setProperty('user_added_tests', ['WebCore/css/ShorthandSerializer.cpp/NoUncountedMemberChecker'])
        next_steps = []
        self._expected_uploaded_files = ['public_html/results/Safer-CPP-Checks/1234-1234/unexpected_results.json']
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        logfiles={'json': self.jsonFileName},
                        command=self.command + self.upload_options + self.configuration,
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'})
            .log('stdio', stdout='Total failing files: 1\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='Found no unexpected results')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            rc = self.run_step()
        self.assertEqual([], next_steps)
        return rc

    BASE_IDENTIFIER = '329831@main'
    BASE_UUID = 177000000000
    EARLIER_IDENTIFIER = '329822@main'
    EARLIER_UUID = 176999990000

    def configureResultsDatabase(self, rows_by_test, latest_run=None):
        self.patch(FindUnexpectedStaticAnalyzerResults, 'filter_results_using_results_db', REAL_FILTER_RESULTS_USING_RESULTS_DB)
        self.patch(FindUnexpectedStaticAnalyzerResults, 'write_unexpected_results_file_to_master', REAL_WRITE_UNEXPECTED_RESULTS_FILE_TO_MASTER)
        self.patch(ResultsDatabase, 'has_commit', classmethod(lambda cls, commit=None: defer.succeed(True)))
        self.results_db_queries = []

        def fake_get_results(cls, suite, test=None, commit=None, configuration=None, logger=None, uuid=None):
            self.results_db_queries.append(dict(test=test, commit=commit, uuid=uuid))
            if test is None:
                return defer.succeed([{'results': [{'actual': 'FAIL'}]}])
            return defer.succeed(rows_by_test.get(test, []))

        uuid, identifier = latest_run or (None, None)
        self.patch(ResultsDatabase, 'get_results', classmethod(fake_get_results))
        self.patch(ResultsDatabase, 'latest_commit_with_results_at_or_before', classmethod(lambda cls, *args, **kwargs: defer.succeed(uuid)))
        self.patch(ResultsDatabase, 'identifier_for_uuid', classmethod(lambda cls, *args, **kwargs: defer.succeed(identifier)))

    def expectCheckExpectationsCommand(self, stdout):
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        logfiles={'json': self.jsonFileName},
                        command=['python3', 'Tools/Scripts/compare-static-analysis-results', 'wkdir/build/new', '--build-output', SCAN_BUILD_OUTPUT_DIR, '--check-expectations', '--platform', 'mac'],
                        env={'RESULTS_SERVER_API_KEY': 'test-api-key'})
            .log('stdio', stdout=stdout)
            .exit(0),
        )

    @defer.inlineCallbacks
    def test_no_results_db_data_rebuilds_without_change(self):
        self.configureStep(True)
        FindUnexpectedStaticAnalyzerResults.decode_results_data = lambda self: {'passes': {'WebCore': {'UncountedCallArgsChecker': []}}, 'failures': {'WebCore': {'UncountedCallArgsChecker': ['Modules/webtransport/DatagramSink.cpp']}}}
        self.configureResultsDatabase({})
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectCheckExpectationsCommand('Total unexpected issues: 1\nTotal unexpected failing files: 1\n')
        self.expect_outcome(result=SUCCESS, state_string='1 new issue 1 failing file ')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertEqual([ValidateChange(verifyPRClosed=False, addURLs=False), RevertAppliedChanges(exclude=['new*', 'scan-build-output*']), ScanBuildWithoutChange()], next_steps)

    @defer.inlineCallbacks
    def test_no_results_db_data_for_failures_escalates_despite_empty_passes(self):
        self.configureStep(True)
        FindUnexpectedStaticAnalyzerResults.decode_results_data = lambda self: {'passes': {}, 'failures': {'WebCore': {'UncountedCallArgsChecker': ['Modules/webtransport/DatagramSink.cpp']}}}
        self.configureResultsDatabase({})
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectCheckExpectationsCommand('Total unexpected issues: 1\nTotal unexpected failing files: 1\n')
        self.expect_outcome(result=SUCCESS, state_string='1 new issue 1 failing file ')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertEqual([ValidateChange(verifyPRClosed=False, addURLs=False), RevertAppliedChanges(exclude=['new*', 'scan-build-output*']), ScanBuildWithoutChange()], next_steps)

    @defer.inlineCallbacks
    def test_pre_existing_failure_is_filtered_without_rebuilding(self):
        self.configureStep(True)
        FindUnexpectedStaticAnalyzerResults.decode_results_data = lambda self: {'passes': {'WebCore': {'UncountedCallArgsChecker': []}}, 'failures': {'WebCore': {'UncountedCallArgsChecker': ['Modules/webtransport/DatagramSink.cpp']}}}
        self.configureResultsDatabase({'WebCore/Modules/webtransport/DatagramSink.cpp/UncountedCallArgsChecker': [{'results': [{'actual': 'FAIL'}]}]})
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectCheckExpectationsCommand('Total unexpected issues: 1\nTotal unexpected failing files: 1\n')
        self.expect_outcome(result=SUCCESS, state_string='Found no unexpected results')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertEqual([], next_steps)

    REBUILD_STEPS = [ValidateChange(verifyPRClosed=False, addURLs=False), RevertAppliedChanges(exclude=['new*', 'scan-build-output*']), ScanBuildWithoutChange()]
    DATAGRAM_SINK = 'WebCore/Modules/webtransport/DatagramSink.cpp/UncountedCallArgsChecker'
    PAGE = 'WebCore/page/Page.cpp/UncountedCallArgsChecker'

    def resultsDbLog(self):
        return self.get_nth_step(0).logs['results-db'].stdout

    def configureMainBase(self, rows_by_test, latest_run, identifier=BASE_IDENTIFIER):
        self.configureStep(True)
        self.setProperty('identifier', identifier)
        self.patch(FindUnexpectedStaticAnalyzerResults, 'decode_results_data', lambda self: {'passes': {}, 'failures': {'WebCore': {'UncountedCallArgsChecker': ['Modules/webtransport/DatagramSink.cpp', 'page/Page.cpp']}}})
        self.configureResultsDatabase(rows_by_test, latest_run=latest_run)
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))
        self.expectCheckExpectationsCommand('Total unexpected issues: 2\nTotal unexpected failing files: 2\n')
        return next_steps

    @defer.inlineCallbacks
    def test_earlier_run_filters_pre_existing_failures_without_rebuilding(self):
        next_steps = self.configureMainBase({
            self.DATAGRAM_SINK: [{'results': [{'actual': 'FAIL'}]}],
            self.PAGE: [{'results': [{'actual': 'FAIL'}]}],
        }, latest_run=(self.EARLIER_UUID, self.EARLIER_IDENTIFIER))
        self.expect_outcome(result=SUCCESS, state_string='Found no unexpected results')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertEqual([], next_steps)
        self.assertEqual({(self.EARLIER_UUID, None)}, {(query['uuid'], query['commit']) for query in self.results_db_queries})
        self.assertIn('Using safer-cpp-checks results from 329822@main, which is 9 commits before 329831@main', self.resultsDbLog())

    @defer.inlineCallbacks
    def test_earlier_run_rebuilds_when_a_failure_is_not_pre_existing(self):
        next_steps = self.configureMainBase({
            self.DATAGRAM_SINK: [{'results': [{'actual': 'FAIL'}]}],
            self.PAGE: [{'results': [{'actual': 'PASS'}]}],
        }, latest_run=(self.EARLIER_UUID, self.EARLIER_IDENTIFIER))
        self.expect_outcome(result=SUCCESS, state_string='2 failing files ')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertEqual(self.REBUILD_STEPS, next_steps)
        self.assertIn(f'{self.PAGE} is not pre-existing at 329822@main, which is 9 commits before 329831@main; rebuilding without the change to confirm', self.resultsDbLog())

    @defer.inlineCallbacks
    def test_base_run_reports_failures_that_are_not_pre_existing(self):
        next_steps = self.configureMainBase({
            self.DATAGRAM_SINK: [{'results': [{'actual': 'FAIL'}]}],
            self.PAGE: [{'results': [{'actual': 'PASS'}]}],
        }, latest_run=(self.BASE_UUID, self.BASE_IDENTIFIER))
        self._expected_uploaded_files = ['public_html/results/Safer-CPP-Checks/1234-1234/unexpected_results.json']
        self.expect_outcome(result=SUCCESS, state_string='1 failing file ')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertNotIn(ScanBuildWithoutChange(), next_steps)
        self.assertEqual({(None, self.BASE_IDENTIFIER)}, {(query['uuid'], query['commit']) for query in self.results_db_queries})
        self.assertIn('Using safer-cpp-checks results from the base commit 329831@main', self.resultsDbLog())

    @defer.inlineCallbacks
    def test_no_run_in_window_rebuilds_without_change(self):
        next_steps = self.configureMainBase({
            self.DATAGRAM_SINK: [{'results': [{'actual': 'FAIL'}]}],
            self.PAGE: [{'results': [{'actual': 'FAIL'}]}],
        }, latest_run=None)
        self.expect_outcome(result=SUCCESS, state_string='2 new issues 2 failing files ')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertEqual(self.REBUILD_STEPS, next_steps)
        self.assertEqual([], self.results_db_queries)
        self.assertIn("safer-cpp-checks results within 25 commits at or before '329831@main' could not be found", self.resultsDbLog())

    @defer.inlineCallbacks
    def test_non_main_identifier_queries_the_exact_commit(self):
        next_steps = self.configureMainBase({
            self.DATAGRAM_SINK: [{'results': [{'actual': 'FAIL'}]}],
            self.PAGE: [{'results': [{'actual': 'PASS'}]}],
        }, latest_run=(self.EARLIER_UUID, self.EARLIER_IDENTIFIER), identifier='12345@safari-7625-branch')
        self._expected_uploaded_files = ['public_html/results/Safer-CPP-Checks/1234-1234/unexpected_results.json']
        self.expect_outcome(result=SUCCESS, state_string='1 failing file ')
        with current_hostname(EWS_BUILD_HOSTNAMES[0]):
            yield self.run_step()
        self.assertNotIn(ScanBuildWithoutChange(), next_steps)
        self.assertEqual({(None, '12345@safari-7625-branch')}, {(query['uuid'], query['commit']) for query in self.results_db_queries})


class TestDownloadUnexpectedResultsfromMaster(BuildStepMixinAdditions, unittest.TestCase):
    READ_LIMIT = 1000

    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(DownloadUnexpectedResultsFromMaster(mastersrc=__file__))
        self.setProperty('buildername', 'Safer-CPP-EWS')
        self.setProperty('change_id', '123456')
        self.setProperty('buildnumber', '123')

    @staticmethod
    def downloadFileRecordingContents(limit, recorder):
        def behavior(command):
            reader = command.args['reader']
            data = reader.remote_read(limit)
            recorder(data)
            reader.remote_close()
        return behavior

    @defer.inlineCallbacks
    @expectedFailure
    def test_success(self):
        self.configureStep()
        self.expect_hidden(False)
        buf = []
        self.expectRemoteCommands(
            Expect('downloadFile', dict(
                workerdest=f'{SCAN_BUILD_OUTPUT_DIR}/unexpected_results.json', workdir='wkdir',
                blocksize=1024 * 256, maxsize=None, mode=0o0644,
                reader=ExpectRemoteRef(remotetransfer.FileReader),
            ))
            + Expect.behavior(self.downloadFileRecordingContents(self.READ_LIMIT, buf.append))
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='downloading to unexpected_results.json')

        yield self.run_step()

        buf = b''.join(buf)
        self.assertEqual(len(buf), self.READ_LIMIT)
        with open(__file__, 'rb') as masterFile:
            data = masterFile.read(self.READ_LIMIT)
            if data != buf:
                self.assertEqual(buf, data)


class TestDeleteStaticAnalyzerResults(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(DeleteStaticAnalyzerResults())
        self.setProperty('builddir', 'wkdir')

    def test_success(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['rm', '-r', os.path.join(self.getProperty('builddir'), f'build/{SCAN_BUILD_OUTPUT_DIR}/StaticAnalyzer')])
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='deleted static analyzer results')
        return self.run_step()


class TestGenerateSaferCPPResultsIndex(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        os.environ['RESULTS_SERVER_API_KEY'] = 'test-api-key'
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.setup_step(GenerateSaferCPPResultsIndex())
        self.setProperty('builddir', 'wkdir')

    def test_success(self):
        self.configureStep()
        self.expectRemoteCommands(
            ExpectShell(workdir='wkdir',
                        log_environ=False,
                        command=['python3', 'Tools/Scripts/compare-static-analysis-results', 'wkdir/build/new', '--build-output', SCAN_BUILD_OUTPUT_DIR, '--scan-build-path', '../swift-project/llvm-project/clang/tools/scan-build/bin/scan-build', '--generate-results-only'])
            .log('stdio', stdout='scan-build: 1 bug found\n')
            .exit(0),
        )
        self.expect_outcome(result=SUCCESS, state_string='generated safer cpp results')
        rc = self.run_step()
        self.expect_property('num_unexpected_issues', 1)
        return rc


class TestDisplaySaferCPPResults(BuildStepMixinAdditions, unittest.TestCase):
    HEADER = 'Safer C++ Build [#123](http://localhost:8080/#/builders/1/builds/13) (https://github.com/WebKit/WebKit/commit/7e4dc83588490a785f71acac4724e4e43a705077)\n'
    IOS_HEADER = '### iOS ' + HEADER
    MACOS_HEADER = '### macOS ' + HEADER

    def setUp(self):
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configureStep(self):
        self.maxDiff = None
        self.setup_step(DisplaySaferCPPResults())
        self.setProperty('buildnumber', '123')
        self.setProperty('github.number', '17')
        self.setProperty('repository', 'https://github.com/WebKit/WebKit')
        self.setProperty('github.head.sha', '7e4dc83588490a785f71acac4724e4e43a705077')

        def loadResultsData(self, path):
            return {
                "passes": {
                    "WebCore": {
                        "NoUncountedMemberChecker": [],
                        "RefCntblBaseVirtualDtor": [],
                        "UncountedCallArgsChecker": [],
                        "UncountedLocalVarsChecker": []
                    },
                    "WebKit": {
                        "NoUncountedMemberChecker": [],
                        "RefCntblBaseVirtualDtor": ['File17.cpp'],
                        "UncountedCallArgsChecker": [],
                        "UncountedLocalVarsChecker": []
                    }
                },
                "failures": {
                    "WebCore": {
                        "NoUncountedMemberChecker": ['File1.cpp'],
                        "RefCntblBaseVirtualDtor": [],
                        "UncountedCallArgsChecker": [],
                        "UncountedLocalVarsChecker": []
                    },
                    "WebKit": {
                        "NoUncountedMemberChecker": [],
                        "RefCntblBaseVirtualDtor": [],
                        "UncountedCallArgsChecker": [],
                        "UncountedLocalVarsChecker": []
                    }
                }
            }

        DisplaySaferCPPResults.loadResultsData = loadResultsData

    def test_success_preexisting_failures(self):
        self.configureStep()
        self.setProperty('num_unexpected_issues', 10)
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))

        self.expect_outcome(result=SUCCESS, state_string='Ignored 10 pre-existing failures')
        rc = self.run_step()
        self.assertEqual(self.getProperty('build_summary'), 'Ignored 10 pre-existing failures')
        self.assertEqual(self.getProperty('comment_text'), None)
        self.assertEqual([], next_steps)
        return rc

    def test_success_only_fixes(self):
        self.configureStep()
        self.setProperty('num_passing_files', 1)
        self.setProperty('platform', 'ios')
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))

        self.expect_outcome(result=SUCCESS, state_string='Found 1 fixed file: File17.cpp')
        rc = self.run_step()
        self.assertEqual(self.getProperty('passes'), ['File17.cpp'])
        expected_comment = self.IOS_HEADER + "\n:warning: Found 1 fixed file! Please update expectations in `Source/[Project]/SaferCPPExpectations` by running the following command and update your pull request:\n"
        expected_comment += "- `Tools/Scripts/update-safer-cpp-expectations -p WebKit --RefCntblBaseVirtualDtor File17.cpp --platform iOS`"
        self.assertEqual(self.getProperty('build_summary'), 'Found 1 fixed file: File17.cpp')
        self.assertEqual(self.getProperty('comment_text'), expected_comment)
        self.assertEqual([LeaveComment(), BlockPullRequest(), SetBuildSummary()], next_steps)
        return rc

    def test_success_no_platform(self):
        self.configureStep()
        self.setProperty('num_passing_files', 1)
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))

        self.expect_outcome(result=SUCCESS, state_string='Found 1 fixed file: File17.cpp')
        rc = self.run_step()
        self.assertEqual(self.getProperty('passes'), ['File17.cpp'])
        expected_comment = '###  ' + self.HEADER + "\n:warning: Found 1 fixed file! Please update expectations in `Source/[Project]/SaferCPPExpectations` by running the following command and update your pull request:\n"
        expected_comment += "- `Tools/Scripts/update-safer-cpp-expectations -p WebKit --RefCntblBaseVirtualDtor File17.cpp`"
        expected_comment += '\nUnable to find associated platform. See build for details.'
        self.assertEqual(self.getProperty('build_summary'), 'Found 1 fixed file: File17.cpp')
        self.assertEqual(self.getProperty('comment_text'), expected_comment)
        self.assertEqual([LeaveComment(), BlockPullRequest(), SetBuildSummary()], next_steps)
        return rc

    def test_failure_new_failures(self):
        self.configureStep()
        self.setProperty('num_unexpected_issues', 10)
        self.setProperty('num_failing_files', 1)
        self.setProperty('platform', 'mac')
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))

        self.expect_outcome(result=FAILURE, state_string='Found 10 new failures in File1.cpp')
        rc = self.run_step()
        expected_comment = self.MACOS_HEADER + ":x: Found [1 failing file with 10 issues](https://ews-build.s3-us-west-2.amazonaws.com/None/None-123/scan-build-output/new-results.html). "
        expected_comment += "Please address these issues before landing. See [WebKit Guidelines for Safer C++ Programming](https://github.com/WebKit/WebKit/wiki/Safer-CPP-Guidelines).\n(cc @rniwa)\n"
        self.assertEqual(self.getProperty('comment_text'), expected_comment)
        self.assertEqual(self.getProperty('build_finish_summary'), 'Found 10 new failures in File1.cpp')
        self.assertEqual([LeaveComment(), BlockPullRequest(), SetBuildSummary()], next_steps)
        return rc

    def test_failure_mixed(self):
        self.configureStep()
        self.setProperty('num_unexpected_issues', 10)
        self.setProperty('num_passing_files', 1)
        self.setProperty('num_failing_files', 1)
        self.setProperty('platform', 'mac')
        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))

        self.expect_outcome(result=FAILURE, state_string='Found 10 new failures in File1.cpp and found 1 fixed file: File17.cpp')
        rc = self.run_step()
        expected_comment = self.MACOS_HEADER + ":x: Found [1 failing file with 10 issues](https://ews-build.s3-us-west-2.amazonaws.com/None/None-123/scan-build-output/new-results.html). "
        expected_comment += "Please address these issues before landing. See [WebKit Guidelines for Safer C++ Programming](https://github.com/WebKit/WebKit/wiki/Safer-CPP-Guidelines).\n(cc @rniwa)\n"
        expected_comment += "\n:warning: Found 1 fixed file! Please update expectations in `Source/[Project]/SaferCPPExpectations` by running the following command and update your pull request:\n"
        expected_comment += '- `Tools/Scripts/update-safer-cpp-expectations -p WebKit --RefCntblBaseVirtualDtor File17.cpp --platform macOS`'
        self.assertEqual(self.getProperty('comment_text'), expected_comment)
        self.assertEqual(self.getProperty('build_finish_summary'), 'Found 10 new failures in File1.cpp')
        self.assertEqual([LeaveComment(), BlockPullRequest(), SetBuildSummary()], next_steps)


class TestReportBuildResultBeforeBaseline(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def configure_step(self, started_at):
        self.setup_step(ReportBuildResultBeforeBaseline())
        self.build.buildid = 1234
        self.build.results = WARNINGS
        build = dict(buildid=1234, builderid=10, number=5, results=None, started_at=started_at, complete_at=None, state_string='triggered')

        original_get = self.master.data.get

        def mock_data_get(path):
            if path == ('builds', 1234):
                return defer.succeed(build)
            return original_get(path)

        self.patch(self.master.data, 'get', mock_data_get)
        self.produced = []
        original_produce = self.master.mq.produce

        def mock_produce(routing_key, data):
            if routing_key[0] == 'ews':
                self.produced.append((routing_key, data))
            return original_produce(routing_key, data)

        self.patch(self.master.mq, 'produce', mock_produce)

    @defer.inlineCallbacks
    def test_success(self):
        self.configure_step(started_at=datetime.fromtimestamp(1700000000, tz=timezone.utc))
        self.patch(time, 'time', lambda: 1700000600.5)
        self.expect_outcome(result=SUCCESS, state_string='Reported build result')
        yield self.run_step()
        self.assertEqual(self.produced, [(
            ('ews', 'builds', '1234', 'finished-before-baseline'),
            dict(buildid=1234, builderid=10, number=5, results=WARNINGS, started_at=1700000000, complete_at=1700000600, state_string='build successful'),
        )])

    @defer.inlineCallbacks
    def test_epoch_started_at(self):
        self.configure_step(started_at=1700000000)
        self.expect_outcome(result=SUCCESS, state_string='Reported build result')
        yield self.run_step()
        self.assertEqual(self.produced[0][1]['started_at'], 1700000000)

    @defer.inlineCallbacks
    def test_exception_warns(self):
        self.configure_step(started_at=1700000000)
        mock_data_get = self.master.data.get
        self.patch(self.master.data, 'get', lambda path: defer.fail(RuntimeError('boom')) if path == ('builds', 1234) else mock_data_get(path))
        self.expect_outcome(result=WARNINGS, state_string='Reported build result (warnings)')
        yield self.run_step()
        self.assertEqual(self.produced, [])

    def test_does_not_fail_build(self):
        step = ReportBuildResultBeforeBaseline()
        self.assertFalse(step.flunkOnFailure)
        self.assertFalse(step.haltOnFailure)


class TestCheckParentBuildStatus(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_no_parent_build_info(self):
        self.setup_step(CheckParentBuildStatus())
        self.expect_outcome(result=FAILURE, state_string='No parent build information available')
        return self.run_step()

    def test_missing_parent_buildnumber(self):
        self.setup_step(CheckParentBuildStatus())
        self.setProperty('parent_builderid', 1)
        self.expect_outcome(result=FAILURE, state_string='No parent build information available')
        return self.run_step()

    def test_missing_parent_builderid(self):
        self.setup_step(CheckParentBuildStatus())
        self.setProperty('parent_buildnumber', 100)
        self.expect_outcome(result=FAILURE, state_string='No parent build information available')
        return self.run_step()

    def test_invalid_parent_builderid(self):
        self.setup_step(CheckParentBuildStatus())
        self.setProperty('parent_buildnumber', 100)
        self.setProperty('parent_builderid', 'invalid')
        self.expect_outcome(result=FAILURE, state_string='Invalid parent build information')
        return self.run_step()

    def test_after_waiting_default(self):
        step = CheckParentBuildStatus()
        self.assertFalse(step.after_waiting)

    def test_after_waiting_true(self):
        step = CheckParentBuildStatus(after_waiting=True)
        self.assertTrue(step.after_waiting)

    def test_wait_duration_constant(self):
        self.assertEqual(CheckParentBuildStatus.WAIT_DURATION_SECONDS, 300)

    def test_flunk_on_failure_false(self):
        step = CheckParentBuildStatus()
        self.assertFalse(step.flunkOnFailure)
        self.assertFalse(step.haltOnFailure)

    def test_parent_build_ongoing_returns_success(self):
        self.setup_step(CheckParentBuildStatus())
        self.setProperty('parent_buildnumber', 100)
        self.setProperty('parent_builderid', 1)

        original_get = self.master.data.get

        def mock_data_get(path):
            if path == ('builders', 1, 'builds', 100):
                return defer.succeed({'results': None})
            return original_get(path)

        self.patch(self.master.data, 'get', mock_data_get)

        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))

        self.expect_outcome(result=SUCCESS, state_string='Parent build is still in progress, waiting to re-check')
        rc = self.run_step()

        def check_steps(result):
            self.assertEqual(len(next_steps), 2)
            self.assertIsInstance(next_steps[0], WaitForDuration)
            self.assertEqual(next_steps[0].duration, CheckParentBuildStatus.WAIT_DURATION_SECONDS)
            self.assertIsInstance(next_steps[1], CheckParentBuildStatus)
            self.assertTrue(next_steps[1].after_waiting)
            return result

        rc.addCallback(check_steps)
        return rc

    def test_parent_build_success_after_waiting_returns_success(self):
        self.setup_step(CheckParentBuildStatus(after_waiting=True))
        self.setProperty('parent_buildnumber', 100)
        self.setProperty('parent_builderid', 1)

        original_get = self.master.data.get

        def mock_data_get(path):
            if path == ('builders', 1, 'builds', 100):
                return defer.succeed({'results': SUCCESS})
            return original_get(path)

        self.patch(self.master.data, 'get', mock_data_get)

        next_steps = []
        self.patch(self.build, 'addStepsAfterCurrentStep', lambda s: next_steps.extend(s))

        self.expect_outcome(result=SUCCESS, state_string='Parent build succeeded, downloading built product')
        rc = self.run_step()

        def check_steps(result):
            self.assertEqual(len(next_steps), 1)
            self.assertIsInstance(next_steps[0], DownloadBuiltProduct)
            self.assertEqual(next_steps[0].suffix, SUFFIX_WITHOUT_CHANGE)
            return result

        rc.addCallback(check_steps)
        return rc


class TestTrigger(BuildStepMixinAdditions, unittest.TestCase):
    def setUp(self):
        self.longMessage = True
        return self.setup_test_build_step()

    def tearDown(self):
        return self.tear_down_test_build_step()

    def test_defaults(self):
        step = Trigger(schedulerNames=['test-scheduler'])
        props = step.propertiesToPassToTriggers()
        self.assertIn('configuration', props)
        self.assertIn('platform', props)
        self.assertIn('fullPlatform', props)
        self.assertIn('architecture', props)
        self.assertIn('codebase', props)
        self.assertIn('retry_count', props)
        self.assertIn('os_version_builder', props)
        self.assertIn('xcode_version_builder', props)
        self.assertIn('deployment_target_builder', props)
        self.assertIn('ews_revision', props)
        self.assertIn('parent_buildnumber', props)
        self.assertIn('parent_builderid', props)
        self.assertIn('rebuild_without_change_on_builder', props)
        self.assertNotIn('github.number', props)
        self.assertNotIn('github.head.sha', props)
        self.assertNotIn('repository', props)
        self.assertFalse(step.updateSourceStamp)
        self.assertNotIn('triggers', props)

    def test_builder_version_properties_excluded_when_re_triggering_parent(self):
        step = Trigger(schedulerNames=['test-scheduler'], triggers=['tester-scheduler'])
        props = step.propertiesToPassToTriggers()
        self.assertNotIn('os_version_builder', props)
        self.assertNotIn('xcode_version_builder', props)
        self.assertNotIn('deployment_target_builder', props)

    def test_pull_request_properties_included_when_enabled(self):
        step = Trigger(schedulerNames=['test-scheduler'], pull_request=True)
        props = step.propertiesToPassToTriggers(pull_request=True)
        self.assertIn('github.base.ref', props)
        self.assertIn('github.head.ref', props)
        self.assertIn('github.head.sha', props)
        self.assertIn('github.head.repo.full_name', props)
        self.assertIn('github.number', props)
        self.assertIn('github.title', props)
        self.assertIn('repository', props)
        self.assertIn('project', props)
        self.assertIn('owners', props)
        self.assertIn('classification', props)
        self.assertIn('identifier', props)

    def test_triggers_property_included_when_triggers_set(self):
        step = Trigger(schedulerNames=['test-scheduler'], triggers=['trigger1', 'trigger2'])
        props = step.propertiesToPassToTriggers()
        self.assertIn('triggers', props)

    def test_triggers_property_passes_explicit_list(self):
        step = Trigger(schedulerNames=['test-scheduler'], triggers=['tester-a'])
        props = step.propertiesToPassToTriggers()
        # Property overloads __eq__ to return a renderable, so assert the type before the value.
        self.assertIsInstance(props['triggers'], list)
        self.assertEqual(props['triggers'], ['tester-a'])

    def test_triggers_property_is_not_a_renderable(self):
        step = Trigger(schedulerNames=['test-scheduler'], triggers=['tester-a'])
        props = step.propertiesToPassToTriggers()
        self.assertNotIsInstance(props['triggers'], properties.Property)

    def test_ews_revision_excluded_when_include_revision_false(self):
        step = Trigger(schedulerNames=['test-scheduler'], include_revision=False)
        props = step.propertiesToPassToTriggers()
        self.assertNotIn('ews_revision', props)

    def test_scheduler_names_set(self):
        step = Trigger(schedulerNames=['scheduler1', 'scheduler2'])
        self.assertEqual(step.schedulerNames, ['scheduler1', 'scheduler2'])


def make_fast_skip_master_config(scheduler_rules, fast_skip_schedulers=None):
    config = MasterConfig()
    for scheduler_name, rule in scheduler_rules.items():
        builder_name = f'builder-{scheduler_name}'
        factory = buildbot_factory.BuildFactory()
        if rule is not None:
            factory.changeRelevance = rule
        config.builders.append(BuilderConfig(name=builder_name, workernames=['worker'], factory=factory))
        config.schedulers[scheduler_name] = Triggerable(name=scheduler_name, builderNames=[builder_name])
        if rule is not None and (fast_skip_schedulers is None or scheduler_name in fast_skip_schedulers):
            config.schedulers[scheduler_name + FAST_SKIP_SCHEDULER_SUFFIX] = Triggerable(
                name=scheduler_name + FAST_SKIP_SCHEDULER_SUFFIX,
                builderNames=[builder_name],
                priority=1,
            )
    return config


class TestPartitionTriggersByRelevance(unittest.TestCase):
    TRIGGERS = [
        'api-tests-mac-ews',
        'macos-sequoia-release-wk2-tests-ews',
        'jsc-tests-x86-64-ews',
        'jsc-tests-wpe-ews',
        'macos-golden-gate-debug-webdriver-tests-ews',
    ]

    def setUp(self):
        self.master_config = make_fast_skip_master_config({
            'api-tests-mac-ews': None,
            'macos-sequoia-release-wk2-tests-ews': relevance.LAYOUT_TESTS,
            'jsc-tests-x86-64-ews': relevance.JSC,
            'jsc-tests-wpe-ews': relevance.JSC,
            'macos-golden-gate-debug-webdriver-tests-ews': relevance.WEBDRIVER_TESTS,
        })

    def test_irrelevant_testers(self):
        self.assertEqual(partition_triggers_by_relevance(self.TRIGGERS, b'+++ Source/WebCore/dom/Node.cpp', self.master_config), (
            ['api-tests-mac-ews', 'macos-sequoia-release-wk2-tests-ews'],
            ['jsc-tests-x86-64-ews-fast', 'jsc-tests-wpe-ews-fast', 'macos-golden-gate-debug-webdriver-tests-ews-fast'],
        ))

    def test_relevant_testers(self):
        self.assertEqual(partition_triggers_by_relevance(self.TRIGGERS, b'+++ Source/WebCore/dom/Node.cpp\n+++ Source/JavaScriptCore/runtime/JSObject.cpp', self.master_config), (
            ['api-tests-mac-ews', 'macos-sequoia-release-wk2-tests-ews', 'jsc-tests-x86-64-ews', 'jsc-tests-wpe-ews'],
            ['macos-golden-gate-debug-webdriver-tests-ews-fast'],
        ))
        self.assertEqual(partition_triggers_by_relevance(self.TRIGGERS, '+++ Source/WebDriver/Session.cpp', self.master_config), (
            ['api-tests-mac-ews', 'macos-sequoia-release-wk2-tests-ews', 'macos-golden-gate-debug-webdriver-tests-ews'],
            ['jsc-tests-x86-64-ews-fast', 'jsc-tests-wpe-ews-fast'],
        ))

    def test_tester_without_a_rule(self):
        # Without a relevance rule, a tester never skips a change.
        self.assertEqual(partition_triggers_by_relevance(['api-tests-mac-ews'], b'+++ docs/porting-webkit.md', self.master_config), (['api-tests-mac-ews'], []))

    def test_tester_without_a_fast_skip_scheduler(self):
        master_config = make_fast_skip_master_config({'jsc-tests-x86-64-ews': relevance.JSC}, fast_skip_schedulers=set())
        self.assertEqual(partition_triggers_by_relevance(['jsc-tests-x86-64-ews'], b'+++ Source/WebCore/dom/Node.cpp', master_config), (['jsc-tests-x86-64-ews'], []))

    def test_no_changed_files(self):
        # Force builds don't have a change, and testers run every test when they can't read the changed files.
        for changed_files in [None, b'', '']:
            self.assertEqual(partition_triggers_by_relevance(self.TRIGGERS, changed_files, self.master_config), (self.TRIGGERS, []))

    def test_no_fast_skip_schedulers(self):
        for master_config in [MasterConfig(), None]:
            self.assertEqual(partition_triggers_by_relevance(self.TRIGGERS, b'+++ Source/WebCore/dom/Node.cpp', master_config), (self.TRIGGERS, []))


class TestResultsDatabaseFailureHandling(unittest.TestCase):
    def _mock_twisted_request(self, response: Optional['TwistedAdditions.Response']) -> Any:
        return patch('ews-build.results_db.TwistedAdditions.request', lambda *args, **kwargs: defer.succeed(response))

    def _ok_response(self, payload):
        return TwistedAdditions.Response(status_code=200, content=json.dumps(payload).encode('utf-8'))

    def test_platform_for_query(self):
        for platform in ('mac', 'ios', 'win', 'playstation', 'watchos', 'tvos', 'visionos'):
            self.assertEqual(ResultsDatabase.platform_for_query(platform), platform)
        for platform in ('gtk', 'wpe'):
            self.assertEqual(ResultsDatabase.platform_for_query(platform), platform.upper())
            self.assertEqual(ResultsDatabase.platform_for_query(platform), platform.upper())

    @defer.inlineCallbacks
    def test_make_request_returns_none_on_no_response(self):
        with self._mock_twisted_request(None):
            result = yield ResultsDatabase.make_request('results-summary', suite='layout-tests', test='foo')
        self.assertIsNone(result)

    @defer.inlineCallbacks
    def test_make_request_returns_none_on_non_200(self):
        with self._mock_twisted_request(TwistedAdditions.Response(status_code=500)):
            result = yield ResultsDatabase.make_request('results-summary', suite='layout-tests', test='foo')
        self.assertIsNone(result)

    def _mock_twisted_request_sequence(self, responses):
        calls = []

        def fake_request(url, *args, **kwargs):
            calls.append(url)
            return defer.succeed(responses[len(calls) - 1])
        return patch('ews-build.results_db.TwistedAdditions.request', fake_request), calls

    @defer.inlineCallbacks
    def test_make_request_retries_once_on_no_response(self):
        mock, calls = self._mock_twisted_request_sequence([None, self._ok_response({'pass': 100})])
        logs = []
        with mock:
            result = yield ResultsDatabase.make_request('results-summary', suite='layout-tests', test='foo', logger=logs.append)
        self.assertEqual(result, {'pass': 100})
        self.assertEqual(len(calls), 2)
        self.assertEqual(logs, [f'Retrying {ResultsDatabase.HOSTNAME}/api/results-summary/layout-tests/foo\n'])

    @defer.inlineCallbacks
    def test_make_request_gives_up_after_one_retry(self):
        mock, calls = self._mock_twisted_request_sequence([None, None])
        with mock:
            result = yield ResultsDatabase.make_request('results-summary', suite='layout-tests', test='foo')
        self.assertIsNone(result)
        self.assertEqual(len(calls), 2)

    @defer.inlineCallbacks
    def test_make_request_timeout(self):
        timeouts = []

        def fake_request(url, *args, **kwargs):
            timeouts.append(kwargs.get('timeout'))
            return defer.succeed(self._ok_response({}))
        with patch('ews-build.results_db.TwistedAdditions.request', fake_request):
            yield ResultsDatabase.make_request('results-summary', suite='layout-tests', test='foo')
        self.assertEqual(timeouts, [20])

    @defer.inlineCallbacks
    def test_make_request_does_not_retry_on_non_200(self):
        mock, calls = self._mock_twisted_request_sequence([TwistedAdditions.Response(status_code=500)])
        with mock:
            result = yield ResultsDatabase.make_request('results-summary', suite='layout-tests', test='foo')
        self.assertIsNone(result)
        self.assertEqual(len(calls), 1)

    @defer.inlineCallbacks
    def test_make_request_returns_payload_on_success(self):
        with self._mock_twisted_request(self._ok_response({'pass': 95})):
            result = yield ResultsDatabase.make_request('results-summary', suite='layout-tests', test='foo')
        self.assertEqual(result, {'pass': 95})

    COMPLETE_CONFIGURATION = {'platform': 'mac', 'version': '14.6.1', 'is_simulator': False, 'architecture': 'arm64'}
    REPORTED_RESULTS = {'fast/b.html': {'actual': 'TEXT'}, 'fast/a.html': {'actual': 'CRASH'}}
    REPORTED_COMMITS = [{'repository_id': 'webkit', 'hash': 'def456', 'branch': 'main', 'timestamp': 1599000000}]

    @defer.inlineCallbacks
    def report_ews(self, response, flaky_type='WithinStepDirtyTree'):
        logs = []
        with self._mock_twisted_request(response):
            reported = yield ResultsDatabase.report_ews(
                EWSPayload(
                    suite='layout-tests', results=self.REPORTED_RESULTS, flaky_type=flaky_type,
                    configuration=self.COMPLETE_CONFIGURATION, commits=self.REPORTED_COMMITS,
                    timestamp=1600000000, details=EWSRowDetails(stage='first-run'),
                ),
                logger=lambda log: logs.append(log),
            )
        return (reported, ''.join(logs))

    @defer.inlineCallbacks
    def test_report_ews_labels_non_flaky_failures(self):
        reported, logs = yield self.report_ews(
            self._ok_response({'status': 'ok', 'tests': ['fast/a.html', 'fast/b.html']}),
            flaky_type=None,
        )
        self.assertTrue(reported)
        self.assertIn('Reported failed tests: fast/a.html, fast/b.html', logs)

    @defer.inlineCallbacks
    def test_report_ews_logs_the_request_without_the_api_key(self):
        with patch.dict(os.environ, {'RESULTS_SERVER_API_KEY': 'super-secret'}):
            reported, logs = yield self.report_ews(self._ok_response({
                'status': 'ok', 'tests': ['fast/a.html', 'fast/b.html'],
            }))
        self.assertTrue(reported)
        self.assertNotIn('api_key', logs)
        self.assertNotIn('super-secret', logs)

    @defer.inlineCallbacks
    def test_report_ews_logs_the_tests_the_server_stored(self):
        reported, logs = yield self.report_ews(self._ok_response({
            'status': 'ok', 'tests': ['fast/b.html', 'fast/a.html'],
        }))
        self.assertTrue(reported)
        self.assertIn('Reported WithinStepDirtyTree flaky tests: fast/a.html, fast/b.html', logs)

    @defer.inlineCallbacks
    def test_report_ews_reports_tests_the_server_dropped(self):
        reported, logs = yield self.report_ews(self._ok_response({'status': 'ok', 'tests': ['fast/a.html']}))
        self.assertFalse(reported)
        self.assertIn('Reported WithinStepDirtyTree flaky tests: fast/a.html', logs)
        self.assertIn('did not store fast/b.html', logs)

    @defer.inlineCallbacks
    def test_report_ews_does_not_raise_on_a_body_that_is_not_json(self):
        reported, logs = yield self.report_ews(TwistedAdditions.Response(status_code=200, content=b''))
        self.assertFalse(reported)
        self.assertIn('not JSON', logs)

    @defer.inlineCallbacks
    def test_report_ews_does_not_claim_a_write_a_silent_server_cannot_confirm(self):
        reported, logs = yield self.report_ews(self._ok_response({'status': 'ok'}))
        self.assertTrue(reported)
        self.assertIn('does not report which tests', logs)
        self.assertNotIn('Reported WithinStepDirtyTree flaky tests:', logs)

    @defer.inlineCallbacks
    def test_report_ews_does_not_claim_success_when_the_server_rejects_the_write(self):
        reported, logs = yield self.report_ews(TwistedAdditions.Response(
            status_code=400,
            content=json.dumps({
                'description': 'Cannot insert to ews_flakes_by_start_time with a partial configuration',
                'error': 'Bad Request', 'status': 'error',
            }).encode('utf-8'),
        ))
        self.assertFalse(reported)
        self.assertIn('Failed to report WithinStepDirtyTree flaky tests (status 400)', logs)
        self.assertIn('Cannot insert to ews_flakes_by_start_time', logs)
        self.assertNotIn('Reported WithinStepDirtyTree flaky tests:', logs)

    @defer.inlineCallbacks
    def test_does_result_match_returns_none_on_request_failure(self):
        with self._mock_twisted_request(None):
            result = yield ResultsDatabase.does_result_match(
                'JavaScriptCore/b3/air/AirAllocateStackByGraphColoring.cpp/NoDeleteChecker',
                result_type='FAIL', suite='safer-cpp-checks',
            )
        self.assertIsNone(result)

    @defer.inlineCallbacks
    def test_does_result_match_returns_none_when_there_is_no_result_for_the_test(self):
        with self._mock_twisted_request(self._ok_response([])):
            result = yield ResultsDatabase.does_result_match(
                'foo.cpp/Checker', result_type='FAIL', suite='safer-cpp-checks',
            )
        self.assertIsNone(result)

    @defer.inlineCallbacks
    def test_does_result_match_compares_a_real_result(self):
        with self._mock_twisted_request(self._ok_response([{'results': [{'actual': 'FAIL'}]}])):
            failing = yield ResultsDatabase.does_result_match(
                'foo.cpp/Checker', result_type='FAIL', suite='safer-cpp-checks',
            )
            passing = yield ResultsDatabase.does_result_match(
                'foo.cpp/Checker', result_type='PASS', suite='safer-cpp-checks',
            )
        self.assertTrue(failing['does_result_match'])
        self.assertFalse(passing['does_result_match'])

    def _mock_twisted_request_capturing_params(self, response):
        calls = []

        def fake_request(url, *args, **kwargs):
            calls.append((url, kwargs.get('params')))
            return defer.succeed(response)
        return patch('ews-build.results_db.TwistedAdditions.request', fake_request), calls

    @defer.inlineCallbacks
    def test_does_result_match_queries_by_uuid(self):
        mock, calls = self._mock_twisted_request_capturing_params(self._ok_response([{'results': [{'actual': 'FAIL'}]}]))
        with mock:
            result = yield ResultsDatabase.does_result_match(
                'foo.cpp/Checker', result_type='FAIL', suite='safer-cpp-checks',
                configuration={'platform': 'mac'}, uuid=176999990000,
            )
        self.assertTrue(result['does_result_match'])
        self.assertEqual(calls, [(f'{ResultsDatabase.HOSTNAME}/api/results/safer-cpp-checks/foo.cpp/Checker', {'platform': 'mac', 'uuid': 176999990000})])

    @defer.inlineCallbacks
    def test_latest_commit_with_results_at_or_before_queries_the_window(self):
        mock, calls = self._mock_twisted_request_capturing_params(self._ok_response([
            {'configuration': {'platform': 'mac', 'style': 'release', 'architecture': 'arm64'}, 'results': [{'uuid': 176999980000}]},
            {'configuration': {'platform': 'mac', 'style': 'release', 'architecture': 'x86_64'}, 'results': [{'uuid': 176999990000}]},
            {'configuration': {'platform': 'mac', 'style': 'release', 'version': '15.0'}, 'results': []},
        ]))
        with mock:
            uuid = yield ResultsDatabase.latest_commit_with_results_at_or_before('safer-cpp-checks', '329831@main', 25, {'platform': 'mac', 'style': 'release'})
        self.assertEqual(uuid, 176999990000)
        self.assertEqual(calls, [(f'{ResultsDatabase.HOSTNAME}/api/results/safer-cpp-checks', {
            'platform': 'mac', 'style': 'release', 'before_ref': '329831@main', 'after_ref': '329806@main', 'limit': 1,
        })])

    @defer.inlineCallbacks
    def test_latest_commit_with_results_at_or_before_returns_none_without_a_run(self):
        for response in (TwistedAdditions.Response(status_code=404), self._ok_response([]), self._ok_response([{'configuration': {}, 'results': []}])):
            with self._mock_twisted_request(response):
                uuid = yield ResultsDatabase.latest_commit_with_results_at_or_before('safer-cpp-checks', '329831@main', 25, {'platform': 'mac'})
            self.assertIsNone(uuid)

    @defer.inlineCallbacks
    def test_latest_commit_with_results_at_or_before_ignores_identifiers_not_on_main(self):
        mock, calls = self._mock_twisted_request_capturing_params(self._ok_response([{'results': [{'uuid': 176999990000}]}]))
        with mock:
            for commit in ('12345@safari-7625-branch', 'abcdef123456', None):
                uuid = yield ResultsDatabase.latest_commit_with_results_at_or_before('safer-cpp-checks', commit, 25, {'platform': 'mac'})
                self.assertIsNone(uuid)
        self.assertEqual(calls, [])

    @defer.inlineCallbacks
    def test_identifier_for_uuid(self):
        mock, calls = self._mock_twisted_request_capturing_params(self._ok_response([{'identifier': '329822@main', 'hash': 'abc123'}]))
        with mock:
            identifier = yield ResultsDatabase.identifier_for_uuid(176999990000)
        self.assertEqual(identifier, '329822@main')
        self.assertEqual(calls, [(f'{ResultsDatabase.HOSTNAME}/api/commits', {'uuid': 176999990000})])

        with self._mock_twisted_request(TwistedAdditions.Response(status_code=404)):
            identifier = yield ResultsDatabase.identifier_for_uuid(176999990000)
        self.assertIsNone(identifier)

    @defer.inlineCallbacks
    def test_is_test_pre_existing_failure_flags_request_failure(self):
        with self._mock_twisted_request(None):
            result = yield ResultsDatabase.is_test_pre_existing_failure('layout/test.html', suite='layout-tests')
        self.assertTrue(result['request_failed'])
        self.assertFalse(result['is_existing_failure'])

    @defer.inlineCallbacks
    def test_is_test_pre_existing_failure_on_success(self):
        with self._mock_twisted_request(self._ok_response({'pass': 10, 'warning': 0})):
            result = yield ResultsDatabase.is_test_pre_existing_failure('layout/test.html', suite='layout-tests')
        self.assertFalse(result['request_failed'])
        self.assertTrue(result['is_existing_failure'])


if __name__ == '__main__':
    unittest.main()


class TestIsTestFlakyClassifier(unittest.TestCase):
    SUBMITTER = 'issacroy'
    TEST = 'layout/test.html'

    def _response(self, rows=None):
        # rows=None simulates the find endpoint's 404 (no results for this test in that table).
        if rows is None:
            return TwistedAdditions.Response(status_code=404)
        payload = [{'test': 'layout/test.html', 'configuration': {}, 'results': rows}]
        return TwistedAdditions.Response(status_code=200, content=json.dumps(payload).encode('utf-8'))

    def _submitter_of(self, build: Optional[int]) -> list:
        return [f'author-of-{build}'] if build is not None else []

    def _flaky_row(
        self, flaky_type: Optional[str], build: Optional[int] = None,
        pr_number: Optional[int] = None, authors: Optional[list] = None,
    ) -> dict:
        return {'flaky_type': flaky_type, 'details': {
            'build_url': self._builder_url(build) if build is not None else None,
            'pr_number': pr_number,
            'authors': self._submitter_of(build) if authors is None else authors,
        }}

    def _failed_row(
        self, build: Optional[int] = None, pr_number: Optional[int] = None, authors: Optional[list] = None,
    ) -> dict:
        return {'details': {
            'build_url': self._builder_url(build) if build is not None else None,
            'pr_number': pr_number, 'authors': authors or [],
        }}

    def _mock(self, flaky_response, failed_response):
        # The flaky table is asked first, then the failed one; route on which table was requested.
        def fake_request(*args, **kwargs):
            params = kwargs.get('params') or {}
            return defer.succeed(flaky_response if params.get('flaky') == 'true' else failed_response)
        return patch('ews-build.results_db.TwistedAdditions.request', fake_request)

    def _builder_url(self, build: int) -> str:
        return f'https://ews-build.webkit.org/#/builders/72/builds/{build}'

    @defer.inlineCallbacks
    def _verdicts_for(
        self, flaky_rows: Optional[list] = None, failed_rows: Optional[list] = None,
        authors: tuple = (SUBMITTER,), pr_number: Optional[int] = None,
    ) -> Generator[Any, Any, tuple]:
        with self._mock(self._response(rows=flaky_rows), self._response(rows=failed_rows)):
            verdicts, logs = yield ResultsDatabase.flaky_verdicts_for(
                [self.TEST], suite='layout-tests', authors=list(authors), pr_number=pr_number,
            )
        return (verdicts, logs)

    @defer.inlineCallbacks
    def test_a_clean_tree_flake_is_flaky(self):
        rows = [self._flaky_row('WithinStepCleanTree', 7), self._flaky_row('WithinStepCleanTree', 8)]
        verdicts, _ = yield self._verdicts_for(rows, authors=())
        result = verdicts[self.TEST]
        self.assertEqual(result.flaky_type, 'CleanTree')
        self.assertEqual(result.build_urls, {self._builder_url(7), self._builder_url(8)})

    @defer.inlineCallbacks
    def test_a_single_build_of_clean_tree_evidence_does_not_convict(self) -> Generator[Any, Any, None]:
        # GTK-WK2-Tests-EWS build 153043 excused a crash on evidence from build 153004, the same pull
        # request by the same author, and the test then failed 9 of 14 runs on main after it landed.
        rows = [self._flaky_row('WithinStepCleanTree', 153004, 72787, [self.SUBMITTER])]
        verdicts, logs = yield self._verdicts_for(rows)
        self.assertFalse(verdicts[self.TEST].is_flaky)
        self.assertIn('layout/test.html: 1 clean-tree row(s) come from 1 build(s) and 1 author(s), fewer than the 2 build(s) and 2 author(s) the clean-tree rule needs', logs)
        self.assertNotIn("recorded by this change's own author(s)", logs)

    @defer.inlineCallbacks
    def test_clean_tree_own_pull_request_and_author_row_still_counts_toward_the_threshold(self) -> Generator[Any, Any, None]:
        rows = [
            self._flaky_row('WithinStepCleanTree', 153004, 72787, [self.SUBMITTER]),
            self._flaky_row('WithinStepCleanTree', 152980, 72701, ['aperturedev']),
        ]
        verdicts, logs = yield self._verdicts_for(rows, pr_number=72787)
        result = verdicts[self.TEST]
        self.assertEqual(result.flaky_type, 'CleanTree')
        self.assertEqual(result.authors, {self.SUBMITTER, 'aperturedev'})
        self.assertEqual(result.pr_numbers, {72787, 72701})
        self.assertEqual(result.build_urls, {self._builder_url(153004), self._builder_url(152980)})
        self.assertNotIn("recorded by this change's own pull request", logs)
        self.assertNotIn("recorded by this change's own author(s)", logs)

    @defer.inlineCallbacks
    def test_a_clean_tree_row_the_change_wrote_itself_is_within_build_evidence(self) -> Generator[Any, Any, None]:
        failed = [self._failed_row(pr_number=n, authors=[author]) for n, author in enumerate(['alice', 'bob', 'alice'], start=1)]
        own = [self._flaky_row('WithinStepCleanTree', 153004, 72787, ['webkit-commit-queue'])]
        verdicts, logs = yield self._verdicts_for(own, failed, pr_number=72787)
        self.assertEqual(verdicts[self.TEST].flaky_type, 'BetweenBuilds')
        self.assertTrue(verdicts[self.TEST].intra_build_evidence)
        self.assertNotIn('BetweenBuilds with no within-build flakiness recorded', logs)

    @defer.inlineCallbacks
    def test_clean_tree_rows_sharing_one_build_do_not_convict(self) -> Generator[Any, Any, None]:
        rows = [
            self._flaky_row('WithinStepCleanTree', 153004, 72787, ['aperturedev']),
            self._flaky_row('WithinStepCleanTree', 153004, 72701, ['jsmith-webkit']),
            self._flaky_row('WithinStepCleanTree', 153004, 72650, ['dpettifer']),
        ]
        verdicts, logs = yield self._verdicts_for(rows, authors=())
        self.assertFalse(verdicts[self.TEST].is_flaky)
        self.assertIn('layout/test.html: 3 clean-tree row(s) come from 1 build(s) and 3 author(s), fewer than the 2 build(s) and 2 author(s) the clean-tree rule needs', logs)

    @defer.inlineCallbacks
    def test_clean_tree_rows_from_one_author_do_not_convict(self) -> Generator[Any, Any, None]:
        # These four builds are a real escape, not a hypothetical: one author's own stack.
        rows = [
            self._flaky_row('WithinStepCleanTree', build, pr, ['alanbaradlay'])
            for build, pr in ((156322, 74305), (156323, 74304), (156325, 74303), (156326, 74302))
        ]
        verdicts, logs = yield self._verdicts_for(rows, authors=())
        self.assertFalse(verdicts[self.TEST].is_flaky)
        self.assertIn('layout/test.html: 4 clean-tree row(s) come from 4 build(s) and 1 author(s), fewer than the 2 build(s) and 2 author(s) the clean-tree rule needs', logs)

    @defer.inlineCallbacks
    def test_a_single_build_of_clean_tree_evidence_falls_through_to_the_dirty_tree_rule(self) -> Generator[Any, Any, None]:
        rows = [
            self._flaky_row('WithinStepCleanTree', 153004, 72787, [self.SUBMITTER]),
            self._flaky_row('WithinStepDirtyTree', 152980, 72701, ['aperturedev']),
            self._flaky_row('WithinStepDirtyTree', 152950, 72650, ['jsmith-webkit']),
        ]
        verdicts, logs = yield self._verdicts_for(rows)
        result = verdicts[self.TEST]
        self.assertEqual(result.flaky_type, 'DirtyTree')
        self.assertEqual(result.pr_numbers, {72701, 72650})
        self.assertIn('layout/test.html: 1 clean-tree row(s) come from 1 build(s) and 1 author(s), fewer than the 2 build(s) and 2 author(s) the clean-tree rule needs', logs)

    @defer.inlineCallbacks
    def test_clean_tree_evidence_below_its_threshold_does_not_fill_the_dirty_tree_quota(self) -> Generator[Any, Any, None]:
        rows = [
            self._flaky_row('WithinStepCleanTree', 1, 101, ['alice']),
            self._flaky_row('WithinStepDirtyTree', 2, 102, ['bob']),
        ]
        verdicts, _ = yield self._verdicts_for(rows, authors=())
        self.assertFalse(verdicts[self.TEST].is_flaky)

    @defer.inlineCallbacks
    def test_the_dirty_tree_rule_does_not_count_the_change_s_own_author(self) -> Generator[Any, Any, None]:
        rows = [
            self._flaky_row('WithinStepDirtyTree', 153004, 72787, [self.SUBMITTER]),
            self._flaky_row('WithinStepDirtyTree', 152980, 72701, ['aperturedev']),
        ]
        verdicts, logs = yield self._verdicts_for(rows)
        self.assertFalse(verdicts[self.TEST].is_flaky)
        self.assertIn("layout/test.html: Ignored 1 WithinStepDirtyTree row(s) recorded by this change's own author(s)", logs)

    @defer.inlineCallbacks
    def test_the_dirty_tree_rule_does_not_count_the_change_s_own_pull_request(self) -> Generator[Any, Any, None]:
        rows = [
            self._flaky_row('WithinStepDirtyTree', 153004, 72787, ['webkit-commit-queue']),
            self._flaky_row('BetweenStepsDirtyTree', 152980, 72701, ['aperturedev', 'jsmith-webkit']),
        ]
        verdicts, logs = yield self._verdicts_for(rows, pr_number=72787)
        self.assertFalse(verdicts[self.TEST].is_flaky)
        self.assertIn("layout/test.html: Ignored 1 WithinStepDirtyTree row(s) recorded by this change's own pull request (#72787)", logs)

    @defer.inlineCallbacks
    def test_the_dirty_tree_rule_convicts_when_the_submitter_wrote_none_of_the_rows(self) -> Generator[Any, Any, None]:
        rows = [
            self._flaky_row('WithinStepDirtyTree', 152980, 72701, ['aperturedev']),
            self._flaky_row('BetweenStepsDirtyTree', 152950, 72650, ['jsmith-webkit']),
        ]
        verdicts, logs = yield self._verdicts_for(rows)
        result = verdicts[self.TEST]
        self.assertEqual(result.flaky_type, 'DirtyTree')
        self.assertEqual(result.pr_numbers, {72701, 72650})
        self.assertEqual(result.authors, {'aperturedev', 'jsmith-webkit'})
        self.assertNotIn("recorded by this change's own author(s)", logs)

    @defer.inlineCallbacks
    def test_the_dirty_tree_rule_with_every_row_written_by_the_submitter(self) -> Generator[Any, Any, None]:
        rows = [
            self._flaky_row('WithinStepDirtyTree', build, 72787, [self.SUBMITTER])
            for build in (153004, 153043)
        ]
        verdicts, logs = yield self._verdicts_for(rows)
        self.assertEqual(verdicts[self.TEST], FlakyVerdict())
        self.assertIsNone(verdicts[self.TEST].flaky_type)
        self.assertIn("layout/test.html: Ignored 2 WithinStepDirtyTree row(s) recorded by this change's own author(s)", logs)

    @defer.inlineCallbacks
    def test_two_dirty_tree_pull_requests_is_flaky(self):
        rows = [
            self._flaky_row('WithinStepDirtyTree', n, n, [author])
            for n, author in enumerate(['alice', 'bob'], start=1)
        ]
        verdicts, _ = yield self._verdicts_for(rows, authors=())
        result = verdicts[self.TEST]
        self.assertEqual(result.flaky_type, 'DirtyTree')
        self.assertEqual(result.pr_numbers, {1, 2})
        self.assertEqual(result.authors, {'alice', 'bob'})
        self.assertEqual(result.build_urls, {self._builder_url(1), self._builder_url(2)})

    @defer.inlineCallbacks
    def test_retrying_one_pull_request_does_not_excuse_its_own_failure(self):
        # build_url carries the build number, so an EWS retry is a distinct build.
        rows = [
            self._flaky_row('WithinStepDirtyTree', n, 99, ['alice'])
            for n in range(1, 6)
        ]
        verdicts, _ = yield self._verdicts_for(rows, authors=())
        self.assertFalse(verdicts[self.TEST].is_flaky)

    @defer.inlineCallbacks
    def test_a_missing_pull_request_is_not_a_second_pull_request(self):
        rows = [
            self._flaky_row('WithinStepDirtyTree', 1, 1, ['alice']),
            self._flaky_row('WithinStepDirtyTree', 2, authors=['bob']),
        ]
        verdicts, _ = yield self._verdicts_for(rows, authors=())
        self.assertFalse(verdicts[self.TEST].is_flaky)

    @defer.inlineCallbacks
    def test_a_single_author_across_two_pull_requests_is_not_flaky(self) -> Generator[Any, Any, None]:
        # A stack of pull requests is one author's work, so the parent commit's own regression must
        # not excuse itself: a build's first run writes rows its own re-run then reads.
        rows = [
            self._flaky_row('WithinStepDirtyTree', n, n, ['alice'])
            for n in range(1, 4)
        ]
        verdicts, _ = yield self._verdicts_for(rows, authors=())
        self.assertFalse(verdicts[self.TEST].is_flaky)

    @defer.inlineCallbacks
    def test_dirty_tree_pull_requests_with_no_author_not_flaky(self):
        rows = [
            self._flaky_row('WithinStepDirtyTree', n, n, authors=[])
            for n in range(1, 4)
        ]
        verdicts, _ = yield self._verdicts_for(rows, authors=())
        self.assertFalse(verdicts[self.TEST].is_flaky)

    @defer.inlineCallbacks
    def test_a_row_recording_no_flakiness_at_all_is_ignored(self):
        # flaky_type is required in the flaky table, so a null means malformed data.
        rows = [
            self._flaky_row(None, 1),
            self._flaky_row('SomethingNewerReports', 2),
        ]
        verdicts, logs = yield self._verdicts_for(rows, authors=())

        self.assertFalse(verdicts[self.TEST].is_flaky)
        self.assertIn('SomethingNewerReports', logs)

    @defer.inlineCallbacks
    def test_flakiness_recorded_under_an_unknown_name_is_reported(self):
        # A results database holding a value this EWS does not know counts the row for nothing, which
        # is what deploying the two halves out of order looks like.
        rows = [self._flaky_row('SomethingNewerReports', 7)]
        verdicts, logs = yield self._verdicts_for(rows, authors=())

        self.assertFalse(verdicts[self.TEST].is_flaky)
        self.assertIn('SomethingNewerReports', logs)

    @defer.inlineCallbacks
    def test_a_flake_row_with_no_flaky_type_logs_its_own_line(self) -> Generator[Any, Any, None]:
        rows = [self._flaky_row(None, 1)]
        verdicts, logs = yield self._verdicts_for(rows, authors=())

        self.assertFalse(verdicts[self.TEST].is_flaky)
        self.assertIn('layout/test.html: Ignored 1 flake row(s) that carried no flaky_type', logs)
        self.assertNotIn('Ignored flakiness recorded as Failed', logs)

    @defer.inlineCallbacks
    def test_dirty_tree_same_build_deduped_not_flaky(self):
        rows = [
            self._flaky_row('WithinStepDirtyTree', 42, 7, ['alice'])
            for _ in range(3)
        ]
        verdicts, _ = yield self._verdicts_for(rows, authors=())
        result = verdicts[self.TEST]
        self.assertFalse(result.is_flaky)

    @defer.inlineCallbacks
    def test_a_verdict_records_whether_any_build_saw_the_flakiness(self):
        failed = [self._failed_row(pr_number=n, authors=[a]) for n, a in enumerate(['alice', 'bob', 'alice'], start=1)]
        verdicts, _ = yield self._verdicts_for(failed_rows=failed, authors=())
        self.assertFalse(verdicts[self.TEST].intra_build_evidence)

        short_of_a_verdict = [self._flaky_row('WithinStepDirtyTree', 1, 9)]
        verdicts, _ = yield self._verdicts_for(short_of_a_verdict, failed, authors=())
        self.assertTrue(verdicts[self.TEST].intra_build_evidence)

    @defer.inlineCallbacks
    def test_a_conviction_keeps_its_evidence_when_a_later_query_fails(self):
        convicted = [{'test': 'a.html', 'configuration': {}, 'results': [
            self._flaky_row('WithinStepDirtyTree', 1, 1, ['alice']),
            self._flaky_row('WithinStepDirtyTree', 2, 2, ['bob']),
        ]}]
        flaky = TwistedAdditions.Response(status_code=200, content=json.dumps(convicted).encode('utf-8'))

        def fake_request(*args, **kwargs):
            if (kwargs.get('params') or {}).get('flaky') == 'true':
                return defer.succeed(flaky)
            return defer.succeed(TwistedAdditions.Response(status_code=500))

        with patch('ews-build.results_db.TwistedAdditions.request', fake_request):
            verdicts, _ = yield ResultsDatabase.flaky_verdicts_for(['a.html', 'b.html'], suite='layout-tests')

        self.assertEqual(verdicts['a.html'].flaky_type, 'DirtyTree')
        self.assertTrue(verdicts['a.html'].intra_build_evidence)
        self.assertTrue(verdicts['b.html'].request_failed)

    @defer.inlineCallbacks
    def test_between_builds_reports_whether_any_build_saw_the_flakiness(self):
        failed = [
            self._failed_row(pr_number=n, authors=[author])
            for n, author in enumerate(['alice', 'bob', 'alice'], start=1)
        ]

        verdicts, logs = yield self._verdicts_for(failed_rows=failed, authors=())
        self.assertEqual(verdicts[self.TEST].flaky_type, 'BetweenBuilds')
        self.assertIn('BetweenBuilds with no within-build flakiness recorded', logs)
        self.assertIn(self.TEST, logs)

        # One dirty-tree row is short of a verdict on its own, but it is still an inconsistency
        # some build observed, so this conviction is not the between-builds rule acting alone.
        short_of_a_verdict = [self._flaky_row('WithinStepDirtyTree', 1, 9)]
        verdicts, logs = yield self._verdicts_for(short_of_a_verdict, failed, authors=())
        self.assertEqual(verdicts[self.TEST].flaky_type, 'BetweenBuilds')
        self.assertNotIn('BetweenBuilds with no within-build flakiness recorded', logs)

    @defer.inlineCallbacks
    def test_a_within_build_row_the_change_wrote_itself_is_not_within_build_evidence(self) -> Generator[Any, Any, None]:
        failed = [self._failed_row(pr_number=n, authors=[author]) for n, author in enumerate(['alice', 'bob', 'alice'], start=1)]
        own = [self._flaky_row('WithinStepDirtyTree', 153004, 72787, ['webkit-commit-queue'])]
        verdicts, logs = yield self._verdicts_for(own, failed, pr_number=72787)
        self.assertEqual(verdicts[self.TEST].flaky_type, 'BetweenBuilds')
        self.assertFalse(verdicts[self.TEST].intra_build_evidence)
        self.assertIn('BetweenBuilds with no within-build flakiness recorded', logs)

    @defer.inlineCallbacks
    def test_a_within_build_row_from_another_pull_request_is_within_build_evidence(self) -> Generator[Any, Any, None]:
        failed = [self._failed_row(pr_number=n, authors=[author]) for n, author in enumerate(['alice', 'bob', 'alice'], start=1)]
        elsewhere = [self._flaky_row('WithinStepDirtyTree', 152980, 72701, ['aperturedev'])]
        verdicts, logs = yield self._verdicts_for(elsewhere, failed, pr_number=72787)
        self.assertEqual(verdicts[self.TEST].flaky_type, 'BetweenBuilds')
        self.assertTrue(verdicts[self.TEST].intra_build_evidence)
        self.assertNotIn('BetweenBuilds with no within-build flakiness recorded', logs)

    @defer.inlineCallbacks
    def test_between_builds_three_prs_two_authors_is_flaky(self):
        rows = [
            self._failed_row(1, 1, ['alice']),
            self._failed_row(2, 2, ['bob']),
            self._failed_row(3, 3, ['alice']),
        ]
        verdicts, _ = yield self._verdicts_for(failed_rows=rows, authors=())
        result = verdicts[self.TEST]
        self.assertEqual(result.flaky_type, 'BetweenBuilds')
        self.assertEqual(result.pr_numbers, {1, 2, 3})
        self.assertEqual(result.build_urls, {self._builder_url(1), self._builder_url(2), self._builder_url(3)})

    @defer.inlineCallbacks
    def test_between_builds_too_few_prs_not_flaky(self):
        rows = [
            self._failed_row(pr_number=1, authors=['alice']),
            self._failed_row(pr_number=2, authors=['bob']),
        ]
        verdicts, _ = yield self._verdicts_for(failed_rows=rows, authors=())
        result = verdicts[self.TEST]
        self.assertFalse(result.is_flaky)

    @defer.inlineCallbacks
    def test_between_builds_single_author_not_flaky(self):
        # 3 PRs but all from one author-set -> fails the >=2 distinct author-sets floor.
        rows = [self._failed_row(pr_number=n, authors=['alice']) for n in range(1, 4)]
        verdicts, _ = yield self._verdicts_for(failed_rows=rows, authors=())
        result = verdicts[self.TEST]
        self.assertFalse(result.is_flaky)

    @defer.inlineCallbacks
    def test_between_builds_does_not_count_the_change_s_own_pull_request(self) -> Generator[Any, Any, None]:
        rows = [
            self._failed_row(153004, 72787, ['webkit-commit-queue']),
            self._failed_row(152980, 72701, ['aperturedev']),
            self._failed_row(152950, 72650, ['jsmith-webkit']),
        ]
        verdicts, logs = yield self._verdicts_for(failed_rows=rows, pr_number=72787)
        self.assertFalse(verdicts[self.TEST].is_flaky)
        self.assertIn("layout/test.html: Ignored 1 Failed row(s) recorded by this change's own pull request (#72787)", logs)

    @defer.inlineCallbacks
    def test_the_change_s_own_pull_request_does_not_fill_the_between_builds_quota(self) -> Generator[Any, Any, None]:
        rows = [
            self._failed_row(153004, 72787, ['webkit-commit-queue']),
            self._failed_row(153043, 72787, ['webkit-commit-queue']),
            self._failed_row(152980, 72701, ['aperturedev']),
            self._failed_row(152950, 72650, ['jsmith-webkit']),
        ]
        verdicts, logs = yield self._verdicts_for(failed_rows=rows, pr_number=72787)
        result = verdicts[self.TEST]
        self.assertFalse(result.is_flaky)
        self.assertIn("layout/test.html: Ignored 2 Failed row(s) recorded by this change's own pull request (#72787)", logs)

    @defer.inlineCallbacks
    def test_the_two_rejection_reasons_are_reported_separately(self) -> Generator[Any, Any, None]:
        rows = [
            self._failed_row(153004, 72787, ['webkit-commit-queue']),
            self._failed_row(152901, 72602, [self.SUBMITTER]),
            self._failed_row(152980, 72701, ['aperturedev']),
        ]
        verdicts, logs = yield self._verdicts_for(failed_rows=rows, pr_number=72787)
        self.assertFalse(verdicts[self.TEST].is_flaky)
        self.assertIn("layout/test.html: Ignored 1 Failed row(s) recorded by this change's own pull request (#72787)", logs)
        self.assertIn("layout/test.html: Ignored 1 Failed row(s) recorded by this change's own author(s)", logs)

    @defer.inlineCallbacks
    def test_between_builds_does_not_count_the_change_s_own_author(self) -> Generator[Any, Any, None]:
        rows = [
            self._failed_row(153004, 72787, [self.SUBMITTER]),
        ] + [
            self._failed_row(build, pr, ['aperturedev'])
            for pr, build in ((72701, 152980), (72650, 152950), (72602, 152901))
        ]
        verdicts, logs = yield self._verdicts_for(failed_rows=rows)
        self.assertFalse(verdicts[self.TEST].is_flaky)
        self.assertIn("layout/test.html: Ignored 1 Failed row(s) recorded by this change's own author(s)", logs)

    @defer.inlineCallbacks
    def test_between_builds_convicts_when_the_submitter_wrote_none_of_the_rows(self) -> Generator[Any, Any, None]:
        rows = [
            self._failed_row(152980, 72701, ['aperturedev']),
            self._failed_row(152950, 72650, ['jsmith-webkit']),
            self._failed_row(152901, 72602, ['aperturedev']),
        ]
        verdicts, logs = yield self._verdicts_for(failed_rows=rows)
        result = verdicts[self.TEST]
        self.assertEqual(result.flaky_type, 'BetweenBuilds')
        self.assertEqual(result.pr_numbers, {72701, 72650, 72602})
        self.assertEqual(result.authors, {'aperturedev', 'jsmith-webkit'})
        self.assertNotIn("recorded by this change's own author(s)", logs)

    @defer.inlineCallbacks
    def test_between_builds_still_reports_rows_recording_no_author(self) -> Generator[Any, Any, None]:
        rows = [
            self._failed_row(build, pr)
            for pr, build in ((72701, 152980), (72650, 152950), (72602, 152901))
        ]
        verdicts, logs = yield self._verdicts_for(failed_rows=rows)
        self.assertFalse(verdicts[self.TEST].is_flaky)
        self.assertIn('layout/test.html: 3 row(s) record no author, so the between-builds rule saw 0 of the 2 it needs', logs)
        self.assertIn('across 3 pull request(s)', logs)
        self.assertNotIn("recorded by this change's own author(s)", logs)

    @defer.inlineCallbacks
    def test_between_builds_with_every_row_written_by_the_submitter(self) -> Generator[Any, Any, None]:
        rows = [
            self._failed_row(build, 72787, [self.SUBMITTER])
            for build in (153004, 153043)
        ]
        verdicts, logs = yield self._verdicts_for(failed_rows=rows)
        self.assertEqual(verdicts[self.TEST], FlakyVerdict())
        self.assertIsNone(verdicts[self.TEST].flaky_type)
        self.assertIn("layout/test.html: Ignored 2 Failed row(s) recorded by this change's own author(s)", logs)

    @defer.inlineCallbacks
    def test_between_builds_counts_a_row_the_submitter_co_authored(self) -> Generator[Any, Any, None]:
        rows = [
            self._failed_row(153004, 72787, ['aperturedev', self.SUBMITTER]),
            self._failed_row(152980, 72701, ['jsmith-webkit']),
            self._failed_row(152950, 72650, ['dpettifer']),
            self._failed_row(152870, 72590, [self.SUBMITTER]),
        ]
        verdicts, logs = yield self._verdicts_for(failed_rows=rows)
        result = verdicts[self.TEST]
        self.assertEqual(result.flaky_type, 'BetweenBuilds')
        self.assertEqual(result.pr_numbers, {72787, 72701, 72650})
        self.assertEqual(result.authors, {'aperturedev', 'issacroy', 'jsmith-webkit', 'dpettifer'})
        self.assertIn("layout/test.html: Ignored 1 Failed row(s) recorded by this change's own author(s)", logs)

    @defer.inlineCallbacks
    def test_no_history_not_flaky(self):
        verdicts, _ = yield self._verdicts_for(authors=())
        result = verdicts[self.TEST]
        self.assertFalse(result.is_flaky)

    @defer.inlineCallbacks
    def test_a_body_that_is_not_a_list_of_entries_is_a_failed_query(self):
        for content, expected in (
            (b'<html>502 Bad Gateway</html>', 'not json'),
            (b'{"tests": []}', 'unexpected shape'),
            (b'["a.html"]', 'unexpected shape'),
        ):
            malformed = TwistedAdditions.Response(status_code=200, content=content)
            with self._mock(malformed, self._response()):
                verdicts, logs = yield ResultsDatabase.flaky_verdicts_for(['a.html'], suite='layout-tests')

            self.assertTrue(verdicts['a.html'].request_failed, content)
            self.assertFalse(verdicts['a.html'].is_flaky, content)
            self.assertIn(expected, logs, content)

    @defer.inlineCallbacks
    def test_asking_about_no_tests_does_not_query(self):
        # Every failure being pre-existing leaves nothing to classify, and the endpoint rejects a
        # query naming no test.
        def fail_if_called(*args, **kwargs):
            self.fail('queried the results database with no tests')

        with patch('ews-build.results_db.TwistedAdditions.request', fail_if_called):
            verdicts, logs = yield ResultsDatabase.flaky_verdicts_for([], suite='layout-tests')

        self.assertEqual(verdicts, {})
        self.assertEqual(logs, '')

    @defer.inlineCallbacks
    def test_an_entry_naming_no_test_is_a_failed_query(self):
        # A results database predating the batched endpoint answers without naming the test. Matching
        # nothing, those entries would otherwise be dropped and every test would read as not flaky.
        payload = [{'configuration': {}, 'results': [self._flaky_row('WithinStepCleanTree', 1)]}]
        nameless = TwistedAdditions.Response(status_code=200, content=json.dumps(payload).encode('utf-8'))
        with self._mock(nameless, self._response()):
            verdicts, logs = yield ResultsDatabase.flaky_verdicts_for(['a.html'], suite='layout-tests')

        self.assertTrue(verdicts['a.html'].request_failed)
        self.assertFalse(verdicts['a.html'].is_flaky)
        self.assertIn('naming no test', logs)

    @defer.inlineCallbacks
    def test_a_batch_classifies_every_test_it_asked_about(self):
        # Two of the three are convicted by the first table. Dropping them from the list while
        # iterating it would skip the one in between, which would then read as not flaky.
        rows = [
            {'test': 'a.html', 'configuration': {}, 'results': [
                self._flaky_row('WithinStepCleanTree', 1), self._flaky_row('WithinStepCleanTree', 2),
            ]},
            {'test': 'b.html', 'configuration': {}, 'results': [
                self._flaky_row('WithinStepCleanTree', 3), self._flaky_row('WithinStepCleanTree', 4),
            ]},
        ]
        flaky = TwistedAdditions.Response(status_code=200, content=json.dumps(rows).encode('utf-8'))
        with self._mock(flaky, self._response()):
            verdicts, _ = yield ResultsDatabase.flaky_verdicts_for(
                ['a.html', 'b.html', 'c.html'], suite='layout-tests',
            )

        self.assertEqual(verdicts['a.html'].flaky_type, 'CleanTree')
        self.assertEqual(verdicts['b.html'].flaky_type, 'CleanTree')
        self.assertFalse(verdicts['c.html'].is_flaky)

    @defer.inlineCallbacks
    def test_a_large_batch_is_split_across_requests(self):
        tests = [f'imported/w3c/web-platform-tests/css/very/long/path/test-{n}.html' for n in range(45)]
        captured = []

        def fake_request(*args, **kwargs):
            params = kwargs.get('params') or {}
            captured.append(params)
            asked = params['tests']
            rows = [
                {'test': test, 'configuration': {}, 'results': [
                    self._flaky_row('WithinStepCleanTree', n), self._flaky_row('WithinStepCleanTree', n + 1000),
                ]}
                for n, test in enumerate(asked, start=1)
            ] if params.get('flaky') == 'true' else []
            if not rows:
                return defer.succeed(TwistedAdditions.Response(status_code=404))
            return defer.succeed(TwistedAdditions.Response(status_code=200, content=json.dumps(rows).encode('utf-8')))

        with patch('ews-build.results_db.TwistedAdditions.request', fake_request):
            verdicts, _ = yield ResultsDatabase.flaky_verdicts_for(tests, suite='layout-tests')

        for params in captured:
            self.assertLessEqual(len(params['tests']), ResultsDatabase.TESTS_PER_FLAKY_QUERY)
        self.assertGreater(len(captured), 2)
        self.assertLess(max(len(params['tests']) for params in captured), len(tests))
        self.assertEqual(sorted(test for params in captured for test in params['tests']), sorted(tests))
        self.assertEqual(sorted(verdicts), sorted(tests))
        for test in tests:
            self.assertEqual(verdicts[test].flaky_type, 'CleanTree', test)

    @defer.inlineCallbacks
    def test_a_chunk_with_no_history_does_not_stop_the_rest(self):
        tests = [f'test-{n}.html' for n in range(45)]
        answered = []

        def fake_request(*args, **kwargs):
            params = kwargs.get('params') or {}
            answered.append(params['tests'])
            if params.get('flaky') != 'true' or len(answered) == 1:
                return defer.succeed(TwistedAdditions.Response(status_code=404))
            rows = [
                {'test': test, 'configuration': {}, 'results': [
                    self._flaky_row('WithinStepCleanTree', 1), self._flaky_row('WithinStepCleanTree', 2),
                ]}
                for test in params['tests']
            ]
            return defer.succeed(TwistedAdditions.Response(status_code=200, content=json.dumps(rows).encode('utf-8')))

        with patch('ews-build.results_db.TwistedAdditions.request', fake_request):
            verdicts, _ = yield ResultsDatabase.flaky_verdicts_for(tests, suite='layout-tests')

        first_chunk = answered[0]
        self.assertTrue(all(not verdicts[test].is_flaky for test in first_chunk))
        self.assertTrue(any(verdicts[test].is_flaky for test in tests if test not in first_chunk))

    @defer.inlineCallbacks
    def test_one_failed_chunk_fails_the_whole_query(self):
        tests = [f'test-{n}.html' for n in range(45)]
        responses = []

        def fake_request(*args, **kwargs):
            responses.append(None)
            if len(responses) == 2:
                return defer.succeed(TwistedAdditions.Response(status_code=414))
            return defer.succeed(self._response())

        with patch('ews-build.results_db.TwistedAdditions.request', fake_request):
            verdicts, logs = yield ResultsDatabase.flaky_verdicts_for(tests, suite='layout-tests')

        self.assertIn('414', logs)
        for test in tests:
            self.assertTrue(verdicts[test].request_failed, test)
            self.assertFalse(verdicts[test].is_flaky, test)

    @defer.inlineCallbacks
    def test_a_chunk_gets_longer_than_the_default_timeout(self):
        captured = []

        def fake_request(*args, **kwargs):
            captured.append(kwargs.get('timeout'))
            return defer.succeed(self._response())

        with patch('ews-build.results_db.TwistedAdditions.request', fake_request):
            yield ResultsDatabase.flaky_verdicts_for(['layout/test.html'], suite='layout-tests')

        self.assertTrue(captured)
        for timeout in captured:
            self.assertEqual(timeout, ResultsDatabase.FLAKY_QUERY_TIMEOUT_SECONDS)
            self.assertGreater(timeout, 10)

    @defer.inlineCallbacks
    def test_both_queries_are_bounded_to_the_flaky_window(self):
        captured = []

        def fake_request(*args, **kwargs):
            captured.append(kwargs.get('params') or {})
            return defer.succeed(self._response())

        with patch('ews-build.results_db.TwistedAdditions.request', fake_request):
            yield ResultsDatabase.flaky_verdicts_for(['layout/test.html'], suite='layout-tests')

            self.assertEqual(ResultsDatabase.FLAKY_WINDOW_SECONDS, 3 * 24 * 60 * 60)
            self.assertEqual([params.get('flaky') for params in captured], ['true', 'false'])
            for params in captured:
                self.assertEqual(params['suite'], 'layout-tests')
                self.assertEqual(params['limit'], ResultsDatabase.FLAKY_QUERY_LIMIT)
                # A list, so request() renders it as a repeated key rather than one comma-joined value.
                self.assertEqual(params['tests'], ['layout/test.html'])
                self.assertLessEqual(abs(params['after_time'] - (time.time() - 3 * 24 * 60 * 60)), 60)
