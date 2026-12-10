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

import copy
import json
import logging
import os
import re
import shutil
import subprocess
import time
from datetime import datetime, timezone
from unittest.mock import patch

from webkitcorepy import LoggerCapture, OutputCapture, run, testing, mocks as wkmocks
from webkitcorepy.mocks import Time as MockTime
from webkitscmpy import Commit, Contributor, local, log, mocks, remote


class TestGit(testing.PathTestCase):
    basepath = 'mock/repository'

    def setUp(self):
        super(TestGit, self).setUp()
        os.mkdir(os.path.join(self.path, '.git'))

    def _prepare_fetch_head_commit(self, mock_git):
        default_branch = mock_git.default_branch
        main_history = [copy.deepcopy(commit) for commit in mock_git.commits[default_branch]]
        fetched_commit = copy.deepcopy(main_history[-1])
        truncated_history = main_history[:-1]

        mock_git.commits[default_branch] = [copy.deepcopy(commit) for commit in truncated_history]
        mock_git.head = mock_git.commits[default_branch][-1]
        mock_git.remotes[f'origin/{default_branch}'] = [copy.deepcopy(commit) for commit in truncated_history]

        fetch_history = [copy.deepcopy(commit) for commit in truncated_history]
        for commit in fetch_history:
            commit.branch = 'fetch_head'
        fetched_commit.branch = 'fetch_head'
        fetch_history.append(fetched_commit)
        mock_git.commits['fetch_head'] = fetch_history

        fetched_hash = fetched_commit.hash
        for branch in list(mock_git.commits.keys()):
            if branch in (default_branch, 'fetch_head'):
                continue
            mock_git.commits[branch] = [commit for commit in mock_git.commits[branch] if commit.hash != fetched_hash]

        for remote_branch in list(mock_git.remotes.keys()):
            mock_git.remotes[remote_branch] = [commit for commit in mock_git.remotes[remote_branch] if commit.hash != fetched_hash]

        return fetched_commit

    def test_detection(self):
        with OutputCapture(), mocks.local.Git(self.path), mocks.local.Svn():
            detect = local.Scm.from_path(self.path)
            self.assertEqual(detect.executable, local.Git.executable)

    def test_root(self):
        with mocks.local.Git(self.path):
            self.assertEqual(local.Git(self.path).root_path, self.path)

            with self.assertRaises(OSError):
                local.Git(os.path.dirname(self.path)).root_path

    def test_branch(self):
        with mocks.local.Git(self.path):
            self.assertEqual(local.Git(self.path).branch, 'main')

        with mocks.local.Git(self.path, detached=True):
            self.assertEqual(local.Git(self.path).branch, None)

    def test_url(self):
        with mocks.local.Git(self.path) as repo:
            self.assertEqual(local.Git(self.path).url(), repo.remote)

    def test_remote(self):
        with mocks.local.Git(self.path):
            self.assertEqual(local.Git(self.path).remote(), None)

    def test_remote_github(self):
        with mocks.local.Git(self.path, remote='git@github.example.com:WebKit/WebKit.git'):
            self.assertIsInstance(local.Git(self.path).remote(), remote.GitHub)
        with mocks.local.Git(self.path, remote='https://github.example.com/WebKit/WebKit.git'):
            self.assertIsInstance(local.Git(self.path).remote(), remote.GitHub)

    def test_remote_bitbucket(self):
        with mocks.local.Git(self.path, remote='ssh://git@stash.example.com:webkit/webkit.git'):
            self.assertIsInstance(local.Git(self.path).remote(), remote.BitBucket)
        with mocks.local.Git(self.path, remote='http://git@stash.example.com/webkit/webkit.git'):
            self.assertIsInstance(local.Git(self.path).remote(), remote.BitBucket)

    def test_branches(self):
        with mocks.local.Git(self.path):
            self.assertEqual(
                local.Git(self.path).branches,
                ['branch-a', 'branch-b', 'eng/squash-branch', 'main'],
            )

    def test_tags(self):
        with mocks.local.Git(self.path) as mock:
            mock.tags['tag-1'] = mock.commits['branch-a'][-1]
            mock.tags['tag-2'] = mock.commits['branch-b'][-1]

            self.assertEqual(
                local.Git(self.path).tags(),
                ['tag-1', 'tag-2'],
            )

            self.assertEqual(
                local.Git(self.path).tags(remote='origin'),
                ['tag-1', 'tag-2'],
            )

    def test_default_branch(self):
        with mocks.local.Git(self.path):
            self.assertEqual(local.Git(self.path).default_branch, 'main')

    def test_scm_type(self):
        with mocks.local.Git(self.path, remote='git@example.org:{}'.format(self.path)), MockTime, LoggerCapture():
            self.assertTrue(local.Git(self.path).is_git)
            self.assertFalse(local.Git(self.path).is_svn)

        with mocks.local.Git(self.path, git_svn=True, remote='git@example.org:{}'.format(self.path)), MockTime, LoggerCapture():
            self.assertTrue(local.Git(self.path).is_git)
            self.assertTrue(local.Git(self.path).is_svn)

    def test_info(self):
        with mocks.local.Git(self.path, remote='git@example.org:mock/repository'), MockTime, LoggerCapture():
            with self.assertRaises(local.Git.Exception):
                self.assertEqual(dict(), local.Git(self.path).info())

        with mocks.local.Git(self.path, git_svn=True, remote='git@example.org:mock/repository'), MockTime:
            self.assertDictEqual(
                {
                    'Path': '.',
                    'Repository Root': 'git@example.org:mock/repository',
                    'URL': 'git@example.org:mock/repository/main',
                    'Revision': '9',
                    'Node Kind': 'directory',
                    'Schedule': 'normal',
                    'Last Changed Author': 'jbedard@apple.com',
                    'Last Changed Rev': '9',
                    'Last Changed Date': datetime.fromtimestamp(1601668000).strftime('%Y-%m-%d %H:%M:%S'),
                }, local.Git(self.path).info(),
            )

    def test_commit_cached_hash_leaves_default_branch_without_identifier(self):
        with mocks.local.Git(self.path) as mock, MockTime, LoggerCapture():
            # A commit on main which was never pushed
            unpushed = '5d697791f2e1fb3991e441fbd79f412fcff93c75'
            mock.commits['main'].append(Commit(
                hash=unpushed, branch='main', identifier='6@main',
                author=dict(name='Tim Contributor', emails=['tcontributor@example.com']),
                timestamp=int(time.time()), message='[Testing] Existing commit\n',
            ))
            mock.head = mock.commits['main'][-1]
            repository = local.Git(self.path)
            repository.cache.populate(branch='main')
            self.assertEqual('6@main', str(repository.commit(hash=unpushed)))

            # `git-webkit pr` moves the commit to a new branch with `git checkout -b`...
            run([local.Git.executable(), 'checkout', '-b', 'eng/pull-request'], cwd=self.path, capture_output=True)
            # ...then runs `git branch -f main remotes/origin/main`, which the mock doesn't implement
            mock.commits['main'].pop()

            self.assertEqual('eng/pull-request', local.Git(self.path, cached=False).commit(hash=unpushed, include_identifier=False).branch)
            self.assertEqual('eng/pull-request', repository.commit(hash=unpushed, include_identifier=False).branch)

    def test_commit_revision(self):
        with mocks.local.Git(self.path), MockTime, LoggerCapture():
            with self.assertRaises(local.Git.Exception):
                self.assertEqual(None, local.Git(self.path).commit(revision=1))

        with mocks.local.Git(self.path, git_svn=True, remote='git@example.org:{}'.format(self.path)), MockTime, LoggerCapture():
            self.assertEqual('1@main', str(local.Git(self.path).commit(revision=1)))
            self.assertEqual('2@main', str(local.Git(self.path).commit(revision=2)))
            self.assertEqual('2.1@branch-a', str(local.Git(self.path).commit(revision=3)))
            self.assertEqual('3@main', str(local.Git(self.path).commit(revision=4)))
            self.assertEqual('2.2@branch-b', str(local.Git(self.path).commit(revision=5)))
            self.assertEqual('2.2@branch-a', str(local.Git(self.path).commit(revision=6)))
            self.assertEqual('2.3@branch-b', str(local.Git(self.path).commit(revision=7)))
            self.assertEqual('4@main', str(local.Git(self.path).commit(revision=8)))

            # Out-of-bounds commit
            with self.assertRaises(local.Git.Exception):
                self.assertEqual(None, local.Git(self.path).commit(revision=10))

    def test_commit_cached_default_branch(self):
        with mocks.local.Git(self.path, git_svn=True, remote='git@example.org:{}'.format(self.path)), MockTime, LoggerCapture():
            repository = local.Git(self.path)
            repository.cache.populate(branch='main')

            with patch.object(local.Git, '_is_on_default_branch', side_effect=AssertionError('asked git for the branch')):
                self.assertEqual('4@main', str(repository.commit(hash='bae5d1e9')))
                self.assertEqual('4@main', str(repository.commit(identifier='4@main')))
                self.assertEqual('4@main', str(repository.commit(revision=8)))
                self.assertEqual('4@main', str(repository.find('r8')))

    def test_commit_cached_other_branch(self):
        with mocks.local.Git(self.path), MockTime, LoggerCapture():
            repository = local.Git(self.path)
            repository.cache.populate(branch='branch-a')
            branch_hash = repository.find('2.2@branch-a').hash

            with patch.object(local.Git, '_is_on_default_branch', return_value=False) as is_on_default_branch:
                self.assertEqual('2.2@branch-a', str(repository.commit(hash=branch_hash)))
                is_on_default_branch.assert_called()

    def test_commit_cached_production_branch(self):
        with mocks.local.Git(self.path), MockTime, LoggerCapture():
            repository = local.Git(self.path, cached=True, prod_branches=re.compile(r'branch-[ab]'))
            repository.cache.populate(branch='branch-a')
            branch_hash = repository.cache.to_hash(identifier='2.2@branch-a')

            with patch.object(local.Git, '_is_on_default_branch', side_effect=AssertionError('asked git for the branch')), \
                    patch.object(local.Git, 'branches_for', side_effect=AssertionError('asked git for the branch')):
                self.assertEqual('2.2@branch-a', str(repository.commit(hash=branch_hash)))
                self.assertEqual('2.2@branch-a', str(repository.commit(identifier='2.2@branch-a')))

    def test_commit_hash(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock, MockTime, LoggerCapture():
                self.assertEqual('1@main', str(local.Git(self.path).commit(hash='9b8311f2')))
                self.assertEqual('2@main', str(local.Git(self.path).commit(hash='fff83bb2')))
                self.assertEqual('3@main', str(local.Git(self.path).commit(hash='1abe25b4')))
                self.assertEqual('4@main', str(local.Git(self.path).commit(hash='bae5d1e9')))

                self.assertEqual('2.1@branch-a', str(local.Git(self.path).commit(hash='a30ce849')))
                self.assertEqual('2.2@branch-a', str(local.Git(self.path).commit(hash='621652ad')))

                self.assertEqual('2.2@branch-b', str(local.Git(self.path).commit(hash='3cd32e35')))
                self.assertEqual('2.3@branch-b', str(local.Git(self.path).commit(hash='790725a6')))

    def test_commit_from_branch(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock, MockTime, LoggerCapture():
                self.assertEqual('5@main', str(local.Git(self.path).commit(branch='main')))
                self.assertEqual('2.2@branch-a', str(local.Git(self.path).commit(branch='branch-a')))
                self.assertEqual('2.3@branch-b', str(local.Git(self.path).commit(branch='branch-b')))

    def test_identifier(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock, MockTime, LoggerCapture():
                self.assertEqual(
                    '9b8311f25a77ba14923d9d5a6532103f54abefcb',
                    local.Git(self.path).commit(identifier='1@main').hash,
                )
                self.assertEqual(
                    'fff83bb2d9171b4d9196e977eb0508fd57e7a08d',
                    local.Git(self.path).commit(identifier='2@main').hash,
                )
                self.assertEqual(
                    '1abe25b443e985f93b90d830e4a7e3731336af4d',
                    local.Git(self.path).commit(identifier='3@main').hash,
                )
                self.assertEqual(
                    'bae5d1e90999d4f916a8a15810ccfa43f37a2fd6',
                    local.Git(self.path).commit(identifier='4@main').hash,
                )

                self.assertEqual(
                    'a30ce8494bf1ac2807a69844f726be4a9843ca55',
                    local.Git(self.path).commit(identifier='2.1@branch-a').hash,
                )
                self.assertEqual(
                    '621652add7fc416099bd2063366cc38ff61afe36',
                    local.Git(self.path).commit(identifier='2.2@branch-a').hash,
                )

                self.assertEqual(
                    '3cd32e352410565bb543821fbf856a6d3caad1c4',
                    local.Git(self.path).commit(identifier='2.2@branch-b').hash,
                )
                self.assertEqual(
                    '790725a6d79e28db2ecdde29548d2262c0bd059d',
                    local.Git(self.path).commit(identifier='2.3@branch-b').hash,
                )

    def test_non_cannonical_identifiers(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock, MockTime, LoggerCapture():
                self.assertEqual('2@main', str(local.Git(self.path).commit(identifier='0@branch-a')))
                self.assertEqual('1@main', str(local.Git(self.path).commit(identifier='-1@branch-a')))

                self.assertEqual('2.1@branch-a', str(local.Git(self.path).commit(identifier='2.1@branch-b')))
                self.assertEqual('2@main', str(local.Git(self.path).commit(identifier='0@branch-b')))
                self.assertEqual('1@main', str(local.Git(self.path).commit(identifier='-1@branch-b')))

    def test_git_svn_revision_extract(self):
        with mocks.local.Git(self.path, git_svn=True), MockTime, LoggerCapture():
            self.assertEqual(1, local.Git(self.path).commit(hash='9b8311f2').revision)

    def test_branches_priority(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock:
                self.assertEqual(
                    'main',
                    local.Git(self.path).prioritize_branches(['main', 'branch-a', 'dev/12345', 'safari-610-branch', 'safari-610.1-branch'])
                )

                self.assertEqual(
                    'safari-610-branch',
                    local.Git(self.path).prioritize_branches(['branch-a', 'dev/12345', 'safari-610-branch', 'safari-610.1-branch'])
                )

                self.assertEqual(
                    'safari-610.1-branch',
                    local.Git(self.path).prioritize_branches(['branch-a', 'dev/12345', 'safari-610.1-branch'])
                )

                self.assertEqual(
                    'branch-a',
                    local.Git(self.path).prioritize_branches(['branch-a', 'dev/12345'])
                )

    def test_tag(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock, LoggerCapture():
                mock.tags['tag-1'] = mock.commits['branch-a'][-1]

                self.assertEqual(
                    '621652add7fc416099bd2063366cc38ff61afe36',
                    local.Git(self.path).commit(tag='tag-1').hash,
                )

    def test_checkout(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock, LoggerCapture():
                mock.tags['tag-1'] = mock.commits['branch-a'][-1]

                repository = local.Git(self.path)
                self.assertEqual('d8bce26fa65c6fc8f39c17927abb77f69fab82fc', repository.commit().hash)
                self.assertEqual('3cd32e352410565bb543821fbf856a6d3caad1c4', repository.checkout('3cd32e3524').hash)
                self.assertEqual('3cd32e352410565bb543821fbf856a6d3caad1c4', repository.commit().hash)

                self.assertEqual('1abe25b443e985f93b90d830e4a7e3731336af4d', repository.checkout('3@main').hash)
                self.assertEqual('1abe25b443e985f93b90d830e4a7e3731336af4d', repository.commit().hash)

                self.assertEqual('621652add7fc416099bd2063366cc38ff61afe36', repository.checkout('tag-1').hash)
                self.assertEqual('621652add7fc416099bd2063366cc38ff61afe36', repository.commit().hash)

    def test_no_log(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock, LoggerCapture():
                self.assertIsNone(local.Git(self.path).commit(identifier='4@main', include_log=False).message)

    def test_alternative_default_branch(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock, LoggerCapture():
                self.assertEqual(str(local.Git(self.path).find('4@trunk')), '4@main')
                self.assertEqual(str(local.Git(self.path).find('4@master')), '4@main')

    def test_no_identifier(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock:
                self.assertIsNone(local.Git(self.path).find('main', include_identifier=False).identifier)

    def test_order(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock, LoggerCapture():
                self.assertEqual(0, local.Git(self.path).commit(hash='bae5d1e90999').order)
                self.assertEqual(1, local.Git(self.path).commit(hash='d8bce26fa65c').order)

    def test_commits(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock, LoggerCapture():
                git = local.Git(self.path)
                self.assertEqual(Commit.Encoder().default([
                    git.commit(hash='bae5d1e9'),
                    git.commit(hash='1abe25b4'),
                    git.commit(hash='fff83bb2'),
                ]), Commit.Encoder().default(list(git.commits(begin=dict(hash='9b8311f2'), end=dict(hash='bae5d1e9')))))

    def test_commits_empty_range(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock, LoggerCapture():
                git = local.Git(self.path)
                self.assertEqual([], list(git.commits(begin={'hash': '9b8311f2'}, end={'hash': '9b8311f2'})))

    def test_commits_branch(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock, LoggerCapture():
                git = local.Git(self.path)
                self.assertEqual(Commit.Encoder().default([
                    git.commit(hash='621652ad'),
                    git.commit(hash='a30ce849'),
                    git.commit(hash='fff83bb2'),
                ]), Commit.Encoder().default(list(git.commits(begin=dict(argument='9b8311f2'), end=dict(argument='621652ad')))))

    def test_log(self):
        with mocks.local.Git(self.path, git_svn=True):
            self.assertEqual(
                run([
                    local.Git.executable(), 'log', '--format=fuller', '--no-decorate', '--no-abbrev-commit', '--date=unix', 'remotes/origin/main...1abe25b4',
                ], cwd=self.path, capture_output=True, encoding='utf-8').stdout,
                '''commit d8bce26fa65c6fc8f39c17927abb77f69fab82fc
Author:     Jonathan Bedard <jbedard@apple.com>
AuthorDate: {time_a}
Commit:     Jonathan Bedard <jbedard@apple.com>
CommitDate: {time_a}

    Patch Series
    git-svn-id: https://svn.example.org/repository/repository/trunk@9 268f45cc-cd09-0410-ab3c-d52691b4dbfc

commit bae5d1e90999d4f916a8a15810ccfa43f37a2fd6
Author:     Jonathan Bedard <jbedard@apple.com>
AuthorDate: {time_a}
Commit:     Jonathan Bedard <jbedard@apple.com>
CommitDate: {time_a}

    8th commit
    git-svn-id: https://svn.example.org/repository/repository/trunk@8 268f45cc-cd09-0410-ab3c-d52691b4dbfc
'''.format(
                time_a=1601668000,
            ))

    def test_branch_log(self):
        with mocks.local.Git(self.path, git_svn=True):
            self.assertEqual(
                run([
                    local.Git.executable(), 'log', '--format=fuller', '--no-decorate', '--no-abbrev-commit', '--date=unix', 'main..branch-b',
                ], cwd=self.path, capture_output=True, encoding='utf-8').stdout,
                '''commit 790725a6d79e28db2ecdde29548d2262c0bd059d
Author:     Jonathan Bedard <jbedard@apple.com>
AuthorDate: {time_a}
Commit:     Jonathan Bedard <jbedard@apple.com>
CommitDate: {time_a}

    7th commit
    git-svn-id: https://svn.example.org/repository/repository/trunk@7 268f45cc-cd09-0410-ab3c-d52691b4dbfc

commit 3cd32e352410565bb543821fbf856a6d3caad1c4
Author:     Jonathan Bedard <jbedard@apple.com>
AuthorDate: {time_b}
Commit:     Jonathan Bedard <jbedard@apple.com>
CommitDate: {time_b}

    5th commit
        Cherry pick
        git-svn-id: https://svn.webkit.org/repository/webkit/trunk@6 268f45cc-cd09-0410-ab3c-d52691b4dbfc
    git-svn-id: https://svn.example.org/repository/repository/trunk@5 268f45cc-cd09-0410-ab3c-d52691b4dbfc

commit a30ce8494bf1ac2807a69844f726be4a9843ca55
Author:     Jonathan Bedard <jbedard@apple.com>
AuthorDate: {time_c}
Commit:     Jonathan Bedard <jbedard@apple.com>
CommitDate: {time_c}

    3rd commit
    git-svn-id: https://svn.example.org/repository/repository/trunk@3 268f45cc-cd09-0410-ab3c-d52691b4dbfc
'''.format(
                time_a=1601667000,
                time_b=1601664000,
                time_c=1601662000,
            ))

    def test_cache(self):
        for mock in [mocks.local.Git(self.path), mocks.local.Git(self.path, git_svn=True)]:
            with mock, OutputCapture():
                repo = local.Git(self.path, cached=True, prod_branches=re.compile(r'branch-[ab]'))

                self.assertEqual(repo.cache.to_hash(identifier='1@main'), '9b8311f25a77ba14923d9d5a6532103f54abefcb')
                self.assertEqual(repo.cache.to_identifier(hash='d8bce26fa65c'), '5@main')
                self.assertEqual(repo.cache.to_hash(identifier='2.3@branch-b'), '790725a6d79e28db2ecdde29548d2262c0bd059d')
                self.assertEqual(repo.cache.to_hash(identifier='2.1@branch-a'), 'a30ce8494bf1ac2807a69844f726be4a9843ca55')
                self.assertEqual(repo.cache.to_identifier(hash='a30ce8494bf1'), '2.1@branch-a')

                self.assertEqual(repo.cache.to_identifier(hash='badc0dd1f'), None)
                self.assertEqual(repo.cache.to_hash(identifier='6@main'), None)

    def test_cache_canonical_identifier(self):
        with mocks.local.Git(self.path), OutputCapture():
            repo = local.Git(self.path, cached=True, prod_branches=re.compile(r'branch-[ab]'))

            # a30ce849 is on both branch-a and branch-b, so its canonical identifier is 2.1@branch-a. To avoid listing every
            # branch containing a commit, we only populate the branch we're asked about, so until branch-a has been cached,
            # we report the commit on branch-b. Both identifiers refer to the same commit.
            self.assertEqual(repo.cache.to_identifier(hash='a30ce8494bf1', branch='branch-b'), '2.1@branch-b')
            self.assertEqual(repo.cache.to_identifier(hash='a30ce8494bf1'), '2.1@branch-b')
            self.assertNotIn('refs/remotes/origin/branch-a', repo.cache._ordered_commits)

            repo.cache.populate(branch='branch-a')
            self.assertEqual(repo.cache.to_identifier(hash='a30ce8494bf1', populate=False), '2.1@branch-a')

            # Once both branches are cached, the canonical identifier doesn't depend on which branch was asked about first
            repo = local.Git(self.path, cached=True, prod_branches=re.compile(r'branch-[ab]'))
            self.assertEqual(repo.cache.to_identifier(hash='a30ce8494bf1', branch='branch-b', populate=False), '2.1@branch-b')
            self.assertEqual(repo.cache.to_identifier(hash='a30ce8494bf1', populate=False), '2.1@branch-a')

    def test_cache_ignores_non_production_branches(self):
        with mocks.local.Git(self.path), OutputCapture():
            repo = local.Git(self.path, cached=True)

            self.assertEqual(repo.cache.to_identifier(hash='d8bce26fa65c'), '5@main')
            self.assertEqual(repo.cache.to_hash(identifier='2.3@branch-b'), None)
            self.assertEqual(repo.cache.to_identifier(hash='a30ce8494bf1'), None)
            self.assertNotIn('refs/remotes/origin/branch-b', repo.cache._ordered_commits)

            self.assertEqual(str(repo.commit(hash='790725a6d79e')), '2.3@branch-b')

    def test_cache_ignores_local_commits(self):
        with mocks.local.Git(self.path) as mock, MockTime, OutputCapture():
            local_commit = Commit(
                hash='a5fe8afe9bf7d07158fcd9e9732ff02a712db2fd',
                identifier=6, branch='main',
                timestamp=int(time.time()),
                author=Contributor('Tim Committer', ['tcommitter@webkit.org']),
                message='Not yet pushed\n',
            )
            mock.commits['main'].append(local_commit)
            mock.head = local_commit

            repo = local.Git(self.path, cached=True)
            self.assertEqual(repo.cache.to_identifier(hash='d8bce26fa65c'), '5@main')
            self.assertEqual(repo.cache.to_identifier(hash='a5fe8afe9bf7'), None)
            self.assertEqual(repo.cache.to_hash(identifier='6@main'), None)
            self.assertEqual(str(repo.commit(hash='a5fe8afe9bf7')), '6@main')

            # Equivalent to `git-webkit pr` moving the commit to a PR branch and resetting main
            mock.commits['main'].pop()
            mock.head = mock.commits['main'][-1]

            repo = local.Git(self.path, cached=True)
            self.assertEqual(repo.cache.to_identifier(hash='a5fe8afe9bf7', populate=False), None)
            self.assertEqual(repo.cache.to_hash(identifier='6@main', populate=False), None)
            self.assertEqual(repo.cache.to_identifier(hash='d8bce26fa65c', populate=False), '5@main')

    def test_cache_drops_stale_commits(self):
        with mocks.local.Git(self.path) as mock, OutputCapture():
            # Caches created before only canonical branches were cached may contain local commits
            main = [commit.hash for commit in mock.commits['main']]
            with open(os.path.join(self.path, '.git', 'identifiers.json'), 'w') as file:
                json.dump(dict(remotes=dict(
                    hashes={'refs/remotes/origin/main': [''] + main + ['a5fe8afe9bf7d07158fcd9e9732ff02a712db2fd']},
                    revisions={'refs/remotes/origin/main': [0] + [None] * len(main) + [None]},
                )), file)

            repo = local.Git(self.path, cached=True)
            self.assertEqual(repo.cache.to_identifier(hash='a5fe8afe9bf7', populate=False), '6@main')

            repo.cache.populate(branch='main')
            self.assertEqual(repo.cache.to_identifier(hash='a5fe8afe9bf7', populate=False), None)
            self.assertEqual(repo.cache.to_hash(identifier='6@main', populate=False), None)
            self.assertEqual(repo.cache.to_identifier(hash='d8bce26fa65c', populate=False), '5@main')

            repo = local.Git(self.path, cached=True)
            self.assertEqual(repo.cache.to_identifier(hash='a5fe8afe9bf7', populate=False), None)
            self.assertEqual(repo.cache.to_hash(identifier='6@main', populate=False), None)

    def test_cache_shared_with_older_version(self):
        with mocks.local.Git(self.path) as mock, OutputCapture():
            main = [commit.hash for commit in mock.commits['main']]

            # Older versions of webkitscmpy key the cache by branch name, and may include local commits
            with open(os.path.join(self.path, '.git', 'identifiers.json'), 'w') as file:
                json.dump(dict(
                    hashes={'main': [''] + main + ['a5fe8afe9bf7d07158fcd9e9732ff02a712db2fd']},
                    revisions={'main': [0] + [None] * len(main) + [None]},
                ), file)

            repo = local.Git(self.path, cached=True)
            self.assertEqual(repo.cache._ordered_commits, {})
            self.assertEqual(repo.cache.to_identifier(hash='a5fe8afe9bf7', populate=False), None)
            self.assertEqual(repo.cache.to_identifier(hash='d8bce26fa65c'), '5@main')

            # Older versions only read top-level 'hashes' and 'revisions', so they see an empty cache instead of our entries
            with open(repo.cache.path) as file:
                content = json.load(file)
            self.assertEqual(sorted(content.keys()), ['remotes'])
            self.assertEqual(content['remotes']['hashes']['refs/remotes/origin/main'], [''] + main)

            # Older versions save only their own keys, leaving us with an empty cache to repopulate
            with open(repo.cache.path, 'w') as file:
                json.dump(dict(
                    hashes={'main': [''] + main},
                    revisions={'main': [0] + [None] * len(main)},
                ), file)
            repo = local.Git(self.path, cached=True)
            self.assertEqual(repo.cache._ordered_commits, {})
            self.assertEqual(repo.cache.to_identifier(hash='d8bce26fa65c'), '5@main')

    def _source_remotes(self, *names):
        project_config = os.path.join(self.path, 'metadata', local.Git.GIT_CONFIG_EXTENSION)
        os.mkdir(os.path.dirname(project_config))
        with open(project_config, 'w') as f:
            for level, name in enumerate(('origin',) + names):
                f.write('[webkitscmpy "remotes.{}"]\n'.format(name))
                f.write('    url = git@github.example.com:WebKit/{}.git\n'.format(name))
                f.write('    security-level = {}\n'.format(level))

    def _new_commit(self, hash='a5fe8afe9bf7d07158fcd9e9732ff02a712db2fd', branch='main'):
        return Commit(
            hash=hash,
            identifier=6 if branch == 'main' else 3,
            branch_point=None if branch == 'main' else 2,
            branch=branch,
            timestamp=int(time.time()),
            author=Contributor('Tim Committer', ['tcommitter@webkit.org']),
            message='Security fix\n',
        )

    def test_cache_default_branch_only_from_default_remote(self):
        with mocks.local.Git(self.path, remotes=dict(security='git@github.example.com:WebKit/security.git')) as mock, OutputCapture():
            self._source_remotes('security')
            mock.remotes['security/main'].append(self._new_commit())

            repo = local.Git(self.path, cached=True)
            self.assertEqual(repo.cache.to_identifier(hash='d8bce26fa65c'), '5@main')
            self.assertEqual(repo.cache.to_identifier(hash='a5fe8afe9bf7'), None)
            self.assertEqual(repo.cache.to_hash(identifier='6@main'), None)
            self.assertNotIn('refs/remotes/security/main', repo.cache._ordered_commits)

            # Caches which tracked the default branch on other remotes discard those copies
            with open(repo.cache.path) as file:
                content = json.load(file)
            content['remotes']['hashes']['refs/remotes/security/main'] = content['remotes']['hashes']['refs/remotes/origin/main'] + ['a5fe8afe9bf7d07158fcd9e9732ff02a712db2fd']
            content['remotes']['revisions']['refs/remotes/security/main'] = content['remotes']['revisions']['refs/remotes/origin/main'] + [None]
            with open(repo.cache.path, 'w') as file:
                json.dump(content, file)

            repo = local.Git(self.path, cached=True)
            self.assertNotIn('refs/remotes/security/main', repo.cache._ordered_commits)
            self.assertEqual(repo.cache.to_identifier(hash='a5fe8afe9bf7', populate=False), None)

    def test_cache_remote_ahead(self):
        with mocks.local.Git(self.path, remotes=dict(security='git@github.example.com:WebKit/security.git')) as mock, OutputCapture():
            self._source_remotes('security')
            mock.remotes['security/branch-a'].append(self._new_commit(branch='branch-a'))

            repo = local.Git(self.path, cached=True, prod_branches=re.compile(r'branch-[ab]'))
            self.assertEqual(repo.cache.to_identifier(hash='a5fe8afe9bf7', branch='branch-a'), '2.3@branch-a')
            self.assertEqual(repo.cache.to_identifier(hash='621652ad', branch='branch-a'), '2.2@branch-a')
            self.assertEqual(repo.cache.to_hash(identifier='2.3@branch-a'), 'a5fe8afe9bf7d07158fcd9e9732ff02a712db2fd')
            self.assertEqual(len(repo.cache._ordered_commits['refs/remotes/origin/branch-a']), 3)
            self.assertEqual(len(repo.cache._ordered_commits['refs/remotes/security/branch-a']), 4)

    def test_cache_remote_behind(self):
        with mocks.local.Git(self.path, remotes=dict(security='git@github.example.com:WebKit/security.git')) as mock, OutputCapture():
            self._source_remotes('security')
            mock.remotes['origin/branch-a'].append(self._new_commit(branch='branch-a'))

            repo = local.Git(self.path, cached=True, prod_branches=re.compile(r'branch-[ab]'))
            with patch.object(subprocess, 'Popen', wraps=subprocess.Popen) as popen:
                self.assertEqual(repo.cache.to_identifier(hash='a5fe8afe9bf7', branch='branch-a'), '2.3@branch-a')
            self.assertEqual(repo.cache.to_hash(identifier='2.3@branch-a'), 'a5fe8afe9bf7d07158fcd9e9732ff02a712db2fd')
            self.assertEqual(repo.cache._ordered_commits['refs/remotes/security/branch-a'], repo.cache._ordered_commits['refs/remotes/origin/branch-a'][:3])

            # The tip of security/branch-a is already on origin/branch-a, so we don't need to walk it
            walked = [call.args[0][3] for call in popen.call_args_list if call.args[0][2:3] == ['log']]
            self.assertIn('refs/remotes/origin/branch-a', walked)
            self.assertNotIn('refs/remotes/security/branch-a', walked)

    def test_cache_branch_name_suffix(self):
        with mocks.local.Git(self.path) as mock, OutputCapture():
            # rapid/branch-a is branched from branch-a, and its name ends with 'branch-a'
            mock.remotes['origin/rapid/branch-a'] = mock.remotes['origin/branch-a'][1:] + [Commit(
                hash='a5fe8afe9bf7d07158fcd9e9732ff02a712db2fd',
                identifier=3, branch_point=2, branch='rapid/branch-a',
                timestamp=int(time.time()),
                author=Contributor('Tim Committer', ['tcommitter@webkit.org']),
                message='Rapid fix\n',
            )]

            repo = local.Git(self.path, cached=True, prod_branches=re.compile(r'(rapid/)?branch-[ab]'))
            repo.cache.populate(branch='rapid/branch-a')
            self.assertEqual(repo.cache.to_identifier(hash='621652ad', branch='rapid/branch-a', populate=False), '2.2@rapid/branch-a')

            # Walking branch-a shouldn't stop at commits we know from rapid/branch-a
            repo.cache.populate(branch='branch-a')
            self.assertEqual(repo.cache._ordered_commits['refs/remotes/origin/branch-a'], repo.cache._ordered_commits['refs/remotes/origin/rapid/branch-a'][:3])
            self.assertEqual(repo.cache.to_hash(identifier='2.2@branch-a', populate=False), '621652add7fc416099bd2063366cc38ff61afe36')
            self.assertEqual(repo.cache.to_identifier(hash='621652ad', branch='branch-a', populate=False), '2.2@branch-a')
            self.assertEqual(repo.cache.to_identifier(hash='a5fe8afe9bf7', branch='rapid/branch-a', populate=False), '2.3@rapid/branch-a')

    def test_cache_remote_diverged(self):
        with mocks.local.Git(self.path, remotes=dict(security='git@github.example.com:WebKit/security.git')) as mock, OutputCapture():
            self._source_remotes('security')
            mock.remotes['security/branch-a'].append(self._new_commit(branch='branch-a'))
            mock.remotes['origin/branch-a'].append(self._new_commit(hash='c0ffee0123456789abcdef0123456789abcdef01', branch='branch-a'))

            repo = local.Git(self.path, cached=True, prod_branches=re.compile(r'branch-[ab]'))
            self.assertEqual(repo.cache.to_identifier(hash='a5fe8afe9bf7', branch='branch-a'), '2.3@branch-a')
            self.assertEqual(repo.cache.to_identifier(hash='c0ffee012345', branch='branch-a'), '2.3@branch-a')
            self.assertEqual(repo.cache.to_hash(identifier='2.3@branch-a'), 'c0ffee0123456789abcdef0123456789abcdef01')

    def test_cache_branch_on_other_remote(self):
        with mocks.local.Git(self.path, remotes=dict(apple='git@github.example.com:WebKit/apple.git')) as mock, OutputCapture():
            self._source_remotes('apple')
            del mock.remotes['origin/branch-a']

            repo = local.Git(self.path, cached=True, prod_branches=re.compile(r'branch-[ab]'))
            self.assertEqual(repo.cache.to_hash(identifier='2.1@branch-a'), 'a30ce8494bf1ac2807a69844f726be4a9843ca55')
            self.assertEqual(repo.cache.to_identifier(hash='a30ce8494bf1'), '2.1@branch-a')
            self.assertIn('refs/remotes/apple/branch-a', repo.cache._ordered_commits)
            self.assertNotIn('refs/remotes/origin/branch-a', repo.cache._ordered_commits)

    def test_cache_branch_intersection_without_history(self):
        with mocks.local.Git(self.path) as mock, OutputCapture():
            repo = local.Git(self.path, cached=True, prod_branches=re.compile(r'branch-[ab]'))
            repo.cache.populate(branch='branch-a')
            self.assertEqual(repo.cache.to_identifier(hash='621652ad', branch='branch-a', populate=False), '2.2@branch-a')

            # Identifiers we've computed no longer match the history we have for this branch
            stale = repo.cache._ordered_commits['refs/remotes/origin/branch-a'][:2]
            repo.cache._ordered_commits['refs/remotes/origin/branch-a'] = list(stale)
            repo.cache._ordered_revisions['refs/remotes/origin/branch-a'] = repo.cache._ordered_revisions['refs/remotes/origin/branch-a'][:2]
            repo.cache._last_populated = {}
            mock.remotes['origin/branch-a'].append(self._new_commit(branch='branch-a'))

            repo.cache.populate(branch='branch-a')
            self.assertEqual(repo.cache._ordered_commits['refs/remotes/origin/branch-a'], stale)
            self.assertEqual(repo.cache.to_identifier(hash='a5fe8afe9bf7', branch='branch-a', populate=False), None)

    def test_cache_fills_on_demand(self):
        with mocks.local.Git(self.path), OutputCapture():
            repo = local.Git(self.path, cached=True, prod_branches=re.compile(r'branch-[ab]'))
            repo.cache.populate(branch='branch-a')
            repo.cache.populate(branch='branch-b')

            def filled(repo):
                return {identifier.split('@')[-1] for identifier in repo.cache._hash_to_identifiers.values()}

            repo = local.Git(self.path, cached=True, prod_branches=re.compile(r'branch-[ab]'))
            self.assertEqual(filled(repo), set())
            self.assertEqual(repo.cache.to_hash(identifier='2.1@branch-a', populate=False), 'a30ce8494bf1ac2807a69844f726be4a9843ca55')
            self.assertEqual(filled(repo), set())

            self.assertEqual(repo.cache.to_identifier(hash='d8bce26fa65c', branch='main', populate=False), '5@main')
            self.assertEqual(filled(repo), {'main'})

            self.assertEqual(repo.cache.to_identifier(hash='a30ce8494bf1', populate=False), '2.1@branch-a')
            self.assertEqual(filled(repo), {'main', 'branch-a'})

            # Production branches don't need identifiers for the entire default branch
            repo = local.Git(self.path, cached=True, prod_branches=re.compile(r'branch-[ab]'))
            self.assertEqual(repo.cache.to_identifier(hash='621652ad', branch='branch-a', populate=False), '2.2@branch-a')
            self.assertEqual(filled(repo), {'branch-a'})
            self.assertEqual(repo.cache.to_identifier(hash='790725a6', branch='branch-b', populate=False), '2.3@branch-b')
            self.assertEqual(filled(repo), {'branch-a', 'branch-b'})

    def test_cache_branch_suffixed_with_default(self):
        with mocks.local.Git(self.path), OutputCapture():
            repo = local.Git(self.path, cached=True, prod_branches=re.compile(r'branch-[ab]'))
            repo.cache.populate(branch='main')
            repo.cache._hash_to_identifiers['3cd32e352410565bb543821fbf856a6d3caad1c4'] = '2.2@integration/conflict/abc_def_main'

            repo.cache.populate(branch='branch-b')
            self.assertEqual(repo.cache.to_identifier(hash='790725a6d79e'), '2.3@branch-b')

    def test_revision_cache(self):
        with mocks.local.Git(self.path, git_svn=True), OutputCapture():
            repo = local.Git(self.path, cached=True)

            self.assertEqual(repo.cache.to_revision(identifier='1@main'), 1)
            self.assertEqual(repo.cache.to_identifier(revision='r9'), '5@main')
            self.assertEqual(repo.cache.to_hash(revision='r9'), 'd8bce26fa65c6fc8f39c17927abb77f69fab82fc')

            self.assertEqual(repo.cache.to_identifier(revision=100), None)
            self.assertEqual(repo.cache.to_revision(hash='badc0dd1f'), None)
            self.assertEqual(repo.cache.to_revision(identifier='6@main'), None)

    def test_cache_on_non_production_branch(self):
        with mocks.local.Git(self.path, git_svn=True), OutputCapture():
            repo = local.Git(self.path, cached=True)
            repo.checkout('eng/squash-branch')
            self.assertEqual(repo.branch, 'eng/squash-branch')

            # A cold cache on a branch we don't cache should still be populated from the default branch
            self.assertEqual(repo.cache.to_identifier(revision='r9'), '5@main')
            self.assertEqual(repo.cache.to_identifier(hash='d8bce26fa65c'), '5@main')
            self.assertEqual(str(repo.commit(revision=9)), '5@main')
            self.assertNotIn('refs/remotes/origin/eng/squash-branch', repo.cache._ordered_commits)

    def test_config(self):
        with mocks.local.Git(self.path, git_svn=True) as m:
            repo = local.Git(self.path)

            self.assertEqual(repo.config()['user.name'], 'Tim Apple')
            self.assertEqual(repo.config()['core.filemode'], 'true')
            self.assertEqual(repo.config()['remote.origin.url'], 'git@example.org:mock/repository')
            self.assertEqual(repo.config()['svn-remote.svn.url'], 'https://svn.example.org/repository/webkit')
            self.assertEqual(repo.config()['svn-remote.svn.fetch'], 'trunk:refs/remotes/origin/main')
            self.assertEqual(repo.config()['webkitscmpy.history'], 'when-user-owned')

    def test_global_config(self):
        with mocks.local.Git(self.path, git_svn=True), OutputCapture():
            self.assertEqual(local.Git.config()['user.name'], 'Tim Apple')
            self.assertEqual(local.Git.config()['sendemail.transferencoding'], 'base64')

    def test_global_config_missing(self):
        self.addCleanup(local.Git.config.clear)
        with wkmocks.Subprocess(
            wkmocks.Subprocess.Route(
                local.Git.executable(), 'config', '-l', '--global',
                completion=wkmocks.ProcessCompletion(returncode=128),
            ),
        ), OutputCapture() as captured, LoggerCapture(logger=log, level=logging.INFO) as logs:
            self.assertEqual(local.Git.config(cached=False), {})
            self.assertEqual(captured.stderr.getvalue(), '')
            self.assertIn('No global git config found', logs.log.getvalue())

    def test_project_config(self):
        with mocks.local.Git(self.path, git_svn=True):
            project_config = os.path.join(self.path, 'metadata', local.Git.GIT_CONFIG_EXTENSION)
            os.mkdir(os.path.dirname(project_config))
            with open(project_config, 'w') as f:
                f.write('[webkitscmpy]\n')
                f.write('    history = never\n')
                f.write('    test = example\n')

            repo = local.Git(self.path)
            self.assertEqual(repo.config()['webkitscmpy.history'], 'never')
            self.assertEqual(repo.config()['webkitscmpy.test'], 'example')

    def test_modified(self):
        with mocks.local.Git(self.path) as mrepo, OutputCapture():
            repo = local.Git(self.path)

            self.assertEqual(repo.modified(), [])

            mrepo.modified['unstaged-added.txt'] = 'added'
            self.assertEqual(repo.modified(), [])

            mrepo.modified['unstaged-modified.txt'] = 'diff'
            self.assertEqual(repo.modified(), ['unstaged-modified.txt'])

            mrepo.staged['staged-added.txt'] = 'added'
            self.assertEqual(repo.modified(), ['staged-added.txt', 'unstaged-modified.txt'])

            mrepo.staged['staged-modified.txt'] = 'diff'
            self.assertEqual(repo.modified(), ['staged-added.txt', 'staged-modified.txt'])

    def test_modified_no_staged(self):
        with mocks.local.Git(self.path) as mrepo, OutputCapture():
            repo = local.Git(self.path)

            self.assertEqual(repo.modified(staged=False), [])

            mrepo.staged['staged-added.txt'] = 'added'
            self.assertEqual(repo.modified(staged=False), [])

            mrepo.modified['added.txt'] = 'added'
            self.assertEqual(repo.modified(staged=False), [])

            mrepo.modified['modified.txt'] = 'diff'
            self.assertEqual(repo.modified(staged=False), ['modified.txt'])

    def test_modified_staged(self):
        with mocks.local.Git(self.path) as mrepo, OutputCapture():
            repo = local.Git(self.path)

            self.assertEqual(repo.modified(staged=True), [])

            mrepo.modified['unstaged-added.txt'] = 'added'
            self.assertEqual(repo.modified(staged=True), [])

            mrepo.staged['added.txt'] = 'added'
            self.assertEqual(repo.modified(staged=True), ['added.txt'])

            mrepo.staged['modified.txt'] = 'diff'
            self.assertEqual(repo.modified(staged=True), ['added.txt', 'modified.txt'])

    def test_modified_raises_when_name_status_fails(self):
        with mocks.local.Git(self.path) as mrepo, OutputCapture():
            repo = local.Git(self.path)
            with wkmocks.Subprocess(wkmocks.Subprocess.Route(
                mrepo.executable, '-c', 'diff.renames=false', 'diff', '--name-status', '--staged', '-z',
                cwd=self.path,
                completion=wkmocks.ProcessCompletion(returncode=128, stderr='fatal: bad object HEAD\n'),
            )):
                with self.assertRaises(subprocess.CalledProcessError) as caught:
                    repo.modified()
            self.assertEqual(caught.exception.returncode, 128)
            self.assertEqual(caught.exception.stderr, 'fatal: bad object HEAD\n')

    def test_modified_raises_when_staged_diff_fails(self):
        with mocks.local.Git(self.path) as mrepo, OutputCapture():
            repo = local.Git(self.path)
            with wkmocks.Subprocess(wkmocks.Subprocess.Route(
                mrepo.executable, '-c', 'diff.renames=false', 'diff', '--name-only', '--staged', '-z',
                cwd=self.path,
                completion=wkmocks.ProcessCompletion(returncode=128, stderr='fatal: index file corrupt\n'),
            )):
                with self.assertRaises(subprocess.CalledProcessError) as caught:
                    repo.modified()
                self.assertEqual(caught.exception.stderr, 'fatal: index file corrupt\n')

                with self.assertRaises(subprocess.CalledProcessError):
                    repo.modified(staged=True)

    def test_modified_raises_when_unstaged_diff_fails(self):
        with mocks.local.Git(self.path) as mrepo, OutputCapture():
            repo = local.Git(self.path)
            with wkmocks.Subprocess(wkmocks.Subprocess.Route(
                mrepo.executable, '-c', 'diff.renames=false', 'diff', '--name-only', '-z',
                cwd=self.path,
                completion=wkmocks.ProcessCompletion(returncode=128, stderr='fatal: index file corrupt\n'),
            )):
                self.assertEqual(repo.modified(staged=True), [])
                with self.assertRaises(subprocess.CalledProcessError) as caught:
                    repo.modified()
                self.assertEqual(caught.exception.stderr, 'fatal: index file corrupt\n')

                with self.assertRaises(subprocess.CalledProcessError):
                    repo.modified(staged=False)

    def test_modified_names_files_as_named(self):
        with mocks.local.Git(self.path) as mrepo, OutputCapture():
            repo = local.Git(self.path)
            mrepo.modified['caf\u00e9.txt'] = 'diff'
            mrepo.modified['new\nline.txt'] = 'diff'
            mrepo.modified['untracked.txt'] = 'added'
            self.assertEqual(repo.modified(staged=False), ['caf\u00e9.txt', 'new\nline.txt'])
            self.assertEqual(repo.modified(), ['caf\u00e9.txt', 'new\nline.txt'])

            mrepo.staged['quote"d.txt'] = 'added'
            self.assertEqual(repo.modified(staged=True), ['quote"d.txt'])
            self.assertEqual(repo.modified(), ['quote"d.txt', 'caf\u00e9.txt', 'new\nline.txt'])

            mrepo.staged['tab\there.txt'] = 'diff'
            self.assertEqual(repo.modified(), ['quote"d.txt', 'tab\there.txt'])

    def test_modified_lists_both_names_of_a_move(self):
        commands = []

        def listing(*args, **kwargs):
            commands.append(args)
            if '--name-status' in args:
                return wkmocks.ProcessCompletion(returncode=0, stdout='D\0moved from.txt\0A\0moved\tto.txt\0')
            return wkmocks.ProcessCompletion(returncode=0, stdout='moved from.txt\0moved\tto.txt\0')

        with mocks.local.Git(self.path) as mrepo, OutputCapture():
            repo = local.Git(self.path)
            mrepo.modified['unstaged.txt'] = 'diff'
            with wkmocks.Subprocess(wkmocks.Subprocess.Route(
                mrepo.executable, '-c', 'diff.renames=false', 'diff', '--name-status', '--staged', '-z',
                cwd=self.path,
                generator=listing,
            ), wkmocks.Subprocess.Route(
                mrepo.executable, '-c', 'diff.renames=false', 'diff', '--name-only', '--staged', '-z',
                cwd=self.path,
                generator=listing,
            )):
                self.assertEqual(repo.modified(), ['moved from.txt', 'moved\tto.txt'])
            self.assertEqual(commands, [
                (mrepo.executable, '-c', 'diff.renames=false', 'diff', '--name-status', '--staged', '-z'),
                (mrepo.executable, '-c', 'diff.renames=false', 'diff', '--name-only', '--staged', '-z'),
            ])

    def test_rebase(self):
        with mocks.local.Git(self.path), OutputCapture():
            repo = local.Git(self.path)
            self.assertEqual(str(repo.commit(branch='branch-a')), '2.2@branch-a')
            self.assertEqual(repo.rebase(target='main', base='main', head='branch-a', recommit=False), 0)
            self.assertEqual(str(repo.commit(branch='branch-a')), '5.2@branch-a')

    def test_diff(self):
        with mocks.local.Git(self.path), OutputCapture():
            repo = local.Git(self.path)
            self.assertEqual(
                ['--- a/ChangeLog', '+++ b/ChangeLog', '@@ -1,0 +1,0 @@', '+Patch Series'],
                list(repo.diff(base='bae5d1e90999d4f916a8a15810ccfa43f37a2fd6'))
            )

    def test_diff_identifier(self):
        with mocks.local.Git(self.path), OutputCapture():
            repo = local.Git(self.path)
            self.assertEqual(
                ['--- a/ChangeLog', '+++ b/ChangeLog', '@@ -1,0 +1,0 @@', '+8th commit'],
                list(repo.diff(base='3@main', head='4@main'))
            )

    def test_diff_with_commit_message(self):
        with mocks.local.Git(self.path), OutputCapture():
            repo = local.Git(self.path)
            self.assertEqual(
                [
                    'From bae5d1e90999d4f916a8a15810ccfa43f37a2fd6',
                    'From: Jonathan Bedard <jbedard@apple.com>',
                    'Date: {} +0000'.format(datetime.fromtimestamp(1601668000 + time.timezone, timezone.utc).strftime('%a %b %d %H:%M:%S %Y')),
                    'Subject: [PATCH] 8th commit',
                    '---',
                    'diff --git a/ChangeLog b/ChangeLog',
                    '--- a/ChangeLog',
                    '+++ b/ChangeLog',
                    '@@ -1,0 +1,0 @@',
                    '+8th commit',
                ],
                list(repo.diff(base='3@main', head='4@main', include_log=True))
            )

    def test_pull(self):
        with mocks.local.Git(self.path) as mocked, OutputCapture():
            mocked.staged['added.txt'] = 'added'
            self.assertEqual(local.Git(self.path).pull(rebase=True), 0)

    def test_pull_no_stash(self):
        with mocks.local.Git(self.path) as mocked, OutputCapture():
            mocked.staged['added.txt'] = 'added'
            self.assertEqual(local.Git(self.path).pull(), 128)

    def test_is_worktree_false_for_normal_repo(self):
        """Test that is_worktree returns False for a normal repository."""
        with mocks.local.Git(self.path), OutputCapture():
            repo = local.Git(self.path)
            self.assertFalse(repo.is_worktree)

    def test_is_worktree_true_for_worktree(self):
        """Test that is_worktree returns True when running in a worktree."""
        with mocks.local.Git(self.path, is_worktree=True), OutputCapture():
            repo = local.Git(self.path)
            self.assertTrue(repo.is_worktree)

    def test_fetch_fails_in_worktree(self):
        """Test that fetch with refspec fails when in a worktree.

        Git refuses to fetch into a branch that is checked out in any worktree
        with: "fatal: refusing to fetch into branch 'refs/heads/main' checked out at <path>"
        """
        with mocks.local.Git(self.path, is_worktree=True), OutputCapture():
            repo = local.Git(self.path)
            # fetch() with a branch runs 'git fetch origin main:main' which fails in worktrees
            result = repo.fetch(branch='main', remote='origin')
            self.assertNotEqual(result, 0)

    def test_fetch_succeeds_in_normal_repo(self):
        with mocks.local.Git(self.path) as mock_git, OutputCapture():
            repo = local.Git(self.path)
            default_branch = mock_git.default_branch

            original_commits = mock_git.commits[default_branch][:]
            mock_git.commits[default_branch] = original_commits[:-1]
            mock_git.head = mock_git.commits[default_branch][-1]

            self.assertNotEqual(mock_git.commits[default_branch], mock_git.remotes['origin/{}'.format(default_branch)])

            result = repo.fetch(branch=default_branch, remote='origin')
            self.assertEqual(result, 0)
            self.assertEqual(mock_git.commits[default_branch], mock_git.remotes['origin/{}'.format(default_branch)])

    def test_fetch_with_prune(self):
        with mocks.local.Git(self.path) as mock_git, OutputCapture():
            repo = local.Git(self.path)
            default_branch = mock_git.default_branch

            original_commits = mock_git.commits[default_branch][:]
            mock_git.commits[default_branch] = original_commits[:-1]
            mock_git.head = mock_git.commits[default_branch][-1]

            result = repo.fetch(branch=default_branch, remote='origin', prune=True)
            self.assertEqual(result, 0)
            self.assertEqual(mock_git.commits[default_branch], mock_git.remotes['origin/{}'.format(default_branch)])

    def test_fetch_default_remote(self):
        with mocks.local.Git(self.path) as mock_git, OutputCapture():
            repo = local.Git(self.path)
            default_branch = mock_git.default_branch

            original_commits = mock_git.commits[default_branch][:]
            mock_git.commits[default_branch] = original_commits[:-1]
            mock_git.head = mock_git.commits[default_branch][-1]

            result = repo.fetch(branch=default_branch)
            self.assertEqual(result, 0)
            self.assertEqual(mock_git.commits[default_branch], mock_git.remotes['origin/{}'.format(default_branch)])

    def test_fetch_nonexistent_remote_branch(self):
        with mocks.local.Git(self.path) as mock_git, OutputCapture():
            repo = local.Git(self.path)
            self.assertIn('main', mock_git.commits)
            self.assertNotIn('origin/nonexistent', mock_git.remotes)
            result = repo.fetch(branch='nonexistent', remote='origin')
            self.assertNotEqual(result, 0)

    def test_fetch_creates_local_branch(self):
        with mocks.local.Git(self.path) as mock_git, OutputCapture():
            repo = local.Git(self.path)
            self.assertIn('origin/branch-a', mock_git.remotes)
            del mock_git.commits['branch-a']
            self.assertNotIn('branch-a', mock_git.commits)
            result = repo.fetch(branch='branch-a', remote='origin')
            self.assertEqual(result, 0)
            self.assertEqual(mock_git.commits['branch-a'], mock_git.remotes['origin/branch-a'])

    def test_pull_rebase_with_branch(self):
        """Test that pull(rebase=True, branch=X) works in a normal repository.

        When not in a worktree, pull() calls fetch() first to update the
        local branch before rebasing.
        """
        with mocks.local.Git(self.path) as mock_git, OutputCapture():
            # Switch to a different branch
            mock_git.head = mock_git.commits['branch-a'][-1]

            repo = local.Git(self.path)
            # Verify this is not a worktree
            self.assertFalse(repo.is_worktree)
            # This should succeed - fetch updates local main, then rebase
            result = repo.pull(rebase=True, branch='main', remote='origin')
            self.assertEqual(result, 0)

    def test_pull_rebase_with_branch_checked_out_in_worktree(self):
        """Test that pull(rebase=True, branch=X) works when running in a worktree.

        When in a worktree, the git fetch origin main:main command is skipped
        to avoid the error: "fatal: refusing to fetch into branch 'refs/heads/main'
        checked out at <path>"
        """
        with mocks.local.Git(self.path, is_worktree=True) as mock_git, OutputCapture():
            # Switch to a different branch
            mock_git.head = mock_git.commits['branch-a'][-1]

            repo = local.Git(self.path)
            # Verify we detect this as a worktree
            self.assertTrue(repo.is_worktree)
            # This should succeed because is_worktree skips the problematic fetch
            result = repo.pull(rebase=True, branch='main', remote='origin')
            self.assertEqual(result, 0)

    def test_pull_fetches_once(self):
        with mocks.local.Git(self.path) as mock_git, OutputCapture():
            mock_git.head = mock_git.commits['branch-a'][-1]
            mock_git.commits['main'] = mock_git.commits['main'][:-1]
            repo = local.Git(self.path)

            with patch('webkitscmpy.local.git.run', wraps=run) as mock_run:
                self.assertEqual(repo.pull(rebase=True, branch='main', remote='origin', prune=False), 0)
            commands = [call[0][0][1:] for call in mock_run.call_args_list]
            self.assertEqual([command for command in commands if command[0] in ('fetch', 'pull')], [
                ['fetch', 'origin', 'main:main', '+refs/heads/main:refs/remotes/origin/main'],
            ])
            self.assertIn(['rebase', '--fork-point', '--autostash', '--ignore-date', 'refs/remotes/origin/main'], commands)

    def test_pull_up_to_date_skips_rebase(self):
        with mocks.local.Git(self.path) as mock_git, OutputCapture():
            repo = local.Git(self.path)
            with wkmocks.Subprocess(wkmocks.Subprocess.Route(
                mock_git.executable, 'rebase',
                cwd=self.path,
                completion=wkmocks.ProcessCompletion(returncode=1),
            )):
                self.assertEqual(repo.pull(rebase=True, branch='main', remote='origin'), 0)

    def test_pull_worktree_fetches_remote_tracking_branch(self):
        with mocks.local.Git(self.path, is_worktree=True) as mock_git, OutputCapture():
            mock_git.head = mock_git.commits['branch-a'][-1]
            repo = local.Git(self.path)

            with patch('webkitscmpy.local.git.run', wraps=run) as mock_run:
                self.assertEqual(repo.pull(rebase=True, branch='main', remote='origin', prune=True), 0)
            commands = [call[0][0][1:] for call in mock_run.call_args_list]
            self.assertEqual([command for command in commands if command[0] in ('fetch', 'pull', 'rebase')], [
                ['fetch', 'origin', '+refs/heads/main:refs/remotes/origin/main', '--prune'],
                ['rebase', '--fork-point', '--autostash', '--ignore-date', 'refs/remotes/origin/main'],
            ])

    def test_pull_signed(self):
        for head, signs in ((('branch-a', -1), True), (('main', -2), False)):
            with mocks.local.Git(self.path, is_worktree=True) as mock_git, OutputCapture():
                mock_git.head = mock_git.commits[head[0]][head[1]]
                repo = local.Git(self.path)

                with patch.object(repo, 'commit_signing_enabled', return_value=True), patch('webkitscmpy.local.git.run', wraps=run) as mock_run:
                    self.assertEqual(repo.pull(rebase=True, branch='main', remote='origin'), 0)
                commands = [call[0][0][1:] for call in mock_run.call_args_list]
                self.assertEqual(['filter-branch', '-f', '--commit-filter', 'git commit-tree -S "$@"', 'HEAD...refs/remotes/origin/main'] in commands, signs)

    def test_source_remotes_default(self):
        with mocks.local.Git(self.path), OutputCapture():
            self.assertEqual(local.Git(self.path).source_remotes(), ['origin'])

    def test_source_remotes_single(self):
        with mocks.local.Git(self.path, remotes={
            'origin': 'git@github.example.com:WebKit/WebKit.git',
            'fork': 'git@github.example.com:Contributor/WebKit.git',
        }), OutputCapture():
            project_config = os.path.join(self.path, 'metadata', local.Git.GIT_CONFIG_EXTENSION)
            os.mkdir(os.path.dirname(project_config))
            with open(project_config, 'w') as f:
                f.write('[webkitscmpy "remotes.origin"]\n')
                f.write('    url = git@github.example.com:WebKit/WebKit.git\n')
                f.write('    security-level = 0\n')
                f.write('[webkitscmpy "remotes.security"]\n')
                f.write('    url = git@github.example.com:WebKit/WebKit-security.git\n')
                f.write('    security-level = 1\n')

            self.assertEqual(local.Git(self.path).source_remotes(), ['origin'])

    def test_source_remotes_multiple(self):
        with mocks.local.Git(self.path, remotes={
            'origin': 'git@github.example.com:WebKit/WebKit.git',
            'fork': 'git@github.example.com:Contributor/WebKit.git',
            'security': 'git@github.example.com:WebKit/WebKit-security.git',
            'security-fork': 'git@github.example.com:Contributor/WebKit-security.git',
        }), OutputCapture():
            project_config = os.path.join(self.path, 'metadata', local.Git.GIT_CONFIG_EXTENSION)
            os.mkdir(os.path.dirname(project_config))
            with open(project_config, 'w') as f:
                f.write('[webkitscmpy "remotes.origin"]\n')
                f.write('    url = git@github.example.com:WebKit/WebKit.git\n')
                f.write('    security-level = 0\n')
                f.write('[webkitscmpy "remotes.security"]\n')
                f.write('    url = git@github.example.com:WebKit/WebKit-security.git\n')
                f.write('    security-level = 1\n')

            self.assertEqual(local.Git(self.path).source_remotes(), ['origin', 'security'])
            self.assertEqual(
                local.Git(self.path).source_remotes(personal=True),
                ['origin', 'security', 'fork', 'security-fork'],
            )

    def test_remote_for_default_branch(self):
        with mocks.local.Git(self.path, remotes=dict(security='git@github.example.com:WebKit/security.git')) as mock, OutputCapture():
            self._source_remotes('security')
            mock.remotes['security/main'].append(self._new_commit())
            mock.remotes['security/branch-a'].append(self._new_commit(branch='branch-a'))

            # Another remote's copy of the default branch only appears ahead because it was fetched more recently
            repo = local.Git(self.path, cached=True)
            self.assertEqual(repo.remote_for('main'), 'origin')
            self.assertEqual(repo.remote_for('branch-a'), 'security')

            # The cache and remote_for must agree on where the default branch comes from
            self.assertEqual(repo.cache._remotes_for('main'), [repo.remote_for('main')])

    def test_files_changed(self):
        with mocks.local.Git(self.path), OutputCapture():
            self.assertEqual(
                local.Git(self.path).files_changed('4@main'),
                ['Source/main.cpp', 'Source/main.h'],
            )

    def test_last_commits_on(self):
        with mocks.local.Git(self.path), OutputCapture():
            git = local.Git(self.path)
            commits = git.last_commits_on('README.md', count=5)

            # Mock environment only produces 3 commits when README.md is requested
            # because the mock filters to commits with odd-numbered identifiers.
            self.assertEqual(len(commits), 3)
            self.assertTrue(all(len(c.hash) == 40 for c in commits))
            self.assertEqual(
                [f'{c.identifier}@{c.branch}' for c in commits],
                [
                    '1@main',
                    '3@main',
                    '5@main',
                ]
            )

    def test_merge_base(self):
        with mocks.local.Git(self.path), OutputCapture():
            self.assertEqual(
                str(local.Git(self.path).merge_base('main', 'branch-b')),
                '2@main',
            )
            self.assertEqual(
                str(local.Git(self.path).merge_base('branch-a', 'branch-b')),
                '2@main',
            )

    def test_is_suitable_branch_for_pull_request(self):
        with mocks.local.Git(self.path, remotes={
            'origin': 'git@github.example.com:WebKit/WebKit.git'
        }):
            repo = local.Git(self.path)
            source_remote = repo.source_remotes()[0]
            self.assertEqual(repo.is_suitable_branch_for_pull_request('eng/12345', source_remote=source_remote), True)
            self.assertEqual(repo.is_suitable_branch_for_pull_request('eng/squash-branch', source_remote=source_remote), True)
            self.assertEqual(repo.is_suitable_branch_for_pull_request('integration/branch', source_remote=source_remote), True)
            self.assertEqual(repo.is_suitable_branch_for_pull_request('not-default-branch', source_remote=source_remote), True)
            self.assertEqual(repo.is_suitable_branch_for_pull_request('main', source_remote=source_remote), False)
            self.assertEqual(repo.is_suitable_branch_for_pull_request('safari-610-branch', source_remote=source_remote), False)
            self.assertEqual(repo.is_suitable_branch_for_pull_request('branch-a', source_remote=source_remote), False)
            self.assertEqual(repo.is_suitable_branch_for_pull_request(None, source_remote=source_remote), False)

    def test_fetch_head_updates_default_remote_fetch_origin(self):
        with mocks.local.Git(self.path) as mock_git, OutputCapture():
            fetched_commit = self._prepare_fetch_head_commit(mock_git)
            repo = local.Git(self.path)
            default_branch = repo.default_branch
            remote_ref = f'origin/{default_branch}'
            fetch_path = os.path.join(repo.common_directory, 'FETCH_HEAD')

            with open(fetch_path, 'w') as fetch_head:
                fetch_head.write(f"{fetched_commit.hash}\tbranch '{default_branch}' of {repo.url()}\n")

            self.assertNotIn(default_branch, repo.branches_for(fetched_commit.hash))
            self.assertNotEqual(mock_git.remotes[remote_ref][-1].hash, fetched_commit.hash)
            self.assertTrue(repo._is_on_default_branch(fetched_commit.hash))
            self.assertEqual(mock_git.remotes[remote_ref][-1].hash, fetched_commit.hash)

    def test_fetch_head_updates_default_remote_fetch_from_url(self):
        with mocks.local.Git(self.path) as mock_git, OutputCapture():
            fetched_commit = self._prepare_fetch_head_commit(mock_git)
            repo = local.Git(self.path)
            default_branch = repo.default_branch
            remote_ref = f'origin/{default_branch}'
            fetch_path = os.path.join(repo.common_directory, 'FETCH_HEAD')

            with open(fetch_path, 'w') as fetch_head:
                fetch_head.write(f"{fetched_commit.hash}\t\t{repo.url()}\n")

            self.assertNotIn(default_branch, repo.branches_for(fetched_commit.hash))
            self.assertNotEqual(mock_git.remotes[remote_ref][-1].hash, fetched_commit.hash)
            self.assertTrue(repo._is_on_default_branch(fetched_commit.hash))
            self.assertEqual(mock_git.remotes[remote_ref][-1].hash, fetched_commit.hash)

    def test_fetch_head_from_other_remote_ignored(self):
        with mocks.local.Git(self.path) as mock_git, OutputCapture():
            fetched_commit = self._prepare_fetch_head_commit(mock_git)
            repo = local.Git(self.path)
            default_branch = repo.default_branch
            remote_ref = f'origin/{default_branch}'
            fetch_path = os.path.join(repo.common_directory, 'FETCH_HEAD')

            with open(fetch_path, 'w') as fetch_head:
                fetch_head.write(f"{fetched_commit.hash}\tbranch '{default_branch}' of https://example.invalid/WebKit.git\n")
                fetch_head.write(f"{fetched_commit.hash}\tnot-for-merge\tbranch '{default_branch}' of {repo.url()}\n")
                fetch_head.write(f"{fetched_commit.hash}\tbranch 'randombranch' of {repo.url()}\n")

            self.assertNotIn(default_branch, repo.branches_for(fetched_commit.hash))
            self.assertNotEqual(mock_git.remotes[remote_ref][-1].hash, fetched_commit.hash)
            self.assertFalse(repo._is_on_default_branch(fetched_commit.hash))
            self.assertNotEqual(mock_git.remotes[remote_ref][-1].hash, fetched_commit.hash)

    def test_fetch_head_in_worktree_uses_git_directory(self):
        """Test that FETCH_HEAD is read from git_directory in a worktree.

        In a worktree, git_directory differs from common_directory.
        FETCH_HEAD is a per-worktree file stored in git_directory.
        """
        with mocks.local.Git(self.path, is_worktree=True) as mock_git, OutputCapture():
            fetched_commit = self._prepare_fetch_head_commit(mock_git)
            repo = local.Git(self.path)
            default_branch = repo.default_branch
            remote_ref = f'origin/{default_branch}'

            # Verify we're in a worktree where git_directory != common_directory
            self.assertTrue(repo.is_worktree)
            self.assertNotEqual(repo.git_directory, repo.common_directory)

            # Write FETCH_HEAD to git_directory (where git pull writes it in a worktree)
            fetch_path = os.path.join(repo.git_directory, 'FETCH_HEAD')
            with open(fetch_path, 'w') as fetch_head:
                fetch_head.write(f"{fetched_commit.hash}\tbranch '{default_branch}' of {repo.url()}\n")

            self.assertNotIn(default_branch, repo.branches_for(fetched_commit.hash))
            self.assertNotEqual(mock_git.remotes[remote_ref][-1].hash, fetched_commit.hash)
            self.assertTrue(repo._is_on_default_branch(fetched_commit.hash))
            self.assertEqual(mock_git.remotes[remote_ref][-1].hash, fetched_commit.hash)

    def test_branches_for(self):
        with OutputCapture(), mocks.local.Git(
            self.path,
            remotes={
                'security': 'git@github.example.com:WebKit/WebKit-security.git',
            },
        ) as mock_git:
            del mock_git.remotes['security/eng/squash-branch']
            mock_git.remotes['security/hidden-branch'] = [mock_git.commits[mock_git.branch][-1]]

            repo = local.Git(self.path)

            all_branches = repo.branches_for()
            self.assertEqual(
                ['branch-a', 'branch-b', 'eng/squash-branch', 'hidden-branch', 'main'],
                all_branches,
            )

            origin_branches = repo.branches_for(remote='origin')
            self.assertEqual(
                ['branch-a', 'branch-b', 'main'],
                origin_branches,
            )

            remote_false_branches = repo.branches_for(remote=False)
            self.assertEqual(
                ['branch-a', 'branch-b', 'eng/squash-branch', 'main'],
                remote_false_branches,
            )

            remote_none_branches = repo.branches_for(remote=None)
            self.assertEqual(
                {
                    None: {'branch-a', 'branch-b', 'eng/squash-branch', 'main'},
                    'origin': {'branch-a', 'branch-b', 'main'},
                    'security': {'branch-a', 'branch-b', 'hidden-branch', 'main'},
                },
                dict(remote_none_branches),
            )

            contains_5_main = repo.branches_for(hash=repo.find('5@main').hash, remote=None)
            self.assertEqual(
                {
                    None: {'eng/squash-branch', 'main'},
                    'origin': {'main'},
                    'security': {'main', 'hidden-branch'},
                },
                dict(contains_5_main),
            )

            contains_1_main = repo.branches_for(hash=repo.find('1@main').hash, remote=None)
            self.assertEqual(
                {
                    None: {'branch-a', 'branch-b', 'eng/squash-branch', 'main'},
                    'origin': {'branch-a', 'branch-b', 'main'},
                    'security': {'branch-a', 'branch-b', 'hidden-branch', 'main'},
                },
                dict(contains_1_main),
            )

    def test_args_from_content_normal_commit(self):
        """Test _args_from_content correctly parses standard commit format."""
        with mocks.local.Git(self.path):
            repo = local.Git(self.path)
            content = '''commit abc123def456
Author:     Jonathan Bedard <jbedard@apple.com>
AuthorDate: 1600000000
Commit:     Jonathan Bedard <jbedard@apple.com>
CommitDate: 1600000001

    Test commit message

    More details here.
'''
            result = repo._args_from_content(content)
            self.assertEqual(result.get('timestamp'), 1600000001)
            self.assertEqual(result.get('author'), Contributor.from_scm_log('Author:     Jonathan Bedard <jbedard@apple.com>'))

    def test_args_from_content_merge_commit(self):
        """Test _args_from_content correctly parses merge commits with Merge: line."""
        with mocks.local.Git(self.path):
            repo = local.Git(self.path)
            content = '''commit abc123def456
Merge: parent1 parent2
Author:     Jonathan Bedard <jbedard@apple.com>
AuthorDate: 1600000000
Commit:     Jonathan Bedard <jbedard@apple.com>
CommitDate: 1600000001

    Merge branch 'feature' into main
'''
            result = repo._args_from_content(content)
            self.assertEqual(result.get('timestamp'), 1600000001)
            self.assertEqual(result.get('author'), Contributor.from_scm_log('Author:     Jonathan Bedard <jbedard@apple.com>'))

    def test_args_from_content_with_svn_revision(self):
        """Test _args_from_content extracts SVN revision from commit message."""
        with mocks.local.Git(self.path):
            repo = local.Git(self.path)
            content = '''commit abc123def456
Author:     Jonathan Bedard <jbedard@apple.com>
AuthorDate: 1600000000
Commit:     Jonathan Bedard <jbedard@apple.com>
CommitDate: 1600000001

    Test commit message
    git-svn-id: https://svn.webkit.org/repository/webkit/trunk@12345 268f45cc-cd09-0410-ab3c-d52691b4dbfc
'''
            result = repo._args_from_content(content)
            self.assertEqual(result.get('timestamp'), 1600000001)
            self.assertEqual(result.get('revision'), 12345)


class TestMockGit(testing.PathTestCase):
    basepath = 'mock/repository'

    def setUp(self):
        super().setUp()
        os.mkdir(os.path.join(self.path, '.git'))

    def test_executable(self):
        with mocks.local.Git(self.path) as mock_git:
            self.assertEqual(mock_git.executable, local.Git.executable())

    def test_executable_stack(self):
        with patch('shutil.which', lambda _: 'everything-command'):
            with mocks.local.Git(self.path) as mock_git:
                self.assertEqual(mock_git.executable, local.Git.executable())
                self.assertEqual('everything-command', shutil.which('echo'))

    def test_executable_stack_2(self):
        with mocks.local.Git(self.path) as mock_git:
            with patch('shutil.which', lambda _: 'everything-command'):
                self.assertEqual(os.path.realpath('everything-command'), local.Git.executable())
                self.assertEqual('everything-command', shutil.which('echo'))

    def test_executable_fallback(self):
        local.Git.executable.clear()
        with patch('shutil.which', lambda *args, **kwargs: None):
            with mocks.local.Git(self.path) as mock_git:
                self.assertEqual(mock_git.executable, os.path.realpath('/usr/bin/git'))
                self.assertEqual(mock_git.executable, local.Git.executable())
                self.assertEqual(local.Git(self.path).branch, 'main')

    def test_which_forwarding_and_reentry(self):
        mock_git = mocks.local.Git(self.path)
        initial_patch_count = len(mock_git.patches)
        with mock_git:
            self.assertEqual(len(mock_git.patches), initial_patch_count)
            self.assertIsNone(shutil.which('echo', mode=os.F_OK, path=''))
        with mock_git:
            self.assertEqual(len(mock_git.patches), initial_patch_count)
            self.assertEqual(mock_git.executable, local.Git.executable())


class TestGitHub(testing.TestCase):
    remote = 'https://github.example.com/WebKit/WebKit'

    def test_detection(self):
        self.assertEqual(remote.GitHub.is_webserver('https://github.example.com/WebKit/webkit'), True)
        self.assertEqual(remote.GitHub.is_webserver('http://github.example.com/WebKit/webkit'), True)
        self.assertEqual(remote.GitHub.is_webserver('https://svn.example.org/repository/webkit'), False)
        self.assertEqual(remote.GitHub.is_webserver('https://bitbucket.example.com/projects/WebKit/repos/webkit'), False)

    def test_branches(self):
        with mocks.remote.GitHub():
            self.assertEqual(
                remote.GitHub(self.remote).branches,
                ['branch-a', 'branch-b', 'eng/squash-branch', 'main'],
            )

    def test_tags(self):
        with mocks.remote.GitHub() as mock:
            mock.tags['tag-1'] = mock.commits['branch-a'][-1]
            mock.tags['tag-2'] = mock.commits['branch-b'][-1]

            self.assertEqual(
                remote.GitHub(self.remote).tags(),
                ['tag-1', 'tag-2'],
            )

    def test_scm_type(self):
        self.assertFalse(remote.GitHub(self.remote).is_svn)
        self.assertTrue(remote.GitHub(self.remote).is_git)

    def test_commit_hash(self):
        with mocks.remote.GitHub():
            self.assertEqual('1@main', str(remote.GitHub(self.remote).commit(hash='9b8311f2')))
            self.assertEqual('2@main', str(remote.GitHub(self.remote).commit(hash='fff83bb2')))
            self.assertEqual('2.1@branch-a', str(remote.GitHub(self.remote).commit(hash='a30ce849')))
            self.assertEqual('3@main', str(remote.GitHub(self.remote).commit(hash='1abe25b4')))
            self.assertEqual('2.2@branch-b', str(remote.GitHub(self.remote).commit(hash='3cd32e35')))
            self.assertEqual('4@main', str(remote.GitHub(self.remote).commit(hash='bae5d1e9')))
            self.assertEqual('2.2@branch-a', str(remote.GitHub(self.remote).commit(hash='621652ad')))
            self.assertEqual('2.3@branch-b', str(remote.GitHub(self.remote).commit(hash='790725a6')))

    def test_commit_revision(self):
        with mocks.remote.GitHub(git_svn=True):
            self.assertEqual(1, remote.GitHub(self.remote).commit(hash='9b8311f2').revision)
            self.assertEqual(2, remote.GitHub(self.remote).commit(hash='fff83bb2').revision)
            self.assertEqual(3, remote.GitHub(self.remote).commit(hash='a30ce849').revision)
            self.assertEqual(4, remote.GitHub(self.remote).commit(hash='1abe25b4').revision)
            self.assertEqual(5, remote.GitHub(self.remote).commit(hash='3cd32e35').revision)
            self.assertEqual(6, remote.GitHub(self.remote).commit(hash='621652ad').revision)
            self.assertEqual(7, remote.GitHub(self.remote).commit(hash='790725a6').revision)
            self.assertEqual(8, remote.GitHub(self.remote).commit(hash='bae5d1e9').revision)

    def test_commit_from_branch(self):
        with mocks.remote.GitHub():
            self.assertEqual('5@main', str(remote.GitHub(self.remote).commit(branch='main')))
            self.assertEqual('2.2@branch-a', str(remote.GitHub(self.remote).commit(branch='branch-a')))
            self.assertEqual('2.3@branch-b', str(remote.GitHub(self.remote).commit(branch='branch-b')))

    def test_identifier(self):
        with mocks.remote.GitHub():
            self.assertEqual(
                '9b8311f25a77ba14923d9d5a6532103f54abefcb',
                remote.GitHub(self.remote).commit(identifier='1@main').hash,
            )
            self.assertEqual(
                'fff83bb2d9171b4d9196e977eb0508fd57e7a08d',
                remote.GitHub(self.remote).commit(identifier='2@main').hash,
            )
            self.assertEqual(
                'a30ce8494bf1ac2807a69844f726be4a9843ca55',
                remote.GitHub(self.remote).commit(identifier='2.1@branch-a').hash,
            )
            self.assertEqual(
                '1abe25b443e985f93b90d830e4a7e3731336af4d',
                remote.GitHub(self.remote).commit(identifier='3@main').hash,
            )
            self.assertEqual(
                '3cd32e352410565bb543821fbf856a6d3caad1c4',
                remote.GitHub(self.remote).commit(identifier='2.2@branch-b').hash,
            )
            self.assertEqual(
                'bae5d1e90999d4f916a8a15810ccfa43f37a2fd6',
                remote.GitHub(self.remote).commit(identifier='4@main').hash,
            )
            self.assertEqual(
                '621652add7fc416099bd2063366cc38ff61afe36',
                remote.GitHub(self.remote).commit(identifier='2.2@branch-a').hash,
            )
            self.assertEqual(
                '790725a6d79e28db2ecdde29548d2262c0bd059d',
                remote.GitHub(self.remote).commit(identifier='2.3@branch-b').hash,
            )

    def test_non_cannonical_identifiers(self):
        with mocks.remote.GitHub():
            self.assertEqual('2@main', str(remote.GitHub(self.remote).commit(identifier='0@branch-a')))
            self.assertEqual('1@main', str(remote.GitHub(self.remote).commit(identifier='-1@branch-a')))

            self.assertEqual('2@main', str(remote.GitHub(self.remote).commit(identifier='0@branch-b')))
            self.assertEqual('1@main', str(remote.GitHub(self.remote).commit(identifier='-1@branch-b')))

    def test_tag(self):
        with mocks.remote.GitHub() as mock:
            mock.tags['tag-1'] = mock.commits['branch-a'][-1]

            self.assertEqual(
                '621652add7fc416099bd2063366cc38ff61afe36',
                remote.GitHub(self.remote).commit(tag='tag-1').hash,
            )

    def test_no_log(self):
        with mocks.remote.GitHub():
            self.assertIsNone(remote.GitHub(self.remote).commit(identifier='4@main', include_log=False).message)

    def test_alternative_default_branch(self):
        with mocks.remote.GitHub():
            self.assertEqual(str(remote.GitHub(self.remote).find('4@trunk')), '4@main')
            self.assertEqual(str(remote.GitHub(self.remote).find('4@master')), '4@main')

    def test_no_identifier(self):
        with mocks.remote.GitHub():
            self.assertIsNone(remote.GitHub(self.remote).find('main', include_identifier=False).identifier)

    def test_order(self):
        with mocks.remote.GitHub():
            self.assertEqual(0, remote.GitHub(self.remote).commit(hash='bae5d1e90999').order)
            self.assertEqual(1, remote.GitHub(self.remote).commit(hash='d8bce26fa65c').order)

    def test_id(self):
        self.assertEqual(remote.GitHub(self.remote).id, 'webkit')

    def test_commits(self):
        with mocks.remote.GitHub():
            git = remote.GitHub(self.remote)
            self.assertEqual(Commit.Encoder().default([
                git.commit(hash='bae5d1e9'),
                git.commit(hash='1abe25b4'),
                git.commit(hash='fff83bb2'),
                git.commit(hash='9b8311f2'),
            ]), Commit.Encoder().default(list(git.commits(begin=dict(hash='9b8311f2'), end=dict(hash='bae5d1e9')))))

    def test_commits_branch(self):
        with mocks.remote.GitHub():
            git = remote.GitHub(self.remote)
            self.assertEqual(Commit.Encoder().default([
                git.commit(hash='621652ad'),
                git.commit(hash='a30ce849'),
                git.commit(hash='fff83bb2'),
                git.commit(hash='9b8311f2'),
            ]), Commit.Encoder().default(list(git.commits(begin=dict(argument='9b8311f2'), end=dict(argument='621652ad')))))

    def test_commits_branch_ref(self):
        with mocks.remote.GitHub():
            git = remote.GitHub(self.remote)
            self.assertEqual(
                ['2.3@branch-b', '2.2@branch-b', '2.1@branch-b'],
                [str(commit) for commit in git.commits(begin=dict(argument='a30ce849'), end=dict(argument='branch-b'))],
            )

    def test_files_changed(self):
        with mocks.remote.GitHub():
            self.assertEqual(
                remote.GitHub(self.remote).files_changed('4@main'),
                ['Source/main.cpp', 'Source/main.h'],
            )

    def test_files_changed_no_argument(self):
        with mocks.remote.GitHub():
            with self.assertRaises(ValueError):
                remote.GitHub(self.remote).files_changed()

    def test_checkout_url(self):
        self.assertEqual(remote.GitHub(self.remote).checkout_url(), 'git@github.example.com:WebKit/WebKit.git')
        self.assertEqual(remote.GitHub(self.remote).checkout_url(http=True), 'https://github.example.com/WebKit/WebKit.git')
        self.assertEqual(remote.GitHub(self.remote).checkout_url(ssh=True), 'git@github.example.com:WebKit/WebKit.git')
        with self.assertRaises(ValueError):
            remote.GitHub(self.remote).checkout_url(http=True, ssh=True)

    def test_diff(self):
        with mocks.remote.GitHub():
            repo = remote.GitHub(self.remote)
            self.assertEqual([
                'diff --git a/ChangeLog b/ChangeLog',
                '--- a/ChangeLog',
                '+++ b/ChangeLog',
                '@@ -1,0 +1,0 @@',
                '+Patch Series',
            ], list(repo.diff(base='bae5d1e90999d4f916a8a15810ccfa43f37a2fd6')))

    def test_diff_with_commit_message(self):
        with mocks.remote.GitHub():
            repo = remote.GitHub(self.remote)
            self.assertEqual([
                'From bae5d1e90999d4f916a8a15810ccfa43f37a2fd6',
                'From: Jonathan Bedard <jbedard@apple.com>',
                'Date: {}'.format(datetime.fromtimestamp(1601642800).strftime('%a %b %d %H:%M:%S %Y')),
                'Subject: [PATCH] 8th commit',
                '---',
                'diff --git a/ChangeLog b/ChangeLog',
                '--- a/ChangeLog',
                '+++ b/ChangeLog',
                '@@ -1,0 +1,0 @@',
                '+8th commit',
            ], list(repo.diff(base='3@main', head='4@main', include_log=True)))

    def test_diff_with_commit_message_multiple(self):
        self.maxDiff = None
        with mocks.remote.GitHub():
            repo = remote.GitHub(self.remote)
            self.assertEqual([
                'From bae5d1e90999d4f916a8a15810ccfa43f37a2fd6',
                'From: Jonathan Bedard <jbedard@apple.com>',
                'Date: {}'.format(datetime.fromtimestamp(1601642800).strftime('%a %b %d %H:%M:%S %Y')),
                'Subject: [PATCH 1/2] 8th commit',
                '---',
                'diff --git a/ChangeLog b/ChangeLog',
                '--- a/ChangeLog',
                '+++ b/ChangeLog',
                '@@ -1,0 +1,0 @@',
                '+8th commit',
                'From 1abe25b443e985f93b90d830e4a7e3731336af4d',
                'From: Jonathan Bedard <jbedard@apple.com>',
                'Date: {}'.format(datetime.fromtimestamp(1601637800).strftime('%a %b %d %H:%M:%S %Y')),
                'Subject: [PATCH 2/2] 4th commit',
                '---',
                'diff --git a/ChangeLog b/ChangeLog',
                '--- a/ChangeLog',
                '+++ b/ChangeLog',
                '@@ -1,0 +1,0 @@',
                '+4th commit',
            ], list(repo.diff(base='2@main', head='4@main', include_log=True)))


class TestBitBucket(testing.TestCase):
    remote = 'https://bitbucket.example.com/projects/WEBKIT/repos/webkit'

    def test_detection(self):
        self.assertEqual(remote.BitBucket.is_webserver('https://bitbucket.example.com/projects/WebKit/repos/webkit'), True)
        self.assertEqual(remote.BitBucket.is_webserver('http://bitbucket.example.com/projects/WebKit/repos/webkit'), True)
        self.assertEqual(remote.BitBucket.is_webserver('https://svn.example.org/repository/webkit'), False)
        self.assertEqual(remote.BitBucket.is_webserver('https://github.example.com/WebKit/webkit'), False)

    def test_branches(self):
        with mocks.remote.BitBucket():
            self.assertEqual(
                remote.BitBucket(self.remote).branches,
                ['branch-a', 'branch-b', 'eng/squash-branch', 'main'],
            )

    def test_tags(self):
        with mocks.remote.BitBucket() as mock:
            mock.tags['tag-1'] = mock.commits['branch-a'][-1]
            mock.tags['tag-2'] = mock.commits['branch-b'][-1]

            self.assertEqual(
                remote.BitBucket(self.remote).tags(),
                ['tag-1', 'tag-2'],
            )

    def test_scm_type(self):
        self.assertFalse(remote.BitBucket(self.remote).is_svn)
        self.assertTrue(remote.BitBucket(self.remote).is_git)

    def test_commit_hash(self):
        with mocks.remote.BitBucket():
            self.assertEqual('1@main', str(remote.BitBucket(self.remote).commit(hash='9b8311f2')))
            self.assertEqual('2@main', str(remote.BitBucket(self.remote).commit(hash='fff83bb2')))
            self.assertEqual('2.1@branch-a', str(remote.BitBucket(self.remote).commit(hash='a30ce849')))
            self.assertEqual('3@main', str(remote.BitBucket(self.remote).commit(hash='1abe25b4')))
            self.assertEqual('2.2@branch-b', str(remote.BitBucket(self.remote).commit(hash='3cd32e35')))
            self.assertEqual('4@main', str(remote.BitBucket(self.remote).commit(hash='bae5d1e9')))
            self.assertEqual('2.2@branch-a', str(remote.BitBucket(self.remote).commit(hash='621652ad')))
            self.assertEqual('2.3@branch-b', str(remote.BitBucket(self.remote).commit(hash='790725a6')))

    def test_commit_revision(self):
        with mocks.remote.BitBucket(git_svn=True):
            self.assertEqual(1, remote.BitBucket(self.remote).commit(hash='9b8311f2').revision)
            self.assertEqual(2, remote.BitBucket(self.remote).commit(hash='fff83bb2').revision)
            self.assertEqual(3, remote.BitBucket(self.remote).commit(hash='a30ce849').revision)
            self.assertEqual(4, remote.BitBucket(self.remote).commit(hash='1abe25b4').revision)
            self.assertEqual(5, remote.BitBucket(self.remote).commit(hash='3cd32e35').revision)
            self.assertEqual(6, remote.BitBucket(self.remote).commit(hash='621652ad').revision)
            self.assertEqual(7, remote.BitBucket(self.remote).commit(hash='790725a6').revision)
            self.assertEqual(8, remote.BitBucket(self.remote).commit(hash='bae5d1e9').revision)

    def test_commit_from_branch(self):
        with mocks.remote.BitBucket():
            self.assertEqual('5@main', str(remote.BitBucket(self.remote).commit(branch='main')))
            self.assertEqual('2.2@branch-a', str(remote.BitBucket(self.remote).commit(branch='branch-a')))
            self.assertEqual('2.3@branch-b', str(remote.BitBucket(self.remote).commit(branch='branch-b')))

    def test_identifier(self):
        with mocks.remote.BitBucket():
            self.assertEqual(
                '9b8311f25a77ba14923d9d5a6532103f54abefcb',
                remote.BitBucket(self.remote).commit(identifier='1@main').hash,
            )
            self.assertEqual(
                'fff83bb2d9171b4d9196e977eb0508fd57e7a08d',
                remote.BitBucket(self.remote).commit(identifier='2@main').hash,
            )
            self.assertEqual(
                'a30ce8494bf1ac2807a69844f726be4a9843ca55',
                remote.BitBucket(self.remote).commit(identifier='2.1@branch-a').hash,
            )
            self.assertEqual(
                '1abe25b443e985f93b90d830e4a7e3731336af4d',
                remote.BitBucket(self.remote).commit(identifier='3@main').hash,
            )
            self.assertEqual(
                '3cd32e352410565bb543821fbf856a6d3caad1c4',
                remote.BitBucket(self.remote).commit(identifier='2.2@branch-b').hash,
            )
            self.assertEqual(
                'bae5d1e90999d4f916a8a15810ccfa43f37a2fd6',
                remote.BitBucket(self.remote).commit(identifier='4@main').hash,
            )
            self.assertEqual(
                '621652add7fc416099bd2063366cc38ff61afe36',
                remote.BitBucket(self.remote).commit(identifier='2.2@branch-a').hash,
            )
            self.assertEqual(
                '790725a6d79e28db2ecdde29548d2262c0bd059d',
                remote.BitBucket(self.remote).commit(identifier='2.3@branch-b').hash,
            )

    def test_non_cannonical_identifiers(self):
        with mocks.remote.BitBucket():
            self.assertEqual('2@main', str(remote.BitBucket(self.remote).commit(identifier='0@branch-a')))
            self.assertEqual('1@main', str(remote.BitBucket(self.remote).commit(identifier='-1@branch-a')))

            self.assertEqual('2@main', str(remote.BitBucket(self.remote).commit(identifier='0@branch-b')))
            self.assertEqual('1@main', str(remote.BitBucket(self.remote).commit(identifier='-1@branch-b')))

    def test_tag(self):
        with mocks.remote.BitBucket() as mock:
            mock.tags['tag-1'] = mock.commits['branch-a'][-1]

            self.assertEqual(
                '621652add7fc416099bd2063366cc38ff61afe36',
                remote.BitBucket(self.remote).commit(tag='tag-1').hash,
            )

    def test_no_log(self):
        with mocks.remote.BitBucket():
            self.assertIsNone(remote.BitBucket(self.remote).commit(identifier='4@main', include_log=False).message)

    def test_alternative_default_branch(self):
        with mocks.remote.BitBucket():
            self.assertEqual(str(remote.BitBucket(self.remote).find('4@trunk')), '4@main')
            self.assertEqual(str(remote.BitBucket(self.remote).find('4@master')), '4@main')

    def test_no_identifier(self):
        with mocks.remote.BitBucket():
            self.assertIsNone(remote.BitBucket(self.remote).find('main', include_identifier=False).identifier)

    def test_order(self):
        with mocks.remote.BitBucket():
            self.assertEqual(0, remote.BitBucket(self.remote).commit(hash='bae5d1e90999').order)
            self.assertEqual(1, remote.BitBucket(self.remote).commit(hash='d8bce26fa65c').order)

    def test_id(self):
        self.assertEqual(remote.BitBucket(self.remote).id, 'webkit')

    def test_files_changed(self):
        with mocks.remote.BitBucket():
            self.assertEqual(
                remote.BitBucket(self.remote).files_changed('4@main'),
                ['Source/main.cpp', 'Source/main.h'],
            )

    def test_files_changed_no_argument(self):
        with mocks.remote.BitBucket():
            with self.assertRaises(ValueError):
                remote.BitBucket(self.remote).files_changed()

    def test_checkout_url(self):
        self.assertEqual(remote.BitBucket(self.remote).checkout_url(), 'git@bitbucket.example.com/WEBKIT/webkit.git')
        self.assertEqual(remote.BitBucket(self.remote).checkout_url(http=True), 'https://bitbucket.example.com/scm/WEBKIT/webkit.git')
        self.assertEqual(remote.BitBucket(self.remote).checkout_url(ssh=True), 'git@bitbucket.example.com/WEBKIT/webkit.git')
        with self.assertRaises(ValueError):
            remote.BitBucket(self.remote).checkout_url(http=True, ssh=True)

    def test_diff(self):
        with mocks.remote.BitBucket():
            repo = remote.BitBucket(self.remote)
            self.assertEqual([
                '--- /dev/null',
                '+++ b/ChangeLog',
                '@@ -1,0 +1,0 @@',
                '+Patch Series',
            ], list(repo.diff(base='bae5d1e90999d4f916a8a15810ccfa43f37a2fd6')))

    def test_diff_with_commit_message(self):
        with mocks.remote.BitBucket():
            repo = remote.BitBucket(self.remote)
            self.assertEqual([
                'From bae5d1e90999d4f916a8a15810ccfa43f37a2fd6',
                'From: Jonathan Bedard <jbedard@apple.com>',
                'Date: {}'.format(datetime.fromtimestamp(1601668000).strftime('%a %b %d %H:%M:%S %Y')),
                'Subject: [PATCH] 8th commit',
                '---',
                '--- /dev/null',
                '+++ b/ChangeLog',
                '@@ -1,0 +1,0 @@',
                '+8th commit',
            ], list(repo.diff(base='3@main', head='4@main', include_log=True)))

    def test_diff_with_commit_message_multiple(self):
        self.maxDiff = None
        with mocks.remote.BitBucket():
            repo = remote.BitBucket(self.remote)
            self.assertEqual([
                'From bae5d1e90999d4f916a8a15810ccfa43f37a2fd6',
                'From: Jonathan Bedard <jbedard@apple.com>',
                'Date: {}'.format(datetime.fromtimestamp(1601668000).strftime('%a %b %d %H:%M:%S %Y')),
                'Subject: [PATCH 1/2] 8th commit',
                '---',
                '--- /dev/null',
                '+++ b/ChangeLog',
                '@@ -1,0 +1,0 @@',
                '+8th commit',
                'From 1abe25b443e985f93b90d830e4a7e3731336af4d',
                'From: Jonathan Bedard <jbedard@apple.com>',
                'Date: {}'.format(datetime.fromtimestamp(1601663000).strftime('%a %b %d %H:%M:%S %Y')),
                'Subject: [PATCH 2/2] 4th commit',
                '---',
                '--- /dev/null',
                '+++ b/ChangeLog',
                '@@ -1,0 +1,0 @@',
                '+4th commit',
            ], list(repo.diff(base='2@main', head='4@main', include_log=True)))
