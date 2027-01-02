# Copyright (C) 2020-2026 Apple Inc. All rights reserved.
# Copyright (C) 2021 Igalia S.L.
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

import datetime
import json
import os
import time
import unittest
from unittest.mock import Mock, patch

from twisted.internet import defer, task
from twisted.python import log

from .events import CommentOnlyChange, CommitClassifier, Events, GitHubEventHandlerNoEdits
from .steps import CheckEquivalentBuild, GitHub
from .twisted_additions import TwistedAdditions


class TestCommitClassifier(unittest.TestCase):
    def test_regex_header_filter(self):
        self.assertTrue(CommitClassifier.LineFilter('^[Vv]ersioning\\.?$')('Versioning.'))
        self.assertTrue(CommitClassifier.LineFilter('^[Vv]ersioning\\.?$')('versioning.'))
        self.assertTrue(CommitClassifier.LineFilter('^[Vv]ersioning\\.?$')('Versioning'))

        self.assertFalse(CommitClassifier.LineFilter('^[Vv]ersioning\\.?$')('Bumped versioning'))
        self.assertFalse(CommitClassifier.LineFilter('^[Vv]ersioning\\.?$')('Versioning bumped.'))

    def test_fuzzy_header_filter(self):
        self.assertTrue(CommitClassifier.LineFilter({"value": "gardening", "ratio": 85})('[Gardening] Skip n tests'))
        self.assertTrue(CommitClassifier.LineFilter({"value": "gardening", "ratio": 85})('[girdening] Skip n tests'))

        self.assertFalse(CommitClassifier.LineFilter({"value": "gardening", "ratio": 85})('[gdening] Skip n tests'))

    def test_commit_class_gardening(self):
        c = CommitClassifier(
            name='Gardening',
            pickable=False,
            headers=[dict(value='gardening', ratio=85)],
            paths=[
                'LayoutTests/',
                'Tools/TestWebKitAPI',
            ],
        )
        self.assertEqual(c.name, 'Gardening')
        self.assertFalse(c.pickable)
        self.assertTrue(c.matches('[Gardening] Skip n tests', [], ['LayoutTests/TestExpectations']))

        self.assertFalse(c.matches('[Gardening] Skip n tests', [], []))
        self.assertFalse(c.matches('[gdening] Skip n tests', [], ['LayoutTests/TestExpectations']))
        self.assertFalse(c.matches('[Gardening] Skip n tests', [], ['Makefile', 'LayoutTests/TestExpectations']))

    def test_commit_class_cherry_pick(self):
        c = CommitClassifier(
            name='Cherry-pick',
            pickable=False,
            headers=['^[Cc]herry[- ][Pp]ick'],
            trailers=['^[Oo]riginally[- ]landed[- ]as:'],
        )
        self.assertEqual(c.name, 'Cherry-pick')
        self.assertFalse(c.pickable)
        self.assertTrue(c.matches('Cherry-pick abcde', [], ['somefile']))
        self.assertTrue(c.matches('cherry-pick abcde', [], ['otherfile']))
        self.assertTrue(c.matches('Cherry-Pick abcde', [], []))
        self.assertTrue(c.matches('cherry pick abcde', [], []))
        self.assertTrue(c.matches('[Component] Some change', ['Originally-landed-as: 1234.1@branch (abcde)'], []))

        self.assertFalse(c.matches('Partial cherry-pick', [], []))
        self.assertFalse(c.matches('Took cherry-pick', [], []))

    def test_commit_class_tools(self):
        c = CommitClassifier(
            name='Tools',
            pickable=True,
            paths=['Tools', 'LayoutTests', 'metadata'],
        )
        self.assertEqual(c.name, 'Tools')
        self.assertTrue(c.pickable)
        self.assertTrue(c.matches('Some change', [], ['Tools/Scripts/git-webkit']))
        self.assertTrue(c.matches('', [], ['LayoutTests/some/test.html']))
        self.assertTrue(c.matches('', [], ['metadata/contributors.json']))
        self.assertTrue(c.matches('', [], ['Tools/Scripts/run-webkit-tests', 'metadata/commit_classes.json']))

        self.assertFalse(c.matches('', [], []))
        self.assertFalse(c.matches('', [], ['metadata/contributors.json', 'Makefile']))

    def test_duplicate(self):
        key_a = 'pull_request-3babd344c6c08255c3ce2db7459b57d99209ae43'
        key_b = 'merge_queue-3babd344c6c08255c3ce2db7459b57d99209ae43'

        self.assertFalse(GitHubEventHandlerNoEdits.is_duped(key_a, bucket=1))
        self.assertTrue(GitHubEventHandlerNoEdits.is_duped(key_a, bucket=1))
        self.assertFalse(GitHubEventHandlerNoEdits.is_duped(key_b, bucket=1))

        time.sleep(.5)
        self.assertTrue(GitHubEventHandlerNoEdits.is_duped(key_a, bucket=1))

        time.sleep(2)
        self.assertFalse(GitHubEventHandlerNoEdits.is_duped(key_a, bucket=1))
        self.assertTrue(len(GitHubEventHandlerNoEdits.DUPE_DETECTOR.keys()), 2)


class TestSendDataToEWS(unittest.TestCase):
    STEP_DATA = dict(type='ews-step', status='finished', step_id=123, build_id=456)
    BUILD_DATA = dict(type='ews-build', status='finished', build_id=456)

    def setUp(self):
        self.events = Events('ews-build.webkit.org', type_prefix='ews')
        self.delays = []
        self.logs = []

        def fake_defer_later(clock, delay, callable, *args, **kwargs):
            self.delays.append(delay)
            return defer.succeed(callable(*args, **kwargs))

        for patcher in (
            patch.object(task, 'deferLater', fake_defer_later),
            patch.object(log, 'msg', lambda message, *args, **kwargs: self.logs.append(message)),
            patch.dict(os.environ, {'EWS_API_KEY': 'secret-api-key'}),
        ):
            patcher.start()
            self.addCleanup(patcher.stop)

    def send(self, responses, data=None, retry=False):
        responses = list(responses)
        calls = []

        def fake_request(**kwargs):
            calls.append(kwargs)
            response = responses.pop(0)
            if isinstance(response, Exception):
                return defer.fail(response)
            return defer.succeed(None if response is None else TwistedAdditions.Response(status_code=response))

        results = []
        errors = []
        with patch.object(TwistedAdditions, 'request', side_effect=fake_request):
            d = self.events.sendDataToEWS(dict(data or self.STEP_DATA), retry=retry)
            d.addCallbacks(results.append, errors.append)
        self.assertEqual(errors, [])
        self.assertEqual(len(results), 1)
        return results[0], calls

    def test_success_first_try(self):
        result, calls = self.send([200])
        self.assertTrue(result)
        self.assertEqual(len(calls), 1)
        self.assertEqual(calls[0]['json']['EWS_API_KEY'], 'secret-api-key')
        self.assertIsNotNone(calls[0]['logger'])
        self.assertEqual(calls[0]['timeout'], 60)
        self.assertEqual(self.delays, [])
        self.assertEqual(self.logs, [])

    def test_no_retry_by_default(self):
        result, calls = self.send([None])
        self.assertFalse(result)
        self.assertEqual(len(calls), 1)
        self.assertEqual(self.delays, [])
        self.assertEqual(self.logs, ['Failed to send ews-step finished step_id=123 build_id=456 to EWS (no response)'])

    def test_retry_on_no_response(self):
        result, calls = self.send([None, 200], data=self.BUILD_DATA, retry=True)
        self.assertTrue(result)
        self.assertEqual(len(calls), 2)
        self.assertEqual(self.delays, [5])
        self.assertEqual(self.logs, ['Failed to send ews-build finished build_id=456 to EWS (no response), retrying in 5 seconds'])

    def test_retry_on_server_error(self):
        result, calls = self.send([500, 503, 200], data=self.BUILD_DATA, retry=True)
        self.assertTrue(result)
        self.assertEqual(len(calls), 3)
        self.assertEqual(self.delays, [5, 30])
        self.assertEqual(self.logs, [
            'Failed to send ews-build finished build_id=456 to EWS (status 500), retrying in 5 seconds',
            'Failed to send ews-build finished build_id=456 to EWS (status 503), retrying in 30 seconds',
        ])

    def test_no_retry_on_client_error(self):
        result, calls = self.send([403], retry=True)
        self.assertFalse(result)
        self.assertEqual(len(calls), 1)
        self.assertEqual(self.delays, [])
        self.assertEqual(self.logs, ['EWS rejected ews-step finished step_id=123 build_id=456 with status 403, not retrying'])

    def test_no_retry_on_success_status(self):
        result, calls = self.send([201], retry=True)
        self.assertTrue(result)
        self.assertEqual(len(calls), 1)
        self.assertEqual(self.delays, [])

    def test_give_up_after_max_retries(self):
        result, calls = self.send([None, 500, 502, None, 503, None], data=self.BUILD_DATA, retry=True)
        self.assertFalse(result)
        self.assertEqual(len(calls), 6)
        self.assertEqual(self.delays, [5, 30, 120, 600, 1800])
        self.assertEqual(self.logs[-1], 'Giving up sending ews-build finished build_id=456 to EWS after 6 attempts (no response)')
        self.assertEqual(len(self.logs), 6)

    def test_retry_delays_overridable(self):
        self.events.EWS_RETRY_DELAYS = [0]
        result, calls = self.send([None, None], retry=True)
        self.assertFalse(result)
        self.assertEqual(len(calls), 2)
        self.assertEqual(self.delays, [0])

    def test_unexpected_exception_does_not_errback(self):
        result, calls = self.send([RuntimeError('boom')])
        self.assertFalse(result)
        self.assertEqual(len(calls), 1)
        self.assertEqual(self.logs, ['Unexpected RuntimeError while sending event to EWS: boom'])

    def test_api_key_not_logged(self):
        self.send([None, 500, 404], retry=True)
        self.assertTrue(self.logs)
        for message in self.logs:
            self.assertNotIn('secret-api-key', message)

    def test_only_build_finished_events_retry(self):
        build = dict(buildid=456, builderid=10, number=5, results=0, started_at=1, complete_at=2, state_string='done',
                     properties={'buildername': ['WebKitPy-Tests-EWS', 'Builder'], 'github.head.sha': ['abc', 'Build']})
        step = dict(stepid=123, buildid=456, name='layout-tests', results=None, state_string='pending', started_at=1, complete_at=None)
        master = Mock()
        master.db.builders.getBuilder.side_effect = lambda _: defer.succeed(dict(description='webkitpy'))
        calls = []
        with patch.object(Events, 'master', master), \
                patch.object(Events, 'sendDataToEWS', lambda _, data, retry=False: calls.append((data['type'], data['status'], retry))):
            self.events.buildStarted(None, dict(build))
            self.events.buildFinished(None, dict(build))
            self.events.buildFinishedBeforeBaseline(None, dict(build))
            self.events.stepStarted(None, dict(step))
            self.events.stepFinished(None, dict(step))
        self.assertEqual(calls, [
            ('ews-build', 'started', False),
            ('ews-build', 'finished', True),
            ('ews-build', 'finished', False),
            ('ews-step', 'started', False),
            ('ews-step', 'finished', False),
        ])


