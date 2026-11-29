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
import datetime
import json
import os
import re
import time
import twisted

from buildbot.process.results import SUCCESS, FAILURE, CANCELLED, WARNINGS, SKIPPED, EXCEPTION, RETRY
from buildbot.util import httpclientservice, service
from buildbot.www.hooks.github import GitHubEventHandler
from rapidfuzz import fuzz
from .steps import CheckEquivalentBuild, GitHub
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
        'ews-unit-tests', 'resultsdbpy-unit-tests',
        'upload-built-product', 'upload-test-results',
        'bindings-tests', 'check-webkit-style',
        'webkitperl-tests', 'webkitpy-tests'
    ]
    QUEUES_TO_SKIP_REPORTING = load_password('QUEUES_TO_SKIP_REPORTING', default=['__Janitor', 'Safe-Merge-Queue'])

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

    @classmethod
    def _describeEWSEvent(cls, data):
        description = '{} {}'.format(data.get('type'), data.get('status'))
        if data.get('step_id') is not None:
            description += ' step_id={}'.format(data.get('step_id'))
        if data.get('build_id') is not None:
            description += ' build_id={}'.format(data.get('build_id'))
        return description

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

        TwistedAdditions.request(
            url=GitHub.commit_status_url(sha, repository),
            type=b'POST',
            headers={
                'Authorization': [f'Bearer {access_token}'],
                'User-Agent': ['python-twisted/{}'.format(twisted.__version__)],
                'Accept': ['application/vnd.github.v3+json'],
                'Content-Type': ['application/json'],
            }, json=data,
        )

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
            context=build['description'] + custom_suffix,
        )
        self.sendDataToGitHub(repository, sha, data_to_send, user=GitHub.user_for_queue(self.extractProperty(build, 'buildername')))

    @defer.inlineCallbacks
    def buildFinished(self, key, build):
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

        self.sendDataToEWS(data, retry=True)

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

        self._buildStartedConsumer = yield startConsuming(self.buildStarted, ('builds', None, 'new'))
        self._buildCompleteConsumer = yield startConsuming(self.buildFinished, ('builds', None, 'finished'))
        self._stepStartedConsumer = yield startConsuming(self.stepStarted, ('steps', None, 'started'))
        self._stepFinishedConsumer = yield startConsuming(self.stepFinished, ('steps', None, 'finished'))

    def stopService(self):
        self._buildStartedConsumer.stopConsuming()
        self._buildCompleteConsumer.stopConsuming()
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


# Decides whether two patches of a file against the same base differ only in full-line comments. Anything in a
# hunk that could make a comment-looking line significant, like a block comment, a multi-line string, a heredoc
# or a line continuation, rules the file out.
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

    C_FAMILY = ('//', re.compile(r'R"'))  # Raw string literals
    SWIFT = ('//', re.compile(r'#"'))  # Raw string literals
    PYTHON = ('#', None)
    SCRIPT = ('#', re.compile(r'<<|^=[A-Za-z]|^__(END|DATA)__'))  # Heredocs, POD and =begin blocks, data sections
    CMAKE = ('#', re.compile(r'\[=*\[|\]=*\]'))  # Bracket arguments and comments
    YAML = ('#', re.compile(r'(^|\s)[|>][-+0-9]*\s*(#.*)?$'))  # Block scalars
    SYNTAX_FOR_EXTENSION = {
        '.c': C_FAMILY, '.cc': C_FAMILY, '.cpp': C_FAMILY, '.h': C_FAMILY, '.hpp': C_FAMILY, '.m': C_FAMILY, '.mm': C_FAMILY,
        '.swift': SWIFT,
        '.py': PYTHON,
        '.pl': SCRIPT, '.pm': SCRIPT, '.rb': SCRIPT, '.sh': SCRIPT,
        '.cmake': CMAKE,
        '.yaml': YAML, '.yml': YAML,
    }
    FILE_MODE_RE = re.compile(r'^(?:old mode|new mode|new file mode|deleted file mode) (?P<mode>\d+)$|^index \S+ (?P<index_mode>\d+)$')

    @classmethod
    def syntax_for(cls, path):
        directories, filename = path.split('/')[:-1], path.split('/')[-1]
        if directories[:1] and directories[0] in cls.EXCLUDED_TOP_LEVEL_DIRECTORIES:
            return None
        if any(directory in cls.EXCLUDED_DIRECTORIES for directory in directories):
            return None
        if filename == 'CMakeLists.txt':
            return cls.CMAKE
        return cls.SYNTAX_FOR_EXTENSION.get(os.path.splitext(filename)[1])

    @classmethod
    def code_edits(cls, patch, syntax):
        # Lines added or removed other than comments, keyed by where they apply in the base file. Two patches
        # against the same base making the same such edits only differ in comments.
        comment_prefix, unsafe_re = syntax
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
    COMPARE_FILES_LIMIT = 300  # GitHub lists at most 300 files when comparing commits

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
        if not changed or not all(CommentOnlyChange.matches(after_file.get('filename'), before_file.get('patch'), after_file.get('patch')) for before_file, after_file in changed):
            return defer.returnValue(None)

        before_diff = yield self._compare(repo, base_sha, before_sha, diff=True)
        if before_diff is None:
            return defer.returnValue(None)
        after_diff = yield self._compare(repo, base_sha, head_sha, diff=True)
        if after_diff is None or CommentOnlyChange.file_modes(before_diff) != CommentOnlyChange.file_modes(after_diff):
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
