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
            self.events.stepStarted(None, dict(step))
            self.events.stepFinished(None, dict(step))
        self.assertEqual(calls, [
            ('ews-build', 'started', False),
            ('ews-build', 'finished', True),
            ('ews-step', 'started', False),
            ('ews-step', 'finished', False),
        ])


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
        self.assertNotCommentOnly('Tools/TestWebKitAPI/Tests/WebKit/Foo.mm', hunk(' auto html = R"(', ' <script>', ' )";'), hunk(' auto html = R"(', '+// not a comment', ' <script>', ' )";'))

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
        self.assertNotCommentOnly('Source/WebCore/dom/Node.idl', hunk(' x;'), hunk('+// Explain.', ' x;'))

    def test_missing_patch(self):
        self.assertNotCommentOnly('Source/WebCore/dom/Node.cpp', self.CODE, None)

    def test_file_modes(self):
        diff = 'diff --git a/Tools/foo.sh b/Tools/foo.sh\nindex 1111111..{} 100755\n--- a/Tools/foo.sh\n+++ b/Tools/foo.sh\n@@ -1 +1 @@\n-a\n+b\n'
        mode_change = 'diff --git a/Tools/foo.sh b/Tools/foo.sh\nold mode 100755\nnew mode 100644\nindex 1111111..3333333\n--- a/Tools/foo.sh\n+++ b/Tools/foo.sh\n@@ -1 +1 @@\n-a\n+b\n'
        self.assertEqual(CommentOnlyChange.file_modes(diff.format('2222222')), CommentOnlyChange.file_modes(diff.format('3333333')))
        self.assertNotEqual(CommentOnlyChange.file_modes(diff.format('2222222')), CommentOnlyChange.file_modes(mode_change))


