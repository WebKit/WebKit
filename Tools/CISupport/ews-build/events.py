# Copyright (C) 2019-2026 Apple Inc. All rights reserved.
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

import calendar
import collections
import datetime
import io
import json
import os
import re
import time
import tokenize
import twisted

from buildbot.process.results import SUCCESS, FAILURE, CANCELLED, WARNINGS, SKIPPED, EXCEPTION, RETRY
from buildbot.util import httpclientservice, service
from buildbot.www.hooks.github import GitHubEventHandler
from rapidfuzz import fuzz
from .steps import CheckEquivalentBuild, GitHub, is_feature_branch
from twisted.internet import defer, reactor, task
from twisted.internet.defer import succeed
from twisted.python import log

from .twisted_additions import TwistedAdditions
from .utils import load_password, get_custom_suffix

custom_suffix = get_custom_suffix()

# Configuration for local commit classes loading
USE_LOCAL_COMMIT_CLASSES = load_password('USE_LOCAL_COMMIT_CLASSES', default=False)
COMMIT_CLASSES_PATH = load_password('COMMIT_CLASSES_PATH', default='commit_classes.json')
DEBUG_EWS_EVENTS = load_password('DEBUG_EWS_EVENTS', default=False)


class Events(service.BuildbotService):

    EVENT_SERVER_ENDPOINT = load_password('EVENT_SERVER_ENDPOINT', default=f'https://ews.webkit{custom_suffix}.org/results/')
    MAX_GITHUB_DESCRIPTION = 140
    EWS_REQUEST_TIMEOUT = 60
    EWS_RETRY_DELAYS = [5, 30, 120, 600, 1800]
    STEPS_TO_REPORT = [
        'analyze-api-tests-results', 'analyze-compile-webkit-results', 'analyze-jsc-tests-results',
        'analyze-layout-tests-results', 'configuration', 'checkout-pull-request',
        'compile-webkit', 'compile-webkit-without-change', 'compile-jsc', 'compile-jsc-without-change',
        'layout-tests', 'layout-tests-repeat-failures', 're-run-layout-tests',
        'run-layout-tests-without-change', 'layout-tests-repeat-failures-without-change',
        'run-layout-tests-in-stress-mode', 'run-layout-tests-in-guard-malloc-stress-mode',
        'run-api-tests', 'run-api-tests-without-change', 're-run-api-tests', 'run-api-tests-in-stress-mode',
        'scan-build', 'find-unexpected-results', 'display-safer-cpp-results',
        'jscore-test', 'jscore-test-without-change',
        'add-reviewer-to-commit-message', 'push-commit-to-webkit-repo', 'canonicalize-commit',
        'build-webkit-org-unit-tests', 'buildbot-check-config', 'buildbot-check-config-for-build-webkit', 'buildbot-check-config-for-ews',
        'ews-unit-tests', 'shared-unit-tests', 'built-product-archive-unit-tests', 'resultsdbpy-unit-tests',
        'upload-built-product', 'upload-test-results',
        'bindings-tests', 'check-webkit-style',
        'webkitperl-tests', 'webkitpy-tests'
    ]
    QUEUES_TO_SKIP_REPORTING = load_password('QUEUES_TO_SKIP_REPORTING', default=['__Janitor', 'Safe-Merge-Queue'])
    NON_PULL_REQUEST_QUEUES = ('merge', 'unsafe-merge', 'safe-merge', 'commit', 'watchlist')
    MAX_TRACKED_GITHUB_STATUSES = 1000
    GITHUB_STATUS_PER_PAGE = 100
    GITHUB_STATUS_MAX_PAGES = 5
    MAX_CONCURRENT_GITHUB_STATUS_REQUESTS = 5

    def __init__(self, master_hostname, type_prefix='', name='Events'):
        """
        Initialize the Events Plugin. Sends data to event server on specific buildbot events.
        :param type_prefix: [optional] prefix we want to add to the 'type' field on the json we send
         to event server. (i.e. ews-build, where 'ews-' is the prefix.
        :return: Events Object
        """
        service.BuildbotService.__init__(self, name=name)

        if type_prefix and not type_prefix.endswith("-"):
            type_prefix += "-"
        self.type_prefix = type_prefix
        self.master_hostname = master_hostname
        self._github_status_chains = {}
        self._last_github_status_at = collections.OrderedDict()
        self._last_rerun_at = collections.OrderedDict()

    @classmethod
    def _describeEWSEvent(cls, data):
        description = '{} {}'.format(data.get('type'), data.get('status'))
        if data.get('step_id') is not None:
            description += ' step_id={}'.format(data.get('step_id'))
        if data.get('build_id') is not None:
            description += ' build_id={}'.format(data.get('build_id'))
        elif data.get('change_id') is not None:
            description += ' change_id={}'.format(data.get('change_id'))
        return description

    @classmethod
    def _epoch_timestamp(cls, value):
        if isinstance(value, datetime.datetime):
            if value.tzinfo is not None:
                return int(value.timestamp())
            return int(calendar.timegm(value.utctimetuple()))
        if isinstance(value, (int, float)) and not isinstance(value, bool):
            return int(value)
        if isinstance(value, str):
            try:
                return int(calendar.timegm(time.strptime(value, '%Y-%m-%dT%H:%M:%SZ')))
            except ValueError:
                return None
        return None

    def _recordGitHubStatusTimestamp(self, sha, context, timestamp):
        epoch = self._epoch_timestamp(timestamp)
        if epoch is None:
            epoch = int(time.time())
        key = (sha, context)
        existing = self._last_github_status_at.get(key)
        if existing is None or epoch > existing:
            self._last_github_status_at[key] = epoch
        self._last_github_status_at.move_to_end(key)
        while len(self._last_github_status_at) > self.MAX_TRACKED_GITHUB_STATUSES:
            self._last_github_status_at.popitem(last=False)

    def _recordRerunTimestamp(self, sha, rerun_at):
        existing = self._last_rerun_at.get(sha)
        if existing is None or rerun_at > existing:
            self._last_rerun_at[sha] = rerun_at
        self._last_rerun_at.move_to_end(sha)
        while len(self._last_rerun_at) > self.MAX_TRACKED_GITHUB_STATUSES:
            self._last_rerun_at.popitem(last=False)

    @defer.inlineCallbacks
    def sendDataToEWS(self, data, retry=False):
        try:
            if load_password('EWS_API_KEY'):
                data['EWS_API_KEY'] = load_password('EWS_API_KEY')

            if DEBUG_EWS_EVENTS:
                log.msg('Sending data to EWS')

            description = self._describeEWSEvent(data)
            retry_delays = self.EWS_RETRY_DELAYS if retry else []
            for attempt in range(len(retry_delays) + 1):
                if attempt:
                    yield task.deferLater(reactor, retry_delays[attempt - 1], lambda: None)

                response = yield TwistedAdditions.request(
                    url=self.EVENT_SERVER_ENDPOINT,
                    type=b'POST',
                    headers={'Content-Type': ['application/json']},
                    json=data,
                    logger=lambda message: log.msg(message.rstrip('\n')),
                    timeout=self.EWS_REQUEST_TIMEOUT,
                )
                if response is not None and response.status_code < 500:
                    if response.status_code >= 400:
                        log.msg(f'EWS rejected {description} with status {response.status_code}, not retrying')
                    return response.status_code < 400

                failure_reason = 'no response' if response is None else f'status {response.status_code}'
                if attempt < len(retry_delays):
                    log.msg(f'Failed to send {description} to EWS ({failure_reason}), retrying in {retry_delays[attempt]} seconds')
                elif retry_delays:
                    log.msg(f'Giving up sending {description} to EWS after {attempt + 1} attempts ({failure_reason})')
                else:
                    log.msg(f'Failed to send {description} to EWS ({failure_reason})')
        except Exception as e:
            log.msg(f'Unexpected {type(e).__name__} while sending event to EWS: {e}')
        return False

    def sendDataToGitHub(self, repository, sha, data, user=None):
        username, access_token = GitHub.credentials(user=user)

        if DEBUG_EWS_EVENTS:
            log.msg(f'Sending data to GitHub for {sha}')

        data['description'] = data.get('description', '')
        if len(data['description']) > self.MAX_GITHUB_DESCRIPTION:
            data['description'] = '{}...'.format(data['description'][:self.MAX_GITHUB_DESCRIPTION - 3])

        key = (sha, data.get('context'))
        previous = self._github_status_chains.get(key)
        gate = defer.Deferred()

        @defer.inlineCallbacks
        def send():
            response = yield TwistedAdditions.request(
                url=GitHub.commit_status_url(sha, repository),
                type=b'POST',
                headers={
                    'Authorization': [f'Bearer {access_token}'],
                    'User-Agent': ['python-twisted/{}'.format(twisted.__version__)],
                    'Accept': ['application/vnd.github.v3+json'],
                    'Content-Type': ['application/json'],
                },
                json=data,
                logger=lambda message: log.msg(message.rstrip('\n')),
                timeout=self.EWS_REQUEST_TIMEOUT,
            )
            if not response or response.status_code // 100 != 2:
                log.msg(f"Failed sending GitHub status for {sha} ({data.get('context')}): response code {response.status_code if response else '?'}")
            return response

        def start():
            request_d = defer.maybeDeferred(send)

            def finish(result):
                if self._github_status_chains.get(key) is gate:
                    del self._github_status_chains[key]
                gate.callback(None)
                return result

            return request_d.addBoth(finish)

        self._github_status_chains[key] = gate
        if previous is not None:
            done = defer.Deferred()
            previous.addCallback(lambda _: start().chainDeferred(done))
            return done
        return start()

    @defer.inlineCallbacks
    def resetGitHubStatusesForRerun(self, repository, sha, rerun_at):
        api_url = GitHub.api_url(repository)
        if not api_url:
            return

        builders = yield self.master.db.builders.getBuilders()
        ews_contexts = set()
        for builder in builders or []:
            masterids = builder.get('masterids') if isinstance(builder, dict) else getattr(builder, 'masterids', None)
            if masterids is not None and not masterids:
                continue
            name = builder.get('name', '') if isinstance(builder, dict) else builder.name
            description = builder.get('description', '') if isinstance(builder, dict) else builder.description
            if name in self.QUEUES_TO_SKIP_REPORTING or not description or description in self.NON_PULL_REQUEST_QUEUES:
                continue
            ews_contexts.add(description + custom_suffix)
        if not ews_contexts:
            return

        _, access_token = GitHub.credentials()
        statuses = []
        for page in range(1, self.GITHUB_STATUS_MAX_PAGES + 1):
            response = yield TwistedAdditions.request(
                url=f'{api_url}/commits/{sha}/status',
                type=b'GET',
                params=dict(per_page=self.GITHUB_STATUS_PER_PAGE, page=page),
                headers={
                    'Authorization': [f'Bearer {access_token}'],
                    'User-Agent': ['python-twisted/{}'.format(twisted.__version__)],
                    'Accept': ['application/vnd.github.v3+json'],
                },
                logger=lambda message: log.msg(message.rstrip('\n')),
                timeout=self.EWS_REQUEST_TIMEOUT,
            )
            if not response or response.status_code // 100 != 2:
                log.msg(f"Failed fetching commit statuses for {sha}: response code {response.status_code if response else '?'}")
                return
            try:
                body = response.json()
            except ValueError:
                log.msg(f'Failed parsing commit statuses for {sha}')
                return
            page_statuses = (body.get('statuses') if isinstance(body, dict) else None) or []
            statuses.extend(page_statuses)
            if len(page_statuses) < self.GITHUB_STATUS_PER_PAGE:
                break

        semaphore = defer.DeferredSemaphore(self.MAX_CONCURRENT_GITHUB_STATUS_REQUESTS)
        requests = []
        for status in statuses:
            context = status.get('context')
            if context not in ews_contexts or status.get('state') == 'pending':
                continue
            if self._last_github_status_at.get((sha, context), -1) >= rerun_at:
                continue
            target_url = re.sub(r'/builds/\d+$', '', status.get('target_url') or '') or self.master.config.buildbotURL
            payload = dict(
                state='pending',
                description='Waiting for EWS rerun',
                context=context,
                target_url=target_url,
            )
            requests.append(semaphore.run(self.sendDataToGitHub, repository, sha, payload))
        if requests:
            yield defer.DeferredList(requests, consumeErrors=True)

    @defer.inlineCallbacks
    def changeAdded(self, key, change):
        rerun_at = self._epoch_timestamp(self.extractProperty(change, 'rerun_at'))
        if not rerun_at or rerun_at <= 0:
            return

        sha = self.extractProperty(change, 'github.head.sha') or change.get('revision')
        if not sha:
            return

        self._recordRerunTimestamp(sha, rerun_at)
        pr_number = self.extractProperty(change, 'github.number') or -1
        pr_project = change.get('project') or ''
        pr_author = self.extractProperty(change, 'github.head.user.login')
        repository = change.get('repository') or ''

        data = {
            "type": self.type_prefix + "rerun",
            "status": "requested",
            "change_id": sha,
            "rerun_at": rerun_at,
            "pr_author": pr_author,
            "pr_number": pr_number,
            "pr_project": pr_project,
        }
        self.sendDataToEWS(data, retry=True)

        if pr_number != -1 and repository and (custom_suffix == ''):
            yield self.resetGitHubStatusesForRerun(repository, sha, rerun_at)

    def getBuilderName(self, build):
        if not (build and 'properties' in build):
            return ''

        return build.get('properties').get('buildername', [''])[0]

    def extractProperty(self, build, property_name):
        if not (build and 'properties' in build and property_name in build['properties']):
            return None

        return build.get('properties').get(property_name)[0]

    @defer.inlineCallbacks
    def buildStarted(self, key, build):
        if not build.get('properties'):
            build['properties'] = yield self.master.db.builds.getBuildProperties(build.get('buildid'))

        if self.getBuilderName(build) in self.QUEUES_TO_SKIP_REPORTING:
            return

        builder = yield self.master.db.builders.getBuilder(build.get('builderid'))
        # Handle both buildbot 2.x (dict) and 4.x (model object)
        if isinstance(builder, dict):
            builder_display_name = builder.get('description', '')
        else:
            builder_display_name = builder.description

        data = {
            "type": self.type_prefix + "build",
            "status": "started",
            "hostname": self.master_hostname,
            "change_id": self.extractProperty(build, 'github.head.sha'),
            "pr_author": self.extractProperty(build, 'github.head.user.login'),
            "pr_number": self.extractProperty(build, 'github.number') or -1,
            "pr_project": self.extractProperty(build, 'project') or '',
            "build_id": build.get('buildid'),
            "builder_id": build.get('builderid'),
            "number": build.get('number'),
            "result": build.get('results'),
            "started_at": build.get('started_at'),
            "complete_at": build.get('complete_at'),
            "state_string": build.get('state_string'),
            "builder_name": self.getBuilderName(build),
            "builder_display_name": builder_display_name,
        }

        self.sendDataToEWS(data)

    def buildFinishedGitHub(self, build):
        sha = self.extractProperty(build, 'github.head.sha')
        repository = self.extractProperty(build, 'repository')

        if not sha or not repository:
            print('Pull request number defined, but sha is {} and repository {}, which are invalid'.format(sha, repository))
            print('Not reporting build result to GitHub')
            return

        started_at = self._epoch_timestamp(build.get('started_at'))
        last_rerun_at = self._last_rerun_at.get(sha)
        if last_rerun_at is not None and started_at is not None and started_at < last_rerun_at:
            log.msg(f"Skipping GitHub status for superseded pre-rerun build {build.get('buildid')} on {sha}")
            return

        context = build['description'] + custom_suffix
        self._recordGitHubStatusTimestamp(sha, context, started_at)
        data_to_send = dict(
            owner=(self.extractProperty(build, 'owners') or [None])[0],
            repo=(self.extractProperty(build, 'github.head.repo.full_name') or '').split('/')[-1],
            sha=sha,
            target_url='{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, build.get('builderid'), build.get('number')),
            state={
                SUCCESS: 'success',
                WARNINGS: 'success',
                SKIPPED: 'success',
                RETRY: 'pending',
                FAILURE: 'failure'
            }.get(build.get('results'), 'error'),
            description=build.get('state_string'),
            context=context,
        )
        self.sendDataToGitHub(repository, sha, data_to_send, user=GitHub.user_for_queue(self.extractProperty(build, 'buildername')))

    @defer.inlineCallbacks
    def buildFinished(self, key, build, retry=True):
        if not build.get('properties'):
            build['properties'] = yield self.master.db.builds.getBuildProperties(build.get('buildid'))

        if self.getBuilderName(build) in self.QUEUES_TO_SKIP_REPORTING:
            return

        builder = yield self.master.db.builders.getBuilder(build.get('builderid'))
        # Handle both buildbot 2.x (dict) and 4.x (model object)
        if isinstance(builder, dict):
            build['description'] = builder.get('description', '?')
        else:
            build['description'] = builder.description

        if self.extractProperty(build, 'github.number') and (custom_suffix == ''):
            self.buildFinishedGitHub(build)

        data = {
            "type": self.type_prefix + "build",
            "status": "finished",
            "hostname": self.master_hostname,
            "change_id": self.extractProperty(build, 'github.head.sha'),
            "pr_author": self.extractProperty(build, 'github.head.user.login'),
            "pr_number": self.extractProperty(build, 'github.number') or -1,
            "pr_project": self.extractProperty(build, 'project') or '',
            "build_id": build.get('buildid'),
            "builder_id": build.get('builderid'),
            "number": build.get('number'),
            "result": build.get('results'),
            "started_at": build.get('started_at'),
            "complete_at": build.get('complete_at'),
            "state_string": build.get('state_string'),
            "builder_name": self.getBuilderName(build),
            "builder_display_name": builder.get('description', '') if isinstance(builder, dict) else builder.description,
        }

        self.sendDataToEWS(data, retry=retry)

    def buildFinishedBeforeBaseline(self, key, build):
        # A delayed retry could land after the real build finished event and overwrite the final result.
        return self.buildFinished(key, build, retry=False)

    def stepStarted(self, key, step):
        if step.get('name') not in self.STEPS_TO_REPORT:
            return
        state_string = step.get('state_string')
        if state_string == 'pending':
            state_string = 'Running {}'.format(step.get('name'))

        data = {
            "type": self.type_prefix + "step",
            "status": "started",
            "hostname": self.master_hostname,
            "step_id": step.get('stepid'),
            "build_id": step.get('buildid'),
            "result": step.get('results'),
            "state_string": state_string,
            "started_at": step.get('started_at'),
            "complete_at": step.get('complete_at'),
        }

        self.sendDataToEWS(data)

    def stepFinished(self, key, step):
        if step.get('name') not in self.STEPS_TO_REPORT:
            return
        data = {
            "type": self.type_prefix + "step",
            "status": "finished",
            "hostname": self.master_hostname,
            "step_id": step.get('stepid'),
            "build_id": step.get('buildid'),
            "result": step.get('results'),
            "state_string": step.get('state_string'),
            "started_at": step.get('started_at'),
            "complete_at": step.get('complete_at'),
        }

        self.sendDataToEWS(data)

    @defer.inlineCallbacks
    def startService(self):
        yield service.BuildbotService.startService(self)

        startConsuming = self.master.mq.startConsuming

        self._changeAddedConsumer = yield startConsuming(self.changeAdded, ('changes', None, 'new'))
        self._buildStartedConsumer = yield startConsuming(self.buildStarted, ('builds', None, 'new'))
        self._buildCompleteConsumer = yield startConsuming(self.buildFinished, ('builds', None, 'finished'))
        self._buildFinishedBeforeBaselineConsumer = yield startConsuming(self.buildFinishedBeforeBaseline, ('ews', 'builds', None, 'finished-before-baseline'))
        self._stepStartedConsumer = yield startConsuming(self.stepStarted, ('steps', None, 'started'))
        self._stepFinishedConsumer = yield startConsuming(self.stepFinished, ('steps', None, 'finished'))

    def stopService(self):
        self._changeAddedConsumer.stopConsuming()
        self._buildStartedConsumer.stopConsuming()
        self._buildCompleteConsumer.stopConsuming()
        self._buildFinishedBeforeBaselineConsumer.stopConsuming()
        self._stepStartedConsumer.stopConsuming()
        self._stepFinishedConsumer.stopConsuming()


