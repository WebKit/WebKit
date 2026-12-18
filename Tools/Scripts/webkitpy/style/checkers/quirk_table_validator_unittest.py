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

"""Tests for the JSON Lines mode of Source/WebCore/Scripts/validate-quirk-table.py.

These run against the real reference files (QuirkBehaviors.yaml and the others) in Source/WebCore/page.
"""

import importlib.util
import io
import json
import os
import tempfile
import unittest
from contextlib import redirect_stderr

CHECKOUT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..', '..', '..', '..'))
SCRIPTS_DIRECTORY = os.path.join(CHECKOUT_ROOT, 'Source', 'WebCore', 'Scripts')
PAGE_DIRECTORY = os.path.join(CHECKOUT_ROOT, 'Source', 'WebCore', 'page')
REAL_TABLE_PATH = os.path.join(PAGE_DIRECTORY, 'QuirkTable.json')


def _load_script(module_name, file_name):
    spec = importlib.util.spec_from_file_location(module_name, os.path.join(SCRIPTS_DIRECTORY, file_name))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


validator_module = _load_script('validate_quirk_table', 'validate-quirk-table.py')
generator = _load_script('generate_quirk_table_jsonl', 'generate-quirk-table-jsonl.py')

GOOD_ROW = {'matches': ['*://*.example.com/*'], 'behaviors': [{'id': 'NeedsAmazonDesignMenuViewportUnitQuirk'}]}


def line(row):
    return json.dumps(row, separators=(',', ':'))


def errors_for_lines(*lines):
    return validator_module.QuirkTableValidator(PAGE_DIRECTORY).validate_lines(lines)


class ValidateLinesTests(unittest.TestCase):
    def test_a_good_row_has_no_errors(self):
        self.assertEqual(errors_for_lines(line(GOOD_ROW)), [])

    def test_an_empty_document_and_blank_lines_have_no_errors(self):
        self.assertEqual(errors_for_lines(), [])
        self.assertEqual(errors_for_lines('', '  ', '\t', '\r'), [])

    def test_errors_name_the_line_and_the_first_pattern(self):
        bad = dict(GOOD_ROW, behaviors=[{'id': 'NoSuchQuirk'}])
        errors = errors_for_lines(line(GOOD_ROW), line(bad))
        self.assertEqual(len(errors), 1)
        self.assertTrue(errors[0].startswith('line 2 (*://*.example.com/*).behaviors[0]: '), errors[0])

    def test_blank_lines_count_toward_line_numbers(self):
        errors = errors_for_lines('', '', line(dict(GOOD_ROW, behaviors=[])))
        self.assertEqual(len(errors), 1)
        self.assertTrue(errors[0].startswith('line 3 (*://*.example.com/*): '), errors[0])

    def test_a_line_that_is_not_json_is_an_error_and_the_other_lines_are_still_checked(self):
        errors = errors_for_lines('{', line(dict(GOOD_ROW, behaviors=[])))
        self.assertEqual(len(errors), 2)
        self.assertTrue(errors[0].startswith('line 1: not valid JSON'), errors[0])
        self.assertTrue(errors[1].startswith('line 2 '), errors[1])

    def test_a_line_that_is_not_an_object_is_an_error(self):
        for text in ('[]', '5', 'null', '"a string"'):
            errors = errors_for_lines(text)
            self.assertEqual(errors, ['line 1: a row must be an object.'], text)

    def test_a_constant_reference_is_an_error_because_a_line_has_no_constants(self):
        errors = errors_for_lines(line(dict(GOOD_ROW, matches={'constant': 'sites'})))
        self.assertTrue(any('unknown constant "sites"' in error for error in errors), errors)

    def test_a_json_error_does_not_leave_state_that_changes_the_next_validation(self):
        validator = validator_module.QuirkTableValidator(PAGE_DIRECTORY)
        self.assertNotEqual(validator.validate_lines(['{']), [])
        self.assertEqual(validator.validate_lines([line(GOOD_ROW)]), [])

    def test_a_missing_reference_file_is_reported_without_checking_rows(self):
        with tempfile.TemporaryDirectory() as empty_directory:
            errors = validator_module.QuirkTableValidator(empty_directory).validate_lines([line(GOOD_ROW)])
        self.assertGreater(len(errors), 0)
        self.assertTrue(all(error.startswith('Could not read ') for error in errors), errors)


