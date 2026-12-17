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
import ews.common.github as github
from ews.common.github import GitHubEWS
from ews.config import SUCCESS
from ews.models.build import Build
from ews.models.buildbotinstance import BuildbotInstance
from ews.models.change import Change
from ews.views.results import Results
from ews.views.status import Status
from ews.views.statusbubble import StatusBubble
import ews.common.util as util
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


def save_queue_build(queue, build_id, result, builder_id=None, state_string='state', started_at=1700000000, complete_at=1700000060, number=1):
    return Build.save_build(change_id=CHANGE_ID, hostname=HOSTNAME, build_id=build_id, builder_id=builder_id or build_id, builder_name=queue.title() + '-EWS',
                            builder_display_name=queue, number=number, result=result, state_string=state_string, started_at=started_at,
                            complete_at=complete_at, pr_number=PR_NUMBER, pr_project=PR_PROJECT)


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


class RerunEventTest(TestCase):
    API_KEY = 'secret-api-key'

    def setUp(self):
        Change.save_change(CHANGE_ID, pr_number=PR_NUMBER, pr_project=PR_PROJECT)
        for patcher in [
            mock.patch.dict(Buildbot.QUEUE_TRIGGERS, {'ios-cmake-wk2-wpt': 'ios-sim-cmake'}),
            mock.patch.dict(Buildbot.icons_for_queues_mapping, {'ios-sim-cmake': 'buildOnly', 'ios-cmake-wk2-wpt': 'testOnly', 'merge': 'buildAndTest'}),
            mock.patch.dict(Buildbot.queue_name_by_shortname_mapping, {
                'ios-sim-cmake': 'iOS-27-Simulator-Build-EWS',
                'ios-cmake-wk2-wpt': 'iOS-27-Simulator-WPT-WK2-Tests-EWS',
            }),
            mock.patch.object(util, 'load_password', side_effect=lambda key, default=None: self.API_KEY if key == 'EWS_API_KEY' else default),
        ]:
            patcher.start()
            self.addCleanup(patcher.stop)

    def post_rerun(self, change_id=CHANGE_ID, rerun_at=1700000500, pr_author='smfr'):
        payload = {
            'EWS_API_KEY': self.API_KEY,
            'type': 'ews-rerun',
            'status': 'requested',
            'change_id': change_id,
            'rerun_at': rerun_at,
            'pr_number': PR_NUMBER,
            'pr_project': PR_PROJECT,
            'pr_author': pr_author,
        }
        request = RequestFactory().post('/results/', data=json.dumps(payload), content_type='application/json')
        return Results.as_view()(request)

    def status(self):
        return json.loads(Status().get(RequestFactory().get('/status/'), CHANGE_ID).content)

    def change(self):
        return Change.get_change(CHANGE_ID)

    def test_rerun_hides_prior_builds_and_resets_bubbles_to_waiting(self):
        save_queue_build('ios-sim-cmake', 1, Buildbot.SUCCESS, started_at=1700000000, number=10)
        save_queue_build('ios-cmake-wk2-wpt', 2, Buildbot.FAILURE, state_string='Failed tests', started_at=1700000100, number=20)
        save_queue_build('merge', 3, Buildbot.FAILURE, state_string='Merge failed', started_at=1700000200, number=30)

        response = self.post_rerun(rerun_at=1700000500)
        self.assertEqual(response.status_code, 200)

        self.assertTrue(Build.get_existing_build(BuildbotInstance.get_uid(HOSTNAME, 1)).retried)
        self.assertTrue(Build.get_existing_build(BuildbotInstance.get_uid(HOSTNAME, 2)).retried)
        self.assertFalse(Build.get_existing_build(BuildbotInstance.get_uid(HOSTNAME, 3)).retried)

        # Both builder and tester show waiting in queue, and /status/ treats them as pending.
        builder_cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'ios-sim-cmake')
        tester_cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'ios-cmake-wk2-wpt')
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_WAITING} {StatusBubble.BUILDER_ICON} ios-sim-cmake]', builder_cell)
        self.assertIn('Waiting in queue', builder_cell)
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_WAITING} {StatusBubble.TESTER_ICON} ios-cmake-wk2-wpt]', tester_cell)
        self.assertIn('Waiting in queue', tester_cell)
        self.assertIsNone(StatusBubble()._build_bubble(self.change(), 'ios-cmake-wk2-wpt'))
        self.assertEqual(self.status(), {})

        # Once the parent builder passes in the rerun, the queued tester shows "Waiting to run tests".
        save_queue_build('ios-sim-cmake', 4, Buildbot.SUCCESS, started_at=1700000510, complete_at=1700000600, number=11)
        tester_cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'ios-cmake-wk2-wpt')
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_WAITING} {StatusBubble.TESTER_ICON} ios-cmake-wk2-wpt]', tester_cell)
        self.assertIn('Waiting to run tests', tester_cell)
        self.assertIn('#/builders/iOS-27-Simulator-WPT-WK2-Tests-EWS', tester_cell)
        self.assertIn('ios-sim-cmake', self.status())
        self.assertNotIn('ios-cmake-wk2-wpt', self.status())

    def test_rerun_archives_previous_comment_posts_new_comment_and_updates_pr_description(self):
        change = self.change()
        change.set_comment_id(100)
        save_queue_build('ios-sim-cmake', 1, Buildbot.SUCCESS, builder_id=324, started_at=1700000000, number=15021)
        save_queue_build('ios-cmake-wk2-wpt', 2, Buildbot.FAILURE, builder_id=326, state_string='Failed tests', started_at=1700000100, number=10090)

        comment_calls = []
        description_calls = []

        def fake_comment(self_gh, pr_number, ews_comment, repository_url=None, comment_id=-1, change=None):
            comment_calls.append((comment_id, ews_comment))
            return 200 if comment_id == -1 else comment_id

        with mock.patch.object(github, 'is_test_mode_enabled', False), \
                mock.patch.object(github, 'is_dev_instance', False), \
                mock.patch.object(GitHubEWS, 'update_or_leave_comment_on_pr', fake_comment), \
                mock.patch.object(GitHubEWS, 'update_pr_description_with_status_bubble', lambda _, pr, body, repo=None: description_calls.append((pr, body, repo))):
            response = self.post_rerun(rerun_at=1700000500)
        self.assertEqual(response.status_code, 200)

        # Posts a new comment first, updates change.comment_id, then freezes the prior comment with old build links.
        self.assertEqual(self.change().comment_id, 200)
        self.assertEqual(len(comment_calls), 2)
        new_id, new_body = comment_calls[0]
        old_id, archived_body = comment_calls[1]
        self.assertEqual(new_id, -1)
        self.assertIn(f'Starting EWS rerun for https://github.com/{PR_PROJECT}/commit/{CHANGE_ID}', new_body)
        self.assertEqual(old_id, 100)
        self.assertTrue(archived_body.startswith(f'Previous EWS run on this PR (hash https://github.com/{PR_PROJECT}/commit/{CHANGE_ID})<details>'))
        self.assertIn('#/builders/324/builds/15021', archived_body)
        self.assertIn('#/builders/326/builds/10090', archived_body)

        # PR description is labeled as a rerun and resets queued queues to waiting.
        self.assertEqual(len(description_calls), 1)
        _, description_body, _ = description_calls[0]
        self.assertTrue(description_body.startswith(f'https://github.com/{PR_PROJECT}/commit/{CHANGE_ID} (rerun)\n'))
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_WAITING} {StatusBubble.TESTER_ICON} ios-cmake-wk2-wpt]', description_body)
        self.assertNotIn('#/builders/326/builds/10090', description_body)

        # Subsequent comment updates keep the rerun labels.
        regular_comment, folded_comment = GitHubEWS().generate_comment_text_for_change(self.change())
        self.assertTrue(regular_comment.startswith(f'https://github.com/{PR_PROJECT}/commit/{CHANGE_ID} (rerun)\n'))
        self.assertTrue(folded_comment.startswith(f'EWS rerun on current version of this PR (hash https://github.com/{PR_PROJECT}/commit/{CHANGE_ID})<details>'))

    def test_delayed_rerun_event_archives_only_pre_rerun_builds_and_keeps_new_builds(self):
        change = self.change()
        change.set_comment_id(100)
        save_queue_build('ios-sim-cmake', 1, Buildbot.SUCCESS, builder_id=324, started_at=1700000000, number=10)
        save_queue_build('ios-sim-cmake', 2, Buildbot.SUCCESS, builder_id=324, started_at=1700000500, number=11)

        comment_calls = []
        description_calls = []

        def fake_comment(self_gh, pr_number, ews_comment, repository_url=None, comment_id=-1, change=None):
            comment_calls.append((comment_id, ews_comment))
            return 200 if comment_id == -1 else comment_id

        with mock.patch.object(github, 'is_test_mode_enabled', False), \
                mock.patch.object(github, 'is_dev_instance', False), \
                mock.patch.object(GitHubEWS, 'update_or_leave_comment_on_pr', fake_comment), \
                mock.patch.object(GitHubEWS, 'update_pr_description_with_status_bubble', lambda _, pr, body, repo=None: description_calls.append(body)):
            self.post_rerun(rerun_at=1700000500)

        self.assertTrue(Build.get_existing_build(BuildbotInstance.get_uid(HOSTNAME, 1)).retried)
        self.assertFalse(Build.get_existing_build(BuildbotInstance.get_uid(HOSTNAME, 2)).retried)
        self.assertEqual(self.status()['ios-sim-cmake']['state'], Buildbot.SUCCESS)
        # Archived comment keeps build #10 (pre-rerun); new comment and PR description show build #11 (post-rerun).
        self.assertIn('#/builders/324/builds/11', comment_calls[0][1])
        self.assertTrue(comment_calls[0][1].startswith(f'EWS rerun on current version of this PR (hash https://github.com/{PR_PROJECT}/commit/{CHANGE_ID})<details>'))
        self.assertIn('#/builders/324/builds/10', comment_calls[1][1])
        self.assertNotIn('#/builders/324/builds/11', comment_calls[1][1])
        self.assertIn('#/builders/324/builds/11', description_calls[0])

    def test_duplicate_rerun_event_is_idempotent(self):
        change = self.change()
        change.set_comment_id(100)
        save_queue_build('ios-sim-cmake', 1, Buildbot.SUCCESS, builder_id=324, started_at=1700000000, number=10)

        with mock.patch.object(github, 'is_test_mode_enabled', False), \
                mock.patch.object(github, 'is_dev_instance', False), \
                mock.patch.object(GitHubEWS, 'update_or_leave_comment_on_pr', side_effect=[200, 100]) as comment_mock, \
                mock.patch.object(GitHubEWS, 'update_pr_description_with_status_bubble') as description_mock:
            self.post_rerun(rerun_at=1700000500)
            self.post_rerun(rerun_at=1700000500)

        self.assertEqual(comment_mock.call_count, 2)
        self.assertEqual(description_mock.call_count, 1)
        self.assertEqual(self.change().comment_id, 200)

    def test_cancelled_prior_build_update_stays_retried(self):
        save_queue_build('ios-sim-cmake', 1, None, state_string='building', started_at=1700000000, complete_at=None, number=10)
        self.post_rerun(rerun_at=1700000500)
        self.assertTrue(Build.get_existing_build(BuildbotInstance.get_uid(HOSTNAME, 1)).retried)

        save_queue_build('ios-sim-cmake', 1, Buildbot.CANCELLED, state_string='cancelled', started_at=1700000000, complete_at=1700000502, number=10)
        self.assertTrue(Build.get_existing_build(BuildbotInstance.get_uid(HOSTNAME, 1)).retried)
        self.assertEqual(self.status(), {})

    def test_second_rerun_archives_first_rerun_comment_and_marks_builds_retried(self):
        change = self.change()
        change.set_comment_id(100)
        save_queue_build('ios-sim-cmake', 1, Buildbot.SUCCESS, builder_id=324, started_at=1700000000, number=10)
        with mock.patch.object(github, 'is_test_mode_enabled', False), \
                mock.patch.object(github, 'is_dev_instance', False), \
                mock.patch.object(GitHubEWS, 'update_or_leave_comment_on_pr', side_effect=[200, 100]), \
                mock.patch.object(GitHubEWS, 'update_pr_description_with_status_bubble'):
            self.post_rerun(rerun_at=1700000500)
        self.assertEqual(self.change().comment_id, 200)

        save_queue_build('ios-sim-cmake', 2, Buildbot.SUCCESS, builder_id=324, started_at=1700000600, number=11)
        self.assertEqual(self.status()['ios-sim-cmake']['state'], Buildbot.SUCCESS)

        with mock.patch.object(github, 'is_test_mode_enabled', False), \
                mock.patch.object(github, 'is_dev_instance', False), \
                mock.patch.object(GitHubEWS, 'update_or_leave_comment_on_pr', side_effect=[300, 200]) as comment_mock, \
                mock.patch.object(GitHubEWS, 'update_pr_description_with_status_bubble'):
            self.post_rerun(rerun_at=1700000900)
        self.assertTrue(Build.get_existing_build(BuildbotInstance.get_uid(HOSTNAME, 2)).retried)
        self.assertEqual(self.change().comment_id, 300)
        self.assertEqual(comment_mock.call_args_list[1].kwargs['comment_id'], 200)
        self.assertEqual(self.status(), {})

    def test_rerun_without_prior_comment_updates_pr_description_without_posting_comment(self):
        save_queue_build('ios-sim-cmake', 1, Buildbot.SUCCESS, builder_id=324, started_at=1700000000, number=10)
        with mock.patch.object(github, 'is_test_mode_enabled', False), \
                mock.patch.object(github, 'is_dev_instance', False), \
                mock.patch.object(GitHubEWS, 'update_or_leave_comment_on_pr') as comment_mock, \
                mock.patch.object(GitHubEWS, 'update_pr_description_with_status_bubble') as description_mock:
            self.post_rerun(rerun_at=1700000500)
        comment_mock.assert_not_called()
        description_mock.assert_called_once()
        self.assertEqual(self.change().comment_id, -1)

    def test_rerun_for_unknown_change_does_not_create_change_or_update_github(self):
        unknown_sha = 'fe' * 20
        with mock.patch.object(GitHubEWS, 'archive_and_reset_comment_for_rerun') as archive_comment:
            response = self.post_rerun(change_id=unknown_sha, rerun_at=1700000500)
        self.assertEqual(response.status_code, 200)
        self.assertFalse(Change.is_existing_change_id(unknown_sha))
        archive_comment.assert_not_called()

    def test_rerun_with_invalid_timestamp_is_rejected(self):
        save_queue_build('ios-sim-cmake', 1, Buildbot.SUCCESS, started_at=1700000000, number=10)
        with mock.patch.object(GitHubEWS, 'archive_and_reset_comment_for_rerun') as archive_comment:
            self.post_rerun(rerun_at=0)
        self.assertFalse(Build.get_existing_build(BuildbotInstance.get_uid(HOSTNAME, 1)).retried)
        archive_comment.assert_not_called()

    def test_rerun_for_obsolete_change_does_not_update_github(self):
        change = self.change()
        change.set_comment_id(100)
        change.obsolete = True
        change.save()
        save_queue_build('ios-sim-cmake', 1, Buildbot.SUCCESS, builder_id=324, started_at=1700000000, number=10)

        with mock.patch.object(github, 'is_test_mode_enabled', False), \
                mock.patch.object(github, 'is_dev_instance', False), \
                mock.patch.object(GitHubEWS, 'update_or_leave_comment_on_pr') as comment_mock, \
                mock.patch.object(GitHubEWS, 'update_pr_description_with_status_bubble') as description_mock:
            self.post_rerun(rerun_at=1700000500)

        self.assertTrue(Build.get_existing_build(BuildbotInstance.get_uid(HOSTNAME, 1)).retried)
        comment_mock.assert_not_called()
        description_mock.assert_not_called()

    def test_rerun_with_empty_pr_project_uses_change_pr_project(self):
        private_sha = 'ab' * 20
        Change.save_change(private_sha, pr_number=999, pr_project='WebKit/WebKit-security')
        change = Change.get_change(private_sha)
        change.set_comment_id(100)
        Build.save_build(change_id=private_sha, hostname=HOSTNAME, build_id=50, builder_id=324, builder_name='iOS-27-Simulator-Build-EWS',
                         builder_display_name='ios-sim-cmake', number=10, result=Buildbot.SUCCESS, state_string='ok',
                         started_at=1700000000, complete_at=1700000060, pr_number=999, pr_project='WebKit/WebKit-security')

        repo_urls = []

        def fake_comment(self_gh, pr_number, ews_comment, repository_url=None, comment_id=-1, change=None):
            repo_urls.append(repository_url)
            return 200 if comment_id == -1 else comment_id

        payload = {
            'EWS_API_KEY': self.API_KEY,
            'type': 'ews-rerun',
            'status': 'requested',
            'change_id': private_sha,
            'rerun_at': 1700000500,
            'pr_number': 999,
            'pr_project': '',
            'pr_author': 'smfr',
        }
        request = RequestFactory().post('/results/', data=json.dumps(payload), content_type='application/json')
        with mock.patch.object(github, 'is_test_mode_enabled', False), \
                mock.patch.object(github, 'is_dev_instance', False), \
                mock.patch.object(GitHubEWS, 'update_or_leave_comment_on_pr', fake_comment), \
                mock.patch.object(GitHubEWS, 'update_pr_description_with_status_bubble', lambda _, pr, body, repo=None: repo_urls.append(repo)):
            Results.as_view()(request)

        self.assertEqual(repo_urls, ['https://github.com/WebKit/WebKit-security'] * 3)

    def test_rerun_archives_old_comment_even_if_new_comment_post_fails(self):
        change = self.change()
        change.set_comment_id(100)
        save_queue_build('ios-sim-cmake', 1, Buildbot.SUCCESS, builder_id=324, started_at=1700000000, number=10)

        with mock.patch.object(github, 'is_test_mode_enabled', False), \
                mock.patch.object(github, 'is_dev_instance', False), \
                mock.patch.object(GitHubEWS, 'update_or_leave_comment_on_pr', side_effect=[-1, 100]) as comment_mock, \
                mock.patch.object(GitHubEWS, 'update_pr_description_with_status_bubble') as description_mock:
            self.post_rerun(rerun_at=1700000500)

        self.assertEqual(comment_mock.call_count, 2)
        self.assertEqual(comment_mock.call_args_list[1].kwargs['comment_id'], 100)
        self.assertEqual(self.change().comment_id, -1)
        description_mock.assert_called_once()
