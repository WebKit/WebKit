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

import calendar
import re
import sys
import time
import webkitcorepy
from typing import Any, TYPE_CHECKING

from .issue import Issue
from .tracker import Tracker as GenericTracker

from datetime import datetime
from webkitbugspy import User

if TYPE_CHECKING:
    from requests.models import Response
    from requests.sessions import Session

requests = webkitcorepy.CallByNeed(lambda: __import__('requests'))
HTTPBasicAuth = webkitcorepy.CallByNeed(lambda: __import__('requests.auth', fromlist=['HTTPBasicAuth']).HTTPBasicAuth)


class Tracker(GenericTracker):
    ROOT_RE = re.compile(r'\Ahttps?://github.(?P<domain>\S+)/(?P<owner>\S+)/(?P<repository>\S+)\Z')
    ISSUE_LINK_RE = re.compile(r'#(?P<id>\d+)')
    USERNAME_RE = re.compile(r'(^|\s|\'|")@(?P<username>[^\s"\'<>]+)')
    RE_TEMPLATES = [
        r'\A<?https?://github.{}/{}/{}/issues/(?P<id>\d+)>?\Z',
        r'\A<?github.{}/{}/{}/issues/(?P<id>\d+)>?\Z',
        r'\A<?https?://api.github.{}/repos/{}/{}/issues/(?P<id>\d+)>?\Z',
        r'\A<?api.github.{}/repos/{}/{}/issues/(?P<id>\d+)>?\Z',
    ]
    REFRESH_TOKEN_PROMPT = "Is your API token out of date? Run 'git-webkit setup' to refresh credentials\n"
    SERVER_ERROR_PROMPT = 'This is likely a transient server-side error, trying again later may succeed\n'
    RATE_LIMIT_PROMPT = 'The API rate limit has been exceeded, waiting before retrying may succeed\n'
    DEFAULT_COMPONENT_COLOR = 'FFFFFF'
    DEFAULT_VERSION_COLOR = 'EEEEEE'
    ACCEPT_HEADER = 'application/vnd.github.v3+json'
    ERROR_MAP = {
        'missing': 'A resource does not exist.',
        'missing_field': 'A required field on a resource has not been set.',
        'invalid': 'The formatting of a field is invalid. Review the documentation for more specific information.',
        'already_exists': 'Another resource has the same value as this field. This can happen in resources that must have some unique key (such as label names).',
        'unprocessable': 'The inputs provided were invalid.'
    }
    NAME = 'GitHub Issue'


    class Encoder(GenericTracker.Encoder):
        @webkitcorepy.decorators.hybridmethod
        def default(context: Any, obj: Any) -> Any:
            if isinstance(obj, Tracker):
                result: dict[str, Any] = dict(
                    type='github',
                    url=obj.url,
                    hide_title=obj.hide_title,
                )
                if obj._res[len(Tracker.RE_TEMPLATES):]:
                    result['res'] = [compiled.pattern for compiled in obj._res[len(Tracker.RE_TEMPLATES):]]
                return result
            if isinstance(context, type):
                raise TypeError('Cannot invoke parent class when classmethod')
            return super(Tracker.Encoder, context).default(obj)

    def __init__(
            self, url: str, users: User.Mapping | None = None, res: list[re.Pattern[str]] | None = None,
            component_color: str = DEFAULT_COMPONENT_COLOR,
            version_color: str = DEFAULT_VERSION_COLOR,
            session: Session | None = None, redact: dict[str, bool] | None = None, hide_title: bool | None = None,
            redact_exemption: dict[str, bool] | None = None,
    ) -> None:
        super(Tracker, self).__init__(users=users, redact=redact, hide_title=hide_title, redact_exemption=redact_exemption)

        self.session = session or requests.Session()
        self.component_color = component_color
        self.version_color = version_color

        match = self.ROOT_RE.match(url)
        if not match:
            raise TypeError("'{}' is not a valid GitHub project".format(url))

        self._res = [
            re.compile(template.format(match.group('domain'), match.group('owner'), match.group('repository')))
            for template in self.RE_TEMPLATES
        ] + (res or [])

        self.url = url
        self.api_url = 'https://api.github.{}'.format(match.group('domain'))
        self.owner = match.group('owner')
        self.name = match.group('repository')

    def from_string(self, string: str) -> Issue | None:
        for regex in self._res:
            match = regex.match(string)
            if match:
                return self.issue(int(match.group('id')))
        return None

    def credentials(self, required: bool = True, validate: bool = False, save_in_keyring: bool | None = None) -> tuple[str | None, str | None]:
        def validater(username: str, access_token: str) -> bool:
            if '@' in username:
                sys.stderr.write("Provided username contains an '@' symbol. Please make sure to enter your GitHub username, not an email associated with the account\n")
                return False
            response = self.session.get(
                '{}/user'.format(self.api_url),
                headers=dict(Accept=self.ACCEPT_HEADER),
                auth=HTTPBasicAuth(username, access_token),
            )
            expiration = response.headers.get('github-authentication-token-expiration', None)
            if expiration:
                # GitHub can return token expiration in either 'YYYY-MM-DD HH:MM:SS UTC' or 'YYYY-MM-DD HH:MM:SS ±HHMM' format, handle both.
                try:
                    expiration = int(calendar.timegm(datetime.strptime(expiration, '%Y-%m-%d %H:%M:%S UTC').timetuple()))
                except ValueError:
                    expiration = int(calendar.timegm(datetime.strptime(expiration, '%Y-%m-%d %H:%M:%S %z').timetuple()))
            if (expiration is None or expiration > time.time()) and response.status_code == 200 and response.json().get('login') == username:
                return True
            sys.stderr.write('Login to {} for {} failed\n'.format(self.api_url, username))
            return False

        hostname = self.url.split('/')[2]
        token_url = 'https://{}/settings/tokens/new'.format(hostname)

        def prompt() -> str:
            result = "GitHub's API\nProvide {} username and access token to create and update pull requests".format(hostname)
            generate_url = '{}?scopes=repo,workflow&description={}%20Local%20Automation'.format(token_url, self.name)
            sys.stderr.write(
                "A {host} 'Personal access token (classic)' with 'repo' and 'workflow' scopes is required.\n"
                'Generate one at the following URL (options are preconfigured, set your expiration date and then click "Generate token"):\n'
                '{url}\n'.format(host=hostname, url=generate_url),
            )
            if webkitcorepy.Terminal.choose('Would you like to open this URL in your browser?', default='Yes') == 'Yes' and webkitcorepy.Terminal.open_url(generate_url):
                return result
            return '{}\nIf you are on a system without a web browser, open the URL above on another machine'.format(result)

        return webkitcorepy.credentials(
            url=self.api_url,
            required=required,
            name=self._credentials_name(),
            prompt=prompt,
            key_name='token',
            validater=validater,
            validate_existing_credentials=validate,
            save_in_keyring=save_in_keyring,
        )

    def _credentials_name(self) -> str:
        return self.url.split('/')[2].replace('.', '_').upper()

    def username(self) -> str | None:
        # Unlike credentials(), never prompts, so it's safe to call when only the username is needed.
        return webkitcorepy.credential_username(self.api_url, name=self._credentials_name())

    @classmethod
    def decode_json(cls, response: Response) -> Any:
        try:
            return response.json()
        except ValueError:
            return {}

    @classmethod
    def api_error_hint(cls, response: Response) -> str:
        status_code = response.status_code
        if status_code in (403, 429) and (
            response.headers.get('x-ratelimit-remaining') == '0'
            or response.headers.get('retry-after')
        ):
            return cls.RATE_LIMIT_PROMPT
        if status_code in (401, 403):
            return cls.REFRESH_TOKEN_PROMPT
        if status_code // 100 == 5:
            return cls.SERVER_ERROR_PROMPT
        return ''

    def request(
        self, path: str | None = None, params: dict[str, Any] | None = None, method: str = 'GET', headers: dict[str, str] | None = None,
        authenticated: bool | None = None, paginate: bool = True, json: Any = None, error_message: str | webkitcorepy.CallByNeed[str] | None = None,
    ) -> Any:
        headers = {key: value for key, value in headers.items()} if headers else dict()
        headers['Accept'] = headers.get('Accept', self.ACCEPT_HEADER)

        username, access_token = self.credentials(required=bool(authenticated))
        auth = HTTPBasicAuth(username, access_token) if username and access_token else None
        if authenticated is False:
            auth = None
        if authenticated and not auth:
            raise RuntimeError('Request requires authentication, none provided')

        params = {key: value for key, value in params.items()} if params else dict()
        params['per_page'] = params.get('per_page', 100)
        params['page'] = params.get('page', 1)

        url = '{api_url}/repos/{owner}/{name}/{path}'.format(
            api_url=self.api_url,
            owner=self.owner,
            name=self.name,
            path='{}'.format(path) if path else '',
        )
        response = self.session.request(method, url, params=params, headers=headers, auth=auth, json=json)
        if authenticated is None and not auth and response.status_code // 100 == 4:
            return self.request(path=path, params=params, method=method, headers=headers, authenticated=True, paginate=paginate, json=json, error_message=error_message)
        if response.status_code // 100 != 2:
            if error_message:
                sys.stderr.write("{}\n".format(error_message))
            sys.stderr.write("Request to '{}' returned status code '{}'\n".format(url, response.status_code))
            message = self.decode_json(response).get('message')
            if message:
                sys.stderr.write('Message: {}\n'.format(message))
            if auth:
                sys.stderr.write(self.api_error_hint(response))
            return None
        result = response.json()

        while paginate and isinstance(response.json(), list) and len(response.json()) == params['per_page']:
            params['page'] += 1
            response = self.session.get(url, params=params, headers=headers, auth=auth)
            if response.status_code != 200:
                raise OSError("Failed to assemble pagination requests for '{}', failed on page {}".format(url, params['page']))
            result += response.json()
        return result

    def user(self, name: str | None = None, username: int | str | None = None, email: str | None = None) -> User | None:
        user = super(Tracker, self).user(name=name, username=username, email=email)
        if user:
            return user
        if not username:
            raise RuntimeError("Failed to find username for '{}'".format(name or email))

        url = '{api_url}/users/{username}'.format(api_url=self.api_url, username=username)
        response = self.session.get(
            url, auth=HTTPBasicAuth(*self.credentials(required=True)),
            headers=dict(Accept=self.ACCEPT_HEADER),
        )
        if response.status_code // 100 != 2:
            sys.stderr.write("Request to '{}' returned status code '{}'\n".format(url, response.status_code))
            message = self.decode_json(response).get('message')
            if message:
                sys.stderr.write('Message: {}\n'.format(message))
            sys.stderr.write(self.api_error_hint(response))
            return None

        data = response.json()
        return self.users.create(
            name=data.get('name', username),
            username=username,
            emails=[data.get('email')],
        )

    @webkitcorepy.decorators.Memoize()
    def me(self) -> User | None:
        username, _ = self.credentials(required=True)
        return self.user(username=username)

    def issue(self, id: int | str) -> Issue:
        return Issue(id=int(id), tracker=self)

    def populate(self, issue: Issue, member: str | None = None) -> Issue:
        issue._link = '{}/issues/{}'.format(self.url, issue.id)
        issue._project = self.name
        issue._keywords = []  # We don't yet have a defined idiom for "keywords" in GitHub Issues
        issue._classification = ''  # We don't yet have a defined idiom for "classification" in GitHub issues
        issue._related_links = []  # We don't yet have a defined idiom for "related links" in GitHub issues
        issue._source_changes = []  # We need to parse the issue to find any source changes

        if member in ('title', 'timestamp', 'modified', 'creator', 'opened', 'assignee', 'description', 'project', 'component', 'version', 'labels', 'milestone'):
            response = self.request(path='issues/{}'.format(issue.id))
            if response:
                issue._title = response['title']
                issue._timestamp = int(calendar.timegm(datetime.strptime(response['created_at'], '%Y-%m-%dT%H:%M:%SZ').timetuple()))
                issue._modified = int(calendar.timegm(datetime.strptime(response['updated_at'], '%Y-%m-%dT%H:%M:%SZ').timetuple()))
                issue._creator = self.user(username=response['user']['login']) if response.get('user') else None
                issue._description = response['body']
                issue._opened = response['state'] != 'closed'
                issue._assignee = self.user(username=response['assignee']['login']) if response.get('assignee') else None
                issue._milestone = (response.get('milestone') or {}).get('title', '')

                issue._labels = []
                for label in response.get('labels', []):
                    if not label.get('name'):
                        continue
                    issue._labels.append(label['name'])
                    if self.component_color and label.get('color') == self.component_color:
                        issue._component = label['name']
                    if self.version_color and label.get('color') == self.version_color:
                        issue._version = label['name']
            else:
                sys.stderr.write("Failed to fetch '{}'\n".format(issue.link))

        if member == 'watchers':
            issue._watchers = []
            usernames: set[int | str | None] = set()
            response = self.request(path='issues/{}'.format(issue.id))
            if response:
                for assignee in response['assignees']:
                    watcher = self.user(username=assignee['login'])
                    if not watcher or watcher.username in usernames:
                        continue
                    usernames.add(watcher.username)
                    issue._watchers.append(watcher)
            else:
                sys.stderr.write("Failed to fetch '{}'\n".format(issue.link))

            for text in [issue.description] + [comment.content for comment in issue.comments]:
                if not text:
                    continue
                for match in self.USERNAME_RE.findall(text):
                    if match[1] in usernames:
                        continue
                    user = self.user(username=match[1])
                    if not user:
                        continue
                    usernames.add(user.username)
                    issue._watchers.append(user)

        if member == 'comments':
            response = self.request(path='issues/{}/comments'.format(issue.id))
            issue._comments = []
            for node in response or []:
                username = node.get('user', {}).get('login')
                if not username:
                    continue
                tm = node.get('updated_at', node.get('created_at'))
                if tm:
                    tm = int(calendar.timegm(datetime.strptime(tm, '%Y-%m-%dT%H:%M:%SZ').timetuple()))

                issue._comments.append(Issue.Comment(
                    user=self.user(username=username),
                    timestamp=tm,
                    content=node.get('body'),
                ))

        if member == 'references':
            issue._references = []
            refs = set()

            for text in [issue.description] + [comment.content for comment in issue.comments]:
                if not text:
                    continue
                for match in self.ISSUE_LINK_RE.findall(text):
                    candidate = self.issue(int(match))
                    if candidate.link in refs or candidate.id == issue.id:
                        continue
                    issue._references.append(candidate)
                    refs.add(candidate.link)

                for match in self.REFERENCE_RE.findall(text):
                    referenced = GenericTracker.from_string(match[0])
                    if not referenced or referenced.link in refs or referenced.id == issue.id:
                        continue
                    issue._references.append(referenced)
                    refs.add(referenced.link)

            response = self.request(path='issues/{}/timeline'.format(issue.id))
            if response:
                for event in response:
                    if not event.get('event'):
                        continue
                    id = event.get('source', {}).get('issue', {}).get('number', None)
                    if not id:
                        continue
                    candidate = self.issue(id)
                    if candidate.link in refs or candidate.id == issue.id:
                        continue
                    issue._references.append(candidate)
                    refs.add(candidate.link)

        return issue

    def set(
        self, issue: Issue, assignee: User | None = None, opened: bool | None = None, why: str | None = None,
        project: str | None = None, component: str | None = None, version: str | None = None, labels: list[str] | None = None,
        original: Issue | None = None, source_changes: list[str] | None = None, state: str | None = None, substate: str | None = None,
        see_also: list[str] | None = None, title: str | None = None, **properties: Any,
    ) -> Issue | Issue.Comment | None:
        update_dict: dict[str, Any] = dict()

        if properties:
            raise TypeError("'{}' is an invalid property".format(list(properties.keys())[0]))

        if title is not None:
            if not title:
                raise ValueError('Title cannot be empty')
            update_dict['title'] = title

        if assignee:
            if not isinstance(assignee, User):
                raise TypeError("Must assign to '{}', not '{}'".format(User, type(assignee)))
            issue._assignee = self.user(name=assignee.name, username=assignee.username, email=assignee.email)
            if not issue._assignee:
                return None
            assignees = [issue._assignee.username]
            if self.add_assignees(issue, assignees) != assignees:
                return None

        if opened is not None:
            issue._opened = bool(opened)
            update_dict['state'] = 'open' if issue._opened else 'closed'

        if project or component or version:
            if not self.projects:
                raise ValueError("No components are defined for '{}'".format(self.url))
            project = project or self.name
            if project != self.name:
                raise ValueError("Project should be '{}' not '{}'".format(self.name, project))

            components = sorted(self.projects.get(project, {}).get('components', {}).keys())
            if not component and len(components) == 1:
                component = components[0]
            if component and component not in components:
                raise ValueError("'{}' is not a recognized component of '{}'".format(component, project))

            versions = self.projects.get(project, {}).get('versions', [])
            if not version and len(versions) == 1:
                version = versions[0]
            if version and version not in versions:
                raise ValueError("'{}' is not a recognized version of '{}'".format(version, project))

            labels = (labels or issue.labels or [])
            index = 0
            while index < len(labels):
                label = labels[index]
                color = self.labels.get(label, {}).get('color')
                if color and component and color == self.component_color:
                    labels.pop(index)
                elif color and version and color == self.version_color:
                    labels.pop(index)
                else:
                    index += 1
            if component:
                labels.append(component)
            if version:
                labels.append(version)

        if labels is not None:
            for label in labels:
                if not self.labels.get(label):
                    raise ValueError("'{}' is not a label for '{}'".format(label, self.url))
            response = self.request(
                'issues/{id}/labels'.format(id=issue.id),
                method='PUT',
                authenticated=True,
                json=dict(labels=labels),
                error_message=webkitcorepy.CallByNeed(lambda: f"Failed to modify '{issue}'")
            )
            if not response:
                if not update_dict:
                    return None
            elif project and component and version:
                issue._project = project
                issue._component = component
                issue._version = version

        if update_dict:
            update_dict['number'] = [issue.id]
            response = self.request(
                'issues/{id}'.format(id=issue.id),
                method='PATCH',
                authenticated=True,
                json=update_dict,
                error_message=webkitcorepy.CallByNeed(lambda: f"Failed to modify '{issue}'")
            )
            if not response:
                if opened is not None:
                    issue._opened = None
                return None
            if title is not None:
                issue._title = title

        if source_changes:
            sys.stderr.write('GitHub does not support source changes at this time\n')
            return None

        if state or substate:
            sys.stderr.write('GitHub does not support state at this time\n')
            return None

        if see_also:
            sys.stderr.write('GitHub does not support the see_also field at this time\n')
            return None

        result: Issue | Issue.Comment | None = issue
        if result and original:
            result = self.add_comment(issue, 'Duplicate of #{}'.format(original.id))
        if result and why:
            result = self.add_comment(issue, why)
        return result

    def add_assignees(self, issue: Issue, assignees: list[int | str | None]) -> list[str]:
        response = self.request(
            'issues/{id}/assignees'.format(id=issue.id),
            method='POST',
            authenticated=True,
            json={'assignees': assignees},
            error_message=webkitcorepy.CallByNeed(lambda: f"Failed to modify '{issue}'")
        )
        if not response:
            issue._assignee = None
            sys.stderr.write('Could not add any assignee(s) to issue')
            return []
        response_assignees = [assignee.get('login') for assignee in response.get('assignees', [])]
        missed_assignees = [assignee for assignee in assignees if assignee not in response_assignees]
        if missed_assignees:
            sys.stderr.write('Could not assign {} to issue'.format(missed_assignees))
        return response_assignees

    def add_comment(self, issue: Issue, text: str) -> Issue.Comment | None:
        data = self.request(
            'issues/{id}/comments'.format(id=issue.id),
            method='POST',
            authenticated=True,
            json=dict(body=text),
            error_message=webkitcorepy.CallByNeed(lambda: f"Failed to add comment to '{issue}'")
        )
        if not data:
            return None

        tm = data.get('updated_at', data.get('created_at'))
        if tm:
            tm = int(calendar.timegm(datetime.strptime(tm, '%Y-%m-%dT%H:%M:%SZ').timetuple()))
        else:
            tm = int(time.time())

        result = Issue.Comment(
            user=self.user(username=data.get('user', {}).get('login')),
            timestamp=tm,
            content=data.get('body'),
        )
        if issue._comments is None:
            self.populate(issue, 'comments')
        else:
            issue._comments.append(result)
        return result

    @property
    @webkitcorepy.decorators.Memoize()
    def labels(self) -> dict[str, dict[str, Any]]:
        response = self.request('labels')
        result = {}
        for label in response:
            if 'name' not in label:
                continue
            result[label['name']] = dict(
                color=label.get('color'),
                description=label.get('description'),
            )
        return result

    @property
    def projects(self) -> dict[str, dict[str, Any]]:
        result: dict[str, Any] = dict(
            versions=[],
            components=dict(),
        )
        for name, details in self.labels.items():
            if details.get('color') == self.component_color:
                result['components'][name] = details
            elif details.get('color') == self.version_color:
                result['versions'].append(name)

        result['versions'] = list(sorted(result['versions']))
        if result['versions'] or result['components']:
            return {self.name: result}
        return {}

    def create(
        self, title: str, description: str,
        project: str | None = None, component: str | None = None, version: str | None = None,
        labels: list[str] | None = None, assign: bool = True,
    ) -> Issue | None:
        if not title:
            raise ValueError('Must define title to create issue')
        if not description:
            raise ValueError('Must define description to create issue')

        if self.projects:
            if not project and len(self.projects.keys()) == 1:
                project = list(self.projects.keys())[0]
            if project not in self.projects:
                raise ValueError("'{}' is not a recognized product on {}".format(project, self.url))

            if not component and len(self.projects[project]['components'].keys()) == 1:
                component = list(self.projects[project]['components'].keys())[0]
            elif not component:
                component = webkitcorepy.Terminal.choose(
                    "What component in '{}' should the bug be associated with?".format(project),
                    options=sorted(self.projects[project]['components'].keys()), numbered=True,
                )
            if component not in self.projects[project]['components']:
                raise ValueError("'{}' is not a recognized component in '{}'".format(component, project))

            if version:
                if version not in self.projects[project]['versions']:
                    raise ValueError("'{}' is not a recognized version for '{}'".format(version, project))

        else:
            if project:
                raise ValueError("No 'projects' defined, cannot specify 'project'")
            if component:
                raise ValueError("No 'projects' defined, cannot specify 'component'")
            if version:
                raise ValueError("No 'projects' defined, cannot specify 'version'")

        labels = labels or []
        if component:
            labels.append(component)
        if version:
            labels.append(version)

        for label in labels or []:
            if label not in self.labels:
                raise ValueError("'{}' is not a recognized label in '{}'".format(label, self.url))

        data: dict[str, Any] = dict(
            title=title,
            body=description,
        )
        if labels:
            data['labels'] = labels
        if assign:
            me = self.me()
            if not me:
                raise RuntimeError('Failed to determine the current GitHub user')
            data['assignee'] = me.username

        response = self.request(
            'issues',
            method='POST',
            authenticated=True,
            json=data,
            error_message="Failed to create issue"
        )
        if not response:
            return None

        return self.issue(response['number'])

    def parse_error(self, json: dict[str, Any]) -> str:
        message = json.get('message', 'Empty Message')
        error_messages = []
        for error in json.get('errors', []):
            error_message = '---\tERROR\t---\n'

            if not isinstance(error, dict):
                error_message += str(error) + '\n'
                error_messages.append(error_message)
                continue

            code = error.get('code')
            if code:
                type = self.ERROR_MAP.get(code, '')
                if code == 'custom':
                    type = error['message']

                error_message += 'Type: {}\n'.format(type)

            resource = error.get('resource')
            if resource:
                error_message += 'Resource: {}\n'.format(resource)

            field = error.get('field')
            if field:
                error_message += 'Field: {}\n'.format(field)

            error_message += '---\t---\t---\n'
            error_messages.append(error_message)

        documentation_url = json.get('documentation_url')
        if documentation_url:
            error_messages += 'Documentation URL: {}\n'.format(documentation_url)

        return 'Error Message: {}\n{}'.format(message, ''.join(error_messages))

    def cc_radar(self, issue: Issue, block: bool = False, timeout: float | None = None, radar: Issue | None = None) -> None:
        sys.stderr.write('No radar CC implemented for GitHub Issues\n')
        return None
