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

from __future__ import unicode_literals

import json
import re
from unittest import mock

from django.test import RequestFactory, TestCase

from ews.common.buildbot import Buildbot
from ews.common.github import GitHub, GitHubEWS
from ews.config import SUCCESS
from ews.models.build import Build
from ews.models.buildbotinstance import BuildbotInstance
from ews.models.change import Change
from ews.views.status import Status
from ews.views.statusbubble import StatusBubble
import ews.config as config

CHANGE_ID = '1234567890abcdef1234567890abcdef12345678'
PR_NUMBER = 4242
PR_PROJECT = 'WebKit/WebKit'
HOSTNAME = config.BUILDBOT_SERVER_HOST


def save_build(build_id=100, result=None, state_string='Running', started_at=1700000000, complete_at=None, builder_id=10, number=5):
    return Build.save_build(change_id=CHANGE_ID, hostname=HOSTNAME, build_id=build_id, builder_id=builder_id, builder_name='macOS-Sequoia-Release-WK2-Tests-EWS',
                            builder_display_name='mac-wk2', number=number, result=result, state_string=state_string, started_at=started_at,
                            complete_at=complete_at, pr_number=PR_NUMBER, pr_project=PR_PROJECT)


class BuildUpdateTest(TestCase):
    def test_late_start_event_does_not_overwrite_finished_build(self):
        self.assertEqual(save_build(), SUCCESS)
        self.assertEqual(save_build(result=Buildbot.FAILURE, state_string='Failed layout-tests', complete_at=1700000001), SUCCESS)
        self.assertEqual(save_build(), SUCCESS)

        build = Build.get_existing_build(BuildbotInstance.get_uid(HOSTNAME, 100))
        self.assertEqual(build.result, Buildbot.FAILURE)
        self.assertEqual(build.complete_at, 1700000001)
        self.assertEqual(build.state_string, 'Failed layout-tests')

    def test_start_event_after_finish_event_with_no_prior_start(self):
        self.assertEqual(save_build(result=Buildbot.SUCCESS, state_string='build successful', complete_at=1700000001), SUCCESS)
        self.assertEqual(save_build(), SUCCESS)

        build = Build.get_existing_build(BuildbotInstance.get_uid(HOSTNAME, 100))
        self.assertEqual(build.result, Buildbot.SUCCESS)
        self.assertEqual(build.complete_at, 1700000001)

    def test_start_then_finish_updates_build(self):
        self.assertEqual(save_build(), SUCCESS)
        build = Build.get_existing_build(BuildbotInstance.get_uid(HOSTNAME, 100))
        self.assertIsNone(build.result)
        self.assertIsNone(build.complete_at)

        self.assertEqual(save_build(result=Buildbot.SUCCESS, state_string='build successful', complete_at=1700000060), SUCCESS)
        build = Build.get_existing_build(BuildbotInstance.get_uid(HOSTNAME, 100))
        self.assertEqual(build.result, Buildbot.SUCCESS)
        self.assertEqual(build.complete_at, 1700000060)
        self.assertEqual(build.state_string, 'build successful')


def save_queue_build(queue, build_id, result, builder_id=None, state_string='state'):
    return Build.save_build(change_id=CHANGE_ID, hostname=HOSTNAME, build_id=build_id, builder_id=builder_id or build_id, builder_name=queue.title() + '-EWS',
                            builder_display_name=queue, number=1, result=result, state_string=state_string, started_at=1700000000,
                            complete_at=1700000060, pr_number=PR_NUMBER, pr_project=PR_PROJECT)


class StatusViewTest(TestCase):
    def setUp(self):
        Change.save_change(CHANGE_ID, pr_number=PR_NUMBER, pr_project=PR_PROJECT)
        patcher = mock.patch.dict(Buildbot.QUEUE_TRIGGERS, {'mac-wk2': 'mac', 'api-mac': 'mac'})
        patcher.start()
        self.addCleanup(patcher.stop)

    def status(self):
        return json.loads(Status().get(RequestFactory().get('/status/'), CHANGE_ID).content)

    def test_testers_of_a_skipped_build_are_reported_skipped(self):
        save_queue_build('mac', 1, Buildbot.SKIPPED)
        status = self.status()
        self.assertEqual(status['mac']['state'], Buildbot.SKIPPED)
        self.assertEqual(status['mac-wk2']['state'], Buildbot.SKIPPED)
        self.assertEqual(status['api-mac']['state'], Buildbot.SKIPPED)

    def test_testers_of_a_passed_build_are_still_pending(self):
        save_queue_build('mac', 1, Buildbot.SUCCESS)
        status = self.status()
        self.assertEqual(status['mac']['state'], Buildbot.SUCCESS)
        self.assertNotIn('mac-wk2', status)
        self.assertNotIn('api-mac', status)


