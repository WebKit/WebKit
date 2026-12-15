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

import json
import unittest
from unittest.mock import patch

from webkitbugspy import Issue, Tracker, User, radar, mocks
from webkitcorepy import mocks as wkmocks, OutputCapture

RELATED_BLANK: dict[str, list[Issue]] = {'related-to': [], 'blocked-by': [], 'blocking': [], 'parent-of': [], 'subtask-of': [], 'cause-of': [], 'caused-by': [], 'duplicate-of': [], 'original-of': [], 'clone-of': [], 'cloned-to': []}

ATTACHMENT_ISSUES = [
    dict(
        id=1,
        title='Issue with attachments',
        timestamp=1639536160,
        modified=1710884407,
        opened=True,
        creator=mocks.USERS['Felix Filer'],
        assignee=mocks.USERS['Tim Contributor'],
        description='An example issue with attachments',
        attachments=[
            dict(fileName='triage-revert.patch', data=b'REVERT PATCH BYTES'),
            dict(fileName='triage-fix.patch', data=b'FIX PATCH BYTES'),
            dict(fileName='build-log.txt', data=b'not a patch'),
            dict(fileName='cve.diff', data=b'DIFF BYTES'),
            dict(fileName='locked.patch', data=b'SECRET', locked=True),
        ],
    ), dict(
        id=2,
        title='Issue without attachments',
        timestamp=1639540010,
        modified=1710884407,
        opened=True,
        creator=mocks.USERS['Felix Filer'],
        assignee=mocks.USERS['Tim Contributor'],
        description='An example issue without attachments',
    ),
]


