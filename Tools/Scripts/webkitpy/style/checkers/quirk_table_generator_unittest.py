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
# ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
# (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
# LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
# ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
# SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

"""Unit tests for Source/WebCore/Scripts/generate-quirk-table-jsonl.py."""

import importlib.util
import io
import json
import os
import re
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout

CHECKOUT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..', '..', '..', '..'))
SCRIPT_PATH = os.path.join(CHECKOUT_ROOT, 'Source', 'WebCore', 'Scripts', 'generate-quirk-table-jsonl.py')
REAL_TABLE_PATH = os.path.join(CHECKOUT_ROOT, 'Source', 'WebCore', 'page', 'QuirkTable.json')


def _load_generator():
    spec = importlib.util.spec_from_file_location('generate_quirk_table_jsonl', SCRIPT_PATH)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


generator = _load_generator()


def row(matches, **fields):
    return dict({'matches': matches, 'behaviors': [{'id': 'PlainQuirk'}]}, **fields)


class GenerateTests(unittest.TestCase):
    def parsed(self, table):
        return [json.loads(line) for line in generator.generate(table)]

    def test_rows_without_constants_pass_through_in_order(self):
        first = row(['*://*.a.com/*'])
        second = row(['*://*.b.com/*'], bugs=['rdar://1'])
        self.assertEqual(self.parsed({'quirks': [first, second]}), [first, second])

    def test_each_quirk_is_one_compact_line(self):
        lines = generator.generate({'quirks': [row(['*://*.a.com/*'], comment='two\nlines'), row(['*://*.b.com/*'])]})
        self.assertEqual(len(lines), 2)
        for line in lines:
            self.assertNotIn('\n', line)
            self.assertNotIn(', ', line.replace('"two\\nlines"', ''))
            self.assertNotIn(': ', line)

    def test_string_and_list_constants_are_inlined(self):
        table = {
            'constants': {'agent': 'Agent/1.0', 'sites': ['*://*.a.com/*', '*://*.b.com/*']},
            'quirks': [{'matches': {'constant': 'sites'}, 'behaviors': [{'id': 'UserAgentQuirk', 'userAgent': {'constant': 'agent'}}]}],
        }
        self.assertEqual(self.parsed(table), [{'matches': ['*://*.a.com/*', '*://*.b.com/*'], 'behaviors': [{'id': 'UserAgentQuirk', 'userAgent': 'Agent/1.0'}]}])

    def test_nested_constants_are_referenced_by_dotted_path(self):
        table = {
            'constants': {'userAgents': {'chrome': {'mac': 'Chrome/1.0'}, 'safari': 'Safari/1.0'}},
            'quirks': [
                {'matches': ['*://*.a.com/*'], 'behaviors': [{'id': 'UserAgentQuirk', 'userAgent': {'constant': 'userAgents.chrome.mac'}}]},
                {'matches': ['*://*.b.com/*'], 'behaviors': [{'id': 'UserAgentQuirk', 'userAgent': {'constant': 'userAgents.safari'}}]},
            ],
        }
        agents = [quirk['behaviors'][0]['userAgent'] for quirk in self.parsed(table)]
        self.assertEqual(agents, ['Chrome/1.0', 'Safari/1.0'])

    def test_a_constant_can_be_declared_after_the_quirks_that_use_it(self):
        source = '{ "quirks": [{ "matches": { "constant": "site" }, "behaviors": [{ "id": "UserAgentQuirk", "userAgent": { "constant": "agent" } }] }], "constants": { "agent": "Agent/1.0", "site": ["*://*.a.com/*"] } }'
        self.assertEqual(self.parsed(json.loads(source)), [{'matches': ['*://*.a.com/*'], 'behaviors': [{'id': 'UserAgentQuirk', 'userAgent': 'Agent/1.0'}]}])

    def test_the_position_of_a_constant_does_not_change_the_output(self):
        constants = '"constants": { "agent": "Agent/1.0" }'
        quirks = '"quirks": [{ "matches": ["*://*.a.com/*"], "behaviors": [{ "id": "UserAgentQuirk", "userAgent": { "constant": "agent" } }] }]'
        before = generator.generate(json.loads('{ %s, %s }' % (constants, quirks)))
        after = generator.generate(json.loads('{ %s, %s }' % (quirks, constants)))
        self.assertEqual(before, after)

    def test_a_constant_can_be_declared_after_a_constant_that_groups_it(self):
        table = {
            'constants': {'b': {'inner': 'B'}, 'a': 'A'},
            'quirks': [{'matches': ['*://*.a.com/*'], 'behaviors': [{'id': 'UserAgentQuirk', 'userAgent': {'constant': 'b.inner'}}]}],
        }
        self.assertEqual(self.parsed(table)[0]['behaviors'][0]['userAgent'], 'B')

    def test_no_constant_reference_survives(self):
        table = {
            'constants': {'agent': 'Agent/1.0'},
            'quirks': [{'matches': ['*://*.a.com/*'], 'behaviors': [{'id': 'UserAgentQuirk', 'userAgent': {'constant': 'agent'}}]}],
        }
        self.assertNotIn('"constant"', ''.join(generator.generate(table)))

    def test_an_object_with_other_keys_is_not_a_reference(self):
        table = {
            'constants': {'agent': 'A'},
            'quirks': [{'matches': ['*://*.a.com/*'], 'behaviors': [{'id': 'UserAgentQuirk', 'userAgent': {'constant': 'agent', 'extra': 1}}]}],
        }
        self.assertEqual(self.parsed(table)[0]['behaviors'][0]['userAgent'], {'constant': 'agent', 'extra': 1})

    def test_unknown_constant_is_an_error(self):
        table = {'quirks': [{'matches': ['*://*.a.com/*'], 'behaviors': [{'id': 'UserAgentQuirk', 'userAgent': {'constant': 'missing'}}]}]}
        with self.assertRaisesRegex(generator.GenerationError, r'quirks\[0\].*unknown constant "missing"'):
            generator.generate(table)

    def test_a_constant_name_that_is_not_a_string_is_an_error(self):
        for name in ([], {}, 1, None, ['a']):
            table = {'quirks': [{'matches': ['*://*.a.com/*'], 'behaviors': [{'id': 'UserAgentQuirk', 'userAgent': {'constant': name}}]}]}
            with self.assertRaisesRegex(generator.GenerationError, r'quirks\[0\].*unknown constant ' + re.escape(json.dumps(name))):
                generator.generate(table)

    def test_referencing_a_namespace_is_an_error(self):
        table = {
            'constants': {'userAgents': {'chrome': {'mac': 'A'}}},
            'quirks': [{'matches': ['*://*.a.com/*'], 'behaviors': [{'id': 'UserAgentQuirk', 'userAgent': {'constant': 'userAgents.chrome'}}]}],
        }
        with self.assertRaisesRegex(generator.GenerationError, r'"userAgents.chrome" is a namespace'):
            generator.generate(table)

    def test_constant_names_cannot_be_empty_or_contain_dots(self):
        for constants in ({'': 'A'}, {'a.b': 'A'}, {'outer': {'a.b': 'A'}}):
            with self.assertRaises(generator.GenerationError, msg=constants):
                generator.generate({'constants': constants, 'quirks': []})

    def test_malformed_tables_are_errors(self):
        for table in ([], {'rows': []}, {'quirks': {}}, {'quirks': ['not an object']}):
            with self.assertRaises(generator.GenerationError, msg=table):
                generator.generate(table)

    def test_an_empty_table_generates_nothing(self):
        self.assertEqual(generator.generate({'quirks': []}), [])


class CommandLineTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.input_path = os.path.join(self.directory.name, 'QuirkTable.json')
        self.output_path = os.path.join(self.directory.name, 'out', 'QuirkTable.jsonl')
        os.makedirs(os.path.dirname(self.output_path))

    def write_input(self, text):
        with open(self.input_path, 'w', encoding='utf-8') as input_file:
            input_file.write(text)

    def run_main(self, *arguments):
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            status = generator.main(list(arguments))
        return status, out.getvalue(), err.getvalue()

    def test_writes_the_output_file(self):
        self.write_input(json.dumps({'constants': {'site': ['*://*.a.com/*']}, 'quirks': [{'matches': {'constant': 'site'}, 'behaviors': [{'id': 'PlainQuirk'}]}]}, indent=4))
        status, out, err = self.run_main(self.input_path, '-o', self.output_path)
        self.assertEqual((status, out, err), (0, '', ''))
        with open(self.output_path, encoding='utf-8') as output_file:
            self.assertEqual(output_file.read(), '{"matches":["*://*.a.com/*"],"behaviors":[{"id":"PlainQuirk"}]}\n')
        self.assertEqual(os.listdir(os.path.dirname(self.output_path)), ['QuirkTable.jsonl'])

    def test_writes_to_standard_output_without_an_output_path(self):
        self.write_input(json.dumps({'quirks': [row(['*://*.a.com/*'])]}))
        status, out, err = self.run_main(self.input_path)
        self.assertEqual(status, 0)
        self.assertEqual(err, '')
        self.assertEqual(json.loads(out), row(['*://*.a.com/*']))

    def test_a_failed_run_reports_the_error_and_writes_nothing(self):
        self.write_input(json.dumps({'quirks': [{'matches': ['*://*.a.com/*'], 'behaviors': [{'id': 'UserAgentQuirk', 'userAgent': {'constant': 'missing'}}]}]}))
        status, out, err = self.run_main(self.input_path, '-o', self.output_path)
        self.assertEqual(status, 1)
        self.assertEqual(out, '')
        self.assertIn('unknown constant "missing"', err)
        self.assertEqual(os.listdir(os.path.dirname(self.output_path)), [])

    def test_a_failed_run_leaves_the_previous_output_alone(self):
        with open(self.output_path, 'w', encoding='utf-8') as output_file:
            output_file.write('previous\n')
        self.write_input('{ not json')
        status, _, err = self.run_main(self.input_path, '-o', self.output_path)
        self.assertEqual(status, 1)
        self.assertNotEqual(err, '')
        with open(self.output_path, encoding='utf-8') as output_file:
            self.assertEqual(output_file.read(), 'previous\n')

    def test_a_missing_input_is_an_error(self):
        status, _, err = self.run_main(os.path.join(self.directory.name, 'missing.json'))
        self.assertEqual(status, 1)
        self.assertNotEqual(err, '')


class ShippedTableTests(unittest.TestCase):
    def test_the_shipped_table_generates_one_line_per_quirk_with_no_references_left(self):
        with open(REAL_TABLE_PATH, encoding='utf-8') as table_file:
            table = json.load(table_file)
        lines = generator.generate(table)
        self.assertEqual(len(lines), len(table['quirks']))
        self.assertGreater(len(lines), 0)
        for line in lines:
            quirk = json.loads(line)
            self.assertTrue('matches' in quirk or 'embeddedMatches' in quirk, line)
            self.assertNotIn('"constant"', line)

    def test_every_generated_line_stands_alone(self):
        with open(REAL_TABLE_PATH, encoding='utf-8') as table_file:
            table = json.load(table_file)
        lines = generator.generate(table)
        self.assertEqual(len(lines), len(table['quirks']))
        regenerated = generator.generate({'quirks': [json.loads(line) for line in reversed(lines)]})
        self.assertEqual(sorted(regenerated), sorted(lines))


if __name__ == '__main__':
    unittest.main()
