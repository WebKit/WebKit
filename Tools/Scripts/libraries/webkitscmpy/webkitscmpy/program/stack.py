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

from argparse import ArgumentParser, Namespace
from typing import Any

from .command import Command

from webkitbugspy import Tracker
from webkitcorepy import run
from webkitscmpy import local, log, remote


class Stack(Command):
    name = 'stack'
    help = 'Manage a stack of dependent development branches'

    PARENT_KEY = 'stack-parent'
    BASE_KEY = 'stack-base'
    HEADER = 'Stack, bottom first:'

    @classmethod
    def parser(cls, parser: ArgumentParser, loggers: list[Any] | None = None) -> None:
        parser.add_argument(
            '--on', '--stacked-on',
            dest='stacked_on', type=str, default=None,
            help='Stack the current development branch on the provided branch pull-request or issue',
        )
        parser.add_argument(
            '--unstack',
            dest='unstack', action='store_true', default=False,
            help='Forget which branch the current development branch is stacked on',
        )

    @classmethod
    def key_for(cls, branch: str, key: str) -> str:
        return f'branch.{branch}.{key}'

    @classmethod
    def recorded_parent(cls, git: local.Git, branch: str | None) -> str | None:
        if not branch:
            return None
        candidate = git.config().get(cls.key_for(branch, cls.PARENT_KEY))
        return None if not candidate or candidate == branch else candidate

    @classmethod
    def parent(cls, git: local.Git, branch: str | None) -> str | None:
        if not (candidate := cls.recorded_parent(git, branch)):
            return None
        if candidate not in git.branches_for(remote=False, cached=True):
            log.warning(f"'{branch}' is stacked on '{candidate}' which no longer exists in this checkout. Run 'git-webkit stack --unstack' to forget it")
            return None
        return candidate

    @classmethod
    def _children(cls, git: local.Git, branch: str) -> list[str]:
        prefix, suffix = 'branch.', f'.{cls.PARENT_KEY}'
        return sorted(
            key[len(prefix):-len(suffix)] for key, value in git.config().items()
            if value == branch and key.startswith(prefix) and key.endswith(suffix)
            and cls.parent(git, key[len(prefix):-len(suffix)]) == branch
        )

    @classmethod
    def _ancestors(cls, git: local.Git, branch: str) -> list[str] | None:
        result: list[str] = []
        candidate: str | None = branch
        while candidate := cls.parent(git, candidate):
            if candidate == branch or candidate in result:
                sys.stderr.write(f"'{candidate}' is part of a cycle of stacked branches\n")
                return None
            result.append(candidate)
        return result[::-1]

    @classmethod
    def _descendants(cls, git: local.Git, branch: str) -> list[str] | None:
        result: list[str] = []
        pending = list(reversed(cls._children(git, branch)))
        while pending:
            candidate = pending.pop()
            if candidate == branch or candidate in result:
                sys.stderr.write(f"'{candidate}' is part of a cycle of stacked branches\n")
                return None
            result.append(candidate)
            pending.extend(reversed(cls._children(git, candidate)))
        return result

    @classmethod
    def members(cls, git: local.Git, branch: str) -> list[str] | None:
        if (below := cls._ancestors(git, branch)) is None:
            return None
        root = below[0] if below else branch
        if (above := cls._descendants(git, root)) is None:
            return None
        return [root] + above

    @classmethod
    def describe(cls, git: local.Git, branch: str) -> list[str] | None:
        if (members := cls.members(git, branch)) is None:
            return None
        if len(members) < 2:
            return []

        depth: dict[str | None, int] = {}
        lines = [cls.HEADER]
        for member in members:
            depth[member] = depth.get(cls.parent(git, member), -1) + 1
            described = ' (current)' if member == branch else ''
            lines.append(f"{'    ' * depth[member]}- {member}{described}")
        return lines

    @classmethod
    def pull_request_number(cls, argument: str) -> int | None:
        from .review import Review

        for regex in [Review.PR_RE, *Review.PR_URL_RES]:
            if match := regex.match(argument):
                return int(match.group('number'))
        return None

    @classmethod
    def _branch_for_pull_request(cls, git: local.Git, number: int) -> str | None:
        remote_repo = git.remote(name=git.default_remote)
        if not remote_repo or not remote_repo.pull_requests:
            return None
        pull_request = remote_repo.pull_requests.get(number)
        return pull_request.head if pull_request else None

    @classmethod
    def _branch_for_issue(cls, git: local.Git, argument: str) -> str | None:
        from .branch import Branch

        tracker = Tracker.instance()
        issue = tracker.issue(int(argument)) if argument.isnumeric() and tracker else Tracker.from_string(argument)
        if not issue:
            return None
        matches = [
            candidate for candidate in sorted(git.branches_for(remote=False))
            if git.dev_branches.match(candidate) and Branch.branch_matches_issue(git, candidate, issue)
        ]
        if len(matches) > 1:
            sys.stderr.write(f"'{argument}' matches multiple branches: {', '.join(matches)}\n")
            return None
        return matches[0] if matches else None

    @classmethod
    def resolve(cls, git: local.Git, argument: str, branch: str | None = None) -> str | None:
        from .branch import Branch

        branches = git.branches_for(remote=False)
        candidate = argument if argument in branches else Branch.normalize_branch_name(argument, repository=git)
        if candidate not in branches and not argument.isnumeric() and (number := cls.pull_request_number(argument)) is not None:
            candidate = cls._branch_for_pull_request(git, number) or candidate
        if candidate not in branches:
            candidate = cls._branch_for_issue(git, argument) or candidate

        if candidate not in branches:
            sys.stderr.write(f"Could not find '{argument}' as a branch, pull-request or issue in this checkout\n")
            return None
        if not git.dev_branches.match(candidate):
            sys.stderr.write(f"'{candidate}' is not a development branch, a branch cannot be stacked on it\n")
            return None
        if candidate == branch:
            sys.stderr.write(f"'{branch}' cannot be stacked on itself\n")
            return None
        return candidate

    @classmethod
    def sits_on(cls, git: local.Git, branch: str, parent: str) -> bool:
        return not run([git.executable(), 'merge-base', '--is-ancestor', parent, branch], cwd=git.root_path, capture_output=True).returncode

    @classmethod
    def stack_on(cls, git: local.Git, branch: str, parent: str) -> int:
        if (descendants := cls._descendants(git, branch)) is None or cls._ancestors(git, parent) is None:
            return 1
        if parent in descendants:
            sys.stderr.write(f"'{parent}' is stacked on '{branch}', stacking '{branch}' on it would create a cycle\n")
            return 1

        recorded_base = git.config().get(cls.key_for(branch, cls.BASE_KEY))
        if cls.recorded_parent(git, branch) == parent and recorded_base and cls.sits_on(git, branch, recorded_base):
            base: str | None = recorded_base
        elif cls.sits_on(git, branch, parent):
            base = git.commit(branch=parent, include_log=False, include_identifier=False).hash
        else:
            result = run([git.executable(), 'merge-base', parent, branch], cwd=git.root_path, capture_output=True, encoding='utf-8')
            if result.returncode:
                sys.stderr.write(f"Failed to find where '{branch}' and '{parent}' diverged\n")
                return 1
            base = result.stdout.strip()
            log.warning(f"'{branch}' does not contain '{parent}', it is recorded as stacked but has not been rebased")
        for key, value in ((cls.PARENT_KEY, parent), (cls.BASE_KEY, base)):
            if run([git.executable(), 'config', cls.key_for(branch, key), value], cwd=git.root_path, capture_output=True).returncode:
                sys.stderr.write(f"Failed to record that '{branch}' is stacked on '{parent}'\n")
                return 1
        git.config(cached=False)
        return 0

    @classmethod
    def refuse_if_stacked(cls, git: local.Git, branch: str | None) -> int:
        if not (parent := cls.parent(git, branch)):
            return 0
        sys.stderr.write(f"'{branch}' is stacked on '{parent}', uploading a stacked branch is not supported yet\n")
        sys.stderr.write(f"Run 'git-webkit stack --unstack' to upload it together with '{parent}'\n")
        return 1

    @classmethod
    def unstack(cls, git: local.Git, branch: str) -> int:
        for key in (cls.PARENT_KEY, cls.BASE_KEY):
            if git.config().get(cls.key_for(branch, key)) and run(
                [git.executable(), 'config', '--unset', cls.key_for(branch, key)], cwd=git.root_path, capture_output=True,
            ).returncode:
                sys.stderr.write(f"Failed to forget which branch '{branch}' is stacked on\n")
                return 1
        git.config(cached=False)
        return 0

    @classmethod
    def main(cls, args: Namespace, repository: local.Scm | remote.Scm | None, **kwargs: Any) -> int:
        if not isinstance(repository, local.Git):
            sys.stderr.write(f"Can only '{cls.name}' on a native Git repository\n")
            return 1

        branch = repository.branch
        if not branch:
            sys.stderr.write('HEAD is not on a branch so it cannot be part of a stack\n')
            return 1
        if args.stacked_on and args.unstack:
            sys.stderr.write(f"Cannot both set and unset the branch '{branch}' is stacked on\n")
            return 1

        if args.stacked_on:
            if not repository.dev_branches.match(branch):
                sys.stderr.write(f"'{branch}' is not a development branch, it cannot be stacked on another branch\n")
                return 1
            if not (parent := cls.resolve(repository, args.stacked_on, branch=branch)):
                return 1
            if cls.stack_on(repository, branch, parent):
                return 1
            print(f"'{branch}' is stacked on '{parent}'")
            return 0

        if args.unstack:
            if cls.unstack(repository, branch):
                return 1
            print(f"'{branch}' is no longer stacked on another branch")
            return 0

        if (lines := cls.describe(repository, branch)) is None:
            return 1
        if not lines:
            print(f"'{branch}' is not part of a stack")
            return 0
        print('\n'.join(lines))
        return 0
