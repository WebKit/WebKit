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
from ews.common.github import GitHubEWS
from ews.config import SUCCESS
from ews.models.build import Build
from ews.models.buildbotinstance import BuildbotInstance
from ews.models.change import Change
from ews.models.step import Step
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


class RetryingBuildStatusTest(TestCase):
    RETRY_MESSAGE = 'Unable to confirm if test failures are introduced by change, retrying build'

    def setUp(self):
        Change.save_change(CHANGE_ID, pr_number=PR_NUMBER, pr_project=PR_PROJECT)
        for patcher in [
            mock.patch.dict(Buildbot.QUEUE_TRIGGERS, {'ios-cmake-wk2-wpt': 'ios-sim-cmake', 'gtk-wk2': 'gtk'}),
            mock.patch.dict(Buildbot.icons_for_queues_mapping, {'ios-sim-cmake': 'buildOnly', 'ios-cmake-wk2-wpt': 'testOnly', 'gtk': 'buildOnly', 'gtk-wk2': 'testOnly'}),
        ]:
            patcher.start()
            self.addCleanup(patcher.stop)

    def change(self):
        return Change.get_change(CHANGE_ID)

    def status(self):
        return json.loads(Status().get(RequestFactory().get('/status/'), CHANGE_ID).content)

    def test_retrying_failure_step_shows_ongoing_with_failures_on_github_and_retry_in_status(self):
        save_queue_build('ios-cmake-wk2-wpt', 1, Buildbot.FAILURE, builder_id=326, state_string='layout-tests failed')
        Step.save_step(hostname=HOSTNAME, step_id=10, build_id=1, result=Buildbot.FAILURE, state_string='Exiting early after 50 failures', started_at=1700000010, complete_at=1700000020)
        Step.save_step(hostname=HOSTNAME, step_id=11, build_id=1, result=Buildbot.SUCCESS, state_string=self.RETRY_MESSAGE, started_at=1700000020, complete_at=1700000030)

        cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'ios-cmake-wk2-wpt')
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_ONGOING_WITH_FAILURES} {StatusBubble.TESTER_ICON} ios-cmake-wk2-wpt]', cell)
        self.assertIn(self.RETRY_MESSAGE, cell)
        self.assertNotIn(GitHubEWS.ICON_BUILD_FAIL, cell)

        bubble = StatusBubble()._build_bubble(self.change(), 'ios-cmake-wk2-wpt')
        self.assertEqual(bubble['state'], 'provisional-fail')
        self.assertIn(self.RETRY_MESSAGE, bubble['details_message'])

        self.assertEqual(self.status()['ios-cmake-wk2-wpt']['state'], Buildbot.RETRY)

    def test_retrying_failure_state_string_without_steps_shows_ongoing_with_failures(self):
        save_queue_build('ios-cmake-wk2-wpt', 1, Buildbot.FAILURE, builder_id=326, state_string=self.RETRY_MESSAGE)

        cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'ios-cmake-wk2-wpt')
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_ONGOING_WITH_FAILURES} {StatusBubble.TESTER_ICON} ios-cmake-wk2-wpt]', cell)
        self.assertIn(self.RETRY_MESSAGE, cell)

        bubble = StatusBubble()._build_bubble(self.change(), 'ios-cmake-wk2-wpt')
        self.assertEqual(bubble['state'], 'provisional-fail')
        self.assertIn(self.RETRY_MESSAGE, bubble['details_message'])

        self.assertEqual(self.status()['ios-cmake-wk2-wpt']['state'], Buildbot.RETRY)

    def test_ordinary_failure_shows_fail_on_github_and_failure_in_status(self):
        failure_message = 'Found 2 new test failures'
        save_queue_build('ios-cmake-wk2-wpt', 1, Buildbot.FAILURE, builder_id=326, state_string=failure_message)
        Step.save_step(hostname=HOSTNAME, step_id=10, build_id=1, result=Buildbot.FAILURE, state_string=failure_message, started_at=1700000010, complete_at=1700000020)

        cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'ios-cmake-wk2-wpt')
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_FAIL} {StatusBubble.TESTER_ICON} ios-cmake-wk2-wpt]', cell)
        self.assertIn(failure_message, cell)

        bubble = StatusBubble()._build_bubble(self.change(), 'ios-cmake-wk2-wpt')
        self.assertEqual(bubble['state'], 'fail')
        self.assertEqual(self.status()['ios-cmake-wk2-wpt']['state'], Buildbot.FAILURE)

    def test_capitalized_red_tree_retry_message_shows_retrying(self):
        retry_message = 'Unexpected infrastructure issue: exited early\nRetrying build [retry count is 1 of 3]'
        save_queue_build('gtk-wk2', 1, Buildbot.FAILURE, builder_id=1, state_string=retry_message)
        Step.save_step(hostname=HOSTNAME, step_id=9, build_id=1, result=Buildbot.FAILURE, state_string='layout-tests failed', started_at=1700000010, complete_at=1700000020)
        Step.save_step(hostname=HOSTNAME, step_id=10, build_id=1, result=Buildbot.SUCCESS, state_string=retry_message, started_at=1700000020, complete_at=1700000030)

        cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'gtk-wk2')
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_ONGOING_WITH_FAILURES} {StatusBubble.TESTER_ICON} gtk-wk2]', cell)
        self.assertIn('Retrying build', cell)
        self.assertEqual(self.status()['gtk-wk2']['state'], Buildbot.RETRY)

    def test_build_state_string_retry_overrides_earlier_failed_step_text(self):
        save_queue_build('ios-cmake-wk2-wpt', 1, Buildbot.FAILURE, builder_id=326, state_string=self.RETRY_MESSAGE)
        Step.save_step(hostname=HOSTNAME, step_id=10, build_id=1, result=Buildbot.FAILURE, state_string='Exiting early after 60 failures', started_at=1700000010, complete_at=1700000020)

        cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'ios-cmake-wk2-wpt')
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_ONGOING_WITH_FAILURES} {StatusBubble.TESTER_ICON} ios-cmake-wk2-wpt]', cell)
        self.assertIn(self.RETRY_MESSAGE, cell)
        self.assertNotIn('Exiting early after 60 failures', cell)

        bubble = StatusBubble()._build_bubble(self.change(), 'ios-cmake-wk2-wpt')
        self.assertEqual(bubble['state'], 'provisional-fail')
        self.assertIn(self.RETRY_MESSAGE, bubble['details_message'])

    def test_failure_step_after_retry_step_is_not_treated_as_retrying(self):
        save_queue_build('ios-cmake-wk2-wpt', 1, Buildbot.FAILURE, builder_id=326, state_string='Trigger step failed')
        Step.save_step(hostname=HOSTNAME, step_id=10, build_id=1, result=Buildbot.SUCCESS, state_string=self.RETRY_MESSAGE, started_at=1700000010, complete_at=1700000020)
        Step.save_step(hostname=HOSTNAME, step_id=11, build_id=1, result=Buildbot.FAILURE, state_string='Trigger failed', started_at=1700000025, complete_at=1700000030)

        cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'ios-cmake-wk2-wpt')
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_FAIL} {StatusBubble.TESTER_ICON} ios-cmake-wk2-wpt]', cell)
        self.assertEqual(self.status()['ios-cmake-wk2-wpt']['state'], Buildbot.FAILURE)

    def test_retrying_tester_stops_reporting_retry_if_parent_rebuild_fails(self):
        save_queue_build('ios-sim-cmake', 1, Buildbot.SUCCESS, builder_id=324, started_at=1700000000, complete_at=1700000100, number=10)
        save_queue_build('ios-cmake-wk2-wpt', 2, Buildbot.FAILURE, builder_id=326, state_string=self.RETRY_MESSAGE, started_at=1700000150, complete_at=1700000200, number=20)
        self.assertEqual(self.status()['ios-cmake-wk2-wpt']['state'], Buildbot.RETRY)

        # Parent rebuild starts (still retrying).
        save_queue_build('ios-sim-cmake', 3, None, builder_id=324, state_string='building', started_at=1700000210, complete_at=None, number=11)
        self.assertEqual(self.status()['ios-cmake-wk2-wpt']['state'], Buildbot.RETRY)

        # Parent rebuild fails: tester will never run again, so it must stop reporting RETRY.
        save_queue_build('ios-sim-cmake', 3, Buildbot.FAILURE, builder_id=324, state_string='does not build', started_at=1700000210, complete_at=1700000300, number=11)
        self.assertEqual(self.status()['ios-cmake-wk2-wpt']['state'], Buildbot.FAILURE)
        cell = GitHubEWS().github_status_for_buildbot_queue(self.change(), 'ios-cmake-wk2-wpt')
        self.assertIn(f'[{GitHubEWS.ICON_BUILD_FAIL} {StatusBubble.TESTER_ICON} ios-cmake-wk2-wpt]', cell)
        bubble = StatusBubble()._build_bubble(self.change(), 'ios-cmake-wk2-wpt')
        self.assertEqual(bubble['state'], 'fail')
