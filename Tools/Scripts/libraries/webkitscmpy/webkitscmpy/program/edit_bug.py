# Copyright (C) 2026 Apple Inc. All rights reserved.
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
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS "AS IS" AND
# ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
# ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
# SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
# CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
# OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
from __future__ import annotations

import sys
from typing import TYPE_CHECKING, Any

from .command import Command

from webkitbugspy import Issue, Tracker

if TYPE_CHECKING:
    from argparse import ArgumentParser, Namespace
    from logging import Logger, RootLogger


class EditBug(Command):
    name = 'edit-bug'
    aliases = []
    help = 'Edit an existing bug on the configured bug tracker'

    @classmethod
    def parser(cls, parser: ArgumentParser, loggers: list[RootLogger | Logger] | None = None) -> None:
        parser.add_argument(
            'bug', type=str,
            help='Bug ID or URL',
        )
        parser.add_argument(
            '--title', dest='title', type=str, required=True,
            help='New bug title/summary',
        )

    @classmethod
    def issue_for(cls, bug: str) -> Issue | None:
        if bug.isdigit():
            tracker = Tracker.instance()
            return tracker.issue(int(bug)) if tracker else None
        return Tracker.from_string(bug)

    @classmethod
    def main(cls, args: Namespace, repository: Any, **kwargs: Any) -> int:
        issue = cls.issue_for(args.bug)
        if not issue:
            sys.stderr.write("Could not find bug '{}'\n".format(args.bug))
            return 1

        credentials = getattr(issue.tracker, 'credentials', None)
        if credentials:
            credentials(required=True, validate=True)

        try:
            result = issue.set_title(args.title)
        except (TypeError, ValueError) as e:
            sys.stderr.write("Failed to change title: {}\n".format(e))
            return 1
        if not result:
            sys.stderr.write("Failed to change title of {}\n".format(issue.link))
            return 1

        print('Changed title of {} to "{}"'.format(issue.link, args.title))
        return 0
