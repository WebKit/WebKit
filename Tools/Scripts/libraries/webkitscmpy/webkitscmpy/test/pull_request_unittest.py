# Copyright (C) 2021-2025 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
# 1.  Redistributions of source code must retain the above copyright
#    notice, this list of conditions and the following disclaimer.
# 2.  Redistributions in binary form must reproduce the above copyright
#    notice, this list of conditions and the following disclaimer in the
#    documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
# EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
# DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
# (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
# LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
# ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
# SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

import logging
import os
import time
import unittest
from contextlib import contextmanager
from unittest.mock import patch

from webkitbugspy import Tracker, bugzilla, github, radar
from webkitbugspy import mocks as bmocks
from webkitbugspy.mocks.radar import RadarModel
from webkitcorepy import OutputCapture, testing
from webkitcorepy.mocks import Environment
from webkitcorepy.mocks import Terminal as MockTerminal

from webkitscmpy import Commit, CommitClassifier, Contributor, PullRequest, local, mocks, program, remote


class TestPullRequest(unittest.TestCase):
    def test_representation(self):
        self.assertEqual('PR 123 | [scoping] Bug to fix', str(PullRequest(123, title='[scoping] Bug to fix')))
        self.assertEqual('PR 1234', str(PullRequest(1234)))

    def test_title_for(self):
        self.assertEqual('[scoping] Fix the bug', program.PullRequest.title_for([
            Commit(hash='11aa76f9fc380e9fe06157595f95c7f9', message='[scoping] Fix the bug\nhttps://bugs.webkit.org/1234\n'),
            Commit(hash='53ea230fcedbce327eb1c45a6ab65a88', message='[scoping] Fix the test\nhttps://bugs.webkit.org/1234\n'),
        ]))

    def test_title_for_common_prefix(self):
        self.assertEqual('[scoping] Fix the', program.PullRequest.title_for([
            Commit(hash='11aa76f9fc380e9fe06157595f95c7f9', message='[scoping] Fix the bug\nhttps://bugs.webkit.org/1234\n'),
            Commit(hash='53ea230fcedbce327eb1c45a6ab65a88', message='[scoping] Fix the test\nhttps://bugs.webkit.org/1234\n'),
        ], 'common-prefix'))

    def test_title_for_common_prefix_parts(self):
        self.assertEqual('[scoping] Bug to fix', program.PullRequest.title_for([
            Commit(hash='11aa76f9fc380e9fe06157595f95c7f9', message='[scoping] Bug to fix (Part 2)\n'),
            Commit(hash='53ea230fcedbce327eb1c45a6ab65a88', message='[scoping] Bug to fix (Part 1)\n'),
        ], 'common-prefix'))

    def test_title_for_common_prefix_none_shared(self):
        self.assertEqual('Fix the bug', program.PullRequest.title_for([
            Commit(hash='11aa76f9fc380e9fe06157595f95c7f9', message='Fix the bug\n'),
            Commit(hash='53ea230fcedbce327eb1c45a6ab65a88', message='Add a test\n'),
        ], 'common-prefix'))

    def test_title_for_no_message(self):
        self.assertEqual('???', program.PullRequest.title_for([Commit(hash='11aa76f9fc380e9fe06157595f95c7f9')]))

    def test_create_body_single_linked(self):
        self.assertEqual(
            PullRequest.create_body(None, [Commit(
                hash='11aa76f9fc380e9fe06157154f32b304e8dc4749',
                message='[scoping] Bug to fix\nhttps://bugs.webkit.org/1234\nrdar://1234\n\nReviewed by Tim Contributor.\n',
            )]), '''#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
<pre>
[scoping] Bug to fix
<a href="https://bugs.webkit.org/1234">https://bugs.webkit.org/1234</a>
<a href="https://rdar.apple.com/1234">rdar://1234</a>

Reviewed by Tim Contributor.
</pre>''',
        )

    def test_create_body_single_linked_punctuation(self):
        self.assertEqual(
            PullRequest.create_body(None, [Commit(
                hash='11aa76f9fc380e9fe06157154f32b304e8dc4749',
                message='[scoping] Bug to fix\nhttps://bugs.webkit.org/1234\n(rdar://1234)\n\nReviewed by Tim Contributor.\n',
            )]), '''#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
<pre>
[scoping] Bug to fix
<a href="https://bugs.webkit.org/1234">https://bugs.webkit.org/1234</a>
(<a href="https://rdar.apple.com/1234">rdar://1234</a>)

Reviewed by Tim Contributor.
</pre>''',
        )

    def test_create_body_commit_identifiers(self):
        self.assertEqual(
            PullRequest.create_body(None, [Commit(
                hash='11aa76f9fc380e9fe06157154f32b304e8dc4749',
                message='[scoping] Bug to fix\nCherry-picked from 301069@main.\nAlso related to 297297.521@safari-7622-branch.\n\nReviewed by Tim Contributor.\n',
            )]), '''#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
<pre>
[scoping] Bug to fix
Cherry-picked from <a href="https://commits.webkit.org/301069@main">301069@main</a>.
Also related to <a href="https://commits.webkit.org/297297.521@safari-7622-branch">297297.521@safari-7622-branch</a>.

Reviewed by Tim Contributor.
</pre>''',
        )

    def test_create_body_commit_identifiers_in_urls(self):
        self.assertEqual(
            PullRequest.create_body(None, [Commit(
                hash='11aa76f9fc380e9fe06157154f32b304e8dc4749',
                message='[scoping] Bug to fix\n291838@main did not fix the issue.\n\nReviewed by Tim Contributor.\n\n    Canonical link: https://commits.webkit.org/296933@main\nCanonical link: https://commits.webkit.org/289651.600@safari-7621-branch\n',
            )]), '''#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
<pre>
[scoping] Bug to fix
<a href="https://commits.webkit.org/291838@main">291838@main</a> did not fix the issue.

Reviewed by Tim Contributor.

    Canonical link: <a href="https://commits.webkit.org/296933@main">https://commits.webkit.org/296933@main</a>
Canonical link: <a href="https://commits.webkit.org/289651.600@safari-7621-branch">https://commits.webkit.org/289651.600@safari-7621-branch</a>
</pre>''',
        )

    def test_create_body_single_no_link(self):
        self.assertEqual(
            PullRequest.create_body(None, [Commit(
                hash='11aa76f9fc380e9fe06157154f32b304e8dc4749',
                message='[scoping] Bug to fix\n\nReviewed by Tim Contributor.\n',
            )], linkify=False), '''#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
```
[scoping] Bug to fix

Reviewed by Tim Contributor.
```''',
        )

    def test_parse_body_single(self):
        body, commits = PullRequest.parse_body('''#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
```
[scoping] Bug to fix

Reviewed by Tim Contributor.
```''')
        self.assertIsNone(body)
        self.assertEqual(len(commits), 1)
        self.assertEqual(commits[0].hash, '11aa76f9fc380e9fe06157154f32b304e8dc4749')
        self.assertEqual(commits[0].message, '[scoping] Bug to fix\n\nReviewed by Tim Contributor.')

    def test_parse_body_single_ews(self):
        body, commits = PullRequest.parse_body('''#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
```
[scoping] Bug to fix

Reviewed by Tim Contributor.
```<!--EWS-Status-Bubble-Start-->
...
<!--EWS-Status-Bubble-End-->''')
        self.assertIsNone(body)
        self.assertEqual(len(commits), 1)
        self.assertEqual(commits[0].hash, '11aa76f9fc380e9fe06157154f32b304e8dc4749')
        self.assertEqual(commits[0].message, '[scoping] Bug to fix\n\nReviewed by Tim Contributor.')


    def test_create_body_multiple_linked(self):
        self.assertEqual(
            PullRequest.create_body(None, [Commit(
                hash='11aa76f9fc380e9fe06157154f32b304e8dc4749',
                message='[scoping] Bug to fix (Part 3)\nhttps://bugs.webkit.org/1234\n\nReviewed by Tim Contributor.\n',
            ), Commit(
                hash='53ea230fcedbce327eb1c45a6ab65a88de864505',
                message='[scoping] Bug to fix (Part 2)\n<http://bugs.webkit.org/1234>\n\nReviewed by Tim Contributor.\n',
            ), Commit(
                hash='ccc39e76f938a1685e388991fc3127a85d0be0f0',
                message='[scoping] Bug to fix (Part 1)\n<rdar:///1234>\n\nReviewed by Tim Contributor.\n',
            )]), '''#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
<pre>
[scoping] Bug to fix (Part 3)
<a href="https://bugs.webkit.org/1234">https://bugs.webkit.org/1234</a>

Reviewed by Tim Contributor.
</pre>
----------------------------------------------------------------------
#### 53ea230fcedbce327eb1c45a6ab65a88de864505
<pre>
[scoping] Bug to fix (Part 2)
&lt;<a href="http://bugs.webkit.org/1234">http://bugs.webkit.org/1234</a>&gt;

Reviewed by Tim Contributor.
</pre>
----------------------------------------------------------------------
#### ccc39e76f938a1685e388991fc3127a85d0be0f0
<pre>
[scoping] Bug to fix (Part 1)
&lt;<a href="https://rdar.apple.com//1234">rdar:///1234</a>&gt;

Reviewed by Tim Contributor.
</pre>''',
        )

    def test_create_body_multiple_no_link(self):
        self.assertEqual(
            PullRequest.create_body(None, [Commit(
                hash='11aa76f9fc380e9fe06157154f32b304e8dc4749',
                message='[scoping] Bug to fix (Part 2)\nhttps://bugs.webkit.org/1234\n\nReviewed by Tim Contributor.\n',
            ), Commit(
                hash='53ea230fcedbce327eb1c45a6ab65a88de864505',
                message='[scoping] Bug to fix (Part 1)\n<http://bugs.webkit.org/1234>\n\nReviewed by Tim Contributor.\n',
            )], linkify=False), '''#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
```
[scoping] Bug to fix (Part 2)
https://bugs.webkit.org/1234

Reviewed by Tim Contributor.
```
----------------------------------------------------------------------
#### 53ea230fcedbce327eb1c45a6ab65a88de864505
```
[scoping] Bug to fix (Part 1)
<http://bugs.webkit.org/1234>

Reviewed by Tim Contributor.
```''',
        )

    def test_parse_body_multiple(self):
        body, commits = PullRequest.parse_body('''#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
```
[scoping] Bug to fix (Part 2)

Reviewed by Tim Contributor.
```
----------------------------------------------------------------------
#### 53ea230fcedbce327eb1c45a6ab65a88de864505
```
[scoping] Bug to fix (Part 1)

Reviewed by Tim Contributor.
```''')
        self.assertIsNone(body)
        self.assertEqual(len(commits), 2)

        self.assertEqual(commits[0].hash, '11aa76f9fc380e9fe06157154f32b304e8dc4749')
        self.assertEqual(commits[0].message, '[scoping] Bug to fix (Part 2)\n\nReviewed by Tim Contributor.')

        self.assertEqual(commits[1].hash, '53ea230fcedbce327eb1c45a6ab65a88de864505')
        self.assertEqual(commits[1].message, '[scoping] Bug to fix (Part 1)\n\nReviewed by Tim Contributor.')

    def test_parse_html_body_multiple(self):
        body, commits = PullRequest.parse_body('''#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
<pre>
[scoping] Bug to fix (Part 2)
<a href="https://bugs.webkit.org/1234">https://bugs.webkit.org/1234</a>

Reviewed by Tim Contributor.
</pre>
----------------------------------------------------------------------
#### 53ea230fcedbce327eb1c45a6ab65a88de864505
<pre>
[scoping] Bug to fix (Part 1)
&lt;<a href="http://bugs.webkit.org/1234">http://bugs.webkit.org/1234</a>&gt;

Reviewed by Tim Contributor.
</pre>''')
        self.assertIsNone(body)
        self.assertEqual(len(commits), 2)

        self.assertEqual(commits[0].hash, '11aa76f9fc380e9fe06157154f32b304e8dc4749')
        self.assertEqual(commits[0].message, '[scoping] Bug to fix (Part 2)\nhttps://bugs.webkit.org/1234\n\nReviewed by Tim Contributor.')

        self.assertEqual(commits[1].hash, '53ea230fcedbce327eb1c45a6ab65a88de864505')
        self.assertEqual(commits[1].message, '[scoping] Bug to fix (Part 1)\n<http://bugs.webkit.org/1234>\n\nReviewed by Tim Contributor.')

    def test_create_body_empty(self):
        self.assertEqual(
            PullRequest.create_body(None, [Commit(hash='11aa76f9fc380e9fe06157154f32b304e8dc4749')]),
            '''#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
<pre>
???
</pre>''',
        )

    def test_parse_body_empty(self):
        body, commits = PullRequest.parse_body('''#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
```
???
```''')
        self.assertIsNone(body)
        self.assertEqual(len(commits), 1)
        self.assertEqual(commits[0].hash, '11aa76f9fc380e9fe06157154f32b304e8dc4749')
        self.assertEqual(commits[0].message, None)

    def test_parse_html_body_empty(self):
        body, commits = PullRequest.parse_body('''#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
<pre>
???
</pre>''')
        self.assertIsNone(body)
        self.assertEqual(len(commits), 1)
        self.assertEqual(commits[0].hash, '11aa76f9fc380e9fe06157154f32b304e8dc4749')
        self.assertEqual(commits[0].message, None)

    def test_create_body_comment(self):
        self.assertEqual(
            PullRequest.create_body('Comment body', [Commit(
                hash='11aa76f9fc380e9fe06157154f32b304e8dc4749',
                message='[scoping] Bug to fix\n\nReviewed by Tim Contributor.\n',
            )]), '''Comment body

----------------------------------------------------------------------
#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
<pre>
[scoping] Bug to fix

Reviewed by Tim Contributor.
</pre>''',
        )

    def test_parse_body_with_comment_single(self):
        body, commits = PullRequest.parse_body('''Comment body

----------------------------------------------------------------------
#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
```
[scoping] Bug to fix

Reviewed by Tim Contributor.
```''')
        self.assertEqual(body, 'Comment body')
        self.assertEqual(len(commits), 1)
        self.assertEqual(commits[0].hash, '11aa76f9fc380e9fe06157154f32b304e8dc4749')
        self.assertEqual(commits[0].message, '[scoping] Bug to fix\n\nReviewed by Tim Contributor.')

    def test_parse_html_body_single(self):
        body, commits = PullRequest.parse_body('''Comment body

----------------------------------------------------------------------
#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
<pre>
[scoping] Bug to fix

Reviewed by Tim Contributor.
</pre>''')
        self.assertEqual(body, 'Comment body')
        self.assertEqual(len(commits), 1)
        self.assertEqual(commits[0].hash, '11aa76f9fc380e9fe06157154f32b304e8dc4749')
        self.assertEqual(commits[0].message, '[scoping] Bug to fix\n\nReviewed by Tim Contributor.')

    def test_parse_html_body_single_links(self):
        body, commits = PullRequest.parse_body('''Comment body

----------------------------------------------------------------------
#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
<pre>
[scoping] Bug to fix
<a href="https://bugs.webkit.org/1234">https://bugs.webkit.org/1234</a>
<a href="https://rdar.apple.com/1234">rdar://1234</a>

Reviewed by Tim Contributor.
</pre>''')
        self.assertEqual(body, 'Comment body')
        self.assertEqual(len(commits), 1)
        self.assertEqual(commits[0].hash, '11aa76f9fc380e9fe06157154f32b304e8dc4749')
        self.assertEqual(commits[0].message, '[scoping] Bug to fix\nhttps://bugs.webkit.org/1234\nrdar://1234\n\nReviewed by Tim Contributor.')

    def test_parse_html_body_single_ews(self):
        body, commits = PullRequest.parse_body('''Comment body

----------------------------------------------------------------------
#### 11aa76f9fc380e9fe06157154f32b304e8dc4749
<pre>
[scoping] Bug to fix

Reviewed by Tim Contributor.
</pre><!--EWS-Status-Bubble-Start-->
...
<!--EWS-Status-Bubble-End-->''')
        self.assertEqual(body, 'Comment body')
        self.assertEqual(len(commits), 1)
        self.assertEqual(commits[0].hash, '11aa76f9fc380e9fe06157154f32b304e8dc4749')
        self.assertEqual(commits[0].message, '[scoping] Bug to fix\n\nReviewed by Tim Contributor.')


