# Copyright (C) 2025 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
# 1. Redistributions of source code must retain the above copyright
#    notice, this list of conditions and the following disclaimer.
# 2. Redistributions in binary form must reproduce the above copyright
#    notice, this list of conditions and the following disclaimer in the
#    documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
# EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
# IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
# PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
# CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
# EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
# PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
# PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
# OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

import base64
import tempfile
from pathlib import Path
from unittest import TestCase

from .allow import AllowList, AllowedSPI, AllowedReason, _transform_wildcard_version

Toml = b'''
[[temporary-usage]]
request = "rdar://123456789"
cleanup = "rdar://123456790"
symbols = ["TemporarilyAllowedSymbol"]
swift-decls = [{ name = "UIKit._SomeSPIClass" }]
selectors = [{ name = "_initWithTemporarilyAllowedData:", class = "?" }]
classes = ["NSTemporarilyAllowed"]

[[not-web-essential]]
request = "rdar://234567890"
symbols = ["Permanent1", "Permanent2"]
requires = ["ENABLE_FOO", "!ENABLE_BAR"]
requires-os = ["iOS<26.0", "iOS>=18.2"]
requires-sdk = [ "iOS <= 26.*" ]
'''

A1 = AllowedSPI(reason=AllowedReason.TEMPORARY_USAGE,
                bugs=AllowedSPI.Bugs(request='rdar://123456789',
                                     cleanup='rdar://123456790'),
                symbols=['_TemporarilyAllowedSymbol'],
                selectors=[AllowedSPI.Selector('_initWithTemporarilyAllowedData:', None)],
                classes=['NSTemporarilyAllowed'],
                swift_decls=[AllowedSPI.SwiftDecl(name='UIKit._SomeSPIClass')])
A2 = AllowedSPI(reason=AllowedReason.NOT_WEB_ESSENTIAL,
                bugs=AllowedSPI.Bugs(request='rdar://234567890', cleanup=None),
                symbols=['_Permanent1', '_Permanent2'],
                selectors=[], classes=[], requires=['ENABLE_FOO', '!ENABLE_BAR'],
                requires_os=[AllowedSPI.RequiredVersion('iOS', '<', '26.0'),
                             AllowedSPI.RequiredVersion('iOS', '>=', '18.2')],
                requires_sdk=[AllowedSPI.RequiredVersion('iOS', '<', '27.00')])

# Precomputed no-new-additions-guard value covering the declarations in
# GuardedDoc(). There is intentionally no way to compute these in this library.
GUARD = 'AQ0iKwOule0+irezb6QJ9OHoZg=='


def GuardedDoc():
    return {
        'legacy': [
            {'symbols': ['LegacySymbol'],
             'classes': ['LegacyClass'],
             'selectors': [{'name': 'legacySelector:', 'class': '?'},
                           {'name': 'legacyMethod', 'class': 'LegacyClass'}],
             'swift-decls': [{'name': 'UIKit.LegacyView.effect',
                              'type_kinds': {'LegacyView': 'class'}}],
             'requires': ['ENABLE_FOO']},
            {'symbols': ['OtherLegacySymbol']},
        ],
        'not-web-essential': [
            {'request': 'rdar://1', 'symbols': ['NotLegacySymbol']},
        ],
        'no-new-additions-guard': GUARD,
    }


GuardedToml = f"""
# The guard can be wrapped across lines.
no-new-additions-guard = '''
{GUARD[:12]}
  {GUARD[12:]}
'''

[[legacy]]
symbols = ["LegacySymbol"]
classes = ["LegacyClass"]
selectors = [
    {{ name = "legacySelector:", class = "?" }},
    {{ name = "legacyMethod", class = "LegacyClass" }},
]
swift-decls = [
    {{ name = "UIKit.LegacyView.effect", type_kinds = {{ "LegacyView" = "class" }} }},
]
requires = ["ENABLE_FOO"]

[[legacy]]
symbols = ["OtherLegacySymbol"]
requires-os = ["macOS >= 26.0"]

[[not-web-essential]]
request = "rdar://1"
symbols = ["NotLegacySymbol"]
""".encode()