class logging_disabled(object):
    def __init__(self):
        self.saved_logger = None

    def log_disabled(*args, **kwargs):
        pass

    def __enter__(self):
        self.saved_logger = log.msg
        log.msg = self.log_disabled

    def __exit__(self, type, value, tb):
        log.msg = self.saved_logger


# Based off of webkitscmpy's CommitClassifier, although modified to not raise exceptions
# when provided invalid commit classes.
class CommitClassifier(object):
    class LineFilter(object):
        DEFAULT_FUZZ_RATIO = 90

        @classmethod
        def fuzzy(cls, string, ratio=None):
            ratio = cls.DEFAULT_FUZZ_RATIO if not ratio else ratio
            return lambda x: fuzz.partial_ratio(string, x) >= ratio

        def __init__(self, value):
            self.description = value
            if isinstance(value, str):
                self.do = lambda x: re.search(value, x)
            elif isinstance(value, dict) and 'value' in value:
                self.description = 'fuzz({}, {}%)'.format(value['value'], value.get('ratio', self.DEFAULT_FUZZ_RATIO))
                self.do = self.fuzzy(value['value'], ratio=value.get('ratio'))
            else:
                self.do = None

        def __repr__(self):
            return self.description

        def __call__(self, string):
            return bool(self.do(string)) if self.do else False

    def __init__(self, name=None, pickable=True, headers=None, trailers=None, paths=None, **kwargs):
        self.name = name or '?'
        self.pickable = pickable
        self.headers = [self.LineFilter(header) for header in headers or []]
        self.trailers = [self.LineFilter(trailer) for trailer in trailers or []]
        self.paths = [re.compile(r'^{}'.format(path)) for path in (paths or [])]

        if not self.headers and not self.trailers and not self.paths:
            log.msg(f'Commit class {self.name} matches all commits')

        for argument, _ in kwargs.items():
            log.msg(f'{argument} is not a valid member of CommitClassifier')

    def matches(self, header, trailers, files):
        if not self.headers and not self.trailers and not self.paths:
            return False

        matching_header = bool(self.headers and header)
        matching_trailer = bool(self.trailers and trailers)

        matches_header = self.headers and header and any([f(header) for f in self.headers])
        matches_trailers = self.trailers and trailers and any([any([f(trailer) for f in self.trailers]) for trailer in trailers])

        if (matching_header or matching_trailer) and not matches_header and not matches_trailers:
            return False

        if self.paths and not files:
            return False
        if self.paths and not all([
            any([p.match(path) for p in self.paths]) for path in files
        ]):
            return False
        return True


