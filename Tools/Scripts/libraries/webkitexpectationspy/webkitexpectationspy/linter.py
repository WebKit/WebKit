# Copyright (C) 2024-2026 Apple Inc. All rights reserved.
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

"""Linter for test expectations files with 3-section sorting and auto-fix support.

Sections are ordered:
  0 - Unannotated: no bug IDs and no comment
  1 - Commented:   has a comment (an inline ``# comment`` or a header comment
                   line directly above it) but no bug IDs
  2 - Bug-tracked: has ANY bug ID (rdar://, webkit.org/b/, Bug())

Within each section, entries are sorted by:
  1. Wildcard patterns (ending with ``*``) before exact patterns
  2. Alphabetical by test_pattern (case-insensitive)
"""

import re
from abc import ABC, abstractmethod
from collections import defaultdict
from dataclasses import dataclass
from typing import List, Optional

from webkitexpectationspy.configuration import (
    ConfigurationCategory, CATEGORY_TOKENS, CATEGORY_NAMES,
    PLATFORM_TOKENS, get_token_category, _CATEGORY_ORDER,
)
from webkitexpectationspy.parser import ExpectationParser
from webkitexpectationspy.suites.base import TestSuiteFormat


@dataclass
class LintWarning:
    filename: str
    line_number: int
    message: str
    fixable: bool = False
    fix_description: Optional[str] = None

    def __str__(self):
        prefix = '[fixable] ' if self.fixable else ''
        return '{}:{}: {}{}'.format(self.filename, self.line_number, prefix, self.message)

    def __repr__(self):
        return 'LintWarning({!r}, {}, {!r})'.format(
            self.filename, self.line_number, self.message)


@dataclass
class LineFix:
    line_number: int
    new_content: Optional[str] = None
    delete: bool = False


_BUG_PREFIXES = ('webkit.org/b/', 'rdar://')
_BUG_RE = re.compile(r'Bug\(\w+\)', re.IGNORECASE)


def _line_has_tracked_bug(line: str) -> bool:
    return any(prefix in line for prefix in _BUG_PREFIXES)


def _line_has_bug_id(line: str) -> bool:
    return _line_has_tracked_bug(line) or bool(_BUG_RE.search(line))


def _line_has_inline_comment(line: str) -> bool:
    idx = line.find('#')
    if idx < 0:
        return False
    return len(line[:idx].strip()) > 0


def _entry_section(entry) -> int:
    if _line_has_bug_id(entry['raw_line']):
        return 2
    if entry['has_header_comment'] or _line_has_inline_comment(entry['raw_line']):
        return 1
    return 0


class LintRule(ABC):
    @abstractmethod
    def check(self, entries, filepath, version_tokens):
        """Return (warnings, fixes) for the given parsed entries."""
        ...


class CategoryOrderingRule(LintRule):
    """Check that configuration tokens within a bracket are in canonical category order."""

    def check(self, entries, filepath, version_tokens):
        warnings = []
        fixes = []
        for entry in entries:
            config_tokens = entry['config_tokens']
            if len(config_tokens) < 2:
                continue

            last_category = None
            for token in config_tokens:
                category = get_token_category(token, version_tokens)
                if category is None:
                    continue
                if last_category is not None and _CATEGORY_ORDER[category] < _CATEGORY_ORDER[last_category]:
                    warnings.append(LintWarning(
                        filepath,
                        entry['line_number'],
                        'Configuration tokens out of order: "{}" ({}) appears after {} category. '
                        'Expected order: Platform -> Version -> Style -> Hardware -> Architecture -> Flavor'.format(
                            token, CATEGORY_NAMES.get(category, str(category)),
                            CATEGORY_NAMES.get(last_category, str(last_category))),
                        fixable=True
                    ))
                    fix = _make_reorder_fix(entry, version_tokens)
                    if fix:
                        fixes.append(fix)
                    break
                last_category = category

        return warnings, fixes