class TestAllowList(TestCase):
    def setUp(self):
        self.tempfile = tempfile.NamedTemporaryFile(prefix='TestAllowList-')
        self.tempfile.write(Toml)
        self.tempfile.flush()

        self.file = Path(self.tempfile.name)

    def tearDown(self):
        self.tempfile.close()

    def test_parse(self):
        # When parsing the allowlist fixture...
        allowlist = AllowList.from_file(self.file)
        # It should load the two allowances:
        self.assertIn(A1, allowlist.allowed_spi)
        self.assertIn(A2, allowlist.allowed_spi)

    def test_allowed_reasons(self):
        # It supports the permanent exception categories:
        AllowList.from_dict({'legacy': [{'request': 'rdar://1',
                                         'classes': ['Foo']}]})
        AllowList.from_dict({'not-web-essential': [{'request': 'rdar://2',
                                                    'classes': ['Foo']}]})
        AllowList.from_dict({'equivalent-api': [{'request': 'rdar://3',
                                                 'classes': ['Foo']}]})

        # It supports temporary exceptions from bugzilla URLs:
        AllowList.from_dict({'temporary-usage': [
            {'request': 'https://bugs.webkit.org/show_bug.cgi?id=12345',
             'cleanup': 'https://bugs.webkit.org/show_bug.cgi?id=12345',
             'classes': ['Foo']}
        ]})
        AllowList.from_dict({'temporary-usage': [
            {'request': 'https://webkit.org/b/12345',
             'cleanup': 'https://webkit.org/b/12346',
             'classes': ['Foo']}
        ]})

        # It rejects made up category names:
        with self.assertRaisesRegex(ValueError, 'category-that-doesnt-exist'):
            AllowList.from_dict({'category-that-doesnt-exist': [{'classes':
                                                                 ['Foo']}]})

    def test_no_repetition(self):
        with self.assertRaisesRegex(ValueError, 'already mentioned in '
                                    'allowlist at "rdar://1"'):
            AllowList.from_dict({'temporary-usage': [
                {'request': 'rdar://1', 'cleanup': 'rdar://2',
                 'classes': ['Foo']},
                {'request': 'rdar://3', 'cleanup': 'rdar://4',
                 'classes': ['Foo']}
            ]})

    def test_repetition_allowed_with_requires(self):
        AllowList.from_dict({'temporary-usage': [
            {'request': 'rdar://1', 'cleanup': 'rdar://2',
             'classes': ['Foo'], 'requires': ['A']},
            {'request': 'rdar://3', 'cleanup': 'rdar://4',
             'classes': ['Foo'], 'requires': ['B']}
        ]})

    def test_repeated_requirements(self):
        AllowList.from_dict({'temporary-usage': [
            {'request': 'rdar://1', 'cleanup': 'rdar://2',
             'classes': ['Foo'], 'requires': ['A', 'B']},
            {'request': 'rdar://3', 'cleanup': 'rdar://4',
             'classes': ['Bar'], 'requires': ['A', 'B']}
        ]})
        with self.assertRaisesRegex(ValueError, 'already mentioned in '
                                    'allowlist at "rdar://1"'):
            AllowList.from_dict({'temporary-usage': [
                {'request': 'rdar://1',
                 'cleanup': 'rdar://2',
                 'classes': ['Foo'],
                 'requires': ['A', 'B', 'A']}
            ]})

    def test_no_string(self):
        with self.assertRaisesRegex(ValueError, '"Foo" in allowlist is a '
                                    'string, expected a list'):
            AllowList.from_dict({'temporary-usage': [
                {'request': 'rdar://1', 'cleanup': 'rdar://2',
                 'classes': 'Foo'},
            ]})

    def test_invalid_version_requirements(self):
        with self.assertRaisesRegex(ValueError, 'unmatched requirement'):
            AllowList.from_dict({'temporary-usage': [
                {'request': 'rdar://1', 'cleanup': 'rdar://2',
                 'classes': ['Foo'], 'requires-os': ['15.0 < macOS']}
            ]})
        with self.assertRaisesRegex(ValueError, 'unmatched requirement'):
            AllowList.from_dict({'temporary-usage': [
                {'request': 'rdar://1', 'cleanup': 'rdar://2',
                 'classes': ['Foo'], 'requires-os': ['macOS=15.0']}
            ]})

    def test_required_fields(self):
        with self.assertRaisesRegex(ValueError, 'must have a "cleanup" bug'):
            AllowList.from_dict({'temporary-usage': [
                {'request': 'rdar://1', 'classes': ['Foo']}
            ]})

        # FIXME: Disabled while allowlist entries are cleaned up,
        # cf. rdar://170360205
        # with self.assertRaisesRegex(ValueError, 'must have a "requires-sdk" '
        #                             'clause'):
        #     AllowList.from_dict({'staging': [
        #         {'classes': ['Foo']}
        #     ]})

    def test_wildcard_version(self):
        self.assertEqual(_transform_wildcard_version('<=', '26.*'), ('<', '27.00'))
        self.assertEqual(_transform_wildcard_version('<=', '26.3*'), ('<', '26.40'))
        self.assertEqual(_transform_wildcard_version('<=', '26.9*'), ('<', '27.00'))
        self.assertEqual(_transform_wildcard_version('<=', '26.0*'), ('<', '26.10'))
        # Kind of nonsensical, but syntactically valid.
        self.assertEqual(_transform_wildcard_version('<=', '26.30*'), ('<', '26.31'))
        self.assertEqual(_transform_wildcard_version('<=', '*'), ('<', '99.99'))
        with self.assertRaises(ValueError):
            _transform_wildcard_version('<', '26.*')
            _transform_wildcard_version('==', '26.*')
            _transform_wildcard_version('!=', '26.*')