class TestRerunEvents(unittest.TestCase):
    SHA = 'ab' * 20
    REPO = 'https://github.com/WebKit/WebKit'
    STATUS_URL = f'https://api.github.com/repos/WebKit/WebKit/commits/{SHA}/status'
    POST_STATUS_URL = f'https://api.github.com/repos/WebKit/WebKit/statuses/{SHA}'

    def setUp(self):
        self.events = Events('ews-build.webkit.org', type_prefix='ews')
        self.master = Mock()
        self.master.config.buildbotURL = 'https://ews-build.webkit.org/'
        self.master.db.builders.getBuilders.side_effect = lambda: defer.succeed([
            dict(name='Style-EWS', description='style'),
            dict(name='iOS-27-Simulator-Build-EWS', description='ios-sim-cmake'),
            dict(name='iOS-27-Simulator-WPT-WK2-Tests-EWS', description='ios-cmake-wk2-wpt'),
            dict(name='Services-EWS', description='services'),
            dict(name='Merge-Queue', description='merge'),
            dict(name='Unsafe-Merge-Queue', description='unsafe-merge'),
            dict(name='Safe-Merge-Queue', description='safe-merge'),
            dict(name='__Janitor', description=None),
        ])
        self.logs = []
        for patcher in (
            patch.object(Events, 'master', self.master),
            patch.object(GitHub, 'credentials', lambda user=None: ('ews', 'token')),
            patch.object(log, 'msg', lambda message, *args, **kwargs: self.logs.append(message)),
        ):
            patcher.start()
            self.addCleanup(patcher.stop)

    def rerun_change(self, rerun_at=1700000500):
        properties = {
            'github.head.sha': [self.SHA, 'Change'],
            'github.number': [85064, 'Change'],
            'github.head.user.login': ['smfr', 'Change'],
        }
        if rerun_at is not None:
            properties['rerun_at'] = [rerun_at, 'Change']
        return dict(
            revision=self.SHA,
            project='WebKit/WebKit',
            repository=self.REPO,
            properties=properties,
        )

    def run_deferred(self, deferred):
        results = []
        errors = []
        deferred.addCallbacks(results.append, errors.append)
        self.assertEqual(errors, [])
        self.assertEqual(len(results), 1)
        return results[0]

    def test_non_rerun_change_is_ignored(self):
        ews_calls = []
        with patch.object(self.events, 'sendDataToEWS', lambda data, retry=False: ews_calls.append(data)), \
                patch.object(TwistedAdditions, 'request') as request_mock:
            self.run_deferred(self.events.changeAdded(None, self.rerun_change(rerun_at=None)))
        self.assertEqual(ews_calls, [])
        request_mock.assert_not_called()

    def test_rerun_change_notifies_ews_and_resets_stale_github_statuses(self):
        rerun_at = 1700000500
        ews_calls = []
        posted_statuses = []

        # Simulate a fast build (services) finishing after rerun_at before the status GET completes.
        self.events._recordGitHubStatusTimestamp(self.SHA, 'services', rerun_at + 1)

        combined_statuses = dict(statuses=[
            dict(context='ios-cmake-wk2-wpt', state='failure', updated_at='2023-11-14T22:10:00Z',
                 target_url='https://ews-build.webkit.org/#/builders/326/builds/10090'),
            dict(context='ios-sim-cmake', state='success', updated_at='2023-11-14T22:10:00Z',
                 target_url='https://ews-build.webkit.org/#/builders/324/builds/15522'),
            dict(context='style', state='pending', updated_at='2023-11-14T22:10:00Z',
                 target_url='https://ews-build.webkit.org/#/builders/38/builds/217002'),
            dict(context='services', state='success', updated_at='2023-11-14T22:10:00Z',
                 target_url='https://ews-build.webkit.org/#/builders/28/builds/216467'),
            dict(context='merge', state='failure', updated_at='2023-11-14T22:10:00Z',
                 target_url='https://ews-build.webkit.org/#/builders/19/builds/100'),
            dict(context='external-ci', state='failure', updated_at='2023-11-14T22:10:00Z',
                 target_url='https://example.com/builds/1'),
        ])

        def fake_request(url=None, type=b'GET', **kwargs):
            if type == b'GET' and url == self.STATUS_URL:
                return defer.succeed(TwistedAdditions.Response(status_code=200, content=json.dumps(combined_statuses).encode('utf-8')))
            if type == b'POST' and url == self.POST_STATUS_URL:
                posted_statuses.append(kwargs.get('json'))
                return defer.succeed(TwistedAdditions.Response(status_code=201))
            raise AssertionError(f'Unexpected request: {type} {url}')

        with patch.object(self.events, 'sendDataToEWS', lambda data, retry=False: ews_calls.append((data, retry))), \
                patch.object(TwistedAdditions, 'request', side_effect=fake_request):
            self.run_deferred(self.events.changeAdded(None, self.rerun_change(rerun_at=rerun_at)))

        self.assertEqual(len(ews_calls), 1)
        data, retry = ews_calls[0]
        self.assertTrue(retry)
        self.assertEqual(data, {
            'type': 'ews-rerun',
            'status': 'requested',
            'change_id': self.SHA,
            'rerun_at': rerun_at,
            'pr_author': 'smfr',
            'pr_number': 85064,
            'pr_project': 'WebKit/WebKit',
        })
        self.assertEqual(posted_statuses, [
            dict(state='pending', description='Waiting for EWS rerun', context='ios-cmake-wk2-wpt',
                 target_url='https://ews-build.webkit.org/#/builders/326'),
            dict(state='pending', description='Waiting for EWS rerun', context='ios-sim-cmake',
                 target_url='https://ews-build.webkit.org/#/builders/324'),
        ])

    def test_reset_skips_retired_builders_and_supports_buildbot4_models(self):
        class FakeBuilderModel:
            def __init__(self, name, description, masterids):
                self.name = name
                self.description = description
                self.masterids = masterids

        self.master.db.builders.getBuilders.side_effect = lambda: defer.succeed([
            FakeBuilderModel('Style-EWS', 'style', [4]),
            FakeBuilderModel('tvOS-27-Simulator-Build-EWS', 'tv-sim', []),
        ])
        posted_statuses = []
        combined_statuses = dict(statuses=[
            dict(context='style', state='success', target_url='https://ews-build.webkit.org/#/builders/38/builds/1'),
            dict(context='tv-sim', state='failure', target_url='https://ews-build.webkit.org/#/builders/321/builds/2'),
        ])

        def fake_request(url=None, type=b'GET', **kwargs):
            if type == b'GET' and url == self.STATUS_URL:
                return defer.succeed(TwistedAdditions.Response(status_code=200, content=json.dumps(combined_statuses).encode('utf-8')))
            posted_statuses.append(kwargs.get('json')['context'])
            return defer.succeed(TwistedAdditions.Response(status_code=201))

        with patch.object(TwistedAdditions, 'request', side_effect=fake_request):
            self.run_deferred(self.events.resetGitHubStatusesForRerun(self.REPO, self.SHA, 1700000500))

        self.assertEqual(posted_statuses, ['style'])

    def test_pre_rerun_build_finishing_after_rerun_does_not_overwrite_github_status(self):
        rerun_at = 1700000500
        self.events._recordRerunTimestamp(self.SHA, rerun_at)
        cancelled_build = dict(
            buildid=999, builderid=326, number=10090, results=6, started_at=rerun_at - 100,
            state_string='cancelled', description='ios-cmake-wk2-wpt',
            properties={
                'github.head.sha': [self.SHA, 'Change'],
                'repository': [self.REPO, 'Build'],
                'owners': [['smfr'], 'Build'],
                'github.head.repo.full_name': ['smfr/WebKit', 'Change'],
                'buildername': ['iOS-27-Simulator-WPT-WK2-Tests-EWS', 'Builder'],
            },
        )
        with patch.object(TwistedAdditions, 'request') as request_mock:
            self.events.buildFinishedGitHub(cancelled_build)
        request_mock.assert_not_called()

    def test_send_data_to_github_cleans_up_on_synchronous_completion(self):
        with patch.object(TwistedAdditions, 'request', return_value=defer.succeed(TwistedAdditions.Response(status_code=201))):
            self.run_deferred(self.events.sendDataToGitHub(self.REPO, self.SHA, dict(state='pending', description='Waiting', context='style')))
        self.assertEqual(self.events._github_status_chains, {})

    def test_non_positive_rerun_at_is_ignored(self):
        ews_calls = []
        with patch.object(self.events, 'sendDataToEWS', lambda data, retry=False: ews_calls.append(data)):
            self.run_deferred(self.events.changeAdded(None, self.rerun_change(rerun_at=-5)))
        self.assertEqual(ews_calls, [])

    def test_reset_paginates_combined_statuses(self):
        self.events.GITHUB_STATUS_PER_PAGE = 1
        posted_statuses = []
        pages = {
            1: dict(statuses=[dict(context='style', state='success', updated_at='2023-11-14T22:10:00Z', target_url='https://ews-build.webkit.org/#/builders/38/builds/1')]),
            2: dict(statuses=[dict(context='ios-sim-cmake', state='failure', updated_at='2023-11-14T22:10:00Z', target_url='https://ews-build.webkit.org/#/builders/324/builds/2')]),
            3: dict(statuses=[]),
        }

        def fake_request(url=None, type=b'GET', params=None, **kwargs):
            if type == b'GET':
                return defer.succeed(TwistedAdditions.Response(status_code=200, content=json.dumps(pages[params['page']]).encode('utf-8')))
            posted_statuses.append(kwargs.get('json')['context'])
            return defer.succeed(TwistedAdditions.Response(status_code=201))

        with patch.object(TwistedAdditions, 'request', side_effect=fake_request):
            self.run_deferred(self.events.resetGitHubStatusesForRerun(self.REPO, self.SHA, 1700000500))

        self.assertEqual(posted_statuses, ['style', 'ios-sim-cmake'])

    def test_github_statuses_for_same_context_are_serialized(self):
        in_flight = []
        sent_states = []

        def fake_request(url=None, type=b'POST', **kwargs):
            sent_states.append(kwargs.get('json')['state'])
            d = defer.Deferred()
            in_flight.append(d)
            return d

        build = dict(
            builderid=28, number=216467, results=0, started_at=datetime.datetime(2026, 12, 16, 19, 1, 38, tzinfo=datetime.timezone.utc),
            state_string='build successful', description='services',
            properties={
                'github.head.sha': [self.SHA, 'Change'],
                'repository': [self.REPO, 'Build'],
                'owners': [['smfr'], 'Build'],
                'github.head.repo.full_name': ['smfr/WebKit', 'Change'],
                'buildername': ['Services-EWS', 'Builder'],
            },
        )

        with patch.object(TwistedAdditions, 'request', side_effect=fake_request):
            d1 = self.events.sendDataToGitHub(self.REPO, self.SHA, dict(state='pending', description='Waiting for EWS rerun', context='services'))
            self.events.buildFinishedGitHub(build)
            # The build-finished POST waits until the in-flight pending POST finishes.
            self.assertEqual(sent_states, ['pending'])
            self.assertEqual(len(in_flight), 1)

            in_flight[0].callback(TwistedAdditions.Response(status_code=201))
            self.assertEqual(sent_states, ['pending', 'success'])
            self.assertEqual(len(in_flight), 2)

            in_flight[1].callback(TwistedAdditions.Response(status_code=201))
            self.assertNotIn((self.SHA, 'services'), self.events._github_status_chains)
            self.assertTrue(d1.called)

    def test_describe_ews_rerun_event(self):
        self.assertEqual(
            Events._describeEWSEvent(dict(type='ews-rerun', status='requested', change_id='abc123')),
            'ews-rerun requested change_id=abc123',
        )


