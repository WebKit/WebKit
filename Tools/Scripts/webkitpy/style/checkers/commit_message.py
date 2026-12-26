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
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
# DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
# (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
# LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
# ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
# SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

"""Checks that a commit changing product code either changes tests or says why it doesn't."""

import re

# The accepted forms, shared with the prepare-commit-msg hook so the drafted message and the
# style checker describe the same rules.
TEST_EXPLANATION_FORMATS = """\
A commit that changes product code (Source/) without adding or changing tests must say why,
on its own line before the list of changed files, in one of these forms. (Tests include
LayoutTests, JSTests, API tests, and third-party libraries' own suites, such as ANGLE's.)

  No behavior change.
      For refactoring, cleanup, or any other change with no behavior change.
      Detail is optional: "No behavior change: renames FooBar to Baz."

  Fixes existing test: <test>
      The change makes an existing test pass that was failing, crashing, timing out or
      asserting without a TestExpectations entry. Use one line per test, or
      "Fixes existing tests:" followed by an indented list.

  No new tests: <reason>
      Why an automated test isn't possible or practical, for example:
        No new tests: only reproduces on hardware with an external GPU.
        No new tests: the race depends on thread timing that a test cannot control.
        No new tests: a test will be added in https://bugs.webkit.org/show_bug.cgi?id=NNNNNN.

Build fixes are exempt when the title says so ("Build fix", "Fix the build after ...").
Common existing phrasings are also accepted, such as "No change in behavior.",
"<test> was crashing", or "No new tests because <reason>".

Not accepted on their own:
  - "No new tests." or "No new tests needed." with no reason.
  - "Not directly testable" without saying why.
  - "Covered by existing tests." An existing test only covers a behavior change if it was
    failing before; name it with "Fixes existing test:". Otherwise say "No behavior change.\""""

_TEST_PREFIXES = ('LayoutTests/', 'JSTests/', 'Tools/TestWebKitAPI/', 'WebDriverTests/', 'PerformanceTests/', 'TestExpectations/')
# Third-party libraries such as ANGLE, libwebrtc and Skia are product code with their own test suites.
# Test frameworks and build tools vendored under Source/ThirdParty are not product code.
_THIRD_PARTY_NON_PRODUCT = ('Source/ThirdParty/gtest/', 'Source/ThirdParty/gmock/', 'Source/ThirdParty/qunit/', 'Source/ThirdParty/unifdef/')
_THIRD_PARTY_TEST_RE = re.compile(
    r'(^|/)(tests?|unittests?|test_?data|testing|fuzzers?)/|_(unit)?tests?\.\w+$|[a-z0-9](Test|Tests)\.(cpp|h|mm)$')
_THIRD_PARTY_NON_PRODUCT_RE = re.compile(r'(\.gni?|/DEPS|/changes\.diff|/README[^/]*|/LICENSE[^/]*|/AUTHORS|/OWNERS|/DIR_METADATA)$')
# In-tree test harnesses under Source/.
_SOURCE_TEST_RE = re.compile(r'(^|/)(tests?|Tests?)/|/(testb3|testair|testmasm|testapi|testdfg|testRegExp)[^/]*$')
# Build, configuration, documentation, SPI allowlist, release note and static-analysis expectation files under Source/.
_NON_PRODUCT_RE = re.compile(
    r'(/[A-Za-z]*Expectations/.*|\.make|\.xcconfig|project\.pbxproj|\.xcfilelist|CMakeLists\.txt|\.cmake|Makefile[^/]*|'
    r'Sources[^/]*\.txt|\.order|\.exp|\.modulemap|\.md|ChangeLog[^/]*|\.gitignore|\.plist\.in|AllowedSPI[^/]*\.toml|/NEWS)$')

_EXEMPT_TITLE_RE = re.compile(
    r'^\s*((unreviewed,? )?(revert|reverting|reverted|roll(ing)? out)\b|cherry[- ]pick|versioning\.?$|merge back\b)', re.I)
_BUILD_FIX_RE = re.compile(
    r'\bbuild ?fix|\bbuilds? (failure|broken|break|error)|broke (the )?(\w+ ){0,3}builds?|builds? (is |are )?(broken|failing)|'
    r'fix(es|ing)? (the )?(\w+ ){0,3}builds?\b|unreviewed,? (\w+ )?build\b', re.I)

# In the message body, only an explicit statement counts ("Build fix.", "This is a build fix for ...").
_BUILD_FIX_STATEMENT_RE = re.compile(
    r"^(unreviewed,? )?([\w-]+ ){0,3}build fix(es)?\b|^(this|it) (is|was) (just |only |simply |purely )?an? ([\w-]+ ){0,3}build fix|"
    r"no (new )?tests?\b.{0,40}\bbuild fix", re.I)