# Decides whether two versions of a file differ only in full-line comments. Patches against the same base act as a
# fast pre-filter, and full-file scanning verifies that edited comment-looking lines aren't inside multi-line
# strings, raw strings, block comments, heredocs, bracket arguments, block scalars or line continuations.
class CommentOnlyChange(object):
    HUNK_HEADER_RE = re.compile(r'^@@ -(?P<start>\d+)(?:,\d+)? \+\d+(?:,\d+)? @@')
    UNSAFE_LINE_RE = re.compile(r'/\*|\*/|"""|\'\'\'|\\\s*$')
    UNSAFE_COMMENT_RE = re.compile(
        r'^(///|//!|#!)'  # Doc comments, which clang checks with -Wdocumentation, and shebangs
        r'|^#\s*(include|include_next|import|define|undef|if|ifdef|ifndef|elif|elifdef|elifndef|else|endif|pragma|error|warning|line)\b'
        r'|NOLINT|webkit-test-runner|@no-uncounted'  # Read by tools and test runners
        r'|coding[:=]|frozen_string_literal|swift-tools-version'  # Read by interpreters and package managers
        r'|[\u202a-\u202e\u2066-\u2069]'  # Bidirectional text, which compilers warn about
    )
    # Tests that read comments as test options, or compare generated code against checked-in source files.
    EXCLUDED_TOP_LEVEL_DIRECTORIES = ('JSTests', 'LayoutTests')
    EXCLUDED_DIRECTORIES = ('expected', 'test', 'tests')

    C_FAMILY = ('//', re.compile(r'R"'), 'c_family')  # Raw string literals
    SWIFT = ('//', re.compile(r'#"|#/'), 'swift')  # Raw string and extended regex literals
    PYTHON = ('#', None, 'python')
    SHELL = ('#', re.compile(r"<<|`|\$'"), 'shell')  # Heredocs, command substitutions, ANSI-C quoting
    SCRIPT = ('#', re.compile(r'<<|^=[A-Za-z]|^__(?:END|DATA)__'), 'script')  # Heredocs, POD/=begin blocks, data sections
    SCRIPT_CODE_UNSAFE_RE = re.compile(
        r'`|/'
        r'|(?<![A-Za-z0-9_$@%&>:-])(?:q|qq|qw|qx|qr|m|s|tr|y)(?![A-Za-z0-9_])'
        r'|(?<![A-Za-z0-9_)\]}])%[qQwWrxiIs]?[^\w\s]'
    )
    CMAKE = ('#', re.compile(r'\[=*\[|\]=*\]'), 'cmake')  # Bracket arguments and comments
    CMAKE_BRACKET_COMMENT_RE = re.compile(r'^#\[=*\[')
    YAML = ('#', re.compile(r'(^|\s)[|>][-+0-9]*\s*(#.*)?$'), 'yaml')  # Block scalars
    SYNTAX_FOR_EXTENSION = {
        '.c': C_FAMILY, '.cc': C_FAMILY, '.cpp': C_FAMILY, '.h': C_FAMILY, '.hpp': C_FAMILY, '.m': C_FAMILY, '.mm': C_FAMILY,
        '.swift': SWIFT,
        '.py': PYTHON,
        '.sh': SHELL,
        '.pl': SCRIPT, '.pm': SCRIPT, '.rb': SCRIPT,
        '.cmake': CMAKE,
        '.yaml': YAML, '.yml': YAML,
    }
    FILE_MODE_RE = re.compile(r'^(?:old mode|new mode|new file mode|deleted file mode) (?P<mode>\d+)$|^index \S+ (?P<index_mode>\d+)$')
    BARE_CR_RE = re.compile(r'\r(?!\n)')
    TRAILING_BACKSLASH_RE = re.compile(r'\\[ \t]*$')
    C_SPLICED_TOKEN_RE = re.compile(r'(?:/|\*|R"?)\\[ \t]*$')
    C_NORMAL_RE = re.compile(
        r'//|/\*'
        r'|(?<![A-Za-z0-9_])(?:u8|[uUL])?R"([^()\s\\]{0,16})\('
        r'|(?<![A-Za-z0-9_])(?:0[xX][0-9A-Fa-f\']+(?:\.[0-9A-Fa-f\']*)?(?:[pP][+-]?[\d\']+)?|0[bB][01\']+|\d[\d\']*(?:\.[\d\']*)?(?:[eE][+-]?[\d\']+)?|\.\d[\d\']*(?:[eE][+-]?[\d\']+)?)'
        r'|["\']'
    )

    @classmethod
    def syntax_for(cls, path):
        directories, filename = path.split('/')[:-1], path.split('/')[-1]
        if directories[:1] and directories[0] in cls.EXCLUDED_TOP_LEVEL_DIRECTORIES:
            return None
        if any(directory.lower() in cls.EXCLUDED_DIRECTORIES for directory in directories):
            return None
        if filename == 'CMakeLists.txt':
            return cls.CMAKE
        return cls.SYNTAX_FOR_EXTENSION.get(os.path.splitext(filename)[1])

    @classmethod
    def code_edits(cls, patch, syntax):
        # Lines added or removed other than comments, keyed by where they apply in the base file. Two patches
        # against the same base making the same such edits only differ in comments.
        comment_prefix, unsafe_re, _ = syntax
        edits = []
        base_line = None
        for line in patch.splitlines():
            match = cls.HUNK_HEADER_RE.match(line)
            if match:
                base_line = int(match.group('start'))
                continue
            sign, content = line[:1], line[1:]
            # This also rules out '\ No newline at end of file'.
            if base_line is None or sign not in ('', ' ', '+', '-'):
                return None
            if cls.UNSAFE_LINE_RE.search(content) or (unsafe_re and unsafe_re.search(content)):
                return None
            if sign in ('+', '-'):
                text = content.strip()
                if not text.startswith(comment_prefix):
                    edits.append((base_line, sign, content))
                elif cls.UNSAFE_COMMENT_RE.search(text):
                    return None
            if sign != '+':
                base_line += 1
        return edits

    @classmethod
    def matches(cls, path, before_patch, after_patch):
        syntax = cls.syntax_for(path or '')
        if not syntax or not before_patch or not after_patch:
            return False
        before = cls.code_edits(before_patch, syntax)
        return before is not None and before == cls.code_edits(after_patch, syntax)

    @classmethod
    def _split_lines(cls, content):
        if '\x00' in content or cls.BARE_CR_RE.search(content):
            return None
        return io.StringIO(content, newline='\n').readlines()

    @classmethod
    def _line_body(cls, line):
        if line.endswith('\r\n'):
            return line[:-2]
        if line.endswith('\n'):
            return line[:-1]
        return line

    @classmethod
    def _is_safe_comment(cls, text):
        return not cls.UNSAFE_COMMENT_RE.search(text) and not cls.UNSAFE_LINE_RE.search(text)

    @classmethod
    def _ends_with_unescaped_backslash(cls, text):
        count = 0
        index = len(text) - 1
        while index >= 0 and text[index] == '\\':
            count += 1
            index -= 1
        return count % 2 == 1

    @classmethod
    def _has_unclosed_quotes(cls, body, quotes, comment_prefix, yaml_mode=False, single_quote_escapes=True):
        quote = None
        index = 0
        length = len(body)
        while index < length:
            ch = body[index]
            if quote is None:
                if comment_prefix and body.startswith(comment_prefix, index) and (index == 0 or body[index - 1] in ' \t'):
                    break
                if ch in quotes and (not yaml_mode or index == 0 or body[index - 1] in ' \t:,[{-'):
                    quote = ch
                elif ch == '\\' and not yaml_mode:
                    index += 2
                    continue
                index += 1
            elif quote == "'" and yaml_mode:
                if ch == "'":
                    if index + 1 < length and body[index + 1] == "'":
                        index += 2
                        continue
                    quote = None
                index += 1
            elif quote == "'" and not single_quote_escapes:
                if ch == "'":
                    quote = None
                index += 1
            else:
                if ch == '\\':
                    index += 2
                    continue
                if ch == quote:
                    quote = None
                index += 1
        return quote is not None

    @classmethod
    def _significant_python_lines(cls, content):
        lines = cls._split_lines(content)
        if lines is None:
            return None
        code_lines = set()
        comment_lines = {}
        try:
            for token in tokenize.generate_tokens(io.StringIO(content, newline='\n').readline):
                if token.type in (tokenize.ENCODING, tokenize.ENDMARKER, tokenize.NL):
                    continue
                if token.type == tokenize.ERRORTOKEN:
                    return None
                if token.type == tokenize.COMMENT:
                    if token.start[0] == token.end[0]:
                        comment_lines[token.start[0]] = token.string
                    else:
                        code_lines.update(range(token.start[0], token.end[0] + 1))
                else:
                    code_lines.update(range(token.start[0], token.end[0] + 1))
        except (tokenize.TokenError, IndentationError):
            return None

        result = []
        previous_body = ''
        for line_number, line in enumerate(lines, 1):
            body = cls._line_body(line)
            comment = comment_lines.get(line_number)
            if line_number not in code_lines and comment is not None and not cls._ends_with_unescaped_backslash(previous_body) \
                    and cls._is_safe_comment(comment.strip()):
                previous_body = body
                continue
            result.append(line)
            previous_body = body
        return result

    @classmethod
    def _significant_c_family_lines(cls, content):
        if '??/' in content:
            return None
        lines = cls._split_lines(content)
        if lines is None:
            return None

        result = []
        state = 'NORMAL'
        raw_end = None
        continued = False

        for line in lines:
            body = cls._line_body(line)
            length = len(body)
            ends_with_backslash = bool(cls.TRAILING_BACKSLASH_RE.search(body))

            if state == 'LINE_COMMENT':
                result.append(line)
                if not ends_with_backslash:
                    state = 'NORMAL'
                continued = ends_with_backslash
                continue

            if state == 'NORMAL' and not continued:
                stripped = body.lstrip(' \t')
                if stripped.startswith('//'):
                    if ends_with_backslash:
                        state = 'LINE_COMMENT'
                        result.append(line)
                        continued = True
                    elif cls._is_safe_comment(stripped.rstrip(' \t')):
                        continued = False
                    else:
                        result.append(line)
                        continued = False
                    continue

            result.append(line)
            index = 0
            saw_line_comment = False
            while index < length:
                if state == 'BLOCK_COMMENT':
                    end = body.find('*/', index)
                    if end == -1:
                        index = length
                        break
                    index = end + 2
                    state = 'NORMAL'
                elif state == 'RAW_STRING':
                    end = body.find(raw_end, index)
                    if end == -1:
                        index = length
                        break
                    index = end + len(raw_end)
                    state = 'NORMAL'
                    raw_end = None
                elif state in ('STRING', 'CHAR'):
                    quote = '"' if state == 'STRING' else "'"
                    while index < length:
                        ch = body[index]
                        if ch == '\\':
                            if index + 1 < length:
                                index += 2
                                continue
                            index = length
                            break
                        index += 1
                        if ch == quote:
                            state = 'NORMAL'
                            break
                    if state in ('STRING', 'CHAR') and not ends_with_backslash:
                        return None
                else:
                    match = cls.C_NORMAL_RE.search(body, index)
                    if not match:
                        break
                    token = match.group(0)
                    index = match.end()
                    if token == '//':
                        saw_line_comment = True
                        if ends_with_backslash:
                            state = 'LINE_COMMENT'
                        break
                    if token == '/*':
                        state = 'BLOCK_COMMENT'
                    elif token == '"':
                        state = 'STRING'
                    elif token == "'":
                        state = 'CHAR'
                    elif match.group(1) is not None:
                        state = 'RAW_STRING'
                        raw_end = f'){match.group(1)}"'

            if state == 'NORMAL' and not saw_line_comment and cls.C_SPLICED_TOKEN_RE.search(body):
                return None
            continued = False if state == 'RAW_STRING' else ends_with_backslash

        if state != 'NORMAL' or continued:
            return None
        return result

    @classmethod
    def _significant_conservative_lines(cls, content, syntax):
        # For languages without a dedicated lexer here, stop treating lines as comments once any construct that
        # can span multiple lines appears earlier in the file.
        comment_prefix, unsafe_re, language = syntax
        lines = cls._split_lines(content)
        if lines is None:
            return None

        result = []
        tainted = False
        for line in lines:
            if tainted:
                result.append(line)
                continue
            body = cls._line_body(line)
            stripped = body.lstrip(' \t')
            if stripped.startswith(comment_prefix):
                if language == 'cmake' and cls.CMAKE_BRACKET_COMMENT_RE.match(stripped):
                    tainted = True
                    result.append(line)
                elif cls._is_safe_comment(stripped.rstrip(' \t')):
                    continue
                else:
                    result.append(line)
                continue

            result.append(line)
            if cls.UNSAFE_LINE_RE.search(body) or (unsafe_re and unsafe_re.search(body)):
                tainted = True
            elif language == 'cmake' and cls._has_unclosed_quotes(body, '"', comment_prefix):
                tainted = True
            elif language == 'yaml' and (body.startswith('\t') or cls._has_unclosed_quotes(body, "'\"", comment_prefix, yaml_mode=True)):
                tainted = True
            elif language == 'shell' and cls._has_unclosed_quotes(body, "'\"", comment_prefix, single_quote_escapes=False):
                tainted = True
            elif language == 'script' and (cls.SCRIPT_CODE_UNSAFE_RE.search(body) or cls._has_unclosed_quotes(body, "'\"", comment_prefix, single_quote_escapes=True)):
                tainted = True
        return result

    @classmethod
    def significant_lines(cls, content, syntax):
        _, _, language = syntax
        if language == 'python':
            return cls._significant_python_lines(content)
        if language == 'c_family':
            return cls._significant_c_family_lines(content)
        if language in ('swift', 'cmake', 'yaml', 'shell', 'script'):
            return cls._significant_conservative_lines(content, syntax)
        return None

    @classmethod
    def matches_content(cls, path, before_content, after_content):
        syntax = cls.syntax_for(path or '')
        if not syntax or before_content is None or after_content is None:
            return False
        if before_content.endswith('\n') != after_content.endswith('\n'):
            return False
        before = cls.significant_lines(before_content, syntax)
        if before is None:
            return False
        after = cls.significant_lines(after_content, syntax)
        return after is not None and before == after

    @classmethod
    def file_modes(cls, diff):
        # GitHub's per-file patches leave out file modes, so read them from the full diff.
        modes = []
        for line in diff.splitlines():
            if line.startswith('diff --git '):
                modes.append([line])
                continue
            match = cls.FILE_MODE_RE.match(line)
            if match and modes:
                modes[-1].append(match.group('mode') or match.group('index_mode'))
        return modes


