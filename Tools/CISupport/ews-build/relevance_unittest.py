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

import ast
import os
import re
import unittest

from . import relevance
from .relevance import Relevance


def changes(*files):
    return '\n'.join(files).encode()


class RelevanceTestCase(unittest.TestCase):
    rule = None

    def assertRelevant(self, *files):
        self.assertTrue(self.rule.is_relevant(changes(*files)), files)

    def assertIrrelevant(self, *files):
        self.assertFalse(self.rule.is_relevant(changes(*files)), files)


class TestRelevance(unittest.TestCase):
    def test_requires_paths(self):
        with self.assertRaises(ValueError):
            Relevance()

    def test_accepts_str_and_bytes(self):
        rule = Relevance(include=[re.compile(rb'^Source/')])
        self.assertTrue(rule.is_relevant('+++ Source/WebCore/dom/Node.cpp'))
        self.assertTrue(rule.is_relevant(b'+++ Source/WebCore/dom/Node.cpp'))

    def test_empty_change_is_relevant(self):
        self.assertTrue(Relevance(include=[re.compile(rb'^Source/')]).is_relevant(b''))
        self.assertTrue(Relevance(exclude=[re.compile(rb'^docs/')]).is_relevant(b''))

    def test_include_matches_removed_files_by_path(self):
        rule = Relevance(include=[re.compile(rb'^Source/')])
        self.assertTrue(rule.is_relevant(b'--- Source/WebCore/dom/Node.cpp'))
        self.assertFalse(rule.is_relevant(b'--- docs/old.md'))

    def test_exclude_always_runs_removed_files(self):
        # GitHub lists removals and renames as '--- path', and a rename only keeps the new path.
        rule = Relevance(exclude=[re.compile(rb'^docs/')])
        self.assertTrue(rule.is_relevant(b'--- docs/old.md'))
        self.assertTrue(rule.is_relevant(b'+++ docs/other.md\n--- docs/moved.md'))

    def test_include_and_exclude(self):
        rule = Relevance(include=[re.compile(rb'^Source/')], exclude=[re.compile(rb'\.md$')])
        self.assertTrue(rule.is_relevant(b'+++ Source/WebCore/dom/Node.cpp'))
        self.assertFalse(rule.is_relevant(b'+++ Source/WebCore/README.md'))
        self.assertFalse(rule.is_relevant(b'+++ Tools/Scripts/foo.py'))

    def test_including_adds_paths(self):
        rule = Relevance(include=[re.compile(rb'^Source/')], exclude=[re.compile(rb'\.md$')])
        extended = rule.including([re.compile(rb'^Tools/')])
        self.assertTrue(extended.is_relevant(b'+++ Tools/Scripts/foo.py'))
        self.assertTrue(extended.is_relevant(b'+++ Source/WebCore/dom/Node.cpp'))
        self.assertFalse(extended.is_relevant(b'+++ Tools/Scripts/README.md'))
        self.assertFalse(rule.is_relevant(b'+++ Tools/Scripts/foo.py'))


