# Copyright (C) 2022-2023 Apple Inc. All rights reserved.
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

import os
import time
import sys

from datetime import datetime

from webkitcorepy import OutputCapture, Terminal, testing
from webkitcorepy.mocks import Time as MockTime
from webkitscmpy import local, program, mocks, Commit, CommitClassifier, PickableExceptions


class TestPickable(testing.PathTestCase):
    basepath = 'mock/repository'

    def setUp(self):
        super(TestPickable, self).setUp()
        os.mkdir(os.path.join(self.path, '.git'))
        os.mkdir(os.path.join(self.path, '.svn'))

    def test_none(self):
        with OutputCapture() as captured, mocks.local.Git(), mocks.local.Svn(), MockTime, Terminal.override_atty(sys.stdin, isatty=False):
            self.assertEqual(1, program.main(
                args=('pickable', 'main'),
                path=self.path,
            ))

        self.assertEqual(captured.stderr.getvalue(), "Can only run 'pickable' on a native Git repository\n")

    def test_main_no_into(self):
        with OutputCapture() as captured, mocks.local.Git(self.path), mocks.local.Svn(), MockTime, Terminal.override_atty(sys.stdin, isatty=False):
            self.assertEqual(1, program.main(
                args=('pickable', 'main'),
                path=self.path,
            ))

        self.assertEqual(
            captured.stderr.getvalue(),
            "Cannot merge 'main' into itself\n"
            "Specify branch to merge into with the --into flag\n"
        )

    def test_main(self):
        with OutputCapture() as captured, mocks.local.Git(self.path), mocks.local.Svn(), MockTime, Terminal.override_atty(sys.stdin, isatty=False):
            self.assertEqual(0, program.main(
                args=('pickable', 'main', '--into', 'branch-a'),
                path=self.path,
            ))

        self.assertEqual(
            captured.stdout.getvalue(),
            '5@main | d8bce26fa65c | Patch Series\n'
            '4@main | bae5d1e90999 | 8th commit\n'
            '3@main | 1abe25b443e9 | 4th commit\n',
        )

    def test_scope(self):
        with OutputCapture() as captured, mocks.local.Git(self.path), mocks.local.Svn(), MockTime, Terminal.override_atty(sys.stdin, isatty=False):
            self.assertEqual(0, program.main(
                args=('pickable', 'main', '--into', 'branch-a', '--scope', 'some/path'),
                path=self.path,
            ))

        self.assertEqual(
            captured.stdout.getvalue(),
            '5@main | d8bce26fa65c | Patch Series\n'
            '3@main | 1abe25b443e9 | 4th commit\n',
        )

    def test_main_git_svn(self):
        with OutputCapture() as captured, mocks.local.Git(self.path, git_svn=True), mocks.local.Svn(), MockTime, Terminal.override_atty(sys.stdin, isatty=False):
            self.assertEqual(0, program.main(
                args=('pickable', 'main', '--into', 'branch-a'),
                path=self.path,
            ))

        self.assertEqual(
            captured.stdout.getvalue(),
            '5@main | d8bce26fa65c, r9 | Patch Series\n'
            '4@main | bae5d1e90999, r8 | 8th commit\n'
            '3@main | 1abe25b443e9, r4 | 4th commit\n',
        )

    def test_branch(self):
        with OutputCapture() as captured, mocks.local.Git(self.path) as repo, mocks.local.Svn(), MockTime, Terminal.override_atty(sys.stdin, isatty=False):
            repo.commits['safari-xxx-branch'] = [
                repo.commits['main'][3],
                Commit(
                    hash='6eedcf4492c3b14a97b886c4df59e8698f10539f',
                    author=repo.commits['main'][3].author,
                    timestamp=int(time.time()) - 1000,
                    branch='safari-xxx-branch',
                    message='Versioning.\n',
                    identifier='4.1@safari-xxx-branch',
                ), Commit(
                    hash='efbdb34cc1454d1772838a41e22df23d231567b9',
                    author=repo.commits['main'][3].author,
                    timestamp=int(time.time()) - 100,
                    branch='safari-xxx-branch',
                    message='[WebKit] Some change\n',
                    identifier='4.2@safari-xxx-branch',
                ), Commit(
                    hash='d10204abba135b5b9588936d7eec7cd001d07d0f',
                    author=repo.commits['main'][3].author,
                    timestamp=int(time.time()) - 10,
                    branch='safari-xxx-branch',
                    message='Cherry-pick d8bce26fa65c.\n    Patch Series\n',
                    identifier='4.3@safari-xxx-branch',
                ),
            ]
            self.assertEqual(0, program.main(
                args=('pickable', 'safari-xxx-branch'),
                path=self.path,
                classifier=CommitClassifier([CommitClassifier.CommitClass(
                    name='Versioning',
                    headers=[r"Versioning\.$", r'^Revert "?[Vv]ersioning\.?"?$'],
                    pickable=False,
                )]),
            ))

        self.assertEqual(
            captured.stdout.getvalue(),
            '4.2@safari-xxx-branch | efbdb34cc145 | [WebKit] Some change\n',
        )

    def test_branch_diverged_cherry_pick(self):
        with OutputCapture() as captured, mocks.local.Git(self.path) as repo, mocks.local.Svn(), MockTime, Terminal.override_atty(sys.stdin, isatty=False):
            repo.commits['safari-xxx-branch'] = [
                repo.commits['main'][3],
                Commit(
                    hash='6eedcf4492c3b14a97b886c4df59e8698f10539f',
                    author=repo.commits['main'][3].author,
                    timestamp=int(time.time()) - 1000,
                    branch='safari-xxx-branch',
                    message='Versioning.\n',
                    identifier='4.1@safari-xxx-branch',
                ), Commit(
                    hash='efbdb34cc1454d1772838a41e22df23d231567b9',
                    author=repo.commits['main'][3].author,
                    timestamp=int(time.time()) - 100,
                    branch='safari-xxx-branch',
                    message='[WebKit] Some change\n',
                    identifier='4.2@safari-xxx-branch',
                ), Commit(
                    hash='d10204abba135b5b9588936d7eec7cd001d07d0f',
                    author=repo.commits['main'][3].author,
                    timestamp=int(time.time()) - 10,
                    branch='safari-xxx-branch',
                    message='Cherry-pick 790725a6d79e.\n    7th commit\n',
                    identifier='4.3@safari-xxx-branch',
                ),
            ]
            self.assertEqual(0, program.main(
                args=('pickable', 'safari-xxx-branch'),
                path=self.path,
                classifier=CommitClassifier([CommitClassifier.CommitClass(
                    name='Versioning',
                    headers=[r"Versioning\.$", r'^Revert "?[Vv]ersioning\.?"?$'],
                    pickable=False,
                )]),
            ))

        self.assertEqual(
            captured.stdout.getvalue(),
            '4.3@safari-xxx-branch | d10204abba13 | Cherry-pick 790725a6d79e.\n'
            '4.2@safari-xxx-branch | efbdb34cc145 | [WebKit] Some change\n',
        )

    def test_branch_none(self):
        with OutputCapture() as captured, mocks.local.Git(self.path) as repo, mocks.local.Svn(), MockTime, Terminal.override_atty(sys.stdin, isatty=False):
            repo.commits['safari-xxx-branch'] = [
                repo.commits['main'][3],
                Commit(
                    hash='6eedcf4492c3b14a97b886c4df59e8698f10539f',
                    author=repo.commits['main'][3].author,
                    timestamp=int(time.time()) - 1000,
                    branch='safari-xxx-branch',
                    message='Versioning.\n',
                    identifier='4.1@safari-xxx-branch',
                ),
            ]
            self.assertEqual(1, program.main(
                args=('pickable', 'safari-xxx-branch'),
                path=self.path,
                classifier=CommitClassifier([CommitClassifier.CommitClass(
                    name='Versioning',
                    headers=[r"Versioning\.$", r'^Revert "?[Vv]ersioning\.?"?$'],
                    pickable=False,
                )]),
            ))

        self.assertEqual(captured.stdout.getvalue(), '')
        self.assertEqual(
            captured.stderr.getvalue(),
            "No commits in specified range are 'pickable'\n",
        )

    def test_branch_include_versioning(self):
        with OutputCapture() as captured, mocks.local.Git(self.path) as repo, mocks.local.Svn(), MockTime, Terminal.override_atty(sys.stdin, isatty=False):
            repo.commits['safari-xxx-branch'] = [
                repo.commits['main'][3],
                Commit(
                    hash='6eedcf4492c3b14a97b886c4df59e8698f10539f',
                    author=repo.commits['main'][3].author,
                    timestamp=int(time.time()) - 1000,
                    branch='safari-xxx-branch',
                    message='Versioning.\n',
                    identifier='4.1@safari-xxx-branch',
                ),
            ]
            self.assertEqual(0, program.main(
                args=('pickable', 'safari-xxx-branch', '--exclude', 'Cherry-pick'),
                path=self.path,
                classifier=CommitClassifier([
                    CommitClassifier.CommitClass(
                        name='Versioning',
                        headers=[r"Versioning\.$", r'^Revert "?[Vv]ersioning\.?"?$'],
                        pickable=False,
                    ), CommitClassifier.CommitClass(
                        name='Cherry-pick',
                        headers=[r"^[Cc]herry[- ][Pp]ick"],
                        pickable=True,
                    ),
                ]),
            ))

        self.assertEqual(captured.stdout.getvalue(), '4.1@safari-xxx-branch | 6eedcf4492c3 | Versioning.\n')

    def test_branch_gardening_exclude(self):
        with OutputCapture() as captured, mocks.local.Git(self.path) as repo, mocks.local.Svn(), MockTime, Terminal.override_atty(sys.stdin, isatty=False):
            repo.commits['safari-xxx-branch'] = [
                repo.commits['main'][3],
                Commit(
                    hash='6eedcf4492c3b14a97b886c4df59e8698f10539f',
                    author=repo.commits['main'][3].author,
                    timestamp=int(time.time()) - 1000,
                    branch='safari-xxx-branch',
                    message='[GARDENING] Mark test/abc as failing\n',
                    identifier='4.1@safari-xxx-branch',
                ),
            ]
            self.assertEqual(1, program.main(
                args=('pickable', 'safari-xxx-branch'),
                path=self.path,
                classifier=CommitClassifier([CommitClassifier.CommitClass(
                    name='Gardening',
                    headers=[r"[GARDENING]"],
                    paths=['Source'],
                    pickable=False,
                )]),
            ))

        self.assertEqual(captured.stderr.getvalue(), "No commits in specified range are 'pickable'\n")
        self.assertEqual(captured.stdout.getvalue(), '')

    def test_branch_gardening_include(self):
        with OutputCapture() as captured, mocks.local.Git(self.path) as repo, mocks.local.Svn(), MockTime, Terminal.override_atty(sys.stdin, isatty=False):
            repo.commits['safari-xxx-branch'] = [
                repo.commits['main'][3],
                Commit(
                    hash='6eedcf4492c3b14a97b886c4df59e8698f10539f',
                    author=repo.commits['main'][3].author,
                    timestamp=int(time.time()) - 1000,
                    branch='safari-xxx-branch',
                    message='[GARDENING] Mark test/abc as failing\n',
                    identifier='4.1@safari-xxx-branch',
                ),
            ]
            self.assertEqual(0, program.main(
                args=('pickable', 'safari-xxx-branch'),
                path=self.path,
                classifier=CommitClassifier([CommitClassifier.CommitClass(
                    name='Gardening',
                    headers=[r"[GARDENING]"],
                    paths=['LayoutTests/', 'Tools/TestWebKitAPI'],
                    pickable=False,
                )]),
            ))

        self.assertEqual(
            captured.stdout.getvalue(),
            '4.1@safari-xxx-branch | 6eedcf4492c3 | [GARDENING] Mark test/abc as failing\n',
        )

    def test_double(self):
        with OutputCapture() as captured, mocks.local.Git(self.path) as repo, mocks.local.Svn(), MockTime, Terminal.override_atty(sys.stdin, isatty=False):
            self.assertEqual(0, program.main(
                args=('pickable', 'branch-a', 'branch-b'),
                path=self.path,
            ))

        self.assertEqual(
            captured.stdout.getvalue(),
            '2.2@branch-a | 621652add7fc | 7th commit\n'
            '2.1@branch-a | a30ce8494bf1 | 3rd commit\n'
            '2.3@branch-b | 790725a6d79e | 7th commit\n'
            '2.2@branch-b | 3cd32e352410 | 5th commit\n',
        )

    def run_with_exceptions(self, files, args=('pickable', 'main', '--into', 'branch-a')):
        with OutputCapture() as captured, mocks.local.Git(self.path) as repo, mocks.local.Svn(), MockTime, Terminal.override_atty(sys.stdin, isatty=False):
            for branch, content in files.items():
                repo.files[branch] = {'metadata/{}'.format(PickableExceptions.FILENAME): content}
            result = program.main(args=args, path=self.path)
        return result, captured

    def test_exceptions_excluded(self):
        result, captured = self.run_with_exceptions(dict(main=(
            '4@main:\n'
            '  excluded: Not relevant to branch-a\n'
        )))
        self.assertEqual(0, result)
        self.assertEqual(
            captured.stdout.getvalue(),
            '5@main | d8bce26fa65c | Patch Series\n'
            '3@main | 1abe25b443e9 | 4th commit\n',
        )

    def test_exceptions_excluded_hash(self):
        result, captured = self.run_with_exceptions(dict(main=(
            'bae5d1e9:\n'
            '  excluded: true\n'
            'd8bce26fa65c6fc8f39c17927abb77f69fab82fc:\n'
            '  excluded: true\n'
            '  reason: Optional reason\n'
        )))
        self.assertEqual(0, result)
        self.assertEqual(captured.stdout.getvalue(), '3@main | 1abe25b443e9 | 4th commit\n')

    def test_exceptions_into_branch(self):
        result, captured = self.run_with_exceptions({'branch-a': (
            '4@main:\n'
            '  excluded: Not relevant to branch-a\n'
        )})
        self.assertEqual(0, result)
        self.assertEqual(
            captured.stdout.getvalue(),
            '5@main | d8bce26fa65c | Patch Series\n'
            '3@main | 1abe25b443e9 | 4th commit\n',
        )

    def test_exceptions_both_branches(self):
        result, captured = self.run_with_exceptions({
            'main': (
                '5@main:\n'
                '  excluded: true\n'
            ), 'branch-a': (
                '3@main:\n'
                '  dupe: 2.2@branch-a\n'
            ),
        })
        self.assertEqual(0, result)
        self.assertEqual(captured.stdout.getvalue(), '4@main | bae5d1e90999 | 8th commit\n')

    def write_working_tree(self, content):
        os.mkdir(os.path.join(self.path, 'metadata'))
        with open(os.path.join(self.path, 'metadata', PickableExceptions.FILENAME), 'w') as file:
            file.write(content)

    def test_exceptions_working_tree(self):
        # 'main' is checked out, so the working tree takes precedence over the committed file
        self.write_working_tree('4@main:\n  excluded: true\n')
        result, captured = self.run_with_exceptions(dict(main='5@main:\n  excluded: true\n'))
        self.assertEqual(0, result)
        self.assertEqual(
            captured.stdout.getvalue(),
            '5@main | d8bce26fa65c | Patch Series\n'
            '3@main | 1abe25b443e9 | 4th commit\n',
        )

    def test_exceptions_working_tree_and_other_branch(self):
        self.write_working_tree('4@main:\n  excluded: true\n')
        result, captured = self.run_with_exceptions({'branch-a': '3@main:\n  dupe: 2.2@branch-a\n'})
        self.assertEqual(0, result)
        self.assertEqual(captured.stdout.getvalue(), '5@main | d8bce26fa65c | Patch Series\n')

    def test_exceptions_working_tree_not_checked_out(self):
        # The working tree of a branch which is neither the source nor the target is not considered
        self.write_working_tree('4@main:\n  excluded: true\n')
        with OutputCapture() as captured, mocks.local.Git(self.path) as repo, mocks.local.Svn(), MockTime, Terminal.override_atty(sys.stdin, isatty=False):
            repo.head = repo.commits['branch-b'][-1]
            self.assertEqual(0, program.main(args=('pickable', 'main', '--into', 'branch-a'), path=self.path))
        self.assertEqual(
            captured.stdout.getvalue(),
            '5@main | d8bce26fa65c | Patch Series\n'
            '4@main | bae5d1e90999 | 8th commit\n'
            '3@main | 1abe25b443e9 | 4th commit\n',
        )

    def test_exceptions_working_tree_invalid(self):
        self.write_working_tree('4@main:\n  reason: Missing a declaration\n')
        result, captured = self.run_with_exceptions(dict())
        self.assertEqual(1, result)
        self.assertEqual(
            captured.stderr.getvalue(),
            "Invalid 'metadata/commit-data.yaml': '4@main' must declare either 'excluded' or 'dupe'\n",
        )

    def test_exceptions_implemented(self):
        result, captured = self.run_with_exceptions(dict(main=(
            '3@main:\n'
            '  dupe: 2.2@branch-a\n'
            '  reason: Re-implemented by hand\n'
        )))
        self.assertEqual(0, result)
        self.assertEqual(
            captured.stdout.getvalue(),
            '5@main | d8bce26fa65c | Patch Series\n'
            '4@main | bae5d1e90999 | 8th commit\n',
        )

    def test_exceptions_implemented_other_branch(self):
        result, captured = self.run_with_exceptions(dict(main=(
            '3@main:\n'
            '  dupe: [2.1@branch-b]\n'
        )))
        self.assertEqual(0, result)
        self.assertEqual(
            captured.stdout.getvalue(),
            '5@main | d8bce26fa65c | Patch Series\n'
            '4@main | bae5d1e90999 | 8th commit\n'
            '3@main | 1abe25b443e9 | 4th commit\n',
        )

    def test_exceptions_invalid(self):
        result, captured = self.run_with_exceptions({'branch-a': (
            '3@main:\n'
            '  reason: Missing a declaration\n'
        )})
        self.assertEqual(1, result)
        self.assertEqual(
            captured.stderr.getvalue(),
            "Invalid 'commit-data.yaml' on 'branch-a': '3@main' must declare either 'excluded' or 'dupe'\n",
        )


