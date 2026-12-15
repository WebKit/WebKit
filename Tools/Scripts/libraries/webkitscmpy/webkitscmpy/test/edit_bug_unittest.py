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
import os
from unittest.mock import patch

from webkitbugspy import bugzilla, radar
from webkitbugspy import mocks as bmocks
from webkitcorepy import OutputCapture, testing
from webkitcorepy.mocks import Environment

from webkitscmpy import mocks, program


class TestEditBug(testing.PathTestCase):
    basepath = 'mock/repository'
    BUGZILLA = 'https://bugs.example.com'

    def setUp(self):
        super(TestEditBug, self).setUp()
        os.mkdir(os.path.join(self.path, '.git'))

    def mock_bugzilla(self):
        return bmocks.Bugzilla(
            self.BUGZILLA.split('://')[-1],
            projects=bmocks.PROJECTS, issues=bmocks.ISSUES, users=bmocks.USERS,
            environment=Environment(
                BUGS_EXAMPLE_COM_USERNAME='tcontributor@example.com',
                BUGS_EXAMPLE_COM_PASSWORD='password',
            ),
        )

    def test_change_title_by_id(self):
        with OutputCapture() as captured, mocks.local.Git(self.path), self.mock_bugzilla(), \
                patch('webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)]):
            self.assertEqual(0, program.main(
                args=('edit-bug', '1', '--title', 'Renamed issue 1'),
                path=self.path,
            ))
            self.assertEqual(bugzilla.Tracker(self.BUGZILLA).issue(1).title, 'Renamed issue 1')
        self.assertIn('Changed title of https://bugs.example.com/show_bug.cgi?id=1', captured.stdout.getvalue())

    def test_change_title_by_url(self):
        with OutputCapture(), mocks.local.Git(self.path), self.mock_bugzilla(), \
                patch('webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)]):
            self.assertEqual(0, program.main(
                args=('edit-bug', 'https://bugs.example.com/show_bug.cgi?id=2', '--title', 'Renamed issue 2'),
                path=self.path,
            ))
            self.assertEqual(bugzilla.Tracker(self.BUGZILLA).issue(2).title, 'Renamed issue 2')

    def test_change_radar_title(self):
        with OutputCapture() as captured, mocks.local.Git(self.path), self.mock_bugzilla(), \
                Environment(RADAR_USERNAME='tcontributor'), bmocks.Radar(users=bmocks.USERS, issues=bmocks.ISSUES), \
                patch('webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA), radar.Tracker()]):
            self.assertEqual(0, program.main(
                args=('edit-bug', 'rdar://1', '--title', 'Renamed radar 1'),
                path=self.path,
            ))
            self.assertEqual(radar.Tracker().issue(1).title, 'Renamed radar 1')
        self.assertIn('Changed title of rdar://1', captured.stdout.getvalue())

    def test_empty_title(self):
        with OutputCapture() as captured, mocks.local.Git(self.path), self.mock_bugzilla(), \
                patch('webkitbugspy.Tracker._trackers', [bugzilla.Tracker(self.BUGZILLA)]):
            self.assertEqual(1, program.main(
                args=('edit-bug', '1', '--title', ''),
                path=self.path,
            ))
        self.assertIn('Title cannot be empty', captured.stderr.getvalue())

    def test_no_tracker(self):
        with OutputCapture() as captured, mocks.local.Git(self.path), \
                patch('webkitbugspy.Tracker._trackers', []):
            self.assertEqual(1, program.main(
                args=('edit-bug', '1', '--title', 'Renamed'),
                path=self.path,
            ))
        self.assertIn("Could not find bug '1'", captured.stderr.getvalue())