_NO_BEHAVIOR_CHANGE_RE = re.compile(
    r'no (intended |intentional |expected |observable |user[- ]visible |web[- ]visible |web[- ]exposed |js[- ]observable |functional )*'
    r'(behaviou?r(al)?|functional(ity)?) (change|difference|diff|impact)'
    r'|no (observable |intended |functional |behaviou?r(al)? )?changes? (in|of|to) (\w+ ){0,2}(behaviou?r|functionality)'
    r'|changes? no (observable )?behaviou?r'
    r'|should be no (\w+ ){0,2}(behaviou?r(al)?|functional) (change|difference|diff)'
    r'|(non-functional|nonfunctional|behaviou?r[- ]preserving|behaviou?r[- ]neutral) (change|refactor)'
    r'|without (any )?(observable |functional )?(behaviou?r(al)?|functional) changes?'
    r'|\b(pure|purely a|simple|mechanical|just a|only a) (refactor(ing)?|renam(e|ing)|cleanup|code move)\b|refactoring[- ]only'
    r'|no (new |user[- ]visible )?functionality (is |was )?(added|changed?)|\(nfc\)|^nfc\b|\bnfc[.:]', re.I)

_TEST_REF = r'(\btests?\b|\bsubtests?\b|\S+\.(html?|js|svg|xhtml)\b|TestWebKitAPI\.\S+|\bCTS\b)'
_FAILING = (r'(fail(ing|ed|s|ure)?|crash(ing|ed|es)?|tim(ing|ed|es)[- ]?out|time[- ]?out|flak(y|ily|iness)|'
            r'hang(ing|s)?|assert(ing|ion)|broken|hit(ting)?)')
_FIXES_EXISTING_TEST_RE = re.compile(r'^fix(es|ed)? existing tests?\s*:\s*\S', re.I)
_FIXES_EXISTING_TESTS_LIST_RE = re.compile(r'^fix(es|ed)? existing tests?\s*:$', re.I)
_TEST_PROGRESSION_RE = re.compile(
    _TEST_REF + r'[^.!?]{0,50}?\b(were|was|is|are|started|start|had been|have been|has been|kept|keeps|been|would|will)\s+(\w+\s+){0,3}?' + _FAILING + '|'
    r'\b(failing|crashing|flaky|timing[- ]out|broken|hanging|asserting)\s+(\w+\s+){0,3}?' + _TEST_REF + '|'
    r'\b(makes?|making|gets?|getting|causes?|fix(es|ed|ing)?|lets?|allows?)\b[^.!?]{0,60}?' + _TEST_REF + r'[^.!?]{0,20}?\b(to )?(pass|passing|succeed)|'
    + _TEST_REF + r'[^.!?]{0,30}?\b(now|again) (pass|succeed)|'
    r'\b(caught|found|detected|revealed|exposed|uncovered|surfaced|reproduced|triggered|hit) (by|in|with|during|when running)\b[^.!?]{0,40}?' + _TEST_REF, re.I)
_TITLE_TEST_PROGRESSION_RE = re.compile(r'^(\[[^\]]*\]\s*)*(fix|unskip|re-?enable)\b[^:]{0,80}?' + _TEST_REF, re.I)

# "No new tests: <reason>" and natural variants ("No new tests because ...", "No test since ...").
_NO_NEW_TESTS_RE = re.compile(
    r'^\(?(no|without) (new |additional |automated )?(tests?|test ?cases?)( (are |were )?(added|needed|required|necessary|included))?\b\s*'
    r'(?P<sep>:|,|;|-|—|\(|because\b|since\b|as\b|for\b)?\s*(?P<reason>.*)$', re.I)
_NOT_TESTABLE_RE = re.compile(
    r'^\(?(this (change |patch |fix )?is )?(not |un)(directly |easily |automatically |reliably )?testable\b\s*'
    r'(?P<sep>:|,|;|-|—|\(|because\b|since\b|as\b)?\s*(?P<reason>.*)$', re.I)
_COULD_NOT_TEST_RE = re.compile(
    r"\b(couldn't|could not|can't|cannot|can not|unable to|wasn't able to|was not able to|haven't been able to|"
    r"no (good |reliable |practical )?way to)\b[^.!?]{0,30}\b(test|reproduce|repro|trigger|write a test|create a test|add a test)", re.I)
_VACUOUS_REASON_RE = re.compile(
    r"^((it|this|that)( change| patch| fix| commit)?( is|'s| was)? )?((the )?(change|patch|fix|commit) (is|was) )?"
    r"(not |n't )?(really |directly |easily |automatically )?(testable|tested|needed|required|necessary|applicable|possible)?"
    r"( here)?[.)]*$|^(n/?a|none|nothing( to test)?)[.)]*$", re.I)
