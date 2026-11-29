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

# Which changed files make a queue worth running. Each factory picks one of the rules
# at the bottom of this file through its changeRelevance attribute; factories without
# one run on every change.

import re


class Relevance(object):
    MAX_LINE_SIZE = 250

    def __init__(self, include=None, exclude=None):
        if not include and not exclude:
            raise ValueError('A relevance rule needs include or exclude paths')
        self.include = list(include or [])
        self.exclude = list(exclude or [])

    def _is_relevant_line(self, line):
        # EWS lists changed files as '+++ path' (added or modified) or '--- path' (removed or renamed).
        if line.startswith(b'--- ') and self.exclude:
            # A rename only lists the new path, so we can't know the old path was excluded.
            return True
        if line.startswith((b'+++ ', b'--- ')):
            line = line[4:]
        path = line[:self.MAX_LINE_SIZE]
        if self.include and not any(regex.search(path) for regex in self.include):
            return False
        return not any(regex.search(path) for regex in self.exclude)

    def is_relevant(self, changed_files):
        if isinstance(changed_files, str):
            changed_files = changed_files.encode('utf-8', errors='replace')
        lines = changed_files.splitlines()
        if not lines:
            # Without a list of files we can't tell, so run.
            return True
        return any(self._is_relevant_line(line) for line in lines)


# Changes that only touch these paths have no build inputs.
NO_BUILD_INPUTS = [
    re.compile(rb'^Websites/', re.IGNORECASE),
    re.compile(rb'^docs/', re.IGNORECASE),
    re.compile(rb'^metadata/', re.IGNORECASE),
    re.compile(rb'^Tools/CISupport/(ews-build|build-webkit-org|ews-app)/', re.IGNORECASE),
    re.compile(rb'^(?!Source/).*\.md$', re.IGNORECASE),
]

# API test expectations are only read by the API tests. run-api-tests (the macOS and iOS simulator queues)
# reads TestExpectations/apitests, while run-gtk-tests and run-wpe-tests (the GTK and WPE queues) read the GLib file.
# Win-Tests-EWS doesn't run API tests, so it doesn't read either of them.
API_TEST_EXPECTATIONS = [
    re.compile(rb'^TestExpectations/apitests$'),
]

GLIB_API_TEST_EXPECTATIONS = [
    re.compile(rb'^Tools/TestWebKitAPI/glib/TestExpectations\.json$'),
]

# Builds and tests that don't run API tests.
BUILD = Relevance(exclude=NO_BUILD_INPUTS + API_TEST_EXPECTATIONS + GLIB_API_TEST_EXPECTATIONS)

# Builds that feed run-api-tests, or run-gtk-tests and run-wpe-tests. The other tests they trigger have their own rules.
API_TESTS_BUILD = Relevance(exclude=NO_BUILD_INPUTS + GLIB_API_TEST_EXPECTATIONS)

GLIB_API_TESTS_BUILD = Relevance(exclude=NO_BUILD_INPUTS + API_TEST_EXPECTATIONS)

# run-webkit-tests, WebKitTestRunner and DumpRenderTree never read these paths either.
# PerformanceTests/ is not listed because LayoutTests/fast/harness/perftests loads PerformanceTests/resources/runner.js,
# and Tools/Scripts/webkitpy/api_tests/ is not listed because webkitpy/port/darwin.py imports it.
NO_LAYOUT_TEST_INPUTS = NO_BUILD_INPUTS + [
    re.compile(rb'^Tools/TestWebKitAPI/', re.IGNORECASE),
    re.compile(rb'^TestExpectations/', re.IGNORECASE),
    re.compile(rb'^JSTests/', re.IGNORECASE),
    re.compile(rb'^WebDriverTests/', re.IGNORECASE),
    re.compile(rb'^Tools/minidriver/', re.IGNORECASE),
    re.compile(rb'^ManualTests/', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/(run-api-tests|run-gtk-tests|run-wpe-tests|run-javascriptcore-tests|run-webdriver-tests)$', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/webkitpy/webdriver_tests/', re.IGNORECASE),
]

# A web-platform-tests run only reads the imported/w3c tree, and the LayoutTests directories the WPT server aliases:
# resources/ (testharnessreport.js, testdriver-vendor.js, /webkit-test-resources/) and http/wpt/ (/WebKit/).
# Expectations, per-test options and platform baselines for those tests are read too.
NO_WPT_TEST_INPUTS = NO_LAYOUT_TEST_INPUTS + [
    re.compile(rb'^LayoutTests/(?!imported/w3c/|resources/|http/wpt/|tests-options\.json$|TestExpectations|platform/[^/]+/(TestExpectations|imported/w3c/|http/wpt/))', re.IGNORECASE),
]

LAYOUT_TESTS = Relevance(exclude=NO_LAYOUT_TEST_INPUTS)

# For the queues that only run imported/w3c/web-platform-tests.
WPT_TESTS = Relevance(exclude=NO_WPT_TEST_INPUTS)

# A queue that builds but triggers no tests has nothing to do with changes that only touch tests.
# No CMake, Makefile or Xcode build compiles these trees. Tools/TestWebKitAPI and PerformanceTests are not
# listed on purpose: Xcode builds compile TestWebKitAPI for Apple platforms, and CMake builds
# PerformanceTests/MallocBench, so a change there can still break the build.
NO_BUILD_ONLY_INPUTS = NO_BUILD_INPUTS + GLIB_API_TEST_EXPECTATIONS + [
    re.compile(rb'^LayoutTests/', re.IGNORECASE),
    re.compile(rb'^JSTests/', re.IGNORECASE),
    re.compile(rb'^WebDriverTests/', re.IGNORECASE),
    re.compile(rb'^TestExpectations/', re.IGNORECASE),
]

