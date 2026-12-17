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
# one run on every change. Queues for a single port are further narrowed to changes that
# can affect that port, through narrowed_to_platform().

import re


class RelevanceRule(object):
    MAX_LINE_SIZE = 250

    # The changed files come from GitHub's pull request API, which events.py reads 100 files at a
    # time for at most 29 pages. A list this long may be missing files, so it is always relevant.
    POSSIBLY_TRUNCATED_SIZE = 2900

    def _is_relevant_line(self, line):
        raise NotImplementedError

    def is_relevant(self, changed_files):
        # EWS lists changed files as '+++ path' (added or modified) or '--- path' (removed or renamed).
        if isinstance(changed_files, str):
            changed_files = changed_files.encode('utf-8', errors='replace')
        lines = changed_files.splitlines()
        if not lines or len(lines) >= self.POSSIBLY_TRUNCATED_SIZE:
            # Without the full list of files we can't tell, so run.
            return True
        return any(self._is_relevant_line(line) for line in lines)


class Relevance(RelevanceRule):
    def __init__(self, include=None, exclude=None):
        if not include and not exclude:
            raise ValueError('A relevance rule needs include or exclude paths')
        self.include = list(include or [])
        self.exclude = list(exclude or [])

    def _is_relevant_line(self, line):
        if line.startswith(b'--- ') and self.exclude:
            # A rename only lists the new path, so we can't know the old path was excluded.
            return True
        if line.startswith((b'+++ ', b'--- ')):
            line = line[4:]
        path = line[:self.MAX_LINE_SIZE]
        if self.include and not any(regex.search(path) for regex in self.include):
            return False
        return not any(regex.search(path) for regex in self.exclude)

    def including(self, include):
        return Relevance(include=self.include + list(include), exclude=self.exclude)


# Ports, as far as relevance goes. IOS is the whole iOS family.
MAC = 'mac'
IOS = 'ios'
GTK = 'gtk'
WPE = 'wpe'
WIN = 'win'
PLAYSTATION = 'playstation'

# Code stacks, as far as relevance goes: what the code in a directory needs to build.
APPLE_STACK = 'apple'  # Apple system frameworks.
UNIX_STACK = 'unix'  # Libraries and platform code of the Unix ports, like GLib, GStreamer, libsoup or libwpe.
SHARED_STACK = 'shared'  # Libraries that non-Apple ports share with Windows, like Skia, Cairo, curl or OpenSSL.
WIN_STACK = 'win'
PLAYSTATION_STACK = 'playstation'

# The stacks each port may build. When a port adopts or drops a library, edit its row here.
#
# Apple ports never build non-Apple code, and non-Apple ports never build Apple code, since each side's code
# depends on libraries the other side doesn't have. Unix ports get every non-Apple stack rather than only the
# libraries they use today, because they adopt each other's libraries from time to time. For the same reason,
# the GTK and WPE ports share one stack, so changes for one of them still run the other's queues. Windows only
# builds the shared libraries.
PORT_STACKS = {
    MAC: frozenset({APPLE_STACK}),
    IOS: frozenset({APPLE_STACK}),
    GTK: frozenset({UNIX_STACK, SHARED_STACK}),
    WPE: frozenset({UNIX_STACK, SHARED_STACK}),
    WIN: frozenset({SHARED_STACK, WIN_STACK}),
    PLAYSTATION: frozenset({UNIX_STACK, SHARED_STACK, PLAYSTATION_STACK}),
}

ALL_PORTS = frozenset(PORT_STACKS)


def ports_with_stack(stack):
    return frozenset(port for port, stacks in PORT_STACKS.items() if stack in stacks)


APPLE_PORTS = ports_with_stack(APPLE_STACK)
NON_APPLE_PORTS = ALL_PORTS - APPLE_PORTS

# Directory names only say which ports build a file under these roots. Elsewhere, like in
# LayoutTests/ or JSTests/, a directory called mac/ or gtk/ may hold tests or data for every port.
SOURCE_ROOTS = frozenset({b'Source', b'Tools'})

# Paths that affect every port even though they contain directories listed below.
# Tools/TestWebKitAPI/Resources is copied as a whole folder by the Apple Xcode build, which only
# leaves out the files it explicitly lists. A new file in Resources/glib/ is therefore copied on Apple too.
ALL_PORTS_PATHS = (
    b'Tools/TestWebKitAPI/Resources/',
)