# A vacuous reason that is about testability ("not directly testable"), as opposed to none at all ("needed").
_TESTABILITY_RE = re.compile(r'testab|\bpossible\b|\btested\b', re.I)
_COVERED_BY_EXISTING_RE = re.compile(
    r'\b(covered|tested|exercised|verified) by (the |many |several |hundreds of )?(existing|current|other)\b|'
    r'\bexisting (\w+ ){0,3}tests? (cover|exercise|verify|test)|\bexisting test coverage\b', re.I)
_COVERED_BY_EXISTING_COMPLAINT = (
    "'Covered by existing tests' doesn't say how existing tests cover this change. "
    "If an existing test was failing without a TestExpectations entry and now passes, name it: "
    "\"Fixes existing test: <test>\". If the change has no behavior change, say \"No behavior change.\"")
_OOPS_RE = re.compile(r'^no new tests \(o+p+s!*\)', re.I)

# The first "* <path>:" entry begins the file list. The path must contain "/" or "." so that a bullet
# such as "* Note: ..." in the description is not mistaken for one.
_FILE_LIST_RE = re.compile(r'^\s*\* [^\s:]*[/.][^\s:]*:(\s|$)')
_BULLET_RE = re.compile(r'^\s*([*•-]|\d+[.)])\s+')
_SKIPPED_LINE_RE = re.compile(r'^\s*(#|reviewed by |canonical link:|originally-landed-as:|identifier:|https?://\S+$|<?rdar://\S+>?$)', re.I)


def is_test_path(path):
    if path.startswith(_TEST_PREFIXES):
        return True
    if path.startswith('Source/ThirdParty/'):
        return not path.startswith(_THIRD_PARTY_NON_PRODUCT) and bool(_THIRD_PARTY_TEST_RE.search(path))
    return path.startswith('Source/') and bool(_SOURCE_TEST_RE.search(path))


def is_product_path(path):
    if not path.startswith('Source/') or path.startswith('Source/cmake/') or is_test_path(path):
        return False
    if path.startswith('Source/ThirdParty/'):
        return not path.startswith(_THIRD_PARTY_NON_PRODUCT) and not _THIRD_PARTY_NON_PRODUCT_RE.search(path) and not _NON_PRODUCT_RE.search(path)
    return not _NON_PRODUCT_RE.search(path)


def requires_test_explanation(changed_files):
    """Whether a commit with these files must explain the lack of tests: it changes product code and no tests."""
    return any(is_product_path(path) for path in changed_files) and not any(is_test_path(path) for path in changed_files)


