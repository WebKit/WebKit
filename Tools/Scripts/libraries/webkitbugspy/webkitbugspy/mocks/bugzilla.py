# Copyright (C) 2021-2023 Apple Inc. All rights reserved.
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

import base64
import json
import re
import time
import urllib
from typing import Any, Iterable, TYPE_CHECKING

from .base import Base

from webkitbugspy import User, Issue
from webkitbugspy.mocks.radar import Radar as RadarMock
from webkitcorepy import mocks, string_utils

if TYPE_CHECKING:
    from webkitcorepy.mocks.environment import Environment
    from webkitcorepy.mocks.requests_ import Response


class Bugzilla(Base, mocks.Requests):
    top = None
    CREDENTIAL_RE = re.compile(r'\??login=(?P<login>\S+)\&password=(?P<password>\S+)\&?$')

    @classmethod
    def time_string(cls, timestamp: int) -> str:
        from datetime import datetime, timedelta, timezone
        return datetime.fromtimestamp(timestamp - timedelta(hours=7).seconds, timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ')

    @classmethod
    def transform_user(cls, user: User) -> User:
        return User(
            name=user.name,
            username=user.email,
            emails=user.emails,
        )

    def __init__(
        self, hostname: str = 'bugs.example.com', users: User.Mapping | Iterable[User] | None = None, issues: Iterable[dict[str, Any]] | None = None,
        environment: Environment | None = None, projects: dict[str, dict[str, Any]] | None = None,
    ) -> None:
        Base.__init__(self, users=users, issues=issues, projects=projects)
        mocks.Requests.__init__(self, hostname)
        self._comment_count = 1

        prefix = self.hosts[0].replace('.', '_').upper()
        self._environment = environment or mocks.Environment(**{
            '{}_USERNAME'.format(prefix): 'username',
            '{}_PASSWORD'.format(prefix): 'password',
        })

        for issue in self.issues.values():
            self._comment_count += (1 + len(issue.get('comments', [])))

    def __enter__(self) -> Bugzilla:
        self._environment.__enter__()
        return super(Bugzilla, self).__enter__()

    def __exit__(self, *args: Any, **kwargs: Any) -> None:
        super(Bugzilla, self).__exit__(*args, **kwargs)
        self._environment.__exit__(*args, **kwargs)

    def _user(self, url: str, username: str) -> Response:
        user = self.users[username]
        if not user:
            return mocks.Response(
                url=url,
                headers={'Content-Type': 'text/json'},
                status_code=404,
                text=json.dumps(dict(
                    code=51,
                    error=True,
                    message="There is no user named '{}'. Either you mis-typed the name or that user has not yet registered for a Bugzilla account.".format(username),
                )),
            )
        return mocks.Response.fromJson(dict(
            users=[dict(
                name=user.username,
                real_name=user.name,
            )],
        ), url=url)

    def _user_for_credentials(self, credentials: str | None) -> User | None:
        if not credentials:
            return None
        match = self.CREDENTIAL_RE.match(credentials)
        if not match:
            return None
        return self.users.get(match.group('login'))

    def _issue(self, url: str, id: int, credentials: str | None = None, data: Any = None) -> Response:
        user = self._user_for_credentials(credentials)

        if id not in self.issues:
            return mocks.Response(
                url=url,
                headers={'Content-Type': 'text/json'},
                status_code=404,
                text=json.dumps(dict(
                    code=101,
                    error=True,
                    message="Bug #{} does not exist.".format(id),
                )),
            )
        issue = self.issues[id]
        if data:
            if not user:
                return mocks.Response(status_code=401, url=url)

            if self.users.get(data.get('assigned_to')):
                issue['assignee'] = self.users[data['assigned_to']]
            if data.get('status'):
                if not issue['opened'] and data['status'] != 'REOPENED' and not data.get('comment'):
                    return mocks.Response(
                        url=url,
                        headers={'Content-Type': 'text/json'},
                        status_code=400,
                        text=json.dumps(dict(
                            code=32000,
                            error=True,
                            message="You have to specify a comment when changing the Status of a bug from RESOLVED to REOPENED.",
                        )),
                    )
                issue['opened'] = data['status'] == 'REOPENED'
                dupe_of = data.get('dupe_of', None)
                if dupe_of:
                    if dupe_of not in self.issues:
                        return mocks.Response(
                            url=url,
                            headers={'Content-Type': 'text/json'},
                            status_code=400,
                            text=json.dumps(dict(
                                error=True,
                                message='Bug #{} does not exist'.format(dupe_of),
                            )),
                        )
                    issue['original'] = self.issues[dupe_of]
            if data.get('comment'):
                issue['comments'].append(
                    Issue.Comment(user=user, timestamp=int(time.time()), content=data['comment']['body']),
                )
            if data.get('summary'):
                issue['title'] = data['summary']
            if data.get('project'):
                issue['product'] = data['project']
            if data.get('component'):
                issue['component'] = data['component']
            if data.get('version'):
                issue['version'] = data['version']
            if data.get('see_also'):
                issue['related_links'] = data['see_also']['add']

            # A dependency is one edge, so recording it on this issue also records it on the other
            INVERSE = {
                'depends_on': 'blocks',
                'blocks': 'depends_on',
                'regressed_by': 'regressions',
                'regressions': 'regressed_by',
            }

            def related_for(number: int, relation: str) -> list[int]:
                related = self.issues[number].setdefault('related', {key: [] for key in INVERSE})
                return related.setdefault(relation, [])

            for relation, inverse in INVERSE.items():
                if not (change := data.get(relation)):
                    continue
                for other in change.get('add') or []:
                    forward, reverse = related_for(id, relation), related_for(other, inverse)
                    if other not in forward:
                        forward.append(other)
                    if id not in reverse:
                        reverse.append(id)
                for other in change.get('remove') or []:
                    forward, reverse = related_for(id, relation), related_for(other, inverse)
                    if other in forward:
                        forward.remove(other)
                    if id in reverse:
                        reverse.remove(id)

            keywords = data.get('keywords', {})
            if keywords:
                assert len(keywords) == 1
                if keywords.get('set'):
                    issue['keywords'] = keywords.get('set')
                elif keywords.get('add'):
                    issue['keywords'] = issue.get('keywords', []) + keywords.get('add')

            if not issue.get('watchers', None):
                issue['watchers'] = []
            for candidate in data.get('cc', {}).get('add', []):
                if candidate in [u.emails for u in issue['watchers']]:
                    continue
                candidate = self.users.get(candidate)
                if not candidate:
                    continue
                issue['watchers'].append(candidate)
                if 'Radar' not in candidate.name or 'Bug Importer' not in candidate.name or 'InRadar' in data.get('keywords', {}).get('add', []):
                    continue
                radar_id = issue['id']
                if RadarMock.top:
                    radar_id = RadarMock.top.add(dict(
                        title='{} ({})'.format(issue['description'], issue['id']),
                        timestamp=time.time(),
                        modified=time.time(),
                        opened=True,
                        creator=candidate,
                        assignee=user,
                        description='From <https://{}/show_bug.cgi?id={}>:\n\n{}'.format(self.hosts[0], issue['id'], issue['description']),
                        project=issue.get('project'),
                        component=issue.get('component'),
                        watchers=[candidate, user],
                        keywords=issue.get('keywords', []),
                    ))
                issue['comments'].append(
                    Issue.Comment(user=candidate, timestamp=int(time.time()), content='<rdar://problem/{}>'.format(radar_id)),
                )

        return mocks.Response.fromJson(dict(
            bugs=[dict(
                id=id,
                summary=issue['title'],
                creation_time=self.time_string(issue['timestamp']),
                last_change_time=self.time_string(issue['modified' if issue.get('modified') else 'timestamp']),
                status='REOPENED' if issue['opened'] else 'RESOLVED',
                resolution='' if issue['opened'] else 'FIXED',
                dupe_of=issue['original']['id'] if issue.get('original', None) else None,
                creator=self._fixture_user(issue['creator'].name).username,
                product=issue.get('project'),
                component=issue.get('component'),
                version=issue.get('version'),
                depends_on=issue.get('related')['depends_on'] if issue.get('related') else None,
                blocks=issue.get('related')['blocks'] if issue.get('related') else None,
                regressed_by=issue.get('related')['regressed_by'] if issue.get('related') else None,
                regressions=issue.get('related')['regressions'] if issue.get('related') else None,
                keywords=issue.get('keywords', []),
                creator_detail=dict(
                    email=issue['creator'].email,
                    name=self._fixture_user(issue['creator'].name).username,
                    real_name=issue['creator'].name,
                ), assigned_to=self._fixture_user(issue['assignee'].name).username,
                assigned_to_detail=dict(
                    email=issue['assignee'].email,
                    name=self._fixture_user(issue['assignee'].name).username,
                    real_name=issue['assignee'].name,
                ), cc=[self._fixture_user(user.name).username for user in issue.get('watchers', [])],
                cc_detail=[
                    dict(
                        email=user.email,
                        name=self._fixture_user(user.name).username,
                        real_name=user.name,
                    ) for user in issue.get('watchers', [])
                ], see_also=[
                    'https://{}/show_bug.cgi?id={}'.format(self.hosts[0], n) for n in issue.get('references', [])
                ] + issue.get('related_links', []),
            )],
        ), url=url)

    def _see_also(self, url: str, id: int) -> Response:
        if id not in self.issues:
            return mocks.Response(
                url=url,
                headers={'Content-Type': 'text/json'},
                status_code=404,
                text=json.dumps(dict(
                    code=101,
                    error=True,
                    message="Bug #{} does not exist.".format(id),
                )),
            )
        issue = self.issues[id]
        return mocks.Response.fromJson(dict(
            bugs=[dict(
                id=id,
                see_also=[
                    'https://{}/show_bug.cgi?id={}'.format(self.hosts[0], n) for n in issue.get('references', [])
                ] + issue.get('related_links', []),
            )],
        ), url=url)

    def _attachment_records(self) -> list[tuple[int, int, dict[str, Any]]]:
        records = []
        global_id = 0
        for bug_id in sorted(self.issues.keys()):
            for attachment in self.issues[bug_id].get('attachments', []):
                global_id += 1
                records.append((global_id, bug_id, attachment))
        return records

    def _attachment_json(self, attachment_id: int, bug_id: int, attachment: dict[str, Any], include_data: bool = True) -> dict[str, Any]:
        result = dict(
            id=attachment_id,
            bug_id=bug_id,
            file_name=attachment['fileName'],
            content_type=attachment.get('content_type', 'text/plain'),
            is_patch=1 if attachment.get('is_patch') else 0,
            is_obsolete=1 if attachment.get('is_obsolete') else 0,
        )
        if include_data:
            result['data'] = base64.b64encode(string_utils.encode(attachment.get('data', b''))).decode('ascii')
        return result

    def _attachments(self, url: str, id: int, query: str | None = None) -> Response:
        if id not in self.issues:
            return mocks.Response(
                url=url,
                headers={'Content-Type': 'text/json'},
                status_code=404,
                text=json.dumps(dict(
                    code=101,
                    error=True,
                    message="Bug #{} does not exist.".format(id),
                )),
            )

        include_data = 'exclude_fields=data' not in (query or '')
        return mocks.Response.fromJson(dict(
            bugs={str(id): [
                self._attachment_json(attachment_id, bug_id, attachment, include_data=include_data)
                for attachment_id, bug_id, attachment in self._attachment_records() if bug_id == id
            ]},
        ), url=url)

    def _attachment(self, url: str, attachment_id: int) -> Response:
        for record_id, bug_id, attachment in self._attachment_records():
            if record_id == attachment_id:
                return mocks.Response.fromJson(dict(
                    attachments={str(attachment_id): self._attachment_json(attachment_id, bug_id, attachment)},
                ), url=url)
        return mocks.Response.create404(url)

    def _post_attachment(self, url: str, id: int, credentials: str | None, data: dict[str, Any]) -> Response:
        user = self._user_for_credentials(credentials)

        if not user:
            return mocks.Response(status_code=401, url=url)
        if id not in self.issues:
            return mocks.Response(
                url=url,
                headers={'Content-Type': 'text/json'},
                status_code=404,
                text=json.dumps(dict(
                    code=101,
                    error=True,
                    message="Bug #{} does not exist.".format(id),
                )),
            )
        for field in ('file_name', 'summary', 'content_type'):
            if not data.get(field):
                return mocks.Response(
                    status_code=400,
                    text=json.dumps(dict(error=True, message="A value for '{}' is required.".format(field))),
                    url=url,
                )
        if not data.get('data'):
            return mocks.Response(
                status_code=400,
                text=json.dumps(dict(error=True, message='The attachment is empty.')),
                url=url,
            )

        attachment = dict(
            fileName=data['file_name'],
            data=base64.b64decode(data['data']),
            content_type=data['content_type'],
        )
        self.issues[id].setdefault('attachments', []).append(attachment)

        attachment_id = next(record_id for record_id, _, candidate in self._attachment_records() if candidate is attachment)
        return mocks.Response(
            status_code=201,
            text=json.dumps(dict(ids=[attachment_id])),
            url=url,
        )

    def _comments(self, url: str, id: int) -> Response:
        if id not in self.issues:
            return mocks.Response(
                url=url,
                headers={'Content-Type': 'text/json'},
                status_code=404,
                text=json.dumps(dict(
                    code=101,
                    error=True,
                    message="Bug #{} does not exist.".format(id),
                )),
            )

        issue = self.issues[id]
        return mocks.Response.fromJson(dict(
            bugs={str(id): dict(comments=[
                dict(
                    bug_id=id,
                    creator=self._fixture_user(issue['creator'].name).username,
                    creation_time=self.time_string(issue['timestamp']),
                    time=self.time_string(issue['timestamp']),
                    text=issue['description'],
                ),
            ] + [
                dict(
                    bug_id=id,
                    creator=self._fixture_user(comment.user.name).username,
                    creation_time=self.time_string(comment.timestamp),
                    time=self.time_string(comment.timestamp),
                    text=comment.content,
                ) for comment in issue['comments']
            ])},
        ), url=url)

    def _post_comment(self, url: str, id: int, credentials: str | None, data: dict[str, Any]) -> Response:
        comment = data.get('comment', None)
        user = self._user_for_credentials(credentials)

        if not user:
            return mocks.Response(status_code=401, url=url)
        if id not in self.issues:
            return mocks.Response.create404(url=url)
        if not comment:
            return mocks.Response(status_code=400, url=url)

        self.issues[id]['comments'].append(
            Issue.Comment(user=user, timestamp=int(time.time()), content=comment),
        )

        self._comment_count += 1
        return mocks.Response(
            status_code=201,
            text=json.dumps(dict(id=self._comment_count)),
            url=url,
        )

    def _product_details(self, url: str, id: int) -> Response:
        for name, product in self.projects.items():
            if product['id'] != id:
                continue
            return mocks.Response.fromJson(
                dict(products=[dict(
                    name=name,
                    description=product['description'],
                    is_active=True,
                    components=[dict(
                        name=component,
                        description=details['description'],
                        is_active=True,
                    ) for component, details in product['components'].items()],
                    versions=[dict(
                        name=version,
                        is_active=version not in product.get('inactive_versions', []),
                    ) for version in product['versions']],
                )]), url=url,
            )

        return mocks.Response.fromJson(
            dict(products=[]),
            url=url,
        )

    def _fields(self, url: str, id: str) -> Response:
        return mocks.Response.fromJson(
            dict(fields=[dict(
                id=10,
                name='keywords',
                type=8,
                display_name='Keywords',
                values=[dict(name='InRadar', description='This bug also has a copy in Apple Radar.')]
            )]), url=url
        )

    def _create(self, url: str, credentials: str | None, data: dict[str, Any]) -> Response:
        user = self._user_for_credentials(credentials)
        assignee = self.users.get(data['assigned_to']) if 'assigned_to' in data else None
        if not user:
            return mocks.Response(status_code=401, url=url)

        if not all((data.get('summary'), data.get('description'), data.get('product'), data.get('component'), data.get('version'))):
            return mocks.Response(
                status_code=400,
                text=json.dumps(dict(message='Failed to create bug')),
                url=url,
            )

        if len(data['summary']) > 255:
            return mocks.Response(
                status_code=400,
                text=json.dumps(dict(
                    error=True,
                    code=104,
                    message='The text you entered in the Summary field is too long ({} characters, above the maximum length allowed of 255 characters).'.format(len(data['summary'])),
                )),
                url=url,
            )

        inactive_versions = self.projects.get(data['product'], {}).get('inactive_versions', [])
        if data['version'] in inactive_versions:
            return mocks.Response(
                status_code=400,
                text=json.dumps(dict(
                    error=True,
                    code=106,
                    message="The version value '{}' is not active.".format(data['version']),
                )),
                url=url,
            )

        id = 1
        while id in self.issues.keys():
            id += 1

        self.issues[id] = dict(
            id=id,
            title=data['summary'],
            timestamp=int(time.time()),
            modified=int(time.time()),
            opened=True,
            creator=user,
            assignee=assignee,
            description=data['description'],
            project=data.get('product'),
            component=data.get('component'),
            version=data.get('version'),
            keywords=data.get('keywords'),
            comments=[], watchers=[user, assignee] if assignee else [user],
        )

        return mocks.Response(
            status_code=200,
            text=json.dumps(dict(id=id)),
            url=url,
        )

    def _bug_html(self, url: str, id: int) -> Response:
        if id not in self.issues:
            return mocks.Response(
                url=url,
                headers={'Content-Type': 'text/html; charset=UTF-8'},
                status_code=404,
                text='<!DOCTYPE html>\n'
                     '<html lang="en">\n'
                     '<head><title>Missing Bug ID</title></head>\n'
                     '</html>\n',
            )
        issue = self.issues[id]
        duplicates = [value for value, candidate in self.issues.items() if (candidate.get('original') or {}).get('id') == id]
        html = '<!DOCTYPE html>\n' \
               '<html lang="en">\n' \
               '<head><title>{id} {title}</title></head>\n'\
               '<body>\n'.format(
                   id=id,
                   title=issue['title'],
               )
        if duplicates:
            html += '<th class="field_label"><label>Duplicates ({})</label>:</th>\n'.format(len(duplicates))
            html += '<td class="field_value">\n'
            html += '<span id="duplicates">\n'
            for duplicate in duplicates:
                html += '<a class="bz_bug_link bz_closed">{}</a>\n'.format(duplicate)
            html += '</td>\n'
            html += '</span>\n'

        return mocks.Response(
            url=url,
            headers={'Content-Type': 'text/html; charset=UTF-8'},
            status_code=200,
            text=html + '</body>\n</html>\n',
        )

    def request(self, method: str, url: str, data: Any = None, params: Any = None, auth: Any = None, json: Any = None, **kwargs: Any) -> Response:
        if not url.startswith('http://') and not url.startswith('https://'):
            return mocks.Response.create404(url)

        stripped_url = urllib.parse.unquote(url).split('://')[-1]

        match = re.match(r'{}/rest/user\?(?P<credentials>login=\S+\&password=\S+\&)?names=(?P<username>\S+)$'.format(self.hosts[0]), stripped_url)
        if match and method == 'GET':
            return self._user(url, match.group('username'))

        match = re.match(r'{}/rest/bug/(?P<id>\d+)(?P<credentials>\?login=\S+\&password=\S+)?$'.format(self.hosts[0]), stripped_url)
        if match and method == 'GET':
            return self._issue(url, int(match.group('id')))
        if match and method == 'PUT':
            return self._issue(url, int(match.group('id')), match.group('credentials'), data=json)

        match = re.match(r'{}/rest/bug/(?P<id>\d+)\?(?P<credentials>login=\S+\&password=\S+\&)?include_fields=see_also$'.format(self.hosts[0]), stripped_url)
        if match and method == 'GET':
            return self._see_also(url, int(match.group('id')))

        match = re.match(r'{}/rest/bug/(?P<id>\d+)/comment(?P<credentials>\?login=\S+\&password=\S+)?$'.format(self.hosts[0]), stripped_url)
        if match and method == 'GET':
            return self._comments(url, int(match.group('id')))
        if match and method == 'POST':
            return self._post_comment(url, int(match.group('id')), match.group('credentials'), json)

        match = re.match(r'{}/rest/bug/attachment/(?P<id>\d+)(?:\?(?P<query>\S*))?$'.format(self.hosts[0]), stripped_url)
        if match and method == 'GET':
            return self._attachment(url, int(match.group('id')))

        match = re.match(r'{}/rest/bug/(?P<id>\d+)/attachment(?:\?(?P<query>\S*))?$'.format(self.hosts[0]), stripped_url)
        if match and method == 'GET':
            return self._attachments(url, int(match.group('id')), query=match.group('query'))

        match = re.match(r'{}/rest/bug/(?P<id>\d+)/attachment(?P<credentials>\?login=\S+\&password=\S+)?$'.format(self.hosts[0]), stripped_url)
        if match and method == 'POST':
            return self._post_attachment(url, int(match.group('id')), match.group('credentials'), json)

        match = re.match(r'{}/rest/product_enterable(?P<credentials>\?login=\S+\&password=\S+)?$'.format(self.hosts[0]), stripped_url)
        if match and method == 'GET':
            return mocks.Response.fromJson(dict(
                ids=[project['id'] for project in self.projects.values()],
            ), url=url)

        match = re.match(r'{}/rest/product/(?P<id>\d+)(?P<credentials>\?login=\S+\&password=\S+)?$'.format(self.hosts[0]), stripped_url)
        if match and method == 'GET':
            return self._product_details(url, int(match.group('id')))

        match = re.match(r'{}/rest/field/bug/(?P<id>\w+)(?P<credentials>\?login=\S+\&password=\S+)?$'.format(self.hosts[0]), stripped_url)
        if match and method == 'GET':
            return self._fields(url, match.group('id'))

        match = re.match(r'{}/rest/bug(?P<credentials>\?login=\S+\&password=\S+)?$'.format(self.hosts[0]), stripped_url)
        if match and method == 'POST':
            return self._create(url, match.group('credentials'), json)

        match = re.match(r'{}/show_bug.cgi\?(?P<credentials>login=\S+\&password=\S+\&)?id=(?P<id>\d+)$'.format(self.hosts[0]), stripped_url)
        if match and method == 'GET':
            return self._bug_html(url, int(match.group('id')))
        return mocks.Response.create404(url)