class SkippedBuildBubbleTest(TestCase):
    NO_RELEVANT_CHANGES = f"Pull request {PR_NUMBER} doesn't have relevant changes"
    UNTESTED_BRANCH = "Changes to 'main' are not tested"
    ALREADY_PASSED = 'Only comments changed since 7496f8ec, which already passed'

    def setUp(self):
        Change.save_change(CHANGE_ID, pr_number=PR_NUMBER, pr_project=PR_PROJECT)
        for patcher in [
            mock.patch.dict(Buildbot.QUEUE_TRIGGERS, {'mac-wk2': 'mac', 'mac-swift-wk2': 'mac-swift'}),
            mock.patch.dict(Buildbot.icons_for_queues_mapping, {'mac': 'buildOnly', 'mac-wk2': 'testOnly', 'webkitpy': 'testOnly', 'mac-swift': 'buildOnly', 'mac-swift-wk2': 'testOnly'}),
        ]:
            patcher.start()
            self.addCleanup(patcher.stop)

    def change(self):
        return Change.get_change(CHANGE_ID)

    def test_build_skipped_for_no_relevant_changes_is_marked_skipped(self):
        save_queue_build('mac', 1, Buildbot.SKIPPED, state_string=self.NO_RELEVANT_CHANGES)
        cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'mac')
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_SKIPPED} {StatusBubble.BUILDER_ICON} mac]', cell)
        self.assertIn("this PR doesn't change any files relevant to this queue", cell)

    def test_tester_of_a_build_skipped_for_no_relevant_changes_is_marked_skipped(self):
        save_queue_build('mac', 1, Buildbot.SKIPPED, state_string=self.NO_RELEVANT_CHANGES)
        cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'mac-wk2')
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_SKIPPED} {StatusBubble.TESTER_ICON} mac-wk2]', cell)
        self.assertIn("this PR doesn't change any files relevant to this queue", cell)

    def test_path_filtered_queue_skipped_for_no_relevant_changes_is_marked_skipped(self):
        save_queue_build('webkitpy', 1, Buildbot.SKIPPED, state_string=self.NO_RELEVANT_CHANGES)
        cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'webkitpy')
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_SKIPPED} {StatusBubble.TESTER_ICON} webkitpy]', cell)

    def test_build_skipped_for_an_outdated_hash_is_struck_out(self):
        save_queue_build('mac', 1, Buildbot.SKIPPED, state_string=f'Hash {CHANGE_ID[:8]} on PR {PR_NUMBER} is outdated')
        cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'mac')
        self.assertIn(f'[{GitHubEWS.ICON_EMPTY_SPACE} ~~{StatusBubble.BUILDER_ICON} mac~~]', cell)
        self.assertIn('Commit was outdated', cell)

    def test_web_bubble_for_no_relevant_changes_explains_the_skip(self):
        save_queue_build('mac', 1, Buildbot.SKIPPED, state_string=self.NO_RELEVANT_CHANGES)
        bubble = StatusBubble()._build_bubble(self.change(), 'mac')
        self.assertEqual(bubble['state'], 'skipped')
        self.assertIn(StatusBubble.NO_RELEVANT_CHANGES_MESSAGE, bubble['details_message'])

    def test_build_skipped_for_an_equivalent_change_is_marked_skipped(self):
        save_queue_build('mac', 1, Buildbot.SKIPPED, state_string=self.ALREADY_PASSED)
        cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'mac')
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_SKIPPED} {StatusBubble.BUILDER_ICON} mac]', cell)
        self.assertIn('Skipped: Only comments changed since 7496f8ec, which already passed.', cell)

    def test_tester_of_a_build_skipped_for_an_equivalent_change_is_marked_skipped(self):
        save_queue_build('mac', 1, Buildbot.SKIPPED, state_string=self.ALREADY_PASSED)
        cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'mac-wk2')
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_SKIPPED} {StatusBubble.TESTER_ICON} mac-wk2]', cell)
        self.assertIn('Skipped: Only comments changed since 7496f8ec, which already passed.', cell)

    def test_web_bubble_for_an_equivalent_change_explains_the_skip(self):
        save_queue_build('mac', 1, Buildbot.SKIPPED, state_string=self.ALREADY_PASSED)
        bubble = StatusBubble()._build_bubble(self.change(), 'mac-wk2')
        self.assertEqual(bubble['state'], 'skipped')
        self.assertIn('Skipped: Only comments changed since 7496f8ec, which already passed.', bubble['details_message'])
        self.assertNotIn('no longer eligible', bubble['details_message'])

    def test_build_skipped_for_an_untested_branch_is_hidden(self):
        save_queue_build('mac-swift', 1, Buildbot.SKIPPED, state_string=self.UNTESTED_BRANCH)
        self.assertEqual(GitHubEWS().github_status_for_buildbot_queue(self.change(), 'mac-swift'), '| ')
        self.assertIsNone(StatusBubble()._build_bubble(self.change(), 'mac-swift'))

    def test_build_skipped_for_a_feature_branch_is_hidden(self):
        save_queue_build('mac', 1, Buildbot.SKIPPED, state_string=f"Skipping as PR {PR_NUMBER} targets the 'swift-adoption-experiments' feature branch")
        self.assertEqual(GitHubEWS().github_status_for_buildbot_queue(self.change(), 'mac'), '| ')
        self.assertIsNone(StatusBubble()._build_bubble(self.change(), 'mac'))

    def test_build_skipped_for_an_excluded_branch_is_hidden(self):
        save_queue_build('mac', 1, Buildbot.SKIPPED, state_string=f"Skipping as PR {PR_NUMBER} targets 'webkitglib/2.50' branch")
        self.assertEqual(GitHubEWS().github_status_for_buildbot_queue(self.change(), 'mac'), '| ')
        self.assertIsNone(StatusBubble()._build_bubble(self.change(), 'mac'))

    def test_tester_of_a_build_skipped_for_an_untested_branch_is_hidden(self):
        save_queue_build('mac-swift', 1, Buildbot.SKIPPED, state_string=self.UNTESTED_BRANCH)
        self.assertEqual(GitHubEWS().github_status_for_buildbot_queue(self.change(), 'mac-swift-wk2'), '| ')
        self.assertIsNone(StatusBubble()._build_bubble(self.change(), 'mac-swift-wk2'))

    def test_comment_omits_rows_with_only_hidden_queues(self):
        save_queue_build('mac', 1, Buildbot.SUCCESS)
        save_queue_build('mac-swift', 2, Buildbot.SKIPPED, state_string=self.UNTESTED_BRANCH)
        with mock.patch.object(GitHubEWS, 'STATUS_BUBBLE_COLUMNS', [[], [], ['mac', 'mac-swift', 'mac-swift-wk2'], [], []]):
            comment, _ = GitHubEWS().generate_comment_text_for_change(self.change())
        rows = comment.split('\n')[4:]
        self.assertEqual(len(rows), 1)
        self.assertIn(f'{StatusBubble.BUILDER_ICON} mac]', rows[0])

    def test_comment_moves_bubbles_up_into_hidden_cells(self):
        save_queue_build('mac-swift', 1, Buildbot.SKIPPED, state_string=self.UNTESTED_BRANCH)
        save_queue_build('mac', 2, Buildbot.SUCCESS)
        save_queue_build('webkitpy', 3, Buildbot.SUCCESS)
        with mock.patch.object(GitHubEWS, 'STATUS_BUBBLE_COLUMNS', [['webkitpy'], [], ['mac-swift', 'mac'], [], []]):
            comment, _ = GitHubEWS().generate_comment_text_for_change(self.change())
        rows = comment.split('\n')[4:]
        self.assertEqual(len(rows), 1)
        cells = rows[0].split('| ')
        self.assertIn('webkitpy]', cells[1])
        self.assertIn(f'{StatusBubble.BUILDER_ICON} mac]', cells[3])

    def test_comment_moves_unsafe_merge_up_when_merge_has_no_build(self):
        save_queue_build('services', 1, Buildbot.SUCCESS)
        save_queue_build('unsafe-merge', 2, Buildbot.SUCCESS)
        with mock.patch.object(GitHubEWS, 'STATUS_BUBBLE_COLUMNS', [['services', 'merge', 'unsafe-merge'], [], [], [], []]):
            comment, _ = GitHubEWS().generate_comment_text_for_change(self.change())
        rows = comment.split('\n')[4:]
        self.assertEqual(len(rows), 2)
        self.assertIn('services]', rows[0])
        self.assertIn('unsafe-merge]', rows[1])
        self.assertNotIn(' merge]', comment)

    def test_comment_shows_merge_and_unsafe_merge_when_both_have_builds(self):
        save_queue_build('merge', 1, Buildbot.SUCCESS)
        save_queue_build('unsafe-merge', 2, Buildbot.SUCCESS)
        with mock.patch.object(GitHubEWS, 'STATUS_BUBBLE_COLUMNS', [['services', 'merge', 'unsafe-merge'], [], [], [], []]):
            comment, _ = GitHubEWS().generate_comment_text_for_change(self.change())
        rows = comment.split('\n')[4:]
        self.assertEqual(len(rows), 3)
        self.assertIn(' merge]', rows[1])
        self.assertIn('unsafe-merge]', rows[2])

    def test_comment_puts_apple_internal_queues_in_their_own_column(self):
        save_queue_build('style', 1, Buildbot.SUCCESS)
        columns = [['style'], [], [], [], []]
        with mock.patch.object(GitHubEWS, 'STATUS_BUBBLE_COLUMNS', columns), \
                mock.patch.object(GitHubEWS, 'github_status_for_cibuild', lambda self, change, queue: f'| {queue} '):
            comment, _ = GitHubEWS().generate_comment_text_for_change(self.change(), include_apple_internal_builds=True)
        lines = comment.split('\n')
        self.assertTrue(lines[2].endswith(f'Windows | {GitHubEWS.APPLE_INTERNAL_BUILDS_TITLE} |'))
        self.assertEqual(lines[3].count('|'), 7)
        rows = lines[4:]
        self.assertEqual(len(rows), len(GitHubEWS.APPLE_INTERNAL_QUEUES))
        self.assertIn('style]', rows[0])
        for row, queue in zip(rows, GitHubEWS.APPLE_INTERNAL_QUEUES):
            self.assertTrue(row.endswith(f'| {queue} '))
        self.assertEqual(columns, [['style'], [], [], [], []])

    def test_comment_without_builds_lists_every_queue_except_merge_queues(self):
        with mock.patch.dict(Buildbot.queue_name_by_shortname_mapping, {}, clear=True):
            comment, _ = GitHubEWS().generate_comment_text_for_change(self.change())
        rows = comment.split('\n')[4:]
        self.assertEqual(len(rows), max(len(column) - ('merge' in column) - ('unsafe-merge' in column) for column in GitHubEWS.STATUS_BUBBLE_COLUMNS))
        shown = set(re.findall(r' ([\w-]+) (?=\||$)', '\n'.join(rows), re.M))
        expected = {queue for column in GitHubEWS.STATUS_BUBBLE_COLUMNS for queue in column} - {'merge', 'unsafe-merge'}
        self.assertEqual(shown, expected)