class TestDoPullRequest(testing.PathTestCase):
    basepath = 'mock/repository'
    BUGZILLA = 'https://bugs.example.com'

    def setUp(self):
        super(TestDoPullRequest, self).setUp()
        os.mkdir(os.path.join(self.path, '.git'))
        os.mkdir(os.path.join(self.path, '.svn'))

    def test_svn(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.local.Git(), mocks.local.Svn(self.path), patch('webkitbugspy.Tracker._trackers', []):
            self.assertEqual(1, program.main(
                args=('pull-request',),
                path=self.path,
            ))
        self.assertEqual(captured.root.log.getvalue(), '')
        self.assertEqual(captured.stderr.getvalue(), "Can only 'pull-request' on a native Git repository\n")

    def test_none(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.local.Git(), mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            self.assertEqual(1, program.main(
                args=('pull-request',),
                path=self.path,
            ))
        self.assertEqual(captured.stderr.getvalue(), "Can only 'pull-request' on a native Git repository\n")

    def test_no_modified(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.local.Git(self.path), mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            self.assertEqual(1, program.main(
                args=('pull-request', '-i', 'pr-branch', '-v'),
                path=self.path,
            ))
        self.assertEqual(
            '\n'.join([line for line in captured.root.log.getvalue().splitlines() if 'Mock process' not in line]),
            "Creating the local development branch 'eng/pr-branch'...",
        )
        self.assertEqual(captured.stderr.getvalue(), 'No modified files\n')

    def test_staged(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.local.Git(self.path) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            repo.staged['added.txt'] = 'added'
            self.assertEqual(1, program.main(
                args=('pull-request', '-i', 'pr-branch', '-v'),
                path=self.path,
            ))
            self.assertDictEqual(repo.staged, {})
            self.assertEqual(repo.head.hash, 'c28f53f7fabd7bd9535af890cb7dc473cb342999')

        self.assertEqual(
            '\n'.join([line for line in captured.root.log.getvalue().splitlines() if 'Mock process' not in line]),
            """Creating the local development branch 'eng/pr-branch'...
Creating commit...
Rebasing 'eng/pr-branch' on 'main'...
Rebased 'eng/pr-branch' on 'main!'
Running pre-PR checks...
No pre-PR checks to run""")
        self.assertEqual(captured.stdout.getvalue(), "Created the local development branch 'eng/pr-branch'\n")
        self.assertEqual(captured.stderr.getvalue(), "'{}' doesn't have a recognized remote\n".format(self.path))

    def test_modified(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.local.Git(self.path) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            repo.modified['modified.txt'] = 'diff'
            self.assertEqual(1, program.main(
                args=('pull-request', '-i', 'pr-branch', '-v'),
                path=self.path,
            ))
            self.assertDictEqual(repo.modified, dict())
            self.assertDictEqual(repo.staged, dict())
            self.assertEqual(repo.head.hash, '488ea15fdbafb3ddfe827f913776208ad3217d79')

        self.assertEqual(captured.stderr.getvalue(), "'{}' doesn't have a recognized remote\n".format(self.path))
        self.assertEqual(
            '\n'.join([line for line in captured.root.log.getvalue().splitlines() if 'Mock process' not in line]),
            """Creating the local development branch 'eng/pr-branch'...
    Adding modified.txt...
Creating commit...
Rebasing 'eng/pr-branch' on 'main'...
Rebased 'eng/pr-branch' on 'main!'
Running pre-PR checks...
No pre-PR checks to run""")

    def test_github(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub() as remote, mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):

            repo.staged['added.txt'] = 'added'
            self.assertEqual(0, program.main(
                args=('pull-request', '-i', 'pr-branch', '-v', '--no-history'),
                path=self.path,
            ))
            self.assertEqual(local.Git(self.path).remote().pull_requests.get(1).draft, False)

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created the local development branch 'eng/pr-branch'\n"
            "Created 'PR 1 | [Testing] Creating commits'!\n"
            "https://github.example.com/WebKit/WebKit/pull/1\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Creating the local development branch 'eng/pr-branch'...",
                'Creating commit...',
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Creating pull-request for 'eng/pr-branch'...",
            ],
        )

    @contextmanager
    def feature_branch_repository(self, branch, merge_bases):
        def merge_base_hash(repository, ref_a, ref_b):
            self.assertEqual(ref_a, 'HEAD')
            return merge_bases[ref_b]

        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub() as remote, mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []), patch.object(
            program.PullRequest, 'merge_base_hash', side_effect=merge_base_hash,
        ), patch.object(program.PullRequest, 'title_for', wraps=program.PullRequest.title_for) as title_for:
            repo.commits[branch] = repo.commits['branch-a'] + [Commit(
                hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                branch=branch,
                author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                identifier=f'2.3@{branch}',
                timestamp=int(time.time()),
                message='[Testing] Targeting branch-a',
            )]
            repo.head = repo.commits[branch][-1]
            yield captured, repo, title_for

    def test_github_into(self):
        with self.feature_branch_repository('eng/pr-branch', {
            'remotes/origin/main': 'fff83bb2d9171b4d9196e977eb0508fd57e7a08d',
            'remotes/origin/branch-a': '621652add7fc416099bd2063366cc38ff61afe36',
        }) as (captured, repo, title_for):
            self.assertEqual(0, program.main(
                args=('pull-request', '--into', 'branch-a', '--no-rebase', '-v', '--no-history'),
                path=self.path,
            ))
            self.assertEqual(local.Git(self.path).remote().pull_requests.get(1).base, 'branch-a')
            self.assertEqual([commit.hash for commit in title_for.call_args[0][0]], [repo.head.hash])
            self.assertEqual(local.Git(self.path).config().get('branch.eng/pr-branch.into'), 'branch-a')

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 1 | [Testing] Targeting branch-a'!\n"
            "https://github.example.com/WebKit/WebKit/pull/1\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')

    def test_github_into_recorded(self):
        with self.feature_branch_repository('eng/pr-branch', {
            'remotes/origin/main': 'fff83bb2d9171b4d9196e977eb0508fd57e7a08d',
            'remotes/origin/branch-a': '621652add7fc416099bd2063366cc38ff61afe36',
        }) as (captured, repo, title_for):
            repo.edit_config('branch.eng/pr-branch.into', 'branch-a')
            self.assertEqual(0, program.main(
                args=('pull-request', '--no-rebase', '-v', '--no-history'),
                path=self.path,
            ))
            self.assertEqual(local.Git(self.path).remote().pull_requests.get(1).base, 'branch-a')
            self.assertEqual([commit.hash for commit in title_for.call_args[0][0]], [repo.head.hash])

        self.assertEqual(captured.stderr.getvalue(), '')

    def test_github_into_upstream(self):
        with self.feature_branch_repository('eng/pr-branch', {
            'remotes/origin/main': 'fff83bb2d9171b4d9196e977eb0508fd57e7a08d',
            'remotes/origin/branch-a': '621652add7fc416099bd2063366cc38ff61afe36',
        }) as (captured, repo, title_for):
            repo.edit_config('branch.eng/pr-branch.remote', 'origin')
            repo.edit_config('branch.eng/pr-branch.merge', 'refs/heads/branch-a')
            self.assertEqual(0, program.main(
                args=('pull-request', '--no-rebase', '-v', '--no-history'),
                path=self.path,
            ))
            self.assertEqual(local.Git(self.path).remote().pull_requests.get(1).base, 'branch-a')
            self.assertEqual(local.Git(self.path).config().get('branch.eng/pr-branch.into'), 'branch-a')

        self.assertEqual(captured.stderr.getvalue(), '')

    def test_github_into_default_branch(self):
        with self.feature_branch_repository('eng/pr-branch', {
            'remotes/origin/main': 'fff83bb2d9171b4d9196e977eb0508fd57e7a08d',
        }) as (captured, repo, title_for):
            repo.edit_config('branch.eng/pr-branch.into', 'branch-a')
            self.assertEqual(0, program.main(
                args=('pull-request', '--into', 'main', '--no-rebase', '-v', '--no-history'),
                path=self.path,
            ))
            self.assertEqual(local.Git(self.path).remote().pull_requests.get(1).base, 'main')
            self.assertIsNone(local.Git(self.path).config().get('branch.eng/pr-branch.into'))

        self.assertEqual(captured.stderr.getvalue(), '')

    def test_github_into_replayed(self):
        with self.feature_branch_repository('eng/pr-branch', {
            'remotes/origin/main': 'd8bce26fa65c6fc8f39c17927abb77f69fab82fc',
            'remotes/origin/branch-a': 'fff83bb2d9171b4d9196e977eb0508fd57e7a08d',
        }) as (captured, repo, title_for):
            repo.head = repo.commits['eng/squash-branch'][-1]
            self.assertEqual(1, program.main(
                args=('pull-request', '--into', 'branch-a', '-v', '--no-history'),
                path=self.path,
            ))

        self.assertEqual(
            captured.stderr.getvalue(),
            "'eng/squash-branch' is based on a newer 'main' than 'branch-a', rebase it onto 'branch-a' first\n",
        )

    def test_github_into_missing(self):
        with self.feature_branch_repository('eng/pr-branch', {}) as (captured, repo, title_for):
            self.assertEqual(1, program.main(
                args=('pull-request', '--into', 'branch-z', '-v', '--no-history'),
                path=self.path,
            ))

        self.assertEqual(captured.stderr.getvalue(), "'branch-z' does not exist on any source remote\n")

    def test_github_into_recorded_missing(self):
        with self.feature_branch_repository('eng/pr-branch', {}) as (captured, repo, title_for):
            repo.edit_config('branch.eng/pr-branch.into', 'branch-z')
            self.assertEqual(0, program.main(
                args=('pull-request', '--no-rebase', '-v', '--no-history'),
                path=self.path,
            ))
            self.assertEqual(local.Git(self.path).remote().pull_requests.get(1).base, 'main')
            self.assertIsNone(local.Git(self.path).config().get('branch.eng/pr-branch.into'))

        self.assertEqual(
            captured.stderr.getvalue(),
            "'eng/pr-branch' targeted 'branch-z', which no longer exists on any source remote\n",
        )

    def test_github_into_new_branch(self):
        with self.feature_branch_repository('eng/pr-branch', {
            'remotes/origin/main': 'fff83bb2d9171b4d9196e977eb0508fd57e7a08d',
        }) as (captured, repo, title_for), patch.object(
            program.Branch, 'record_target_branch', wraps=program.Branch.record_target_branch,
        ) as record_target_branch:
            repo.head = repo.commits['branch-a'][-1]
            self.assertEqual(0, program.main(
                args=('pull-request', '-i', 'pr-branch', '--into', 'main', '--no-rebase', '-v', '--no-history'),
                path=self.path,
            ))
            self.assertEqual(local.Git(self.path).remote().pull_requests.get(1).base, 'main')
            self.assertEqual(
                [call.args[1:] for call in record_target_branch.call_args_list],
                [('eng/pr-branch', None), ('eng/pr-branch', None)],
            )

        self.assertEqual(captured.stderr.getvalue(), '')

    def test_github_draft(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub() as remote, mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):

            repo.staged['added.txt'] = 'added'
            self.assertEqual(0, program.main(
                args=('pull-request', '-i', 'pr-branch', '-v', '--no-history', '--draft'),
                path=self.path,
            ))
            self.assertEqual(local.Git(self.path).remote().pull_requests.get(1).draft, True)

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created the local development branch 'eng/pr-branch'\n"
            "Created 'PR 1 | [Testing] Creating commits'!\n"
            "https://github.example.com/WebKit/WebKit/pull/1\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Creating the local development branch 'eng/pr-branch'...",
                'Creating commit...',
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Creating pull-request for 'eng/pr-branch'...",
            ],
        )

    def test_github_update(self):
        with mocks.remote.GitHub(labels={
            'merging-blocked': dict(color='c005E5', description='Applied to prevent a change from being merged'),
        }) as remote, mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            with OutputCapture():
                repo.staged['added.txt'] = 'added'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-i', 'pr-branch'),
                    path=self.path,
                ))

            github_tracker = github.Tracker('https://{}'.format(remote.remote))
            self.assertEqual(github_tracker.issue(1).labels, [])
            github_tracker.issue(1).set_labels(['merging-blocked'])

            with OutputCapture(level=logging.INFO) as captured:
                repo.staged['added.txt'] = 'diff'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-v', '--no-history'),
                    path=self.path,
                ))

            self.assertEqual(github_tracker.issue(1).labels, [])

        self.assertEqual(
            captured.stdout.getvalue(),
            "Updated 'PR 1 | [Testing] Amending commits'!\n"
            "https://github.example.com/WebKit/WebKit/pull/1\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Amending commit...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR #1 found.',
                'Checking PR labels for active labels...',
                "Removing 'merging-blocked' from PR #1...",
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Updating pull-request for 'eng/pr-branch'...",
            ],
        )

    def test_github_update_no_update_title(self):
        """Test that --no-update-title preserves the original PR title"""
        with mocks.remote.GitHub() as remote, mocks.local.Git(
            self.path,
            remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            with OutputCapture():
                repo.staged['added.txt'] = 'added'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-i', 'pr-branch'),
                    path=self.path,
                ))

            pr = local.Git(self.path).remote().pull_requests.get(1)
            original_title = pr.title
            self.assertEqual(original_title, '[Testing] Creating commits')

            with OutputCapture(level=logging.INFO) as captured:
                repo.staged['added.txt'] = 'diff'
                self.assertEqual(
                    0,
                    program.main(
                        args=('pull-request', '-v', '--no-history', '--no-update-title'),
                        path=self.path,
                    ),
                )

            pr = local.Git(self.path).remote().pull_requests.get(1)
            self.assertEqual(pr.title, original_title)  # Should not be "[Testing] Amending commits"
            self.assertEqual(
                captured.stdout.getvalue(),
                "Updated 'PR 1 | [Testing] Creating commits'!\n"
                "https://github.example.com/WebKit/WebKit/pull/1\n",
            )

    def test_github_sticky_no_update_title(self):
        with mocks.remote.GitHub() as remote, mocks.local.Git(
            self.path,
            remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            with OutputCapture():
                repo.staged['added.txt'] = 'added'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-i', 'pr-branch'),
                    path=self.path,
                ))

            repo.edit_config('webkitscmpy.update-title', 'false')

            with OutputCapture(level=logging.INFO) as captured:
                repo.staged['added.txt'] = 'diff'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-v', '--no-history'),
                    path=self.path,
                ))

            self.assertEqual(local.Git(self.path).remote().pull_requests.get(1).title, '[Testing] Creating commits')
            self.assertEqual(
                captured.stdout.getvalue(),
                "Updated 'PR 1 | [Testing] Creating commits'!\n"
                "https://github.example.com/WebKit/WebKit/pull/1\n",
            )

    def _pull_request_title_style(self, args=(), config=None):
        with mocks.remote.GitHub() as remote, mocks.local.Git(
            self.path,
            remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, patch('webkitbugspy.Tracker._trackers', []), OutputCapture():
            if config:
                repo.edit_config('webkitscmpy.title-style', config)
            repo.staged['added.txt'] = 'added'
            self.assertEqual(0, program.main(
                args=('pull-request', '-i', 'pr-branch'),
                path=self.path,
            ))

            repo.head = Commit(
                hash='d05082bf6707252aef3472692598a587ed3fb213',
                identifier='3.2@eng/pr-branch',
                timestamp=repo.head.timestamp + 1,
                author=repo.head.author,
                message='[Testing] Creating more commits\n',
            )
            repo.commits['eng/pr-branch'].append(repo.head)
            self.assertEqual(0, program.main(
                args=('pull-request', '--no-history', *args),
                path=self.path,
            ))
            return local.Git(self.path).remote().pull_requests.get(1).title

    def test_github_title_style_default(self):
        self.assertEqual(self._pull_request_title_style(), '[Testing] Creating more commits')

    def test_github_title_style_config(self):
        self.assertEqual(self._pull_request_title_style(config='common-prefix'), '[Testing] Creating')

    def test_github_title_style_flag_overrides_config(self):
        self.assertEqual(
            self._pull_request_title_style(args=('--title-style', 'top-commit'), config='common-prefix'),
            '[Testing] Creating more commits',
        )

    def test_github_sticky_update_title_override(self):
        with mocks.remote.GitHub() as remote, mocks.local.Git(
            self.path,
            remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            with OutputCapture():
                repo.staged['added.txt'] = 'added'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-i', 'pr-branch'),
                    path=self.path,
                ))

            repo.edit_config('webkitscmpy.update-title', 'false')

            with OutputCapture(level=logging.INFO) as captured:
                repo.staged['added.txt'] = 'diff'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-v', '--no-history', '--update-title'),
                    path=self.path,
                ))

            self.assertEqual(local.Git(self.path).remote().pull_requests.get(1).title, '[Testing] Amending commits')
            self.assertEqual(
                captured.stdout.getvalue(),
                "Updated 'PR 1 | [Testing] Amending commits'!\n"
                "https://github.example.com/WebKit/WebKit/pull/1\n",
            )

    def test_github_sticky_remote(self):
        with mocks.remote.GitHub(remote='github.example.com/WebKit/WebKit-security') as remote, mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes={
                'fork': 'https://{}/Contributor/WebKit'.format(remote.hosts[0]),
                'security': 'https://{}/WebKit/WebKit-security'.format(remote.hosts[0]),
                'security-fork': 'https://{}/Contributor/WebKit-security'.format(remote.hosts[0]),
            },
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            with OutputCapture():
                repo.staged['added.txt'] = 'added'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-i', 'pr-branch', '--remote', 'security'),
                    path=self.path,
                ))

            with OutputCapture(level=logging.INFO) as captured:
                repo.staged['added.txt'] = 'diff'
                self.assertEqual(1, program.main(
                    args=('pull-request', '-v', '--no-history', '--defaults'),
                    path=self.path,
                ))

        self.assertEqual(captured.stdout.getvalue(), '')
        self.assertEqual(
            captured.stderr.getvalue(),
            "'eng/pr-branch' was previously made against the 'security' remote\n"
            "Prevailing issue indicates it should be made against 'origin'\n"
            "Cannot automatically determine which is correct, canceling pull-request\n",
        )
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Amending commit...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
            ],
        )

    def test_github_sticky_remote_prompt(self):
        with mocks.remote.GitHub(remote='github.example.com/WebKit/WebKit-security') as remote, mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes={
                'fork': 'https://{}/Contributor/WebKit'.format(remote.hosts[0]),
                'security': 'https://{}/WebKit/WebKit-security'.format(remote.hosts[0]),
                'security-fork': 'https://{}/Contributor/WebKit-security'.format(remote.hosts[0]),
            },
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            with OutputCapture():
                repo.staged['added.txt'] = 'added'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-i', 'pr-branch', '--remote', 'security'),
                    path=self.path,
                ))

            with OutputCapture(level=logging.INFO) as captured, MockTerminal.input('2'):
                repo.staged['added.txt'] = 'diff'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-v', '--no-history'),
                    path=self.path,
                ))

        self.assertEqual(
            captured.stdout.getvalue(),
            "'eng/pr-branch' was previously made against the 'security' remote, but the prevailing issue indicates it should be made against 'origin'\n"
            "Which remote would you like to make your pull request against?:\n"
            "    1) [Cancel]\n"
            "    2) Use security (previous)\n"
            "    3) Use origin (new)\n"
            ": \n"
            "Making the PR against the 'security' remote\n"
            "Updated 'PR 1 | [Testing] Amending commits'!\n"
            "https://github.example.com/WebKit/WebKit-security/pull/1\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Amending commit...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR #1 found.',
                'Checking PR labels for active labels...',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit-security'",
                "Pushing 'eng/pr-branch' to 'security-fork'...",
                "Updating pull-request for 'eng/pr-branch'...",
            ],
        )

    def test_github_append(self):
        with mocks.remote.GitHub() as remote, mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            with OutputCapture():
                repo.staged['added.txt'] = 'added'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-i', 'pr-branch'),
                    path=self.path,
                ))

            with OutputCapture(level=logging.INFO) as captured:
                repo.staged['modified.txt'] = 'diff'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-v', '--no-history', '--append'),
                    path=self.path,
                ))

        self.assertEqual(
            captured.stdout.getvalue(),
            "Updated 'PR 1 | [Testing] Creating commits'!\n"
            "https://github.example.com/WebKit/WebKit/pull/1\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                'Creating commit...',
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR #1 found.',
                'Checking PR labels for active labels...',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Updating pull-request for 'eng/pr-branch'...",
            ],
        )

    def test_github_reopen(self):
        with mocks.remote.GitHub() as remote, mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            with OutputCapture():
                repo.staged['added.txt'] = 'added'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-i', 'pr-branch'),
                    path=self.path,
                ))

            local.Git(self.path).remote().pull_requests.get(1).close()
            self.assertFalse(local.Git(self.path).remote().pull_requests.get(1).opened)

            with OutputCapture(level=logging.INFO) as captured, MockTerminal.input('n'):
                repo.staged['added.txt'] = 'diff'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-v', '--no-history'),
                    path=self.path,
                ))

            self.assertTrue(local.Git(self.path).remote().pull_requests.get(1).opened)

        self.assertEqual(
            captured.stdout.getvalue(),
            "'eng/pr-branch' is already associated with 'PR 1 | [Testing] Creating commits', which is closed.\n"
            'Would you like to create a new pull-request? (Yes/[No]): \n'
            "Updated 'PR 1 | [Testing] Amending commits'!\n"
            "https://github.example.com/WebKit/WebKit/pull/1\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Amending commit...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR #1 found.',
                'Checking PR labels for active labels...',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Updating pull-request for 'eng/pr-branch'...",
            ],
        )

    def test_github_reopen_defaults(self):
        with mocks.remote.GitHub() as remote, mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            with OutputCapture():
                repo.staged['added.txt'] = 'added'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-i', 'pr-branch'),
                    path=self.path,
                ))

            local.Git(self.path).remote().pull_requests.get(1).close()
            self.assertFalse(local.Git(self.path).remote().pull_requests.get(1).opened)

            # Automation cannot answer the "this pull-request is closed" prompt, it must not re-use the closed pull-request
            with OutputCapture(level=logging.INFO) as captured:
                repo.staged['added.txt'] = 'diff'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-v', '--no-history', '--defaults'),
                    path=self.path,
                ))

            self.assertFalse(local.Git(self.path).remote().pull_requests.get(1).opened)
            self.assertTrue(local.Git(self.path).remote().pull_requests.get(2).opened)
            self.assertEqual(local.Git(self.path).remote().pull_requests.get(2).head, 'eng/pr-branch')

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 2 | [Testing] Amending commits'!\n"
            "https://github.example.com/WebKit/WebKit/pull/2\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                'Amending commit...',
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR #1 found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Creating pull-request for 'eng/pr-branch'...",
            ],
        )

    def test_github_reopen_closed(self):
        with mocks.remote.GitHub() as remote, mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            with OutputCapture():
                repo.staged['added.txt'] = 'added'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-i', 'pr-branch'),
                    path=self.path,
                ))

            local.Git(self.path).remote().pull_requests.get(1).close()
            self.assertFalse(local.Git(self.path).remote().pull_requests.get(1).opened)

            # '--reopen-closed' is how automation opts into re-using a closed pull-request
            with OutputCapture(level=logging.INFO) as captured:
                repo.staged['added.txt'] = 'diff'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-v', '--no-history', '--defaults', '--reopen-closed'),
                    path=self.path,
                ))

            self.assertTrue(local.Git(self.path).remote().pull_requests.get(1).opened)

        self.assertEqual(
            captured.stdout.getvalue(),
            "Updated 'PR 1 | [Testing] Amending commits'!\n"
            "https://github.example.com/WebKit/WebKit/pull/1\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')

    def test_find_existing_pull_request_prefers_open(self):
        with OutputCapture(), mocks.remote.GitHub() as remote, mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ), mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            # A closed pull-request later in iteration order must not hide an open one
            remote.pull_requests = [dict(
                number=1,
                state='open',
                title='[Testing] Existing commit',
                user=dict(login='rreviewer'),
                body='#### 06de5d56554e693db72313f4ca1fb969c30b8ccb\n<pre>\n[Testing] Existing commit\n</pre>',
                head=dict(ref='eng/pr-branch'),
                base=dict(ref='main'),
                draft=False,
            ), dict(
                number=2,
                state='closed',
                title='[Testing] Abandoned commit',
                user=dict(login='rreviewer'),
                body='#### 16de5d56554e693db72313f4ca1fb969c30b8ccb\n<pre>\n[Testing] Abandoned commit\n</pre>',
                head=dict(ref='eng/pr-branch'),
                base=dict(ref='main'),
                draft=False,
            )]

            repository = local.Git(self.path)
            existing_pr = program.PullRequest.find_existing_pull_request(
                repository, repository.remote(), branch='eng/pr-branch',
            )
            self.assertEqual(1, existing_pr.number)
            self.assertTrue(existing_pr.opened)

    def test_github_substring_branch(self):
        # Test that a branch that is a substring of another branch doesn't match
        # For example, 'eng/Adopt-LIFETIME_BOUND-for-WTF-Ref' should not match
        # a closed PR with branch 'eng/Adopt-LIFETIME_BOUND-for-WTF-RefPtr'
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub() as remote, mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            # First create a PR with the longer branch name
            repo.commits['eng/Adopt-LIFETIME_BOUND-for-WTF-RefPtr'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/Adopt-LIFETIME_BOUND-for-WTF-RefPtr',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/Adopt-LIFETIME_BOUND-for-WTF-RefPtr",
                    timestamp=int(time.time()),
                    message='Adopt LIFETIME_BOUND for WTF::RefPtr',
                )
            ]
            repo.head = repo.commits['eng/Adopt-LIFETIME_BOUND-for-WTF-RefPtr'][-1]
            self.assertEqual(0, program.main(
                args=('pull-request', '--no-history'),
                path=self.path,
            ))

            # Close the first PR
            local.Git(self.path).remote().pull_requests.get(1).close()
            self.assertFalse(local.Git(self.path).remote().pull_requests.get(1).opened)

            # Now create a new branch with a name that is a substring of the closed PR's branch
            # WITHOUT the fix, this will incorrectly match the closed PR
            with MockTerminal.input('y'):
                repo.commits['eng/Adopt-LIFETIME_BOUND-for-WTF-Ref'] = [
                    repo.commits[repo.default_branch][-1],
                    Commit(
                        hash='a30ce8494bf1cd2a1f4e0b11c1d3d7d0c2b4e6c8',
                        branch='eng/Adopt-LIFETIME_BOUND-for-WTF-Ref',
                        author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                        identifier="5.1@eng/Adopt-LIFETIME_BOUND-for-WTF-Ref",
                        timestamp=int(time.time()),
                        message='Adopt LIFETIME_BOUND for WTF::Ref',
                    )
                ]
                repo.head = repo.commits['eng/Adopt-LIFETIME_BOUND-for-WTF-Ref'][-1]
                self.assertEqual(0, program.main(
                    args=('pull-request', '-v', '--no-history'),
                    path=self.path,
                ))

            # The new PR should be created as PR #2, not mistaken for the closed PR #1
            self.assertEqual(local.Git(self.path).remote().pull_requests.get(2).head, 'eng/Adopt-LIFETIME_BOUND-for-WTF-Ref')

        # Verify that no error message about "already associated" was shown
        # This is the bug: the old code incorrectly matches closed PRs with substring branch names
        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 1 | Adopt LIFETIME_BOUND for WTF::RefPtr'!\n"
            'https://github.example.com/WebKit/WebKit/pull/1\n'
            "Created 'PR 2 | Adopt LIFETIME_BOUND for WTF::Ref'!\n"
            'https://github.example.com/WebKit/WebKit/pull/2\n',
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        # Verify that a new PR was created
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Using committed changes...",
                "Rebasing 'eng/Adopt-LIFETIME_BOUND-for-WTF-Ref' on 'main'...",
                "Rebased 'eng/Adopt-LIFETIME_BOUND-for-WTF-Ref' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/Adopt-LIFETIME_BOUND-for-WTF-Ref' to 'fork'...",
                "Creating pull-request for 'eng/Adopt-LIFETIME_BOUND-for-WTF-Ref'...",
            ],
        )

    @contextmanager
    def _unreviewed_with_reviewed_by_repo(self, message='Unreviewed, fix the build.\n\nReviewed by NOBODY (OOPS!)\n', extra_commits=None):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub() as remote, mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            bad_commit = Commit(
                hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                branch='eng/pr-branch',
                author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                identifier='5.1@eng/pr-branch',
                timestamp=int(time.time()),
                message=message,
            )
            repo.commits['eng/pr-branch'] = [repo.commits[repo.default_branch][-1], bad_commit] + (extra_commits or [])
            repo.head = repo.commits['eng/pr-branch'][-1]
            yield repo, captured

    def test_unreviewed_with_reviewed_by(self):
        with self._unreviewed_with_reviewed_by_repo() as (repo, captured), MockTerminal.input('y'):
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history'),
                path=self.path,
            ))
            self.assertNotIn('Reviewed by', repo.head.message)
        self.assertEqual(captured.stderr.getvalue(), '')

        with self._unreviewed_with_reviewed_by_repo() as (repo, captured), MockTerminal.input('n'):
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history'),
                path=self.path,
            ))
            self.assertIn('Reviewed by', repo.head.message)
        self.assertEqual(captured.stderr.getvalue(), '')

        extra = Commit(
            hash='17de5d56554e693db72313f4ca1fb969c30b8ccb',
            branch='eng/pr-branch',
            author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
            identifier='5.2@eng/pr-branch',
            timestamp=int(time.time()),
            message='Unreviewed, fix the build again.\n\nReviewed by NOBODY (OOPS!)\n',
        )
        with self._unreviewed_with_reviewed_by_repo(extra_commits=[extra]) as (repo, captured):
            self.assertEqual(1, program.main(
                args=('pull-request', '-v', '--no-history'),
                path=self.path,
            ))
        self.assertIn(
            "Multiple commits are marked 'Unreviewed' or 'Versioning' but contain a 'Reviewed by' line, please fix before posting\n",
            captured.stderr.getvalue(),
        )


    def test_github_bugzilla(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            )), patch(
                'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():

            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[Testing] Existing commit\nbugs.example.com/show_bug.cgi?id=1'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )
            gh_issue = github.Tracker('https://github.example.com/WebKit/WebKit').issue(1)
            self.assertEqual(gh_issue.project, 'WebKit')
            self.assertEqual(gh_issue.component, 'Text')

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 1 | [Testing] Existing commit'!\n"
            'Posted pull request link to https://bugs.example.com/show_bug.cgi?id=1\n'
            'https://github.example.com/WebKit/WebKit/pull/1\n',
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Using committed changes...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Creating pull-request for 'eng/pr-branch'...",
                'Checking issue assignee...',
                'Checking for pull request link in associated issue...',
                'Syncing PR labels with issue component...',
                'Synced PR labels with issue component!',
            ],
        )

    def test_github_branch_bugzilla(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(
                projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
                self.BUGZILLA.split('://')[-1],
                projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
                environment=Environment(
                    BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                    BUGS_EXAMPLE_COM_PASSWORD='password',
                )), patch(
            'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():
            repo.staged['added.txt'] = 'added'
            self.assertEqual(0, program.main(
                args=('pull-request', '-i', 'https://bugs.example.com/show_bug.cgi?id=1', '-v', '--no-history'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )
            gh_issue = github.Tracker('https://github.example.com/WebKit/WebKit').issue(1)
            self.assertEqual(gh_issue.project, 'WebKit')
            self.assertEqual(gh_issue.component, 'Text')

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created the local development branch 'eng/Example-issue-1'\n"
            "Created 'PR 1 | Example issue 1'!\n"
            "Posted pull request link to https://bugs.example.com/show_bug.cgi?id=1\n"
            "https://github.example.com/WebKit/WebKit/pull/1\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Creating the local development branch 'eng/Example-issue-1'...",
                'Creating commit...',
                "Rebasing 'eng/Example-issue-1' on 'main'...",
                "Rebased 'eng/Example-issue-1' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/Example-issue-1' to 'fork'...",
                "Creating pull-request for 'eng/Example-issue-1'...",
                'Checking issue assignee...',
                'Checking for pull request link in associated issue...',
                'Syncing PR labels with issue component...',
                'Synced PR labels with issue component!',
            ],
        )

    def test_github_existing_branch_bugzilla(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(
                projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
                self.BUGZILLA.split('://')[-1],
                projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
                environment=Environment(
                    BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                    BUGS_EXAMPLE_COM_PASSWORD='password',
                )), patch(
            'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), MockTerminal.input('https://bugs.example.com/show_bug.cgi?id=1'):

            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[Testing] Existing commit'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            repo.staged['added.txt'] = 'added'
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history', '--commit'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )

        self.assertEqual(
            captured.stdout.getvalue(),
            "Enter issue URL, Bugzilla ID, or title of new issue: \n"
            "Created 'PR 1 | Example issue 1'!\n"
            "Posted pull request link to https://bugs.example.com/show_bug.cgi?id=1\n"
            "https://github.example.com/WebKit/WebKit/pull/1\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')

    def test_github_existing_branch_bugzilla_id(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(
                projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
                self.BUGZILLA.split('://')[-1],
                projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
                environment=Environment(
                    BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                    BUGS_EXAMPLE_COM_PASSWORD='password',
                )), patch(
            'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), MockTerminal.input('1'):

            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[Testing] Existing commit'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            repo.staged['added.txt'] = 'added'
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history', '--commit'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )

        self.assertEqual(
            captured.stdout.getvalue(),
            "Enter issue URL, Bugzilla ID, or title of new issue: \n"
            "Created 'PR 1 | Example issue 1'!\n"
            "Posted pull request link to https://bugs.example.com/show_bug.cgi?id=1\n"
            "https://github.example.com/WebKit/WebKit/pull/1\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')

    def test_github_existing_branch_no_staged_changes(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(
                projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
                self.BUGZILLA.split('://')[-1],
                projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
                environment=Environment(
                    BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                    BUGS_EXAMPLE_COM_PASSWORD='password',
                )), patch(
            'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), MockTerminal.input('https://bugs.example.com/show_bug.cgi?id=1'):

            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[Testing] Existing commit'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history', '--commit'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )

        self.assertEqual(captured.stderr.getvalue(), '')

    def test_github_branch_number(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(
                projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
                self.BUGZILLA.split('://')[-1],
                projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
                environment=Environment(
                    BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                    BUGS_EXAMPLE_COM_PASSWORD='password',
                )), patch(
            'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():
            repo.staged['added.txt'] = 'added'
            self.assertEqual(0, program.main(
                args=('pull-request', '-i', '1', '-v', '--no-history'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )
            gh_issue = github.Tracker('https://github.example.com/WebKit/WebKit').issue(1)
            self.assertEqual(gh_issue.project, 'WebKit')
            self.assertEqual(gh_issue.component, 'Text')

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created the local development branch 'eng/Example-issue-1'\n"
            "Created 'PR 1 | Example issue 1'!\n"
            "Posted pull request link to https://bugs.example.com/show_bug.cgi?id=1\n"
            "https://github.example.com/WebKit/WebKit/pull/1\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Creating the local development branch 'eng/Example-issue-1'...",
                'Creating commit...',
                "Rebasing 'eng/Example-issue-1' on 'main'...",
                "Rebased 'eng/Example-issue-1' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/Example-issue-1' to 'fork'...",
                "Creating pull-request for 'eng/Example-issue-1'...",
                'Checking issue assignee...',
                'Checking for pull request link in associated issue...',
                'Syncing PR labels with issue component...',
                'Synced PR labels with issue component!',
            ],
        )

    def test_github_number_reentrance(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(
                projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
                self.BUGZILLA.split('://')[-1],
                projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
                environment=Environment(
                    BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                    BUGS_EXAMPLE_COM_PASSWORD='password',
                )), patch(
            'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():
            repo.commits['eng/Example-issue-1'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/Example-issue-1',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/Example-issue-1",
                    timestamp=int(time.time()),
                    message='[Testing] Existing commit\nbugs.example.com/show_bug.cgi?id=1\n'
                ),
            ]
            repo.head = repo.commits['eng/Example-issue-1'][-1]

            repo.staged['added.txt'] = 'added'
            self.assertEqual(0, program.main(
                args=('pull-request', '-i', '1', '-v', '--no-history'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )
            gh_issue = github.Tracker('https://github.example.com/WebKit/WebKit').issue(1)
            self.assertEqual(gh_issue.project, 'WebKit')
            self.assertEqual(gh_issue.component, 'Text')

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 1 | Example issue 1'!\n"
            "Posted pull request link to https://bugs.example.com/show_bug.cgi?id=1\n"
            "https://github.example.com/WebKit/WebKit/pull/1\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                'Amending commit...',
                "Rebasing 'eng/Example-issue-1' on 'main'...",
                "Rebased 'eng/Example-issue-1' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/Example-issue-1' to 'fork'...",
                "Creating pull-request for 'eng/Example-issue-1'...",
                'Checking issue assignee...',
                'Checking for pull request link in associated issue...',
                'Syncing PR labels with issue component...',
                'Synced PR labels with issue component!',
            ],
        )

    def test_github_bugzilla_commit_on_main(self):
        # This test doesn't mock the whole process because we don't have a functional remote
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            )), patch(
                'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():

            repo.commits['main'].append(Commit(
                hash='5d697791f2e1fb3991e441fbd79f412fcff93c75',
                branch='main',
                author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                identifier="6@main",
                timestamp=int(time.time()),
                message='[Testing] Existing commit\nbugs.example.com/show_bug.cgi?id=1'
            ))
            repo.head = repo.commits['main'][-1]
            self.assertEqual(1, program.main(
                args=('pull-request', '-v', '--no-history'),
                path=self.path,
            ))

        self.assertEqual(captured.stderr.getvalue(), 'No modified files\n')
        self.assertEqual(
            captured.stdout.getvalue(),
            "Created the local development branch 'eng/Example-issue-1'\n",
        )
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Creating the local development branch 'eng/Example-issue-1'...",
            ],
        )

    def test_github_branch_bugzilla_redacted_to_origin(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            )), patch(
                'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA, redact={'.*': True})],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), MockTerminal.input('y'):

            repo.staged['added.txt'] = 'added'
            self.assertEqual(0, program.main(
                args=('pull-request', '-i', 'https://bugs.example.com/show_bug.cgi?id=1', '-v', '--no-history', '--remote',  'origin'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )
            gh_issue = github.Tracker('https://github.example.com/WebKit/WebKit').issue(1)
            self.assertEqual(gh_issue.project, 'WebKit')
            self.assertEqual(gh_issue.component, 'Text')

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created the local development branch 'eng/1'\n"
            "Created 'PR 1 | Example issue 1'!\n"
            "Posted pull request link to https://bugs.example.com/show_bug.cgi?id=1\n"
            "https://github.example.com/WebKit/WebKit/pull/1\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Creating the local development branch 'eng/1'...",
                'Creating commit...',
                "Rebasing 'eng/1' on 'main'...",
                "Rebased 'eng/1' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/1' to 'fork'...",
                "Creating pull-request for 'eng/1'...",
                'Checking issue assignee...',
                'Checking for pull request link in associated issue...',
                'Syncing PR labels with issue component...',
                'Synced PR labels with issue component!',
            ],
        )

    def test_github_branch_bugzilla_redacted(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            )), patch(
                'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA, redact={'.*': True})],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():

            repo.staged['added.txt'] = 'added'
            self.assertEqual(1, program.main(
                args=('pull-request', '-i', 'https://bugs.example.com/show_bug.cgi?id=1', '-v', '--no-history'),
                path=self.path,
            ))

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created the local development branch 'eng/1'\n"
            'A commit you are uploading references https://bugs.example.com/show_bug.cgi?id=1\n'
            'https://bugs.example.com/show_bug.cgi?id=1 is a Bugzilla and is thus redacted\n'
            'Pull request needs to be sent to a secure remote for review\n',
        )
        self.assertEqual(
            captured.stderr.getvalue(),
            'Error. You do not have access to a secure remote to make a pull request for a redacted issue\n'
            'Please consult repository administers to gain access to a secure remote to make this fix against\n',
        )
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Creating the local development branch 'eng/1'...",
                'Creating commit...',
                "Rebasing 'eng/1' on 'main'...",
                "Rebased 'eng/1' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
            ],
        )

    def test_github_bugzilla_gardening(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            )), patch(
                'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():

            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[GARDENING] Existing commit\nbugs.example.com/show_bug.cgi?id=1'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history'),
                path=self.path,
                classifier=CommitClassifier([CommitClassifier.CommitClass(
                    name='Gardening',
                    headers=[{'value': 'GARDENING', 'ratio': 85}],
                )]),
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Test gardening pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )
            gh_issue = github.Tracker('https://github.example.com/WebKit/WebKit').issue(1)
            self.assertEqual(gh_issue.project, 'WebKit')
            self.assertEqual(gh_issue.component, 'Text')

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 1 | [GARDENING] Existing commit'!\n"
            'Posted pull request link to https://bugs.example.com/show_bug.cgi?id=1\n'
            'https://github.example.com/WebKit/WebKit/pull/1\n',
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Using committed changes...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Creating pull-request for 'eng/pr-branch'...",
                'Checking issue assignee...',
                'Checking for pull request link in associated issue...',
                'Syncing PR labels with issue component...',
                'Synced PR labels with issue component!',
            ],
        )

    def test_github_bugzilla_gardening_with_test_fix(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            )), patch(
                'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():

            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[GARDENING] Existing commit\nbugs.example.com/show_bug.cgi?id=1'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history'),
                path=self.path,
                classifier=CommitClassifier([CommitClassifier.CommitClass(
                    name='Gardening',
                    headers=[{'value': 'GARDENING', 'ratio': 85}],
                    paths=['LayoutTests/TestExpectations', 'LayoutTests/.+-expected(-mismatch)?\\.'],
                )]),
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )

    def test_github_branch_secondary_redacted(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            ),
        ), patch(
            'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA, redact={'component:Text': True})]
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), MockTerminal.input('y'):

            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[Testing] Existing commit\nbugs.example.com/show_bug.cgi?id=2\nbugs.example.com/show_bug.cgi?id=1\n'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]

            self.assertEqual(1, program.main(
                args=('pull-request', '-v', '--no-history'),
                path=self.path,
            ))

        self.assertEqual(
            captured.stdout.getvalue(),
            "A commit you are uploading references https://bugs.example.com/show_bug.cgi?id=1\n"
            "https://bugs.example.com/show_bug.cgi?id=1 matches 'component:Text' and is thus redacted\n"
            'Pull request needs to be sent to a secure remote for review\n',
        )
        self.assertEqual(
            captured.stderr.getvalue(),
            'Error. You do not have access to a secure remote to make a pull request for a redacted issue\n'
            'Please consult repository administers to gain access to a secure remote to make this fix against\n',
        )
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                'Using committed changes...',
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
            ],
        )

    def test_github_branch_redaction_exemption(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            ),
        ), patch(
            'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(
                self.BUGZILLA,
                redact={'component:Scrolling': True},
                redact_exemption={'component:Text': True},
            )]
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():

            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[Testing] Existing commit\nbugs.example.com/show_bug.cgi?id=2\nbugs.example.com/show_bug.cgi?id=1\n'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]

            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(2).comments[-1].content,
                'Pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )
            gh_issue = github.Tracker('https://github.example.com/WebKit/WebKit').issue(1)
            self.assertEqual(gh_issue.project, 'WebKit')
            self.assertEqual(gh_issue.component, 'Scrolling')

        self.assertEqual(
            captured.stdout.getvalue(),
            "A commit you are uploading references https://bugs.example.com/show_bug.cgi?id=1\n"
            "https://bugs.example.com/show_bug.cgi?id=1 matches 'component:Text' and is exempt from redaction\n"
            "Created 'PR 1 | [Testing] Existing commit'!\n"
            "Posted pull request link to https://bugs.example.com/show_bug.cgi?id=2\n"
            "https://github.example.com/WebKit/WebKit/pull/1\n",
        )
        self.assertEqual(
            captured.stderr.getvalue(),
            'Redaction exemption overrides the redaction of https://bugs.example.com/show_bug.cgi?id=2\n'
            "https://bugs.example.com/show_bug.cgi?id=2 matches 'component:Scrolling' and is thus redacted\n",
        )
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                'Using committed changes...',
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Creating pull-request for 'eng/pr-branch'...",
                'Checking issue assignee...',
                'Checking for pull request link in associated issue...',
                'Syncing PR labels with issue component...',
                'Synced PR labels with issue component!',
            ],
        )

    def test_github_reopen_bugzilla(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub() as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            )), patch(
                'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():

            Tracker.instance().issue(1).close(why='Looks like we will not get to this')
            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[Testing] Existing commit\nbugs.example.com/show_bug.cgi?id=1'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Re-opening for pull request https://github.example.com/WebKit/WebKit/pull/1',
            )

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 1 | [Testing] Existing commit'!\n"
            'Posted pull request link to https://bugs.example.com/show_bug.cgi?id=1\n'
            'https://github.example.com/WebKit/WebKit/pull/1\n',
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Using committed changes...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Creating pull-request for 'eng/pr-branch'...",
                'Checking issue assignee...',
                'Checking for pull request link in associated issue...',
                'Syncing PR labels with issue component...',
                'No label syncing required',
            ],
        )

    def test_github_bugzilla_and_radar(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            ),
        ), bmocks.Radar(issues=bmocks.ISSUES), patch(
            'webkitbugspy.Tracker._trackers', [
                bugzilla.Tracker(self.BUGZILLA, radar_importer=bmocks.USERS['Radar WebKit Bug Importer']),
                radar.Tracker(),
            ],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():

            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[Testing] Existing commit\nbugs.example.com/show_bug.cgi?id=1\n<rdar://problem/1>\n'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-2].content,
                '<rdar://problem/1>',
            )
            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )
            gh_issue = github.Tracker('https://github.example.com/WebKit/WebKit').issue(1)
            self.assertEqual(gh_issue.project, 'WebKit')
            self.assertEqual(gh_issue.component, 'Text')

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 1 | [Testing] Existing commit'!\n"
            'Posted pull request link to https://bugs.example.com/show_bug.cgi?id=1\n'
            'Updated rdar://1 to Analyze/Review\n'
            'https://github.example.com/WebKit/WebKit/pull/1\n',
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Using committed changes...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'CCing Radar WebKit Bug Importer',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Creating pull-request for 'eng/pr-branch'...",
                'Checking issue assignee...',
                'Checking for pull request link in associated issue...',
                'Syncing PR labels with issue component...',
                'Synced PR labels with issue component!',
            ],
        )

    def test_disabled_radar_cc(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            ),
        ), bmocks.Radar(issues=bmocks.ISSUES), patch(
            'webkitbugspy.Tracker._trackers', [
                bugzilla.Tracker(self.BUGZILLA, radar_importer=bmocks.USERS['Radar WebKit Bug Importer']),
                radar.Tracker(),
            ],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():
            project_config = os.path.join(self.path, 'metadata', local.Git.GIT_CONFIG_EXTENSION)
            os.mkdir(os.path.dirname(project_config))
            with open(project_config, 'w') as f:
                f.write('[webkitscmpy]\n')
                f.write('    cc-radar = false\n')

            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[Testing] Existing commit\nbugs.example.com/show_bug.cgi?id=1\n<rdar://problem/1>\n'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )
            gh_issue = github.Tracker('https://github.example.com/WebKit/WebKit').issue(1)
            self.assertEqual(gh_issue.project, 'WebKit')
            self.assertEqual(gh_issue.component, 'Text')

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 1 | [Testing] Existing commit'!\n"
            'Posted pull request link to https://bugs.example.com/show_bug.cgi?id=1\n'
            'Updated rdar://1 to Analyze/Review\n'
            'https://github.example.com/WebKit/WebKit/pull/1\n',
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Using committed changes...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Creating pull-request for 'eng/pr-branch'...",
                'Checking issue assignee...',
                'Checking for pull request link in associated issue...',
                'Syncing PR labels with issue component...',
                'Synced PR labels with issue component!',
            ],
        )

    def test_disabled_radar_cc_override(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            ),
        ), bmocks.Radar(issues=bmocks.ISSUES), patch(
            'webkitbugspy.Tracker._trackers', [
                bugzilla.Tracker(self.BUGZILLA, radar_importer=bmocks.USERS['Radar WebKit Bug Importer']),
                radar.Tracker(),
            ],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():
            project_config = os.path.join(self.path, 'metadata', local.Git.GIT_CONFIG_EXTENSION)
            os.mkdir(os.path.dirname(project_config))
            with open(project_config, 'w') as f:
                f.write('[webkitscmpy]\n')
                f.write('    cc-radar = false\n')

            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[Testing] Existing commit\nbugs.example.com/show_bug.cgi?id=1\n<rdar://problem/1>\n'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history', '--cc-radar'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-2].content,
                '<rdar://problem/1>',
            )
            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )
            gh_issue = github.Tracker('https://github.example.com/WebKit/WebKit').issue(1)
            self.assertEqual(gh_issue.project, 'WebKit')
            self.assertEqual(gh_issue.component, 'Text')

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 1 | [Testing] Existing commit'!\n"
            'Posted pull request link to https://bugs.example.com/show_bug.cgi?id=1\n'
            'Updated rdar://1 to Analyze/Review\n'
            'https://github.example.com/WebKit/WebKit/pull/1\n',
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Using committed changes...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'CCing Radar WebKit Bug Importer',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Creating pull-request for 'eng/pr-branch'...",
                'Checking issue assignee...',
                'Checking for pull request link in associated issue...',
                'Syncing PR labels with issue component...',
                'Synced PR labels with issue component!',
            ],
        )

    def test_no_cc_radar(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            ),
        ), bmocks.Radar(issues=bmocks.ISSUES), patch(
            'webkitbugspy.Tracker._trackers', [
                bugzilla.Tracker(self.BUGZILLA, radar_importer=bmocks.USERS['Radar WebKit Bug Importer']),
                radar.Tracker(),
            ],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():
            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[Testing] Existing commit\nbugs.example.com/show_bug.cgi?id=1\n<rdar://problem/1>\n'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history', '--no-cc-radar'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Pull request: https://github.example.com/WebKit/WebKit/pull/1',
            )
            gh_issue = github.Tracker('https://github.example.com/WebKit/WebKit').issue(1)
            self.assertEqual(gh_issue.project, 'WebKit')
            self.assertEqual(gh_issue.component, 'Text')

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 1 | [Testing] Existing commit'!\n"
            'Posted pull request link to https://bugs.example.com/show_bug.cgi?id=1\n'
            'Updated rdar://1 to Analyze/Review\n'
            'https://github.example.com/WebKit/WebKit/pull/1\n',
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Using committed changes...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Creating pull-request for 'eng/pr-branch'...",
                'Checking issue assignee...',
                'Checking for pull request link in associated issue...',
                'Syncing PR labels with issue component...',
                'Synced PR labels with issue component!',
            ],
        )

    def test_update_radar(self):
        def run(commands, substate='Investigate', message=None):
            issues = list(bmocks.ISSUES)
            issues[0] = dict(bmocks.ISSUES[0], substate=substate)
            if message is None:
                message = '[Testing] Existing commit\nbugs.example.com/show_bug.cgi?id=1\n<rdar://problem/1>\n'

            with mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
                self.BUGZILLA.split('://')[-1],
                projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
                environment=Environment(
                    BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                    BUGS_EXAMPLE_COM_PASSWORD='password',
                ),
            ), bmocks.Radar(issues=issues), patch(
                'webkitbugspy.Tracker._trackers', [
                    bugzilla.Tracker(self.BUGZILLA, radar_importer=bmocks.USERS['Radar WebKit Bug Importer']),
                    radar.Tracker(),
                ],
            ), mocks.local.Git(
                self.path, remote='https://{}'.format(remote.remote),
                remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
            ) as repo, mocks.local.Svn():

                repo.commits['eng/pr-branch'] = [
                    repo.commits[repo.default_branch][-1],
                    Commit(
                        hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                        branch='eng/pr-branch',
                        author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                        identifier="5.1@eng/pr-branch",
                        timestamp=int(time.time()),
                        message=message
                    )
                ]

                result = None
                repo.head = repo.commits['eng/pr-branch'][-1]
                for args in commands:
                    result = program.main(args=args, path=self.path)
                rdar_tracker = next(t for t in Tracker._trackers if isinstance(t, radar.Tracker))
                return result, rdar_tracker.issue(1).substate

        # on by default: Investigate → Review
        result, substate = run([('pull-request', '--no-history')])
        self.assertEqual(0, result)
        self.assertEqual('Review', substate)

        # on by default: Fix → Review
        result, substate = run([('pull-request', '--no-history')], substate='Fix')
        self.assertEqual(0, result)
        self.assertEqual('Review', substate)

        # draft PR: Investigate → Fix
        result, substate = run([('pull-request', '--no-history', '--draft')])
        self.assertEqual(0, result)
        self.assertEqual('Fix', substate)

        # existing draft PR re-pushed without --draft: still → Fix
        result, substate = run([
            ('pull-request', '--no-history', '--draft'),
            ('pull-request', '--no-history'),
        ])
        self.assertEqual(0, result)
        self.assertEqual('Fix', substate)

        # --no-update-radar: no change
        result, substate = run([('pull-request', '--no-history', '--no-update-radar')])
        self.assertEqual(0, result)
        self.assertEqual('Investigate', substate)

        # substate not Investigate or Fix: no change
        result, substate = run([('pull-request', '--no-history')], substate='Screen')
        self.assertEqual(0, result)
        self.assertEqual('Screen', substate)

        # new radar: no change
        result, substate = run(
            [('pull-request', '--no-history')],
            substate='Screen',
            message='[Testing] Existing commit\nbugs.example.com/show_bug.cgi?id=1\n'
        )
        self.assertEqual(0, result)
        self.assertEqual('Screen', substate)

    def test_update_radar_failure(self):
        commit_changes = RadarModel.commit_changes

        def failing_commit_changes(model):
            if model.substate == 'Review':
                raise bmocks.Radar.exceptions.UnsuccessfulResponseException('Server error', code=503, reason='Service Unavailable')
            return commit_changes(model)

        issues = list(bmocks.ISSUES)
        issues[0] = dict(bmocks.ISSUES[0], substate='Investigate')
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            ),
        ), bmocks.Radar(issues=issues), patch(
            'webkitbugspy.Tracker._trackers', [
                bugzilla.Tracker(self.BUGZILLA, radar_importer=bmocks.USERS['Radar WebKit Bug Importer']),
                radar.Tracker(),
            ],
        ), patch.object(RadarModel, 'commit_changes', failing_commit_changes), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():

            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[Testing] Existing commit\nbugs.example.com/show_bug.cgi?id=1\n<rdar://problem/1>\n',
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            self.assertEqual(0, program.main(args=('pull-request', '--no-history'), path=self.path))
            radar_tracker = next(t for t in Tracker._trackers if isinstance(t, radar.Tracker))
            self.assertEqual('Investigate', radar_tracker.issue(1).substate)

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 1 | [Testing] Existing commit'!\n"
            'Posted pull request link to https://bugs.example.com/show_bug.cgi?id=1\n'
            'https://github.example.com/WebKit/WebKit/pull/1\n',
        )
        self.assertEqual(captured.stderr.getvalue(), 'Failed to update rdar://1:\nServer error\n')

    def test_no_update_issue(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            ),
        ), bmocks.Radar(issues=bmocks.ISSUES), patch(
            'webkitbugspy.Tracker._trackers', [
                bugzilla.Tracker(self.BUGZILLA, radar_importer=bmocks.USERS['Radar WebKit Bug Importer']),
                radar.Tracker(),
            ],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn():
            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='[Testing] Existing commit\nbugs.example.com/show_bug.cgi?id=1\n<rdar://problem/1>\n'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history', '--no-issue'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Trying to prepare a fix for 1.2.4',
            )
            gh_issue = github.Tracker('https://github.example.com/WebKit/WebKit').issue(1)
            self.assertEqual(gh_issue.project, 'WebKit')
            self.assertEqual(gh_issue.component, 'Text')

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 1 | [Testing] Existing commit'!\n"
            'https://github.example.com/WebKit/WebKit/pull/1\n',
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Using committed changes...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Updating 'main' on 'https://github.example.com/Contributor/WebKit'",
                "Pushing 'eng/pr-branch' to 'fork'...",
                "Creating pull-request for 'eng/pr-branch'...",
                'Syncing PR labels with issue component...',
                'Synced PR labels with issue component!',
            ],
        )

    def test_no_update_issue_title(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.GitHub(projects=bmocks.PROJECTS) as remote, bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            ),
        ), patch(
            'webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)],
        ), mocks.local.Git(
            self.path, remote='https://{}'.format(remote.remote),
            remotes=dict(fork='https://{}/Contributor/WebKit'.format(remote.hosts[0])),
        ) as repo, mocks.local.Svn(), MockTerminal.input('Example change without a bug'):

            repo.staged['added.txt'] = 'added'
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history', '--no-issue'),
                path=self.path,
            ))

        self.assertEqual(
            captured.stdout.getvalue(),
            "'main' is not a pull request branch, enter issue URL, Bugzilla ID, or name of new branch: \n"
            "Created the local development branch 'eng/Example-change-without-a-bug'\n"
            "Created 'PR 1 | Example change without a bug'!\n"
            'https://github.example.com/WebKit/WebKit/pull/1\n',
        )
        self.assertEqual(captured.stderr.getvalue(), '')

    def test_bitbucket(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.BitBucket() as remote, mocks.local.Git(self.path, remote='ssh://git@{}/{}/{}.git'.format(
            remote.hosts[0], remote.project.split('/')[1], remote.project.split('/')[3],
        )) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):

            repo.staged['added.txt'] = 'added'
            self.assertEqual(0, program.main(
                args=('pull-request', '-i', 'pr-branch', '-v'),
                path=self.path,
            ))
            self.assertEqual(local.Git(self.path).remote().pull_requests.get(1).draft, False)

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created the local development branch 'eng/pr-branch'\n"
            "Created 'PR 1 | [Testing] Creating commits'!\n"
            "https://bitbucket.example.com/projects/WEBKIT/repos/webkit/pull-requests/1/overview\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Creating the local development branch 'eng/pr-branch'...",
                'Creating commit...',
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Pushing 'eng/pr-branch' to 'origin'...",
                "Creating pull-request for 'eng/pr-branch'...",
            ],
        )

    def test_bitbucket_draft(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.BitBucket() as remote, mocks.local.Git(self.path, remote='ssh://git@{}/{}/{}.git'.format(
            remote.hosts[0], remote.project.split('/')[1], remote.project.split('/')[3],
        )) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):

            repo.staged['added.txt'] = 'added'
            self.assertEqual(1, program.main(
                args=('pull-request', '-i', 'pr-branch', '-v', '--draft'),
                path=self.path,
            ))

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created the local development branch 'eng/pr-branch'\n",
        )
        self.assertEqual(
            captured.stderr.getvalue(),
            "'https://bitbucket.example.com/projects/WEBKIT/repos/webkit' does not support draft pull requests, aborting\n",
        )
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Creating the local development branch 'eng/pr-branch'...",
                'Creating commit...',
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Pushing 'eng/pr-branch' to 'origin'...",
            ],
        )

    def test_bitbucket_update(self):
        with mocks.remote.BitBucket(environment=Environment(**{
            'BITBUCKET_EXAMPLE_COM_USERNAME': 'timcommitter',
            'BITBUCKET_EXAMPLE_COM_PASSWORD': 'password',
        })) as remote, mocks.local.Git(self.path, remote='ssh://git@{}/{}/{}.git'.format(
            remote.hosts[0], remote.project.split('/')[1], remote.project.split('/')[3],
        )) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            with OutputCapture():
                repo.staged['added.txt'] = 'added'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-i', 'pr-branch'),
                    path=self.path,
                ))

            with OutputCapture(level=logging.INFO) as captured:
                repo.staged['added.txt'] = 'diff'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-v'),
                    path=self.path,
                ))

        self.assertEqual(
            captured.stdout.getvalue(),
            "Updated 'PR 1 | [Testing] Amending commits'!\n"
            "https://bitbucket.example.com/projects/WEBKIT/repos/webkit/pull-requests/1/overview\n"
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Amending commit...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR #1 found.',
                "Pushing 'eng/pr-branch' to 'origin'...",
                "Updating pull-request for 'eng/pr-branch'...",
            ],
        )

    def test_bitbucket_append(self):
        with mocks.remote.BitBucket(environment=Environment(**{
            'BITBUCKET_EXAMPLE_COM_USERNAME': 'timcommitter',
            'BITBUCKET_EXAMPLE_COM_PASSWORD': 'password',
        })) as remote, mocks.local.Git(self.path, remote='ssh://git@{}/{}/{}.git'.format(
            remote.hosts[0], remote.project.split('/')[1], remote.project.split('/')[3],
        )) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            with OutputCapture():
                repo.staged['added.txt'] = 'added'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-i', 'pr-branch'),
                    path=self.path,
                ))

            with OutputCapture(level=logging.INFO) as captured:
                repo.staged['modified.txt'] = 'diff'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-v', '--append'),
                    path=self.path,
                ))

        self.assertEqual(
            captured.stdout.getvalue(),
            "Updated 'PR 1 | [Testing] Creating commits'!\n"
            "https://bitbucket.example.com/projects/WEBKIT/repos/webkit/pull-requests/1/overview\n"
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                'Creating commit...',
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR #1 found.',
                "Pushing 'eng/pr-branch' to 'origin'...",
                "Updating pull-request for 'eng/pr-branch'...",
            ],
        )

    def test_bitbucket_reopen(self):
        with mocks.remote.BitBucket(environment=Environment(**{
            'BITBUCKET_EXAMPLE_COM_USERNAME': 'timcommitter',
            'BITBUCKET_EXAMPLE_COM_PASSWORD': 'password',
        })) as remote, mocks.local.Git(self.path, remote='ssh://git@{}/{}/{}.git'.format(
            remote.hosts[0], remote.project.split('/')[1], remote.project.split('/')[3],
        )) as repo, mocks.local.Svn(), patch('webkitbugspy.Tracker._trackers', []):
            with OutputCapture():
                repo.staged['added.txt'] = 'added'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-i', 'pr-branch'),
                    path=self.path,
                ))

            local.Git(self.path).remote().pull_requests.get(1).close()
            self.assertFalse(local.Git(self.path).remote().pull_requests.get(1).opened)

            with OutputCapture(level=logging.INFO) as captured, MockTerminal.input('n'):
                repo.staged['added.txt'] = 'diff'
                self.assertEqual(0, program.main(
                    args=('pull-request', '-v'),
                    path=self.path,
                ))

            self.assertTrue(local.Git(self.path).remote().pull_requests.get(1).opened)

        self.assertEqual(
            captured.stdout.getvalue(),
            "'eng/pr-branch' is already associated with 'PR 1 | [Testing] Creating commits', which is closed.\n"
            'Would you like to create a new pull-request? (Yes/[No]): \n'
            "Updated 'PR 1 | [Testing] Amending commits'!\n"
            "https://bitbucket.example.com/projects/WEBKIT/repos/webkit/pull-requests/1/overview\n",
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Amending commit...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR #1 found.',
                "Pushing 'eng/pr-branch' to 'origin'...",
                "Updating pull-request for 'eng/pr-branch'...",
            ],
        )

    def test_bitbucket_radar(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.BitBucket() as remote, mocks.local.Git(
            self.path, remote='ssh://git@{}/{}/{}.git'.format(remote.hosts[0], remote.project.split('/')[1], remote.project.split('/')[3]),
        ) as repo, mocks.local.Svn(), Environment(RADAR_USERNAME='tcontributor'), bmocks.Radar(issues=bmocks.ISSUES), patch('webkitbugspy.Tracker._trackers', [radar.Tracker()]):

            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='<rdar://problem/1> [Testing] Existing commit\n'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Pull request: https://bitbucket.example.com/projects/WEBKIT/repos/webkit/pull-requests/1/overview',
            )

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 1 | <rdar://problem/1> [Testing] Existing commit'!\n"
            'Posted pull request link to rdar://1\n'
            'Updated rdar://1 to Analyze/Review\n'
            'https://bitbucket.example.com/projects/WEBKIT/repos/webkit/pull-requests/1/overview\n',
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Using committed changes...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Pushing 'eng/pr-branch' to 'origin'...",
                "Creating pull-request for 'eng/pr-branch'...",
                'Checking issue assignee...',
                'Checking for pull request link in associated issue...',
            ],
        )

    def test_bitbucket_reopen_radar(self):
        with OutputCapture(level=logging.INFO) as captured, mocks.remote.BitBucket() as remote, mocks.local.Git(
            self.path, remote='ssh://git@{}/{}/{}.git'.format(remote.hosts[0], remote.project.split('/')[1], remote.project.split('/')[3]),
        ) as repo, mocks.local.Svn(), Environment(RADAR_USERNAME='tcontributor'), bmocks.Radar(issues=bmocks.ISSUES), patch('webkitbugspy.Tracker._trackers', [radar.Tracker()]):

            Tracker.instance().issue(1).close(why='Looks like we will not get to this')
            repo.commits['eng/pr-branch'] = [
                repo.commits[repo.default_branch][-1],
                Commit(
                    hash='06de5d56554e693db72313f4ca1fb969c30b8ccb',
                    branch='eng/pr-branch',
                    author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                    identifier="5.1@eng/pr-branch",
                    timestamp=int(time.time()),
                    message='<rdar://problem/1> [Testing] Existing commit\n'
                )
            ]
            repo.head = repo.commits['eng/pr-branch'][-1]
            self.assertEqual(0, program.main(
                args=('pull-request', '-v', '--no-history'),
                path=self.path,
            ))

            self.assertEqual(
                Tracker.instance().issue(1).comments[-1].content,
                'Re-opening for pull request https://bitbucket.example.com/projects/WEBKIT/repos/webkit/pull-requests/1/overview',
            )

        self.assertEqual(
            captured.stdout.getvalue(),
            "Created 'PR 1 | <rdar://problem/1> [Testing] Existing commit'!\n"
            'Posted pull request link to rdar://1\n'
            'Updated rdar://1 to Analyze/Review\n'
            'https://bitbucket.example.com/projects/WEBKIT/repos/webkit/pull-requests/1/overview\n',
        )
        self.assertEqual(captured.stderr.getvalue(), '')
        log = captured.root.log.getvalue().splitlines()
        self.assertEqual(
            [line for line in log if 'Mock process' not in line], [
                "Using committed changes...",
                "Rebasing 'eng/pr-branch' on 'main'...",
                "Rebased 'eng/pr-branch' on 'main!'",
                'Running pre-PR checks...',
                'No pre-PR checks to run',
                'Checking if PR already exists...',
                'PR not found.',
                "Pushing 'eng/pr-branch' to 'origin'...",
                "Creating pull-request for 'eng/pr-branch'...",
                'Checking issue assignee...',
                'Checking for pull request link in associated issue...',
            ],
        )

    def test_redacts_credentials_in_traceback(self):
        with OutputCapture(level=logging.INFO) as captured, \
             mocks.local.Git(self.path), \
             patch('webkitbugspy.Tracker._trackers', []), \
             patch('webkitscmpy.program.pull_request.PullRequest.main', side_effect=Exception(
                 "url: /rest/bug/1?login=myuser&password=mysecret"
             )):
            self.assertEqual(-1, program.main(
                args=('pull-request',),
                path=self.path,
            ))
        self.assertIn('login=<REDACTED>', captured.stderr.getvalue())
        self.assertIn('password=<REDACTED>', captured.stderr.getvalue())
        self.assertNotIn('myuser', captured.stderr.getvalue())
        self.assertNotIn('mysecret', captured.stderr.getvalue())