class TestRedactChange(unittest.TestCase):
    FILES = ['+++ Source/WebCore/rendering/RenderLayer.cpp', '+++ LayoutTests/fast/test.html']

    def payload(self, repo, number=1230):
        return dict(
            number=number,
            action='opened',
            sender=dict(login='contributor'),
            repository=dict(full_name=repo, html_url=f'https://github.com/{repo}'),
            pull_request=dict(
                state='open',
                labels=[],
                commits=1,
                title='Fix a bug in RenderLayer',
                body='https://bugs.webkit.org/show_bug.cgi?id=1234',
                created_at='2026-01-01T00:00:00Z',
                head=dict(sha=f'{repo}-{number}', ref='eng/fix-bug', repo=dict(full_name=repo)),
                base=dict(ref='main', repo=dict(full_name=repo)),
                _links=dict(html=dict(href=f'https://github.com/{repo}/pull/{number}')),
            ),
        )

    def handle(self, payload):
        handler = GitHubEventHandlerNoEdits(None, False)
        classified_files = []

        def classifiy(message, files):
            classified_files.append(files)
            return defer.succeed('Unclassified')

        results = []
        with patch.object(handler, '_get_commit_msg', return_value=defer.succeed('')), \
                patch.object(handler, '_get_pr_files', return_value=defer.succeed(list(self.FILES))), \
                patch.object(handler, '_get_commit_messages', return_value=defer.succeed(['Fix a bug in RenderLayer'])), \
                patch.object(handler, 'classifiy', side_effect=classifiy):
            handler.handle_pull_request(payload, 'pull_request').addBoth(results.append)
        self.assertEqual(len(results), 1)
        changes, _ = results[0]
        self.assertEqual(len(changes), 1)
        return changes[0], classified_files

    def test_non_public_repository(self):
        change, classified_files = self.handle(self.payload('Example/Repository'))
        self.assertEqual(change['comments'], 'GitHub Pull Request #1230 (1 commit)')
        self.assertEqual(change['files'], [])
        self.assertEqual(classified_files, [['Source/WebCore/rendering/RenderLayer.cpp', 'LayoutTests/fast/test.html']])

    def test_public_repository(self):
        change, classified_files = self.handle(self.payload('WebKit/WebKit'))
        self.assertEqual(change['comments'], 'GitHub Pull Request #1230 (1 commit)\nFix a bug in RenderLayer\nhttps://bugs.webkit.org/show_bug.cgi?id=1234')
        self.assertEqual(change['files'], self.FILES)
        self.assertEqual(classified_files, [['Source/WebCore/rendering/RenderLayer.cpp', 'LayoutTests/fast/test.html']])

    def test_redact_change_handles_missing_comments(self):
        change = GitHubEventHandlerNoEdits.redact_change(dict(comments=None, files=[]))
        self.assertEqual(change['comments'], '')
        self.assertEqual(change['files'], [])


