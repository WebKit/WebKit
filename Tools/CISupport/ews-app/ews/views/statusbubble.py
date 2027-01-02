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

import datetime
import logging
import re

from django.http import HttpResponse
from django.shortcuts import render
from django.utils import timezone
from django.views import View
from django.views.decorators.clickjacking import xframe_options_exempt
from ews.common.buildbot import Buildbot
from ews.models.change import Change
import ews.config as config

_log = logging.getLogger(__name__)


class StatusBubble(View):
    # These queue names are from shortname in https://github.com/webkit/webkit/blob/main/Tools/CISupport/ews-build/config-template.yaml
    # FIXME: Auto-generate this list https://bugs.webkit.org/show_bug.cgi?id=195640
    # Bubbles are displayed in this order.
    ALL_QUEUES = ['style', 'ios', 'ios-sim-cmake', 'mac', 'mac-cmake-debug', 'mac-swift', 'vision', 'vision-sim', 'tv', 'watch', 'watch-sim', 'gtk', 'wpe', 'gtk3-gcc', 'playstation', 'win', 'win-tests',
                  'ios-cmake-wk2', 'ios-cmake-wk2-wpt', 'mac-wk2', 'mac-wk2-stress', 'mac-intel-wk2', 'mac-cmake-debug-wk2', 'mac-swift-wk2', 'mac-safer-cpp', 'mac-site-isolation', 'mac-webdriver', 'ios-safer-cpp', 'vision-wk2', 'gtk-wk2', 'wpe-wk2', 'api-ios-cmake', 'api-mac',
                  'api-mac-cmake-debug', 'api-gtk', 'api-wpe', 'bindings', 'jsc-x86-64', 'jsc-debug-arm64', 'jsc-wpe', 'webkitperl', 'webkitpy', 'services']

    DAYS_TO_HIDE_BUBBLE = 7
    BUILDER_ICON = u'\U0001f6e0'
    TESTER_ICON = u'\U0001f9ea'
    BUILD_RETRY_MSG = 'retrying build'
    NO_RELEVANT_CHANGES_MESSAGE = "Skipped: this PR doesn't change any files relevant to this queue."
    UNTESTED_BRANCH_RE = re.compile(r"Changes to '.*' are not tested|Skipping as PR \d+ targets (the )?'.*' (feature )?branch")
    # From CheckEquivalentBuild in ews-build, when a push only changed commit messages or comments.
    ALREADY_PASSED = 'which already passed'

    @classmethod
    def is_skipped_for_no_relevant_changes(cls, build):
        return build.result == Buildbot.SKIPPED and "doesn't have relevant changes" in (build.state_string or '')

    @classmethod
    def is_skipped_for_untested_branch(cls, build):
        return build.result == Buildbot.SKIPPED and bool(cls.UNTESTED_BRANCH_RE.match(build.state_string or ''))

    @classmethod
    def is_skipped_for_equivalent_change(cls, build):
        return build.result == Buildbot.SKIPPED and cls.ALREADY_PASSED in (build.state_string or '')

    @classmethod
    def equivalent_change_message(cls, build):
        return f'Skipped: {build.state_string}.'

    @classmethod
    def has_retry_message(cls, message):
        return cls.BUILD_RETRY_MSG in (message or '').lower()

    @classmethod
    def _step_sort_key(cls, step):
        uid = step.uid or ''
        suffix = uid.rsplit('_', 1)[-1]
        return (step.started_at or 0, int(suffix) if suffix.isdigit() else 0, uid)

    @classmethod
    def most_recent_failure_message(cls, build):
        for step in sorted(build.step_set.all(), key=cls._step_sort_key, reverse=True):
            state_string = step.state_string or ''
            if step.result == Buildbot.SUCCESS and cls.has_retry_message(state_string):
                return state_string
            if step.result == Buildbot.FAILURE:
                return state_string
        return ''

    @classmethod
    def is_retrying_failure(cls, build, change=None, queue=None, failure_message=None):
        if build.result != Buildbot.FAILURE:
            return False
        if not cls.has_retry_message(build.state_string):
            message = cls.most_recent_failure_message(build) if failure_message is None else failure_message
            if not cls.has_retry_message(message):
                return False
        if change and queue:
            parent_queue = Buildbot.get_parent_queue(queue)
            if parent_queue:
                parent_builds = cls().get_builds_for_queue(change, parent_queue)
                if parent_builds:
                    parent_builds.sort(key=lambda parent: parent.number, reverse=True)
                    latest_parent = parent_builds[0]
                    tester_time = build.complete_at or build.started_at or 0
                    parent_time = latest_parent.complete_at or latest_parent.started_at or 0
                    if parent_time >= tester_time and latest_parent.result not in (None, Buildbot.SUCCESS, Buildbot.WARNINGS, Buildbot.RETRY):
                        return False
        return True

    def _build_bubble(self, change, queue, hide_icons=False):
        bubble = {
            'name': queue,
        }
        is_tester_queue = Buildbot.is_tester_queue(queue)
        is_builder_queue = Buildbot.is_builder_queue(queue)
        if hide_icons == False:
            if is_tester_queue:
                bubble['name'] = StatusBubble.TESTER_ICON + '  ' + bubble['name']
            if is_builder_queue:
                bubble['name'] = StatusBubble.BUILDER_ICON + '  ' + bubble['name']

        builds, is_parent_build = self.get_all_builds_for_queue(change, queue, Buildbot.get_parent_queue(queue))
        build = None
        if builds:
            build = builds[0]
            builds = builds[:10]  # Limit number of builds to display in status-bubble hover over message

        if not build or self.is_skipped_for_untested_branch(build):
            return None

        bubble['url'] = 'https://{}/#/builders/{}/builds/{}'.format(config.BUILDBOT_SERVER_HOST, build.builder_id, build.number)
        builder_full_name = build.builder_name.replace('-', ' ')

        if build.result is None:  # In-progress build
            if self._does_build_contains_any_failed_step(build):
                bubble['state'] = 'provisional-fail'
            else:
                bubble['state'] = 'started'
            bubble['details_message'] = 'Build is in-progress. Recent messages:' + self._steps_messages_from_multiple_builds(builds)
        elif build.result == Buildbot.SUCCESS:
            if is_parent_build:
                if change.created < (timezone.now() - datetime.timedelta(days=StatusBubble.DAYS_TO_HIDE_BUBBLE)):
                    # Do not display bubble for old change for which no build has been reported on given queue.
                    # Most likely the change would never be processed on this queue, since either the queue was
                    # added after the change was submitted, or build request for that change was cancelled.
                    return None
                bubble['state'] = 'started'
                bubble['details_message'] = 'Waiting to run tests.'
                queue_full_name = Buildbot.queue_name_by_shortname_mapping.get(queue)
                if queue_full_name:
                    bubble['url'] = 'https://{}/#/builders/{}'.format(config.BUILDBOT_SERVER_HOST, queue_full_name)
                    builder_full_name = queue_full_name.replace('-', ' ')
            else:
                bubble['state'] = 'pass'
                if is_builder_queue and is_tester_queue:
                    bubble['details_message'] = 'Built successfully and passed tests'
                elif is_builder_queue:
                    bubble['details_message'] = 'Built successfully'
                elif is_tester_queue:
                    if queue == 'style':
                        bubble['details_message'] = 'Passed style check'
                    else:
                        bubble['details_message'] = 'Passed tests'
                else:
                    bubble['details_message'] = 'Pass'
        elif build.result == Buildbot.WARNINGS:
            bubble['state'] = 'pass'
            bubble['details_message'] = 'Warning' + self._steps_messages_from_multiple_builds(builds)
        elif build.result == Buildbot.FAILURE:
            bubble['state'] = 'fail'
            bubble['details_message'] = self._most_recent_failure_message(build)
            if StatusBubble.is_retrying_failure(build, change=change, queue=queue, failure_message=bubble['details_message']):
                bubble['state'] = 'provisional-fail'
                if not StatusBubble.has_retry_message(bubble['details_message']) and StatusBubble.has_retry_message(build.state_string):
                    bubble['details_message'] = build.state_string
        elif build.result == Buildbot.SKIPPED:
            bubble['state'] = 'skipped'
            if self.is_skipped_for_no_relevant_changes(build):
                bubble['details_message'] = StatusBubble.NO_RELEVANT_CHANGES_MESSAGE
            elif self.is_skipped_for_equivalent_change(build):
                bubble['details_message'] = self.equivalent_change_message(build)
            else:
                bubble['details_message'] = 'The change is no longer eligible for processing.'

            if len(builds) > 1:
                bubble['details_message'] += '\nSome messages were logged while the change was still eligible:'
                bubble['details_message'] += self._steps_messages_from_multiple_builds(builds)

        elif build.result == Buildbot.EXCEPTION:
            bubble['state'] = 'error'
            bubble['details_message'] = 'An unexpected error occured. Recent messages:' + self._steps_messages_from_multiple_builds(builds)
        elif build.result == Buildbot.RETRY:
            bubble['state'] = 'provisional-fail'
            bubble['details_message'] = 'Build is being retried. Recent messages:' + self._steps_messages_from_multiple_builds(builds)
        elif build.result == Buildbot.CANCELLED:
            bubble['state'] = 'cancelled'
            bubble['details_message'] = 'Build was cancelled. Recent messages:' + self._steps_messages_from_multiple_builds(builds)
        else:
            bubble['state'] = 'error'
            bubble['details_message'] = 'An unexpected error occured. Recent messages:' + self._steps_messages_from_multiple_builds(builds)

        if 'details_message' in bubble:
            bubble['details_message'] = builder_full_name + '\n\n' + bubble['details_message']
            os_details = self.get_os_details(build)
            timestamp = self.get_build_timestamp(build)
            if os_details:
                bubble['details_message'] += '\n\n' + os_details + '\n' + timestamp
            else:
                bubble['details_message'] += '\n\n' + timestamp

        return bubble

    def get_os_details(self, build):
        for step in build.step_set.all():
            if step.state_string.startswith('OS:'):
                return step.state_string
        return ''

    def get_build_timestamp(self, build):
        if build.complete_at:
            return self._iso_time(build.complete_at)

        recent_build_step = build.step_set.last()
        if recent_build_step:
            return self._iso_time(recent_build_step.started_at)

        return self._iso_time(build.started_at)

    def _iso_time(self, time):
        return '[[' + datetime.datetime.fromtimestamp(time).isoformat() + 'Z]]'

    def _steps_messages(self, build):
        return '\n'.join([step.state_string for step in build.step_set.all().order_by('uid')])

    def _steps_messages_from_multiple_builds(self, builds):
        message = ''
        for build in reversed(builds):
            message += '\n\n' + self._steps_messages(build)
        return message

    def _does_build_contains_any_failed_step(self, build):
        for step in build.step_set.all():
            if step.result and step.result != Buildbot.SUCCESS and step.result != Buildbot.WARNINGS and step.result != Buildbot.SKIPPED:
                return True
        return False

    def _most_recent_failure_message(self, build):
        return StatusBubble.most_recent_failure_message(build)

    def get_latest_build_for_queue(self, change, queue, parent_queue=None):
        builds, is_parent_build = self.get_all_builds_for_queue(change, queue, parent_queue)
        if not builds:
            return (None, None)
        return (builds[0], is_parent_build)

    def get_all_builds_for_queue(self, change, queue, parent_queue=None):
        builds = self.get_builds_for_queue(change, queue)
        is_parent_build = False
        if not builds and parent_queue:
            builds = self.get_builds_for_queue(change, parent_queue)
            is_parent_build = True
        if not builds:
            return (None, None)
        builds.sort(key=lambda build: build.number, reverse=True)
        return (builds, is_parent_build)

    def get_builds_for_queue(self, change, queue):
        return [build for build in change.build_set.all() if build.builder_display_name == queue]

    def _build_bubbles_for_change(self, change, hide_icons=False):
        if not change:
            return None

        bubbles = []
        for queue in StatusBubble.ALL_QUEUES:
            bubble = self._build_bubble(change, queue, hide_icons)
            if bubble:
                bubbles.append(bubble)

        if change.sent_to_commit_queue:
            if not change.sent_to_buildbot:
                hide_icons = True
            cq_bubble = self._build_bubble(change, 'commit', hide_icons)
            if cq_bubble:
                bubbles.insert(0, cq_bubble)

        return bubbles

    @xframe_options_exempt
    def get(self, request, change_id):
        hide_icons = request.GET.get('hide_icons', False)
        change = Change.get_change(change_id)
        bubbles = self._build_bubbles_for_change(change, hide_icons)

        template_values = {
            'bubbles': bubbles,
        }
        return render(request, 'statusbubble.html', template_values)