class GitHubEventHandlerNoEdits(GitHubEventHandler):
    OPEN_STATES = ('open',)
    PUBLIC_REPOS = ('WebKit/WebKit',)
    SENSATIVE_FIELDS = ('github.title',)
    LABEL_PROCESS_DELAY = 10
    ACCOUNTS_TO_IGNORE = ('webkit-early-warning-system', 'webkit-commit-queue')
    TRAILER_RE = re.compile(r'^(?P<key>[^:()\t\/*]+): (?P<value>.+)')

    _commit_classes = []
    _last_commit_classes_refresh = 0
    COMMIT_CLASSES_REFRESH = 60 * 60 * 24  # Refresh our commit-classes once a day
    COMMIT_CLASSES_URL = f'https://raw.githubusercontent.com/{PUBLIC_REPOS[0]}/main/metadata/commit_classes.json'
    DUPE_DETECTOR = {}
    SHA_RE = re.compile(r'^[0-9a-f]{40}$')
    VALID_REFS_RE = re.compile(r'^[A-Za-z0-9][A-Za-z0-9._/-]*$')
    COMPARE_FILES_LIMIT = 300  # GitHub lists at most 300 files when comparing commits
    COMMENT_ONLY_FILES_LIMIT = 20
    MAX_BLOB_SIZE = 2 * 1024 * 1024

    # Because buildbot is single-threaded, we can just place event+hash strings in a process-global
    # record. We create 60 second buckets so that retrying the same event on the same hash will work
    # manually, but when GitHub duplicates events within a few seconds, we ignore the second event.
    @classmethod
    def is_duped(cls, value, bucket=60):
        bucket = int(time.time() // bucket)
        next_bucket = bucket + 1

        for key in list(cls.DUPE_DETECTOR.keys()):
            if key not in (bucket, next_bucket):
                del cls.DUPE_DETECTOR[key]

        for key in [bucket, next_bucket]:
            if key not in cls.DUPE_DETECTOR:
                cls.DUPE_DETECTOR[key] = set()
            if value in cls.DUPE_DETECTOR[key]:
                return True
            cls.DUPE_DETECTOR[key].add(value)
        return False

    @classmethod
    def file_with_status_sign(cls, info):
        if info.get('status') in ('removed', 'renamed'):
            return '--- {}'.format(info['filename'])
        return '+++ {}'.format(info['filename'])

    @classmethod
    @defer.inlineCallbacks
    def commit_classes(cls):
        current_time = time.time()
        if cls._last_commit_classes_refresh + cls.COMMIT_CLASSES_REFRESH > time.time():
            return defer.returnValue(cls._commit_classes)

        try:
            if USE_LOCAL_COMMIT_CLASSES:
                # Local file mode
                with open(COMMIT_CLASSES_PATH, 'r') as f:
                    cls._commit_classes = [CommitClassifier(**node) for node in json.load(f)]
                cls._last_commit_classes_refresh = current_time
            else:
                # Network fetch mode
                response = yield TwistedAdditions.request(
                    url=cls.COMMIT_CLASSES_URL,
                    type=b'GET',
                    timeout=60,
                    logger=log.msg,
                )
                if not response or response.status_code // 100 != 2:
                    log.msg(f'Failed to fetch metadata/commit_classes.json from network with status code {response.status_code if response else "no response"}')
                else:
                    cls._commit_classes = [CommitClassifier(**node) for node in response.json()]
                    cls._last_commit_classes_refresh = current_time
        except Exception as e:
            log.msg('Exception while loading metadata/commit_classes.json')
            log.msg(f'    {e}')

        return defer.returnValue(cls._commit_classes)

    @classmethod
    @defer.inlineCallbacks
    def classifiy(cls, message, files):
        classes = yield cls.commit_classes()
        if not classes:
            return defer.returnValue(None)

        lines = message.splitlines()
        header = lines[0]
        trailers = []
        for line in reversed(lines):
            if not cls.TRAILER_RE.match(line):
                break
            trailers.append(line)

        for klass in classes:
            if klass.matches(header, trailers, files):
                return defer.returnValue(klass.name)
        return defer.returnValue(None)

    def _get_payload(self, request):
        # Disable excessive logging inside _get_payload()
        with logging_disabled():
            return super()._get_payload(request)

    def _get_commit_msg(self, repo, sha):
        # Used by buildbot to skip commits based on their commit message.
        # even though we want to grab commit messages for each commit in the PR,
        # we excplicitly _do not_ want to use this functionality, hence why we're
        # disabling it.
        return ''

    @defer.inlineCallbacks
    def _get_commit_messages(self, repo, head, count):
        if not head or not count:
            return defer.returnValue([])

        username, access_token = GitHub.credentials()

        response = yield TwistedAdditions.request(
            url="{}/repos/{}/commits".format(self.github_api_endpoint, repo),
            type=b'GET',
            timeout=60,
            params=dict(
                per_page=100,
                sha=head,
            ), headers=dict(
                Authorization=[f'Bearer {access_token}'],
                Accept=['application/vnd.github.v3+json'],
            ), logger=log.msg,
        )
        if not response or response.status_code // 100 != 2:
            return defer.returnValue([])

        result = []
        data = response.json()
        for i in range(min(count, len(data))):
            message = (data[i].get('commit') or {}).get('message')
            if message:
                result.append(message)
        return defer.returnValue(result)

    @defer.inlineCallbacks
    def _get_pr_files(self, repo, number):
        # Heavy modification of https://github.com/buildbot/buildbot/blob/v2.10.5/master/buildbot/www/hooks/github.py
        PER_PAGE_LIMIT = 100  # GitHub will list a maximum of 100 files in a single response
        NUM_PAGE_LIMIT = 30  # GitHub stops returning files in a PR after 3000 files

        username, access_token = GitHub.credentials()

        page = 1
        files = []
        while page < NUM_PAGE_LIMIT:
            response = yield TwistedAdditions.request(
                url="{}/repos/{}/pulls/{}/files".format(self.github_api_endpoint, repo, number),
                type=b'GET',
                params=dict(
                    per_page=PER_PAGE_LIMIT,
                    page=page,
                ), headers=dict(
                    Authorization=[f'Bearer {access_token}'],
                    Accept=['application/vnd.github.v3+json'],
                ), logger=log.msg,
            )
            if not response or response.status_code // 100 != 2:
                break
            data = response.json()
            files += [self.file_with_status_sign(f) for f in data]
            if len(data) < PER_PAGE_LIMIT:
                break
            page += 1

        if not files:
            log.msg('Failed fetching files for PR #{}: response code {}'.format(number, response.status_code if response else '?'))
        return defer.returnValue(files)

    @defer.inlineCallbacks
    def _remove_label(self, repo, number, label):
        username, access_token = GitHub.credentials()

        response = yield TwistedAdditions.request(
            url=f'{self.github_api_endpoint}/repos/{repo}/issues/{number}/labels/{label}',
            type=b'DELETE',
            timeout=60,
            headers=dict(
                Authorization=[f'Bearer {access_token}'],
                Accept=['application/vnd.github.v3+json'],
            ), logger=log.msg,
        )
        if not response or response.status_code // 100 != 2:
            log.msg(f"Failed to remove '{label}' label from PR #{number}: response code {response.status_code if response else '?'}")

    @defer.inlineCallbacks
    def _compare(self, repo, base, head, diff=False):
        username, access_token = GitHub.credentials()

        response = yield TwistedAdditions.request(
            url=f'{self.github_api_endpoint}/repos/{repo}/compare/{base}...{head}',
            type=b'GET',
            timeout=60,
            headers=dict(
                Authorization=[f'Bearer {access_token}'],
                Accept=['application/vnd.github.v3.diff' if diff else 'application/vnd.github.v3+json'],
            ), logger=log.msg,
        )
        if not response or response.status_code // 100 != 2:
            log.msg(f"Failed comparing {base} with {head}: response code {response.status_code if response else '?'}")
            return defer.returnValue(None)
        try:
            if diff:
                return defer.returnValue(response.text)
            comparison = response.json()
        except ValueError:
            log.msg(f'Failed parsing comparison of {base} with {head}')
            return defer.returnValue(None)
        return defer.returnValue(comparison if isinstance(comparison, dict) else None)

    @defer.inlineCallbacks
    def _blob(self, repo, sha):
        if not sha or not self.SHA_RE.match(sha):
            return defer.returnValue(None)
        username, access_token = GitHub.credentials()

        response = yield TwistedAdditions.request(
            url=f'{self.github_api_endpoint}/repos/{repo}/git/blobs/{sha}',
            type=b'GET',
            timeout=60,
            headers=dict(
                Authorization=[f'Bearer {access_token}'],
                Accept=['application/vnd.github.v3.raw'],
            ), logger=log.msg,
        )
        if not response or response.status_code // 100 != 2:
            log.msg(f"Failed fetching blob {sha}: response code {response.status_code if response else '?'}")
            return defer.returnValue(None)
        if len(response.content) > self.MAX_BLOB_SIZE:
            log.msg(f'Skipping blob {sha}: size {len(response.content)} exceeds {self.MAX_BLOB_SIZE}')
            return defer.returnValue(None)
        try:
            return defer.returnValue(response.text)
        except UnicodeDecodeError:
            log.msg(f'Failed decoding blob {sha} as UTF-8')
            return defer.returnValue(None)

    @classmethod
    def _merge_base_and_tree(cls, comparison, sha):
        # Without paging, the last commit listed is the head of the comparison.
        commits = comparison.get('commits') or []
        if not commits or commits[-1].get('sha') != sha:
            return None, None
        tree = ((commits[-1].get('commit') or {}).get('tree') or {}).get('sha')
        return (comparison.get('merge_base_commit') or {}).get('sha'), tree

    @defer.inlineCallbacks
    def _equivalent_change_kind(self, repo, base_sha, before_sha, head_sha):
        before = yield self._compare(repo, base_sha, before_sha)
        if not before:
            return defer.returnValue(None)
        after = yield self._compare(repo, base_sha, head_sha)
        if not after:
            return defer.returnValue(None)

        before_merge_base, before_tree = self._merge_base_and_tree(before, before_sha)
        after_merge_base, after_tree = self._merge_base_and_tree(after, head_sha)
        # A different merge-base means the branch was rebased, so earlier results don't carry over.
        if not (before_merge_base and before_tree and after_tree) or before_merge_base != after_merge_base:
            return defer.returnValue(None)
        if before_tree == after_tree:
            return defer.returnValue(CheckEquivalentBuild.MESSAGE_ONLY)

        before_files, after_files = before.get('files') or [], after.get('files') or []
        if max(len(before_files), len(after_files)) >= self.COMPARE_FILES_LIMIT:
            return defer.returnValue(None)
        if [(file.get('filename'), file.get('status'), file.get('previous_filename')) for file in before_files] != \
                [(file.get('filename'), file.get('status'), file.get('previous_filename')) for file in after_files]:
            return defer.returnValue(None)
        changed = [(before_file, after_file) for before_file, after_file in zip(before_files, after_files) if before_file.get('sha') != after_file.get('sha')]
        if not changed or len(changed) > self.COMMENT_ONLY_FILES_LIMIT:
            return defer.returnValue(None)
        if not all(CommentOnlyChange.matches(after_file.get('filename'), before_file.get('patch'), after_file.get('patch')) for before_file, after_file in changed):
            return defer.returnValue(None)

        before_diff = yield self._compare(repo, base_sha, before_sha, diff=True)
        if before_diff is None:
            return defer.returnValue(None)
        after_diff = yield self._compare(repo, base_sha, head_sha, diff=True)
        if after_diff is None or CommentOnlyChange.file_modes(before_diff) != CommentOnlyChange.file_modes(after_diff):
            return defer.returnValue(None)

        # Patches only show a few lines of context, so verify against the full files that the edits aren't inside
        # multi-line strings, raw strings, block comments, heredocs, bracket arguments or block scalars.
        for before_file, after_file in changed:
            before_content = yield self._blob(repo, before_file.get('sha'))
            if before_content is None:
                return defer.returnValue(None)
            after_content = yield self._blob(repo, after_file.get('sha'))
            if after_content is None or not CommentOnlyChange.matches_content(after_file.get('filename'), before_content, after_content):
                return defer.returnValue(None)
        return defer.returnValue(CheckEquivalentBuild.COMMENT_ONLY)

    def extractProperties(self, payload):
        result = super().extractProperties(payload)
        if payload.get('base', {}).get('repo', {}).get('full_name') not in self.PUBLIC_REPOS:
            for field in self.SENSATIVE_FIELDS:
                if field in result:
                    del result[field]
        return result

    @classmethod
    def redact_change(cls, change):
        change['comments'] = (change.get('comments') or '').split('\n', 1)[0]
        change['files'] = []
        return change

    @defer.inlineCallbacks
    def handle_pull_request(self, payload, event):
        pr_number = payload['number']
        action = payload.get('action')
        state = payload.get('pull_request', {}).get('state')
        labels = [label.get('name') for label in payload.get('pull_request', {}).get('labels', [])]
        sender = payload.get('sender', {}).get('login', '')
        head_sha = payload.get('pull_request', {}).get('head', {}).get('sha')
        is_rerun = False

        if state not in self.OPEN_STATES:
            log.msg("PR #{} is '{}', which triggers nothing".format(pr_number, state))
            return defer.returnValue(([], 'git'))

        for side in ('head', 'base'):
            ref = payload.get('pull_request', {}).get(side, {}).get('ref')
            if not isinstance(ref, str) or not self.VALID_REFS_RE.match(ref):
                log.msg(f'PR #{pr_number} ({head_sha}) has a disallowed {side} ref name, ignoring it')
                return defer.returnValue(([], 'git'))

        if sender in self.ACCOUNTS_TO_IGNORE:
            log.msg(f"PR #{pr_number} ({head_sha}) was updated by '{sender}', ignoring it")
            return defer.returnValue(([], 'git'))

        if custom_suffix != '' and pr_number % 10 != 0:
            # To trigger testing environment on every PR, please comment out this if block and restart buildbot
            log.msg(f'Ignoring PR {pr_number} ({head_sha}) on testing environment.')
            return defer.returnValue(([], 'git'))

        if action == 'labeled' and (payload.get('label') or {}).get('name') == GitHub.RERUN_EWS_LABEL:
            log.msg(f'PR #{pr_number} ({head_sha}) was labeled for {GitHub.RERUN_EWS_LABEL}')
            # 'labeled' is usually an ignored action, override it to force build
            payload['action'] = 'synchronize'
            is_rerun = True
        elif action == 'labeled' and GitHub.UNSAFE_MERGE_QUEUE_LABEL in labels:
            log.msg(f'PR #{pr_number} ({head_sha}) was labeled for unsafe-merge-queue')
            # 'labeled' is usually an ignored action, override it to force build
            payload['action'] = 'synchronize'
            event = 'unsafe_merge_queue'
        elif action == 'labeled' and GitHub.MERGE_QUEUE_LABEL in labels:
            log.msg(f'PR #{pr_number} ({head_sha}) was labeled for merge-queue')
            # 'labeled' is usually an ignored action, override it to force build
            payload['action'] = 'synchronize'
            event = 'merge_queue'
            # Merge-Queue builds with Xcode's default toolchain, which can't build feature branches.
            if is_feature_branch(payload.get('pull_request', {}).get('base', {}).get('ref')):
                log.msg(f'PR #{pr_number} ({head_sha}) targets a feature branch, sending it to unsafe-merge-queue')
                event = 'unsafe_merge_queue'

        result = yield super().handle_pull_request(payload, event)
        changes = result[0]

        pr_files = (changes[0].get('files') or []) if changes else []
        repo_full_name = payload['repository']['full_name']
        if repo_full_name not in self.PUBLIC_REPOS:
            for change in changes:
                self.redact_change(change)

        # Ignore pull-request events that don't include changes (such as "assigning" a pull-request)
        if not changes or 'properties' not in changes[0]:
            return defer.returnValue(result)

        # We received this exact event in the last 60 seconds, ignore it. A rerun is keyed separately so that it
        # isn't mistaken for the push it follows.
        if self.is_duped(f'{GitHub.RERUN_EWS_LABEL if is_rerun else event}-{head_sha}'):
            log.msg(f'Discarding duplicate for PR #{pr_number} with hash: {head_sha}')
            return defer.returnValue(([], 'git'))

        log.msg(f'Handling PR #{pr_number} with hash: {head_sha}')
        if event in ('unsafe_merge_queue', 'merge_queue'):
            yield task.deferLater(reactor, self.LABEL_PROCESS_DELAY, lambda: None)
        if is_rerun:
            # Remove the label so that adding it again requests another run.
            yield self._remove_label(repo_full_name, pr_number, GitHub.RERUN_EWS_LABEL)

        change = changes[0]

        head_sha = payload['pull_request']['head']['sha']
        number_commits = payload['pull_request']['commits']
        messages = yield self._get_commit_messages(repo_full_name, head_sha, number_commits)

        raw_files = [file.split(' ', 1)[-1] for file in pr_files]

        classes = set()
        for message in messages:
            classification = yield self.classifiy(message, raw_files)
            classes.add(classification or 'Unclassified')
        change['properties'].update({
            'classification': list(classes),
            # Only track acionable labels, since bug category labels may reveal information about security bugs
            'github_labels': [label for label in labels if label in GitHub.LABELS],
        })
        if is_rerun:
            change['properties']['rerun_at'] = int(time.time())

        # Builds of a push that only changed commit messages or comments can reuse the results of the commit it replaced.
        before_sha = payload.get('before') or ''
        base_sha = payload['pull_request'].get('base', {}).get('sha')
        if action == 'synchronize' and repo_full_name in self.PUBLIC_REPOS and GitHub.RERUN_EWS_LABEL not in labels \
                and base_sha and self.SHA_RE.match(before_sha) and before_sha != head_sha:
            change_kind = yield self._equivalent_change_kind(repo_full_name, base_sha, before_sha, head_sha)
            if change_kind:
                log.msg(f'PR #{pr_number} ({head_sha}) is equivalent to {before_sha} ({change_kind})')
                change['properties'].update({
                    'equivalent_sha': before_sha,
                    'equivalent_change_kind': change_kind,
                })

        return defer.returnValue(([change], result[1]))