class SectionOrderingRule(LintRule):
    """Check 3-section ordering and alphabetical order within sections."""

    def check(self, entries, filepath, version_tokens):
        warnings = []
        fixes = []

        # Alphabetical within config categories
        for entry in entries:
            config_tokens = entry['config_tokens']
            if len(config_tokens) < 2:
                continue

            by_category = defaultdict(list)
            for token in config_tokens:
                category = get_token_category(token, version_tokens)
                if category:
                    by_category[category].append(token.lower())

            for category, tokens in by_category.items():
                sorted_tokens = sorted(tokens)
                if tokens != sorted_tokens:
                    warnings.append(LintWarning(
                        filepath,
                        entry['line_number'],
                        'Tokens in {} category not alphabetically ordered: {} should be {}'.format(
                            CATEGORY_NAMES.get(category, str(category)),
                            tokens, sorted_tokens),
                        fixable=True
                    ))
                    fix = _make_reorder_fix(entry, version_tokens)
                    if fix:
                        fixes.append(fix)

        # Entry ordering across sections
        prev_key = None
        prev_entry = None
        for entry in entries:
            section = _entry_section(entry)
            is_wildcard = entry['test_pattern'].endswith('*')
            key = (section, 0 if is_wildcard else 1, entry['test_pattern'].lower())

            if prev_key is not None and key < prev_key:
                if key[0] < prev_key[0]:
                    section_names = {0: 'unannotated', 1: 'commented', 2: 'bug-tracked'}
                    warnings.append(LintWarning(
                        filepath,
                        entry['line_number'],
                        'Test "{}" is {} (section {}) but appears after {} entry "{}" (section {}). '
                        'Expected order: unannotated -> commented -> bug-tracked'.format(
                            entry['test_pattern'],
                            section_names.get(key[0], str(key[0])), key[0],
                            section_names.get(prev_key[0], str(prev_key[0])),
                            prev_entry['test_pattern'], prev_key[0]),
                        fixable=True,
                        fix_description='Reorder entries by section then alphabetically'
                    ))
                elif key[0] == prev_key[0] and key[1] < prev_key[1]:
                    warnings.append(LintWarning(
                        filepath,
                        entry['line_number'],
                        'Wildcard pattern "{}" should appear before exact pattern "{}" within section'.format(
                            entry['test_pattern'], prev_entry['test_pattern']),
                        fixable=True,
                        fix_description='Reorder: wildcards before exact patterns'
                    ))
                else:
                    warnings.append(LintWarning(
                        filepath,
                        entry['line_number'],
                        'Test "{}" should appear before "{}" (line {}) for alphabetical order'.format(
                            entry['test_pattern'], prev_entry['test_pattern'],
                            prev_entry['line_number']),
                        fixable=True,
                        fix_description='Reorder test entries alphabetically'
                    ))
            prev_key = key
            prev_entry = entry

        return warnings, fixes


class CombinationCollapseRule(LintRule):
    """Detect entries that cover all values in a category and can be collapsed."""

    def check(self, entries, filepath, version_tokens):
        warnings = []
        fixes = []

        by_test = defaultdict(list)
        for entry in entries:
            by_test[entry['test_pattern']].append(entry)

        for test_pattern, test_entries in by_test.items():
            if len(test_entries) < 2:
                continue

            expectations_set = set(tuple(sorted(e['expectations'])) for e in test_entries)
            if len(expectations_set) != 1:
                continue

            for category, all_values in CATEGORY_TOKENS.items():
                if not all_values:
                    continue

                covered_values = set()
                entries_with_category = []
                for entry in test_entries:
                    cat_values = {t.lower() for t in entry['config_tokens']
                                  if get_token_category(t, version_tokens) == category}
                    if cat_values:
                        covered_values.update(cat_values)
                        entries_with_category.append(entry)

                if covered_values == all_values and len(entries_with_category) == len(all_values):
                    line_nums = [e['line_number'] for e in entries_with_category]
                    warnings.append(LintWarning(
                        filepath,
                        line_nums[0],
                        'Test "{}" has entries covering all {} values (lines {}). '
                        'Can be collapsed by removing {} specifier.'.format(
                            test_pattern,
                            CATEGORY_NAMES.get(category, str(category)),
                            ', '.join(str(n) for n in line_nums),
                            CATEGORY_NAMES.get(category, str(category))),
                        fixable=True
                    ))
                    collapse_fixes = _make_collapse_fixes(entries_with_category, category, version_tokens)
                    fixes.extend(collapse_fixes)

        return warnings, fixes


