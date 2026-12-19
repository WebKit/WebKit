# Copyright (C) 2020-2023 Apple Inc. All rights reserved.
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

import calendar
import os
import re
import sys
import time
from typing import IO, TYPE_CHECKING, Any, Iterable, Iterator

from collections import defaultdict
from datetime import datetime
from webkitbugspy import User
from webkitbugspy.github import Tracker
from webkitcorepy import decorators, string_utils, CallByNeed
from webkitscmpy import Commit, Contributor, PullRequest
from webkitscmpy.remote.scm import Scm
from xml.dom import minidom

if TYPE_CHECKING:
    from webkitscmpy import CommitClassifier
    # Inside GitHub.PRGenerator, 'PullRequest' names the method that constructs pull-requests.
    from webkitscmpy.pull_request import PullRequest as PullRequestType

requests = CallByNeed(lambda: __import__('requests'))
HTTPBasicAuth = CallByNeed(lambda: __import__('requests.auth', fromlist=['HTTPBasicAuth']).HTTPBasicAuth)


class GitHub(Scm):
    URL_RE = re.compile(r'\Ahttps?://github.(?P<domain>\S+)/(?P<owner>\S+)/(?P<repository>\S+)\Z')
    ACCEPT_HEADER = Tracker.ACCEPT_HEADER
    KNOWN_400_MESSAGES = [
        'No commit found for SHA',
    ]
    DIFF_HEADER = 'application/vnd.github.diff'

    class PRGenerator(Scm.PRGenerator):
        SUPPORTS_DRAFTS = True
        SUPPORTS_HIDING_COMMENTS = True
        repository: GitHub

        # 'data' is a pull-request's JSON, from either the REST or the GraphQL API.
        def PullRequest(self, data: Any) -> PullRequestType | None:
            if not data:
                return None
            issue_ref = data.get('_links', {}).get('issue', {}).get('href')
            # We can construct an issue ref given the url and PR number
            if issue_ref:
                issue = self.repository.tracker.from_string(issue_ref)
            else:
                issue = self.repository.tracker.issue(data['number'])

            return PullRequest(
                number=data['number'],
                title=data.get('title'),
                body=data.get('body'),
                author=self.repository.contributors.create((data.get('user') or data.get('author'))['login']),
                head=(data.get('head') or {}).get('ref', data.get('headRefName')),
                hash=(data.get('head') or {}).get('sha') or ((data.get('headRef') or {}).get('target') or {}).get('oid'),
                base=(data.get('base') or {}).get('ref', data.get('baseRefName')),
                opened=dict(
                    open=True,
                    closed=False,
                    merged=False,
                ).get(data.get('state').lower(), None),
                merged=data.get('merged', False),
                generator=self,
                metadata=dict(
                    issue=issue,
                    full_name=((data.get('head') or {}).get('repo') or {}).get('full_name') or (data.get('headRepository') or {}).get('nameWithOwner')
                ), url='{}/pull/{}'.format(self.repository.url, data['number']),
                draft=data.get('draft', data.get('isDraft', False)),
            )

        def get(self, number: int) -> PullRequestType | None:
            return self.PullRequest(self.repository.request('pulls/{}'.format(int(number))))

        def find(self, opened: bool | None = True, head: str | None = None, base: str | None = None) -> Iterator[PullRequestType]:
            assert opened in (True, False, None)

            search = 'repo:{}/{} is:pr'.format(self.repository.owner, self.repository.name)
            if head:
                search += ' head:{}'.format(head)
            if base:
                search += ' base:{}'.format(base)
            if opened is not None:
                search += ' is:open' if opened else ' is:closed'

            data = self.repository.graphql('''query {{
  search(query: "{}", type: ISSUE, last: 100) {{
    edges {{
      node {{
        ... on PullRequest {{
          number
          state
          title
          body
          isDraft
          author {{
            login
          }}
          baseRefName
          headRefName
          headRef {{
            target {{
              oid
            }}
          }}
          headRepository {{
            nameWithOwner
          }}
        }}
      }}
    }}
  }}
}}'''.format(search)
            )
            if not data:
                return

            for node in data.get('data', {}).get('search', {}).get("edges", []):
                nodeData = node.get('node')
                if not nodeData:
                    continue
                pull_request = self.PullRequest(nodeData)
                assert pull_request is not None
                yield pull_request
            return

        def create(
            self, head: str, title: str, body: str | None = None, commits: list[Commit] | None = None,
            base: str | None = None, draft: bool | None = None, head_repo: str | None = None,
        ) -> PullRequestType | None:
            draft = False if draft is None else draft
            for key, value in dict(head=head, title=title).items():
                if not value:
                    raise ValueError("Must define '{}' when creating pull-request".format(key))

            if ':' not in head and not head_repo:
                user, _ = self.repository.credentials(required=True)
                head = '{}:{}'.format(user, head)
            url = '{api_url}/repos/{owner}/{name}/pulls'.format(
                api_url=self.repository.api_url,
                owner=self.repository.owner,
                name=self.repository.name,
            )
            params = dict(
                title=title,
                body=PullRequest.create_body(body, commits),
                base=base or self.repository.default_branch,
                head=head,
                draft=draft,
            )
            if head_repo:
                # If specifying a PR from an inter-organization fork, head=branch, head_repo=fork_owner/fork_name
                params['head_repo'] = head_repo
            response = self.repository.session.post(
                url, auth=HTTPBasicAuth(*self.repository.credentials(required=True)),
                headers=dict(Accept=self.repository.ACCEPT_HEADER),
                json=params,
            )
            if response.status_code == 422:
                sys.stderr.write(self.repository.tracker.parse_error(Tracker.decode_json(response)))
                return None
            if response.status_code // 100 != 2:
                sys.stderr.write("Request to '{}' returned status code '{}'\n".format(url, response.status_code))
                sys.stderr.write(self.repository.tracker.parse_error(Tracker.decode_json(response)))
                sys.stderr.write(Tracker.api_error_hint(response))
                return None
            result = self.PullRequest(response.json())
            assert result is not None and result._metadata is not None

            issue = result._metadata.get('issue')
            if not issue or not issue.tracker or not issue.assign(issue.tracker.me()):
                sys.stderr.write("Failed to assign '{}' to '{}'\n".format(result, user))
            return result

        def update(
            self, pull_request: PullRequestType, head: str | None = None, title: str | None = None, body: str | None = None,
            commits: list[Commit] | None = None, base: str | None = None, opened: bool | None = None, draft: bool | None = None,
        ) -> PullRequestType | None:
            if not isinstance(pull_request, PullRequest):
                raise ValueError("Expected 'pull_request' to be of type '{}' not '{}'".format(PullRequest, type(pull_request)))
            if head is not None and head != pull_request.head:
                raise ValueError(f"GitHub does not support updating the head branch of a pull request (requested: {pull_request.head} to {head})")
            if not any((title, body, commits, base)) and opened is None:
                raise ValueError('No arguments to update pull-request provided')
            if draft is not None:
                sys.stderr.write('GitHub does not allow editing draft state via API\n')

            user, _ = self.repository.credentials(required=True)
            updates = dict(
                title=title or pull_request.title,
                base=base or pull_request.base,
            )
            if body or commits:
                updates['body'] = PullRequest.create_body(body, commits)
            if opened is not None:
                updates['state'] = 'open' if opened else 'closed'
            url = '{api_url}/repos/{owner}/{name}/pulls/{number}'.format(
                api_url=self.repository.api_url,
                owner=self.repository.owner,
                name=self.repository.name,
                number=pull_request.number,
            )
            response = self.repository.session.post(
                url, auth=HTTPBasicAuth(*self.repository.credentials(required=True)),
                headers=dict(Accept=self.repository.ACCEPT_HEADER),
                json=updates,
            )
            if response.status_code == 422:
                sys.stderr.write(self.repository.tracker.parse_error(Tracker.decode_json(response)))
                pull_request._opened = False
                return pull_request
            if response.status_code // 100 != 2:
                sys.stderr.write("Request to '{}' returned status code '{}'\n".format(url, response.status_code))
                sys.stderr.write(self.repository.tracker.parse_error(Tracker.decode_json(response)))
                sys.stderr.write(Tracker.api_error_hint(response))
                return None
            data = response.json()

            pull_request.title = data.get('title', pull_request.title)
            if data.get('body'):
                pull_request.body, pull_request.commits = pull_request.parse_body(data.get('body'))
            if data.get('user', {}).get('login'):
                pull_request.author = self.repository.contributors.create(data['user']['login'])
            pull_request.head = data.get('head', {}).get('displayId', pull_request.base)
            pull_request.base = data.get('base', {}).get('displayId', pull_request.base)
            pull_request._opened = dict(
                open=True,
                closed=False,
                merged=False,
            ).get(data.get('state'), None)
            pull_request.generator = self
            issue_ref = data.get('_links', {}).get('issue', {}).get('href')
            pull_request._metadata = dict(
                issue=self.repository.tracker.from_string(issue_ref) if issue_ref else None,
            )

            assignees = [node.get('login') for node in data.get('assignees', []) if node.get('login')]
            if user not in assignees:
                issue = pull_request._metadata.get('issue')
                if not issue or not issue.tracker or not issue.assign(issue.tracker.me()):
                    sys.stderr.write("Failed to assign '{}' to '{}'\n".format(pull_request, user))

            return pull_request

        def _contributor(self, username: str) -> Contributor:
            result = self.repository.contributors.get(username, None)
            if result:
                return result

            found = self.repository.tracker.user(username=username)
            if found:
                result = self.repository.contributors.create(found.name, found.email)
            else:
                result = self.repository.contributors.create(username)
            assert result is not None
            result.github = username
            self.repository.contributors[username] = result
            return result

        def reviewers(self, pull_request: PullRequestType) -> PullRequestType:
            response = self.repository.request('pulls/{}/requested_reviewers'.format(pull_request.number))
            pull_request._reviewers = [self._contributor(user['login']) for user in response.get('users', [])]
            pull_request._approvers = []
            pull_request._blockers = []

            state_for: dict[Contributor, str | None] = {}
            for review in self.repository.request('pulls/{}/reviews'.format(pull_request.number)):
                state_for[self._contributor(review['user']['login'])] = review.get('state')

            needs_status = Contributor.REVIEWER in self.repository.contributors.statuses
            for contributor, status in state_for.items():
                pull_request._reviewers.append(contributor)
                if status == 'APPROVED' and (not needs_status or contributor.status == Contributor.REVIEWER):
                    pull_request._approvers.append(contributor)
                elif status == 'CHANGES_REQUESTED':
                    pull_request._blockers.append(contributor)

            pull_request._reviewers = sorted(pull_request._reviewers)
            return pull_request

        def comment(self, pull_request: PullRequestType, content: str) -> None:
            assert pull_request._metadata is not None
            issue = pull_request._metadata.get('issue')
            if not issue:
                old = pull_request
                refreshed = self.get(old.number)
                assert refreshed is not None
                pull_request = refreshed
                pull_request._reviewers = old._reviewers
                pull_request._approvers = old._approvers
                pull_request._blockers = old._blockers
                assert pull_request._metadata is not None
                issue = pull_request._metadata.get('issue')
            if not issue:
                raise self.repository.Exception('Failed to find issue underlying pull-request')
            issue.add_comment(content)

        def comments(self, pull_request: PullRequestType) -> Iterator[PullRequestType.Comment]:
            assert pull_request._metadata is not None
            issue = pull_request._metadata.get('issue')
            if not issue:
                old = pull_request
                refreshed = self.get(old.number)
                assert refreshed is not None
                pull_request = refreshed
                pull_request._reviewers = old._reviewers
                pull_request._approvers = old._approvers
                pull_request._blockers = old._blockers
                assert pull_request._metadata is not None
                issue = pull_request._metadata.get('issue')
            if not issue:
                raise self.repository.Exception('Failed to find issue underlying pull-request')
            for comment in issue.comments:
                yield PullRequest.Comment(
                    author=self._contributor(comment.user.username),
                    timestamp=comment.timestamp,
                    content=comment.content,
                )

        def hide_outdated_comments(self, pull_request: PullRequestType, head: str, authors: list[str]) -> int | None:
            # Hiding comments is only supported by GitHub's GraphQL API
            response = self.repository.graphql('''query {{
  repository(owner: "{}", name: "{}") {{
    pullRequest(number: {}) {{
      comments(last: 100) {{
        nodes {{
          id
          author {{
            login
          }}
          body
          isMinimized
          viewerCanMinimize
        }}
      }}
    }}
  }}
}}'''.format(self.repository.owner, self.repository.name, pull_request.number))
            data = ((response or {}).get('data') or {}).get('repository') or {}
            if not data.get('pullRequest'):
                return None

            outdated = []
            for comment in data['pullRequest']['comments']['nodes']:
                if comment['isMinimized'] or (comment.get('author') or {}).get('login') not in authors:
                    continue
                hashes = [match.group('hash') for match in self.repository._hash_link_re.finditer(comment['body'])]
                if hashes and not any(head.startswith(hash) for hash in hashes):
                    outdated.append(comment)
            if not outdated:
                return 0

            ids = [comment['id'] for comment in outdated if comment['viewerCanMinimize']]
            if not ids:
                return None

            response = self.repository.graphql('mutation {{\n{}\n}}'.format('\n'.join(
                '  comment{}: minimizeComment(input: {{subjectId: "{}", classifier: OUTDATED}}) {{ clientMutationId }}'.format(index, id)
                for index, id in enumerate(ids)
            )))
            hidden = sum(1 for result in ((response or {}).get('data') or {}).values() if result)
            return hidden or None

        HUNK_HEADER_RE = re.compile(r'^@@ -\d+(?:,\d+)? \+(?P<new_start>\d+)(?:,\d+)? @@')

        @classmethod
        def _line_to_position_map(cls, diff_text_lines: list[str] | None) -> dict[str, dict[int, int]]:
            # Build a map of (file, new-file line number) -> position within the diff
            # we fetched, matching how insert_diff_comments counts line positions.
            # GitHub's reported comment position is computed against a diff that can
            # differ from what 'application/vnd.github.diff' returns (e.g. base SHA
            # vs merge base), so we translate using the line number GitHub reports
            # for the comment instead of trusting its position.
            result: defaultdict[str, dict[int, int]] = defaultdict(dict)
            file = None
            count = 0
            new_line = None
            for line in diff_text_lines or []:
                if line.startswith('+++ b/'):
                    file = line.split('/', 1)[-1]
                    count = -1
                    new_line = None
                elif file and line.startswith('@@'):
                    match = cls.HUNK_HEADER_RE.match(line)
                    if match:
                        new_line = int(match.group('new_start')) - 1
                elif file and new_line is not None:
                    if line.startswith('+') or line.startswith(' '):
                        new_line += 1
                        result[file][new_line] = count
                count += 1
            return result

        # Values are lists of comment IDs if 'ids' is set, and lists of comment bodies if not.
        def _diff_comments(self, pull_request: PullRequestType, ids: bool = False, diff_text_lines: list[str] | None = None) -> dict[str, dict[int | None, list[Any]]]:
            if diff_text_lines is None:
                response = self.repository.request('pulls/{}'.format(pull_request.number), headers=dict(Accept=self.repository.DIFF_HEADER))
                if response.status_code // 100 == 2:
                    diff_text_lines = response.text.splitlines()
                else:
                    diff_text_lines = []
            line_to_position = self._line_to_position_map(diff_text_lines)

            comment_lines: dict[str, dict[int | None, list[Any]]] = defaultdict(lambda: defaultdict(list))
            for comment in self.repository.request('pulls/{}/comments'.format(pull_request.number)):
                id = comment.get('id', None)
                path = comment.get('path', None)
                if not id or not path:
                    continue
                if comment.get('subject_type') == 'file':
                    position = None
                else:
                    line = comment.get('line')
                    if line is None:
                        line = comment.get('original_line')
                    if line is not None:
                        position = line_to_position.get(path, {}).get(int(line))
                        if position is None:
                            # The commented line is not present in the diff we
                            # fetched (e.g. outdated comment on code that is no
                            # longer in the current diff). Skip.
                            continue
                    else:
                        # No line information (can happen for legacy comments or
                        # mocked data); fall back to the reported position field.
                        raw_position = comment.get('position', None)
                        if comment.get('commit_id') != comment.get('original_commit_id') and raw_position is None:
                            continue
                        position = int(raw_position) if raw_position else None
                if ids:
                    comment_lines[path][position].append(id)
                else:
                    username = (comment.get('user') or {}).get('login') or None
                    body = comment.get('body', '')
                    if username:
                        body = '{}: {}'.format(self._contributor(username), body)
                    comment_lines[path][position].append(body)

            return comment_lines

        def _make_comment(self, pull_request: PullRequestType, kwargs: dict[str, Any]) -> bool:
            url = '{api_url}/repos/{owner}/{name}/pulls/{number}/comments'.format(
                api_url=self.repository.api_url,
                owner=self.repository.owner,
                name=self.repository.name,
                number=pull_request.number,
            )
            response = self.repository.session.post(
                url, auth=HTTPBasicAuth(*self.repository.credentials(required=True)),
                headers=dict(Accept=self.repository.ACCEPT_HEADER),
                json=kwargs,
            )
            if response.status_code // 100 != 2:
                sys.stderr.write("Request to '{}' returned status code '{}'\n".format(url, response.status_code))
                sys.stderr.write(self.repository.tracker.parse_error(Tracker.decode_json(response)))
                sys.stderr.write(Tracker.api_error_hint(response))
                return False
            return True

        def review(
            self, pull_request: PullRequestType, comment: str | None = None, approve: bool | None = None,
            diff_comments: dict[str, dict[int | None, list[str]]] | None = None,
        ) -> PullRequestType | None:
            if not comment and approve is None and not diff_comments:
                raise self.repository.Exception('No review comment or approval provided')

            is_successful = True
            events: dict[bool | None, str] = {
                True: 'APPROVE',
                False: 'REQUEST_CHANGES',
            }
            body: dict[str, Any] = dict(
                event=events.get(approve, 'COMMENT')
            )
            if comment:
                body['body'] = comment

            if diff_comments:
                # Assume that every comment made on the same line as an existing comment
                # is intended as a reply to the existing comment
                existing_comment_ids = self._diff_comments(pull_request, ids=True)
                body['comments'] = []
                for file, line_comments in diff_comments.items():
                    for position, comments in line_comments.items():
                        existing_ids = existing_comment_ids.get(file, {}).get(position, [])
                        if existing_ids:
                            # FIXME: We should allow replies to specific comments
                            is_successful &= self._make_comment(pull_request, dict(
                                in_reply_to=existing_ids[-1],
                                body='\n'.join(comments),
                            ))
                        elif position:
                            body['comments'].append(dict(
                                path=file,
                                body='\n'.join(comments),
                                position=position,
                            ))
                        else:
                            is_successful &= self._make_comment(pull_request, dict(
                                path=file,
                                commit_id=pull_request.hash,
                                body='\n'.join(comments),
                                subject_type='file',
                            ))

                # If all our review feedback is responding to exisitng comments,
                # we won't have anything to post
                if not body['comments']:
                    del body['comments']
                    if body['event'] == 'COMMENT' and not body.get('comment'):
                        return pull_request

            url = '{api_url}/repos/{owner}/{name}/pulls/{number}/reviews'.format(
                api_url=self.repository.api_url,
                owner=self.repository.owner,
                name=self.repository.name,
                number=pull_request.number,
            )
            response = self.repository.session.post(
                url, auth=HTTPBasicAuth(*self.repository.credentials(required=True)),
                headers=dict(Accept=self.repository.ACCEPT_HEADER),
                json=body,
            )

            if response.status_code // 100 != 2:
                sys.stderr.write("Request to '{}' returned status code '{}'\n".format(url, response.status_code))
                sys.stderr.write(self.repository.tracker.parse_error(Tracker.decode_json(response)))
                sys.stderr.write(Tracker.api_error_hint(response))
                return None

            username, _ = self.repository.credentials(required=True)
            assert username is not None
            me = self._contributor(username)
            if approve and pull_request._approvers:
                if me in (pull_request._blockers or []):
                    assert pull_request._blockers is not None
                    pull_request._blockers.remove(me)
                if me not in pull_request._approvers:
                    pull_request._approvers.append(me)
            if approve is False and pull_request._blockers:
                if me in (pull_request._approvers or []):
                    assert pull_request._approvers is not None
                    pull_request._approvers.remove(me)
                if me not in pull_request._blockers:
                    pull_request._blockers.append(me)
            if comment and pull_request._comments:
                pull_request._comments.append(PullRequest.Comment(
                    author=me,
                    timestamp=int(time.time()),
                    content=comment,
                ))

            if is_successful:
                return pull_request
            return None

        def statuses(self, pull_request: PullRequestType) -> Iterator[PullRequestType.Status]:
            statuses = self.repository.request(
                'commits/{ref}/statuses'.format(
                    ref=pull_request.hash,
                )
            )
            for status in statuses or []:
                yield PullRequest.Status(
                    name=status.get('context'),
                    url=status.get('target_url'),
                    status=status.get('state', 'error'),
                    description=status.get('description'),
                )

        # 'diff_comments' is accepted for compatibility with Scm.PRGenerator.diff(), but is unused.
        def diff(
            self, pull_request: PullRequestType, comments: bool = False,
            diff_comments: dict[str, dict[int | None, list[str]]] | None = None,
        ) -> Iterator[str]:
            response = self.repository.request('pulls/{}'.format(pull_request.number), headers=dict(Accept=self.repository.DIFF_HEADER))
            if response.status_code // 100 != 2:
                sys.stderr.write('Failed to retrieve diff of {} with status code {}\n'.format(pull_request, response.status_code))
                return
            diff_text_lines = response.text.splitlines()

            def generator(lines: list[str] = diff_text_lines) -> Iterator[str]:
                for line in lines:
                    yield line

            comment_lines: dict[str, dict[int | None, list[str]]] = defaultdict(lambda: defaultdict(list))
            if comments:
                comment_lines = self._diff_comments(pull_request, diff_text_lines=diff_text_lines)

            for line in self.repository.insert_diff_comments(generator, comments=comment_lines):
                yield line


    @classmethod
    def is_webserver(cls, url: str) -> bool:
        return True if cls.URL_RE.match(url) else False

    def __init__(
        self, url: str, dev_branches: re.Pattern[str] | None = None, prod_branches: re.Pattern[str] | None = None,
        contributors: Contributor.Mapping | None = None, id: str | None = None, proxies: dict[str, str] | None = None,
        classifier: CommitClassifier | None = None,
    ) -> None:
        match = self.URL_RE.match(url)
        if not match:
            raise self.Exception("'{}' is not a valid GitHub project".format(url))
        self.api_url = 'https://api.github.{}'.format(match.group('domain'))
        self.domain = 'github.{}'.format(match.group('domain'))
        self.owner = match.group('owner')
        self.name = match.group('repository')
        self.session = requests.Session()
        if proxies:
            self.session.proxies = proxies
        self._hash_link_re = re.compile(r'/{owner}/{name}/[^/]*commit[^/]*/(?P<hash>[0-9a-f]+)'.format(
            owner=self.owner,
            name=self.name,
        ))
        self._cached_credentials: tuple[str, str] | None = None

        super(GitHub, self).__init__(
            url,
            dev_branches=dev_branches, prod_branches=prod_branches,
            contributors=contributors,
            id=id or self.name.lower(),
            classifier=classifier,
        )

        self.pull_requests = self.PRGenerator(self)
        users = User.Mapping()
        for contributor in contributors or []:
            if contributor.github:
                users.create(contributor.name, contributor.github, contributor.emails)
        self.tracker = Tracker(url, users=users, session=self.session)

    def credentials(self, required: bool = True, validate: bool = False, save_in_keyring: bool | None = None) -> tuple[str | None, str | None]:
        return self.tracker.credentials(required=required, validate=validate, save_in_keyring=save_in_keyring)

    @property
    def is_git(self) -> bool:
        return True

    def checkout_url(self, ssh: bool = False, http: bool = False) -> str:
        if ssh and http:
            raise ValueError('Cannot specify request both a ssh and http URL')
        if http:
            return 'https://{}/{}/{}.git'.format(self.domain, self.owner, self.name)
        return 'git@{}:{}/{}.git'.format(self.domain, self.owner, self.name)

    # Returns the decoded JSON (paginated lists are concatenated), the response itself if it isn't JSON, or None on failure.
    def request(
        self, path: str | None = None, params: dict[str, Any] | None = None, headers: dict[str, str] | None = None,
        authenticated: bool | None = None, paginate: bool = True, json: dict[str, Any] | None = None, method: str = 'GET',
        endpoint_url: str | None = None, files: Any = None, data: Any = None, stream: bool = False,
    ) -> Any:
        headers = {key: value for key, value in headers.items()} if headers else dict()
        headers['Accept'] = headers.get('Accept', self.ACCEPT_HEADER)

        username, access_token = self.credentials(required=bool(authenticated))
        auth = HTTPBasicAuth(username, access_token) if username and access_token else None
        if authenticated is False:
            auth = None
        if authenticated and not auth:
            raise self.Exception('Request requires authentication, none provided')

        params = {key: value for key, value in params.items()} if params else dict()
        if paginate:
            params['per_page'] = params.get('per_page', 100)
            params['page'] = params.get('page', 1)

        json = {key: value for key, value in json.items()} if json else None

        url = endpoint_url
        if not url:
            url = '{api_url}/repos/{owner}/{name}{path}'.format(
                api_url=self.api_url,
                owner=self.owner,
                name=self.name,
                path='/{}'.format(path) if path else '',
            )
        response = self.session.request(method, url, params=params, json=json, headers=headers, auth=auth, files=files, data=data, stream=stream)
        is_json_response = response.headers.get('Content-Type', '').split(';')[0] in ['application/json', 'text/json']
        if authenticated is None and not auth and response.status_code // 100 == 4:
            return self.request(path=path, params=params, headers=headers, authenticated=True, paginate=paginate, json=json, method=method, endpoint_url=endpoint_url, files=files, data=data, stream=stream)
        if response.status_code not in [200, 201, 204]:
            sys.stderr.write("Request to '{}' returned status code '{}'\n".format(url, response.status_code))
            message = response.json().get('message') if is_json_response else ''
            message_header = message.split(':')[0]
            if message_header in self.KNOWN_400_MESSAGES:
                return None
            if message:
                sys.stderr.write('Message: {}\n'.format(message))
            if auth:
                sys.stderr.write(Tracker.api_error_hint(response))
            return None

        if not is_json_response:
            return response

        result = response.json()

        while paginate and isinstance(response.json(), list) and len(response.json()) == params['per_page']:
            params['page'] += 1
            response = self.session.get(url, params=params, headers=headers, auth=auth)
            if response.status_code != 200:
                raise self.Exception("Failed to assemble pagination requests for '{}', failed on page {}".format(url, params['page']))
            result += response.json()
        return result

    def graphql(self, query: str) -> Any:
        url = '{}/graphql'.format(self.api_url)
        response = self.session.post(
            url, json=dict(query=query),
            auth=HTTPBasicAuth(*self.credentials(required=True)),
        )
        if response.status_code != 200:
            sys.stderr.write("Request to '{}' returned status code '{}'\n".format(url, response.status_code))
            message = Tracker.decode_json(response).get('message')
            if message:
                sys.stderr.write('Message: {}\n'.format(message))
            sys.stderr.write(Tracker.api_error_hint(response))
            return None
        return response.json()

    def _count_for_ref(self, ref: str | None = None) -> tuple[int, str]:
        ref = ref or self.default_branch

        # We need the number of parents a commit has to construct identifiers, which is not something GitHub's
        # API lets us find, although the UI does have the information
        response = self.session.get('{}/tree/{}'.format(self.url, ref))
        if response.status_code != 200:
            raise self.Exception("Failed to query {}'s UI to find the number of parents {} has".format(self.url, ref))

        # This parsing is pretty brittle, but the webpage may not be valid xml
        count = None
        hash = None
        previous = None
        for line in response.text.splitlines():
            match = self._hash_link_re.search(line)
            if match:
                hash = match.group('hash')
            elif 'aria-label="Commits on ' in line:
                # The count is the text of the element on the previous line, like '<strong>1,234</strong>'.
                assert previous is not None
                element = minidom.parseString(previous).documentElement
                assert element is not None and isinstance(element.childNodes[0], minidom.Text)
                count = int(element.childNodes[0].data.replace(',', ''))
                break
            previous = line

        if not hash or not count:
            raise self.Exception("Failed to compute the number of parents to '{}'".format(ref))

        return count, hash

    def _difference(self, reference: str, head: str) -> int:
        response = self.request('compare/{}...{}'.format(reference, head), headers=dict(Accept='application/vnd.github.VERSION.sha'))
        if not response or not response.get('status') in ['diverged', 'ahead', 'behind']:
            raise self.Exception('Failed to request the difference between {} and {}'.format(reference, head))
        return int(response['behind_by' if response.get('status') == 'behind' else 'ahead_by'])

    def _branches_for(self, hash: str) -> list[str]:
        # We need to find the branch that a commit is on. GitHub's UI provides this information, but the only way to
        # retrieve this information via the API would be to check all branches for the commit, so we scrape the UI.
        response = self.session.get('{}/branch_commits/{}'.format(self.url, hash))
        if response.status_code != 200:
            return []

        result: list[str] = []
        for line in response.text.splitlines():
            if 'class="branch"' not in line:
                continue
            # Each branch is the text of a link, like '<li class="branch"><a href="...">main</a></li>'.
            element = minidom.parseString(line).documentElement
            assert element is not None and isinstance(element.childNodes[0], minidom.Element)
            text = element.childNodes[0].childNodes[0]
            assert isinstance(text, minidom.Text)
            result.append(text.data)

        return result

    @property
    @decorators.Memoize()
    def default_branch(self) -> str:
        response = self.request()
        if not response:
            raise self.Exception("Failed to query {} for {}'s default branch".format(self.url, self.name))
        result: str = response.get('default_branch', 'master')
        return result

    @property
    def branches(self) -> list[str]:
        response = self.request('branches')
        if not response:
            return [self.default_branch]
        return sorted([details.get('name') for details in response if details.get('name')])

    def tags(self) -> list[str]:
        response = self.request('tags')
        if not response:
            return []
        return sorted([details.get('name') for details in response if details.get('name')])

    def commit(
        self, hash: str | None = None, revision: int | str | None = None, identifier: int | str | None = None,
        branch: str | None = None, tag: str | None = None, include_log: bool = True, include_identifier: bool = True,
    ) -> Commit:
        if revision:
            raise self.Exception('Cannot map revisions to commits on GitHub')

        # Determine the commit data and branch for a given identifier
        if identifier is not None:
            if revision:
                raise ValueError('Cannot define both revision and identifier')
            if hash:
                raise ValueError('Cannot define both hash and identifier')
            if tag:
                raise ValueError('Cannot define both tag and identifier')

            parsed_branch_point, identifier, parsed_branch = Commit._parse_identifier(identifier, do_assert=True)
            if parsed_branch:
                if branch and branch != parsed_branch:
                    raise ValueError(
                        "Caller passed both 'branch' and 'identifier', but specified different branches ({} and {})".format(
                            branch, parsed_branch,
                        ),
                    )
                branch = parsed_branch

            branch = branch or self.default_branch
            is_default = branch == self.default_branch

            if is_default and parsed_branch_point:
                raise self.Exception('Cannot provide a branch point for a commit on the default branch')

            if is_default:
                base_count, base_ref = self._count_for_ref(ref=self.default_branch)
            else:
                _, base_ref = self._count_for_ref(ref=branch)
                base_count = self._difference(self.default_branch, base_ref)

            if identifier > base_count:
                raise self.Exception('Identifier {} cannot be found on {}'.format(identifier, branch))

            # Negative identifiers are actually commits on the default branch, we will need to re-compute the identifier
            if identifier < 0 and is_default:
                raise self.Exception('Illegal negative identifier on the default branch')

            commit_data = self.request('commits/{}~{}'.format(base_ref, base_count - identifier))
            if not commit_data:
                raise self.Exception("Failed to retrieve commit information for '{}@{}'".format(identifier, branch or 'HEAD'))

            # If an identifier is negative, unset it so we re-compute before constructing the commit.
            if identifier <= 0:
                identifier = None

        # Determine the commit data for a given branch or tag
        elif branch or tag:
            if hash:
                raise ValueError('Cannot define both tag/branch and hash')
            if branch and tag:
                raise ValueError('Cannot define both tag and branch')
            commit_data = self.request('commits/{}'.format(branch or tag))
            if not commit_data:
                raise self.Exception("Failed to retrieve commit information for '{}'".format(branch or tag))

        # Determine the commit data for a given hash
        else:
            hash = Commit._parse_hash(hash, do_assert=True)
            commit_data = self.request('commits/{}'.format(hash or self.default_branch))
            if not commit_data:
                raise self.Exception("Failed to retrieve commit information for '{}'".format(hash or 'HEAD'))

        # A commit is often on multiple branches, the canonical branch is the one with the highest priority
        branches = self._branches_for(commit_data['sha'])
        if branches:
            branch = self.prioritize_branches(branches)
        else:
            # A commit not on any branches cannot have an identifier
            identifier = None
            branch = None

        # Define identifiers on default branch
        branch_point = None
        if include_identifier and branch and branch == self.default_branch:
            if not identifier:
                result = self._count_for_ref(ref=commit_data['sha'])
                if not result:
                    raise Exception('{} {}'.format(result, commit_data['sha']))
                identifier, _ = result

        # Define identifiers on branches diverged from the default branch
        elif include_identifier and branch:
            if not identifier:
                identifier = self._difference(self.default_branch, commit_data['sha'])
            branch_point = self._count_for_ref(ref=commit_data['sha'])[0] - identifier

        # Check the commit log for a git-svn revision
        matches = self.GIT_SVN_REVISION.findall(commit_data['commit']['message'])
        revision = int(matches[-1].split('@')[0]) if matches else None

        email_match = self.EMAIL_RE.match(commit_data['commit']['author']['email'])
        timestamp = int(calendar.timegm(datetime.strptime(
            commit_data['commit']['committer']['date'], '%Y-%m-%dT%H:%M:%SZ',
        ).timetuple()))

        # Comparing commits in different repositories involves comparing timestamps. This is problematic because it git,
        # it's possible for a series of commits to share a commit time. To handle this case, we assign each commit a
        # zero-indexed "order" within it's timestamp.
        order = 0
        lhash = commit_data['sha']
        while lhash:
            response = self.request('commits', paginate=False, params=dict(sha=lhash, per_page=20))
            if len(response) <= 1:
                break
            for c in response:
                if lhash == c['sha']:
                    continue
                parent_timestamp = int(calendar.timegm(datetime.strptime(
                    c['commit']['committer']['date'], '%Y-%m-%dT%H:%M:%SZ',
                ).timetuple()))
                if parent_timestamp != timestamp:
                    lhash = None
                    break
                lhash = c['sha']
                order += 1

        return Commit(
            repository_id=self.id,
            hash=commit_data['sha'],
            revision=revision,
            branch_point=branch_point,
            identifier=identifier if include_identifier else None,
            branch=branch,
            timestamp=timestamp,
            order=order,
            author=self.contributors.create(
                commit_data['commit']['author']['name'],
                email_match.group('email') if email_match else None,
            ), message=commit_data['commit']['message'] if include_log else None,
        )

    def commits(self, begin: dict[str, Any] | None = None, end: dict[str, Any] | None = None, include_log: bool = True, include_identifier: bool = True) -> Iterator[Commit]:
        begin_commit, end_commit = self._commit_range(begin=begin, end=end, include_identifier=include_identifier)

        previous: Commit | None = end_commit
        cached = [end_commit]
        while previous:
            response = self.request('commits', paginate=False, params=dict(sha=previous.hash))
            if not response:
                break
            for commit_data in response:
                branch_point = previous.branch_point
                identifier = previous.identifier
                if commit_data['sha'] == previous.hash:
                    cached = cached[:-1]
                elif identifier is not None:
                    identifier -= 1

                if not identifier:
                    identifier = branch_point
                    branch_point = None

                matches = self.GIT_SVN_REVISION.findall(commit_data['commit']['message'])
                revision = int(matches[-1].split('@')[0]) if matches else None

                email_match = self.EMAIL_RE.match(commit_data['commit']['author']['email'])
                timestamp = int(calendar.timegm(datetime.strptime(
                    commit_data['commit']['committer']['date'], '%Y-%m-%dT%H:%M:%SZ',
                ).timetuple()))

                previous = Commit(
                    repository_id=self.id,
                    hash=commit_data['sha'],
                    revision=revision,
                    branch=end_commit.branch if identifier and branch_point else self.default_branch,
                    identifier=identifier if include_identifier else None,
                    branch_point=branch_point if include_identifier else None,
                    timestamp=timestamp,
                    author=self.contributors.create(
                        commit_data['commit']['author']['name'],
                        email_match.group('email') if email_match else None,
                    ), order=0,
                    message=commit_data['commit']['message'] if include_log else None,
                )
                if not cached or cached[0].timestamp != previous.timestamp:
                    for c in cached:
                        yield c
                    cached = [previous]
                else:
                    for c in cached:
                        c.order += 1
                    cached.append(previous)

                # Commits from GitHub always have timestamps.
                assert previous.timestamp is not None and begin_commit.timestamp is not None
                if previous.hash == begin_commit.hash or previous.timestamp < begin_commit.timestamp:
                    previous = None
                    break

        for c in cached:
            c.order += begin_commit.order
            yield c

    def find(self, argument: str, include_log: bool = True, include_identifier: bool = True) -> Commit:
        if not isinstance(argument, string_utils.basestring):
            raise ValueError("Expected 'argument' to be a string, not '{}'".format(type(argument)))

        if argument in self.DEFAULT_BRANCHES:
            argument = self.default_branch

        parsed_commit = Commit.parse(argument, do_assert=False)
        if parsed_commit:
            if parsed_commit.branch in self.DEFAULT_BRANCHES:
                parsed_commit.branch = self.default_branch

            return self.commit(
                hash=parsed_commit.hash,
                revision=parsed_commit.revision,
                identifier=parsed_commit.identifier,
                branch=parsed_commit.branch,
                include_log=include_log,
                include_identifier=include_identifier,
            )

        commit_data = self.request('commits/{}'.format(argument))
        if not commit_data:
            raise ValueError("'{}' is not an argument recognized by git".format(argument))
        return self.commit(hash=commit_data['sha'], include_log=include_log, include_identifier=include_identifier)

    def diff(self, head: str = 'HEAD', base: str | None = None, include_log: bool = False) -> Iterator[str]:
        commits: list[Commit | None]
        if base:
            commits = list(self.commits(dict(argument=base), end=dict(argument=head), include_identifier=False))
        else:
            commits = [self.find(head, include_identifier=False), None]

        if not commits or not commits[0]:
            sys.stderr.write('Failed to find commits required to generate diff\n')
            return
        commits = commits[:-1]

        patch_count = 1
        for commit in commits:
            assert commit is not None
            response = self.request('commits/{}'.format(commit.hash), headers=dict(Accept=self.DIFF_HEADER))
            if response.status_code // 100 != 2:
                sys.stderr.write('Failed to retrieve diff of {} with status code {}\n'.format(commit, response.status_code))
                return

            if include_log:
                assert commit.author is not None and commit.timestamp is not None and commit.message is not None
                yield 'From {}'.format(commit.hash)
                yield 'From: {} <{}>'.format(commit.author.name, commit.author.email)
                yield 'Date: {}'.format(datetime.fromtimestamp(commit.timestamp).strftime('%a %b %d %H:%M:%S %Y'))
                if len(commits) <= 1:
                    subject: str | None = 'Subject: [PATCH]'
                else:
                    subject = 'Subject: [PATCH {}/{}]'.format(patch_count, len(commits))
                for line in commit.message.splitlines():
                    if subject is None:
                        yield line
                    elif line:
                        subject = '{} {}'.format(subject, line)
                    else:
                        yield subject
                        yield line
                        subject = None
                if subject:
                    yield subject
                yield '---'

            for line in response.text.splitlines():
                yield line

            patch_count += 1

    def files_changed(self, argument: str | None = None) -> list[str]:
        if not argument:
            raise ValueError('No argument provided')
        if not Commit.HASH_RE.match(argument):
            commit = self.find(argument, include_log=False, include_identifier=False)
            if not commit:
                raise ValueError("'{}' is not an argument recognized by git".format(argument))
            argument = commit.hash

        return [
            file.get('filename')
            for file in self.request('commits/{}'.format(argument)).get('files', [])
            if file.get('filename')
        ]

    def create_release(self, name: str, tag_name: str, target_commitish: str = 'main', body: str = '', draft: bool = False, prerelease: bool = False) -> Any:
        data = {
            'name': name,
            'tag_name': tag_name,
            'target_commitish': target_commitish,
            'body': body,
            'draft': draft,
            'prerelease': prerelease
        }
        return self.request('releases', json=data, paginate=False, authenticated=True, method='POST')

    def upload_release_asset(
        self, release_tag_name: str, source_filename: str, mime_type: str, asset_name: str | None = None,
        asset_label: str | None = None, file_like_object: IO[bytes] | None = None,
    ) -> Any:
        source_filename = os.path.abspath(os.path.realpath(os.path.expanduser(source_filename)))
        source_basename = os.path.basename(source_filename)
        asset_name = asset_name if asset_name else source_basename
        asset_label = asset_label if asset_label else source_basename
        headers: dict[str, str] = dict()
        headers['Content-Type'] = mime_type
        params = dict(name=asset_name, label=asset_label)
        release_info = self.request('releases/tags/{tag}'.format(tag=release_tag_name), authenticated=True)
        upload_url = release_info['upload_url'][0:release_info['upload_url'].rfind('{?name,label}')]
        file_object = file_like_object if file_like_object else open(source_filename, 'rb')
        try:
            return self.request(
                params=params,
                authenticated=True,
                paginate=False,
                method='POST',
                endpoint_url=upload_url,
                headers=headers,
                data=file_object
            )
        finally:
            if not file_like_object:
                file_object.close()

    def download_release_assets(self, destination_directory: str, release_tag_name: str | None = None) -> None:
        assert os.path.isdir(destination_directory), '`{destination_directory}` must be a directory'.format(destination_directory=destination_directory)
        path = 'releases/tags/{release_tag_name}'.format(release_tag_name=release_tag_name) if release_tag_name else 'releases/latest'
        release_info = self.request(path, authenticated=True, paginate=False)
        release_assets = self.request(
            'releases/{id}/assets'.format(id=release_info['id']),
            authenticated=True,
            paginate=False
        )
        headers = dict(Accept='application/octet-stream')
        for asset_info in release_assets:
            with self.request(
                'releases/assets/{id}'.format(id=asset_info['id']),
                headers=headers,
                authenticated=True,
                paginate=False,
                stream=True
            ) as response:
                with open(os.path.join(destination_directory, asset_info['name']), 'wb') as file_object:
                    for chunk in response.iter_content(chunk_size=10240):
                        file_object.write(chunk)

    def get_releases(self) -> Any:
        return self.request('releases', authenticated=True, paginate=True)

    def delete_release_assets(self, release_assets: Iterable[dict[str, Any]]) -> None:
        for asset_info in release_assets:
            response = self.request(
                'releases/assets/{id}'.format(id=asset_info['id']),
                paginate=False,
                authenticated=True,
                method='DELETE'
            )
            assert response.status_code == 204, 'Unexpected error code from API.'
