# Copyright (C) 2020-2026 Apple Inc. All rights reserved.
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

import logging

from django.http import JsonResponse
from django.views import View
from ews.common.buildbot import Buildbot
from ews.models.change import Change
from ews.views.statusbubble import StatusBubble
import ews.config as config

_log = logging.getLogger(__name__)

class Status(View):
    def _build_status(self, change, queue):
        build, is_parent_build = StatusBubble().get_latest_build_for_queue(change, queue, Buildbot.get_parent_queue(queue))
        # A tester never starts when its build is skipped, so it has no build of its own to report.
        if not build or (is_parent_build and build.result != Buildbot.SKIPPED):
            return {}

        state = Buildbot.RETRY if StatusBubble.is_retrying_failure(build, change=change, queue=queue) else build.result
        return {
            'state': state,
            'url': 'https://{}/#/builders/{}/builds/{}'.format(config.BUILDBOT_SERVER_HOST, build.builder_id, build.number),
            'timestamp': build.complete_at,
        }

    def _build_statuses_for_change(self, change):
        if not change:
            return {}

        statuses = {}
        for queue in StatusBubble.ALL_QUEUES:
            status = self._build_status(change, queue)
            if status:
                statuses[queue] = status

        if change.sent_to_commit_queue:
            cq_status = self._build_status(change, 'commit')
            if cq_status:
                statuses['commit'] = cq_status

        return statuses

    def get(self, request, change_id):
        change = Change.get_change(change_id)
        if not change:
            _log.info('No change found for id: {}'.format(change_id))
        response_data = self._build_statuses_for_change(change)
        return JsonResponse(response_data)