class UniversalSkipRule(LintRule):
    """Detect tests skipped on all configurations."""

    def check(self, entries, filepath, version_tokens):
        warnings = []

        by_test = defaultdict(list)
        for entry in entries:
            by_test[entry['test_pattern']].append(entry)

        for test_pattern, test_entries in by_test.items():
            all_skip = all(
                any(e.lower() == 'skip' for e in entry['expectations'])
                for entry in test_entries
            )
            if not all_skip:
                continue

            has_unconditional = any(not entry['config_tokens'] for entry in test_entries)
            covered_platforms = set()
            for entry in test_entries:
                for token in entry['config_tokens']:
                    if token.lower() in PLATFORM_TOKENS:
                        covered_platforms.add(token.lower())

            if has_unconditional or covered_platforms >= PLATFORM_TOKENS:
                line_nums = [e['line_number'] for e in test_entries]
                warnings.append(LintWarning(
                    filepath,
                    line_nums[0],
                    'Test "{}" is skipped on all configurations (lines {}). '
                    'Consider removing the test entirely.'.format(
                        test_pattern,
                        ', '.join(str(n) for n in line_nums)),
                    fixable=False
                ))

        return warnings, []


class ExplicitResultsRule(LintRule):
    """Flag lines that name no result, which webkitpy skips and this package reads as Pass."""

    def check(self, entries, filepath, version_tokens):
        warnings = []
        fixes = []
        for entry in entries:
            if entry['expectations']:
                continue
            warnings.append(LintWarning(
                filepath,
                entry['line_number'],
                'Test "{}" names no result; add [ Skip ], which is how webkitpy reads it'.format(entry['test_pattern']),
                fixable=True,
            ))
            body, hash_mark, comment = entry['raw_line'].partition('#')
            stripped = body.rstrip()
            fixes.append(LineFix(entry['line_number'], stripped + ' [ Skip ]' + body[len(stripped):] + hash_mark + comment))
        return warnings, fixes


class FlakeBudgetRule(LintRule):
    """Flag flake budgets with no webkit.org or rdar bug, a matching plain result, or Skip."""

    def __init__(self, suite=None):
        self._expectation_map = (suite or TestSuiteFormat()).expectation_map

    def check(self, entries, filepath, version_tokens):
        warnings = []
        for entry in entries:
            for problem in self._problems(entry):
                warnings.append(LintWarning(filepath, entry['line_number'], 'Test "{}" {}'.format(entry['test_pattern'], problem)))
        return warnings, []

    def _problems(self, entry):
        flaky_results = []
        plain_results = set()
        for token in entry['expectations']:
            match = ExpectationParser.FLAKY_PATTERN.match(token)
            if match:
                flaky_results.append((match.group(1), self._expectation_map.get(match.group(1).lower())))
            elif token.lower() in self._expectation_map:
                plain_results.add(self._expectation_map[token.lower()])
        if not flaky_results:
            return []

        problems = []
        if not _line_has_tracked_bug(entry['raw_line'].partition('#')[0]):
            problems.append('declares a flake budget without a webkit.org/b/ or rdar:// bug')
        for name, result in flaky_results:
            if result in plain_results:
                problems.append('expects {} and also declares a flake budget for it'.format(name))
        if any(token.lower() == 'skip' for token in entry['expectations']):
            problems.append('is skipped, so its flake budget never applies')
        return problems


def _make_reorder_fix(entry, version_tokens):
    config_tokens = entry['config_tokens']
    if not config_tokens:
        return None

    def sort_key(token):
        category = get_token_category(token, version_tokens)
        return (_CATEGORY_ORDER.get(category, _CATEGORY_ORDER[ConfigurationCategory.FLAVOR]), token.lower())

    sorted_tokens = sorted(config_tokens, key=sort_key)
    if sorted_tokens == config_tokens:
        return None

    old_line = entry['raw_line']
    new_config = '[ {} ]'.format(' '.join(sorted_tokens))
    new_line = re.sub(r'\[\s*[^\]]*\s*\]', new_config, old_line, count=1)
    return LineFix(entry['line_number'], new_line)