class TestMergeQueueLabels(unittest.TestCase):
    FILES = TestRedactChange.FILES

    def labeled(self, label, base_ref, number):
        payload = TestRedactChange.payload(self, 'WebKit/WebKit', number=number)
        payload['action'] = 'labeled'
        payload['pull_request']['labels'] = [dict(name=label)]
        payload['pull_request']['base']['ref'] = base_ref
        with patch('twisted.internet.task.deferLater', lambda *args, **kwargs: defer.succeed(None)):
            change, _ = TestRedactChange.handle(self, payload)
        return change['properties']['event']

    def test_merge_queue_label(self):
        self.assertEqual(self.labeled('merge-queue', 'main', 1240), 'merge_queue')

    def test_merge_queue_label_on_feature_branch(self):
        self.assertEqual(self.labeled('merge-queue', 'swift-adoption-experiments', 1250), 'unsafe_merge_queue')
        self.assertEqual(self.labeled('merge-queue', 'feature/example', 1260), 'unsafe_merge_queue')

    def test_unsafe_merge_queue_label(self):
        self.assertEqual(self.labeled('unsafe-merge-queue', 'main', 1270), 'unsafe_merge_queue')
        self.assertEqual(self.labeled('unsafe-merge-queue', 'swift-adoption-experiments', 1280), 'unsafe_merge_queue')


class TestRefNameValidation(unittest.TestCase):
    def handle(self, head_ref='eng/fix-bug', base_ref='main', action='opened', label=None):
        payload = TestRedactChange.payload(self, 'WebKit/WebKit', number=1290)
        payload['action'] = action
        payload['pull_request']['head']['ref'] = head_ref
        payload['pull_request']['base']['ref'] = base_ref
        if label:
            payload['pull_request']['labels'] = [dict(name=label)]
        handler = GitHubEventHandlerNoEdits(None, False)
        results = []
        with patch('buildbot.www.hooks.github.GitHubEventHandler.handle_pull_request') as parent:
            handler.handle_pull_request(payload, 'pull_request').addBoth(results.append)
        self.assertEqual(results, [([], 'git')])
        return parent

    def test_disallowed_head_refs(self):
        for ref in ('a$(id)b', 'a;id', 'x`id`', 'a|sh', 'a&&id', 'a${IFS}b', "a'b", 'a"b', 'a>out', '-a', '.a', '', None):
            self.assertFalse(self.handle(head_ref=ref).called, ref)

    def test_disallowed_base_ref(self):
        self.assertFalse(self.handle(base_ref='main;id').called)

    def test_disallowed_ref_on_merge_queue(self):
        self.assertFalse(self.handle(head_ref='a$(id)b', action='labeled', label='merge-queue').called)

    def test_allowed_refs(self):
        for ref in ('eng/fix-bug', 'eng/336287-keyboard-lock-mode-never-cleared', 'safari-7622.1.2-branch', 'feature/Example_1.2'):
            self.assertTrue(GitHubEventHandlerNoEdits.VALID_REFS_RE.match(ref), ref)


def hunk(*lines, start=10):
    return '\n'.join([f'@@ -{start},6 +{start},6 @@ void function()'] + list(lines))