class AppleInternalBuildsTest(TestCase):
    def setUp(self):
        Change.save_change(CHANGE_ID, pr_number=PR_NUMBER, pr_project=PR_PROJECT)
        patcher = mock.patch.object(GitHubEWS, 'approved_user_list_for_apple_internal_builds', ['approved-user'])
        patcher.start()
        self.addCleanup(patcher.stop)

    def should_include(self, pr_author='approved-user', pr_project=PR_PROJECT):
        return GitHubEWS().should_include_apple_internal_builds(pr_author, pr_project, Change.get_change(CHANGE_ID))

    def test_included_for_approved_author(self):
        save_queue_build('style', 1, Buildbot.SUCCESS)
        self.assertTrue(self.should_include())

    def test_excluded_for_unapproved_author(self):
        self.assertFalse(self.should_include(pr_author='someone-else'))

    def test_excluded_for_unknown_project(self):
        self.assertFalse(self.should_include(pr_project='Someone/WebKit'))

    def test_excluded_for_feature_branch(self):
        save_queue_build('style', 1, Buildbot.SUCCESS)
        save_queue_build('mac', 2, Buildbot.SKIPPED, state_string=f"Skipping as PR {PR_NUMBER} targets the 'swift-adoption-experiments' feature branch")
        self.assertFalse(self.should_include())

    def test_included_for_branch_skipped_by_some_queues(self):
        save_queue_build('mac-swift', 1, Buildbot.SKIPPED, state_string="Changes to 'main' are not tested")
        save_queue_build('mac', 2, Buildbot.SKIPPED, state_string=f"Skipping as PR {PR_NUMBER} targets 'webkitglib/2.50' branch")
        self.assertTrue(self.should_include())

    def test_included_when_feature_branch_message_is_not_a_skip(self):
        save_queue_build('mac', 1, Buildbot.FAILURE, state_string=f"Skipping as PR {PR_NUMBER} targets the 'swift-adoption-experiments' feature branch")
        self.assertTrue(self.should_include())