class TestBuildRelevance(RelevanceTestCase):
    rule = relevance.BUILD

    def test_changes_without_build_inputs_are_skipped(self):
        for files in [
            ('+++ Websites/webkit.org/_posts/2026-10-19-foo.md',),
            ('+++ docs/porting-webkit.md', '+++ docs/images/diagram.png'),
            ('+++ metadata/contributors.json',),
            ('+++ Tools/CISupport/ews-build/steps.py', '+++ Tools/CISupport/build-webkit-org/loadConfig.py', '+++ Tools/CISupport/ews-app/ews/views/status.py'),
            ('+++ README.md', '+++ JSTests/README.md', '+++ LayoutTests/fast/README.md'),
            ('+++ Websites/webkit.org/foo.html', '+++ docs/bar.md', '+++ metadata/contributors.json'),
        ]:
            self.assertIrrelevant(*files)

    def test_editor_and_repository_metadata_is_skipped(self):
        for files in [
            ('+++ .claude/settings.json', '+++ .claude/plugins/.claude-plugin/marketplace.json'),
            ('+++ .claude/plugins/build-webkit/skills/xcode/scripts/build.sh',),
            ('+++ .codex/config.toml',),
            ('+++ .gemini/config.yaml',),
            ('+++ .github/CODEOWNERS', '+++ .github/pull_request_template.md'),
            ('+++ .github/workflows/ci.yml',),
            ('+++ .ccls', '+++ .dir-locals.el'),
            ('+++ .clang-format', '+++ .editorconfig', '+++ .swift-format'),
            ('+++ .gitattributes', '+++ .gitignore'),
        ]:
            self.assertIrrelevant(*files)

    def test_manual_tests_and_introduction_images_are_skipped(self):
        for files in [
            ('+++ ManualTests/timeout-test.php',),
            ('+++ ManualTests/NPN_Invoke/NPN_Invoke.xcodeproj/project.pbxproj',),
            ('+++ ManualTests/resources/spinbox.swf', '+++ ManualTests/gtk/resources/cell.cur'),
            ('+++ resources/js-wrapper.png', '+++ resources/xcode-add-file.png'),
        ]:
            self.assertIrrelevant(*files)

    def test_ci_web_servers_are_skipped(self):
        for files in [
            ('+++ Tools/CISupport/ews-build-webserver/master.cfg', '+++ Tools/CISupport/ews-build-webserver/buildbot.tac'),
            ('+++ Tools/CISupport/build-webkit-org-webserver/master.cfg',),
            ('+++ Tools/CISupport/ews-build-webserver/webkitcorepy',),
        ]:
            self.assertIrrelevant(*files)

    def test_standalone_developer_tools_are_skipped(self):
        for tool in [
            'CodeCoverage', 'CopyPermalink', 'CSSTestSuiteHarness', 'EWSTools', 'GCHeapInspector', 'IonGraph', 'mangleme',
            'ReducedFTL', 'Tracing', 'VisualStudio', 'WebEditingTester', 'WebKitBot',
        ]:
            self.assertIrrelevant(f'+++ Tools/{tool}/foo.txt')
            self.assertIrrelevant(f'+++ Tools/{tool}/nested/directory/foo.cpp', f'+++ Tools/{tool}/bar.sh')
        self.assertIrrelevant('+++ Tools/WebEditingTester/WebEditingTester.xcodeproj/project.pbxproj')
        self.assertIrrelevant('+++ Tools/mangleme/Makefile')
        self.assertIrrelevant('+++ Tools/VisualStudio/WebKit.natvis')
        self.assertIrrelevant('+++ Tools/Tracing/SystemTracePoints.plist')

    def test_resultsdbpy_is_skipped(self):
        self.assertIrrelevant('+++ Tools/Scripts/libraries/resultsdbpy/resultsdbpy/model/model.py')
        self.assertIrrelevant('+++ Tools/Scripts/libraries/resultsdbpy/setup.py', '+++ Tools/Scripts/libraries/resultsdbpy/README.md')

    def test_changes_with_build_inputs_need_a_build(self):
        for files in [
            ('+++ Source/WebCore/dom/Node.cpp',),
            ('+++ docs/a.md', '+++ Source/WebCore/dom/Node.cpp'),
            ('+++ Tools/CISupport/kill-old-processes',),
            ('+++ Tools/CISupport/built-product-archive',),
            ('+++ Tools/CISupport/Shared/steps.py',),
            ('+++ Source/WebKit/WPEPlatform/docs/overview.md',),
            ('+++ Tools/Scripts/docs/foo.py',),
            ('+++ SomeNewTopLevelDir/foo.txt',),
            ('+++ LayoutTests/fast/dom/foo.html',),
        ]:
            self.assertRelevant(*files)

    def test_build_inputs_mixed_with_skipped_paths_need_a_build(self):
        for skipped in [
            '+++ .github/CODEOWNERS', '+++ .gitignore', '+++ ManualTests/timeout-test.php', '+++ resources/js-wrapper.png',
            '+++ Tools/IonGraph/src/index.ts', '+++ Tools/Scripts/libraries/resultsdbpy/setup.py',
            '+++ Tools/CISupport/ews-build-webserver/master.cfg',
        ]:
            self.assertRelevant(skipped, '+++ Source/WebCore/dom/Node.cpp')
            self.assertRelevant('+++ CMakeLists.txt', skipped)

    def test_top_level_files_that_are_build_inputs_need_a_build(self):
        for file_name in [
            '.clangd', '.wkdev-sdk-version', 'CMakeLists.txt', 'CMakePresets.json', 'Makefile', 'Makefile.shared',
            '.sourcefilters', '.submitproject', '.metadata_never_index', 'vcpkg.json', 'TestExpectations',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_lookalikes_of_metadata_need_a_build(self):
        # Only the exact names at the top of the checkout are skipped.
        for file_name in [
            '.gitignore.orig', '.gitattributes-new', '.clang-format-ignore', '.editorconfig.bak', '.swift-format.json', '.ccls-cache',
            '.dir-locals.elc', 'gitignore', '.githubusercontent/foo', '.claude-plugin/plugin.json', '.claude.json', '.codex-cli/foo',
            '.gemini-extension/foo', 'Source/WebCore/inspector/.gitattributes', 'LayoutTests/.gitattributes', 'Tools/.gitignore',
            'Source/WebKit/.clang-format', 'Source/ThirdParty/libwebrtc/.github/foo.yml', 'Source/WebKit/.claude/plugins/foo.json',
            'LayoutTests/imported/w3c/web-platform-tests/.github/workflows/ci.yml',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_lookalikes_of_resources_and_manual_tests_need_a_build(self):
        for file_name in [
            'Source/WebCore/Resources/Info.plist', 'Source/WebKit/Resources/Signposts/SystemTracePoints.plist',
            'LayoutTests/resources/js-test.js', 'LayoutTests/http/tests/resources/foo.js', 'PerformanceTests/resources/runner.js',
            'Tools/Scripts/webkitpy/layout_tests/resources/foo.txt', 'resources-extra/foo.png', 'ManualTests-new/foo.html',
            'Source/ManualTests/foo.html', 'LayoutTests/ManualTests/foo.html', 'ManualTests.txt',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_developer_tools_with_build_inputs_need_a_build(self):
        for file_name in [
            # Listed as an input of the Copy Profiling Data build phase of the Xcode projects.
            'Tools/Profiling/Empty.profdata',
            # lldbWebKitTester is part of the Xcode workspace and the CMake build.
            'Tools/lldb/lldbWebKitTester/main.cpp', 'Tools/lldb/lldb_webkit.py',
            # Listed as inputs of a build phase of the WTF Xcode project.
            'Tools/clangd/update-clangd-config', 'Tools/clangd/clangd-config.yaml.tpl',
            # Added to the built product archive by built-product-archive.
            'Tools/WebKitArchiveSupport/run-webkit-archive', 'Tools/WebKitArchiveSupport/README',
            # Not covered by the rule.
            'Tools/FontWithFeatures/FontWithFeatures.xcodeproj/project.pbxproj', 'Tools/gdb/webkit/__init__.py', 'Tools/EditingHistory/foo.js',
            # Built by the Xcode workspace or CMake, or run by the test runners.
            'Tools/MiniBrowser/mac/AppDelegate.m', 'Tools/DumpRenderTree/mac/DumpRenderTree.mm', 'Tools/TestWebKitAPI/Tests/WTF/Vector.cpp',
            'Tools/WebKitTestRunner/main.cpp', 'Tools/Scripts/build-webkit', 'Tools/Scripts/run-webkit-tests', 'Tools/Scripts/webkitpy/port/base.py',
            'PerformanceTests/Speedometer/index.html', 'JSTests/stress/foo.js', 'WebDriverTests/TestExpectations.json',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_lookalikes_of_developer_tools_need_a_build(self):
        for file_name in [
            'Tools/IonGraph', 'Tools/IonGraph-old/foo.ts', 'Tools/WebKitBotX/foo.js', 'Tools/mangleme2/foo.c', 'Tools/VisualStudioCode/foo.json',
            'Tools/ReducedFTL.c', 'Tools/Scripts/IonGraph/foo.py', 'Source/JavaScriptCore/Tools/IonGraph/foo.ts', 'LayoutTests/Tools/mangleme/foo.html',
            'tools/foo.sh', 'Tools/Scripts/generate-coverage-data', 'Tools/Scripts/run-mangleme-tests',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_python_libraries_loaded_by_the_test_runners_need_a_build(self):
        for file_name in [
            # Imported by webkitscmpy, which webkitpy imports, so every runner built on webkitpy loads it.
            'Tools/Scripts/libraries/webkitbugspy/webkitbugspy/__init__.py', 'Tools/Scripts/libraries/webkitbugspy/webkitbugspy/tracker.py',
            'Tools/Scripts/libraries/webkitscmpy/webkitscmpy/commit.py', 'Tools/Scripts/libraries/webkitcorepy/webkitcorepy/__init__.py',
            # Only the resultsdbpy directory itself is skipped.
            'Tools/Scripts/libraries/resultsdbpy', 'Tools/Scripts/libraries/resultsdbpy-extra/foo.py', 'Tools/Scripts/resultsdbpy/foo.py',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_lookalikes_of_ci_support_directories_need_a_build(self):
        for file_name in [
            'Tools/CISupport/ews-build-webserver-old/master.cfg', 'Tools/CISupport/build-webkit-org-webserver2/master.cfg',
            'Tools/CISupport/ews-build-webserver', 'Tools/CISupport/ews-appx/foo.py', 'Tools/CISupport/Shared/steps.py',
            'Source/Tools/CISupport/ews-build-webserver/master.cfg',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_removed_or_renamed_files_need_a_build(self):
        self.assertRelevant('--- docs/old.md')
        self.assertRelevant('+++ docs/other.md', '--- docs/moved.md')
        for file_name in [
            '.github/CODEOWNERS', '.gitignore', 'ManualTests/timeout-test.php', 'resources/js-wrapper.png', 'Tools/IonGraph/src/index.ts',
            'Tools/CISupport/ews-build-webserver/master.cfg', 'Tools/Scripts/libraries/resultsdbpy/setup.py',
        ]:
            self.assertRelevant(f'--- {file_name}')
            self.assertRelevant(f'+++ {file_name}', f'--- {file_name}')

    def test_sdk_changes_need_a_build(self):
        self.assertRelevant('+++ .wkdev-sdk-version')

    def test_safer_cpp_expectations_are_skipped(self):
        for file_name in [
            'Source/WebCore/SaferCPPExpectations/NoDeleteCheckerExpectations',
            'Source/WebCore/PAL/SaferCPPExpectations/UncountedCallArgsCheckerExpectations',
            'Source/WebKit/SaferCPPExpectations/NoDeleteCheckerExpectations',
            'Source/WebKitLegacy/SaferCPPExpectations/NoUncountedMemberCheckerExpectations',
            'Source/WebGPU/SaferCPPExpectations/ForwardDeclCheckerExpectations',
            'Source/JavaScriptCore/SaferCPPExpectations/MemoryUnsafeCastCheckerExpectations',
            'Source/WTF/SaferCPPExpectations/NoDeleteCheckerExpectations',
        ]:
            self.assertIrrelevant(f'+++ {file_name}')
        self.assertIrrelevant(
            '+++ Source/WebCore/SaferCPPExpectations/NoDeleteCheckerExpectations',
            '+++ Source/WebKit/SaferCPPExpectations/UncountedCallArgsCheckerExpectations',
            '+++ docs/porting-webkit.md')

    def test_safer_cpp_expectations_next_to_code_need_a_build(self):
        # A header change updates its expectations too.
        self.assertRelevant(
            '+++ Source/WebCore/Modules/webauthn/cbor/CBORValue.h',
            '+++ Source/WebCore/SaferCPPExpectations/NoDeleteCheckerExpectations')

    def test_lookalikes_of_safer_cpp_expectations_need_a_build(self):
        for file_name in [
            'Source/WebCore/SaferCPPExpectationsHelper.cpp',
            'Source/SaferCPPExpectations/NoDeleteCheckerExpectations',
            'Tools/Scripts/SaferCPPExpectations/foo',
            'LayoutTests/SaferCPPExpectations/foo.html',
            'SaferCPPExpectations/NoDeleteCheckerExpectations',
            # New directories build until they are added.
            'Source/WebCore/Modules/SaferCPPExpectations/NoDeleteCheckerExpectations',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_api_test_expectations_are_not_build_inputs(self):
        for files in [
            ('+++ TestExpectations/apitests',),
            ('+++ Tools/TestWebKitAPI/glib/TestExpectations.json',),
            ('+++ TestExpectations/apitests', '+++ Tools/TestWebKitAPI/glib/TestExpectations.json'),
            ('+++ TestExpectations/apitests', '+++ docs/porting-webkit.md'),
        ]:
            self.assertIrrelevant(*files)

    def test_other_expectations_need_a_build(self):
        for files in [
            ('+++ TestExpectations/apitests', '+++ Source/WebCore/dom/Node.cpp'),
            ('+++ Tools/TestWebKitAPI/glib/TestExpectations.json', '+++ Tools/TestWebKitAPI/glib/CMakeLists.txt'),
            ('+++ TestExpectations/platform/mac/apitests',),
            ('+++ LayoutTests/TestExpectations',),
            ('+++ LayoutTests/platform/mac/TestExpectations',),
            ('+++ WebDriverTests/TestExpectations.json',),
            ('+++ Tools/TestWebKitAPI/Tests/WebKit/Foo.mm', '+++ TestExpectations/apitests'),
            ('--- TestExpectations/apitests',),
            ('--- Tools/TestWebKitAPI/glib/TestExpectations.json',),
        ]:
            self.assertRelevant(*files)


class TestAPITestsBuildRelevance(RelevanceTestCase):
    rule = relevance.API_TESTS_BUILD

    def test_relevant(self):
        for files in [
            ('+++ TestExpectations/apitests',),
            ('+++ TestExpectations/apitests', '+++ docs/porting-webkit.md'),
            ('+++ TestExpectations/apitests', '+++ Tools/TestWebKitAPI/glib/TestExpectations.json'),
            ('+++ Source/WebCore/dom/Node.cpp',),
            ('+++ Tools/TestWebKitAPI/glib/TestExpectations.json', '+++ Source/WebCore/dom/Node.cpp'),
            ('--- TestExpectations/apitests',),
            ('--- Tools/TestWebKitAPI/glib/TestExpectations.json',),
        ]:
            self.assertRelevant(*files)

    def test_irrelevant(self):
        for files in [
            ('+++ Tools/TestWebKitAPI/glib/TestExpectations.json',),
            ('+++ Tools/TestWebKitAPI/glib/TestExpectations.json', '+++ docs/porting-webkit.md'),
            ('+++ docs/porting-webkit.md',),
        ]:
            self.assertIrrelevant(*files)


class TestGLibAPITestsBuildRelevance(RelevanceTestCase):
    rule = relevance.GLIB_API_TESTS_BUILD

    def test_relevant(self):
        for files in [
            ('+++ Tools/TestWebKitAPI/glib/TestExpectations.json',),
            ('+++ Tools/TestWebKitAPI/glib/TestExpectations.json', '+++ docs/porting-webkit.md'),
            ('+++ TestExpectations/apitests', '+++ Tools/TestWebKitAPI/glib/TestExpectations.json'),
            ('+++ Source/WebCore/dom/Node.cpp',),
            ('+++ TestExpectations/apitests', '+++ Source/WebCore/dom/Node.cpp'),
            ('--- TestExpectations/apitests',),
            ('--- Tools/TestWebKitAPI/glib/TestExpectations.json',),
        ]:
            self.assertRelevant(*files)

    def test_irrelevant(self):
        for files in [
            ('+++ TestExpectations/apitests',),
            ('+++ TestExpectations/apitests', '+++ docs/porting-webkit.md'),
            ('+++ docs/porting-webkit.md',),
        ]:
            self.assertIrrelevant(*files)


class TestLayoutTestsRelevance(RelevanceTestCase):
    rule = relevance.LAYOUT_TESTS

    def test_changes_that_layout_tests_never_read_are_skipped(self):
        for files in [
            ('+++ Websites/webkit.org/foo.html', '+++ docs/bar.md', '+++ Tools/CISupport/ews-build/steps.py'),
            ('+++ Tools/TestWebKitAPI/Tests/WebKit/Foo.mm', '+++ Tools/TestWebKitAPI/Resources/foo.html', '+++ Tools/TestWebKitAPI/TestWebKitAPI.xcodeproj/project.pbxproj'),
            ('+++ TestExpectations/apitests',),
            ('+++ JSTests/stress/foo.js', '+++ JSTests/test262/test/foo.js'),
            ('+++ WebDriverTests/TestExpectations.json', '+++ WebDriverTests/imported/w3c/webdriver/tests/foo.py'),
            ('+++ Tools/minidriver/minidriver.xcodeproj/project.pbxproj',),
            ('+++ ManualTests/foo.html',),
            ('+++ Tools/Scripts/run-api-tests', '+++ Tools/Scripts/run-gtk-tests', '+++ Tools/Scripts/run-wpe-tests'),
            ('+++ Tools/Scripts/run-javascriptcore-tests', '+++ Tools/Scripts/run-webdriver-tests'),
            ('+++ Tools/Scripts/webkitpy/webdriver_tests/webdriver_test_runner.py',),
            ('+++ Tools/TestWebKitAPI/Tests/WebKit/Foo.mm', '+++ JSTests/stress/foo.js', '+++ docs/bar.md'),
        ]:
            self.assertIrrelevant(*files)

    def test_changes_that_layout_tests_read_need_a_run(self):
        for file_name in [
            'LayoutTests/fast/dom/foo.html',
            'LayoutTests/platform/ios/TestExpectations',
            'LayoutTests/imported/w3c/web-platform-tests/dom/foo.html',
            'Source/WebCore/dom/Node.cpp',
            'Tools/WebKitTestRunner/TestController.cpp',
            'Tools/DumpRenderTree/TestRunner.cpp',
            'Tools/Scripts/run-webkit-tests',
            'Tools/Scripts/webkitpy/layout_tests/run_webkit_tests.py',
            'Tools/Scripts/webkitpy/port/mac.py',
            'Tools/Scripts/run-api-tests-extra',
            'Tools/CISupport/Shared/steps.py',
            'Tools/Scripts/filter-test-logs',
            'SomeNewTopLevelDir/foo.txt',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_python_imported_by_the_ports_is_not_skipped(self):
        # webkitpy/port/darwin.py imports webkitpy.api_tests.runner.
        self.assertRelevant('+++ Tools/Scripts/webkitpy/api_tests/runner.py')
        self.assertRelevant('+++ Tools/Scripts/webkitpy/api_tests/blocklist.txt')

    def test_perf_runner_loaded_by_layout_tests_is_not_skipped(self):
        # LayoutTests/fast/harness/perftests loads PerformanceTests/resources/runner.js.
        self.assertRelevant('+++ PerformanceTests/resources/runner.js')
        self.assertRelevant('+++ PerformanceTests/Speedometer/foo.js')

    def test_unlisted_files_next_to_skipped_ones_are_not_skipped(self):
        self.assertRelevant('+++ Tools/TestWebKitAPIExtras/foo.cpp')
        self.assertRelevant('+++ Tools/Scripts/run-javascriptcore-tests-extra')
        self.assertRelevant('+++ TestExpectationsExtra/foo')
        self.assertRelevant('+++ Source/JSTests/foo.js')

    def test_removed_or_renamed_files_need_a_run(self):
        self.assertRelevant('--- Tools/TestWebKitAPI/Tests/WebKit/Foo.mm')
        self.assertRelevant('+++ JSTests/stress/foo.js', '--- JSTests/stress/moved.js')


class TestWPTTestsRelevance(RelevanceTestCase):
    rule = relevance.WPT_TESTS

    def test_changes_that_wpt_never_reads_are_skipped(self):
        for files in [
            ('+++ LayoutTests/fast/dom/foo.html', '+++ LayoutTests/fast/dom/foo-expected.txt'),
            ('+++ LayoutTests/http/tests/security/foo.html', '+++ LayoutTests/http/tests/resources/foo.js'),
            ('+++ LayoutTests/imported/blink/fast/foo.html', '+++ LayoutTests/imported/mozilla/foo.html'),
            ('+++ LayoutTests/platform/ios/fast/dom/foo-expected.txt', '+++ LayoutTests/platform/mac/http/tests/foo-expected.txt'),
            ('+++ LayoutTests/js/foo.html', '+++ LayoutTests/inspector/foo.html', '+++ LayoutTests/webgl/TestExpectations'),
            ('+++ Tools/TestWebKitAPI/Tests/WebKit/Foo.mm', '+++ JSTests/stress/foo.js', '+++ docs/bar.md'),
            ('+++ LayoutTests/fast/dom/foo.html', '+++ Tools/TestWebKitAPI/Tests/WebKit/Foo.mm'),
        ]:
            self.assertIrrelevant(*files)

    def test_layout_tests_paths_wpt_reads_need_a_run(self):
        for file_name in [
            'LayoutTests/imported/w3c/web-platform-tests/dom/foo.html',
            'LayoutTests/imported/w3c/web-platform-tests/css/css-grid/foo.html',
            'LayoutTests/imported/w3c/resources/config.json',
            'LayoutTests/imported/w3c/resources/resource-files.json',
            'LayoutTests/imported/w3c/common/foo.js',
            'LayoutTests/resources/testharnessreport.js',
            'LayoutTests/resources/testdriver-vendor.js',
            'LayoutTests/resources/foo.js',
            'LayoutTests/http/wpt/resources/foo.js',
            'LayoutTests/TestExpectations',
            'LayoutTests/tests-options.json',
            'LayoutTests/platform/ios/TestExpectations',
            'LayoutTests/platform/ios-wk2/TestExpectations',
            'LayoutTests/platform/mac/TestExpectationsRosetta',
            'LayoutTests/platform/mac-site-isolation/TestExpectations',
            'LayoutTests/platform/mac/imported/w3c/web-platform-tests/dom/foo-expected.txt',
            'LayoutTests/platform/ios/http/wpt/foo-expected.txt',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_changes_to_what_every_layout_test_queue_reads_need_a_run(self):
        for file_name in [
            'Source/WebCore/dom/Node.cpp',
            'Tools/WebKitTestRunner/TestController.cpp',
            'Tools/Scripts/run-webkit-tests',
            'Tools/Scripts/webkitpy/layout_tests/servers/web_platform_test_server.py',
            'Tools/Scripts/webkitpy/api_tests/runner.py',
            'PerformanceTests/resources/runner.js',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_mixed_changes_need_a_run(self):
        self.assertRelevant('+++ LayoutTests/fast/dom/foo.html', '+++ LayoutTests/imported/w3c/web-platform-tests/dom/foo.html')
        self.assertRelevant('+++ LayoutTests/fast/dom/foo.html', '+++ Source/WebCore/dom/Node.cpp')

    def test_removed_or_renamed_files_need_a_run(self):
        self.assertRelevant('--- LayoutTests/fast/dom/foo.html')
        self.assertRelevant('+++ LayoutTests/fast/dom/foo.html', '--- LayoutTests/fast/dom/moved.html')


class TestBuildOnlyRelevance(RelevanceTestCase):
    rule = relevance.BUILD_ONLY

    def test_changes_without_build_inputs_are_skipped(self):
        for files in [
            ('+++ Websites/webkit.org/_posts/2026-10-19-foo.md',),
            ('+++ docs/porting-webkit.md', '+++ metadata/contributors.json'),
            ('+++ Tools/CISupport/ews-build/steps.py', '+++ Tools/CISupport/ews-app/ews/views/status.py'),
            ('+++ README.md', '+++ JSTests/README.md', '+++ LayoutTests/fast/README.md'),
        ]:
            self.assertIrrelevant(*files)

    def test_changes_that_only_touch_tests_are_skipped(self):
        for files in [
            ('+++ LayoutTests/fast/foo.html',),
            ('+++ LayoutTests/fast/foo.html', '+++ LayoutTests/fast/foo-expected.txt', '+++ LayoutTests/fast/resources/foo.js'),
            ('+++ LayoutTests/platform/mac/TestExpectations', '+++ LayoutTests/TestExpectations'),
            ('+++ LayoutTests/imported/w3c/web-platform-tests/webdriver/tests/support/helpers.py',),
            ('+++ LayoutTests/imported/w3c/web-platform-tests/WebIDL/foo.html', '+++ LayoutTests/imported/w3c/resources/import-expectations.json'),
            ('+++ JSTests/stress/foo.js',),
            ('+++ JSTests/test262/expectations.yaml', '+++ JSTests/microbenchmarks/foo.js'),
            ('+++ WebDriverTests/TestExpectations.json',),
            ('+++ WebDriverTests/imported/w3c/webdriver/tests/foo.py',),
            ('+++ TestExpectations/apitests',),
            ('+++ Tools/TestWebKitAPI/glib/TestExpectations.json',),
            ('+++ LayoutTests/fast/foo.html', '+++ JSTests/stress/foo.js', '+++ WebDriverTests/TestExpectations.json', '+++ TestExpectations/apitests'),
            ('+++ LayoutTests/fast/foo.html', '+++ docs/foo.md', '+++ Websites/webkit.org/foo.html'),
            ('+++ layouttests/fast/foo.html',),
        ]:
            self.assertIrrelevant(*files)

    def test_changes_with_build_inputs_need_a_build(self):
        for files in [
            ('+++ Source/WebCore/dom/Node.cpp',),
            ('+++ LayoutTests/fast/foo.html', '+++ Source/WebCore/dom/Node.cpp'),
            ('+++ JSTests/stress/foo.js', '+++ Source/JavaScriptCore/runtime/JSObject.cpp'),
            ('+++ TestExpectations/apitests', '+++ Tools/Scripts/build-webkit'),
            ('+++ Source/WebCore/LayoutTests/foo.cpp',),
            ('+++ Tools/Scripts/run-webkit-tests',),
            ('+++ Tools/WebKitTestRunner/TestController.cpp',),
            ('+++ SomeNewTopLevelDir/foo.txt',),
        ]:
            self.assertRelevant(*files)

    def test_testwebkitapi_and_performancetests_are_not_excluded(self):
        # Xcode builds compile TestWebKitAPI and CMake builds PerformanceTests/MallocBench.
        for files in [
            ('+++ Tools/TestWebKitAPI/Tests/WebKit/Foo.cpp',),
            ('+++ Tools/TestWebKitAPI/Tests/WebKitCocoa/Foo.mm', '+++ LayoutTests/fast/foo.html'),
            ('+++ Tools/TestWebKitAPI/TestWebKitAPI.xcodeproj/project.pbxproj',),
            ('+++ Tools/TestWebKitAPI/CMakeLists.txt',),
            ('+++ PerformanceTests/MallocBench/MallocBench/main.cpp',),
            ('+++ PerformanceTests/CMakeLists.txt',),
            ('+++ PerformanceTests/Speedometer/index.html', '+++ JSTests/stress/foo.js'),
        ]:
            self.assertRelevant(*files)

    def test_removed_or_renamed_files_need_a_build(self):
        # Like BUILD, we can't tell what a rename removed, so removals and renames always run.
        self.assertRelevant('--- LayoutTests/fast/old.html')
        self.assertRelevant('+++ LayoutTests/fast/new.html', '--- LayoutTests/fast/moved.html')

    def test_skips_a_superset_of_build(self):
        for pattern in relevance.NO_BUILD_INPUTS + relevance.GLIB_API_TEST_EXPECTATIONS:
            self.assertIn(pattern, relevance.NO_BUILD_ONLY_INPUTS)


class TestXcodeBuildRelevance(RelevanceTestCase):
    rule = relevance.XCODE_BUILD

    def test_cmake_only_changes_are_skipped(self):
        for files in [
            ('+++ CMakeLists.txt',),
            ('+++ CMakePresets.json',),
            ('+++ Source/cmake/WebKitMacros.cmake',),
            ('+++ Source/cmake/OptionsGTK.cmake', '+++ Source/cmake/OptionsWin.cmake'),
            ('+++ Source/cmake/process-info-plist', '+++ Source/cmake/write-header-maps.py'),
            ('+++ Source/WebCore/PlatformCocoa.cmake',),
            ('+++ Source/WebCore/platform/Skia.cmake', '+++ Tools/TestWebKitAPI/CMakeLists.txt'),
            ('+++ Source/ThirdParty/gtest/cmake/Config.cmake.in',),
            ('+++ Source/WebKit/CMakeLists.txt', '+++ docs/Build.md'),
        ]:
            self.assertIrrelevant(*files)

    def test_changes_with_xcode_build_inputs_need_a_build(self):
        for files in [
            ('+++ Source/WebCore/PlatformCocoa.cmake', '+++ Source/WebCore/dom/Node.cpp'),
            ('+++ Source/WebKit/CMakeLists.txt', '+++ Source/WebKit/Sources.txt'),
            ('+++ Source/WebCore/WebCore.xcodeproj/project.pbxproj',),
            ('+++ Configurations/CommonBase.xcconfig',),
            ('+++ Source/WebCore/cmake/foo.cpp',),
            ('+++ LayoutTests/fast/foo.html',),
        ]:
            self.assertRelevant(*files)


class TestAPITestsRelevance(RelevanceTestCase):
    rule = relevance.API_TESTS

    def test_changes_without_api_test_inputs_are_skipped(self):
        for files in [
            ('+++ LayoutTests/fast/dom/foo.html',),
            ('+++ LayoutTests/fast/dom/foo.html', '+++ LayoutTests/fast/dom/foo-expected.txt'),
            ('+++ LayoutTests/platform/mac/TestExpectations',),
            ('+++ LayoutTests/imported/w3c/web-platform-tests/dom/foo.html', '+++ docs/bar.md'),
            ('+++ LayoutTests/media/video-play.html', '+++ LayoutTests/media/content/test.mp4'),
            ('+++ JSTests/stress/foo.js', '+++ JSTests/test262/test/foo.js'),
            ('+++ WebDriverTests/TestExpectations.json', '+++ ManualTests/foo.html'),
            ('+++ PerformanceTests/Speedometer/index.html',),
            ('+++ Tools/WebKitTestRunner/TestController.cpp', '+++ Tools/minidriver/minidriver.xcodeproj/project.pbxproj'),
            ('+++ Tools/Scripts/run-webkit-tests', '+++ Tools/Scripts/run-javascriptcore-tests', '+++ Tools/Scripts/run-webdriver-tests'),
            ('+++ Tools/Scripts/webkitpy/webdriver_tests/webdriver_test_runner.py', '+++ Tools/Scripts/webkitpy/benchmark_runner/benchmark_runner.py'),
            ('+++ LayoutTests/fast/dom/foo.html', '+++ JSTests/stress/foo.js', '+++ Tools/WebKitTestRunner/TestController.cpp', '+++ docs/bar.md'),
            ('+++ docs/porting-webkit.md',),
            ('+++ metadata/contributors.json',),
        ]:
            self.assertIrrelevant(*files)

    def test_changes_with_api_test_inputs_run_api_tests(self):
        for files in [
            ('+++ Source/WebCore/dom/Node.cpp',),
            ('+++ LayoutTests/fast/dom/foo.html', '+++ Source/WebCore/dom/Node.cpp'),
            ('+++ LayoutTests/fast/dom/foo.html', '+++ Tools/TestWebKitAPI/Tests/WebKit/Foo.mm'),
            ('+++ JSTests/stress/foo.js', '+++ Source/JavaScriptCore/runtime/JSObject.cpp'),
            ('+++ Tools/TestWebKitAPI/Resources/eme-clearkey-mse-video.html',),
            ('+++ Tools/TestRunnerShared/TestFeatures.cpp',),
            ('+++ TestExpectations/apitests',),
            ('+++ TestExpectations/platform/mac/apitests',),
            ('+++ Tools/glib/api_test_runner.py',),
            ('+++ Tools/Scripts/run-api-tests',),
            ('+++ Tools/Scripts/run-gtk-tests',),
            ('+++ Tools/Scripts/run-wpe-tests',),
            ('+++ Tools/Scripts/webkitpy/api_tests/runner.py',),
            ('+++ Tools/Scripts/webkitpy/port/base.py',),
            ('+++ Tools/DumpRenderTree/mac/LayoutTestHelper.m',),
            ('+++ Tools/DumpRenderTree/Bindings/CodeGeneratorDumpRenderTree.pm',),
            ('+++ SomeNewTopLevelDir/LayoutTests/foo.html',),
            ('+++ SomeNewTopLevelDir/JSTests/foo.js',),
        ]:
            self.assertRelevant(*files)

    def test_layout_tests_loaded_by_api_tests_run_api_tests(self):
        # TestWebKitAPI/Resources/eme-clearkey-mse-video.html loads these.
        for file_name in [
            'LayoutTests/media/media-source/media-source-loader-simple.js',
            'LayoutTests/media/encrypted-media/clearKey/encrypted-media-clearKey-handler.js',
            'LayoutTests/media/content/encrypted/segments/VideoClearKeyCenc-seg-0.mp4',
            'LayoutTests/media/content/encrypted/segments/AudioClearKeyCenc-seg-3.mp4',
        ]:
            self.assertRelevant(f'+++ {file_name}')
            self.assertRelevant('+++ LayoutTests/fast/dom/foo.html', f'+++ {file_name}')

    def test_webkitpy_used_by_api_test_runners_runs_api_tests(self):
        # run-api-tests and the port classes import from webkitpy/layout_tests.
        self.assertRelevant('+++ Tools/Scripts/webkitpy/layout_tests/views/metered_stream.py')
        self.assertRelevant('+++ Tools/Scripts/webkitpy/layout_tests/models/test_expectations.py')

    def test_removed_or_renamed_files_run_api_tests(self):
        self.assertRelevant('--- LayoutTests/fast/dom/old.html')
        self.assertRelevant('+++ LayoutTests/fast/dom/new.html', '--- LayoutTests/fast/dom/moved.html')
        self.assertRelevant('--- JSTests/stress/old.js')


class TestJSCRelevance(RelevanceTestCase):
    rule = relevance.JSC

    def test_relevant(self):
        for file_name in [
            'JSTests/stress/foo.js', 'Source/JavaScriptCore/runtime/JSObject.cpp', 'Source/WTF/wtf/Vector.h',
            'Source/bmalloc/bmalloc/Heap.cpp', 'Makefile', 'Source/Makefile.shared', 'Tools/Scripts/build-webkit',
            'Tools/Scripts/build-jsc', 'Tools/Scripts/run-jsc-stress-tests', 'Tools/Scripts/run-javascriptcore-tests',
            'Tools/Scripts/webkitdirs.pm', 'Source/cmake/OptionsJSCOnly.cmake', 'LayoutTests/js/dom/foo.html',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_irrelevant(self):
        self.assertIrrelevant('+++ Source/WebCore/dom/Node.cpp', '+++ LayoutTests/fast/dom/foo.html')

    def test_build_jsc_inputs_are_relevant(self):
        for file_name in [
            'CMakeLists.txt', 'Source/CMakeLists.txt', 'Tools/CMakeLists.txt', 'Source/WebGPU/CMakeLists.txt',
            'Configurations/Version.xcconfig', 'Configurations/CommonBase.xcconfig',
            'Configurations/Scripts/generate-deployment-target-xcconfig.py',
            'Source/ThirdParty/unifdef/CMakeLists.txt', 'Source/ThirdParty/unifdef/unifdef.c',
            'Tools/Scripts/webkitperl/BuildSubproject.pm', 'Tools/Scripts/webkitperl/FeatureList.pm',
            'Tools/Scripts/VCSUtils.pm',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_suites_outside_jstests_are_relevant(self):
        for file_name in [
            'LayoutTests/fast/regex/script-tests/assertion.js',
            'LayoutTests/fast/regex/assertion-expected.txt',
            'LayoutTests/resources/standalone-pre.js', 'LayoutTests/resources/standalone-post.js',
            'LayoutTests/imported/w3c/web-platform-tests/wasm/core/js/foo.any.js',
            'LayoutTests/imported/w3c/web-platform-tests/wasm/jsapi/foo.any-expected.txt',
            'LayoutTests/imported/w3c/web-platform-tests/resources/testharness.js',
            'PerformanceTests/SunSpider/tests/sunspider-1.0/3d-cube.js', 'PerformanceTests/SunSpider/profiler-test.yaml',
            'PerformanceTests/JetStream/cdjs/cdjs-tests.yaml', 'PerformanceTests/JetStream2/wasm-cli.js',
            'PerformanceTests/ARES-6/Air/airjs-tests.yaml', 'PerformanceTests/ARES-6/Basic/basic-tests.yaml',
            'Tools/Scripts/display-profiler-output',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_removed_inputs_are_relevant(self):
        for file_name in ['CMakeLists.txt', 'Configurations/Version.xcconfig', 'LayoutTests/resources/standalone-pre.js']:
            self.assertRelevant(f'--- {file_name}')

    def test_files_next_to_the_inputs_are_irrelevant(self):
        for file_name in [
            'Source/WebCore/CMakeLists.txt', 'Source/WebKit/CMakeLists.txt', 'Source/ThirdParty/ANGLE/CMakeLists.txt',
            'Source/WebGPU/WebGPU/CMakeLists.txt', 'Source/WebGPU/WGSL/CMakeLists.txt', 'Tools/TestWebKitAPI/CMakeLists.txt',
            'Tools/Scripts/run-webkit-tests', 'Tools/Scripts/webkitpy/common/foo.py',
            'Tools/Scripts/webkitperl/LoadAsModule.pm', 'Tools/Scripts/webkitperl/webkitdirs_unittest/foo.pl',
            'Tools/Scripts/webkitperl/prepare-ChangeLog_unittest/resources/foo.txt',
            'LayoutTests/fast/regex/assertion.html', 'LayoutTests/fast/regex/dom/foo.html',
            'LayoutTests/platform/ios/fast/regex/assertion-expected.txt',
            'LayoutTests/resources/js-test.js', 'LayoutTests/resources/testharness.js', 'LayoutTests/resources/standalone-extra.js',
            'LayoutTests/imported/w3c/web-platform-tests/css/css-grid/foo.html',
            'LayoutTests/imported/w3c/web-platform-tests/resources/testharnessreport.js',
            'LayoutTests/imported/w3c/web-platform-tests/wasm-extra/foo.js',
            'PerformanceTests/Speedometer/index.html', 'PerformanceTests/MotionMark/index.html', 'PerformanceTests/resources/runner.js',
        ]:
            self.assertIrrelevant(f'+++ {file_name}')


class TestWK1TestsRelevance(RelevanceTestCase):
    rule = relevance.WK1_TESTS

    def test_relevant(self):
        for file_name in [
            'Source/WebKitLegacy/mac/WebView/WebView.mm', 'Source/WebCore/dom/Node.cpp', 'Source/WebInspectorUI/foo.js',
            'Source/WebDriver/Session.cpp', 'Source/WTF/wtf/Vector.h', 'Source/bmalloc/bmalloc/Heap.cpp',
            'Source/JavaScriptCore/runtime/JSObject.cpp', 'Source/ThirdParty/ANGLE/foo.cpp', 'LayoutTests/fast/dom/foo.html',
            'Tools/Scripts/run-webkit-tests',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_irrelevant(self):
        self.assertIrrelevant('+++ Source/WebKit/UIProcess/WebPageProxy.cpp', '+++ JSTests/stress/foo.js')


class TestWebKitPyTestsRelevance(RelevanceTestCase):
    rule = relevance.WEBKITPY_TESTS

    def test_relevant(self):
        for file_name in [
            'Tools/Scripts/webkitpy/common/foo.py', 'Tools/Scripts/libraries/webkitscmpy/foo.py',
            'Tools/Scripts/commit-log-editor', 'Source/WebKit/Scripts/generate-message-receiver.py', 'metadata/contributors.json',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_irrelevant(self):
        self.assertIrrelevant('+++ Source/WebCore/dom/Node.cpp', '+++ Tools/CISupport/ews-build/steps.py')

    def test_every_test_tree_is_relevant(self):
        # The trees test-webkitpy registers in webkitpy/test/main.py.
        for file_name in [
            'Tools/Scripts/swift/rebuild_trigger.py',
            'Tools/Scripts/webkitpy/common/foo.py',
            'Tools/Scripts/test262/runner.py',
            'Tools/Scripts/libraries/webkitcorepy/webkitcorepy/foo.py',
            'Tools/Scripts/libraries/webkitbugspy/webkitbugspy/foo.py',
            'Tools/Scripts/libraries/webkitscmpy/webkitscmpy/foo.py',
            'Tools/Scripts/libraries/webkitflaskpy/webkitflaskpy/foo.py',
            'Tools/Scripts/libraries/reporelaypy/reporelaypy/foo.py',
            'Tools/Scripts/libraries/webkitapipy/webkitapipy/foo.py',
            'Tools/Scripts/webkit-sysprof/webkitsysprof/foo.py',
            'Source/WebKit/Scripts/generate-message-receiver.py',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_what_the_tests_run_or_read_is_relevant(self):
        for file_name in [
            'Tools/Scripts/test-webkitpy',
            'Tools/Scripts/hooks/prepare-commit-msg', 'Tools/Scripts/hooks/pre-commit', 'Tools/Scripts/hooks/pre-push',
            'Tools/Scripts/swift/__init__.py',
        ]:
            self.assertRelevant(f'+++ {file_name}')
            self.assertRelevant(f'--- {file_name}')

    def test_files_next_to_the_inputs_are_irrelevant(self):
        for file_name in [
            'Tools/Scripts/test-webkitperl', 'Tools/Scripts/test-webkitpy-extra', 'Tools/Scripts/run-webkit-tests',
            'Tools/Scripts/webkitperl/FeatureList.pm', 'Tools/Scripts/hooks-extra/foo', 'Tools/Scripts/swift-extra/foo',
        ]:
            self.assertIrrelevant(f'+++ {file_name}')


class TestServicesRelevance(RelevanceTestCase):
    rule = relevance.SERVICES

    def test_relevant(self):
        for file_name in [
            'Tools/CISupport/build-webkit-org/steps.py', 'Tools/CISupport/ews-build/steps.py', 'Tools/CISupport/Shared/steps.py',
            'Tools/Scripts/libraries/resultsdbpy/foo.py', 'Tools/Scripts/libraries/webkitcorepy/foo.py',
            'Tools/Scripts/libraries/webkitscmpy/foo.py', 'Tools/Scripts/webkitpy/autoinstalled/twisted.py',
            'Tools/Scripts/webkitpy/__init__.py',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_irrelevant(self):
        self.assertIrrelevant('+++ Source/WebCore/dom/Node.cpp', '+++ Tools/Scripts/webkitpy/common/foo.py')

    def test_web_servers_and_ews_app_are_relevant(self):
        # The build queues skip ews-app, so Services-EWS is the queue that has to run for it.
        for file_name in [
            'Tools/CISupport/build-webkit-org-webserver/master.cfg', 'Tools/CISupport/build-webkit-org-webserver/buildbot.tac',
            'Tools/CISupport/ews-build-webserver/master.cfg', 'Tools/CISupport/ews-build-webserver/buildbot.tac',
            'Tools/CISupport/ews-app/manage.py', 'Tools/CISupport/ews-app/ews/views/status.py',
            'Tools/CISupport/ews-app/ews-app/settings.py',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_scripts_the_unit_tests_run_or_load_are_relevant(self):
        for file_name in [
            'Tools/CISupport/run-tests', 'Tools/CISupport/buildbot-cmd', 'Tools/CISupport/ensure-free-disk-space',
            'Tools/CISupport/built-product-archive', 'Tools/CISupport/built_product_archive_unittest.py',
        ]:
            self.assertRelevant(f'+++ {file_name}')
            self.assertRelevant(f'--- {file_name}')

    def test_perl_tests_the_relevance_tests_read_are_relevant(self):
        for file_name in [
            'Tools/Scripts/webkitperl/preprocessor_unittest/generatePlatformArgs.pl',
            'Tools/Scripts/webkitperl/LoadAsModule.pm',
        ]:
            self.assertRelevant(f'+++ {file_name}')
            self.assertRelevant(f'--- {file_name}')
        self.assertIrrelevant('+++ Tools/Scripts/webkitperl/prepare-ChangeLog_unittest/resources/cpp_unittests.cpp')

    def test_libraries_the_resultsdbpy_tests_import_are_relevant(self):
        for file_name in [
            'Tools/Scripts/libraries/webkitflaskpy/webkitflaskpy/util.py',
            'Tools/Scripts/libraries/webkitbugspy/webkitbugspy/bugzilla.py',
            'Tools/Scripts/libraries/webkitscmpy/webkitscmpy/commit.py',
            'Tools/Scripts/libraries/webkitcorepy/webkitcorepy/autoinstall.py',
            'Tools/Scripts/libraries/resultsdbpy/resultsdbpy/run-tests',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_files_next_to_the_inputs_are_irrelevant(self):
        for file_name in [
            'Tools/CISupport/kill-old-processes', 'Tools/CISupport/download-built-product', 'Tools/CISupport/clean-build',
            'Tools/CISupport/safer-cpp-swift-version', 'Tools/CISupport/run-tests-extra', 'Tools/CISupport/built-product-archive-extra',
            'Tools/CISupport/ews-app-extra/foo.py', 'Tools/CISupport/Shared-extra/foo.py',
            'Tools/Scripts/libraries/reporelaypy/reporelaypy/foo.py', 'Tools/Scripts/libraries/webkitapipy/webkitapipy/foo.py',
            'Tools/Scripts/libraries/webkitexpectationspy/webkitexpectationspy/foo.py',
            'Tools/Scripts/libraries/webkitcorepy-extra/foo.py',
            'Tools/Scripts/webkitpy/__init__.pyc', 'Tools/Scripts/webkitpy/autoinstalled.py',
            'docs/Tools/CISupport/ews-build/steps.py',
        ]:
            self.assertIrrelevant(f'+++ {file_name}')


class TestWebKitPerlTestsRelevance(RelevanceTestCase):
    rule = relevance.WEBKITPERL_TESTS

    REPOSITORY_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..', '..'))
    LOAD_AS_MODULE_RE = re.compile(r'^\s*use LoadAsModule qw\(\s*\w+\s+([\w-]+)\s*\)', re.MULTILINE)
    REQUIRE_SCRIPT_RE = re.compile(r'^\s*require\s+"([\w-]+)"\s*;', re.MULTILINE)
    CATFILE_RE = re.compile(r'catfile\([^;]*?"(Tools|Source)"((?:\s*,\s*"[^"]+")+)\s*\)')

    def scripts_used_by_perl_tests(self):
        # test-webkitperl itself, plus the repository scripts the tests under Tools/Scripts/webkitperl load or run.
        scripts = {'Tools/Scripts/test-webkitperl'}
        tests_directory = os.path.join(self.REPOSITORY_ROOT, 'Tools', 'Scripts', 'webkitperl')
        self.assertTrue(os.path.isdir(tests_directory), tests_directory)
        for directory, _, file_names in os.walk(tests_directory):
            for file_name in file_names:
                if not file_name.endswith(('.pl', '.pm')):
                    continue
                with open(os.path.join(directory, file_name), encoding='utf-8', errors='replace') as file:
                    contents = file.read()
                scripts.update(f'Tools/Scripts/{name}' for name in self.LOAD_AS_MODULE_RE.findall(contents))
                scripts.update(f'Tools/Scripts/{name}' for name in self.REQUIRE_SCRIPT_RE.findall(contents))
                for match in self.CATFILE_RE.finditer(contents):
                    scripts.add('/'.join([match.group(1)] + re.findall(r'"([^"]+)"', match.group(2))))
        return sorted(scripts)

    def test_relevant(self):
        for file_name in [
            'Tools/Scripts/test-webkitperl', 'Tools/Scripts/webkitdirs.pm', 'Tools/Scripts/VCSUtils.pm',
            'Tools/Scripts/webkitperl/FeatureList.pm', 'Tools/Scripts/webkitperl/LoadAsModule.pm',
            'Tools/Scripts/webkitperl/webkitdirs_unittest/splitVersion.pl',
            'Tools/Scripts/webkitperl/prepare-ChangeLog_unittest/resources/cpp_unittests.cpp',
            'Tools/Scripts/webkitperl/prepare-ChangeLog_unittest/resources/cpp_unittests-expected.txt',
            'Tools/Scripts/webkitperl/preprocessor_unittest/resources/platform/wtf/Platform.h',
            'Tools/Scripts/prepare-ChangeLog', 'Tools/Scripts/run-leaks', 'Tools/Scripts/filter-build-webkit',
            'Tools/Scripts/cross-toolchain-helper', 'Source/WTF/Scripts/generate-platform-args', 'Source/cmake/WebKitMacros.cmake',
            'Source/WebCore/bindings/scripts/preprocessor.pm', 'Source/WebCore/bindings/scripts/CodeGeneratorJS.pm',
            'Tools/Scripts/NewModule.PM', 'Source/WebKit/Scripts/new-generator.pl',
        ]:
            self.assertRelevant('+++ Source/WebCore/dom/Node.cpp', f'+++ {file_name}')

    def test_removed_files_are_relevant(self):
        self.assertRelevant('--- Tools/Scripts/webkitperl/VCSUtils_unittest/parseDiff.pl')
        self.assertRelevant('--- Tools/Scripts/VCSUtils.pm')
        self.assertRelevant('--- Tools/Scripts/filter-build-webkit')

    def test_irrelevant(self):
        for file_name in [
            'Source/WebCore/dom/Node.cpp', 'LayoutTests/fast/dom/foo.html', 'Tools/Scripts/run-webkit-tests',
            'Tools/Scripts/build-webkit', 'Tools/Scripts/webkitpy/common/foo.py', 'Tools/Scripts/commit-log-editor',
            'Tools/CISupport/ews-build/steps.py', 'Source/WTF/Scripts/generate-unified-source-bundles.py',
            'Source/WTF/wtf/Vector.h', 'docs/porting-webkit.md',
        ]:
            self.assertIrrelevant(f'+++ {file_name}')
        self.assertIrrelevant('+++ Source/WebCore/dom/Node.cpp', '+++ LayoutTests/fast/dom/foo.html', '--- docs/old.md')

    def test_scripts_used_by_perl_tests_are_relevant(self):
        # Fails when a test under Tools/Scripts/webkitperl starts loading or running a script this rule does not cover.
        scripts = self.scripts_used_by_perl_tests()
        self.assertGreater(len(scripts), 1, scripts)
        for script in scripts:
            self.assertTrue(os.path.isfile(os.path.join(self.REPOSITORY_ROOT, script)), script)
            self.assertRelevant(f'+++ {script}')
            self.assertRelevant(f'--- {script}')


class TestSaferCPPRelevance(RelevanceTestCase):
    rule = relevance.SAFER_CPP

    def test_relevant(self):
        for file_name in [
            'Source/WebKit/UIProcess/WebPageProxy.cpp', 'Tools/Scripts/build-and-analyze',
            'Tools/CISupport/Shared/download-and-install-build-tools', 'Tools/CISupport/safer-cpp-swift-version',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_source_in_analyzed_projects_is_relevant(self):
        for file_name in [
            'Source/WebCore/dom/Node.cpp', 'Source/WebCore/platform/mac/ScrollbarThemeMac.mm', 'Source/WebCore/PAL/pal/spi/cocoa/FoundationSPI.h',
            'Source/WebKit/UIProcess/WebPageProxy.cpp', 'Source/WebKitLegacy/mac/WebView/WebView.mm', 'Source/WebGPU/WebGPU/Device.mm',
            'Source/JavaScriptCore/runtime/JSObject.cpp', 'Source/WTF/wtf/Vector.h',
            'Source/bmalloc/bmalloc/TZoneHeap.h', 'Source/bmalloc/libpas/src/libpas/pas_heap.c', 'Source/bmalloc/bmalloc.xcodeproj/project.pbxproj',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_expectations_and_project_settings_are_relevant(self):
        for file_name in [
            'Source/WebCore/SaferCPPExpectations/ForwardDeclCheckerExpectations',
            'Source/WebKit/SaferCPPExpectations/UncountedCallArgsCheckerExpectations',
            'Source/WebCore/WebCore.xcodeproj/project.pbxproj', 'Source/WebKit/Configurations/WebKit.xcconfig',
            'Source/WebCore/DerivedSources.make', 'Source/WebKit/DerivedSources-input.xcfilelist',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_files_that_generate_sources_are_relevant(self):
        # Next to the documentation and images that are skipped, these generate headers and sources.
        for file_name in [
            'Source/JavaScriptCore/builtins/ArrayPrototype.js', 'Source/JavaScriptCore/inspector/protocol/DOM.json',
            'Source/WebCore/css/html.css', 'Source/WebCore/dom/Node.idl', 'Source/WebCore/html/HTMLTagNames.in',
            'Source/WebCore/Modules/modern-media-controls/controls/button.js', 'Source/WebCore/Modules/modern-media-controls/controls/button.css',
            'Source/WebCore/Modules/mediacontrols/MediaControlsHost.idl', 'Source/WebKit/UIProcess/WebPageProxy.messages.in',
            'Source/WebKit/Scripts/generate-message-receiver.py',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_build_configuration_is_relevant(self):
        for file_name in [
            'Configurations/CommonBase.xcconfig', 'Configurations/DeploymentTargets.xcconfig', 'Configurations/Scripts/foo.sh',
            'Makefile', 'Makefile.shared',
            'WebKit.xcworkspace/xcshareddata/xcschemes/Everything up to WebKit.xcscheme', 'WebKit.xcworkspace/contents.xcworkspacedata',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_analyzer_scripts_and_their_imports_are_relevant(self):
        for file_name in [
            'Tools/Scripts/build-and-analyze', 'Tools/Scripts/set-webkit-configuration', 'Tools/Scripts/generate-dirty-files',
            'Tools/Scripts/compare-static-analysis-results', 'Tools/Scripts/generate-static-analysis-archive',
            'Tools/Scripts/webkitpy/safer_cpp/checkers.py', 'Tools/Scripts/webkitpy/static_analysis/results.py',
            'Tools/CISupport/Shared/download-and-install-build-tools', 'Tools/CISupport/safer-cpp-swift-version',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_webinspectorui_only_matters_for_what_is_compiled(self):
        for file_name in [
            'Source/WebInspectorUI/WebInspectorUI.cpp', 'Source/WebInspectorUI/WebInspectorUI.h',
            'Source/WebInspectorUI/WebInspectorUI.xcodeproj/project.pbxproj', 'Source/WebInspectorUI/Configurations/Base.xcconfig',
        ]:
            self.assertRelevant(f'+++ {file_name}')
        for file_name in [
            'Source/WebInspectorUI/UserInterface/Main.js', 'Source/WebInspectorUI/UserInterface/Views/Main.css', 'Source/WebInspectorUI/UserInterface/Main.html',
            'Source/WebInspectorUI/UserInterface/Images/Close.svg', 'Source/WebInspectorUI/Localizations/en.lproj/localizedStrings.js',
            'Source/WebInspectorUI/Scripts/combine-resources.pl', 'Source/WebInspectorUI/Versions/Inspector-iOS-13.0.json',
            'Source/WebInspectorUI/Info.plist', 'Source/WebInspectorUI/CMakeLists.txt', 'Source/WebInspectorUI/PlatformGTK.cmake',
        ]:
            self.assertIrrelevant(f'+++ {file_name}')

    def test_webdriver_is_not_built(self):
        self.assertIrrelevant('+++ Source/WebDriver/Session.cpp', '+++ Source/WebDriver/cocoa/HTTPServerCocoa.cpp', '+++ Source/WebDriver/CMakeLists.txt')

    def test_documentation_and_assets_are_irrelevant(self):
        for file_name in [
            'Source/WebCore/css/AGENTS.md', 'Source/WebCore/Modules/mediasource/README.md', 'Source/JavaScriptCore/docs/offlineasm-instruction-reference.md',
            'Source/WebKit/gtk/overview.md', 'Source/WTF/wtf/dtoa/README.md', 'Source/bmalloc/libpas/Documentation.md',
            'Source/WebCore/Modules/modern-media-controls/images/macOS/Play.svg', 'Source/WebCore/Modules/modern-media-controls/images/iOS/airplay-placard@2x.png',
            'Source/WebCore/Modules/modern-media-controls/images/watchOS/PlayCircle.pdf', 'Source/WebCore/Resources/missingImage.png',
            'Source/WebCore/Resources/deleteButtonPressed.tiff', 'Source/WebCore/platform/audio/resources/Composite.wav',
            'Source/WebKit/Resources/WebKit.icns', 'Source/WebKit/Resources/ios/iOS.xcassets/Done.imageset/Done.pdf',
            'Source/WebKitLegacy/mac/Resources/url_icon.tiff', 'Source/WebCore/Resources/Foo.PNG',
            'Source/WebCore/Resources/foo.jpg', 'Source/WebCore/Resources/foo.gif', 'Source/WebCore/Resources/foo.ico',
            'Source/WebCore/Resources/foo.woff2', 'Source/WebCore/Resources/foo.ttf', 'Source/WebCore/Resources/foo.otf',
            'Source/WebCore/Resources/foo.mp4', 'Source/WebCore/Resources/foo.m4a', 'Source/WebCore/Resources/foo.webm', 'Source/WebCore/Resources/foo.ogg',
        ]:
            self.assertIrrelevant(f'+++ {file_name}')
        self.assertIrrelevant('+++ Source/WebCore/css/AGENTS.md', '+++ Source/WebKit/Resources/WebKit.icns', '--- Source/WebCore/Resources/old.png')

    def test_assets_do_not_hide_code_next_to_them(self):
        self.assertRelevant('+++ Source/WebCore/css/AGENTS.md', '+++ Source/WebCore/css/CSSSelector.cpp')
        self.assertRelevant('+++ Source/WebCore/Resources/missingImage.png', '+++ Source/WebCore/WebCore.xcodeproj/project.pbxproj')
        self.assertRelevant('+++ Source/WebInspectorUI/UserInterface/Main.js', '+++ Source/JavaScriptCore/inspector/protocol/DOM.json')

    def test_pdfjs_extras_are_only_copied(self):
        for file_name in [
            'Source/WebCore/Modules/pdfjs-extras/content-script.js', 'Source/WebCore/Modules/pdfjs-extras/cocoa/style.css',
            'Source/WebCore/Modules/pdfjs-extras/PdfJSExtras.cmake',
        ]:
            self.assertIrrelevant(f'+++ {file_name}')

    def test_bmalloc_only_matters_for_what_the_workspace_builds(self):
        for file_name in [
            'Source/bmalloc/libpas/src/test/MTETests.cpp', 'Source/bmalloc/libpas/libpas.xcodeproj/project.pbxproj',
            'Source/bmalloc/mimalloc/mimalloc/src/alloc.c',
        ]:
            self.assertIrrelevant(f'+++ {file_name}')

    def test_version_bumps_are_irrelevant(self):
        self.assertIrrelevant('+++ Configurations/Version.xcconfig')
        self.assertRelevant('+++ Configurations/Version.xcconfig', '+++ Configurations/CommonBase.xcconfig')

    def test_removed_files_are_judged_by_their_path(self):
        self.assertRelevant('--- Source/WebCore/dom/Node.cpp')
        self.assertRelevant('--- Source/WebCore/SaferCPPExpectations/NoDeleteCheckerExpectations')
        self.assertIrrelevant('--- Source/WebInspectorUI/UserInterface/Main.js', '--- Source/WebCore/css/AGENTS.md', '--- LayoutTests/fast/dom/foo.html')

    def test_paths_outside_the_analyzed_projects_are_irrelevant(self):
        for file_name in [
            'LayoutTests/fast/dom/foo.html', 'JSTests/stress/foo.js', 'Tools/Scripts/run-webkit-tests', 'Tools/TestWebKitAPI/Tests/WebKit/Foo.mm',
            'Source/ThirdParty/libwebrtc/Source/webrtc/foo.cc', 'Source/cmake/OptionsGTK.cmake', 'Source/CMakeLists.txt',
            'docs/porting-webkit.md', 'Websites/webkit.org/foo.html', 'Tools/CISupport/ews-build/steps.py', 'ChangeLog',
            # Developer CLI wrappers that the queues don't run.
            'Tools/Scripts/analyze-safer-cpp', 'Tools/Scripts/update-safer-cpp-expectations',
            # Other directories that happen to have the name of an analyzed project in their path.
            'LayoutTests/imported/Source/WebCore/foo.cpp', 'Tools/Source/WebKit/foo.cpp', 'Source/WebKitX/foo.cpp',
        ]:
            self.assertIrrelevant(f'+++ {file_name}')


class TestBindingsTestsRelevance(RelevanceTestCase):
    rule = relevance.BINDINGS_TESTS
    checkout = os.path.abspath(os.path.join(os.path.dirname(__file__), os.pardir, os.pardir, os.pardir))
    scripts = os.path.join(checkout, 'Tools', 'Scripts')

    def parse(self, script):
        with open(os.path.join(self.scripts, script)) as script_file:
            return ast.parse(script_file.read())

    def test_relevant(self):
        for file_name in [
            'Source/WebCore/dom/Node.idl',
            'Source/WebCore/Modules/webaudio/AudioContext.idl',
            'Source/WebCore/bindings/scripts/CodeGeneratorJS.pm',
            'Source/WebCore/bindings/scripts/IDLAttributes.json',
            'Source/WebCore/bindings/scripts/test/TestObj.idl',
            'Source/WebCore/bindings/scripts/test/JS/JSTestObj.cpp',
            'Source/WebKit/WebProcess/Extensions/Bindings/Scripts/CodeGeneratorExtensions.pm',
            'Source/WebKit/WebProcess/Extensions/Bindings/Scripts/IDLAttributes.json',
            'Source/WebKit/WebProcess/Extensions/Bindings/Scripts/Tests/TestCPP.idl',
            'Source/WebKit/WebProcess/Extensions/Bindings/Scripts/Tests/Expected/JSWebExtensionAPITestCPP.h',
            'Tools/Scripts/run-bindings-tests',
            'Tools/Scripts/webkitpy/bindings/main.py',
            'Tools/Scripts/webkitpy/common/checkout/scm/detection.py',
            'Tools/Scripts/webkitpy/common/system/executive.py',
            'Tools/Scripts/webkitpy/port/linux_container_sdk_utils.py',
            'Tools/Scripts/libraries/webkitcorepy/webkitcorepy/string_utils.py',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_relevant_when_idl_is_removed_or_renamed(self):
        self.assertRelevant('--- Source/WebCore/dom/Node.idl')

    def test_relevant_with_other_changes(self):
        self.assertRelevant('+++ Source/WebCore/dom/Node.cpp', '+++ Source/WebCore/dom/Node.idl')

    def test_irrelevant(self):
        for file_name in [
            'Source/WebCore/dom/Node.cpp',
            'Source/WebCore/dom/Node.h',
            'Source/WebCore/bindings/js/JSDOMWindowCustom.cpp',
            'Source/WebCore/bindings/IDLTypes.h',
            'Source/WebCore/Sources.txt',
            'Source/WebCoreSupport/Foo.idl',
            'Source/WebKit/UIProcess/WebPageProxy.cpp',
            'Source/WebKit/WebProcess/Extensions/Bindings/JSWebExtensionWrapper.cpp',
            'Source/WebKit/WebProcess/Extensions/Bindings/Cocoa/JSWebExtensionWrapperCocoa.mm',
            'Source/WebKit/WebProcess/Extensions/WebExtensionAPIEvent.idl',
            'Source/JavaScriptCore/inspector/protocol/Page.json',
            'Tools/TestWebKitAPI/Tests/WebCore/DOMTest.cpp',
            'Tools/WebKitTestRunner/InjectedBundle/Bindings/UIScriptController.idl',
            'Tools/CISupport/ews-build/steps.py',
            'Tools/Scripts/run-webkit-tests',
            'Tools/Scripts/webkitpy/layout_tests/controllers/manager.py',
            'Tools/Scripts/webkitpy/common/system/filesystem.py',
            'Tools/Scripts/libraries/webkitscmpy/webkitscmpy/commit.py',
            'LayoutTests/fast/dom/foo.html',
            'LayoutTests/imported/w3c/web-platform-tests/tools/serve/serve.py',
        ]:
            self.assertIrrelevant(f'+++ {file_name}')

    def test_covers_paths_that_webkitpy_bindings_runs(self):
        # The generators and the extension tests are named relative to Source, either as string literals or as os.path.join() of literals.
        paths = set()
        for node in ast.walk(self.parse('webkitpy/bindings/main.py')):
            if isinstance(node, ast.Constant) and isinstance(node.value, str):
                paths.add(node.value)
            elif isinstance(node, ast.Call) and getattr(node.func, 'attr', None) == 'join' and all(isinstance(argument, ast.Constant) for argument in node.args):
                paths.add('/'.join(argument.value for argument in node.args))
        paths = {f'Source/{path}' for path in paths if re.match(r'(WebCore|WebKit)/\w+/\w+', path)}
        self.assertIn('Source/WebCore/bindings/scripts/generate-bindings.pl', paths)
        self.assertIn('Source/WebKit/WebProcess/Extensions/Bindings/Scripts/Tests/run-tests', paths)
        for path in sorted(paths):
            self.assertRelevant(f'+++ {path}')

    def test_covers_modules_that_run_bindings_tests_imports(self):
        files = set()

        def add_module(name):
            top_level, _, relative_name = name.partition('.')
            if top_level == 'webkitpy':
                base = os.path.join(self.scripts, 'webkitpy')
            elif top_level == 'webkitcorepy':
                base = os.path.join(self.scripts, 'libraries', 'webkitcorepy', 'webkitcorepy')
            else:
                return False
            module_path = os.path.join(base, *relative_name.split('.')) if relative_name else base
            for candidate in (module_path + '.py', os.path.join(module_path, '__init__.py')):
                if os.path.isfile(candidate):
                    files.add(os.path.relpath(candidate, self.checkout))
                    return True
            return False

        for script in ('run-bindings-tests', 'webkitpy/bindings/main.py'):
            for node in ast.walk(self.parse(script)):
                if isinstance(node, ast.Import):
                    for alias in node.names:
                        add_module(alias.name)
                elif isinstance(node, ast.ImportFrom) and node.module:
                    # 'from package import module' imports the module, 'from module import name' imports the module that defines the name.
                    for alias in node.names:
                        if not add_module(f'{node.module}.{alias.name}'):
                            add_module(node.module)
        self.assertIn('Tools/Scripts/webkitpy/common/system/executive.py', files)
        self.assertIn('Tools/Scripts/libraries/webkitcorepy/webkitcorepy/string_utils.py', files)
        for file_name in sorted(files):
            self.assertRelevant(f'+++ {file_name}')


class TestWebDriverTestsRelevance(RelevanceTestCase):
    rule = relevance.WEBDRIVER_TESTS

    def test_relevant(self):
        for file_name in [
            'Source/WebDriver/Session.cpp',
            'Tools/minidriver/minidriver.xcodeproj/project.pbxproj',
            'Source/WebKit/UIProcess/Automation/WebAutomationSession.cpp',
            'Source/WebKit/WebProcess/Automation/WebAutomationSessionProxy.cpp',
            'Source/WebKit/Shared/Automation/AutomationProtocolObjects.h',
            'Source/WebKit/UIProcess/API/Cocoa/_WKAutomationSession.mm',
            'Source/WebKit/UIProcess/Cocoa/AutomationSessionClient.mm',
            'Source/WebKit/UIProcess/API/APIAutomationSessionClient.h',
            'Source/WebKit/Shared/Cocoa/AutomationKeyIdentity.h',
            'Source/WebKit/Scripts/generate-automation-atom.py',
            'Source/JavaScriptCore/inspector/scripts/codegen/cpp_generator.py',
            'Source/JavaScriptCore/inspector/scripts/generate-inspector-protocol-bindings.py',
            'Source/WebCore/automation/AutomationInstrumentation.cpp',
            'Source/WebCore/Modules/webdriver/NavigatorWebDriver.cpp',
            'Tools/MiniBrowser/mac/AutomationConnection.m',
            'Tools/MiniBrowser/MiniBrowser.xcodeproj/project.pbxproj',
            'WebDriverTests/TestExpectations.json',
            'Tools/Scripts/webkitpy/webdriver_tests/webdriver_test_runner.py',
            'Tools/Scripts/run-webdriver-tests',
        ]:
            self.assertRelevant('+++ Tools/ChangeLog', f'+++ {file_name}')

    def test_irrelevant(self):
        for file_name in [
            'Source/WebKit/UIProcess/WebPageProxy.cpp',
            'Source/WebCore/dom/Document.cpp',
            'Source/WebCore/Modules/webaudio/AutomationRate.h',
            'Source/JavaScriptCore/inspector/agents/InspectorDebuggerAgent.cpp',
            'Source/JavaScriptCore/inspector/scripts/tests/expected/events-with-nullable-parameters.json-result',
            'Tools/MiniBrowser/gtk/main.c',
            'Tools/Scripts/run-webkit-tests',
            'LayoutTests/imported/w3c/web-platform-tests/webdriver/tests/support/helpers.py',
        ]:
            self.assertIrrelevant(f'+++ {file_name}')


class TestPortRelevance(unittest.TestCase):
    def ports(self, path):
        return relevance.ports_for_path(path.encode())

    def assertPorts(self, ports, *paths):
        for path in paths:
            self.assertEqual(self.ports(path), frozenset(ports), path)

    def test_unknown_port(self):
        with self.assertRaises(ValueError):
            relevance.PortRelevance('android')

    def test_every_directory_stack_is_built_by_some_port(self):
        for name, stack in relevance.DIRECTORY_STACKS.items():
            self.assertTrue(relevance.ports_with_stack(stack), name)

    def test_apple_directories(self):
        self.assertPorts(
            relevance.APPLE_PORTS,
            'Source/WebCore/platform/mac/ScrollbarThemeMac.mm',
            'Source/WebKit/UIProcess/ios/WKContentView.mm',
            'Source/WebKit/UIProcess/API/Cocoa/WKWebView.mm',
            'Source/WebKitLegacy/mac/WebView/WebView.mm',
            'Tools/TestWebKitAPI/Tests/WebKitCocoa/cocoa/Foo.mm',
            'Source/WebKit/Platform/spi/watchos/ClockKitSPI.h',
            'Source/WebKit/Platform/spi/visionos/CoreRESPI.h',
            'Source/WTF/wtf/darwin/DarwinExtras.h',
            'Source/WTF/wtf/cf/CFTypeTraits.h',
            'Source/WebCore/platform/graphics/cg/CGContextStateSaver.h',
            'Source/WebCore/platform/graphics/ca/FrameProcessIndicators.cpp',
            'Source/WebCore/platform/graphics/cv/CVUtilities.h',
            'Source/WebCore/platform/graphics/coretext/ComplexTextControllerCoreText.mm',
            'Source/WebCore/platform/graphics/coreimage/FEBlendCoreImageApplier.h',
            'Source/WebCore/platform/graphics/avfoundation/AVTrackPrivateAVFObjCImpl.h',
            'Source/WebCore/PAL/pal/crypto/commoncrypto/CryptoDigestCommonCrypto.cpp',
        )

    def test_shared_non_apple_directories(self):
        self.assertPorts(
            relevance.NON_APPLE_PORTS,
            'Source/WebCore/platform/graphics/skia/GraphicsContextSkia.cpp',
            'Source/WebCore/platform/graphics/texmap/TextureMapper.cpp',
            'Source/WebCore/platform/network/curl/CurlContext.cpp',
            'Source/WebCore/platform/adwaita/ThemeAdwaita.cpp',
            'Source/WebCore/platform/graphics/cairo/GraphicsContextCairo.cpp',
            'Source/WebKit/UIProcess/CoordinatedGraphics/DrawingAreaProxyCoordinatedGraphics.cpp',
            'Source/WebCore/crypto/openssl/CryptoAlgorithmAESCBCOpenSSL.cpp',
            'Source/WebCore/PAL/pal/crypto/openssl/CryptoDigestOpenSSL.cpp',
        )

    def test_unix_directories(self):
        self.assertPorts(
            relevance.NON_APPLE_PORTS - {relevance.WIN},
            'Source/WebKit/UIProcess/API/glib/WebKitWebView.cpp',
            'Source/WebKit/UIProcess/API/gtk/WebKitWebViewBase.cpp',
            'Source/WebKit/WPEPlatform/wpe/WPEDisplay.cpp',
            'Source/WebCore/platform/graphics/gstreamer/MediaPlayerPrivateGStreamer.cpp',
            'Source/WebCore/platform/network/soup/ResourceHandleSoup.cpp',
            'Source/WebCore/platform/libwpe/PlatformKeyboardEventLibWPE.cpp',
            'Source/WebCore/platform/graphics/coordinated/CoordinatedPlatformLayer.cpp',
            'Source/WebCore/platform/graphics/texmap/coordinated/CoordinatedBackingStore.cpp',
            'Source/WTF/wtf/linux/HighPriorityThreads.cpp',
            'Source/JavaScriptCore/API/glib/JSCContext.cpp',
            'Tools/wpe/backends/HeadlessViewBackend.cpp',
            'Tools/MiniBrowser/gtk/main.c',
            'Source/WebCore/crypto/gcrypt/CryptoAlgorithmAESCBCGCrypt.cpp',
            'Source/WebCore/PAL/pal/crypto/tasn1/Utilities.cpp',
            'Source/WebCore/platform/graphics/vulkan/VulkanHandle.h',
            'Source/WebCore/platform/graphics/holepunch/MediaPlayerPrivateHolePunch.cpp',
            'Source/WebCore/platform/text/hyphen/HyphenationLibHyphen.cpp',
            'Source/WebCore/platform/text/enchant/TextCheckerEnchant.cpp',
            'Source/WebCore/platform/spiel/PlatformSpeechSynthesizerSpiel.cpp',
            'Source/WebCore/platform/xdg/MIMETypeRegistryXdg.cpp',
            'Source/WebKit/UIProcess/geoclue/GeoclueGeolocationProvider.cpp',
            'Source/WebKit/UIProcess/XR/openxr/OpenXRAnchorManager.cpp',
            'Source/ThirdParty/libsysprof-capture/CMakeLists.txt',
            'Tools/jhbuild/jhbuild-minimal-plus-gstreamer.modules',
        )

    def test_windows_and_playstation_directories(self):
        self.assertPorts({relevance.WIN}, 'Source/WebKit/UIProcess/win/WebView.cpp', 'Source/WTF/wtf/win/RunLoopWin.cpp')
        self.assertPorts({relevance.PLAYSTATION}, 'Source/WebKit/UIProcess/playstation/WebPageProxyPlayStation.cpp', 'Tools/wpe/backends/playstation/ViewBackend.cpp')

    def test_nested_directories(self):
        self.assertPorts({relevance.WIN}, 'Source/WebCore/platform/graphics/skia/win/FontSkiaWin.cpp')
        self.assertPorts(relevance.ALL_PORTS, 'Source/WebCore/platform/glib/cocoa/Unexpected.cpp')

    def test_shared_paths_affect_every_port(self):
        self.assertPorts(
            relevance.ALL_PORTS,
            'Source/WebCore/dom/Node.cpp',
            'Source/WTF/wtf/posix/FileSystemPOSIX.cpp',
            'Source/WebKit/Platform/unix/EnvironmentUtilities.cpp',
            'Source/WebCore/platform/generic/KeyedDecoderGeneric.cpp',
            'Source/cmake/OptionsGTK.cmake',
            'LayoutTests/fast/dom/mac/foo.html',
            'JSTests/stress/gtk/foo.js',
            'Source/WebCore/platform/gtk',
            'mac/README',
        )

    def test_paths_copied_as_a_whole_by_apple(self):
        self.assertPorts(relevance.ALL_PORTS, 'Tools/TestWebKitAPI/Resources/glib/new-resource.html')
        self.assertPorts(relevance.NON_APPLE_PORTS - {relevance.WIN}, 'Tools/TestWebKitAPI/Tests/WTF/glib/GRefPtr.cpp')

    def test_third_party_only_uses_library_directory(self):
        self.assertPorts(relevance.ALL_PORTS, 'Source/WebCore/PAL/ThirdParty/dav1d/config/win/config.h')
        self.assertPorts(relevance.NON_APPLE_PORTS, 'Source/ThirdParty/skia/src/core/SkCanvas.cpp', 'Source/ThirdParty/skia/src/ports/mac/SkFontMgr_mac.cpp')
        self.assertPorts(
            relevance.ALL_PORTS,
            'Source/ThirdParty/libwebrtc/Source/third_party/libvpx/source/config/linux/arm64-highbd/vpx_config.h',
            'Source/ThirdParty/ANGLE/src/libANGLE/renderer/gl/glx/DisplayGLX.cpp',
            'Source/ThirdParty/ANGLE/src/common/apple/foo.h',
            'Source/ThirdParty/libwebrtc/Source/webrtc/modules/audio_device/mac/audio_device_mac.cc',
            'Source/ThirdParty/libwebrtc/Source/third_party/boringssl/src/include/openssl/aead.h',
        )

    def test_layout_tests_platform(self):
        self.assertPorts(
            {relevance.MAC},
            'LayoutTests/platform/mac/TestExpectations',
            'LayoutTests/platform/mac-sequoia-wk2/fast/foo-expected.txt',
        )
        self.assertPorts(
            {relevance.IOS},
            'LayoutTests/platform/ios-simulator/TestExpectations',
            'LayoutTests/platform/ipad/TestExpectations',
            'LayoutTests/platform/visionos-26/TestExpectations',
        )
        self.assertPorts(
            relevance.NON_APPLE_PORTS - {relevance.WIN},
            'LayoutTests/platform/glib/TestExpectations',
            'LayoutTests/platform/gtk/fast/foo-expected.txt',
            'LayoutTests/platform/gtk3/TestExpectations',
            'LayoutTests/platform/wpe-legacy-api/TestExpectations',
        )
        self.assertPorts({relevance.WIN}, 'LayoutTests/platform/win/TestExpectations', 'LayoutTests/platform/win-wk2/TestExpectations')
        self.assertPorts(
            relevance.ALL_PORTS,
            'LayoutTests/platform/wk2/TestExpectations',
            'LayoutTests/platform/machine/TestExpectations',
            'LayoutTests/TestExpectations',
        )

    def test_is_relevant(self):
        gtk = relevance.PortRelevance(relevance.GTK)
        mac = relevance.PortRelevance(relevance.MAC)
        win = relevance.PortRelevance(relevance.WIN)
        glib_change = changes('+++ Source/WebKit/UIProcess/API/glib/WebKitWebView.cpp')
        self.assertTrue(gtk.is_relevant(glib_change))
        self.assertFalse(mac.is_relevant(glib_change))
        self.assertFalse(win.is_relevant(glib_change))
        self.assertTrue(win.is_relevant(glib_change + b'\n+++ Source/WebCore/platform/graphics/skia/GraphicsContextSkia.cpp'))
        self.assertTrue(mac.is_relevant(glib_change + b'\n+++ Source/WebKit/UIProcess/ios/WKContentView.mm'))
        self.assertTrue(mac.is_relevant('+++ Source/WebKit/UIProcess/API/glib/WebKitWebView.cpp\n+++ Source/WebCore/dom/Node.cpp'))
        self.assertTrue(mac.is_relevant(b''))

    def test_mac_and_ios_baselines(self):
        mac = relevance.PortRelevance(relevance.MAC)
        ios = relevance.PortRelevance(relevance.IOS)
        mac_baseline = '+++ LayoutTests/platform/mac-wk2/TestExpectations'
        ios_baseline = '+++ LayoutTests/platform/ios/TestExpectations'
        self.assertTrue(mac.is_relevant(mac_baseline))
        self.assertFalse(ios.is_relevant(mac_baseline))
        self.assertTrue(ios.is_relevant(ios_baseline))
        self.assertFalse(mac.is_relevant(ios_baseline))
        self.assertTrue(mac.is_relevant(f'{mac_baseline}\n{ios_baseline}'))
        self.assertTrue(ios.is_relevant(f'{mac_baseline}\n{ios_baseline}'))

    def test_possibly_truncated_file_list_is_relevant(self):
        rule = relevance.PortRelevance(relevance.GTK)
        baselines = [f'+++ LayoutTests/platform/mac/fast/test{i}-expected.txt' for i in range(relevance.RelevanceRule.POSSIBLY_TRUNCATED_SIZE)]
        self.assertFalse(rule.is_relevant('\n'.join(baselines[:-1])))
        self.assertTrue(rule.is_relevant('\n'.join(baselines)))
        self.assertTrue(relevance.WEBKITPY_TESTS.is_relevant('\n'.join(baselines)))

    def test_removed_files_affect_every_port(self):
        for port in (relevance.MAC, relevance.IOS):
            self.assertTrue(relevance.PortRelevance(port).is_relevant(b'--- Source/WebKit/UIProcess/gtk/Removed.cpp'), port)

    def test_port_for_platform(self):
        for platform, port in [
            ('mac-sequoia', relevance.MAC), ('mac-golden-gate', relevance.MAC), ('ios-26', relevance.IOS),
            ('ios-simulator-27', relevance.IOS), ('watchos-simulator-27', relevance.IOS), ('tvos-27', relevance.IOS),
            ('visionos-27', relevance.IOS), ('gtk', relevance.GTK), ('wpe', relevance.WPE), ('win', relevance.WIN),
            ('playstation', relevance.PLAYSTATION), ('*', None), ('jsc-only', None), (None, None),
        ]:
            self.assertEqual(relevance.port_for_platform(platform), port, platform)

    def test_narrowed_to_platform(self):
        self.assertIsNone(relevance.narrowed_to_platform(None, 'gtk'))
        self.assertIs(relevance.narrowed_to_platform(relevance.BUILD, '*'), relevance.BUILD)
        rule = relevance.narrowed_to_platform(relevance.BUILD, 'mac-sequoia')
        self.assertFalse(rule.is_relevant(b'+++ Source/WebCore/platform/graphics/gstreamer/GStreamerCommon.cpp'))
        self.assertFalse(rule.is_relevant(b'+++ docs/foo.md'))
        self.assertTrue(rule.is_relevant(b'+++ Source/WebCore/platform/mac/ScrollbarThemeMac.mm'))