class TestEquivalentChange(unittest.TestCase):
    BASE = 'ba5e' * 10
    MERGE_BASE = '3e76' * 10
    BEFORE = 'befe' * 10
    HEAD = 'a17e' * 10
    API = 'https://api.github.com/repos/WebKit/WebKit'
    JSON = 'application/vnd.github.v3+json'
    DIFF = 'application/vnd.github.v3.diff'
    PATH = 'Source/WebCore/dom/Node.cpp'
    CODE = hunk(' int a = 1;', '-int b = 2;', '+int b = 3;', ' int c = 4;')
    COMMENTED = hunk(' int a = 1;', '-int b = 2;', '+// b must be odd.', '+int b = 3;', ' int c = 4;')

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
        response = self.responses.get((type, url, accept == self.DIFF), 404)
        if isinstance(response, int):
            return defer.succeed(TwistedAdditions.Response(status_code=response))
        content = response if isinstance(response, str) else json.dumps(response)
        return defer.succeed(TwistedAdditions.Response(status_code=200, content=content.encode('utf-8')))

    def compare_url(self, head):
        return f'{self.API}/compare/{self.BASE}...{head}'

    def compare(self, head, tree, files=None, merge_base=MERGE_BASE, commits=None, diff=None):
        self.responses[(b'GET', self.compare_url(head), False)] = dict(
            merge_base_commit=dict(sha=merge_base),
            commits=(commits or []) + [dict(sha=head, commit=dict(tree=dict(sha=tree)))],
            files=files if files is not None else [self.file('1111')],
        )
        if diff is not None:
            self.responses[(b'GET', self.compare_url(head), True)] = diff

    def file(self, sha, hunks=None, filename=None, status='modified'):
        return dict(filename=filename or self.PATH, status=status, sha=sha, patch=hunks or self.CODE)

    def diff(self, sha, mode='100644'):
        return f'diff --git a/{self.PATH} b/{self.PATH}\nindex 0000aaa..{sha} {mode}\n--- a/{self.PATH}\n+++ b/{self.PATH}\n'

    def comment_only(self, after_diff=None):
        self.compare(self.BEFORE, 'tree-1', files=[self.file('1111')], diff=self.diff('1111'))
        self.compare(self.HEAD, 'tree-2', files=[self.file('2222', hunks=self.COMMENTED)], diff=after_diff or self.diff('2222'))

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
        self.assertEqual(self.calls, self.compare_calls(self.BEFORE, self.HEAD) + self.compare_calls(self.BEFORE, self.HEAD, diff=True))

    def test_python_comment_change(self):
        self.PATH = 'Tools/Scripts/webkitpy/common/foo.py'
        before = hunk(' def f():', '-    return 1', '+    return 2')
        after = hunk(' def f():', '-    return 1', '+    # Two is better.', '+    return 2')
        self.compare(self.BEFORE, 'tree-1', files=[self.file('1111', hunks=before)], diff=self.diff('1111'))
        self.compare(self.HEAD, 'tree-2', files=[self.file('2222', hunks=after)], diff=self.diff('2222'))
        self.assertEqual(self.properties(self.payload())['equivalent_change_kind'], CheckEquivalentBuild.COMMENT_ONLY)

    def test_code_change(self):
        self.compare(self.BEFORE, 'tree-1', files=[self.file('1111')])
        self.compare(self.HEAD, 'tree-2', files=[self.file('2222', hunks=hunk(' int a = 1;', '-int b = 2;', '+int b = 5;', ' int c = 4;'))])
        self.assertNotEquivalent()
        self.assertEqual(self.calls, self.compare_calls(self.BEFORE, self.HEAD))

    def test_block_comment_change(self):
        self.compare(self.BEFORE, 'tree-1', files=[self.file('1111')], diff=self.diff('1111'))
        self.compare(self.HEAD, 'tree-2', files=[self.file('2222', hunks=hunk(' int a = 1;', '-int b = 2;', '+/* b must be odd. */', '+int b = 3;', ' int c = 4;'))], diff=self.diff('2222'))
        self.assertNotEquivalent()

    def test_comment_change_with_a_mode_change(self):
        self.comment_only(after_diff=self.diff('2222', mode='100755'))
        self.assertNotEquivalent()

    def test_mode_change_alone(self):
        self.compare(self.BEFORE, 'tree-1', files=[self.file('1111')])
        self.compare(self.HEAD, 'tree-2', files=[self.file('1111')])
        self.assertNotEquivalent()

    def test_file_list_change(self):
        self.compare(self.BEFORE, 'tree-1', files=[self.file('1111')])
        self.compare(self.HEAD, 'tree-2', files=[self.file('2222', hunks=self.COMMENTED), self.file('3333', filename='Source/WebCore/dom/Node.h', status='added')])
        self.assertNotEquivalent()

    def test_too_many_files(self):
        files = [self.file(f'{index:04}', filename=f'Source/WebCore/dom/File{index}.cpp') for index in range(300)]
        self.compare(self.BEFORE, 'tree-1', files=files)
        self.compare(self.HEAD, 'tree-2', files=files[:-1] + [self.file('2222', hunks=self.COMMENTED, filename=files[-1]['filename'])])
        self.assertNotEquivalent()

    def test_failed_comparison(self):
        self.compare(self.BEFORE, 'tree')
        self.assertNotEquivalent()
        self.assertTrue(any(message.startswith(f'Failed comparing {self.BASE} with {self.HEAD}: response code 404') for message in self.logs))

    def test_failed_diff(self):
        self.comment_only()
        del self.responses[(b'GET', self.compare_url(self.HEAD), True)]
        self.assertNotEquivalent()

    def test_comparison_of_another_head(self):
        self.compare(self.BEFORE, 'tree')
        self.compare(self.HEAD, 'tree')
        self.responses[(b'GET', self.compare_url(self.HEAD), False)]['commits'][-1]['sha'] = 'c0' * 20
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
        self.responses[(b'DELETE', delete_url, False)] = 200
        self.compare(self.BEFORE, 'tree')
        self.compare(self.HEAD, 'tree')
        self.assertEqual(self.properties(self.payload())['equivalent_change_kind'], CheckEquivalentBuild.MESSAGE_ONLY)

        # Labeling right after the push still runs, from scratch.
        self.calls = []
        properties = self.properties(self.payload(action='labeled', labels=[GitHub.RERUN_EWS_LABEL], label=GitHub.RERUN_EWS_LABEL))
        self.assertEqual(properties['event'], 'pull_request')
        self.assertNotIn('equivalent_sha', properties)
        self.assertEqual(self.calls, [(b'DELETE', delete_url, self.JSON)])

        # GitHub sometimes sends the same event twice.
        self.assertEqual(self.handle(self.payload(action='labeled', labels=[GitHub.RERUN_EWS_LABEL], label=GitHub.RERUN_EWS_LABEL)), [])

    def test_rerun_label_on_pull_request_in_merge_queue(self):
        properties = self.properties(self.payload(action='labeled', labels=[GitHub.MERGE_QUEUE_LABEL, GitHub.RERUN_EWS_LABEL], label=GitHub.RERUN_EWS_LABEL))
        self.assertEqual(properties['event'], 'pull_request')

    def test_failure_to_remove_rerun_label(self):
        self.responses[(b'DELETE', f'{self.API}/issues/1230/labels/{GitHub.RERUN_EWS_LABEL}', False)] = 500
        self.assertEqual(self.properties(self.payload(action='labeled', labels=[GitHub.RERUN_EWS_LABEL], label=GitHub.RERUN_EWS_LABEL))['event'], 'pull_request')
        self.assertIn(f"Failed to remove '{GitHub.RERUN_EWS_LABEL}' label from PR #1230: response code 500", self.logs)

    def test_other_labels(self):
        self.assertEqual(self.handle(self.payload(action='labeled', labels=[GitHub.NO_FAILURE_LIMITS_LABEL], label=GitHub.NO_FAILURE_LIMITS_LABEL)), [])
        self.assertEqual(self.calls, [])
