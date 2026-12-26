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

import unittest

from webkitpy.style.checkers.commit_message import (
    TEST_EXPLANATION_FORMATS,
    CommitMessageChecker,
    is_product_path,
    is_test_path,
    requires_test_explanation,
)

PRODUCT_FILES = ['Source/WebCore/dom/Element.cpp', 'Source/WebCore/dom/Element.h']


def commit_message(*body, title='Element::focus() should not crash when detached'):
    """Build a commit message in the shape prepare-commit-msg drafts."""
    return '\n'.join([
        title,
        'https://bugs.webkit.org/show_bug.cgi?id=300000',
        'rdar://problem/150000000',
        '',
        'Reviewed by Jane Doe.',
        '',
        'Element::focus() dereferenced the document after it was detached.',
        '',
    ] + list(body) + [
        '',
        '* Source/WebCore/dom/Element.cpp:',
        '(WebCore::Element::focus):',
        '* Source/WebCore/dom/Element.h:',
        '',
        'Canonical link: https://commits.webkit.org/300001@main',
    ]) + '\n'


class CommitMessageCheckerTest(unittest.TestCase):

    def errors_for(self, message, changed_files=PRODUCT_FILES):
        errors = []

        def handle_style_error(line_number, category, confidence, message):
            errors.append((line_number, category, confidence, message))
        CommitMessageChecker(handle_style_error).check(message, changed_files)
        return errors

    def assert_accepted(self, message, changed_files=PRODUCT_FILES):
        errors = self.errors_for(message, changed_files)
        self.assertEqual(errors, [], 'Unexpected error for:\n{}'.format(message))

    def assert_rejected(self, message, line_number, complaint, changed_files=PRODUCT_FILES):
        errors = self.errors_for(message, changed_files)
        self.assertEqual(len(errors), 1, 'Expected one error for:\n{}'.format(message))
        actual_line, category, confidence, text = errors[0]
        self.assertEqual(category, 'commitmessage/tests')
        self.assertEqual(confidence, 5)
        self.assertEqual(actual_line, line_number)
        self.assertEqual(text, '{}\n\n{}'.format(complaint, TEST_EXPLANATION_FORMATS))

    # Which commits need an explanation.

    def test_path_classification(self):
        self.assertTrue(is_product_path('Source/WebKit/UIProcess/WebPageProxy.cpp'))
        self.assertTrue(is_product_path('Source/JavaScriptCore/runtime/JSObject.h'))
        self.assertTrue(is_product_path('Source/ThirdParty/ANGLE/src/libANGLE/Context.cpp'))
        self.assertTrue(is_product_path('Source/ThirdParty/libwebrtc/Source/webrtc/modules/video_coding/h264_sps_pps_tracker.cc'))
        self.assertFalse(is_product_path('Source/ThirdParty/ANGLE/BUILD.gn'))
        self.assertFalse(is_product_path('Source/ThirdParty/ANGLE/changes.diff'))
        self.assertFalse(is_product_path('Source/ThirdParty/gtest/src/gtest.cc'))
        self.assertFalse(is_product_path('Source/WebCore/WebCore.xcodeproj/project.pbxproj'))
        self.assertFalse(is_product_path('Source/WebCore/CMakeLists.txt'))
        self.assertFalse(is_product_path('Source/WebCore/SaferCPPExpectations/UncountedCallArgsCheckerExpectations'))
        self.assertFalse(is_product_path('Tools/Scripts/check-webkit-style'))
        self.assertFalse(is_product_path('Source/WebKit/Configurations/AllowedSPI.toml'))
        self.assertFalse(is_product_path('Source/WebKit/gtk/NEWS'))
        self.assertTrue(is_test_path('LayoutTests/fast/dom/focus-detached.html'))
        self.assertTrue(is_test_path('LayoutTests/TestExpectations'))
        self.assertTrue(is_test_path('TestExpectations/apitests'))
        self.assertTrue(is_test_path('JSTests/stress/array-push.js'))
        self.assertTrue(is_test_path('Tools/TestWebKitAPI/Tests/WebKitCocoa/Navigation.mm'))
        self.assertTrue(is_test_path('Source/JavaScriptCore/b3/testb3_1.cpp'))
        self.assertFalse(is_test_path('Source/WebCore/dom/Element.cpp'))
        # Third-party libraries' own test suites.
        self.assertTrue(is_test_path('Source/ThirdParty/ANGLE/src/tests/gl_tests/BlendTest.cpp'))
        self.assertTrue(is_test_path('Source/ThirdParty/libwebrtc/Source/webrtc/modules/video_coding/h264_sps_pps_tracker_unittest.cc'))
        self.assertTrue(is_test_path('Source/ThirdParty/skia/tests/PathTest.cpp'))
        self.assertFalse(is_test_path('Source/ThirdParty/ANGLE/src/libANGLE/Context.cpp'))

    def test_requires_explanation_only_for_product_changes_without_tests(self):
        self.assertTrue(requires_test_explanation(PRODUCT_FILES))
        self.assertFalse(requires_test_explanation(PRODUCT_FILES + ['LayoutTests/fast/dom/focus-detached.html']))
        self.assertFalse(requires_test_explanation(PRODUCT_FILES + ['LayoutTests/platform/mac/TestExpectations']))
        self.assertFalse(requires_test_explanation(PRODUCT_FILES + ['TestExpectations/apitests']))
        self.assertFalse(requires_test_explanation(['Source/WebKit/Configurations/AllowedSPI.toml']))
        self.assertFalse(requires_test_explanation(['Source/WebKit/gtk/NEWS', 'Source/cmake/OptionsGTK.cmake']))
        self.assertFalse(requires_test_explanation(['Tools/Scripts/webkitpy/style/checker.py']))
        self.assertTrue(requires_test_explanation(['Source/ThirdParty/libwebrtc/Source/webrtc/api/peer_connection.cc']))
        self.assertFalse(requires_test_explanation([
            'Source/ThirdParty/ANGLE/src/libANGLE/renderer/metal/ContextMtl.mm',
            'Source/ThirdParty/ANGLE/src/tests/gl_tests/BlendTest.cpp']))
        self.assertFalse(requires_test_explanation(['Source/ThirdParty/gtest/src/gtest.cc']))
        self.assertFalse(requires_test_explanation(['Source/WebCore/Configurations/Version.xcconfig']))
        self.assertFalse(requires_test_explanation([]))

    def test_commits_with_tests_need_no_explanation(self):
        self.assert_accepted(commit_message('No new tests (OOPS!).'), PRODUCT_FILES + ['LayoutTests/fast/dom/focus-detached.html'])

    def test_commits_without_product_changes_need_no_explanation(self):
        self.assert_accepted(commit_message(), ['Tools/Scripts/webkitpy/style/checker.py'])

    # Accepted explanations.

    def test_no_behavior_change(self):
        self.assert_accepted(commit_message('No behavior change.'))
        self.assert_accepted(commit_message('No behavior change: renames FooBar to Baz.'))
        self.assert_accepted(commit_message('No change in behavior.'))
        self.assert_accepted(commit_message('No new tests (No behavior change).'))
        self.assert_accepted(commit_message('No new tests since there should be no behavioral differences.'))
        self.assert_accepted(commit_message('This is a pure refactoring.'))
        self.assert_accepted(commit_message('No new tests, covered by existing tests. No change in functionality.'))

    def test_fixes_existing_test(self):
        self.assert_accepted(commit_message('Fixes existing test: fast/dom/focus-detached.html'))
        self.assert_accepted(commit_message('Fixes existing tests:', '    fast/dom/focus-detached.html', '    fast/dom/focus-reattached.html'))
        self.assert_accepted(commit_message('fast/dom/focus-detached.html was crashing after 299000@main.'))
        self.assert_accepted(commit_message('This makes the imported/w3c/web-platform-tests/html/interaction/focus tests pass.'))
        self.assert_accepted(commit_message('Covered by existing tests.', title='REGRESSION(299000@main): TestWebKitAPI.Focus.Detached is a constant failure'))
        self.assert_accepted(commit_message(title='[GTK] Fix fast/dom/focus-detached.html'))

    def test_bulleted_lists_in_the_description(self):
        self.assert_accepted(commit_message('Fixes existing tests:', '* fast/dom/focus-detached.html', '* fast/dom/focus-reattached.html'))
        self.assert_accepted(commit_message('Fixes existing tests:', '- fast/dom/focus-detached.html', '- fast/dom/focus-reattached.html'))
        self.assert_accepted(commit_message('Changes:', '* Rename focusInternal() to focusImpl().', '* No behavior change.'))
        self.assert_accepted(commit_message('- No new tests: only reproduces on hardware with an external GPU.'))
        # A bullet whose first word ends in a colon is part of the description, not the file list.
        self.assert_accepted(commit_message('* Note: No behavior change.'))

    def test_no_new_tests_with_reason(self):
        self.assert_accepted(commit_message('No new tests: only reproduces on hardware with an external GPU.'))
        self.assert_accepted(commit_message('No new tests because the race depends on thread timing that a test cannot control.'))
        self.assert_accepted(commit_message('No new tests since there is no reliable reproduction.'))
        self.assert_accepted(commit_message('No new tests: a test will be added in https://bugs.webkit.org/show_bug.cgi?id=300002.'))
        self.assert_accepted(commit_message('No new tests. Layout tests cannot observe when idle-time work runs.'))
        self.assert_accepted(commit_message('No new tests.', 'Layout tests cannot observe when idle-time work runs.'))
        self.assert_accepted(commit_message("I couldn't write a test that reproduces the crash reliably."))

    def test_build_fixes(self):
        self.assert_accepted(commit_message(title='Fix the build after 300000@main'))
        self.assert_accepted(commit_message(title='[iOS] Build fix after 300000@main'))
        self.assert_accepted(commit_message(title='REGRESSION(300000@main): Broke the internal visionOS build'))
        self.assert_accepted(commit_message('Unreviewed build fix.'))

    def test_exempt_titles(self):
        self.assert_accepted(commit_message(title='Unreviewed, reverting 300000@main.'))
        self.assert_accepted(commit_message(title='Revert "Element::focus() should not crash when detached"'))
        self.assert_accepted(commit_message(title='Cherry-pick 300000@main (0123456789ab). https://bugs.webkit.org/show_bug.cgi?id=300000'))

    # Rejected messages.

    def test_no_explanation(self):
        self.assert_rejected(commit_message(), 1, "This commit changes product code but doesn't add or change any tests, and its message doesn't say why.")

    def test_placeholder(self):
        self.assert_rejected(commit_message('No new tests (OOPS!).'), 9, "Replace the 'No new tests (OOPS!).' placeholder with an explanation.")

    def test_no_new_tests_without_reason(self):
        # These could be attempts at "no behavior change" or at "a test isn't possible"; the error suggests both.
        def complaint(statement):
            return ("'{}' doesn't say why. If the change has no behavior change, say \"No behavior change.\" "
                    "If a test isn't possible, say why: \"No new tests: <reason>\".").format(statement)
        self.assert_rejected(commit_message('No new tests.'), 9, complaint('No new tests'))
        self.assert_rejected(commit_message('No new tests needed.'), 9, complaint('No new tests needed'))
        self.assert_rejected(commit_message('No new tests: N/A.'), 9, complaint('No new tests: N/A'))

    def test_not_directly_testable_without_reason(self):
        self.assert_rejected(
            commit_message('No new tests since this change is not directly testable.'), 9,
            "'No new tests since this change is not directly testable' needs a specific reason why a test isn't possible.")
        self.assert_rejected(commit_message('Not testable.'), 9, "'Not testable' needs a specific reason why a test isn't possible.")

    def test_covered_by_existing_tests_alone(self):
        complaint = ("'Covered by existing tests' doesn't say how existing tests cover this change. "
                     "If an existing test was failing without a TestExpectations entry and now passes, name it: "
                     "\"Fixes existing test: <test>\". If the change has no behavior change, say \"No behavior change.\"")
        self.assert_rejected(commit_message('Covered by existing tests.'), 9, complaint)
        self.assert_rejected(commit_message('No new tests, covered by existing tests.'), 9, complaint)
        self.assert_rejected(commit_message('Tested by the existing focus navigation test suites.'), 9, complaint)

    def test_leftover_placeholder(self):
        errors = self.errors_for(commit_message('No behavior change.', '', 'No new tests (OOPS!).'))
        complaint = "Remove the leftover 'No new tests (OOPS!).' placeholder. The message already explains why there are no tests."
        self.assertEqual(errors, [(11, 'commitmessage/tests', 5, complaint)])

    def test_first_problem_is_reported(self):
        self.assert_rejected(
            commit_message('No new tests (OOPS!).', '', 'Covered by existing tests.'), 9,
            "Replace the 'No new tests (OOPS!).' placeholder with an explanation.")

    def test_file_list_and_body_mentions_do_not_count(self):
        # Statements in the per-file notes, and passing mentions of a build error, are not explanations.
        message = commit_message().replace('(WebCore::Element::focus):', '(WebCore::Element::focus): No behavior change.')
        self.assert_rejected(message, 1, "This commit changes product code but doesn't add or change any tests, and its message doesn't say why.")
        # Per-file notes that span several paragraphs are still part of the file list.
        message = commit_message().replace('(WebCore::Element::focus):', '(WebCore::Element::focus):\nMoves the check earlier.\n\nNo behavior change.')
        self.assert_rejected(message, 1, "This commit changes product code but doesn't add or change any tests, and its message doesn't say why.")
        self.assert_rejected(
            commit_message('Including the header caused a build error on older SDKs, so forward-declare instead.'), 1,
            "This commit changes product code but doesn't add or change any tests, and its message doesn't say why.")

    def test_error_explains_the_formats(self):
        text = self.errors_for(commit_message())[0][3]
        for expected in ('No behavior change.', 'Fixes existing test: <test>', 'No new tests: <reason>', 'Covered by existing tests.'):
            self.assertIn(expected, text)


if __name__ == '__main__':
    unittest.main()
