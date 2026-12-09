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
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND
# ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
# ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
# SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
# CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
# OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

import unittest

from webkitpy.common.system.filesystem_mock import MockFileSystem
from webkitpy.layout_tests.models import test_failures
from webkitpy.layout_tests.models.gc_dom_pins import PinAllowlist, PinnedType, group_by_type, parse_pin_line


class ParseTest(unittest.TestCase):
    def test_parse_pin_line(self):
        self.assertEqual(parse_pin_line('GC DOM PIN: MouseEvent 1'), ('MouseEvent', 1))
        self.assertEqual(parse_pin_line('GC DOM PIN: HTMLDivElement 12\n'), ('HTMLDivElement', 12))
        self.assertIsNone(parse_pin_line('ABANDONED DOCUMENT: about:blank'))
        self.assertIsNone(parse_pin_line('GC DOM PIN: MouseEvent'))
        self.assertIsNone(parse_pin_line('GC DOM PIN: Mouse Event 1'))

    def test_group_by_type(self):
        grouped = group_by_type([('MouseEvent', 1), ('StaticRange', 2), ('MouseEvent', 3)])
        self.assertEqual(grouped, {
            'MouseEvent': PinnedType('MouseEvent', objects=2, pins=4),
            'StaticRange': PinnedType('StaticRange', objects=1, pins=2),
        })
        self.assertEqual(str(grouped['MouseEvent']), 'MouseEvent (2 objects, 4 pins)')
        self.assertEqual(str(grouped['StaticRange']), 'StaticRange (1 object, 2 pins)')


class AllowlistTest(unittest.TestCase):
    ALLOWLIST = '''
# comment
*Event            # pending events
ChildListRecord
HTMLDocument max=1  # the frame's document
'''

    def test_classify(self):
        allowlist = PinAllowlist.parse(self.ALLOWLIST)
        allowed, disallowed = allowlist.classify(group_by_type([
            ('MouseEvent', 1), ('ChildListRecord', 1), ('HTMLDocument', 1), ('StaticNodeList', 1), ('GCTestEventTarget', 1),
        ]))
        self.assertEqual([p.type_name for p in allowed], ['ChildListRecord', 'HTMLDocument', 'MouseEvent'])
        self.assertEqual([p.type_name for p in disallowed], ['GCTestEventTarget', 'StaticNodeList'])

    def test_max_objects(self):
        allowlist = PinAllowlist.parse(self.ALLOWLIST)
        allowed, disallowed = allowlist.classify(group_by_type([('HTMLDocument', 1), ('HTMLDocument', 1)]))
        self.assertEqual(allowed, [])
        self.assertEqual(disallowed, [PinnedType('HTMLDocument', objects=2, pins=2)])

    def test_first_match_decides(self):
        allowlist = PinAllowlist.parse('HTMLDocument max=1\n*Document\n')
        allowed, disallowed = allowlist.classify(group_by_type([('HTMLDocument', 1), ('HTMLDocument', 1), ('XMLDocument', 1)]))
        self.assertEqual([p.type_name for p in allowed], ['XMLDocument'])
        self.assertEqual([p.type_name for p in disallowed], ['HTMLDocument'])

    def test_errors(self):
        self.assertRaises(ValueError, PinAllowlist.parse, 'MouseEvent min=3\n')
        self.assertRaises(ValueError, PinAllowlist.parse, 'Mouse-Event\n')

    def test_empty_or_missing_allowlist_allows_nothing(self):
        allowlist = PinAllowlist.load(MockFileSystem(), '/mock-checkout/LayoutTests/gc-dom-allowed-pins.txt')
        allowed, disallowed = allowlist.classify(group_by_type([('MouseEvent', 1)]))
        self.assertEqual((allowed, [p.type_name for p in disallowed]), ([], ['MouseEvent']))

    def test_checked_in_allowlist_parses(self):
        import os
        path = os.path.join(os.path.dirname(__file__), '..', '..', '..', '..', '..', 'LayoutTests', 'gc-dom-allowed-pins.txt')
        if not os.path.exists(path):
            self.skipTest('no LayoutTests checkout')
        with open(path) as f:
            allowlist = PinAllowlist.parse(f.read())
        allowed, disallowed = allowlist.classify(group_by_type([('MouseEvent', 1), ('ChildListRecord', 1), ('StaticNodeList', 1)]))
        self.assertEqual([p.type_name for p in allowed], ['ChildListRecord', 'MouseEvent'])
        self.assertEqual([p.type_name for p in disallowed], ['StaticNodeList'])


class FailureTest(unittest.TestCase):
    def test_message_and_unexpected_pin(self):
        failure = test_failures.FailureDocumentLeak(['file:///a.html'])
        self.assertFalse(failure.is_retained_by_unexpected_pin())
        self.assertEqual(failure.message(), 'test leaked documents file:///a.html')

        failure = test_failures.FailureDocumentLeak(['file:///a.html'], [PinnedType('MouseEvent', 1, 1)], [PinnedType('StaticNodeList', 2, 3)])
        self.assertTrue(failure.is_retained_by_unexpected_pin())
        self.assertEqual(failure.message(), 'test leaked documents file:///a.html; GC DOM pins not in gc-dom-allowed-pins.txt: '
                         'StaticNodeList (2 objects, 3 pins); allowed GC DOM pins: MouseEvent (1 object, 1 pin)')