class TestCommentOnlyChange(unittest.TestCase):
    CODE = hunk(' int a = 1;', '-int b = 2;', '+int b = 3;', ' int c = 4;')

    def assertCommentOnly(self, path, before, after):
        self.assertTrue(CommentOnlyChange.matches(path, before, after))

    def assertNotCommentOnly(self, path, before, after):
        self.assertFalse(CommentOnlyChange.matches(path, before, after))

    def test_added_comment(self):
        self.assertCommentOnly('Source/WebCore/dom/Node.cpp', self.CODE, hunk(' int a = 1;', '-int b = 2;', '+// b must be odd.', '+int b = 3;', ' int c = 4;'))

    def test_comment_changed_outside_the_other_hunks(self):
        comment = hunk(' void f()', ' {', '-    // Old explanation.', '+    // New explanation,', '+    // over two lines.', ' }', start=40)
        self.assertCommentOnly('Source/WebCore/dom/Node.cpp', self.CODE, f'{self.CODE}\n{comment}')

    def test_removed_comment(self):
        self.assertCommentOnly('Source/WebKit/UIProcess/WebPageProxy.mm', hunk(' a();', '-// Stale.', ' b();'), hunk(' a();', ' b();'))

    def test_comment_in_new_file(self):
        before = '@@ -0,0 +1,2 @@\n+#include "config.h"\n+int x;'
        after = '@@ -0,0 +1,3 @@\n+#include "config.h"\n+// The answer.\n+int x;'
        self.assertCommentOnly('Source/WTF/wtf/New.cpp', before, after)

    def test_code_change(self):
        self.assertNotCommentOnly('Source/WebCore/dom/Node.cpp', self.CODE, hunk(' int a = 1;', '-int b = 2;', '+int b = 5;', ' int c = 4;'))

    def test_moved_code(self):
        self.assertNotCommentOnly('Source/WebCore/dom/Node.cpp', self.CODE, hunk(' int a = 1;', '-int b = 2;', '+int b = 3;', ' int c = 4;', start=40))

    def test_trailing_comment(self):
        self.assertNotCommentOnly('Source/WebCore/dom/Node.cpp', self.CODE, hunk(' int a = 1;', '-int b = 2;', '+int b = 3; // Odd.', ' int c = 4;'))

    def test_block_comment(self):
        self.assertNotCommentOnly('Source/WebCore/dom/Node.cpp', self.CODE, hunk(' int a = 1;', '-int b = 2;', '+/* b must be odd. */', '+int b = 3;', ' int c = 4;'))
        self.assertNotCommentOnly('Source/WebCore/dom/Node.cpp', self.CODE, hunk(' /*', '-int b = 2;', '+// int b = 3;', '+int b = 3;', ' */'))

    def test_line_continuation(self):
        self.assertNotCommentOnly('Source/WebCore/dom/Node.cpp', self.CODE, hunk(' int a = 1;', '-int b = 2;', '+// b must be odd \\', '+int b = 3;', ' int c = 4;'))
        self.assertNotCommentOnly('Source/WebCore/dom/Node.h', hunk(' #define FOO(x) \\', ' x', ' int c;'), hunk(' #define FOO(x) \\', '+// x', ' x', ' int c;'))

    def test_raw_string(self):
        self.assertNotCommentOnly('Source/WebKit/UIProcess/Foo.mm', hunk(' auto html = R"(', ' <script>', ' )";'), hunk(' auto html = R"(', '+// not a comment', ' <script>', ' )";'))

    def test_doc_comment(self):
        self.assertNotCommentOnly('Source/WebCore/dom/Node.h', self.CODE, hunk(' int a = 1;', '-int b = 2;', '+/// \\param b An odd number.', '+int b = 3;', ' int c = 4;'))

    def test_comments_read_by_tools(self):
        for comment in ['// NOLINT', '// @no-uncounted', '// webkit-test-runner [ SiteIsolationEnabled=true ]', '// swift-tools-version:5.9']:
            self.assertNotCommentOnly('Source/WebCore/dom/Node.cpp', self.CODE, hunk(' int a = 1;', '-int b = 2;', f'+{comment}', '+int b = 3;', ' int c = 4;'))

    def test_missing_newline_at_end_of_file(self):
        self.assertNotCommentOnly('Source/WebCore/dom/Node.cpp', self.CODE, f'{self.CODE}\n\\ No newline at end of file')

    def test_python(self):
        before = hunk(' def f():', '-    return 1', '+    return 2', '')
        self.assertCommentOnly('Tools/Scripts/webkitpy/common/foo.py', before, hunk(' def f():', '-    return 1', '+    # Two is better.', '+    return 2', ''))
        self.assertNotCommentOnly('Tools/Scripts/webkitpy/common/foo.py', before, hunk(' def f():', '-    return 1', '+    """', '+    # Not a comment.', '+    """', '+    return 2', ''))
        self.assertNotCommentOnly('Tools/Scripts/webkitpy/common/foo.py', hunk(' import os'), hunk('+# -*- coding: latin-1 -*-', ' import os'))
        self.assertNotCommentOnly('Tools/Scripts/webkitpy/common/foo.py', hunk(' import os'), hunk('+#!/usr/bin/env python3', ' import os'))

    def test_preprocessor_directives(self):
        for comment in ['#include "config.h"', '# define FOO 1', '#if ENABLE(FOO)', '#endif']:
            self.assertNotCommentOnly('Source/WebCore/bindings/scripts/CodeGeneratorJS.pm', hunk(' push(@code, "x");'), hunk(f'+{comment}', ' push(@code, "x");'))

    def test_heredoc(self):
        self.assertCommentOnly('Tools/Scripts/foo.sh', hunk(' echo hi'), hunk('+# Say hello.', ' echo hi'))
        self.assertNotCommentOnly('Tools/Scripts/foo.sh', hunk(' cat <<EOF', ' x', ' EOF'), hunk(' cat <<EOF', '+# x', ' x', ' EOF'))

    def test_cmake(self):
        self.assertCommentOnly('Source/WebCore/CMakeLists.txt', hunk(' set(A 1)'), hunk('+# Explain A.', ' set(A 1)'))
        self.assertNotCommentOnly('Source/cmake/OptionsMac.cmake', hunk(' set(A 1)'), hunk('+#[[ Explain A.', ' set(A 1)'))

    def test_yaml(self):
        self.assertCommentOnly('Source/WTF/Scripts/Preferences/UnifiedWebPreferences.yaml', hunk(' Foo:', '   type: bool'), hunk('+# Explain Foo.', ' Foo:', '   type: bool'))
        self.assertNotCommentOnly('.github/workflows/build.yml', hunk(' run: |', '   make'), hunk(' run: |', '+  # make it', '   make'))

    def test_swift(self):
        self.assertCommentOnly('Source/WebKit/UIProcess/Foo.swift', hunk(' let a = 1'), hunk('+// Explain a.', ' let a = 1'))
        self.assertNotCommentOnly('Source/WebKit/UIProcess/Foo.swift', hunk(' let a = """', ' x'), hunk(' let a = """', '+// x', ' x'))

    def test_excluded_paths(self):
        added = hunk('+# Explain.', ' x = 1')
        self.assertNotCommentOnly('LayoutTests/http/tests/resources/foo.py', hunk(' x = 1'), added)
        self.assertNotCommentOnly('JSTests/stress/foo.js', hunk(' x = 1'), hunk('+//@ skip', ' x = 1'))
        self.assertNotCommentOnly('LayoutTests/fast/foo.html', hunk(' <p>'), hunk('+<!-- webkit-test-runner [ IsolatedTree=true ] -->', ' <p>'))
        self.assertNotCommentOnly('Source/WebCore/bindings/scripts/test/JS/JSTestObj.cpp', hunk(' int x;'), hunk('+// Explain.', ' int x;'))
        self.assertNotCommentOnly('Tools/TestWebKitAPI/Tests/WebKit/Foo.mm', hunk(' int x;'), hunk('+// Explain.', ' int x;'))
        self.assertNotCommentOnly('Tools/Scripts/Expected/foo.py', hunk(' x = 1'), added)
        self.assertNotCommentOnly('Source/WebCore/dom/Node.idl', hunk(' x;'), hunk('+// Explain.', ' x;'))

    def test_missing_patch(self):
        self.assertNotCommentOnly('Source/WebCore/dom/Node.cpp', self.CODE, None)

    def test_file_modes(self):
        diff = 'diff --git a/Tools/foo.sh b/Tools/foo.sh\nindex 1111111..{} 100755\n--- a/Tools/foo.sh\n+++ b/Tools/foo.sh\n@@ -1 +1 @@\n-a\n+b\n'
        mode_change = 'diff --git a/Tools/foo.sh b/Tools/foo.sh\nold mode 100755\nnew mode 100644\nindex 1111111..3333333\n--- a/Tools/foo.sh\n+++ b/Tools/foo.sh\n@@ -1 +1 @@\n-a\n+b\n'
        self.assertEqual(CommentOnlyChange.file_modes(diff.format('2222222')), CommentOnlyChange.file_modes(diff.format('3333333')))
        self.assertNotEqual(CommentOnlyChange.file_modes(diff.format('2222222')), CommentOnlyChange.file_modes(mode_change))

    def assertContentCommentOnly(self, path, before, after):
        self.assertTrue(CommentOnlyChange.matches_content(path, before, after))

    def assertContentNotCommentOnly(self, path, before, after):
        self.assertFalse(CommentOnlyChange.matches_content(path, before, after))

    def test_content_python_multiline_string(self):
        path = 'Tools/CISupport/ews-build/foo_unittest.py'
        before = 'EXPECTED = """\nline 1\nline 2\nline 3\nline 4\n# old expected line\nline 6\n"""\n'
        after = 'EXPECTED = """\nline 1\nline 2\nline 3\nline 4\n# new expected line\nline 6\n"""\n'
        self.assertContentNotCommentOnly(path, before, after)

        before_single = "EXPECTED = '''\nline 1\nline 2\n# old\n'''\n"
        after_single = "EXPECTED = '''\nline 1\nline 2\n# new\n'''\n"
        self.assertContentNotCommentOnly(path, before_single, after_single)

        before_fstring = 'EXPECTED = f"""\nline 1\n# old {1}\n"""\n'
        after_fstring = 'EXPECTED = f"""\nline 1\n# new {1}\n"""\n'
        self.assertContentNotCommentOnly(path, before_fstring, after_fstring)

        # Real comments outside triple-quoted strings still count as comment-only, even with a shebang at the top.
        real_before = '#!/usr/bin/env python3\nDOC = """\n# inside string\n"""\ndef f():\n    return 1\n'
        real_after = '#!/usr/bin/env python3\nDOC = """\n# inside string\n"""\ndef f():\n    # Explain return value.\n    return 1\n'
        self.assertContentCommentOnly(path, real_before, real_after)

        # Editing the shebang or adding a comment after a backslash continuation is not comment-only.
        self.assertContentNotCommentOnly(path, real_before, real_before.replace('python3', 'python'))
        self.assertContentNotCommentOnly(path, 'x = 1 + \\\n2\n', 'x = 1 + \\\n# comment\n2\n')
        self.assertContentNotCommentOnly(path, 'x = 1\n', 'x = 1  # trailing\n')

    def test_content_c_family_multiline_constructs(self):
        path = 'Source/WebKit/UIProcess/Foo.mm'
        raw_before = 'auto html = R"HTML(\n<html>\n<body>\n<script>\n// old line\n</script>\n</body>\n</html>\n)HTML";\n'
        raw_after = 'auto html = R"HTML(\n<html>\n<body>\n<script>\n// new line\n</script>\n</body>\n</html>\n)HTML";\n'
        self.assertContentNotCommentOnly(path, raw_before, raw_after)

        block_before = '/*\n * Header\n * Line 2\n // old\n */\nint x = 1;\n'
        block_after = '/*\n * Header\n * Line 2\n // new\n */\nint x = 1;\n'
        self.assertContentNotCommentOnly(path, block_before, block_after)

        macro_before = '#define FOO(x) \\\n    bar(x)\n'
        macro_after = '#define FOO(x) \\\n    // not standalone\n    bar(x)\n'
        self.assertContentNotCommentOnly(path, macro_before, macro_after)

        spliced_before = '// line one \\\nint x = 1;\n'
        spliced_after = '// line one \\\n// line two\nint x = 1;\n'
        self.assertContentNotCommentOnly(path, spliced_before, spliced_after)

        # Real comments after closed raw strings, block comments and digit separators still match.
        real_before = '/* license */\nauto s = R"(// inside)";\nint n = 1\'000\'000;\nint x = 1;\n'
        real_after = '/* license */\nauto s = R"(// inside)";\nint n = 1\'000\'000;\n// Explain x.\nint x = 1;\n'
        self.assertContentCommentOnly(path, real_before, real_after)

        # TestWebKitAPI/Tests is excluded case-insensitively.
        self.assertContentNotCommentOnly('Tools/TestWebKitAPI/Tests/WebKit/Foo.mm', 'int x = 1;\n', '// Explain.\nint x = 1;\n')
        # Adding or removing a trailing newline at EOF is not comment-only.
        self.assertContentNotCommentOnly(path, 'int x = 1;\n', 'int x = 1;\n// no eof newline')

    def test_content_swift_multiline_constructs(self):
        path = 'Source/WebKit/UIProcess/Foo.swift'
        str_before = 'let s = """\nline 1\nline 2\n// old\n"""\n'
        str_after = 'let s = """\nline 1\nline 2\n// new\n"""\n'
        self.assertContentNotCommentOnly(path, str_before, str_after)

        raw_before = 'let s = #"""\nline 1\n// old\n"""#\n'
        raw_after = 'let s = #"""\nline 1\n// new\n"""#\n'
        self.assertContentNotCommentOnly(path, raw_before, raw_after)

        nested_before = '/* outer /* inner */\n// old\n*/\nlet x = 1\n'
        nested_after = '/* outer /* inner */\n// new\n*/\nlet x = 1\n'
        self.assertContentNotCommentOnly(path, nested_before, nested_after)

        regex_before = 'let r = #/\nfoo\n// old\n/#\n'
        regex_after = 'let r = #/\nfoo\n// new\n/#\n'
        self.assertContentNotCommentOnly(path, regex_before, regex_after)

        real_before = 'import Foundation\nlet x = 1\n'
        real_after = 'import Foundation\n// Explain x.\nlet x = 1\n'
        self.assertContentCommentOnly(path, real_before, real_after)

    def test_content_shell_heredoc_and_strings(self):
        path = 'Tools/Scripts/foo.sh'
        heredoc_before = 'cat <<\'EOF\'\nline 1\nline 2\n# old\nEOF\necho done\n'
        heredoc_after = 'cat <<\'EOF\'\nline 1\nline 2\n# new\nEOF\necho done\n'
        self.assertContentNotCommentOnly(path, heredoc_before, heredoc_after)

        tab_heredoc_before = 'cat <<-EOF\n\t# old\n\tEOF\n'
        tab_heredoc_after = 'cat <<-EOF\n\t# new\n\tEOF\n'
        self.assertContentNotCommentOnly(path, tab_heredoc_before, tab_heredoc_after)

        quote_before = 'msg="\nline 1\n# old\n"\n'
        quote_after = 'msg="\nline 1\n# new\n"\n'
        self.assertContentNotCommentOnly(path, quote_before, quote_after)

        subst_before = 'x="$(\n  echo "hi"\n  # old\n)"\n'
        subst_after = 'x="$(\n  echo "hi"\n  # new\n)"\n'
        self.assertContentNotCommentOnly(path, subst_before, subst_after)

        real_before = '#!/bin/sh\necho "hi"\necho bye\n'
        real_after = '#!/bin/sh\necho "hi"\n# Explain.\necho bye\n'
        self.assertContentCommentOnly(path, real_before, real_after)

    def test_content_perl_and_ruby_multiline_constructs(self):
        perl = 'Source/WebCore/bindings/scripts/CodeGeneratorJS.pm'
        self.assertContentNotCommentOnly(perl, 'my $s = <<END;\nline 1\n# old\nEND\n', 'my $s = <<END;\nline 1\n# new\nEND\n')
        self.assertContentNotCommentOnly(perl, '=pod\n# old\n=cut\nmy $x = 1;\n', '=pod\n# new\n=cut\nmy $x = 1;\n')
        self.assertContentNotCommentOnly(perl, 'my $x = 1;\n__DATA__\n# old\n', 'my $x = 1;\n__DATA__\n# new\n')
        self.assertContentNotCommentOnly(perl, 'my $s = qq(\n# old\n);\n', 'my $s = qq(\n# new\n);\n')
        self.assertContentNotCommentOnly(perl, 'if (/\n# old\n/) {}\n', 'if (/\n# new\n/) {}\n')
        self.assertContentCommentOnly(perl, 'my $x = 1;\nmy $y = 2;\n', 'my $x = 1;\n# Explain y.\nmy $y = 2;\n')

        ruby = 'Source/JavaScriptCore/offlineasm/foo.rb'
        self.assertContentNotCommentOnly(ruby, 's = <<~EOF\n  # old\nEOF\n', 's = <<~EOF\n  # new\nEOF\n')
        self.assertContentNotCommentOnly(ruby, '=begin\n# old\n=end\nx = 1\n', '=begin\n# new\n=end\nx = 1\n')
        self.assertContentNotCommentOnly(ruby, 'x = 1\n__END__\n# old\n', 'x = 1\n__END__\n# new\n')
        self.assertContentNotCommentOnly(ruby, 's = %Q{\n# old\n}\n', 's = %Q{\n# new\n}\n')
        self.assertContentCommentOnly(ruby, 'x = 1\ny = 2\n', 'x = 1\n# Explain y.\ny = 2\n')

    def test_content_cmake_multiline_constructs(self):
        path = 'Source/WebCore/CMakeLists.txt'
        self.assertContentNotCommentOnly(path, 'set(X [[\nline 1\n# old\n]])\n', 'set(X [[\nline 1\n# new\n]])\n')
        self.assertContentNotCommentOnly(path, '#[=[\nline 1\n# old\n]=]\nset(A 1)\n', '#[=[\nline 1\n# new\n]=]\nset(A 1)\n')
        self.assertContentNotCommentOnly(path, 'set(X "line 1\n# old\n")\n', 'set(X "line 1\n# new\n")\n')
        self.assertContentCommentOnly(path, 'set(X "ok")\nset(A 1)\n', 'set(X "ok")\n# Explain A.\nset(A 1)\n')

    def test_content_yaml_multiline_constructs(self):
        workflow = '.github/workflows/build.yml'
        block_before = 'steps:\n  - run: |\n      echo 1\n      echo 2\n      # old\n      make\n'
        block_after = 'steps:\n  - run: |\n      echo 1\n      echo 2\n      # new\n      make\n'
        self.assertContentNotCommentOnly(workflow, block_before, block_after)

        quoted_before = 'msg: "line 1\n  # old\n  line 3"\n'
        quoted_after = 'msg: "line 1\n  # new\n  line 3"\n'
        self.assertContentNotCommentOnly(workflow, quoted_before, quoted_after)

        real_before = 'Foo:\n  description: Don\'t break this\n  type: bool\n'
        real_after = 'Foo:\n  description: Don\'t break this\n  # Explain type.\n  type: bool\n'
        self.assertContentCommentOnly('Source/WTF/Scripts/Preferences/UnifiedWebPreferences.yaml', real_before, real_after)