def _make_collapse_fixes(entries, category, version_tokens):
    if len(entries) < 2:
        return []

    fixes = []
    first_entry = entries[0]
    config_tokens = [t for t in first_entry['config_tokens']
                     if get_token_category(t, version_tokens) != category]

    old_line = first_entry['raw_line']
    if config_tokens:
        new_config = '[ {} ]'.format(' '.join(config_tokens))
        new_line = re.sub(r'\[\s*[^\]]*\s*\]', new_config, old_line, count=1)
    else:
        new_line = re.sub(r'\[\s*[^\]]*\s*\]\s*', '', old_line, count=1)

    fixes.append(LineFix(first_entry['line_number'], new_line))
    for entry in entries[1:]:
        fixes.append(LineFix(entry['line_number'], delete=True))

    return fixes


def comment_groups(lines: List[str], entry_line_numbers, start: int = 1) -> List[dict]:
    """Group lines from ``start`` on, by line number.

    Each item is a dict with 'comments' (header line numbers) and 'entries' (entry line numbers).
    A comment run plus the contiguous entries beneath it becomes one group so the header travels
    with them; entries with no header become individual items. A blank line ends the current group.
    """
    groups = []
    pending_comments = []
    open_group = None
    for number in range(start, len(lines) + 1):
        if number in entry_line_numbers:
            if pending_comments:
                open_group = {'comments': pending_comments, 'entries': [number]}
                groups.append(open_group)
                pending_comments = []
            elif open_group is not None:
                open_group['entries'].append(number)
            else:
                groups.append({'comments': [], 'entries': [number]})
        elif lines[number - 1].strip().startswith('#'):
            pending_comments.append(number)
            open_group = None
        else:
            pending_comments = []
            open_group = None
    return groups


_DEFAULT_RULES = [
    CategoryOrderingRule(),
    SectionOrderingRule(),
    CombinationCollapseRule(),
    UniversalSkipRule(),
]