class TestNetworkPullRequestGitHub(unittest.TestCase):
    remote = 'https://github.example.com/WebKit/WebKit'

    @classmethod
    def webserver(cls, user='tcontributor'):
        result = mocks.remote.GitHub(environment=Environment(
            GITHUB_EXAMPLE_COM_USERNAME=user,
            GITHUB_EXAMPLE_COM_TOKEN='password',
        ))
        result.users.create('Eager Reviewer', 'ereviewer', ['ereviewer@webkit.org'])
        result.users.create('Reluctant Reviewer', 'rreviewer', ['rreviewer@webkit.org'])
        result.users.create('Suspicious Reviewer', 'sreviewer', ['sreviewer@webkit.org'])
        result.users.create('Tim Contributor', 'tcontributor', ['tcontributor@webkit.org'])
        result.issues = {
            1: dict(
                number=1,
                opened=True,
                title='Example Change',
                description='?',
                creator=result.users.create(name='Tim Contributor', username='tcontributor'),
                timestamp=1639536160,
                assignee=None,
                comments=[],
            ),
        }
        result.pull_requests = [dict(
            number=1,
            state='open',
            merged=False,
            title='Example Change',
            user=dict(login='tcontributor'),
            body='''#### 95507e3a1a4a919d1a156abbc279fdf6d24b13f5
<pre>
Example Change
<a href="https://bugs.webkit.org/show_bug.cgi?id=1234">https://bugs.webkit.org/show_bug.cgi?id=1234</a>

Reviewed by NOBODY (OOPS!).

* Source/file.cpp:
</pre>
''',
            head=dict(ref='eng/pull-request', sha='95507e3a1a4a919d1a156abbc279fdf6d24b13f5'),
            base=dict(ref='main'),
            requested_reviews=[dict(login='rreviewer')],
            reviews=[
                dict(user=dict(login='ereviewer'), state='APPROVED'),
                dict(user=dict(login='sreviewer'), state='CHANGES_REQUESTED'),
            ], _links=dict(
                issue=dict(href='https://{}/issues/1'.format(result.api_remote)),
            ), draft=False,
        )]

        result.commits['eng/pull-request'] = [
            result.commits['main'][-1],
            Commit(
                hash='95507e3a1a4a919d1a156abbc279fdf6d24b13f5',
                message='Example Change\nhttps://bugs.webkit.org/show_bug.cgi?id=1234\n\nReviewed by NOBODY (OOPS!).\n* Source/file.cpp:\n',
            ),
        ]

        result.statuses['95507e3a1a4a'] = PullRequest.Status.Encoder().default([
            PullRequest.Status(name='test-webkitpy', status='pending', description='Running...'),
            PullRequest.Status(name='test-webkitcorepy', status='success', description='Finished!'),
            PullRequest.Status(name='test-webkitscmpy', status='failure', description='Failed webkitscmpy.test.pull_request_unittest.TestNetworkPullRequestGitHub.test_status'),
        ])

        return result

    def test_find(self):
        with self.webserver():
            prs = list(remote.GitHub(self.remote).pull_requests.find())
            self.assertEqual(len(prs), 1)
            self.assertEqual(prs[0].number, 1)
            self.assertEqual(prs[0].title, 'Example Change')
            self.assertEqual(prs[0].head, 'eng/pull-request')
            self.assertEqual(prs[0].hash, '95507e3a1a4a919d1a156abbc279fdf6d24b13f5')
            self.assertEqual(prs[0].base, 'main')

    def test_get(self):
        with self.webserver():
            pr = remote.GitHub(self.remote).pull_requests.get(1)
            self.assertEqual(pr.number, 1)
            self.assertTrue(pr.opened)
            self.assertEqual(pr.title, 'Example Change')
            self.assertEqual(pr.head, 'eng/pull-request')
            self.assertEqual(pr.hash, '95507e3a1a4a919d1a156abbc279fdf6d24b13f5')
            self.assertEqual(pr.base, 'main')
            self.assertEqual(pr.draft, False)

    def test_title(self):
        with self.webserver():
            pr = remote.GitHub(self.remote).pull_requests.get(1)
            self.assertEqual(pr.title, 'Example Change')
            pr.generator.update(pr, title='New Title')

            pr = remote.GitHub(self.remote).pull_requests.get(1)
            self.assertEqual(pr.title, 'New Title')

    def test_update_head_mismatch(self):
        with self.webserver():
            pr = remote.GitHub(self.remote).pull_requests.get(1)
            self.assertEqual(pr.head, 'eng/pull-request')
            with self.assertRaises(ValueError):
                pr.generator.update(pr, head='eng/different-branch', title='New Title')

    def test_update_same_head(self):
        with self.webserver():
            pr = remote.GitHub(self.remote).pull_requests.get(1)
            self.assertEqual(pr.head, 'eng/pull-request')
            pr.generator.update(pr, head='eng/pull-request', title='New Title')
            pr = remote.GitHub(self.remote).pull_requests.get(1)
            self.assertEqual(pr.title, 'New Title')

    def test_reviewers(self):
        with self.webserver():
            pr = remote.GitHub(self.remote).pull_requests.get(1)
            self.assertEqual(pr.reviewers, [
                Contributor('Eager Reviewer', ['ereviewer@webkit.org']),
                Contributor('Reluctant Reviewer', ['rreviewer@webkit.org']),
                Contributor('Suspicious Reviewer', ['sreviewer@webkit.org']),
            ])
            self.assertEqual(pr.approvers, [Contributor('Eager Reviewer', ['ereviewer@webkit.org'])])
            self.assertEqual(pr.blockers, [Contributor('Suspicious Reviewer', ['sreviewer@webkit.org'])])

    def test_approved_edits(self):
        with self.webserver() as server:
            server.pull_requests[0]['reviews'].append(dict(user=dict(login='sreviewer'), state='APPROVED'))
            pr = remote.GitHub(self.remote).pull_requests.get(1)
            self.assertEqual(sorted(pr.approvers), sorted([
                Contributor('Eager Reviewer', ['ereviewer@webkit.org']),
                Contributor('Suspicious Reviewer', ['sreviewer@webkit.org']),
            ]))

    def test_approvers_status(self):
        with self.webserver():
            repo = remote.GitHub(self.remote)
            repo.contributors.add(Contributor(
                'Suspicious Reviewer', ['sreviewer@webkit.org'],
                github='sreviewer', status=Contributor.REVIEWER,
            ))
            pr = repo.pull_requests.get(1)
            self.assertEqual(pr.reviewers, [
                Contributor('Eager Reviewer', ['ereviewer@webkit.org']),
                Contributor('Reluctant Reviewer', ['rreviewer@webkit.org']),
                Contributor('Suspicious Reviewer', ['sreviewer@webkit.org']),
            ])
            self.assertEqual(pr.approvers, [])
            self.assertEqual(pr.blockers, [Contributor('Suspicious Reviewer', ['sreviewer@webkit.org'])])

    def test_comments(self):
        with self.webserver():
            repo = remote.GitHub(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertEqual(pr.comments, [])
            pr.comment('Commenting!')
            self.assertEqual([c.content for c in pr.comments], ['Commenting!'])
            self.assertTrue(all([isinstance(c.timestamp, int) for c in pr.comments]))

    def test_open_close(self):
        with self.webserver():
            repo = remote.GitHub(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertTrue(pr.opened)
            self.assertFalse(pr.merged)
            pr.close()
            self.assertFalse(pr.opened)
            self.assertFalse(pr.merged)
            pr.open()
            self.assertTrue(pr.opened)
            self.assertFalse(pr.merged)

    def test_merged(self):
        with self.webserver() as server:
            server.pull_requests[0]['state'] = 'closed'
            server.pull_requests[0]['merged'] = True

            repo = remote.GitHub(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertTrue(pr.merged)

    def test_review(self):
        with self.webserver():
            repo = remote.GitHub(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertEqual(pr.approvers, [Contributor('Eager Reviewer', ['ereviewer@webkit.org'])])
            self.assertEqual(pr.blockers, [Contributor('Suspicious Reviewer', ['sreviewer@webkit.org'])])

            pr.review(comment='Looks good!', approve=True)

            pr = repo.pull_requests.get(1)
            self.assertEqual(pr.comments[-1].content, 'Looks good!')
            self.assertEqual(len(pr.approvers), 2)

    def test_review_reject(self):
        with self.webserver():
            repo = remote.GitHub(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertEqual(pr.approvers, [Contributor('Eager Reviewer', ['ereviewer@webkit.org'])])
            self.assertEqual(pr.blockers, [Contributor('Suspicious Reviewer', ['sreviewer@webkit.org'])])

            pr.review(comment='Needs work.', approve=False)

            pr = repo.pull_requests.get(1)
            self.assertEqual(pr.comments[-1].content, 'Needs work.')
            self.assertEqual(len(pr.blockers), 2)

    def test_status(self):
        with self.webserver():
            repo = remote.GitHub(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertEqual(len(pr.statuses), 3)
            self.assertEqual(
                [pr.status for pr in pr.statuses],
                ['pending', 'success', 'failure'],
            )

    def test_diff(self):
        with self.webserver():
            repo = remote.GitHub(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertEqual([
                'diff --git a/ChangeLog b/ChangeLog',
                '--- a/ChangeLog',
                '+++ b/ChangeLog',
                '@@ -1,0 +1,0 @@',
                '+Example Change',
                '+https://bugs.webkit.org/show_bug.cgi?id=1234',
                '+',
                '+Reviewed by NOBODY (OOPS!).',
                '+* Source/file.cpp:',
            ], list(pr.diff()))

    def test_no_comments(self):
        with self.webserver():
            repo = remote.GitHub(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertEqual([
                'diff --git a/ChangeLog b/ChangeLog',
                '--- a/ChangeLog',
                '+++ b/ChangeLog',
                '@@ -1,0 +1,0 @@',
                '+Example Change',
                '+https://bugs.webkit.org/show_bug.cgi?id=1234',
                '+',
                '+Reviewed by NOBODY (OOPS!).',
                '+* Source/file.cpp:',
            ], list(pr.diff(comments=True)))

    def test_comment(self):
        with self.webserver():
            repo = remote.GitHub(self.remote)
            pr = repo.pull_requests.get(1)
            pr.review(diff_comments=dict(ChangeLog={4: ['We need a review before landing']}))
            self.assertEqual([
                'diff --git a/ChangeLog b/ChangeLog',
                '--- a/ChangeLog',
                '+++ b/ChangeLog',
                '@@ -1,0 +1,0 @@',
                '+Example Change',
                '+https://bugs.webkit.org/show_bug.cgi?id=1234',
                '+',
                '+Reviewed by NOBODY (OOPS!).',
                '>>>>',
                'tcontributor <?>: We need a review before landing',
                '<<<<',
                '+* Source/file.cpp:',
            ], list(pr.diff(comments=True)))

    def test_file_comment(self):
        with self.webserver():
            repo = remote.GitHub(self.remote)
            pr = repo.pull_requests.get(1)
            pr.review(diff_comments=dict(ChangeLog={None: ['ChangeLogs are deprecated, please remove']}))
            self.assertEqual([
                'diff --git a/ChangeLog b/ChangeLog',
                '--- a/ChangeLog',
                '+++ b/ChangeLog',
                '>>>>',
                'tcontributor <?>: ChangeLogs are deprecated, please remove',
                '<<<<',
                '@@ -1,0 +1,0 @@',
                '+Example Change',
                '+https://bugs.webkit.org/show_bug.cgi?id=1234',
                '+',
                '+Reviewed by NOBODY (OOPS!).',
                '+* Source/file.cpp:',
            ], list(pr.diff(comments=True)))

    def test_comment_reply(self):
        with self.webserver():
            repo = remote.GitHub(self.remote)
            pr = repo.pull_requests.get(1)
            pr.review(diff_comments=dict(ChangeLog={
                None: ['Top-level comment 1'],
                4: ['Line comment 1'],
            }))
            pr.review(diff_comments=dict(ChangeLog={
                None: ['Top-level comment 2'],
                4: ['Line comment 2'],
            }))
            self.assertEqual([
                'diff --git a/ChangeLog b/ChangeLog',
                '--- a/ChangeLog',
                '+++ b/ChangeLog',
                '>>>>',
                'tcontributor <?>: Top-level comment 1',
                'tcontributor <?>: Top-level comment 2',
                '<<<<',
                '@@ -1,0 +1,0 @@',
                '+Example Change',
                '+https://bugs.webkit.org/show_bug.cgi?id=1234',
                '+',
                '+Reviewed by NOBODY (OOPS!).',
                '>>>>',
                'tcontributor <?>: Line comment 1',
                'tcontributor <?>: Line comment 2',
                '<<<<',
                '+* Source/file.cpp:',
            ], list(pr.diff(comments=True)))


class TestNetworkPullRequestBitBucket(unittest.TestCase):
    remote = 'https://bitbucket.example.com/projects/WEBKIT/repos/webkit'

    @classmethod
    def webserver(cls, user='tcontributor'):
        result = mocks.remote.BitBucket(environment=Environment(
            BITBUCKET_EXAMPLE_COM_USERNAME=user,
            BITBUCKET_EXAMPLE_COM_PASSWORD='password',
        ))
        result.pull_requests = [dict(
            id=1,
            state='OPEN',
            open=True,
            closed=False,
            activities=[],
            title='Example Change',
            author=dict(
                user=dict(
                    name='tcontributor',
                    emailAddress='tcontributor@apple.com',
                    displayName='Tim Contributor',
                ),
            ), description='''#### 95507e3a1a4a919d1a156abbc279fdf6d24b13f5
```
Example Change
https://bugs.webkit.org/show_bug.cgi?id=1234

Reviewed by NOBODY (OOPS!).

* Source/file.cpp:
```
''',
            fromRef=dict(displayId='eng/pull-request', latestCommit='95507e3a1a4a919d1a156abbc279fdf6d24b13f5'),
            toRef=dict(displayId='main'),
            reviewers=[
                dict(
                    user=dict(
                        displayName='Reluctant Reviewer',
                        emailAddress='rreviewer@webkit.org',
                    ), approved=False,
                ), dict(
                    user=dict(
                        displayName='Eager Reviewer',
                        emailAddress='ereviewer@webkit.org',
                    ), approved=True,
                ), dict(
                    user=dict(
                        displayName='Suspicious Reviewer',
                        emailAddress='sreviewer@webkit.org',
                    ), status='NEEDS_WORK',
                ),
            ],
            commit=Commit(
                hash='95507e3a1a4a919d1a156abbc279fdf6d24b13f5',
                message='Example Change\nhttps://bugs.webkit.org/show_bug.cgi?id=1234\n\nReviewed by NOBODY (OOPS!).\n* Source/file.cpp:\n',
            ),
        )]

        result.statuses['95507e3a1a4a'] = PullRequest.Status.Encoder().default([
            PullRequest.Status(name='test-webkitpy', status='pending', description='Running...'),
            PullRequest.Status(name='test-webkitcorepy', status='success', description='Finished!'),
            PullRequest.Status(name='test-webkitscmpy', status='failure', description='Failed webkitscmpy.test.pull_request_unittest.TestNetworkPullRequestGitHub.test_status'),
        ])

        return result

    def test_find(self):
        with self.webserver():
            with self.webserver():
                prs = list(remote.BitBucket(self.remote).pull_requests.find())
                self.assertEqual(len(prs), 1)
                self.assertEqual(prs[0].number, 1)
                self.assertEqual(prs[0].title, 'Example Change')
                self.assertEqual(prs[0].head, 'eng/pull-request')
                self.assertEqual(prs[0].hash, '95507e3a1a4a919d1a156abbc279fdf6d24b13f5')
                self.assertEqual(prs[0].base, 'main')

    def test_get(self):
        with self.webserver():
            pr = remote.BitBucket(self.remote).pull_requests.get(1)
            self.assertEqual(pr.number, 1)
            self.assertTrue(pr.opened)
            self.assertEqual(pr.title, 'Example Change')
            self.assertEqual(pr.head, 'eng/pull-request')
            self.assertEqual(pr.hash, '95507e3a1a4a919d1a156abbc279fdf6d24b13f5')
            self.assertEqual(pr.base, 'main')
            self.assertEqual(pr.draft, False)

    def test_title(self):
        with self.webserver():
            pr = remote.BitBucket(self.remote).pull_requests.get(1)
            self.assertEqual(pr.title, 'Example Change')
            pr.generator.update(pr, title='New Title')

            pr = remote.BitBucket(self.remote).pull_requests.get(1)
            self.assertEqual(pr.title, 'New Title')

    def test_reviewers(self):
        with self.webserver():
            pr = remote.BitBucket(self.remote).pull_requests.get(1)
            self.assertEqual(pr.reviewers, [
                Contributor('Eager Reviewer', ['ereviewer@webkit.org']),
                Contributor('Reluctant Reviewer', ['rreviewer@webkit.org']),
                Contributor('Suspicious Reviewer', ['sreviewer@webkit.org']),
            ])
            self.assertEqual(pr.approvers, [Contributor('Eager Reviewer', ['ereviewer@webkit.org'])])
            self.assertEqual(pr.blockers, [Contributor('Suspicious Reviewer', ['sreviewer@webkit.org'])])

    def test_approvers_status(self):
        with self.webserver():
            repo = remote.BitBucket(self.remote)
            repo.contributors.add(Contributor(
                'Suspicious Reviewer', ['sreviewer@webkit.org'],
                github='sreviewer', status=Contributor.REVIEWER,
            ))
            pr = repo.pull_requests.get(1)
            self.assertEqual(pr.reviewers, [
                Contributor('Eager Reviewer', ['ereviewer@webkit.org']),
                Contributor('Reluctant Reviewer', ['rreviewer@webkit.org']),
                Contributor('Suspicious Reviewer', ['sreviewer@webkit.org']),
            ])
            self.assertEqual(pr.approvers, [])
            self.assertEqual(pr.blockers, [Contributor('Suspicious Reviewer', ['sreviewer@webkit.org'])])

    def test_comments(self):
        with self.webserver():
            repo = remote.BitBucket(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertEqual(pr.comments, [])
            pr.comment('Commenting!')
            self.assertEqual([c.content for c in pr.comments], ['Commenting!'])

    def test_comment_replies(self):
        with self.webserver() as webserver:
            repo = remote.BitBucket(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertEqual(pr.comments, [])
            a_id = webserver.current_id
            pr.comment('Comment A')
            repo.pull_requests.comment(pr, 'Comment B')
            repo.pull_requests.comment(pr, 'Comment C', parent=a_id)

            self.assertEqual(
                [c.content for c in pr.comments],
                ['Comment B', 'Comment A', 'Comment C'],
            )

    def test_open_close(self):
        with self.webserver():
            repo = remote.BitBucket(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertTrue(pr.opened)
            self.assertFalse(pr.merged)
            pr.close()
            self.assertFalse(pr.opened)
            self.assertFalse(pr.merged)
            pr.open()
            self.assertTrue(pr.opened)
            self.assertFalse(pr.merged)

    def test_merged(self):
        with self.webserver() as server:
            server.pull_requests[0]['open'] = False
            server.pull_requests[0]['closed'] = True
            server.pull_requests[0]['state'] = 'MERGED'

            repo = remote.BitBucket(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertTrue(pr.merged)

    def test_whoami(self):
        with self.webserver():
            repo = remote.BitBucket(self.remote)
            self.assertEqual(repo.whoami(), 'tcontributor')

    def test_review(self):
        with self.webserver():
            repo = remote.BitBucket(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertEqual(pr.approvers, [Contributor('Eager Reviewer', ['ereviewer@webkit.org'])])
            self.assertEqual(pr.blockers, [Contributor('Suspicious Reviewer', ['sreviewer@webkit.org'])])

            pr.review(comment='Looks good!', approve=True)

            self.assertEqual(pr.comments[-1].content, 'Looks good!')
            self.assertEqual(len(pr.approvers), 2)

    def test_status(self):
        with self.webserver():
            repo = remote.BitBucket(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertEqual(len(pr.statuses), 3)
            self.assertEqual(
                [pr.status for pr in pr.statuses],
                ['pending', 'success', 'failure'],
            )

    def test_diff(self):
        with self.webserver():
            repo = remote.BitBucket(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertEqual([
                '--- a/ChangeLog',
                '+++ b/ChangeLog',
                '@@ -1,0 +1,0 @@',
                '+Example Change',
                '+https://bugs.webkit.org/show_bug.cgi?id=1234',
                '+',
                '+Reviewed by NOBODY (OOPS!).',
                '+* Source/file.cpp:',
            ], list(pr.diff()))

    def test_no_comments(self):
        with self.webserver():
            repo = remote.BitBucket(self.remote)
            pr = repo.pull_requests.get(1)
            self.assertEqual([
                '--- a/ChangeLog',
                '+++ b/ChangeLog',
                '@@ -1,0 +1,0 @@',
                '+Example Change',
                '+https://bugs.webkit.org/show_bug.cgi?id=1234',
                '+',
                '+Reviewed by NOBODY (OOPS!).',
                '+* Source/file.cpp:',
            ], list(pr.diff(comments=True)))

    def test_comment(self):
        with self.webserver():
            repo = remote.BitBucket(self.remote)
            pr = repo.pull_requests.get(1)
            pr.review(diff_comments=dict(ChangeLog={4: ['We need a review before landing']}))
            self.assertEqual([
                '--- a/ChangeLog',
                '+++ b/ChangeLog',
                '@@ -1,0 +1,0 @@',
                '+Example Change',
                '+https://bugs.webkit.org/show_bug.cgi?id=1234',
                '+',
                '+Reviewed by NOBODY (OOPS!).',
                '>>>>',
                'Tim Committer <committer@webkit.org>: We need a review before landing',
                '<<<<',
                '+* Source/file.cpp:',
            ], list(pr.diff(comments=True)))

    def test_file_comment(self):
        with self.webserver():
            repo = remote.BitBucket(self.remote)
            pr = repo.pull_requests.get(1)
            pr.review(diff_comments=dict(ChangeLog={None: ['ChangeLogs are deprecated, please remove']}))
            self.assertEqual([
                '--- a/ChangeLog',
                '+++ b/ChangeLog',
                '>>>>',
                'Tim Committer <committer@webkit.org>: ChangeLogs are deprecated, please remove',
                '<<<<',
                '@@ -1,0 +1,0 @@',
                '+Example Change',
                '+https://bugs.webkit.org/show_bug.cgi?id=1234',
                '+',
                '+Reviewed by NOBODY (OOPS!).',
                '+* Source/file.cpp:',
            ], list(pr.diff(comments=True)))

    def test_comment_reply(self):
        with self.webserver():
            repo = remote.BitBucket(self.remote)
            pr = repo.pull_requests.get(1)
            pr.review(diff_comments=dict(ChangeLog={
                None: ['Top-level comment 1'],
                4: ['Line comment 1'],
            }))
            pr.review(diff_comments=dict(ChangeLog={
                None: ['Top-level comment 2'],
                4: ['Line comment 2'],
            }))
            self.assertEqual([
                '--- a/ChangeLog',
                '+++ b/ChangeLog',
                '>>>>',
                'Tim Committer <committer@webkit.org>: Top-level comment 1',
                '    Tim Committer <committer@webkit.org>: Top-level comment 2',
                '<<<<',
                '@@ -1,0 +1,0 @@',
                '+Example Change',
                '+https://bugs.webkit.org/show_bug.cgi?id=1234',
                '+',
                '+Reviewed by NOBODY (OOPS!).',
                '>>>>',
                'Tim Committer <committer@webkit.org>: Line comment 1',
                '    Tim Committer <committer@webkit.org>: Line comment 2',
                '<<<<',
                '+* Source/file.cpp:',
            ], list(pr.diff(comments=True)))