class FormsAgreeTests(unittest.TestCase):
    """The row checks are shared, so a row is valid or not in both forms of the table."""

    def test_a_bad_row_is_reported_by_both_forms_with_the_same_message(self):
        bad = dict(GOOD_ROW, behaviors=[{'id': 'NoSuchQuirk'}])
        validator = validator_module.QuirkTableValidator(PAGE_DIRECTORY)
        from_json = validator.validate({'quirks': [bad]})
        from_lines = validator.validate_lines([line(bad)])

        def after_position(error):
            return error[error.index(' ('):]

        self.assertEqual([after_position(error) for error in from_json], [after_position(error) for error in from_lines])


class GeneratedTableTests(unittest.TestCase):
    """What the generator writes is what WebKit parses, so it has to pass the validator."""

    def setUp(self):
        with open(REAL_TABLE_PATH, encoding='utf-8') as table_file:
            self.table = json.load(table_file)

    def test_the_table_generated_from_the_shipped_table_is_valid(self):
        self.assertEqual(errors_for_lines(*generator.generate(self.table)), [])

    def test_the_generator_cannot_turn_a_valid_table_into_an_invalid_one_through_a_constant(self):
        table = {
            'constants': {'sites': ['*://*.example.com/*'], 'sheet': 'body { color: red; }'},
            'quirks': [{'matches': {'constant': 'sites'}, 'behaviors': [{'id': 'NeedsStyleSheetInjectedQuirk', 'styleSheet': {'constant': 'sheet'}}]}],
        }
        validator = validator_module.QuirkTableValidator(PAGE_DIRECTORY)
        self.assertEqual(validator.validate(table), [])
        self.assertEqual(validator.validate_lines(generator.generate(table)), [])


class MainTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)

    def write(self, name, text):
        path = os.path.join(self.directory.name, name)
        with open(path, 'w', encoding='utf-8') as file:
            file.write(text)
        return path

    def run_main(self, *arguments):
        stderr = io.StringIO()
        with redirect_stderr(stderr):
            status = validator_module.main(['validate-quirk-table.py'] + list(arguments))
        return status, stderr.getvalue()

    def test_a_jsonl_file_is_validated_as_json_lines(self):
        path = self.write('QuirkTable.jsonl', line(GOOD_ROW) + '\n\n' + line(dict(GOOD_ROW, behaviors=[])) + '\n')
        status, output = self.run_main(path)
        self.assertEqual(status, 1)
        self.assertIn('QuirkTable.jsonl: line 3 (*://*.example.com/*): ', output)

    def test_a_valid_jsonl_file_succeeds_with_the_reference_files_somewhere_else(self):
        path = self.write('QuirkTable.jsonl', line(GOOD_ROW) + '\n')
        self.assertEqual(self.run_main(path), (0, ''))
        self.assertEqual(self.run_main(path, '--reference-directory', PAGE_DIRECTORY), (0, ''))

    def test_a_json_file_is_still_validated_as_a_json_document(self):
        path = self.write('QuirkTable.json', json.dumps({'quirks': [dict(GOOD_ROW, behaviors=[])]}))
        status, output = self.run_main(path)
        self.assertEqual(status, 1)
        self.assertIn('quirks[0] (*://*.example.com/*): ', output)

    def test_the_shipped_table_in_both_forms_succeeds(self):
        self.assertEqual(self.run_main(REAL_TABLE_PATH), (0, ''))
        with open(REAL_TABLE_PATH, encoding='utf-8') as table_file:
            jsonl = ''.join(text + '\n' for text in generator.generate(json.load(table_file)))
        self.assertEqual(self.run_main(self.write('QuirkTable.jsonl', jsonl)), (0, ''))

    def test_a_line_separator_inside_a_string_does_not_split_a_row(self):
        row = dict(GOOD_ROW, comment='one\u2028two')
        path = self.write('QuirkTable.jsonl', json.dumps(row, ensure_ascii=False, separators=(',', ':')) + '\n')
        self.assertEqual(self.run_main(path), (0, ''))

    def test_an_unreadable_file_is_an_error(self):
        status, output = self.run_main(os.path.join(self.directory.name, 'missing.jsonl'))
        self.assertEqual(status, 1)
        self.assertIn('missing.jsonl', output)


if __name__ == '__main__':
    unittest.main()