# The stack that code in a directory with this name needs. A file nested in several of these
# directories affects the ports that have all of their stacks.
#
# posix/, unix/ and generic/ aren't listed: they hold portable code that Apple, Windows or PlayStation
# also build.
DIRECTORY_STACKS = {
    **dict.fromkeys((
        b'mac', b'ios', b'cocoa', b'Cocoa', b'watchos', b'visionos', b'darwin', b'cf', b'cg', b'ca', b'cv', b'coretext',
        b'coreimage', b'avfoundation', b'commoncrypto',
    ), APPLE_STACK),
    **dict.fromkeys((
        b'gtk', b'wpe', b'WPEPlatform', b'glib', b'gstreamer', b'soup', b'atspi', b'linux', b'wayland', b'gbm', b'drm',
        b'manette', b'x11', b'coordinated', b'libwpe', b'gcrypt', b'tasn1', b'vulkan', b'holepunch',
        b'hyphen', b'enchant', b'spiel', b'xdg', b'geoclue', b'openxr', b'libsysprof-capture', b'jhbuild',
    ), UNIX_STACK),
    **dict.fromkeys((
        b'skia', b'texmap', b'CoordinatedGraphics', b'cairo', b'adwaita', b'curl', b'openssl',
    ), SHARED_STACK),
    b'win': WIN_STACK,
    b'playstation': PLAYSTATION_STACK,
}

# Ports that may build or test files in a directory with this name.
DIRECTORY_PORTS = {name: ports_with_stack(stack) for name, stack in DIRECTORY_STACKS.items()}

# LayoutTests/platform/<name> is only read by the ports whose baseline search path includes it, and the mac and
# iOS ports don't read each other's. Anything not listed here, like wk2, is read by several port families.
LAYOUT_TESTS_PLATFORM_PORTS = [
    (re.compile(rb'^mac(-|$)'), frozenset({MAC})),
    (re.compile(rb'^(ios|ipad|iphone|visionos|watchos|tvos)(-|$)'), frozenset({IOS})),
    (re.compile(rb'^(gtk\d*|wpe|glib)(-|$)'), ports_with_stack(UNIX_STACK)),
    (re.compile(rb'^win(-|$)'), ports_with_stack(WIN_STACK)),
]

# The port of each EWS queue, from the queue's platform in config-template.yaml.
PLATFORM_PORTS = [
    (re.compile(r'^mac(-|$)'), MAC),
    (re.compile(r'^(ios|watchos|tvos|visionos)(-|$)'), IOS),
    (re.compile(r'^gtk$'), GTK),
    (re.compile(r'^wpe$'), WPE),
    (re.compile(r'^win$'), WIN),
    (re.compile(r'^playstation$'), PLAYSTATION),
]


def ports_for_path(path):
    parts = path.split(b'/')
    if len(parts) > 3 and parts[0] == b'LayoutTests' and parts[1] == b'platform':
        for regex, ports in LAYOUT_TESTS_PLATFORM_PORTS:
            if regex.match(parts[2]):
                return ports
        return ALL_PORTS
    if parts[0] not in SOURCE_ROOTS or path.startswith(ALL_PORTS_PATHS):
        return ALL_PORTS
    directories = parts[:-1]
    if b'ThirdParty' in directories:
        # Third-party code follows its upstream's layout, where platform names don't mean the same.
        # For example, Apple builds of libwebrtc use libvpx's config/linux/ headers. Only the library
        # directory itself counts.
        directories = directories[:directories.index(b'ThirdParty') + 2]
    ports = ALL_PORTS
    for directory in directories:
        ports = ports & DIRECTORY_PORTS.get(directory, ALL_PORTS)
    # Directories of different ports nested in each other, like cocoa/ inside glib/, are unexpected.
    return ports or ALL_PORTS


class PortRelevance(RelevanceRule):
    # Relevant if some changed file can affect the given port.
    def __init__(self, port):
        if port not in ALL_PORTS:
            raise ValueError(f'Unknown port {port}')
        self.port = port

    def _is_relevant_line(self, line):
        if line.startswith(b'--- '):
            # A rename only lists the new path, so we can't know which ports the old path affected.
            return True
        if line.startswith(b'+++ '):
            line = line[4:]
        return self.port in ports_for_path(line[:self.MAX_LINE_SIZE])


class AllOf(object):
    def __init__(self, *rules):
        self.rules = rules

    def is_relevant(self, changed_files):
        return all(rule.is_relevant(changed_files) for rule in self.rules)


def port_for_platform(platform):
    for regex, port in PLATFORM_PORTS:
        if regex.match(platform or ''):
            return port
    return None


def narrowed_to_platform(rule, platform):
    # A queue's rule, restricted to changes that can affect the port of its platform. Queues that
    # run on any platform ('*'), or on one without a port above, keep their rule as is.
    port = port_for_platform(platform)
    if not rule or not port:
        return rule
    return AllOf(rule, PortRelevance(port))