class HideObsoleteCommentsTest(TestCase):
    OBSOLETE_ID = 'a' * 40
    OTHER_ID = 'b' * 40

    def setUp(self):
        Change.save_change(self.OBSOLETE_ID, pr_number=PR_NUMBER, pr_project=PR_PROJECT)
        self.set_comment_id(self.OBSOLETE_ID, 1)
        self.head = CHANGE_ID
        self.comments = []
        self.hidden = []
        self.responses = []
        for patcher in [
            mock.patch('ews.common.github.is_test_mode_enabled', False),
            mock.patch('ews.common.github.is_dev_instance', False),
            mock.patch.object(GitHub, 'credentials', return_value=('user', 'token')),
            mock.patch.object(GitHubEWS, 'update_pr_description_with_status_bubble'),
            mock.patch.object(GitHubEWS, 'update_or_leave_comment_on_pr', return_value=2),
            mock.patch('ews.common.github.requests.post', side_effect=self.graphql),
        ]:
            patcher.start()
            self.addCleanup(patcher.stop)

    def set_comment_id(self, change_id, comment_id):
        Change.get_change(change_id).set_comment_id(comment_id)

    def add_comment(self, node_id, *hashes, author='webkit-ews-buildbot', minimized=False):
        body = ' '.join(f'https://github.com/{PR_PROJECT}/commit/{commit}' for commit in hashes)
        self.comments.append(dict(id=node_id, isMinimized=minimized, body=f'Results {body}', author=dict(login=author) if author else None))

    def graphql(self, url, json=None, **kwargs):
        self.assertEqual(url, 'https://api.github.com/graphql')
        if self.responses:
            return self.responses.pop(0)
        if json['query'].startswith('mutation'):
            hidden = re.findall(r'(comment\d+): minimizeComment\(input: {subjectId: "(\w+)", classifier: OUTDATED}\)', json['query'])
            self.hidden += [node_id for _, node_id in hidden]
            data = {alias: dict(minimizedComment=dict(isMinimized=True)) for alias, _ in hidden}
        else:
            self.assertEqual(json['variables'], dict(owner='WebKit', name='WebKit', number=PR_NUMBER))
            data = dict(repository=dict(pullRequest=dict(headRefOid=self.head, comments=dict(nodes=self.comments))))
        return mock.Mock(status_code=200, json=lambda: dict(data=data))

    def update_comments(self, change_id=CHANGE_ID, allow_new_comment=True):
        Change.save_change(CHANGE_ID, pr_number=PR_NUMBER, pr_project=PR_PROJECT)
        return GitHubEWS.add_or_update_comment_for_change_id(change_id, PR_NUMBER, PR_PROJECT, 'author', allow_new_comment)

    def test_new_change_hides_comments_for_obsolete_changes(self):
        self.add_comment('status', self.OBSOLETE_ID, author='webkit-early-warning-system')
        self.add_comment('safer', self.OBSOLETE_ID)
        self.add_comment('current', CHANGE_ID)
        self.update_comments()
        self.assertEqual(self.hidden, ['status', 'safer'])

    def test_unrelated_comments_are_not_hidden(self):
        self.add_comment('person', self.OBSOLETE_ID, author='reviewer')
        self.add_comment('deleted', self.OBSOLETE_ID, author=None)
        self.add_comment('minimized', self.OBSOLETE_ID, minimized=True)
        self.add_comment('nohash')
        self.add_comment('unknown', self.OTHER_ID)
        self.add_comment('both', self.OBSOLETE_ID, CHANGE_ID)
        self.update_comments()
        self.assertEqual(self.hidden, [])

    def test_late_result_for_an_obsolete_change_is_hidden(self):
        self.update_comments()
        self.set_comment_id(CHANGE_ID, 2)
        self.add_comment('late', self.OBSOLETE_ID)
        self.update_comments(allow_new_comment=False)
        self.assertEqual(self.hidden, [])
        self.update_comments(self.OBSOLETE_ID, allow_new_comment=False)
        self.assertEqual(self.hidden, ['late'])

    def test_comments_are_not_hidden_after_moving_back_to_an_obsolete_change(self):
        self.update_comments()
        self.head = self.OBSOLETE_ID
        self.add_comment('current', self.OBSOLETE_ID)
        self.update_comments(self.OBSOLETE_ID, allow_new_comment=False)
        self.assertEqual(self.hidden, [])

    def test_failures_are_not_fatal(self):
        self.update_comments()
        self.add_comment('safer', self.OBSOLETE_ID)
        for response in [
            mock.Mock(status_code=502),
            mock.Mock(status_code=200, json=mock.Mock(side_effect=ValueError)),
            mock.Mock(status_code=200, json=lambda: dict(data=None, errors=[dict(message='Not found')])),
        ]:
            self.responses = [response]
            GitHubEWS().hide_obsolete_comments(PR_NUMBER, PR_PROJECT)
            self.assertEqual(self.responses, [])
            self.assertEqual(self.hidden, [])