class TestRadar(unittest.TestCase):
    def test_encoding(self):
        with OutputCapture():
            self.assertEqual(
                radar.Tracker.Encoder().default(radar.Tracker(project='WebKit')),
                dict(hide_title=True, type='radar', projects=['WebKit']),
            )

    def test_decoding(self):
        with OutputCapture():
            decoded = Tracker.from_json(json.dumps(radar.Tracker(), cls=Tracker.Encoder))
            self.assertIsInstance(decoded, radar.Tracker)
            self.assertEqual(decoded.from_string('rdar://1234').id, 1234)

    def test_no_radar(self):
        with mocks.NoRadar():
            tracker = radar.Tracker()
            self.assertIsNone(tracker.library)
            self.assertIsNone(tracker.client)

    def test_appleconnect_interactivity_default(self):
        with mocks.Radar():
            self.assertEqual(radar.Tracker().authentication().interactivity_type, 'gui')

    def test_appleconnect_interactivity_from_environment(self):
        with wkmocks.Environment(RADAR_INTERACTIVITY_TYPE='none'), mocks.Radar():
            self.assertEqual(radar.Tracker().authentication().interactivity_type, 'none')

    def test_users(self):
        with mocks.Radar(users=mocks.USERS):
            tracker = radar.Tracker()
            self.assertEqual(
                User.Encoder().default(tracker.user(username=504)),
                dict(name='Tim Contributor', username=504, emails=['tcontributor@example.com']),
            )
            self.assertEqual(
                User.Encoder().default(tracker.user(email='tcontributor@example.com')),
                dict(name='Tim Contributor', username=504, emails=['tcontributor@example.com']),
            )
            self.assertEqual(
                User.Encoder().default(tracker.user(name='Felix Filer')),
                dict(name='Felix Filer', username=809, emails=['ffiler@example.com']),
            )
            self.assertEqual(
                User.Encoder().default(tracker.user(name='Olivia Outsider', email='ooutsider@example.com')),
                dict(name='Olivia Outsider', emails=['ooutsider@example.com']),
            )

    def test_link(self):
        with mocks.Radar(users=mocks.USERS):
            tracker = radar.Tracker()
            self.assertEqual(tracker.issue(1234).link, 'rdar://1234')
            self.assertEqual(
                tracker.from_string('<rdar://problem/1234>').link,
                'rdar://1234',
            )
            self.assertEqual(
                tracker.from_string('<radar://1234>').link,
                'rdar://1234',
            )
            self.assertEqual(
                tracker.from_string('<radar://problem/1234>').link,
                'rdar://1234',
            )

    def test_title(self):
        with mocks.Radar(issues=mocks.ISSUES):
            tracker = radar.Tracker()
            self.assertEqual(tracker.issue(1).title, 'Example issue 1')
            self.assertEqual(str(tracker.issue(1)), 'rdar://1 Example issue 1')

    def test_timestamp(self):
        with mocks.Radar(issues=mocks.ISSUES):
            self.assertEqual(radar.Tracker().issue(1).timestamp, 1639510960)

    def test_modified(self):
        with mocks.Radar(issues=mocks.ISSUES):
            self.assertEqual(radar.Tracker().issue(1).modified, 1710859207)

    def test_creator(self):
        with mocks.Radar(issues=mocks.ISSUES):
            self.assertEqual(
                User.Encoder().default(radar.Tracker().issue(1).creator),
                dict(name='Felix Filer', username=809, emails=['ffiler@example.com']),
            )

    def test_description(self):
        with mocks.Radar(issues=mocks.ISSUES):
            self.assertEqual(
                radar.Tracker().issue(1).description,
                'An example issue for testing',
            )

    def test_assignee(self):
        with mocks.Radar(issues=mocks.ISSUES):
            self.assertEqual(
                User.Encoder().default(radar.Tracker().issue(1).assignee),
                dict(name='Tim Contributor', username=504, emails=['tcontributor@example.com']),
            )

    def test_comments(self):
        with mocks.Radar(issues=mocks.ISSUES):
            comments = radar.Tracker().issue(1).comments
            self.assertEqual(len(comments), 2)
            self.assertEqual(comments[0].timestamp, 1639511020)
            self.assertEqual(comments[0].content, 'Was able to reproduce on version 1.2.3')
            self.assertEqual(
                User.Encoder().default(comments[0].user),
                dict(name='Felix Filer', username=809, emails=['ffiler@example.com']),
            )

    def test_attachments(self):
        with mocks.Radar(issues=ATTACHMENT_ISSUES):
            attachments = radar.Tracker().issue(1).attachments
            self.assertEqual(
                [attachment.name for attachment in attachments],
                ['triage-revert.patch', 'triage-fix.patch', 'build-log.txt', 'cve.diff', 'locked.patch'],
            )

    def test_patches(self):
        with mocks.Radar(issues=ATTACHMENT_ISSUES):
            self.assertEqual(
                [patch.name for patch in radar.Tracker().issue(1).patches],
                ['triage-revert.patch', 'triage-fix.patch', 'cve.diff', 'locked.patch'],
            )

    def test_patch_contents(self):
        with mocks.Radar(issues=ATTACHMENT_ISSUES):
            patches = {patch.name: patch for patch in radar.Tracker().issue(1).patches}
            self.assertEqual(patches['triage-fix.patch'].contents(), b'FIX PATCH BYTES')
            self.assertEqual(patches['cve.diff'].contents(), b'DIFF BYTES')

    def test_locked_attachment(self):
        with mocks.Radar(issues=ATTACHMENT_ISSUES), OutputCapture() as captured:
            patches = {patch.name: patch for patch in radar.Tracker().issue(1).patches}
            self.assertIsNone(patches['locked.patch'].contents())
        self.assertIn('is locked', captured.stderr.getvalue())

    def test_no_attachments(self):
        with mocks.Radar(issues=ATTACHMENT_ISSUES):
            self.assertEqual(radar.Tracker().issue(2).attachments, [])
            self.assertEqual(radar.Tracker().issue(2).patches, [])

    def test_watchers(self):
        with mocks.Radar(issues=mocks.ISSUES):
            self.assertEqual(
                User.Encoder().default(radar.Tracker().issue(1).watchers), [
                    dict(name='Tim Contributor', username=504, emails=['tcontributor@example.com']),
                    dict(name='Wilma Watcher', username=46, emails=['wwatcher@example.com']),
                ],
            )

    def test_references(self):
        with mocks.Radar(issues=mocks.ISSUES):
            tracker = radar.Tracker()
            self.assertEqual(tracker.issue(1).references, [])
            self.assertEqual(tracker.issue(2).references, [tracker.issue(3)])
            self.assertEqual(tracker.issue(3).references, [tracker.issue(2)])

    def test_reference_parse(self):
        with wkmocks.Environment(RADAR_USERNAME='wwatcher'), mocks.Radar(issues=mocks.ISSUES) as mock:
            tracker = radar.Tracker()
            tracker.issue(1).add_comment('Is this related to <rdar://2> ?')
            self.assertEqual(tracker.issue(1).references, [])

    def test_reference_multiline(self):
        with wkmocks.Environment(RADAR_USERNAME='wwatcher'), mocks.Radar(issues=mocks.ISSUES) as mock:
            tracker = radar.Tracker()
            tracker.issue(1).add_comment('<rdar://2>\nrdar://3')
            self.assertEqual(tracker.issue(1).references, [tracker.issue(2), tracker.issue(3)])

    def test_me(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES):
            self.assertEqual(
                User.Encoder().default(radar.Tracker().me()),
                dict(name='Tim Contributor', username=504, emails=['tcontributor@example.com']),
            )

    def test_add_comment(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES):
            issue = radar.Tracker().issue(1)
            self.assertEqual(len(issue.comments), 2)

            comment = issue.add_comment('Automated comment')
            self.assertEqual(comment.content, 'Automated comment')
            self.assertEqual(
                User.Encoder().default(comment.user),
                User.Encoder().default(radar.Tracker().me()),
            )

            self.assertEqual(len(issue.comments), 3)
            self.assertEqual(len(radar.Tracker().issue(1).comments), 3)

    def test_assign(self):
        with wkmocks.Environment(RADAR_USERNAME='ffiler'), mocks.Radar(issues=mocks.ISSUES):
            issue = radar.Tracker().issue(1)
            self.assertEqual(
                User.Encoder().default(issue.assignee),
                dict(name='Tim Contributor', username=504, emails=['tcontributor@example.com']),
            )
            issue.assign(radar.Tracker().me())
            self.assertEqual(
                User.Encoder().default(issue.assignee),
                dict(name='Felix Filer', username=809, emails=['ffiler@example.com']),
            )

            issue = radar.Tracker().issue(1)
            self.assertEqual(
                User.Encoder().default(issue.assignee),
                dict(name='Felix Filer', username=809, emails=['ffiler@example.com']),
            )

    def test_assign_why(self):
        with wkmocks.Environment(RADAR_USERNAME='ffiler'), mocks.Radar(issues=mocks.ISSUES):
            issue = radar.Tracker().issue(1)
            self.assertEqual(
                User.Encoder().default(issue.assignee),
                dict(name='Tim Contributor', username=504, emails=['tcontributor@example.com']),
            )
            issue.assign(radar.Tracker().me(), why='Let me provide a better reproduction')
            self.assertEqual(
                User.Encoder().default(issue.assignee),
                dict(name='Felix Filer', username=809, emails=['ffiler@example.com']),
            )
            self.assertEqual(issue.comments[-1].content, 'Let me provide a better reproduction')

    def test_set_title(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES):
            issue = radar.Tracker().issue(1)
            self.assertEqual(issue.title, 'Example issue 1')
            self.assertTrue(issue.set_title('Renamed issue 1'))
            self.assertEqual(issue.title, 'Renamed issue 1')
            self.assertEqual(radar.Tracker().issue(1).title, 'Renamed issue 1')

            with self.assertRaises(ValueError):
                issue.set_title('')

    def test_state(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES):
            issue = radar.Tracker().issue(1)
            self.assertTrue(issue.opened)
            self.assertEqual(issue.state, 'Analyze')
            self.assertFalse(issue.open())
            self.assertTrue(issue.close())
            self.assertFalse(issue.opened)
            self.assertEqual(issue.state, 'Verify')

            issue = radar.Tracker().issue(1)
            self.assertFalse(issue.opened)
            self.assertFalse(issue.close())
            self.assertTrue(issue.open())
            self.assertTrue(issue.opened)

    def test_substate(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES):
            issue = radar.Tracker().issue(1)
            self.assertEqual(issue.state, 'Analyze')
            self.assertTrue(issue.set_state(state='Analyze', substate='Fix'))
            self.assertEqual(issue.state, 'Analyze')
            self.assertEqual(issue.substate, 'Fix')

    def test_state_why(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES):
            issue = radar.Tracker().issue(1)
            self.assertTrue(issue.opened)
            self.assertTrue(issue.close(why='Fixed in 1234@main'))
            self.assertFalse(issue.opened)
            self.assertEqual(issue.comments[-1].content, 'Fixed in 1234@main')
            self.assertEqual(issue.state, 'Verify')

            issue = radar.Tracker().issue(1)
            self.assertFalse(issue.opened)
            self.assertTrue(issue.open(why='Need to revert, fix broke the build'))
            self.assertTrue(issue.opened)
            self.assertEqual(issue.comments[-1].content, 'Need to revert, fix broke the build')
            self.assertEqual(issue.state, 'Analyze')
            issue.set_state(state='Verify')
            self.assertEqual(issue.state, 'Verify')

    def test_duplicate(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES):
            tracker = radar.Tracker()
            issue = tracker.issue(1)
            self.assertTrue(issue.opened)
            self.assertTrue(issue.close(original=tracker.issue(2)))
            self.assertFalse(issue.opened)
            self.assertEqual(issue.original, tracker.issue(2))

            self.assertEqual(tracker.issue(1).original, tracker.issue(2))

    def test_projects(self):
        with mocks.Radar(projects=mocks.PROJECTS):
            self.assertDictEqual(
                dict(
                    WebKit=dict(
                        description=None,
                        versions=[],
                        components=dict(
                            Scrolling=dict(
                                versions=['Other', 'Safari 15', 'Safari Technology Preview', 'WebKit Local Build'],
                                description='Bugs related to main thread and off-main thread scrolling',
                            ), SVG=dict(
                                versions=['Other', 'Safari 15', 'Safari Technology Preview', 'WebKit Local Build'],
                                description='For bugs in the SVG implementation.',
                            ), Tables=dict(
                                versions=['Other', 'Safari 15', 'Safari Technology Preview', 'WebKit Local Build'],
                                description='For bugs specific to tables (both the DOM and rendering issues).',
                            ), Text=dict(
                                versions=['Other', 'Safari 15', 'Safari Technology Preview', 'WebKit Local Build'],
                                description='For bugs in text layout and rendering, including international text support.',
                            ),
                        ),
                    ),
                ), radar.Tracker(project='WebKit').projects,
            )

    def test_create(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            created = radar.Tracker(projects=['CFNetwork', 'WebKit']).create(
                'New bug', 'Creating new bug',
                project='WebKit', component='Tables', version='Other',
            )
            self.assertEqual(created.id, 4)
            self.assertEqual(created.title, 'New bug')
            self.assertEqual(created.description, 'Creating new bug')
            self.assertTrue(created.opened)
            self.assertEqual(
                User.Encoder().default(created.creator),
                dict(name='Tim Contributor', username=504, emails=['tcontributor@example.com']),
            )
            self.assertEqual(
                User.Encoder().default(created.assignee),
                dict(name='Tim Contributor', username=504, emails=['tcontributor@example.com']),
            )

            self.assertEqual(created.project, 'WebKit')
            self.assertEqual(created.component, 'Tables')
            self.assertEqual(created.version, 'Other')

    def test_create_prompt(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS), \
            wkmocks.Terminal.input('2', '4', '4'), OutputCapture() as captured:

            created = radar.Tracker(projects=['CFNetwork', 'WebKit']).create('New bug', 'Creating new bug')
            self.assertEqual(created.id, 4)
            self.assertEqual(created.title, 'New bug')
            self.assertEqual(created.description, 'Creating new bug')
            self.assertTrue(created.opened)
            self.assertEqual(
                User.Encoder().default(created.creator),
                dict(name='Tim Contributor', username=504, emails=['tcontributor@example.com']),
            )
            self.assertEqual(
                User.Encoder().default(created.assignee),
                dict(name='Tim Contributor', username=504, emails=['tcontributor@example.com']),
            )

            self.assertEqual(created.project, 'WebKit')
            self.assertEqual(created.component, 'Text')
            self.assertEqual(created.version, 'WebKit Local Build')

        self.assertEqual(
            captured.stdout.getvalue(),
            '''What project should the bug be associated with?:
    1) CFNetwork
    2) WebKit
: 
What component in 'WebKit' should the bug be associated with?:
    1) SVG
    2) Scrolling
    3) Tables
    4) Text
: 
What version of 'WebKit Text' should the bug be associated with?:
    1) Other
    2) Safari 15
    3) Safari Technology Preview
    4) WebKit Local Build
: 
''',
        )

    def test_get_component(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            issue = radar.Tracker(project='WebKit').issue(1)
            self.assertEqual(issue.project, 'WebKit')
            self.assertEqual(issue.component, 'Text')
            self.assertEqual(issue.version, 'Other')

    def test_set_component(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            radar.Tracker(project='WebKit').issue(1).set_component(component='Tables', version='Safari 15')

            issue = radar.Tracker(project='WebKit').issue(1)
            self.assertEqual(issue.project, 'WebKit')
            self.assertEqual(issue.component, 'Tables')
            self.assertEqual(issue.version, 'Safari 15')

    def test_labels(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES):
            issue = radar.Tracker().issue(1)
            self.assertEqual(issue.labels, [])

    def test_redaction(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            self.assertEqual(radar.Tracker(
                project='WebKit',
                redact=None,
            ).issue(1).redacted, False)

            self.assertTrue(bool(radar.Tracker(
                project='WebKit',
                redact={'.*': True},
            ).issue(1).redacted))
            self.assertEqual(radar.Tracker(
                project='WebKit',
                redact={'.*': True},
            ).issue(1).redacted, radar.Tracker.Redaction(True, 'is a Radar'),)

            self.assertEqual(radar.Tracker(
                project='WebKit',
                redact={'project:WebKit': True},
            ).issue(1).redacted, radar.Tracker.Redaction(True, "matches 'project:WebKit'"))

            self.assertEqual(radar.Tracker(
                project='WebKit',
                redact={'component:Text': True},
            ).issue(1).redacted, radar.Tracker.Redaction(True, "matches 'component:Text'"))

            self.assertEqual(radar.Tracker(
                project='WebKit',
                redact={'version:Other': True},
            ).issue(1).redacted, radar.Tracker.Redaction(True, "matches 'version:Other'"))

    def test_redacted_duplicate(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            tracker = radar.Tracker(project='WebKit', redact={'component:Text': True})
            self.assertEqual(tracker.issue(1).redacted, radar.Tracker.Redaction(True, "matches 'component:Text'"))
            self.assertEqual(tracker.issue(2).redacted, False)
            tracker.issue(1).close(original=tracker.issue(2))
            self.assertEqual(tracker.issue(2).redacted, radar.Tracker.Redaction(True, "is related to rdar://1 which matches 'component:Text'"))

    def test_redacted_original(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            tracker = radar.Tracker(project='WebKit', redact={'component:Text': True})
            self.assertEqual(tracker.issue(1).redacted, radar.Tracker.Redaction(True, "matches 'component:Text'"))
            self.assertEqual(tracker.issue(2).redacted, False)
            tracker.issue(2).close(original=tracker.issue(1))
            self.assertEqual(tracker.issue(2).redacted, radar.Tracker.Redaction(True, "is related to rdar://1 which matches 'component:Text'"))

    def test_redaction_exception(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            self.assertEqual(radar.Tracker(
                project='WebKit',
                redact={'.*': True},
                redact_exemption={'component:Text': True},
            ).issue(1).redacted, radar.Tracker.Redaction(
                exemption=True, reason="matches 'component:Text'",
            ))
            self.assertEqual(radar.Tracker(
                project='WebKit',
                redact={'.*': True},
                redact_exemption={'component:Scrolling': True},
            ).issue(1).redacted, radar.Tracker.Redaction(True, 'is a Radar'))

    def test_redacted_exception_duplicate(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            tracker = radar.Tracker(
                project='WebKit',
                redact={'component:Scrolling': True},
                redact_exemption={'version:Safari 15': True},
            )
            self.assertEqual(tracker.issue(1).redacted, False)
            self.assertEqual(tracker.issue(2).redacted, radar.Tracker.Redaction(exemption=True, reason="matches 'version:Safari 15'"))
            tracker.issue(1).close(original=tracker.issue(2))
            self.assertEqual(tracker.issue(1).redacted, False)

    def test_milestone(self):
        with mocks.Radar(issues=mocks.ISSUES):
            tracker = radar.Tracker()
            self.assertEqual(tracker.issue(1).milestone, 'October')

    def test_keywords(self):
        with mocks.Radar(issues=mocks.ISSUES):
            tracker = radar.Tracker()
            self.assertEqual(tracker.issue(1).keywords, ['Keyword A'])

    def test_classification(self):
        with mocks.Radar(issues=mocks.ISSUES):
            tracker = radar.Tracker()
            self.assertEqual(tracker.issue(1).classification, 'Other Bug')

    def test_clone(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            tracker = radar.Tracker()
            original = tracker.issue(1)
            cloned = tracker.clone(original, reason='Cloning for merge-back')

            self.assertEqual(original.title, cloned.title)
            self.assertEqual(original.classification, cloned.classification)
            self.assertEqual(original.project, cloned.project)
            self.assertEqual(original.component, cloned.component)
            self.assertEqual(original.version, cloned.version)
            self.assertEqual(
                cloned.description,
                'Reason for clone:\n'
                'Cloning for merge-back\n\n'
                '<original text - begin>\n\n'
                'An example issue for testing',
            )

    def test_set_component_single_component(self):
        projects = dict(WebKit=dict(
            mocks.PROJECTS['WebKit'],
            components=dict(Tables=mocks.PROJECTS['WebKit']['components']['Tables']),
        ))
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=projects):
            radar.Tracker(project='WebKit').issue(1).set_component(project='WebKit', version='Safari 15')

            issue = radar.Tracker(project='WebKit').issue(1)
            self.assertEqual(issue.component, 'Tables')
            self.assertEqual(issue.version, 'Safari 15')

    def test_clone_no_radar(self):
        with mocks.NoRadar(), OutputCapture() as captured:
            self.assertIsNone(radar.Tracker().clone(None, reason='Cloning for merge-back'))
        self.assertEqual(captured.stderr.getvalue(), 'radarclient inaccessible on this machine\n')

    def test_add_attachment_unsupported(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES):
            with self.assertRaises(NotImplementedError):
                radar.Tracker().issue(1).add_attachment('notes.txt', b'some notes')

    def test_unsuccessful_response_is_raised(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES), OutputCapture() as captured:
            tracker = radar.Tracker()
            exceptions = tracker.radarclient().exceptions
            failure = exceptions.UnsuccessfulResponseException('Server error', code=502, reason='Bad Gateway')
            with patch.object(tracker.client, 'find_radars', side_effect=failure):
                with self.assertRaises(exceptions.UnsuccessfulResponseException) as caught:
                    tracker.search('component = WebKit')
            self.assertIs(caught.exception, failure)
        self.assertEqual(captured.stderr.getvalue(), '')

    def test_unsuccessful_response_is_raised_from_an_issue(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES), OutputCapture():
            tracker = radar.Tracker()
            exceptions = tracker.radarclient().exceptions
            failure = exceptions.UnsuccessfulResponseException('Server error', code=503, reason='Service Unavailable')
            with patch.object(tracker.client, 'radar_for_id', side_effect=failure):
                with self.assertRaises(exceptions.UnsuccessfulResponseException):
                    tracker.populate(tracker.issue(1), 'title')

    def test_access_denied_is_reported(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES), OutputCapture() as captured:
            tracker = radar.Tracker()
            denied = tracker.radarclient().exceptions.RadarAccessDeniedResponseException(
                'Access denied', code=403, reason='Not on the access list',
            )
            with patch.object(tracker.client, 'find_radars', side_effect=denied):
                self.assertIsNone(tracker.search('component = WebKit'))
        self.assertEqual(captured.stderr.getvalue(), '403 Permission Denied\nNot on the access list\n')

    def test_mock_relationships_unknown_type(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES):
            model = radar.Tracker().client.radar_for_id(1)
            with self.assertRaises(ValueError) as context:
                model.relationships(['unknown-type'])
        self.assertEqual(str(context.exception), "Unknown relationship type 'unknown-type'")

    def test_set_keywords(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            tracker = radar.Tracker()
            issue = tracker.issue(1)

            self.assertEqual(issue.keywords, ['Keyword A'])
            issue.set_keywords(['Keyword B'])
            self.assertEqual(issue.keywords, ['Keyword B'])
            self.assertEqual(tracker.issue(1).keywords, ['Keyword B'])

    def test_relate_simple(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            tracker = radar.Tracker()
            issue = tracker.issue(1)
            issue2 = tracker.issue(2)

            self.assertEqual(issue.related, RELATED_BLANK)
            issue.relate(related_to=issue2)
            self.assertEqual(issue.related, {'related-to': [issue2], 'blocked-by': [], 'blocking': [], 'parent-of': [], 'subtask-of': [], 'cause-of': [], 'caused-by': [], 'duplicate-of': [], 'original-of': [], 'clone-of': [], 'cloned-to': []})

    def test_relate(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            tracker = radar.Tracker()
            issue = tracker.issue(1)
            issue2 = tracker.issue(2)
            issue3 = tracker.issue(3)

            self.assertEqual(issue.related, RELATED_BLANK)
            issue.relate(related_to=issue2, parent_of=issue3)
            self.assertEqual(issue.related['related-to'], [issue2])
            self.assertEqual(issue.related['parent-of'], [issue3])

    def test_relate_server(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            tracker = radar.Tracker()
            tracker.issue(1).relate(related_to=tracker.issue(2))
            self.assertEqual(tracker.issue(1).related['related-to'], [tracker.issue(2)])
            self.assertEqual(tracker.issue(2).related['related-to'], [tracker.issue(1)])

    def test_relate_inverse(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            tracker = radar.Tracker()
            tracker.issue(1).relate(blocking=tracker.issue(2))
            self.assertEqual(tracker.issue(1).related['blocking'], [tracker.issue(2)])
            self.assertEqual(tracker.issue(2).related['blocked-by'], [tracker.issue(1)])

            # Removing it removes both ends, as adding it added both
            tracker.issue(2).unrelate(blocked_by=tracker.issue(1))
            self.assertEqual(tracker.issue(2).related['blocked-by'], [])
            self.assertEqual(tracker.issue(1).related['blocking'], [])

            tracker.issue(2).relate(parent_of=tracker.issue(3))
            self.assertEqual(tracker.issue(2).related['parent-of'], [tracker.issue(3)])
            self.assertEqual(tracker.issue(3).related['subtask-of'], [tracker.issue(2)])

    def test_relate_fail_type(self):
        with wkmocks.Environment(RADAR_USERNAME='tcontributor'), mocks.Radar(issues=mocks.ISSUES, projects=mocks.PROJECTS):
            tracker = radar.Tracker()
            issue = tracker.issue(1)
            issue2 = tracker.issue(2)

            self.assertEqual(issue.related, RELATED_BLANK)
            with self.assertRaises(TypeError) as c:
                issue.relate(fake_relation=issue2)
            self.assertEqual('\'fake_relation\' is an invalid relation', str(c.exception))
            self.assertEqual(issue.related, RELATED_BLANK)

    def test_source_changes(self):
        with mocks.Radar(issues=mocks.ISSUES):
            tracker = radar.Tracker()
            self.assertEqual(tracker.issue(1).source_changes, [])
            self.assertIsNotNone(tracker.issue(1).add_source_change('WebKit, merge, a4daad5b9fbd26d557088037f54dc0935a437182'))
            self.assertEqual(tracker.issue(1).source_changes, ['WebKit, merge, a4daad5b9fbd26d557088037f54dc0935a437182'])

            repr = tracker.client.radar_for_id(1, additional_fields=['sourceChanges'])
            self.assertEqual(
                repr.sourceChanges,
                'WebKit, merge, a4daad5b9fbd26d557088037f54dc0935a437182',
            )

    def test_source_changes_advanced(self):
        with mocks.Radar(issues=mocks.ISSUES), OutputCapture():
            tracker = radar.Tracker()
            self.assertEqual(tracker.issue(1).source_changes, [])
            self.assertIsNotNone(tracker.issue(1).add_source_change('Repo1, merged, a4daad5b9fbd26d557088037f54dc0935a437182'))
            self.assertIsNotNone(tracker.issue(1).add_source_change('Repo2, merged, 604395a516c13cff80d4b0400e43a4c322dbb32f'))

            self.assertIsNone(tracker.issue(1).add_source_change('Repo1, merged, a4daad5b9fbd26d557088037f54dc0935a437182'))
            self.assertIsNone(tracker.issue(1).add_source_change('Repo2, merged, 604395a516c1'))

            self.assertEqual(
                tracker.issue(1).source_changes, [
                    'Repo1, merged, a4daad5b9fbd26d557088037f54dc0935a437182',
                    'Repo2, merged, 604395a516c13cff80d4b0400e43a4c322dbb32f',
                ])

    def test_related_links(self):
        with OutputCapture() as captured, mocks.Radar(issues=mocks.ISSUES):
            tracker = radar.Tracker()
            self.assertEqual(tracker.issue(1).references, [])
            self.assertIsNone(tracker.issue(1).add_related_links(['12345']))

        self.assertEqual(
            captured.stderr.getvalue(),
            'Radar does not support the see_also field at this time\n',
        )


class TestRadarParseId(unittest.TestCase):
    """Tests for radar.Tracker.parse_id() — shared parsing of radar URL strings."""

    # --- Single ID formats (returns an ID string) ---

    def test_rdar_short_url(self):
        self.assertEqual(radar.Tracker.parse_id('rdar://123456789'), '123456789')

    def test_rdar_problem_url(self):
        self.assertEqual(radar.Tracker.parse_id('rdar://problem/123456789'), '123456789')

    def test_radar_short_url(self):
        self.assertEqual(radar.Tracker.parse_id('radar://123456789'), '123456789')

    def test_radar_problem_url(self):
        self.assertEqual(radar.Tracker.parse_id('radar://problem/123456789'), '123456789')

    def test_https_rdar_url(self):
        self.assertEqual(radar.Tracker.parse_id('https://rdar.apple.com/123456789'), '123456789')

    def test_rdar_short_url_with_angle_brackets(self):
        self.assertEqual(radar.Tracker.parse_id('<rdar://123456789>'), '123456789')

    def test_rdar_problem_url_with_angle_brackets(self):
        self.assertEqual(radar.Tracker.parse_id('<rdar://problem/123456789>'), '123456789')

    def test_https_rdar_url_with_angle_brackets(self):
        self.assertEqual(radar.Tracker.parse_id('<https://rdar.apple.com/123456789>'), '123456789')

    # --- Multiple IDs (returns a list of ID strings) ---

    def test_rdar_ampersand_two_ids(self):
        result = radar.Tracker.parse_id('rdar://123456789&987654321')
        self.assertEqual(result, ['123456789', '987654321'])

    def test_rdar_ampersand_three_ids(self):
        result = radar.Tracker.parse_id('rdar://123&456&789')
        self.assertEqual(result, ['123', '456', '789'])

    def test_rdar_problem_ampersand_ids(self):
        result = radar.Tracker.parse_id('rdar://problem/123456789&987654321&111111111')
        self.assertEqual(result, ['123456789', '987654321', '111111111'])

    # --- No match (returns None) ---

    def test_bare_integer_returns_none(self):
        self.assertIsNone(radar.Tracker.parse_id('123456789'))

    def test_invalid_string_returns_none(self):
        self.assertIsNone(radar.Tracker.parse_id('not-a-radar'))

    def test_empty_string_returns_none(self):
        self.assertIsNone(radar.Tracker.parse_id(''))

    def test_https_other_url_returns_none(self):
        self.assertIsNone(radar.Tracker.parse_id('https://example.com/123'))


class TestRadarFromString(unittest.TestCase):
    """Regression tests for radar.Tracker.from_string() after parse_id refactor."""

    def test_rdar_short_url(self):
        tracker = radar.Tracker()
        issue = tracker.from_string('rdar://1234')
        self.assertIsNotNone(issue)
        self.assertEqual(issue.id, 1234)

    def test_rdar_problem_url(self):
        tracker = radar.Tracker()
        issue = tracker.from_string('rdar://problem/5678')
        self.assertIsNotNone(issue)
        self.assertEqual(issue.id, 5678)

    def test_radar_short_url(self):
        tracker = radar.Tracker()
        issue = tracker.from_string('radar://9999')
        self.assertIsNotNone(issue)
        self.assertEqual(issue.id, 9999)

    def test_radar_problem_url(self):
        tracker = radar.Tracker()
        issue = tracker.from_string('radar://problem/4444')
        self.assertIsNotNone(issue)
        self.assertEqual(issue.id, 4444)

    def test_https_rdar_url(self):
        tracker = radar.Tracker()
        issue = tracker.from_string('https://rdar.apple.com/7777')
        self.assertIsNotNone(issue)
        self.assertEqual(issue.id, 7777)

    def test_angle_brackets(self):
        tracker = radar.Tracker()
        issue = tracker.from_string('<rdar://3333>')
        self.assertIsNotNone(issue)
        self.assertEqual(issue.id, 3333)

    def test_ampersand_takes_first(self):
        """Multi-ID URLs should take the first ID (existing behavior)."""
        tracker = radar.Tracker()
        issue = tracker.from_string('rdar://111&222')
        self.assertIsNotNone(issue)
        self.assertEqual(issue.id, 111)

    def test_invalid_returns_none(self):
        tracker = radar.Tracker()
        self.assertIsNone(tracker.from_string('not-a-radar'))

    def test_empty_returns_none(self):
        tracker = radar.Tracker()
        self.assertIsNone(tracker.from_string(''))