# Changes that only touch these paths have no build inputs: no Xcode project, CMake or Makefile
# target reads them, and neither do the layout test, API test, JSC or WebDriver runners.
NO_BUILD_INPUTS = [
    re.compile(rb'^Websites/', re.IGNORECASE),
    re.compile(rb'^docs/', re.IGNORECASE),
    re.compile(rb'^metadata/', re.IGNORECASE),
    re.compile(rb'^ManualTests/', re.IGNORECASE),
    re.compile(rb'^resources/', re.IGNORECASE),  # Pictures for Introduction.md.
    # Editor, AI assistant and repository metadata at the top of the checkout.
    re.compile(rb'^\.(claude|codex|gemini|github)/', re.IGNORECASE),
    re.compile(rb'^\.(ccls|clang-format|dir-locals\.el|editorconfig|gitattributes|gitignore|swift-format)$', re.IGNORECASE),
    # Buildbot and EWS configuration.
    re.compile(rb'^Tools/CISupport/(ews-build(-webserver)?|build-webkit-org(-webserver)?|ews-app)/', re.IGNORECASE),
    # Standalone developer tools that no build or test runner reads.
    re.compile(rb'^Tools/(CodeCoverage|CopyPermalink|CSSTestSuiteHarness|EWSTools|GCHeapInspector|IonGraph|mangleme|ReducedFTL|Tracing|VisualStudio|WebEditingTester|WebKitBot)/', re.IGNORECASE),
    # Standalone library, only tested by the Services and WebKitPy queues.
    re.compile(rb'^Tools/Scripts/libraries/resultsdbpy/', re.IGNORECASE),
    # Safer C++ analyzer results, only read by analyze-safer-cpp and the Safer-CPP queues.
    re.compile(rb'^Source/(?:WebCore/PAL|[^/]+)/SaferCPPExpectations/', re.IGNORECASE),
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

# Only CMake builds read these. Xcode projects list a few of them, but in no build phase.
CMAKE_INPUTS = [
    re.compile(rb'(^|/)CMakeLists\.txt$', re.IGNORECASE),
    re.compile(rb'(^|/)CMakePresets\.json$', re.IGNORECASE),
    re.compile(rb'\.cmake(\.in)?$', re.IGNORECASE),
    re.compile(rb'^Source/cmake/', re.IGNORECASE),
]

# For builds with Xcode, like Merge-Queue's. Apple ports also have CMake queues, so PortRelevance can't skip these.
XCODE_BUILD = Relevance(exclude=BUILD.exclude + CMAKE_INPUTS)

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

# Queues on Linux platforms run inside the wkdev SDK container, so a new SDK can change their results.
LINUX_SDK = [
    re.compile(rb'^\.wkdev-sdk-version$'),
]

# API test queues are triggered by builds, which also run for changes to other test suites, but run-api-tests,
# run-gtk-tests and run-wpe-tests never read them. Each also ignores the other port's expectations.
NO_API_TEST_INPUTS = NO_BUILD_INPUTS + [
    # TestWebKitAPI/Resources/eme-clearkey-mse-video.html loads the scripts and media from these three directories.
    re.compile(rb'^LayoutTests/(?!media/(content/encrypted/|encrypted-media/|media-source/))', re.IGNORECASE),
    # Other test suites and the harnesses that only run them.
    re.compile(rb'^(JSTests|WebDriverTests|PerformanceTests)/', re.IGNORECASE),
    re.compile(rb'^Tools/(WebKitTestRunner|minidriver)/', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/(run-webkit-tests|run-javascriptcore-tests|run-webdriver-tests)$', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/webkitpy/(webdriver_tests|benchmark_runner)/', re.IGNORECASE),
]

API_TESTS = Relevance(exclude=NO_API_TEST_INPUTS + GLIB_API_TEST_EXPECTATIONS)

GLIB_API_TESTS = Relevance(exclude=NO_API_TEST_INPUTS + API_TEST_EXPECTATIONS)

# run-bindings-tests only generates bindings for its test IDL files and compares them with the checked-in results.
# It reads the IDL files under Source/WebCore (the generators look up parent and referenced interfaces by name),
# the generators with their test inputs and expected results, and the scripts that run them.
BINDINGS_TESTS = Relevance(include=[
    re.compile(rb'^Source/WebCore/.*\.idl$', re.IGNORECASE),
    re.compile(rb'^Source/WebCore/bindings/scripts/', re.IGNORECASE),
    re.compile(rb'^Source/WebKit/WebProcess/Extensions/Bindings/Scripts/', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/run-bindings-tests$', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/webkitpy/bindings/', re.IGNORECASE),
    # The Python modules that run-bindings-tests and webkitpy/bindings import directly. This is not every module
    # they load: importing these also runs the package __init__.py files (which pull in webkitpy/port/base.py,
    # driver.py, factory.py, ...), and scm/git.py imports webkitscmpy. WebKitPy-Tests-EWS runs for changes to all of
    # Tools/Scripts/webkitpy/ and Tools/Scripts/libraries/, so it catches a change there that breaks these imports.
    re.compile(rb'^Tools/Scripts/webkitpy/common/checkout/scm/', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/webkitpy/common/system/(abstract)?executive\.py$', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/webkitpy/port/linux_container_sdk_utils\.py$', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/libraries/webkitcorepy/', re.IGNORECASE),
])

# Services-EWS runs the build.webkit.org and EWS unit tests and checkconfig, the built-product-archive tests and the
# resultsdbpy tests. resultsdbpy imports webkitflaskpy and webkitscmpy, and webkitscmpy imports webkitbugspy.
# relevance_unittest.py reads the Perl tests under Tools/Scripts/webkitperl to find the files they use.
# ews-app has no step here, but the build queues skip it (NO_BUILD_INPUTS), so a change to it still gets a Services-EWS run.
SERVICES = Relevance(include=[
    re.compile(rb'^Tools/CISupport/(build-webkit-org(-webserver)?|ews-build(-webserver)?|ews-app|Shared)/', re.IGNORECASE),
    re.compile(rb'^Tools/CISupport/(run-tests|buildbot-cmd|ensure-free-disk-space|built-product-archive|built_product_archive_unittest\.py)$', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/libraries/(resultsdbpy|webkitbugspy|webkitcorepy|webkitflaskpy|webkitscmpy)/', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/webkitpy/(autoinstalled/|__init__\.py$)', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/webkitperl/.*\.(pl|pm)$', re.IGNORECASE),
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
    # What build-jsc configures and builds: the CMake projects, the Xcode configuration, unifdef, and its Perl modules.
    # Source/CMakeLists.txt adds Source/WebGPU unconditionally, and Tools/ is added whenever it exists.
    re.compile(rb'^(Source/|Tools/)?CMakeLists\.txt$', re.IGNORECASE),
    re.compile(rb'^Source/WebGPU/CMakeLists\.txt$', re.IGNORECASE),
    re.compile(rb'^Configurations/', re.IGNORECASE),
    re.compile(rb'^Source/ThirdParty/unifdef/', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/webkitperl/(BuildSubproject|FeatureList)\.pm$', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/VCSUtils\.pm$', re.IGNORECASE),
    # What run-javascriptcore-tests runs outside of JSTests/ and LayoutTests/js/: the regex tests in jsc-layout-tests.yaml
    # (compared against the -expected.txt next to their script-tests directory), the imported WebAssembly tests in wasm.yaml
    # (run with the imported testharness.js) and the benchmark suites.
    re.compile(rb'^LayoutTests/fast/regex/(script-tests/|[^/]+-expected\.txt$)', re.IGNORECASE),
    re.compile(rb'^LayoutTests/resources/standalone-(pre|post)\.js$', re.IGNORECASE),
    re.compile(rb'^LayoutTests/imported/w3c/web-platform-tests/(wasm/|resources/testharness\.js$)', re.IGNORECASE),
    re.compile(rb'^PerformanceTests/(SunSpider|JetStream2?|ARES-6)/', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/display-profiler-output$', re.IGNORECASE),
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
    re.compile(rb'^Tools/Scripts/test-webkitpy$', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/swift/', re.IGNORECASE),  # webkitpy/test/main.py registers it as a test tree
    re.compile(rb'^Tools/Scripts/hooks/', re.IGNORECASE),  # prepare_commit_msg_unittest.py renders prepare-commit-msg
])

# test-webkitperl runs the tests under Tools/Scripts/webkitperl against the Perl modules (any .pl or .pm file), loads
# prepare-ChangeLog, run-leaks and filter-build-webkit as modules, runs generate-platform-args and cross-toolchain-helper,
# and reads Source/cmake/WebKitMacros.cmake.
WEBKITPERL_TESTS = Relevance(include=[
    re.compile(rb'\.(pl|pm)$', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/test-webkitperl$', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/webkitperl/', re.IGNORECASE),
    re.compile(rb'^Tools/Scripts/(prepare-ChangeLog|run-leaks|filter-build-webkit|cross-toolchain-helper)$', re.IGNORECASE),
    re.compile(rb'^Source/WTF/Scripts/generate-platform-args$', re.IGNORECASE),
    re.compile(rb'^Source/cmake/WebKitMacros\.cmake$', re.IGNORECASE),
])

# Safer CPP runs `make analyze` on WebKit.xcworkspace, which builds these projects, and compares what the
# analyzer finds in them with their SaferCPPExpectations.
SAFER_CPP_PROJECTS = rb'(?:bmalloc|JavaScriptCore|WebCore|WebGPU|WebKit|WebKitLegacy|WTF)'

# Files in those projects that the workspace never compiles or turns into sources: documentation, images, fonts
# and media, the extras that PDF.js is only copied with, and the parts of bmalloc that only the CMake build or
# libpas's own Xcode project use. The .js, .css and .json files next to them stay, since some generate sources.
#
# Placed right after `^Source/`, the negative lookahead `(?!...)` fails the match if the rest of the path starts
# with an excluded directory or ends with an excluded extension; otherwise matching continues at the same position
# with `SAFER_CPP_PROJECTS`.
SAFER_CPP_NON_INPUTS = rb'(?!WebCore/Modules/pdfjs-extras/|bmalloc/(?:libpas/(?:src/test|libpas\.xcodeproj)|mimalloc)/|.*\.(?:md|png|jpe?g|gif|svg|icns|ico|tiff?|woff2?|ttf|otf|mp4|m4a|webm|ogg|wav|pdf)$)'

SAFER_CPP = Relevance(include=[
    re.compile(rb'^Source/' + SAFER_CPP_NON_INPUTS + SAFER_CPP_PROJECTS + rb'/', re.IGNORECASE),
    # WebInspectorUI only compiles WebInspectorUI.cpp, the rest of it is scripts, styles and images.
    # WebDriver has no Xcode project, so none of it is built.
    re.compile(rb'^Source/WebInspectorUI/(?:WebInspectorUI\.(?:cpp|h)$|WebInspectorUI\.xcodeproj/|Configurations/)', re.IGNORECASE),
    # Version.xcconfig only sets bundle versions and linker flags, which can't change what the analyzer finds.
    re.compile(rb'^Configurations/(?!Version\.xcconfig$)', re.IGNORECASE),
    # The makefiles and the workspace's schemes decide what `make analyze` builds.
    re.compile(rb'^Makefile(?:\.shared)?$', re.IGNORECASE),
    re.compile(rb'^WebKit\.xcworkspace/', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/build-and-analyze', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/set-webkit-configuration', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/generate-dirty-files', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/compare-static-analysis-results', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/generate-static-analysis-archive', re.IGNORECASE),
    # The packages those scripts import.
    re.compile(rb'^Tools/Scripts/webkitpy/(?:safer_cpp|static_analysis)/', re.IGNORECASE),
    re.compile(rb'Tools/CISupport/Shared/download-and-install-build-tools', re.IGNORECASE),
    re.compile(rb'Tools/CISupport/safer-cpp-swift-version', re.IGNORECASE),
])

WEBDRIVER_TESTS = Relevance(include=[
    re.compile(rb'Source/WebDriver/', re.IGNORECASE),
    re.compile(rb'Tools/minidriver/', re.IGNORECASE),
    re.compile(rb'Source/WebKit/UIProcess/Automation/', re.IGNORECASE),
    re.compile(rb'Source/WebKit/WebProcess/Automation/', re.IGNORECASE),
    re.compile(rb'Source/WebKit/Shared/Automation/', re.IGNORECASE),
    # Automation code outside those directories: the Cocoa API that MiniBrowser drives, the clients behind
    # it, and the script that turns the atoms into sources.
    re.compile(rb'^Source/WebKit/(.*/)?[^/]*automation[^/]*$', re.IGNORECASE),
    # The protocol generator writes the Automation and WebDriver BiDi dispatchers and protocol objects.
    re.compile(rb'^Source/JavaScriptCore/inspector/scripts/(codegen/|generate-inspector-protocol-bindings\.py$)', re.IGNORECASE),
    re.compile(rb'Source/WebCore/automation/', re.IGNORECASE),
    re.compile(rb'Source/WebCore/Modules/webdriver/', re.IGNORECASE),
    re.compile(rb'Tools/MiniBrowser/mac/', re.IGNORECASE),
    re.compile(rb'Tools/MiniBrowser/MiniBrowser.xcodeproj', re.IGNORECASE),
    re.compile(rb'WebDriverTests/', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/webkitpy/webdriver_tests/', re.IGNORECASE),
    re.compile(rb'Tools/Scripts/run-webdriver-tests', re.IGNORECASE),
])
