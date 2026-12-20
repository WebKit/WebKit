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

from buildbot.plugins import steps, util
from buildbot.process import buildstep, logobserver, properties, remotecommand
from buildbot.process.results import Results, SUCCESS, FAILURE, CANCELLED, WARNINGS, SKIPPED, EXCEPTION, RETRY
from buildbot.steps import master, shell, transfer, trigger
from buildbot.steps.source import git
from buildbot.util import datetime2epoch
from contextlib import contextmanager
from dataclasses import replace
from datetime import date, datetime
from shlex import quote
from typing import Any, Generator, NamedTuple
from unittest import mock

from twisted.internet import defer, reactor, task

from .layout_test_failures import LayoutTestFailures
from .send_email import send_email_to_change_author, send_email_to_bot_watchers, send_email_to_github_admin, FROM_EMAIL
from .results_db import EWSPayload, EWSRowDetails, FlakyVerdict, ResultsDatabase
from .twisted_additions import TwistedAdditions
from .utils import load_password, get_custom_suffix

import abc
import collections
import fnmatch
import json
import os
import re
import socket
import sys
import time

from Shared.steps import ShellMixin, SetBuildSummary, SetO3OptimizationLevel, WaitForDuration, InstallSwiftToolchain, cmake_tools_path, FAILED_RESULTS_UPLOAD_MESSAGE, SCAN_BUILD_PATH, SWIFT_TOOLCHAIN_NAME, SWIFT_TOOLCHAIN_BUNDLE_IDENTIFIER, SWIFT_DIR, USER_TOOLCHAINS_DIR, needs_swift_toolchain_setup
from Shared import generate_s3_url

if sys.version_info < (3, 9):  # noqa: UP036
    print('ERROR: Minimum supported Python version for this code is Python 3.9')
    sys.exit(1)

custom_suffix = get_custom_suffix()
BUG_SERVER_URL = 'https://bugs.webkit.org/'
COMMITS_INFO_URL = 'https://commits.webkit.org/'
BUILD_WEBKIT_URL = 'https://build.webkit.org/'
S3URL = 'https://s3-us-west-2.amazonaws.com/'
S3_BUCKET = f'ews-archives.webkit{custom_suffix}.org'
S3_RESULTS_URL = load_password('S3_RESULTS_URL', default=f'https://ews-build{custom_suffix}.s3-us-west-2.amazonaws.com/')
CURRENT_HOSTNAME = socket.gethostname().strip()
EWS_BUILD_HOSTNAMES = load_password('EWS_BUILD_HOSTNAMES', default=['ews-build.webkit.org', 'ews-build'])
TESTING_ENVIRONMENT_HOSTNAMES = ['ews-build.webkit-uat.org', 'ews-build-uat', 'ews-build.webkit-dev.org', 'ews-build-dev']
EWS_URL = load_password('EWS_URL', default='https://ews.webkit.org/')
RESULTS_DB_URL = 'https://results.webkit.org/'
RESULTS_SERVER_API_KEY = 'RESULTS_SERVER_API_KEY'
WithProperties = properties.WithProperties
Interpolate = properties.Interpolate
GITHUB_URL = 'https://github.com/'
# First project is treated as the default
GITHUB_PROJECTS = load_password('GITHUB_PROJECTS', default=['WebKit/WebKit', 'WebKit/WebKit-security', 'WebKit/WebKit-experiments'])
CANONICAL_GITHUB_PROJECT = 'WebKit/WebKit'
# Must match security-level in metadata/git_config_extension.
GITHUB_PROJECT_SECURITY_LEVELS = {
    'WebKit/WebKit': 0,
    'WebKit/WebKit-security': 1,
    'WebKit/WebKit-experiments': 1,
}
HASH_LENGTH_TO_DISPLAY = 8
DEFAULT_BRANCH = 'main'
DEFAULT_REMOTE = 'origin'
FEATURE_BRANCHES = [re.compile(r'^swift-adoption-experiments$'), re.compile(r'^feature/.+$')]
LAYOUT_TESTS_URL = '{}{}/blob/{}/LayoutTests/'.format(GITHUB_URL, CANONICAL_GITHUB_PROJECT, DEFAULT_BRANCH)
MAX_COMMITS_IN_PR_SERIES = 50
MAX_UPLOAD_SIZE = 7 * 1024 * 1024 * 1024
QUEUES_WITH_PUSH_ACCESS = ('merge-queue', 'unsafe-merge-queue')
THRESHOLD_FOR_EXCESSIVE_LOGS_DEFAULT = 1000000
MSG_FOR_EXCESSIVE_LOGS = f'Stopped due to excessive logging, limit: {THRESHOLD_FOR_EXCESSIVE_LOGS_DEFAULT}'
SCAN_BUILD_OUTPUT_DIR = 'scan-build-output'
STATIC_ANALYSIS_ARCHIVE_PATH = '/tmp/static-analysis.zip'
SHOULD_FILTER_LOGS = load_password('SHOULD_FILTER_LOGS', default=True)
SHOULD_LOAD_CONTRIBUTORS_FROM_NETWORK = load_password('SHOULD_LOAD_CONTRIBUTORS_FROM_NETWORK', default=True)
SUFFIX_WITHOUT_CHANGE = '-without-change'
USE_S3 = load_password('USE_S3', default=True)
USE_GITHUB_PROJECTS_FOR_HOOKS = load_password('USE_GITHUB_PROJECTS_FOR_HOOKS', default=True)

if CURRENT_HOSTNAME in EWS_BUILD_HOSTNAMES:
    CURRENT_HOSTNAME = 'ews-build.webkit.org'


def is_feature_branch(branch):
    return any(candidate.match(branch or '') for candidate in FEATURE_BRANCHES)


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


class BufferLogHeaderObserver(logobserver.BufferLogObserver):

    def __init__(self, **kwargs):
        self.headers = []
        super().__init__(**kwargs)

    def headerReceived(self, data):
        self.headers.append(data)

    def getHeaders(self):
        return self._get(self.headers)


class GitHub(object):
    _cache = {}
    MERGE_QUEUE_LABEL = 'merge-queue'
    UNSAFE_MERGE_QUEUE_LABEL = 'unsafe-merge-queue'
    SAFE_MERGE_QUEUE_LABEL = 'safe-merge-queue'
    REQUEST_MERGE_QUEUE_LABEL = 'request-merge-queue'
    BLOCKED_LABEL = 'merging-blocked'
    SKIP_EWS_LABEL = 'skip-ews'
    NO_FAILURE_LIMITS_LABEL = 'no-failure-limits'
    RERUN_EWS_LABEL = 'rerun-ews'
    LABELS = [
        MERGE_QUEUE_LABEL, UNSAFE_MERGE_QUEUE_LABEL, SAFE_MERGE_QUEUE_LABEL,
        REQUEST_MERGE_QUEUE_LABEL, BLOCKED_LABEL,
        SKIP_EWS_LABEL, NO_FAILURE_LIMITS_LABEL, RERUN_EWS_LABEL,
    ]

    @classmethod
    def repository_urls(cls):
        return [GITHUB_URL + project for project in GITHUB_PROJECTS]

    @classmethod
    def user_for_queue(cls, queue):
        if queue.lower() in QUEUES_WITH_PUSH_ACCESS:
            return GitHub.MERGE_QUEUE_LABEL
        return None

    @classmethod
    def pr_url(cls, pr_number, repository_url=None):
        if not repository_url:
            repository_url = '{}{}'.format(GITHUB_URL, CANONICAL_GITHUB_PROJECT)

        if repository_url not in GitHub.repository_urls():
            return ''
        if not pr_number or not isinstance(pr_number, int):
            return ''
        return '{}/pull/{}'.format(repository_url, pr_number)

    @classmethod
    def commit_url(cls, sha, repository_url=None):
        if not repository_url:
            repository_url = '{}{}'.format(GITHUB_URL, CANONICAL_GITHUB_PROJECT)
        if repository_url not in GitHub.repository_urls():
            return ''
        if not sha:
            return ''
        return '{}/commit/{}'.format(repository_url, sha)

    @classmethod
    def api_url(cls, repository_url=None):
        if not repository_url:
            repository_url = '{}{}'.format(GITHUB_URL, CANONICAL_GITHUB_PROJECT)

        if repository_url not in GitHub.repository_urls():
            return ''
        _, url_base = repository_url.split('://', 1)
        host, path = url_base.split('/', 1)
        return 'https://api.{}/repos/{}'.format(host, path)

    @classmethod
    def commit_status_url(cls, sha, repository_url=None):
        api_url = cls.api_url(repository_url)
        if not sha or not api_url:
            return ''
        return '{}/statuses/{}'.format(api_url, sha)

    @classmethod
    def credentials(cls, user=None):
        prefix = f"GITHUB_COM_{user.upper().replace('-', '_')}_" if user else 'GITHUB_COM_'

        if prefix in cls._cache:
            return cls._cache[prefix]

        username, password = load_password(f'{prefix}USERNAME'), load_password(f'{prefix}ACCESS_TOKEN')
        if username and password:
            cls._cache[prefix] = username, password
        else:
            print('Error reading GitHub credentials')
            cls._cache[prefix] = None, None

        return cls._cache[prefix]

    @classmethod
    def credentials_env(cls, step):
        if step.getProperty('remote', DEFAULT_REMOTE) == DEFAULT_REMOTE:
            return {}
        username, access_token = cls.credentials(user=cls.user_for_queue(step.getProperty('buildername', '')))
        return dict(GIT_USER=username, GIT_PASSWORD=access_token)

    @classmethod
    @defer.inlineCallbacks
    def email_for_owners(cls, owners):
        if not owners:
            return defer.returnValue((None, ['No owners defined, so email cannot be extracted']))
        contributors, errors = yield Contributors.load()
        return defer.returnValue((contributors.get(owners[0].lower(), {}).get('email'), errors))


class GitHubMixin(object):
    addURLs = False
    pr_open_states = ['open']
    pr_closed_states = ['closed']
    PER_PAGE_LIMIT = 100
    NUM_PAGE_LIMIT = 10

    @defer.inlineCallbacks
    def fetch_data_from_url_with_authentication_github(self, url, retry=0):
        headers = {'Accept': ['application/vnd.github.v3+json']}
        username, access_token = GitHub.credentials(user=GitHub.user_for_queue(self.getProperty('buildername', '')))
        if username and access_token:
            headers['Authorization'] = [f'Bearer {access_token}']

        for attempt in range(retry + 1):
            response = yield TwistedAdditions.request(
                url, type=b'GET',
                headers=headers,
                logger=lambda content: self._addToLog('stdio', content),
            )
            if response and response.status_code // 100 == 2:
                return defer.returnValue(response)
            if response:
                yield self._addToLog('stdio', f'Accessed {url} with unexpected status code {response.status_code}.\n')
                if response.status_code in (404, 410):
                    return defer.returnValue(False)
                # Rate limits (403, 429) outlast this backoff, and retrying while limited makes them worse.
                if response.status_code // 100 != 5:
                    return defer.returnValue(None)
            if attempt < retry:
                wait_for = (attempt + 1) * 15
                yield self._addToLog('stdio', f'\nBacking off for {wait_for} seconds before retrying.\n')
                yield task.deferLater(reactor, wait_for, lambda: None)
        return defer.returnValue(None)

    @defer.inlineCallbacks
    def query_graph_ql(self, payload):
        headers = {'Accept': ['application/vnd.github.v3+json']}
        graphql_url = 'https://api.github.com/graphql'
        username, access_token = GitHub.credentials(user=GitHub.user_for_queue(self.getProperty('buildername', '')))
        if username and access_token:
            headers['Authorization'] = ['bearer {}'.format(access_token)]

        response = yield TwistedAdditions.request(
            graphql_url, type=b'POST',
            headers=headers,
            logger=lambda content: self._addToLog('stdio', content),
            json=payload,
        )
        if response and response.status_code // 100 != 2:
            yield self._addToLog('stdio', f'Accessed {graphql_url} with unexpected status code {response.status_code}.\n')
            defer.returnValue(False if response.status_code // 100 == 4 else None)
        elif not response:
            defer.returnValue(False)
        else:
            data = json.loads(response.text)
            defer.returnValue(data)

    @defer.inlineCallbacks
    def get_number_of_prs_with_label(self, label, retry=0):
        project = self.getProperty('project') or CANONICAL_GITHUB_PROJECT
        query_body = '{search(query: "repo:%s is:pr is:open label:%s", type: ISSUE, first: 1) { issueCount } }' % (project, label)
        query = {'query': query_body}

        for attempt in range(retry + 1):
            try:
                response = yield self.query_graph_ql(query)
                if 'errors' in response:
                    yield self._addToLog('stdio', response['errors'][0]['message'])
                else:
                    num_prs = response['data']['search']['issueCount']
                    break
            except Exception as e:
                yield self._addToLog('stdio', 'Failed to retrieve number of PRs.\n')

            if attempt >= retry:
                return defer.returnValue(None)
            wait_for = (attempt + 1) * 15
            yield self._addToLog('stdio', f'\nBacking off for {wait_for} seconds before retrying.\n')
            yield task.deferLater(reactor, wait_for, lambda: None)

        yield self._addToLog('stdio', f'There are {num_prs} PR(s) in safe-merge-queue.\n')
        defer.returnValue(num_prs)

    @defer.inlineCallbacks
    def get_pr_json(self, pr_number, repository_url=None, retry=0):
        api_url = GitHub.api_url(repository_url)
        if not api_url:
            return defer.returnValue(None)

        pr_url = f'{api_url}/pulls/{pr_number}'
        content = yield self.fetch_data_from_url_with_authentication_github(pr_url, retry=retry)
        if not content:
            return defer.returnValue(content)

        try:
            pr_json = content.json()
            if pr_json:
                return defer.returnValue(pr_json)
        except Exception as e:
            yield self._addToLog('stdio', f'Failed to get pull request data from {pr_url}, error: {e}')

        yield self._addToLog('stdio', f'Unable to fetch pull request {pr_number}.\n')
        return defer.returnValue(None)

    @defer.inlineCallbacks
    def get_reviewers(self, pr_number, repository_url=None):
        api_url = GitHub.api_url(repository_url)
        if not api_url:
            defer.returnValue([])
            return

        reviews = []
        reviews_url = f'{api_url}/pulls/{pr_number}/reviews?per_page={self.PER_PAGE_LIMIT}'
        for page in range(1, self.NUM_PAGE_LIMIT + 1):
            content = yield self.fetch_data_from_url_with_authentication_github(
                f'{api_url}/pulls/{pr_number}/reviews?per_page={self.PER_PAGE_LIMIT}&page={page}'
            )
            if not content:
                break
            response_content = content.json() or []
            if not isinstance(response_content, list):
                yield self._addToLog('stdio', f"Malformed response when listing reviews with '{url}'\n")
                break
            reviews += response_content
            if len(response_content) < self.PER_PAGE_LIMIT:
                break
            page += 1

        last_approved = dict()
        last_rejected = dict()
        for review in reviews:
            reviewer = review.get('user', {}).get('login')
            if not reviewer:
                continue
            review_id = review.get('id', 0)
            if review.get('state') == 'APPROVED':
                last_approved[reviewer] = max(review_id, last_approved.get(reviewer, 0))
            elif review.get('state') == 'CHANGES_REQUESTED':
                last_rejected[reviewer] = max(review_id, last_rejected.get(reviewer, 0))
        defer.returnValue(sorted([reviewer for reviewer, _id in last_approved.items() if _id > last_rejected.get(reviewer, 0)]))

    @defer.inlineCallbacks
    def _is_pr_closed(self, pr_json):
        # If pr_json is "False", GitHub returned 404 or 410, which means the PR was deleted
        if pr_json is False:
            return defer.returnValue(1)
        if not pr_json or not pr_json.get('state'):
            yield self._addToLog('stdio', 'Cannot determine pull request status.\n')
            return defer.returnValue(-1)
        if pr_json.get('state') in self.pr_closed_states:
            return defer.returnValue(1)
        return defer.returnValue(0)

    @defer.inlineCallbacks
    def _is_hash_outdated(self, pr_json):
        # If pr_json is "False", GitHub returned 404 or 410, which means the PR was deleted
        if pr_json is False:
            return defer.returnValue(1)
        pr_sha = (pr_json or {}).get('head', {}).get('sha', '')
        if not pr_sha:
            yield self._addToLog('stdio', 'Cannot determine if hash is outdated or not.\n')
            return defer.returnValue(-1)
        return defer.returnValue(0 if pr_sha in (self.getProperty('github.head.sha', '?'), self.getProperty('pushed_head_sha')) else 1)

    def _is_pr_blocked(self, pr_json):
        for label in (pr_json or {}).get('labels', {}):
            if label.get('name', '') == GitHub.BLOCKED_LABEL:
                return 1
        return 0

    def _does_pr_has_skip_label(self, pr_json):
        for label in (pr_json or {}).get('labels', {}):
            if label.get('name', '') == GitHub.SKIP_EWS_LABEL:
                return 1
        return 0

    def _is_pr_in_merge_queue(self, pr_json):
        for label in (pr_json or {}).get('labels', {}):
            if label.get('name', '') in (GitHub.MERGE_QUEUE_LABEL, GitHub.UNSAFE_MERGE_QUEUE_LABEL):
                return 1
        return 0

    def _is_pr_draft(self, pr_json):
        if pr_json.get('draft', False):
            return 1
        return 0

    @defer.inlineCallbacks
    def should_send_email_for_pr(self, pr_number, repository_url=None):
        pr_json = yield self.get_pr_json(pr_number, repository_url=repository_url)
        if not pr_json:
            return defer.returnValue(True)

        is_hash_outdated = yield self._is_hash_outdated(pr_json)
        if 1 == is_hash_outdated:
            yield self._addToLog('stdio', 'Skipping email since hash {} on PR #{} is outdated\n'.format(
                self.getProperty('github.head.sha', '?')[:HASH_LENGTH_TO_DISPLAY], pr_number,
            ))
            return defer.returnValue(False)
        return defer.returnValue(True)

    @defer.inlineCallbacks
    def add_label(self, pr_number, label, repository_url=None):
        api_url = GitHub.api_url(repository_url)
        if not api_url:
            return defer.returnValue(False)

        pr_label_url = '{}/issues/{}/labels'.format(api_url, pr_number)
        try:
            headers = {'Accept': ['application/vnd.github.v3+json']}
            username, access_token = GitHub.credentials(user=GitHub.user_for_queue(self.getProperty('buildername', '')))
            if username and access_token:
                headers['Authorization'] = [f'Bearer {access_token}']

            response = yield TwistedAdditions.request(
                pr_label_url, type=b'POST', timeout=60,
                headers=headers, json=dict(labels=[label]),
                logger=lambda content: self._addToLog('stdio', content),
            )
            if response.status_code // 100 != 2:
                yield self._addToLog('stdio', f"Unable to add '{label}' label on PR {pr_number}. Unexpected response code from GitHub: {response.status_code}\n")
                return defer.returnValue(False)
            defer.returnValue(True)
        except Exception as e:
            yield self._addToLog('stdio', f"Error in adding '{label}' label on PR {pr_number}\n")
            defer.returnValue(False)

    @defer.inlineCallbacks
    def remove_labels(self, pr_number, labels=None, repository_url=None):
        labels = labels or []
        if not labels:
            defer.returnValue(True)
            return
        api_url = GitHub.api_url(repository_url)
        if not api_url:
            defer.returnValue(False)
            return

        pr_label_url = f'{api_url}/issues/{pr_number}/labels'
        content = yield self.fetch_data_from_url_with_authentication_github(pr_label_url)
        if not content:
            yield self._addToLog('stdio', "Failed to fetch existing labels, cannot remove labels\n")
            defer.returnValue(True)
            return

        existing_labels = [label.get('name') for label in (content.json() or [])]
        new_labels = list(filter(lambda label: label not in labels, existing_labels))
        if len(existing_labels) == len(new_labels):
            defer.returnValue(True)
            return

        try:
            headers = {'Accept': ['application/vnd.github.v3+json']}
            username, access_token = GitHub.credentials(user=GitHub.user_for_queue(self.getProperty('buildername', '')))
            if username and access_token:
                headers['Authorization'] = [f'Bearer {access_token}']

            response = yield TwistedAdditions.request(
                pr_label_url, type=b'PUT', timeout=60,
                headers=headers, json=dict(labels=new_labels),
                logger=lambda content: self._addToLog('stdio', content),
            )
            if response.status_code // 100 != 2:
                for label in labels:
                    yield self._addToLog('stdio', f"Unable to remove '{label}' label on PR {pr_number}. Unexpected response code from GitHub: {response.status_code}\n")
                defer.returnValue(False)
                return
            defer.returnValue(True)
        except Exception as e:
            for label in labels:
                yield self._addToLog('stdio', f"Error in removing '{label}' label on PR {pr_number}\n")
            defer.returnValue(False)

    @defer.inlineCallbacks
    def comment_on_pr(self, pr_number, content, repository_url=None):
        api_url = GitHub.api_url(repository_url)
        if not api_url:
            defer.returnValue(FAILURE)
            return

        comment_url = f'{api_url}/issues/{pr_number}/comments'
        try:
            headers = {'Accept': ['application/vnd.github.v3+json']}
            username, access_token = GitHub.credentials(user=GitHub.user_for_queue(self.getProperty('buildername', '')))
            if username and access_token:
                headers['Authorization'] = [f'Bearer {access_token}']
            response = yield TwistedAdditions.request(
                comment_url, type=b'POST', timeout=60,
                headers=headers, json=dict(body=content),
                logger=lambda content: self._addToLog('stdio', content),
            )
            if response.status_code // 100 != 2:
                yield self._addToLog('stdio', f"Failed to post comment to PR {pr_number}. Unexpected response code from GitHub: {response.status_code}\n")
                defer.returnValue(FAILURE)
                return

            defer.returnValue(SUCCESS)
        except Exception as e:
            yield self._addToLog('stdio', f'Error in posting comment to PR {pr_number}\n    {e}\n')
            defer.returnValue(FAILURE)

    @defer.inlineCallbacks
    def update_pr(self, pr_number, title, description, base=None, head=None, repository_url=None):
        api_url = GitHub.api_url(repository_url)
        if not api_url:
            return defer.returnValue(False)

        pr_info = {}
        if title:
            pr_info['title'] = title
        if description:
            pr_info['body'] = description
        if base:
            pr_info['base'] = base
        if head:
            pr_info['head'] = head

        if not pr_info:
            yield self._addToLog('stdio', f"Not enough details provided to update {pr_number}.\n")
            return defer.returnValue(False)

        update_url = f'{api_url}/pulls/{pr_number}'
        try:
            headers = {'Accept': ['application/vnd.github.v3+json']}
            username, access_token = GitHub.credentials(user=GitHub.user_for_queue(self.getProperty('buildername', '')))
            if username and access_token:
                headers['Authorization'] = [f'Bearer {access_token}']
            response = yield TwistedAdditions.request(
                update_url, type=b'PATCH', timeout=60,
                headers=headers, json=pr_info,
                logger=lambda content: self._addToLog('stdio', content),
            )
            if response.status_code // 100 != 2:
                yield self._addToLog('stdio', f"Failed to update PR {pr_number}. Unexpected response code from GitHub: {response.status_code}\n")
                return defer.returnValue(False)
            defer.returnValue(True)
        except Exception as e:
            yield self._addToLog('stdio', f"Error in updating PR {pr_number}\n    {e}\n")
            defer.returnValue(False)


class AddToLogMixin(object):
    @defer.inlineCallbacks
    def _addToLog(self, logName, message):
        try:
            log = self.getLog(logName)
        except KeyError:
            log = yield self.addLog(logName)
        log.addStdout(message)


class PerBuildStdioLogMixin(object):
    def makeRemoteShellCommand(self, collectStdout=False, collectStderr=False, stdioLogName='stdio', **overrides):
        if self.getProperty('sensitive', False):
            stdioLogName = None
        return super().makeRemoteShellCommand(
            collectStdout=collectStdout, collectStderr=collectStderr,
            stdioLogName=stdioLogName, **overrides
        )


class FlakinessVerdicts(NamedTuple):
    flaky: dict  # Every test with a flaky verdict, mapped to its flaky type, whether excused or not.
    unsupported: list  # Flaky between builds with no evidence from within a build, never excused.
    unknown: list
    excused: set


class LayoutTestResultsDBVerdicts(NamedTuple):
    failing_tests_filtered: list  # The failures it could not account for.
    pre_existing_failures: list
    flakiness: FlakinessVerdicts
    tests_modified_by_change: list  # Never checked: the database only knows them without the change.

    @property
    def pre_existing_flakes(self):
        return self.flakiness.flaky

    @property
    def unsupported_flakes(self):
        return self.flakiness.unsupported

    @property
    def unknown_flakes(self):
        return self.flakiness.unknown


def layout_test_matches_pattern(test, pattern):
    """Exact match, or glob match confined to the same directory unless the pattern's directory contains '*'."""
    if '*' in pattern:
        dirname = pattern.rpartition('/')[0]
        return ('*' in dirname or test.rpartition('/')[0] == dirname) and fnmatch.fnmatchcase(test, pattern)
    return test == pattern


class ResultsDBReportMixin(abc.ABC):
    """
    Reports test results to the results database. Hosts supply AddToLogMixin, a `suite`, and
    call report_to_results_db() once per report as soon as that report is derived.
    """
    results_db_log_name = 'results-db'
    reports_to_results_db = True
    INCLUDED_FLAKY_VERDICTS = frozenset({
        ResultsDatabase.CLEAN_TREE_VERDICT,
        ResultsDatabase.DIRTY_TREE_VERDICT,
        ResultsDatabase.BETWEEN_BUILDS_VERDICT,
    })
    MAX_FAILURES_TO_CHECK_RESULTS_DB = 50
    NUM_FAILURES_TO_DISPLAY = 10
    prefix = ''
    results_db_flavor_override = None

    # From Tools/Scripts/libraries/resultsdbpy/resultsdbpy/controller/configuration.py
    RESULTS_REQUIRED_CONFIG = ['platform', 'is_simulator', 'version', 'architecture']
    RESULTS_OPTIONAL_CONFIG = ['version_name', 'model', 'style', 'flavor']

    @property
    @abc.abstractmethod
    def suite(self) -> str:
        """The resultsdb suite this step's tests belong to."""

    def results_db_query_configuration(self) -> dict:
        """Partial config for querying. Fetches all values from the missing dimensions."""
        configuration = {}
        if platform := self.getProperty('platform', None):
            configuration['platform'] = ResultsDatabase.platform_for_query(platform)
        if (style := self.getProperty('configuration', None)) in ('debug', 'release'):
            configuration['style'] = style
        # A step that runs more than one driver (run-webkit-tests -2 -1) queries and reports each
        # driver's results under that driver's flavor, which overrides the build's `flavor`.
        flavor = self.results_db_flavor_override or self.getProperty('flavor', None)
        if flavor in ('wk1', 'wk2', 'site-isolation'):
            configuration['flavor'] = flavor
        # GTK, WPE and mac bots run on more than one architecture. Pooling their history can excuse a
        # failure on this architecture with failures seen only on another one, and on mac, where most
        # runs are arm64, it hides a failure seen only on x86_64 behind a high pooled pass rate.
        if platform and platform.lower() in ('gtk', 'wpe', 'mac'):
            architecture = self.getProperty('machine_architecture', None) or self.getProperty('architecture', None)
            if architecture and ' ' not in architecture:
                configuration['architecture'] = architecture
        return configuration

    @contextmanager
    def overriding_results_db_flavor(self, flavor):
        previous = self.results_db_flavor_override
        self.results_db_flavor_override = flavor
        try:
            yield
        finally:
            self.results_db_flavor_override = previous

    @defer.inlineCallbacks
    def is_test_pre_existing_failure_in_results_db(self, test, configuration, commit=None, suite=None):
        data = yield ResultsDatabase.is_test_pre_existing_failure(test, configuration=configuration, commit=commit, suite=suite)
        if data.get('request_failed') and 'architecture' in configuration and (configuration.get('platform') or '').lower() == 'mac':
            pooled_configuration = {key: value for key, value in configuration.items() if key != 'architecture'}
            pooled_data = yield ResultsDatabase.is_test_pre_existing_failure(test, configuration=pooled_configuration, commit=commit, suite=suite)
            pooled_data['logs'] = f"{data.get('logs', '')}No {configuration['architecture']} results, querying across architectures\n{pooled_data.get('logs', '')}"
            data = pooled_data
        return data

    def results_db_configuration(self):
        architecture = self.getProperty('machine_architecture', None) or self.getProperty('architecture', None)
        return {
            **self.results_db_query_configuration(),
            'version': self.getProperty('os_version', None) or self.getProperty('webkit_version', None) or None,
            'architecture': architecture if architecture and ' ' not in architecture else None,
            'is_simulator': 'simulator' in (self.getProperty('fullPlatform', '') or ''),
        }

    def results_db_details(self) -> EWSRowDetails:
        """Extra build metadata folded into each row's `details` blob, non-queryable."""
        authors = self.getProperty('owners', [])
        return EWSRowDetails(
            worker=self.getProperty('workername', None),
            remote=self.getProperty('remote', None),
            pr_number=self.getProperty('github.number', None),
            commit_hash=self.getProperty('github.head.sha', None),
            retry_count=self.getProperty('retry_count', 0),
            authors=[author for author in authors if author],
            build_url=f'{self.master.config.buildbotURL}#/builders/{self.build._builderid}/builds/{self.build.number}',
        )

    def feature_branch_point_identifier(self):
        """
        The identifier on the default branch that the feature branch a change targets was branched from,
        e.g. 1234@main for 1234.56@feature-branch. None if the change doesn't target a feature branch, or
        the build has no usable identifier.
        """
        branch = self.getProperty('github.base.ref', DEFAULT_BRANCH)
        identifier = self.getProperty('identifier', None)
        if not is_feature_branch(branch) or not isinstance(identifier, str):
            return None
        match = re.match(r'^(?P<branch_point>\d+)(\.\d+@(?P<branch>.+)|@(?P<default_branch>.+))$', identifier)
        if not match:
            return None
        if match.group('default_branch') == DEFAULT_BRANCH or match.group('branch') == branch:
            return f"{match.group('branch_point')}@{DEFAULT_BRANCH}"
        return None

    def should_check_results_db(self):
        # Changes to a feature branch are compared against the default branch's history at the branch point.
        return self.getProperty('github.base.ref', DEFAULT_BRANCH) == DEFAULT_BRANCH or bool(self.feature_branch_point_identifier())

    @defer.inlineCallbacks
    def resolve_identifier_for_results_db(self, configuration: dict, has_failures: bool, falls_back_to_tip_of_tree=True) -> Generator[Any, Any, tuple]:
        identifier = self.feature_branch_point_identifier() or self.getProperty('identifier', None)
        yield self._addToLog(self.results_db_log_name, f'Checking Results database for failing tests. Identifier: {identifier}, configuration: {configuration}\n')
        has_commit = False
        if has_failures and identifier:
            has_commit = yield ResultsDatabase.has_commit(commit=identifier)
            if not has_commit:
                fallback = 'falling back to tip-of-tree' if falls_back_to_tip_of_tree else 'treating every failure as new'
                yield self._addToLog(self.results_db_log_name, f"'{identifier}' could not be found on the results database, {fallback}\n")
        defer.returnValue((identifier, has_commit))

    def merged_results(self, test_filter, runs):
        """
        One result per test in test_filter, across every run in `runs`, which maps a stage name to
        the property holding that stage's results.

        A single run already reports `actual` as the outcomes of its own retries in the order they
        happened ('TIMEOUT PASS'), so merging concatenates those sequences and drops repeats without
        reordering. That flattening loses the run boundaries — 'TEXT PASS TIMEOUT' could be
        'TEXT PASS' then 'TIMEOUT' or 'TEXT' then 'PASS TIMEOUT' — so each run's own outcome is kept
        alongside it in actual_by_run. `actual` keeps the shape run-webkit-tests uses, since that is
        what anything reading it will expect.

        ```
        self.setProperty('first_run_results', {'foo.html': {'actual': 'CRASH'}})
        self.setProperty('second_run_results', {'foo.html': {'actual': 'TEXT'}})
        self.merged_results({'foo.html'}, {'first-run': 'first_run_results', 'second-run': 'second_run_results'})
        {'foo.html': {'actual': 'CRASH TEXT', 'actual_by_run': {'first-run': 'CRASH', 'second-run': 'TEXT'}}}
        ```
        """
        merged = {}
        for stage, name in runs.items():
            for test, result in self.getProperty(name, {}).items():
                if test not in test_filter:
                    continue

                prev = merged.get(test, {})
                seen = f"{prev.get('actual', '')} {result.get('actual', '')}".split()
                merged[test] = {
                    **result,
                    'actual': ' '.join(dict.fromkeys(seen)),
                    'actual_by_run': {**prev.get('actual_by_run', {}), stage: result.get('actual', '')},
                }
        return merged

    @defer.inlineCallbacks
    def report_to_results_db(self, results, flaky_type=None, stage=None):
        """
        Never raises and never returns a step result: an unreachable results database does not
        change the verdict of the step that ran the tests.
        """
        if not self.reports_to_results_db or not results:
            return False

        config = self.results_db_configuration()
        if missing := [m for m in self.RESULTS_REQUIRED_CONFIG if config.get(m) is None]:
            yield self._addToLog(self.results_db_log_name, f"Not reporting to the resultsdb, this build has no {', '.join(missing)}\n")
            return False

        commit = {
            'repository_id': 'webkit',
            'hash': self.getProperty('ews_revision') or self.getProperty('got_revision'),
            'branch': self.getProperty('github.base.ref', DEFAULT_BRANCH),
        }

        if commit_timestamp := self.getProperty('commit_timestamp'):
            commit['timestamp'] = commit_timestamp
            if identifier := self.getProperty('identifier', None):
                commit['identifier'] = identifier
        else:
            yield self._addToLog(self.results_db_log_name, 'No commit timestamp, so the commit has to be looked up instead of registered\n')

        try:
            reported = yield ResultsDatabase.report_ews(
                EWSPayload(
                    configuration=config,
                    suite=self.suite,
                    commits=[commit],
                    flaky_type=flaky_type,
                    results=results,
                    timestamp=getattr(self, 'run_started_at', None) or int(time.time()),
                    details=replace(self.results_db_details(), stage=stage),
                ),
                logger=lambda log: self._addToLog(self.results_db_log_name, log),
            )
        except Exception as error:
            yield self._addToLog(self.results_db_log_name, f'Failed to report to the results database: {error}\n')
            return False
        return reported

    def results_db_ignored_tests(self) -> tuple[list[str], list[str]]:
        return list(self.pre_existing_failures_in_results_db), sorted(self.pre_existing_flakes_in_results_db)

    def results_db_ignore_message(self) -> str:
        failures, flakes = self.results_db_ignored_tests()
        parts = []
        if failures:
            parts.append(f"Ignored pre-existing failures: {', '.join(failures)}")
        if flakes:
            parts.append(f"Ignored pre-existing flakes: {', '.join(flakes)}")
        return '\n'.join(parts)

    def results_db_ignore_counts_message(self) -> str:
        failures, flakes = self.results_db_ignored_tests()
        counts = []
        if failures:
            counts.append(f'{len(failures)} pre-existing')
        if flakes:
            counts.append(f'{len(flakes)} flaky')
        return f"Ignored {' and '.join(counts)} failure(s)"

    def modified_test_names(self):
        """Tests this change modifies, named as run-webkit-tests reports failures."""
        # modified_tests carries a 'LayoutTests/' prefix, failing tests are named relative to it.
        prefix = 'LayoutTests/'
        changed = set()
        for test in self.getProperty('modified_tests', None) or []:
            changed.add(test[len(prefix):] if test.startswith(prefix) else test)
        return changed

    @staticmethod
    def is_modified_test(test, modified_names):
        # A failing test may carry a WPT ?variant or #fragment, and modified_names can contain a glob
        # for tests that only the checkout knows (as run-webkit-tests accepts them).
        base = test.split('?', 1)[0].split('#', 1)[0]
        if test in modified_names or base in modified_names:
            return True
        return any(layout_test_matches_pattern(base, name) for name in modified_names if '*' in name)

    @defer.inlineCallbacks
    def filter_failures_using_results_db(self, failing_tests):
        """
        Sets failing_tests_filtered to `failing_tests` without the ones the results database knows to fail
        or flake without this change, and records those in pre_existing_failures_in_results_db and
        pre_existing_flakes_in_results_db.
        """
        verdicts = yield self.results_db_verdicts_for(failing_tests)
        self.failing_tests_filtered = verdicts.failing_tests_filtered
        self.pre_existing_failures_in_results_db = verdicts.pre_existing_failures
        self.pre_existing_flakes_in_results_db = verdicts.pre_existing_flakes
        self.unsupported_flakes_in_results_db = verdicts.unsupported_flakes
        self.unknown_flakes_in_results_db = verdicts.unknown_flakes
        self.tests_modified_by_change = verdicts.tests_modified_by_change
        self.set_flaky_verdict_properties(verdicts.flakiness, self.prefix)

    @defer.inlineCallbacks
    def results_db_verdicts_for(self, failing_tests) -> Generator[Any, Any, LayoutTestResultsDBVerdicts]:
        """
        Checks one driver's failing tests against the results database, and returns the verdicts
        without recording them on the step. Queries use the build's flavor unless the caller
        overrides it with overriding_results_db_flavor().
        """
        failing_tests_filtered = list(failing_tests)
        pre_existing_failures = []
        configuration = self.results_db_query_configuration()

        # The database only knows the test without this change, so it cannot vouch for one it modifies.
        modified = self.modified_test_names()
        tests_modified_by_change = []
        candidates = []
        for test in failing_tests:
            if self.is_modified_test(test, modified):
                tests_modified_by_change.append(test)
            else:
                candidates.append(test)
        if tests_modified_by_change:
            yield self._addToLog(
                self.results_db_log_name,
                f"Not consulting the results database for {len(tests_modified_by_change)} failing test(s) modified by this change: {', '.join(tests_modified_by_change)}\n",
            )

        # Tip-of-tree can fail tests that a feature branch never inherited.
        is_feature_branch_change = bool(self.feature_branch_point_identifier())
        identifier, has_commit = yield self.resolve_identifier_for_results_db(configuration, bool(candidates), falls_back_to_tip_of_tree=not is_feature_branch_change)
        if candidates and not has_commit and is_feature_branch_change:
            defer.returnValue(LayoutTestResultsDBVerdicts(
                failing_tests_filtered=list(failing_tests),
                pre_existing_failures=[],
                flakiness=FlakinessVerdicts(flaky={}, unsupported=[], unknown=[], excused=set()),
                tests_modified_by_change=tests_modified_by_change,
            ))
            return

        tests = candidates[:self.MAX_FAILURES_TO_CHECK_RESULTS_DB]
        unexplained = set()
        for test in tests:
            data = yield self.is_test_pre_existing_failure_in_results_db(
                test, configuration=configuration,
                commit=identifier if has_commit else None,
            )
            if data['is_existing_failure']:
                pre_existing_failures.append(test)
                failing_tests_filtered.remove(test)
            else:
                unexplained.add(test)

            yield self._addToLog(
                self.results_db_log_name,
                f"\n{test}: pass_rate: {data['pass_rate']}, pre-existing-failure={data['is_existing_failure']}\n"
                f"Response from results-db: {data['raw_data']}\n"
                f"{data['logs']}"
            )

        flakiness = yield self.flaky_verdicts_using_results_db(unexplained)
        for test in flakiness.excused:
            failing_tests_filtered.remove(test)

        defer.returnValue(LayoutTestResultsDBVerdicts(
            failing_tests_filtered=failing_tests_filtered,
            pre_existing_failures=pre_existing_failures,
            flakiness=flakiness,
            tests_modified_by_change=tests_modified_by_change,
        ))

    @defer.inlineCallbacks
    def pre_existing_flakes_using_results_db(self, new_failures: set[str]) -> Generator[Any, Any, set[str]]:
        """
        The subset of `new_failures` whose results-database verdict is in INCLUDED_FLAKY_VERDICTS.
        Only the first MAX_FAILURES_TO_CHECK_RESULTS_DB names, sorted, are queried; the rest are
        absent from the result rather than reported as unexcused. Every verdict seen is recorded on
        the step and in the results-db_<prefix>flaky, _flaky_unsupported and _flaky_unknown properties.
        """
        verdicts = yield self.flaky_verdicts_using_results_db(new_failures)
        self.pre_existing_flakes_in_results_db = verdicts.flaky
        self.unsupported_flakes_in_results_db = verdicts.unsupported
        self.unknown_flakes_in_results_db = verdicts.unknown
        self.set_flaky_verdict_properties(verdicts, self.prefix)
        defer.returnValue(verdicts.excused)

    def set_flaky_verdict_properties(self, verdicts: FlakinessVerdicts, prefix: str):
        self.setProperty('results-db_' + prefix + 'flaky', verdicts.flaky)
        self.setProperty('results-db_' + prefix + 'flaky_unsupported', sorted(verdicts.unsupported))
        self.setProperty('results-db_' + prefix + 'flaky_unknown', sorted(verdicts.unknown))

    @defer.inlineCallbacks
    def flaky_verdicts_using_results_db(self, new_failures: set[str]) -> Generator[Any, Any, FlakinessVerdicts]:
        """
        The results database's flakiness verdicts for `new_failures`, without recording them on the
        step; pre_existing_flakes_using_results_db() describes which tests are queried and excused.
        """
        tests = sorted(new_failures)[:self.MAX_FAILURES_TO_CHECK_RESULTS_DB]
        configuration = self.results_db_query_configuration()
        yield self._addToLog(self.results_db_log_name, f'Checking Results database for flakiness of {len(tests)} new failure(s). Configuration: {configuration}\n')

        flakes, flake_logs = yield ResultsDatabase.flaky_verdicts_for(
            tests, configuration=configuration, suite=self.suite,
            authors=self.getProperty('owners', []),
            pr_number=self.getProperty('github.number', None),
        )
        if flake_logs:
            yield self._addToLog(self.results_db_log_name, flake_logs)

        flaky, unsupported, unknown, ignored, shadowed = {}, [], [], [], []
        for test in tests:
            flake = flakes.get(test, FlakyVerdict(request_failed=True))
            flake_summary = 'False'
            if flake.is_flaky:
                flaky[test] = flake.flaky_type
                if flake.flaky_type == ResultsDatabase.BETWEEN_BUILDS_VERDICT and not flake.intra_build_evidence:
                    unsupported.append(test)
                flake_summary = f'{flake.flaky_type}: {flake.evidence}'
                if flake.flaky_type in self.INCLUDED_FLAKY_VERDICTS and test not in unsupported:
                    ignored.append(test)
                else:
                    shadowed.append(test)
            elif flake.request_failed:
                unknown.append(test)
                flake_summary = 'Unknown'

            yield self._addToLog(self.results_db_log_name, f'\n{test}: pre-existing-flake={flake_summary}\n')

        for action, acted_on in (('Ignored', ignored), ('Would have ignored', shadowed)):
            if acted_on:
                yield self._addToLog(
                    self.results_db_log_name,
                    f"\n{action} {len(acted_on)} flaky test(s): {', '.join(sorted(acted_on))}\n",
                )
        defer.returnValue(FlakinessVerdicts(flaky=flaky, unsupported=unsupported, unknown=unknown, excused=set(ignored)))


class Contributors(object):
    url = f'https://raw.githubusercontent.com/{CANONICAL_GITHUB_PROJECT}/main/metadata/contributors.json'
    contributors = {}
    last_update = 0
    REFRESH = 4 * 60 * 60

    @classmethod
    def load_from_disk(cls):
        cwd = os.path.abspath(os.path.dirname(__file__))
        repo_root = os.path.dirname(os.path.dirname(os.path.dirname(cwd)))
        contributors_path = os.path.join(repo_root, 'metadata/contributors.json')
        try:
            with open(contributors_path, 'rb') as contributors_json:
                return json.load(contributors_json), None
        except Exception as e:
            return {}, 'Failed to load {}\n'.format(contributors_path)

    @classmethod
    @defer.inlineCallbacks
    def load_from_github(cls):
        try:
            response = yield TwistedAdditions.request(cls.url, type=b'GET', timeout=60)
            if response.status_code != 200:
                return defer.returnValue((
                    {}, 'Failed to access {} with status code: {}\n'.format(cls.url, response.status_code)
                ))
            return defer.returnValue((response.json(), None))
        except Exception as e:
            return defer.returnValue(({}, 'Failed to access {url}\n'.format(url=cls.url)))

    @classmethod
    @defer.inlineCallbacks
    def load(cls, use_network=None):
        errors = []

        now = int(time.time())
        if cls.last_update < now - cls.REFRESH:
            cls.contributors = {}

        if use_network:
            cls.contributors = {}
            contributors_json, error = yield cls.load_from_github()
            if error:
                errors.append(error)
            else:
                cls.last_update = now
        elif use_network is False:
            contributors_json, error = cls.load_from_disk()
            if error:
                errors.append(error)
        elif cls.contributors:
            return cls.contributors, errors
        else:
            contributors_json, error = yield cls.load_from_github()
            if error:
                errors.append(error)
            else:
                cls.last_update = now

        if not contributors_json:
            errors.append('Loading data from disk...\n')
            contributors_json, error = cls.load_from_disk()
            if error:
                errors.append(error)
            if contributors_json:
                errors = []

        for value in contributors_json:
            name = value.get('name')
            emails = value.get('emails')
            github_username = value.get('github')
            if name and emails:
                bugzilla_email = emails[0].lower()  # We're requiring that the first email is the primary bugzilla email
                cls.contributors[bugzilla_email] = {
                    'name': name,
                    'status': value.get('status'),
                    'email': bugzilla_email,
                }
                cls.contributors[name] = {
                    'name': name,
                    'status': value.get('status'),
                    'email': bugzilla_email,
                }
            if github_username and name and emails:
                cls.contributors[github_username.lower()] = dict(
                    name=name,
                    status=value.get('status'),
                    email=emails[0].lower(),
                )
        return defer.returnValue((cls.contributors, errors))


class ConfigureBuild(buildstep.BuildStep, AddToLogMixin):
    name = 'configure-build'
    description = ['configuring build']
    descriptionDone = ['Configured build']
    haltOnFailure = True

    def __init__(self, platform, configuration, architectures, buildOnly, triggers, remotes, additionalArguments, triggered_by=None, rebuild_without_change_on_builder=False, deployment_target=None):
        super().__init__()
        self.platform = platform
        if platform != 'jsc-only':
            self.platform = platform.split('-', 1)[0]
        self.fullPlatform = platform
        self.configuration = configuration
        self.architecture = ' '.join(architectures) if architectures else None
        self.buildOnly = buildOnly
        self.triggers = triggers
        self.triggered_by = triggered_by
        self.remotes = remotes
        self.additionalArguments = additionalArguments
        self.rebuild_without_change_on_builder = rebuild_without_change_on_builder
        self.deployment_target = deployment_target

    @defer.inlineCallbacks
    def run(self):
        if self.platform and self.platform != '*':
            self.setProperty('platform', self.platform, 'config.json')
        if self.fullPlatform and self.fullPlatform != '*':
            self.setProperty('fullPlatform', self.fullPlatform, 'ConfigureBuild')
        if self.configuration:
            self.setProperty('configuration', self.configuration, 'config.json')
        if self.architecture:
            self.setProperty('architecture', self.architecture, 'config.json')
        self.setProperty('archForUpload', '-'.join(self.getProperty('architecture', '').split(' ')))
        if self.buildOnly:
            self.setProperty('buildOnly', self.buildOnly, 'config.json')
        if self.triggers and not self.getProperty('triggers'):
            self.setProperty('triggers', self.triggers, 'config.json')
        if self.triggered_by:
            self.setProperty('triggered_by', self.triggered_by, 'config.json')
        if self.remotes:
            self.setProperty('remotes', self.remotes, 'config.json')
        if self.additionalArguments:
            self.setProperty('additionalArguments', self.additionalArguments, 'config.json')
        if self.rebuild_without_change_on_builder:
            self.setProperty('rebuild_without_change_on_builder', self.rebuild_without_change_on_builder, 'config.json')
        if self.deployment_target:
            self.setProperty('deployment_target', self.deployment_target, 'config.json')

        yield self.add_pr_details()

        if self.getProperty('github.number') and not self.getProperty('change_id'):
            yield self._addToLog('stdio', 'Unable to determine change_id for this pull request.\n')
            self.descriptionDone = 'Failed to determine change_id'
            return defer.returnValue(FAILURE)

        defer.returnValue(SUCCESS)

    @defer.inlineCallbacks
    def add_pr_details(self):
        pr_number = self.getProperty('github.number')
        if not pr_number:
            return

        repository_url = self.getProperty('repository', '')
        title = self.getProperty('github.title', '')
        owners = self.getProperty('owners', [])
        revision = self.getProperty('github.head.sha')

        project = self.getProperty('project')
        if project == CANONICAL_GITHUB_PROJECT:
            self.setProperty('remote', DEFAULT_REMOTE)
            self.setProperty('sensitive', False)
        elif project in GITHUB_PROJECTS:
            self.setProperty('remote', project.split('-')[-1] if '-' in project else project.split('/')[0])
            self.setProperty('sensitive', True)
        else:
            self.setProperty('sensitive', True)

        if revision:
            self.setProperty('change_id', revision[:HASH_LENGTH_TO_DISPLAY], 'ConfigureBuild')

        title = f': {title}' if title else ''
        self.addURL(f'PR {pr_number}{title}', GitHub.pr_url(pr_number, repository_url))
        if owners:
            email, errors = yield GitHub.email_for_owners(owners)
            for error in errors:
                yield self._addToLog('stdio', error)
            if email:
                display_name = '{} ({})'.format(email, owners[0])
            else:
                display_name = owners[0]
            self.addURL('PR by: {}'.format(display_name), '{}{}'.format(GITHUB_URL, owners[0]))
        if revision:
            self.addURL('Hash: {}'.format(revision[:HASH_LENGTH_TO_DISPLAY]), GitHub.commit_url(revision, repository_url))


class CheckOutSource(git.Git):
    name = 'checkout-source'
    CHECKOUT_DELAY_AND_MAX_RETRIES_PAIR = (0, 2)
    haltOnFailure = False

    def __init__(self, repourl=f'{GITHUB_URL}{CANONICAL_GITHUB_PROJECT}.git', **kwargs):
        self.default_repourl = repourl
        super().__init__(
            repourl=repourl,
            retry=self.CHECKOUT_DELAY_AND_MAX_RETRIES_PAIR,
            timeout=2 * 60 * 60,
            alwaysUseLatest=True,
            logEnviron=False,
            method='clean',
            progress=True,
            **kwargs
        )

    def getResultSummary(self):
        if self.results == FAILURE:
            self.build.addStepsAfterCurrentStep([CleanUpGitIndexLock(workdir=self.workdir)])

        if self.results != SUCCESS:
            return {'step': 'Failed to updated working directory'}
        else:
            return {'step': 'Cleaned and updated working directory'}

    def _dovccmd(self, *args, **kwargs):
        if kwargs.get('collectStdout') or not self.getProperty('sensitive', False):
            return super()._dovccmd(*args, **kwargs)

        class ScrubbedRemoteCommand(remotecommand.RemoteShellCommand):
            def useLog(self, *args, **kwargs):
                pass

        with mock.patch('buildbot.process.remotecommand.RemoteShellCommand', ScrubbedRemoteCommand):
            return super()._dovccmd(*args, **kwargs)

    @defer.inlineCallbacks
    def _fetch(self, _, shallowClone, abandonOnFailure=True):
        project = self.getProperty('project', '') or CANONICAL_GITHUB_PROJECT
        self.repourl = f'{GITHUB_URL}{project}.git'

        try:
            rc = yield super()._fetch(_, shallowClone, abandonOnFailure=True)
        finally:
            self.repourl = self.default_repourl
        defer.returnValue(rc)

    @defer.inlineCallbacks
    def run(self):
        self.branch = self.getProperty('github.base.ref') or self.branch
        self.env = GitHub.credentials_env(self)

        rc = yield super().run()
        if rc == SUCCESS and self.getProperty('buildername', '').lower() not in QUEUES_WITH_PUSH_ACCESS:
            yield self._dovccmd(['remote', 'set-url', '--push', 'origin', 'PUSH_DISABLED_BY_ADMIN'])
        defer.returnValue(rc)


class CleanUpGitIndexLock(shell.ShellCommand, ShellMixin):
    name = 'clean-git-index-lock'
    command = ['rm', '-f', '.git/index.lock']
    descriptionDone = ['Deleted .git/index.lock']

    def __init__(self, **kwargs):
        super().__init__(timeout=2 * 60, logEnviron=False, **kwargs)

    @defer.inlineCallbacks
    def run(self):
        if self.has_windows_shell():
            self.command = ['del', r'.git\index.lock']

        self.send_email_for_git_issue()
        rc = yield super().run()

        self.build.buildFinished(['Git issue, retrying build'], RETRY)
        defer.returnValue(rc)

    def send_email_for_git_issue(self):
        try:
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)

            email_subject = 'Git issue on {}'.format(worker_name)
            email_text = 'Git issue on {}\n\nBuild: {}\n\nBuilder: {}'.format(worker_name, build_url, builder_name)
            send_email_to_bot_watchers(email_subject, email_text, builder_name, worker_name)
        except Exception as e:
            print('Error in sending email for git issue: {}'.format(e))


class SetBaseRevisionFromPostCommitBuilder(buildstep.BuildStep, AddToLogMixin):
    # Builds a pull request on the newest main revision that a build.webkit.org builder built successfully,
    # instead of on the tip of main. Main moves faster than a build compiles, so this base gets far more
    # ccache hits, and it compiles, so a broken tip of main doesn't turn every pull request red.
    # Falls back to the tip of main when the revision can't be found or that build is too old.
    name = 'set-base-revision-from-post-commit-builder'
    description = ['Finding base revision']
    descriptionDone = ['Found base revision']
    flunkOnFailure = False
    haltOnFailure = False
    MAX_AGE = 12 * 60 * 60

    def __init__(self, builder, max_age=None, **kwargs):
        super().__init__(**kwargs)
        self.builder = builder
        self.max_age = self.MAX_AGE if max_age is None else max_age
        self.summary = ''

    def doStepIf(self, step):
        if self.getProperty('ews_revision'):
            return False
        if self.getProperty('github.base.ref', DEFAULT_BRANCH) != DEFAULT_BRANCH:
            return False
        return self.getProperty('project', CANONICAL_GITHUB_PROJECT) in ('', CANONICAL_GITHUB_PROJECT)

    def hideStepIf(self, results, step):
        return results == SKIPPED

    def url(self):
        return f'{BUILD_WEBKIT_URL}api/v2/builders/{self.builder}/builds?complete=true&results__le=1&order=-number&limit=1&property=got_revision'

    @classmethod
    def revision_from_response(cls, payload):
        # (got_revision, complete_at) of the first build in a Buildbot builds response, or (None, None) for any unexpected shape.
        builds = payload.get('builds') if isinstance(payload, dict) else None
        if not isinstance(builds, list) or not builds or not isinstance(builds[0], dict):
            return None, None
        properties = builds[0].get('properties')
        got_revision = properties.get('got_revision') if isinstance(properties, dict) else None
        # Buildbot sends a property as [value, source].
        if isinstance(got_revision, (list, tuple)):
            got_revision = got_revision[0] if got_revision else None
        if not isinstance(got_revision, str) or not re.fullmatch(r'[0-9a-f]{40}', got_revision):
            return None, None
        complete_at = builds[0].get('complete_at')
        if isinstance(complete_at, bool) or not isinstance(complete_at, (int, float)):
            return None, None
        return got_revision, complete_at

    @defer.inlineCallbacks
    def last_built_revision(self):
        url = self.url()
        try:
            response = yield TwistedAdditions.request(url, logger=lambda content: self._addToLog('stdio', content), timeout=30)
            if not response or response.status_code != 200:
                yield self._addToLog('stdio', f'Failed to access {url} with status code: {response.status_code if response else None}\n')
                return defer.returnValue((None, None))
            revision, complete_at = self.revision_from_response(response.json())
            if not revision:
                yield self._addToLog('stdio', f'No usable revision for {self.builder} in the response from {url}\n')
            return defer.returnValue((revision, complete_at))
        except Exception as e:
            yield self._addToLog('stdio', f'Failed to read a revision from {url}\n    {e}\n')
            return defer.returnValue((None, None))

    @defer.inlineCallbacks
    def run(self):
        self.summary = 'Using the tip of main'
        revision, complete_at = yield self.last_built_revision()
        if not revision:
            return defer.returnValue(SUCCESS)
        age = time.time() - complete_at
        if age > self.max_age:
            yield self._addToLog('stdio', f'{self.builder} last built {revision} {int(age // 60)} minutes ago, which is too old\n')
            return defer.returnValue(SUCCESS)
        yield self._addToLog('stdio', f'{self.builder} last built {revision} {int(max(age, 0) // 60)} minutes ago\n')
        self.setProperty('ews_revision', revision, 'SetBaseRevisionFromPostCommitBuilder')
        self.setProperty('ews_revision_from_post_commit', True, 'SetBaseRevisionFromPostCommitBuilder')
        self.summary = f'Using {revision[:HASH_LENGTH_TO_DISPLAY]}, last built by {self.builder}'
        return defer.returnValue(SUCCESS)

    def getResultSummary(self):
        if self.results == SKIPPED:
            return super().getResultSummary()
        return {'step': self.summary or self.descriptionDone[0]}


class CheckOutSpecificRevision(shell.ShellCommand):
    name = 'checkout-specific-revision'
    descriptionDone = ['Checked out required revision']
    flunkOnFailure = False
    haltOnFailure = False

    @staticmethod
    def doCheckOutSpecificRevision(obj):
        return obj.getProperty('ews_revision', False)

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)

    def doStepIf(self, step):
        return self.doCheckOutSpecificRevision(self)

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)

    def buildCommandKwargs(self, warnings):
        result = super().buildCommandKwargs(warnings)
        if self.getProperty('sensitive', False):
            result['stdioLogName'] = None
        return result

    @defer.inlineCallbacks
    def run(self):
        self.command = ['git', 'checkout', '--progress', self.getProperty('ews_revision')]
        rc = yield super().run()
        if rc != SUCCESS and self.getProperty('ews_revision_from_post_commit'):
            # SetBaseRevisionFromPostCommitBuilder chose this revision; it isn't required, so a failed checkout
            # shouldn't stop the build. Clear it, so the build and its testers use the tip of main that
            # checkout-source already checked out.
            self.setProperty('ews_revision', None, 'CheckOutSpecificRevision')
            self.setProperty('ews_revision_from_post_commit', False, 'CheckOutSpecificRevision')
        return defer.returnValue(rc)


class SetCredentialHelper(steps.ShellSequence, ShellMixin):
    name = 'set-credential-helper'
    descriptionDone = ['Set credential helper']
    flunkOnFailure = False
    haltOnFailure = False
    warnOnFailure = False

    def __init__(self, **kwargs):
        super().__init__(timeout=5 * 60, logEnviron=False, **kwargs)

    def doStepIf(self, step):
        return self.getProperty('sensitive', True)

    def run(self):
        self.commands = [
            util.ShellArg(command=['git', 'config', '--global', 'credential.helper', '!echo_credentials() { sleep 1; echo "username=${GIT_USER}"; echo "password=${GIT_PASSWORD}"; }; echo_credentials'], logname='stdio'),
        ]

        return super().run()


class FetchBranches(steps.ShellSequence, ShellMixin):
    name = 'fetch-branch-references'
    descriptionDone = ['Updated branch information']
    flunkOnFailure = False
    haltOnFailure = False

    def __init__(self, **kwargs):
        super().__init__(timeout=5 * 60, logEnviron=False, **kwargs)

    def run(self):
        self.commands = [
            util.ShellArg(command=['git', 'fetch', DEFAULT_REMOTE, '--prune'], logname='stdio'),
        ]

        project = self.getProperty('project', CANONICAL_GITHUB_PROJECT)
        remote = self.getProperty('remote', DEFAULT_REMOTE)
        if remote != DEFAULT_REMOTE:
            for command in [
                self.shell_command('git remote add {} {}{}.git || {}'.format(remote, GITHUB_URL, project, self.shell_exit_0())),
                ['git', 'remote', 'set-url', remote, '{}{}.git'.format(GITHUB_URL, project)],
                ['git', 'fetch', remote, '--prune'],
            ]:
                self.commands.append(util.ShellArg(command=command, logname='stdio', haltOnFailure=True))
            self.env = GitHub.credentials_env(self)

        return super().run()

    def hideStepIf(self, results, step):
        return results == SUCCESS


class ShowIdentifier(shell.ShellCommand):
    name = 'show-identifier'
    flunkOnFailure = False
    haltOnFailure = False

    def __init__(self, **kwargs):
        super().__init__(timeout=5 * 60, logEnviron=False, **kwargs)

    @defer.inlineCallbacks
    def run(self):
        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)

        revision = 'HEAD'
        # Note that these properties are delibrately in priority order.
        for property_ in ['ews_revision', 'got_revision']:
            candidate = self.getProperty(property_)
            if candidate:
                revision = candidate
                break

        # --json reports the commit timestamp as a Unix timestamp
        self.command = ['python3', 'Tools/Scripts/git-webkit', 'find', revision, '--json']
        rc = yield super().run()

        if rc != SUCCESS:
            return defer.returnValue(rc)

        try:
            commit = json.loads(self.log_observer.getStdout())
        except json.JSONDecodeError:
            commit = {}

        if commit_timestamp := commit.get('timestamp'):
            self.setProperty('commit_timestamp', commit_timestamp)

        if identifier := commit.get('identifier'):
            identifier = identifier.replace('master', DEFAULT_BRANCH)
            self.setProperty('identifier', identifier)
            if CheckOutSpecificRevision.doCheckOutSpecificRevision(self):
                step = self.getLastBuildStepByName(CheckOutSpecificRevision.name)
            else:
                step = self.getLastBuildStepByName(CheckOutSource.name)
            if not step:
                step = self
            step.addURL('Updated to {}'.format(identifier), self.url_for_identifier(identifier))
            self.descriptionDone = 'Identifier: {}'.format(identifier)
        else:
            self.descriptionDone = 'Failed to find identifier'

        defer.returnValue(rc)

    def getLastBuildStepByName(self, name):
        for step in reversed(self.build.executedSteps):
            if name in step.name:
                return step
        return None

    def url_for_identifier(self, identifier):
        return '{}{}'.format(COMMITS_INFO_URL, identifier)

    def getResultSummary(self):
        if self.results != SUCCESS:
            return {'step': 'Failed to find identifier'}
        return super().getResultSummary()

    def hideStepIf(self, results, step):
        return results == SUCCESS


class ShowWebKitVersion(shell.ShellCommand, ShellMixin):
    """The GTK and WPE port release, which is what results.webkit.org stores for those platforms.

    Its own step rather than part of ShowIdentifier: the version comes from the checkout, so a
    failure to resolve an identifier says nothing about whether it can be read, and neither
    failure should hide the other in a shared log.
    """
    name = 'show-webkit-version'
    flunkOnFailure = False
    haltOnFailure = False
    warnOnFailure = False
    SUPPORTED_PLATFORMS = ('gtk', 'wpe')

    def __init__(self, **kwargs):
        super().__init__(timeout=60, logEnviron=False, **kwargs)

    def doStepIf(self, step):
        return self.getProperty('platform', '') in self.SUPPORTED_PLATFORMS

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)

    @defer.inlineCallbacks
    def run(self):
        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)

        platform = self.getProperty('platform', '')
        self.command = ['grep', 'SET_PROJECT_VERSION', f'Source/cmake/Options{platform.upper()}.cmake']

        rc = yield super().run()
        if rc != SUCCESS:
            return defer.returnValue(rc)

        # GLibPort uploads the port release rather than the OS version, and drops the micro version.
        if match := re.search(r'SET_PROJECT_VERSION\((\d+)\s+(\d+)\s+(\d+)\)', self.log_observer.getStdout()):
            self.setProperty('webkit_version', f'{match.group(1)}.{match.group(2)}')
        return defer.returnValue(rc)

    def getResultSummary(self):
        version = self.getProperty('webkit_version', None)
        return {'step': f'WebKit version: {version}' if version else 'Failed to find WebKit version'}


class InstallHooks(steps.ShellSequence):
    name = 'install-hooks'
    flunkOnFailure = False
    haltOnFailure = False

    def __init__(self, **kwargs):
        super().__init__(timeout=30, logEnviron=False, **kwargs)

    def run(self):
        install_hooks_command = [
            'python3', 'Tools/Scripts/git-webkit',
            'install-hooks', 'pre-push',
            '--mode', 'no-radar',
        ]
        source = self.getProperty('github.head.repo.full_name', None)
        project = self.getProperty('project', None)

        if USE_GITHUB_PROJECTS_FOR_HOOKS:
            if project in GITHUB_PROJECTS and source:
                level = GITHUB_PROJECT_SECURITY_LEVELS.get(project, GITHUB_PROJECTS.index(project))
                install_hooks_command += ['--level', f'github.com:{source}={level}']
        else:
            install_hooks_command += ['--level', 'github.com:{}={}'.format(source, 2)]

        self.commands = []
        for command in [
            ['git', 'config', 'include.path', '../metadata/git_config_extension'],
            install_hooks_command,
        ]:
            self.commands.append(util.ShellArg(command=command, logname='stdio'))

        return super().run()

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': 'Installed hooks to checkout'}
        return {'step': 'Failed to install hooks to checkout'}


class CleanWorkingDirectory(shell.ShellCommand):
    name = 'clean-working-directory'
    description = ['clean-working-directory running']
    descriptionDone = ['Cleaned working directory']
    flunkOnFailure = True
    haltOnFailure = True
    command = ['python3', 'Tools/Scripts/clean-webkit']

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)

    def run(self):
        platform = self.getProperty('platform')
        if platform in ('gtk', 'wpe'):
            self.command = self.command + ['--keep-jhbuild-directory']
        return super().run()


class CleanDerivedSources(shell.ShellCommand):
    name = 'clean-derived-sources'
    description = ['clean-derived-sources running']
    descriptionDone = ['Cleaned derived sources directories']
    command = ['python3', 'Tools/Scripts/clean-webkit', '--derived-sources-only']

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)

    def run(self):
        return super().run()


class UpdateWorkingDirectory(steps.ShellSequence, ShellMixin):
    name = 'update-working-directory'
    description = ['update-working-directory running']
    flunkOnFailure = True
    haltOnFailure = True

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)

    def getResultSummary(self):
        if self.results != SUCCESS:
            return {'step': 'Failed to updated working directory'}
        else:
            return {'step': 'Updated working directory'}

    @defer.inlineCallbacks
    def run(self):
        remote = self.getProperty('remote', DEFAULT_REMOTE)
        base = self.getProperty('github.base.ref', DEFAULT_BRANCH)

        commands = [
            ['git', 'checkout', '--progress', 'remotes/{}/{}'.format(remote, base), '-f'],
            self.shell_command('git branch -D {} || {}'.format(base, self.shell_exit_0())),
            ['git', 'checkout', '--progress', '-B', base],
        ]
        if base != DEFAULT_BRANCH:
            commands.append(self.shell_command('git branch -D {} || {}'.format(DEFAULT_BRANCH, self.shell_exit_0())))
            commands.append(['git', 'branch', '--track', DEFAULT_BRANCH, f'remotes/{DEFAULT_REMOTE}/{DEFAULT_BRANCH}'])

        self.commands = []
        for command in commands:
            self.commands.append(util.ShellArg(command=command, logname='stdio', haltOnFailure=True))

        rc = yield super().run()
        if rc == FAILURE:
            self.build.buildFinished(['Git issue, retrying build'], RETRY)
        defer.returnValue(rc)


class CheckOutPullRequest(PerBuildStdioLogMixin, steps.ShellSequence, ShellMixin):
    name = 'checkout-pull-request'
    description = ['checking-out-pull-request']
    descriptionDone = ['Checked out pull request']
    haltOnFailure = True

    def __init__(self, **kwargs):
        super().__init__(timeout=10 * 60, logEnviron=False, **kwargs)
        self.verify_unlanded_commits_command = None
        self.summary = ''

    def doStepIf(self, step):
        return self.getProperty('github.number', False)

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)

    def getCommandList(self):
        remote, repo_name = self.getProperty('github.head.repo.full_name', DEFAULT_REMOTE).split('/', 1)
        if '-' in repo_name:
            remote = f"{remote}-{repo_name.split('-', 1)[-1]}"
        project = self.getProperty('github.head.repo.full_name', self.getProperty('project'))
        pr_branch = self.getProperty('github.head.ref', DEFAULT_BRANCH)
        base_ref = f"remotes/{self.getProperty('remote', DEFAULT_REMOTE)}/{self.getProperty('github.base.ref', DEFAULT_BRANCH)}"
        pr_commits = quote(f'HEAD..remotes/{remote}/{pr_branch}')
        cherry_pick = 'git cherry-pick --allow-empty "$commit"'
        stopped_mid_cherry_pick = 'git rev-parse -q --verify CHERRY_PICK_HEAD'
        nothing_left_to_commit = 'git diff-index --quiet HEAD --'
        skip_cherry_pick = 'git cherry-pick --abort'
        skip_if_already_landed = f'{{ {stopped_mid_cherry_pick} && {nothing_left_to_commit} && {skip_cherry_pick}; }}'
        cherry_pick_or_skip = f'{cherry_pick} || {skip_if_already_landed} || exit 1'
        self.verify_unlanded_commits_command = self.shell_command(f'test "$(git rev-parse HEAD)" != "$(git rev-parse {quote(base_ref)})"')

        return [
            ['git', 'config', 'credential.helper', '!echo_credentials() { sleep 1; echo "username=${GIT_USER}"; echo "password=${GIT_PASSWORD}"; }; echo_credentials'],
            self.shell_command(f'git remote add {remote} {GITHUB_URL}{project}.git || {self.shell_exit_0()}'),
            ['git', 'remote', 'set-url', remote, f'{GITHUB_URL}{project}.git'],
            ['git', 'fetch', remote, pr_branch],
            ['git', 'checkout', '--progress', '-B', pr_branch],
            self.shell_command(f'commits=$(git rev-list --reverse {pr_commits}) && for commit in $commits; do {cherry_pick_or_skip}; done'),
            self.verify_unlanded_commits_command,
        ]

    @defer.inlineCallbacks
    def run(self):
        self.commands = []
        for command in self.getCommandList():
            self.commands.append(util.ShellArg(command=command, logname='stdio', haltOnFailure=True))

        self.env = dict(
            GIT_COMMITTER_NAME='EWS',
            GIT_COMMITTER_EMAIL=FROM_EMAIL,
            **GitHub.credentials_env(self),
        )

        rc = yield super().run()
        if rc == FAILURE and self.last_command == self.verify_unlanded_commits_command:
            pr_number = self.getProperty('github.number')
            base = self.getProperty('github.base.ref', DEFAULT_BRANCH)
            self.summary = f'Changes in PR {pr_number} have already landed on {base}'
            if self.getProperty('buildername', '').lower() in QUEUES_WITH_PUSH_ACCESS:
                self.setProperty('build_finish_summary', self.summary)
                self.setProperty('comment_text', f'Changes in PR #{pr_number} have already landed on {base}, blocking PR #{pr_number}. Update the pull request to contain only unlanded changes or close it.')
                self.haltOnFailure = False
                self.build.addStepsAfterCurrentStep([LeaveComment(), BlockPullRequest()])
        defer.returnValue(rc)

    def getResultSummary(self):
        if self.results == SKIPPED:
            return {'step': 'No pull request to checkout'}
        if self.summary:
            return {'step': self.summary}
        if self.results != SUCCESS:
            return {'step': 'Failed to checkout and rebase branch from PR {}'.format(self.getProperty('github.number'))}
        return super().getResultSummary()


class ChangedFilesMixin(object):
    def _get_changed_files(self):
        sourcestamp = self.build.getSourceStamp(self.getProperty('codebase', ''))
        if sourcestamp and sourcestamp.changes:
            return '\n'.join(sourcestamp.changes[0].files).encode('utf-8')
        return None


class AnalyzeChange(buildstep.BuildStep, AddToLogMixin, ChangedFilesMixin):
    flunkOnFailure = True
    haltOnFailure = True

    def getResultSummary(self):
        if self.results in [FAILURE, SKIPPED]:
            return {'step': "Pull request doesn't have relevant changes"}
        if self.results == SUCCESS:
            return {'step': 'Pull request contains relevant changes'}
        return buildstep.BuildStep.getResultSummary(self)


class CheckChangeRelevance(AnalyzeChange):
    name = 'check-change-relevance'
    description = ['check-change-relevance running']
    descriptionDone = ['Change contains relevant changes']

    def __init__(self, relevance, **kwargs):
        self.relevance = relevance
        super().__init__(**kwargs)

    @defer.inlineCallbacks
    def run(self):
        changed_files = self._get_changed_files()
        if not changed_files:
            # This build doesn't have a change, it might be a force build.
            defer.returnValue(SUCCESS)

        if self.relevance.is_relevant(changed_files):
            yield self._addToLog('stdio', 'This pull request contains relevant changes.')
            defer.returnValue(SUCCESS)

        yield self._addToLog('stdio', 'This pull request does not have relevant changes.')
        self.build.results = SKIPPED
        self.build.buildFinished([f"Pull request {self.getProperty('github.number', '')} doesn't have relevant changes"], SKIPPED)
        defer.returnValue(FAILURE)


class DetermineChangeRelevance(AnalyzeChange):
    # Unlike CheckChangeRelevance, this never finishes the build: the merge queue still has to land the change.
    # It looks at the changed files rather than at how other queues reported, because a pull request labeled
    # skip-ews is also reported as skipped there, and the merge queue's build and tests are the safety net for it.
    name = 'determine-change-relevance'
    description = ['determine-change-relevance running']
    descriptionDone = ['Determined change relevance']
    flunkOnFailure = False
    haltOnFailure = False

    def __init__(self, relevance, **kwargs):
        self.relevance = relevance
        super().__init__(**kwargs)

    @defer.inlineCallbacks
    def run(self):
        changed_files = self._get_changed_files()
        if not changed_files or self.relevance.is_relevant(changed_files):
            # Without a list of files (a force build, or a repository that redacts them) we can't tell, so build.
            self.setProperty('build_relevant', True)
            yield self._addToLog('stdio', 'This pull request contains relevant changes.')
            defer.returnValue(SUCCESS)

        self.setProperty('build_relevant', False)
        yield self._addToLog('stdio', 'This pull request does not have relevant changes, it will not be built or tested.')
        defer.returnValue(SKIPPED)

    def getResultSummary(self):
        if self.results == SKIPPED:
            return {'step': 'Pull request has no relevant changes'}
        return super().getResultSummary()


class CheckEquivalentBuild(buildstep.BuildStep, AddToLogMixin):
    name = 'check-equivalent-build'
    description = ['check-equivalent-build running']
    descriptionDone = ['Checked for an equivalent build']
    flunkOnFailure = False
    haltOnFailure = False

    # Set by the GitHub hook when a push only changed commit messages or comments since equivalent_sha.
    MESSAGE_ONLY = 'message_only'
    COMMENT_ONLY = 'comment_only'
    CHANGE_DESCRIPTIONS = {MESSAGE_ONLY: 'the commit message', COMMENT_ONLY: 'comments'}
    # ews-app looks for this to explain the skip in status bubbles.
    ALREADY_PASSED = 'which already passed'
    # Skipping for an outdated hash, a closed pull request or a label depends on when the build ran, so
    # only these skips carry over.
    CARRIED_OVER_SKIPS = ("doesn't have relevant changes", ALREADY_PASSED)
    MAX_RESULT_AGE = 24 * 60 * 60
    BUILD_URL_RE = re.compile(r'#/builders/(?P<builderid>\d+)/builds/(?P<number>\d+)$')

    def __init__(self, change_kinds=(MESSAGE_ONLY, COMMENT_ONLY), **kwargs):
        self.change_kinds = change_kinds
        self.summary = ''
        super().__init__(**kwargs)

    def doStepIf(self, step):
        return bool(self.getProperty('equivalent_sha')) and self.getProperty('equivalent_change_kind') in self.change_kinds

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)

    def getResultSummary(self):
        if self.summary:
            return {'step': self.summary}
        return super().getResultSummary()

    def queues(self):
        # A build stands for its own queue and the queues of the testers it triggers.
        try:
            queues = [self.build.builder.config.description]
            for scheduler_name in self.getProperty('triggers') or []:
                for builder_name in self.master.scheduler_manager.namedServices[scheduler_name].builderNames:
                    queues.append(self.master.botmaster.builders[builder_name].config.description)
        except (AttributeError, KeyError, TypeError):
            return None
        return queues if all(queues) else None

    @defer.inlineCallbacks
    def statuses(self, sha):
        url = f'{EWS_URL}status/{sha}/'
        response = yield TwistedAdditions.request(url, logger=lambda content: self._addToLog('stdio', content))
        if not response or response.status_code != 200:
            yield self._addToLog('stdio', f"Failed to access {url} with status code {response.status_code if response else 'unknown'}\n")
            return defer.returnValue(None)
        try:
            statuses = response.json()
        except ValueError:
            yield self._addToLog('stdio', f'Unable to parse the response from {url}\n')
            return defer.returnValue(None)
        return defer.returnValue(statuses if isinstance(statuses, dict) else None)

    @defer.inlineCallbacks
    def passed(self, status):
        state = (status or {}).get('state')
        match = self.BUILD_URL_RE.search((status or {}).get('url') or '')
        timestamp = (status or {}).get('timestamp')
        if state not in (SUCCESS, SKIPPED) or not match:
            return defer.returnValue(False)
        if not isinstance(timestamp, (int, float)) or isinstance(timestamp, bool) or timestamp <= 0 or time.time() - timestamp > self.MAX_RESULT_AGE:
            return defer.returnValue(False)

        build = yield self.master.data.get(('builders', int(match.group('builderid')), 'builds', int(match.group('number'))))
        if not build or build.get('results') != state:
            return defer.returnValue(False)
        if state == SKIPPED and not any(reason in (build.get('state_string') or '') for reason in self.CARRIED_OVER_SKIPS):
            return defer.returnValue(False)

        # The same commit may have been tested against another base branch, either by another pull request or before this one was retargeted.
        properties = yield self.master.data.get(('builds', build.get('buildid'), 'properties'))
        return defer.returnValue(all(
            (properties or {}).get(name, [None])[0] == self.getProperty(name)
            for name in ('project', 'github.base.ref')
        ))

    @defer.inlineCallbacks
    def run(self):
        equivalent_sha = self.getProperty('equivalent_sha')
        short_sha = equivalent_sha[:HASH_LENGTH_TO_DISPLAY]

        queues = self.queues()
        if not queues:
            self.summary = 'Unable to determine the queues to check'
            return defer.returnValue(SUCCESS)

        statuses = yield self.statuses(equivalent_sha)
        if statuses is None:
            self.summary = f'Unable to retrieve results for {short_sha}'
            return defer.returnValue(SUCCESS)

        for queue in queues:
            passed = yield self.passed(statuses.get(queue))
            yield self._addToLog('stdio', f"{queue}: {'passed' if passed else 'not passed'} on {equivalent_sha}\n")
            if not passed:
                self.summary = f"{queue} hasn't passed on {short_sha}"
                return defer.returnValue(SUCCESS)

        self.summary = f"Only {self.CHANGE_DESCRIPTIONS[self.getProperty('equivalent_change_kind')]} changed since {short_sha}, {self.ALREADY_PASSED}"
        self.build.results = SKIPPED
        self.build.buildFinished([self.summary], SKIPPED)
        return defer.returnValue(SUCCESS)


class GetTestExpectationsBaseline(shell.ShellCommand, ShellMixin):
    name = 'get-test-expectations-baseline'
    logEnviron = False
    description = 'get-test-expectations-baseline running'
    descriptionDone = 'Found baseline expectations for layout tests'
    command = ['python3', 'Tools/Scripts/run-webkit-tests', '--print-expectations', WithProperties('--%(configuration)s')]

    @defer.inlineCallbacks
    def run(self):
        self.log_observer = logobserver.BufferLogObserver(wantStderr=True)
        self.addLogObserver('stdio', self.log_observer)

        platform = self.getProperty('platform')
        self.command += customBuildFlag(platform, self.getProperty('fullPlatform'))

        additionalArguments = self.getProperty('additionalArguments', '')
        if additionalArguments:
            self.command += additionalArguments

        self.command = self.shell_command(' '.join(self.command) + ' > base-expectations.txt')
        rc = yield super().run()

        log_text = log_text = self.log_observer.getStdout() + self.log_observer.getStderr()
        match = re.search(r'Found.*', log_text)
        if match:
            defer.returnValue(SUCCESS)
        defer.returnValue(rc)


class GetUpdatedTestExpectations(steps.ShellSequence, ShellMixin):
    name = 'get-updated-test-expectations'
    logEnviron = False
    description = 'get-updated-test-expectations running'
    descriptionDone = 'Found updated expectations for layout tests'

    @defer.inlineCallbacks
    def run(self):
        self.log_observer = logobserver.BufferLogObserver(wantStderr=True)
        self.addLogObserver('stdio', self.log_observer)

        configuration_flag = [f"--{self.getProperty('configuration')}"] if self.getProperty('configuration') else []
        platform_flag = customBuildFlag(self.getProperty('platform'), self.getProperty('fullPlatform'))
        run_webkit_command = ['python3', 'Tools/Scripts/run-webkit-tests', '--print-expectations'] + configuration_flag + platform_flag

        additionalArguments = self.getProperty('additionalArguments', '')
        if additionalArguments:
            run_webkit_command += additionalArguments

        run_webkit_command = ' '.join(run_webkit_command) + ' > new-expectations.txt'

        self.commands = []
        for command in [
            self.shell_command(run_webkit_command),
            self.shell_command("perl -p -i -e 's/\\].*/\\]/' base-expectations.txt"),
            self.shell_command("perl -p -i -e 's/\\].*/\\]/' new-expectations.txt"),
        ]:
            self.commands.append(util.ShellArg(command=command, logname='stdio'))

        rc = yield super().run()

        log_text = log_text = self.log_observer.getStdout() + self.log_observer.getStderr()
        match = re.search(r'Found.*', log_text)
        if match:
            defer.returnValue(SUCCESS)
        defer.returnValue(rc)


class FindModifiedLayoutTests(shell.ShellCommand, AnalyzeChange):
    name = 'find-modified-layout-tests'
    description = 'find-modified-layout tests running'
    descriptionDone = 'Found modified layout tests'
    # Matches supported_test_extensions and is_test_file() in
    # Tools/Scripts/webkitpy/layout_tests/controllers/layout_test_finder.py.
    TEST_EXTENSIONS = ('html', 'shtml', 'xhtml', 'xht', 'htm', 'svg', 'xml', 'mht', 'php', 'pl', 'py')
    RE_CHANGED_FILE = re.compile(br'^\+\+\+ (?P<path>LayoutTests/.+)$')
    EXPECTED_FILE_SUFFIX = '-expected.txt'
    # Expectation lines look like "path/to/test.html  ['PASS']", with a variant after the extension if any.
    RE_TEST_IN_EXPECTATIONS = re.compile(r'^\+(?P<test_name>.+?\.(?:{}))(?=[?#\s]|$)'.format('|'.join(TEST_EXTENSIONS)), re.MULTILINE)
    DIRECTORIES_TO_IGNORE = ['reference', 'reftest', 'resources', 'support', 'script-tests', 'tools']
    PREFIXES_TO_IGNORE = ('ref-', 'notref-')
    SUFFIXES_TO_IGNORE = ('-expected', '-expected-mismatch', '-ref', '-notref')
    IGNORED_BASENAMES = ('boot.xml', 'root.xml')
    IMPORTED_W3C_PREFIX = 'LayoutTests/imported/w3c/'
    # Web platform tests written in JavaScript run through the HTML files checked in beside them.
    # A window or worker test maps to its one wrapper, and an any test (which can have several)
    # to a glob that FILTER_TESTS_TO_RUN_SCRIPT expands against new-expectations.txt (or that
    # run-webkit-tests resolves in the checkout if new-expectations.txt cannot be read).
    # Outside the web platform tests, such as the WebGPU conformance tests, these names are worker scripts.
    WPT_DIRECTORIES = ('LayoutTests/imported/w3c/web-platform-tests/', 'LayoutTests/http/wpt/')
    WPT_JS_TESTS = (('.any.js', '.any.*html'), ('.window.js', '.window.html'), ('.worker.js', '.worker.html'))
    MAX_MODIFIED_TESTS = 100
    LAYOUT_TESTS_PREFIX = 'LayoutTests/'
    EXPECTATIONS_FILE = 'new-expectations.txt'
    # Keep each stdin payload well below Twisted PB's 640 KB message limit.
    MAX_STDIN_BYTES = 256 * 1024
    # Reads candidate test paths or globs (one per line, relative to LayoutTests/) from stdin and
    # prints the concrete tests that appear under a "Tests to run" section of new-expectations.txt.
    # A candidate ending in -expected.txt selects the tests whose baseline it is, named as in
    # webkitpy's Port (test_name_and_variant, sanitized_variant).
    # Exits non-zero if the file is missing or has no "Tests to run" section, so the caller can fall back.
    FILTER_TESTS_TO_RUN_SCRIPT = '\n'.join([
        'import fnmatch, os, re, sys',
        'candidates = [line.strip() for line in sys.stdin if line.strip()]',
        'baselines = {c[:-len("-expected.txt")] for c in candidates if c.endswith("-expected.txt")}',
        'exact = {c for c in candidates if "*" not in c}',
        'globs_by_dir = {}',
        'other_globs = []',
        'for c in candidates:',
        '    if "*" in c:',
        '        dirname = c.rpartition("/")[0]',
        '        if "*" in dirname:',
        '            other_globs.append(c)',
        '        else:',
        '            globs_by_dir.setdefault(dirname, []).append(c)',
        'def baseline_root(test):',
        '    name, separator, variant = test.partition("?" if "?" in test else "#")',
        '    root = os.path.splitext(name)[0]',
        '    return root + "_" + re.sub(r"[|* <>:/%]", "_", variant) if separator else root',
        'in_tests_to_run = False',
        'saw_tests_to_run = False',
        'matched = set()',
        'try:',
        '    with open(sys.argv[1], encoding="utf-8", errors="replace") as expectations:',
        '        for line in expectations:',
        '            stripped = line.strip()',
        '            if not stripped:',
        '                continue',
        '            if stripped.startswith(("Tests to run (", "Tests to run for ")) and stripped.endswith(")"):',
        '                in_tests_to_run = True',
        '                saw_tests_to_run = True',
        '            elif stripped.startswith("Tests to skip (") and stripped.endswith(")"):',
        '                in_tests_to_run = False',
        '            elif in_tests_to_run:',
        '                full_name = stripped.split()[0]',
        '                test = full_name.split("?", 1)[0].split("#", 1)[0]',
        '                if test in exact or any(fnmatch.fnmatchcase(test, p) for p in globs_by_dir.get(test.rpartition("/")[0], ())) or (other_globs and any(fnmatch.fnmatchcase(test, p) for p in other_globs)) or (baselines and baseline_root(full_name) in baselines):',
        '                    matched.add(test)',
        'except OSError:',
        '    sys.exit(2)',
        'if not saw_tests_to_run:',
        '    sys.exit(2)',
        'for test in sorted(matched):',
        '    print(test)',
    ])

    def __init__(self, skipBuildIfNoResult=True):
        self.skipBuildIfNoResult = skipBuildIfNoResult
        self.no_modified_tests = False
        self.command = ['bash', '-c', f'diff -u -w base-expectations.txt new-expectations.txt | grep "^+[^+]" | grep -v "\\[.SKIP.\\]" | head -n {self.MAX_MODIFIED_TESTS * 10} || true']
        super().__init__(logEnviron=False)

    @classmethod
    def _strip_layout_tests_prefix(cls, test):
        return test[len(cls.LAYOUT_TESTS_PREFIX):] if test.startswith(cls.LAYOUT_TESTS_PREFIX) else test

    @staticmethod
    def _candidate_matched(candidate, runnable_tests):
        if '*' in candidate:
            return any(layout_test_matches_pattern(test, candidate) for test in runnable_tests)
        return candidate in runnable_tests

    @classmethod
    def _chunk_lines(cls, lines, max_bytes=None):
        if max_bytes is None:
            max_bytes = cls.MAX_STDIN_BYTES
        chunk = []
        chunk_bytes = 0
        for line in lines:
            line_bytes = len(line.encode('utf-8')) + 1
            if chunk and chunk_bytes + line_bytes > max_bytes:
                yield '\n'.join(chunk) + '\n'
                chunk = []
                chunk_bytes = 0
            chunk.append(line)
            chunk_bytes += line_bytes
        if chunk:
            yield '\n'.join(chunk) + '\n'

    @defer.inlineCallbacks
    def _filter_tests_in_expectations(self, tests):
        """
        Returns the concrete tests (each a LayoutTests/... path) matching `tests` (which may include
        globs) that appear under a "Tests to run" section of new-expectations.txt on the worker, or
        None if the file cannot be used.
        """
        relative_paths = sorted({self._strip_layout_tests_prefix(test) for test in tests})
        matched = set()
        for stdin_chunk in self._chunk_lines(relative_paths):
            command = yield self.makeRemoteShellCommand(
                command=['python3', '-c', self.FILTER_TESTS_TO_RUN_SCRIPT, self.EXPECTATIONS_FILE],
                collectStdout=True,
                initialStdin=stdin_chunk,
            )
            yield self.runCommand(command)
            if command.results() != SUCCESS:
                defer.returnValue(None)
            matched.update(line.strip() for line in command.stdout.splitlines() if line.strip())
        defer.returnValue([f'{self.LAYOUT_TESTS_PREFIX}{test}' for test in sorted(matched)])

    @defer.inlineCallbacks
    def run(self):
        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)
        rc = yield super().run()
        modified_tests = set()
        log_text = self.log_observer.getStdout()
        match = self.RE_TEST_IN_EXPECTATIONS.findall(log_text)
        yield self._addToLog('stdio', '\nLooking for test expectation changes...\n')
        for test in match:
            yield self._addToLog('stdio', f'    LayoutTests/{test}\n')
            modified_tests.add(f'LayoutTests/{test}')
        modified_tests = list(modified_tests)

        changed_files = self._get_changed_files()
        if not changed_files:
            yield self._addToLog('stdio', 'Unable to access the PR content.\n')
            self.results = WARNINGS
            if self.skipBuildIfNoResult:
                self.build.buildFinished([f"Pull request {self.getProperty('github.number', '')} could not be accessed"], WARNINGS)
            return defer.returnValue(self.results)

        yield self._addToLog('stdio', '\nLooking for layout test changes...\n')
        tests_from_changed_files = self.find_test_names_from_changed_files(changed_files)
        expected_files = self.find_expected_files_from_changed_files(changed_files)
        if tests_from_changed_files or expected_files:
            # Changed files can include tests that this queue excludes (e.g. WPT on a non-WPT queue) or
            # skips. GetUpdatedTestExpectations already ran run-webkit-tests --print-expectations with
            # this queue's additionalArguments, so keep only tests it listed under "Tests to run".
            # An -expected.txt doesn't say its test's extension or variant, so the filter finds its tests.
            runnable_tests = yield self._filter_tests_in_expectations(tests_from_changed_files + expected_files)
            if runnable_tests is None:
                yield self._addToLog('stdio', f'\nCould not read runnable tests from {self.EXPECTATIONS_FILE}; keeping all modified layout tests.\n')
            else:
                runnable_set = set(runnable_tests)
                tests_not_run = [test for test in tests_from_changed_files if not self._candidate_matched(test, runnable_set)]
                if tests_not_run:
                    yield self._addToLog('stdio', '\nIgnoring {} modified layout test(s) that this queue does not run: {}\n'.format(len(tests_not_run), tests_not_run[:self.MAX_MODIFIED_TESTS]))
                tests_from_expected_files = [test for test in runnable_tests if not any(layout_test_matches_pattern(test, changed) for changed in tests_from_changed_files)]
                if tests_from_expected_files:
                    yield self._addToLog('stdio', f'\nTests for changed {self.EXPECTED_FILE_SUFFIX} files: {tests_from_expected_files[:self.MAX_MODIFIED_TESTS]}\n')
                tests_from_changed_files = runnable_tests

        for test in tests_from_changed_files:
            if test not in modified_tests:
                modified_tests.append(test)

        if modified_tests:
            total_tests = len(modified_tests)
            if total_tests > self.MAX_MODIFIED_TESTS:
                yield self._addToLog('stdio', f'\nFound {total_tests} modified layout tests, limiting to first {self.MAX_MODIFIED_TESTS}\n')
                modified_tests = modified_tests[:self.MAX_MODIFIED_TESTS]
            yield self._addToLog('stdio', '\nThis change modifies following tests: {}\n'.format(modified_tests))
            self.setProperty('modified_tests', modified_tests)
            self.results = SUCCESS
        else:
            yield self._addToLog('stdio', 'This change does not modify any layout tests\n')
            if not self.skipBuildIfNoResult:
                self.results = SUCCESS
                self.no_modified_tests = True
                return defer.returnValue(self.results)
            self.results = SKIPPED
            self.build.results = SKIPPED
            self.build.buildFinished([f"Pull request {self.getProperty('github.number', '')} doesn't have relevant changes"], SKIPPED)
        return defer.returnValue(self.results)

    def find_expected_files_from_changed_files(self, changed_files):
        expected_files = set()
        for line in changed_files.splitlines():
            match = self.RE_CHANGED_FILE.search(line)
            path = match.group('path').decode('utf-8', errors='replace') if match else ''
            if path.endswith(self.EXPECTED_FILE_SUFFIX):
                # The test may be under platform/<name>/ or in the shared directory.
                expected_files |= {path, re.sub(r'^LayoutTests/platform/[^/]+/', 'LayoutTests/', path)}
        return sorted(expected_files)

    def find_test_names_from_changed_files(self, changed_files):
        tests = set()
        for line in changed_files.splitlines():
            match = self.RE_CHANGED_FILE.search(line)
            if not match:
                continue
            test_name = self.test_name_for_path(match.group('path').decode('utf-8'))
            if test_name:
                tests.add(test_name)
        return list(tests)

    def test_name_for_path(self, path):
        """What run-webkit-tests is to run when this file changes, if anything."""
        if any(directory in path.split('/') for directory in self.DIRECTORIES_TO_IGNORE):
            return None
        if path.startswith(self.WPT_DIRECTORIES):
            for source_suffix, test_suffix in self.WPT_JS_TESTS:
                if path.endswith(source_suffix):
                    return path[:-len(source_suffix)] + test_suffix
        basename = path.rpartition('/')[2]
        if basename in self.IGNORED_BASENAMES or basename.endswith('_wsh.py'):
            return None
        if path.startswith(self.IMPORTED_W3C_PREFIX) and basename.endswith('.py'):
            return None
        stem, _, extension = path.rpartition('.')
        if extension in self.TEST_EXTENSIONS and not stem.endswith(self.SUFFIXES_TO_IGNORE) and not basename.startswith(self.PREFIXES_TO_IGNORE):
            return path
        return None

    def getResultSummary(self):
        if self.results == WARNINGS:
            return {'step': 'Pull request could not be accessed'}
        if self.no_modified_tests:
            return {'step': 'Pull request does not modify any layout tests'}
        return super().getResultSummary()


class BugzillaMixin(AddToLogMixin):
    def get_bugzilla_api_key(self):
        password = load_password('BUGZILLA_API_KEY', default='')
        if not password:
            print('Error in reading Bugzilla api key')
        return password

    @defer.inlineCallbacks
    def close_bug(self, bug_id):
        try:
            response = yield TwistedAdditions.request(
                f'{BUG_SERVER_URL}rest/bug/{bug_id}', type=b'PUT',
                json={'status': 'RESOLVED', 'resolution': 'FIXED', 'Bugzilla_api_key': self.get_bugzilla_api_key()},
                logger=lambda content: self._addToLog('stdio', content),
            )
            if response.status_code not in [200, 201]:
                yield self._addToLog('stdio', f'Unable to close bug {bug_id}. Unexpected response code from bugzilla: {response.status_code}\n')
                defer.returnValue(FAILURE)
                return
            defer.returnValue(SUCCESS)
        except Exception as e:
            yield self._addToLog('stdio', f'Error in closing bug {bug_id}\n    {e}\n')
            defer.returnValue(FAILURE)

    @defer.inlineCallbacks
    def comment_on_bug(self, bug_id, comment_text):
        bug_comment_url = f'{BUG_SERVER_URL}rest/bug/{bug_id}/comment'
        if not comment_text:
            defer.returnValue(FAILURE)
            return
        try:
            response = yield TwistedAdditions.request(
                bug_comment_url, type=b'POST',
                json={'comment': comment_text, 'Bugzilla_api_key': self.get_bugzilla_api_key()},
                logger=lambda content: self._addToLog('stdio', content),
            )
            if response.status_code not in [200, 201]:
                yield self._addToLog('stdio', f'Unable to comment on bug {bug_id}. Unexpected response code from bugzilla: {response.status_code}')
                defer.returnValue(FAILURE)
                return
            defer.returnValue(SUCCESS)
        except Exception as e:
            yield self._addToLog('stdio', f'Error in commenting on bug {bug_id}\n    {e}\n')
            defer.returnValue(FAILURE)


class ValidateChange(buildstep.BuildStep, AddToLogMixin, GitHubMixin):
    name = 'validate-change'
    description = ['validate-change running']
    descriptionDone = ['Validated change']
    flunkOnFailure = True
    haltOnFailure = True

    def __init__(
        self,
        verifyObsolete=True,
        verifyPRClosed=True,
        addURLs=True,
        verifyMergeQueue=False,
        verifyNoDraftForMergeQueue=False,
        enableSkipEWSLabel=True,
        branches=None,
        excluded_branches=None,
        excludeFeatureBranches=None,
    ):
        self.verifyObsolete = verifyObsolete
        self.verifyPRClosed = verifyPRClosed
        self.verifyMergeQueue = verifyMergeQueue
        self.verifyNoDraftForMergeQueue = verifyNoDraftForMergeQueue
        self.enableSkipEWSLabel = enableSkipEWSLabel
        self.excludeFeatureBranches = excludeFeatureBranches
        self.addURLs = addURLs

        branches = branches or [r'.+']
        self.branches = [re.compile(branch) if isinstance(branch, str) else branch for branch in branches]

        excluded_branches = excluded_branches or []
        self.excluded_branches = [re.compile(branch) if isinstance(branch, str) else branch for branch in excluded_branches]

        super().__init__()

    def getResultSummary(self):
        if self.results == FAILURE:
            return {'step': self.descriptionDone}
        return super().getResultSummary()

    def doStepIf(self, step):
        return not self.getProperty('skip_validation', False)

    @defer.inlineCallbacks
    def skip_build(self, reason):
        yield self._addToLog('stdio', reason)
        self.build.results = SKIPPED
        self.descriptionDone = reason
        self.build.buildFinished([reason], SKIPPED)
        defer.returnValue(FAILURE)

    @defer.inlineCallbacks
    def fail_build(self, reason):
        yield self._addToLog('stdio', reason)
        self.build.results = FAILURE
        self.descriptionDone = reason
        self.build.buildFinished([reason], FAILURE)
        defer.returnValue(FAILURE)

    @defer.inlineCallbacks
    def run(self):
        pr_number = self.getProperty('github.number', self.getProperty('pr_number', ''))
        branch = self.getProperty('github.base.ref', DEFAULT_BRANCH)

        if any(candidate.match(branch) for candidate in self.excluded_branches):
            rc = yield self.skip_build(f"Skipping as PR {pr_number} targets '{branch}' branch")
            return defer.returnValue(rc)

        excludeFeatureBranches = self.excludeFeatureBranches
        if excludeFeatureBranches is None:
            excludeFeatureBranches = self.getProperty('exclude_feature_branches', True)
        else:
            self.setProperty('exclude_feature_branches', excludeFeatureBranches, 'ValidateChange')

        if excludeFeatureBranches and is_feature_branch(branch):
            rc = yield self.skip_build(f"Skipping as PR {pr_number} targets the '{branch}' feature branch")
            return defer.returnValue(rc)

        if not any(candidate.match(branch) for candidate in self.branches):
            rc = yield self.skip_build(f"Changes to '{branch}' are not tested")
            return defer.returnValue(rc)

        if not pr_number:
            yield self._addToLog('stdio', 'No pr_number found. Unable to proceed without one.\n')
            self.descriptionDone = 'No change found'
            defer.returnValue(FAILURE)
            return

        status = yield self.validate_github(pr_number)
        if status != SUCCESS:
            defer.returnValue(status)
            return

        if self.verifyObsolete:
            yield self._addToLog('stdio', 'Change is not obsolete.\n')
        if self.verifyNoDraftForMergeQueue and pr_number:
            yield self._addToLog('stdio', 'Change is not a draft.\n')
        if self.verifyMergeQueue and pr_number:
            yield self._addToLog('stdio', 'Change is in merge queue.\n')
        if self.enableSkipEWSLabel and pr_number:
            yield self._addToLog('stdio', f'PR does not have {GitHub.SKIP_EWS_LABEL} label.\n')
        defer.returnValue(SUCCESS)

    @defer.inlineCallbacks
    def validate_github(self, pr_number):
        if not pr_number:
            return defer.returnValue(FAILURE)

        repository_url = self.getProperty('repository', '')
        pr_json = yield self.get_pr_json(pr_number, repository_url, retry=3)

        if pr_json:
            # Manually triggered from "Try build" button, manually populate data
            if not self.getProperty('github.number', ''):
                self.setProperty('github.base.ref', pr_json['base']['ref'])
                self.setProperty('github.head.ref', pr_json['head']['ref'])
                self.setProperty('github.head.repo.full_name', pr_json['head']['repo']['full_name'])
                self.setProperty('github.head.sha', pr_json['head']['sha'])
                self.setProperty('github.head.user.login', pr_json['head']['user']['login'])
                self.setProperty('github.number', pr_json['number'])
                self.setProperty('github.title', pr_json['title'])
                self.setProperty('owners', [pr_json['head']['user']['login']])
                yield ConfigureBuild.add_pr_details(self)

            # Only track actionable labels, since bug category labels may reveal information about security bugs
            self.setProperty('github_labels', [
                data.get('name')
                for data in pr_json.get('labels', [])
                if data.get('name') in GitHub.LABELS
            ])

        pr_closed = yield self._is_pr_closed(pr_json) if self.verifyPRClosed else 0
        if pr_closed == 1:
            rc = yield self.skip_build('Pull request {} is already closed'.format(pr_number))
            return defer.returnValue(rc)

        obsolete = yield self._is_hash_outdated(pr_json) if self.verifyObsolete else 0
        if obsolete == 1:
            rc = yield self.skip_build('Hash {} on PR {} is outdated'.format(self.getProperty('github.head.sha', '?')[:HASH_LENGTH_TO_DISPLAY], pr_number))
            return defer.returnValue(rc)

        blocked = self._is_pr_blocked(pr_json) if self.verifyMergeQueue else 0
        if blocked == 1:
            rc = yield self.skip_build(f"PR {pr_number} has been marked as '{GitHub.BLOCKED_LABEL}'")
            return defer.returnValue(rc)

        skip_ews = self._does_pr_has_skip_label(pr_json) if self.enableSkipEWSLabel else 0
        if skip_ews == 1:
            rc = yield self.skip_build(f'Skipping as PR {pr_number} has {GitHub.SKIP_EWS_LABEL} label')
            return defer.returnValue(rc)

        if self.verifyMergeQueue:
            if not pr_json:
                yield self.send_email_for_github_failure()
                rc = yield self.skip_build('Infrastructure issue: unable to check PR status, please contact an admin')
                return defer.returnValue(rc)
            merge_queue = self._is_pr_in_merge_queue(pr_json)
            if merge_queue == 0:
                rc = yield self.skip_build("PR {} does not have a merge queue label".format(pr_number))
                return defer.returnValue(rc)

        draft = self._is_pr_draft(pr_json) if self.verifyNoDraftForMergeQueue else 0
        if draft == 1:
            rc = yield self.fail_build("PR {} is a draft pull request".format(pr_number))
            return defer.returnValue(rc)

        if -1 in (obsolete, pr_closed, blocked, draft):
            return defer.returnValue(WARNINGS)

        return defer.returnValue(SUCCESS)

    @defer.inlineCallbacks
    def send_email_for_github_failure(self):
        try:
            pr_number = self.getProperty('github.number', '')
            sha = self.getProperty('github.head.sha', '')[:HASH_LENGTH_TO_DISPLAY]

            change_string = 'Hash {}'.format(sha)
            change_author, errors = yield GitHub.email_for_owners(self.getProperty('owners', []))
            for error in errors:
                yield self._addToLog('stdio', error)

            if not change_author:
                yield self._addToLog('stderr', 'Unable to determine email address for {} from metadata/contributors.json. Skipping sending email.'.format(self.getProperty('owners', [])))
                return defer.returnValue(None)

            builder_name = self.getProperty('buildername', '')
            title = self.getProperty('github.title', '')
            worker_name = self.getProperty('workername', '')
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)

            email_subject = f'Infrastructure failure on {builder_name} for PR #{pr_number}: {title}'
            email_text = f'EWS has encountered infrastructure failure on {builder_name}'
            repository = self.getProperty('repository')
            email_text += ' while testing <a href="{}">{}</a>'.format(GitHub.commit_url(sha, repository), change_string)
            email_text += ' for <a href="{}">PR #{}: {}</a>.'.format(GitHub.pr_url(pr_number, repository), pr_number, title)
            email_text += '\n\nFull details are available at: {}\n\nChange author: {}'.format(build_url, change_author)
            email_text += '\n\nPlease contact one of the WebKit administrators on Slack or email admin@webkit.org to fix the issue.'
            yield self._addToLog('stdio', 'Sending email notification to {}.\nPlease contact an admin to fix the issue.\n'.format(change_author))
            send_email_to_change_author(change_author, email_subject, email_text, self.getProperty('github.head.sha', ''))
        except Exception as e:
            yield self._addToLog('stdio', f'Error in sending email for github failure: {e}')
        return defer.returnValue(None)


class ValidateUserForQueue(buildstep.BuildStep, AddToLogMixin):
    name = 'validate-user-for-queue'
    description = ['validate-user-for-queue running']
    descriptionDone = ['Validated user for queue']

    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.contributors = {}

    def getResultSummary(self):
        if self.results == [FAILURE, SKIPPED]:
            return {'step': self.descriptionDone}
        return buildstep.BuildStep.getResultSummary(self)

    def is_committer(self, email):
        contributor = self.contributors.get(email.lower())
        return contributor and contributor['status'] in ['reviewer', 'committer']

    @defer.inlineCallbacks
    def run(self):
        self.contributors, errors = yield Contributors.load(use_network=SHOULD_LOAD_CONTRIBUTORS_FROM_NETWORK)
        for error in errors:
            yield self._addToLog('stdio', error)

        if not self.contributors:
            self.descriptionDone = 'Failed to get contributors information'
            self.build.buildFinished(['Failed to get contributors information'], FAILURE)
            defer.returnValue(FAILURE)
            return

        pr_number = self.getProperty('github.number', '')
        committer = (self.getProperty('owners', []) or [''])[0]

        if not self.is_committer(committer):
            yield self._addToLog('stdio', f'{committer} does not have committer status.\n')
            self.descriptionDone = f'Skipping queue, as {committer} lacks committer status'
            self.build.results = SKIPPED
            self.build.buildFinished([f'Skipping queue, as {committer} lacks committer status'], SKIPPED)
            defer.returnValue(FAILURE)
            return

        yield self._addToLog('stdio', f'{committer} has committer status.\n')
        defer.returnValue(SUCCESS)


class ValidateCommitterAndReviewer(buildstep.BuildStep, GitHubMixin, AddToLogMixin):
    name = 'validate-committer-and-reviewer'
    descriptionDone = ['Validated committer and reviewer']
    VALIDATORS_FOR = {
        # Allow Ops folks to manually approve to bypass bots
        'apple': ['webkit-bug-bridge', 'rjepstein', 'JonWBedard', 'ryanhaddad', 'mogey', 'ik128484'],
    }

    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.contributors = {}

    def getResultSummary(self):
        if self.results == FAILURE:
            return {'step': self.descriptionDone}
        return buildstep.BuildStep.getResultSummary(self)

    def fail_build_due_to_invalid_status(self, email_or_username, status):
        pr_number = self.getProperty('github.number', '')

        reason = f'{email_or_username} does not have {status} permissions'
        comment = f'@{email_or_username} does not have {status} permissions according to {Contributors.url}.'
        if pr_number:
            comment += f'\n\nIf you do have {status} permissions, please ensure that your GitHub username is added to contributors.json.'
            comment += f'\n\nRejecting {self.getProperty("github.head.sha", f"#{pr_number}")} from merge queue.'
        return self.fail_build(reason, comment)

    def fail_build_due_to_no_validators(self, validators):
        pr_number = self.getProperty('github.number', '')
        remote = self.getProperty('remote', DEFAULT_REMOTE)

        user_prefix = "@"
        if len(validators) == 1:
            validator_list = f'{user_prefix}{validators[0]}'
        else:
            validator_list = f'{", ".join(f"{user_prefix}{v}" for v in validators[:-1])} or {user_prefix}{validators[-1]}'
        reason = f"Landing changes on '{remote}' remote requires validation from {validator_list}"
        comment = reason
        if pr_number:
            comment += f'\n\nRejecting {self.getProperty("github.head.sha", f"#{pr_number}")} from merge queue.'

        return self.fail_build(reason, comment)

    @defer.inlineCallbacks
    def fail_build(self, reason, comment):
        yield self._addToLog('stdio', reason)
        self.setProperty('build_finish_summary', reason)
        if self.getProperty('buildername', '') == 'Safe-Merge-Queue':
            build_url = f'{self.master.config.buildbotURL}#/builders/{self.build._builderid}/builds/{self.build.number}'
            url = '[#{}]({})'.format(self.getProperty("buildnumber", ""), build_url)
            comment += f'\n\nSafe-Merge-Queue: Build {url}.'
            self.build.addStepsAfterCurrentStep([LeaveComment(), CheckStatusOfPR(pr_number=self.getProperty('github.number'))])
        else:
            self.build.addStepsAfterCurrentStep([LeaveComment(), BlockPullRequest()])
        self.setProperty('comment_text', comment)
        self.descriptionDone = reason
        defer.returnValue(FAILURE)

    def is_reviewer(self, email):
        contributor = self.contributors.get(email.lower())
        return contributor and contributor['status'] == 'reviewer'

    def is_committer(self, email):
        if email == 'webkit-integration':
            return True
        contributor = self.contributors.get(email.lower())
        return contributor and contributor['status'] in ['reviewer', 'committer']

    def full_name_from_email(self, email):
        contributor = self.contributors.get(email.lower())
        if not contributor:
            return ''
        return contributor.get('name')

    @defer.inlineCallbacks
    def run(self):
        self.contributors, errors = yield Contributors.load(use_network=SHOULD_LOAD_CONTRIBUTORS_FROM_NETWORK)
        for error in errors:
            yield self._addToLog('stdio', error)

        if not self.contributors:
            self.descriptionDone = 'Failed to get contributors information'
            self.build.buildFinished(['Failed to get contributors information'], FAILURE)
            defer.returnValue(FAILURE)
            return

        pr_number = self.getProperty('github.number', '')
        builder_name = self.getProperty('buildername', '')

        committer = (self.getProperty('owners', []) or [''])[0]

        if not self.is_committer(committer):
            if builder_name == 'Safe-Merge-Queue':
                failed_status_check = self.getProperty('failed_status_check', [])
                failed_status_check.append(pr_number)
                self.setProperty('failed_status_check', failed_status_check)
            rc = yield self.fail_build_due_to_invalid_status(committer, 'committer')
            defer.returnValue(rc)
            return
        yield self._addToLog('stdio', f'{committer} is a valid committer.\n')

        if builder_name == 'Safe-Merge-Queue':
            self.build.addStepsAfterCurrentStep([CheckStatusOfPR(pr_number=self.getProperty('github.number'))])
            return defer.returnValue(SUCCESS)

        reviewers = yield self.get_reviewers(pr_number, self.getProperty('repository', ''))

        remote = self.getProperty('remote', DEFAULT_REMOTE)
        lower_case_reviewers = [reviewer.lower() for reviewer in reviewers]
        validators = [validator.lower() for validator in self.VALIDATORS_FOR.get(remote, [])]
        if validators and not any([validator in lower_case_reviewers for validator in validators]):
            rc = yield self.fail_build_due_to_no_validators(self.VALIDATORS_FOR.get(remote, []))
            defer.returnValue(rc)
            return

        # Validators are a special case, not all validators are WebKit reviewers. If we have a reviewer that
        # is a validator but NOT a WebKit reviewer, remove them
        def filter_out_non_reviewer_validators(candidate):
            if candidate.lower() not in validators:
                return True
            return self.is_reviewer(candidate)
        reviewers = list(filter(filter_out_non_reviewer_validators, reviewers))

        valid_reviewers = set()
        invalid_reviewers = set()
        for reviewer in reviewers:
            if not self.is_reviewer(reviewer):
                invalid_reviewers.add(reviewer)
                yield self._addToLog('stdio', f'{reviewer} is not a valid reviewer, ignoring their review.\n')
            else:
                valid_reviewers.add(reviewer)
                yield self._addToLog('stdio', f'{reviewer} is a valid reviewer.\n')

        self.setProperty('valid_reviewers', [self.full_name_from_email(reviewer) for reviewer in valid_reviewers])
        self.setProperty('invalid_reviewers', [self.full_name_from_email(reviewer) for reviewer in invalid_reviewers])

        if not valid_reviewers:
            # Change has not been reviewed in bug tracker. This is acceptable, since the ChangeLog might have 'Reviewed by' in it.
            yield self._addToLog('stdio', f'Valid reviewer not found. Commit message will be checked for reviewer name in later steps\n')
            self.descriptionDone = 'Validated committer, valid reviewer not found'
            defer.returnValue(SUCCESS)
            return

        defer.returnValue(SUCCESS)


class DetermineLabelOwner(buildstep.BuildStep, GitHubMixin, AddToLogMixin):
    name = 'determine-label-owner'
    flunkOnFailure = True
    haltOnFailure = True

    @defer.inlineCallbacks
    def run(self):
        builder_name = self.getProperty('buildername', '')
        pr_number = self.getProperty('github.number', '')
        if builder_name == 'Safe-Merge-Queue':
            # Get PR and set up properties from safe-merge-queue.
            list_of_prs = self.getProperty('list_of_prs', [])
            pr_number = list_of_prs.pop()
            all_pr_data = self.getProperty('all_pr_data', [])
            pr_data = [i for i in all_pr_data if i['node']['number'] == pr_number][0]
            pr_title = pr_data['node']['title']
            commit_hash = pr_data['node']['commits']['nodes'][0]['commit']['commitUrl'][40:]
            self.setProperty('github.number', pr_number)
            self.setProperty('list_of_prs', list_of_prs)
            self.setProperty('github.title', pr_title)
            self.setProperty('github.head.sha', commit_hash)
            self.setProperty('github.base.ref', pr_data['node']['baseRefName'])

        if not pr_number:
            yield self._addToLog('stdio', 'Unable to fetch PR number.\n')
            return defer.returnValue(FAILURE)

        project = self.getProperty('project') or CANONICAL_GITHUB_PROJECT
        owner, name = project.split('/', 1)
        query_body = '{repository(owner:"%s", name:"%s") { pullRequest(number: %s) {timelineItems(itemTypes: LABELED_EVENT, last: 5) {nodes {... on LabeledEvent {actor { login } label { name } createdAt } } } } } }' % (owner, name, pr_number)
        query = {'query': query_body}

        retry = 3
        for attempt in range(retry + 1):
            try:
                response = yield self.query_graph_ql(query)
                if not response:
                    yield self._addToLog('stdio', 'Failed to retrieve label author.\n')
                elif 'errors' in response:
                    yield self._addToLog('stdio', response['errors'][0]['message'])
                else:
                    yield self._addToLog('stdio', 'Retrieved labels.\n')
                    label_events = response['data']['repository']['pullRequest']['timelineItems']['nodes']
                    break
            except Exception as e:
                yield self._addToLog('stdio', f'Failed to retrieve label author: {e}\n')

            if attempt >= retry:
                yield self._addToLog('stdio', 'Failed to determine label owner.\n')
                self.build.addStepsAfterCurrentStep([RemoveLabelsFromPullRequest(alwaysRun=True)])
                return defer.returnValue(FAILURE)
            wait_for = (attempt + 1) * 15
            yield self._addToLog('stdio', f'\nBacking off for {wait_for} seconds before retrying.\n')
            yield task.deferLater(reactor, wait_for, lambda: None)

        owner = None
        label = builder_name.lower()
        # events.py sends pull requests for feature branches that are labeled for merge-queue to Unsafe-Merge-Queue.
        if label == GitHub.UNSAFE_MERGE_QUEUE_LABEL and is_feature_branch(self.getProperty('github.base.ref', DEFAULT_BRANCH)) \
                and not any(event['label']['name'] == label for event in label_events):
            label = GitHub.MERGE_QUEUE_LABEL
        for event in reversed(label_events):
            if event['label']['name'] == label:
                owner = event['actor']['login']
                yield self._addToLog('stdio', f'Label: {label}, Owner: {owner}\n')
                if owner == 'webkit-commit-queue' or owner == 'webkit-ews-buildbot':
                    label = 'safe-merge-queue'
                    continue
                else:
                    break
        if owner:
            self.setProperty('owners', [owner])
            if builder_name == 'Safe-Merge-Queue':
                self.build.addStepsAfterCurrentStep([ValidateCommitterAndReviewer()])
                yield ConfigureBuild.add_pr_details(self)
            defer.returnValue(SUCCESS)
        else:
            yield self._addToLog('stdio', f'Did not change owner because owner not found from labels.\n')
            defer.returnValue(FAILURE)

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': f"Owner of PR {self.getProperty('github.number')} determined to be {self.getProperty('owners')[0]}\n"}
        elif self.results == FAILURE:
            return {'step': f"Unable to determine owner of PR {self.getProperty('github.number')}\n", 'build': 'Unexpected issue with GitHub API, please try again by re-adding the merge-queue label on the PR\n'}


class BlockPullRequest(buildstep.BuildStep, GitHubMixin, AddToLogMixin):
    name = 'block-pull-request'

    @defer.inlineCallbacks
    def run(self):
        pr_number = self.getProperty('github.number', '')
        build_finish_summary = self.getProperty('build_finish_summary', None)

        rc = SKIPPED
        repository_url = self.getProperty('repository', '')
        pr_json = yield self.get_pr_json(pr_number, repository_url)

        if CURRENT_HOSTNAME not in EWS_BUILD_HOSTNAMES:
            yield self._addToLog('stdio', 'Skipping this step on non-production instance.\n')
        else:
            is_hash_outdated = yield self._is_hash_outdated(pr_json)
            if is_hash_outdated != 0:
                pr_sha = (pr_json or {}).get('head', {}).get('sha', '')
                yield self._addToLog('stdio', f'Skipping this step as hash {pr_sha} is outdated.\n')
            else:
                repository_url = self.getProperty('repository', '')
                rc = SUCCESS
                did_remove_labels = yield self.remove_labels(pr_number, [GitHub.MERGE_QUEUE_LABEL, GitHub.UNSAFE_MERGE_QUEUE_LABEL, GitHub.REQUEST_MERGE_QUEUE_LABEL], repository_url=repository_url)
                did_add_label = yield self.add_label(pr_number, GitHub.BLOCKED_LABEL, repository_url=repository_url)
                if any((
                    not did_remove_labels,
                    not did_add_label,
                )):
                    rc = FAILURE
        if build_finish_summary:
            self.build.buildFinished([build_finish_summary], FAILURE)
        defer.returnValue(rc)

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': f"Added '{GitHub.BLOCKED_LABEL}' label to pull request"}
        elif self.results == SKIPPED:
            return buildstep.BuildStep.getResultSummary(self)
        return {'step': f"Failed to add '{GitHub.BLOCKED_LABEL}' label to pull request"}

    def doStepIf(self, step):
        return self.getProperty('github.number')

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)


class RemoveLabelsFromPullRequest(buildstep.BuildStep, GitHubMixin, AddToLogMixin):
    name = 'remove-labels-from-pull-request'
    flunkOnFailure = False
    haltOnFailure = False
    LABELS_TO_REMOVE = [
        GitHub.SAFE_MERGE_QUEUE_LABEL,
        GitHub.MERGE_QUEUE_LABEL,
        GitHub.UNSAFE_MERGE_QUEUE_LABEL,
        GitHub.BLOCKED_LABEL,
        GitHub.REQUEST_MERGE_QUEUE_LABEL,
    ]

    @defer.inlineCallbacks
    def run(self):
        pr_number = self.getProperty('github.number', '')

        repository_url = self.getProperty('repository', '')
        did_remove_labels = yield self.remove_labels(pr_number, self.LABELS_TO_REMOVE, repository_url=repository_url)
        defer.returnValue(SUCCESS if did_remove_labels else FAILURE)

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': f"Removed labels from pull request"}
        elif self.results == FAILURE:
            return {'step': f"Failed to remove labels from pull request"}
        return buildstep.BuildStep.getResultSummary(self)

    def doStepIf(self, step):
        return self.getProperty('github.number') and CURRENT_HOSTNAME in EWS_BUILD_HOSTNAMES

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)


class RemoveAndAddLabels(buildstep.BuildStep, GitHubMixin, AddToLogMixin):
    name = 'remove-and-add-labels'
    flunkOnFailure = False
    haltOnFailure = False

    def __init__(self, label_to_add='', labels_to_remove=None, **kwargs):
        self.label_to_add = label_to_add
        self.labels_to_remove = [GitHub.SAFE_MERGE_QUEUE_LABEL] if labels_to_remove is None else labels_to_remove
        super().__init__(**kwargs)

    @defer.inlineCallbacks
    def run(self):
        if self.label_to_add == GitHub.MERGE_QUEUE_LABEL:
            pr_status = 'passed_status_check'
        elif self.label_to_add == GitHub.UNSAFE_MERGE_QUEUE_LABEL:
            pr_status = 'unsafe_passed_status_check'
        elif self.label_to_add == GitHub.BLOCKED_LABEL:
            pr_status = 'failed_status_check'
        else:
            yield self._addToLog('stdio', f'{self.label_to_add} not supported.\n')
            return defer.returnValue(FAILURE)
        prs_to_label = self.getProperty(pr_status)
        if not prs_to_label:
            yield self._addToLog('stdio', f'There are no PRs to label with {self.label_to_add}.\n')
            return defer.returnValue(FAILURE)
        pr_number = prs_to_label.pop()
        self.setProperty('github.number', pr_number)
        yield self._addToLog('stdio', f'Updating labels for PR {pr_number}...\n')
        self.setProperty(pr_status, prs_to_label)
        rc = yield self.update_labels(pr_number)

        # When a PR is removed from safe-merge-queue, add a comment with the build link.
        build_url = f'{self.master.config.buildbotURL}#/builders/{self.build._builderid}/builds/{self.build.number}'
        url = '[#{}]({})'.format(self.getProperty("buildnumber", ""), build_url)
        comment = f'\n\nSafe-Merge-Queue: Build {url}.'
        self.setProperty('comment_text', comment)
        steps_to_add = [LeaveComment()]
        if len(prs_to_label):
            steps_to_add += [RemoveAndAddLabels(label_to_add=self.label_to_add)]
        self.build.addStepsAfterCurrentStep(steps_to_add)

        defer.returnValue(rc)

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': f"Labelled PR {self.getProperty('github.number')} with {self.label_to_add}"}
        elif self.results == FAILURE:
            return {'step': f"Failed to label PR {self.getProperty('github.number', '')} with {self.label_to_add}"}
        return buildstep.BuildStep.getResultSummary(self)

    @defer.inlineCallbacks
    def update_labels(self, pr_number):
        repository_url = self.getProperty('repository', '')

        did_remove_labels = yield self.remove_labels(pr_number, self.labels_to_remove, repository_url=repository_url)
        if did_remove_labels:
            yield self._addToLog('stdio', f'Successfully removed {self.labels_to_remove} label(s) from PR {pr_number}.\n')
        else:
            yield self._addToLog('stdio', f'Failed to remove {self.labels_to_remove} label(s) from PR {pr_number}.\n')

        did_add_label = yield self.add_label(pr_number, self.label_to_add, repository_url=repository_url)
        if did_add_label:
            yield self._addToLog('stdio', f'Successfully added {self.label_to_add} label to PR {pr_number}.\n')
        else:
            yield self._addToLog('stdio', f'Failed to add {self.label_to_add} label to PR {pr_number}.\n')
        defer.returnValue(SUCCESS if did_remove_labels and did_add_label else FAILURE)


class RetrievePRDataFromLabel(buildstep.BuildStep, GitHubMixin, AddToLogMixin):
    name = 'retrieve-pr-data-from-label'

    def __init__(self, project=CANONICAL_GITHUB_PROJECT, label='', **kwargs):
        self.project = project
        self.name = f"{self.name}-{project.lower().split('/', 1)[-1]}"
        self.label = label
        super().__init__(**kwargs)

    @defer.inlineCallbacks
    def run(self):
        yield self._addToLog('stdio', f'Starting process for {self.project}...\n')
        self.setProperty('project', self.project)
        project = self.getProperty('project')
        self.setProperty('repository', f'{GITHUB_URL}{project}')

        num_prs = yield self.get_number_of_prs_with_label(self.label, retry=3)
        if num_prs == 0:
            yield self._addToLog('stdio', f'Ending process as there are no PRs in {self.label}.\n')
            return defer.returnValue(SUCCESS)
        if not num_prs:
            yield self._addToLog('stdio', f'Failed to retrieve number of PRs in {self.label}.\n')
            return defer.returnValue(FAILURE)

        self.setProperty('passed_status_check', [])
        self.setProperty('unsafe_passed_status_check', [])
        self.setProperty('failed_status_check', [])
        self.setProperty('pending_prs', [])

        retrieved_pr_data = yield self.getAllPRData(num_prs, self.label, 3)
        if retrieved_pr_data:
            self.build.addStepsAfterCurrentStep([DetermineLabelOwner()])

        defer.returnValue(SUCCESS if retrieved_pr_data else FAILURE)

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': f"Successfully retrieved pull request data"}
        elif self.results == FAILURE:
            return {'step': f"Failed to retrieve pull request data"}
        return buildstep.BuildStep.getResultSummary(self)

    @defer.inlineCallbacks
    def getAllPRData(self, limit, label, retry=0):
        project = self.getProperty('project') or CANONICAL_GITHUB_PROJECT
        query_body = '{search(query: "repo:%s is:pr label:%s", type: ISSUE, last: %s) { edges { node { ... on PullRequest { title number baseRefName commits(last: 3) { nodes { commit { commitUrl status { state contexts { context state } } } } } } } } } }' % (project, label, limit)
        query = {'query': query_body}

        yield self._addToLog('stdio', f"Fetching all PRs with label {label}...\n")

        response = yield self.query_graph_ql(query)
        if not response:
            yield self._addToLog('stderr', 'Failed to retrieve list of PRs.\n')
            return defer.returnValue(None)

        for attempt in range(retry + 1):
            try:
                response = yield self.query_graph_ql(query)
                if 'errors' in response:
                    yield self._addToLog('stdio', response['errors'][0]['message'])
                else:
                    all_pr_data = response['data']['search']['edges']
                    break
            except Exception as e:
                yield self._addToLog('stdio', 'Failed to retrieve PR data.\n')

            if attempt >= retry:
                return defer.returnValue(None)
            wait_for = (attempt + 1) * 15
            yield self._addToLog('stdio', f'\nBacking off for {wait_for} seconds before retrying.\n')
            yield task.deferLater(reactor, wait_for, lambda: None)

        list_of_prs = [pr_data['node']['number'] for pr_data in all_pr_data]
        self.setProperty('list_of_prs', list_of_prs)
        self.setProperty('all_pr_data', all_pr_data)
        yield self._addToLog('stdio', f'All PRs in safe-merge-queue: {list_of_prs}\n')
        yield self._addToLog('stdio', 'Done!\n')

        defer.returnValue(True)


class CheckStatusOfPR(buildstep.BuildStep, GitHubMixin, AddToLogMixin):
    name = 'check-status-of-pr'
    flunkOnFailure = False
    haltOnFailure = False
    EMBEDDED_CHECKS = ['ios', 'ios-safer-cpp', 'ios-sim-cmake', 'ios-cmake-wk2', 'ios-cmake-wk2-wpt', 'api-ios-cmake', 'vision', 'vision-sim', 'vision-wk2', 'tv', 'watch', 'watch-sim']
    MACOS_CHECKS = ['mac', 'mac-cmake-debug', 'api-mac', 'api-mac-cmake-debug', 'mac-wk2', 'mac-cmake-debug-wk2', 'mac-wk2-stress', 'mac-safer-cpp', 'jsc-x86-64', 'jsc-debug-arm64']
    LINUX_CHECKS = ['gtk', 'gtk-wk2', 'api-gtk', 'wpe', 'gtk3-gcc', 'wpe-wk2', 'api-wpe', 'jsc-wpe']
    WINDOWS_CHECKS = ['win']
    EWS_WEBKIT_FAILED = 0
    EWS_WEBKIT_PASSED = 1
    EWS_WEBKIT_PENDING = 2

    def __init__(self, pr_number='', **kwargs):
        self.name = f'{self.name}-{pr_number}'
        self.steps_to_add = []
        self.passed_status_check = None
        super().__init__(**kwargs)

    @defer.inlineCallbacks
    def run(self):
        pr_number = self.getProperty('github.number', '')
        repository = self.getProperty('repository', '')

        yield self._addToLog('stdio', f'Performing status check on PR {pr_number}.\n')
        yield self._addToLog('stdio', f'Link to PR: {repository}/pull/{pr_number}\n')

        if pr_number not in self.getProperty('failed_status_check', []):
            self.passed_status_check = yield self.checkPRStatus(pr_number)

        if len(self.getProperty('list_of_prs')):
            self.steps_to_add += [DetermineLabelOwner()]
        else:
            self.steps_to_add += [AddMergeLabelsToPRs()]
        self.build.addStepsAfterCurrentStep(self.steps_to_add)

        if self.passed_status_check == self.EWS_WEBKIT_PENDING:
            defer.returnValue(WARNINGS)
        defer.returnValue(SUCCESS if self.passed_status_check else FAILURE)

    def getResultSummary(self):
        pr_number = self.getProperty('github.number', '')
        if self.results == SUCCESS and self.passed_status_check == self.EWS_WEBKIT_PASSED:
            return {'step': f"PR {pr_number} marked safe for merge-queue"}
        elif self.results == WARNINGS and self.passed_status_check == self.EWS_WEBKIT_PENDING:
            return {'step': f"PR {pr_number} not ready for merge-queue"}
        elif self.results == FAILURE:
            return {'step': f"PR {pr_number} unsafe for merge-queue"}
        return buildstep.BuildStep.getResultSummary(self)

    @defer.inlineCallbacks
    def checkPRStatus(self, pr_number):
        yield self._addToLog('stdio', f'Checking the status of PR {pr_number}...\n')
        project = self.getProperty('project') or CANONICAL_GITHUB_PROJECT
        owner, name = project.split('/', 1)
        query_body = '{repository(owner: "%s", name: "%s") {pullRequest(number: %s) {commits (last:1) {edges {node {commit {oid } } } } } } }' % (owner, name, pr_number)
        query = {'query': query_body}

        response = yield self.query_graph_ql(query)
        if not response:
            yield self._addToLog('stderr', 'Failed to retrieve commit hash.\n')
            defer.returnValue(None)

        try:
            head_sha = response['data']['repository']['pullRequest']['commits']['edges'][0]['node']['commit']['oid']
        except TypeError:
            yield self._addToLog('stderr', 'Failed to retrieve commit hash.\n')
            defer.returnValue(None)

        rc = yield self.getQueueStatusFromList(head_sha, pr_number)
        defer.returnValue(rc)

    @defer.inlineCallbacks
    def getQueueStatusFromList(self, change_id, pr_number):
        missing_checks = []
        failed_checks = []
        url = '{}status/{}/'.format(EWS_URL, change_id)

        for attempt in range(1, 4):
            response = yield TwistedAdditions.request(url, logger=lambda content: self._addToLog('stdio', content))
            if not response:
                yield self._addToLog('stdio', f'Could not retrieve data from {url}.\n')
                if attempt == 3:
                    return defer.returnValue(None)
                yield self._addToLog('stdio', f'Retrying, attempt {attempt + 1} of 3\n')
            else:
                if response.status_code // 100 != 2:
                    yield self._addToLog('stdio', f'Accessed {url} with unexpected status code {response.status_code}.\n')
                    if attempt == 3:
                        return defer.returnValue(False if response.status_code // 100 == 4 else None)
                    yield self._addToLog('stdio', f'Retrying, attempt {attempt + 1} of 3\n')
                else:
                    break

        # FIXME: safe-merge-queue should obtain skipped status from EWS instead of hardcoding
        branch = self.getProperty('github.base.ref', DEFAULT_BRANCH)
        is_glib_stable_branch = bool(re.match(r'webkitglib/\d+\.\d+', branch))
        if is_glib_stable_branch:
            queues_for_safe_merge = self.LINUX_CHECKS
        else:
            queues_for_safe_merge = self.EMBEDDED_CHECKS + self.MACOS_CHECKS
            if self.getProperty('project') == CANONICAL_GITHUB_PROJECT:
                queues_for_safe_merge += self.LINUX_CHECKS
                queues_for_safe_merge += self.WINDOWS_CHECKS

        for queue in queues_for_safe_merge:
            queue_data = response.json().get(queue, None)
            if queue_data:
                status = queue_data.get('state', None)
                if status == 0:  # success
                    yield self._addToLog('stdio', f'{queue}: Success\n')
                    continue
                elif status == 2:  # failure
                    failed_checks.append(queue)
                    yield self._addToLog('stdio', f'{queue}: Failure\n')
                elif status == 3:  # skipped
                    yield self._addToLog('stdio', f'{queue}: Skipped\n')
                else:  # null
                    missing_checks.append(queue)
                    yield self._addToLog('stdio', f'{queue}: Pending\n')
            else:
                missing_checks.append(queue)
                yield self._addToLog('stdio', f'{queue}: Pending\n')

        passed_status_check = self.getProperty('passed_status_check')
        failed_status_check = self.getProperty('failed_status_check')
        pending_prs = self.getProperty('pending_prs')

        if len(missing_checks):
            pending_prs.append(pr_number)
            self.setProperty('pending_prs', pending_prs)
            yield self._addToLog('stdio', 'Required checks are not completed. Waiting until all checks are completed before relabelling PR.\n')
            yield self._addToLog('stdio', f'Missing the following checks: {missing_checks}\n')
            defer.returnValue(self.EWS_WEBKIT_PENDING)
        elif len(failed_checks):
            failed_status_check.append(pr_number)
            self.setProperty('failed_status_check', failed_status_check)
            yield self._addToLog('stdio', 'Failed status check.\n')
            yield self._addToLog('stdio', f'Merged blocked due to failure: {failed_checks}\n')
            format_checks = ', '.join(failed_checks)
            comment = f'Failed {format_checks} checks. Please resolve failures and re-apply `safe-merge-queue` label.'
            comment += f'\n\nRejecting #{pr_number} from merge queue.'
            self.setProperty('comment_text', comment)
            self.steps_to_add += [LeaveComment()]
            defer.returnValue(self.EWS_WEBKIT_FAILED)
        else:
            if is_glib_stable_branch:
                unsafe_passed_status_check = self.getProperty('unsafe_passed_status_check')
                unsafe_passed_status_check.append(pr_number)
                self.setProperty('unsafe_passed_status_check', unsafe_passed_status_check)
            else:
                passed_status_check.append(pr_number)
                self.setProperty('passed_status_check', passed_status_check)
            yield self._addToLog('stdio', 'Passed status check.\n')
            defer.returnValue(self.EWS_WEBKIT_PASSED)


class AddMergeLabelsToPRs(buildstep.BuildStep, GitHubMixin, AddToLogMixin):
    name = 'add-merge-labels-to-prs'
    flunkOnFailure = False
    haltOnFailure = False

    @defer.inlineCallbacks
    def run(self):
        steps_to_add = []
        label_as_safe = self.getProperty('passed_status_check', '')
        yield self._addToLog('stdio', f'PRs to merge: {label_as_safe}.\n')
        label_as_unsafe = self.getProperty('unsafe_passed_status_check', '')
        yield self._addToLog('stdio', f'PRs to add to unsafe-merge-queue: {label_as_unsafe}.\n')
        label_as_blocked = self.getProperty('failed_status_check', '')
        yield self._addToLog('stdio', f'PRs to block: {label_as_blocked}.\n')
        pending_prs = self.getProperty('pending_prs', '')
        yield self._addToLog('stdio', f'PRs with checks pending: {pending_prs}. No action taken.\n')

        if len(label_as_safe):
            steps_to_add.append(RemoveAndAddLabels(label_to_add=GitHub.MERGE_QUEUE_LABEL, labels_to_remove=[GitHub.SAFE_MERGE_QUEUE_LABEL]))
        if len(label_as_unsafe):
            steps_to_add.append(RemoveAndAddLabels(label_to_add=GitHub.UNSAFE_MERGE_QUEUE_LABEL, labels_to_remove=[GitHub.SAFE_MERGE_QUEUE_LABEL]))
        if len(label_as_blocked):
            steps_to_add.append(RemoveAndAddLabels(label_to_add=GitHub.BLOCKED_LABEL, labels_to_remove=[GitHub.SAFE_MERGE_QUEUE_LABEL]))
        self.build.addStepsAfterCurrentStep(steps_to_add)
        defer.returnValue(SUCCESS)

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': f"Started PR labelling process successfully"}
        elif self.results == FAILURE:
            return {'step': f"Failed to start PR labelling process"}
        return buildstep.BuildStep.getResultSummary(self)


class CloseBug(buildstep.BuildStep, BugzillaMixin):
    name = 'close-bugzilla-bug'
    flunkOnFailure = False
    haltOnFailure = False
    bug_id = ''

    def run(self):
        self.bug_id = self.getProperty('bug_id', '')
        return self.close_bug(self.bug_id)

    def getResultSummary(self):
        if self.results == SKIPPED:
            return buildstep.BuildStep.getResultSummary(self)
        if self.results == SUCCESS:
            return {'step': 'Closed bug {}'.format(self.bug_id)}
        return {'step': 'Failed to close bug {}'.format(self.bug_id)}

    def doStepIf(self, step):
        return self.getProperty('bug_id') and not self.getProperty('is_test_gardening')

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)


class LeaveComment(buildstep.BuildStep, BugzillaMixin, GitHubMixin):
    name = 'leave-comment'
    flunkOnFailure = False
    haltOnFailure = False

    @defer.inlineCallbacks
    def run(self):
        self.bug_id = self.getProperty('bug_id', '')
        self.pr_number = self.getProperty('github.number', '')
        self.comment_text = self.getProperty('comment_text', '')

        if not self.comment_text:
            yield self._addToLog('stdio', 'comment_text build property not found.\n')
            self.descriptionDone = 'No comment found'
            defer.returnValue(WARNINGS)
            return

        rc = SUCCESS
        if self.pr_number:
            rc = yield self.comment_on_pr(self.pr_number, self.comment_text, self.getProperty('repository'))
        if self.bug_id:
            rc = yield self.comment_on_bug(self.bug_id, self.comment_text)
        if not self.pr_number and not self.bug_id:
            yield self._addToLog('stdio', 'No bug or pull request to comment to.\n')
            self.descriptionDone = 'No bug or PR found'
            rc = FAILURE

        defer.returnValue(rc)

    def getResultSummary(self):
        if self.results == SUCCESS:
            if self.pr_number and self.bug_id:
                return {'step': f'Added comment on PR {self.pr_number} and added comment on bug {self.bug_id}'}
            if self.pr_number:
                return {'step': f'Added comment on PR {self.pr_number}'}
            if self.bug_id:
                return {'step': f'Added comment on bug {self.bug_id}'}

        if self.results == FAILURE:
            if self.pr_number and self.bug_id:
                return {'step': f'Failed to add comment on PR {self.pr_number} and failed to add comment on bug {self.bug_id}'}
            if self.pr_number:
                return {'step': f'Failed to add comment on PR {self.pr_number}'}
            if self.bug_id:
                return {'step': f'Failed to add comment on bug {self.bug_id}'}
            return {'step': 'Failed to add comment'}

        return buildstep.BuildStep.getResultSummary(self)

    def doStepIf(self, step):
        return CURRENT_HOSTNAME in EWS_BUILD_HOSTNAMES


class RevertAppliedChanges(steps.ShellSequence):
    name = 'revert-applied-changes'
    description = ['revert-applied-changes running']
    descriptionDone = ['Reverted applied changes']
    flunkOnFailure = True
    haltOnFailure = True

    def __init__(self, exclude=None, **kwargs):
        super().__init__(timeout=5 * 60, logEnviron=False, **kwargs)
        self.exclude = exclude or []  # Pattern(s) to ignore for git clean

    def run(self):
        self.commands = []
        exclude_patterns = []
        for pattern in self.exclude:
            exclude_patterns.extend(('-e', pattern))
        for command in [
            ['git', 'clean', '-f', '-d'] + exclude_patterns,
            ['git', 'checkout', '--progress', self.getProperty('ews_revision') or self.getProperty('got_revision')],
        ]:
            self.commands.append(util.ShellArg(command=command, logname='stdio'))

        platform = self.getProperty('platform')
        if platform in ('gtk', 'wpe'):
            # Force cmake reconfigure to ensure the recovery after changes breaking cmake configure step
            platform = platform.upper()
            config = self.getProperty('configuration').capitalize()
            target = os.path.join("WebKitBuild", platform, config, "build-webkit-options.txt")
            self.commands.append(util.ShellArg(command=['rm', '-f', target], logname='stdio'))
        elif '--cmake' in (self.getProperty('additionalArguments') or []):
            config = self.getProperty('configuration').capitalize()
            if platform == 'ios':
                is_simulator = 'simulator' in self.getProperty('fullPlatform')
                platform_dir = 'cmake-iphonesimulator' if is_simulator else 'cmake-iphoneos'
            else:
                platform_dir = f'cmake-{platform}'  # e.g. 'cmake-mac'
            target = os.path.join('WebKitBuild', platform_dir, config, 'build-webkit-options.txt')
            self.commands.append(util.ShellArg(command=['rm', '-f', target], logname='stdio'))
        return super().run()


# A tester that will skip a change still waits for a free worker before CheckChangeRelevance can skip it.
# loadConfig gives each such tester a '-fast' copy of its Triggerable scheduler with a higher priority,
# so the next free worker skips the change first.
FAST_SKIP_SCHEDULER_SUFFIX = '-fast'


def partition_triggers_by_relevance(triggers, changed_files, master_config):
    if not changed_files or not master_config:
        return list(triggers), []

    schedulers = master_config.schedulers or {}
    builders_by_name = {builder.name: builder for builder in (master_config.builders or [])}
    relevant_triggers = []
    fast_skip_triggers = []
    for trigger_name in triggers:
        scheduler = schedulers.get(trigger_name)
        builder_names = getattr(scheduler, 'builderNames', None) or []
        builder = builders_by_name.get(builder_names[0]) if len(builder_names) == 1 else None
        rule = getattr(builder.factory, 'changeRelevance', None) if builder else None
        if rule and trigger_name + FAST_SKIP_SCHEDULER_SUFFIX in schedulers and not rule.is_relevant(changed_files):
            fast_skip_triggers.append(trigger_name + FAST_SKIP_SCHEDULER_SUFFIX)
        else:
            relevant_triggers.append(trigger_name)
    return relevant_triggers, fast_skip_triggers


class Trigger(trigger.Trigger):
    # By default, set updateSourceStamp=False so that the triggered build uses the sourcestamp of the triggering build.
    def __init__(self, schedulerNames, include_revision=True, triggers=None, pull_request=False, updateSourceStamp=False, **kwargs):
        self.include_revision = include_revision
        self.triggers = triggers
        set_properties = self.propertiesToPassToTriggers(pull_request=pull_request) or {}
        super().__init__(schedulerNames=schedulerNames, set_properties=set_properties, updateSourceStamp=updateSourceStamp, **kwargs)

    def propertiesToPassToTriggers(self, pull_request=False):
        property_names = [
            'configuration',
            'platform',
            'fullPlatform',
            'architecture',
            'codebase',
        ]
        if pull_request:
            property_names += [
                'github.base.ref', 'github.head.ref', 'github.head.sha',
                'github.head.repo.full_name', 'github.number', 'github.title',
                'repository', 'project', 'owners', 'classification', 'identifier',
            ]
            if not self.triggers:
                property_names += ['equivalent_sha', 'equivalent_change_kind']
        properties_to_pass = {prop: properties.Property(prop) for prop in property_names}
        if self.triggers:
            properties_to_pass['triggers'] = self.triggers
        properties_to_pass['retry_count'] = properties.Property('retry_count', default=0)
        if not self.triggers:
            properties_to_pass['os_version_builder'] = properties.Property('os_version', default='')
            properties_to_pass['xcode_version_builder'] = properties.Property('xcode_version', default='')
            properties_to_pass['deployment_target_builder'] = properties.Property('deployment_target')
        properties_to_pass['parent_buildnumber'] = properties.Property('buildnumber')
        properties_to_pass['parent_builderid'] = properties.Property('builderid')
        properties_to_pass['rebuild_without_change_on_builder'] = properties.Property('rebuild_without_change_on_builder', default=False)
        if self.include_revision:
            # Testers check out the revision this build was built on: ews_revision if it was set, otherwise the tip of main.
            properties_to_pass['ews_revision'] = properties.Property('ews_revision', default=properties.Property('got_revision'))
        return properties_to_pass


class TestWithFailureCount(PerBuildStdioLogMixin, shell.Test):
    failedTestsFormatString = '%d test%s failed'
    failedTestCount = 0

    @defer.inlineCallbacks
    def run(self):
        yield self.setup_suppression()
        cmd = yield self.makeRemoteShellCommand(collectStdout=True, collectStderr=True)
        yield self.runCommand(cmd)
        yield self.finish_logs()
        yield self.createSummary()
        rc = self.evaluateCommand(cmd)

        self.failedTestCount = self.countFailures(cmd.stdout + cmd.stderr)
        self.failedTestPluralSuffix = '' if self.failedTestCount == 1 else 's'

        if self.failedTestCount:
            defer.returnValue(FAILURE)
        else:
            defer.returnValue(rc)

    @defer.inlineCallbacks
    def finish_logs(self):
        if 'stdio' in self.logs:
            yield super().finish_logs()

    def countFailures(self, output):
        raise NotImplementedError

    def getResultSummary(self):
        status = self.name

        if self.results != SUCCESS:
            if self.failedTestCount:
                status = self.failedTestsFormatString % (self.failedTestCount, self.failedTestPluralSuffix)
            else:
                status += ' ({})'.format(Results[self.results])

        return {'step': status}


class CheckStyle(TestWithFailureCount):
    name = 'check-webkit-style'
    description = ['check-webkit-style running']
    descriptionDone = ['check-webkit-style']
    flunkOnFailure = True
    failedTestsFormatString = '%d style error%s'
    command = ['python3', 'Tools/Scripts/check-webkit-style']

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)

    def countFailures(self, output):
        match = re.search(r'Total errors found: (?P<errors>\d+) in (?P<files>\d+) files', output)
        if not match:
            return 0
        return int(match.group('errors'))


class RunBindingsTests(shell.ShellCommand, AddToLogMixin):
    name = 'bindings-tests'
    description = ['bindings-tests running']
    descriptionDone = ['bindings-tests']
    flunkOnFailure = True
    jsonFileName = 'bindings_test_results.json'
    logfiles = {'json': jsonFileName}
    command = ['python3', 'Tools/Scripts/run-bindings-tests', '--json-output={0}'.format(jsonFileName)]

    def __init__(self, **kwargs):
        super().__init__(timeout=5 * 60, logEnviron=False, **kwargs)

    def run(self):
        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('json', self.log_observer)
        return super().run()

    def getResultSummary(self):
        if self.results == SUCCESS:
            message = 'Passed bindings tests'
            self.build.buildFinished([message], SUCCESS)
            return {'step': message}

        logLines = self.log_observer.getStdout()
        json_text = ''.join([line for line in logLines.splitlines()])
        try:
            webkitpy_results = json.loads(json_text)
        except Exception as ex:
            self._addToLog('stderr', 'ERROR: unable to parse data, exception: {}'.format(ex))
            return super().getResultSummary()

        failures = webkitpy_results.get('failures')
        if not failures:
            return super().getResultSummary()
        pluralSuffix = 's' if len(failures) > 1 else ''
        failures_string = ', '.join([failure.replace('(JS) ', '') for failure in failures])
        message = 'Found {} Binding test failure{}: {}'.format(len(failures), pluralSuffix, failures_string)
        self.build.buildFinished([message], FAILURE)
        return {'step': message}


class RunWebKitPerlTests(shell.ShellCommand):
    name = 'webkitperl-tests'
    description = ['webkitperl-tests running']
    descriptionDone = ['webkitperl-tests']
    flunkOnFailure = True
    haltOnFailure = True
    command = ['perl', 'Tools/Scripts/test-webkitperl']

    def __init__(self, **kwargs):
        super().__init__(timeout=2 * 60, logEnviron=False, **kwargs)

    def getResultSummary(self):
        if self.results == SUCCESS:
            message = 'Passed webkitperl tests'
            self.build.buildFinished([message], SUCCESS)
            return {'step': message}
        return {'step': 'Failed webkitperl tests'}


class RunBuildWebKitOrgUnitTests(shell.ShellCommand):
    name = 'build-webkit-org-unit-tests'
    description = ['build-webkit-unit-tests running']
    command = ['python3', './run-tests', 'build-webkit-org']

    def __init__(self, **kwargs):
        super().__init__(workdir='build/Tools/CISupport', timeout=2 * 60, logEnviron=False, **kwargs)

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': 'Passed build.webkit.org unit tests'}
        return {'step': 'Failed build.webkit.org unit tests'}


class RunEWSUnitTests(shell.ShellCommand):
    name = 'ews-unit-tests'
    description = ['ews-unit-tests running']
    command = ['python3', './run-tests', 'ews-build']

    def __init__(self, **kwargs):
        super().__init__(workdir='build/Tools/CISupport', timeout=2 * 60, logEnviron=False, **kwargs)

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': 'Passed EWS unit tests'}
        return {'step': 'Failed EWS unit tests'}


class RunSharedUnitTests(shell.ShellCommand):
    name = 'shared-unit-tests'
    description = ['shared-unit-tests running']
    command = ['python3', './run-tests', 'Shared']

    def __init__(self, **kwargs):
        super().__init__(workdir='build/Tools/CISupport', timeout=2 * 60, logEnviron=False, **kwargs)

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': 'Passed Shared unit tests'}
        return {'step': 'Failed Shared unit tests'}


class RunBuiltProductArchiveUnitTests(shell.ShellCommand):
    name = 'built-product-archive-unit-tests'
    description = ['built-product-archive-unit-tests running']
    command = ['python3', './run-tests', 'built_product_archive_unittest']

    def __init__(self, **kwargs):
        super().__init__(workdir='build/Tools/CISupport', timeout=2 * 60, logEnviron=False, **kwargs)

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': 'Passed built-product-archive unit tests'}
        return {'step': 'Failed built-product-archive unit tests'}


class RunBuildbotCheckConfig(shell.ShellCommand):
    name = 'buildbot-check-config'
    description = ['buildbot-checkconfig running']
    command = ['python3', '../buildbot-cmd', 'checkconfig']
    directory = 'build/Tools/CISupport/ews-build'
    timeout = 2 * 60

    def __init__(self, **kwargs):
        super().__init__(workdir=self.directory, timeout=self.timeout, logEnviron=False, **kwargs)

    def run(self):
        self.env['LC_CTYPE'] = 'en_US.UTF-8'
        return super().run()

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': 'Passed buildbot checkconfig'}
        return {'step': 'Failed buildbot checkconfig'}


class RunBuildbotCheckConfigForEWS(RunBuildbotCheckConfig):
    name = 'buildbot-check-config-for-ews'
    directory = 'build/Tools/CISupport/ews-build'


class RunBuildbotCheckConfigForBuildWebKit(RunBuildbotCheckConfig):
    name = 'buildbot-check-config-for-build-webkit'
    directory = 'build/Tools/CISupport/build-webkit-org'


class RunResultsdbpyTests(shell.ShellCommand):
    name = 'resultsdbpy-unit-tests'
    description = ['resultsdbpy-unit-tests running']
    command = [
        'python3',
        'Tools/Scripts/libraries/resultsdbpy/resultsdbpy/run-tests',
        '--verbose',
        '--no-selenium',
        '--fast-tests',
    ]

    def __init__(self, **kwargs):
        super().__init__(timeout=15 * 60, logEnviron=False, **kwargs)

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': 'Passed resultsdbpy unit tests'}
        return {'step': 'Failed resultsdbpy unit tests'}


class RunWebKitPyTests(shell.ShellCommand, AddToLogMixin):
    name = 'webkitpy-tests'
    descriptionDone = ['webkitpy-tests']
    description = ['webkitpy-tests']
    jsonFileName = 'webkitpy_test_results.json'
    logfiles = {'json': jsonFileName}
    command = ['python3', 'Tools/Scripts/test-webkitpy', '--verbose', '--json-output={0}'.format(jsonFileName)]
    flunkOnFailure = True
    NUM_FAILURES_TO_DISPLAY = 10

    def __init__(self, **kwargs):
        super().__init__(timeout=2 * 60, logEnviron=False, **kwargs)

    def run(self):
        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('json', self.log_observer)
        return super().run()

    def setBuildSummary(self, build_summary):
        previous_build_summary = self.getProperty('build_summary', '')
        if not previous_build_summary:
            self.setProperty('build_summary', build_summary)
            return

        if build_summary in previous_build_summary:
            # Ensure that we do not append same build summary multiple times in case
            # this method is called multiple times.
            return

        new_build_summary = previous_build_summary + ', ' + build_summary
        self.setProperty('build_summary', new_build_summary)

    def getResultSummary(self):
        if self.results == SUCCESS:
            message = 'Passed webkitpy tests'
            self.setBuildSummary(message)
            return {'step': message}

        logLines = self.log_observer.getStdout()
        json_text = ''.join([line for line in logLines.splitlines()])
        try:
            webkitpy_results = json.loads(json_text)
        except Exception as ex:
            self._addToLog('stderr', 'ERROR: unable to parse data, exception: {}'.format(ex))
            return super().getResultSummary()

        failures = webkitpy_results.get('failures', []) + webkitpy_results.get('errors', [])
        if not failures:
            return super().getResultSummary()
        pluralSuffix = 's' if len(failures) > 1 else ''
        failures_string = ', '.join([failure.get('name') for failure in failures[:self.NUM_FAILURES_TO_DISPLAY]])
        message = 'Found {} webkitpy test failure{}: {}'.format(len(failures), pluralSuffix, failures_string)
        if len(failures) > self.NUM_FAILURES_TO_DISPLAY:
            message += ' ...'
        self.setBuildSummary(message)
        return {'step': message}


class InstallGtkDependencies(shell.ShellCommand):
    name = 'jhbuild'
    description = ['updating gtk dependencies']
    descriptionDone = ['Updated gtk dependencies']
    command = ['perl', 'Tools/Scripts/update-webkitgtk-libs', WithProperties('--%(configuration)s')]
    haltOnFailure = True

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)


class InstallWpeDependencies(shell.ShellCommand):
    name = 'jhbuild'
    description = ['updating wpe dependencies']
    descriptionDone = ['Updated wpe dependencies']
    command = ['perl', 'Tools/Scripts/update-webkitwpe-libs', WithProperties('--%(configuration)s')]
    haltOnFailure = True

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)


def customBuildFlag(platform, fullPlatform):
    # FIXME: Make a common 'supported platforms' list.
    if platform not in ('gtk', 'ios', 'visionos', 'jsc-only', 'wpe', 'playstation', 'tvos', 'watchos'):
        return []
    if 'simulator' in fullPlatform:
        platform = platform + '-simulator'
    elif platform in ['ios', 'visionos', 'tvos', 'watchos']:
        platform = platform + '-device'
    return ['--' + platform]


def usesBuildWebKitForJSC(platform):
    # GTK and WPE use build-webkit rather than build-jsc, so the whole build process (build flags, etc.) matches what post-commit bots do.
    return platform in ('gtk', 'wpe')


def shouldBuildJSCOnly(group_name, platform):
    return group_name == 'jsc' and not usesBuildWebKitForJSC(platform)


class BuildLogLineObserver(ParseByLineLogObserver):
    def __init__(self, errorReceived, searchString='rror:', includeRelatedLines=True, thresholdExceedCallBack=None):
        self.errorReceived = errorReceived
        self.searchString = searchString
        self.includeRelatedLines = includeRelatedLines
        self.error_context_buffer = []
        self.whitespace_re = re.compile(r'^[\s]*$')
        self.line_count = 0
        self.thresholdExceedCallBack = thresholdExceedCallBack
        super().__init__(self.parseOutputLine)

    def parseOutputLine(self, line):
        self.line_count += 1
        if self.line_count == THRESHOLD_FOR_EXCESSIVE_LOGS_DEFAULT:
            self.thresholdExceedCallBack()
            return

        if not self.errorReceived:
            return

        if not self.includeRelatedLines:
            if self.searchString in line:
                self.errorReceived(line)
            return

        is_whitespace = self.whitespace_re.search(line) is not None
        if is_whitespace:
            self.error_context_buffer = []
        else:
            self.error_context_buffer.append(line)

        if self.searchString in line:
            for log in self.error_context_buffer[-50:]:
                self.errorReceived(log)
            self.error_context_buffer = []


class CompileWebKit(shell.Compile, AddToLogMixin, ShellMixin, ChangedFilesMixin):
    name = 'compile-webkit'
    description = ['compiling']
    descriptionDone = ['Compiled WebKit']
    warningPattern = '.*arning: .*'
    haltOnFailure = False
    build_command = ['perl', 'Tools/Scripts/build-webkit']
    filter_command = ['perl', 'Tools/Scripts/filter-build-webkit', '-logfile', 'build-log.txt']
    VALID_ADDITIONAL_ARGUMENTS_LIST = ['--cmake']  # If additionalArguments is added to config.json for CompileWebKit step, it should be added here as well.
    APPLE_PLATFORMS = ('mac', 'ios', 'visionos', 'tvos', 'watchos')
    CMAKE_C_FAMILY_COMPILERS = (('C', 'clang'), ('ASM', 'clang'), ('CXX', 'clang++'), ('OBJC', 'clang'), ('OBJCXX', 'clang++'))
    SWIFT_ORG_TOOLCHAIN_FILES = ('Tools/CISupport/swift-toolchain-version', 'Tools/CISupport/install-swift-org-toolchain')
    MAX_ERROR_LINES = 1000

    def __init__(self, skipUpload=False, **kwargs):
        self.skipUpload = skipUpload
        self.cancelled_due_to_huge_logs = False
        self.error_lines = collections.deque(maxlen=self.MAX_ERROR_LINES)
        super().__init__(timeout=60 * 60, logEnviron=False, **kwargs)

    def doStepIf(self, step):
        # DetermineChangeRelevance only sets this on the merge queue.
        return bool(self.getProperty('build_relevant', True))

    @defer.inlineCallbacks
    def run(self):
        platform = self.getProperty('platform')
        buildOnly = self.getProperty('buildOnly')
        architecture = self.getProperty('architecture')
        configuration = self.getProperty('configuration')

        if platform == 'win':
            self.addLogObserver('stdio', BuildLogLineObserver(self.errorReceived, searchString='error ', includeRelatedLines=False, thresholdExceedCallBack=self.handleExcessiveLogging))
        else:
            self.addLogObserver('stdio', BuildLogLineObserver(self.errorReceived, thresholdExceedCallBack=self.handleExcessiveLogging))

        build_command = self.build_command + [f'--{configuration}']

        additionalArguments = self.getProperty('additionalArguments')
        for additionalArgument in (additionalArguments or []):
            if additionalArgument in self.VALID_ADDITIONAL_ARGUMENTS_LIST:
                build_command += [additionalArgument]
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
                swift_toolchain_identifier = self.getProperty('swift_toolchain_identifier')
                if swift_toolchain_identifier:
                    self.env = {**self.env, 'TOOLCHAINS': swift_toolchain_identifier}
                    # TOOLCHAINS also makes xcrun pick the swift.org toolchain's clang, but WebKit needs Apple's.
                    xcode_toolchain = self.getProperty('xcode_toolchain')
                    cmake_args += [quote(f'-DCMAKE_{language}_COMPILER={xcode_toolchain}/usr/bin/{compiler}') for language, compiler in self.CMAKE_C_FAMILY_COMPILERS]
                if cmake_args:
                    build_command += [f'--cmakeargs="{" ".join(cmake_args)}"']
            else:
                # FIXME: Once WK_VALIDATE_DEPENDENCIES is set via xcconfigs, it can
                # be removed here. We can't have build-webkit pass this by default
                # without invalidating local builds made by Xcode, and we set it
                # via xcconfigs until all building of Xcode-based webkit is done in
                # workspaces (rdar://88135402).
                if CompileJSC.name not in self.name:
                    build_command += ['-hideShellScriptEnvironment']
                build_command += ['WK_VALIDATE_DEPENDENCIES=YES']
                build_command += ['WK_ENABLE_SLOW_BUILD_VERIFICATION=YES']
                if buildOnly:
                    # For build-only bots, the expectation is that tests will be run on separate machines,
                    # so we need to package debug info as dSYMs. Only generating line tables makes
                    # this much faster than full debug info, and crash logs still have line numbers.
                    # Some projects (namely lldbWebKitTester) require full debug info, and may override this.
                    build_command += ['DEBUG_INFORMATION_FORMAT=dwarf-with-dsym', 'CLANG_DEBUG_INFORMATION_LEVEL=$(WK_OVERRIDE_DEBUG_INFORMATION_LEVEL:default=line-tables-only)']
                if deployment_target and platform == 'mac':
                    build_command += [f'MACOSX_DEPLOYMENT_TARGET={deployment_target}']
        elif platform == 'win' and self.getProperty('triggers'):
            # EWS build factories always set buildOnly to False, so use 'triggers' to find
            # Windows builders whose product is tested on separate machines. Only generating
            # line tables makes the build faster, and crash logs still have line numbers.
            build_command += ['--cmakeargs=-DDEBUG_LINE_TABLES_ONLY=ON']

        build_command += customBuildFlag(platform, self.getProperty('fullPlatform'))

        # filter-build-webkit is specifically designed for Xcode and doesn't work generally
        if platform in self.APPLE_PLATFORMS:
            if SHOULD_FILTER_LOGS is True:
                self.command = self.shell_command(f"{' '.join(build_command)} 2>&1 | {' '.join(self.filter_command)}")
            else:
                self.command = self.shell_command(f"{' '.join(build_command)}")
        else:
            self.command = build_command

        rc = yield super().run()
        if self.error_lines:
            yield self._addToLog('errors', '\n'.join(self.error_lines) + '\n')
        defer.returnValue(rc)

    def errorReceived(self, error):
        self.error_lines.append(error)

    def handleExcessiveLogging(self):
        build_url = f'{self.master.config.buildbotURL}#/builders/{self.build._builderid}/builds/{self.build.number}'
        print(f'\n{MSG_FOR_EXCESSIVE_LOGS}, {build_url}\n\n')
        self.cancelled_due_to_huge_logs = True
        self.build.stopBuild(reason=MSG_FOR_EXCESSIVE_LOGS, results=FAILURE)
        self.build.buildFinished([MSG_FOR_EXCESSIVE_LOGS], FAILURE)

    def follow_up_steps(self, alwaysRun=False):
        if self.getProperty('platform') in self.APPLE_PLATFORMS and USE_S3 and SHOULD_FILTER_LOGS and CURRENT_HOSTNAME in EWS_BUILD_HOSTNAMES + TESTING_ENVIRONMENT_HOSTNAMES:
            return [
                GenerateS3URL(
                    f"{self.getProperty('fullPlatform')}-{self.getProperty('archForUpload')}-{self.getProperty('configuration')}-{self.name}",
                    extension='txt',
                    additions=f'{self.build.number}',
                    content_type='text/plain',
                    alwaysRun=alwaysRun,
                ), UploadFileToS3(
                    'build-log.txt',
                    links={self.name: 'Full build log'},
                    content_type='text/plain',
                    alwaysRun=alwaysRun,
                )
            ]
        return []

    def evaluateCommand(self, cmd):
        steps_to_add = self.follow_up_steps()

        if cmd.didFail() and self.changes_swift_org_toolchain():
            # Building without the change would use the toolchain it installed, so the failure is the change's.
            steps_to_add.append(AnalyzeCompileWebKitResults())
        elif cmd.didFail():
            steps_to_add += [RevertAppliedChanges(), CleanWorkingDirectory(), ValidateChange(verifyPRClosed=False, addURLs=False)]
            platform = self.getProperty('platform')
            if platform == 'wpe':
                steps_to_add.append(InstallWpeDependencies())
            elif platform == 'gtk':
                steps_to_add.append(InstallGtkDependencies())
            if shouldBuildJSCOnly(self.getProperty('group'), platform):
                steps_to_add.append(CompileJSCWithoutChange())
            else:
                steps_to_add.append(CompileWebKitWithoutChange())
            steps_to_add.append(AnalyzeCompileWebKitResults())
        else:
            triggers = self.getProperty('triggers', None)
            if triggers or not self.skipUpload:
                steps_to_add += [ArchiveBuiltProduct()]
                if USE_S3 and CURRENT_HOSTNAME in EWS_BUILD_HOSTNAMES + TESTING_ENVIRONMENT_HOSTNAMES:
                    steps_to_add.extend([
                        GenerateS3URL(f"{self.getProperty('fullPlatform')}-{self.getProperty('archForUpload')}-{self.getProperty('configuration')}"),
                        UploadFileToS3(f"WebKitBuild/{self.getProperty('configuration')}.zip", links={self.name: 'Archive'}),
                    ])
                else:
                    steps_to_add.extend([UploadBuiltProduct()])
                if triggers:
                    relevant_triggers, fast_skip_triggers = partition_triggers_by_relevance(triggers, self._get_changed_files(), self.master.config)
                    # Each Triggerable scheduler sets the priority of the build requests it creates.
                    steps_to_add.append(Trigger(
                        schedulerNames=relevant_triggers + fast_skip_triggers,
                        pull_request=bool(self.getProperty('github.number')),
                    ))

                    if self.getProperty('rebuild_without_change_on_builder', False):
                        # The author can't act on a failure to build without the change, so it shouldn't fail the build.
                        warn_on_failure = dict(flunkOnFailure=False, warnOnFailure=True)
                        steps_to_add.extend([
                            ReportBuildResultBeforeBaseline(),
                            RevertAppliedChanges(**warn_on_failure),
                            ValidateChange(verifyPRClosed=False, addURLs=False),
                            CompileWebKitWithoutChange(haltOnFailure=True, **warn_on_failure),
                            ArchiveBuiltProduct(**warn_on_failure),
                            GenerateS3URL(f"{self.getProperty('fullPlatform')}-{self.getProperty('archForUpload')}-{self.getProperty('configuration')}{SUFFIX_WITHOUT_CHANGE}"),
                            UploadFileToS3(f"WebKitBuild/{self.getProperty('configuration')}.zip", links={self.name: 'Archive without change'}, **warn_on_failure),
                        ])

        # Using a single addStepsAfterCurrentStep because of https://github.com/buildbot/buildbot/issues/4874
        self.build.addStepsAfterCurrentStep(steps_to_add)

        return super().evaluateCommand(cmd)

    def changes_swift_org_toolchain(self):
        changed_files = (self._get_changed_files() or b'').decode('utf-8').splitlines()
        return any(line[len('+++ '):] in self.SWIFT_ORG_TOOLCHAIN_FILES for line in changed_files if line.startswith(('+++ ', '--- ')))

    def getResultSummary(self):
        if self.results == FAILURE:
            return {'step': 'Failed to compile WebKit'}
        if self.results == SKIPPED:
            return {'step': 'Skipped compiling WebKit'}
        if self.results == CANCELLED and self.cancelled_due_to_huge_logs:
            return {'step': 'Cancelled step due to huge logs', 'build': 'Cancelled build due to huge logs'}
        return super().getResultSummary()


class ReportBuildResultBeforeBaseline(buildstep.BuildStep):
    name = 'report-build-result-before-baseline'
    description = ['reporting build result']
    descriptionDone = ['Reported build result']
    flunkOnFailure = False
    haltOnFailure = False

    @defer.inlineCallbacks
    def run(self):
        # The build without the change only serves tester retries. The final build finished event overwrites this result.
        try:
            build = dict((yield self.master.data.get(('builds', self.build.buildid))))
            started_at = build.get('started_at')
            build.update(
                started_at=datetime2epoch(started_at) if isinstance(started_at, datetime) else started_at,
                complete_at=int(time.time()),
                results=self.build.results,
                state_string='build successful',
            )
            # Consumed by Events.buildFinishedBeforeBaseline, which runs on the webserver master.
            self.master.mq.produce(('ews', 'builds', str(self.build.buildid), 'finished-before-baseline'), build)
        except Exception as e:
            print(f'Failed to report result of build {self.build.buildid} before baseline: {e}')
            return WARNINGS
        return SUCCESS


class CompileWebKitWithoutChange(CompileWebKit):
    name = 'compile-webkit-without-change'
    haltOnFailure = False

    def __init__(self, retry_build_on_failure=False, **kwargs):
        self.retry_build_on_failure = retry_build_on_failure
        super().__init__(**kwargs)

    def evaluateCommand(self, cmd):
        rc = shell.Compile.evaluateCommand(self, cmd)

        # The full build log is needed to diagnose a failure, even if it halts the build.
        self.build.addStepsAfterCurrentStep(self.follow_up_steps(alwaysRun=self.haltOnFailure))

        if rc == FAILURE and self.retry_build_on_failure:
            message = 'Unable to build WebKit without change, retrying build'
            self.descriptionDone = message
            self.send_email_for_unexpected_build_failure()
            self.build.buildFinished([message], RETRY)
        return rc

    def send_email_for_unexpected_build_failure(self):
        try:
            pr_number = self.getProperty('github.number')
            sha = self.getProperty('github.head.sha', '')[:HASH_LENGTH_TO_DISPLAY]
            owners = self.getProperty('owners', [])
            author = owners[0] if owners else '?'
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            build_url = f'{self.master.config.buildbotURL}#/builders/{self.build._builderid}/builds/{self.build.number}'
            email_subject = f'{worker_name} might be in bad state, unable to build WebKit'
            email_text = f'{worker_name} might be in bad state. It is unable to build WebKit.'
            email_text += f' Same code was built successfuly on builder queue previously.'
            email_text += f'\n\nBuild: {build_url}\n\nBuilder: {builder_name}'
            email_text += f'\n\nPR: {pr_number}, Hash: {sha}, By: {author}\n'
            send_email_to_bot_watchers(email_subject, email_text, builder_name, f'build-failure-{worker_name}')
        except Exception as e:
            print(f'Error in sending email for unexpected build failure: {e}')


class AnalyzeCompileWebKitResults(buildstep.BuildStep, AddToLogMixin, GitHubMixin):
    name = 'analyze-compile-webkit-results'
    description = ['analyze-compile-webkit-results']
    descriptionDone = ['analyze-compile-webkit-results']
    DISK_FULL_ERROR = 'No space left on device'

    @defer.inlineCallbacks
    def run(self):
        self.error_logs = {}
        self.compile_webkit_step = CompileWebKit.name
        self.compile_without_change_step = CompileWebKitWithoutChange.name
        if shouldBuildJSCOnly(self.getProperty('group'), self.getProperty('platform')):
            self.compile_webkit_step = CompileJSC.name
            self.compile_without_change_step = CompileJSCWithoutChange.name
        yield self.getResults(self.compile_webkit_step)
        yield self.getResults(self.compile_without_change_step)
        rc = yield self.analyzeResults()
        defer.returnValue(rc)

    def ran_out_of_disk_space(self, compile_without_change_result):
        steps_to_check = [self.compile_webkit_step]
        if compile_without_change_result == FAILURE:
            steps_to_check.append(self.compile_without_change_step)
        for step_name in steps_to_check:
            for line in (self.error_logs.get(step_name) or '').splitlines():
                if self.DISK_FULL_ERROR in line and 'error' in line.lower():
                    return True
        return False

    @defer.inlineCallbacks
    def analyzeResults(self):
        compile_without_change_result = self.getStepResult(self.compile_without_change_step)

        pr_number = self.getProperty('github.number')

        if self.ran_out_of_disk_space(compile_without_change_result):
            message = 'Ran out of disk space, retrying build'
            self.descriptionDone = message
            yield self.send_email_for_disk_full()
            self.build.workerforbuilder.worker.putInQuarantine()
            self.build.buildFinished([message], RETRY)
            return defer.returnValue(FAILURE)

        if compile_without_change_result == FAILURE:
            if pr_number and self.getProperty('github.base.ref') != 'main':
                message = 'Unable to build WebKit without PR, please check manually'
                self.descriptionDone = message
                self.build.buildFinished([message], FAILURE)
                return defer.returnValue(FAILURE)

            message = 'Unable to build WebKit without PR, retrying build'
            self.descriptionDone = message
            yield self.send_email_for_preexisting_build_failure()
            self.build.buildFinished([message], RETRY)
            return defer.returnValue(FAILURE)

        self.build.results = FAILURE
        sha = self.getProperty('github.head.sha', '')
        message = 'Hash {} for PR {} does not build'.format(sha[:HASH_LENGTH_TO_DISPLAY], pr_number)
        yield self.send_email_for_new_build_failure()

        self.descriptionDone = message
        self.setProperty('build_finish_summary', message)

        self.build.addStepsAfterCurrentStep([BlockPullRequest()])

        return defer.returnValue(FAILURE)

    @defer.inlineCallbacks
    def getResults(self, name):
        step = self.getBuildStepByName(name)
        if not step:
            defer.returnValue(None)
            return

        logs = yield self.master.db.logs.getLogs(step.stepid)
        log = next((log for log in logs if log['name'] == 'errors'), None)
        if not log:
            defer.returnValue(None)
            return

        lastline = int(max(0, log['num_lines'] - 1))
        logLines = yield self.master.db.logs.getLogLines(log['id'], 0, lastline)
        if log['type'] == 's':
            logLines = '\n'.join([line[1:] for line in logLines.splitlines()])

        self.error_logs[name] = logLines
        defer.returnValue(logLines)

    def getStepResult(self, step_name):
        for step in self.build.executedSteps:
            if step.name == step_name:
                return step.results

    def getBuildStepByName(self, step_name):
        for step in self.build.executedSteps:
            if step.name == step_name:
                return step
        return None

    def filter_logs_containing_error(self, logs, searchString='rror:', max_num_lines=10):
        if not logs:
            return None
        filtered_logs = []
        for line in logs.splitlines():
            if searchString in line:
                filtered_logs.append(line)
        return '\n'.join(filtered_logs[-max_num_lines:])

    @defer.inlineCallbacks
    def send_email_for_new_build_failure(self):
        try:
            pr_number = self.getProperty('github.number', '')
            sha = self.getProperty('github.head.sha', '')[:HASH_LENGTH_TO_DISPLAY]

            if pr_number:
                should_send_email = yield self.should_send_email_for_pr(pr_number, self.getProperty('repository'))
                if not should_send_email:
                    return
            if not (pr_number and sha):
                yield self._addToLog('stderr', 'Unrecognized change type')
                return

            change_string = 'Hash {}'.format(sha)
            change_author, errors = yield GitHub.email_for_owners(self.getProperty('owners', []))
            for error in errors:
                yield self._addToLog('stdio', error)

            if not change_author:
                yield self._addToLog('stderr', 'Unable to determine email address for {} from metadata/contributors.json. Skipping sending email.'.format(self.getProperty('owners', [])))
                return

            builder_name = self.getProperty('buildername', '')
            title = self.getProperty('github.title', '')
            worker_name = self.getProperty('workername', '')
            platform = self.getProperty('platform', '')
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)
            logs = self.error_logs.get(self.compile_webkit_step)
            if platform == 'win':
                logs = self.filter_logs_containing_error(logs, searchString='error ')
            else:
                logs = self.filter_logs_containing_error(logs)

            email_subject = 'Build failure for {}: {}'.format(change_string, title)
            email_text = 'EWS has detected build failure on {}'.format(builder_name)
            if sha:
                repository = self.getProperty('repository')
                email_text += ' while testing <a href="{}">{}</a>'.format(GitHub.commit_url(sha, repository), change_string)
                email_text += ' for <a href="{}">PR #{}</a>.'.format(GitHub.pr_url(pr_number, repository), pr_number)
            email_text += '\n\nFull details are available at: {}\n\nChange author: {}'.format(build_url, change_author)
            if logs:
                logs = logs.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')
                email_text += '\n\nError lines:\n\n<code>{}</code>'.format(logs)
            email_text += '\n\nTo unsubscribe from these notifications or to provide any feedback please email aakash_jain@apple.com'
            yield self._addToLog('stdio', 'Sending email notification to {}'.format(change_author))
            send_email_to_change_author(change_author, email_subject, email_text, self.getProperty('github.head.sha', ''))
        except Exception as e:
            yield self._addToLog('stdio', f'Error in sending email for new build failure: {e}')

    @defer.inlineCallbacks
    def send_email_for_preexisting_build_failure(self):
        try:
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            platform = self.getProperty('platform', '')
            identifier = self.getProperty('identifier', None)
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)
            logs = self.error_logs.get(self.compile_webkit_step)
            if platform == 'win':
                logs = self.filter_logs_containing_error(logs, searchString='error ')
            else:
                logs = self.filter_logs_containing_error(logs)

            email_subject = 'Build failure on trunk on {}'.format(builder_name)
            email_text = f'Failed to build WebKit without change in {build_url}\n\nBuilder: {builder_name}\nWorker: {worker_name}'
            email_text += f'\nIdentifier: {identifier}'
            if logs:
                logs = logs.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')
                email_text += '\n\nError lines:\n\n<code>{}</code>'.format(logs)
            reference = 'preexisting-build-failure-{}-{}'.format(builder_name, date.today().strftime("%Y-%d-%m"))
            send_email_to_bot_watchers(email_subject, email_text, builder_name, reference)
        except Exception as e:
            yield self._addToLog('stdio', f'Error in sending email for build failure: {e}')

    @defer.inlineCallbacks
    def send_email_for_disk_full(self):
        try:
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            build_url = f'{self.master.config.buildbotURL}#/builders/{self.build._builderid}/builds/{self.build.number}'
            email_subject = f'{worker_name} ran out of disk space while building WebKit'
            email_text = f'{worker_name} ran out of disk space while building WebKit.'
            email_text += f'\n\nBuild: {build_url}\n\nBuilder: {builder_name}\n'
            send_email_to_bot_watchers(email_subject, email_text, builder_name, f'disk-full-{worker_name}')
        except Exception as e:
            yield self._addToLog('stdio', f'Error in sending email for disk full: {e}')


class CompileJSC(CompileWebKit):
    name = 'compile-jsc'
    descriptionDone = ['Compiled JSC']
    build_command = ['perl', 'Tools/Scripts/build-jsc']

    @defer.inlineCallbacks
    def run(self):
        self.setProperty('group', 'jsc')
        rc = yield super().run()
        defer.returnValue(rc)

    def getResultSummary(self):
        if self.results == FAILURE:
            return {'step': 'Failed to compile JSC'}
        return shell.Compile.getResultSummary(self)


class CompileJSCWithoutChange(CompileJSC):
    name = 'compile-jsc-without-change'

    def evaluateCommand(self, cmd):
        return shell.Compile.evaluateCommand(self, cmd)


class RunJavaScriptCoreTests(shell.Test, ResultsDBReportMixin, AddToLogMixin, ShellMixin):
    name = 'jscore-test'
    description = ['jscore-tests running']
    descriptionDone = ['jscore-tests']
    flunkOnFailure = True
    jsonFileName = 'jsc_results.json'
    logfiles = {'json': jsonFileName}
    command = ['perl', 'Tools/Scripts/run-javascriptcore-tests', '--no-build', '--no-fail-fast', f'--json-output={jsonFileName}', WithProperties('--%(configuration)s')]
    # We rely on run-jsc-stress-tests to weed out any flaky tests. We also cap
    # the effective timeout to avoid the dreaded "command timed out: 1200
    # seconds without output" with buildbot killing the whole run because of a
    # hanging stress test.
    # NB: The default JSCTEST_hardTimeout is 300s (and is additive, see
    # https://commits.webkit.org/227144@main), so use 800 here to also allow for
    # some slack (run-jsc-stress-test spends some time silently collecting test
    # results before printing out the summary).
    command_extra = ['--treat-failing-as-flaky=0.6,10,200', '--max-timeout', '800']
    prefix = 'jsc_'
    suite = 'javascriptcore-tests'
    results_db_flaky_type = 'WithinStepDirtyTree'
    results_db_stage = 'with-change'
    NUM_FAILURES_TO_DISPLAY_IN_STATUS = 5
    FAILURE_THRESHOLD = 1000

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, sigtermTime=10, timeout=1 * 60 * 60, **kwargs)
        self.binaryFailures = []
        self.stressTestFailures = []
        self.flaky = {}
        self.stressTestFailures_filtered = []
        self.binaryFailures_filtered = []
        self.pre_existing_failures_in_results_db = []
        self.pre_existing_flakes_in_results_db = {}
        self.unsupported_flakes_in_results_db = []
        self.unknown_flakes_in_results_db = []

    @defer.inlineCallbacks
    def run(self):
        self.log_observer_json = logobserver.BufferLogObserver()
        self.addLogObserver('json', self.log_observer_json)
        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)

        # add remotes configuration file path to the command line if needed
        remotesfile = self.getProperty('remotes', False)
        if remotesfile:
            self.command.append(f'--remote-config-file={remotesfile}')

        platform = self.getProperty('platform')
        if platform == 'jsc-only' and remotesfile:
            # FIXME: the bundle copied to the remote should include the testair, testb3, testapi, etc.. binaries
            self.command.extend(['--no-testmasm', '--no-testair', '--no-testb3', '--no-testdfg', '--no-testapi'])

        # Linux bots have currently problems with JSC tests that try to use large amounts of memory.
        # Check: https://bugs.webkit.org/show_bug.cgi?id=175140
        if platform in ('gtk', 'wpe', 'jsc-only'):
            self.command.extend(['--memory-limited', '--verbose'])

        self.command += customBuildFlag(self.getProperty('platform'), self.getProperty('fullPlatform'))
        self.command.extend(self.command_extra)

        if SHOULD_FILTER_LOGS is True:
            self.command = self.shell_command(' '.join(quote(str(c)) for c in self.command) + ' 2>&1 | Tools/Scripts/filter-test-logs jsc')
        rc = yield super().run()
        defer.returnValue(rc)

    @defer.inlineCallbacks
    def runCommand(self, command):
        self.run_started_at = int(time.time())
        yield super().runCommand(command)

        yield self._addToLog('json', '\n')
        logLines = self.log_observer_json.getStdout().rstrip()
        json_text = ''.join([line for line in logLines.splitlines()])
        try:
            jsc_results = json.loads(json_text)
        except Exception as ex:
            yield self._addToLog('stderr', f'ERROR: unable to parse data, exception: {ex}')
            return

        if jsc_results.get('allMasmTestsPassed') is False:
            self.binaryFailures.append('testmasm')
        if jsc_results.get('allAirTestsPassed') is False:
            self.binaryFailures.append('testair')
        if jsc_results.get('allB3TestsPassed') is False:
            self.binaryFailures.append('testb3')
        if jsc_results.get('allDFGTestsPassed') is False:
            self.binaryFailures.append('testdfg')
        if jsc_results.get('allApiTestsPassed') is False:
            self.binaryFailures.append('testapi')
        if jsc_results.get('allLibJSCToolsTestsPassed') is False:
            self.binaryFailures.append('testLibJSCTools')
        flaky = jsc_results.get('flaky') or {}
        # run-javascriptcore-tests builds this from jsc-stress-results/flaky, where 'S' is that file's successful
        # int: nonzero means the retries ended in a pass, zero a test retried to the threshold and still failing.
        self.flaky = {test: info for test, info in flaky.items() if info.get('S')}
        if self.flaky:
            self.setProperty(self.prefix + 'flaky_and_passed', self.flaky)
        results = jsc_results.get('results') or {}
        yield self.report_to_results_db(
            {test: results[test] for test in self.flaky if test in results},
            flaky_type=self.results_db_flaky_type, stage=self.results_db_stage,
        )
        if self.binaryFailures:
            self.setProperty(self.prefix + 'binary_failures', self.binaryFailures)

        self.stressTestFailures = jsc_results.get('stressTestFailures', [])
        if len(self.stressTestFailures) > self.FAILURE_THRESHOLD:
            self.setProperty(self.prefix + 'stress_test_failures', [f'Too many failures: {len(self.stressTestFailures)} jsc tests failed'])
            yield self._addToLog('stderr', f'Too many failures: {len(self.stressTestFailures)} jsc tests failed\n')
            return

        self.setProperty(self.prefix + 'stress_test_failures', self.stressTestFailures)
        if results:
            self.setProperty(self.prefix + 'results', results)
        is_main = self.getProperty('github.base.ref', DEFAULT_BRANCH) == DEFAULT_BRANCH
        if is_main and (self.stressTestFailures or self.binaryFailures):
            yield self.filter_failures_using_results_db(self.stressTestFailures, self.binaryFailures)
            self.setProperty(self.prefix + 'stress_test_failures_filtered', sorted(self.stressTestFailures_filtered))
            self.setProperty(self.prefix + 'binary_failures_filtered', sorted(self.binaryFailures_filtered))
            self.setProperty('results-db_' + self.prefix + 'pre_existing', sorted(self.pre_existing_failures_in_results_db))

    def evaluateCommand(self, cmd):
        platform = self.getProperty('platform')
        rc = super().evaluateCommand(cmd)
        steps_to_add = []
        if SHOULD_FILTER_LOGS is True:
            steps_to_add = [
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
            ]
        if self.countFailures() != 0:
            rc = FAILURE
        if rc == SUCCESS or rc == WARNINGS:
            message = 'Passed JSC tests'
            self.descriptionDone = message
            self.build.results = SUCCESS
        elif ((self.pre_existing_failures_in_results_db or self.pre_existing_flakes_in_results_db) and not self.stressTestFailures_filtered and not self.binaryFailures_filtered):
            message = self.results_db_ignore_message()
            self.descriptionDone = message
            self.build.results = SUCCESS
            self.setProperty('build_summary', message)
            return WARNINGS
        else:
            steps_to_add += [
                RevertAppliedChanges(),
                CleanWorkingDirectory(),
                ValidateChange(verifyPRClosed=False, addURLs=False),
            ]
            if platform == 'wpe':
                steps_to_add.append(InstallWpeDependencies())
            elif platform == 'gtk':
                steps_to_add.append(InstallGtkDependencies())
            else:
                # SetO3OptimizationLevel is only needed by the macOS JSC O3 debug queue (see 305715@main).
                steps_to_add.append(SetO3OptimizationLevel())
            if self.getProperty('rebuild_without_change_on_builder', False):
                steps_to_add.extend([DownloadBuiltProduct(suffix=SUFFIX_WITHOUT_CHANGE), ExtractBuiltProduct()])
            else:
                steps_to_add.append(CompileWebKitWithoutChange() if usesBuildWebKitForJSC(platform) else CompileJSCWithoutChange())
            steps_to_add += [
                ValidateChange(verifyPRClosed=False, addURLs=False),
                KillOldProcesses(),
                RunJSCTestsWithoutChange(),
                AnalyzeJSCTestsResults()
            ]
        self.build.addStepsAfterCurrentStep(steps_to_add)
        return rc

    @defer.inlineCallbacks
    def _check_for_pre_existing_failures(self, tests, filtered_tests, configuration, identifier, has_commit):
        for test in tests[:self.MAX_FAILURES_TO_CHECK_RESULTS_DB]:
            data = yield self.is_test_pre_existing_failure_in_results_db(
                test, configuration=configuration,
                commit=identifier if has_commit else None,
                suite='javascriptcore-tests'
            )
            yield self._addToLog(self.results_db_log_name, f"\n{test}: pass_rate: {data['pass_rate']}, pre-existing-failure={data['is_existing_failure']}\nResponse from results-db: {data['raw_data']}\n{data['logs']}")
            if data['is_existing_failure']:
                self.pre_existing_failures_in_results_db.append(test)
                filtered_tests.remove(test)
            else:
                yield self._addToLog(self.results_db_log_name, f'{test} is not a pre-existing failure, continuing with retry...')

    @defer.inlineCallbacks
    def filter_failures_using_results_db(self, stress_test_failures, binary_failures):
        self.stressTestFailures_filtered = stress_test_failures.copy()
        self.binaryFailures_filtered = binary_failures.copy()

        configuration = self.results_db_query_configuration()

        identifier, has_commit = yield self.resolve_identifier_for_results_db(configuration, bool(stress_test_failures or binary_failures))

        yield self._check_for_pre_existing_failures(stress_test_failures, self.stressTestFailures_filtered, configuration, identifier, has_commit)
        yield self._check_for_pre_existing_failures(binary_failures, self.binaryFailures_filtered, configuration, identifier, has_commit)

        # TODO: Ask for a verdict on binary failures too. AnalyzeJSCTestsResults.report_failure reports
        # only stress failures, so the database holds no binary-test row to match one against.
        checked = stress_test_failures[:self.MAX_FAILURES_TO_CHECK_RESULTS_DB]
        unexplained = {test for test in checked if test in self.stressTestFailures_filtered}
        excused = yield self.pre_existing_flakes_using_results_db(unexplained)
        for test in excused:
            if test in self.stressTestFailures_filtered:
                self.stressTestFailures_filtered.remove(test)

    def getResultSummary(self):
        if self.results != SUCCESS and not self.stressTestFailures_filtered and not self.binaryFailures_filtered and (self.pre_existing_failures_in_results_db or self.pre_existing_flakes_in_results_db):
            return {'step': self.results_db_ignore_message()}
        elif self.results != SUCCESS and (self.stressTestFailures or self.binaryFailures):
            status = ''
            if self.stressTestFailures:
                num_failures = len(self.stressTestFailures)
                pluralSuffix = 's' if num_failures > 1 else ''
                failures_to_display = self.stressTestFailures[:self.NUM_FAILURES_TO_DISPLAY_IN_STATUS]
                status = 'Found {} jsc stress test failure{}: '.format(num_failures, pluralSuffix) + ', '.join(failures_to_display)
                if num_failures > self.NUM_FAILURES_TO_DISPLAY_IN_STATUS:
                    status += ' ...'
            if self.binaryFailures:
                if status:
                    status += ', '
                pluralSuffix = 's' if len(self.binaryFailures) > 1 else ''
                status += 'JSC test binary failure{}: {}'.format(pluralSuffix, ', '.join(self.binaryFailures))

            return {'step': status}
        elif self.results == SUCCESS and self.flaky:
            return {'step': "Passed JSC tests (%d flaky)" % len(self.flaky)}

        return super().getResultSummary()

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


class RunJSCTestsWithoutChange(RunJavaScriptCoreTests):
    results_db_flaky_type = 'WithinStepCleanTree'
    results_db_stage = 'clean-tree'
    name = 'jscore-test-without-change'
    prefix = 'jsc_clean_tree_'
    INCLUDED_FLAKY_VERDICTS = ()

    def evaluateCommand(self, cmd):
        rc = shell.Test.evaluateCommand(self, cmd)
        self.setProperty('clean_tree_run_status', rc)
        return rc


class AnalyzeJSCTestsResults(ResultsDBReportMixin, buildstep.BuildStep, AddToLogMixin):
    name = 'analyze-jsc-tests-results'
    suite = 'javascriptcore-tests'
    description = ['analyze-jsc-test-results']
    descriptionDone = ['analyze-jsc-tests-results']

    @defer.inlineCallbacks
    def run(self):
        stress_failures_with_change = set(self.getProperty('jsc_stress_test_failures', []))
        binary_failures_with_change = set(self.getProperty('jsc_binary_failures', []))
        clean_tree_stress_failures = set(self.getProperty('jsc_clean_tree_stress_test_failures', []))
        clean_tree_binary_failures = set(self.getProperty('jsc_clean_tree_binary_failures', []))
        clean_tree_failures = list(clean_tree_binary_failures) + list(clean_tree_stress_failures)
        clean_tree_failures_string = ', '.join(clean_tree_failures[:self.NUM_FAILURES_TO_DISPLAY])

        flaky_stress_failures_with_change = set(self.getProperty('jsc_flaky_and_passed', {}).keys())
        clean_tree_flaky_stress_failures = set(self.getProperty('jsc_clean_tree_flaky_and_passed', {}).keys())
        flaky_stress_failures = sorted(list(flaky_stress_failures_with_change) + list(clean_tree_flaky_stress_failures))[:self.NUM_FAILURES_TO_DISPLAY]
        flaky_failures_string = ', '.join(flaky_stress_failures)

        yield self._addToLog('stderr', '\nFailures with change: {}'.format(list(binary_failures_with_change) + list(stress_failures_with_change))[:self.NUM_FAILURES_TO_DISPLAY])
        yield self._addToLog('stderr', '\nFlaky Tests with change: {}'.format(', '.join(flaky_stress_failures_with_change)))
        yield self._addToLog('stderr', '\nFailures on clean tree: {}'.format(clean_tree_failures_string))
        yield self._addToLog('stderr', '\nFlaky Tests on clean tree: {}'.format(', '.join(clean_tree_flaky_stress_failures)))

        if (not stress_failures_with_change) and (not binary_failures_with_change):
            # If we've made it here, then jsc-tests and re-run-jsc-tests failed, which means
            # there should have been some test failures. Otherwise there is some unexpected issue.
            clean_tree_run_status = self.getProperty('clean_tree_run_status', FAILURE)
            if clean_tree_run_status in [SUCCESS, WARNINGS]:
                yield self.report_failure(set(), set())
                defer.returnValue(FAILURE)
            # TODO: email EWS admins
            self.retry_build('Unexpected infrastructure issue, retrying build')
            defer.returnValue(RETRY)

        # Only set for builds against the default branch, hence the fallback. After the empty-check
        # above, which needs the raw lists to tell an infrastructure issue from a filtered-away run.
        stress_failures_filtered = self.getProperty('jsc_stress_test_failures_filtered', None)
        if stress_failures_filtered is not None:
            stress_failures_with_change = set(stress_failures_filtered)
        binary_failures_filtered = self.getProperty('jsc_binary_failures_filtered', None)
        if binary_failures_filtered is not None:
            binary_failures_with_change = set(binary_failures_filtered)

        new_stress_failures = stress_failures_with_change - clean_tree_stress_failures
        new_binary_failures = binary_failures_with_change - clean_tree_binary_failures
        self.new_stress_failures_to_display = ', '.join(sorted(list(new_stress_failures))[:self.NUM_FAILURES_TO_DISPLAY])
        self.new_binary_failures_to_display = ', '.join(sorted(list(new_binary_failures))[:self.NUM_FAILURES_TO_DISPLAY])

        if new_stress_failures or new_binary_failures:
            yield self._addToLog('stderr', '\nNew binary failures: {}.\nNew stress test failures: {}\n'.format(self.new_binary_failures_to_display, self.new_stress_failures_to_display))
            yield self.report_failure(new_binary_failures, new_stress_failures)
            defer.returnValue(FAILURE)
        else:
            yield self._addToLog('stderr', '\nNo new failures\n')
            self.build.results = SUCCESS
            self.descriptionDone = 'Passed JSC tests'
            pluralSuffix = 's' if len(clean_tree_failures) > 1 else ''
            message = ''
            if clean_tree_failures:
                message = 'Found {} pre-existing JSC test failure{}: {}'.format(len(clean_tree_failures), pluralSuffix, clean_tree_failures_string)
                for clean_tree_failure in clean_tree_failures[:self.NUM_FAILURES_TO_DISPLAY]:
                    self.send_email_for_pre_existing_failure(clean_tree_failure)
            if len(clean_tree_failures) > self.NUM_FAILURES_TO_DISPLAY:
                message += ' ...'
            if flaky_stress_failures:
                message += ' Found flaky tests: {}'.format(flaky_failures_string)
                for flaky_failure in flaky_stress_failures:
                    self.send_email_for_flaky_failure(flaky_failure)
            self.build.buildFinished([message], SUCCESS)
        defer.returnValue(SUCCESS)

    def retry_build(self, message):
        self.descriptionDone = message
        self.build.buildFinished([message], RETRY)

    @defer.inlineCallbacks
    def report_failure(self, new_binary_failures, new_stress_failures):
        # TODO: Include new_binary_failures, run-javascriptcore-tests:838-839 runs testapi twice under
        # the one 'testapi' key in %reportData, so the second run's result overwrites the first's failure.
        results = self.getProperty('jsc_results', None) or {}
        yield self.report_to_results_db({test: results[test] for test in new_stress_failures if test in results})
        message = ''
        if (not new_binary_failures) and (not new_stress_failures):
            message = 'Found unexpected failure with change'
        if new_binary_failures:
            pluralSuffix = 's' if len(new_binary_failures) > 1 else ''
            message = 'Found {} new JSC binary failure{}: {}'.format(len(new_binary_failures), pluralSuffix, self.new_binary_failures_to_display)
        if new_stress_failures:
            if message:
                message += ', '
            pluralSuffix = 's' if len(new_stress_failures) > 1 else ''
            message += 'Found {} new JSC stress test failure{}: {}'.format(len(new_stress_failures), pluralSuffix, self.new_stress_failures_to_display)
            if len(new_stress_failures) > self.NUM_FAILURES_TO_DISPLAY:
                message += ' ...'

        self.build.results = FAILURE
        self.descriptionDone = message
        self.build.buildFinished([message], FAILURE)

    def send_email_for_flaky_failure(self, test_name):
        try:
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)
            history_url = '{}?suite=javascriptcore-tests&test={}'.format(RESULTS_DB_URL, test_name)

            email_subject = 'Flaky test: {}'.format(test_name)
            email_text = 'Flaky test: {}\n\nBuild: {}\n\nBuilder: {}\n\nWorker: {}\n\nHistory: {}'.format(test_name, build_url, builder_name, worker_name, history_url)
            send_email_to_bot_watchers(email_subject, email_text, builder_name, 'flaky-{}'.format(test_name))
        except Exception as e:
            print('Error in sending email for flaky failure: {}'.format(e))

    def send_email_for_pre_existing_failure(self, test_name):
        try:
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)
            history_url = '{}?suite=javascriptcore-tests&test={}'.format(RESULTS_DB_URL, test_name)

            email_subject = 'Pre-existing test failure: {}'.format(test_name)
            email_text = 'Test {} failed on clean tree run in {}.\n\nBuilder: {}\n\nWorker: {}\n\nHistory: {}'.format(test_name, build_url, builder_name, worker_name, history_url)
            send_email_to_bot_watchers(email_subject, email_text, builder_name, 'preexisting-{}'.format(test_name))
        except Exception as e:
            print('Error in sending email for pre-existing failure: {}'.format(e))


class CleanBuild(shell.Compile):
    name = 'delete-WebKitBuild-directory'
    logEnviron = False
    description = ['deleting WebKitBuild directory']
    descriptionDone = ['Deleted WebKitBuild directory']
    command = ['python3', 'Tools/CISupport/clean-build', WithProperties('--platform=%(fullPlatform)s'), WithProperties('--%(configuration)s')]


class KillOldProcesses(shell.Compile):
    name = 'kill-old-processes'
    description = ['killing old processes']
    descriptionDone = ['Killed old processes']
    command = ['python3', 'Tools/CISupport/kill-old-processes', 'buildbot']

    def __init__(self, **kwargs):
        super().__init__(timeout=2 * 60, logEnviron=False, **kwargs)

    def evaluateCommand(self, cmd):
        rc = super().evaluateCommand(cmd)
        if rc in [FAILURE, EXCEPTION]:
            self.build.buildFinished(['Failed to kill old processes, retrying build'], RETRY)
        return rc

    def getResultSummary(self):
        if self.results in [FAILURE, EXCEPTION]:
            return {'step': 'Failed to kill old processes'}
        return super().getResultSummary()


class TriggerCrashLogSubmission(shell.Compile):
    name = 'trigger-crash-log-submission'
    description = ['triggering crash log submission']
    descriptionDone = ['Triggered crash log submission']
    haltOnFailure = False
    flunkOnFailure = False
    command = ['python3', 'Tools/CISupport/trigger-crash-log-submission']

    def __init__(self, **kwargs):
        super().__init__(timeout=60, logEnviron=False, **kwargs)

    def getResultSummary(self):
        if self.results in [FAILURE, EXCEPTION]:
            return {'step': 'Failed to trigger crash log submission'}
        return super().getResultSummary()


class WaitForCrashCollection(shell.Compile):
    name = 'wait-for-crash-collection'
    description = ['waiting-for-crash-collection-to-quiesce']
    descriptionDone = ['Crash collection has quiesced']
    haltOnFailure = False
    flunkOnFailure = False
    command = ['python3', 'Tools/CISupport/wait-for-crash-collection', '--timeout', str(5 * 60)]

    def __init__(self, **kwargs):
        super().__init__(timeout=6 * 60, logEnviron=False, **kwargs)

    def getResultSummary(self):
        if self.results in [FAILURE, EXCEPTION]:
            return {'step': 'Crash log collection process still running'}
        return super().getResultSummary()


# `run-webkit-tests -2 -1` runs WebKitTestRunner, then DumpRenderTree, and writes the DumpRenderTree
# results to a wk1/ subdirectory with its own full_results.json. The same test can fail under one
# driver and pass under the other, so WK1 results are kept in their own properties (first_run_wk1_failures,
# ...). Where both drivers' failures are compared as one set, WK1 tests carry WK1_TEST_SUFFIX, so a test
# is only ever matched against results from the same driver.
WK1_TEST_SUFFIX = ' (WK1)'


def tag_wk1_tests(tests):
    return {f'{test}{WK1_TEST_SUFFIX}' for test in tests or []}


def strip_wk1_tag(test):
    return test[:-len(WK1_TEST_SUFFIX)] if test.endswith(WK1_TEST_SUFFIX) else test


def split_wk1_tagged_tests(tests):
    wk2_tests, wk1_tests = set(), set()
    for test in tests:
        if test.endswith(WK1_TEST_SUFFIX):
            wk1_tests.add(strip_wk1_tag(test))
        else:
            wk2_tests.add(test)
    return wk2_tests, wk1_tests


def layout_test_failures_for_run(step, run, use_filtered=False):
    """
    Both drivers' failing tests for `run` ('first_run', 'second_run' or 'clean_tree_run'), WK1 ones tagged.
    With use_filtered, a driver's results-db filtered list replaces its raw list where there is one.
    """
    failures = {}
    for driver_prefix in (f'{run}_', f'{run}_wk1_'):
        tests = step.getProperty(f'{driver_prefix}failures', None) or []
        if use_filtered:
            filtered = step.getProperty(f'{driver_prefix}failures_filtered', None)
            if filtered is not None:
                tests = filtered
        failures[driver_prefix] = set(tests)
    return failures[f'{run}_'] | tag_wk1_tests(failures[f'{run}_wk1_'])


def layout_tests_exceeded_failure_limit(step, results):
    return step.getProperty(f'{results}_exceed_failure_limit', False) or step.getProperty(f'{results}_wk1_exceed_failure_limit', False)


def layout_test_failures_with_change(step, use_filtered=False):
    return layout_test_failures_for_run(step, 'first_run', use_filtered) | layout_test_failures_for_run(step, 'second_run', use_filtered)


class RunWebKitTests(shell.Test, ResultsDBReportMixin, AddToLogMixin, ShellMixin):
    name = 'layout-tests'
    description = ['layout-tests running']
    descriptionDone = ['layout-tests']
    resultDirectory = 'layout-test-results'
    jsonFileName = 'layout-test-results/full_results.json'
    logfiles = {'json': jsonFileName}
    wk1JsonFileName = 'layout-test-results/wk1/full_results.json'
    wk1_json_log_name = 'json-wk1'
    test_failures_log_name = 'test-failures'
    results_db_flavor = 'wk2'
    suite = 'layout-tests'
    prefix = 'first_run_'
    ENABLE_GUARD_MALLOC = False
    ENABLE_ADDITIONAL_ARGUMENTS = True
    EXIT_AFTER_FAILURES = '60'
    MAX_FAILURES_TO_CHECK_RESULTS_DB = 60
    STRESS_MODE = False
    command = ['python3', 'Tools/Scripts/run-webkit-tests',
               '--no-build',
               '--no-show-results',
               '--no-new-test-results',
               '--clobber-old-results',
               WithProperties('--%(configuration)s')]

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, timeout=5.5 * 60 * 60, **kwargs)
        self.incorrectLayoutLines = []
        self.failing_tests_filtered = []
        self.pre_existing_failures_in_results_db = []
        self.pre_existing_flakes_in_results_db = {}
        self.unsupported_flakes_in_results_db = []
        self.unknown_flakes_in_results_db = []
        self.tests_modified_by_change = []
        self.layout_test_driver = None
        self.log_observer_json_wk1 = None
        self.wk1_results_db_verdicts = None
        # Failures, WK1 ones tagged, that had to be left unchecked against the results database
        # (e.g. that driver's run hit the failure limit), so they can never be excused.
        self.failures_not_checked_in_results_db = []

    def doStepIf(self, step):
        if self.getProperty('buildername', '').lower() != 'merge-queue':
            return True
        # The merge queue only builds and tests changes that can affect its port, and doesn't repeat what mac-wk2 already passed.
        return bool(self.getProperty('build_relevant', True)) and not self.getProperty('passed_mac_wk2')

    def runs_wk1_in_subdirectory(self):
        if not self.ENABLE_ADDITIONAL_ARGUMENTS:
            return False
        additional_arguments = self.getProperty('additionalArguments') or []
        # Only these literal flags, as the queues pass them in config.json, are recognized. Any other
        # way of selecting the drivers leaves the WK1 results unread.
        runs_wk1 = '-1' in additional_arguments or '--dump-render-tree' in additional_arguments
        runs_wk2 = '-2' in additional_arguments or '--webkit-test-runner' in additional_arguments or self.layout_test_driver == 'WebKitTestRunner'
        return runs_wk1 and runs_wk2

    def setLayoutTestCommand(self):
        platform = self.getProperty('platform')
        self.command += customBuildFlag(platform, self.getProperty('fullPlatform'))

        if self.layout_test_driver == 'DumpRenderTree':
            self.command += ['-1']
        elif self.layout_test_driver == 'WebKitTestRunner':
            self.command += ['-2']

        self.command += ['--results-directory', self.resultDirectory]
        self.command += ['--debug-rwt-logging']

        if GitHub.NO_FAILURE_LIMITS_LABEL in self.getProperty('github_labels', []):
            self.command += ['--no-retry']
            self.maxTime = 60 * 90
        else:
            if self.EXIT_AFTER_FAILURES is not None:
                self.command += ['--exit-after-n-failures', f'{self.EXIT_AFTER_FAILURES}']
            if not self.STRESS_MODE:
                self.command += ['--skip-failing-tests']
            else:
                self.command += ['--skipped', 'always']

        if platform in ['gtk', 'wpe']:
            self.command += ['--enable-core-dumps-nolimit']

        additionalArguments = self.getProperty('additionalArguments')
        if additionalArguments and self.ENABLE_ADDITIONAL_ARGUMENTS:
            self.command += additionalArguments

        if self.ENABLE_GUARD_MALLOC:
            self.command += ['--guard-malloc']

    def buildCommandKwargs(self, warnings):
        result = super().buildCommandKwargs(warnings)
        if self.maxTime:
            result['maxTime'] = self.maxTime
        return result

    @defer.inlineCallbacks
    def run(self, BufferLogObserverClass=logobserver.BufferLogObserver):
        self.log_observer = BufferLogObserverClass(wantStderr=True)
        self.addLogObserver('stdio', self.log_observer)
        self.log_observer_json = logobserver.BufferLogObserver()
        self.addLogObserver('json', self.log_observer_json)
        self.setLayoutTestCommand()
        if self.runs_wk1_in_subdirectory():
            # A missing file just leaves the log empty, e.g. when the WK2 pass stopped at the
            # failure limit and run-webkit-tests never started the WK1 one.
            self.logfiles = {**self.logfiles, self.wk1_json_log_name: self.wk1JsonFileName}
            self.log_observer_json_wk1 = logobserver.BufferLogObserver()
            self.addLogObserver(self.wk1_json_log_name, self.log_observer_json_wk1)

        # Only the step that starts a run labels the build: every queue reruns with
        # ReRunWebKitTests, so a wk1 queue would relabel itself wk2 halfway through.
        if self.results_db_flavor:
            self.setProperty('flavor', self.results_db_flavor)

        if SHOULD_FILTER_LOGS is True:
            self.command = self.shell_command(' '.join(quote(str(c)) for c in self.command) + ' 2>&1 | Tools/Scripts/filter-test-logs layout')
        rc = yield super().run()
        defer.returnValue(rc)

    # FIXME: This will break if run-webkit-tests changes its default log formatter.
    nrwt_log_message_regexp = re.compile(r'\d{2}:\d{2}:\d{2}(\.\d+)?\s+\d+\s+(?P<message>.*)')

    def _strip_python_logging_prefix(self, line):
        match_object = self.nrwt_log_message_regexp.match(line)
        if match_object:
            return match_object.group('message')
        return line

    def _parseRunWebKitTestsOutput(self, logText):
        incorrectLayoutLines = []
        expressions = [
            ('flakes', re.compile(r'Unexpected flakiness.+\((\d+)\)')),
            ('new passes', re.compile(r'Expected to .+, but passed:\s+\((\d+)\)')),
            ('missing results', re.compile(r'Regressions: Unexpected missing results\s+\((\d+)\)')),
            ('failures', re.compile(r'Regressions: Unexpected.+\((\d+)\)')),
        ]
        testFailures = {}
        failed_results_upload = False

        for line in logText.splitlines():
            if line.find('Exiting early') >= 0 or line.find('leaks found') >= 0:
                incorrectLayoutLines.append(self._strip_python_logging_prefix(line))
                continue
            if line.find(FAILED_RESULTS_UPLOAD_MESSAGE) >= 0:
                failed_results_upload = True
                continue
            for name, expression in expressions:
                match = expression.search(line)

                if match:
                    testFailures[name] = testFailures.get(name, 0) + int(match.group(1))
                    break

                # FIXME: Parse file names and put them in results

        for name in testFailures:
            incorrectLayoutLines.append(str(testFailures[name]) + ' ' + name)
        if failed_results_upload:
            incorrectLayoutLines.append('results upload failed')

        self.incorrectLayoutLines = incorrectLayoutLines

    @defer.inlineCallbacks
    def runCommand(self, command):
        self.run_started_at = int(time.time())
        yield super().runCommand(command)

        yield self._addToLog('json', '\n')
        logText = self.log_observer.getStdout() + self.log_observer.getStderr()
        logTextJson = self.log_observer_json.getStdout().rstrip()

        first_results = LayoutTestFailures.results_from_string(logTextJson)
        should_check_results_db = self.should_check_results_db()

        if first_results:
            self.setProperty('first_results_exceed_failure_limit', first_results.did_exceed_test_failure_limit)
            self.setProperty('first_run_failures', sorted(first_results.failing_tests))
            self.setProperty('first_run_flakies', sorted(first_results.flaky_results))
            self.setProperty('first_run_results', first_results.results)

            if first_results.failing_tests:
                yield self._addToLog(self.test_failures_log_name, '\n'.join(first_results.failing_tests))

            if should_check_results_db and first_results.failing_tests and not first_results.did_exceed_test_failure_limit:
                yield self.filter_failures_using_results_db(first_results.failing_tests)
                self.setProperty('first_run_failures_filtered', sorted(self.failing_tests_filtered))
                self.setProperty('results-db_' + self.prefix + 'pre_existing', sorted(self.pre_existing_failures_in_results_db))
            else:
                self.failures_not_checked_in_results_db += first_results.failing_tests

            yield self.report_to_results_db(first_results.flaky_results, flaky_type='WithinStepDirtyTree', stage='first-run')

        yield self.process_wk1_results('first_run', 'first_results', stage='first-run', flaky_type='WithinStepDirtyTree', check_results_db=should_check_results_db)
        self._parseRunWebKitTestsOutput(logText)

    @defer.inlineCallbacks
    def process_wk1_results(self, run, results, stage, flaky_type, check_results_db=False, keep_results=True):
        """
        The WK1 counterpart of the full_results.json handling in runCommand(): records this run's
        DumpRenderTree results as `{run}_wk1_*` properties, and checks its failures against the
        results database under the wk1 flavor. Returns None when this run has no WK1 results.
        """
        if not self.log_observer_json_wk1:
            return None
        yield self._addToLog(self.wk1_json_log_name, '\n')
        wk1_results = LayoutTestFailures.results_from_string(self.log_observer_json_wk1.getStdout().rstrip())
        if not wk1_results:
            yield self._addToLog(self.wk1_json_log_name, f'No WK1 results for {run}: wk1/full_results.json is missing or unreadable, e.g. because the WK2 run stopped at the failure limit before DumpRenderTree started\n')
            return None

        self.setProperty(f'{results}_wk1_exceed_failure_limit', wk1_results.did_exceed_test_failure_limit)
        self.setProperty(f'{run}_wk1_failures', sorted(wk1_results.failing_tests))
        self.setProperty(f'{run}_wk1_flakies', sorted(wk1_results.flaky_results))
        if keep_results:
            self.setProperty(f'{run}_wk1_results', wk1_results.results)

        if wk1_results.failing_tests:
            yield self._addToLog(f'{self.test_failures_log_name}-wk1', '\n'.join(sorted(wk1_results.failing_tests)))
            if check_results_db and not wk1_results.did_exceed_test_failure_limit:
                with self.overriding_results_db_flavor('wk1'):
                    verdicts = yield self.results_db_verdicts_for(wk1_results.failing_tests)
                self.wk1_results_db_verdicts = verdicts
                self.set_flaky_verdict_properties(verdicts.flakiness, f'{self.prefix}wk1_')
                self.setProperty(f'{run}_wk1_failures_filtered', sorted(verdicts.failing_tests_filtered))
                self.setProperty(f'results-db_{self.prefix}wk1_pre_existing', sorted(verdicts.pre_existing_failures))
            else:
                self.failures_not_checked_in_results_db += sorted(tag_wk1_tests(wk1_results.failing_tests))

        with self.overriding_results_db_flavor('wk1'):
            yield self.report_to_results_db(wk1_results.flaky_results, flaky_type=flaky_type, stage=stage)
        return wk1_results

    def results_db_excused_every_failure(self):
        wk1 = self.wk1_results_db_verdicts
        excused_any = (
            self.pre_existing_failures_in_results_db or self.pre_existing_flakes_in_results_db
            or (wk1 and (wk1.pre_existing_failures or wk1.pre_existing_flakes))
        )
        unexcused_any = self.failing_tests_filtered or (wk1 and wk1.failing_tests_filtered) or self.failures_not_checked_in_results_db
        return bool(excused_any) and not unexcused_any

    def results_db_ignored_tests(self):
        failures, flakes = super().results_db_ignored_tests()
        if wk1 := self.wk1_results_db_verdicts:
            failures += sorted(tag_wk1_tests(wk1.pre_existing_failures))
            flakes += sorted(tag_wk1_tests(wk1.pre_existing_flakes))
        return failures, flakes

    def evaluateResult(self, cmd):
        result = SUCCESS

        if self.incorrectLayoutLines:
            if len(self.incorrectLayoutLines) == 1:
                line = self.incorrectLayoutLines[0]
                if line.find('were new') >= 0 or line.find('was new') >= 0 or line.find(' leak') >= 0:
                    return WARNINGS

            for line in self.incorrectLayoutLines:
                if line.find('flakes') >= 0 or line.find('new passes') >= 0:
                    result = WARNINGS
                elif line.find('missing results') >= 0:
                    return FAILURE
                else:
                    return FAILURE

        if cmd.rc != 0:
            return FAILURE

        return result

    def rerun_step(self):
        return ReRunWebKitTests()

    def evaluateCommand(self, cmd):
        rc = self.evaluateResult(cmd)
        previous_build_summary = self.getProperty('build_summary', '')
        platform = self.getProperty('platform')
        steps_to_add = []

        if SHOULD_FILTER_LOGS is True:
            steps_to_add = [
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
            ]

        if rc == SUCCESS or rc == WARNINGS:
            message = 'Passed layout tests'
            self.descriptionDone = message
            self.build.results = SUCCESS
            if RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE not in previous_build_summary:
                self.setProperty('build_summary', message)
        elif self.results_db_excused_every_failure():
            # All tests that failed this run, under every driver, were pre-existing failures or known flaky in the results database
            message = self.results_db_ignore_message()
            self.descriptionDone = message
            self.build.results = SUCCESS
            self.setProperty('force_build_success', True)
            if RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE not in previous_build_summary:
                self.setProperty('build_summary', message)
            steps_to_add += [ArchiveTestResults(), UploadTestResults()]
            rc = WARNINGS
        else:
            steps_to_add += [
                ArchiveTestResults(),
                UploadTestResults(),
                ExtractTestResults(),
                ValidateChange(verifyPRClosed=False, addURLs=False),
            ]
            if GitHub.NO_FAILURE_LIMITS_LABEL not in self.getProperty('github_labels', []):
                steps_to_add += [
                    KillOldProcesses(),
                    self.rerun_step(),
                ]
            elif platform != 'win':
                steps_to_add += [
                    RevertAppliedChanges(),
                    CleanWorkingDirectory(),
                    ValidateChange(verifyPRClosed=False, addURLs=False)
                ]
                if self.getProperty('rebuild_without_change_on_builder', False):
                    steps_to_add.extend([DownloadBuiltProduct(suffix=SUFFIX_WITHOUT_CHANGE), ExtractBuiltProduct()])
                else:
                    steps_to_add.append(CompileWebKitWithoutChange(retry_build_on_failure=True))

                steps_to_add += [
                    ValidateChange(verifyPRClosed=False, addURLs=False),
                    KillOldProcesses(),
                    RunWebKitTestsWithoutChange(),
                ]
        self.build.addStepsAfterCurrentStep(steps_to_add)

        return rc

    def getResultSummary(self):
        status = self.name

        if self.results != SUCCESS:
            if self.results_db_excused_every_failure():
                return {'step': self.results_db_ignore_counts_message()}
            if self.incorrectLayoutLines:
                status = ' '.join(self.incorrectLayoutLines)
                return {'step': status}
        if self.results == SKIPPED:
            return {'step': 'Skipped layout-tests'}

        return super().getResultSummary()


class RunWebKitTestsInStressMode(RunWebKitTests):
    reports_to_results_db = False
    results_db_flavor = None
    name = 'run-layout-tests-in-stress-mode'
    suffix = 'stress-mode'
    EXIT_AFTER_FAILURES = '10'
    # The queue's test paths and exclusions are not repeated: the tests to stress are listed explicitly,
    # and a path such as imported/w3c/web-platform-tests would add its whole directory to the run.
    # The child process count still applies, see setLayoutTestCommand.
    ENABLE_ADDITIONAL_ARGUMENTS = False
    STRESS_MODE = True
    FAILURE_MSG_IN_STRESS_MODE = 'Found test failures in stress mode'
    BLOCK_PULL_REQUEST_ON_FAILURE = True

    def __init__(self, num_iterations=100, layout_test_class=RunWebKitTests):
        self.num_iterations = num_iterations
        self.layout_test_class = layout_test_class
        super().__init__()

    @staticmethod
    def child_processes_arguments(additional_arguments):
        """Extracts --child-processes (with attached or separate value) from a queue's additionalArguments."""
        result = []
        arguments = list(additional_arguments or [])
        index = 0
        while index < len(arguments):
            argument = arguments[index]
            index += 1
            if argument.startswith('--child-processes='):
                if argument.partition('=')[2]:
                    result.append(argument)
            elif argument == '--child-processes' and index < len(arguments):
                if arguments[index] and not arguments[index].startswith('-'):
                    result += [argument, arguments[index]]
                    index += 1
        return result

    def setLayoutTestCommand(self):
        if self.layout_test_class == RunWebKit1Tests:
            self.layout_test_driver = 'DumpRenderTree'
        else:
            self.layout_test_driver = 'WebKitTestRunner'
        RunWebKitTests.setLayoutTestCommand(self)

        self.command += self.child_processes_arguments(self.getProperty('additionalArguments'))
        self.command += ['--iterations', self.num_iterations]
        modified_tests = self.getProperty('modified_tests')
        if modified_tests:
            self.command += modified_tests

    def evaluateCommand(self, cmd):
        rc = self.evaluateResult(cmd)
        steps_to_add = []

        if SHOULD_FILTER_LOGS is True:
            steps_to_add = [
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
            ]

        if rc == SUCCESS or rc == WARNINGS:
            message = 'Passed layout tests'
            self.descriptionDone = message
            self.build.results = SUCCESS
            self.setProperty('build_summary', message)
            self.setProperty('stress_mode_passed', True)
        else:
            self.setProperty('build_summary', self.FAILURE_MSG_IN_STRESS_MODE)
            steps_to_add += [
                ArchiveTestResults(),
                UploadTestResults(identifier=self.suffix),
                ExtractTestResults(identifier=self.suffix),
            ]
            if self.BLOCK_PULL_REQUEST_ON_FAILURE:
                steps_to_add.append(BlockPullRequest())
        self.build.addStepsAfterCurrentStep(steps_to_add)
        return rc

    def doStepIf(self, step):
        return self.getProperty('modified_tests', False)


class RunWebKitTestsInStressGuardmallocMode(RunWebKitTestsInStressMode):
    name = 'run-layout-tests-in-guard-malloc-stress-mode'
    suffix = 'guard-malloc'
    ENABLE_GUARD_MALLOC = True


class RunWebKitTestsInSiteIsolationMode(RunWebKitTestsInStressMode):
    name = 'run-layout-tests-in-site-isolation'
    suffix = 'site-isolation'
    FAILURE_MSG_IN_STRESS_MODE = 'Found test failures in site isolation mode'
    BLOCK_PULL_REQUEST_ON_FAILURE = False

    def __init__(self, layout_test_class=RunWebKitTests):
        self.layout_test_class = layout_test_class
        RunWebKitTests.__init__(self)

    def setLayoutTestCommand(self):
        if self.layout_test_class == RunWebKit1Tests:
            self.layout_test_driver = 'DumpRenderTree'
        else:
            self.layout_test_driver = 'WebKitTestRunner'
        RunWebKitTests.setLayoutTestCommand(self)

        self.command += ['--site-isolation']
        modified_tests = self.getProperty('modified_tests')
        if modified_tests:
            self.command += modified_tests

    def doStepIf(self, step):
        return self.getProperty('modified_tests', False) and self.getProperty('stress_mode_passed', False)


class ReRunWebKitTests(RunWebKitTests):
    name = 're-run-layout-tests'
    results_db_flavor = None
    prefix = 'second_run_'

    def evaluateCommand(self, cmd):
        rc = self.evaluateResult(cmd)
        # Both drivers' failures, WK1 ones tagged, so a test only flakes if it changed under the same driver.
        first_results_did_exceed_test_failure_limit = layout_tests_exceeded_failure_limit(self, 'first_results')
        first_results_failing_tests = layout_test_failures_for_run(self, 'first_run')
        second_results_did_exceed_test_failure_limit = layout_tests_exceeded_failure_limit(self, 'second_results')
        second_results_failing_tests = layout_test_failures_for_run(self, 'second_run')
        # FIXME: here it can be a good idea to also use the info from second_run_flakies and first_run_flakies
        tests_that_consistently_failed = first_results_failing_tests.intersection(second_results_failing_tests)
        flaky_failures = first_results_failing_tests.union(second_results_failing_tests) - first_results_failing_tests.intersection(second_results_failing_tests)
        num_flaky_failures = len(flaky_failures)
        flaky_failures = sorted(list(flaky_failures))[:self.NUM_FAILURES_TO_DISPLAY]
        flaky_failures_string = ', '.join(flaky_failures)
        previous_build_summary = self.getProperty('build_summary', '')
        platform = self.getProperty('platform')
        steps_to_add = []

        if SHOULD_FILTER_LOGS is True:
            steps_to_add = [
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
            ]

        if rc == SUCCESS or rc == WARNINGS:
            message = 'Passed layout tests'
            self.descriptionDone = message
            self.build.results = SUCCESS
            if (not first_results_did_exceed_test_failure_limit) and flaky_failures:
                pluralSuffix = 's' if len(flaky_failures) > 1 else ''
                message = 'Found flaky test{}: {}'.format(pluralSuffix, flaky_failures_string)
                for flaky_failure in flaky_failures:
                    self.send_email_for_flaky_failure(flaky_failure)
            if RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE not in previous_build_summary:
                self.setProperty('build_summary', message)
            self.build.addStepsAfterCurrentStep(steps_to_add)
        elif self.results_db_excused_every_failure():
            # All tests that failed this run, under every driver, were pre-existing failures or known flaky in the results database
            message = self.results_db_ignore_message()
            self.descriptionDone = message
            self.build.results = SUCCESS
            self.setProperty('force_build_success', True)
            if RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE not in previous_build_summary:
                self.setProperty('build_summary', message)
            steps_to_add += [ArchiveTestResults(), UploadTestResults(identifier='rerun')]
            self.build.addStepsAfterCurrentStep(steps_to_add)
            return WARNINGS
        else:
            if (first_results_failing_tests and second_results_failing_tests and len(tests_that_consistently_failed) == 0
                    and num_flaky_failures <= 10
                    and not first_results_did_exceed_test_failure_limit and not second_results_did_exceed_test_failure_limit):
                # This means that test failures in first and second run were different and limited.
                pluralSuffix = 's' if len(flaky_failures) > 1 else ''
                message = 'Found flaky test{} in re-run: {}'.format(pluralSuffix, flaky_failures_string)
                for flaky_failure in flaky_failures:
                    self.send_email_for_flaky_failure(flaky_failure)
                self.descriptionDone = message
                self.build.results = SUCCESS
                if RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE not in previous_build_summary:
                    self.setProperty('build_summary', message)
                steps_to_add += [ArchiveTestResults(), UploadTestResults(identifier='rerun'), ExtractTestResults(identifier='rerun')]
                self.build.addStepsAfterCurrentStep(steps_to_add)
                return WARNINGS

            # The significant additional build time isn't worth it on Windows, we'd rather
            # the worker start on another job in the queue.
            if platform not in ('win',):
                steps_to_add += [
                    ArchiveTestResults(),
                    UploadTestResults(identifier='rerun'),
                    ExtractTestResults(identifier='rerun'),
                    RevertAppliedChanges(),
                    CleanWorkingDirectory(),
                    ValidateChange(verifyPRClosed=False, addURLs=False),
                ]
                if self.getProperty('rebuild_without_change_on_builder', False):
                    steps_to_add.extend([DownloadBuiltProduct(suffix=SUFFIX_WITHOUT_CHANGE), ExtractBuiltProduct()])
                else:
                    steps_to_add.append(CompileWebKitWithoutChange(retry_build_on_failure=True))

                steps_to_add += [
                    ValidateChange(verifyPRClosed=False, addURLs=False),
                    KillOldProcesses(),
                    RunWebKitTestsWithoutChange()
                ]
                self.build.addStepsAfterCurrentStep(steps_to_add)
        return rc

    @defer.inlineCallbacks
    def runCommand(self, command):
        self.run_started_at = int(time.time())
        yield shell.Test.runCommand(self, command)

        yield self._addToLog('json', '\n')
        logText = self.log_observer.getStdout() + self.log_observer.getStderr()
        logTextJson = self.log_observer_json.getStdout().rstrip()

        second_results = LayoutTestFailures.results_from_string(logTextJson)
        should_check_results_db = self.should_check_results_db()

        if second_results:
            self.setProperty('second_results_exceed_failure_limit', second_results.did_exceed_test_failure_limit)
            self.setProperty('second_run_failures', sorted(second_results.failing_tests))
            self.setProperty('second_run_flakies', sorted(second_results.flaky_results))
            self.setProperty('second_run_results', second_results.results)
            if second_results.failing_tests:
                yield self._addToLog(self.test_failures_log_name, '\n'.join(second_results.failing_tests))

            if should_check_results_db and second_results.failing_tests and not second_results.did_exceed_test_failure_limit:
                yield self.filter_failures_using_results_db(second_results.failing_tests)
                self.setProperty('second_run_failures_filtered', sorted(self.failing_tests_filtered))
                self.setProperty('results-db_' + self.prefix + 'pre_existing', sorted(self.pre_existing_failures_in_results_db))
            else:
                self.failures_not_checked_in_results_db += second_results.failing_tests

            yield self.report_to_results_db(second_results.flaky_results, flaky_type='WithinStepDirtyTree', stage='second-run')

            # A test failing one of the two runs and passing the other flaked across the steps.
            if (first_run_failures := self.getProperty('first_run_failures', None)) is not None:
                if self.getProperty('first_results_exceed_failure_limit', False) or second_results.did_exceed_test_failure_limit:
                    yield self._addToLog(self.results_db_log_name, 'A run exceeded the failure limit, so the two runs are not comparable\n')
                else:
                    unique_fails = set(first_run_failures) ^ set(second_results.failing_tests)
                    results = self.merged_results(unique_fails, {'first-run': 'first_run_results', 'second-run': 'second_run_results'})
                    yield self.report_to_results_db(results, flaky_type='BetweenStepsDirtyTree')

        second_wk1_results = yield self.process_wk1_results('second_run', 'second_results', stage='second-run', flaky_type='WithinStepDirtyTree', check_results_db=should_check_results_db)
        if second_wk1_results and (first_run_wk1_failures := self.getProperty('first_run_wk1_failures', None)) is not None:
            if self.getProperty('first_results_wk1_exceed_failure_limit', False) or second_wk1_results.did_exceed_test_failure_limit:
                yield self._addToLog(self.results_db_log_name, 'A WK1 run exceeded the failure limit, so the two WK1 runs are not comparable\n')
            else:
                unique_fails = set(first_run_wk1_failures) ^ set(second_wk1_results.failing_tests)
                results = self.merged_results(unique_fails, {'first-run': 'first_run_wk1_results', 'second-run': 'second_run_wk1_results'})
                with self.overriding_results_db_flavor('wk1'):
                    yield self.report_to_results_db(results, flaky_type='BetweenStepsDirtyTree')
        self._parseRunWebKitTestsOutput(logText)

    def send_email_for_flaky_failure(self, test_name):
        try:
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            test_url = '{}{}'.format(LAYOUT_TESTS_URL, strip_wk1_tag(test_name))
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)
            history_url = '{}?suite=layout-tests&test={}'.format(RESULTS_DB_URL, strip_wk1_tag(test_name))

            email_subject = 'Flaky test: {}'.format(test_name)
            email_text = 'Test <a href="{}">{}</a> flaked in {}\n\nBuilder: {}'.format(test_url, test_name, build_url, builder_name)
            email_text = 'Flaky test: <a href="{}">{}</a>\n\nBuild: {}\n\nBuilder: {}\n\nWorker: {}\n\nHistory: {}'.format(test_url, test_name, build_url, builder_name, worker_name, history_url)
            send_email_to_bot_watchers(email_subject, email_text, builder_name, 'flaky-{}'.format(test_name))
        except Exception as e:
            # Catching all exceptions here to ensure that failure to send email doesn't impact the build
            print('Error in sending email for flaky failures: {}'.format(e))


class RunWebKitTestsWithoutChange(RunWebKitTests):
    name = 'run-layout-tests-without-change'
    results_db_flavor = None

    @defer.inlineCallbacks
    def run(self):
        api_key = os.getenv(RESULTS_SERVER_API_KEY)
        if api_key:
            self.env[RESULTS_SERVER_API_KEY] = api_key
        else:
            yield self._addToLog('stdio', 'No API key for {} found'.format(RESULTS_DB_URL))
        rc = yield super().run()
        defer.returnValue(rc)

    def evaluateCommand(self, cmd):
        rc = shell.Test.evaluateCommand(self, cmd)
        steps_to_add = []

        if SHOULD_FILTER_LOGS is True:
            steps_to_add = [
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
            ]
        steps_to_add += [ArchiveTestResults(), UploadTestResults(identifier='clean-tree')]
        if rc not in (SUCCESS, WARNINGS):
            steps_to_add.append(ExtractTestResults(identifier='clean-tree'))
        steps_to_add.append(AnalyzeLayoutTestsResults())
        self.build.addStepsAfterCurrentStep(steps_to_add)
        self.setProperty('clean_tree_run_status', rc)
        return rc

    @defer.inlineCallbacks
    def runCommand(self, command):
        self.run_started_at = int(time.time())
        yield shell.Test.runCommand(self, command)

        yield self._addToLog('json', '\n')
        logText = self.log_observer.getStdout() + self.log_observer.getStderr()
        logTextJson = self.log_observer_json.getStdout().rstrip()

        clean_tree_results = LayoutTestFailures.results_from_string(logTextJson)

        if clean_tree_results:
            self.setProperty('clean_tree_results_exceed_failure_limit', clean_tree_results.did_exceed_test_failure_limit)
            self.setProperty('clean_tree_run_failures', clean_tree_results.failing_tests)
            self.setProperty('clean_tree_run_flakies', sorted(clean_tree_results.flaky_results))
            self.setProperty('clean_tree_run_results', clean_tree_results.results)
            if clean_tree_results.failing_tests:
                yield self._addToLog(self.test_failures_log_name, '\n'.join(clean_tree_results.failing_tests))

            yield self.report_to_results_db(clean_tree_results.flaky_results, flaky_type='WithinStepCleanTree', stage='clean-tree')

        yield self.process_wk1_results('clean_tree_run', 'clean_tree_results', stage='clean-tree', flaky_type='WithinStepCleanTree', keep_results=False)
        self._parseRunWebKitTestsOutput(logText)

    def setLayoutTestCommand(self):
        super().setLayoutTestCommand()
        if CURRENT_HOSTNAME in EWS_BUILD_HOSTNAMES and self.getProperty('github.base.ref', DEFAULT_BRANCH) == DEFAULT_BRANCH:
            self.command += [
                '--builder-name', self.getProperty('buildername', ''),
                '--build-number', self.getProperty('buildnumber', ''),
                '--buildbot-worker', self.getProperty('workername', ''),
                '--buildbot-master', CURRENT_HOSTNAME,
                '--report', RESULTS_DB_URL,
            ]


        # In order to speed up testing, on the step that retries running the layout tests without change
        # only run the subset of tests that failed on the previous steps.
        # But only do that if the previous steps didn't exceed the test failure limit
        # Also pass '--skipped=always' to avoid running a test that is skipped on the clean tree and that
        # the change removed from the TestExpectations file meanwhile it still fails with the change (so
        # it is passed as an argument on the command-line)
        # The flag '--skip-failing-tests' that is passed by default (in combination with '--skipped=always')
        # avoids running tests marked as failing on the Expectation files even when those are passed as arguments.
        # On a queue running both drivers, a test failing under either one is passed, and runs under both.
        if not layout_tests_exceeded_failure_limit(self, 'first_results') and not layout_tests_exceeded_failure_limit(self, 'second_results'):
            # Skip tests that results-db already flagged as pre-existing (use the filtered lists); the
            # analysis step ignores them anyways, so re-running them on the clean tree is wasted work.
            failed_tests_with_change = layout_test_failures_with_change(self, use_filtered=True)
            list_failed_tests_with_change = sorted({strip_wk1_tag(test) for test in failed_tests_with_change})
            if list_failed_tests_with_change:
                positional_test_paths = self.positional_test_paths_from_additional_arguments()
                if positional_test_paths:
                    self.command = [argument for argument in self.command if argument not in positional_test_paths]
                self.command += ['--skipped=always'] + list_failed_tests_with_change

    def positional_test_paths_from_additional_arguments(self) -> list[str]:
        if not self.ENABLE_ADDITIONAL_ARGUMENTS:
            return []
        additional_arguments = self.getProperty('additionalArguments') or []
        positional_test_paths = []
        skip_next_argument = False
        for argument in additional_arguments:
            if skip_next_argument:
                skip_next_argument = False
                continue
            if argument.startswith('-'):
                if argument == '--exclude-tests':
                    skip_next_argument = True
                continue
            positional_test_paths.append(argument)
        return positional_test_paths


class SiteIsolationResultsDBMixin(object):
    # Precedes ReRunWebKitTests in the MRO so a rerun keeps this flavor instead of inheriting None.
    results_db_flavor = 'site-isolation'


class RunWebKitTestsEWSSiteIsolation(SiteIsolationResultsDBMixin, RunWebKitTests):
    name = 'layout-tests-site-isolation'

    def rerun_step(self):
        return ReRunWebKitTestsEWSSiteIsolation()


class ReRunWebKitTestsEWSSiteIsolation(SiteIsolationResultsDBMixin, ReRunWebKitTests):
    name = 're-run-layout-tests-site-isolation'


class AnalyzeLayoutTestsResults(ResultsDBReportMixin, buildstep.BuildStep, AddToLogMixin, GitHubMixin):
    name = 'analyze-layout-tests-results'
    suite = 'layout-tests'
    MAX_FAILURES_TO_CHECK_RESULTS_DB = RunWebKitTests.MAX_FAILURES_TO_CHECK_RESULTS_DB
    description = ['analyze-layout-test-results']
    descriptionDone = ['analyze-layout-tests-results']

    def send_email_for_infrastructure_issue(self, infrastructure_issue_text):
        try:
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            pr_number = self.getProperty('github.number')
            sha = self.getProperty('github.head.sha', '')[:HASH_LENGTH_TO_DISPLAY]
            owners = self.getProperty('owners', [])
            author = owners[0] if owners else '?'
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)
            email_subject = f'Infrastructure issue at {builder_name}'
            email_text = f'The following infrastructure issue happened at:\n\n'
            email_text += f'    - Build : <a href="{build_url}">{build_url}</a>\n'
            email_text += f'    - Builder : {builder_name}\n'
            email_text += f'    - Worker : {worker_name}\n'
            email_text += f'    - PR: {pr_number}, Hash: {sha}, By: {author}\n'
            email_text += f'    - Issue: {infrastructure_issue_text}\n'
            send_email_to_bot_watchers(email_subject, email_text, builder_name, f'infrastructure-{builder_name}')
        except Exception as e:
            print(f'Error in sending email for infrastructure issue: {e}')

    @defer.inlineCallbacks
    def report_failure(self, new_failures=None, exceed_failure_limit=False, failure_message=''):
        self.build.results = FAILURE
        if not new_failures:
            message = 'Found unexpected failure with change' if not failure_message else failure_message
        else:
            wk2_new_failures, wk1_new_failures = split_wk1_tagged_tests(new_failures)
            self.setProperty('new_failures_introduced_by_change', sorted(wk2_new_failures))
            if wk1_new_failures:
                self.setProperty('new_wk1_failures_introduced_by_change', sorted(wk1_new_failures))
            runs = {
                'first-run': 'first_run_results',
                'second-run': 'second_run_results',
                'redtree-with-change': 'with_change_repeat_results',
            }
            yield self.report_to_results_db(self.merged_results(wk2_new_failures, runs))
            if wk1_new_failures:
                with self.overriding_results_db_flavor('wk1'):
                    yield self.report_to_results_db(self.merged_results(wk1_new_failures, {'first-run': 'first_run_wk1_results', 'second-run': 'second_run_wk1_results'}))

            pluralSuffix = 's' if len(new_failures) > 1 else ''
            if exceed_failure_limit:
                message = 'Failure limit exceeded. Found at least'
            else:
                message = 'Found'
            new_failures_string = ' '.join(sorted(new_failures)[:self.NUM_FAILURES_TO_DISPLAY])
            message += ' {} new test failure{}: {}'.format(len(new_failures), pluralSuffix, new_failures_string)
            if len(new_failures) > self.NUM_FAILURES_TO_DISPLAY:
                message += ' ...'
            yield self.send_email_for_new_test_failures(new_failures, exceed_failure_limit)
        self.descriptionDone = message
        self.setProperty('build_finish_summary', message)

        self.build.addStepsAfterCurrentStep([BlockPullRequest()])
        defer.returnValue(FAILURE)

    def report_pre_existing_failures(self, clean_tree_failures, flaky_failures, clean_tree_flaky_failures=None):
        self.build.results = SUCCESS
        self.descriptionDone = 'Passed layout tests'
        previous_build_summary = self.getProperty('build_summary', '')
        message = ''
        if clean_tree_failures:
            clean_tree_failures_string = ', '.join(sorted(clean_tree_failures)[:self.NUM_FAILURES_TO_DISPLAY])
            pluralSuffix = 's' if len(clean_tree_failures) > 1 else ''
            message = 'Found {} pre-existing test failure{}: {}'.format(len(clean_tree_failures), pluralSuffix, clean_tree_failures_string)
            if len(clean_tree_failures) > self.NUM_FAILURES_TO_DISPLAY:
                message += ' ...'
            for clean_tree_failure in list(clean_tree_failures)[:self.NUM_FAILURES_TO_DISPLAY]:
                self.send_email_for_pre_existing_failure(clean_tree_failure)

        if flaky_failures:
            flaky_failures_string = ', '.join(sorted(flaky_failures)[:self.NUM_FAILURES_TO_DISPLAY])
            pluralSuffix = 's' if len(flaky_failures) > 1 else ''
            message += ' Found flaky test{}: {}'.format(pluralSuffix, flaky_failures_string)
            if len(flaky_failures) > self.NUM_FAILURES_TO_DISPLAY:
                message += ' ...'
            for flaky_failure in list(flaky_failures)[:self.NUM_FAILURES_TO_DISPLAY]:
                self.send_email_for_flaky_failure(flaky_failure)

        if clean_tree_flaky_failures:
            clean_tree_flaky_failures_string = ', '.join(sorted(clean_tree_flaky_failures)[:self.NUM_FAILURES_TO_DISPLAY])
            pluralSuffix = 's' if len(clean_tree_flaky_failures) > 1 else ''
            message += f' Found test{pluralSuffix} flaky on the clean tree: {clean_tree_flaky_failures_string}'
            if len(clean_tree_flaky_failures) > self.NUM_FAILURES_TO_DISPLAY:
                message += ' ...'
            for clean_tree_flaky_failure in list(clean_tree_flaky_failures)[:self.NUM_FAILURES_TO_DISPLAY]:
                self.send_email_for_flaky_failure(clean_tree_flaky_failure, step_str=RunWebKitTestsWithoutChange.name)

        if RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE not in previous_build_summary:
            self.setProperty('build_summary', message)
        return SUCCESS

    def retry_build(self, message=''):
        if not message:
            message = 'Unable to confirm if test failures are introduced by change, retrying build'
        self.descriptionDone = message

        triggered_by = self.getProperty('triggered_by', None)
        if triggered_by:
            # Trigger parent build so that it can re-build ToT
            schduler_for_current_queue = self.getProperty('scheduler')
            self.build.addStepsAfterCurrentStep([Trigger(
                schedulerNames=triggered_by,
                include_revision=False,
                triggers=[schduler_for_current_queue],
                pull_request=bool(self.getProperty('github.number')),
            )])
            self.setProperty('build_summary', message)
            return SUCCESS
        else:
            self.build.buildFinished([message], RETRY)
            return RETRY

    def _results_failed_different_tests(self, first_results_failing_tests, second_results_failing_tests):
        return first_results_failing_tests != second_results_failing_tests

    def _clean_tree_flakes_matching_failures(self, tests):
        clean_tree_flakies = set(self.getProperty('clean_tree_run_flakies', None) or [])
        clean_tree_results = self.getProperty('clean_tree_run_results', None) or {}
        candidates = {test for test in tests if test in clean_tree_flakies and test in clean_tree_results}
        results_with_change = self.merged_results(candidates, {'first-run': 'first_run_results', 'second-run': 'second_run_results'})

        def failure_types(result):
            return set((result or {}).get('actual', '').split()) - {'PASS'}

        excused = set()
        for test in candidates:
            types_with_change = failure_types(results_with_change.get(test))
            if types_with_change and types_with_change <= failure_types(clean_tree_results[test]):
                excused.add(test)
        return excused

    def send_email_for_flaky_failure(self, test_name, step_str=None):
        try:
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            test_url = '{}{}'.format(LAYOUT_TESTS_URL, strip_wk1_tag(test_name))
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)
            history_url = '{}?suite=layout-tests&test={}'.format(RESULTS_DB_URL, strip_wk1_tag(test_name))

            email_subject = 'Flaky test: {}'.format(test_name)
            email_text = 'Flaky test: <a href="{}">{}</a>\n\nBuild: {}\n\nBuilder: {}\n\nWorker: {}\n\nHistory: {}'.format(test_url, test_name, build_url, builder_name, worker_name, history_url)
            if step_str:
                email_text += '\nThis test was flaky on the steps: {}'.format(step_str)
            send_email_to_bot_watchers(email_subject, email_text, builder_name, 'flaky-{}'.format(test_name))
        except Exception as e:
            print('Error in sending email for flaky failure: {}'.format(e))

    def send_email_for_pre_existing_failure(self, test_name):
        try:
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            test_url = '{}{}'.format(LAYOUT_TESTS_URL, strip_wk1_tag(test_name))
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)
            history_url = '{}?suite=layout-tests&test={}'.format(RESULTS_DB_URL, strip_wk1_tag(test_name))

            email_subject = 'Pre-existing test failure: {}'.format(test_name)
            email_text = 'Test <a href="{}">{}</a> failed on clean tree run in {}.\n\nBuilder: {}\n\nWorker: {}\n\nHistory: {}'.format(test_url, test_name, build_url, builder_name, worker_name, history_url)
            send_email_to_bot_watchers(email_subject, email_text, builder_name, 'preexisting-{}'.format(test_name))
        except Exception as e:
            print('Error in sending email for pre-existing failure: {}'.format(e))

    @defer.inlineCallbacks
    def send_email_for_new_test_failures(self, test_names, exceed_failure_limit=False):
        try:
            pr_number = self.getProperty('github.number', '')
            sha = self.getProperty('github.head.sha', '')[:HASH_LENGTH_TO_DISPLAY]

            if pr_number:
                should_send_email = yield self.should_send_email_for_pr(pr_number, self.getProperty('repository'))
                if not should_send_email:
                    return
            if not (pr_number and sha):
                yield self._addToLog('stderr', 'Unrecognized change type')
                return

            change_string = 'Hash {}'.format(sha)
            change_author, errors = yield GitHub.email_for_owners(self.getProperty('owners', []))
            for error in errors:
                yield self._addToLog('stdio', error)

            if not change_author:
                yield self._addToLog('stderr', 'Unable to determine email address for {} from metadata/contributors.json. Skipping sending email.'.format(self.getProperty('owners', [])))
                return

            builder_name = self.getProperty('buildername', '')
            title = self.getProperty('github.title', '')
            worker_name = self.getProperty('workername', '')
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)
            test_names_string = ''
            for test_name in sorted(test_names):
                test_url = '{}{}'.format(LAYOUT_TESTS_URL, strip_wk1_tag(test_name))
                history_url = '{}?suite=layout-tests&test={}'.format(RESULTS_DB_URL, strip_wk1_tag(test_name))
                test_names_string += '\n- <a href="{}">{}</a> (<a href="{}">test history</a>)'.format(test_url, test_name, history_url)

            pluralSuffix = 's' if len(test_names) > 1 else ''
            email_subject = 'Layout test failure for {}: {}'.format(change_string, title)
            email_text = 'EWS has detected layout test failure{} on {}'.format(pluralSuffix, builder_name)
            repository = self.getProperty('repository')
            email_text += ' while testing <a href="{}">{}</a>'.format(GitHub.commit_url(sha, repository), change_string)
            email_text += ' for <a href="{}">PR #{}</a>.'.format(GitHub.pr_url(pr_number, repository), pr_number)
            email_text += '\n\nFull details are available at: {}\n\nChange author: {}'.format(build_url, change_author)

            if exceed_failure_limit:
                email_text += '\n\nAditionally the failure limit has been exceeded, so the test suite has been terminated early. It is likely that there would be more failures than the ones listed below.'
            email_text += '\n\nLayout test failure{}:\n{}'.format(pluralSuffix, test_names_string)
            email_text += '\n\nTo unsubscribe from these notifications or to provide any feedback please email aakash_jain@apple.com'
            yield self._addToLog('stdio', 'Sending email notification to {}'.format(change_author))
            send_email_to_change_author(change_author, email_subject, email_text, self.getProperty('github.head.sha', ''))
        except Exception as e:
            print('Error in sending email for new layout test failures: {}'.format(e))

    def _report_flaky_tests(self, flaky_tests):
        # TODO: implement this
        pass

    @defer.inlineCallbacks
    def run(self):
        analyze_wk1_failures = True
        if self.getProperty('clean_tree_run_wk1_failures', None) is None:
            # The WK1 failures the analysis would otherwise blame: results-db already excused the rest,
            # so the clean tree had no reason to run them.
            wk1_failures_to_analyze = split_wk1_tagged_tests(layout_test_failures_with_change(self, use_filtered=True))[1]
            if wk1_failures_to_analyze:
                # Without WK1 results from the clean tree, nothing can tell a new WK1 failure from a
                # pre-existing one, so leave them out rather than blame all of them on the change.
                analyze_wk1_failures = False
                message = f"The clean tree run produced no WK1 results, so these WK1 failures are left out of the analysis instead of being blamed on the change: {', '.join(sorted(wk1_failures_to_analyze))}\n"
                if not split_wk1_tagged_tests(layout_test_failures_with_change(self))[0]:
                    message += 'No other test failed with the change, so the runs with the change are handled as if they had reported no failing tests.\n'
                yield self._addToLog('stdio', message)

        def failures_for_run(run, use_filtered=False):
            failures = layout_test_failures_for_run(self, run, use_filtered=use_filtered)
            return failures if analyze_wk1_failures else split_wk1_tagged_tests(failures)[0]

        first_results_did_exceed_test_failure_limit = layout_tests_exceeded_failure_limit(self, 'first_results')
        first_results_failing_tests = failures_for_run('first_run')
        second_results_did_exceed_test_failure_limit = layout_tests_exceeded_failure_limit(self, 'second_results')
        second_results_failing_tests = failures_for_run('second_run')
        clean_tree_results_did_exceed_test_failure_limit = layout_tests_exceeded_failure_limit(self, 'clean_tree_results')
        clean_tree_results_failing_tests = layout_test_failures_for_run(self, 'clean_tree_run')

        if (not first_results_failing_tests) and (not second_results_failing_tests):
            # If we've made it here, then layout-tests and re-run-layout-tests failed, which means
            # there should have been some test failures. Otherwise there is some unexpected issue.
            clean_tree_run_status = self.getProperty('clean_tree_run_status', FAILURE)
            if clean_tree_run_status in [SUCCESS, WARNINGS]:
                rc = yield self.report_failure(set())
                return defer.returnValue(rc)
            self.send_email_for_infrastructure_issue('Both first and second layout-test runs with change generated no list of results but exited with error, and the clean_tree without change retry also failed.')
            flakies_with_change = any(self.getProperty(name, False) for name in ('first_run_flakies', 'second_run_flakies', 'first_run_wk1_flakies', 'second_run_wk1_flakies'))
            flakies_on_clean_tree = self.getProperty('clean_tree_run_flakies', False) or self.getProperty('clean_tree_run_wk1_flakies', False)
            if flakies_with_change and flakies_on_clean_tree:
                self.build.results = SUCCESS
                message = 'Passed layout tests with flaky tests'
                self.descriptionDone = message
                self.setProperty('build_summary', message)
                return defer.returnValue(SUCCESS)
            return defer.returnValue(self.retry_build('Unexpected infrastructure issue, retrying build'))

        # Ignore failures results-db already flagged as pre-existing (use the filtered lists) so a
        # pre-existing flaky test is not blamed on the change. Done after the empty-check above, which
        # must use the raw lists to detect the infrastructure 'no results' case.
        first_results_failing_tests = failures_for_run('first_run', use_filtered=True)
        second_results_failing_tests = failures_for_run('second_run', use_filtered=True)
        flaky_failures = first_results_failing_tests.union(second_results_failing_tests) - first_results_failing_tests.intersection(second_results_failing_tests)
        num_flaky_failures = len(flaky_failures)
        flaky_failures_string = ', '.join(sorted(flaky_failures)[:self.NUM_FAILURES_TO_DISPLAY])

        # An early-exit run doesn't retry its failures, so blame only what failed in both runs and was clean without the change.
        if first_results_did_exceed_test_failure_limit or second_results_did_exceed_test_failure_limit:
            if clean_tree_results_did_exceed_test_failure_limit:
                return defer.returnValue(self.retry_build())
            clean_tree_results_flaky_tests = set(self.getProperty('clean_tree_run_flakies', []))
            failures_introduced_by_change = first_results_failing_tests.intersection(second_results_failing_tests) - clean_tree_results_failing_tests - clean_tree_results_flaky_tests
            # Completed runs already consulted the results database.
            both_runs_exceeded_failure_limit = first_results_did_exceed_test_failure_limit and second_results_did_exceed_test_failure_limit
            if failures_introduced_by_change and both_runs_exceeded_failure_limit and self.should_check_results_db():
                yield self.filter_failures_using_results_db(sorted(failures_introduced_by_change))
                failures_introduced_by_change = set(self.failing_tests_filtered)
            if failures_introduced_by_change:
                rc = yield self.report_failure(failures_introduced_by_change, exceed_failure_limit=both_runs_exceeded_failure_limit)
                return defer.returnValue(rc)
            return defer.returnValue(self.retry_build())

        # FIXME: Here it could be a good idea to also use the info of results.flaky_results from the runs
        if self._results_failed_different_tests(first_results_failing_tests, second_results_failing_tests):
            tests_that_only_failed_first = first_results_failing_tests.difference(second_results_failing_tests)
            self._report_flaky_tests(tests_that_only_failed_first)

            tests_that_only_failed_second = second_results_failing_tests.difference(first_results_failing_tests)
            self._report_flaky_tests(tests_that_only_failed_second)

            tests_that_consistently_failed = first_results_failing_tests.intersection(second_results_failing_tests)
            clean_tree_flaky_failures = set()
            if tests_that_consistently_failed:
                if clean_tree_results_did_exceed_test_failure_limit:
                    return defer.returnValue(self.retry_build())
                failures_introduced_by_change = tests_that_consistently_failed - clean_tree_results_failing_tests
                clean_tree_flaky_failures = self._clean_tree_flakes_matching_failures(failures_introduced_by_change)
                failures_introduced_by_change -= clean_tree_flaky_failures
                if failures_introduced_by_change:
                    rc = yield self.report_failure(failures_introduced_by_change)
                    return defer.returnValue(rc)
            elif num_flaky_failures > 10:
                rc = yield self.report_failure(failure_message=f'Too many flaky failures: {flaky_failures_string}')
                return defer.returnValue(rc)

            # At this point we know that at least one test flaked, but no consistent failures
            # were introduced. This is a bit of a grey-zone. It's possible that the change introduced some flakiness.
            # We still mark the build as SUCCESS.
            return defer.returnValue(self.report_pre_existing_failures(clean_tree_results_failing_tests, flaky_failures, clean_tree_flaky_failures))

        if clean_tree_results_did_exceed_test_failure_limit:
            return defer.returnValue(self.retry_build())
        failures_introduced_by_change = first_results_failing_tests - clean_tree_results_failing_tests
        clean_tree_flaky_failures = self._clean_tree_flakes_matching_failures(failures_introduced_by_change)
        failures_introduced_by_change -= clean_tree_flaky_failures
        if failures_introduced_by_change:
            rc = yield self.report_failure(failures_introduced_by_change)
            return defer.returnValue(rc)

        # At this point, we know that the first and second runs had the exact same failures,
        # and that those failures are all present on the clean tree (or flaked there the same way),
        # so we consider the change good.
        return defer.returnValue(self.report_pre_existing_failures(clean_tree_results_failing_tests, flaky_failures, clean_tree_flaky_failures))


class RunWebKit1Tests(RunWebKitTests):
    results_db_flavor = 'wk1'

    @defer.inlineCallbacks
    def run(self):
        self.layout_test_driver = 'DumpRenderTree'
        rc = yield RunWebKitTests.run(self)
        defer.returnValue(rc)


def results_db_pre_existing_failures(step):
    # A test the results database reports as failing on the base commit would most likely fail without
    # the change too, so repeating it with and without the change would only reach that verdict after a rebuild.
    return set(step.getProperty('results-db_first_run_pre_existing', None) or [])


# This is a specialized class designed to cope with a tree that is not always green.
# It tries hard to avoid reporting any false positive, so it will only report new
# consistent failures (fail always with the change and pass always without it).
class RunWebKitTestsRedTree(RunWebKitTests):
    EXIT_AFTER_FAILURES = 500

    def _did_command_timed_out(self, logHeadersText):
        timed_out_line_start = 'command timed out: {} seconds elapsed running'.format(self.MAX_SECONDS_STEP_RUN)
        timed_out_line_end = 'attempting to kill'
        for line in logHeadersText.splitlines():
            line = line.strip()
            if line.startswith(timed_out_line_start) and line.endswith(timed_out_line_end):
                return True
        return False

    def evaluateCommand(self, cmd):
        first_run_failures = set(self.getProperty('first_run_failures', []))
        first_results_failing_tests = first_run_failures - results_db_pre_existing_failures(self)
        first_results_flaky_tests = set(self.getProperty('first_run_flakies', []))
        platform = self.getProperty('platform')
        rc = self.evaluateResult(cmd)
        steps_to_add = []

        if SHOULD_FILTER_LOGS is True:
            steps_to_add = [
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
            ]
        if first_results_failing_tests:
            steps_to_add.extend([
                ArchiveTestResults(),
                UploadTestResults(),
                ExtractTestResults(),
                ValidateChange(verifyPRClosed=False, addURLs=False),
                KillOldProcesses(),
                RunWebKitTestsRepeatFailuresRedTree(),
            ])
        elif first_results_flaky_tests:
            steps_to_add.extend([ArchiveTestResults(), UploadTestResults(), AnalyzeLayoutTestsResultsRedTree()])
        elif first_run_failures:
            # Every failure is one the results database reports as failing on main.
            steps_to_add.extend([ArchiveTestResults(), UploadTestResults()])
            rc = WARNINGS
            message = self.results_db_ignore_message()
            self.descriptionDone = message
            self.build.results = SUCCESS
            self.setProperty('force_build_success', True)
            if RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE not in self.getProperty('build_summary', ''):
                self.setProperty('build_summary', message)
        elif rc == SUCCESS or rc == WARNINGS:
            steps_to_add = None
            message = 'Passed layout tests'
            self.descriptionDone = message
            self.build.results = SUCCESS
            if RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE not in self.getProperty('build_summary', ''):
                self.setProperty('build_summary', message)
        else:
            # We have a failure return code but not a list of failed or flaky tests, so we can't run the repeat steps.
            # If we are on the last retry then run the whole layout tests without change.
            # If not, then go to analyze-layout-tests-results where we will retry everything hoping this was a random failure.
            steps_to_add.extend([ArchiveTestResults(), UploadTestResults(), ExtractTestResults()])
            retry_count = int(self.getProperty('retry_count', 0))
            if retry_count < AnalyzeLayoutTestsResultsRedTree.MAX_RETRY:
                steps_to_add.append(AnalyzeLayoutTestsResultsRedTree())
            else:
                steps_to_add.extend([RevertAppliedChanges(), CleanWorkingDirectory()])
                if platform == 'wpe':
                    steps_to_add.append(InstallWpeDependencies())
                elif platform == 'gtk':
                    steps_to_add.append(InstallGtkDependencies())
                steps_to_add.extend([
                    CompileWebKitWithoutChange(retry_build_on_failure=True),
                    ValidateChange(verifyPRClosed=False, addURLs=False),
                    RunWebKitTestsWithoutChangeRedTree(),
                ])
        if steps_to_add:
            self.build.addStepsAfterCurrentStep(steps_to_add)
        return rc


class RunWebKitTestsRepeatFailuresRedTree(RunWebKitTestsRedTree):
    name = 'layout-tests-repeat-failures'
    NUM_REPEATS_PER_TEST = 10
    EXIT_AFTER_FAILURES = None
    MAX_SECONDS_STEP_RUN = 18000  # 5h

    def __init__(self, **kwargs):
        super().__init__(maxTime=self.MAX_SECONDS_STEP_RUN, **kwargs)

    def setLayoutTestCommand(self):
        super().setLayoutTestCommand()
        # On the repeat steps we don't enable coredump generation (makes the run much slower if there are crashes)
        self.command = [arg for arg in self.command if arg != '--enable-core-dumps-nolimit']
        first_results_failing_tests = set(self.getProperty('first_run_failures', [])) - results_db_pre_existing_failures(self)
        self.command += ['--fully-parallel', '--repeat-each=%s' % self.NUM_REPEATS_PER_TEST] + sorted(first_results_failing_tests)

    def evaluateCommand(self, cmd):
        with_change_repeat_failures_results_nonflaky_failures = set(self.getProperty('with_change_repeat_failures_results_nonflaky_failures', []))
        with_change_repeat_failures_results_flakies = set(self.getProperty('with_change_repeat_failures_results_flakies', []))
        with_change_repeat_failures_timedout = self.getProperty('with_change_repeat_failures_timedout', False)
        first_results_flaky_tests = set(self.getProperty('first_run_flakies', []))
        platform = self.getProperty('platform')
        rc = self.evaluateResult(cmd)
        self.setProperty('with_change_repeat_failures_retcode', rc)
        steps_to_add = []

        if SHOULD_FILTER_LOGS is True:
            steps_to_add = [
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
            ]
        if with_change_repeat_failures_results_nonflaky_failures or with_change_repeat_failures_timedout:
            steps_to_add.extend([
                ArchiveTestResults(),
                UploadTestResults(identifier='repeat-failures'),
                ExtractTestResults(identifier='repeat-failures'),
                ValidateChange(verifyPRClosed=False, addURLs=False),
                KillOldProcesses(),
                RevertAppliedChanges(),
                CleanWorkingDirectory(),
            ])
            if platform == 'wpe':
                steps_to_add.append(InstallWpeDependencies())
            elif platform == 'gtk':
                steps_to_add.append(InstallGtkDependencies())
            steps_to_add.extend([
                CompileWebKitWithoutChange(retry_build_on_failure=True),
                ValidateChange(verifyPRClosed=False, addURLs=False),
                RunWebKitTestsRepeatFailuresWithoutChangeRedTree(),
            ])
        else:
            steps_to_add.extend([ArchiveTestResults(), UploadTestResults(identifier='repeat-failures')])
            if rc not in (SUCCESS, WARNINGS):
                steps_to_add.append(ExtractTestResults(identifier='repeat-failures'))
            steps_to_add.append(AnalyzeLayoutTestsResultsRedTree())
        if steps_to_add:
            self.build.addStepsAfterCurrentStep(steps_to_add)
        return rc

    @defer.inlineCallbacks
    def runCommand(self, command):
        self.run_started_at = int(time.time())
        yield shell.Test.runCommand(self, command)
        yield self._addToLog('json', '\n')
        logText = self.log_observer.getStdout() + self.log_observer.getStderr()
        logTextJson = self.log_observer_json.getStdout().rstrip()
        with_change_repeat_failures_results = LayoutTestFailures.results_from_string(logTextJson)
        if with_change_repeat_failures_results:
            self.setProperty('with_change_repeat_failures_results_exceed_failure_limit', with_change_repeat_failures_results.did_exceed_test_failure_limit)
            self.setProperty('with_change_repeat_failures_results_nonflaky_failures', sorted(with_change_repeat_failures_results.failing_tests))
            self.setProperty('with_change_repeat_failures_results_flakies', sorted(with_change_repeat_failures_results.flaky_results))
            self.setProperty('with_change_repeat_results', with_change_repeat_failures_results.results)
            if with_change_repeat_failures_results.failing_tests:
                yield self._addToLog(self.test_failures_log_name, '\n'.join(with_change_repeat_failures_results.failing_tests))

            yield self.report_to_results_db(
                with_change_repeat_failures_results.flaky_results,
                flaky_type='WithinStepDirtyTree', stage='redtree-with-change',
            )
        command_timedout = self._did_command_timed_out(self.log_observer.getHeaders())
        self.setProperty('with_change_repeat_failures_timedout', command_timedout)
        self._parseRunWebKitTestsOutput(logText)

    @defer.inlineCallbacks
    def run(self):
        # buildbot messages about timeout reached appear on the header stream of BufferLog
        rc = yield super().run(BufferLogObserverClass=BufferLogHeaderObserver)
        defer.returnValue(rc)


class RunWebKitTestsRepeatFailuresWithoutChangeRedTree(RunWebKitTestsRedTree):
    name = 'layout-tests-repeat-failures-without-change'
    NUM_REPEATS_PER_TEST = 10
    EXIT_AFTER_FAILURES = None
    MAX_SECONDS_STEP_RUN = 10800  # 3h

    def __init__(self, **kwargs):
        super().__init__(maxTime=self.MAX_SECONDS_STEP_RUN, **kwargs)

    def setLayoutTestCommand(self):
        super().setLayoutTestCommand()
        # On the repeat steps we don't enable coredump generation (makes the run much slower if there are crashes)
        self.command = [arg for arg in self.command if arg != '--enable-core-dumps-nolimit']
        with_change_nonflaky_failures = set(self.getProperty('with_change_repeat_failures_results_nonflaky_failures', []))
        first_run_failures = set(self.getProperty('first_run_failures', [])) - results_db_pre_existing_failures(self)
        with_change_repeat_failures_timedout = self.getProperty('with_change_repeat_failures_timedout', False)
        failures_to_repeat = first_run_failures if with_change_repeat_failures_timedout else with_change_nonflaky_failures
        # Pass '--skipped=always' to ensure that any test passed via command line arguments
        # is skipped anyways if is marked as such on the Expectation files or if is marked
        # as failure (since we are passing also '--skip-failing-tests'). That way we ensure
        # to report the case of a change removing an expectation that still fails with it.
        self.command += ['--fully-parallel', '--repeat-each=%s' % self.NUM_REPEATS_PER_TEST, '--skipped=always'] + sorted(failures_to_repeat)

    def evaluateCommand(self, cmd):
        rc = self.evaluateResult(cmd)
        self.setProperty('without_change_repeat_failures_retcode', rc)
        steps_to_add = []

        if SHOULD_FILTER_LOGS is True:
            steps_to_add = [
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
            ]
        steps_to_add += [ArchiveTestResults(), UploadTestResults(identifier='repeat-failures-without-change')]
        if rc not in (SUCCESS, WARNINGS):
            steps_to_add.append(ExtractTestResults(identifier='repeat-failures-without-change'))
        steps_to_add.append(AnalyzeLayoutTestsResultsRedTree())
        self.build.addStepsAfterCurrentStep(steps_to_add)
        return rc

    @defer.inlineCallbacks
    def runCommand(self, command):
        self.run_started_at = int(time.time())
        yield shell.Test.runCommand(self, command)
        yield self._addToLog('json', '\n')
        logText = self.log_observer.getStdout() + self.log_observer.getStderr()
        logTextJson = self.log_observer_json.getStdout().rstrip()
        without_change_repeat_failures_results = LayoutTestFailures.results_from_string(logTextJson)
        if without_change_repeat_failures_results:
            self.setProperty('without_change_repeat_failures_results_exceed_failure_limit', without_change_repeat_failures_results.did_exceed_test_failure_limit)
            self.setProperty('without_change_repeat_failures_results_nonflaky_failures', sorted(without_change_repeat_failures_results.failing_tests))
            self.setProperty('without_change_repeat_failures_results_flakies', sorted(without_change_repeat_failures_results.flaky_results))
            if without_change_repeat_failures_results.failing_tests:
                yield self._addToLog(self.test_failures_log_name, '\n'.join(without_change_repeat_failures_results.failing_tests))

            yield self.report_to_results_db(
                without_change_repeat_failures_results.flaky_results,
                flaky_type='WithinStepCleanTree', stage='redtree-without-change',
            )
        command_timedout = self._did_command_timed_out(self.log_observer.getHeaders())
        self.setProperty('without_change_repeat_failures_timedout', command_timedout)
        self._parseRunWebKitTestsOutput(logText)

    @defer.inlineCallbacks
    def run(self):
        # buildbot messages about timeout reached appear on the header stream of BufferLog
        rc = yield super().run(BufferLogObserverClass=BufferLogHeaderObserver)
        defer.returnValue(rc)


class RunWebKitTestsWithoutChangeRedTree(RunWebKitTestsWithoutChange):
    EXIT_AFTER_FAILURES = 500

    def evaluateCommand(self, cmd):
        rc = shell.Test.evaluateCommand(self, cmd)
        steps_to_add = []

        if SHOULD_FILTER_LOGS is True:
            steps_to_add = [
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
            ]

        steps_to_add += [ArchiveTestResults(), UploadTestResults(identifier='clean-tree')]
        if rc not in (SUCCESS, WARNINGS):
            steps_to_add.append(ExtractTestResults(identifier='clean-tree'))
        steps_to_add.append(AnalyzeLayoutTestsResultsRedTree())
        self.build.addStepsAfterCurrentStep(steps_to_add)
        self.setProperty('clean_tree_run_status', rc)
        return rc


class AnalyzeLayoutTestsResultsRedTree(AnalyzeLayoutTestsResults):
    MAX_RETRY = 3

    def report_success(self):
        self.build.results = SUCCESS
        self.descriptionDone = 'Passed layout tests'
        if RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE not in self.getProperty('build_summary', ''):
            self.setProperty('build_summary', '')
        return SUCCESS

    def report_infrastructure_issue_and_maybe_retry_build(self, message):
        retry_count = int(self.getProperty('retry_count', 0))
        if retry_count >= self.MAX_RETRY:
            message += '\nReached the maximum number of retries ({}). Unable to determine if change is bad or there is a pre-existent infrastructure issue.'.format(self.MAX_RETRY)
            self.send_email_for_infrastructure_issue(message)
            self.build.results = FAILURE
            self.descriptionDone = message
            self.setProperty('build_summary', message)
            return FAILURE
        message += "\nRetrying build [retry count is {} of {}]".format(retry_count, self.MAX_RETRY)
        self.setProperty('retry_count', retry_count + 1)
        self.send_email_for_infrastructure_issue(message)
        return self.retry_build(message='Unexpected infrastructure issue: {}'.format(message))

    def send_email_for_pre_existent_failures(self, test_names):
        try:
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)
            number_failures = len(test_names)
            pluralSuffix = 's' if number_failures > 1 else ''

            email_subject = 'Info about {} pre-existent failure{} at {}'.format(number_failures, pluralSuffix, builder_name)
            email_text = 'Info about pre-existent (non-flaky) test failure{} at EWS:\n'.format(pluralSuffix)
            email_text += '  - Build : {}\n'.format(build_url)
            email_text += '  - Builder : {}\n'.format(builder_name)
            email_text += '  - Worker : {}\n'.format(worker_name)
            for test_name in sorted(test_names):
                test_url = '{}{}'.format(LAYOUT_TESTS_URL, test_name)
                history_url = '{}?suite=layout-tests&test={}'.format(RESULTS_DB_URL, test_name)
                email_text += '\n- <a href="{}">{}</a> (<a href="{}">test history</a>)'.format(test_url, test_name, history_url)
            send_email_to_bot_watchers(email_subject, email_text, builder_name, 'preexisting-{}'.format(test_name))
        except Exception as e:
            print('Error in sending email for flaky failure: {}'.format(e))

    def send_email_for_flaky_failures_and_steps(self, test_names_steps_dict):
        try:
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)
            number_failures = len(test_names_steps_dict)
            pluralSuffix = 's' if number_failures > 1 else ''
            email_subject = 'Info about {} flaky failure{} at {}'.format(number_failures, pluralSuffix, builder_name)
            email_text = 'Info about {} flaky test failure{} at EWS:\n'.format(number_failures, pluralSuffix)
            email_text += '  - Build : {}\n'.format(build_url)
            email_text += '  - Builder : {}\n'.format(builder_name)
            email_text += '  - Worker : {}\n'.format(worker_name)
            flaky_number = 0
            for test_name in test_names_steps_dict:
                flaky_number += 1
                test_url = '{}{}'.format(LAYOUT_TESTS_URL, test_name)
                history_url = '{}?suite=layout-tests&test={}'.format(RESULTS_DB_URL, test_name)
                number_steps_flaky = len(test_names_steps_dict[test_name])
                pluralstepSuffix = 's' if number_steps_flaky > 1 else ''
                step_names_str = '"{}"'.format('", "'.join(test_names_steps_dict[test_name]))
                email_text += '\nFlaky #{}\n  - Test name: <a href="{}">{}</a>\n  - Flaky on step{}: {}\n  - History: {}\n'.format(flaky_number, test_url, test_name, pluralstepSuffix, step_names_str, history_url)
            send_email_to_bot_watchers(email_subject, email_text, builder_name, 'flaky-{}'.format(worker_name))
        except Exception as e:
            print('Error in sending email for flaky failure: {}'.format(e))

    @defer.inlineCallbacks
    def run(self):
        # Run with change, running the whole layout test suite
        first_results_exceed_failure_limit = self.getProperty('first_results_exceed_failure_limit', False)
        first_run_failures = set(self.getProperty('first_run_failures', []))
        first_run_flakies = set(self.getProperty('first_run_flakies', []))
        first_run_failures_not_pre_existing_in_results_db = first_run_failures - results_db_pre_existing_failures(self)

        # Run with change, running first_run_failures_not_pre_existing_in_results_db 10 times each test
        with_change_repeat_failures_results_exceed_failure_limit = self.getProperty('with_change_repeat_failures_results_exceed_failure_limit', False)
        with_change_repeat_failures_results_nonflaky_failures = set(self.getProperty('with_change_repeat_failures_results_nonflaky_failures', []))
        with_change_repeat_failures_results_flakies = set(self.getProperty('with_change_repeat_failures_results_flakies', []))
        with_change_repeat_failures_timedout = self.getProperty('with_change_repeat_failures_timedout', False)

        # Run without change, running with_change_repeat_failures_results_nonflaky_failures 10 times each test
        without_change_repeat_failures_results_exceed_failure_limit = self.getProperty('without_change_repeat_failures_results_exceed_failure_limit', False)
        without_change_repeat_failures_results_nonflaky_failures = set(self.getProperty('without_change_repeat_failures_results_nonflaky_failures', []))
        without_change_repeat_failures_results_flakies = set(self.getProperty('without_change_repeat_failures_results_flakies', []))
        without_change_repeat_failures_timedout = self.getProperty('without_change_repeat_failures_timedout', False)

        # If we've made it here that means that the first_run failed (non-zero status) but we don't have a list of failures or flakies. That is not expected.
        if (not first_run_failures) and (not first_run_flakies):
            # If we are not on the last retry, then try to retry the whole testing with the hope it was a random infrastructure error.
            retry_count = int(self.getProperty('retry_count', 0))
            if retry_count < self.MAX_RETRY:
                return defer.returnValue(self.report_infrastructure_issue_and_maybe_retry_build('The layout-test run with change generated no list of results and exited with error, retrying with the hope it was a random infrastructure error.'))
            # Otherwise (last retry) report and error or a warning, since we already gave it enough retries for the issue to not be caused by a random infrastructure error.
            # The clean tree run that only happens when the first run gives an error code without generating a list of failures or flakies.
            clean_tree_run_failures = set(self.getProperty('clean_tree_run_failures', []))
            clean_tree_run_flakies = set(self.getProperty('clean_tree_run_flakies', []))
            clean_tree_run_status = self.getProperty('clean_tree_run_status', FAILURE)
            # If the clean-tree run generated some results then we assume this change broke the script run-webkit-tests or something like that.
            if (clean_tree_run_status in [SUCCESS, WARNINGS]) or clean_tree_run_failures or clean_tree_run_flakies:
                rc = yield self.report_failure(set(), first_results_exceed_failure_limit)
                return defer.returnValue(rc)
            # This will end the testing as retry_count will be now self.MAX_RETRY and a warning will be reported.
            return defer.returnValue(self.report_infrastructure_issue_and_maybe_retry_build('The layout-test run with change generated no list of results and exited with error, and the clean_tree without change run did the same thing.'))

        if with_change_repeat_failures_results_exceed_failure_limit or without_change_repeat_failures_results_exceed_failure_limit:
            return defer.returnValue(self.report_infrastructure_issue_and_maybe_retry_build('One of the steps for retrying the failed tests has exited early, but this steps should run without "--exit-after-n-failures" switch, so they should not exit early.'))

        if without_change_repeat_failures_timedout:
            return defer.returnValue(self.report_infrastructure_issue_and_maybe_retry_build('The step "layout-tests-repeat-failures-without-change" was interrumped because it reached the timeout.'))

        if with_change_repeat_failures_timedout:
            # The change is causing the step 'layout-tests-repeat-failures-with-change' to timeout, likely the change is adding many failures or long timeouts needing lot of time to test the repeats.
            # Report the tests that failed on the first run as we don't have the information of the ones that failed on 'layout-tests-repeat-failures-with-change' because it was interrupted due to the timeout.
            # There is no point in repeating this run, it would happen the same on next runs and consume lot of time.
            likely_new_non_flaky_failures = first_run_failures_not_pre_existing_in_results_db - without_change_repeat_failures_results_nonflaky_failures.union(without_change_repeat_failures_results_flakies)
            self.send_email_for_infrastructure_issue('The step "layout-tests-repeat-failures-with-change" reached the timeout but the step "layout-tests-repeat-failures-without-change" ended. Not trying to repeat this. Reporting {} failures from the first run.'.format(len(likely_new_non_flaky_failures)))
            rc = yield self.report_failure(likely_new_non_flaky_failures, first_results_exceed_failure_limit)
            return defer.returnValue(rc)

        # The checks below need to be after the timeout ones (above) because when a timeout is trigerred no results will be generated for the step.
        # The step with_change_repeat_failures generated an error code. That means there should be either tests failing or tests flakies. Check that.
        with_change_repeat_failures_retcode = self.getProperty('with_change_repeat_failures_retcode', FAILURE)
        if first_run_failures_not_pre_existing_in_results_db and with_change_repeat_failures_retcode not in [SUCCESS, WARNINGS]:
            if not with_change_repeat_failures_results_nonflaky_failures and not with_change_repeat_failures_results_flakies:
                return defer.returnValue(self.report_infrastructure_issue_and_maybe_retry_build('The step "layout-tests-repeat-failures" failed to generate any list of failures or flakies and returned an error code.'))
            elif with_change_repeat_failures_results_nonflaky_failures:
                # Check the same for the step without_change_repeat_failures but only if there where failures on the previous step (with_change_repeat_failures), because otherwise the check doesn't make sense (the step would have not run at all)
                without_change_repeat_failures_retcode = self.getProperty('without_change_repeat_failures_retcode', FAILURE)
                if without_change_repeat_failures_retcode not in [SUCCESS, WARNINGS]:
                    if not without_change_repeat_failures_results_nonflaky_failures and not without_change_repeat_failures_results_flakies:
                        return defer.returnValue(self.report_infrastructure_issue_and_maybe_retry_build('The step "layout-tests-repeat-failures-without-change" failed to generate any list of failures or flakies and returned an error code.'))

        # Warn EWS bot watchers about flakies so they can garden those. Include the step where the flaky was found in the e-mail to know if it was found with change or without it.
        # Due to the way this class works most of the flakies are filtered on the step with change even when those were pre-existent issues (so this is also useful for bot watchers).
        all_flaky_failures = first_run_flakies.union(with_change_repeat_failures_results_flakies).union(without_change_repeat_failures_results_flakies)
        all_flaky_failures.update(first_run_failures_not_pre_existing_in_results_db - with_change_repeat_failures_results_nonflaky_failures)
        flaky_steps_dict = {}
        for flaky_failure in all_flaky_failures:
            step_names = []
            if flaky_failure in without_change_repeat_failures_results_flakies:
                step_names.append('layout-tests-repeat-failures-without-change')
            if flaky_failure in with_change_repeat_failures_results_flakies:
                step_names.append('layout-tests-repeat-failures (with change)')
            if flaky_failure in first_run_flakies:
                step_names.append('layout-tests (with change)')
            flaky_steps_dict[flaky_failure] = step_names
        self.send_email_for_flaky_failures_and_steps(flaky_steps_dict)

        # Warn EWS bot watchers about pre-existent non-flaky failures (if any), but send only one e-mail with all the tests to avoid sending too much e-mails.
        pre_existent_non_flaky_failures = without_change_repeat_failures_results_nonflaky_failures - all_flaky_failures
        if pre_existent_non_flaky_failures:
            self.send_email_for_pre_existent_failures(pre_existent_non_flaky_failures)

        # Finally check if there are new consistent (non-flaky) failures caused by the change and warn the change author stetting the status for the build.
        new_non_flaky_failures = with_change_repeat_failures_results_nonflaky_failures - without_change_repeat_failures_results_nonflaky_failures.union(without_change_repeat_failures_results_flakies)
        if new_non_flaky_failures:
            rc = yield self.report_failure(new_non_flaky_failures, first_results_exceed_failure_limit)
            return defer.returnValue(rc)

        return defer.returnValue(self.report_success())


class ArchiveBuiltProduct(shell.ShellCommand):
    command = ['python3', 'Tools/CISupport/built-product-archive',
               WithProperties('--platform=%(fullPlatform)s'), WithProperties('--%(configuration)s'), 'archive']
    name = 'archive-built-product'
    description = ['archiving built product']
    descriptionDone = ['Archived built product']
    haltOnFailure = True

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)


class UploadBuiltProduct(transfer.FileUpload):
    name = 'upload-built-product'
    workersrc = WithProperties('WebKitBuild/%(configuration)s.zip')
    masterdest = WithProperties('public_html/archives/%(fullPlatform)s-%(archForUpload)s-%(configuration)s/%(change_id)s.zip')
    descriptionDone = ['Uploaded built product']
    haltOnFailure = True

    def __init__(self, **kwargs):
        kwargs['workersrc'] = self.workersrc
        kwargs['masterdest'] = self.masterdest
        kwargs['mode'] = 0o0644
        kwargs['blocksize'] = 1024 * 256
        kwargs['maxsize'] = MAX_UPLOAD_SIZE
        super().__init__(**kwargs)

    def getResultSummary(self):
        if self.results != SUCCESS:
            return {'step': 'Failed to upload built product'}
        return super().getResultSummary()


class UploadFileToS3(shell.ShellCommand, AddToLogMixin):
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
                        alwaysRun=self.alwaysRun,
                    ), UploadFileToS3(
                        self.file,
                        links=self.links,
                        content_type=self.content_type,
                        attempt=self.attempt + 1,
                        flunkOnFailure=self.flunkOnFailure,
                        warnOnFailure=self.warnOnFailure,
                        alwaysRun=self.alwaysRun,
                    )
                ])
                self.retrying = True
                rc = WARNINGS

        return defer.returnValue(rc)

    def doStepIf(self, step):
        return USE_S3 and CURRENT_HOSTNAME in EWS_BUILD_HOSTNAMES + TESTING_ENVIRONMENT_HOSTNAMES

    def getResultSummary(self):
        if self.retrying:
            return {'step': f'Failed to upload {self.file} to S3 (attempt {self.attempt} of {self.MAX_ATTEMPTS}), retrying'}
        if self.results == FAILURE:
            return {'step': f'Failed to upload {self.file} to S3. Please inform an admin.'}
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

    def __init__(self, identifier, extension='zip', additions=None, content_type=None, **kwargs):
        super().__init__(**kwargs)
        self.identifier = identifier
        self.extension = extension
        self.additions = additions
        self.content_type = content_type

    @defer.inlineCallbacks
    def run(self):
        self.build.s3url = ''
        if not getattr(self.build, 's3_archives', None):
            self.build.s3_archives = []

        change_id = self.getProperty('change_id')
        try:
            url = generate_s3_url.generateS3URL(
                S3_BUCKET, self.identifier, change_id,
                additions=self.additions,
                extension=self.extension,
                content_type=self.content_type,
            )
        except Exception as e:
            yield self._addToLog('stdio', f'Failed to generate S3 URL: {type(e).__name__}\n')
            return defer.returnValue(FAILURE)

        self.build.s3url = url
        self.build.s3_archives.append(S3URL + f"{S3_BUCKET}/{self.identifier}/{change_id}{f'-{self.additions}' if self.additions else ''}.{self.extension}")
        return defer.returnValue(SUCCESS)

    def hideStepIf(self, results, step):
        return results == SUCCESS

    def doStepIf(self, step):
        return USE_S3 and CURRENT_HOSTNAME in EWS_BUILD_HOSTNAMES + TESTING_ENVIRONMENT_HOSTNAMES

    def getResultSummary(self):
        if self.results == FAILURE:
            return {'step': 'Failed to generate S3 URL'}
        return super().getResultSummary()


class TransferToS3(master.MasterShellCommand):
    name = 'transfer-to-s3'
    description = ['transferring to s3']
    descriptionDone = ['Transferred archive to S3']
    archive = WithProperties('public_html/archives/%(fullPlatform)s-%(archForUpload)s-%(configuration)s/%(change_id)s.zip')
    identifier = WithProperties('%(fullPlatform)s-%(archForUpload)s-%(configuration)s')
    change_id = WithProperties('%(change_id)s')
    command = ['python3', '../Shared/transfer-archive-to-s3', '--change-id', change_id, '--identifier', identifier, '--archive', archive]
    haltOnFailure = False
    flunkOnFailure = False

    def __init__(self, **kwargs):
        kwargs['command'] = self.command
        super().__init__(logEnviron=False, **kwargs)

    @defer.inlineCallbacks
    def run(self):
        self.log_observer = logobserver.BufferLogObserver(wantStderr=True)
        self.addLogObserver('stdio', self.log_observer)

        rc = yield super().run()

        log_text = self.log_observer.getStdout() + self.log_observer.getStderr()
        match = re.search(r'S3 URL: (?P<url>[^\s]+)', log_text)
        # Sample log: S3 URL: https://s3-us-west-2.amazonaws.com/ews-archives.webkit.org/ios-simulator-12-x86_64-release/123456.zip
        if match:
            self.addURL('uploaded archive', match.group('url'))

        defer.returnValue(rc)

    def doStepIf(self, step):
        return USE_S3 and CURRENT_HOSTNAME in EWS_BUILD_HOSTNAMES + TESTING_ENVIRONMENT_HOSTNAMES

    def hideStepIf(self, results, step):
        return results == SUCCESS and self.getProperty('sensitive', False)

    def getResultSummary(self):
        if self.results == FAILURE:
            return {'step': 'Failed to transfer archive to S3'}
        return super().getResultSummary()


class DownloadBuiltProduct(shell.ShellCommand):
    name = 'download-built-product'
    description = ['downloading built product']
    descriptionDone = ['Downloaded built product']
    haltOnFailure = True
    flunkOnFailure = True

    def getResultSummary(self):
        if self.results not in [SUCCESS, SKIPPED]:
            return {'step': 'Failed to download built product from S3'}
        return super().getResultSummary()

    def __init__(self, suffix='', **kwargs):
        self.suffix = suffix
        self.name += suffix
        super().__init__(logEnviron=False, **kwargs)
        if suffix == SUFFIX_WITHOUT_CHANGE:
            self.haltOnFailure = False

    @defer.inlineCallbacks
    def run(self):
        # Skip S3 if USE_S3 is False
        if not USE_S3:
            self.build.addStepsAfterCurrentStep([DownloadBuiltProductFromMaster()])
            return defer.returnValue(SKIPPED)

        # Only try to download from S3 on the official deployments <https://webkit.org/b/230006>
        if CURRENT_HOSTNAME not in (EWS_BUILD_HOSTNAMES + TESTING_ENVIRONMENT_HOSTNAMES):
            self.build.addStepsAfterCurrentStep([DownloadBuiltProductFromMaster()])
            return defer.returnValue(SKIPPED)

        full_platform = self.getProperty('fullPlatform')
        arch_for_upload = self.getProperty('archForUpload')
        configuration = self.getProperty('configuration')
        change_id = self.getProperty('change_id')
        url = f'{S3URL}{S3_BUCKET}/{full_platform}-{arch_for_upload}-{configuration}{self.suffix}/{change_id}.zip'

        self.command = ['python3', 'Tools/CISupport/download-built-product', f'--{configuration}', url]

        rc = yield super().run()
        if rc == FAILURE:
            if self.suffix == SUFFIX_WITHOUT_CHANGE:
                self.build.addStepsAfterCurrentStep([CheckParentBuildStatus()])
            else:
                self.build.addStepsAfterCurrentStep([DownloadBuiltProductFromMaster()])
        defer.returnValue(rc)


class DownloadBuiltProductFromMaster(transfer.FileDownload):
    mastersrc = WithProperties('public_html/archives/%(fullPlatform)s-%(archForUpload)s-%(configuration)s/%(change_id)s.zip')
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
        super().__init__(**kwargs)

    def getResultSummary(self):
        if self.results != SUCCESS:
            return {'step': 'Failed to download built product from build master'}
        return super().getResultSummary()


class CheckParentBuildStatus(buildstep.BuildStep):
    name = 'check-parent-build-status'
    description = ['checking parent build status']
    descriptionDone = ['Checked parent build status']
    flunkOnFailure = False
    haltOnFailure = False

    WAIT_DURATION_SECONDS = 300
    PARENT_BUILD_ONGOING_MSG = 'Parent build is still in progress, waiting to re-check'
    PARENT_BUILD_SUCCESS_MSG = 'Parent build succeeded, downloading built product'
    PARENT_BUILD_SUCCESS_BUT_DOWNLOAD_FAILED_MSG = 'Parent build succeeded but built product not available'

    def __init__(self, after_waiting=False, **kwargs):
        super().__init__(**kwargs)
        self._summary = ''
        self.after_waiting = after_waiting

    @defer.inlineCallbacks
    def run(self):
        parent_buildnumber = self.getProperty('parent_buildnumber')
        parent_builderid = self.getProperty('parent_builderid')

        if not parent_buildnumber or not parent_builderid:
            self._summary = 'No parent build information available'
            self.build.buildFinished([self._summary], FAILURE)
            return defer.returnValue(FAILURE)

        try:
            parent_builderid = int(parent_builderid)
        except (ValueError, TypeError):
            self._summary = 'Invalid parent build information'
            self.build.buildFinished([self._summary], FAILURE)
            return defer.returnValue(FAILURE)

        parent_build = yield self.master.data.get(('builders', parent_builderid, 'builds', parent_buildnumber))

        if not parent_build:
            self._summary = f'Could not find parent build with builder id: {parent_builderid} and number: {parent_buildnumber}'
            self.build.buildFinished([self._summary], FAILURE)
            return defer.returnValue(FAILURE)

        parent_build_result = parent_build.get('results')

        if parent_build_result is None:
            self._summary = self.PARENT_BUILD_ONGOING_MSG
            self.descriptionDone = self._summary
            # Parent build not finished yet, wait and re-check
            self.build.addStepsAfterCurrentStep([
                WaitForDuration(duration=self.WAIT_DURATION_SECONDS),
                CheckParentBuildStatus(after_waiting=True),
            ])
            return defer.returnValue(SUCCESS)

        if parent_build_result in [SUCCESS, WARNINGS]:
            if self.after_waiting:
                # Parent build just finished after waiting, try downloading the built product
                self._summary = self.PARENT_BUILD_SUCCESS_MSG
                self.descriptionDone = self._summary
                self.build.addStepsAfterCurrentStep([
                    DownloadBuiltProduct(suffix=SUFFIX_WITHOUT_CHANGE),
                ])
                return defer.returnValue(SUCCESS)
            else:
                # Parent build was successful but download of build product failed, this is unexpected
                self._summary = self.PARENT_BUILD_SUCCESS_BUT_DOWNLOAD_FAILED_MSG
                self.descriptionDone = self._summary
                self.build.buildFinished([self._summary], FAILURE)
                return defer.returnValue(FAILURE)

        self._summary = f'Parent build failed with result: {Results[parent_build_result]}'
        self.descriptionDone = self._summary
        self.build.buildFinished([self._summary], FAILURE)
        return defer.returnValue(FAILURE)

    def getResultSummary(self):
        if self._summary:
            return {'step': self._summary}
        return super().getResultSummary()


class ExtractBuiltProduct(shell.ShellCommand):
    command = ['python3', 'Tools/CISupport/built-product-archive',
               WithProperties('--platform=%(fullPlatform)s'), WithProperties('--%(configuration)s'), 'extract']
    name = 'extract-built-product'
    description = ['extracting built product']
    descriptionDone = ['Extracted built product']
    haltOnFailure = True
    flunkOnFailure = True

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)


class RunAPITests(shell.Test, ResultsDBReportMixin, AddToLogMixin, ShellMixin):
    name = 'run-api-tests'
    suite = 'api-tests'
    description = ['api tests running']
    descriptionDone = ['api-tests']
    jsonFileName = 'api_test_results.json'
    logfiles = {'json': jsonFileName}
    test_failures_log_name = 'test-failures'
    suffix = 'api_first_run'
    prefix = 'api_'
    results_db_flaky_type = 'WithinStepDirtyTree'
    results_db_stage = 'first-run'
    MAX_FAILURES_TO_CHECK_RESULTS_DB = 60
    command = ['python3', 'Tools/Scripts/run-api-tests', '--timestamps', '--no-build',
               WithProperties('--%(configuration)s'), '--verbose', '--json-output={0}'.format(jsonFileName)]
    failedTestsFormatString = '%d api test%s failed or timed out'
    failedTestCount = 0
    cancelled_due_to_huge_logs = False
    line_count = 0
    THRESHOLD_FOR_EXCESSIVE_LOGS_API_TESTS = 100000
    MSG_FOR_EXCESSIVE_LOGS_API_TEST = f'Stopped due to excessive logging, limit: {THRESHOLD_FOR_EXCESSIVE_LOGS_API_TESTS}'
    EXIT_AFTER_FAILURES = '60'

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, timeout=20 * 60, **kwargs)
        self.failing_tests_filtered = []
        self.pre_existing_failures_in_results_db = []
        self.pre_existing_flakes_in_results_db = {}
        self.steps_to_add = []

    def _should_apply_failure_limits(self):
        return GitHub.NO_FAILURE_LIMITS_LABEL not in self.getProperty('github_labels', [])

    @defer.inlineCallbacks
    def run(self):
        self.log_observer_json = logobserver.BufferLogObserver()
        self.addLogObserver('json', self.log_observer_json)

        self.log_observer = ParseByLineLogObserver(self.parseOutputLine)
        self.addLogObserver('stdio', self.log_observer)

        platform = self.getProperty('platform')
        if platform in ['gtk', 'wpe']:
            self.command = ['python3', f'Tools/Scripts/run-{platform}-tests',
                           '--{0}'.format(self.getProperty('configuration')),
                           '--json-output={0}'.format(self.jsonFileName)]
        else:
            self.command = self.command + customBuildFlag(platform, self.getProperty('fullPlatform'))
            if self._should_apply_failure_limits():
                if self.EXIT_AFTER_FAILURES is not None:
                    self.command += ['--exit-after-n-failures', f'{self.EXIT_AFTER_FAILURES}']
                self.command += ['--skip-failing-tests', '--retry-failures']

        additionalArguments = self.getProperty('additionalArguments')
        if additionalArguments:
            self.command += additionalArguments

        if self.name == RunAPITestsWithoutChange.name:
            first_results_failing_tests = set(self.getProperty('api_first_run_failures', set()))
            second_results_failing_tests = set(self.getProperty('api_second_run_failures', set()))
            list_failed_tests_with_change = sorted(first_results_failing_tests.union(second_results_failing_tests))
            if platform in ['gtk', 'wpe']:
                list_failed_tests_with_change = sorted({test.split(':', 1)[0] for test in list_failed_tests_with_change})
            if list_failed_tests_with_change:
                self.command = self.command + [quote(t) for t in list_failed_tests_with_change]
        if SHOULD_FILTER_LOGS is True:
            self.command = self.shell_command(' '.join(self.command) + ' 2>&1 | Tools/Scripts/filter-test-logs api')

        rc = yield super().run()

        if self.failedTestCount:
            rc = FAILURE

        if (self.EXIT_AFTER_FAILURES is not None
                and self._should_apply_failure_limits()
                and self.failedTestCount >= int(self.EXIT_AFTER_FAILURES)):
            self.setProperty(f'{self.suffix}_exceeded_failure_limit', True)

        failures = yield self.parse_and_set_failures()
        yield self.analyze_failures_using_results_db(failures)

        if SHOULD_FILTER_LOGS is True:
            self.steps_to_add += [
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
            ]

        if rc in [SUCCESS, WARNINGS]:
            message = 'Passed API tests'
            if self.name == ReRunAPITests.name:
                first_results_failing_tests = self.getProperty('api_first_run_failures', [])
                if first_results_failing_tests:
                    flaky_failures_string = ', '.join(first_results_failing_tests)
                    pluralSuffix = 's' if len(first_results_failing_tests) > 1 else ''
                    message = f'Found flaky test{pluralSuffix}: {flaky_failures_string}'
                else:
                    message = 'Passed API tests on re-run, the first run produced no results'

            self.descriptionDone = message
            if self.name != RunAPITestsWithoutChange.name:
                self.build.results = SUCCESS
                self.setProperty('build_summary', message)
                self.add_parallel_safety_steps()
        elif (self.name != RunAPITestsWithoutChange.name and self.pre_existing_failures_in_results_db and len(self.failing_tests_filtered) == 0):
            # This means all the tests which failed in this run were also failing or flaky in results database
            message = self.results_db_ignore_message()
            self.descriptionDone = message
            self.build.results = SUCCESS
            self.setProperty('build_summary', message)
            self.add_parallel_safety_steps()
        else:
            yield self.doOnFailure()

        self.build.addStepsAfterCurrentStep(self.steps_to_add)
        defer.returnValue(rc)

    def add_parallel_safety_steps(self):
        if self.name not in (RunAPITests.name, ReRunAPITests.name):
            return
        if self.getProperty('platform') in RunAPITestsParallelSafety.UNSUPPORTED_PLATFORMS:
            return
        self.steps_to_add += [
            FindModifiedAPITests(skipBuildIfNoResult=False),
            FilterAPITestsForPlatform(),
            RunAPITestsParallelSafety(),
        ]

    def parseOutputLine(self, line):
        self.line_count += 1
        if self.line_count == self.THRESHOLD_FOR_EXCESSIVE_LOGS_API_TESTS:
            self.handleExcessiveLogging()
            return

        match = re.search(r'Ran (?P<ran>\d+) tests of (?P<total>\d+) with (?P<passed>\d+) successful(?: \((?P<expected>\d+) expected failures?\))?', line)
        if match:
            expected = int(match.group('expected')) if match.group('expected') else 0
            self.failedTestCount = int(match.group('ran')) - int(match.group('passed')) - expected

    def handleExcessiveLogging(self):
        build_url = f'{self.master.config.buildbotURL}#/builders/{self.build._builderid}/builds/{self.build.number}'
        print(f'\n{self.MSG_FOR_EXCESSIVE_LOGS_API_TEST}, {build_url}\n')
        self.cancelled_due_to_huge_logs = True
        self.build.stopBuild(reason=self.MSG_FOR_EXCESSIVE_LOGS_API_TEST, results=FAILURE)
        self.build.buildFinished([self.MSG_FOR_EXCESSIVE_LOGS_API_TEST], FAILURE)

    def getResultSummary(self):
        if self.cancelled_due_to_huge_logs:
            return {'step': MSG_FOR_EXCESSIVE_LOGS, 'build': MSG_FOR_EXCESSIVE_LOGS}

        status = self.name
        if self.results != SUCCESS:
            if self.failedTestCount:
                self.failedTestPluralSuffix = '' if self.failedTestCount == 1 else 's'
                status = self.failedTestsFormatString % (self.failedTestCount, self.failedTestPluralSuffix)
            else:
                status += ' ({})'.format(Results[self.results])

        return {'step': status}

    @defer.inlineCallbacks
    def parse_and_set_failures(self):
        yield self._addToLog('json', '\n')
        results = self.parse_api_test_json(self.log_observer_json.getStdout().rstrip())
        failures = self.api_failures_from_json(results)
        if results.get('results'):
            self.setProperty(f'{self.suffix}_results', results['results'])
        self.setProperty(f'{self.suffix}_failures', sorted(failures))
        yield self.report_to_results_db(results.get('flaky_results'), flaky_type=self.results_db_flaky_type, stage=self.results_db_stage)
        defer.returnValue(failures)

    @defer.inlineCallbacks
    def analyze_failures_using_results_db(self, failures):
        if failures:
            yield self._addToLog(self.test_failures_log_name, '\n'.join(failures))
            if self.getProperty(f'{self.suffix}_exceeded_failure_limit', False):
                yield self._addToLog(self.results_db_log_name, 'This run exceeded --exit-after-n-failures, so results-db filtering is skipped\n')
            else:
                yield self.filter_api_test_failures_using_results_db(failures)
                self.setProperty(f'{self.suffix}_failures_filtered', sorted(self.failing_tests_filtered))
                self.setProperty(f'results-db_{self.suffix}_pre_existing', sorted(self.pre_existing_failures_in_results_db))

    def doOnFailure(self):
        self.steps_to_add += [
            ValidateChange(verifyPRClosed=False, addURLs=False),
            KillOldProcesses(),
            ReRunAPITests(),
        ]

    def parse_api_failures_from_string(self, string):
        return self.api_failures_from_json(self.parse_api_test_json(string))

    @staticmethod
    def api_failures_from_json(result):
        return ([failure.get('name') for failure in result.get('Timedout', [])] +
                [failure.get('name') for failure in result.get('Crashed', [])] +
                [failure.get('name') for failure in result.get('Failed', [])])

    def parse_api_test_json(self, string):
        if not string:
            return {}
        try:
            # Workaround for https://github.com/buildbot/buildbot/issues/4906
            string = ''.join(string.splitlines())
            result = json.loads(string)
        except json.decoder.JSONDecodeError:
            # Retry after ensuring that json has proper ending
            print(f'Encountered error while parsing api-tests json, retrying after ensuring that json has proper ending.')
            if string[-1] != '}':
                string += '}'
            try:
                result = json.loads(string)
            except Exception as e:
                print(f'ERROR: unable to parse data, exception: {e}')
                return {}
        except Exception as e:
            print(f'ERROR: unexcepted error while parsing data: {e}')
            return {}

        return result

    @defer.inlineCallbacks
    def filter_api_test_failures_using_results_db(self, failing_tests):
        self.failing_tests_filtered = failing_tests.copy()
        configuration = self.results_db_query_configuration()

        identifier, has_commit = yield self.resolve_identifier_for_results_db(configuration, bool(failing_tests))

        for test in failing_tests[:self.MAX_FAILURES_TO_CHECK_RESULTS_DB]:
            data = yield self.is_test_pre_existing_failure_in_results_db(
                test, configuration=configuration,
                commit=identifier if has_commit else None,
                suite='api-tests',
            )
            yield self._addToLog(self.results_db_log_name, f"\n{test}: pass_rate: {data['pass_rate']}, pre-existing-failure={data['is_existing_failure']}\nResponse from results-db: {data['raw_data']}\n{data['logs']}")
            if data['is_existing_failure']:
                self.pre_existing_failures_in_results_db.append(test)
                self.failing_tests_filtered.remove(test)


class ReRunAPITests(RunAPITests):
    name = 're-run-api-tests'
    suffix = 'api_second_run'
    results_db_stage = 'second-run'

    @defer.inlineCallbacks
    def parse_and_set_failures(self):
        failures = yield super().parse_and_set_failures()

        # A test failing one of the two runs and passing the other flaked across the steps.
        if (first_run_failures := self.getProperty('api_first_run_failures', None)) is not None:
            unique_failures = set(first_run_failures) ^ set(failures)
            if self.getProperty('api_first_run_exceeded_failure_limit', False) or self.getProperty('api_second_run_exceeded_failure_limit', False):
                yield self._addToLog(self.results_db_log_name, 'A run exceeded the failure limit, so the two runs are not comparable\n')
            elif len(unique_failures) > 10:
                yield self._addToLog(self.results_db_log_name, f'{len(unique_failures)} tests failed in only one of the two runs, which is too many to attribute to flakiness; skipping BetweenStepsDirtyTree report\n')
            else:
                results = self.merged_results(unique_failures, {
                    'first-run': 'api_first_run_results',
                    'second-run': 'api_second_run_results',
                })
                yield self.report_to_results_db(results, flaky_type='BetweenStepsDirtyTree')
        defer.returnValue(failures)

    def failures_with_change(self, run: str) -> set[str]:
        failures = self.getProperty(f'api_{run}_run_failures_filtered', None)
        if failures is None:
            failures = self.getProperty(f'api_{run}_run_failures', [])
        return set(failures)

    def failures_in_both_dirty_runs(self) -> set[str]:
        """
        The failures AnalyzeAPITestsResults would attribute to the change, before the clean-tree run
        subtracts its own from them.
        """
        return self.failures_with_change('first') & self.failures_with_change('second')

    def no_failure_repeated_across_runs(self) -> bool:
        if not self.getProperty('api_first_run_failures') or not self.getProperty('api_second_run_failures'):
            return False
        if self.getProperty('api_first_run_exceeded_failure_limit', False) or self.getProperty('api_second_run_exceeded_failure_limit', False):
            return False
        if len(self.flaky_across_dirty_runs()) > 10:
            return False
        return not self.failures_in_both_dirty_runs()

    def flaky_across_dirty_runs(self) -> set[str]:
        """
        Tests that failed one of the two dirty runs and passed the other.
        """
        return self.failures_with_change('first') ^ self.failures_with_change('second')

    @defer.inlineCallbacks
    def doOnFailure(self) -> Generator[Any, Any, None]:
        if not self.getProperty('api_first_run_failures') or not self.getProperty('api_second_run_failures'):
            message = 'Unable to parse API test results'
            yield self._addToLog('stderr', message)
            self.descriptionDone = message
            self.build.buildFinished([message], RETRY)
            return

        if self.no_failure_repeated_across_runs():
            flaky_failures = sorted(self.failures_with_change('first') | self.failures_with_change('second'))
            pluralSuffix = 's' if len(flaky_failures) > 1 else ''
            message = f"Found flaky test{pluralSuffix}: {', '.join(flaky_failures[:self.NUM_FAILURES_TO_DISPLAY])}"
            if len(flaky_failures) > self.NUM_FAILURES_TO_DISPLAY:
                message += ' ...'
            self.descriptionDone = message
            self.build.results = SUCCESS
            self.setProperty('force_build_success', True)
            self.setProperty('build_summary', message)
            self.add_parallel_safety_steps()
            return

        first_exceeded = self.getProperty('api_first_run_exceeded_failure_limit', False)
        second_exceeded = self.getProperty('api_second_run_exceeded_failure_limit', False)
        is_main = self.getProperty('github.base.ref', DEFAULT_BRANCH) == DEFAULT_BRANCH
        if (is_main and not first_exceeded and not second_exceeded
                and len(self.flaky_across_dirty_runs()) <= 10
                and (candidates := self.failures_in_both_dirty_runs())):
            # parse_and_set_failures has already reported this build's BetweenStepsDirtyTree
            # evidence, the only evidence the revert and clean-tree run would have added.
            excused = yield self.pre_existing_flakes_using_results_db(candidates)
            if excused == candidates:
                flaky = self.getProperty('results-db_api_flaky', {})
                self.pre_existing_flakes_in_results_db = {test: flaky.get(test) for test in excused}
                message = self.results_db_ignore_message()
                self.descriptionDone = message
                self.build.results = SUCCESS
                self.setProperty('force_build_success', True)
                self.setProperty('build_summary', message)

                # AnalyzeAPITestsResults never runs on this path, so nothing else reports these
                # candidates.
                results = self.merged_results(candidates, {
                    'first-run': 'api_first_run_results',
                    'second-run': 'api_second_run_results',
                })
                yield self.report_to_results_db(results)
                self.add_parallel_safety_steps()
                return

        self.steps_to_add += [RevertAppliedChanges(), CleanWorkingDirectory(), ValidateChange(verifyPRClosed=False, addURLs=False)]
        platform = self.getProperty('platform')
        if platform == 'wpe':
            self.steps_to_add.append(InstallWpeDependencies())
        elif platform == 'gtk':
            self.steps_to_add.append(InstallGtkDependencies())

        if self.getProperty('rebuild_without_change_on_builder', False):
            self.steps_to_add.extend([DownloadBuiltProduct(suffix=SUFFIX_WITHOUT_CHANGE), ExtractBuiltProduct()])
        else:
            self.steps_to_add.append(CompileWebKitWithoutChange(retry_build_on_failure=True))

        self.steps_to_add.append(ValidateChange(verifyPRClosed=False, addURLs=False))
        self.steps_to_add.append(KillOldProcesses())
        self.steps_to_add.append(RunAPITestsWithoutChange())
        self.steps_to_add.append(AnalyzeAPITestsResults())


class RunAPITestsWithoutChange(RunAPITests):
    name = 'run-api-tests-without-change'
    suffix = 'api_clean_tree_run'
    results_db_flaky_type = 'WithinStepCleanTree'
    results_db_stage = 'clean-tree'
    EXIT_AFTER_FAILURES = None

    def doOnFailure(self):
        pass

    def analyze_failures_using_results_db(self, failures):
        pass


class AnalyzeAPITestsResults(ResultsDBReportMixin, buildstep.BuildStep, AddToLogMixin):
    name = 'analyze-api-tests-results'
    suite = 'api-tests'
    description = ['analyze-api-test-results']
    descriptionDone = ['analyze-api-tests-results']
    prefix = 'api_'

    @defer.inlineCallbacks
    def run(self):
        first_run_failures = set(self.getProperty('api_first_run_failures', []))
        second_run_failures = set(self.getProperty('api_second_run_failures', []))

        # This step runs only after both runs failed, so a missing or empty failure list means a run
        # failed without producing parseable results: an infrastructure issue that should retry.
        if not first_run_failures or not second_run_failures:
            yield self._addToLog('stderr', 'Unable to parse API test results')
            self.build.buildFinished(['Unable to parse API test results'], RETRY)
            defer.returnValue(RETRY)
            return

        # Prefer the results-db-filtered lists (pre-existing failures already removed) so a known
        # pre-existing flaky failure is not reported as new even if it passed on the clean tree.
        first_run_failures_filtered = self.getProperty('api_first_run_failures_filtered', None)
        if first_run_failures_filtered is not None:
            first_run_failures = set(first_run_failures_filtered)
        second_run_failures_filtered = self.getProperty('api_second_run_failures_filtered', None)
        if second_run_failures_filtered is not None:
            second_run_failures = set(second_run_failures_filtered)

        clean_tree_failures = set(self.getProperty('api_clean_tree_run_failures', []))
        clean_tree_failures_to_display = list(clean_tree_failures)[:self.NUM_FAILURES_TO_DISPLAY]
        clean_tree_failures_string = ', '.join(clean_tree_failures_to_display)

        first_run_exceeded = self.getProperty('api_first_run_exceeded_failure_limit', False)
        second_run_exceeded = self.getProperty('api_second_run_exceeded_failure_limit', False)

        ignored_flaky_failures = set()
        if first_run_exceeded or second_run_exceeded:
            # When either run hit --exit-after-n-failures, first_run_failures and
            # second_run_failures are nondeterministic truncated subsets; the intersection
            # can drop real regressions and misclassify them as flaky. Fall back to the
            # union of the two runs, relying on the clean-tree run (which re-ran their
            # union) to separate pre-existing from new failures.
            new_failures = (first_run_failures | second_run_failures) - clean_tree_failures
            flaky_failures = []
            flaky_failures_string = ''
            exceed_note = ' (failure limit exceeded)'
        else:
            failures_with_change = first_run_failures.intersection(second_run_failures)
            flaky_failures = first_run_failures.union(second_run_failures) - failures_with_change
            flaky_failures = list(flaky_failures)[:self.NUM_FAILURES_TO_DISPLAY]
            flaky_failures_string = ', '.join(flaky_failures)
            new_failures = failures_with_change - clean_tree_failures
            exceed_note = ''

        if new_failures:
            ignored_flaky_failures = yield self.pre_existing_flakes_using_results_db(new_failures)
            results = self.merged_results(new_failures, {
                'first-run': 'api_first_run_results',
                'second-run': 'api_second_run_results',
            })
            yield self.report_to_results_db(results)
            new_failures = new_failures - ignored_flaky_failures
        new_failures_to_display = list(new_failures)[:self.NUM_FAILURES_TO_DISPLAY]
        new_failures_string = ', '.join(new_failures_to_display)

        yield self._addToLog('stderr', '\nFailures in API Test first run: {}'.format(list(first_run_failures)[:self.NUM_FAILURES_TO_DISPLAY]))
        yield self._addToLog('stderr', '\nFailures in API Test second run: {}'.format(list(second_run_failures)[:self.NUM_FAILURES_TO_DISPLAY]))
        yield self._addToLog('stderr', '\nFlaky Tests: {}'.format(flaky_failures_string))
        yield self._addToLog('stderr', '\nFailures in API Test on clean tree: {}'.format(clean_tree_failures_string))

        if new_failures:
            yield self._addToLog('stderr', '\nNew failures: {}\n'.format(new_failures_string))
            self.setProperty('new_api_failures_introduced_by_change', sorted(new_failures))
            self.build.results = FAILURE
            pluralSuffix = 's' if len(new_failures) > 1 else ''
            message = 'Found {} new API test failure{}{}: {}'.format(len(new_failures), pluralSuffix, exceed_note, new_failures_string)
            if len(new_failures) > self.NUM_FAILURES_TO_DISPLAY:
                message += ' ...'
            self.descriptionDone = message
            self.build.buildFinished([message], FAILURE)
            defer.returnValue(FAILURE)
        else:
            yield self._addToLog('stderr', '\nNo new failures\n')
            self.build.results = SUCCESS
            self.descriptionDone = 'Passed API tests'
            pluralSuffix = 's' if len(clean_tree_failures) > 1 else ''
            message = ''
            if clean_tree_failures:
                message = 'Found {} pre-existing API test failure{}: {}'.format(len(clean_tree_failures), pluralSuffix, clean_tree_failures_string)
                for clean_tree_failure in clean_tree_failures_to_display:
                    self.send_email_for_pre_existing_failure(clean_tree_failure)
            if len(clean_tree_failures) > self.NUM_FAILURES_TO_DISPLAY:
                message += ' ...'
            if flaky_failures:
                message += ' Found flaky tests: {}'.format(flaky_failures_string)
                for flaky_failure in flaky_failures:
                    self.send_email_for_flaky_failure(flaky_failure)
            if ignored_flaky_failures:
                message += f" Ignored pre-existing flakes: {', '.join(sorted(ignored_flaky_failures))}"
                self.setProperty('build_summary', message.strip())
            self.build.buildFinished([message], SUCCESS)
            defer.returnValue(SUCCESS)

    def send_email_for_flaky_failure(self, test_name):
        try:
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)
            history_url = '{}?suite=api-tests&test={}'.format(RESULTS_DB_URL, test_name)

            email_subject = 'Flaky test: {}'.format(test_name)
            email_text = 'Flaky test: {}\n\nBuild: {}\n\nBuilder: {}\n\nWorker: {}\n\nHistory: {}'.format(test_name, build_url, builder_name, worker_name, history_url)
            send_email_to_bot_watchers(email_subject, email_text, builder_name, 'flaky-{}'.format(test_name))
        except Exception as e:
            print('Error in sending email for flaky failure: {}'.format(e))

    def send_email_for_pre_existing_failure(self, test_name):
        try:
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            build_url = '{}#/builders/{}/builds/{}'.format(self.master.config.buildbotURL, self.build._builderid, self.build.number)
            history_url = '{}?suite=api-tests&test={}'.format(RESULTS_DB_URL, test_name)

            email_subject = 'Pre-existing test failure: {}'.format(test_name)
            email_text = 'Test {} failed on clean tree run in {}.\n\nBuilder: {}\n\nWorker: {}\n\nHistory: {}'.format(test_name, build_url, builder_name, worker_name, history_url)
            send_email_to_bot_watchers(email_subject, email_text, builder_name, 'preexisting-{}'.format(test_name))
        except Exception as e:
            print('Error in sending email for pre-existing failure: {}'.format(e))


class RunWebDriverTests(shell.Test, AddToLogMixin, ShellMixin):
    name = 'webdriver-tests'
    description = ['webdriver-tests running']
    descriptionDone = ['webdriver-tests']
    jsonFileName = 'webdriver_tests.json'
    logfiles = {'json': jsonFileName}
    command = ['python3', 'Tools/Scripts/run-webdriver-tests', '--verbose', WithProperties('--%(configuration)s'), f'--json-output={jsonFileName}']
    run_name = 'first_run'
    FAILING_STATUSES = ('FAIL', 'ERROR', 'TIMEOUT')
    NUM_FAILURES_TO_DISPLAY = 10

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, timeout=90 * 60, maxTime=3 * 60 * 60, sigtermTime=30, **kwargs)
        self.failures = set()
        self.error = None
        self.steps_to_add = []

    @staticmethod
    def test_files(failures):
        return sorted({failure.split('::', 1)[0] for failure in failures})

    def failures_of_run(self, run_name):
        return set(self.getProperty(f'webdriver_{run_name}_failures', []))

    def tests_to_run(self):
        return []

    @defer.inlineCallbacks
    def run(self):
        self.log_observer_json = logobserver.BufferLogObserver()
        self.addLogObserver('json', self.log_observer_json)

        self.command = self.command + customBuildFlag(self.getProperty('platform'), self.getProperty('fullPlatform'))
        self.command = self.command + (self.getProperty('additionalArguments') or []) + self.tests_to_run()
        if SHOULD_FILTER_LOGS is True:
            self.command = self.shell_command(' '.join(quote(argument) for argument in self.command) + ' 2>&1 | Tools/Scripts/filter-test-logs webdriver')

        rc = yield super().run()

        if SHOULD_FILTER_LOGS is True:
            self.steps_to_add += [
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
            ]

        failures = self.parse_failures()
        if failures is None:
            self.error = 'run-webdriver-tests produced no results'
        elif not failures and rc != SUCCESS:
            self.error = 'run-webdriver-tests failed without reporting a test failure'
        if self.error:
            yield self._addToLog('stderr', self.error)
            self.set_build_summary(self.error)
            self.build.addStepsAfterCurrentStep(self.steps_to_add)
            defer.returnValue(FAILURE)
            return

        self.failures = failures
        self.setProperty(f'webdriver_{self.run_name}_failures', sorted(failures))
        if failures:
            yield self._addToLog('test-failures', '\n'.join(sorted(failures)))
            rc = FAILURE
        self.evaluate()
        self.build.addStepsAfterCurrentStep(self.steps_to_add)
        defer.returnValue(rc)

    def parse_failures(self):
        try:
            results = json.loads(''.join(self.log_observer_json.getStdout().splitlines()))['results']
        except (ValueError, KeyError, TypeError):
            return None

        failures = set()
        for result in results:
            if result.get('status') == 'ERROR':
                failures.add(result['test'])
            for subtest in result.get('subtests', []):
                if subtest.get('status') in self.FAILING_STATUSES:
                    failures.add(f"{result['test']}::{subtest['name']}")
        return failures

    @classmethod
    def describe(cls, label, tests):
        tests = sorted(tests)
        message = f"{label}{'s' if len(tests) > 1 else ''}: {', '.join(tests[:cls.NUM_FAILURES_TO_DISPLAY])}"
        if len(tests) > cls.NUM_FAILURES_TO_DISPLAY:
            message += ' ...'
        return message

    def set_build_summary(self, message, force_success=False):
        self.descriptionDone = message
        self.setProperty('build_summary', message)
        if force_success:
            self.build.results = SUCCESS
            self.setProperty('force_build_success', True)

    def evaluate(self):
        if not self.failures:
            self.set_build_summary('Passed WebDriver tests')
            return
        self.steps_to_add += [
            ValidateChange(verifyPRClosed=False, addURLs=False),
            KillOldProcesses(),
            ReRunWebDriverTests(),
        ]

    def getResultSummary(self):
        if self.results == SUCCESS:
            return super().getResultSummary()
        if self.failures:
            return {'step': self.describe(f'{len(self.failures)} WebDriver test failure', self.failures)}
        if self.error:
            return {'step': self.error}
        return super().getResultSummary()


class ReRunWebDriverTests(RunWebDriverTests):
    name = 're-run-webdriver-tests'
    run_name = 'second_run'

    def tests_to_run(self):
        return self.test_files(self.failures_of_run('first_run'))

    def evaluate(self):
        first_run_failures = self.failures_of_run('first_run')
        if not first_run_failures & self.failures:
            self.set_build_summary(self.describe('Found flaky test', first_run_failures | self.failures), force_success=True)
            return

        self.steps_to_add += [RevertAppliedChanges(), CleanWorkingDirectory(), ValidateChange(verifyPRClosed=False, addURLs=False)]
        if self.getProperty('rebuild_without_change_on_builder', False):
            self.steps_to_add += [DownloadBuiltProduct(suffix=SUFFIX_WITHOUT_CHANGE), ExtractBuiltProduct()]
        else:
            self.steps_to_add.append(CompileWebKitWithoutChange(retry_build_on_failure=True))
        self.steps_to_add += [
            ValidateChange(verifyPRClosed=False, addURLs=False),
            KillOldProcesses(),
            RunWebDriverTestsWithoutChange(),
            AnalyzeWebDriverTestsResults(),
        ]


class RunWebDriverTestsWithoutChange(RunWebDriverTests):
    name = 'run-webdriver-tests-without-change'
    run_name = 'clean_tree_run'

    def tests_to_run(self):
        return self.test_files(self.failures_of_run('first_run') & self.failures_of_run('second_run'))

    def evaluate(self):
        pass


class AnalyzeWebDriverTestsResults(buildstep.BuildStep, AddToLogMixin):
    name = 'analyze-webdriver-tests-results'
    description = ['analyze-webdriver-tests-results']
    descriptionDone = ['analyze-webdriver-tests-results']

    @defer.inlineCallbacks
    def run(self):
        repeated_failures = set(self.getProperty('webdriver_first_run_failures', [])) & set(self.getProperty('webdriver_second_run_failures', []))
        clean_tree_failures = self.getProperty('webdriver_clean_tree_run_failures')
        if clean_tree_failures is None:
            message = 'Unable to run the WebDriver tests without the change'
            self.descriptionDone = message
            self.setProperty('build_summary', message)
            self.build.results = FAILURE
            defer.returnValue(FAILURE)
            return

        clean_tree_failures = set(clean_tree_failures)
        new_failures = repeated_failures - clean_tree_failures

        yield self._addToLog('stdio', f'Failures in both runs with the change: {sorted(repeated_failures)}\nFailures without the change: {sorted(clean_tree_failures)}\n')
        if new_failures:
            message = RunWebDriverTests.describe(f'Found {len(new_failures)} new WebDriver test failure', new_failures)
            self.descriptionDone = message
            self.setProperty('build_summary', message)
            self.build.results = FAILURE
            defer.returnValue(FAILURE)
            return

        message = 'Passed WebDriver tests'
        if pre_existing_failures := repeated_failures & clean_tree_failures:
            message += '; ' + RunWebDriverTests.describe('ignored pre-existing failure', pre_existing_failures)
        self.descriptionDone = message
        self.setProperty('build_summary', message)
        self.setProperty('force_build_success', True)
        self.build.results = SUCCESS
        defer.returnValue(SUCCESS)

    def getResultSummary(self):
        return {'step': self.descriptionDone}


class FindModifiedAPITests(shell.ShellCommand, AnalyzeChange):
    name = 'find-modified-api-tests'
    description = ['find-modified-api tests running']
    descriptionDone = ['Found modified API tests']
    RE_API_TEST = br'^(\+\+\+).*(Tools/TestWebKitAPI/Tests/.*\.(cpp|mm|m|swift))'
    RE_TEST_DEFINITION = re.compile(r'^[ \t]*TEST(?:_F)?\s*\(\s*(\w+)\s*,\s*(\w+)\s*\)', re.MULTILINE)
    RE_SWIFT_TYPE = re.compile(r'^\s*(?:@\w+(?:\([^)]*\))?\s+)*(?:(?:public|private|fileprivate|internal|final)\s+)*(?:struct|class|enum|actor|extension)\s+(\w+)')
    RE_SWIFT_TEST = re.compile(r'^\s*@Test\b')
    RE_SWIFT_FUNCTION = re.compile(r'\bfunc\s+(\w+)\s*\(')
    RE_HUNK = re.compile(r'^@@ -\d+(?:,\d+)? \+(\d+)(?:,(\d+))? @@', re.MULTILINE)
    RE_RAW_STRING_START = re.compile(r'R"([^()\\\s]{0,16})\(')
    API_TEST_PATHS = ['Tools/TestWebKitAPI/Tests/']
    BINARY_FOR_DIRECTORY = {
        'Tools/TestWebKitAPI/Tests/IPC/': 'TestIPC',
        'Tools/TestWebKitAPI/Tests/WGSL/': 'TestWGSL',
        'Tools/TestWebKitAPI/Tests/WebGPU/': 'TestWGSL',
        'Tools/TestWebKitAPI/Tests/WTF/': 'TestWTF',
    }
    MAX_TESTS = 250

    def __init__(self, skipBuildIfNoResult=True):
        self.skipBuildIfNoResult = skipBuildIfNoResult
        super().__init__(logEnviron=False)

    @classmethod
    def _open_raw_string_terminator(cls, line, terminator):
        position = 0
        while True:
            if terminator:
                found = line.find(terminator, position)
                if found == -1:
                    return terminator
                position = found + len(terminator)
            match = cls.RE_RAW_STRING_START.search(line, position)
            if not match:
                return None
            terminator = f'){match.group(1)}"'
            position = match.end()

    @classmethod
    def _closing_brace_line(cls, lines, definition, indentation, bound, swift):
        in_string_literal = False
        raw_string_terminator = None
        for number in range(definition + 1, bound + 1):
            line = lines[number - 1]
            was_in_string_literal = in_string_literal or raw_string_terminator is not None
            if swift:
                in_string_literal ^= line.count('\"\"\"') % 2 == 1
            else:
                raw_string_terminator = cls._open_raw_string_terminator(line, raw_string_terminator)
            if not was_in_string_literal and line.rstrip() in (indentation + '}', indentation + '};'):
                return number
        return bound

    @classmethod
    def _test_spans_from_content(cls, content, swift=False):
        lines = content.splitlines()
        starts = []
        if swift:
            suite = None
            pending_swift_test = None
            in_string_literal = False
            for number, line in enumerate(lines, 1):
                was_in_string_literal = in_string_literal
                in_string_literal ^= line.count('\"\"\"') % 2 == 1
                if was_in_string_literal:
                    continue
                type_match = cls.RE_SWIFT_TYPE.match(line)
                if type_match and pending_swift_test is None:
                    suite = type_match.group(1)
                    starts.append((None, None, number, number, ''))
                if cls.RE_SWIFT_TEST.match(line):
                    pending_swift_test = number
                if pending_swift_test is not None and (function := cls.RE_SWIFT_FUNCTION.search(line)):
                    if suite:
                        starts.append((suite, function.group(1), pending_swift_test, number, line[:len(line) - len(line.lstrip())]))
                    pending_swift_test = None
        else:
            for match in cls.RE_TEST_DEFINITION.finditer(content):
                number = content.count('\n', 0, match.start()) + 1
                line = lines[number - 1]
                starts.append((match.group(1), match.group(2), number, number, line[:len(line) - len(line.lstrip())]))
        spans = []
        for index, (span_suite, test, first, definition, indentation) in enumerate(starts):
            if test is None:
                continue
            bound = starts[index + 1][2] - 1 if index + 1 < len(starts) else len(lines)
            spans.append((span_suite, test, first, cls._closing_brace_line(lines, definition, indentation, bound, swift)))
        return spans

    @classmethod
    def _changed_line_ranges(cls, diff):
        ranges = []
        for start, count in cls.RE_HUNK.findall(diff):
            first = int(start)
            ranges.append((first, first + max(int(count or 1), 1) - 1))
        return ranges

    @classmethod
    def _get_binary_for_test_path(cls, file_path):
        """FilterAPITestsForPlatform corrects the tests this guesses wrong using run-api-tests --dump."""
        for directory, binary in cls.BINARY_FOR_DIRECTORY.items():
            if file_path.startswith(directory):
                return binary
        return 'TestWebKitAPI'

    @classmethod
    def _tests_in_file(cls, file_path, content, diff):
        swift = file_path.endswith('.swift')
        binary = cls._get_binary_for_test_path(file_path)
        changed = cls._changed_line_ranges(diff)
        tests = []
        for suite, test, first, last in cls._test_spans_from_content(content, swift=swift):
            item = {
                'file': file_path,
                'test': f'{binary}.{suite}/{test}()' if swift else f'{binary}.{suite}.{test}',
                'touched': any(first <= changed_last and changed_first <= last for changed_first, changed_last in changed),
            }
            if swift:
                item['swift'] = [suite, test]
            tests.append(item)
        return sorted(tests, key=lambda item: not item['touched'])

    @defer.inlineCallbacks
    def _command_output(self, command):
        log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', log_observer)
        self.command = command
        rc = yield super().run()
        defer.returnValue(log_observer.getStdout() if rc == SUCCESS else None)

    @defer.inlineCallbacks
    def run(self):
        remote = self.getProperty('remote', 'origin')
        base_ref = self.getProperty('github.base.ref', 'main')
        # Use triple-dot diff to compare merge-base with HEAD (only PR changes)
        merge_base_range = f'remotes/{remote}/{base_ref}...HEAD'

        all_changed_files = self._get_changed_files()
        if not all_changed_files:
            yield self._addToLog('stdio', 'No changed files found, using git diff against base branch\n')
            log_text = yield self._command_output(['git', 'diff', merge_base_range, '--name-only'])
            if log_text is None:
                return defer.returnValue(SKIPPED)
            changed_files = [f for f in log_text.splitlines() if any(f.startswith(path) for path in self.API_TEST_PATHS)]
        else:
            yield self._addToLog('stdio', 'Found changed files, analyzing for API test changes\n')
            changed_files = self.find_test_names_from_changed_files(all_changed_files)

        if not changed_files:
            yield self._addToLog('stdio', 'No API test files were modified\n')
            self.setProperty('modified_api_tests', [])
            if self.skipBuildIfNoResult:
                self.build.results = SKIPPED
                self.build.buildFinished([f"Pull request {self.getProperty('github.number', '')} doesn't modify any API tests"], SKIPPED)
            return defer.returnValue(SKIPPED)

        yield self._addToLog('stdio', f'Found {len(changed_files)} modified API test file(s):\n')
        for file_path in sorted(changed_files):
            yield self._addToLog('stdio', f'  - {file_path}\n')

        # Note: Files are on the worker, not master, so we use git show to read content
        all_tests = []
        seen_tests = set()
        for file_path in sorted(changed_files):
            content = yield self._command_output(['git', 'show', f'HEAD:{file_path}'])
            if content is None:
                yield self._addToLog('stdio', f'  Warning: Could not read {file_path} via git show\n')
                continue
            diff = yield self._command_output(['git', 'diff', '-U0', merge_base_range, '--', file_path])
            tests = [item for item in self._tests_in_file(file_path, content, diff or '') if item['test'] not in seen_tests]
            seen_tests.update(item['test'] for item in tests)
            touched_count = sum(1 for item in tests if item['touched'])
            yield self._addToLog('stdio', f'  Extracted {len(tests)} test(s) from {file_path}, {touched_count} of them added or modified\n')
            all_tests.extend(tests)

        if not all_tests:
            yield self._addToLog('stdio', '\nCould not extract test names from modified files, will skip parallel safety testing\n')
            self.setProperty('modified_api_tests', [])
            return defer.returnValue(SKIPPED)

        all_tests.sort(key=lambda item: not item['touched'])
        if len(all_tests) > self.MAX_TESTS:
            yield self._addToLog('stdio', f'\nWarning: Truncating to {self.MAX_TESTS} tests (was {len(all_tests)})\n')
            all_tests = all_tests[:self.MAX_TESTS]
        yield self._addToLog('stdio', f'\nIdentified {len(all_tests)} API test(s) for parallel safety testing:\n')
        for item in all_tests:
            yield self._addToLog('stdio', f"  - {item['test']}{' (added or modified)' if item['touched'] else ''}\n")

        self.setProperty('modified_api_tests', all_tests)
        defer.returnValue(SUCCESS)

    def find_test_names_from_changed_files(self, changed_files):
        """Find modified API test files from changed files"""
        test_files = []
        for line in changed_files.splitlines():
            match = re.search(self.RE_API_TEST, line, re.IGNORECASE)
            if match:
                test_name = match.group(2).decode('utf-8')
                test_files.append(test_name)
        return list(set(test_files))

    def getResultSummary(self):
        modified_tests = self.getProperty('modified_api_tests', [])
        if self.results == SUCCESS and modified_tests:
            return {'step': f'Found {len(modified_tests)} modified API test(s)'}
        if self.results == SKIPPED:
            return {'step': 'No API tests modified'}
        return super().getResultSummary()


class FilterAPITestsForPlatform(shell.ShellCommand, AddToLogMixin):
    name = 'filter-api-tests-for-platform'
    description = ['filtering api tests for platform']
    descriptionDone = ['filtered api tests']
    UNSUPPORTED_PLATFORMS = ['gtk', 'wpe']
    DEFAULT_IOS_SIMULATORS = 3

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, timeout=120, **kwargs)

    def doStepIf(self, step):
        platform = self.getProperty('platform')
        if platform in self.UNSUPPORTED_PLATFORMS:
            return False
        return bool(self.getProperty('modified_api_tests', []))

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)

    @defer.inlineCallbacks
    def run(self):
        modified_tests = self.getProperty('modified_api_tests', [])
        if not modified_tests:
            defer.returnValue(SKIPPED)

        platform = self.getProperty('platform')
        configuration = self.getProperty('configuration', 'debug')

        MAX_TESTS = max(1, self.child_processes(self.getProperty('additionalArguments')) - 1) if platform == 'ios' else 30

        self.log_observer = logobserver.BufferLogObserver(wantStdout=True, wantStderr=True)
        self.addLogObserver('stdio', self.log_observer)

        self.command = [
            'python3', 'Tools/Scripts/run-api-tests',
            '--dump',
            '--skip-blocklisted',
            f'--{configuration}',
        ]
        self.command += customBuildFlag(platform, self.getProperty('fullPlatform'))

        yield self._addToLog('stdio', f'Querying available tests on this platform...\n')
        yield self._addToLog('stdio', f'Command: {" ".join(self.command)}\n\n')

        rc = yield super().run()

        if rc != SUCCESS:
            yield self._addToLog('stdio', '\nWarning: Could not query available tests, proceeding with all tests\n')
            # Fall back to all tests without filtering
            all_test_names = [item['test'] for item in modified_tests]
            self.setProperty('modified_api_tests', all_test_names[:MAX_TESTS])
            defer.returnValue(SUCCESS)

        available_tests = set()
        log_text = self.log_observer.getStdout() + self.log_observer.getStderr()
        for line in log_text.splitlines():
            line = line.strip()
            if line and '.' in line and not line.startswith('Command:'):
                available_tests.add(line)

        yield self._addToLog('stdio', f'\nFound {len(available_tests)} available tests on this platform\n')

        touched_by_file = {}
        untouched_by_file = {}
        filtered_out = 0
        available_by_name = self.index_available_tests(available_tests)
        for item in modified_tests:
            test_names = self.available_test_names(item, available_by_name)
            if not test_names:
                filtered_out += 1
                continue
            tests_by_file = touched_by_file if item.get('touched') else untouched_by_file
            tests_by_file.setdefault(item['file'], []).extend(test_names)

        if filtered_out:
            yield self._addToLog('stdio', f'Filtered out {filtered_out} test(s) not available on this platform\n')

        selected_tests = []
        for tests_by_file in (touched_by_file, untouched_by_file):
            selected_tests += self.round_robin(tests_by_file, MAX_TESTS - len(selected_tests), set(selected_tests))

        total_available = len({test for tests_by_file in (touched_by_file, untouched_by_file) for tests in tests_by_file.values() for test in tests})
        truncated_count = total_available - len(selected_tests)

        if selected_tests:
            yield self._addToLog('stdio', f'Selected {len(selected_tests)} test(s) for parallel safety testing:\n')
            for test in selected_tests:
                yield self._addToLog('stdio', f'  - {test}\n')
            if truncated_count:
                yield self._addToLog('stdio', f'({truncated_count} test(s) skipped due to {MAX_TESTS} test limit)\n')
        else:
            yield self._addToLog('stdio', 'No modified tests are available on this platform\n')

        self.setProperty('modified_api_tests', selected_tests)
        defer.returnValue(SUCCESS if selected_tests else SKIPPED)

    @staticmethod
    def child_processes(additional_arguments):
        for argument in additional_arguments or []:
            if argument.startswith('--child-processes='):
                return int(argument.split('=', 1)[1])
        return FilterAPITestsForPlatform.DEFAULT_IOS_SIMULATORS

    @staticmethod
    def index_available_tests(available_tests):
        by_name = {}
        by_swift_function = {}
        for test in available_tests:
            if '.' not in test:
                continue
            name = test.split('.', 1)[1]
            by_name.setdefault(name, []).append(test)
            if '/' in name and name.endswith(')'):
                components = name.split('/')
                by_swift_function.setdefault(components[-1].split('(', 1)[0], []).append((components[:-1], test))
        return by_name, by_swift_function

    @staticmethod
    def available_test_names(item, available_by_name):
        by_name, by_swift_function = available_by_name
        if item.get('swift'):
            suite, function = item['swift']
            return sorted(test for suites, test in by_swift_function.get(function, []) if suite in suites)
        return sorted(by_name.get(item['test'].split('.', 1)[1], []))

    @staticmethod
    def round_robin(tests_by_file, limit, already_selected):
        selected = []
        iterators = [iter(tests) for tests in tests_by_file.values()]
        while iterators and len(selected) < limit:
            for iterator in list(iterators):
                if len(selected) >= limit:
                    break
                test = next(iterator, None)
                if test is None:
                    iterators.remove(iterator)
                elif test not in already_selected:
                    already_selected.add(test)
                    selected.append(test)
        return selected

    def doStepIf(self, step):
        return bool(self.getProperty('modified_api_tests', []))

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)

    def getResultSummary(self):
        modified_tests = self.getProperty('modified_api_tests', [])
        if self.results == SUCCESS and modified_tests:
            return {'step': f'{len(modified_tests)} test(s) available on platform'}
        if self.results == SKIPPED:
            return {'step': 'No tests available on platform'}
        return super().getResultSummary()


class RunAPITestsParallelSafety(RunAPITests):
    name = 'run-api-tests-parallel-safety'
    description = ['api-tests-parallel-safety running']
    descriptionDone = ['api-tests-parallel-safety']
    suffix = 'parallel_safety'
    UNSUPPORTED_PLATFORMS = ['gtk', 'wpe']

    def doStepIf(self, step):
        platform = self.getProperty('platform')
        if platform in self.UNSUPPORTED_PLATFORMS:
            return False
        return bool(self.getProperty('modified_api_tests', []))

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)

    @defer.inlineCallbacks
    def run(self):
        self.log_observer_json = logobserver.BufferLogObserver()
        self.addLogObserver('json', self.log_observer_json)
        self.log_observer = ParseByLineLogObserver(self.parseOutputLine)
        self.addLogObserver('stdio', self.log_observer)

        modified_tests_raw = self.getProperty('modified_api_tests', [])
        if not modified_tests_raw:
            return defer.returnValue(SKIPPED)

        # Handle both dict format (from FindModifiedAPITests) and string format (from FilterAPITestsForPlatform)
        modified_tests = []
        for item in modified_tests_raw:
            if isinstance(item, dict):
                modified_tests.append(item.get('test', ''))
            else:
                modified_tests.append(item)
        modified_tests = [t for t in modified_tests if t]  # Filter empty strings

        if not modified_tests:
            return defer.returnValue(SKIPPED)

        platform = self.getProperty('platform')
        configuration = self.getProperty('configuration', 'debug')

        # Build command
        self.command = [
            'python3', 'Tools/Scripts/run-api-tests',
            '--timestamps', '--no-build',
            f'--{configuration}',
            '--verbose',
            f'--json-output={self.jsonFileName}'
        ]
        if self._should_apply_failure_limits():
            self.command.append('--skip-failing-tests')

        self.command += customBuildFlag(platform, self.getProperty('fullPlatform'))
        self.command += self.getProperty('additionalArguments') or []
        self.command.append('--skip-blocklisted')

        # Add each test with its own --test-parallel-safety flag
        for test in modified_tests:
            self.command += ['--test-parallel-safety', test]

        if SHOULD_FILTER_LOGS is True:
            self.command = self.shell_command(' '.join(quote(str(argument)) for argument in self.command) + ' 2>&1 | Tools/Scripts/filter-test-logs api')

        yield self._addToLog('stdio', f'Running parallel safety testing on {len(modified_tests)} test(s)\n')
        yield self._addToLog('stdio', f'Command: {" ".join(self.command)}\n\n')

        rc = yield shell.Test.run(self)

        if self.failedTestCount:
            rc = FAILURE

        if rc == FAILURE:
            failures = yield self.parse_and_set_failures()
            unsafe_tests = sorted(set(failures).intersection(modified_tests))
            background_failures = sorted(set(failures).difference(modified_tests))
            if background_failures:
                yield self._addToLog('background-failures', f"Ignoring {len(background_failures)} failure(s) in tests that only ran as background load: {', '.join(background_failures)}\n")
            if unsafe_tests:
                self.failedTestCount = len(unsafe_tests)
                self.report_tests_unsafe_in_parallel(unsafe_tests)
            elif failures:
                self.failedTestCount = len(background_failures)
                rc = WARNINGS

        if SHOULD_FILTER_LOGS is True:
            self.steps_to_add += [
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
            ]

        self.build.addStepsAfterCurrentStep(self.steps_to_add)
        defer.returnValue(rc)

    def doOnFailure(self):
        # No retry needed for parallel safety tests - failures are legitimate
        pass

    def report_tests_unsafe_in_parallel(self, tests):
        """Fail the build even though the API test runs passed, which would otherwise make SetBuildSummary report success."""
        pluralSuffix = 's' if len(tests) > 1 else ''
        pronoun = 'them' if len(tests) > 1 else 'it'
        message = f"Found {len(tests)} API test{pluralSuffix} that failed when run in parallel: {', '.join(tests[:self.NUM_FAILURES_TO_DISPLAY])}"
        if len(tests) > self.NUM_FAILURES_TO_DISPLAY:
            message += ' ...'
        message += f'. Fix {pronoun} or add {pronoun} to Tools/Scripts/webkitpy/api_tests/blocklist.txt'
        self.descriptionDone = message
        self.build.results = FAILURE
        self.setProperty('force_build_success', False)
        self.setProperty('build_summary', message)

    def analyze_failures_using_results_db(self, failures):
        # Skip results DB checking for parallel safety tests
        pass

    def getResultSummary(self):
        if self.results == SKIPPED:
            return {'step': 'No API tests to check for parallel safety'}

        modified_tests = self.getProperty('modified_api_tests', [])
        if self.results == SUCCESS:
            return {'step': f'Passed parallel safety for {len(modified_tests)} test(s)'}
        if self.results == WARNINGS:
            return {'step': f'Passed parallel safety for {len(modified_tests)} test(s), ignored {self.failedTestCount} background failure(s)'}

        if self.failedTestCount:
            self.failedTestPluralSuffix = '' if self.failedTestCount == 1 else 's'
            status = f'{self.failedTestCount} parallel safety test{self.failedTestPluralSuffix} failed'
            return {'step': status}

        return super().getResultSummary()


class FindChangedAPITests(shell.ShellCommand):
    name = 'find-changed-api-tests'
    description = ['finding changed api tests']
    descriptionDone = ['Found changed API tests']
    RE_CHANGED_TEST = re.compile(r'^    (?P<test>\S+) \((?P<path>\S+)\)$')

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, timeout=5 * 60, **kwargs)

    @defer.inlineCallbacks
    def run(self):
        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)

        platform = self.getProperty('platform')
        base = f"remotes/{self.getProperty('remote', 'origin')}/{self.getProperty('github.base.ref', DEFAULT_BRANCH)}"
        self.command = ['python3', f'Tools/Scripts/run-{platform}-tests', f"--{self.getProperty('configuration')}", '--changed-since', base, '-l']

        rc = yield super().run()
        changed_tests = {}
        if rc == SUCCESS:
            for line in self.log_observer.getStdout().splitlines():
                if match := self.RE_CHANGED_TEST.match(line):
                    changed_tests[match.group('test')] = match.group('path')
        self.setProperty('changed_api_tests', changed_tests)

        if rc != SUCCESS:
            return defer.returnValue(WARNINGS)
        return defer.returnValue(SUCCESS if changed_tests else SKIPPED)

    def hideStepIf(self, results, step):
        return results == SKIPPED

    def getResultSummary(self):
        changed_tests = self.getProperty('changed_api_tests', {})
        if self.results == SUCCESS:
            return {'step': f'Found {len(changed_tests)} changed API test(s)'}
        if self.results == SKIPPED:
            return {'step': 'No API tests changed'}
        if self.results == WARNINGS:
            return {'step': 'Unable to find changed API tests'}
        return super().getResultSummary()


class RunAPITestsInStressMode(RunAPITests):
    name = 'run-api-tests-in-stress-mode'
    description = ['running changed API tests in stress mode']
    suffix = 'api_stress_mode'
    haltOnFailure = True
    REPEAT_EACH = 20

    def doStepIf(self, step):
        return bool(self.getProperty('changed_api_tests', {}))

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)

    def changed_expectations(self):
        tests = set()
        for test, path in self.getProperty('changed_api_tests', {}).items():
            if path.endswith('TestExpectations.json'):
                program, separator, test_case = test.partition(':')
                tests.add(f'{program}.{test_case}' if separator and not test_case.startswith('/') else test)
        return tests

    def has_changed_expectation(self, failure):
        tests = self.changed_expectations()
        return failure in tests or any(failure.startswith((f'{test}:', f'{test}.')) for test in tests)

    @defer.inlineCallbacks
    def run(self):
        self.log_observer_json = logobserver.BufferLogObserver()
        self.addLogObserver('json', self.log_observer_json)
        self.log_observer = ParseByLineLogObserver(self.parseOutputLine)
        self.addLogObserver('stdio', self.log_observer)

        platform = self.getProperty('platform')
        changed_tests = sorted(self.getProperty('changed_api_tests', {}))
        self.command = ['python3', f'Tools/Scripts/run-{platform}-tests', f"--{self.getProperty('configuration')}",
                        f'--json-output={self.jsonFileName}', '--repeat-each', str(self.REPEAT_EACH)] + [quote(test) for test in changed_tests]
        if SHOULD_FILTER_LOGS is True:
            self.command = self.shell_command(' '.join(self.command) + ' 2>&1 | Tools/Scripts/filter-test-logs api')

        rc = yield shell.Test.run(self)
        failures = yield self.parse_and_set_failures()
        if rc not in [SUCCESS, WARNINGS] and not failures:
            message = f'{RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE}, but its results could not be parsed'
            self.descriptionDone = message
            self.setProperty('build_summary', message)
        elif failures:
            yield self._addToLog(self.test_failures_log_name, '\n'.join(failures))
            excusable = [failure for failure in failures if not self.has_changed_expectation(failure)]
            excused_flakes = set()
            if excusable:
                yield self.filter_api_test_failures_using_results_db(excusable)
                if remaining := set(self.failing_tests_filtered):
                    excused_flakes = yield self.pre_existing_flakes_using_results_db(remaining)
                    self.pre_existing_flakes_in_results_db = {test: self.pre_existing_flakes_in_results_db[test] for test in excused_flakes}
            excused = set(self.pre_existing_failures_in_results_db) | excused_flakes
            if blamed := sorted(set(failures) - excused):
                message = f"{RunWebKitTestsInStressMode.FAILURE_MSG_IN_STRESS_MODE}: {', '.join(blamed[:self.NUM_FAILURES_TO_DISPLAY])}"
                if len(blamed) > self.NUM_FAILURES_TO_DISPLAY:
                    message += ' ...'
                self.descriptionDone = message
                self.setProperty('build_summary', message)
                rc = FAILURE
            else:
                self.descriptionDone = self.results_db_ignore_message()
                rc = SUCCESS
        else:
            self.descriptionDone = f'Passed {len(changed_tests)} changed API test(s) {self.REPEAT_EACH} times'

        if SHOULD_FILTER_LOGS is True:
            self.steps_to_add += [
                GenerateS3URL(
                    f"{self.getProperty('fullPlatform')}-{self.getProperty('archForUpload')}-{self.getProperty('configuration')}-{self.name}",
                    extension='txt',
                    additions=f'{self.build.number}',
                    content_type='text/plain',
                    alwaysRun=True,
                ), UploadFileToS3(
                    'logs.txt',
                    links={self.name: 'Full logs'},
                    content_type='text/plain',
                    alwaysRun=True,
                )
            ]
        self.build.addStepsAfterCurrentStep(self.steps_to_add)
        defer.returnValue(rc)

    def getResultSummary(self):
        if self.cancelled_due_to_huge_logs:
            return {'step': MSG_FOR_EXCESSIVE_LOGS, 'build': MSG_FOR_EXCESSIVE_LOGS}
        return {'step': self.descriptionDone if isinstance(self.descriptionDone, str) else self.name}


class ArchiveTestResults(shell.ShellCommand):
    command = ['python3', 'Tools/CISupport/test-result-archive',
               Interpolate('--platform=%(prop:platform)s'), Interpolate('--%(prop:configuration)s'), 'archive']
    name = 'archive-test-results'
    description = ['archiving test results']
    descriptionDone = ['Archived test results']
    haltOnFailure = True

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)


class UploadTestResults(transfer.FileUpload):
    name = 'upload-test-results'
    descriptionDone = ['Uploaded test results']
    workersrc = 'layout-test-results.zip'
    haltOnFailure = True

    def __init__(self, identifier='', **kwargs):
        if identifier and not identifier.startswith('-'):
            identifier = '-{}'.format(identifier)
        kwargs['workersrc'] = self.workersrc
        kwargs['masterdest'] = Interpolate('public_html/results/%(prop:buildername)s/%(prop:change_id)s-%(prop:buildnumber)s{}.zip'.format(identifier))
        kwargs['mode'] = 0o0644
        kwargs['blocksize'] = 1024 * 256
        kwargs['maxsize'] = MAX_UPLOAD_SIZE
        super().__init__(**kwargs)

    def resultsDownloadURL(self):
        path = self.masterdest.replace('public_html/results/', '')
        return '{}{}'.format(S3_RESULTS_URL, path)

    def getLastBuildStepByName(self, name):
        for step in reversed(self.build.executedSteps):
            if name in step.name:
                return step
        return None

    def addCustomURLs(self):
        step = self.getLastBuildStepByName(RunWebKitTests.name)
        if not step:
            step = self
        step.addURL('download layout test results', self.resultsDownloadURL())

    @defer.inlineCallbacks
    def run(self):
        rc = yield super().run()
        if rc == SUCCESS:
            self.addCustomURLs()
        defer.returnValue(rc)


class ExtractTestResults(master.MasterShellCommand):
    name = 'extract-test-results'
    descriptionDone = ['Extracted test results']
    renderables = ['resultDirectory', 'zipFile']
    haltOnFailure = False
    flunkOnFailure = False

    def __init__(self, identifier=''):
        if identifier and not identifier.startswith('-'):
            identifier = '-{}'.format(identifier)

        self.zipFile = Interpolate('public_html/results/%(prop:buildername)s/%(prop:change_id)s-%(prop:buildnumber)s{}.zip'.format(identifier))
        self.resultDirectory = Interpolate('public_html/results/%(prop:buildername)s/%(prop:change_id)s-%(prop:buildnumber)s{}'.format(identifier))
        self.command = ['python3', '../Shared/extract-zip', self.zipFile, self.resultDirectory]

        super().__init__(command=self.command, logEnviron=False)

    def resultDirectoryURL(self):
        path = self.resultDirectory.replace('public_html/results/', '') + '/'
        return '{}{}'.format(S3_RESULTS_URL, path)

    def getLastBuildStepByName(self, name):
        for step in reversed(self.build.executedSteps):
            if name in step.name:
                return step
        return None

    def addCustomURLs(self):
        step = self.getLastBuildStepByName(RunWebKitTests.name)
        if not step:
            step = self
        step.addURL('view layout test results', self.resultDirectoryURL() + 'results.html')

    def archiveSizeText(self):
        try:
            size = os.path.getsize(self.zipFile)
        except OSError:
            return ''
        return f' ({size / (1024 * 1024):.1f} MB archive)'

    @defer.inlineCallbacks
    def run(self):
        size_text = self.archiveSizeText()
        try:
            rc = yield super().run()
        except Exception as e:
            # Extraction just unzips the already-uploaded results archive on the buildmaster; a
            # stall or kill here (e.g. disk pressure) shouldn't fail the build, the tests already ran.
            if getattr(self, 'stdio_log', None) is not None:
                yield self.stdio_log.addStdout(f'\nFailed to extract test results{size_text}: {e}\n')
            rc = FAILURE
        self.addCustomURLs()
        self.descriptionDone = [f'Extracted test results{size_text}' if rc == SUCCESS else f'Failed to extract test results{size_text}']
        defer.returnValue(rc)


class PrintConfiguration(steps.ShellSequence, ShellMixin):
    name = 'configuration'
    description = ['configuration']
    haltOnFailure = False
    flunkOnFailure = False
    warnOnFailure = False
    logEnviron = False
    command_list_generic = [['hostname']]
    command_list_apple = [['df', '-hl'], ['date'], ['sw_vers'], ['uname', '-m'], ['system_profiler', 'SPSoftwareDataType', 'SPHardwareDataType'], ['cat', '/usr/share/zoneinfo/+VERSION'], ['xcodebuild', '-sdk', '-version']]
    command_list_linux = [['df', '-hl', '--exclude-type=fuse.portal'], ['date'], ['uname', '-a'], ['uname', '-m'], ['uptime']]
    command_list_win = [['cmd', '/c', 'ver']]

    def __init__(self, **kwargs):
        super().__init__(timeout=60, **kwargs)
        self.commands = []
        self.log_observer = logobserver.BufferLogObserver(wantStderr=True)
        self.addLogObserver('stdio', self.log_observer)

    @defer.inlineCallbacks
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
        elif platform == 'win':
            command_list.extend(self.command_list_win)

        for command in command_list:
            self.commands.append(util.ShellArg(command=command, logname='stdio'))
        rc = yield super().run()
        logs = self.log_observer.getStdout() + self.log_observer.getStderr()
        self.parseAndValidate(logs)
        defer.returnValue(rc)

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

    def parseAndValidate(self, logText):
        os_version, os_name, xcode_version = '', '', ''

        # GlibPort.architecture maps aarch64 to arm64, which is the name results.webkit.org stores.
        if match := re.search(r'^(arm64|arm64_32|aarch64|x86_64)$', logText, re.MULTILINE):
            self.setProperty('machine_architecture', 'arm64' if match.group(1) == 'aarch64' else match.group(1))

        match = re.search('ProductVersion:[ \t]*(.+?)\n', logText)
        if match:
            os_version = match.group(1).strip()
            os_name = self.convert_build_to_os_name(os_version)

        # Windows post-commit testers report platform.win32_ver()'s major.minor.build ('10.0.26100'),
        # which `ver` prints followed by the revision, and name it after the major version.
        if match := re.search(r'Microsoft Windows \[Version (\d+)\.(\d+)\.(\d+)', logText):
            os_version = '.'.join(match.groups())
            os_name = f'Win{match.group(1)}'

        xcode_re = sdk_re = 'Xcode[ \t]+?([0-9.]+?)\n'
        match = re.search(xcode_re, logText)
        if match:
            xcode_version = match.group(1).strip()

        match = re.search('BuildVersion:[ \t]*(.+?)\n', logText)
        if match:
            build_version = match.group(1).strip()
            self.setProperty('build_version', build_version)

        self.setProperty('os_version', os_version)
        self.setProperty('os_name', os_name)
        self.setProperty('xcode_version', xcode_version)

        deployment_target_builder = self.getProperty('deployment_target_builder')
        os_version_builder = self.getProperty('os_version_builder', '')
        xcode_version_builder = self.getProperty('xcode_version_builder', '')

        os_major, os_minor = os_version.split('.')[:2] if '.' in os_version else (os_version, '0')
        if deployment_target_builder:
            # Compare the builder's deployment target with the machine's OS
            # version.
            dt_major, dt_minor = deployment_target_builder.split('.')[:2]
            if dt_major != os_major or dt_minor > os_minor:
                message = f'Error: Builder deploys to {deployment_target_builder}, but this machine is running {os_version}'
                details = message + ('\nPossible configuration issue. Either this machine should be upgraded to the '
                                     'deployment OS or newer, or the build configuration should change to target the '
                                     'intended testing OS.')
                self.build.stopBuild(reason=details, results=FAILURE)
                self.build.buildFinished([message], FAILURE)
        elif os_version_builder and xcode_version_builder:
            # Binaries built on one minor OS or Xcode release run fine on another minor release of the same major version.
            # FIXME: Make the fleet uniform so builders and testers run the same minor OS and Xcode releases, then compare minor versions again.
            ob_major = os_version_builder.split('.')[0]
            xb_major = xcode_version_builder.split('.')[0]
            xc_major = xcode_version.split('.')[0]
            if os_major != ob_major or xc_major != xb_major:
                message = f'Error: OS/SDK version mismatch, please inform an admin.'
                detailed_message = message + f' Builder: OS={os_version_builder}, Xcode={xcode_version_builder}; Tester: OS={os_version}, Xcode={xcode_version}'
                self.build.stopBuild(reason=detailed_message, results=FAILURE)
                self.build.buildFinished([message], FAILURE)

    def getResultSummary(self):
        if self.results not in [SUCCESS, WARNINGS, EXCEPTION]:
            return {'step': 'Failed to print configuration'}

        configuration = 'Printed configuration'
        os_version = self.getProperty('os_version', '')
        if os_version:
            os_name = self.getProperty('os_name', '') or self.convert_build_to_os_name(os_version)
            configuration = 'OS: {} ({})'.format(os_name, os_version)

        xcode_version = self.getProperty('xcode_version', '')
        if xcode_version:
            configuration += ', Xcode: {}'.format(xcode_version)
        return {'step': configuration}


class CleanGitRepo(steps.ShellSequence, ShellMixin):
    name = 'clean-up-git-repo'
    haltOnFailure = False
    flunkOnFailure = False
    logEnviron = False

    def __init__(self, default_branch=DEFAULT_BRANCH, remote=DEFAULT_REMOTE, **kwargs):
        super().__init__(timeout=5 * 60, **kwargs)
        self.default_branch = default_branch
        self.git_remote = remote

    def run(self):
        self.commands = []
        stale_git_files = ['gc.log', 'index.lock', 'packed-refs.lock', 'packed-refs.new', 'HEAD.lock', 'config.lock', 'FETCH_HEAD.lock']
        for stale_file in stale_git_files:
            if self.getProperty('platform', '*') == 'win':
                path = r'.git\{}'.format(stale_file)
                command = self.shell_command(r'del {} || {}'.format(path, self.shell_exit_0()))
            else:
                path = '.git/{}'.format(stale_file)
                command = self.shell_command('rm -f {} || {}'.format(path, self.shell_exit_0()))
            self.commands.append(util.ShellArg(command=command, logname='stdio'))

        for command in [
            self.shell_command('git rebase --abort || {}'.format(self.shell_exit_0())),
            self.shell_command('git cherry-pick --abort || {}'.format(self.shell_exit_0())),
            ['git', 'clean', '-f', '-d'],  # Remove any left-over layout test results, added files, etc.
            self.shell_command(f'git switch --progress -d --discard-changes {self.git_remote}/{self.default_branch} || git switch --progress -d --discard-changes {self.default_branch} || git switch --progress -d --discard-changes'),  # Detach to either origin/main or main or HEAD
            self.shell_command(f"git for-each-ref --format='delete %(refname) %(objectname)' refs/heads | git update-ref --stdin || {self.shell_exit_0()}"),  # Delete all local branches
            ['git', 'branch', '--no-track', self.default_branch],  # Create local instance of branch from HEAD, but don't track it
            self.shell_command("git remote | grep -v '{}$' | xargs -L 1 git remote rm || {}".format(self.git_remote, self.shell_exit_0())),
            ['git', 'prune'],
        ]:
            self.commands.append(util.ShellArg(command=command, logname='stdio'))
        return super().run()

    def getResultSummary(self):
        if self.results != SUCCESS:
            return {'step': 'Encountered some issues during cleanup'}
        return {'step': 'Cleaned up git repository'}


class CleanWebKitBuildIfBaseChanged(steps.ShellSequence):
    # EWS workers reuse a worker's build directory across consecutive builds, keyed by builder
    # rather than base branch. A build whose base branch differs from the previous build on the
    # same worker+builder would otherwise reuse a stale, incompatible WebKitBuild and fail to
    # compile with unrelated errors (e.g. mismatched installed headers). This step deletes
    # WebKitBuild whenever the base branch changes, so such builds start clean, while preserving
    # incremental builds when the base branch is unchanged. On single-branch queues (e.g.
    # main-only) it is a no-op. It never fails the build.
    name = 'clean-webkitbuild-if-base-changed'
    description = ['Checking base branch for WebKitBuild reuse']
    descriptionDone = ['Checked base branch for WebKitBuild reuse']
    haltOnFailure = False
    flunkOnFailure = False
    warnOnFailure = False
    logEnviron = False

    def __init__(self, **kwargs):
        super().__init__(timeout=15 * 60, **kwargs)

    def run(self):
        base_ref = self.getProperty('github.base.ref', DEFAULT_BRANCH) or DEFAULT_BRANCH
        command = ['python3', 'Tools/CISupport/clean-webkitbuild-if-base-changed', '--current-branch', base_ref]
        self.commands = [util.ShellArg(command=command, logname='stdio')]
        return super().run()

    def getResultSummary(self):
        if self.results != SUCCESS:
            return {'step': 'Encountered an issue checking the base branch (ignored)'}
        return {'step': self.descriptionDone[0]}


class AcquireLandingLock(buildstep.BuildStep, AddToLogMixin):
    # Builds must take turns from the rebase in Canonicalize to the push in PushCommitToWebKitRepo, and buildbot locks can
    # only be held by a single step or by a whole build. PushCommitToWebKitRepo releases the lock; a build that stops
    # earlier releases it by finishing.
    name = 'acquire-landing-lock'
    description = ['Waiting for other pull requests to land']
    descriptionDone = ['Acquired landing lock']
    POLL_INTERVAL = 2

    holder = None
    waiting = []

    def __init__(self, **kwargs):
        super().__init__(**kwargs)
        self.deferred = None

    @classmethod
    def release(cls, build):
        if cls.holder is build:
            cls.holder = None

    @classmethod
    def blocker(cls, build):
        for other in [cls.holder] + cls.waiting:
            if other is build:
                return None
            if other and not other.finished:
                return other
        return None

    @defer.inlineCallbacks
    def run(self):
        start_time = time.time()
        last_blocker = None
        AcquireLandingLock.waiting.append(self.build)
        try:
            while blocker := self.blocker(self.build):
                if self.stopped:
                    return CANCELLED
                if blocker is not last_blocker:
                    last_blocker = blocker
                    yield self._addToLog('stdio', f"Waiting for {blocker.getProperty('buildername', '')} build {blocker.getProperty('buildnumber', '')} (PR #{blocker.getProperty('github.number', '')}) to land.\n")
                self.deferred = task.deferLater(reactor, self.POLL_INTERVAL, lambda: None)
                try:
                    yield self.deferred
                except defer.CancelledError:
                    return CANCELLED
            AcquireLandingLock.holder = self.build
        finally:
            AcquireLandingLock.waiting.remove(self.build)

        if last_blocker:
            yield self._addToLog('stdio', f'Acquired the landing lock after {int(time.time() - start_time)} seconds.\n')
        return SUCCESS

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': 'Acquired landing lock'}
        return {'step': 'Stopped waiting for landing lock'}

    def interrupt(self, reason):
        if self.deferred and not self.deferred.called:
            self.deferred.cancel()
        return super().interrupt(reason)


class PushedCommitMixin(object):
    # The push output doesn't name the commit when the remote already has it, as on a retry after GitHub applied a push
    # but reported it as failed, so ask git.
    @defer.inlineCallbacks
    def pushed_commit(self):
        command = yield self.makeRemoteShellCommand(command=['git', 'rev-parse', 'HEAD'], collectStdout=True)
        yield self.runCommand(command)
        sha = command.stdout.strip()
        return sha if command.results() == SUCCESS and re.fullmatch(r'[0-9a-f]{40}', sha) else None


class PushCommitToWebKitRepo(shell.ShellCommand, PushedCommitMixin):
    name = 'push-commit-to-webkit-repo'
    descriptionDone = ['Pushed commit to WebKit repository']
    haltOnFailure = False
    MAX_RETRY = 2
    RETRY_DELAY = 10

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, timeout=300, **kwargs)

    @defer.inlineCallbacks
    def run(self, BufferLogObserverClass=logobserver.BufferLogObserver):
        head_ref = self.getProperty('github.base.ref', 'main')
        remote = self.getProperty('remote', '?')
        self.command = ['git', 'push', remote, f'HEAD:{head_ref}']

        username, access_token = GitHub.credentials(user=GitHub.user_for_queue(self.getProperty('buildername', '')))
        self.env['GIT_USER'] = username
        self.env['GIT_PASSWORD'] = access_token

        rc = yield super().run()

        if rc == SUCCESS:
            AcquireLandingLock.release(self.build)
            landed_hash = yield self.pushed_commit()
            if landed_hash:
                self.setProperty('landed_hash', landed_hash)

            steps_to_add = [
                DetermineLandedIdentifier(),
                LeaveComment(),
                RemoveLabelsFromPullRequest(),
                CloseBug(),
            ]
            self.build.addStepsAfterCurrentStep(steps_to_add)

        else:
            self.setProperty('build_summary', '')
            retry_count = int(self.getProperty('retry_count', 0))
            if retry_count < self.MAX_RETRY:
                self.setProperty('retry_count', retry_count + 1)
                if self.getProperty('github.number', ''):
                    # This is for GitHub errors. Only merge queue builds push, and this build still holds the landing
                    # lock, so the same commit can be pushed again.
                    self.build.addStepsAfterCurrentStep([
                        WaitForDuration(duration=self.RETRY_DELAY),
                        PushCommitToWebKitRepo(),
                    ])
                return defer.returnValue(rc)

            AcquireLandingLock.release(self.build)
            self.setProperty('comment_text', 'merge-queue failed to commit PR to repository. To retry, remove any blocking labels and re-apply merge-queue label')
            self.setProperty('build_finish_summary', 'Failed to commit to WebKit repository')
            self.build.addStepsAfterCurrentStep([LeaveComment(), BlockPullRequest()])

        defer.returnValue(rc)

    def getResultSummary(self):
        if self.results != SUCCESS:
            return {'step': 'Failed to push commit to Webkit repository'}
        return super().getResultSummary()

    def doStepIf(self, step):
        return CURRENT_HOSTNAME in EWS_BUILD_HOSTNAMES


class DetermineLandedIdentifier(shell.ShellCommand):
    name = 'determine-landed-identifier'
    descriptionDone = ['Determined landed identifier']
    command = ['/bin/bash', '--posix', '-o', 'pipefail', '-c', "git log -1 --format=%B | sed 's/^Canonical link:/Canonical-link:/' | git -c trailer.Canonical-link.key=Canonical-link -c trailer.Identifier.key=Identifier -c trailer.git-svn-id.key=git-svn-id interpret-trailers --parse --no-divider | grep 'Canonical-link: https://commits\\.webkit\\.org/'"]
    CANONICAL_LINK_RE = re.compile(r'\ACanonical-link: https://commits\.webkit\.org/(?P<identifier>\d+.?\d*@\S+)\Z')
    haltOnFailure = False

    def __init__(self, **kwargs):
        self.identifier = None
        super().__init__(logEnviron=False, timeout=300, **kwargs)

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': f'Identifier: {self.identifier}'}
        if self.results == FAILURE:
            return {'step': 'Failed to determine identifier'}
        return super().getResultSummary()

    @defer.inlineCallbacks
    def run(self, BufferLogObserverClass=logobserver.BufferLogObserver):
        self.log_observer = BufferLogObserverClass(wantStderr=True)
        self.addLogObserver('stdio', self.log_observer)

        rc = yield super().run()

        loglines = self.log_observer.getStdout().splitlines()

        for line in loglines:
            if not line:
                continue
            match = self.CANONICAL_LINK_RE.match(line)
            if match:
                self.identifier = match.group('identifier')
                break

        landed_hash = self.getProperty('landed_hash')
        if not self.identifier:
            yield task.deferLater(reactor, 60, lambda: None)  # It takes time for commits.webkit.org to digest commits
            self.identifier = yield self.identifier_for_hash(landed_hash)
            if self.identifier and '@' in self.identifier:
                rc = SUCCESS
            else:
                rc = FAILURE

        # landed_hash is a full hash, and comments and summaries have always shown the 12 characters that git push prints.
        # identifier_for_hash() returns the hash it was given when it can't find an identifier.
        short_hash = landed_hash[:12] if landed_hash else landed_hash
        self.setProperty('comment_text', self.comment_text_for_bug(short_hash, self.identifier))
        commit_summary = f"Committed {self.identifier if self.identifier and '@' in self.identifier else short_hash}"
        self.descriptionDone = commit_summary
        self.setProperty('build_summary', commit_summary)
        self.addURL(self.identifier, self.url_for_identifier(self.identifier))

        defer.returnValue(rc)

    def url_for_identifier(self, identifier):
        return '{}{}'.format(COMMITS_INFO_URL, identifier)

    @defer.inlineCallbacks
    def identifier_for_hash(self, hash):
        try:
            response = yield TwistedAdditions.request(
                url=f'{COMMITS_INFO_URL}{hash}/json', logger=print,
            )
            if response and response.status_code == 200:
                defer.returnValue(response.json().get('identifier', hash).replace('@trunk', '@main'))
                return
            elif response:
                print(f'Non-200 status code received from {COMMITS_INFO_URL}: {response.status_code}')
                print(response.text)
                defer.returnValue(hash)
                return
        except json.decoder.JSONDecodeError:
            print(f'Response from {COMMITS_INFO_URL} was not JSON')
            print(response.text)
        defer.returnValue(hash)

    def comment_text_for_bug(self, hash=None, identifier=None):
        identifier_str = identifier if identifier and '@' in identifier else '?'
        commit_type = 'Test gardening commit' if self.getProperty('is_test_gardening') else 'Committed'
        comment = f'{commit_type} {identifier_str} ({hash}): <{self.url_for_identifier(identifier)}>'

        pr_number = self.getProperty('github.number', '')
        if pr_number:
            comment += f'\n\nReviewed commits have been landed. Closing PR #{pr_number} and removing active labels.'
        return comment


class CheckStatusOnEWSQueues(buildstep.BuildStep, AddToLogMixin):
    name = 'check-status-on-other-ewses'
    descriptionDone = ['Checked change status on other queues']

    @defer.inlineCallbacks
    def get_change_status(self, change_id, queue):
        url = f'{EWS_URL}status/{change_id}/'
        try:
            response = yield TwistedAdditions.request(url, logger=lambda content: self._addToLog('stdio', content))
            if response.status_code != 200:
                yield self._addToLog('stdio', 'Failed to access {} with status code: {}\n'.format(url, response.status_code))
                defer.returnValue(-1)
                return
            queue_data = response.json().get(queue, None)
            if queue_data:
                defer.returnValue(queue_data.get('state', None))
            else:
                defer.returnValue(-1)
        except Exception as e:
            yield self._addToLog('stdio', f'Failed to access {url}\n    {e}\n')
            defer.returnValue(-1)

    @defer.inlineCallbacks
    def run(self):
        change_id = self.getProperty('github.head.sha', '')
        change_status_on_mac_wk2 = yield self.get_change_status(change_id, 'mac-wk2')
        if change_status_on_mac_wk2 == SUCCESS:
            self.setProperty('passed_mac_wk2', True)
        elif change_status_on_mac_wk2 == FAILURE:
            self.setProperty('passed_mac_wk2', False)
        else:
            self.setProperty('passed_mac_wk2', None)
        defer.returnValue(SUCCESS)

    def doStepIf(self, step):
        # Without relevant changes, nothing will be tested, so there is no status to wait for.
        return bool(self.getProperty('build_relevant', True))

    def getResultSummary(self):
        if self.results == SKIPPED:
            return {'step': 'Skipped checking change status on other queues'}
        passed_mac_wk2 = self.getProperty('passed_mac_wk2')
        if passed_mac_wk2 is True:
            return {'step': 'mac-wk2 tests already passed'}
        if passed_mac_wk2 is False:
            return {'step': 'mac-wk2 tests failed'}
        return {'step': "mac-wk2 tests haven't completed"}


class ValidateRemote(shell.ShellCommand):
    name = 'validate-remote'
    haltOnFailure = False
    flunkOnFailure = True

    def __init__(self, **kwargs):
        self.summary = ''
        super().__init__(logEnviron=False, **kwargs)

    @defer.inlineCallbacks
    def run(self, BufferLogObserverClass=logobserver.BufferLogObserver):
        base_ref = self.getProperty('github.base.ref', f'{DEFAULT_REMOTE}/{DEFAULT_BRANCH}')
        remote = self.getProperty('remote', DEFAULT_REMOTE)

        self.command = [
            'git', 'merge-base', '--is-ancestor',
            f'remotes/{remote}/{base_ref}',
            f'remotes/{DEFAULT_REMOTE}/{base_ref}',
        ]

        rc = yield super().run()

        if rc == SUCCESS:
            self.summary = f"Cannot land on '{base_ref}', it is owned by '{CANONICAL_GITHUB_PROJECT}'"
            self.setProperty(
                'comment_text',
                f"{self.summary}, blocking PR #{self.getProperty('github.number')}.\n"
                f"Make a pull request against '{CANONICAL_GITHUB_PROJECT}' to land this change."
            )
            self.setProperty('build_finish_summary', self.summary)
            self.build.addStepsAfterCurrentStep([LeaveComment(), BlockPullRequest()])
            return defer.returnValue(FAILURE)

        if rc == FAILURE:
            self.summary = f"Verified '{CANONICAL_GITHUB_PROJECT}' does not own '{base_ref}'"
            return defer.returnValue(SUCCESS)

        defer.returnValue(rc)

    def getResultSummary(self):
        if self.results in (FAILURE, SUCCESS):
            return {'step': self.summary}
        return super().getResultSummary()

    def doStepIf(self, step):
        if not self.getProperty('github.number'):
            return False
        remote = self.getProperty('remote', None)
        if not remote:
            return False
        return remote != DEFAULT_REMOTE

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)


# There are cases where we have a branch alias tracking a more traditional static branch.
# We want contributors to be able to land changes on the branch alias instead of the possibly
# changing branch.
class MapBranchAlias(shell.ShellCommand):
    name = 'map-branch-alias'
    haltOnFailure = False
    flunkOnFailure = True
    DEV_BRANCHES = re.compile(r'.*[(eng)(dev)(bug)]/.+')
    PROD_BRANCHES = re.compile(r'\S+-[\d+\.]+-branch')

    def __init__(self, **kwargs):
        self.summary = ''
        super().__init__(logEnviron=False, timeout=60, **kwargs)

    @defer.inlineCallbacks
    def run(self, BufferLogObserverClass=logobserver.BufferLogObserver):
        branch = self.getProperty('github.base.ref', DEFAULT_BRANCH)
        remote = self.getProperty('remote', DEFAULT_REMOTE)

        self.command = ['git', 'branch', '-a', '--contains', f'remotes/{remote}/{branch}']

        self.log_observer = BufferLogObserverClass(wantStderr=True)
        self.addLogObserver('stdio', self.log_observer)

        rc = yield super().run()

        if rc == FAILURE:
            self.summary = f"Failed to query checkout for aliases of '{branch}'"
            return defer.returnValue(FAILURE)
        elif rc != SUCCESS:
            return defer.returnValue(rc)

        aliases = set()
        log_text = self.log_observer.getStdout()
        for line in log_text.splitlines():
            line = line.lstrip().rstrip()
            if not line.startswith(f'remotes/{remote}'):
                continue
            candidate = line.split('/', 2)[-1]
            if self.DEV_BRANCHES.match(candidate):
                continue
            aliases.add(candidate)

        if DEFAULT_BRANCH in aliases:
            branch = DEFAULT_BRANCH
        if branch != DEFAULT_BRANCH and self.DEV_BRANCHES.match(branch) and aliases:
            branch = next(iter(aliases))
        if branch != DEFAULT_BRANCH and not self.PROD_BRANCHES.match(branch):
            for alias in aliases:
                if self.PROD_BRANCHES.match(alias):
                    branch = alias
                    break

        self.summary = f"'{branch}' is the prevailing alias"
        self.setProperty('github.base.ref', branch)
        defer.returnValue(rc)

    def getResultSummary(self):
        if self.results in (FAILURE, SUCCESS):
            return {'step': self.summary}
        return super().getResultSummary()

    def doStepIf(self, step):
        if not self.getProperty('github.number'):
            return False
        # Feature branches may be contained by the default branch or a production branch, but should never be re-mapped
        branch = self.getProperty('github.base.ref', DEFAULT_BRANCH)
        return branch != DEFAULT_BRANCH and not is_feature_branch(branch)

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)


class ValidateChangeContent(PerBuildStdioLogMixin, shell.ShellCommand, AddToLogMixin):
    name = 'validate-change-content'
    haltOnFailure = True
    flunkOnFailure = True
    MAX_FILES_IN_SUMMARY = 10

    HUNK_HEADER_RE = re.compile(r'^@@ -\d+(?:,\d+)? \+(\d+)(?:,\d+)? @@')
    CONFLICT_MARKER_PREFIXES = ('<<<<<<<', '|||||||', '>>>>>>>')

    @staticmethod
    def is_conflict_marker(line: str) -> bool:
        return any(line.startswith(f'{marker} ') for marker in ValidateChangeContent.CONFLICT_MARKER_PREFIXES)

    @staticmethod
    def conflict_markers_in_diff(diff_text: str) -> list[tuple[str, int]]:
        """Return (file, line_number) for git conflict markers added by a unified diff.

        Only added lines ('+') are considered, and a marker must begin at column 0
        so quoted or indented occurrences in fixtures and docs are not flagged. The
        bare '=======' separator is intentionally ignored to avoid colliding with
        Markdown/RST headers.
        """
        locations = []
        current_file = None
        new_line_number = 0
        for line in diff_text.splitlines():
            if line.startswith('+++ b/'):
                current_file = line[len('+++ b/'):]
                continue
            if line.startswith('@@'):
                match = ValidateChangeContent.HUNK_HEADER_RE.match(line)
                new_line_number = int(match.group(1)) if match else 0
                continue
            if line.startswith('+'):
                if line.startswith('+++'):
                    continue
                if current_file and ValidateChangeContent.is_conflict_marker(line[1:]):
                    locations.append((current_file, new_line_number))
                new_line_number += 1
            elif line.startswith(' '):
                new_line_number += 1
        return locations

    def __init__(self, block_pr_on_failure: bool = False, **kwargs) -> None:
        self.summary = ''
        self.block_pr_on_failure = block_pr_on_failure
        super().__init__(logEnviron=False, **kwargs)
        if block_pr_on_failure:
            self.haltOnFailure = False

    def doStepIf(self, step):
        return self.getProperty('github.number', False)

    def hideStepIf(self, results, step):
        return results == SUCCESS or not self.doStepIf(step)

    @defer.inlineCallbacks
    def run(self):
        remote = self.getProperty('remote', DEFAULT_REMOTE)
        base_ref = self.getProperty('github.base.ref', DEFAULT_BRANCH)
        self.command = ['git', '-c', 'color.ui=false', 'diff', f'remotes/{remote}/{base_ref}...HEAD']

        cmd = yield self.makeRemoteShellCommand(collectStdout=True)
        yield self.runCommand(cmd)
        rc = cmd.results()

        if rc != SUCCESS:
            self.summary = 'Failed to check for conflict markers'
            return defer.returnValue(SKIPPED)

        locations = self.conflict_markers_in_diff(cmd.stdout)
        if not locations:
            self.summary = 'No conflict markers found'
            return defer.returnValue(SUCCESS)

        files = []
        for path, _ in locations:
            if path not in files:
                files.append(path)

        yield self._addToLog('stdio', '\nConflict markers found at:\n{}\n'.format(
            '\n'.join(f'{path}:{line}' for path, line in locations)))
        self.summary = f'Found git conflict markers in {self.format_file_summary(files)}'

        if self.block_pr_on_failure:
            pr_number = self.getProperty('github.number')
            file_list = '\n'.join(f'* `{path}`' for path in files)
            comment = 'This pull request still contains unresolved git conflict markers in the following files ' \
                      f'and cannot be landed:\n{file_list}\n\nResolve the conflicts, then re-apply the merge-queue label.'
            self.setProperty('comment_text', comment)
            self.setProperty('build_finish_summary', self.summary)
            self.build.addStepsAfterCurrentStep([
                LeaveComment(),
                BlockPullRequest()
            ])

        return defer.returnValue(FAILURE)

    def format_file_summary(self, files) -> str:
        shown = files[:self.MAX_FILES_IN_SUMMARY]
        formatted = ', '.join(os.path.basename(path) for path in shown)
        remaining = len(files) - len(shown)
        if remaining > 0:
            formatted = f'{formatted} (and {remaining} more)'
        return formatted

    def getResultSummary(self):
        if self.summary:
            return {'step': self.summary}
        return super().getResultSummary()


class ValidateSquashed(shell.ShellCommand, AddToLogMixin):
    name = 'validate-squashed'
    haltOnFailure = False
    flunkOnFailure = True

    def __init__(self, **kwargs):
        self.summary = ''
        super().__init__(logEnviron=False, **kwargs)

    @defer.inlineCallbacks
    def run(self, BufferLogObserverClass=logobserver.BufferLogObserver):
        base_ref = self.getProperty('github.base.ref', f'{DEFAULT_REMOTE}/{DEFAULT_BRANCH}')
        head_ref = self.getProperty('github.head.ref', 'HEAD')
        self.command = ['git', 'log', '--format=format:%H', head_ref, f'^{base_ref}', f'--max-count={MAX_COMMITS_IN_PR_SERIES + 1}']

        self.log_observer = BufferLogObserverClass(wantStderr=True)
        self.addLogObserver('stdio', self.log_observer)

        rc = yield super().run()
        yield self._addToLog('stdio', '\n')

        pr_number = self.getProperty('github.number')

        if rc != SUCCESS:
            self.summary = 'Failed to check if commit is squashed'
            comment = self.summary
            if pr_number:
                comment = f"{self.summary}, please re-add `Merge-Queue` to PR #{pr_number} to land it."

            self.setProperty('build_finish_summary', self.summary)
            self.setProperty('comment_text', comment)
            self.build.addStepsAfterCurrentStep([
                LeaveComment(),
                BlockPullRequest(),
            ])
            return defer.returnValue(rc)

        log_text = self.log_observer.getStdout().rstrip()
        commit_count = len(log_text.splitlines())
        self.setProperty('commit_count', commit_count)

        classification = self.getProperty('classification', [])
        if not isinstance(classification, list):
            classification = []

        if ['Cherry-pick'] == classification:
            if commit_count > 0 and commit_count < MAX_COMMITS_IN_PR_SERIES:
                self.summary = 'Commit sequence is entirely cherry-picks'
                return defer.returnValue(SUCCESS)

            self.summary = 'Too many commits in a pull-request'
            comment = 'Policy allows for multiple cherry-picks to be landed simultaneously ' \
                      f'but there is a limit of {MAX_COMMITS_IN_PR_SERIES}, blocking PR #{pr_number} because it has {commit_count} commits. ' \
                      'Please break this change into multiple pull requests.'
        else:
            if commit_count == 1:
                self.summary = 'Verified commit is squashed'
                return defer.returnValue(SUCCESS)

            self.summary = 'Can only land squashed commits'
            comment = 'This change contains multiple commits which are not squashed together'
            if pr_number:
                comment = f"{comment}, blocking PR #{pr_number}"
            comment += '. Please squash the commits to land.'

        self.setProperty('comment_text', comment)
        self.setProperty('build_finish_summary', self.summary)
        self.build.addStepsAfterCurrentStep([
            LeaveComment(),
            BlockPullRequest(),
        ])
        defer.returnValue(FAILURE)

    def getResultSummary(self):
        return {'step': self.summary}


class AddReviewerMixin(object):
    NOBODY_SED = 's/by NOBODY( \\(OO*PP*S!*\\))?/by {}/g'

    @defer.inlineCallbacks
    def gitCommitEnvironment(self):
        owners = self.getProperty('owners', [])
        if not owners:
            return dict(
                GIT_COMMITTER_NAME='EWS',
                GIT_COMMITTER_EMAIL=FROM_EMAIL,
                FILTER_BRANCH_SQUELCH_WARNING='1',
            )

        contributors, _ = yield Contributors.load()
        return dict(
            GIT_COMMITTER_NAME=contributors.get(owners[0].lower(), {}).get('name', 'EWS'),
            GIT_COMMITTER_EMAIL=contributors.get(owners[0].lower(), {}).get('email', FROM_EMAIL),
            FILTER_BRANCH_SQUELCH_WARNING='1',
        )

    def reviewers(self):
        reviewers = self.getProperty('valid_reviewers', [])
        if len(reviewers) == 1:
            return reviewers[0]
        if reviewers:
            conjunction = f'{"," if len(reviewers) > 2 else ""} and '
            return f'{", ".join(reviewers[:-1])}{conjunction}{reviewers[-1]}'
        return 'NOBODY (OOPS!)'


class AddReviewerToCommitMessage(shell.ShellCommand, AddReviewerMixin):
    name = 'add-reviewer-to-commit-message'
    haltOnFailure = True

    def __init__(self, **kwargs):
        self.skip_reason = ''
        super().__init__(logEnviron=False, timeout=60, **kwargs)

    @defer.inlineCallbacks
    def run(self, BufferLogObserverClass=logobserver.BufferLogObserver):
        classification = self.getProperty('classification', [])
        if not isinstance(classification, list):
            classification = []
        if ['Cherry-pick'] == classification:
            self.skip_reason = 'commit is a cherry-pick'
            defer.returnValue(SKIPPED)
        if not self.getProperty('valid_reviewers'):
            self.skip_reason = 'there are no valid reviewers'
            defer.returnValue(SKIPPED)

        base_ref = self.getProperty('github.base.ref', f'{DEFAULT_REMOTE}/{DEFAULT_BRANCH}')
        head_ref = self.getProperty('github.head.ref', 'HEAD')

        gmtoffset = int(time.localtime().tm_gmtoff * 100 / (60 * 60))
        date = f'{int(time.time())} {gmtoffset}'
        self.command = [
            'git', 'filter-branch', '-f',
            '--env-filter', f"GIT_AUTHOR_DATE='{date}';GIT_COMMITTER_DATE='{date}'",
            '--msg-filter', f'sed -E "{self.NOBODY_SED.format(self.reviewers())}"',
            f'{head_ref}...{base_ref}',
        ]

        commit_environment = yield self.gitCommitEnvironment()
        for key, value in commit_environment.items():
            self.env[key] = value

        rc = yield super().run()
        defer.returnValue(rc)

    def getResultSummary(self):
        if self.results == FAILURE:
            return {'step': 'Failed to apply reviewers'}
        if self.results == SKIPPED:
            return {'step': f'Skipped because {self.skip_reason}'}
        if self.results == SUCCESS:
            return {'step': f'Reviewed by {self.reviewers()}'}
        return super().getResultSummary()


class ValidateCommitMessage(steps.ShellSequence, ShellMixin, AddToLogMixin):
    name = 'validate-commit-message'
    haltOnFailure = False
    flunkOnFailure = True
    OOPS_RE = 'OO*PP*S!'
    REVIEWED_STRINGS = (
        'Reviewed by',
        'Rubber-stamped by',
        'Rubber stamped by',
        'Unreviewed',
        'Versioning.',
    )
    BY_RE = re.compile(r'.+\s+by\s+(.+)$')
    SPLIT_RE = re.compile(r'\s+and\s+|,\s*and\s*|,\s*')

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, timeout=60, **kwargs)
        self.contributors = {}

    @classmethod
    def extract_reviewers(cls, text):
        reviewers = set()
        stripped_text = ''
        for line in text.splitlines():
            match = cls.BY_RE.match(line)
            if not match:
                stripped_text += line + '\n'
                continue
            for person in cls.SPLIT_RE.split(match.group(1)):
                if person and not cls.SPLIT_RE.match(person):
                    reviewers.add(person.rstrip('.'))
        return reviewers, stripped_text

    def is_reviewer(self, name):
        contributor = self.contributors.get(name)
        return contributor and contributor['status'] == 'reviewer'

    def _files(self):
        sourcestamp = self.build.getSourceStamp(self.getProperty('codebase', ''))
        if sourcestamp and sourcestamp.changes:
            return sourcestamp.changes[0].files
        return []

    @defer.inlineCallbacks
    def run(self, BufferLogObserverClass=logobserver.BufferLogObserver):
        base_ref = self.getProperty('github.base.ref', f'{DEFAULT_REMOTE}/{DEFAULT_BRANCH}')
        head_ref = self.getProperty('github.head.ref', 'HEAD')
        valid_reviewers = self.getProperty('valid_reviewers', [])
        invalid_reviewers = self.getProperty('invalid_reviewers', [])
        is_cherry_pick = self.getProperty('classification', []) == ['Cherry-pick']
        reviewer_error_msg = '' if valid_reviewers else ' and no valid reviewer found'
        invalid_msg = ' and {} are not reviewers' if len(invalid_reviewers) > 1 else ' and {} is not a reviewer'
        if invalid_reviewers:
            reviewer_error_msg = invalid_msg.format(', '.join(invalid_reviewers))

        self.commands = []
        reviewed_strings = '\\|'.join(self.REVIEWED_STRINGS)
        reviewed_by_strings = '\\|'.join(self.REVIEWED_STRINGS[:3])
        commands = [
            f"git log {head_ref} ^{base_ref} | grep -q '{self.OOPS_RE}' && echo 'Commit message contains (OOPS!){reviewer_error_msg}' || test $? -eq 1",
            f"git log {head_ref} ^{base_ref} | grep -q 'by NOBODY' && echo 'Commit message contains \"by NOBODY\"{reviewer_error_msg}' || test $? -eq 1",
            f"git log --format=%B {head_ref} ^{base_ref} > commit_msg.txt; grep -q '^[[:space:]]*\\({reviewed_strings}\\)' commit_msg.txt || echo 'No reviewer information in commit message';",
            f"git log --format=%B {head_ref} ^{base_ref} | grep '^[[:space:]]*\\({reviewed_by_strings}\\)' || true",
        ]
        for command in commands:
            self.commands.append(util.ShellArg(command=self.shell_command(command), logname='stdio', haltOnFailure=True))

        self.log_observer = BufferLogObserverClass(wantStderr=True)
        self.addLogObserver('stdio', self.log_observer)

        rc = yield super().run()

        if rc == SKIPPED:
            self.summary = 'Change has no commit message'
            defer.returnValue(rc)
            return

        self.contributors, errors = yield Contributors.load(use_network=SHOULD_LOAD_CONTRIBUTORS_FROM_NETWORK)
        for error in errors:
            yield self._addToLog('stdio', error)
        yield self._addToLog('stdio', '\n')

        reviewers, log_text = self.extract_reviewers(self.log_observer.getStdout())
        log_text = log_text.rstrip()
        author = self.getProperty('author', '')

        self.summary = ''
        if any(os.path.basename(file).startswith('ChangeLog') for file in self._files()):
            self.summary = 'ChangeLog modified, WebKit only allows commit messages'
            rc = FAILURE
        elif log_text:
            self.summary = log_text.split('\n')[0]  # Display the first error if there are multiple
            rc = FAILURE

        if rc == SUCCESS:
            if reviewers and not self.contributors:
                self.summary = "Failed to load contributors.json, can't validate reviewers"
            elif reviewers and any([not self.is_reviewer(reviewer) for reviewer in reviewers]):
                self.summary = "'{}' is not a reviewer, still continuing"
                for reviewer in reviewers:
                    if not self.is_reviewer(reviewer):
                        self.summary = self.summary.format(reviewer)
                        break
            elif reviewers and author and not is_cherry_pick and any([author.startswith(reviewer) for reviewer in reviewers]):
                self.summary = f"'{author}' cannot review their own change"
                rc = FAILURE
            else:
                self.summary = 'Validated commit message'
        elif not self.summary:
            self.summary = 'Error parsing commit message'
            rc = FAILURE

        if rc == FAILURE:
            build_url = f'{self.master.config.buildbotURL}#/builders/{self.build._builderid}/builds/{self.build.number}'
            url_to_show = f'[Build #{self.getProperty("buildnumber", "")}]({build_url})'
            self.setProperty('comment_text', f"{self.summary}, blocking PR #{self.getProperty('github.number')}. Details: {url_to_show}")
            self.setProperty('build_finish_summary', 'Commit message validation failed')
            self.build.addStepsAfterCurrentStep([LeaveComment(), BlockPullRequest()])
        defer.returnValue(rc)

    def getResultSummary(self):
        if self.results in (SUCCESS, FAILURE):
            return {'step': self.summary}
        return super().getResultSummary()


class Canonicalize(PerBuildStdioLogMixin, steps.ShellSequence, ShellMixin, AddToLogMixin):
    name = 'canonicalize-commit'
    description = ['canonicalize-commit']
    descriptionDone = ['Canonicalize Commit']
    haltOnFailure = True

    def __init__(self, rebase_enabled=True, **kwargs):
        super().__init__(logEnviron=False, timeout=300, **kwargs)
        self.rebase_enabled = rebase_enabled
        self.contributors = {}
        self.verify_commit_count_command = None
        self.summary = ''

    def number_commits_to_canonicalize(self):
        commit_count = self.getProperty('commit_count', 1)
        if not self.rebase_enabled:
            commit_count += 2
        return commit_count

    @defer.inlineCallbacks
    def run(self):
        self.commands = []
        self.contributors, errors = yield Contributors.load(use_network=SHOULD_LOAD_CONTRIBUTORS_FROM_NETWORK)
        for error in errors:
            yield self._addToLog('stdio', error)

        base_ref = self.getProperty('github.base.ref', DEFAULT_BRANCH)
        head_ref = self.getProperty('github.head.ref', None)
        remote = self.getProperty('remote', 'origin')

        commands = [self.shell_command('rm .git/identifiers.json || {}'.format(self.shell_exit_0()))]
        if self.rebase_enabled:
            if head_ref:
                commands += [['git', 'checkout', '--progress', head_ref]]
            commands += [['git', 'pull', remote, base_ref, '--rebase']]
            self.verify_commit_count_command = self.shell_command(f'test "$(git rev-list --count FETCH_HEAD..HEAD)" -eq {self.getProperty("commit_count", 1)}')
            commands.append(self.verify_commit_count_command)
            if head_ref:
                commands += [['git', 'branch', '-f', base_ref, head_ref]]
            commands += [['git', 'checkout', '--progress', base_ref]]
            # Otherwise git-webkit canonicalize may name the identifier after the pull request branch.
            if head_ref and head_ref != base_ref:
                commands += [['git', 'branch', '-D', head_ref]]
        commands.append(['python3', 'Tools/Scripts/git-webkit', 'canonicalize', '-n', str(self.number_commits_to_canonicalize())])

        committer = (self.getProperty('owners', []) or [''])[0]

        contributor = self.contributors.get(committer.lower()) if committer else {}
        committer_name = contributor.get('name', committer or 'WebKit Commit Queue')
        committer_email = contributor.get('email', committer or FROM_EMAIL)

        gmtoffset = int(time.localtime().tm_gmtoff * 100 / (60 * 60))
        date = f'{int(time.time())} {gmtoffset}'
        commands.append([
            'git', 'filter-branch', '-f',
            '--env-filter', f"GIT_AUTHOR_DATE='{date}';GIT_COMMITTER_DATE='{date}';GIT_COMMITTER_NAME='{committer_name}';GIT_COMMITTER_EMAIL='{committer_email}'",
            f"HEAD...HEAD~{self.getProperty('commit_count', 1)}",
        ])

        username, access_token = GitHub.credentials(user=GitHub.user_for_queue(self.getProperty('buildername', '')))
        self.env = dict(
            GIT_USER=username,
            GIT_PASSWORD=access_token,
            FILTER_BRANCH_SQUELCH_WARNING='1',
        )

        for command in commands:
            self.commands.append(util.ShellArg(command=command, logname='stdio', haltOnFailure=True))
        rc = yield super().run()

        if rc == FAILURE:
            self.setProperty('build_summary', '')

        if rc == FAILURE and self.verify_commit_count_command and self.last_command == self.verify_commit_count_command:
            pr_number = self.getProperty('github.number')
            self.summary = f'Changes already landed on {base_ref}'
            self.setProperty('build_finish_summary', self.summary)
            self.setProperty('comment_text', f'Commits in PR #{pr_number} were dropped when rebasing onto {base_ref} because their changes have already landed, blocking PR #{pr_number}. Update the pull request to contain only unlanded changes, or close it.')
            self.haltOnFailure = False
            self.build.addStepsAfterCurrentStep([LeaveComment(), BlockPullRequest()])
        defer.returnValue(rc)

    def getResultSummary(self):
        if self.summary:
            return {'step': self.summary}
        commit_pluralized = "commit" if self.number_commits_to_canonicalize() == 1 else "commits"
        if self.results == SUCCESS:
            return {'step': f'Canonicalized {commit_pluralized}'}
        if self.results == FAILURE:
            return {'step': f'Failed to canonicalize {commit_pluralized}'}
        return super().getResultSummary()


class PushPullRequestBranch(shell.ShellCommand, PushedCommitMixin):
    name = 'push-pull-request-branch'
    haltOnFailure = True
    MAX_RETRY = 2
    RETRY_DELAY = 10

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, timeout=300, **kwargs)

    @defer.inlineCallbacks
    def run(self, BufferLogObserverClass=logobserver.BufferLogObserver):
        remote, repo_name = self.getProperty('github.head.repo.full_name', DEFAULT_REMOTE).split('/', 1)
        if '-' in repo_name:
            remote = f"{remote}-{repo_name.split('-', 1)[-1]}"
        head_ref = self.getProperty('github.head.ref')
        self.command = ['git', 'push', '-f', remote, f'HEAD:{head_ref}']

        username, access_token = GitHub.credentials(user=GitHub.user_for_queue(self.getProperty('buildername', '')))
        self.env['GIT_USER'] = username
        self.env['GIT_PASSWORD'] = access_token

        rc = yield super().run()

        if rc == SUCCESS:
            # The pull request now points to this commit, which is the same change. Record it, so that BlockPullRequest
            # doesn't take it for a newer version of the pull request.
            pushed_sha = yield self.pushed_commit()
            if pushed_sha:
                self.setProperty('pushed_head_sha', pushed_sha)
            return rc

        # This is for GitHub errors. Other failures, such as a fork that doesn't let the merge queue push, fail again.
        retry_count = int(self.getProperty('push_pull_request_branch_retry_count', 0))
        if retry_count < self.MAX_RETRY:
            self.setProperty('push_pull_request_branch_retry_count', retry_count + 1)
            self.haltOnFailure = False
            self.build.addStepsAfterCurrentStep([
                WaitForDuration(duration=self.RETRY_DELAY),
                PushPullRequestBranch(),
            ])
        return rc

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': 'Pushed to pull request branch'}
        if self.results == FAILURE:
            self.setProperty('build_summary', '')
            return {'step': 'Failed to push to pull request branch'}
        return super().getResultSummary()

    def doStepIf(self, step):
        return CURRENT_HOSTNAME in EWS_BUILD_HOSTNAMES and self.getProperty('github.number') and self.getProperty('github.head.ref') and self.getProperty('github.head.repo.full_name')

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)


class UpdatePullRequest(shell.ShellCommand, GitHubMixin, AddToLogMixin):
    name = 'update-pull-request'
    haltOnFailure = False
    command = ['git', 'log', '--no-decorate']
    ESCAPE_TABLE = {
        '"': '&quot;',
        "'": '&apos;',
        '>': '&gt;',
        '<': '&lt;',
        '&': '&amp;',
    }
    BUGS_RE = [
        re.compile(r'\Awebkit.org/b/(?P<id>\d+)\Z'),
        re.compile(r'\Ahttps?://webkit.org/b/(?P<id>\d+)\Z'),
        re.compile(r'\Awebkit.org/b/(?P<id>\d+)\Z'),
        re.compile(r'\A<?bugs.webkit.org/show_bug.cgi\?id=(?P<id>\d+)>?\Z'),
        re.compile(r'\A<?https?://bugs.webkit.org/show_bug.cgi\?id=(?P<id>\d+)>?\Z'),
    ]

    @classmethod
    def escape_html(cls, message):
        message = ''.join(cls.ESCAPE_TABLE.get(c, c) for c in message)
        message = re.sub(r'(https?://[^\s<>,:;]+?)(?=[\s<>,:;]|(&gt))', r'<a href="\1">\1</a>', message)
        return re.sub(r'rdar://([^\s<>,:;]+?)(?=[\s<>,:;().]|(&gt))', r'<a href="https://rdar.apple.com/\1">rdar://\1</a>', message)

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, timeout=300, **kwargs)

    def getResultSummary(self):
        if self.results == SUCCESS:
            return {'step': 'Updated pull request'}
        if self.results == FAILURE:
            return {'step': 'Failed to update pull request'}
        return super().getResultSummary()

    @classmethod
    def bug_id_from_log(cls, lines):
        for line in lines:
            for word in line.split():
                for candidate in cls.BUGS_RE:
                    match = candidate.match(word)
                    if match:
                        return match.group('id')
        return None

    @classmethod
    def is_test_gardening(cls, lines):
        for line in lines:
            line_lower = line.lstrip().lower()
            if line_lower.startswith('unreviewed test gardening') or line_lower.startswith('unreviewed gardening'):
                return True
        return False

    @defer.inlineCallbacks
    def run(self, BufferLogObserverClass=logobserver.BufferLogObserver):
        self.log_observer = BufferLogObserverClass(wantStderr=True)
        self.addLogObserver('stdio', self.log_observer)

        title = None
        description = None
        rc = 0

        if not self.setProperty('sensitive', False):
            self.command.append('-{}'.format(self.getProperty('commit_count', 1)))
            rc = yield super().run()

            loglines = self.log_observer.getStdout().splitlines()

            title = loglines[4][4:].rstrip()
            description = ''
            index = 0
            while index < len(loglines):
                line = loglines[index]
                if line.startswith('commit'):
                    if description:
                        description = description[:-1] + f'</pre>\n{70 * "-"}\n'
                    description += f'#### {line.split()[1]}\n<pre>\n'
                    index += 4
                else:
                    description += self.escape_html(line[4:] + '\n')
                    index += 1
            if description:
                description += '</pre>\n'

            bug_id = self.bug_id_from_log(loglines)
            if bug_id:
                self.setProperty('bug_id', bug_id)
            self.setProperty('is_test_gardening', self.is_test_gardening(loglines))

        user = self.getProperty('github.head.user.login', '')
        head = self.getProperty('github.head.ref', '')

        did_update_pr = yield self.update_pr(
            self.getProperty('github.number'),
            title=title,
            description=description,
            base=self.getProperty('github.base.ref', ''),
            head=f"{user}:{head}" if user and head else None,
            repository_url=self.getProperty('repository', ''),
        )
        if not did_update_pr:
            return defer.returnValue(FAILURE)
        return defer.returnValue(rc)

    def doStepIf(self, step):
        return CURRENT_HOSTNAME in EWS_BUILD_HOSTNAMES and self.getProperty('github.number')

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)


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
            steps_to_add += [InstallSwiftToolchain(), CleanBuild()]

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


# FIXME: Share static analyzer steps with build-webkit-org since they have a lot of similarities
class ScanBuild(steps.ShellSequence, ShellMixin):
    name = "scan-build"
    description = ["scanning with static analyzer"]
    descriptionDone = ["scanned with static analyzer"]
    flunkOnFailure = True
    analyze_failed = False
    bugs = 0
    output_directory = SCAN_BUILD_OUTPUT_DIR

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, timeout=2 * 60 * 60, **kwargs)

    @defer.inlineCallbacks
    def run(self):
        self.commands = []

        build_command = f"Tools/Scripts/build-and-analyze --output-dir {os.path.join(self.getProperty('builddir'), f'build/{self.output_directory}')} --configuration {self.build.getProperty('configuration')} --only-smart-pointers "
        sdkroot = 'iphonesimulator' if self.getProperty('platform', '').lower() == 'ios' else 'macosx'
        build_command += f'--toolchains={SWIFT_TOOLCHAIN_BUNDLE_IDENTIFIER} --swift-conditions=SWIFT_WEBKIT_TOOLCHAIN '
        build_command += f'--scan-build-path={SCAN_BUILD_PATH} --sdkroot={sdkroot} '
        if SHOULD_FILTER_LOGS is True:
            build_command += '2>&1 | python3 Tools/Scripts/filter-test-logs scan-build --output build-log.txt'

        for command in [
            self.shell_command(f"/bin/rm -rf {os.path.join(self.getProperty('builddir'), f'build/{self.output_directory}')}"),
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
        if rc != SUCCESS or f_index == -1:
            self.analyze_failed = True
            rc = FAILURE

        self.addFollowUpSteps(rc)

        defer.returnValue(rc)

    def addFollowUpSteps(self, rc):
        steps_to_add = self.uploadLogsSteps()
        if rc == SUCCESS:
            steps_to_add += self.addResultsSteps()
        else:
            steps_to_add += [ValidateChange(verifyPRClosed=False, addURLs=False), RevertAppliedChanges(exclude=['new*', 'scan-build-output*']), ScanBuildWithoutChange(analyze_safercpp_results=False)]

        self.build.addStepsAfterCurrentStep(steps_to_add)

    def uploadLogsSteps(self):
        return [
            GenerateS3URL(
                f"{self.getProperty('fullPlatform')}-{self.getProperty('archForUpload')}-{self.getProperty('configuration')}-{self.name}",
                extension='txt',
                content_type='text/plain',
            ), UploadFileToS3(
                'build-log.txt',
                links={self.name: 'Full build log'},
                content_type='text/plain',
            )
        ]

    def addResultsSteps(self):
        return [ParseStaticAnalyzerResults(), FindUnexpectedStaticAnalyzerResults()]

    def getResultSummary(self):
        status = ''
        if self.analyze_failed:
            status += 'Failed to build and analyze WebKit'
        if self.results == SUCCESS:
            status += f'Found {self.bugs} issues'
        return {'step': status}


class ScanBuildWithoutChange(ScanBuild):
    name = 'scan-build-without-change'
    output_directory = SCAN_BUILD_OUTPUT_DIR + '-baseline'

    def __init__(self, analyze_safercpp_results=True, **kwargs):
        self.analyze_safercpp_results = analyze_safercpp_results
        super().__init__(**kwargs)

    def addFollowUpSteps(self, rc):
        steps_to_add = self.uploadLogsSteps()
        # If running this step after a successful build, proceed to analyze results.
        if self.analyze_safercpp_results:
            steps_to_add += self.addResultsSteps()
        # If this step is run after a build failure, we need to either raise the PR failure or retry the build.
        elif rc == SUCCESS:
            pr_number = self.getProperty('github.number')
            sha = self.getProperty('github.head.sha', '')
            message = 'Hash {} for PR {} does not build'.format(sha[:HASH_LENGTH_TO_DISPLAY], pr_number)
            self.build.buildFinished([message], FAILURE)
        elif rc == FAILURE:
            pr_number = self.getProperty('github.number')
            if pr_number and self.getProperty('github.base.ref') != 'main':
                message = 'Unable to build WebKit without PR, please check manually'
                self.descriptionDone = message
                self.build.buildFinished([message], FAILURE)
                return
            message = 'Unable to build WebKit without change, retrying build'
            self.descriptionDone = message
            self.send_email_for_unexpected_build_failure()
            self.build.buildFinished([message], RETRY)

        self.build.addStepsAfterCurrentStep(steps_to_add)

    def addResultsSteps(self):
        return [ParseStaticAnalyzerResultsWithoutChange(), FindUnexpectedStaticAnalyzerResultsWithoutChange()]

    def send_email_for_unexpected_build_failure(self):
        try:
            pr_number = self.getProperty('github.number')
            sha = self.getProperty('github.head.sha', '')[:HASH_LENGTH_TO_DISPLAY]
            owners = self.getProperty('owners', [])
            author = owners[0] if owners else '?'
            builder_name = self.getProperty('buildername', '')
            worker_name = self.getProperty('workername', '')
            build_url = f'{self.master.config.buildbotURL}#/builders/{self.build._builderid}/builds/{self.build.number}'
            email_subject = f'{worker_name} might be in bad state, unable to build WebKit'
            email_text = f'{worker_name} might be in bad state. It is unable to build WebKit.'
            email_text += f' Same code was built successfuly on builder queue previously.'
            email_text += f'\n\nBuild: {build_url}\n\nBuilder: {builder_name}'
            email_text += f'\n\nPR: {pr_number}, Hash: {sha}, By: {author}\n'
            send_email_to_bot_watchers(email_subject, email_text, builder_name, f'build-failure-{worker_name}')
        except Exception as e:
            print(f'Error in sending email for unexpected build failure: {e}')


class ParseStaticAnalyzerResults(shell.ShellCommand):
    name = 'parse-static-analyzer-results'
    description = ['parsing static analyzer results']
    descriptionDone = ['parsed static analyzer results']
    haltOnFailure = True
    result_message = ''
    output_dir = 'new'
    scan_build_output = SCAN_BUILD_OUTPUT_DIR

    def __init__(self, baseline=False, **kwargs):
        self.baseline = baseline  # True if built without PR changes applied
        super().__init__(logEnviron=False, **kwargs)

    @defer.inlineCallbacks
    def run(self):
        self.command = ['python3', 'Tools/Scripts/generate-dirty-files']
        self.command += [os.path.join(self.getProperty('builddir'), f'build/{self.scan_build_output}')]
        self.command += ['--output-dir', os.path.join(self.getProperty('builddir'), f'build/{self.output_dir}')]
        self.command += ['--build-dir', os.path.join(self.getProperty('builddir'), 'build')]

        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)

        rc = yield super().run()
        if rc != SUCCESS:
            return defer.returnValue(rc)

        log_text = self.log_observer.getStdout()
        index = log_text.rfind('Total')
        self.result_message = log_text[index:].strip()

        return defer.returnValue(rc)

    def evaluateCommand(self, cmd):
        if cmd.rc != 0:
            self.commandFailed = True
            return FAILURE
        return SUCCESS

    def getResultSummary(self):
        status = ''
        if self.result_message:
            status += f' Issues: {self.result_message}'
        if self.results != SUCCESS:
            status += f' ({Results[self.results]})'

        return {u'step': status}


class ParseStaticAnalyzerResultsWithoutChange(ParseStaticAnalyzerResults):
    name = 'parse-static-analyzer-results-without-change'
    output_dir = 'baseline'
    scan_build_output = SCAN_BUILD_OUTPUT_DIR + '-baseline'


class FindModifiedSaferCPPExpectations(shell.ShellCommand, AddToLogMixin):
    name = 'find-modified-safer-cpp-expectations'
    RE_FILE = r'^(?P<sign>\+|-)(\s*\[\s*(?P<platform>\w+)\s*\]\s*)?(?P<file>[^/+\-\[].+(?:\.cpp|\.mm|\.h|\.m|\.c))$'
    RE_EXPECTATIONS = r'^(\+\+\+|---).+(Source/(?P<project>.+)/SaferCPPExpectations/(?P<checker>.+)Expectations)$'
    command = ['git', 'diff', 'HEAD~1', '--', '*Expectations']

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)

    @staticmethod
    def normalize_platform(platform):
        if not platform:
            return None
        platform = platform.lower()
        if platform == 'mac' or platform == 'macos':
            return 'macOS'
        elif platform == 'ios':
            return 'iOS'
        return None

    @defer.inlineCallbacks
    def run(self):
        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)

        rc = yield super().run()
        if rc != SUCCESS:
            return defer.returnValue(rc)

        logText = self.log_observer.getStdout()

        if not logText:
            yield self._addToLog('stdio', 'This change does not modify Safer CPP expectations.\n')
            return defer.returnValue(rc)

        builder_platform = self.normalize_platform(self.getProperty('platform', ''))

        yield self._addToLog('stdio', '\nLooking for changes to Safer CPP expectations...\n')
        removed_tests = []
        added_tests = []
        project = checker = None
        for line in logText.splitlines():
            expectation_match = re.search(self.RE_EXPECTATIONS, line, re.IGNORECASE)
            if expectation_match:
                project = expectation_match.group('project')
                checker = expectation_match.group('checker')
                yield self._addToLog('stdio', f'Changes for {project}/{checker}...\n')
            file_match = re.search(self.RE_FILE, line, re.IGNORECASE)
            if file_match and project and checker:
                line_platform = self.normalize_platform(file_match.group('platform'))
                if line_platform and builder_platform and line_platform != builder_platform:
                    continue
                test_name = f"{project}/{file_match.group('file')}/{checker}"
                if file_match.group('sign') == '+':
                    added_tests.append(test_name)
                    yield self._addToLog('stdio', f'    {test_name} was added to {checker} expectations.\n')
                elif file_match.group('sign') == '-':
                    removed_tests.append(test_name)
                    yield self._addToLog('stdio', f'    {test_name} was removed from {checker} expectations.\n')

        added_set, removed_set = set(added_tests), set(removed_tests)
        cancelled = added_set & removed_set
        if cancelled:
            yield self._addToLog('stdio', f'\nThe following retagged tests had no net expectation change and will be ignored: {sorted(cancelled)}\n')
        added_tests = [t for t in dict.fromkeys(added_tests) if t not in removed_set]
        removed_tests = [t for t in dict.fromkeys(removed_tests) if t not in added_set]

        self.setProperty('user_removed_tests', removed_tests)
        self.setProperty('user_added_tests', added_tests)
        return defer.returnValue(rc)

    def getResultSummary(self):
        if self.results == SUCCESS:
            if self.getProperty('user_removed_tests', []) or self.getProperty('user_added_tests', []):
                return {'step': 'Found modified expectations'}
            return {'step': 'No modified expectations'}
        else:
            return {'step': f'Unable to find modified expectations'}


class FindUnexpectedStaticAnalyzerResults(shell.ShellCommand, ResultsDBReportMixin, AnalyzeChange, AddToLogMixin):
    name = 'find-unexpected-static-analyzer-results'
    description = ['finding unexpected static analyzer results']
    descriptionDone = ['found unexpected static analyzer results']
    result_message = ''
    results_db_log_name = 'results-db'
    jsonFileName = f'{SCAN_BUILD_OUTPUT_DIR}/unexpected_results.json'
    logfiles = {'json': jsonFileName}
    suite = 'safer-cpp-checks'

    def __init__(self, was_filtered=False, **kwargs):
        super().__init__(logEnviron=False, **kwargs)
        self.unexpected_results_filtered = {}
        self.unexpected_failures_filtered = set()
        self.unexpected_passes_filtered = set()
        self.was_filtered = was_filtered  # Allow the unit test to override was_filtered

    @defer.inlineCallbacks
    def run(self):
        api_key = os.getenv(RESULTS_SERVER_API_KEY)
        if api_key:
            self.env[RESULTS_SERVER_API_KEY] = api_key
        else:
            yield self._addToLog('stdio', 'No API key for {} found'.format(RESULTS_DB_URL))

        self.command = ['python3', 'Tools/Scripts/compare-static-analysis-results', os.path.join(self.getProperty('builddir'), 'build/new'), '--build-output', SCAN_BUILD_OUTPUT_DIR, '--check-expectations', '--platform', self.getProperty('platform', '')]

        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)
        self.log_observer_json = logobserver.BufferLogObserver()
        self.addLogObserver('json', self.log_observer_json)

        rc = yield super().run()
        if rc != SUCCESS:
            return defer.returnValue(rc)

        self.find_unexpected_results()
        num_unexpected_results = self.getProperty('num_failing_files', 0) or self.getProperty('num_unexpected_issues', 0) or self.getProperty('num_passing_files', 0)
        unexpected_results_after_filter = None
        if num_unexpected_results:
            user_removed_tests = self.getProperty('user_removed_tests', [])
            user_added_tests = self.getProperty('user_added_tests', [])

            results_json = yield self.decode_results_data()
            if not results_json:
                return defer.returnValue(FAILURE)

            unexpected_passes = self.get_unexpected_tests(results_json, 'passes') or []
            unexpected_failures = self.get_unexpected_tests(results_json, 'failures') or []

            needs_filter = False
            for test in unexpected_passes:
                if test not in user_added_tests:
                    needs_filter = True
                    break
            for test in unexpected_failures:
                if test not in user_removed_tests or needs_filter:
                    needs_filter = True
                    break

            if not needs_filter:
                yield self._addToLog('stdio', 'Skipping second build since all unexpected results come from user modified expectations.\n')
                unexpected_results_after_filter = True
            else:
                self.setProperty('test_passes', unexpected_passes)
                self.setProperty('test_failures', unexpected_failures)
                yield self._addToLog('stdio', f'Checking results database for unexpected results...\n')
                successful_filter = yield self.filter_results_using_results_db(results_json)
                unexpected_results_after_filter = self.getProperty('num_failing_files', 0) or self.getProperty('num_unexpected_issues', 0) or self.getProperty('num_passing_files', 0)
                if successful_filter and self.was_filtered and unexpected_results_after_filter:
                    yield self._addToLog('stdio', f'\nSuccessfully filtered results! Updating unexpected_results.json on disk.\n')
                    self.write_unexpected_results_file_to_master()
                if not successful_filter:
                    yield self._addToLog('stdio', f'\nFailed to consult results database. Falling back to tip-of-tree...\n')
                    # If results db failed, rebuild without changes to verify causation
                    self.build.addStepsAfterCurrentStep([ValidateChange(verifyPRClosed=False, addURLs=False), RevertAppliedChanges(exclude=['new*', 'scan-build-output*']), ScanBuildWithoutChange()])
                    self.result_message = self.createResultMessage()
                    return defer.returnValue(rc)

        # Only save the results if there are unexpected results
        if not unexpected_results_after_filter:
            yield self._addToLog('stdio', f'Found no unexpected results!\n')
        else:
            yield self._addToLog('stdio', f'Found unexpected results!\n')
            steps_to_add = [DownloadUnexpectedResultsFromMaster(), DeleteStaticAnalyzerResults(results_dir='StaticAnalyzerUnexpectedRegressions')] if self.was_filtered else []
            steps_to_add += [GenerateSaferCPPResultsIndex(), DeleteStaticAnalyzerResults(), ArchiveStaticAnalyzerResults(), UploadStaticAnalyzerResults(), ExtractStaticAnalyzerTestResults(), DisplaySaferCPPResults()]
            self.build.addStepsAfterCurrentStep(steps_to_add)

        self.result_message = self.createResultMessage()

        return defer.returnValue(rc)

    def write_unexpected_results_file_to_master(self):
        resultDirectory = f"public_html/results/{self.getProperty('buildername')}/{self.getProperty('change_id')}-{self.getProperty('buildnumber')}"
        results_data_file = os.path.join(resultDirectory, 'unexpected_results.json')
        os.makedirs(os.path.dirname(results_data_file), exist_ok=True)
        with open(results_data_file, "w") as f:
            results_data_obj = json.dumps(self.unexpected_results_filtered, indent=4)
            f.write(results_data_obj)

    @defer.inlineCallbacks
    def decode_results_data(self):
        yield self._addToLog('json', '\n')
        logTextJson = self.log_observer_json.getStdout().rstrip()
        if not logTextJson:
            yield self._addToLog(self.results_db_log_name, f'Failed to retrieve JSON output for unexpected results.\n')
            return defer.returnValue(None)
        string = LayoutTestFailures._strip_json_wrapper(logTextJson.strip())
        content_string = ''.join(string.splitlines())
        try:
            results_json = json.loads(content_string)
            return defer.returnValue(results_json)
        except json.JSONDecodeError:
            yield self._addToLog(self.results_db_log_name, f'Failed to decode JSON, retrying with workaround\n')
            content_string += '}'  # Workaround for getStdout() removing the last bracket
            try:
                results_json = json.loads(content_string)
                return defer.returnValue(results_json)
            except json.JSONDecodeError:
                yield self._addToLog(self.results_db_log_name, f'Failed to decode JSON\n')
                return defer.returnValue(None)

    def get_unexpected_tests(self, unexpected_results_data, type):
        total_tests_list = set()
        for project, data in unexpected_results_data[type].items():
            for checker, files in data.items():
                if files:
                    tests = [f'{project}/{file}/{checker}' for file in files]
                    total_tests_list.update(tests)
        return list(total_tests_list)

    @defer.inlineCallbacks
    def filter_results_using_results_db(self, results_json):
        self.unexpected_results_filtered = results_json
        identifier = self.getProperty('identifier', None) or self.getProperty('got_revision', None)
        configuration = self.results_db_query_configuration()

        yield self._addToLog(self.results_db_log_name, f'Checking Results database for unexpected results. Identifier: {identifier}, configuration: {configuration}\n')
        if not identifier:
            yield self._addToLog(self.results_db_log_name, f"Could not find the commit identifier, falling back to tip-of-tree\n")
            return defer.returnValue(False)

        # Post-commit results for a commit land well after it does, so the exact commit is often missing. For a change
        # to main, use the newest run at or shortly before it instead, and have check_results_db() rebuild without the
        # change for anything that earlier run cannot vouch for.
        run = dict(commit=identifier)
        from_earlier_commit = False
        has_commit = yield ResultsDatabase.has_commit(commit=identifier)
        has_results = has_commit and (yield ResultsDatabase.get_results(self.suite, commit=identifier, configuration=configuration))
        if not has_results:
            reason = 'could not be found' if not has_commit else f'{self.suite} results could not be found'
            if self.getProperty('github.base.ref', DEFAULT_BRANCH) != DEFAULT_BRANCH or ResultsDatabase.number_on_default_branch(identifier) is None:
                yield self._addToLog(self.results_db_log_name, f"'{identifier}' {reason} on the results database, and only a change to {DEFAULT_BRANCH} based on a {DEFAULT_BRANCH} identifier can use an earlier run, falling back to tip-of-tree\n")
                return defer.returnValue(False)

            yield self._addToLog(self.results_db_log_name, f"'{identifier}' {reason} on the results database, looking for the newest {self.suite} run within {ResultsDatabase.RECENT_RUN_COMMIT_WINDOW} commits before it\n")
            logs = []
            newest = yield ResultsDatabase.newest_run_at_or_before(self.suite, identifier, configuration=configuration, has_commit=has_commit, logger=logs.append)
            yield self._addToLog(self.results_db_log_name, ''.join(logs))
            if not newest:
                yield self._addToLog(self.results_db_log_name, f"No {self.suite} run at or shortly before '{identifier}' could be found on the results database, falling back to tip-of-tree\n")
                return defer.returnValue(False)

            run = dict(uuid=newest['uuid'])
            from_earlier_commit = newest['distance'] != 0
            yield self._addToLog(self.results_db_log_name, f"Using the {self.suite} run at '{newest['identifier'] or 'an unknown commit'}' (uuid {newest['uuid']}, {newest['distance'] if newest['distance'] is not None else 'unknown'} commit(s) before '{identifier}')\n")

        filtered_failures = yield self.check_results_db(results_json.get('failures'), 'failures', configuration, from_earlier_commit=from_earlier_commit, **run)
        filtered_passes = yield self.check_results_db(results_json.get('passes'), 'passes', configuration, from_earlier_commit=from_earlier_commit, **run)
        if filtered_failures is not None:
            if self.was_filtered:
                self.setProperty('num_unexpected_issues', 0)
            self.setProperty('num_failing_files', len(filtered_failures))
        if filtered_passes is not None:
            self.setProperty('num_passing_files', len(filtered_passes))
        successful_filter = filtered_failures is not None and filtered_passes is not None
        return defer.returnValue(successful_filter)

    @defer.inlineCallbacks
    def check_results_db(self, results_json, result_type, configuration, commit=None, uuid=None, from_earlier_commit=False):
        # Every query is pinned to one run, by the change's own commit or by the uuid of the run standing in for it.
        where = f'in the run at uuid {uuid}' if uuid else f"at '{commit}'"
        yield self._addToLog(self.results_db_log_name, f'\nChecking for unexpected {result_type}...\n')
        filtered_results = set()
        user_removed_tests = self.getProperty('user_removed_tests', [])
        user_added_tests = self.getProperty('user_added_tests', [])

        for project, checkers in results_json.items():
            for checker, files in checkers.items():
                files_per_checker = list(files)
                for file in files_per_checker:
                    test_name = f'{project}/{file}/{checker}'
                    data = yield ResultsDatabase.does_result_match(
                        test_name, result_type='FAIL' if result_type == 'failures' else 'PASS',
                        configuration=configuration,
                        commit=commit,
                        uuid=uuid,
                        suite=self.suite,
                    )
                    if not data:
                        yield self._addToLog(self.results_db_log_name, f"Could not determine from results-db whether {test_name} is pre-existing {where} with configuration {configuration}, falling back to tip-of-tree\n")
                        yield self._addToLog('stdio', f'Results database cannot say whether {test_name} is pre-existing, rebuilding without the change to find out.\n')
                        return defer.returnValue(None)
                    yield self._addToLog(self.results_db_log_name, f"\n{test_name}: pre-existing={data['does_result_match']}\nResponse from results-db: {data}\n{data['logs']}")

                    skip_filter = False
                    if (test_name in user_removed_tests and result_type == 'failures') or (test_name in user_added_tests and result_type == 'passes'):
                        skip_filter = True

                    if data['does_result_match'] and skip_filter:
                        yield self._addToLog('stdio', f'Skipping {result_type} filter for {test_name}.\n')
                        filtered_results.add(file)
                    elif from_earlier_commit and not data['does_result_match']:
                        # The run predates the change's base commit, so it cannot prove this is new.
                        yield self._addToLog(self.results_db_log_name, f'{test_name} is not pre-existing {where}, which predates the base commit, falling back to tip-of-tree\n')
                        yield self._addToLog('stdio', f'{test_name} is not pre-existing in earlier results, rebuilding without the change to find out.\n')
                        return defer.returnValue(None)
                    elif data['does_result_match'] and not skip_filter:
                        yield self._addToLog('stdio', f'Removing {test_name} from unexpected {result_type}.\n')
                        self.was_filtered = True
                        self.unexpected_results_filtered[result_type][project][checker].remove(file)
                    else:
                        yield self._addToLog('stdio', f'Adding {file} to unexpected {result_type}.\n')
                        filtered_results.add(file)
        return defer.returnValue(filtered_results)

    def find_unexpected_results(self):
        log_text = self.log_observer.getStdout()
        match = re.search(r'^Total (new issues|unexpected issues): (\d+)', log_text, re.MULTILINE)
        if match:
            self.setProperty('num_unexpected_issues', int(match.group(2)))
        else:
            self.setProperty('num_unexpected_issues', 0)

        match = re.search(r'^Total (new files|unexpected failing files): (\d+)', log_text, re.MULTILINE)
        if match:
            self.setProperty('num_failing_files', int(match.group(2)))
        else:
            self.setProperty('num_failing_files', 0)

        match = re.search(r'^Total (fixed files|unexpected passing files): (\d+)', log_text, re.MULTILINE)
        if match:
            self.setProperty('num_passing_files', int(match.group(2)))
        else:
            self.setProperty('num_passing_files', 0)

    def createResultMessage(self):
        new_issues = self.getProperty('num_unexpected_issues', 0)
        failing_files = self.getProperty('num_failing_files', 0)
        fixed_files = self.getProperty('num_passing_files', 0)
        result_message = ''

        if not self.was_filtered:
            result_message += f"{new_issues} new issue{'s' if new_issues > 1 else ''} " if new_issues else ''
        result_message += f"{failing_files} failing file{'s' if failing_files > 1 else ''} " if failing_files else ''
        result_message += f"{fixed_files} fixed file{'s' if fixed_files > 1 else ''}" if fixed_files else ''
        return result_message

    def getResultSummary(self):
        status = ''
        if self.result_message:
            status = f'{self.result_message}'
        elif self.results == SUCCESS:
            status = 'Found no unexpected results'
        if self.results != SUCCESS:
            status += f' ({Results[self.results]})'

        return {u'step': status}


class FindUnexpectedStaticAnalyzerResultsWithoutChange(FindUnexpectedStaticAnalyzerResults):
    name = 'find-unexpected-results-without-change'

    @defer.inlineCallbacks
    def run(self):
        api_key = os.getenv(RESULTS_SERVER_API_KEY)
        if api_key:
            self.env[RESULTS_SERVER_API_KEY] = api_key
        else:
            yield self._addToLog('stdio', 'No API key for {} found'.format(RESULTS_DB_URL))

        self.command = ['python3', 'Tools/Scripts/compare-static-analysis-results', os.path.join(self.getProperty('builddir'), 'build/new')]
        self.command += ['--build-output', SCAN_BUILD_OUTPUT_DIR, '--archived-dir', os.path.join(self.getProperty('builddir'), 'build/baseline')]
        self.command += ['--scan-build-path', SCAN_BUILD_PATH]  # Only generate results page on the second comparison
        if CURRENT_HOSTNAME in EWS_BUILD_HOSTNAMES + TESTING_ENVIRONMENT_HOSTNAMES and self.getProperty('github.base.ref', DEFAULT_BRANCH) == DEFAULT_BRANCH:
            self.command += [
                '--builder-name', self.getProperty('buildername', ''),
                '--build-number', self.getProperty('buildnumber', ''),
                '--buildbot-worker', self.getProperty('workername', ''),
                '--buildbot-master', CURRENT_HOSTNAME,
                '--report', RESULTS_DB_URL,
                '--architecture', self.getProperty('architecture', ''),
                '--platform', self.getProperty('platform', ''),
                '--version', self.getProperty('os_version', ''),
                '--version-name', self.getProperty('os_name', ''),
                '--style', self.getProperty('configuration', ''),
                '--sdk', self.getProperty('build_version', '')
            ]

        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)
        self.log_observer_json = logobserver.BufferLogObserver()
        self.addLogObserver('json', self.log_observer_json)

        rc = yield shell.ShellCommand.run(self)
        if rc != SUCCESS:
            return defer.returnValue(rc)

        self.find_unexpected_results()

        user_removed_tests = self.getProperty('user_removed_tests', [])
        user_added_tests = self.getProperty('user_added_tests', [])

        if user_removed_tests or user_added_tests:
            self.unexpected_results_filtered = yield self.decode_results_data()
            yield self.filter_results_by_user_modification(user_added_tests, user_removed_tests)

        has_unexpected_results = self.getProperty('num_failing_files', 0) or self.getProperty('num_unexpected_issues', 0) or self.getProperty('num_passing_files', 0)
        if has_unexpected_results and self.was_filtered:
            yield self._addToLog('stdio', f'Found unexpected results after checking PR expectations!\n')
            steps_to_add = [DownloadUnexpectedResultsFromMaster(), DeleteStaticAnalyzerResults(results_dir='StaticAnalyzerUnexpectedRegressions')]
            steps_to_add += [GenerateSaferCPPResultsIndex(), DeleteStaticAnalyzerResults(), ArchiveStaticAnalyzerResults(), UploadStaticAnalyzerResults(), ExtractStaticAnalyzerTestResults(), DisplaySaferCPPResults()]
            self.build.addStepsAfterCurrentStep(steps_to_add)
        elif has_unexpected_results:
            self.build.addStepsAfterCurrentStep([DeleteStaticAnalyzerResults(), ArchiveStaticAnalyzerResults(), UploadStaticAnalyzerResults(), ExtractStaticAnalyzerTestResults(), DisplaySaferCPPResults()])

        self.result_message = self.createResultMessage()
        return defer.returnValue(rc)

    @defer.inlineCallbacks
    def filter_results_by_user_modification(self, user_added_tests, user_removed_tests):
        self.was_filtered = True
        first_run_passes = self.getProperty('test_passes', [])
        first_run_failures = self.getProperty('test_failures', [])

        for test_name in user_added_tests:
            split_test = test_name.split('/')
            if len(split_test) >= 3:
                project, file, checker = split_test[0], '/'.join(split_test[1:-1]), split_test[-1]
            else:
                yield self._addToLog('stdio', f'   Invalid test format. Ignoring {test_name}...\n')
                continue
            yield self._addToLog('stdio', f'Filtering results for {test_name}:\n')
            if self.unexpected_results_filtered['passes'][project].get(checker) is None:
                # Account for new checkers
                self.unexpected_results_filtered['passes'][project][checker] = []
            if test_name in first_run_passes and test_name not in self.unexpected_results_filtered['passes'][project][checker]:
                self.unexpected_results_filtered['passes'][project][checker].append(file)
                yield self._addToLog('stdio', f'   Added {test_name} to unexpected passes.\n')
            try:
                self.unexpected_results_filtered['failures'][project][checker].remove(file)
                yield self._addToLog('stdio', f'   Removed {test_name} from unexpected failures.\n')
            except ValueError:
                yield self._addToLog('stdio', f'   Did not remove {test_name} from unexpected failures since it did not fail.\n')

        for test_name in user_removed_tests:
            split_test = test_name.split('/')
            project, file, checker = split_test[0], '/'.join(split_test[1:-1]), split_test[-1]
            yield self._addToLog('stdio', f'Filtering results for {test_name}:\n')
            if test_name in first_run_failures and test_name not in self.unexpected_results_filtered['failures'][project][checker]:
                self.unexpected_results_filtered['failures'][project][checker].append(file)
                yield self._addToLog('stdio', f'   Added {test_name} to unexpected failures.\n')
            try:
                self.unexpected_results_filtered['passes'][project][checker].remove(file)
                yield self._addToLog('stdio', f'   Removed {test_name} from unexpected passes.\n')
            except ValueError:
                yield self._addToLog('stdio', f'   Did not remove {test_name} from unexpected passes since it did not pass.\n')

        filtered_passes = self.get_unexpected_tests(self.unexpected_results_filtered, 'passes') or []
        filtered_failures = self.get_unexpected_tests(self.unexpected_results_filtered, 'failures') or []
        self.setProperty('num_unexpected_issues', 0)
        failing_files = ['/'.join(test.split('/')[1:-1]) for test in filtered_failures]
        passing_files = ['/'.join(test.split('/')[1:-1]) for test in filtered_passes]
        self.setProperty('num_failing_files', len(set(failing_files)))
        self.setProperty('num_passing_files', len(set(passing_files)))

        yield self._addToLog('stdio', f'\nSuccessfully filtered results! Updating unexpected_results.json on disk.\n')
        self.write_unexpected_results_file_to_master()


class DownloadUnexpectedResultsFromMaster(transfer.FileDownload):
    mastersrc = WithProperties('public_html/results/%(buildername)s/%(change_id)s-%(buildnumber)s/unexpected_results.json')
    workerdest = SCAN_BUILD_OUTPUT_DIR + '/unexpected_results.json'
    name = 'download-unexpected-results-from-master'
    description = ['downloading unexpected results from buildbot master']
    descriptionDone = ['Downloaded unexpected results']
    haltOnFailure = True
    flunkOnFailure = True
    test = False

    def __init__(self, **kwargs):
        # Allow the unit test to override mastersrc
        if 'mastersrc' not in kwargs:
            kwargs['mastersrc'] = self.mastersrc
        kwargs['workerdest'] = self.workerdest
        kwargs['mode'] = 0o0644
        kwargs['blocksize'] = 1024 * 256
        super().__init__(**kwargs)

    def getResultSummary(self):
        if self.results != SUCCESS:
            return {'step': 'Failed to download unexpected results from build master'}
        return super().getResultSummary()


class DeleteStaticAnalyzerResults(shell.ShellCommand, AddToLogMixin):
    name = 'delete-static-analyzer-results'
    description = ['deleting static analyzer results']
    descriptionDone = ['deleted static analyzer results']
    haltOnFailure = False
    flunkOnFailure = False

    def __init__(self, results_dir='StaticAnalyzer', **kwargs):
        super().__init__(logEnviron=False, **kwargs)
        self.results_dir = results_dir

    @defer.inlineCallbacks
    def run(self):
        yield self._addToLog('stdio', f'Removing {SCAN_BUILD_OUTPUT_DIR}/{self.results_dir}...\n')
        self.command = ['rm', '-r', os.path.join(self.getProperty('builddir'), f'build/{SCAN_BUILD_OUTPUT_DIR}/{self.results_dir}')]
        rc = yield super().run()
        return defer.returnValue(rc)


class GenerateSaferCPPResultsIndex(shell.ShellCommand):
    name = 'generate-safer-cpp-results'
    description = ['generating safer cpp results']
    descriptionDone = ['generated safer cpp results']
    output_dir = 'new'
    scan_build_output = SCAN_BUILD_OUTPUT_DIR

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)

    @defer.inlineCallbacks
    def run(self):
        self.command = ['python3', 'Tools/Scripts/compare-static-analysis-results', os.path.join(self.getProperty('builddir'), 'build/new')]
        self.command += ['--build-output', SCAN_BUILD_OUTPUT_DIR]
        self.command += ['--scan-build-path', SCAN_BUILD_PATH]
        self.command += ['--generate-results-only']

        self.log_observer = logobserver.BufferLogObserver()
        self.addLogObserver('stdio', self.log_observer)

        rc = yield super().run()
        if rc != SUCCESS:
            return defer.returnValue(rc)

        logText = self.log_observer.getStdout()
        match = re.search(r'scan-build: (\d+) bugs? found', logText, re.MULTILINE)
        if match:
            num_issues = match.group(1)
            self.setProperty('num_unexpected_issues', int(num_issues))
        return defer.returnValue(rc)

    def evaluateCommand(self, cmd):
        if cmd.rc != 0:
            self.commandFailed = True
            return FAILURE
        return SUCCESS


class DisplaySaferCPPResults(buildstep.BuildStep, AddToLogMixin):
    name = 'display-safer-cpp-results'
    resultDirectory = ''
    NUM_TO_DISPLAY = 10
    UPDATE_COMMAND = 'Tools/Scripts/update-safer-cpp-expectations -p {project}'
    CHECKER_ARGS = '--{checker} {files}'
    PLATFORM_ARGS = '--platform {platform}'

    def __init___(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)

    @defer.inlineCallbacks
    def run(self):
        commands_for_comment = set()
        num_issues = self.getProperty('num_unexpected_issues', 0)
        num_failing_files = self.getProperty('num_failing_files', 0)
        self.resultDirectory = f"public_html/results/{self.getProperty('buildername')}/{self.getProperty('change_id')}-{self.getProperty('buildnumber')}"
        unexpected_results_data = self.loadResultsData(os.path.join(self.resultDirectory, SCAN_BUILD_OUTPUT_DIR, 'unexpected_results.json'))
        is_log = yield self.getFilesPerProject(unexpected_results_data, 'passes', commands_for_comment)
        is_log += yield self.getFilesPerProject(unexpected_results_data, 'failures', commands_for_comment)
        if num_issues or num_failing_files:
            if not is_log:
                pluralSuffix = 's' if num_issues > 1 or num_issues == 0 else ''
                yield self._addToLog('stdio', f'Ignored {num_issues} pre-existing failure{pluralSuffix}')
            self.addURL("View failures", self.resultDirectoryURL() + SCAN_BUILD_OUTPUT_DIR + "/new-results.html")
        self.createComment(commands_for_comment)
        if num_failing_files:
            return defer.returnValue(FAILURE)
        return defer.returnValue(SUCCESS)

    def loadResultsData(self, unexpected_results_path):
        with open(unexpected_results_path) as f:
            unexpected_results_data = json.load(f)
        return unexpected_results_data

    @defer.inlineCallbacks
    def getFilesPerProject(self, unexpected_results_data, type, commands_for_comment):
        total_file_list = set()
        is_log = 0
        for project, data in unexpected_results_data[type].items():
            command = self.UPDATE_COMMAND.format(project=project)
            log_content = ''
            for checker, files in data.items():
                if files:
                    total_file_list.update(files)
                    file_str = '\n'.join((sorted(files)))
                    log_content += f'=> {checker}\n\n{file_str}\n\n'
                    command += ' ' + self.CHECKER_ARGS.format(checker=checker, files=' '.join(files))
            if self.formattedPlatform:
                command += ' ' + self.PLATFORM_ARGS.format(platform=self.formattedPlatform)
            if log_content:
                yield self._addToLog(f'{project}-unexpected-{type}', log_content)
                is_log += 1
                if type == 'passes':
                    commands_for_comment.add(command)
        self.setProperty(f'{type}', list(total_file_list))
        return defer.returnValue(is_log)

    def createComment(self, commands_for_comment):
        num_failures = self.getProperty('num_failing_files', 0)
        num_passes = self.getProperty('num_passing_files', 0)
        num_issues = self.getProperty('num_unexpected_issues', 0)

        if not num_failures and not num_passes:
            return

        commit_url = GitHub.commit_url(self.getProperty('github.head.sha'), self.getProperty('repository', ''))
        results_link = self.resultDirectoryURL() + SCAN_BUILD_OUTPUT_DIR + "/new-results.html"
        build_link = f'{self.master.config.buildbotURL}#/builders/{self.build._builderid}/builds/{self.build.number}'
        formatted_build_link = f'[#{self.getProperty("buildnumber", "")}]({build_link})'
        comment = f'### {self.formattedPlatform} Safer C++ Build {formatted_build_link} ({commit_url})\n'

        if num_failures:
            issue_comment = f" with {num_issues} issue{'s' if num_issues > 1 else ''}" if num_issues else ''
            pluralSuffix = 's' if num_failures > 1 else ''
            comment += f":x: Found [{num_failures} failing file{pluralSuffix}{issue_comment}]({results_link}). "
            comment += f'Please address these issues before landing. See [WebKit Guidelines for Safer C++ Programming](https://github.com/{CANONICAL_GITHUB_PROJECT}/wiki/Safer-CPP-Guidelines).\n(cc @rniwa)\n'
        if num_passes:
            pluralSuffix = 's' if num_passes > 1 else ''
            pluralCommand = 's' if len(commands_for_comment) > 1 else ''
            comment += f'\n:warning: Found {num_passes} fixed file{pluralSuffix}! Please update expectations in `Source/[Project]/SaferCPPExpectations` by running the following command{pluralCommand} and update your pull request:\n'
            comment += '\n'.join([f"- `{c}`" for c in commands_for_comment])
        if not self.formattedPlatform:
            comment += '\nUnable to find associated platform. See build for details.'

        self.setProperty('comment_text', comment)
        self.build.addStepsAfterCurrentStep([LeaveComment(), BlockPullRequest(), SetBuildSummary()])

    @property
    def formattedPlatform(self):
        if self.getProperty('platform', '').lower() == 'ios':
            return 'iOS'
        elif self.getProperty('platform', '').lower() == 'mac':
            return 'macOS'
        return ''

    def doStepIf(self, step):
        return self.getProperty('num_failing_files', 0) or self.getProperty('num_passing_files', 0) or self.getProperty('num_unexpected_issues', 0)

    def hideStepIf(self, results, step):
        return not self.doStepIf(step)

    def resultDirectoryURL(self):
        return f"{S3_RESULTS_URL}{self.resultDirectory.replace('public_html/results/', '') + '/'}"

    def getResultSummary(self):
        num_failures = self.getProperty('num_failing_files', 0)
        num_passes = self.getProperty('num_passing_files', 0)
        num_issues = self.getProperty('num_unexpected_issues', 0)
        failing_files = (", ").join(self.getProperty('failures', [])[:self.NUM_TO_DISPLAY])
        passing_files = (", ").join(self.getProperty('passes', [])[:self.NUM_TO_DISPLAY])
        results_summary = ''

        if num_failures:
            pluralSuffix = 's' if num_issues > 1 else ''
            results_summary = f'Found {num_issues} new failure{pluralSuffix} in {failing_files}'
            if num_failures > self.NUM_TO_DISPLAY:
                results_summary += ' ...'
            self.setProperty('build_finish_summary', results_summary)
        elif num_issues:
            pluralSuffix = 's' if num_issues > 1 else ''
            # FIXME: Display which files are being ignored
            results_summary = f'Ignored {num_issues} pre-existing failure{pluralSuffix}'
            self.setProperty('build_summary', results_summary)
        elif num_passes:
            pluralSuffix = 's' if num_passes > 1 else ''
            results_summary = f'Found {num_passes} fixed file{pluralSuffix}: {passing_files}'
            if num_passes > self.NUM_TO_DISPLAY:
                results_summary += ' ...'
            self.setProperty('build_summary', results_summary)

        if num_passes and num_failures:
            pluralSuffix = 's' if num_passes > 1 else ''
            results_summary += f' and found {num_passes} fixed file{pluralSuffix}: {passing_files}'
            if num_passes > self.NUM_TO_DISPLAY:
                results_summary += ' ...'

        return {'step': results_summary}


class ArchiveStaticAnalyzerResults(shell.ShellCommand):
    command = ["Tools/Scripts/generate-static-analysis-archive", "--id-string", WithProperties("Build #%(buildnumber)s"), "--output-root", SCAN_BUILD_OUTPUT_DIR, "--destination", STATIC_ANALYSIS_ARCHIVE_PATH]
    name = "archive-static-analyzer-results"
    description = ["archiving static analyzer results"]
    descriptionDone = ["archived static analyzer results"]
    haltOnFailure = True

    def __init__(self, **kwargs):
        super().__init__(logEnviron=False, **kwargs)


class UploadStaticAnalyzerResults(UploadTestResults):
    name = "upload-static-analyzer-results"
    workersrc = STATIC_ANALYSIS_ARCHIVE_PATH
    haltOnFailure = True

    def addCustomURLs(self):
        pass


class ExtractStaticAnalyzerTestResults(ExtractTestResults):
    name = 'extract-static-analyzer-test-results'

    def addCustomURLs(self):
        pass