class TestPickableExceptions(testing.PathTestCase):
    basepath = 'mock/exceptions'

    def test_round_trip(self):
        exceptions = PickableExceptions.from_dict({
            '3@main': dict(dupe='2.2@branch-a', reason='By hand'),
            '4@main': dict(dupe=['2.1@branch-a', '2.2@branch-a']),
            'r1234': dict(excluded=True),
            '5@main': dict(excluded='Only relevant to main'),
            '6@main': dict(excluded=True, reason='Only relevant to main'),
        })
        path = os.path.join(self.path, PickableExceptions.FILENAME)
        with open(path, 'w') as file:
            exceptions.save(file)
        with open(path, 'r') as file:
            loaded = PickableExceptions.load(file)

        self.assertEqual(loaded.to_dict(), {
            '3@main': dict(dupe='2.2@branch-a', reason='By hand'),
            '4@main': dict(dupe=['2.1@branch-a', '2.2@branch-a']),
            'r1234': dict(excluded=True),
            '5@main': dict(excluded='Only relevant to main'),
            '6@main': dict(excluded='Only relevant to main'),
        })

    def test_matching(self):
        commit = Commit(hash='bae5d1e90999d4f916a8a15810ccfa43f37a2fd6', identifier='4@main', revision=8)
        for ref in ('r8', 'bae5d1e', '4@main'):
            self.assertTrue(PickableExceptions.from_dict({ref: dict(excluded=True)}).is_excluded(commit))
        self.assertFalse(PickableExceptions.from_dict({
            '5@main': dict(excluded=True), 'r9': dict(excluded=True),
        }).is_excluded(commit))
        self.assertFalse(PickableExceptions.from_dict({'4@main': dict(dupe='2.2@branch-a')}).is_excluded(commit))
        self.assertTrue(PickableExceptions.from_dict({'4@main': dict(dupe='2.2@branch-a')}).is_implemented(commit, ['2.2@branch-a']))
        self.assertFalse(PickableExceptions.from_dict({'4@main': dict(dupe='2.2@branch-a')}).is_implemented(commit, ['2.1@branch-a']))

    def test_invalid(self):
        with self.assertRaises(ValueError):
            PickableExceptions.from_dict({'4@main': dict(skipped=True)})
        with self.assertRaises(ValueError):
            PickableExceptions.from_dict({'4@main': dict(reason='No declaration')})
        with self.assertRaises(ValueError):
            PickableExceptions.from_dict({'4@main': dict(excluded=True, dupe='2.2@branch-a')})
        with self.assertRaises(TypeError):
            PickableExceptions.from_dict(['4@main'])