BUILD_ONLY = Relevance(exclude=NO_BUILD_ONLY_INPUTS)

BINDINGS_TESTS = Relevance(include=[
    re.compile(rb'Source/WebCore', re.IGNORECASE),
    re.compile(rb'Source/WebKit/WebProcess/Extensions/Bindings', re.IGNORECASE),
    re.compile(rb'Tools', re.IGNORECASE),
])

SERVICES = Relevance(include=[
    re.compile(rb'Tools/CISupport/build-webkit-org', re.IGNORECASE),
    re.compile(rb'Tools/CISupport/ews-build', re.IGNORECASE),
    re.compile(rb'Tools/CISupport/Shared', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/libraries/resultsdbpy', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/libraries/webkitcorepy', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/libraries/webkitscmpy', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/webkitpy/autoinstalled', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/webkitpy/__init__.py', re.IGNORECASE),
])

JSC = Relevance(include=[
    re.compile(rb'.*javascriptcore.*', re.IGNORECASE),
    re.compile(rb'JSTests/', re.IGNORECASE),
    re.compile(rb'LayoutTests/js.*', re.IGNORECASE),  # This catches both js/ and jsc-layout-tests.yaml
    re.compile(rb'Source/WTF/', re.IGNORECASE),
    re.compile(rb'Source/bmalloc/', re.IGNORECASE),
    re.compile(rb'Source/cmake/', re.IGNORECASE),
    re.compile(rb'.*Makefile.*', re.IGNORECASE),
    re.compile(rb'Tools/.*jsc.*', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/build-webkit', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/webkitdirs.pm', re.IGNORECASE),
])

WK1_TESTS = Relevance(include=[
    re.compile(rb'Source/WebKitLegacy', re.IGNORECASE),
    re.compile(rb'Source/WebCore', re.IGNORECASE),
    re.compile(rb'Source/WebInspectorUI', re.IGNORECASE),
    re.compile(rb'Source/WebDriver', re.IGNORECASE),
    re.compile(rb'Source/WTF', re.IGNORECASE),
    re.compile(rb'Source/bmalloc', re.IGNORECASE),
    re.compile(rb'Source/JavaScriptCore', re.IGNORECASE),
    re.compile(rb'Source/ThirdParty', re.IGNORECASE),
    re.compile(rb'LayoutTests', re.IGNORECASE),
    re.compile(rb'Tools', re.IGNORECASE),
])

WEBKITPY_TESTS = Relevance(include=[
    re.compile(rb'Tools/Scripts/webkitpy', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/libraries', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/commit-log-editor', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/test262', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/webkit-sysprof', re.IGNORECASE),
    re.compile(rb'Source/WebKit/Scripts', re.IGNORECASE),
    re.compile(rb'metadata/contributors.json', re.IGNORECASE),
])

# test-webkitperl runs the tests under Tools/Scripts/webkitperl against the Perl modules (any .pl or .pm file), loads
# prepare-ChangeLog, run-leaks and filter-build-webkit as modules, and runs generate-platform-args and cross-toolchain-helper.
WEBKITPERL_TESTS = Relevance(include=[
    re.compile(rb'\.(pl|pm)$', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/test-webkitperl$', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/webkitperl/', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/(prepare-ChangeLog|run-leaks|filter-build-webkit|cross-toolchain-helper)$', re.IGNORECASE),
    re.compile(rb'^Source/WTF/Scripts/generate-platform-args$', re.IGNORECASE),
])

SAFER_CPP = Relevance(include=[
    re.compile(rb'Source/WebCore', re.IGNORECASE),
    re.compile(rb'Source/WebDriver', re.IGNORECASE),
    re.compile(rb'Source/WebGPU', re.IGNORECASE),
    re.compile(rb'Source/WebInspectorUI', re.IGNORECASE),
    re.compile(rb'Source/WebKit', re.IGNORECASE),
    re.compile(rb'Source/WebKitLegacy', re.IGNORECASE),
    re.compile(rb'Source/WTF', re.IGNORECASE),
    re.compile(rb'Source/JavaScriptCore', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/build-and-analyze', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/generate-dirty-files', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/compare-static-analysis-results', re.IGNORECASE),
    re.compile(rb'Tools/CISupport/Shared/download-and-install-build-tools', re.IGNORECASE),
    re.compile(rb'Tools/CISupport/safer-cpp-swift-version', re.IGNORECASE),
])

WEBDRIVER_TESTS = Relevance(include=[
    re.compile(rb'Source/WebDriver/', re.IGNORECASE),
    re.compile(rb'Tools/minidriver/', re.IGNORECASE),
    re.compile(rb'Source/WebKit/UIProcess/Automation/', re.IGNORECASE),
    re.compile(rb'Source/WebKit/WebProcess/Automation/', re.IGNORECASE),
    re.compile(rb'Source/WebKit/Shared/Automation/', re.IGNORECASE),
    re.compile(rb'Source/WebCore/automation/', re.IGNORECASE),
    re.compile(rb'Source/WebCore/Modules/webdriver/', re.IGNORECASE),
    re.compile(rb'Tools/MiniBrowser/mac/', re.IGNORECASE),
    re.compile(rb'Tools/MiniBrowser/MiniBrowser.xcodeproj', re.IGNORECASE),
    re.compile(rb'WebDriverTests/', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/webkitpy/webdriver_tests/', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/run-webdriver-tests', re.IGNORECASE),
])