class ExpectationsLinter:
    def __init__(self, content, filepath, suite=None, rules=None):
        self._content = content
        self._filepath = filepath
        self._suite = suite
        self._version_tokens = self._suite.version_tokens if self._suite else set()
        self._lines = content.split('\n')
        self._parsed_entries = []
        self._warnings = []
        self._fixes = []
        self._rules = rules or _DEFAULT_RULES + [FlakeBudgetRule(suite)] + ([ExplicitResultsRule()] if suite and suite.requires_results else [])

    def lint(self):
        self._parse_all_lines()
        seen_fix_lines = set()
        for rule in self._rules:
            rule_warnings, rule_fixes = rule.check(
                self._parsed_entries, self._filepath, self._version_tokens)
            self._warnings.extend(rule_warnings)
            for fix in rule_fixes:
                if fix.line_number not in seen_fix_lines:
                    self._fixes.append(fix)
                    seen_fix_lines.add(fix.line_number)
        return self._warnings

    def get_fixes(self):
        return self._fixes

    def apply_fixes(self):
        if not self._fixes:
            return self._content

        sorted_fixes = sorted(self._fixes, key=lambda f: -f.line_number)
        lines = self._lines[:]
        for fix in sorted_fixes:
            if fix.delete:
                del lines[fix.line_number - 1]
            elif fix.new_content is not None:
                lines[fix.line_number - 1] = fix.new_content

        return '\n'.join(lines)

    def generate_sorted_content(self) -> str:
        """Generate a full-file reorder producing correct 3-section ordering.

        The file prologue (license/format header) is preserved and normalized
        to end with a single blank line. A run of comment lines followed by one
        or more contiguous entries forms a comment-headed group whose members
        travel together during sorting, so a shared header is never split from
        its entries. A header that only restates a bug ID already present on
        every entry it heads is dropped as redundant. Sections and comment
        groups are separated by a single blank line, and the file always ends
        with a trailing newline.
        """
        if not self._parsed_entries:
            return self._content if self._content.endswith('\n') else self._content + '\n'

        def entry_key(pair):
            _, entry = pair
            section = _entry_section(entry)
            is_wildcard = entry['test_pattern'].endswith('*')
            return (section, 0 if is_wildcard else 1, entry['test_pattern'].lower())

        ordered_items = []
        for item in self._group_into_items():
            item['entries'].sort(key=entry_key)
            if item['comments'] and all(_line_has_bug_id(raw) for raw, _ in item['entries']):
                item['comments'] = [c for c in item['comments'] if not _line_has_bug_id(c)]
            if item['comments']:
                ordered_items.append(item)
            else:
                ordered_items.extend({'comments': [], 'entries': [pair]} for pair in item['entries'])

        ordered_items.sort(key=lambda item: entry_key(item['entries'][0]))

        result_lines = self._sorted_content_prologue()
        prev_section = None
        prev_had_comments = False
        for position, item in enumerate(ordered_items):
            section = _entry_section(item['entries'][0][1])
            has_comments = bool(item['comments'])
            if position and (has_comments or prev_had_comments or section != prev_section):
                result_lines.append('')
            result_lines.extend(item['comments'])
            result_lines.extend(raw for raw, _ in item['entries'])
            prev_section = section
            prev_had_comments = has_comments

        content = '\n'.join(result_lines)
        return content if content.endswith('\n') else content + '\n'

    def _prologue_length(self) -> int:
        """Count of leading header lines (license/format block) before the first group."""
        index = self._parsed_entries[0]['line_number'] - 2
        while index >= 0 and self._lines[index].strip().startswith('#'):
            index -= 1
        return index + 1

    def _sorted_content_prologue(self) -> List[str]:
        prologue = self._lines[:self._prologue_length()]
        while prologue and not prologue[-1].strip():
            prologue.pop()
        if prologue:
            prologue.append('')
        return prologue

    def _group_into_items(self) -> List[dict]:
        """Partition post-prologue lines into orderable items of raw comment lines and ``(raw_line, parsed_entry)`` pairs."""
        entries_by_line = {entry['line_number']: entry for entry in self._parsed_entries}
        return [{
            'comments': [self._lines[number - 1] for number in group['comments']],
            'entries': [(self._lines[number - 1], entries_by_line[number]) for number in group['entries']],
        } for group in comment_groups(self._lines, entries_by_line, start=self._prologue_length() + 1)]

    def _parse_all_lines(self):
        under_header_comment = False
        for line_num, line in enumerate(self._lines, 1):
            stripped = line.strip()
            if not stripped:
                under_header_comment = False
                continue
            if stripped.startswith('#'):
                under_header_comment = True
                continue

            config_tokens = []
            test_pattern = None
            expectations = []
            inline_comment = None

            comment_idx = line.find('#')
            if comment_idx != -1:
                inline_comment = line[comment_idx + 1:].strip()
            line_content = line[:comment_idx] if comment_idx != -1 else line

            config_match = re.search(r'\[\s*([^\]]*)\s*\]', line_content)
            if config_match:
                config_str = config_match.group(1)
                config_start = config_match.start()
                before_config = line_content[:config_start].strip()

                before_words = before_config.split()
                non_bug_words = [w for w in before_words
                                 if not w.startswith('webkit.org/b/')
                                 and not w.startswith('rdar://')
                                 and not w.lower().startswith('bug(')]

                if non_bug_words:
                    test_pattern = non_bug_words[-1]
                    expectations = config_str.split()
                else:
                    config_tokens = config_str.split()
                    rest = line_content[config_match.end():].strip()
                    exp_match = re.search(r'\[\s*([^\]]*)\s*\]', rest)
                    if exp_match:
                        test_pattern = rest[:exp_match.start()].strip()
                        expectations = exp_match.group(1).split()
                    else:
                        test_pattern = rest
            else:
                words = line_content.split()
                for word in words:
                    if (not word.startswith('webkit.org/b/') and
                            not word.startswith('rdar://') and
                            not word.lower().startswith('bug(')):
                        test_pattern = word
                        break

            if test_pattern:
                self._parsed_entries.append({
                    'line_number': line_num,
                    'raw_line': line,
                    'config_tokens': config_tokens,
                    'test_pattern': test_pattern,
                    'expectations': expectations,
                    'inline_comment': inline_comment,
                    'has_header_comment': under_header_comment,
                })