class CommitMessageChecker(object):
    """Checks that a commit message explains why a product change has no tests."""

    categories = set(['commitmessage/tests'])

    def __init__(self, handle_style_error):
        """handle_style_error(line_number, category, confidence, message), as for other checkers."""
        self._handle_style_error = handle_style_error

    @staticmethod
    def _sentences(lines):
        """Return [(line_number, sentence, next_sentence_in_paragraph)] for the narrative part of the message.

        The title, file list, "Reviewed by" line, links and comments are skipped.
        """
        paragraphs = []
        paragraph = []
        in_list = False  # Inside a list introduced by a line ending in ":" ("Fixes existing tests:").
        for line_number, line in enumerate(lines[1:], start=2):
            if _FILE_LIST_RE.match(line):
                # Everything from here on is the file list and its per-file notes.
                break
            stripped = line.strip()
            if not stripped:
                in_list = False
                if paragraph:
                    paragraphs.append(paragraph)
                paragraph = []
                continue
            if _SKIPPED_LINE_RE.match(line):
                continue
            bullet = _BULLET_RE.match(line)
            if bullet:
                stripped = line[bullet.end():].strip()
            # Bullets and lines that start a statement of their own ("No new tests: ...", "Fixes existing
            # test: ...") begin a new paragraph, except for the items of a list that a previous line introduced.
            starts_statement = _NO_NEW_TESTS_RE.match(stripped) or _FIXES_EXISTING_TEST_RE.match(stripped) or _OOPS_RE.match(stripped)
            if paragraph and (starts_statement or (bullet and not in_list)):
                paragraphs.append(paragraph)
                paragraph = []
            if not bullet:
                in_list = stripped.endswith(':')
            paragraph.append((line_number, stripped))
        if paragraph:
            paragraphs.append(paragraph)

        result = []
        for paragraph in paragraphs:
            text = ''
            starts = []  # (offset into text, line number)
            for line_number, stripped in paragraph:
                starts.append((len(text), line_number))
                text += stripped + ' '
            sentences = []
            for match in re.finditer(r'\S.*?(?:[.!?](?=\s+[A-Z(\[])|$)', text.strip() + ' ', re.S):
                offset = match.start()
                line_number = [number for start, number in starts if start <= offset][-1]
                sentences.append((line_number, match.group(0).strip()))
            for index, (line_number, sentence) in enumerate(sentences):
                following = sentences[index + 1][1] if index + 1 < len(sentences) else ''
                result.append((line_number, sentence, following))
        return result

    @staticmethod
    def _reason_is_specific(reason):
        reason = reason.strip().rstrip(')').strip()
        if not reason or _VACUOUS_REASON_RE.match(reason):
            return False
        return len(re.findall(r'[A-Za-z0-9]+', reason)) >= 2

    @classmethod
    def _evaluate(cls, sentences):
        """Return (explained, problem) for the narrative sentences of a message.

        explained is whether some sentence acceptably explains the missing tests. problem is
        (line_number, complaint) for the first unacceptable statement about tests, or None.
        """
        problem = None
        for index, (line_number, sentence, following) in enumerate(sentences):
            if _OOPS_RE.match(sentence):
                continue
            if (_NO_BEHAVIOR_CHANGE_RE.search(sentence) or _FIXES_EXISTING_TEST_RE.match(sentence)
                    or _TEST_PROGRESSION_RE.search(sentence) or _BUILD_FIX_STATEMENT_RE.search(sentence)):
                return True, None
            if _FIXES_EXISTING_TESTS_LIST_RE.match(sentence) and index + 1 < len(sentences):
                # "Fixes existing tests:" followed by a bulleted list of tests.
                return True, None
            for pattern in (_NO_NEW_TESTS_RE, _NOT_TESTABLE_RE):
                match = pattern.match(sentence)
                if not match:
                    continue
                reason = match.group('reason')
                if not reason.strip(' .)') and not match.group('sep'):
                    # "No new tests." followed by the reason as its own sentence.
                    reason = following
                if _COVERED_BY_EXISTING_RE.search(reason) and not _NO_BEHAVIOR_CHANGE_RE.search(reason):
                    problem = problem or (line_number, _COVERED_BY_EXISTING_COMPLAINT)
                elif cls._reason_is_specific(reason):
                    return True, None
                elif pattern is _NO_NEW_TESTS_RE and not _TESTABILITY_RE.search(reason):
                    # "No new tests." or "No new tests needed." could mean either "no behavior change" or
                    # "a test isn't possible", so suggest both.
                    problem = problem or (line_number, (
                        "'{}' doesn't say why. If the change has no behavior change, say \"No behavior change.\" "
                        "If a test isn't possible, say why: \"No new tests: <reason>\".").format(sentence.rstrip('.')))
                else:
                    problem = problem or (line_number, "'{}' needs a specific reason why a test isn't possible.".format(sentence.rstrip('.')))
                break
            else:
                if _COULD_NOT_TEST_RE.search(sentence):
                    return True, None
                if _COVERED_BY_EXISTING_RE.search(sentence):
                    problem = problem or (line_number, _COVERED_BY_EXISTING_COMPLAINT)
        return False, problem

    def check(self, message, changed_files):
        """Report an error if the commit needs a test explanation and its message doesn't give one."""
        lines = message.splitlines()
        if not lines or not requires_test_explanation(changed_files):
            return
        title = lines[0].strip()
        if (_EXEMPT_TITLE_RE.match(title) or _BUILD_FIX_RE.search(title) or _TITLE_TEST_PROGRESSION_RE.match(title)
                or _TEST_PROGRESSION_RE.search(title)):
            return

        sentences = self._sentences(lines)
        placeholder_line = next((line_number for line_number, sentence, _ in sentences if _OOPS_RE.match(sentence)), None)
        explained, problem = self._evaluate(sentences)
        if explained:
            if placeholder_line:
                # For example, "No behavior change." in the description above a placeholder nobody removed.
                complaint = "Remove the leftover 'No new tests (OOPS!).' placeholder. The message already explains why there are no tests."
                self._handle_style_error(placeholder_line, 'commitmessage/tests', 5, complaint)
            return

        if placeholder_line:
            problem = (placeholder_line, "Replace the 'No new tests (OOPS!).' placeholder with an explanation.")
        line_number, complaint = problem or (1, "This commit changes product code but doesn't add or change any tests, and its message doesn't say why.")
        self._handle_style_error(line_number, 'commitmessage/tests', 5, '{}\n\n{}'.format(complaint, TEST_EXPLANATION_FORMATS))