class TestNoNewAdditionsGuard(TestCase):
    def test_parse_guarded_file(self):
        with tempfile.NamedTemporaryFile(prefix='TestNoNewAdditionsGuard-') as f:
            f.write(GuardedToml)
            f.flush()
            allowlist = AllowList.from_file(Path(f.name))
        self.assertEqual([e.reason for e in allowlist.allowed_spi],
                         [AllowedReason.LEGACY, AllowedReason.LEGACY,
                          AllowedReason.NOT_WEB_ESSENTIAL])

    def test_guard_is_optional(self):
        doc = GuardedDoc()
        del doc['no-new-additions-guard']
        doc['legacy'].append({'symbols': ['NewSymbol']})
        AllowList.from_dict(doc)

    def test_removal_allowed(self):
        doc = GuardedDoc()
        del doc['legacy'][0]['selectors'][1]
        del doc['legacy'][0]['swift-decls']
        del doc['not-web-essential']
        AllowList.from_dict(doc)

        doc = GuardedDoc()
        del doc['legacy']
        del doc['not-web-essential']
        AllowList.from_dict(doc)

    def test_conditions_not_guarded(self):
        doc = GuardedDoc()
        doc['legacy'][0]['requires'] = ['ENABLE_BAR']
        doc['legacy'][1]['requires-sdk'] = ['iOS <= 26.*']
        AllowList.from_dict(doc)

    def test_selector_narrowing_allowed(self):
        # Narrowing a selector from any class ("?") to a specific one is
        # sometimes needed to resolve an ambiguity, so it isn't an addition.
        doc = GuardedDoc()
        doc['legacy'][0]['selectors'][0]['class'] = 'LegacyClass'
        AllowList.from_dict(doc)

    def test_selector_widening_rejected(self):
        for new_class, label in (
            # From a specific class to any class.
            ('?', 'selector "legacyMethod" (class "?")'),
            # From one specific class to another.
            ('OtherClass', 'selector "legacyMethod" (class "OtherClass")'),
        ):
            with self.subTest(new_class):
                doc = GuardedDoc()
                doc['legacy'][0]['selectors'][1]['class'] = new_class
                with self.assertRaises(ValueError) as cm:
                    AllowList.from_dict(doc)
                self.assertIn(label, str(cm.exception))

    def test_rejects_additions(self):
        for reason, addition, label in (
            ('legacy', {'symbols': ['NewSymbol']}, 'symbol "NewSymbol"'),
            ('legacy', {'classes': ['NewClass']}, 'class "NewClass"'),
            ('legacy', {'selectors': [{'name': 'newSelector:', 'class': '?'}]},
             'selector "newSelector:" (class "?")'),
            ('legacy', {'swift-decls': [{'name': 'UIKit.NewView'}]},
             'swift-decl "UIKit.NewView"'),
            # Same as a guarded declaration, but in an extension.
            ('legacy', {'swift-decls': [{'name': 'UIKit.LegacyView.effect',
                                         'type_kinds': {'LegacyView': 'class'},
                                         'extension': 'UIKit',
                                         'extension_base_depth': 1}]},
             'swift-decl "UIKit.LegacyView.effect" (extension "UIKit")'),
            # The guard covers every entry, not just legacy ones.
            ('staging', {'symbols': ['NewSymbol']}, 'symbol "NewSymbol"'),
            ('not-web-essential', {'request': 'rdar://2',
                                   'classes': ['NewClass']},
             'class "NewClass"'),
        ):
            with self.subTest(f'{reason}: {label}'):
                doc = GuardedDoc()
                doc.setdefault(reason, []).append(addition)
                with self.assertRaises(ValueError) as cm:
                    AllowList.from_dict(doc)
                self.assertIn('not in the guard', str(cm.exception))
                self.assertIn(label, str(cm.exception))

    def test_reports_all_additions(self):
        doc = GuardedDoc()
        doc['legacy'][0]['symbols'].append('NewSymbol1')
        doc['not-web-essential'][0]['classes'] = ['NewClass1']
        with self.assertRaises(ValueError) as cm:
            AllowList.from_dict(doc)
        self.assertIn('symbol "NewSymbol1"', str(cm.exception))
        self.assertIn('class "NewClass1"', str(cm.exception))
        self.assertNotIn('LegacySymbol', str(cm.exception))

    def test_file_errors_name_the_file(self):
        with tempfile.NamedTemporaryFile(prefix='TestNoNewAdditionsGuard-') as f:
            f.write(GuardedToml.replace(b'"OtherLegacySymbol"',
                                        b'"OtherLegacySymbol", "NewSymbol"'))
            f.flush()
            with self.assertRaises(ValueError) as cm:
                AllowList.from_file(Path(f.name))
        self.assertIn(f'{f.name}: error:', str(cm.exception))
        self.assertIn('symbol "NewSymbol"', str(cm.exception))

    def test_malformed_guard(self):
        bits = bytes(8)
        for guard, message in (
            (1234, 'must be a string'),
            ('not base64!', 'not valid base64'),
            (base64.b64encode(b'\x01\x0d').decode(), 'too short'),
            (base64.b64encode(b'\x02\x0d' + bits).decode(), 'unsupported version 2'),
            (base64.b64encode(b'\x01\x00' + bits).decode(), 'no hash functions'),
        ):
            with self.subTest(message):
                doc = GuardedDoc()
                doc['no-new-additions-guard'] = guard
                with self.assertRaisesRegex(ValueError, message):
                    AllowList.from_dict(doc)
