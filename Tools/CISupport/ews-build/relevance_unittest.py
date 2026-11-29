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

    def test_removed_or_renamed_files_need_a_build(self):
        self.assertRelevant('--- docs/old.md')
        self.assertRelevant('+++ docs/other.md', '--- docs/moved.md')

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


class TestServicesRelevance(RelevanceTestCase):
    rule = relevance.SERVICES

    def test_relevant(self):
        for file_name in [
            'Tools/CISupport/build-webkit-org/steps.py', 'Tools/CISupport/ews-build/steps.py', 'Tools/CISupport/Shared/steps.py',
            'Tools/Scripts/libraries/resultsdbpy/foo.py', 'Tools/Scripts/libraries/webkitcorepy/foo.py',
            'Tools/Scripts/libraries/webkitscmpy/foo.py', 'Tools/Scripts/webkitpy/autoinstalled/twisted.py',
        ]:
            self.assertRelevant(f'+++ {file_name}')

    def test_irrelevant(self):
        self.assertIrrelevant('+++ Source/WebCore/dom/Node.cpp', '+++ Tools/Scripts/webkitpy/common/foo.py')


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
            'Tools/Scripts/cross-toolchain-helper', 'Source/WTF/Scripts/generate-platform-args',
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

    def test_irrelevant(self):
        self.assertIrrelevant('+++ LayoutTests/fast/dom/foo.html', '+++ Tools/Scripts/run-webkit-tests')


class TestBindingsTestsRelevance(RelevanceTestCase):
    rule = relevance.BINDINGS_TESTS

    def test_relevant(self):
        self.assertRelevant('+++ Source/WebCore/bindings/scripts/CodeGeneratorJS.pm')
        self.assertRelevant('+++ Tools/Scripts/run-bindings-tests')
        self.assertRelevant('+++ Source/WebKit/WebProcess/Extensions/Bindings/Scripts/CodeGeneratorExtensions.pm')

    def test_irrelevant(self):
        self.assertIrrelevant('+++ Source/WebKit/UIProcess/WebPageProxy.cpp', '+++ LayoutTests/fast/dom/foo.html')


class TestWebDriverTestsRelevance(RelevanceTestCase):
    rule = relevance.WEBDRIVER_TESTS

    def test_relevant(self):
        for file_name in [
            'Source/WebDriver/Session.cpp',
            'Tools/minidriver/minidriver.xcodeproj/project.pbxproj',
            'Source/WebKit/UIProcess/Automation/WebAutomationSession.cpp',
            'Source/WebKit/WebProcess/Automation/WebAutomationSessionProxy.cpp',
            'Source/WebKit/Shared/Automation/AutomationProtocolObjects.h',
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
            'Tools/MiniBrowser/gtk/main.c',
            'Tools/Scripts/run-webkit-tests',
            'LayoutTests/imported/w3c/web-platform-tests/webdriver/tests/support/helpers.py',
        ]:
            self.assertIrrelevant(f'+++ {file_name}')