class TestEquivalentChange(unittest.TestCase):
    BASE = 'ba5e' * 10
    MERGE_BASE = '3e76' * 10
    BEFORE = 'befe' * 10
    HEAD = 'a17e' * 10
    BLOB_BEFORE = '1111' * 10
    BLOB_AFTER = '2222' * 10
    BLOB_OTHER = '3333' * 10
    API = 'https://api.github.com/repos/WebKit/WebKit'
    JSON = 'application/vnd.github.v3+json'
    DIFF = 'application/vnd.github.v3.diff'
    RAW = 'application/vnd.github.v3.raw'
    PATH = 'Source/WebCore/dom/Node.cpp'
    CODE = hunk(' int a = 1;', '-int b = 2;', '+int b = 3;', ' int c = 4;')
    COMMENTED = hunk(' int a = 1;', '-int b = 2;', '+// b must be odd.', '+int b = 3;', ' int c = 4;')
    BEFORE_CONTENT = 'int a = 1;\nint b = 3;\nint c = 4;\n'
    AFTER_CONTENT = 'int a = 1;\n// b must be odd.\nint b = 3;\nint c = 4;\n'

    def setUp(self):
        self.logs = []
        self.calls = []
        self.responses = {}
        for patcher in (
            patch.dict(GitHubEventHandlerNoEdits.DUPE_DETECTOR, clear=True),
            patch.object(GitHub, 'credentials', lambda user=None: ('ews', 'token')),
            patch.object(log, 'msg', lambda message, *args, **kwargs: self.logs.append(message)),
            patch.object(TwistedAdditions, 'request', side_effect=self.request),
        ):
            patcher.start()
            self.addCleanup(patcher.stop)

    def request(self, url=None, type=b'GET', headers=None, **kwargs):
        accept = (headers or {}).get('Accept', [''])[0]
        self.calls.append((type, url, accept))
        response = self.responses.get((type, url, accept), 404)
        if isinstance(response, int):
            return defer.succeed(TwistedAdditions.Response(status_code=response))
        if isinstance(response, bytes):
            return defer.succeed(TwistedAdditions.Response(status_code=200, content=response))
        content = response if isinstance(response, str) else json.dumps(response)
        return defer.succeed(TwistedAdditions.Response(status_code=200, content=content.encode('utf-8')))

    def compare_url(self, head):
        return f'{self.API}/compare/{self.BASE}...{head}'

    def blob_url(self, sha):
        return f'{self.API}/git/blobs/{sha}'

    def blob(self, sha, content):
        self.responses[(b'GET', self.blob_url(sha), self.RAW)] = content

    def compare(self, head, tree, files=None, merge_base=MERGE_BASE, commits=None, diff=None):
        self.responses[(b'GET', self.compare_url(head), self.JSON)] = dict(
            merge_base_commit=dict(sha=merge_base),
            commits=(commits or []) + [dict(sha=head, commit=dict(tree=dict(sha=tree)))],
            files=files if files is not None else [self.file(self.BLOB_BEFORE)],
        )
        if diff is not None:
            self.responses[(b'GET', self.compare_url(head), self.DIFF)] = diff

    def file(self, sha, hunks=None, filename=None, status='modified'):
        return dict(filename=filename or self.PATH, status=status, sha=sha, patch=hunks or self.CODE)

    def diff(self, sha, mode='100644'):
        return f'diff --git a/{self.PATH} b/{self.PATH}\nindex 0000aaa..{sha[:7]} {mode}\n--- a/{self.PATH}\n+++ b/{self.PATH}\n'

    def comment_only(self, after_diff=None, before_content=None, after_content=None):
        self.compare(self.BEFORE, 'tree-1', files=[self.file(self.BLOB_BEFORE)], diff=self.diff(self.BLOB_BEFORE))
        self.compare(self.HEAD, 'tree-2', files=[self.file(self.BLOB_AFTER, hunks=self.COMMENTED)], diff=after_diff or self.diff(self.BLOB_AFTER))
        self.blob(self.BLOB_BEFORE, self.BEFORE_CONTENT if before_content is None else before_content)
        self.blob(self.BLOB_AFTER, self.AFTER_CONTENT if after_content is None else after_content)

    def payload(self, action='synchronize', labels=(), label=None, before=BEFORE, repository='WebKit/WebKit'):
        payload = dict(
            number=1230,
            action=action,
            sender=dict(login='contributor'),
            repository=dict(full_name=repository, html_url=f'https://github.com/{repository}'),
            pull_request=dict(
                state='open',
                labels=[dict(name=name) for name in labels],
                commits=1,
                title='Fix a bug in Node',
                body='https://bugs.webkit.org/show_bug.cgi?id=1234',
                created_at='2026-01-01T00:00:00Z',
                head=dict(sha=self.HEAD, ref='eng/fix-bug', repo=dict(full_name=repository)),
                base=dict(sha=self.BASE, ref='main', repo=dict(full_name=repository)),
                _links=dict(html=dict(href=f'https://github.com/{repository}/pull/1230')),
            ),
        )
        if before:
            payload['before'] = before
        if label:
            payload['label'] = dict(name=label)
        return payload

    def handle(self, payload):
        handler = GitHubEventHandlerNoEdits(None, False)
        results = []
        errors = []
        with patch.object(handler, '_get_pr_files', return_value=defer.succeed([f'+++ {self.PATH}'])), \
                patch.object(handler, '_get_commit_messages', return_value=defer.succeed(['Fix a bug in Node'])), \
                patch.object(handler, 'classifiy', return_value=defer.succeed('Unclassified')):
            handler.handle_pull_request(payload, 'pull_request').addCallbacks(results.append, errors.append)
        self.assertEqual(errors, [])
        self.assertEqual(len(results), 1)
        return results[0][0]

    def properties(self, payload):
        changes = self.handle(payload)
        self.assertEqual(len(changes), 1)
        return changes[0]['properties']

    def compare_calls(self, *heads, diff=False):
        return [(b'GET', self.compare_url(head), self.DIFF if diff else self.JSON) for head in heads]

    def blob_calls(self, *shas):
        return [(b'GET', self.blob_url(sha), self.RAW) for sha in shas]

    def assertNotEquivalent(self, payload=None):
        properties = self.properties(payload or self.payload())
        self.assertNotIn('equivalent_sha', properties)
        self.assertNotIn('equivalent_change_kind', properties)

    def test_commit_message_change(self):
        self.compare(self.BEFORE, 'tree')
        self.compare(self.HEAD, 'tree')
        properties = self.properties(self.payload())
        self.assertEqual(properties['equivalent_sha'], self.BEFORE)
        self.assertEqual(properties['equivalent_change_kind'], CheckEquivalentBuild.MESSAGE_ONLY)
        self.assertEqual(self.calls, self.compare_calls(self.BEFORE, self.HEAD))

    def test_squash_with_the_same_tree(self):
        self.compare(self.BEFORE, 'tree', commits=[dict(sha='c0' * 20, commit=dict(tree=dict(sha='partial-tree')))])
        self.compare(self.HEAD, 'tree')
        self.assertEqual(self.properties(self.payload())['equivalent_change_kind'], CheckEquivalentBuild.MESSAGE_ONLY)

    def test_rebase(self):
        self.compare(self.BEFORE, 'tree', merge_base='01d' + '0' * 37)
        self.compare(self.HEAD, 'tree')
        self.assertNotEquivalent()

    def test_comment_change(self):
        self.comment_only()
        properties = self.properties(self.payload())
        self.assertEqual(properties['equivalent_sha'], self.BEFORE)
        self.assertEqual(properties['equivalent_change_kind'], CheckEquivalentBuild.COMMENT_ONLY)
        self.assertEqual(
            self.calls,
            self.compare_calls(self.BEFORE, self.HEAD) + self.compare_calls(self.BEFORE, self.HEAD, diff=True) + self.blob_calls(self.BLOB_BEFORE, self.BLOB_AFTER),
        )

    def test_python_comment_change(self):
        self.PATH = 'Tools/Scripts/webkitpy/common/foo.py'
        before = hunk(' def f():', '-    return 1', '+    return 2')
        after = hunk(' def f():', '-    return 1', '+    # Two is better.', '+    return 2')
        self.compare(self.BEFORE, 'tree-1', files=[self.file(self.BLOB_BEFORE, hunks=before)], diff=self.diff(self.BLOB_BEFORE))
        self.compare(self.HEAD, 'tree-2', files=[self.file(self.BLOB_AFTER, hunks=after)], diff=self.diff(self.BLOB_AFTER))
        self.blob(self.BLOB_BEFORE, 'def f():\n    return 2\n')
        self.blob(self.BLOB_AFTER, 'def f():\n    # Two is better.\n    return 2\n')
        self.assertEqual(self.properties(self.payload())['equivalent_change_kind'], CheckEquivalentBuild.COMMENT_ONLY)

    def test_python_comment_inside_earlier_multiline_string(self):
        self.PATH = 'Tools/CISupport/ews-build/steps_unittest.py'
        before = hunk(' line 10', '-line 11', '+line 12', ' line 13')
        after = hunk(' line 10', '-line 11', '+# expected output', '+line 12', ' line 13')
        self.compare(self.BEFORE, 'tree-1', files=[self.file(self.BLOB_BEFORE, hunks=before)], diff=self.diff(self.BLOB_BEFORE))
        self.compare(self.HEAD, 'tree-2', files=[self.file(self.BLOB_AFTER, hunks=after)], diff=self.diff(self.BLOB_AFTER))
        self.blob(self.BLOB_BEFORE, 'EXPECTED = """\n' + '\n'.join(f'line {i}' for i in range(1, 11)) + '\nline 12\nline 13\n"""\n')
        self.blob(self.BLOB_AFTER, 'EXPECTED = """\n' + '\n'.join(f'line {i}' for i in range(1, 11)) + '\n# expected output\nline 12\nline 13\n"""\n')
        self.assertNotEquivalent()

    def test_cpp_comment_inside_earlier_raw_string(self):
        self.comment_only(
            before_content='auto s = R"(\nline 1\nline 2\nline 3\nline 4\nint a = 1;\nint b = 3;\nint c = 4;\n)";\n',
            after_content='auto s = R"(\nline 1\nline 2\nline 3\nline 4\nint a = 1;\n// b must be odd.\nint b = 3;\nint c = 4;\n)";\n',
        )
        self.assertNotEquivalent()

    def test_code_change(self):
        self.compare(self.BEFORE, 'tree-1', files=[self.file(self.BLOB_BEFORE)])
        self.compare(self.HEAD, 'tree-2', files=[self.file(self.BLOB_AFTER, hunks=hunk(' int a = 1;', '-int b = 2;', '+int b = 5;', ' int c = 4;'))])
        self.assertNotEquivalent()
        self.assertEqual(self.calls, self.compare_calls(self.BEFORE, self.HEAD))

    def test_block_comment_change(self):
        self.compare(self.BEFORE, 'tree-1', files=[self.file(self.BLOB_BEFORE)], diff=self.diff(self.BLOB_BEFORE))
        self.compare(self.HEAD, 'tree-2', files=[self.file(self.BLOB_AFTER, hunks=hunk(' int a = 1;', '-int b = 2;', '+/* b must be odd. */', '+int b = 3;', ' int c = 4;'))], diff=self.diff(self.BLOB_AFTER))
        self.assertNotEquivalent()

    def test_comment_change_with_a_mode_change(self):
        self.comment_only(after_diff=self.diff(self.BLOB_AFTER, mode='100755'))
        self.assertNotEquivalent()

    def test_mode_change_alone(self):
        self.compare(self.BEFORE, 'tree-1', files=[self.file(self.BLOB_BEFORE)])
        self.compare(self.HEAD, 'tree-2', files=[self.file(self.BLOB_BEFORE)])
        self.assertNotEquivalent()

    def test_file_list_change(self):
        self.compare(self.BEFORE, 'tree-1', files=[self.file(self.BLOB_BEFORE)])
        self.compare(self.HEAD, 'tree-2', files=[self.file(self.BLOB_AFTER, hunks=self.COMMENTED), self.file(self.BLOB_OTHER, filename='Source/WebCore/dom/Node.h', status='added')])
        self.assertNotEquivalent()

    def test_too_many_files(self):
        files = [self.file(f'{index:040x}', filename=f'Source/WebCore/dom/File{index}.cpp') for index in range(300)]
        self.compare(self.BEFORE, 'tree-1', files=files)
        self.compare(self.HEAD, 'tree-2', files=files[:-1] + [self.file(self.BLOB_AFTER, hunks=self.COMMENTED, filename=files[-1]['filename'])])
        self.assertNotEquivalent()

    def test_too_many_changed_files_for_comment_check(self):
        count = GitHubEventHandlerNoEdits.COMMENT_ONLY_FILES_LIMIT + 1
        before_files = [self.file(f'{index:040x}', filename=f'Source/WebCore/dom/File{index}.cpp') for index in range(count)]
        after_files = [self.file(f'{index + 1000:040x}', hunks=self.COMMENTED, filename=f'Source/WebCore/dom/File{index}.cpp') for index in range(count)]
        self.compare(self.BEFORE, 'tree-1', files=before_files)
        self.compare(self.HEAD, 'tree-2', files=after_files)
        self.assertNotEquivalent()
        self.assertEqual(self.calls, self.compare_calls(self.BEFORE, self.HEAD))

    def test_failed_comparison(self):
        self.compare(self.BEFORE, 'tree')
        self.assertNotEquivalent()
        self.assertTrue(any(message.startswith(f'Failed comparing {self.BASE} with {self.HEAD}: response code 404') for message in self.logs))

    def test_failed_diff(self):
        self.comment_only()
        del self.responses[(b'GET', self.compare_url(self.HEAD), self.DIFF)]
        self.assertNotEquivalent()

    def test_failed_blob(self):
        self.comment_only()
        del self.responses[(b'GET', self.blob_url(self.BLOB_AFTER), self.RAW)]
        self.assertNotEquivalent()

    def test_oversized_blob(self):
        self.comment_only(after_content='a' * (GitHubEventHandlerNoEdits.MAX_BLOB_SIZE + 1))
        self.assertNotEquivalent()

    def test_non_utf8_blob(self):
        self.comment_only(after_content=b'\xff\xfe')
        self.assertNotEquivalent()

    def test_comparison_of_another_head(self):
        self.compare(self.BEFORE, 'tree')
        self.compare(self.HEAD, 'tree')
        self.responses[(b'GET', self.compare_url(self.HEAD), self.JSON)]['commits'][-1]['sha'] = 'c0' * 20
        self.assertNotEquivalent()

    def test_not_compared(self):
        self.compare(self.BEFORE, 'tree')
        self.compare(self.HEAD, 'tree')
        for payload in [
            self.payload(action='opened', before=None),
            self.payload(before=None),
            self.payload(before=self.HEAD),
            self.payload(before='not-a-sha'),
            self.payload(labels=[GitHub.RERUN_EWS_LABEL]),
        ]:
            GitHubEventHandlerNoEdits.DUPE_DETECTOR.clear()
            self.assertNotEquivalent(payload)
        self.assertEqual(self.calls, [])

    def test_non_public_repository(self):
        self.handle(self.payload(repository='Example/Repository'))
        self.assertEqual(self.calls, [])

    def test_rerun_label(self):
        delete_url = f'{self.API}/issues/1230/labels/{GitHub.RERUN_EWS_LABEL}'
        self.responses[(b'DELETE', delete_url, self.JSON)] = 200
        self.compare(self.BEFORE, 'tree')
        self.compare(self.HEAD, 'tree')
        push_properties = self.properties(self.payload())
        self.assertEqual(push_properties['equivalent_change_kind'], CheckEquivalentBuild.MESSAGE_ONLY)
        self.assertNotIn('rerun_at', push_properties)

        # Labeling right after the push still runs, from scratch.
        self.calls = []
        properties = self.properties(self.payload(action='labeled', labels=[GitHub.RERUN_EWS_LABEL], label=GitHub.RERUN_EWS_LABEL))
        self.assertEqual(properties['event'], 'pull_request')
        self.assertNotIn('equivalent_sha', properties)
        self.assertIsInstance(properties['rerun_at'], int)
        self.assertGreater(properties['rerun_at'], 0)
        self.assertEqual(self.calls, [(b'DELETE', delete_url, self.JSON)])

        # GitHub sometimes sends the same event twice.
        self.assertEqual(self.handle(self.payload(action='labeled', labels=[GitHub.RERUN_EWS_LABEL], label=GitHub.RERUN_EWS_LABEL)), [])

    def test_rerun_label_on_pull_request_in_merge_queue(self):
        properties = self.properties(self.payload(action='labeled', labels=[GitHub.MERGE_QUEUE_LABEL, GitHub.RERUN_EWS_LABEL], label=GitHub.RERUN_EWS_LABEL))
        self.assertEqual(properties['event'], 'pull_request')

    def test_failure_to_remove_rerun_label(self):
        self.responses[(b'DELETE', f'{self.API}/issues/1230/labels/{GitHub.RERUN_EWS_LABEL}', self.JSON)] = 500
        self.assertEqual(self.properties(self.payload(action='labeled', labels=[GitHub.RERUN_EWS_LABEL], label=GitHub.RERUN_EWS_LABEL))['event'], 'pull_request')
        self.assertIn(f"Failed to remove '{GitHub.RERUN_EWS_LABEL}' label from PR #1230: response code 500", self.logs)

    def test_other_labels(self):
        self.assertEqual(self.handle(self.payload(action='labeled', labels=[GitHub.NO_FAILURE_LIMITS_LABEL], label=GitHub.NO_FAILURE_LIMITS_LABEL)), [])
        self.assertEqual(self.calls, [])
